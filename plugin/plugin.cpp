#include "plugin.h"

#include <cstddef>
#include <cstring>
#include <stdexcept>
#include <string>

#include "gui/editor.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/vst/utility/stringconvert.h"
#include "state.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace spn {

namespace {

// 変換と表示を中核の表に任せる。
class CoreParameter : public Parameter {
public:
    explicit CoreParameter(const ParamInfo& p) : id_(p.id) {
        info.id = static_cast<ParamID>(p.id);
        StringConvert::convert(p.name, info.title);
        // 単位は表示の文字列に含める。units にも入れると二重に出すホストがありうる。
        info.stepCount = p.stepCount;
        info.defaultNormalizedValue = valueNormalized = plainToNormalized(p.id, p.defaultPlain);
        info.unitId = kRootUnitId;
        info.flags = ParameterInfo::kCanAutomate;
    }

    void toString(ParamValue normalized, String128 string) const override {
        StringConvert::convert(plainToText(id_, toPlain(normalized)), string);
    }
    bool fromString(const TChar* string, ParamValue& normalized) const override {
        std::string text;
        try {
            text = StringConvert::convert(string);
        } catch (const std::range_error&) {
            return false;  // UTF-8 にできない文字。例外をホストへ漏らさない
        }
        double plain = 0.0;
        // Pan の数だけの入力は、今いる側に置く(REQUIREMENTS「文字の読み方」)
        if (!textToPlain(id_, text, toPlain(valueNormalized), plain)) return false;
        normalized = toNormalized(plain);
        return true;
    }
    ParamValue toPlain(ParamValue normalized) const override {
        return normalizedToPlain(id_, normalized);
    }
    ParamValue toNormalized(ParamValue plain) const override { return plainToNormalized(id_, plain); }

private:
    ParamId id_;
};

}  // namespace

FUnknown* Plugin::create(void*) { return static_cast<IAudioProcessor*>(new Plugin); }

tresult PLUGIN_API Plugin::initialize(FUnknown* context) {
    const tresult result = SingleComponentEffect::initialize(context);
    if (result != kResultOk) return result;
    addAudioInput(STR16("In"), SpeakerArr::kStereo);
    addAudioOutput(STR16("Out"), SpeakerArr::kStereo);
    for (const ParamInfo& p : paramTable()) parameters.addParameter(new CoreParameter(p));
    for (std::size_t i = 0; i < last_.size(); ++i)
        last_[i] = plainToNormalized(paramTable()[i].id, paramTable()[i].defaultPlain);
    processContextRequirements.needTransportState();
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

tresult PLUGIN_API Plugin::setActive(TBool state) {
    if (state) panner_.prepare(processSetup.sampleRate);
    return SingleComponentEffect::setActive(state);
}

tresult PLUGIN_API Plugin::setProcessing(TBool state) {
    // 止まっていた間の古い音を、再開した時に遅延から出さない(DESIGN §4.5)
    if (state) needsReset_.store(true, std::memory_order_release);
    return kResultOk;
}

uint32 PLUGIN_API Plugin::getLatencySamples() { return 0; }

uint32 PLUGIN_API Plugin::getTailSamples() {
    // setActive の前にも尋ねられるので、中核の準備に頼らない(DESIGN §4.3)
    return static_cast<uint32>(Panner::tailSamplesFor(processSetup.sampleRate));
}

tresult PLUGIN_API Plugin::process(ProcessData& data) {
    // 先に消す。読み込んだ値が、最初のサンプルからそのまま効くように
    if (needsReset_.exchange(false, std::memory_order_acquire)) panner_.reset();
    watchTransport(data.processContext);
    applyLoadedState();
    processBlock(panner_, last_, data);
    return kResultOk;
}

// 停止中も process を呼び続けるホストでは、setProcessing が来ない。再生が始まった所で、
// 最初のサンプルから設定どおりにする(DESIGN §4.5)。
void Plugin::watchTransport(const ProcessContext* context) noexcept {
    if (!context) return;
    const bool isPlaying = (context->state & ProcessContext::kPlaying) != 0;
    if (isPlaying && !isPlaying_) panner_.startFresh();
    isPlaying_ = isPlaying;
}

void Plugin::applyLoadedState() noexcept {
    if (!hasLoaded_.exchange(false, std::memory_order_acquire)) return;
    for (std::size_t i = 0; i < loaded_.size(); ++i) {
        const ParamId id = paramTable()[i].id;
        const double plain = loaded_[i].load(std::memory_order_relaxed);
        panner_.setParam(id, plain);
        last_[i] = plainToNormalized(id, plain);
    }
}

tresult PLUGIN_API Plugin::setState(IBStream* state) {
    PlainValues values{};
    if (!readState(state, values)) return kResultFalse;
    for (std::size_t i = 0; i < values.size(); ++i) {
        const ParamId id = paramTable()[i].id;
        loaded_[i].store(values[i], std::memory_order_relaxed);
        setParamNormalized(static_cast<ParamID>(id), plainToNormalized(id, values[i]));
    }
    hasLoaded_.store(true, std::memory_order_release);
    return kResultOk;
}

tresult PLUGIN_API Plugin::getState(IBStream* state) {
    PlainValues values{};
    for (std::size_t i = 0; i < values.size(); ++i) {
        const ParamId id = paramTable()[i].id;
        values[i] = normalizedToPlain(id, getParamNormalized(static_cast<ParamID>(id)));
    }
    return writeState(state, values) ? kResultOk : kResultFalse;
}

IPlugView* PLUGIN_API Plugin::createView(FIDString name) {
    return name && std::strcmp(name, ViewType::kEditor) == 0 ? gui::createEditor(*this) : nullptr;
}

}  // namespace spn
