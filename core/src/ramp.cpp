#include "ramp.h"

#include <algorithm>

namespace spn {

void Ramp::setLength(int samples) noexcept { length_ = std::max(samples, 1); }

void Ramp::setTarget(double target) noexcept {
    if (target == target_) return;
    target_ = target;
    step_ = (target - value_) / length_;
    left_ = length_;
}

void Ramp::snap() noexcept {
    value_ = target_;
    left_ = 0;
}

double Ramp::next() noexcept {
    if (left_ > 0) {
        --left_;
        // 最後は目標をそのまま入れ、足し算の誤差を残さない
        value_ = left_ == 0 ? target_ : value_ + step_;
    }
    return value_;
}

}  // namespace spn
