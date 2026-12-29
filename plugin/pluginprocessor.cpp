#include "pluginprocessor.h"
#include "parameter_utils.h"
#include "plugids.h"
#include "pluginstate.h"

#include "pluginterfaces/vst/ivstparameterchanges.h"

#include <algorithm>

namespace Steinberg {
namespace SimplePanner {

//------------------------------------------------------------------------
// SimplePannerProcessor
//------------------------------------------------------------------------
SimplePannerProcessor::SimplePannerProcessor()
{
    setControllerClass(ControllerUID);

    const ParameterValues defaults = defaultValues();
    for (size_t i = 0; i < defaults.size(); ++i)
        mValues[i] = defaults[i];
}

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerProcessor::initialize(FUnknown* context)
{
    tresult result = AudioEffect::initialize(context);
    if (result != kResultOk)
        return result;

    // ステレオ入出力を設定
    addAudioInput(STR16("Stereo In"), Vst::SpeakerArr::kStereo);
    addAudioOutput(STR16("Stereo Out"), Vst::SpeakerArr::kStereo);

    return kResultOk;
}

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerProcessor::setBusArrangements(Vst::SpeakerArrangement* inputs, int32 numIns,
                                                             Vst::SpeakerArrangement* outputs, int32 numOuts)
{
    // ステレオ入力、ステレオ出力だけ。基底のままだとモノラルも受けてしまい、音が出なくなる
    if (numIns == 1 && numOuts == 1 && inputs[0] == Vst::SpeakerArr::kStereo &&
        outputs[0] == Vst::SpeakerArr::kStereo)
        return AudioEffect::setBusArrangements(inputs, numIns, outputs, numOuts);
    return kResultFalse;
}

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerProcessor::setActive(TBool state)
{
    if (state)
    {
        // 曲を開くとき、setState は setActive より先に来る。読んだ値も含めて今の値から始める
        mHasLoadedState = false;
        mHasProcessedAudio = false;
        mEngine.prepare(processSetup.sampleRate);
        mEngine.reset(currentValues());
    }
    return AudioEffect::setActive(state);
}

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerProcessor::setProcessing(TBool state)
{
    // setActive を挟まずに止めて始め直すホストで、前の音を残さない。
    // 音のスレッドから呼ばれうるので、確保はしない
    if (state)
    {
        mHasLoadedState = false;
        mHasProcessedAudio = false;
        mEngine.reset(currentValues());
    }
    return kResultOk;
}

//------------------------------------------------------------------------
ParameterValues SimplePannerProcessor::currentValues() const
{
    ParameterValues values{};
    for (size_t i = 0; i < values.size(); ++i)
        values[i] = mValues[i].load(std::memory_order_relaxed);
    return values;
}

//------------------------------------------------------------------------
void SimplePannerProcessor::applyLoadedState()
{
    if (!mHasLoadedState.exchange(false, std::memory_order_acquire))
        return;
    const ParameterValues values = currentValues();
    if (!mHasProcessedAudio)
    {
        // まだ何も鳴らしていないので、つなぐ前の値が無い。最初の音からこの値で鳴らす
        mEngine.reset(values);
        return;
    }
    for (uint32 id = 0; id < kParamCount; ++id)
        mEngine.setParameter(static_cast<ParameterID>(id), values[id]);
}

//------------------------------------------------------------------------
// 最初の音より前に届いた値は、つなぐ前の音が無いので、そこから始める。
// これから音を通すブロックなら、頭(位置 0)の点だけがそれにあたる
//------------------------------------------------------------------------
void SimplePannerProcessor::startFromParameterChanges(Vst::IParameterChanges& changes, bool hasAudio)
{
    ParameterValues values = currentValues();
    const int32 numParamsChanged = changes.getParameterCount();
    for (int32 i = 0; i < numParamsChanged; i++)
    {
        Vst::IParamValueQueue* paramQueue = changes.getParameterData(i);
        if (!paramQueue || paramQueue->getParameterId() >= kParamCount)
            continue;

        Vst::ParamValue value = 0;
        int32 sampleOffset = 0;
        const int32 numPoints = paramQueue->getPointCount();
        for (int32 p = 0; p < numPoints; ++p)
            if (paramQueue->getPoint(p, sampleOffset, value) == kResultTrue && (!hasAudio || sampleOffset <= 0))
                values[paramQueue->getParameterId()] = value;
    }
    mEngine.reset(values);
}

//------------------------------------------------------------------------
void SimplePannerProcessor::applyParameterChanges(Vst::IParameterChanges* changes, bool hasAudio)
{
    if (!changes)
        return;
    if (!mHasProcessedAudio)
        startFromParameterChanges(*changes, hasAudio);

    const int32 numParamsChanged = changes->getParameterCount();
    for (int32 i = 0; i < numParamsChanged; i++)
    {
        Vst::IParamValueQueue* paramQueue = changes->getParameterData(i);
        if (!paramQueue || paramQueue->getParameterId() >= kParamCount)
            continue;

        // ブロックの中の最後の値だけを使う。間はエンジンが滑らかにつなぐ
        Vst::ParamValue value = 0;
        int32 sampleOffset = 0;
        const int32 numPoints = paramQueue->getPointCount();
        if (numPoints > 0 && paramQueue->getPoint(numPoints - 1, sampleOffset, value) == kResultTrue)
        {
            const auto id = static_cast<ParameterID>(paramQueue->getParameterId());
            value = clampNormalized(value);
            mValues[id].store(value, std::memory_order_relaxed);
            mEngine.setParameter(id, value);
        }
    }
}

//------------------------------------------------------------------------
// 使っていないバスでは、チャンネル数はそのままで音の番地が null のことがある
//------------------------------------------------------------------------
static bool hasStereoBuffers(const Vst::AudioBusBuffers& bus)
{
    return bus.numChannels >= 2 && bus.channelBuffers32[0] && bus.channelBuffers32[1];
}

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerProcessor::process(Vst::ProcessData& data)
{
    applyLoadedState();
    const bool hasAudio = data.numOutputs > 0 && data.numSamples > 0;
    applyParameterChanges(data.inputParameterChanges, hasAudio);

    if (!hasAudio)
        return kResultOk;
    mHasProcessedAudio = true;

    Vst::AudioBusBuffers& output = data.outputs[0];
    if (data.numInputs > 0 && hasStereoBuffers(data.inputs[0]) && hasStereoBuffers(output))
    {
        float** in = data.inputs[0].channelBuffers32;
        float** out = output.channelBuffers32;
        mEngine.process(in[0], in[1], out[0], out[1], data.numSamples);
        output.silenceFlags = 0;
    }
    else
    {
        for (int32 c = 0; c < output.numChannels; ++c)
            if (float* out = output.channelBuffers32[c])
                std::fill_n(out, data.numSamples, 0.0f);
        output.silenceFlags = (uint64(1) << output.numChannels) - 1;
    }

    return kResultOk;
}

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerProcessor::canProcessSampleSize(int32 symbolicSampleSize)
{
    return symbolicSampleSize == Vst::kSample32 ? kResultTrue : kResultFalse;
}

//------------------------------------------------------------------------
uint32 PLUGIN_API SimplePannerProcessor::getTailSamples()
{
    // 入力が止まってから、遅延の最大の長さだけ音が残りうる。
    // 遅れ(getLatencySamples)は 0 のまま。遅延は狙った効果なので、ホストに補正させない
    return static_cast<uint32>(delayMsToSamples(ParamRange::kDelayMax, processSetup.sampleRate));
}

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerProcessor::setState(IBStream* state)
{
    ParameterValues values{};
    if (!readState(state, values))
        return kResultFalse;

    for (size_t i = 0; i < values.size(); ++i)
        mValues[i].store(values[i], std::memory_order_relaxed);
    mHasLoadedState.store(true, std::memory_order_release);
    return kResultOk;
}

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerProcessor::getState(IBStream* state)
{
    return writeState(state, currentValues()) ? kResultOk : kResultFalse;
}

} // namespace SimplePanner
} // namespace Steinberg
