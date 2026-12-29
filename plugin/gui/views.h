#pragma once

#include <cstdint>
#include <functional>
#include <string>

#include "gui/layout_generated.h"
#include "spn/params.h"
#include "vstgui/lib/cdrawcontext.h"
#include "vstgui/lib/controls/ccontrol.h"

namespace spn::gui {

// ---- 絵。ui/mock.html の同じ名前の関数と 1 対 1 で合わせる(DESIGN §5.3)。

void drawBody(VSTGUI::CDrawContext& context);
void drawTitle(VSTGUI::CDrawContext& context, const layout::Title& i);
void drawLouver(VSTGUI::CDrawContext& context, const layout::Louver& i);
void drawPanel(VSTGUI::CDrawContext& context, const layout::Panel& i);
void drawSide(VSTGUI::CDrawContext& context, const layout::Side& i);
void drawKnob(VSTGUI::CDrawContext& context, const layout::Knob& i, double normalized);
void drawPan(VSTGUI::CDrawContext& context, const layout::Pan& i, double normalized);
void drawHint(VSTGUI::CDrawContext& context, const layout::Hint& i);

// 1 枚に全部描く。normalized は ID から正規化値を返す。
void drawAll(VSTGUI::CDrawContext& context, const std::function<double(ParamId)>& normalized);

// ---- 部品

class PartView;

// 部品どうしにまたがることを決める側。Editor がこれになる。
class PartHost {
public:
    virtual ~PartHost() = default;
    // 部品が掴まれた。離されるまで、マウスの動きを dragTo で伝え、最後に finishEdit を呼ぶ。
    virtual void onGrab(PartView& part) = 0;
    // マウスが載っている部品が変わった。どれにも載っていなければ nullptr。
    virtual void onHover(PartView* part) = 0;
    virtual bool ignoresWheel() const = 0;
    // 今の正規化値。CControl の値は float なので、表示が DAW と食い違うことがある。
    virtual double valueOf(ParamId id) const = 0;
};

// ドラッグ、ホイール、ダブルクリックの扱い。どの部品も同じ(REQUIREMENTS「操作」)。
class PartView : public VSTGUI::CControl, private VSTGUI::CMouseWheelEditingSupport {
public:
    void dragTo(const VSTGUI::CPoint& at, bool isFine);
    // 操作の途中(ドラッグ中、ホイールの直後)なら、終わりを伝える。
    void finishEdit() { invalidMouseWheelEditTimer(this); }
    ParamId id() const { return id_; }
    VSTGUI::CCursorType cursor() const { return cursor_; }

    void dispatchEvent(VSTGUI::Event& event) override;
    void onMouseDownEvent(VSTGUI::MouseDownEvent& event) override;
    void onMouseWheelEvent(VSTGUI::MouseWheelEvent& event) override;
    void onMouseEnterEvent(VSTGUI::MouseEnterEvent& event) override;
    void onMouseExitEvent(VSTGUI::MouseExitEvent& event) override;

protected:
    PartView(const VSTGUI::CRect& area, VSTGUI::IControlListener* listener, PartHost& host, int param,
             VSTGUI::CCursorType cursor);

    // マウスの動きを、つまみの移動量(端から端までが 1)にする。
    virtual double travel(const VSTGUI::CPoint& from, const VSTGUI::CPoint& to) const = 0;

    // 描く値。DAW の表示と入力欄と同じ元から取る。
    double shownValue() const { return host_.valueOf(id_); }

private:
    void send(float normalized);
    float snap(double normalized) const;

    const ParamId id_;
    PartHost& host_;
    const VSTGUI::CCursorType cursor_;
    VSTGUI::CPoint last_;
    double position_ = 0.0;  // 段にも端にも丸める前の位置。端を越えた分も覚える
    int wheel_ = 0;          // 1 刻みに満たないホイールの溜まり
    bool isWheelFine_ = false;
};

// 上下のドラッグで回す。
class KnobView final : public PartView {
public:
    KnobView(const VSTGUI::CRect& area, VSTGUI::IControlListener* listener, PartHost& host,
             const layout::Knob& item);
    void draw(VSTGUI::CDrawContext* context) override;
    CLASS_METHODS_NOCOPY(KnobView, CControl)

private:
    double travel(const VSTGUI::CPoint& from, const VSTGUI::CPoint& to) const override;
    const layout::Knob& item_;
};

// 左右のドラッグで、指と同じだけ動く。
class PanView final : public PartView {
public:
    PanView(const VSTGUI::CRect& area, VSTGUI::IControlListener* listener, PartHost& host,
            const layout::Pan& item);
    void draw(VSTGUI::CDrawContext* context) override;
    CLASS_METHODS_NOCOPY(PanView, CControl)

private:
    double travel(const VSTGUI::CPoint& from, const VSTGUI::CPoint& to) const override;
    const layout::Pan& item_;
};

// uidesc の custom-view-name(background と、mock.html の部品の種類)から作る。
// 知らない名前や、配置に無いパラメータなら nullptr。
VSTGUI::CView* createPart(const std::string& name, const VSTGUI::CRect& area,
                          VSTGUI::IControlListener* listener, PartHost& host, std::int32_t tag);

}  // namespace spn::gui
