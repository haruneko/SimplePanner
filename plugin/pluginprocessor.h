#pragma once

#include "public.sdk/source/vst/vstaudioeffect.h"
#include "panner_engine.h"

#include <array>
#include <atomic>

namespace Steinberg {
namespace SimplePanner {

//------------------------------------------------------------------------
// SimplePannerProcessor
//------------------------------------------------------------------------
class SimplePannerProcessor : public Vst::AudioEffect
{
public:
    SimplePannerProcessor();

    // AudioEffect のオーバーライド
    tresult PLUGIN_API initialize(FUnknown* context) SMTG_OVERRIDE;
    tresult PLUGIN_API setBusArrangements(Vst::SpeakerArrangement* inputs, int32 numIns,
                                          Vst::SpeakerArrangement* outputs, int32 numOuts) SMTG_OVERRIDE;
    tresult PLUGIN_API setActive(TBool state) SMTG_OVERRIDE;
    tresult PLUGIN_API setProcessing(TBool state) SMTG_OVERRIDE;
    tresult PLUGIN_API process(Vst::ProcessData& data) SMTG_OVERRIDE;
    tresult PLUGIN_API canProcessSampleSize(int32 symbolicSampleSize) SMTG_OVERRIDE;
    uint32 PLUGIN_API getTailSamples() SMTG_OVERRIDE;
    tresult PLUGIN_API setState(IBStream* state) SMTG_OVERRIDE;
    tresult PLUGIN_API getState(IBStream* state) SMTG_OVERRIDE;

    // Create function
    static FUnknown* createInstance(void* /*context*/)
    {
        return (Vst::IAudioProcessor*)new SimplePannerProcessor;
    }

private:
    ParameterValues currentValues() const;
    void applyLoadedState();
    void startFromParameterChanges(Vst::IParameterChanges& changes, bool hasAudio);
    void applyParameterChanges(Vst::IParameterChanges* changes, bool hasAudio);

    PannerEngine mEngine;

    // 今の値(正規化値)。setState と getState は音のスレッドと同時に呼ばれうるので atomic にする
    std::array<std::atomic<double>, kParamCount> mValues;
    // setState で読んだ値を、次の process でエンジンに渡す印
    std::atomic<bool> mHasLoadedState{false};
    // 処理を始めてから、もう音を通したか
    bool mHasProcessedAudio = false;
};

} // namespace SimplePanner
} // namespace Steinberg
