#include "process_block.h"

#include <algorithm>
#include <array>
#include <cstddef>

#include "pluginterfaces/vst/ivstparameterchanges.h"
#include "spn/panner.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace spn {

namespace {

// 1 つのパラメータの、まだ適用していない先頭の点。
struct Queue {
    IParamValueQueue* source = nullptr;
    ParamId id{};
    int32 next = 0;
    int32 count = 0;
    int32 offset = 0;
    ParamValue value = 0.0;

    // 次の読める点へ進む。無ければ false。
    bool advance() noexcept {
        while (next < count) {
            if (source->getPoint(next++, offset, value) == kResultTrue) return true;
        }
        return false;
    }
};

class ParamPoints {
public:
    explicit ParamPoints(IParameterChanges* changes) noexcept {
        const int32 total = changes ? changes->getParameterCount() : 0;
        for (int32 i = 0; i < total && size_ < queues_.size(); ++i) {
            IParamValueQueue* source = changes->getParameterData(i);
            if (!source) continue;
            const ParamInfo* info = findParam(source->getParameterId());
            if (!info) continue;
            Queue& q = queues_[size_];
            q = Queue{};
            q.source = source;
            q.id = info->id;
            q.count = source->getPointCount();
            if (q.advance()) ++size_;
        }
    }

    // 最も早く適用する点を持つ列。過去の位置は now とみなす。同じ位置なら先に渡された列。
    Queue* earliest(int32 now) noexcept {
        Queue* best = nullptr;
        for (std::size_t i = 0; i < size_; ++i) {
            Queue& q = queues_[i];
            if (!best || std::max(q.offset, now) < std::max(best->offset, now)) best = &q;
        }
        return best;
    }

    void pop(Queue* q) noexcept {
        if (q->advance()) return;
        std::move(q + 1, queues_.data() + size_, q);  // 列の順を保つ
        --size_;
    }

private:
    // 規格では、パラメータ 1 つに列 1 本
    std::array<Queue, kParamCount> queues_;
    std::size_t size_ = 0;
};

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
    // 音を処理しない呼び出しでも、変更は順に適用する(DESIGN §4.2)
    const int32 end = hasOutput(data) ? std::max<int32>(data.numSamples, 0) : 0;
    // バスの配線ではなく、実際に渡されたチャンネル数で決める(DESIGN §4.1)
    const bool isMono = data.numInputs > 0 && data.inputs && data.inputs[0].numChannels == 1;
    const float* const inL = inputChannel(data, 0);
    const float* const inR = inputChannel(data, isMono ? 0 : 1);

    int32 now = 0;
    const auto processTo = [&](int32 offset) {
        const int32 to = std::min(offset, end);
        if (to <= now) return;
        float* const* const out = data.outputs[0].channelBuffers32;
        panner.process(inL ? inL + now : nullptr, inR ? inR + now : nullptr, out[0] + now,
                       out[1] + now, to - now);
        now = to;
    };
    ParamPoints points(data.inputParameterChanges);
    while (Queue* const q = points.earliest(now)) {
        processTo(q->offset);
        panner.setParam(q->id, normalizedToPlain(q->id, q->value));
        points.pop(q);
    }
    processTo(end);
    if (end > 0) data.outputs[0].silenceFlags = 0;
}

}  // namespace spn
