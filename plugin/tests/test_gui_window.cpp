// 実際に画面を開いて、操作・オートメーション・Link を確かめるテスト。

#include <windows.h>

#include "parameter_utils.h"
#include "plugids.h"
#include "plugincontroller.h"
#include "plugineditor.h"

#include "base/source/fstreamer.h"
#include "pluginterfaces/base/keycodes.h"
#include "pluginterfaces/vst/ivstcomponent.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "vstgui/lib/cbitmap.h"
#include "vstgui/lib/coffscreencontext.h"
#include "vstgui/lib/events.h"
#include "vstgui/lib/platform/platformfactory.h"
#include <gtest/gtest.h>

#include <algorithm>
#include <array>
#include <cstdlib>
#include <fstream>
#include <functional>
#include <memory>
#include <string>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::SimplePanner;
using VSTGUI::CPoint;
using VSTGUI::CRect;

namespace {

// ホストへの通知の記録
struct Handler : Vst::IComponentHandler
{
    struct Edit
    {
        char kind; // b = 開始、p = 変更、e = 終了
        Vst::ParamID id;
        double value;
    };
    std::vector<Edit> edits;

    virtual ~Handler() = default;
    tresult PLUGIN_API beginEdit(Vst::ParamID id) override
    {
        edits.push_back({'b', id, 0});
        return kResultOk;
    }
    tresult PLUGIN_API performEdit(Vst::ParamID id, Vst::ParamValue v) override
    {
        edits.push_back({'p', id, v});
        return kResultOk;
    }
    tresult PLUGIN_API endEdit(Vst::ParamID id) override
    {
        edits.push_back({'e', id, 0});
        return kResultOk;
    }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
    tresult PLUGIN_API queryInterface(const TUID, void**) override { return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }

    // 1 つのパラメータへの通知の種類。続く変更は 1 つにまとめる
    std::string kinds(Vst::ParamID id) const
    {
        std::string s;
        for (const Edit& e : edits)
            if (e.id == id && (e.kind != 'p' || s.empty() || s.back() != 'p'))
                s += e.kind;
        return s;
    }
    double last(Vst::ParamID id) const
    {
        double v = -1;
        for (const Edit& e : edits)
            if (e.id == id && e.kind == 'p')
                v = e.value;
        return v;
    }
};

// 見えない親の窓と、そこに開いた画面
struct Window
{
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, 0, 0, 600, 400,
                                nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    IPtr<IPlugView> view;

    explicit Window(IPlugView* v) : view(Steinberg::owned(v))
    {
        EXPECT_NE(hwnd, nullptr);
        EXPECT_EQ(view->attached(hwnd, kPlatformTypeHWND), kResultTrue);
    }
    ~Window()
    {
        EXPECT_EQ(view->removed(), kResultTrue);
        view = nullptr;
        DestroyWindow(hwnd);
    }
    VSTGUI::CFrame& frame() const { return *dynamic_cast<SimplePannerEditor*>(view.get())->getFrame(); }

    void forEach(const std::function<void(VSTGUI::CView*)>& f) const
    {
        const std::function<void(VSTGUI::CViewContainer&)> walk = [&](VSTGUI::CViewContainer& c) {
            c.forEachChild([&](VSTGUI::CView* v) {
                f(v);
                if (auto* child = v->asViewContainer())
                    walk(*child);
            });
        };
        walk(frame());
    }
    VSTGUI::CControl* control(ParameterID id) const
    {
        VSTGUI::CControl* found = nullptr;
        forEach([&](VSTGUI::CView* v) {
            auto* c = dynamic_cast<VSTGUI::CControl*>(v);
            if (c && !dynamic_cast<VSTGUI::CTextLabel*>(v) && c->getTag() == static_cast<int32>(id))
                found = c;
        });
        return found;
    }
    int labels(const std::string& text) const
    {
        int n = 0;
        forEach([&](VSTGUI::CView* v) {
            auto* label = dynamic_cast<VSTGUI::CTextLabel*>(v);
            n += label && label->getText().getString() == text;
        });
        return n;
    }
    // 部品の中の位置を、画面全体の座標にする
    CPoint at(ParameterID id, double x, double y) const
    {
        VSTGUI::CControl* c = control(id);
        CPoint p(c->getViewSize().left + c->getWidth() * x, c->getViewSize().top + c->getHeight() * y);
        return c->translateToGlobal(p);
    }
};

struct Mouse
{
    VSTGUI::CFrame& frame;
    VSTGUI::Modifiers modifiers{};

    void down(CPoint at, uint32_t clicks = 1)
    {
        VSTGUI::MouseDownEvent e(at, VSTGUI::MouseButton::Left);
        e.clickCount = clicks;
        e.modifiers = modifiers;
        frame.dispatchEvent(e);
    }
    void move(CPoint at)
    {
        VSTGUI::MouseMoveEvent e(at, VSTGUI::MouseButton::Left);
        e.modifiers = modifiers;
        frame.dispatchEvent(e);
    }
    void up(CPoint at)
    {
        VSTGUI::MouseUpEvent e(at, VSTGUI::MouseButton::Left);
        e.modifiers = modifiers;
        frame.dispatchEvent(e);
    }
    void wheel(CPoint at, double delta)
    {
        VSTGUI::MouseWheelEvent e;
        e.mousePosition = at;
        e.deltaY = delta;
        e.modifiers = modifiers;
        frame.dispatchEvent(e);
    }
};

// VSTGUI はホイールの操作を、最後に回してから 500 ms 後にタイマーで終える
void runMessages(DWORD milliseconds)
{
    const ULONGLONG end = GetTickCount64() + milliseconds;
    while (GetTickCount64() < end)
    {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE))
            DispatchMessageW(&msg);
        Sleep(5);
    }
}

struct Panner
{
    Handler handler;
    IPtr<SimplePannerController> controller = Steinberg::owned(new SimplePannerController);
    Panner()
    {
        EXPECT_EQ(controller->initialize(nullptr), kResultOk);
        controller->setComponentHandler(&handler);
    }
    ~Panner()
    {
        controller->setComponentHandler(nullptr);
        controller->terminate();
        EXPECT_EQ(controller->addRef(), 2u); // 画面が参照を残していない
        controller->release();
    }
    IPlugView* createView() { return controller->createView(Vst::ViewType::kEditor); }
    double get(ParameterID id) { return controller->getParamNormalized(id); }
    void set(ParameterID id, double v) { controller->setParamNormalized(id, v); }
    tresult load(const std::array<double, kParamCount>& values)
    {
        MemoryStream stream;
        IBStreamer out(&stream, kLittleEndian);
        out.writeInt32(1);
        for (double v : values)
            out.writeDouble(v);
        stream.seek(0, IBStream::kIBSeekSet, nullptr);
        return controller->setComponentState(&stream);
    }
};

constexpr ParameterID kAll[] = {kParamLeftPan,   kParamLeftGain,  kParamLeftDelay,  kParamRightPan,
                                kParamRightGain, kParamRightDelay, kParamMasterGain, kParamLinkGain};

} // namespace

TEST(GuiWindow, Opens_600x400_WithAllControls)
{
    Panner p;
    p.set(kParamLeftDelay, 0.25);
    Window w(p.createView());
    ViewRect r;
    w.view->getSize(&r);
    EXPECT_EQ(r.getWidth(), 600);
    EXPECT_EQ(r.getHeight(), 400);
    for (ParameterID id : kAll)
    {
        ASSERT_NE(w.control(id), nullptr) << id;
        EXPECT_NEAR(w.control(id)->getValueNormalized(), p.get(id), 1e-6) << id;
    }
    EXPECT_EQ(w.labels("25.0 ms"), 1);
    EXPECT_TRUE(p.handler.edits.empty()); // 開いただけでは何も書き込まない
}

TEST(GuiWindow, FollowsAutomation)
{
    Panner p;
    Window w(p.createView());
    p.set(kParamLeftPan, panToNormalized(-30.0f));
    p.set(kParamRightPan, panToNormalized(40.0f));
    p.set(kParamLeftGain, dbToNormalized(-12.0f));
    p.set(kParamRightGain, dbToNormalized(-24.0f));
    p.set(kParamMasterGain, dbToNormalized(3.0f));
    p.set(kParamLeftDelay, delayMsToNormalized(12.5f));
    p.set(kParamRightDelay, delayMsToNormalized(70.0f));
    p.set(kParamLinkGain, 1.0);
    for (ParameterID id : kAll)
        EXPECT_NEAR(w.control(id)->getValueNormalized(), p.get(id), 1e-6) << id;
    for (const char* text : {"L30", "R40", "-12.0 dB", "-24.0 dB", "+3.0 dB", "12.5 ms", "70.0 ms"})
        EXPECT_EQ(w.labels(text), 1) << text;
    EXPECT_TRUE(p.handler.edits.empty());
}

TEST(GuiWindow, FollowsLoadedState)
{
    Panner p;
    Window w(p.createView());
    EXPECT_EQ(p.load({0.5, 0.0, 0.1, 0.5, 1.0, 0.2, 0.5, 1.0}), kResultOk);
    for (ParameterID id : kAll)
        EXPECT_NEAR(w.control(id)->getValueNormalized(), p.get(id), 1e-6) << id;
    EXPECT_EQ(w.labels("C"), 2);
    EXPECT_EQ(w.labels("+6.0 dB"), 1);
}

TEST(GuiWindow, Drag_NotifiesHostOnce)
{
    Panner p;
    Window w(p.createView());
    Mouse m{w.frame()};
    for (ParameterID id : {kParamLeftPan, kParamRightPan, kParamMasterGain, kParamLeftDelay})
    {
        p.handler.edits.clear();
        m.down(w.at(id, 0.3, 0.5));
        m.move(w.at(id, 0.5, 0.1));
        m.up(w.at(id, 0.5, 0.1));
        EXPECT_EQ(p.handler.kinds(id), "bpe") << id;
        EXPECT_NEAR(p.handler.last(id), p.get(id), 1e-6) << id;
    }
    p.handler.edits.clear();
    m.down(w.at(kParamLinkGain, 0.5, 0.5));
    m.up(w.at(kParamLinkGain, 0.5, 0.5));
    EXPECT_EQ(p.handler.kinds(kParamLinkGain), "bpe");
    EXPECT_EQ(p.get(kParamLinkGain), 1.0);
}

TEST(GuiWindow, LinkOn_GainDragMovesBothSides)
{
    for (ParameterID dragged : {kParamLeftGain, kParamRightGain})
    {
        const ParameterID other = dragged == kParamLeftGain ? kParamRightGain : kParamLeftGain;
        Panner p;
        p.set(kParamLinkGain, 1.0);
        Window w(p.createView());
        Mouse m{w.frame()};
        m.down(w.at(dragged, 0.1, 0.5));
        m.move(w.at(dragged, 0.5, 0.1));
        m.up(w.at(dragged, 0.5, 0.1));
        EXPECT_EQ(p.handler.kinds(dragged), "bpe");
        EXPECT_EQ(p.handler.kinds(other), "bpe"); // これが無いと音に届かない
        EXPECT_EQ(p.handler.last(other), p.handler.last(dragged));
        EXPECT_EQ(p.get(other), p.get(dragged));
        EXPECT_LT(p.get(other), dbToNormalized(0.0f));
        EXPECT_NEAR(w.control(other)->getValueNormalized(), p.get(dragged), 1e-6);
        EXPECT_EQ(p.handler.kinds(kParamMasterGain), "");
    }
}

TEST(GuiWindow, LinkOn_BothLabelsFollow)
{
    Panner p;
    p.set(kParamLeftGain, 0.2);
    p.set(kParamRightGain, 0.3);
    p.set(kParamLinkGain, 1.0);
    Window w(p.createView());
    Mouse m{w.frame()};
    m.down(w.at(kParamLeftGain, 0.5, 0.5), 2); // ダブルクリックで 0 dB
    EXPECT_EQ(w.labels("+0.0 dB"), 3);
}

// ホイールの操作が終わらないうちに、もう片方をつかむ
TEST(GuiWindow, LinkOn_WheelThenDragOther_StaysOneEditUntilRelease)
{
    Panner p;
    p.set(kParamLinkGain, 1.0);
    Window w(p.createView());
    Mouse m{w.frame()};
    m.wheel(w.at(kParamLeftGain, 0.5, 0.5), -1);
    m.down(w.at(kParamRightGain, 0.1, 0.5));
    m.move(w.at(kParamRightGain, 0.5, 0.1));
    runMessages(800);
    EXPECT_FALSE(w.control(kParamLeftGain)->isEditing()); // ホイールの操作は終わった
    for (ParameterID id : {kParamLeftGain, kParamRightGain})
    {
        EXPECT_EQ(p.handler.kinds(id), "bp") << id; // つかんでいる間は終わりを伝えない
        EXPECT_NEAR(w.control(id)->getValueNormalized(), p.get(id), 1e-6) << id;
    }
    m.move(w.at(kParamRightGain, 0.9, 0.5));
    m.up(w.at(kParamRightGain, 0.9, 0.5));
    for (ParameterID id : {kParamLeftGain, kParamRightGain})
        EXPECT_EQ(p.handler.kinds(id), "bpe") << id;
}

TEST(GuiWindow, LinkOff_GainsAreIndependent)
{
    Panner p;
    Window w(p.createView());
    Mouse m{w.frame()};
    m.down(w.at(kParamLeftGain, 0.1, 0.5));
    m.move(w.at(kParamLeftGain, 0.5, 0.1));
    m.up(w.at(kParamLeftGain, 0.5, 0.1));
    EXPECT_EQ(p.handler.kinds(kParamRightGain), "");
    EXPECT_NEAR(p.get(kParamRightGain), dbToNormalized(0.0f), 1e-6);
}

// 左右それぞれのオートメーションは、音と同じく片方だけに効く
TEST(GuiWindow, LinkOn_HostChangesAreNotLinked)
{
    Panner p;
    p.set(kParamLinkGain, 1.0);
    p.set(kParamLeftGain, 0.2);
    p.set(kParamRightGain, 0.7);
    EXPECT_NEAR(p.get(kParamLeftGain), 0.2, 1e-6);
    EXPECT_NEAR(p.get(kParamRightGain), 0.7, 1e-6);
}

TEST(GuiWindow, LinkOn_UnequalGainsAreRestored)
{
    Panner p;
    p.set(kParamLinkGain, 1.0);
    EXPECT_EQ(p.load({0.0, 0.2, 0.0, 1.0, 0.7, 0.0, 0.9, 1.0}), kResultOk);
    EXPECT_NEAR(p.get(kParamLeftGain), 0.2, 1e-6);
    EXPECT_NEAR(p.get(kParamRightGain), 0.7, 1e-6);
}

TEST(GuiWindow, SwitchingLinkOn_KeepsGainsUntilOneIsMoved)
{
    Panner p;
    p.set(kParamLeftGain, 0.2);
    p.set(kParamRightGain, 0.7);
    Window w(p.createView());
    Mouse m{w.frame()};
    m.down(w.at(kParamLinkGain, 0.5, 0.5));
    m.up(w.at(kParamLinkGain, 0.5, 0.5));
    EXPECT_NEAR(p.get(kParamLeftGain), 0.2, 1e-6);
    EXPECT_NEAR(p.get(kParamRightGain), 0.7, 1e-6);
    EXPECT_EQ(p.handler.kinds(kParamLeftGain) + p.handler.kinds(kParamRightGain), "");
}

TEST(GuiWindow, DoubleClickAndCtrlClick_ResetToDefault)
{
    Panner p;
    Window w(p.createView());
    for (bool isDouble : {true, false})
    {
        for (ParameterID id : {kParamLeftPan, kParamRightPan, kParamLeftGain, kParamRightDelay, kParamMasterGain})
        {
            p.set(id, 0.4);
            w.control(id)->setValueNormalized(0.4f);
            p.handler.edits.clear();
            Mouse m{w.frame()};
            if (!isDouble)
                m.modifiers.add(VSTGUI::ModifierKey::Control);
            m.down(w.at(id, 0.5, 0.5), isDouble ? 2 : 1);
            m.up(w.at(id, 0.5, 0.5));
            Vst::ParameterInfo info{};
            p.controller->getParameterInfoByTag(id, info);
            EXPECT_NEAR(p.get(id), info.defaultNormalizedValue, 1e-6) << id << isDouble;
            EXPECT_EQ(p.handler.kinds(id), "bpe") << id << isDouble;
        }
    }
}

TEST(GuiWindow, ShiftDrag_SliderIsTenTimesFiner)
{
    double moved[2] = {};
    for (int isFine : {0, 1})
    {
        Panner p;
        p.set(kParamLeftPan, 0.5);
        Window w(p.createView());
        Mouse m{w.frame()};
        if (isFine)
            m.modifiers.add(VSTGUI::ModifierKey::Shift);
        m.down(w.at(kParamLeftPan, 0.5, 0.5));
        const double from = p.get(kParamLeftPan);
        m.move(w.at(kParamLeftPan, 0.6, 0.5));
        m.up(w.at(kParamLeftPan, 0.6, 0.5));
        moved[isFine] = p.get(kParamLeftPan) - from;
    }
    EXPECT_NEAR(moved[0], 0.1, 0.005);
    EXPECT_NEAR(moved[1], 0.01, 0.002);
}

// つかんだだけでは動かず、縦横のドラッグで少しずつ動く
TEST(GuiWindow, ShiftDrag_KnobMovesFinelyWithoutJumping)
{
    for (ParameterID id : {kParamLeftGain, kParamRightDelay, kParamMasterGain})
    {
        Panner p;
        p.set(id, 0.5);
        Window w(p.createView());
        Mouse m{w.frame()};
        m.modifiers.add(VSTGUI::ModifierKey::Shift);
        const CPoint c = w.at(id, 0.1, 0.5);
        m.down(c);
        EXPECT_NEAR(p.get(id), 0.5, 1e-6) << id;
        m.move(c - CPoint(0, 20));
        EXPECT_NEAR(p.get(id), 0.51, 1e-4) << id;
        m.move(c + CPoint(0, 20));
        EXPECT_NEAR(p.get(id), 0.49, 1e-4) << id;
        m.up(c);
        EXPECT_EQ(p.handler.kinds(id), "bpe") << id;
    }
}

// 画面をクリックすると窓がキー入力を受け取る。DAW に向けたキーで値を変えたり、飲み込んだりしない
TEST(GuiWindow, KeysAfterClick_AreLeftToTheHost)
{
    Panner p;
    Window w(p.createView());
    HWND child = GetWindow(w.hwnd, GW_CHILD);
    ASSERT_NE(child, nullptr);
    for (ParameterID id : kAll)
    {
        // 本物のメッセージでクリックする。部品がキーの宛先になるのはこのとき
        const CPoint c = w.at(id, 0.5, 0.5);
        const LPARAM at = MAKELPARAM(static_cast<int>(c.x), static_cast<int>(c.y));
        SendMessageW(child, WM_LBUTTONDOWN, MK_LBUTTON, at);
        SendMessageW(child, WM_LBUTTONUP, 0, at);
        const double clicked = p.get(id);
        p.handler.edits.clear();
        for (WPARAM key : {VK_LEFT, VK_RIGHT, VK_UP, VK_DOWN, VK_RETURN, VK_SPACE, VK_TAB})
        {
            SendMessageW(child, WM_KEYDOWN, key, 1);
            SendMessageW(child, WM_KEYUP, key, 1);
        }
        for (int16 key : {KEY_LEFT, KEY_RIGHT, KEY_UP, KEY_DOWN, KEY_RETURN, KEY_SPACE, KEY_TAB})
        {
            EXPECT_NE(w.view->onKeyDown(0, key, 0), kResultTrue) << id << " " << key;
            EXPECT_NE(w.view->onKeyUp(0, key, 0), kResultTrue) << id << " " << key;
        }
        EXPECT_EQ(p.get(id), clicked) << id;
        EXPECT_TRUE(p.handler.edits.empty()) << id;
    }
}

TEST(GuiWindow, Wheel_MovesOneUnitPerNotch)
{
    struct Row
    {
        ParameterID id;
        double range, step; // 範囲の幅と、1 目盛りで動く量(パン、dB、ms)
    };
    for (const Row& row : {Row{kParamLeftPan, 200, 2}, Row{kParamRightPan, 200, 2}, Row{kParamLeftGain, 66, 1},
                           Row{kParamRightGain, 66, 1}, Row{kParamMasterGain, 66, 1}, Row{kParamLeftDelay, 100, 1},
                           Row{kParamRightDelay, 100, 1}})
    {
        Panner p;
        p.set(row.id, 0.5);
        Window w(p.createView());
        Mouse m{w.frame()};
        const CPoint c = w.at(row.id, 0.5, 0.5);
        const auto moved = [&] { return (p.get(row.id) - 0.5) * row.range; };
        m.wheel(c, 1);
        EXPECT_NEAR(moved(), row.step, 1e-4) << row.id;
        m.wheel(c, -2);
        EXPECT_NEAR(moved(), -row.step, 1e-4) << row.id;
        m.wheel(c, 1);
        EXPECT_NEAR(moved(), 0, 1e-4) << row.id;
        m.modifiers.add(VSTGUI::ModifierKey::Shift);
        m.wheel(c, 1);
        EXPECT_NEAR(moved(), row.step / 10, 1e-4) << row.id;
        runMessages(800);
        EXPECT_EQ(p.handler.kinds(row.id), "bpe") << row.id;
    }
}

// 横のホイールは、パンだけを回した向きに動かす。向きの決まりごと確かめるため、本物の窓のメッセージを送る
TEST(GuiWindow, HorizontalWheel_MovesOnlyPanInItsDirection)
{
    for (ParameterID id : {kParamLeftPan, kParamRightPan, kParamLeftGain, kParamRightGain, kParamMasterGain,
                           kParamLeftDelay, kParamRightDelay})
    {
        const bool isPan = id == kParamLeftPan || id == kParamRightPan;
        Panner p;
        p.set(id, 0.5);
        Window w(p.createView());
        const HWND child = GetWindow(w.hwnd, GW_CHILD);
        ASSERT_NE(child, nullptr);
        const CPoint c = w.at(id, 0.5, 0.5);
        const auto tilt = [&](int notches) { // Windows では正が右
            POINT at{static_cast<LONG>(c.x), static_cast<LONG>(c.y)};
            ClientToScreen(child, &at);
            SendMessageW(child, WM_MOUSEHWHEEL, MAKEWPARAM(0, notches * WHEEL_DELTA), MAKELPARAM(at.x, at.y));
        };
        tilt(1);
        EXPECT_NEAR(p.get(id), isPan ? 0.51 : 0.5, 1e-6) << id;
        tilt(-2);
        EXPECT_NEAR(p.get(id), isPan ? 0.49 : 0.5, 1e-6) << id;
        runMessages(800);
        EXPECT_EQ(p.handler.kinds(id), isPan ? "bpe" : "") << id; // 動かないなら操作とも伝えない
    }
}

TEST(GuiWindow, LinkButton_FastClicksToggleEachTime)
{
    Panner p;
    p.set(kParamLinkGain, 1.0);
    Window w(p.createView());
    Mouse m{w.frame()};
    const CPoint c = w.at(kParamLinkGain, 0.5, 0.5);
    m.down(c);
    m.up(c);
    EXPECT_EQ(p.get(kParamLinkGain), 0.0);
    m.down(c, 2);
    m.up(c);
    EXPECT_EQ(p.get(kParamLinkGain), 1.0);
}

// ホストは Link に途中の値も書ける。0.5 以上が On(ホストの一覧の文字、ゲインの動きと同じ)
TEST(GuiWindow, LinkButton_ShowsWhatLinkDoes)
{
    for (double stored : {0.0, 0.3, 0.5, 0.7, 1.0})
    {
        const bool isOn = stored >= 0.5;
        Panner p;
        p.set(kParamLinkGain, stored);
        Window opened(p.createView()); // 開いた時点の値
        p.set(kParamLinkGain, isOn ? 0.0 : 1.0);
        Window w(p.createView()); // 開いた後に変わった値
        p.set(kParamLinkGain, stored);
        for (Window* window : {&opened, &w})
        {
            auto* button = dynamic_cast<VSTGUI::CTextButton*>(window->control(kParamLinkGain));
            ASSERT_NE(button, nullptr);
            EXPECT_EQ(button->getValue(), isOn ? 1.0f : 0.0f) << stored;
            EXPECT_EQ(button->getTitle().getString(), isOn ? "LINKED" : "UNLINKED") << stored;
        }
        Mouse m{w.frame()};
        m.down(w.at(kParamLinkGain, 0.5, 0.5));
        m.up(w.at(kParamLinkGain, 0.5, 0.5));
        EXPECT_EQ(p.get(kParamLinkGain), isOn ? 0.0 : 1.0) << stored;
        auto* button = dynamic_cast<VSTGUI::CTextButton*>(w.control(kParamLinkGain));
        EXPECT_EQ(button->getTitle().getString(), isOn ? "UNLINKED" : "LINKED") << stored;
    }
}

TEST(GuiWindow, LinkButton_OwnsItsGradientsAlone)
{
    Panner p;
    Window w(p.createView());
    auto* button = dynamic_cast<VSTGUI::CTextButton*>(w.control(kParamLinkGain));
    ASSERT_NE(button, nullptr);
    EXPECT_EQ(button->getGradient()->getNbReference(), 1); // 多いと、閉じても残る
    EXPECT_EQ(button->getGradientHighlighted()->getNbReference(), 1);
}

TEST(GuiWindow, HostChangeDuringDrag_DoesNotMoveTheHeldControl)
{
    Panner p;
    Window w(p.createView());
    Mouse m{w.frame()};
    m.down(w.at(kParamLeftPan, 0.5, 0.5));
    const float held = w.control(kParamLeftPan)->getValueNormalized();
    p.set(kParamLeftPan, 0.9);
    EXPECT_EQ(w.control(kParamLeftPan)->getValueNormalized(), held);
    m.up(w.at(kParamLeftPan, 0.5, 0.5));
    EXPECT_NEAR(w.control(kParamLeftPan)->getValueNormalized(), p.get(kParamLeftPan), 1e-6);
}

TEST(GuiWindow, TwoWindowsOfOneInstance_ShowTheSame)
{
    Panner p;
    Window a(p.createView());
    {
        Window b(p.createView());
        Mouse m{a.frame()};
        m.down(a.at(kParamRightPan, 0.5, 0.5));
        m.up(a.at(kParamRightPan, 0.5, 0.5));
        EXPECT_NEAR(b.control(kParamRightPan)->getValueNormalized(), p.get(kParamRightPan), 1e-6);
    }
    p.set(kParamRightPan, 0.1); // 閉じた画面には触らない
    EXPECT_NEAR(a.control(kParamRightPan)->getValueNormalized(), 0.1, 1e-6);
}

TEST(GuiWindow, ClosingDuringDrag_EndsTheEdit)
{
    Panner p;
    p.set(kParamLinkGain, 1.0);
    {
        Window w(p.createView());
        Mouse m{w.frame()};
        m.down(w.at(kParamLeftGain, 0.1, 0.5));
        m.move(w.at(kParamLeftGain, 0.5, 0.1));
    }
    EXPECT_EQ(p.handler.kinds(kParamLeftGain), "bpe");
    EXPECT_EQ(p.handler.kinds(kParamRightGain), "bpe");
    p.set(kParamLeftGain, 0.1); // 閉じた後の変更で落ちない
}

// ホスト側の一覧やオートメーションに出る文字
TEST(GuiWindow, HostSeesRealValues)
{
    Panner p;
    const auto text = [&](ParameterID id, double v) {
        Vst::String128 s{};
        EXPECT_EQ(p.controller->getParamStringByValue(id, v, s), kResultTrue);
        return Vst::StringConvert::convert(s);
    };
    EXPECT_EQ(text(kParamLeftPan, 0.0), "L100");
    EXPECT_EQ(text(kParamMasterGain, 0.0), "-\xE2\x88\x9E dB");
    EXPECT_EQ(text(kParamMasterGain, 1.0), "+6.0 dB");
    EXPECT_EQ(text(kParamRightDelay, 0.105), "10.5 ms");
    EXPECT_EQ(text(kParamLinkGain, 1.0), "On");
    EXPECT_NEAR(p.controller->normalizedParamToPlain(kParamLeftDelay, 0.5), 50.0, 1e-6);
    EXPECT_NEAR(p.controller->plainParamToNormalized(kParamLeftGain, -60.0), 0.0, 1e-6);
    Vst::ParamValue v = -1;
    std::u16string in = u"R50";
    EXPECT_EQ(p.controller->getParamValueByString(kParamLeftPan, in.data(), v), kResultTrue);
    EXPECT_NEAR(v, 0.75, 1e-6);
}

// 公開したら変えられない、ホストから見えるパラメータの一覧(REQUIREMENTS の表)
TEST(GuiWindow, ParameterTableIsFixed)
{
    struct Row
    {
        ParameterID id;
        const char* title;
        int32 steps;
        double min, max, initial;
    };
    const Row rows[] = {
        {kParamLeftPan, "Left Pan", 0, -100, 100, -100}, {kParamLeftGain, "Left Gain", 0, -60, 6, 0},
        {kParamLeftDelay, "Left Delay", 0, 0, 100, 0},   {kParamRightPan, "Right Pan", 0, -100, 100, 100},
        {kParamRightGain, "Right Gain", 0, -60, 6, 0},   {kParamRightDelay, "Right Delay", 0, 0, 100, 0},
        {kParamMasterGain, "Master Gain", 0, -60, 6, 0}, {kParamLinkGain, "Link L/R Gain", 1, 0, 1, 0},
    };
    Panner p;
    ASSERT_EQ(p.controller->getParameterCount(), 8);
    for (int32 i = 0; i < 8; ++i)
    {
        const Row& row = rows[i];
        Vst::ParameterInfo info{};
        ASSERT_EQ(p.controller->getParameterInfo(i, info), kResultTrue);
        EXPECT_EQ(info.id, static_cast<Vst::ParamID>(i));
        EXPECT_EQ(info.id, static_cast<Vst::ParamID>(row.id));
        EXPECT_EQ(Vst::StringConvert::convert(info.title), row.title);
        EXPECT_EQ(info.stepCount, row.steps) << row.title;
        EXPECT_EQ(info.flags, Vst::ParameterInfo::kCanAutomate) << row.title;
        const auto plain = [&](double v) { return p.controller->normalizedParamToPlain(info.id, v); };
        EXPECT_NEAR(plain(0.0), row.min, 1e-9) << row.title;
        EXPECT_NEAR(plain(1.0), row.max, 1e-9) << row.title;
        EXPECT_NEAR(plain(info.defaultNormalizedValue), row.initial, 1e-4) << row.title;
        EXPECT_NEAR(p.controller->plainParamToNormalized(info.id, row.min), 0.0, 1e-9) << row.title;
        EXPECT_NEAR(p.controller->plainParamToNormalized(info.id, row.max), 1.0, 1e-9) << row.title;
    }
}

TEST(Bundle, UidsAreFixedForever)
{
    EXPECT_TRUE(ProcessorUID == FUID(0x938AF1E8, 0xF1A697D3, 0x75ABA1C4, 0x64ACA00C));
    EXPECT_TRUE(ControllerUID == FUID(0x30235C79, 0xC0AA649F, 0xBD618727, 0x8493ACE0));
}

// できあがったバンドルを、ホストと同じ手順で読み込む
TEST(Bundle, LoadsAndOpensRepeatedly)
{
    std::string error;
    const auto module = VST3::Hosting::Module::create(PANNER_BUNDLE, error);
    ASSERT_TRUE(module) << error;
    const auto& factory = module->getFactory();
    EXPECT_EQ(factory.info().vendor(), "Hal@shurabaP");
    EXPECT_EQ(factory.info().url(), "https://github.com/haruneko/SimplePanner");
    EXPECT_EQ(factory.info().email(), "");
    ASSERT_EQ(factory.classInfos().size(), 2u);
    for (const auto& info : factory.classInfos())
        EXPECT_EQ(info.version(), PANNER_VERSION) << info.name();
    Vst::HostApplication host;
    auto component = factory.createInstance<Vst::IComponent>(VST3::UID::fromTUID(ProcessorUID.toTUID()));
    ASSERT_TRUE(component);
    ASSERT_EQ(component->initialize(&host), kResultOk);
    TUID id;
    ASSERT_EQ(component->getControllerClassId(id), kResultOk);
    auto controller = factory.createInstance<Vst::IEditController>(VST3::UID::fromTUID(id));
    ASSERT_TRUE(controller);
    ASSERT_EQ(controller->initialize(&host), kResultOk);
    for (int i = 0; i < 10; ++i)
        Window w(controller->createView(Vst::ViewType::kEditor));
    controller->terminate();
    component->terminate();
}

// PANNER_GUI_SHOTS にフォルダーを渡したときだけ、README 用の PNG を書く
TEST(GuiWindow, Screenshot)
{
    char* folder = nullptr;
    size_t length = 0;
    _dupenv_s(&folder, &length, "PANNER_GUI_SHOTS");
    const std::unique_ptr<char, decltype(&std::free)> guard(folder, &std::free);
    if (!folder)
        GTEST_SKIP() << "PANNER_GUI_SHOTS が無い";
    Panner p;
    p.set(kParamLeftPan, panToNormalized(-60.0f));
    p.set(kParamRightPan, panToNormalized(60.0f));
    p.set(kParamRightDelay, delayMsToNormalized(15.0f));
    p.set(kParamLeftGain, dbToNormalized(-3.0f));
    p.set(kParamRightGain, dbToNormalized(-3.0f));
    p.set(kParamLinkGain, 1.0);
    Window w(p.createView());
    VSTGUI::CFrame& frame = w.frame();
    const auto bitmap = VSTGUI::renderBitmapOffscreen(CPoint(600, 400), 2.0, [&](VSTGUI::CDrawContext& c) {
        frame.drawRect(&c, CRect(0, 0, 600, 400));
    });
    ASSERT_TRUE(bitmap);
    const auto png = VSTGUI::getPlatformFactory().createBitmapMemoryPNGRepresentation(bitmap->getPlatformBitmap());
    std::ofstream(std::string(folder) + "/screen.png", std::ios::binary)
        .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
}
