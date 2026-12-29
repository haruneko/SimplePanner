#include "panner_engine.h"
#include "pan_calculator.h"
#include "parameter_utils.h"

namespace Steinberg {
namespace SimplePanner {

//------------------------------------------------------------------------
ParameterValues defaultValues()
{
    ParameterValues v{};
    v[kParamLeftPan] = panToNormalized(ParamDefault::kLeftPan);
    v[kParamLeftGain] = dbToNormalized(ParamDefault::kLeftGain);
    v[kParamLeftDelay] = delayMsToNormalized(ParamDefault::kLeftDelay);
    v[kParamRightPan] = panToNormalized(ParamDefault::kRightPan);
    v[kParamRightGain] = dbToNormalized(ParamDefault::kRightGain);
    v[kParamRightDelay] = delayMsToNormalized(ParamDefault::kRightDelay);
    v[kParamMasterGain] = dbToNormalized(ParamDefault::kMasterGain);
    v[kParamLinkGain] = ParamDefault::kLinkGain;
    return v;
}

//------------------------------------------------------------------------
double clampNormalized(double value)
{
    if (!(value > 0.0)) // NaN もここに入る
        return 0.0;
    return value < 1.0 ? value : 1.0;
}

//------------------------------------------------------------------------
void PannerEngine::prepare(double sampleRate)
{
    mSampleRate = sampleRate;
    const std::size_t maxDelay = delayMsToSamples(ParamRange::kDelayMax, sampleRate);
    mDelayLeft.resize(maxDelay);
    mDelayRight.resize(maxDelay);
    for (ParameterSmoother* s : {&mLeftPan, &mLeftGain, &mRightPan, &mRightGain, &mMasterGain})
        s->setSampleRate(sampleRate);
}

//------------------------------------------------------------------------
void PannerEngine::reset(const ParameterValues& values)
{
    mDelayLeft.reset();
    mDelayRight.reset();
    for (std::uint32_t id = 0; id < kParamCount; ++id)
        setParameter(static_cast<ParameterID>(id), values[id]);
    for (ParameterSmoother* s : {&mLeftPan, &mLeftGain, &mRightPan, &mRightGain, &mMasterGain})
        s->reset(s->getTargetValue());
}

//------------------------------------------------------------------------
void PannerEngine::setParameter(ParameterID id, double normalized)
{
    const float value = static_cast<float>(clampNormalized(normalized));
    mIsMoving = true;
    switch (id)
    {
        case kParamLeftPan: mLeftPan.setTarget(value); break;
        case kParamLeftGain: mLeftGain.setTarget(value); break;
        case kParamLeftDelay: mDelayLeft.setDelay(normalizedToDelaySamples(value, mSampleRate)); break;
        case kParamRightPan: mRightPan.setTarget(value); break;
        case kParamRightGain: mRightGain.setTarget(value); break;
        case kParamRightDelay: mDelayRight.setDelay(normalizedToDelaySamples(value, mSampleRate)); break;
        case kParamMasterGain: mMasterGain.setTarget(value); break;
        default: break; // Link は画面の操作だけに効く(REQUIREMENTS)
    }
}

//------------------------------------------------------------------------
bool PannerEngine::isSettled() const
{
    return mLeftPan.isSettled() && mLeftGain.isSettled() && mRightPan.isSettled() && mRightGain.isSettled() &&
           mMasterGain.isSettled();
}

//------------------------------------------------------------------------
PannerEngine::Matrix PannerEngine::advance()
{
    const PanGains leftPan = calculatePanGains(normalizedToPan(mLeftPan.getNext()));
    const PanGains rightPan = calculatePanGains(normalizedToPan(mRightPan.getNext()));
    const float master = normalizedToLinearGain(mMasterGain.getNext());
    const float left = normalizedToLinearGain(mLeftGain.getNext()) * master;
    const float right = normalizedToLinearGain(mRightGain.getNext()) * master;
    return {left * leftPan.left, left * leftPan.right, right * rightPan.left, right * rightPan.right};
}

//------------------------------------------------------------------------
void PannerEngine::process(const float* inLeft, const float* inRight, float* outLeft, float* outRight,
                           int numSamples)
{
    for (int i = 0; i < numSamples; ++i)
    {
        // 係数の計算は重いので、値が動いている間だけする
        if (mIsMoving)
        {
            mMatrix = advance();
            mIsMoving = !isSettled();
        }
        const float left = mDelayLeft.process(inLeft[i]);
        const float right = mDelayRight.process(inRight[i]);
        outLeft[i] = left * mMatrix.leftToLeft + right * mMatrix.rightToLeft;
        outRight[i] = left * mMatrix.leftToRight + right * mMatrix.rightToRight;
    }
}

} // namespace SimplePanner
} // namespace Steinberg
