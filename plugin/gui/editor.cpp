#include "gui/editor.h"

#define NOMINMAX
#include <windows.h>

#include <memory>
#include <string>

#include "gui/value_entry.h"
#include "gui/views.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/lib/cvstguitimer.h"
#include "vstgui/lib/events.h"
#include "vstgui/lib/platform/iplatformframe.h"
#include "vstgui/plugin-bindings/vst3editor.h"
#include "vstgui/uidescription/uiattributes.h"

using namespace VSTGUI;

namespace spn::gui {

namespace {

constexpr char kTemplate[] = "view";
constexpr std::uint32_t kRedrawMs = 100;  // 【仮】倍率が変わった後、もう一度描き直すまで(DESIGN §5.4)

// 部品とパラメータの結び付けは VST3Editor がする。ここは部品の生成、マウスの振り分け、描き直し。
class Editor final : public VST3Editor, private PartHost {
public:
    explicit Editor(Steinberg::Vst::EditController* controller)
        : VST3Editor(controller, kTemplate, "editor.uidesc") {}

    bool isValid() const { return getUIDescription()->getViewAttributes(kTemplate) != nullptr; }

    CView* createView(const UIAttributes& attributes, const IUIDescription* desc) override {
        const std::string* name = attributes.getAttributeValue(IUIDescription::kCustomViewName);
        CPoint origin, size;
        if (!name || !attributes.getPointAttribute("origin", origin) ||
            !attributes.getPointAttribute("size", size)) {
            return nullptr;
        }
        const std::string* tagName = attributes.getAttributeValue("control-tag");
        const int32_t tag = tagName ? desc->getTagForName(tagName->c_str()) : -1;
        return createPart(*name, CRect(origin, size), this, *this, tag);
    }

    bool PLUGIN_API open(void* parent, const PlatformType& type) override {
        if (!VST3Editor::open(parent, type)) return false;
        CView* root = getFrame()->getView(0);
        if (auto* container = root ? root->asViewContainer() : nullptr)
            entry_ = std::make_unique<ValueEntry>(*getController(), *container, static_cast<HWND>(parent));
        return true;
    }

    void PLUGIN_API close() override {
        entry_ = nullptr;  // 開いていれば確定する
        redraw_ = nullptr;
        endGrab();
        // 基底は先に結び付きを切るので、操作の途中で閉じると終わりがホストに伝わらない。
        forEachPart([](PartView& part) { part.finishEdit(); });
        VST3Editor::close();
    }

    Steinberg::tresult PLUGIN_API setContentScaleFactor(ScaleFactor factor) override {
        if (entry_) entry_->commitAndReturnFocus();  // OS の入力欄は大きさの変更に追従しない
        const Steinberg::tresult result = VST3Editor::setContentScaleFactor(factor);
        // 窓を作る前に大きさを尋ねるホストにも、拡大後の大きさを答える。
        if (!getFrame()) {
            CPoint size, unused;
            getEditorSizeConstrains(size, unused);
            rect.right = rect.left + static_cast<Steinberg::int32>(size.x * getAbsScaleFactor());
            rect.bottom = rect.top + static_cast<Steinberg::int32>(size.y * getAbsScaleFactor());
        }
        redrawAll();
        return result;
    }

    Steinberg::tresult PLUGIN_API onSize(Steinberg::ViewRect* newSize) override {
        const Steinberg::tresult result = VST3Editor::onSize(newSize);
        redrawAll();
        return result;
    }

    // フレームは、部品より先にここへ渡す。位置は表示倍率を戻した後の座標。
    void onMouseEvent(MouseEvent& event, CFrame* source) override {
        if (grabbed_ && handleGrab(event)) return;
        if (entry_ && event.type == EventType::MouseDown && handlePress(event)) return;
        VST3Editor::onMouseEvent(event, source);
    }

private:
    // 掴んでいる間のマウスは、フレームに任せずここで受けて部品へ渡す。フレームは、どのボタンが
    // 離れても掴みを終えてしまうため(DESIGN §5.4「掴んでいる間」)。
    bool handleGrab(MouseEvent& event) {
        const bool hasLeft = event.buttonState.has(MouseButton::Left);
        if (event.type == EventType::MouseMove) {
            // 窓の外などで離されると、離れた通知が来ないことがある。
            if (!hasLeft) {
                endGrab();
                return false;
            }
            grabbed_->dragTo(event.mousePosition, event.modifiers.has(ModifierKey::Shift));
        } else if (event.type == EventType::MouseDown) {
            if (event.buttonState.isLeft()) {  // 離れた通知が来ていなかった
                endGrab();
                return false;
            }
        } else if (event.type == EventType::MouseUp) {
            // 離れたボタンも buttonState に入っているが、サイドボタンだけは入らない。左だけに見えても
            // 左が離れたとは限らないので、まだ押されているかを OS に聞く。
            if (hasLeft && GetKeyState(VK_LBUTTON) < 0) {
                // この後 VSTGUI が窓のマウスの捕まえを外すので、済んでから捕まえ直す。
                recapture_ = makeOwned<CVSTGUITimer>(
                    [this](CVSTGUITimer* self) {
                        self->stop();
                        if (grabbed_) SetCapture(window());
                    },
                    1);
            } else {
                endGrab();
            }
        } else {
            return false;
        }
        event.consumed = true;
        return true;
    }

    // どのボタンでも、まず欄を確定する。その後は普通の扱い(DESIGN §5.5「マウスを押した時」)。
    bool handlePress(MouseEvent& event) {
        entry_->commit();
        if (event.buttonState.isRight()) {
            if (PartView* part = partAt(event.mousePosition)) {
                part->finishEdit();
                entry_->open(part->id());
                event.consumed = true;
                castMouseDownEvent(event).ignoreFollowUpMoveAndUpEvents(true);  // 窓にマウスを捕まえさせない
                return true;
            }
        }
        entry_->returnFocusAfterPress();
        return false;
    }

    void endGrab() {
        if (!grabbed_) return;
        PartView* part = grabbed_;
        grabbed_ = nullptr;
        recapture_ = nullptr;
        if (GetCapture() == window()) ReleaseCapture();
        part->finishEdit();
        showCursor();
    }

    void onGrab(PartView& part) override {
        grabbed_ = &part;
        SetCapture(window());
    }

    void onHover(PartView* part) override {
        hovered_ = part;
        if (!grabbed_) showCursor();
    }

    double valueOf(ParamId id) const override {
        return getController()->getParamNormalized(static_cast<Steinberg::Vst::ParamID>(id));
    }

    bool ignoresWheel() const override { return grabbed_ || (entry_ && entry_->isOpen()); }

    void showCursor() {
        if (getFrame()) getFrame()->setCursor(hovered_ ? hovered_->cursor() : kCursorDefault);
    }

    HWND window() const {
        return static_cast<HWND>(getFrame()->getPlatformFrame()->getPlatformRepresentation());
    }

    // 倍率や窓の大きさが変わったら、全体を描き直す。ホストが窓を後から変えることがあるので、少し後にもう一度。
    void redrawAll() {
        if (!getFrame()) return;
        getFrame()->invalid();
        redraw_ = makeOwned<CVSTGUITimer>(
            [this](CVSTGUITimer* self) {
                self->stop();
                getFrame()->invalid();
            },
            kRedrawMs);
    }

    template <class F>
    void forEachPart(F f) {
        CView* root = getFrame() ? getFrame()->getView(0) : nullptr;
        auto* container = root ? root->asViewContainer() : nullptr;
        if (!container) return;
        container->forEachChild([&](CView* view) {
            if (auto* part = dynamic_cast<PartView*>(view)) f(*part);
        });
    }

    PartView* partAt(const CPoint& at) {
        PartView* found = nullptr;
        forEachPart([&](PartView& part) {
            if (part.getViewSize().pointInside(at)) found = &part;
        });
        return found;
    }

    std::unique_ptr<ValueEntry> entry_;  // 画面が開いている間だけある
    PartView* grabbed_ = nullptr;
    PartView* hovered_ = nullptr;
    SharedPointer<CVSTGUITimer> recapture_;
    SharedPointer<CVSTGUITimer> redraw_;
};

}  // namespace

Steinberg::IPlugView* createEditor(Steinberg::Vst::EditController& controller) {
    auto* editor = new Editor(&controller);
    if (editor->isValid()) return editor;
    editor->release();
    return nullptr;
}

}  // namespace spn::gui
