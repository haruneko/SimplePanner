#pragma once

namespace spn {

// 音の計算のすべて(DESIGN §1.3)。
class Panner {
public:
    static constexpr double kMaxDelayMs = 50.0;    // Delay の上限。パラメータ表と同じ値
    static constexpr double kDelayGlideMs = 50.0;  // Delay の読み位置を動かす最短の長さ
    static constexpr double kDelayMaxRate = 0.1;   // 読み位置が 1 サンプルに動く量の上限

    // 入力と出力は同じ場所でもよい(inL == outL など、どの組み合わせでも)。
    // inL と inR が同じ場所でもよい(モノラルの入力)。
    // 入力が nullptr のチャンネルは無音として扱う。出力は必ず全部書く。
    void process(const float* inL, const float* inR, float* outL, float* outR, int numSamples);
};

}  // namespace spn
