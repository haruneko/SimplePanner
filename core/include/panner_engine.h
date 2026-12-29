#pragma once

#include "delay_line.h"
#include "parameter_smoother.h"
#include "params.h"

#include <array>
#include <cstddef>

namespace Steinberg {
namespace SimplePanner {

// 全パラメータの正規化値(0〜1)。添字は ParameterID
using ParameterValues = std::array<double, kParamCount>;

ParameterValues defaultValues();

// ホストから来た値を 0〜1 に収める。数でないものは 0
double clampNormalized(double value);

//------------------------------------------------------------------------
// 音の計算のすべて。遅延 → ゲイン → パン → 合成 → マスターゲイン
//------------------------------------------------------------------------
class PannerEngine
{
public:
    // バッファを確保する。音を処理するスレッドの外で呼ぶ
    void prepare(double sampleRate);
    // 遅延の中身を消し、滑らかな変化を挟まずに values から始める
    void reset(const ParameterValues& values);
    // パンとゲインは滑らかに、遅延はすぐに変わる
    void setParameter(ParameterID id, double normalized);
    // 入力と出力は同じバッファでもよい
    void process(const float* inLeft, const float* inRight, float* outLeft, float* outRight, int numSamples);

private:
    // パンとゲインを掛け合わせた、入力から出力への 4 つの係数
    struct Matrix
    {
        float leftToLeft = 0, leftToRight = 0, rightToLeft = 0, rightToRight = 0;
    };

    bool isSettled() const;
    Matrix advance();

    double mSampleRate = 48000.0;
    DelayLine mDelayLeft, mDelayRight;
    ParameterSmoother mLeftPan, mLeftGain, mRightPan, mRightGain, mMasterGain;
    Matrix mMatrix;
    bool mIsMoving = true;
};

} // namespace SimplePanner
} // namespace Steinberg
