#include "mix.h"

#include <cmath>

namespace spn {

namespace {

constexpr double kSilentDb = -60.0;
constexpr double kHalfPi = 1.57079632679489661923;
constexpr double kSqrtHalf = 0.70710678118654752440;

}  // namespace

MixGains mixGains(double gainDb, double pan) noexcept {
    const double g = gainDb <= kSilentDb ? 0.0 : std::pow(10.0, gainDb / 20.0);
    // 端と中央は式に任せない。cos(π/2) は浮動小数点では 0 にならず、反対側へ漏れるため
    if (pan <= -100.0) return {g, 0.0};
    if (pan >= 100.0) return {0.0, g};
    if (pan == 0.0) return {g * kSqrtHalf, g * kSqrtHalf};
    const double angle = (pan + 100.0) / 200.0 * kHalfPi;
    return {g * std::cos(angle), g * std::sin(angle)};
}

}  // namespace spn
