#pragma once

namespace spn {

// 目標へ、決まったサンプル数の直線で向かう値(DESIGN §2.4)。
class Ramp {
public:
    void setLength(int samples) noexcept;  // 次に目標が変わった時から効く。1 未満は 1
    void setTarget(double target) noexcept;
    void snap() noexcept;    // 今の値を目標にする
    double next() noexcept;  // 1 サンプル進めた値を返す
    double value() const noexcept { return value_; }
    bool isMoving() const noexcept { return left_ > 0; }

private:
    double value_ = 0.0;
    double target_ = 0.0;
    double step_ = 0.0;
    int length_ = 1;
    int left_ = 0;
};

}  // namespace spn
