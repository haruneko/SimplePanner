#pragma once

#include <array>
#include <atomic>

#include "process_block.h"
#include "public.sdk/source/vst/vstsinglecomponenteffect.h"
#include "spn/panner.h"

namespace spn {

// VST3 の呼び出しを中核の呼び出しに変えるだけ。音の計算はしない(DESIGN §1.1)。
class Plugin : public Steinberg::Vst::SingleComponentEffect {
public:
    static Steinberg::FUnknown* create(void*);

    Steinberg::tresult PLUGIN_API initialize(Steinberg::FUnknown* context) override;
    Steinberg::tresult PLUGIN_API setBusArrangements(
        Steinberg::Vst::SpeakerArrangement* inputs, Steinberg::int32 numIns,
        Steinberg::Vst::SpeakerArrangement* outputs, Steinberg::int32 numOuts) override;
    Steinberg::tresult PLUGIN_API setActive(Steinberg::TBool state) override;
    Steinberg::tresult PLUGIN_API setProcessing(Steinberg::TBool state) override;
    Steinberg::uint32 PLUGIN_API getLatencySamples() override;
    Steinberg::uint32 PLUGIN_API getTailSamples() override;
    Steinberg::tresult PLUGIN_API process(Steinberg::Vst::ProcessData& data) override;
    Steinberg::tresult PLUGIN_API setState(Steinberg::IBStream* state) override;
    Steinberg::tresult PLUGIN_API getState(Steinberg::IBStream* state) override;
    Steinberg::IPlugView* PLUGIN_API createView(Steinberg::FIDString name) override;

private:
    void applyLoadedState() noexcept;
    void watchTransport(const Steinberg::Vst::ProcessContext* context) noexcept;

    Panner panner_;
    // ここから 2 つはオーディオスレッドだけが触る。
    LastValues last_{};
    bool isPlaying_ = false;

    // setProcessing は、画面側と処理側のどちらのスレッドからも来る。次の process の頭で消す。
    std::atomic<bool> needsReset_{false};

    // 読み込んだ状態の受け渡し。画面側が値を書いてから目印を立て、オーディオスレッドが
    // 目印を下ろしてから読む。読む途中で上書きされても、目印が立ち直すので次で揃う。
    static_assert(std::atomic<double>::is_always_lock_free);
    std::array<std::atomic<double>, kParamCount> loaded_{};
    std::atomic<bool> hasLoaded_{false};
};

}  // namespace spn
