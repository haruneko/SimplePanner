#include "process_block.h"

#include "spn/panner.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace spn {

namespace {

// 無い入力と、無音の印が付いた入力は nullptr(中核が無音として扱う)。
const float* inputChannel(const ProcessData& data, int32 channel) noexcept {
    if (data.numInputs < 1 || !data.inputs) return nullptr;
    const AudioBusBuffers& bus = data.inputs[0];
    if (channel >= bus.numChannels || !bus.channelBuffers32) return nullptr;
    if (bus.silenceFlags >> channel & 1) return nullptr;
    return bus.channelBuffers32[channel];
}

bool hasOutput(const ProcessData& data) noexcept {
    if (data.numOutputs < 1 || !data.outputs) return false;
    const AudioBusBuffers& bus = data.outputs[0];
    return bus.numChannels >= 2 && bus.channelBuffers32 && bus.channelBuffers32[0] &&
           bus.channelBuffers32[1];
}

}  // namespace

void processBlock(Panner& panner, ProcessData& data) noexcept {
    if (data.numSamples <= 0 || !hasOutput(data)) return;
    // バスの配線ではなく、実際に渡されたチャンネル数で決める(DESIGN §4.1)
    const bool isMono = data.numInputs > 0 && data.inputs && data.inputs[0].numChannels == 1;
    AudioBusBuffers& out = data.outputs[0];
    panner.process(inputChannel(data, 0), inputChannel(data, isMono ? 0 : 1),
                   out.channelBuffers32[0], out.channelBuffers32[1], data.numSamples);
    out.silenceFlags = 0;
}

}  // namespace spn
