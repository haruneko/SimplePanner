#include "gui/views.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <iterator>

#include "vstgui/lib/cframe.h"
#include "vstgui/lib/events.h"

using namespace VSTGUI;

namespace spn::gui {

namespace color = layout::color;

namespace {

constexpr double kPi = 3.14159265358979323846;

enum class Align { Left, Center };

ParamId idOf(int param) { return static_cast<ParamId>(param); }

// mock.html の Math.round と同じ丸め方。
double roundHalfUp(double v) { return std::floor(v + .5); }

// mock.html の描画命令と同じ名前と引数の並び。
class Canvas {
public:
    explicit Canvas(CDrawContext& context) : c(context) { c.setDrawMode(kAntiAliasing | kNonIntegralMode); }

    void rect(double x, double y, double w, double h, layout::Color col) {
        c.setFillColor(convert(col));
        c.drawRect(CRect(CPoint(x, y), CPoint(w, h)), kDrawFilled);
    }
    void line(double x1, double y1, double x2, double y2, layout::Color col, double t) {
        // drawLine は奇数の太さのとき半画素ずらすので、同じ形の四角形を塗る。
        const double length = std::hypot(x2 - x1, y2 - y1);
        const double nx = -(y2 - y1) / length * t / 2, ny = (x2 - x1) / length * t / 2;
        c.setFillColor(convert(col));
        c.drawPolygon({{x1 + nx, y1 + ny}, {x2 + nx, y2 + ny}, {x2 - nx, y2 - ny}, {x1 - nx, y1 - ny}},
                      kDrawFilled);
    }
    void disc(double x, double y, double r, layout::Color col) {
        c.setFillColor(convert(col));
        c.drawEllipse(CRect(x - r, y - r, x + r, y + r), kDrawFilled);
    }
    double text(const std::string& s, double x, double y, double size, layout::Color col,
                Align align = Align::Left, bool isBold = false) {
        c.setFont(makeOwned<CFontDesc>(layout::kFont, size, isBold ? kBoldFace : kNormalFace));
        c.setFontColor(convert(col));
        const double w = c.getStringWidth(s.c_str());
        if (align == Align::Center) x -= w / 2;
        c.drawString(s.c_str(), CPoint(x, y - .5));  // VSTGUI の Direct2D 側が 0.5 足すのを打ち消す
        return w;
    }

private:
    static CColor convert(layout::Color col) { return CColor(col.r, col.g, col.b); }

    CDrawContext& c;
};

// 部品の下に並ぶ名前と値。つまみとパンで高さを揃える。
template <class Item>
void drawValue(CDrawContext& context, const Item& i, double labelY, double normalized) {
    const ParamId id = idOf(i.param);
    const double x = i.x + i.w / 2;
    Canvas c(context);
    c.text(i.label, x, labelY, 12, color::print, Align::Center);
    c.text(plainToText(id, normalizedToPlain(id, normalized)), x, labelY + 15, 12, color::print, Align::Center, true);
}

}  // namespace

void drawBody(CDrawContext& context) {
    using namespace layout;
    Canvas c(context);
    c.rect(0, 0, kWidth, kHeight, color::body);
    c.rect(0, kLowerY, kWidth, kHeight - kLowerY, color::lower);
    c.rect(0, kLowerY - 1, kWidth, 1, color::bodyShade);
    c.rect(0, kLowerY, kWidth, 1, color::bodyLight);
    c.rect(0, 0, kWidth, 2, color::bodyLight);
    c.rect(0, kHeight - 2, kWidth, 2, color::bodyShade);
}

void drawTitle(CDrawContext& context, const layout::Title& i) {
    Canvas c(context);
    const double w = c.text(i.solid, i.x, i.y, i.size, color::print, Align::Left, true);
    const double w2 = c.text(i.striped, i.x + w, i.y, i.size, color::print, Align::Left, true);
    // 後半の文字は、本体の色の横線を重ねて縞にする。
    for (double y = i.y - i.size + 3; y < i.y + 7; y += 3) c.rect(i.x + w, y, w2 + 1, 1, color::body);
}

void drawLouver(CDrawContext& context, const layout::Louver& i) {
    Canvas c(context);
    for (int n = 0; n < i.lines; ++n) {
        c.rect(i.x, i.y + n * i.pitch, i.w, 2, color::groove);
        c.rect(i.x, i.y + n * i.pitch + 2, i.w, 1, color::bodyLight);
    }
}

void drawPanel(CDrawContext& context, const layout::Panel& i) {
    Canvas c(context);
    c.rect(i.x, i.y, i.w, i.h, color::panel);
    c.rect(i.x, i.y, i.w, 1, color::bodyShade);
    c.rect(i.x, i.y, 1, i.h, color::bodyShade);
    c.rect(i.x, i.y + i.h - 1, i.w, 1, color::bodyLight);
    c.rect(i.x + i.w - 1, i.y, 1, i.h, color::bodyLight);
}

void drawSide(CDrawContext& context, const layout::Side& i) {
    Canvas c(context);
    c.text(i.letter, i.x, i.y, i.size, color::print, Align::Center, true);
    c.text(i.sub, i.x, i.y + 19, 11, color::print, Align::Center, true);
}

void drawKnob(CDrawContext& context, const layout::Knob& i, double normalized) {
    Canvas c(context);
    const double x = i.x + i.w / 2, y = i.y + i.h / 2, r = i.w / 2 - 8;
    const auto at = [](double v) { return kPi * (.75 + 1.5 * v); };
    const auto tick = [&](double v, double length, double t) {
        const double a = at(v), dx = std::cos(a), dy = std::sin(a);
        c.line(x + dx * (r + 3), y + dy * (r + 3), x + dx * (r + 3 + length), y + dy * (r + 3 + length), color::print, t);
    };
    const ParamId id = idOf(i.param);
    const double mark = plainToNormalized(id, findParam(id)->defaultPlain);
    for (int n = 0; n <= 10; ++n)
        if (std::fabs(n / 10.0 - mark) > .06) tick(n / 10.0, 4, 1);  // 印のすぐ隣は、二重に見えるので描かない
    tick(mark, 7, 2);  // 初期値の位置は長く太い目盛り
    c.disc(x, y, r, color::knobEdge);
    c.disc(x, y, r - 4, color::knob);
    const double a = at(normalized), dx = std::cos(a), dy = std::sin(a);
    c.line(x + dx * r * .3, y + dy * r * .3, x + dx * (r - 1), y + dy * (r - 1), color::pointer, 3);
    drawValue(context, i, i.y + i.h + 15, normalized);
}

void drawPan(CDrawContext& context, const layout::Pan& i, double normalized) {
    Canvas c(context);
    const double travel = i.w - i.thumb, x0 = i.x + i.thumb / 2;
    constexpr const char* kMarks[] = {"L", "", "C", "", "R"};
    for (int n = 0; n < 5; ++n) {
        const std::string s = kMarks[n];
        const double x = roundHalfUp(x0 + n * .25 * travel);
        c.rect(x, i.y - (s.empty() ? 6 : 9), 1, s.empty() ? 3 : 6, color::print);
        if (!s.empty()) c.text(s, x + .5, i.y - 13, 11, color::print, Align::Center, true);
    }
    c.rect(i.x, i.y, i.w, i.h, color::slot);
    c.rect(roundHalfUp(x0 + travel / 2), i.y + 3, 1, i.h - 6, color::slotMark);  // 中央の印
    const double x = roundHalfUp(i.x + normalized * travel);
    c.rect(x + 2, i.y + 2, i.thumb - 4, i.h - 4, color::bodyLight);
    for (int n = -1; n <= 1; ++n) c.rect(x + i.thumb / 2 + n * 4, i.y + 6, 1, i.h - 12, color::bodyShade);
    drawValue(context, i, i.y + i.h + 25, normalized);
}

void drawHint(CDrawContext& context, const layout::Hint& i) {
    Canvas(context).text(i.text, i.x, i.y, i.size, color::print, Align::Center);
}

namespace {

void drawBackground(CDrawContext& context) {
    drawBody(context);
    for (const auto& i : layout::kTitle) drawTitle(context, i);
    for (const auto& i : layout::kLouver) drawLouver(context, i);
    for (const auto& i : layout::kPanel) drawPanel(context, i);
    for (const auto& i : layout::kSide) drawSide(context, i);
    for (const auto& i : layout::kHint) drawHint(context, i);
}

class BackgroundView final : public CView {
public:
    explicit BackgroundView(const CRect& area) : CView(area) { setMouseEnabled(false); }
    void draw(CDrawContext* context) override {
        drawBackground(*context);
        setDirty(false);
    }
};

}  // namespace

void drawAll(CDrawContext& context, const std::function<double(ParamId)>& normalized) {
    drawBackground(context);
    for (const auto& i : layout::kKnob) drawKnob(context, i, normalized(idOf(i.param)));
    for (const auto& i : layout::kPan) drawPan(context, i, normalized(idOf(i.param)));
}

namespace {

// 操作の量は REQUIREMENTS「操作」の表のとおり。
constexpr double kKnobTravel = 200;  // つまみが端から端まで動く px
constexpr double kFine = 10;         // Shift 中のドラッグは 1/10
constexpr int kNotch = 120;          // ホイールの溜まりは 1/120 刻みの整数で持つ(DESIGN §5.4)

// 1 刻みの量。0.1 の何個ぶんか。
struct WheelStep {
    int normal, fine;
};
WheelStep wheelStep(ParamKind kind) {
    if (kind == ParamKind::Gain) return {5, 1};
    if (kind == ParamKind::Pan) return {50, 10};
    return {10, 1};
}

// ドラッグの位置を進める。n は丸める前の位置、m は普通の量。
// 1/10(fine = 10)は範囲の中だけで効かせ、端より先では普通の量で行き来する(DESIGN §5.4)。
double advance(double n, double m, double fine) {
    if (n < 0 || n > 1) {
        const double back = n < 0 ? -n : 1 - n;                    // 端までの量(符号つき)
        if (m * back <= 0 || std::fabs(m) <= std::fabs(back)) return n + m;  // 外へ向かう、端に着くまで
        m -= back;  // 端に着いた。余りは範囲の中の動き
        n = n < 0 ? 0 : 1;
    }
    n += m / fine;
    if (n > 1) return 1 + (n - 1) * fine;  // 端を越えた分は普通の量に戻す
    return n < 0 ? n * fine : n;
}

}  // namespace

PartView::PartView(const CRect& area, IControlListener* listener, PartHost& host, int param,
                   CCursorType cursor)
    : CControl(area, listener, param), id_(idOf(param)), host_(host), cursor_(cursor) {
    setTransparency(true);
}

void PartView::send(float normalized) {
    setValueNormalized(normalized);
    valueChanged();
    invalid();
}

// 段と端に丸めた値。CControl は値を float で持つ。
float PartView::snap(double normalized) const {
    return static_cast<float>(plainToNormalized(id_, normalizedToPlain(id_, normalized)));
}

// CControl は「Ctrl + 左で初期値に戻す」聞き手を自分に付けていて、部品より先に押下を取る。
// 要求に無い操作なので、押下は聞き手に回さず部品が受ける(DESIGN §5.4)。
void PartView::dispatchEvent(Event& event) {
    if (event.type == EventType::MouseDown) onMouseDownEvent(castMouseDownEvent(event));
    else CControl::dispatchEvent(event);
}

void PartView::onMouseDownEvent(MouseDownEvent& event) {
    if (!event.buttonState.isLeft()) return;
    finishEdit();
    event.consumed = true;
    event.ignoreFollowUpMoveAndUpEvents(true);  // この後の動きは host から受ける
    if (event.clickCount == 2) {
        beginEdit();
        send(static_cast<float>(plainToNormalized(id_, findParam(id_)->defaultPlain)));
        endEdit();
        return;
    }
    last_ = event.mousePosition;
    position_ = getValueNormalized();
    host_.onGrab(*this);
}

void PartView::dragTo(const CPoint& at, bool isFine) {
    position_ = advance(position_, travel(last_, at), isFine ? kFine : 1);
    last_ = at;
    const float next = snap(position_);
    if (next == snap(getValueNormalized())) return;  // 動かなければ、操作の開始も伝えない
    if (!isEditing()) beginEdit();
    send(next);
}

void PartView::onMouseWheelEvent(MouseWheelEvent& event) {
    event.consumed = true;
    if (host_.ignoresWheel()) return;
    const bool isFine = event.modifiers.has(ModifierKey::Shift);
    if (isFine != isWheelFine_) wheel_ = 0;
    isWheelFine_ = isFine;
    // 縦は奥へ、横は右へ回すと増える
    wheel_ += static_cast<int>(std::lround((event.deltaY + event.deltaX) * kNotch));
    const int steps = wheel_ / kNotch;
    if (steps == 0) return;
    wheel_ -= steps * kNotch;
    const WheelStep step = wheelStep(findParam(id_)->kind);
    // 画面に出ている数字(小数 1 桁)から数える。見えない端数を残すと、下げ切っても端の値に届かない(DESIGN §5.4)
    const double tenths = std::round(normalizedToPlain(id_, shownValue()) * 10) + steps * (isFine ? step.fine : step.normal);
    const float next = snap(plainToNormalized(id_, tenths / 10));
    if (next == snap(getValueNormalized())) return;
    onMouseWheelEditing(this);
    send(next);
}

void PartView::onMouseEnterEvent(MouseEnterEvent&) { host_.onHover(this); }

void PartView::onMouseExitEvent(MouseExitEvent&) {
    wheel_ = 0;  // 溜めた分は、部品から出たら捨てる
    host_.onHover(nullptr);
}

KnobView::KnobView(const CRect& area, IControlListener* listener, PartHost& host, const layout::Knob& item)
    : PartView(area, listener, host, item.param, kCursorVSize), item_(item) {}

void KnobView::draw(CDrawContext* context) {
    drawKnob(*context, item_, shownValue());
    setDirty(false);
}

double KnobView::travel(const CPoint& from, const CPoint& to) const { return (from.y - to.y) / kKnobTravel; }

PanView::PanView(const CRect& area, IControlListener* listener, PartHost& host, const layout::Pan& item)
    : PartView(area, listener, host, item.param, kCursorHSize), item_(item) {}

void PanView::draw(CDrawContext* context) {
    drawPan(*context, item_, shownValue());
    setDirty(false);
}

double PanView::travel(const CPoint& from, const CPoint& to) const {
    return (to.x - from.x) / (item_.w - item_.thumb);
}

namespace {

template <class Item, std::size_t N>
const Item* findItem(const Item (&items)[N], std::int32_t param) {
    const auto it = std::find_if(std::begin(items), std::end(items),
                                 [param](const Item& i) { return i.param == param; });
    return it != std::end(items) ? it : nullptr;
}

}  // namespace

CView* createPart(const std::string& name, const CRect& area, IControlListener* listener, PartHost& host,
                  std::int32_t tag) {
    if (name == "background") return new BackgroundView(area);
    if (name == "knob") {
        if (const auto* i = findItem(layout::kKnob, tag)) return new KnobView(area, listener, host, *i);
    } else if (name == "pan") {
        if (const auto* i = findItem(layout::kPan, tag)) return new PanView(area, listener, host, *i);
    }
    return nullptr;
}

}  // namespace spn::gui
