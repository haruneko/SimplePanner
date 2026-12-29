#include "plugin.h"

#include "process_block.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace spn {

FUnknown* Plugin::create(void*) { return static_cast<IAudioProcessor*>(new Plugin); }

tresult PLUGIN_API Plugin::initialize(FUnknown* context) {
    const tresult result = SingleComponentEffect::initialize(context);
    if (result != kResultOk) return result;
    addAudioInput(STR16("In"), SpeakerArr::kStereo);
    addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
    return kResultOk;
}

tresult PLUGIN_API Plugin::setBusArrangements(SpeakerArrangement* inputs, int32 numIns,
                                              SpeakerArrangement* outputs, int32 numOuts) {
    // 断る時も、受けられる一番近い配線に直してから答える(DESIGN §4.1)
    const bool isOnePair = numIns == 1 && numOuts == 1;
    const bool isMonoIn = isOnePair && inputs[0] == SpeakerArr::kMono;
    FCast<AudioBus>(audioInputs[0].get())
        ->setArrangement(isMonoIn ? SpeakerArr::kMono : SpeakerArr::kStereo);
    FCast<AudioBus>(audioOutputs[0].get())->setArrangement(SpeakerArr::kStereo);
    const bool isAccepted = isOnePair && (isMonoIn || inputs[0] == SpeakerArr::kStereo) &&
                            outputs[0] == SpeakerArr::kStereo;
    return isAccepted ? kResultTrue : kResultFalse;
}

tresult PLUGIN_API Plugin::process(ProcessData& data) {
    processBlock(panner_, data);
    return kResultOk;
}

}  // namespace spn
