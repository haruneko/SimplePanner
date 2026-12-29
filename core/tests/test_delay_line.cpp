#include "delay_line.h"
#include "doctest.h"

#include <algorithm>
#include <cmath>
#include <functional>
#include <initializer_list>
#include <string>
#include <vector>

#include "alloc_counter.h"
#include "signals.h"
#include "spn/panner.h"

using namespace spn;

namespace {

constexpr double kRates[] = {44100.0, 48000.0, 96000.0};

// 時刻 t(秒)での遅れの指定(ミリ秒)。動かし始めは t = 0。
struct Scene {
    std::string name;
    double seconds;                       // 動かし始めてから見る長さ
    std::function<double(double)> delayMs;
};

double lerp(double from, double to, double x) { return from + (to - from) * std::clamp(x, 0.0, 1.0); }

// 決まった間隔でしか届かない操作(60 Hz のドラッグなど)。0 の前は最初の値のまま
double held(double t, double interval) { return std::floor(t / interval + 1e-9) * interval; }

// DESIGN §2.3 の表の場面。
const std::vector<Scene>& scenes() {
    static const std::vector<Scene> all{
        {"連続 0→20 ms / 1 秒", 1.2, [](double t) { return lerp(0, 20, t); }},
        {"遅いドラッグ 0→20 ms / 1 秒", 1.2, [](double t) { return lerp(0, 20, held(t, 1 / 60.0)); }},
        {"速いドラッグ 0→20 ms / 0.1 秒", 0.5, [](double t) { return lerp(0, 20, held(t, 1 / 60.0) / 0.1); }},
        {"戻すドラッグ 20→0 ms / 0.3 秒", 0.6, [](double t) { return lerp(20, 0, held(t, 1 / 60.0) / 0.3); }},
        {"一度に 0→15 ms", 0.3, [](double t) { return t < 0 ? 0.0 : 15.0; }},
        {"一度に 50→0 ms", 0.7, [](double t) { return t < 0 ? 50.0 : 0.0; }},
        {"ホイール 1 ms ずつ 3→8 ms", 0.6, [](double t) { return t < 0 ? 3.0 : std::min(8.0, 4.0 + std::floor(t / 0.08)); }},
        {"オートメーションの段 1 ms / 10 ms", 0.6, [](double t) { return t < 0 ? 0.0 : std::min(20.0, 1.0 + std::floor(t / 0.01)); }},
    };
    return all;
}

const Scene kUp{"0→1 ms", 0.1, [](double t) { return t < 0 ? 0.0 : 1.0; }};
const Scene kDown{"1→0 ms", 0.1, [](double t) { return t < 0 ? 1.0 : 0.0; }};

// 場面どおりに動かした出力。動かし始めの前に 0.1 秒流し、遅延を音で満たしておく。
constexpr double kLeadSeconds = 0.1;

std::size_t leadSamples(double rate) { return static_cast<std::size_t>(rate * kLeadSeconds); }

template <typename Input>
std::vector<double> play(const Scene& scene, double rate, Input&& input) {
    DelayLine line;
    line.prepare(rate);
    line.setDelayMs(scene.delayMs(-1.0));
    line.snap();
    const std::size_t lead = leadSamples(rate);
    std::vector<double> out(lead + static_cast<std::size_t>(rate * scene.seconds));
    for (std::size_t i = 0; i < out.size(); ++i) {
        const double t = (static_cast<double>(i) - static_cast<double>(lead)) / rate;
        line.setDelayMs(scene.delayMs(t));
        out[i] = line.process(input(i));
    }
    return out;
}

struct Range {
    double min = 1e9, max = -1e9;
    void add(double v) { min = std::min(min, v); max = std::max(max, v); }
};

// 大きさ(包絡)。同じ動かし方の 2 本に sin と cos を入れて √(a² + b²) を見る(DESIGN §7.1)。
Range envelope(const Scene& scene, double rate, double hz) {
    const auto phase = [&](std::size_t i) { return kTwoPi * hz * static_cast<double>(i) / rate; };
    const auto a = play(scene, rate, [&](std::size_t i) { return static_cast<float>(std::sin(phase(i))); });
    const auto b = play(scene, rate, [&](std::size_t i) { return static_cast<float>(std::cos(phase(i))); });
    Range r;
    for (std::size_t i = leadSamples(rate); i < a.size(); ++i) r.add(std::hypot(a[i], b[i]));
    return r;
}

std::vector<double> playSine(const Scene& scene, double rate, double hz) {
    return play(scene, rate, [&](std::size_t i) {
        return static_cast<float>(std::sin(kTwoPi * hz * static_cast<double>(i) / rate));
    });
}

// ゼロ交差の間隔から求めた、元の周波数に対する比。
Range pitchRatio(const std::vector<double>& out, std::size_t from, double rate, double hz) {
    Range r;
    double previous = -1.0;
    for (std::size_t i = from; i < out.size(); ++i) {
        const double x = out[i - 1], y = out[i];
        if ((x < 0.0) == (y < 0.0)) continue;
        const double at = static_cast<double>(i - 1) + x / (x - y);
        if (previous >= 0.0) r.add(rate / (2.0 * (at - previous)) / hz);
        previous = at;
    }
    return r;
}

double largestDifference(const std::vector<double>& out, std::size_t from) {
    double d = 0.0;
    for (std::size_t i = from; i < out.size(); ++i) d = std::max(d, std::fabs(out[i] - out[i - 1]));
    return d;
}

// 大きさ 1 の正弦波が止まっている時の、隣り合うサンプルの差の最大。
double steadyDifference(double rate, double hz) { return 2.0 * std::sin(kTwoPi / 2 * hz / rate); }

int roundedSamples(double ms, double rate) { return static_cast<int>(std::floor(ms * rate / 1000.0 + 0.5)); }

}  // namespace

TEST_CASE("delay: 止まっていれば、四捨五入したサンプル数だけ遅れた同じ音") {
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        const Signal in = noise(1, static_cast<std::size_t>(rate * 0.12));
        for (double ms : {0.0, 0.01, 0.1, 1.0, 12.34, 15.0, 33.3, 49.99, 50.0}) {
            CAPTURE(rate);
            CAPTURE(ms);
            DelayLine line;
            line.prepare(rate);
            line.setDelayMs(ms);
            line.snap();
            const int d = roundedSamples(ms, rate);
            bool same = true;
            for (int i = 0; i < static_cast<int>(in.size()); ++i) {
                const auto at = static_cast<std::size_t>(i);
                same &= line.process(in[at]) == (i < d ? 0.0f : in[at - static_cast<std::size_t>(d)]);
            }
            CHECK(same);
        }
    }
}

TEST_CASE("delay: 動かした後、決めた長さで止まり、そこから補間の残らない同じ音") {
    const struct { double from, to, moveMs; } moves[] = {
        {0, 15, 150}, {15, 0, 150}, {0, 50, 500}, {50, 0, 500}, {0, 1, 50}, {10, 11, 50}, {50, 49, 50},
    };
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        for (const auto& m : moves) {
            CAPTURE(rate);
            CAPTURE(m.from);
            CAPTURE(m.to);
            const Scene scene{"", 0.7, [&](double t) { return t < 0 ? m.from : m.to; }};
            const std::size_t lead = leadSamples(rate);
            const Signal in = noise(2, lead + static_cast<std::size_t>(rate * scene.seconds));
            const auto out = play(scene, rate, [&](std::size_t i) { return in[i]; });
            const auto d = static_cast<std::size_t>(roundedSamples(m.to, rate));
            std::size_t settled = out.size();
            while (settled > lead && out[settled - 1] == in[settled - 1 - d]) --settled;
            const double ms = static_cast<double>(settled - lead) * 1000.0 / rate;
            CHECK(std::fabs(ms - m.moveMs) <= 1.0);
        }
    }
}

TEST_CASE("delay: 動かしている間、音の大きさが揺れない") {
    for (double rate : kRates) {
        for (const Scene& scene : scenes()) {
            for (double hz : {217.0, 997.0, 4999.0}) {
                const Range r = envelope(scene, rate, hz);
                INFO(rate, " Hz ", scene.name, " ", hz, " Hz: ", r.min, "〜", r.max);
                CHECK(r.min >= 0.93);
                CHECK(r.max <= 1.07);
            }
        }
    }
}

TEST_CASE("delay: 動かしている間、白色雑音の大きさが揺れない") {
    for (double rate : kRates) {
        for (const Scene& scene : scenes()) {
            const std::size_t lead = leadSamples(rate);
            const Signal in = noise(3, lead + static_cast<std::size_t>(rate * scene.seconds));
            const auto out = play(scene, rate, [&](std::size_t i) { return in[i]; });
            const auto window = static_cast<std::size_t>(rate * 0.02);
            Range r;
            for (std::size_t from = lead; from + window <= out.size(); from += window) {
                double a = 0.0, b = 0.0;
                for (std::size_t i = from; i < from + window; ++i) {
                    a += out[i] * out[i];
                    b += static_cast<double>(in[i]) * in[i];
                }
                r.add(std::sqrt(a / b));
            }
            INFO(rate, " Hz ", scene.name, ": ", r.min, "〜", r.max);
            CHECK(r.min >= 0.85);
            CHECK(r.max <= 1.10);
        }
    }
}

TEST_CASE("delay: 動かしている間の音程が、決めた範囲に収まる") {
    for (double rate : kRates) {
        for (const Scene& scene : scenes()) {
            const Range r = pitchRatio(playSine(scene, rate, 997.0), leadSamples(rate), rate, 997.0);
            INFO(rate, " Hz ", scene.name, ": ", r.min, "〜", r.max);
            CHECK(r.min >= 0.88);
            CHECK(r.max <= 1.12);
        }
    }
}

// 一度の飛びで動いている間の、理想の遅れ sin(ω(t - d(t))) との差。信号の実効値に対する dB。
// 読み位置は一定の速さで動くので、理想の遅れは式で書ける(DESIGN §2.3)。
double movingErrorDb(double fromMs, double toMs, double rate, double hz) {
    const Scene scene{"", 0.7, [&](double t) { return t < 0 ? fromMs : toMs; }};
    const auto out = playSine(scene, rate, hz);
    const double from = roundedSamples(fromMs, rate);
    const double distance = roundedSamples(toMs, rate) - from;
    const double samples = std::max(std::round(rate * Panner::kDelayGlideMs / 1000.0),
                                    std::ceil(std::fabs(distance) / Panner::kDelayMaxRate));
    const std::size_t lead = leadSamples(rate);
    double sum = 0.0;
    for (int k = 1; k <= static_cast<int>(samples); ++k) {
        const std::size_t i = lead + static_cast<std::size_t>(k) - 1;
        const double delay = from + distance * k / samples;
        const double error = out[i] - std::sin(kTwoPi * hz * (static_cast<double>(i) - delay) / rate);
        sum += error * error;
    }
    return 10.0 * std::log10(sum / samples / 0.5);
}

TEST_CASE("delay: 動かしている間、ザラザラした音が乗らない") {
    const struct { double from, to; } moves[] = {{5, 20}, {20, 5}, {10, 11}};
    for (double rate : kRates) {
        for (const auto& m : moves) {
            for (double hz : {997.0, 4999.0, 9973.0}) {
                const double db = movingErrorDb(m.from, m.to, rate, hz);
                INFO(rate, " Hz ", m.from, "→", m.to, " ms ", hz, " Hz: ", db, " dB");
                CHECK(db <= -75.0);
            }
        }
    }
}

TEST_CASE("delay: 0 ms の近くを通る時の高域の揺れが、書いた範囲に収まり、音が飛ばない") {
    for (double rate : kRates) {
        for (const Scene* scene : {&kUp, &kDown}) {
            const Range mid = envelope(*scene, rate, 9973.0);
            const Range high = envelope(*scene, rate, 14983.0);
            INFO(rate, " Hz ", scene->name, ": 9973 Hz ", mid.min, "〜", mid.max, "、14983 Hz ", high.min, "〜", high.max);
            CHECK(mid.min >= 0.82);
            CHECK(mid.max <= 1.20);
            CHECK(high.min >= 0.65);
            CHECK(high.max <= 1.20);
            for (double hz : {217.0, 997.0, 4999.0, 9973.0, 14983.0}) {
                CAPTURE(hz);
                CHECK(largestDifference(playSine(*scene, rate, hz), leadSamples(rate)) <=
                      1.25 * steadyDifference(rate, hz));
            }
        }
    }
}

TEST_CASE("delay: 動いている途中で目標が変わっても、着地しても、読み位置が途切れない") {
    // 途中で折り返す、さらに先へ、短い間隔で行ったり来たり
    const Scene changes[] = {
        {"折り返し", 0.6, [](double t) { return t < 0 ? 5.0 : t < 0.07 ? 25.0 : 5.0; }},
        {"さらに先へ", 0.8, [](double t) { return t < 0 ? 5.0 : t < 0.03 ? 15.0 : 45.0; }},
        {"行ったり来たり", 0.8, [](double t) { return t < 0 || t > 0.5 ? 5.0 : std::fmod(t, 0.02) < 0.01 ? 4.0 : 9.0; }},
    };
    for (double rate : kRates) {
        for (const Scene& scene : changes) {
            for (double hz : {217.0, 997.0}) {
                INFO(rate, " Hz ", scene.name, " ", hz, " Hz");
                const auto out = playSine(scene, rate, hz);
                // 音程が最大 1.1 倍になる分だけ、差も大きくなる
                CHECK(largestDifference(out, leadSamples(rate)) <= 1.12 * steadyDifference(rate, hz));
                const auto d = static_cast<std::size_t>(roundedSamples(scene.delayMs(scene.seconds), rate));
                const std::size_t last = out.size() - 1;
                CHECK(out[last] == static_cast<float>(std::sin(kTwoPi * hz * static_cast<double>(last - d) / rate)));
            }
        }
    }
}

TEST_CASE("delay: 同じ遅れをもう一度渡しても、止まるまでの時間は延びない") {
    const double rate = 48000.0;
    const Signal in = noise(4, 9600);
    DelayLine line;
    line.prepare(rate);
    for (std::size_t i = 0; i < in.size(); ++i) {
        line.setDelayMs(1.0);
        const double out = line.process(in[i]);
        if (i >= 2400) REQUIRE(out == in[i - 48]);
    }
}

TEST_CASE("delay: clear で中身が消え、動きも終わる") {
    DelayLine line;
    line.prepare(48000.0);
    for (float x : noise(5, 4800)) line.process(x);
    line.setDelayMs(20.0);
    line.process(1.0f);
    line.clear();
    for (int i = 0; i < 960; ++i) REQUIRE(line.process(i == 0 ? 0.5f : 0.0f) == 0.0);
    CHECK(line.process(0.0f) == 0.5);
}

TEST_CASE("delay: prepare の前は、遅らせずにそのまま出す") {
    DelayLine line;
    line.setDelayMs(20.0);
    for (float x : noise(6, 64)) CHECK(line.process(x) == x);
}

TEST_CASE("delay: 処理中に確保しない") {
    DelayLine line;
    line.prepare(48000.0);
    const long before = allocationCount();
    line.setDelayMs(20.0);
    for (int i = 0; i < 100; ++i) line.process(0.5f);
    line.clear();
    CHECK(allocationCount() == before);
}
