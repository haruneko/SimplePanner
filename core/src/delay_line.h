#pragma once

#include <cstddef>
#include <vector>

namespace spn {

// 1 つの音を遅らせる(DESIGN §2.3)。遅れを変えると、読み位置が目標へ滑らかに動く。
// 止まっている間は、入力を整数サンプルずらしただけの音になる。
class DelayLine {
public:
    static constexpr int kHalf = 8;  // 補間は読み位置の前後 8 サンプルずつを使う

    static int maxDelaySamples(double sampleRate) noexcept;  // 0 以下や非数には 0

    DelayLine();
    void prepare(double sampleRate);  // 確保する。中身は消える。遅れは指定し直す
    void clear() noexcept;            // 中身を消し、読み位置を目標に置く
    void snap() noexcept;             // 読み位置を目標に置く

    void setDelayMs(double ms) noexcept;
    double process(float in) noexcept;

private:
    float at(int delay) const noexcept {
        return ring_[(write_ - static_cast<std::size_t>(delay)) & mask_];
    }
    double interpolate(int whole, double fraction) const noexcept;

    std::vector<float> ring_;    // 長さは 2 のべき
    std::vector<double> table_;  // 補間の重み。小数位置ごとに 2 * kHalf 個
    std::size_t mask_ = 0;
    std::size_t write_ = 0;      // 最後に書いた位置
    double samplesPerMs_ = 0.0;
    int maxDelay_ = 0;
    int minGlide_ = 1;           // 動かす最短のサンプル数

    double delay_ = 0.0;         // 今の遅れ(サンプル)。動いている間は小数
    int target_ = 0;
    int left_ = 0;               // 着くまでの残りのサンプル数
    double step_ = 0.0;
};

}  // namespace spn
