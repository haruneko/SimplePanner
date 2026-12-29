#include <algorithm>
#include <cmath>
#include <cstddef>
#include <initializer_list>
#include <limits>
#include <utility>
#include <vector>

#include "alloc_counter.h"
#include "doctest.h"
#include "signals.h"
#include "spn/panner.h"

using namespace spn;

namespace {

struct Setting {
    ParamId id;
    double plain;
};
using Settings = std::vector<Setting>;

struct Stereo {
    Signal left, right;
    explicit Stereo(std::size_t n) : left(n, 99.0f), right(n, 99.0f) {}
    Stereo(Signal l, Signal r) : left(std::move(l)), right(std::move(r)) {}
    bool operator==(const Stereo& o) const { return left == o.left && right == o.right; }
};

int size(const Signal& s) { return static_cast<int>(s.size()); }

void apply(Panner& panner, const Settings& settings) {
    for (const Setting& s : settings) panner.setParam(s.id, s.plain);
}

Stereo run(Panner& panner, const Signal& l, const Signal& r) {
    Stereo out(l.size());
    panner.process(l.data(), r.data(), out.left.data(), out.right.data(), size(l));
    return out;
}

// 最初から設定してある状態で通す。
Stereo run(const Settings& settings, const Signal& l, const Signal& r, double rate = 48000.0) {
    Panner panner;
    panner.prepare(rate);
    apply(panner, settings);
    return run(panner, l, r);
}

// samples だけ遅らせて gain 倍した音。
Signal shifted(const Signal& in, std::size_t samples, double gain = 1.0) {
    Signal out(in.size(), 0.0f);
    for (std::size_t i = samples; i < in.size(); ++i) out[i] = static_cast<float>(gain * in[i - samples]);
    return out;
}

double largestError(const Signal& a, const Signal& b) {
    double e = 0.0;
    for (std::size_t i = 0; i < a.size(); ++i) e = std::max(e, std::fabs(double(a[i]) - b[i]));
    return e;
}

const double kHalfPower = std::sqrt(0.5);

// 端でも中央でもない、どの係数も 0 や 1 にならない設定。
const Settings kUneven{{ParamId::LGain, -4.0}, {ParamId::LPan, -30.0}, {ParamId::LDelay, 3.0},
                       {ParamId::RGain, 2.5},  {ParamId::RPan, 40.0},  {ParamId::RDelay, 7.7}};

}  // namespace

TEST_CASE("初期状態では何も変えない") {
    const Signal l = noise(1), r = noise(2);
    Signal outL(l.size(), 99.0f), outR(l.size(), 99.0f);
    Panner{}.process(l.data(), r.data(), outL.data(), outR.data(), size(l));
    CHECK((outL == l));
    CHECK((outR == r));
}

TEST_CASE("初期状態では何も変えない: 入力と出力が同じ場所") {
    const Signal l = noise(1), r = noise(2);
    Signal a = l, b = r;
    SUBCASE("そのまま") {
        Panner{}.process(a.data(), b.data(), a.data(), b.data(), size(a));
        CHECK((a == l));
        CHECK((b == r));
    }
    SUBCASE("左右が入れ違い") {
        Panner{}.process(a.data(), b.data(), b.data(), a.data(), size(a));
        CHECK((b == l));
        CHECK((a == r));
    }
}

TEST_CASE("モノラルの入力: 出力の左右それぞれが入力と一致する") {
    const Signal in = noise(3);
    Signal a = in, b(in.size(), 99.0f);
    SUBCASE("出力の左が入力と同じ場所") {
        Panner{}.process(a.data(), a.data(), a.data(), b.data(), size(a));
    }
    SUBCASE("出力の右が入力と同じ場所") {
        Panner{}.process(a.data(), a.data(), b.data(), a.data(), size(a));
    }
    CHECK((a == in));
    CHECK((b == in));
}

TEST_CASE("nullptr の入力は無音として扱い、出力は全部書く") {
    const Signal in = noise(4);
    const Signal silence(in.size(), 0.0f);
    Signal outL(in.size(), 99.0f), outR(in.size(), 99.0f);
    SUBCASE("左だけ無い") {
        Panner{}.process(nullptr, in.data(), outL.data(), outR.data(), size(in));
        CHECK((outL == silence));
        CHECK((outR == in));
    }
    SUBCASE("右だけ無い") {
        Panner{}.process(in.data(), nullptr, outL.data(), outR.data(), size(in));
        CHECK((outL == in));
        CHECK((outR == silence));
    }
    SUBCASE("両方無い") {
        Panner{}.process(nullptr, nullptr, outL.data(), outR.data(), size(in));
        CHECK((outL == silence));
        CHECK((outR == silence));
    }
}

TEST_CASE("初期状態では何も変えない: 10 秒ぶん") {
    const Signal l = noise(11, 480000), r = noise(12, 480000);
    CHECK((run(Settings{}, l, r) == Stereo(l, r)));
    // 入力と出力が同じ場所
    Signal a = l, b = r;
    Panner panner;
    panner.prepare(44100.0);
    panner.process(a.data(), b.data(), a.data(), b.data(), size(a));
    CHECK((a == l));
    CHECK((b == r));
}

TEST_CASE("初期値を正規化値と往復させて渡しても、何も変えない") {
    Settings defaults;
    for (const ParamInfo& p : paramTable()) {
        defaults.push_back({p.id, normalizedToPlain(p.id, plainToNormalized(p.id, p.defaultPlain))});
    }
    const Signal l = noise(13, 48000), r = noise(14, 48000);
    CHECK((run(defaults, l, r) == Stereo(l, r)));
}

TEST_CASE("Delay の上限がパラメータ表と一致する") {
    CHECK(findParam(ParamId::LDelay)->maxPlain == Panner::kMaxDelayMs);
    CHECK(findParam(ParamId::RDelay)->maxPlain == Panner::kMaxDelayMs);
}

TEST_CASE("単発の音が、式どおりの位置と大きさで出る") {
    Signal l(4800, 0.0f), r(4800, 0.0f);
    l[100] = 1.0f;
    r[200] = 1.0f;
    const Stereo out = run(kUneven, l, r);
    // 3.0 ms = 144、7.7 ms = 369.6 → 370 サンプル
    const auto expected = [](double db, double pan) {
        const double angle = (pan + 100.0) / 200.0 * kTwoPi / 4.0, g = std::pow(10.0, db / 20.0);
        return std::pair<double, double>(g * std::cos(angle), g * std::sin(angle));
    };
    const auto fromL = expected(-4.0, -30.0), fromR = expected(2.5, 40.0);
    for (std::size_t i = 0; i < l.size(); ++i) {
        const auto& e = i == 244 ? fromL : i == 570 ? fromR : std::pair<double, double>(0.0, 0.0);
        REQUIRE(out.left[i] == doctest::Approx(e.first).epsilon(1e-6));
        REQUIRE(out.right[i] == doctest::Approx(e.second).epsilon(1e-6));
    }
}

TEST_CASE("左右を入れ替えた設定と入力で、左右を入れ替えた結果になる") {
    const Settings swapped{{ParamId::RGain, -4.0}, {ParamId::RPan, 30.0},  {ParamId::RDelay, 3.0},
                           {ParamId::LGain, 2.5},  {ParamId::LPan, -40.0}, {ParamId::LDelay, 7.7}};
    const Signal a = noise(15), b = noise(16);
    const Stereo x = run(kUneven, a, b), y = run(swapped, b, a);
    CHECK(largestError(x.left, y.right) <= 1e-6);
    CHECK(largestError(x.right, y.left) <= 1e-6);
}

TEST_CASE("片方の側の設定を変えても、もう片方の音に影響しない") {
    const Signal in = noise(17, 9600), silence(9600, 0.0f);
    const auto check = [&](const Signal& l, const Signal& r, ParamId gain, ParamId pan, ParamId delay) {
        Panner still, moving;
        for (Panner* p : {&still, &moving}) {
            p->prepare(48000.0);
            apply(*p, kUneven);
        }
        const Stereo expected = run(still, l, r);
        Stereo out(l.size());
        for (std::size_t from = 0; from < l.size(); from += 100) {
            const double x = static_cast<double>(from % 1000) / 1000.0;
            moving.setParam(gain, -60.0 + 66.0 * x);
            moving.setParam(pan, -100.0 + 200.0 * x);
            moving.setParam(delay, 50.0 * x);
            moving.process(&l[from], &r[from], &out.left[from], &out.right[from], 100);
        }
        CHECK((out == expected));
    };
    SUBCASE("左を変えても右の音は同じ") { check(silence, in, ParamId::LGain, ParamId::LPan, ParamId::LDelay); }
    SUBCASE("右を変えても左の音は同じ") { check(in, silence, ParamId::RGain, ParamId::RPan, ParamId::RDelay); }
}

TEST_CASE("入力と出力がどの組み合わせで同じ場所でも、別の場所の時と同じ結果になる") {
    // 係数が 0 や 1 だと、書いた後に読み直す誤りを見つけられない
    const Signal l = noise(18), r = noise(19);
    Panner panner;
    panner.prepare(48000.0);
    apply(panner, kUneven);
    Signal a = l, b = r, other(l.size(), 99.0f);
    SUBCASE("そのまま") {
        const Stereo expected = run(kUneven, l, r);
        panner.process(a.data(), b.data(), a.data(), b.data(), size(a));
        CHECK((Stereo(a, b) == expected));
    }
    SUBCASE("左右が入れ違い") {
        const Stereo expected = run(kUneven, l, r);
        panner.process(a.data(), b.data(), b.data(), a.data(), size(a));
        CHECK((Stereo(b, a) == expected));
    }
    SUBCASE("モノラルの入力で、出力の左が同じ場所") {
        const Stereo expected = run(kUneven, l, l);
        panner.process(a.data(), a.data(), a.data(), other.data(), size(a));
        CHECK((Stereo(a, other) == expected));
    }
    SUBCASE("モノラルの入力で、出力の右が同じ場所") {
        const Stereo expected = run(kUneven, l, l);
        panner.process(a.data(), a.data(), other.data(), a.data(), size(a));
        CHECK((Stereo(other, a) == expected));
    }
}

TEST_CASE("左右に同じ音で両方を中央に置くと、入力の 2 × √½ 倍になる。抑えない") {
    const Signal in = noise(20);
    const Settings center{{ParamId::LPan, 0.0}, {ParamId::RPan, 0.0}};
    Panner panner;
    panner.prepare(48000.0);
    apply(panner, center);
    Stereo out(in.size());
    panner.process(in.data(), in.data(), out.left.data(), out.right.data(), size(in));
    CHECK((out.left == out.right));
    CHECK(largestError(out.left, shifted(in, 0, 2.0 * kHalfPower)) <= 1e-6);

    const Signal full(256, 1.0f);
    const Stereo loud = run({{ParamId::LPan, 0.0}, {ParamId::RPan, 0.0}, {ParamId::LGain, 6.0}, {ParamId::RGain, 6.0}}, full, full);
    for (const Signal* s : {&loud.left, &loud.right}) {
        for (float x : *s) REQUIRE(x == doctest::Approx(2.0 * kHalfPower * std::pow(10.0, 0.3)));
    }
}

TEST_CASE("ハース効果が 1 操作: R Delay だけで、右の出力だけが遅れる") {
    const Signal in = noise(21);
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        const Stereo out = run({{ParamId::RDelay, 15.0}}, in, in, rate);
        CHECK((out.left == in));
        CHECK((out.right == shifted(in, static_cast<std::size_t>(std::floor(rate * 0.015 + 0.5)))));
    }
}

TEST_CASE("Gain の一番下は無音、Pan で左右を入れ替えられる") {
    const Signal l = noise(22), r = noise(23), silence(l.size(), 0.0f);
    CHECK((run({{ParamId::LGain, -60.0}}, l, r) == Stereo(silence, r)));
    CHECK((run({{ParamId::RGain, -60.0}}, l, r) == Stereo(l, silence)));
    CHECK((run({{ParamId::LPan, 100.0}}, l, silence) == Stereo(silence, l)));
    CHECK((run({{ParamId::LPan, 100.0}, {ParamId::RPan, -100.0}}, l, r) == Stereo(r, l)));
}

TEST_CASE("setParam: 範囲外は丸め、非数は初期値、未知の ID は無視") {
    const Signal l = noise(24), r = noise(25);
    CHECK((run({{ParamId::LGain, 99.0}, {ParamId::LPan, 999.0}, {ParamId::LDelay, 999.0}}, l, r) ==
           run({{ParamId::LGain, 6.0}, {ParamId::LPan, 100.0}, {ParamId::LDelay, 50.0}}, l, r)));
    const double nan = std::numeric_limits<double>::quiet_NaN();
    Settings odd{{static_cast<ParamId>(0), 1.0}, {static_cast<ParamId>(103), 1.0}, {static_cast<ParamId>(999), 1.0}};
    for (const ParamInfo& p : paramTable()) odd.push_back({p.id, nan});
    CHECK((run(odd, l, r) == Stereo(l, r)));
}

TEST_CASE("Pan をどう動かしても、その音のパワーが変わらない") {
    const auto check = [](Panner& panner, double gain, std::size_t n) {
        const Signal dc(n, 1.0f), silence(n, 0.0f);
        const Stereo out = run(panner, dc, silence);
        for (std::size_t i = 0; i < n; ++i) {
            const double l = out.left[i], r = out.right[i];
            REQUIRE(std::sqrt(l * l + r * r) == doctest::Approx(gain).epsilon(1e-6));
        }
    };
    for (double to : {100.0, 0.0, -30.0, 63.0}) {
        for (double gain : {0.0, -12.0}) {
            CAPTURE(to);
            Panner panner;
            panner.prepare(48000.0);
            panner.setParam(ParamId::LGain, gain);
            const double g = std::pow(10.0, gain / 20.0);
            check(panner, g, 1);
            panner.setParam(ParamId::LPan, to);
            check(panner, g, 300);  // 動いている途中で、また変える
            panner.setParam(ParamId::LPan, -to);
            check(panner, g, 2000);
        }
    }
}

TEST_CASE("Gain と Pan の変化は滑らかで、20 ms で目標に着く") {
    for (double rate : {44100.0, 48000.0, 96000.0}) {
        const int n = static_cast<int>(std::floor(rate * 0.02 + 0.5));
        const Signal dc(static_cast<std::size_t>(2 * n), 1.0f), silence(dc.size(), 0.0f);
        for (const Setting& change : Settings{{ParamId::LGain, -60.0}, {ParamId::LGain, 6.0}, {ParamId::LPan, 100.0}}) {
            Panner panner;
            panner.prepare(rate);
            run(panner, Signal(1, 1.0f), Signal(1, 0.0f));
            panner.setParam(change.id, change.plain);
            const Stereo out = run(panner, dc, silence);
            const Stereo target = run(Settings{change}, dc, silence, rate);
            const double before[] = {1.0, 0.0};
            const Signal* const outs[] = {&out.left, &out.right};
            const Signal* const targets[] = {&target.left, &target.right};
            for (int ch = 0; ch < 2; ++ch) {
                const Signal& s = *outs[ch];
                const double goal = targets[ch]->back();
                double previous = before[ch], largest = 0.0;
                for (float x : s) {
                    largest = std::max(largest, std::fabs(x - previous));
                    previous = x;
                }
                // 定位は角度を直線で動かすので、係数の傾きは最大で π/2 倍になる
                const double steepest = change.id == ParamId::LPan ? kTwoPi / 4.0 : 1.0;
                CHECK(largest <= steepest * std::fabs(goal - before[ch]) / n + 1e-6);
                for (std::size_t i = static_cast<std::size_t>(n - 1); i < s.size(); ++i) REQUIRE(s[i] == goal);
                if (goal != before[ch]) CHECK(s[static_cast<std::size_t>(n - 2)] != goal);
            }
        }
    }
}

TEST_CASE("鳴らし始めは、最初のサンプルから設定どおり") {
    const Signal l = noise(26, 9600), r = noise(27, 9600);
    const Stereo expected = run(kUneven, l, r);
    const Settings other{{ParamId::LGain, 5.0}, {ParamId::LPan, 80.0}, {ParamId::LDelay, 41.0}, {ParamId::RDelay, 50.0}};
    Panner panner;
    SUBCASE("設定してから prepare") {
        apply(panner, kUneven);
        panner.prepare(48000.0);
        CHECK((run(panner, l, r) == expected));
    }
    SUBCASE("prepare → 設定") {
        panner.prepare(48000.0);
        apply(panner, other);
        apply(panner, kUneven);
        panner.process(nullptr, nullptr, nullptr, nullptr, 0);  // 長さ 0 では、まだ鳴らし始めていない
        apply(panner, kUneven);
        CHECK((run(panner, l, r) == expected));
    }
    SUBCASE("鳴らした後に reset → 設定") {
        panner.prepare(48000.0);
        apply(panner, other);
        run(panner, l, r);
        panner.reset();
        apply(panner, kUneven);
        CHECK((run(panner, l, r) == expected));
    }
    SUBCASE("鳴らした後に設定 → reset") {
        panner.prepare(48000.0);
        apply(panner, other);
        run(panner, l, r);
        apply(panner, kUneven);
        panner.reset();
        CHECK((run(panner, l, r) == expected));
    }
    SUBCASE("サンプルレートを変えて prepare し直しても、設定が残る") {
        panner.prepare(96000.0);
        apply(panner, kUneven);
        run(panner, l, r);
        panner.prepare(48000.0);
        CHECK((run(panner, l, r) == expected));
    }
}

TEST_CASE("startFresh: 次の音から設定どおりになり、遅延に入っている音は消えない") {
    const Signal before = noise(34, 9600), l = noise(35, 9600), r = noise(36, 9600);
    Panner panner;
    panner.prepare(48000.0);
    run(panner, before, before);
    panner.setParam(ParamId::RDelay, 50.0);  // 動いている途中
    panner.startFresh();
    apply(panner, kUneven);  // 後から届いた値も、滑らかにせずすぐ効く
    const Stereo out = run(panner, l, r);

    Panner always;
    always.prepare(48000.0);
    apply(always, kUneven);
    run(always, before, before);
    CHECK((out == run(always, l, r)));

    apply(panner, {{ParamId::LGain, -60.0}});  // その後の変更は滑らか
    CHECK(run(panner, l, r).left[0] != run(Settings{{ParamId::LGain, -60.0}}, l, r).left[0]);
}

TEST_CASE("区切る大きさに左右されず、何度やっても同じ") {
    const Signal l = noise(28, 48000), r = noise(29, 48000);
    const struct { int at; ParamId id; double plain; } changes[] = {
        {0, ParamId::RDelay, 15.0},   {1, ParamId::LGain, -12.0},   {500, ParamId::RDelay, 40.0},
        {501, ParamId::LPan, 0.0},    {4096, ParamId::LDelay, 0.3}, {9000, ParamId::RDelay, 0.0},
        {9100, ParamId::RGain, -60.0}, {9101, ParamId::RPan, -73.0}, {20000, ParamId::RGain, 6.0},
        {20000, ParamId::RDelay, 50.0},
    };
    const auto render = [&](int block) {
        Panner panner;
        panner.prepare(48000.0);
        Stereo out(l.size());
        const int end = size(l);
        const auto* change = std::begin(changes);
        for (int now = 0; now < end;) {
            for (; change != std::end(changes) && change->at == now; ++change) {
                panner.setParam(change->id, change->plain);
            }
            int next = std::min(end, (now / block + 1) * block);
            if (change != std::end(changes)) next = std::min(next, change->at);
            const auto at = static_cast<std::size_t>(now);
            panner.process(&l[at], &r[at], &out.left[at], &out.right[at], next - now);
            now = next;
        }
        return out;
    };
    const Stereo whole = render(size(l));
    for (int block : {1, 7, 64, 512, 4096, size(l)}) {
        CAPTURE(block);
        CHECK((render(block) == whole));
    }
}

TEST_CASE("余韻: tailSamplesFor を過ぎたら厳密に 0、その前は音がある") {
    CHECK(Panner::tailSamplesFor(44100.0) == 2213);
    CHECK(Panner::tailSamplesFor(48000.0) == 2408);
    CHECK(Panner::tailSamplesFor(11025.0) == 560);
    CHECK(Panner::tailSamplesFor(0.0) == 0);
    CHECK(Panner::tailSamplesFor(-1.0) == 0);

    for (double rate : {44100.0, 48000.0, 96000.0}) {
        // 音を止めるまでに動かした長さ。0 なら止まったまま、ほかは動いている最中に止める
        for (int movedFor : {0, 1, 100, 1000, 9000}) {
            for (double to : {0.0, 49.0}) {
                CAPTURE(rate);
                CAPTURE(movedFor);
                CAPTURE(to);
                Panner panner;
                panner.prepare(rate);
                panner.setParam(ParamId::LDelay, 50.0);
                const Signal warm = noise(30, 20000);
                run(panner, warm, warm);
                if (movedFor > 0) {
                    panner.setParam(ParamId::LDelay, to);
                    const Signal more = noise(31, static_cast<std::size_t>(movedFor));
                    run(panner, more, more);
                }
                const int tail = Panner::tailSamplesFor(rate);
                Signal left(static_cast<std::size_t>(tail + 5000), 99.0f), right = left;
                panner.process(nullptr, nullptr, left.data(), right.data(), size(left));
                const auto begin = left.begin() + tail;
                CHECK(std::all_of(begin, left.end(), [](float x) { return x == 0.0f; }));
                if (movedFor == 0) CHECK(left[static_cast<std::size_t>(tail - 8 - 1)] != 0.0f);
            }
        }
    }
}

TEST_CASE("reset の後、前の音の残りが出ない") {
    Panner panner;
    panner.prepare(48000.0);
    apply(panner, kUneven);
    const Signal in = noise(32), silence(in.size(), 0.0f);
    run(panner, in, in);
    panner.reset();
    CHECK((run(panner, silence, silence) == Stereo(silence, silence)));
}

TEST_CASE("process、setParam、reset の最中に確保しない") {
    Panner panner;
    panner.prepare(48000.0);
    const Signal in = noise(33);
    Stereo out(in.size());
    const long before = allocationCount();
    for (double x : {0.0, 0.3, 1.0}) {
        for (const ParamInfo& p : paramTable()) panner.setParam(p.id, normalizedToPlain(p.id, x));
        panner.process(in.data(), in.data(), out.left.data(), out.right.data(), size(in));
    }
    panner.reset();
    panner.process(nullptr, nullptr, out.left.data(), out.right.data(), size(in));
    CHECK(allocationCount() == before);
}
