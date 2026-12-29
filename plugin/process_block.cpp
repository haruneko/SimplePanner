#include "process_block.h"

#include <algorithm>
#include <array>
#include <cmath>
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
    std::size_t param = 0;  // paramTable での番号
    int32 next = 0;
    int32 count = 0;
    int32 offset = 0;
    ParamValue value = 0.0;

    // 次の読める点へ進む。無ければ false。
    bool advance() noexcept {
        while (next < count) {
            if (source->getPoint(next++, offset, value) != kResultTrue) continue;
            const ParamInfo& p = paramTable()[param];
            value = std::isnan(value) ? plainToNormalized(p.id, p.defaultPlain) : std::clamp(value, 0.0, 1.0);
            return true;
        }
        return false;
    }
};

// 前の点と次の点を結ぶ直線。
struct Line {
    ParamId id{};
    double x1 = 0.0, y1 = 0.0, x2 = 0.0, y2 = 0.0;

    double at(int32 x) const noexcept { return y1 + (y2 - y1) * (x - x1) / (x2 - x1); }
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
            q.param = static_cast<std::size_t>(info - paramTable().data());
            q.count = source->getPointCount();
            if (q.advance()) ++size_;
        }
    }

    // 最も早く適用する点を持つ列。過去の位置は now とみなす。同じ位置なら先に渡された列。
    Queue* earliest(int32 now) noexcept {
        return earliestOf(now, [](const Queue&) { return true; });
    }
    // そのうち、番号が param のもの。
    Queue* earliest(int32 now, std::size_t param) noexcept {
        return earliestOf(now, [param](const Queue& q) { return q.param == param; });
    }

    void pop(Queue* q) noexcept {
        if (q->advance()) return;
        std::move(q + 1, queues_.data() + size_, q);  // 列の順を保つ
        --size_;
    }

private:
    template <class F>
    Queue* earliestOf(int32 now, F isWanted) noexcept {
        Queue* best = nullptr;
        for (std::size_t i = 0; i < size_; ++i) {
            Queue& q = queues_[i];
            if (!isWanted(q)) continue;
            if (!best || std::max(q.offset, now) < std::max(best->offset, now)) best = &q;
        }
        return best;
    }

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

void processBlock(Panner& panner, LastValues& last, ProcessData& data) noexcept {
    // 音を処理しない呼び出しでも、変更は順に適用する(DESIGN §4.2)
    const int32 end = hasOutput(data) ? std::max<int32>(data.numSamples, 0) : 0;
    // バスの配線ではなく、実際に渡されたチャンネル数で決める(DESIGN §4.1)
    const bool isMono = data.numInputs > 0 && data.inputs && data.inputs[0].numChannels == 1;
    const float* const inL = inputChannel(data, 0);
    const float* const inR = inputChannel(data, isMono ? 0 : 1);

    int32 now = 0;
    const auto processTo = [&](int32 to) {
        if (to <= now) return;
        float* const* const out = data.outputs[0].channelBuffers32;
        panner.process(inL ? inL + now : nullptr, inR ? inR + now : nullptr, out[0] + now,
                       out[1] + now, to - now);
        now = to;
    };
    ParamPoints points(data.inputParameterChanges);
    // 前の点の位置。ブロックの頭では、前のブロックの最後のサンプル
    std::array<int32, kParamCount> from;
    from.fill(-1);
    while (Queue* const q = points.earliest(now)) {
        const int32 to = std::min(q->offset, end);
        std::array<Line, kParamCount> lines;
        std::size_t count = 0;
        for (std::size_t i = 0; i < last.size(); ++i) {
            const Queue* const next = points.earliest(now, i);
            // ブロックの外の点は規格に無いので、直線を引かず最後に適用する
            if (!next || next->offset >= end || next->value == last[i]) continue;
            lines[count++] = {paramTable()[i].id, double(from[i]), last[i], double(next->offset), next->value};
        }
        // 直線の途中は、1 サンプルごとに値を置く。間引くと、区切る大きさで結果が変わる
        while (count > 0 && now < to) {
            for (std::size_t i = 0; i < count; ++i)
                panner.setParam(lines[i].id, normalizedToPlain(lines[i].id, lines[i].at(now)));
            processTo(now + 1);
        }
        processTo(to);
        const ParamId id = paramTable()[q->param].id;
        panner.setParam(id, normalizedToPlain(id, q->value));
        last[q->param] = q->value;
        from[q->param] = now;
        points.pop(q);
    }
    processTo(end);
    if (end > 0) data.outputs[0].silenceFlags = 0;
}

}  // namespace spn
