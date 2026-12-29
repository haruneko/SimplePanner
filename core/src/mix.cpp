#include "mix.h"

#include <cmath>

namespace spn {

namespace {

constexpr double kSilentDb = -60.0;
constexpr double kHalfPi = 1.57079632679489661923;
constexpr double kSqrtHalf = 0.70710678118654752440;

}  // namespace

double amplitudeOf(double gainDb) noexcept {
    return gainDb <= kSilentDb ? 0.0 : std::pow(10.0, gainDb / 20.0);
}

MixGains panGains(double pan) noexcept {
    // 端と中央は式に任せない。cos(π/2) は浮動小数点では 0 にならず、反対側へ漏れるため
    if (pan <= -100.0) return {1.0, 0.0};
    if (pan >= 100.0) return {0.0, 1.0};
    if (pan == 0.0) return {kSqrtHalf, kSqrtHalf};
    const double angle = (pan + 100.0) / 200.0 * kHalfPi;
    return {std::cos(angle), std::sin(angle)};
}

}  // namespace spn
