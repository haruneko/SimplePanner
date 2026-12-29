#include <string>
#include <utility>
#include <vector>

#include "doctest.h"
#include "host.h"
#include "ids.h"
#include "public.sdk/source/vst/hosting/module.h"
#include "public.sdk/source/vst/utility/stringconvert.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using spn::ParamId;

namespace {

std::string display(spn::Plugin& plugin, ParamId id, double plain) {
    String128 text{};
    REQUIRE(plugin.getParamStringByValue(tag(id), spn::plainToNormalized(id, plain), text) ==
            kResultTrue);
    return StringConvert::convert(text);
}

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
    CHECK(classes[0].version() == SPN_VERSION);  // 版は公開のたびに上がるので、CMake の版と比べる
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

TEST_CASE("扱うのは 32 bit float だけ") {
    Host h;
    CHECK(h.plugin->canProcessSampleSize(kSample32) == kResultTrue);
    CHECK(h.plugin->canProcessSampleSize(kSample64) != kResultTrue);
}

TEST_CASE("登録: パラメータは中核の表のとおり") {
    Host h;
    REQUIRE(h.plugin->getParameterCount() == spn::kParamCount);
    int32 i = 0;
    for (const spn::ParamInfo& p : spn::paramTable()) {
        CAPTURE(p.name);
        ParameterInfo info{};
        REQUIRE(h.plugin->getParameterInfo(i++, info) == kResultTrue);
        CHECK(info.id == tag(p.id));
        CHECK(StringConvert::convert(info.title) == p.name);
        CHECK(StringConvert::convert(info.units).empty());
        CHECK(info.stepCount == p.stepCount);
        CHECK(info.defaultNormalizedValue == spn::plainToNormalized(p.id, p.defaultPlain));
        CHECK(info.flags == int32(ParameterInfo::kCanAutomate));
        CHECK(h.plugin->getParamNormalized(info.id) == info.defaultNormalizedValue);
        for (double n : {0.0, 0.3, 1.0}) {
            const double plain = spn::normalizedToPlain(p.id, n);
            CHECK(h.plugin->normalizedParamToPlain(info.id, n) == plain);
            CHECK(h.plugin->plainParamToNormalized(info.id, plain) ==
                  spn::plainToNormalized(p.id, plain));
        }
    }
}

TEST_CASE("値の表示") {
    Host h;
    spn::Plugin& p = *h.plugin;
    CHECK(display(p, ParamId::LGain, -3.5) == "-3.5 dB");
    CHECK(display(p, ParamId::RGain, 3) == "+3.0 dB");
    CHECK(display(p, ParamId::LGain, 0) == "0.0 dB");
    CHECK(display(p, ParamId::RGain, -60) == "-inf dB");
    CHECK(display(p, ParamId::LPan, -100) == "L100");
    CHECK(display(p, ParamId::RPan, 0) == "C");
    CHECK(display(p, ParamId::RPan, 30) == "R30");
    CHECK(display(p, ParamId::RDelay, 12.5) == "12.5 ms");
}

TEST_CASE("DAW 側の文字入力: 画面の入力欄と同じ読み方") {
    Host h;
    spn::Plugin& p = *h.plugin;
    // now は、その時のパラメータの値。Pan の数だけの入力は、今いる側に置く
    const struct { ParamId id; double now; std::u16string text; double plain; } readable[] = {
        {ParamId::LGain, 0, u"-3.5", -3.5},
        {ParamId::LGain, 0, u" +3 DB ", 3},
        {ParamId::RGain, 0, u"\uFF0D\uFF13\uFF0E\uFF15\uFF44\uFF22", -3.5},  // －３．５ｄＢ
        {ParamId::RGain, 0, u"\u30FC\uFF13", -3},                               // ー３
        {ParamId::LGain, 0, u"-inf dB", -60},
        {ParamId::LGain, 0, u"-\u221E", -60},  // -∞
        {ParamId::LGain, 0, u"-200", -60},
        {ParamId::LPan, -100, u"30", -30},
        {ParamId::LPan, 40, u"30", 30},
        {ParamId::LPan, 0, u"30", -30},
        {ParamId::RPan, 100, u"30", 30},
        {ParamId::RPan, -40, u"30", -30},
        {ParamId::RPan, 0, u"30", 30},
        {ParamId::LPan, -100, u"+30", 30},
        {ParamId::RPan, 100, u"-30", -30},
        {ParamId::RPan, 100, u"L 30", -30},
        {ParamId::LPan, -100, u"\uFF32\uFF13\uFF10", 30},  // Ｒ３０
        {ParamId::LPan, -100, u"c", 0},
        {ParamId::LPan, -100, u"0", 0},
        {ParamId::LPan, -100, u"29.5", -30},
        {ParamId::RPan, 100, u"+250", 100},
        {ParamId::LDelay, 0, u"12.5", 12.5},
        {ParamId::RDelay, 0, u"12.5 ms", 12.5},
        {ParamId::RDelay, 0, u"999", 50},
    };
    for (const auto& c : readable) {
        const std::string text = StringConvert::convert(c.text);
        CAPTURE(text);
        CAPTURE(c.now);
        p.setParamNormalized(tag(c.id), spn::plainToNormalized(c.id, c.now));
        std::u16string typed = c.text;
        ParamValue v = -1.0;
        CHECK(p.getParamValueByString(tag(c.id), typed.data(), v) == kResultTrue);
        CHECK(v == spn::plainToNormalized(c.id, c.plain));
        // 読むだけで、値は変えない
        CHECK(p.getParamNormalized(tag(c.id)) == spn::plainToNormalized(c.id, c.now));
    }
    const std::pair<ParamId, std::u16string> unreadable[] = {
        {ParamId::LGain, u""},     {ParamId::LGain, u"abc"},  {ParamId::RGain, u"1e1"},
        {ParamId::LPan, u"L-5"},   {ParamId::RPan, u"L"},     {ParamId::LDelay, u"1,5"},
        {ParamId::RDelay, u"5dB"},
        // 対になっていないサロゲート(UTF-8 にできない文字)
        {ParamId::LGain, std::u16string{char16_t(0xDC00), u'1'}},
        {ParamId::LGain, std::u16string{u'1', char16_t(0xD800)}},
        {ParamId::LGain, std::u16string{char16_t(0xD800), u'1'}},
    };
    for (const auto& [id, text] : unreadable) {
        CAPTURE(tag(id));
        CAPTURE(text.size());
        std::u16string typed = text;
        ParamValue v = 0.25;
        bool hasThrown = false;
        tresult result = kResultTrue;
        try {
            result = p.getParamValueByString(tag(id), typed.data(), v);
        } catch (...) {
            hasThrown = true;
        }
        CHECK_FALSE(hasThrown);
        CHECK(result != kResultTrue);
        CHECK(v == 0.25);
    }
}

TEST_CASE("レイテンシーは 0、余韻はサンプルレートだけで決まる") {
    const IPtr<spn::Plugin> plugin = owned(new spn::Plugin);
    REQUIRE(plugin->initialize(nullptr) == kResultOk);
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0}) {
        CAPTURE(rate);
        ProcessSetup setup{kRealtime, kSample32, 512, rate};
        REQUIRE(plugin->setupProcessing(setup) == kResultOk);
        const auto expected = static_cast<uint32>(spn::Panner::tailSamplesFor(rate));
        CHECK(expected > static_cast<uint32>(rate * 0.05));
        // setActive の前でも後でも同じ
        CHECK(plugin->getTailSamples() == expected);
        CHECK(plugin->getLatencySamples() == 0);
        REQUIRE(plugin->setActive(true) == kResultOk);
        CHECK(plugin->getTailSamples() == expected);
        CHECK(plugin->getLatencySamples() == 0);
        REQUIRE(plugin->setActive(false) == kResultOk);
    }
    plugin->terminate();
}
