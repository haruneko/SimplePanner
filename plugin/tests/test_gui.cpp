#define NOMINMAX
#include <windows.h>
#include <imm.h>

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstdlib>
#include <cstring>
#include <fstream>
#include <functional>
#include <map>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "doctest.h"
#include "gui/layout_generated.h"
#include "gui/views.h"
#include "ids.h"
#include "plugin.h"
#include "pluginterfaces/gui/iplugviewcontentscalesupport.h"
#include "pluginterfaces/vst/ivstcontextmenu.h"
#include "public.sdk/source/vst/hosting/hostclasses.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "vstgui/lib/cbitmap.h"
#include "vstgui/lib/cframe.h"
#include "vstgui/lib/coffscreencontext.h"
#include "vstgui/lib/controls/ctextedit.h"
#include "vstgui/lib/events.h"
#include "vstgui/lib/platform/platformfactory.h"
#include "vstgui/plugin-bindings/vst3editor.h"

namespace vst = Steinberg::Vst;
namespace layout = spn::gui::layout;
using spn::ParamId;
using Steinberg::int32;
using Steinberg::IPlugView;
using Steinberg::IPtr;
using Steinberg::kResultOk;
using Steinberg::kResultTrue;
using Steinberg::owned;
using Steinberg::tresult;
using Steinberg::TUID;
using Steinberg::uint32;
using VSTGUI::CPoint;
using VSTGUI::CRect;

namespace {

vst::ParamID tag(ParamId id) { return static_cast<vst::ParamID>(id); }
double norm(ParamId id, double plain) { return spn::plainToNormalized(id, plain); }

// ホストへの通知の記録。
struct Edit {
    char kind;  // b = 開始、p = 変更、e = 終了
    vst::ParamID id;
    double value;
};

struct Handler : vst::IComponentHandler, vst::IComponentHandler3 {
    std::vector<Edit> edits;
    int menus = 0;  // ホストのメニューを求められた回数
    virtual ~Handler() = default;
    tresult PLUGIN_API beginEdit(vst::ParamID id) override {
        edits.push_back({'b', id, 0});
        return kResultOk;
    }
    tresult PLUGIN_API performEdit(vst::ParamID id, vst::ParamValue v) override {
        edits.push_back({'p', id, v});
        return kResultOk;
    }
    tresult PLUGIN_API endEdit(vst::ParamID id) override {
        edits.push_back({'e', id, 0});
        return kResultOk;
    }
    tresult PLUGIN_API restartComponent(int32) override { return kResultOk; }
    vst::IContextMenu* PLUGIN_API createContextMenu(IPlugView*, const vst::ParamID*) override {
        ++menus;
        return nullptr;
    }
    tresult PLUGIN_API queryInterface(const TUID iid, void** obj) override {
        QUERY_INTERFACE(iid, obj, vst::IComponentHandler3::iid, vst::IComponentHandler3)
        *obj = nullptr;
        return Steinberg::kNoInterface;
    }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }

    // 種類だけを並べた文字列。続く変更は 1 つにまとめる。id 以外の通知があれば ? を入れる。
    std::string kinds(ParamId id) const {
        std::string s;
        for (const Edit& e : edits) {
            if (e.id != tag(id)) s += '?';
            else if (e.kind != 'p' || s.empty() || s.back() != 'p') s += e.kind;
        }
        return s;
    }
};

// 見えない親の窓と、そこに開いた画面。
struct Window : Steinberg::IPlugFrame {
    static constexpr int kFar = -30000;  // 表示しても見えない所
    bool isLate = false;  // resizeView を受けるだけで、窓は後から変えるホストの真似
    HWND hwnd = CreateWindowExW(WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE, L"STATIC", L"", WS_POPUP, kFar, kFar,
                                600, 368, nullptr, nullptr, GetModuleHandleW(nullptr), nullptr);
    IPtr<IPlugView> view;

    explicit Window(IPlugView* v, double scale = 0) : view(owned(v)) {
        REQUIRE((hwnd != nullptr));
        REQUIRE(view);
        view->setFrame(this);
        if (scale > 0) setScale(scale);
        REQUIRE(view->attached(hwnd, Steinberg::kPlatformTypeHWND) == kResultTrue);
    }
    virtual ~Window() { close(); }
    void close() {
        if (!view) return;
        view->setFrame(nullptr);
        CHECK(view->removed() == kResultTrue);
        view = nullptr;
        DestroyWindow(hwnd);
    }
    void setScale(double scale) {
        Steinberg::FUnknownPtr<Steinberg::IPlugViewContentScaleSupport> support(view);
        REQUIRE(support);
        CHECK(support->setContentScaleFactor(static_cast<float>(scale)) == kResultTrue);
    }
    // VSTGUI の窓。OS からのメッセージはここに来る。
    HWND child() const { return GetWindow(hwnd, GW_CHILD); }
    // 描き直しの印は、表示している窓にしか付かない。
    void show() {
        ShowWindow(hwnd, SW_SHOWNOACTIVATE);
        UpdateWindow(child());
        REQUIRE(IsWindowVisible(child()));
    }
    void resize(int width, int height) {
        SetWindowPos(hwnd, nullptr, 0, 0, width, height, SWP_NOMOVE | SWP_NOZORDER | SWP_NOACTIVATE);
    }
    std::pair<int, int> size() const {
        Steinberg::ViewRect r;
        REQUIRE(view->getSize(&r) == kResultTrue);
        return {r.getWidth(), r.getHeight()};
    }
    VSTGUI::CFrame& frame() const {
        auto* editor = dynamic_cast<VSTGUI::VST3Editor*>(view.get());
        REQUIRE((editor != nullptr));
        REQUIRE((editor->getFrame() != nullptr));
        return *editor->getFrame();
    }

    tresult PLUGIN_API resizeView(IPlugView* v, Steinberg::ViewRect* r) override {
        if (isLate) return kResultTrue;
        resize(r->getWidth(), r->getHeight());
        return v->onSize(r);
    }
    tresult PLUGIN_API queryInterface(const TUID, void**) override { return Steinberg::kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
};

struct Owner {
    Handler handler;
    IPtr<spn::Plugin> plugin = owned(new spn::Plugin);
    Owner() {
        REQUIRE(plugin->initialize(nullptr) == kResultOk);
        plugin->setComponentHandler(&handler);
    }
    ~Owner() {
        plugin->setComponentHandler(nullptr);
        plugin->terminate();
        CHECK(plugin->addRef() == 2);  // 画面が参照を残していない
        plugin->release();
    }
    IPlugView* createView() { return plugin->createView(vst::ViewType::kEditor); }
    double get(ParamId id) { return plugin->getParamNormalized(tag(id)); }
    double plain(ParamId id) { return spn::normalizedToPlain(id, get(id)); }
    std::string text(ParamId id) { return spn::plainToText(id, plain(id)); }
    void set(ParamId id, double plain) { plugin->setParamNormalized(tag(id), norm(id, plain)); }
};

VSTGUI::CControl& control(const Window& w, ParamId id) {
    VSTGUI::CControl* found = nullptr;
    auto* root = w.frame().getView(0)->asViewContainer();
    REQUIRE((root != nullptr));
    root->forEachChild([&](VSTGUI::CView* v) {
        auto* c = dynamic_cast<VSTGUI::CControl*>(v);
        if (c && c->getTag() == static_cast<int32>(tag(id))) {
            CHECK((found == nullptr));
            found = c;
        }
    });
    REQUIRE((found != nullptr));
    return *found;
}

// 絵の原本での位置(拡大前の座標)。
CPoint center(ParamId id) {
    const int p = static_cast<int>(id);
    const auto of = [](const auto& i) { return CPoint(i.x + i.w / 2, i.y + i.h / 2); };
    for (const auto& i : layout::kKnob) if (i.param == p) return of(i);
    for (const auto& i : layout::kPan) if (i.param == p) return of(i);
    FAIL("部品が無い");
    return {};
}

// OS が持つ、左右のボタンの状態を作る。
void setButtons(bool isLeftDown, bool isRightDown) {
    // OS が本物の状態を後から書き戻すことがあるので、読んで合うまで書き直す。
    for (int i = 0; i < 100; ++i) {
        BYTE keys[256];
        GetKeyboardState(keys);
        keys[VK_LBUTTON] = isLeftDown ? 0x80 : 0;
        keys[VK_RBUTTON] = isRightDown ? 0x80 : 0;
        SetKeyboardState(keys);
        if ((GetKeyState(VK_LBUTTON) < 0) == isLeftDown && (GetKeyState(VK_RBUTTON) < 0) == isRightDown) return;
    }
    FAIL("ボタンの状態を作れない");
}

struct Mouse {
    VSTGUI::CFrame& frame;
    double scale = 1.0;
    VSTGUI::Modifiers modifiers{};

    template <class E>
    void send(E& e, CPoint at) {
        e.mousePosition = CPoint(at.x * scale, at.y * scale);
        e.modifiers = modifiers;
        frame.dispatchEvent(e);
    }
    bool down(CPoint at, uint32_t clicks = 1, VSTGUI::MouseButton b = VSTGUI::MouseButton::Left) {
        VSTGUI::MouseDownEvent e({}, b);
        e.clickCount = clicks;
        send(e, at);
        return e.consumed;
    }
    void move(CPoint at, VSTGUI::MouseButton b = VSTGUI::MouseButton::Left) {
        VSTGUI::MouseMoveEvent e({}, b);
        send(e, at);
    }
    void up(CPoint at) {
        setButtons(false, false);  // editor は、左が離れたかを OS に聞く。人が本物の左を押していても離れたことにする
        VSTGUI::MouseUpEvent e({}, VSTGUI::MouseButton::Left);
        send(e, at);
    }
    void wheel(CPoint at, double y, double x = 0) {
        VSTGUI::MouseWheelEvent e;
        e.deltaY = y;
        e.deltaX = x;
        send(e, at);
    }
    void shift(bool isDown) {
        if (isDown) modifiers.add(VSTGUI::ModifierKey::Shift);
        else modifiers.remove(VSTGUI::ModifierKey::Shift);
    }
};

// 溜まった遅延更新とタイマーを流す。
void pump(int ms) {
    const ULONGLONG until = GetTickCount64() + static_cast<ULONGLONG>(ms);
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, 0, 0, PM_REMOVE)) {
            TranslateMessage(&msg);
            DispatchMessageW(&msg);
        }
        Sleep(5);
    } while (GetTickCount64() < until);
}

// 捕まえ直しはタイマーの後に起きる。混んだ機械では遅れるので、決まった時間ではなく起きるまで待つ。
bool isCapturedSoon(HWND window) {
    for (const ULONGLONG until = GetTickCount64() + 2000; GetCapture() != window && GetTickCount64() < until;) pump(0);
    return GetCapture() == window;
}

struct Picture {
    VSTGUI::SharedPointer<VSTGUI::CBitmap> bitmap;
    std::vector<uint32_t> pixels;
    int width = 0;

    uint32_t at(double x, double y, double scale = 1) const {
        const auto index = static_cast<std::size_t>(static_cast<int>(y * scale) * width +
                                                    static_cast<int>(x * scale));
        return pixels.at(index);
    }
    void save(const std::string& path) const {
        const auto png = VSTGUI::getPlatformFactory().createBitmapMemoryPNGRepresentation(
            bitmap->getPlatformBitmap());
        std::ofstream(path, std::ios::binary)
            .write(reinterpret_cast<const char*>(png.data()), static_cast<std::streamsize>(png.size()));
    }
};

uint32_t rgb(layout::Color c) {
    return (static_cast<uint32_t>(c.r) << 16) | (static_cast<uint32_t>(c.g) << 8) | c.b;
}

Picture paint(CPoint size, const std::function<void(VSTGUI::CDrawContext&)>& draw) {
    Picture p;
    p.bitmap = VSTGUI::renderBitmapOffscreen(size, 1.0, draw);
    REQUIRE((p.bitmap != nullptr));
    auto access = VSTGUI::owned(VSTGUI::CBitmapPixelAccess::create(p.bitmap, false));
    REQUIRE((access != nullptr));
    p.width = static_cast<int>(access->getBitmapWidth());
    bool isOpaque = true;
    for (uint32_t y = 0; y < access->getBitmapHeight(); ++y) {
        for (uint32_t x = 0; x < access->getBitmapWidth(); ++x) {
            VSTGUI::CColor c;
            access->setPosition(x, y);
            access->getColor(c);
            isOpaque = isOpaque && c.alpha == 255;
            p.pixels.push_back(rgb({c.red, c.green, c.blue}));
        }
    }
    CHECK(isOpaque);  // 塗り残しが無い
    return p;
}

Picture screenshot(const Window& w) {
    VSTGUI::CFrame& frame = w.frame();
    const CRect all(CPoint(0, 0), frame.getViewSize().getSize());
    return paint(all.getSize(), [&](VSTGUI::CDrawContext& c) { frame.drawRect(&c, all); });
}

// 比較画像の 2 つ目の状態。mock.html の撮影と同じ値。
using State = std::map<ParamId, double>;
const State kMoved{{ParamId::LGain, -6}, {ParamId::LPan, -30}, {ParamId::LDelay, 12.5},
                   {ParamId::RGain, -60}, {ParamId::RPan, 0}, {ParamId::RDelay, 37}};

void setAll(Owner& o, const State& state) {
    for (const auto& [id, plain] : state) o.set(id, plain);
}

std::size_t differences(const Picture& a, const Picture& b) {
    REQUIRE(a.pixels.size() == b.pixels.size());
    std::size_t n = 0;
    for (std::size_t i = 0; i < a.pixels.size(); ++i) n += a.pixels[i] != b.pixels[i];
    return n;
}

// VSTGUI は、キーボードの本物の Shift を見る。テスト中に人が押していたら、離すまで待つ。
void waitForShiftRelease() {
    for (int i = 0; i < 1000 && GetAsyncKeyState(VK_SHIFT) < 0; ++i) Sleep(5);
}

// OS からのマウスのメッセージ。どのボタンが押されているかも、OS と同じように持つ。
struct RawMouse {
    HWND hwnd;
    double scale = 1.0;
    WPARAM held = 0;

    ~RawMouse() {
        held = 0;
        sync();
    }
    void sync() const { setButtons((held & MK_LBUTTON) != 0, (held & MK_RBUTTON) != 0); }
    void send(UINT message, CPoint at) const {
        sync();
        SendMessageW(hwnd, message, held, MAKELPARAM(static_cast<int>(at.x * scale), static_cast<int>(at.y * scale)));
    }
    void move(CPoint at) const { send(WM_MOUSEMOVE, at); }
    // 親指で押す、戻る / 進むのボタン。
    void side(UINT message, CPoint at) const {
        sync();
        const WPARAM state = message == WM_XBUTTONDOWN ? held | MK_XBUTTON1 : held;
        SendMessageW(hwnd, message, MAKEWPARAM(state, XBUTTON1),
                     MAKELPARAM(static_cast<int>(at.x * scale), static_cast<int>(at.y * scale)));
    }
    void press(WPARAM button, CPoint at) {
        held |= button;
        send(button == MK_LBUTTON ? WM_LBUTTONDOWN : button == MK_RBUTTON ? WM_RBUTTONDOWN : WM_MBUTTONDOWN, at);
    }
    void release(WPARAM button, CPoint at) {
        held &= ~button;
        send(button == MK_LBUTTON ? WM_LBUTTONUP : button == MK_RBUTTON ? WM_RBUTTONUP : WM_MBUTTONUP, at);
    }
    void wheel(UINT message, int amount, CPoint at) const {
        POINT p{static_cast<int>(at.x * scale), static_cast<int>(at.y * scale)};
        ClientToScreen(hwnd, &p);
        waitForShiftRelease();
        SendMessageW(hwnd, message, MAKEWPARAM(held, amount), MAKELPARAM(p.x, p.y));
    }
};

// 窓に、描き直しの印が付いている範囲。
CRect dirtyArea(const Window& w) {
    RECT r{};
    GetUpdateRect(w.child(), &r, FALSE);
    return CRect(r.left, r.top, r.right, r.bottom);
}
bool isAllDirty(const Window& w) {
    return dirtyArea(w) == CRect(CPoint(0, 0), CPoint(w.size().first, w.size().second));
}

// 描かずにタイマーだけを進め、その間に全体の描き直しが求められた回数を返す。
int countRedraws(const Window& w, int ms) {
    int count = 0;
    const ULONGLONG until = GetTickCount64() + static_cast<ULONGLONG>(ms);
    do {
        MSG msg;
        while (PeekMessageW(&msg, nullptr, WM_TIMER, WM_TIMER, PM_REMOVE)) {
            DispatchMessageW(&msg);
            if (isAllDirty(w)) ++count;
            ValidateRect(w.child(), nullptr);
        }
        Sleep(2);
    } while (GetTickCount64() < until);
    return count;
}

const CPoint kNowhere(300, 62);  // 部品の無い所

}  // namespace

TEST_CASE("画面: 開くと原本の大きさで、6 個の部品がパラメータに結び付く") {
    Owner s;
    CHECK((s.plugin->createView("other") == nullptr));
    setAll(s, kMoved);
    Window w(s.createView());
    CHECK(w.size() == std::pair<int, int>(600, 368));
    int parts = 0;
    w.frame().getView(0)->asViewContainer()->forEachChild(
        [&](VSTGUI::CView* v) { parts += dynamic_cast<spn::gui::PartView*>(v) != nullptr; });
    CHECK(parts == 6);
    for (const auto& [id, plain] : kMoved) {
        CAPTURE(tag(id));
        CHECK(control(w, id).getValueNormalized() == doctest::Approx(norm(id, plain)));
    }
    pump(60);
    CHECK(s.handler.edits.empty());  // 開いただけでは何も書き込まない
}

TEST_CASE("画面: ホストが問い合わせた位置のパラメータを答える。名前と値の表示も部品のうち") {
    Owner s;
    Window w(s.createView());
    Steinberg::FUnknownPtr<vst::IParameterFinder> finder(w.view);
    REQUIRE(finder);
    vst::ParamID found = 0;
    for (const auto& i : layout::kEntryRect) {
        CAPTURE(i.param);
        const CPoint c = center(static_cast<ParamId>(i.param));
        for (const CPoint& at : {c, CPoint(i.x + i.w / 2, i.y - 8), CPoint(i.x + i.w / 2, i.y + i.h - 2)}) {
            CHECK(finder->findParameter(static_cast<int32>(at.x), static_cast<int32>(at.y), found) == kResultTrue);
            CHECK(found == static_cast<vst::ParamID>(i.param));
        }
    }
    CHECK(finder->findParameter(static_cast<int32>(kNowhere.x), static_cast<int32>(kNowhere.y), found) != kResultTrue);
}

TEST_CASE("つまみ: 縦ドラッグと Shift で変わり、開始・変更・終了が伝わる") {
    Owner s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::LDelay);
    CHECK(m.down(c));
    CHECK(s.handler.edits.empty());
    m.move(c - CPoint(0, 50));
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(12.5));
    m.shift(true);
    m.move(c - CPoint(0, 50));  // 押した瞬間には動かない
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(12.5));
    m.move(c - CPoint(0, 90));
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(13.5));
    m.move(c + CPoint(30, -80));  // 横の動きは関係ない
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(13.25));
    m.shift(false);
    m.move(c + CPoint(30, -80));  // 離した瞬間にも動かない
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(13.25));
    m.up(c);
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
    CHECK(s.handler.edits[s.handler.edits.size() - 2].value == s.get(ParamId::LDelay));
    m.move(c - CPoint(0, 200));  // 離した後は動かない
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(13.25));
}

TEST_CASE("Pan: つまみが指と同じだけ動き、段の値だけを送る") {
    Owner s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const auto& i = layout::kPan[0];
    const CPoint at(i.x + i.thumb / 2, i.y + i.h / 2);
    m.down(at);
    for (int x = 1; x <= 108; ++x) m.move(at + CPoint(x, 0));  // 動ける幅 216 px の半分
    CHECK(s.plain(ParamId::LPan) == 0.0);
    m.move(at + CPoint(108 + 54, 40));  // 縦の動きは関係ない
    CHECK(s.plain(ParamId::LPan) == 50.0);
    m.shift(true);
    m.move(at + CPoint(108 + 54 + 54, 40));
    CHECK(s.plain(ParamId::LPan) == 55.0);
    m.up(at);
    CHECK(s.handler.kinds(ParamId::LPan) == "bpe");
    for (const Edit& e : s.handler.edits)
        if (e.kind == 'p') CHECK(e.value * 200 == doctest::Approx(std::round(e.value * 200)).epsilon(1e-6));
}

TEST_CASE("押して離すだけでは、値も通知も動かない。Pan の溝を押しても飛ばない") {
    Owner s;
    setAll(s, kMoved);
    Window w(s.createView());
    Mouse m{w.frame()};
    for (const auto& [id, plain] : kMoved) {
        for (double dx : {-20.0, 0.0, 20.0}) {
            const CPoint at = center(id) + CPoint(dx, 5);
            CHECK(m.down(at));
            m.move(at);
            m.up(at);
        }
        CHECK(s.plain(id) == doctest::Approx(plain));
    }
    CHECK(s.handler.edits.empty());
}

TEST_CASE("Ctrl や Alt を押しながらでも、押しただけでは変わらず、ドラッグは普通に効く") {
    using VSTGUI::ModifierKey;
    for (const ModifierKey key : {ModifierKey::Control, ModifierKey::Alt, ModifierKey::Super}) {
        CAPTURE(static_cast<int>(key));
        Owner s;
        setAll(s, kMoved);
        Window w(s.createView());
        Mouse m{w.frame()};
        m.modifiers.add(key);
        for (const auto& [id, plain] : kMoved) {
            CAPTURE(static_cast<int>(id));
            const CPoint at = center(id);
            CHECK(m.down(at));
            m.up(at);
            CHECK(s.plain(id) == doctest::Approx(plain));
        }
        CHECK(s.handler.edits.empty());
        const CPoint c = center(ParamId::RDelay);
        m.down(c);
        m.move(c + CPoint(0, 40));
        m.up(c);
        CHECK(s.plain(ParamId::RDelay) == doctest::Approx(27.0));
        CHECK(s.handler.kinds(ParamId::RDelay) == "bpe");
    }
}

TEST_CASE("Pan: 1 段に満たない動きでは、どの段から始めても何も伝えない") {
    Owner s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::LPan);
    for (int pan = -100; pan <= 100; ++pan) {
        s.set(ParamId::LPan, pan);
        m.down(c);
        m.move(c + CPoint(.3, 0));
        m.up(c);
    }
    CHECK(s.handler.edits.empty());
    // 自分で動かした後の段からでも同じ
    m.down(c);
    for (int x = 0; x >= -216; --x) {
        m.move(c + CPoint(x, 0));
        const std::size_t before = s.handler.edits.size();
        m.move(c + CPoint(x, 5));
        CHECK(s.handler.edits.size() == before);
    }
    m.up(c);
}

TEST_CASE("端より先まで引いた分を覚え、同じだけ戻すまで値が動かない") {
    Owner s;
    Window w(s.createView());
    Mouse m{w.frame()};
    SUBCASE("Pan") {
        s.set(ParamId::LPan, 50);
        const CPoint c = center(ParamId::LPan);
        m.down(c);
        m.move(c + CPoint(54 + 100, 0));
        CHECK(s.plain(ParamId::LPan) == 100.0);
        m.move(c + CPoint(54, 0));
        CHECK(s.plain(ParamId::LPan) == 100.0);
        m.move(c);
        CHECK(s.plain(ParamId::LPan) == 50.0);
    }
    SUBCASE("つまみの下の端") {
        s.set(ParamId::RDelay, 10);
        const CPoint c = center(ParamId::RDelay);
        m.down(c);
        m.move(c + CPoint(0, 300));
        CHECK(s.plain(ParamId::RDelay) == 0.0);
        m.move(c + CPoint(0, 41));  // 10 ms は 40 px
        CHECK(s.plain(ParamId::RDelay) == 0.0);
        m.move(c);
        CHECK(s.plain(ParamId::RDelay) == doctest::Approx(10.0));
    }
    SUBCASE("Shift を押したままでも、端より先は普通の量。範囲に戻ったら 1/10") {
        s.set(ParamId::RDelay, 50);
        const CPoint c = center(ParamId::RDelay);
        m.shift(true);
        m.down(c);
        m.move(c - CPoint(0, 50));
        m.move(c);
        CHECK(s.plain(ParamId::RDelay) == 50.0);
        m.move(c + CPoint(0, 40));
        CHECK(s.plain(ParamId::RDelay) == doctest::Approx(49.0));
        m.move(c - CPoint(0, 50));  // 1 回で端を越える
        m.move(c + CPoint(0, 40));  // 1 回で範囲へ戻る
        CHECK(s.plain(ParamId::RDelay) == doctest::Approx(49.0));
    }
    SUBCASE("Shift を途中で押しても離しても、同じ px で端に戻る") {
        s.set(ParamId::LDelay, 50);
        const CPoint c = center(ParamId::LDelay);
        for (bool isFirst : {true, false}) {
            m.shift(isFirst);
            m.down(c);
            m.move(c - CPoint(0, 50));
            m.shift(!isFirst);
            m.move(c);
            CHECK(s.plain(ParamId::LDelay) == 50.0);
            m.shift(false);
            m.move(c + CPoint(0, 20));
            CHECK(s.plain(ParamId::LDelay) == doctest::Approx(45.0));
            m.move(c);
            m.up(c);
        }
    }
}

TEST_CASE("ボタンの離れを見逃しても、次の動きか次の押下で終わる") {
    Owner s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::LDelay);
    m.down(c);
    m.move(c - CPoint(0, 100));
    m.move(c, VSTGUI::MouseButton::None);
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(25.0));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
    m.down(c);
    m.move(c - CPoint(0, 20));
    m.down(c);
    m.move(c - CPoint(0, 20));
    m.up(c);
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(35.0));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpebpebpe");
}

TEST_CASE("ダブルクリックで、6 つとも初期値に戻る") {
    Owner s;
    setAll(s, State{{ParamId::LGain, -6}, {ParamId::LPan, 30}, {ParamId::LDelay, 9},
                   {ParamId::RGain, 3}, {ParamId::RPan, 0}, {ParamId::RDelay, 50}});
    Window w(s.createView());
    Mouse m{w.frame()};
    for (const auto& p : spn::paramTable()) {
        CAPTURE(p.name);
        s.handler.edits.clear();
        m.down(center(p.id));
        m.up(center(p.id));
        CHECK(m.down(center(p.id), 2));
        m.move(center(p.id) + CPoint(20, 20));  // 2 回目を押したまま動かしても、初期値のまま
        m.up(center(p.id));
        CHECK(s.plain(p.id) == doctest::Approx(p.defaultPlain).epsilon(1e-6));
        CHECK(s.text(p.id) == spn::plainToText(p.id, p.defaultPlain));
        CHECK(s.handler.kinds(p.id) == "bpe");
    }
}

TEST_CASE("ホイール: 1 刻みの量。しばらくすると操作が終わる") {
    struct Row {
        ParamId id;
        double start, normal, fine;
    };
    Owner s;
    Window w(s.createView());
    for (const Row& r : {Row{ParamId::LGain, -10, .5, .1}, Row{ParamId::LPan, 0, 5, 1}, Row{ParamId::LDelay, 20, 1, .1},
                         Row{ParamId::RGain, -10, .5, .1}, Row{ParamId::RPan, 0, 5, 1}, Row{ParamId::RDelay, 20, 1, .1}}) {
        CAPTURE(tag(r.id));
        Mouse m{w.frame()};
        s.set(r.id, r.start);
        s.handler.edits.clear();
        const auto moved = [&] { return s.plain(r.id) - r.start; };
        const auto about = [](double v) { return doctest::Approx(v).epsilon(1e-4); };
        m.wheel(center(r.id), 1);
        CHECK(moved() == about(r.normal));
        m.wheel(center(r.id), -2);
        CHECK(moved() == about(-r.normal));
        m.wheel(center(r.id), 1);
        m.shift(true);
        m.wheel(center(r.id), 1);
        CHECK(moved() == about(r.fine));
        m.shift(false);
        m.wheel(center(r.id), 0, 1);  // 横は右へ回すと増える
        CHECK(moved() == about(r.fine + r.normal));
        m.wheel(center(r.id), 0, -1);
        CHECK(moved() == about(r.fine));
        CHECK(s.handler.kinds(r.id) == "bp");
        pump(700);
        CHECK(s.handler.kinds(r.id) == "bpe");
    }
}

TEST_CASE("ホイール: 音量の下の端から 1 刻み、端では何も伝えない") {
    Owner s;
    s.set(ParamId::LGain, -60);
    Window w(s.createView());
    Mouse m{w.frame()};
    m.wheel(center(ParamId::LGain), -1);
    CHECK(s.handler.edits.empty());
    m.wheel(center(ParamId::LGain), 1);
    CHECK(s.text(ParamId::LGain) == "-59.5 dB");
}

TEST_CASE("ホイール: どの値から回しても、画面の数字が 1 刻みずつ動き、下げ切れば端の値になる") {
    Owner s;
    Window w(s.createView());
    Mouse m{w.frame()};
    // 小数 2 桁目のある値(ドラッグやオートメーションの後)からも
    for (double off : {0.0, 0.02, -0.02}) {
        for (bool isFine : {false, true}) {
            m.shift(isFine);
            const int gainStep = isFine ? 1 : 5, delayStep = isFine ? 1 : 10;  // 0.1 の何個ぶんか
            for (int start = -595; start < 60; start += 5) {
                CAPTURE(start);
                CAPTURE(off);
                CAPTURE(isFine);
                s.set(ParamId::LGain, start / 10.0 + off);
                for (int i = 0; i < (start + 600) / gainStep; ++i) m.wheel(center(ParamId::LGain), -1);
                CHECK(s.get(ParamId::LGain) == 0.0);
                CHECK(s.text(ParamId::LGain) == "-inf dB");
            }
            for (int start = 10; start < 500; start += 10) {
                CAPTURE(start);
                CAPTURE(off);
                CAPTURE(isFine);
                s.set(ParamId::LDelay, start / 10.0 + off);
                for (int i = 0; i < start / delayStep; ++i) m.wheel(center(ParamId::LDelay), -1);
                CHECK(s.get(ParamId::LDelay) == 0.0);
            }
        }
    }
    m.shift(false);
    // 四捨五入の境目でも、画面の数字から数える
    for (double start : {-0.25, -0.75, -3.25, -12.75, 1.25, 2.75}) {
        CAPTURE(start);
        s.set(ParamId::LGain, start);
        double shown = 0;
        REQUIRE(spn::textToPlain(ParamId::LGain, s.text(ParamId::LGain), 0, shown));
        m.wheel(center(ParamId::LGain), 1);
        CHECK(s.text(ParamId::LGain) == spn::plainToText(ParamId::LGain, shown + .5));
    }
}

TEST_CASE("ホイール: 1 刻みに満たない分を溜める。部品から出た時と Shift が変わった時に捨てる") {
    Owner s;
    s.set(ParamId::LPan, 0);
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::LPan);
    const auto pan = [&] { return s.plain(ParamId::LPan); };
    m.move(c, VSTGUI::MouseButton::None);
    SUBCASE("半刻みを 2 回、2.5 刻み") {
        m.wheel(c, .5);
        CHECK(pan() == 0.0);
        CHECK(s.handler.edits.empty());
        m.wheel(c, .5);
        CHECK(pan() == 5.0);
        m.wheel(c, 2.5);
        CHECK(pan() == 15.0);
        m.wheel(c, .5);
        CHECK(pan() == 20.0);
    }
    SUBCASE("0.1 刻みを 10 回でちょうど 1 刻み") {
        for (int i = 0; i < 9; ++i) m.wheel(c, .1);
        CHECK(pan() == 0.0);
        m.wheel(c, .1);
        CHECK(pan() == 5.0);
    }
    SUBCASE("部品から出たら捨てる") {
        m.wheel(c, .5);
        m.move(kNowhere, VSTGUI::MouseButton::None);
        m.move(c, VSTGUI::MouseButton::None);
        m.wheel(c, .5);
        CHECK(pan() == 0.0);
    }
    SUBCASE("Shift が変わったら捨てる") {
        m.wheel(c, .5);
        m.shift(true);
        m.wheel(c, .5);
        CHECK(pan() == 0.0);
        m.wheel(c, .5);
        CHECK(pan() == 1.0);
    }
}

TEST_CASE("OS のホイール: 縦は奥へ、横は右へ回すと増える。1 刻みは 120") {
    Owner s;
    s.set(ParamId::LPan, 0);
    Window w(s.createView());
    const RawMouse m{w.child()};
    for (ParamId id : {ParamId::LPan, ParamId::LDelay}) {
        const double step = id == ParamId::LPan ? 5 : 1;
        for (UINT message : {WM_MOUSEWHEEL, WM_MOUSEHWHEEL}) {
            const double before = s.plain(id);
            m.wheel(message, 120, center(id));
            CHECK(s.plain(id) == doctest::Approx(before + step));
            m.wheel(message, 40, center(id));
            m.wheel(message, 80, center(id));
            CHECK(s.plain(id) == doctest::Approx(before + 2 * step));
            m.wheel(message, -120, center(id));
            CHECK(s.plain(id) == doctest::Approx(before + step));
        }
    }
}

TEST_CASE("ホイールの直後につかんでも、開始と終了が対になる") {
    Owner s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::LDelay);
    m.wheel(c, 1);
    m.down(c);
    pump(600);
    m.move(c - CPoint(0, 20));
    m.up(c);
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(6.0));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpebpe");
}

TEST_CASE("掴んでいる間は、どの部品の上でもホイールが効かず、溜まりにも入らない") {
    Owner s;
    s.set(ParamId::LPan, 0);
    Window w(s.createView());
    Mouse m{w.frame()};
    const CPoint c = center(ParamId::LPan);
    m.down(c);
    for (ParamId id : {ParamId::LPan, ParamId::RDelay}) {
        m.wheel(center(id), .5);
        m.wheel(center(id), 1);
    }
    CHECK(s.handler.edits.empty());
    m.up(c);
    m.wheel(c, .5);
    CHECK(s.plain(ParamId::LPan) == 0.0);
    m.wheel(c, .5);
    CHECK(s.plain(ParamId::LPan) == 5.0);
}

TEST_CASE("掴んでいる間の右ボタンは無視し、ドラッグが続く") {
    Owner s;
    Window w(s.createView());
    RawMouse m{w.child()};
    const CPoint c = center(ParamId::LDelay);
    m.press(MK_LBUTTON, c);
    CHECK((GetCapture() == w.child()));
    m.move(c - CPoint(0, 20));
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(5.0));
    m.press(MK_RBUTTON, c - CPoint(0, 20));
    CHECK(s.handler.menus == 0);
    CHECK((FindWindowExW(w.child(), nullptr, L"EDIT", nullptr) == nullptr));  // 入力欄も開かない
    m.move(c - CPoint(0, 40));
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(10.0));
    m.release(MK_RBUTTON, c - CPoint(0, 40));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bp");
    m.move(c - CPoint(0, 60));
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(15.0));
    CHECK(isCapturedSoon(w.child()));  // 窓の外へ出ても動きが届く
    m.move(center(ParamId::RPan));       // ほかの部品の上を通っても、掴んだ部品だけが動く
    m.release(MK_LBUTTON, c);
    CHECK((GetCapture() == nullptr));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
    m.move(c - CPoint(0, 200));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
}

TEST_CASE("掴んでいる間にサイドボタンを押して離しても、ドラッグが続く") {
    Owner s;
    Window w(s.createView());
    RawMouse m{w.child()};
    const CPoint c = center(ParamId::LDelay);
    m.press(MK_LBUTTON, c);
    m.move(c - CPoint(0, 20));
    m.side(WM_XBUTTONDOWN, c - CPoint(0, 20));
    m.move(c - CPoint(0, 40));
    m.side(WM_XBUTTONUP, c - CPoint(0, 40));
    CHECK(isCapturedSoon(w.child()));
    m.move(c - CPoint(0, 80));
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(20.0));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bp");
    m.release(MK_LBUTTON, c - CPoint(0, 80));
    CHECK((GetCapture() == nullptr));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
}

TEST_CASE("右ボタンを押したまま左を離したら、そこで掴みが終わる") {
    Owner s;
    Window w(s.createView());
    RawMouse m{w.child()};
    const CPoint c = center(ParamId::LDelay);
    m.press(MK_LBUTTON, c);
    m.move(c - CPoint(0, 20));
    m.press(MK_RBUTTON, c - CPoint(0, 20));
    m.release(MK_LBUTTON, c - CPoint(0, 20));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
    m.move(c - CPoint(0, 60));
    m.release(MK_RBUTTON, c);
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(5.0));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
}

TEST_CASE("部品の無い所: 左は何もせず、右はホストのメニューを妨げない") {
    Owner s;
    Window w(s.createView());
    Mouse m{w.frame()};
    const auto& l = layout::kSide[0];
    for (const CPoint& at : {kNowhere, CPoint(l.x, l.y), CPoint(300, 355), CPoint(186, 130)}) CHECK_FALSE(m.down(at));
    CHECK(s.handler.edits.empty());
    CHECK(s.handler.menus == 0);
#if !defined(VSTGUI_LIVE_EDITING)  // Debug では SDK の画面編集用のメニューが開き、閉じるまで戻らない
    m.down(kNowhere, 1, VSTGUI::MouseButton::Right);
    CHECK(s.handler.menus == 1);
#endif
}

TEST_CASE("カーソル: 回すつまみは上下、Pan は左右。掴んでいる間は変わらない") {
    Owner s;
    Window w(s.createView());
    Mouse m{w.frame()};
    // VSTGUI は窓のクラスのカーソルを変える
    const auto is = [&](LPCWSTR name) {
        return reinterpret_cast<HCURSOR>(GetClassLongPtrW(w.child(), GCLP_HCURSOR)) == LoadCursorW(nullptr, name);
    };
    const CPoint knob = center(ParamId::LGain), pan = center(ParamId::LPan);
    m.move(knob, VSTGUI::MouseButton::None);
    CHECK(is(IDC_SIZENS));
    m.move(pan, VSTGUI::MouseButton::None);
    CHECK(is(IDC_SIZEWE));
    m.down(pan);
    m.move(knob);
    CHECK(is(IDC_SIZEWE));
    m.up(knob);
    CHECK(is(IDC_SIZENS));
    m.move(kNowhere, VSTGUI::MouseButton::None);
    CHECK(is(IDC_ARROW));
}

TEST_CASE("絵: 部品ごとに描いた結果が、切り取らずに全部描いたものと一致する") {
    Owner s;
    Window w(s.createView());
    const State low{{ParamId::LGain, -60}, {ParamId::LPan, -100}, {ParamId::LDelay, 0},
                    {ParamId::RGain, -60}, {ParamId::RPan, -100}, {ParamId::RDelay, 0}};
    const State high{{ParamId::LGain, 6}, {ParamId::LPan, 100}, {ParamId::LDelay, 50},
                     {ParamId::RGain, 6}, {ParamId::RPan, 100}, {ParamId::RDelay, 50}};
    for (const State& state : {State{}, kMoved, low, high}) {
        setAll(s, state);
        const Picture expected = paint(CPoint(layout::kWidth, layout::kHeight), [&](VSTGUI::CDrawContext& c) {
            spn::gui::drawAll(c, [&](ParamId id) { return s.get(id); });
        });
#if !defined(VSTGUI_LIVE_EDITING)  // Debug では SDK の画面編集用のボタンが重なる
        CHECK(differences(screenshot(w), expected) == 0);
#endif
    }
}

TEST_CASE("絵: 四捨五入の境目の値でも、DAW の表示と同じ数字を出す") {
    Owner s;
    Window w(s.createView());
    for (const auto& [gain, delay] : {std::pair{-3.25, 12.35}, std::pair{0.25, 0.25}, std::pair{-0.05, 49.95}}) {
        for (ParamId id : {ParamId::LGain, ParamId::RGain}) s.set(id, gain);
        for (ParamId id : {ParamId::LDelay, ParamId::RDelay}) s.set(id, delay);
        const Picture expected = paint(CPoint(layout::kWidth, layout::kHeight), [&](VSTGUI::CDrawContext& c) {
            spn::gui::drawAll(c, [&](ParamId id) { return s.get(id); });
        });
#if !defined(VSTGUI_LIVE_EDITING)  // Debug では SDK の画面編集用のボタンが重なる
        CHECK(differences(screenshot(w), expected) == 0);
#endif
    }
}

// 上の 2 つは、期待する絵も同じ描画関数で作る。描画関数そのものの誤りは、下の 5 つで見る。

namespace {

// 期待する文字の絵。画面の描画関数を使わず、地の色の上に直接描く。
struct Lettering {
    VSTGUI::CDrawContext& c;
    // x は文字の中央
    void text(const char* t, double x, double baseline, double size, int face) const {
        const auto& ink = layout::color::print;
        c.setFontColor(VSTGUI::CColor(ink.r, ink.g, ink.b));
        c.setFont(VSTGUI::makeOwned<VSTGUI::CFontDesc>(layout::kFont, size, face));
        c.drawString(t, CPoint(x - c.getStringWidth(t) / 2, baseline - .5));
    }
};
Picture lettering(layout::Color back, const std::function<void(const Lettering&)>& draw) {
    return paint(CPoint(layout::kWidth, layout::kHeight), [&](VSTGUI::CDrawContext& c) {
        c.setDrawMode(VSTGUI::kAntiAliasing | VSTGUI::kNonIntegralMode);
        c.setFillColor(VSTGUI::CColor(back.r, back.g, back.b));
        c.drawRect(CRect(0, 0, layout::kWidth, layout::kHeight), VSTGUI::kDrawFilled);
        draw({c});
    });
}
void checkLettering(const Picture& p, const Picture& expected, const CRect& area, layout::Color back) {
    int wrong = 0, inked = 0;
    for (double y = area.top; y < area.bottom; ++y) {
        for (double x = area.left; x < area.right; ++x) {
            wrong += p.at(x, y) != expected.at(x, y);
            inked += expected.at(x, y) != rgb(back);
        }
    }
    CHECK(wrong == 0);
    CHECK(inked > 50);  // 期待する絵にも文字が出ている
}

}  // namespace

TEST_CASE("絵: 部品の下に、名前と今の値が出る") {
    Owner s;
    Window w(s.createView());
    struct Row {
        ParamId id;
        const char* label;
        std::vector<std::pair<double, const char*>> values;
    };
    const std::vector<std::pair<double, const char*>> gains{{-60, "-inf dB"}, {-6, "-6.0 dB"}, {3, "+3.0 dB"}};
    const std::vector<std::pair<double, const char*>> pans{{-30, "L30"}, {0, "C"}, {100, "R100"}};
    const std::vector<std::pair<double, const char*>> delays{{0, "0.0 ms"}, {12.5, "12.5 ms"}, {50, "50.0 ms"}};
    const Row rows[] = {{ParamId::LGain, "Gain", gains},    {ParamId::LPan, "Pan", pans},
                        {ParamId::LDelay, "Delay", delays}, {ParamId::RGain, "Gain", gains},
                        {ParamId::RPan, "Pan", pans},       {ParamId::RDelay, "Delay", delays}};
    for (std::size_t n = 0; n < 3; ++n) {
        for (const Row& r : rows) s.set(r.id, r.values[n].first);
        const Picture p = screenshot(w);
        for (const Row& r : rows) {
            CAPTURE(tag(r.id));
            CAPTURE(r.values[n].second);
            const auto* e = std::find_if(std::begin(layout::kEntryRect), std::end(layout::kEntryRect),
                                         [&](const auto& i) { return i.param == static_cast<int>(r.id); });
            REQUIRE((e != std::end(layout::kEntryRect)));
            const double x = e->x + e->w / 2;
            const Picture expected = lettering(layout::color::panel, [&](const Lettering& l) {
                l.text(r.label, x, e->y - 2, 12, VSTGUI::kNormalFace);
                l.text(r.values[n].second, x, e->y + 13, 12, VSTGUI::kBoldFace);
            });
            // 名前と値の 2 行の範囲
            checkLettering(p, expected, CRect(e->x, e->y - 14, e->x + e->w, e->y + e->h), layout::color::panel);
        }
    }
}

TEST_CASE("絵: つまみの指針は、下の端で左下、真ん中で真上、上の端で右下を向く") {
    Owner s;
    Window w(s.createView());
    const std::pair<double, CPoint> directions[] = {{0.0, {-11, 11}}, {0.5, {0, -16}}, {1.0, {11, 11}}};
    for (const auto& [value, shown] : directions) {
        CAPTURE(value);
        for (const auto& i : layout::kKnob) s.plugin->setParamNormalized(static_cast<vst::ParamID>(i.param), value);
        const Picture p = screenshot(w);
        for (const auto& i : layout::kKnob) {
            CAPTURE(i.param);
            const CPoint c = center(static_cast<ParamId>(i.param));
            for (const auto& [other, offset] : directions) {
                const CPoint at = c + offset;
                CHECK(p.at(at.x, at.y) == rgb(other == value ? layout::color::pointer : layout::color::knob));
            }
        }
    }
}

TEST_CASE("絵: 操作の案内、段の L / R と INPUT、Pan の溝の上の L C R が出る") {
    Owner s;
    Window w(s.createView());
    const Picture p = screenshot(w);
    const layout::Color panel = layout::color::panel, lower = layout::color::lower;

    const Picture hint = lettering(lower, [](const Lettering& l) {
        l.text("Drag / Wheel: adjust     Shift: fine     Double-click: reset     Right-click: type a value", 300, 355,
               11, VSTGUI::kNormalFace);
    });
    checkLettering(p, hint, CRect(0, 340, 600, 364), lower);

    const Picture print = lettering(panel, [](const Lettering& l) {
        for (const auto& [letter, y] : {std::pair{"L", 136.0}, std::pair{"R", 266.0}}) {
            l.text(letter, 58, y, 40, VSTGUI::kBoldFace);
            l.text("INPUT", 58, y + 19, 11, VSTGUI::kBoldFace);
        }
        // つまみの中心が動く範囲の、左端・真ん中・右端
        for (const auto& i : layout::kPan) {
            const double left = i.x + i.thumb / 2 + .5, travel = i.w - i.thumb;
            l.text("L", left, i.y - 13, 11, VSTGUI::kBoldFace);
            l.text("C", left + travel / 2, i.y - 13, 11, VSTGUI::kBoldFace);
            l.text("R", left + travel, i.y - 13, 11, VSTGUI::kBoldFace);
        }
    });
    for (int n = 0; n < 2; ++n) {
        CAPTURE(n);
        const auto& panelArea = layout::kPanel[n];
        checkLettering(p, print, CRect(28, panelArea.y + 4, 90, panelArea.y + panelArea.h - 4), panel);
        const auto& i = layout::kPan[n];
        checkLettering(p, print, CRect(i.x, i.y - 26, i.x + i.w, i.y - 9), panel);
    }
}

TEST_CASE("絵: 回すつまみの長い目盛りは、初期値の位置だけにある") {
    Owner s;
    Window w(s.createView());
    const Picture p = screenshot(w);
    // Gain は 0 dB(DESIGN §3.2 の表で 0.777)、Delay は 0 ms(左の端)
    const std::pair<ParamId, double> marks[] = {
        {ParamId::LGain, .777}, {ParamId::LDelay, 0}, {ParamId::RGain, .777}, {ParamId::RDelay, 0}};
    for (const auto& [id, mark] : marks) {
        CAPTURE(tag(id));
        // 普通の目盛りは中心から 31 px まで、長い目盛りは 34 px まで。その間の輪を左下から右下まで見る
        const auto at = [&, c = center(id)](double value) {
            const double angle = 3.14159265358979 * (.75 + 1.5 * value);
            return p.at(c.x + 33 * std::cos(angle), c.y + 33 * std::sin(angle));
        };
        const auto green = [](uint32_t color) { return static_cast<int>(color >> 8 & 0xff); };
        CHECK(green(at(mark)) < (layout::color::print.g + layout::color::panel.g) / 2);  // 縁のぼかしの分は薄い
        int others = 0;
        for (int n = 0; n <= 100; ++n)
            others += std::fabs(n / 100.0 - mark) > .03 && at(n / 100.0) != rgb(layout::color::panel);
        CHECK(others == 0);
    }
}

TEST_CASE("絵: 色は生成物のとおりで、Pan のつまみは値の位置に出る") {
    Owner s;
    Window w(s.createView());
    const Picture p = screenshot(w);
    CHECK(p.at(300, 62) == rgb(layout::color::body));
    CHECK(p.at(10, 350) == rgb(layout::color::lower));
    CHECK(p.at(layout::kPanel[0].x + 5, layout::kPanel[0].y + 5) == rgb(layout::color::panel));
    CHECK(p.at(center(ParamId::LGain).x - 5, center(ParamId::LGain).y + 5) == rgb(layout::color::knob));
    // 初期状態では、左の音が左端、右の音が右端
    const auto& l = layout::kPan[0];
    const auto& r = layout::kPan[1];
    CHECK(p.at(l.x + 4, l.y + 4) == rgb(layout::color::bodyLight));
    CHECK(p.at(l.x + l.w - 4, l.y + 4) == rgb(layout::color::slot));
    CHECK(p.at(r.x + 4, r.y + 4) == rgb(layout::color::slot));
    CHECK(p.at(r.x + r.w - 4, r.y + 4) == rgb(layout::color::bodyLight));
}

TEST_CASE("表示倍率: 開く前でも後でも、大きさ・絵・操作の位置が追従する") {
    Owner s;
    for (double scale : {1.25, 1.5, 2.0}) {
        CAPTURE(scale);
        const std::pair<int, int> size(static_cast<int>(600 * scale), static_cast<int>(368 * scale));
        {
            Steinberg::IPtr<IPlugView> view = owned(s.createView());
            Steinberg::FUnknownPtr<Steinberg::IPlugViewContentScaleSupport> support(view);
            support->setContentScaleFactor(static_cast<float>(scale));
            Steinberg::ViewRect r;
            view->getSize(&r);
            CHECK(std::pair<int, int>(r.getWidth(), r.getHeight()) == size);  // 窓を作る前に尋ねるホスト
        }
        Window before(s.createView(), scale);
        Window after(s.createView());
        after.setScale(scale);
        for (Window* w : {&before, &after}) {
            CHECK(w->size() == size);
            const Picture p = screenshot(*w);
            CHECK(p.width == size.first);
            CHECK(p.at(10, 350, scale) == rgb(layout::color::lower));
            s.set(ParamId::RPan, 0);
            Mouse m{w->frame(), scale};
            const CPoint c = center(ParamId::RPan);
            m.down(c);
            m.move(c + CPoint(54, 0));  // つまみが指と同じだけ動く
            m.up(c);
            CHECK(s.plain(ParamId::RPan) == 50.0);
        }
        after.setScale(1.0);
        CHECK(after.size() == std::pair<int, int>(600, 368));
    }
}

TEST_CASE("描き直し: 倍率を変えた直後に、新しい大きさの全体を描き直す") {
    Owner s;
    Window w(s.createView()), fresh(s.createView(), 1.5);
    w.show();
    REQUIRE(dirtyArea(w).isEmpty());
    w.setScale(1.5);
    CHECK(isAllDirty(w));
    UpdateWindow(w.child());
    CHECK(dirtyArea(w).isEmpty());
    CHECK(differences(screenshot(w), screenshot(fresh)) == 0);
}

TEST_CASE("描き直し: ホストが後から窓を変えて onSize を呼んだ時も、全体を描き直す") {
    Owner s;
    Window w(s.createView()), fresh(s.createView(), 1.5);
    w.show();
    w.isLate = true;
    w.setScale(1.5);
    CHECK((dirtyArea(w) == CRect(0, 0, 600, 368)));  // 親の窓からはみ出した分には、まだ印が付かない
    pump(200);  // 倍率の変更ぶんの描き直しは済ませておく
    CHECK(dirtyArea(w).isEmpty());
    w.resize(900, 552);
    ValidateRect(w.child(), nullptr);  // 窓を広げただけでは描き直しが起きない場合
    Steinberg::ViewRect r(0, 0, 900, 552);
    CHECK(w.view->onSize(&r) == kResultTrue);
    CHECK(isAllDirty(w));
    ValidateRect(w.child(), nullptr);
    CHECK(countRedraws(w, 300) == 1);
    CHECK(differences(screenshot(w), screenshot(fresh)) == 0);
}

TEST_CASE("描き直し: 印を消されても、少し後にもう一度だけ描き直す") {
    Owner s;
    Window w(s.createView());
    w.show();
    w.setScale(1.5);
    ValidateRect(w.child(), nullptr);
    CHECK(countRedraws(w, 40) == 0);
    w.setScale(1.25);  // 待っている間にまた変わったら、最後の変更から数え直す
    ValidateRect(w.child(), nullptr);
    CHECK(countRedraws(w, 400) == 1);

    w.setScale(1.5);
    w.close();  // 待っている間に閉じても落ちない
    pump(200);
}

TEST_CASE("複数: 2 つの画面と 2 つのインスタンスが混ざらない") {
    Owner a, b;
    Window a1(a.createView()), a2(a.createView()), b1(b.createView());
    Mouse{a1.frame()}.wheel(center(ParamId::LPan), 20);
    CHECK(control(a2, ParamId::LPan).getValueNormalized() == .5f);
    CHECK(control(b1, ParamId::LPan).getValueNormalized() == 0.0f);
    CHECK(b.plain(ParamId::LPan) == -100.0);
    CHECK(b.handler.edits.empty());
    a1.close();
    a.set(ParamId::LPan, 100);
    CHECK(control(a2, ParamId::LPan).getValueNormalized() == 1.0f);
}

TEST_CASE("開閉: 操作の途中で閉じても、操作の終わりが伝わる") {
    Owner s;
    {
        Window w(s.createView());
        Mouse m{w.frame()};
        m.down(center(ParamId::LDelay));
        m.move(center(ParamId::LDelay) - CPoint(0, 20));
    }
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
    s.handler.edits.clear();
    {
        Window w(s.createView());
        Mouse{w.frame()}.wheel(center(ParamId::LDelay), 1);
    }
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
    pump(600);  // 閉じた後にタイマーが動いても何も起きない
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
}

TEST_CASE("開閉: 何度も開閉しても、窓や描画の資源が増えない") {
    Owner s;
    const auto cycle = [&] {
        Window w(s.createView());
        s.set(ParamId::LPan, -s.plain(ParamId::LPan));
        screenshot(w);
        RawMouse m{w.child()};  // 入力欄も開き、開いたまま閉じる
        m.press(MK_RBUTTON, center(ParamId::LPan));
        m.release(MK_RBUTTON, center(ParamId::LPan));
        pump(0);
    };
    const auto resources = [](DWORD kind) { return GetGuiResources(GetCurrentProcess(), kind); };
    for (int i = 0; i < 5; ++i) cycle();
    const DWORD gdi = resources(GR_GDIOBJECTS), user = resources(GR_USEROBJECTS);
#ifdef _DEBUG
    _CrtMemState before, after;
    _CrtMemCheckpoint(&before);
#endif
    for (int i = 0; i < 50; ++i) cycle();
#ifdef _DEBUG
    _CrtMemCheckpoint(&after);
    // 作業用の領域が数個増えて頭打ちになる(300 回で 6 個)。開閉ごとの漏れなら 50 個以上になる。
    CHECK(after.lCounts[_NORMAL_BLOCK] < before.lCounts[_NORMAL_BLOCK] + 50);
#endif
    CHECK(resources(GR_GDIOBJECTS) <= gdi);
    CHECK(resources(GR_USEROBJECTS) <= user);
}

// ---- 数値の入力欄(REQUIREMENTS「数値入力」、DESIGN §5.5)。OS のメッセージを送り、OS の入力欄を実際に通す。

namespace {

struct Entry {
    Window& w;
    double scale = 1.0;
    RawMouse mouse{w.child(), scale};

    HWND edit() const { return FindWindowExW(w.child(), nullptr, L"EDIT", nullptr); }
    int count() const {
        int n = 0;
        for (HWND h = nullptr; (h = FindWindowExW(w.child(), h, L"EDIT", nullptr)) != nullptr;) ++n;
        return n;
    }
    // OS の入力欄も、その下の部品も残っていない。
    bool isClosed() const {
        bool isVisible = false;
        w.frame().getView(0)->asViewContainer()->forEachChild([&](VSTGUI::CView* v) {
            if (dynamic_cast<VSTGUI::CTextEdit*>(v)) isVisible = isVisible || v->isVisible();
        });
        return !edit() && !isVisible;
    }
    void click(WPARAM button, CPoint at) {
        mouse.press(button, at);
        mouse.release(button, at);
    }
    void open(ParamId id) {
        click(MK_RBUTTON, center(id));
        REQUIRE((edit() != nullptr));
    }
    std::wstring text() const {
        wchar_t s[256] = {};
        GetWindowTextW(edit(), s, 256);
        return s;
    }
    void type(const wchar_t* s) const { SendMessageW(edit(), WM_SETTEXT, 0, reinterpret_cast<LPARAM>(s)); }
    // 押したキーは、フォーカスのある窓に届く。文字への変換も OS に任せる。
    static void key(WPARAM k) {
        waitForShiftRelease();
        PostMessageW(GetFocus(), WM_KEYDOWN, k, 1);
        pump(20);
    }
};

std::wstring wide(const std::string& s) { return {s.begin(), s.end()}; }  // ASCII だけ

}  // namespace

TEST_CASE("入力欄: 絵・名前・値のどこを右クリックしても、値の位置に開き、単位なしの値が全部選ばれている") {
    Owner s;
    setAll(s, kMoved);
    Window w(s.createView());
    Entry e{w};
    for (const auto& i : layout::kEntryRect) {
        CAPTURE(i.param);
        const auto id = static_cast<ParamId>(i.param);
        const double x = i.x + i.w / 2;
        for (const CPoint& at : {center(id), CPoint(x, i.y - 8), CPoint(x, i.y + i.h - 2)}) {
            e.click(MK_RBUTTON, at);
            REQUIRE((e.edit() != nullptr));
            CHECK(e.count() == 1);
            CHECK((GetFocus() == e.edit()));
            CHECK((e.text() == wide(spn::plainToText(id, s.plain(id), false))));
            DWORD from = 1, to = 0;
            SendMessageW(e.edit(), EM_GETSEL, reinterpret_cast<WPARAM>(&from), reinterpret_cast<LPARAM>(&to));
            CHECK(from == 0);
            CHECK(to == e.text().size());
        }
    }
    CHECK((e.text() == L"37.0"));
    Entry::key(VK_ESCAPE);
    CHECK(e.isClosed());
#if !defined(VSTGUI_LIVE_EDITING)  // Debug では SDK の画面編集用のメニューが開き、閉じるまで戻らない
    // 部品の無い所(段の間、案内の行、つまみと Pan の間)
    for (const CPoint& at : {kNowhere, CPoint(300, 355), CPoint(186, 130)}) {
        e.click(MK_RBUTTON, at);
        CHECK(e.isClosed());
    }
#endif
    CHECK(s.handler.edits.empty());
}

TEST_CASE("入力欄: 文字と背景の色は、原本の slotText と slot") {
    Owner s;
    Window w(s.createView());
    Entry e{w};
    for (const auto& i : layout::kEntryRect) {
        CAPTURE(i.param);
        e.open(static_cast<ParamId>(i.param));
        // OS の入力欄は、描く前にこのメッセージで色を尋ねる
        const HDC dc = CreateCompatibleDC(nullptr);
        const auto brush = reinterpret_cast<HBRUSH>(SendMessageW(w.child(), WM_CTLCOLOREDIT, reinterpret_cast<WPARAM>(dc),
                                                                 reinterpret_cast<LPARAM>(e.edit())));
        const COLORREF text = GetTextColor(dc), back = GetBkColor(dc);
        DeleteDC(dc);
        LOGBRUSH fill{};
        GetObjectW(brush, sizeof fill, &fill);
        const auto color = [](layout::Color c) { return RGB(c.r, c.g, c.b); };
        CHECK(text == color(layout::color::slotText));
        CHECK(back == color(layout::color::slot));
        CHECK(fill.lbColor == color(layout::color::slot));  // 文字の無い所
    }
}

TEST_CASE("入力欄: 倍率を変えても、位置と文字の大きさが値の表示に合う") {
    Owner s;
    for (double scale : {1.0, 1.5, 2.0}) {
        CAPTURE(scale);
        Window before(s.createView(), scale), after(s.createView());
        after.setScale(scale);
        for (Window* w : {&before, &after}) {
            Entry e{*w, scale};
            for (const auto& i : layout::kEntryRect) {
                CAPTURE(i.param);
                e.open(static_cast<ParamId>(i.param));
                RECT r;
                GetWindowRect(e.edit(), &r);
                MapWindowPoints(nullptr, w->child(), reinterpret_cast<POINT*>(&r), 2);
                CHECK(std::abs(r.left - i.x * scale) <= 1);
                CHECK(std::abs(r.right - (i.x + i.w) * scale) <= 1);
                CHECK(r.top >= i.y * scale - 1);  // 上下は、文字の高さに合わせて少し縮む
                CHECK(r.bottom <= (i.y + i.h) * scale + 1);
                CHECK(std::abs((r.top + r.bottom) / 2.0 - (i.y + i.h / 2) * scale) <= 1);
                LOGFONTW font{};
                GetObjectW(reinterpret_cast<HFONT>(SendMessageW(e.edit(), WM_GETFONT, 0, 0)), sizeof font, &font);
                CHECK(std::abs(std::abs(font.lfHeight) - layout::kEntryTextSize * scale) <= 1);
                CHECK(font.lfWeight == FW_BOLD);
                CHECK((std::wstring(font.lfFaceName) == wide(layout::kFont)));
            }
            Entry::key(VK_ESCAPE);
        }
    }
}

TEST_CASE("入力欄: Enter は確定、Esc は取り消し。閉じたらキーは親の窓に届き、次の欄も開いて閉じられる") {
    Owner s;
    Window w(s.createView());
    Entry e{w};
    for (int i = 0; i < 2; ++i) {
        s.set(ParamId::LDelay, 3);
        s.handler.edits.clear();
        e.open(ParamId::LDelay);
        e.type(L"12.5");
        CHECK(s.handler.edits.empty());  // 打っている間は伝えない
        Entry::key(VK_RETURN);
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::LDelay) == doctest::Approx(12.5));
        CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
        CHECK(s.handler.edits.size() == 3);
        CHECK(s.handler.edits[1].value == s.get(ParamId::LDelay));
        CHECK(control(w, ParamId::LDelay).getValueNormalized() == doctest::Approx(s.get(ParamId::LDelay)));
        CHECK((GetFocus() == w.hwnd));

        s.handler.edits.clear();
        e.open(ParamId::LDelay);
        e.type(L"30");
        Entry::key(VK_ESCAPE);
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::LDelay) == doctest::Approx(12.5));
        CHECK(s.handler.edits.empty());
        CHECK((GetFocus() == w.hwnd));
    }
}

TEST_CASE("入力欄: 画面の中のどこをどのボタンで押しても、確定してから普通の扱いになる") {
    Owner s;
    Window w(s.createView());
    Entry e{w};
    for (WPARAM button : {MK_LBUTTON, MK_RBUTTON, MK_MBUTTON}) {
        for (const CPoint& at : {kNowhere, center(ParamId::RPan), center(ParamId::LDelay)}) {
            CAPTURE(button);
            CAPTURE(at.x);
            const bool isRight = button == MK_RBUTTON, isOnPart = at != kNowhere;
#if defined(VSTGUI_LIVE_EDITING)
            if (isRight && !isOnPart) continue;
#endif
            s.set(ParamId::LDelay, 3);
            e.open(ParamId::LDelay);
            e.type(L"12.5");
            s.handler.edits.clear();
            s.handler.menus = 0;
            e.mouse.press(button, at);
            CHECK(s.plain(ParamId::LDelay) == doctest::Approx(12.5));
            CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
            CHECK(s.handler.menus == (isRight && !isOnPart ? 1 : 0));
            CHECK((GetCapture() == w.child()) == (button == MK_LBUTTON && isOnPart));
            if (isRight && isOnPart) {
                CHECK(e.count() == 1);
                CHECK((e.text() == (at == center(ParamId::RPan) ? L"R100" : L"12.5")));
                CHECK((GetFocus() == e.edit()));
            } else {
                CHECK(e.isClosed());
                CHECK((GetFocus() == w.hwnd));
            }
            e.mouse.release(button, at);
            if (isRight && isOnPart) {
                CHECK(e.count() == 1);  // ボタンを離しても閉じない
                Entry::key(VK_RETURN);
            }
            CHECK(e.isClosed());
            CHECK((GetFocus() == w.hwnd));
            CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
        }
    }
}

TEST_CASE("入力欄: 打った直後に同じ部品を掴むと打った値が残り、そこから動く。フォーカスを戻してもドラッグが続く") {
    Owner s;
    Window w(s.createView());
    Entry e{w};
    const CPoint c = center(ParamId::RDelay);
    e.open(ParamId::RDelay);
    e.type(L"20");
    e.click(MK_LBUTTON, c);
    CHECK(s.plain(ParamId::RDelay) == doctest::Approx(20.0));
    CHECK(s.handler.kinds(ParamId::RDelay) == "bpe");
    e.open(ParamId::RDelay);
    e.type(L"30");
    e.mouse.press(MK_LBUTTON, c);
    CHECK((GetFocus() == w.hwnd));
    pump(30);
    e.mouse.move(c - CPoint(0, 20));
    e.mouse.move(c - CPoint(0, 40));
    CHECK(s.plain(ParamId::RDelay) == doctest::Approx(40.0));
    e.mouse.release(MK_LBUTTON, c);
    CHECK(s.handler.kinds(ParamId::RDelay) == "bpebpebpe");
}

TEST_CASE("入力欄: ほかの窓へ移ると確定する。フォーカスは移した先に残り、行き来しても勝手に開かない") {
    Owner s;
    Window w(s.createView()), other(s.createView());
    Entry e{w};
    for (HWND to : {other.hwnd, w.hwnd}) {  // 別の窓と、同じ DAW の画面
        s.set(ParamId::LGain, 0);
        s.handler.edits.clear();
        e.open(ParamId::LGain);
        e.type(L"-6");
        SetFocus(to);
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::LGain) == doctest::Approx(-6.0));
        CHECK(s.handler.kinds(ParamId::LGain) == "bpe");
        CHECK((GetFocus() == to));
        for (HWND h : {w.child(), other.hwnd, w.hwnd, w.child(), to}) {
            SetFocus(h);
            pump(10);
            CHECK(e.isClosed());
        }
        CHECK(s.handler.kinds(ParamId::LGain) == "bpe");
    }
    e.open(ParamId::LGain);
    Entry::key(VK_RETURN);
    CHECK(e.isClosed());
}

TEST_CASE("入力欄: 画面を閉じると確定する") {
    Owner s;
    {
        Window w(s.createView());
        Entry e{w};
        e.open(ParamId::RPan);
        e.type(L"L20");
    }
    CHECK(s.plain(ParamId::RPan) == -20.0);
    CHECK(s.handler.kinds(ParamId::RPan) == "bpe");
}

TEST_CASE("入力欄: 倍率が変わると確定し、キーは親の窓へ戻る。続けて開いた欄も Enter で閉じる") {
    Owner s;
    Window w(s.createView());
    {
        Entry e{w};
        e.open(ParamId::LDelay);
        e.type(L"8");
        w.setScale(1.5);
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::LDelay) == doctest::Approx(8.0));
        CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
        CHECK((GetFocus() == w.hwnd));
    }
    Entry e{w, 1.5};
    e.open(ParamId::LDelay);
    e.type(L"9");
    Entry::key(VK_RETURN);
    CHECK(e.isClosed());
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(9.0));
    CHECK((GetFocus() == w.hwnd));
    // 欄が開いていなければ、フォーカスに触らない
    Window other(s.createView());
    SetFocus(other.hwnd);
    w.setScale(1.0);
    CHECK((GetFocus() == other.hwnd));
}

TEST_CASE("入力欄: Tab では何も起きない。変換が処理したキーでも閉じない") {
    Owner s;
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::LDelay);
    e.type(L"8");
    for (WPARAM k : {VK_TAB, VK_PROCESSKEY}) {
        Entry::key(k);
        REQUIRE((e.edit() != nullptr));
        CHECK((GetFocus() == e.edit()));
        CHECK((e.text() == L"8"));
    }
    CHECK(s.handler.edits.empty());
    Entry::key(VK_RETURN);
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(8.0));
}

TEST_CASE("入力欄: 日本語入力の変換中に閉じても、打った数字が入る") {
    Owner s;
    Window w(s.createView()), other(s.createView());
    Entry e{w};
    e.open(ParamId::LDelay);
    wchar_t composing[] = L"３０";
    bool isComposing = false;
    if (HIMC context = ImmGetContext(e.edit())) {
        ImmSetOpenStatus(context, TRUE);
        ImmSetCompositionStringW(context, SCS_SETSTR, composing, 2 * sizeof(wchar_t), nullptr, 0);
        pump(50);  // 変換中になるのは、メッセージが回った後
        isComposing = ImmGetCompositionStringW(context, GCS_COMPSTR, nullptr, 0) > 0;
        ImmReleaseContext(e.edit(), context);
    }
    if (!isComposing) {
        MESSAGE("日本語入力が無いので、確かめていない");
        return;
    }
    CHECK(s.handler.edits.empty());
    SUBCASE("部品の無い所を押す") { e.click(MK_LBUTTON, kNowhere); }
    SUBCASE("別の部品を右クリック") {
        e.click(MK_RBUTTON, center(ParamId::RPan));
        CHECK((e.text() == L"R100"));
        Entry::key(VK_ESCAPE);
    }
    SUBCASE("ほかの窓へ移る") { SetFocus(other.hwnd); }
    SUBCASE("倍率が変わる") { w.setScale(1.5); }
    SUBCASE("画面を閉じる") { w.close(); }
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(30.0));
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
    if (w.view) CHECK(e.isClosed());
}

TEST_CASE("入力欄: 文字が開いた時のままなら、確定しても何もしない。外から変わった値も残る") {
    Owner s;
    Window w(s.createView()), other(s.createView());
    Entry e{w};
    const std::function<void()> ways[] = {
        [] { Entry::key(VK_RETURN); },
        [&] { e.click(MK_LBUTTON, kNowhere); },
        [&] { SetFocus(other.hwnd); },
        [&] { w.setScale(1.0); },
    };
    for (const auto& close : ways) {
        s.set(ParamId::LDelay, 12.34);
        e.open(ParamId::LDelay);
        CHECK((e.text() == L"12.3"));
        close();
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::LDelay) == doctest::Approx(12.34));

        e.open(ParamId::LDelay);
        s.set(ParamId::LDelay, 40);
        pump(60);
        CHECK((e.text() == L"12.3"));
        close();
        CHECK(e.isClosed());
        CHECK(s.plain(ParamId::LDelay) == doctest::Approx(40.0));
    }
    CHECK(s.handler.edits.empty());
}

TEST_CASE("入力欄: 開いている間に値が変わっても、打ち直せば打った値になる。今いる側は確定した時の値で決まる") {
    Owner s;
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::LDelay);
    e.type(L"7");
    s.set(ParamId::LDelay, 40);
    pump(60);
    CHECK((e.text() == L"7"));
    Entry::key(VK_RETURN);
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(7.0));

    e.open(ParamId::LPan);
    e.type(L"30");
    s.set(ParamId::LPan, 50);
    Entry::key(VK_RETURN);
    CHECK(s.plain(ParamId::LPan) == 30.0);
}

TEST_CASE("入力欄: 開いている間は、どこで回してもホイールが効かず、欄も開いたまま") {
    Owner s;
    s.set(ParamId::RPan, 0);
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::RPan);
    for (const auto& p : spn::paramTable()) {
        e.mouse.wheel(WM_MOUSEWHEEL, 120, center(p.id));
        e.mouse.wheel(WM_MOUSEHWHEEL, 60, center(p.id));
    }
    const RawMouse{e.edit()}.wheel(WM_MOUSEWHEEL, 120, CPoint(5, 5));  // 欄そのものの上
    CHECK((e.edit() != nullptr));
    CHECK(s.handler.edits.empty());
    Entry::key(VK_ESCAPE);
    e.mouse.wheel(WM_MOUSEWHEEL, 60, center(ParamId::RPan));  // 溜まりにも入っていない
    CHECK(s.plain(ParamId::RPan) == 0.0);
    e.mouse.wheel(WM_MOUSEWHEEL, 60, center(ParamId::RPan));
    CHECK(s.plain(ParamId::RPan) == 5.0);
}

TEST_CASE("入力欄: ホイールの直後に開いても、開始と終了が対になる") {
    Owner s;
    Window w(s.createView());
    Entry e{w};
    e.mouse.wheel(WM_MOUSEWHEEL, 120, center(ParamId::LDelay));
    e.open(ParamId::LDelay);
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpe");
    e.type(L"9");
    Entry::key(VK_RETURN);
    pump(600);
    CHECK(s.handler.kinds(ParamId::LDelay) == "bpebpe");
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(9.0));
}

TEST_CASE("入力欄: 打った文字の読み方。範囲外は端、読めない文字と空は何もしない") {
    Owner s;
    Window w(s.createView());
    Entry e{w};
    const struct {
        ParamId id;
        double now;
        const wchar_t* text;
        double plain;
    } readable[] = {
        {ParamId::LGain, 0, L" - 3.5 DB ", -3.5},
        {ParamId::LGain, 0, L"\u30FC\uFF13\uFF0E\uFF15", -3.5},  // ー3.5(全角)
        {ParamId::LGain, 0, L"-\u221E", -60},
        {ParamId::RGain, 0, L"-200", -60},
        {ParamId::LDelay, 0, L"12.5ms", 12.5},
        {ParamId::RDelay, 0, L"999", 50},
        {ParamId::LPan, 10, L"L30", -30},
        {ParamId::LPan, -100, L"30", -30},
        {ParamId::LPan, 5, L"30", 30},
        {ParamId::LPan, 0, L"30", -30},
        {ParamId::RPan, 0, L"30", 30},
        {ParamId::RPan, 5, L"-30", -30},
        {ParamId::LPan, -5, L"+250", 100},
        {ParamId::LPan, -5, L"0", 0},
    };
    for (const auto& c : readable) {
        CAPTURE(tag(c.id));
        CAPTURE(c.plain);
        s.set(c.id, c.now);
        s.handler.edits.clear();
        e.open(c.id);
        e.type(c.text);
        Entry::key(VK_RETURN);
        CHECK(s.plain(c.id) == doctest::Approx(c.plain));
        CHECK(s.handler.kinds(c.id) == "bpe");
    }
    s.handler.edits.clear();
    for (const wchar_t* text : {L"", L" ", L"abc", L"1e1", L"1,000", L"L-5", L"\xD800"}) {
        for (ParamId id : {ParamId::LGain, ParamId::LPan, ParamId::LDelay}) {
            const double before = s.get(id);
            e.open(id);
            e.type(text);
            Entry::key(VK_RETURN);
            CHECK(e.isClosed());
            CHECK(s.get(id) == before);
        }
    }
    CHECK(s.handler.edits.empty());
}

TEST_CASE("入力欄: 1 文字ずつ打つと、選ばれていた値が置き換わる。スペースも欄に入り、親の窓には届かない") {
    Owner s;
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::LDelay);
    for (int k : {int('1'), VK_SPACE, int('5')}) Entry::key(k);
    CHECK((e.text() == L"1 5"));
    CHECK((GetFocus() == e.edit()));
    // 矢印、Home、End、消すキーは、OS の入力欄の標準の動き
    for (int k : {VK_HOME, VK_RIGHT, VK_DELETE, VK_END, int('2'), VK_LEFT, VK_DECIMAL}) Entry::key(k);
    CHECK((e.text() == L"15.2"));
    Entry::key(VK_RETURN);
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(15.2));
}

namespace {

WNDPROC editProc = nullptr;
bool hasCopyAndPaste = false;

// 出たメニューの中身を見て、すぐ閉じる。
LRESULT CALLBACK watchMenu(HWND h, UINT message, WPARAM wp, LPARAM lp) {
    if (message == WM_ENTERIDLE && wp == MSGF_MENU) {
        const auto menu = reinterpret_cast<HMENU>(SendMessageW(reinterpret_cast<HWND>(lp), MN_GETHMENU, 0, 0));
        const auto has = [&](UINT id) { return GetMenuState(menu, id, MF_BYCOMMAND) != UINT(-1); };
        hasCopyAndPaste = has(WM_COPY) && has(WM_PASTE);
        EndMenu();
        return 0;
    }
    return CallWindowProcW(editProc, h, message, wp, lp);
}

}  // namespace

TEST_CASE("入力欄: 欄の中の右クリックでは、OS のメニューが出て、欄は開いたまま") {
    Owner s;
    Window w(s.createView());
    Entry e{w};
    e.open(ParamId::LDelay);
    e.type(L"8");
    HWND edit = e.edit();
    hasCopyAndPaste = false;
    editProc = reinterpret_cast<WNDPROC>(
        SetWindowLongPtrW(edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(&watchMenu)));
    SendMessageW(edit, WM_RBUTTONDOWN, MK_RBUTTON, MAKELPARAM(5, 5));
    SendMessageW(edit, WM_RBUTTONUP, 0, MAKELPARAM(5, 5));
    SetWindowLongPtrW(edit, GWLP_WNDPROC, reinterpret_cast<LONG_PTR>(editProc));
    CHECK(hasCopyAndPaste);
    CHECK((e.edit() == edit));
    CHECK(s.handler.menus == 0);
    CHECK(s.handler.edits.empty());
    Entry::key(VK_RETURN);
    CHECK(s.plain(ParamId::LDelay) == doctest::Approx(8.0));
}

// できあがったバンドルを、ホストと同じ手順で読み込む。
TEST_CASE("バンドル: Contents/Resources の uidesc で画面が開き、何度開閉しても落ちない") {
    std::string error;
    const auto module = VST3::Hosting::Module::create(SPN_BUNDLE, error);
    CAPTURE(error);
    const bool isLoaded = module != nullptr;
    REQUIRE(isLoaded);
    const auto uid = VST3::UID::fromTUID(spn::kPluginUid.toTUID());
    vst::HostApplication host;
    std::vector<IPtr<vst::IComponent>> components;
    for (int i = 0; i < 2; ++i) {
        components.push_back(module->getFactory().createInstance<vst::IComponent>(uid));
        REQUIRE(components.back());
        REQUIRE(components.back()->initialize(&host) == kResultOk);
    }
    for (int i = 0; i < 20; ++i) {
        std::vector<std::unique_ptr<Window>> windows;
        for (const auto& c : components) {
            Steinberg::FUnknownPtr<vst::IEditController> controller(c);
            REQUIRE(controller);
            windows.push_back(std::make_unique<Window>(controller->createView(vst::ViewType::kEditor), i % 2 ? 1.5 : 0));
            CHECK(windows.back()->size().first == (i % 2 ? 900 : 600));
            CHECK((GetWindow(windows.back()->hwnd, GW_CHILD) != nullptr));
        }
        pump(0);
    }
    for (const auto& c : components) c->terminate();
    components.clear();
}

// SPN_GUI_SHOTS にフォルダーを渡した時だけ、mock と比べるための PNG を書く。
// WSL からは WSLENV=SPN_GUI_SHOTS/p を付け、Windows から見えるフォルダーを渡す。
TEST_CASE("PNG: 撮影") {
    char* folder = nullptr;
    std::size_t length = 0;
    _dupenv_s(&folder, &length, "SPN_GUI_SHOTS");
    const std::unique_ptr<char, decltype(&std::free)> guard(folder, &std::free);
    if (!folder) return;
    Owner s;
    Window w(s.createView());
    const auto shoot = [&](const std::string& state) {
        for (int percent : {100, 150, 200}) {
            w.setScale(percent / 100.0);
            screenshot(w).save(std::string(folder) + "/plugin-" + state + "-" + std::to_string(percent) + ".png");
        }
    };
    shoot("default");
    setAll(s, kMoved);
    shoot("moved");
}
