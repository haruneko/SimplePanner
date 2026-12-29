#include "delay_line.h"

#include <algorithm>
#include <cmath>

#include "spn/panner.h"

namespace spn {

namespace {

constexpr int kHalf = DelayLine::kHalf;
constexpr int kTaps = 2 * kHalf;
constexpr int kFractions = 256;  // 小数位置の分割数。間は直線でつなぐ
constexpr double kPi = 3.14159265358979323846;
constexpr double kKaiserBeta = 8.0;

// 0 次の変形ベッセル関数。級数が収まるまで足す(x = 8 で 30 項ほど)。
double besselI0(double x) noexcept {
    double sum = 1.0, term = 1.0;
    for (int k = 1; term > sum * 1e-17; ++k) {
        term *= (x / 2 / k) * (x / 2 / k);
        sum += term;
    }
    return sum;
}

// 窓付き sinc。0 以外の整数では厳密に 0 にし、整数の位置で補間なしの音と一致させる。
double windowedSinc(double x) noexcept {
    if (x == 0.0) return 1.0;
    if (x == std::floor(x) || std::fabs(x) >= kHalf) return 0.0;
    const double r = x / kHalf;
    return std::sin(kPi * x) / (kPi * x) * besselI0(kKaiserBeta * std::sqrt(1.0 - r * r)) /
           besselI0(kKaiserBeta);
}

// 行 f の i 番目は、遅れ whole + f / kFractions を読む時の、
// 遅れ whole + i - (kHalf - 1) のサンプルの重み。
std::vector<double> makeTable() {
    std::vector<double> table;
    table.reserve(static_cast<std::size_t>((kFractions + 1) * kTaps));
    for (int f = 0; f <= kFractions; ++f) {
        for (int i = 0; i < kTaps; ++i) {
            table.push_back(
                windowedSinc(i - (kHalf - 1) - static_cast<double>(f) / kFractions));
        }
    }
    return table;
}

}  // namespace

int DelayLine::maxDelaySamples(double sampleRate) noexcept {
    if (!(sampleRate > 0.0)) return 0;
    return static_cast<int>(std::ceil(sampleRate * Panner::kMaxDelayMs / 1000.0));
}

DelayLine::DelayLine() : ring_(1) {}

void DelayLine::prepare(double sampleRate) {
    maxDelay_ = maxDelaySamples(sampleRate);
    samplesPerMs_ = maxDelay_ > 0 ? sampleRate / 1000.0 : 0.0;
    minGlide_ = std::max(1, static_cast<int>(std::lround(samplesPerMs_ * Panner::kDelayGlideMs)));
    std::size_t size = 1;
    while (size < static_cast<std::size_t>(maxDelay_ + kHalf + 1)) size *= 2;
    ring_.assign(size, 0.0f);
    mask_ = size - 1;
    write_ = 0;
    table_ = makeTable();
    target_ = 0;
    snap();
}

void DelayLine::clear() noexcept {
    std::fill(ring_.begin(), ring_.end(), 0.0f);
    snap();
}

void DelayLine::snap() noexcept {
    delay_ = target_;
    left_ = 0;
}

void DelayLine::setDelayMs(double ms) noexcept {
    const int target =
        static_cast<int>(std::lround(std::clamp<double>(ms * samplesPerMs_, 0.0, maxDelay_)));
    if (target == target_) return;
    target_ = target;
    const double distance = target_ - delay_;
    left_ = std::max(minGlide_,
                     static_cast<int>(std::ceil(std::fabs(distance) / Panner::kDelayMaxRate)));
    step_ = distance / left_;
}

double DelayLine::process(float in) noexcept {
    write_ = (write_ + 1) & mask_;
    ring_[write_] = in;
    if (left_ == 0) return at(target_);
    if (--left_ == 0) {
        delay_ = target_;  // 整数へ厳密に着く
        return at(target_);
    }
    delay_ += step_;
    const int whole = static_cast<int>(delay_);
    return interpolate(whole, delay_ - whole);
}

double DelayLine::interpolate(int whole, double fraction) const noexcept {
    const double position = fraction * kFractions;
    const int row = static_cast<int>(position);
    const double t = position - row;
    const double* const a = table_.data() + row * kTaps;
    const double* const b = a + kTaps;
    // 遅れが短い間は、まだ届いていないサンプルの重みを捨て、残りを合計 1 に割り直す
    const int first = std::max(0, kHalf - 1 - whole);
    double sum = 0.0, weights = 0.0;
    for (int i = first; i < kTaps; ++i) {
        const double w = a[i] + t * (b[i] - a[i]);
        sum += w * at(whole + i - (kHalf - 1));
        weights += w;
    }
    return first > 0 ? sum / weights : sum;
}

}  // namespace spn
