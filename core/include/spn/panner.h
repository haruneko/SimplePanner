#pragma once

#include <memory>

#include "spn/params.h"

namespace spn {

// 音の計算のすべて(DESIGN §1.3)。左の音と右の音は、最後の足し算まで混ざらない。
class Panner {
public:
    static constexpr double kMaxDelayMs = 50.0;    // Delay の上限。パラメータ表と同じ値
    static constexpr double kSmoothMs = 20.0;      // Gain と Pan の変化を滑らかにする長さ
    static constexpr double kDelayGlideMs = 50.0;  // Delay の読み位置を動かす最短の長さ
    static constexpr double kDelayMaxRate = 0.1;   // 読み位置が 1 サンプルに動く量の上限

    // 入力が止まってから出力が 0 になるまでのサンプル数の上限。prepare の前でも呼べる。
    static int tailSamplesFor(double sampleRate) noexcept;

    Panner();
    ~Panner();
    Panner(const Panner&) = delete;
    Panner& operator=(const Panner&) = delete;

    // 確保するので、オーディオスレッド以外から呼ぶ。reset も済ませる。設定値は残す。
    // 呼ぶ前の process は、遅らせず、滑らかにもしない。
    void prepare(double sampleRate);
    // 遅延の中身を消し、動いている途中の値をすべて目標に揃える。設定値は残す。確保しない。
    // 次の process までに届いた setParam は、滑らかにせずすぐ効く。
    void reset();

    // reset と同じく次の音から設定どおりにするが、遅延に入っている音は消さない。確保しない。
    void startFresh();

    // 以下はオーディオスレッドから呼ぶ。
    void setParam(ParamId id, double plain);  // 範囲外は丸める。未知の ID は無視。次のサンプルから効く
    // 入力と出力は同じ場所でもよい(inL == outL など、どの組み合わせでも)。
    // inL と inR が同じ場所でもよい(モノラルの入力)。
    // 入力が nullptr のチャンネルは無音として扱う。出力は必ず全部書く。
    void process(const float* inL, const float* inR, float* outL, float* outR, int numSamples);

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace spn
