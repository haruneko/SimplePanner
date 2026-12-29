#include <cstddef>
#include <string>
#include <vector>

#include "alloc_counter.h"
#include "doctest.h"
#include "ids.h"
#include "plugin.h"
#include "public.sdk/source/vst/hosting/module.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

namespace {

using Signal = std::vector<float>;

constexpr int32 kBlock = 64;

Signal ramp(float start) {
    Signal s(kBlock);
    for (std::size_t i = 0; i < s.size(); ++i) s[i] = start + static_cast<float>(i) / 256.0f;
    return s;
}

// 1 ブロックずつ呼ぶ最小のホスト。
struct Host {
    IPtr<spn::Plugin> plugin = owned(new spn::Plugin);
    Signal left = ramp(0.25f), right = ramp(-0.75f);
    Signal outL = Signal(kBlock, 99.0f), outR = Signal(kBlock, 99.0f);
    float* in[2] = {left.data(), right.data()};
    float* out[2] = {outL.data(), outR.data()};
    AudioBusBuffers inBus, outBus;
    ProcessData data;

    Host() {
        REQUIRE(plugin->initialize(nullptr) == kResultOk);
        ProcessSetup setup{kRealtime, kSample32, kBlock, 48000.0};
        REQUIRE(plugin->setupProcessing(setup) == kResultOk);
        REQUIRE(plugin->setActive(true) == kResultOk);
        inBus.numChannels = outBus.numChannels = 2;
        inBus.channelBuffers32 = in;
        outBus.channelBuffers32 = out;
        data.numSamples = kBlock;
        data.numInputs = data.numOutputs = 1;
        data.inputs = &inBus;
        data.outputs = &outBus;
    }
    ~Host() {
        plugin->setActive(false);
        plugin->terminate();
    }

    void process() {
        const long before = allocationCount();
        const tresult result = plugin->process(data);
        CHECK(allocationCount() == before);
        CHECK(result == kResultOk);
    }
};

}  // namespace

TEST_CASE("できあがったバンドル: ID、名前、分類、版") {
    std::string error;
    const auto module = VST3::Hosting::Module::create(SPN_BUNDLE, error);
    CAPTURE(error);
    const bool isLoaded = module != nullptr;  // doctest は shared_ptr を文字にできない
    REQUIRE(isLoaded);
    const auto& factory = module->getFactory();
    CHECK(factory.info().vendor() == "Hal@shurabaP");
    CHECK(factory.info().url() == "https://github.com/haruneko/SimplePanner");
    CHECK(factory.info().email().empty());
    const auto classes = factory.classInfos();
    REQUIRE(classes.size() == 1);
    // 公開後は変えない値なので、ids.h を使わずにここにも書く
    const FUID expected(0x7582B934, 0x30B24654, 0x99AD337A, 0x3763634B);
    CHECK(FUID::fromTUID(classes[0].ID().data()) == expected);
    CHECK(classes[0].name() == "SimplePanner");
    CHECK(classes[0].category() == kVstAudioEffectClass);
    CHECK(classes[0].subCategoriesString() == "Fx|Spatial");
    CHECK(classes[0].version() == "2.0.0");
}

TEST_CASE("バス: 音声の入力 1 本と出力 1 本。初めはどちらもステレオ") {
    Host h;
    CHECK(h.plugin->getBusCount(kAudio, kInput) == 1);
    CHECK(h.plugin->getBusCount(kAudio, kOutput) == 1);
    CHECK(h.plugin->getBusCount(kEvent, kInput) == 0);
    CHECK(h.plugin->getBusCount(kEvent, kOutput) == 0);
    SpeakerArrangement in = 0, out = 0;
    CHECK(h.plugin->getBusArrangement(kInput, 0, in) == kResultTrue);
    CHECK(h.plugin->getBusArrangement(kOutput, 0, out) == kResultTrue);
    CHECK(in == SpeakerArr::kStereo);
    CHECK(out == SpeakerArr::kStereo);
}

TEST_CASE("バスの配線: 受けるのは 2 つ。断る時は、受けられる一番近い形に直す") {
    using Arrangements = std::vector<SpeakerArrangement>;
    constexpr auto kMono = SpeakerArr::kMono;
    constexpr auto kStereo = SpeakerArr::kStereo;
    constexpr auto k51 = SpeakerArr::k51;
    struct Case {
        const char* name;
        Arrangements in, out;
        bool isAccepted;
        SpeakerArrangement inAfter;
    };
    const Case cases[] = {
        {"ステレオ → ステレオ", {kStereo}, {kStereo}, true, kStereo},
        {"モノラル → ステレオ", {kMono}, {kStereo}, true, kMono},
        {"モノラル → モノラル", {kMono}, {kMono}, false, kMono},
        {"モノラル → 5.1", {kMono}, {k51}, false, kMono},
        {"ステレオ → モノラル", {kStereo}, {kMono}, false, kStereo},
        {"5.1 → 5.1", {k51}, {k51}, false, kStereo},
        {"入力が 2 本", {kStereo, kStereo}, {kStereo}, false, kStereo},
        {"出力が 2 本", {kStereo}, {kStereo, kStereo}, false, kStereo},
        {"入力が無い", {}, {kStereo}, false, kStereo},
        {"出力が無い", {kStereo}, {}, false, kStereo},
    };
    for (const Case& c : cases) {
        CAPTURE(c.name);
        // どの配線の後でも同じ答えになる
        for (SpeakerArrangement first : {kStereo, kMono}) {
            Host h;
            h.plugin->setActive(false);
            SpeakerArrangement firstOut = kStereo;
            REQUIRE(h.plugin->setBusArrangements(&first, 1, &firstOut, 1) == kResultTrue);
            Arrangements in = c.in, out = c.out;
            CHECK(h.plugin->setBusArrangements(in.data(), static_cast<int32>(in.size()), out.data(),
                                               static_cast<int32>(out.size())) ==
                  (c.isAccepted ? kResultTrue : kResultFalse));
            SpeakerArrangement inAfter = 0, outAfter = 0;
            h.plugin->getBusArrangement(kInput, 0, inAfter);
            h.plugin->getBusArrangement(kOutput, 0, outAfter);
            CHECK(inAfter == c.inAfter);
            CHECK(outAfter == kStereo);
        }
    }
}

TEST_CASE("初期状態: 入力をそのまま出す") {
    Host h;
    h.outBus.silenceFlags = 3;
    h.process();
    CHECK((h.outL == h.left));
    CHECK((h.outR == h.right));
    CHECK(h.outBus.silenceFlags == 0);
}

TEST_CASE("モノラルの入力: 同じ音が左右の両方に出る") {
    Host h;
    h.inBus.numChannels = 1;
    h.in[1] = nullptr;
    h.process();
    CHECK((h.outL == h.left));
    CHECK((h.outR == h.left));
}

TEST_CASE("入力が無い・足りない時は無音として処理し、出力を全部書く") {
    Host h;
    const Signal silence(kBlock, 0.0f);
    bool hasLeft = false, hasRight = false;
    SUBCASE("バスが無い") {
        h.data.numInputs = 0;
        h.data.inputs = nullptr;
    }
    SUBCASE("0 チャンネル") { h.inBus.numChannels = 0; }
    SUBCASE("チャンネルの並びが空") { h.inBus.channelBuffers32 = nullptr; }
    SUBCASE("右のポインターが空") {
        h.in[1] = nullptr;
        hasLeft = true;
    }
    SUBCASE("左に silenceFlags") {
        h.inBus.silenceFlags = 1;
        hasRight = true;
    }
    SUBCASE("右に silenceFlags") {
        h.inBus.silenceFlags = 2;
        hasLeft = true;
    }
    SUBCASE("モノラルで silenceFlags") {
        h.inBus.numChannels = 1;
        h.inBus.silenceFlags = 1;
    }
    h.process();
    CHECK((h.outL == (hasLeft ? h.left : silence)));
    CHECK((h.outR == (hasRight ? h.right : silence)));
}

TEST_CASE("出力のバッファが無い呼び出しでは何も書かない") {
    Host h;
    const Signal untouched(kBlock, 99.0f);
    SUBCASE("0 サンプル") { h.data.numSamples = 0; }
    SUBCASE("バスが無い") {
        h.data.numOutputs = 0;
        h.data.outputs = nullptr;
    }
    SUBCASE("1 チャンネルだけ") { h.outBus.numChannels = 1; }
    SUBCASE("チャンネルの並びが空") { h.outBus.channelBuffers32 = nullptr; }
    SUBCASE("ポインターが空") { h.out[1] = nullptr; }
    h.process();
    CHECK((h.outL == untouched));
    CHECK((h.outR == untouched));
}
