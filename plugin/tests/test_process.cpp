#include <algorithm>
#include <cmath>
#include <cstddef>
#include <limits>
#include <utility>
#include <vector>

#include "doctest.h"
#include "host.h"
#include "pluginterfaces/vst/ivstprocesscontext.h"
#include "public.sdk/source/common/memorystream.h"

using namespace Steinberg;
using namespace Steinberg::Vst;
using spn::ParamId;

namespace {

// 端でも中央でもない、どの係数も 0 や 1 にならない設定。
const std::pair<ParamId, double> kUneven[] = {
    {ParamId::LGain, -4.0}, {ParamId::LPan, -30.0}, {ParamId::LDelay, 3.0},
    {ParamId::RGain, 2.5},  {ParamId::RPan, 40.0},  {ParamId::RDelay, 7.7}};

using Points = std::vector<std::pair<int32, ParamValue>>;

// SDK の ParameterChanges は点を並べ替え、同じ ID をまとめる。そうしないホストの代わり。
struct RawQueue : IParamValueQueue {
    ParamID id;
    Points points;
    RawQueue(ParamID i, Points p) : id(i), points(std::move(p)) {}
    virtual ~RawQueue() = default;
    ParamID PLUGIN_API getParameterId() override { return id; }
    int32 PLUGIN_API getPointCount() override { return static_cast<int32>(points.size()); }
    tresult PLUGIN_API getPoint(int32 i, int32& offset, ParamValue& value) override {
        if (i < 0 || i >= getPointCount()) return kResultFalse;
        offset = points[static_cast<std::size_t>(i)].first;
        value = points[static_cast<std::size_t>(i)].second;
        return kResultTrue;
    }
    tresult PLUGIN_API addPoint(int32, ParamValue, int32&) override { return kResultFalse; }
    tresult PLUGIN_API queryInterface(const TUID, void**) override { return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
};

struct RawChanges : IParameterChanges {
    std::vector<RawQueue> queues;
    virtual ~RawChanges() = default;
    // 最後に、中身の無い列を 1 本足して答える
    int32 PLUGIN_API getParameterCount() override { return static_cast<int32>(queues.size()) + 1; }
    IParamValueQueue* PLUGIN_API getParameterData(int32 i) override {
        return i < static_cast<int32>(queues.size()) ? &queues[static_cast<std::size_t>(i)] : nullptr;
    }
    IParamValueQueue* PLUGIN_API addParameterData(const ParamID&, int32&) override { return nullptr; }
    tresult PLUGIN_API queryInterface(const TUID, void**) override { return kNoInterface; }
    uint32 PLUGIN_API addRef() override { return 1; }
    uint32 PLUGIN_API release() override { return 1; }
};

ParamValue norm(ParamId id, double plain) { return spn::plainToNormalized(id, plain); }

bool isAllZero(const Signal& s) {
    for (float x : s)
        if (x != 0.0f) return false;
    return true;
}

}  // namespace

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
    const Signal quiet = silence(h.left.size());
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
    CHECK((h.outL == (hasLeft ? h.left : quiet)));
    CHECK((h.outR == (hasRight ? h.right : quiet)));
}

TEST_CASE("出力のバッファが無い呼び出しでは何も書かない") {
    Host h;
    const Signal untouched(h.left.size(), 99.0f);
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

TEST_CASE("初期状態: 10 秒ぶん通しても、全サンプルが入力と等しい") {
    Host h;
    for (unsigned second = 0; second < 10; ++second) {
        const Signal l = noise(second, 48000), r = noise(100 + second, 48000);
        CHECK((h.run(l, r) == Stereo{l, r}));
    }
}

TEST_CASE("入力と出力が同じ場所でも、別の場所の時と同じ結果になる") {
    const Signal l = noise(1), r = noise(2);
    Host h;
    Reference ref;
    for (const auto& [id, plain] : kUneven) {
        h.param(0, id, plain);
        ref.param(id, plain);
    }
    h.jump(1000, ParamId::LGain, 1.0);  // 途中で区切っても、読む前の入力を壊さない
    h.load(l, r);
    h.outBus.channelBuffers32 = h.in;
    Signal inR = r;
    SUBCASE("ステレオ") {}
    SUBCASE("モノラルで、出力の左が入力と同じ場所") {
        h.inBus.numChannels = 1;
        inR = l;
    }
    Stereo expected = ref.run(slice(l, 0, 1000), slice(inR, 0, 1000));
    ref.param(ParamId::LGain, 1.0);
    expected += ref.run(slice(l, 1000, l.size() - 1000), slice(inR, 1000, l.size() - 1000));
    h.process();
    CHECK((Stereo{h.left, h.right} == expected));
}

TEST_CASE("設定が音に効く: 6 つとも中核と同じ結果") {
    const Signal l = noise(3), r = noise(4);
    for (const auto& [id, plain] : kUneven) {
        CAPTURE(tag(id));
        Host h;
        Reference ref;
        h.param(0, id, plain);
        ref.param(id, plain);
        const Stereo out = h.run(l, r);
        CHECK_FALSE((out == Stereo{l, r}));
        CHECK((out == ref.run(l, r)));
    }
}

TEST_CASE("モノラルの入力: 左右に同じ音を入れたステレオと同じ結果") {
    const Signal in = noise(5);
    Host mono;
    mono.inBus.numChannels = 1;
    SUBCASE("R Delay だけで、右の出力だけが遅れる") {
        mono.param(0, ParamId::RDelay, 15.0);
        Signal late(in.size(), 0.0f);
        for (std::size_t i = 720; i < in.size(); ++i) late[i] = in[i - 720];
        CHECK((mono.run(in, noise(6)) == Stereo{in, late}));
    }
    SUBCASE("両方を中央に置くと +3 dB") {
        mono.param(0, ParamId::LPan, 0.0);
        mono.param(0, ParamId::RPan, 0.0);
        const Stereo out = mono.run(in, noise(6));
        CHECK((out.left == out.right));
        for (std::size_t i = 0; i < in.size(); ++i)
            REQUIRE(out.left[i] == doctest::Approx(in[i] * 1.4142135624).epsilon(1e-6));
    }
    SUBCASE("6 つとも変える。途中の変更もある") {
        Host stereo;
        for (Host* h : {&mono, &stereo}) {
            for (const auto& [id, plain] : kUneven) h->param(0, id, plain);
            h->param(777, ParamId::LDelay, 9.0);
        }
        CHECK((mono.run(in, noise(6)) == stereo.run(in, in)));
    }
}

TEST_CASE("入力の無音の印は、途中で区切った後ろにも効く") {
    Host h;
    h.param(1000, ParamId::LPan, -99.0);
    h.inBus.silenceFlags = 3;
    const Signal quiet = silence(4096);
    CHECK((h.run(noise(7), noise(8)) == Stereo{quiet, quiet}));
}

TEST_CASE("入力が止まった後も、遅延に残った音を出し切る") {
    const Signal l = noise(9), r = noise(10), quiet = silence(l.size());
    Host h;
    Reference ref;
    for (ParamId id : {ParamId::LDelay, ParamId::RDelay}) {
        h.param(0, id, 50.0);
        ref.param(id, 50.0);
    }
    CHECK((h.run(l, r) == ref.run(l, r)));
    SUBCASE("バスが無い") {
        h.data.numInputs = 0;
        h.data.inputs = nullptr;
    }
    SUBCASE("0 チャンネル") { h.inBus.numChannels = 0; }
    SUBCASE("チャンネルの並びが空") { h.inBus.channelBuffers32 = nullptr; }
    SUBCASE("ポインターが空") {
        h.load(l, r);
        h.in[0] = h.in[1] = nullptr;
        h.process();
        const Stereo out{h.outL, h.outR};
        CHECK_FALSE(isAllZero(out.left));
        CHECK((out == ref.run(quiet, quiet)));
        return;
    }
    SUBCASE("silenceFlags") { h.inBus.silenceFlags = 3; }
    const Stereo out = h.run(l, r);
    CHECK_FALSE(isAllZero(out.left));
    CHECK_FALSE(isAllZero(out.right));
    CHECK((out == ref.run(quiet, quiet)));
    // 報告した余韻より後は、厳密に 0
    REQUIRE(h.plugin->getTailSamples() <= l.size());
    CHECK((h.run(l, r) == Stereo{quiet, quiet}));
}

// from の次のサンプルから to までを、1 サンプルずつ直線で動かした時の音。
Stereo runLine(Reference& ref, const Signal& l, const Signal& r, ParamId id, int32 from, double y1, int32 to,
               double y2) {
    Stereo out;
    for (int32 i = from + 1; i <= to; ++i) {
        ref.normalized(id, i == to ? y2 : y1 + (y2 - y1) * (i - from) / (to - from));
        const auto at = static_cast<std::size_t>(i);
        out += ref.run(slice(l, at, 1), slice(r, at, 1));
    }
    return out;
}

TEST_CASE("オートメーション: 前の点から次の点までは直線") {
    const Signal l = noise(41), r = noise(42);
    for (const auto& [id, plain] : kUneven) {
        CAPTURE(tag(id));
        const double start = norm(id, spn::findParam(id)->defaultPlain), middle = norm(id, plain);
        Host h;
        Reference ref;
        h.point(999, id, middle);
        h.point(4095, id, 0.5);
        Stereo expected = runLine(ref, l, r, id, -1, start, 999, middle);
        expected += runLine(ref, l, r, id, 999, middle, 4095, 0.5);
        CHECK((h.run(l, r) == expected));
        h.point(4095, id, 0.25);  // 前のブロックの最後の点から続く
        CHECK((h.run(l, r) == runLine(ref, l, r, id, -1, 0.5, 4095, 0.25)));
        CHECK((h.run(l, r) == ref.run(l, r)));
    }
}

TEST_CASE("オートメーション: 読み込んだ状態の値からも直線が続く") {
    const Signal l = noise(43), r = noise(44);
    Host h;
    Reference ref;
    Host source;
    source.plugin->setParamNormalized(tag(ParamId::LGain), 0.2);
    Steinberg::MemoryStream stream;
    REQUIRE(source.plugin->getState(&stream) == kResultOk);
    stream.seek(0, IBStream::kIBSeekSet, nullptr);
    REQUIRE(h.plugin->setState(&stream) == kResultOk);
    ref.normalized(ParamId::LGain, 0.2);
    h.point(4095, ParamId::LGain, 0.6);
    const Stereo out = h.run(l, r), expected = runLine(ref, l, r, ParamId::LGain, -1, 0.2, 4095, 0.6);
    for (std::size_t i = 0; i < l.size(); ++i) REQUIRE(out.left[i] == doctest::Approx(expected.left[i]).epsilon(1e-5));
}

TEST_CASE("オートメーション: 段(2 点)は、その位置で効く") {
    const Signal l = noise(11), r = noise(12);
    Host h;
    Reference ref;
    h.jump(37, ParamId::RDelay, 10.0);
    h.jump(100, ParamId::LGain, -20.0);
    h.jump(100, ParamId::RPan, 0.0);
    h.jump(2000, ParamId::LGain, 6.0);
    Stereo expected = ref.run(slice(l, 0, 37), slice(r, 0, 37));
    ref.param(ParamId::RDelay, 10.0);
    expected += ref.run(slice(l, 37, 63), slice(r, 37, 63));
    ref.param(ParamId::LGain, -20.0);
    ref.param(ParamId::RPan, 0.0);
    expected += ref.run(slice(l, 100, 1900), slice(r, 100, 1900));
    ref.param(ParamId::LGain, 6.0);
    expected += ref.run(slice(l, 2000, 2096), slice(r, 2000, 2096));
    CHECK((h.run(l, r) == expected));
    CHECK((h.run(l, r) == ref.run(l, r)));  // 変えた値は次のブロックにも残る
}

TEST_CASE("オートメーション: ブロックの外の位置。前は頭で、後ろは最後に適用する") {
    const Signal l = noise(13), r = noise(14);
    Host h;
    Reference ref;
    h.param(-5, ParamId::LGain, -10.0);
    h.param(4096, ParamId::RGain, -10.0);
    h.param(99999, ParamId::RDelay, 5.0);
    ref.param(ParamId::LGain, -10.0);
    CHECK((h.run(l, r) == ref.run(l, r)));
    ref.param(ParamId::RGain, -10.0);
    ref.param(ParamId::RDelay, 5.0);
    CHECK((h.run(l, r) == ref.run(l, r)));
}

TEST_CASE("オートメーション: 点が逆順、ID の重なり、未知の ID、空の列、非数でも落ちない") {
    const Signal l = noise(15), r = noise(16);
    const auto gain = [](double plain) { return norm(ParamId::LGain, plain); };
    Host h;
    Reference ref;
    RawChanges raw;
    // 未知の ID の列が多くても、後ろの列を読み落とさない
    for (ParamID id : {0u, 99u, 103u, 203u, 300u, 999u, 0xffffffffu})
        raw.queues.emplace_back(id, Points{{0, 1.0}});
    raw.queues.emplace_back(tag(ParamId::LDelay), Points{});
    raw.queues.emplace_back(tag(ParamId::LGain), Points{{200, gain(-30)}, {100, gain(-20)}});
    raw.queues.emplace_back(tag(ParamId::LGain), Points{{50, gain(-10)}, {300, gain(3)}});
    raw.queues.emplace_back(tag(ParamId::RPan),
                            Points{{400, std::numeric_limits<double>::quiet_NaN()}});
    h.data.inputParameterChanges = &raw;
    Stereo expected = runLine(ref, l, r, ParamId::LGain, -1, gain(0), 50, gain(-10));
    expected += runLine(ref, l, r, ParamId::LGain, 50, gain(-10), 199,
                        gain(-10) + (gain(-30) - gain(-10)) * 149 / 150);
    ref.param(ParamId::LGain, -30.0);
    ref.param(ParamId::LGain, -20.0);  // 過去の位置の点は、その場で適用
    expected += ref.run(slice(l, 200, 1), slice(r, 200, 1));
    expected += runLine(ref, l, r, ParamId::LGain, 200, gain(-20), 300, gain(3));
    expected += ref.run(slice(l, 301, 3795), slice(r, 301, 3795));
    CHECK((h.run(l, r) == expected));
}

TEST_CASE("音を処理しない呼び出しでも、パラメータの変更は効く") {
    const Signal l = noise(17), r = noise(18);
    Host h;
    Reference ref;
    h.param(0, ParamId::LGain, -10.0);
    h.param(10, ParamId::LGain, 3.0);  // 同じパラメータでは最後の点が残る
    ref.param(ParamId::LGain, 3.0);
    SUBCASE("パラメータだけの呼び出し") { h.flush(); }
    SUBCASE("0 サンプル") { h.run({}, {}); }
    SUBCASE("出力が無い") {
        h.data.numOutputs = 0;
        h.run(l, r);
        h.data.numOutputs = 1;
    }
    CHECK((h.run(l, r) == ref.run(l, r)));
}

TEST_CASE("変更の列が無くても処理する") {
    const Signal l = noise(19), r = noise(20);
    Host h;
    h.data.inputParameterChanges = nullptr;
    CHECK((h.run(l, r) == Stereo{l, r}));
}

TEST_CASE("区切る大きさと処理モードで結果が変わらない") {
    const std::size_t total = 24000;
    const Signal l = noise(21, total), r = noise(22, total);
    Stereo first;
    for (const int32 mode : {int32(kRealtime), int32(kOffline)}) {
        for (const std::size_t block : {std::size_t{1}, std::size_t{7}, std::size_t{64},
                                        std::size_t{512}, std::size_t{4096}}) {
            CAPTURE(mode);
            CAPTURE(block);
            Host h(48000.0, mode);
            Stereo all;
            for (std::size_t from = 0; from < total; from += block) {
                const std::size_t n = std::min(block, total - from);
                // 1000 サンプルごとに 6 つとも動かす。Delay は動いている最中にまた変わる
                for (std::size_t at = 0; at < total; at += 1000) {
                    if (at < from || at >= from + n) continue;
                    const double x = static_cast<double>(at / 1000 * 7 % 11) / 10.0;
                    for (const spn::ParamInfo& p : spn::paramTable())
                        h.jump(static_cast<int32>(at - from), p.id,
                               p.minPlain + x * (p.maxPlain - p.minPlain));
                }
                all += h.run(slice(l, from, n), slice(r, from, n));
            }
            if (first.left.empty()) first = all;
            CHECK_FALSE(isAllZero(all.left));
            CHECK((all == first));
        }
    }
}

TEST_CASE("直線のオートメーションが、ブロックの最後の 1 点で渡されても、区切る大きさで結果が変わらない") {
    const std::size_t total = 24000, peak = 12000;
    const Signal l = noise(45, total), r = noise(46, total);
    // 半分までに端から端へ動き、残りで戻る
    const auto curve = [&](std::size_t at) {
        const double x = static_cast<double>(at) / static_cast<double>(peak);
        return x <= 1.0 ? x : 2.0 - x;
    };
    for (const spn::ParamInfo& p : spn::paramTable()) {
        CAPTURE(tag(p.id));
        Stereo first;
        for (const std::size_t block : {std::size_t{1}, std::size_t{7}, std::size_t{64}, std::size_t{2048},
                                        std::size_t{4096}}) {
            CAPTURE(block);
            Host h;
            h.point(0, p.id, 0.0);
            Stereo all;
            for (std::size_t from = 0; from < total; from += block) {
                const std::size_t n = std::min(block, total - from);
                if (peak >= from && peak < from + n) h.point(static_cast<int32>(peak - from), p.id, 1.0);
                h.point(static_cast<int32>(n - 1), p.id, curve(from + n - 1));
                all += h.run(slice(l, from, n), slice(r, from, n));
            }
            if (first.left.empty()) first = all;
            double worst = 0.0;
            for (std::size_t i = 0; i < total; ++i) {
                worst = std::max({worst, std::fabs(double(all.left[i]) - first.left[i]),
                                  std::fabs(double(all.right[i]) - first.right[i])});
            }
            CHECK(worst < 1e-3);  // 計算の誤差で、段に丸まる位置が 1 サンプルずれることはある
        }
    }
}

TEST_CASE("再生の開始: process が続いていても、最初のサンプルから設定どおり") {
    const Signal l = noise(47), r = noise(48), quiet = silence(l.size());
    CHECK((Host{}.plugin->getProcessContextRequirements() & IProcessContextRequirements::kNeedTransportState) != 0);
    Host h;
    Reference ref;
    ProcessContext context{};
    h.data.processContext = &context;
    h.run(quiet, quiet);  // 停止中
    h.param(0, ParamId::LGain, -40.0);
    h.run(quiet, quiet);
    context.state = ProcessContext::kPlaying;
    for (const auto& [id, plain] : kUneven) ref.param(id, plain);
    SUBCASE("値が、再生の最初のブロックの頭で届く") {
        for (const auto& [id, plain] : kUneven) h.param(0, id, plain);
    }
    SUBCASE("値が、止まっている間の最後のブロックで届く") {
        context.state = 0;
        for (const auto& [id, plain] : kUneven) h.param(0, id, plain);
        h.run(silence(8), silence(8));
        context.state = ProcessContext::kPlaying;
    }
    SUBCASE("先に、パラメータだけの呼び出しが来る") {
        h.flush();
        for (const auto& [id, plain] : kUneven) h.param(0, id, plain);
    }
    CHECK((h.run(l, r) == ref.run(l, r)));
    // 再生が続いている間の変更は滑らか
    h.param(0, ParamId::RPan, -100.0);
    ref.param(ParamId::RPan, -100.0);
    CHECK((h.run(l, r) == ref.run(l, r)));
}

TEST_CASE("再生の開始と停止: 値が変わらなければ、鳴っている音は途切れない") {
    const Signal l = noise(49), r = noise(50);
    Host h;
    Reference ref;
    for (const auto& [id, plain] : kUneven) {
        h.param(0, id, plain);
        ref.param(id, plain);
    }
    ProcessContext context{};
    h.data.processContext = &context;
    for (const uint32 state : {0u, uint32{ProcessContext::kPlaying}, 0u, uint32{ProcessContext::kPlaying}}) {
        context.state = state;
        CHECK((h.run(l, r) == ref.run(l, r)));
    }
}

TEST_CASE("setActive: サンプルレートを反映し、古い音を消して設定を残す") {
    const Signal l = noise(23), r = noise(24);
    Host h(48000.0);
    for (const auto& [id, plain] : kUneven) h.param(0, id, plain);
    h.run(l, r);
    h.param(0, ParamId::LDelay, 20.0);  // 動いている途中で止める
    h.run(l, r);
    h.plugin->setActive(false);
    h.setup(96000.0);
    h.plugin->setActive(true);
    Reference ref(96000.0);
    for (const auto& [id, plain] : kUneven) ref.param(id, plain);
    ref.param(ParamId::LDelay, 20.0);
    CHECK((h.run(l, r) == ref.run(l, r)));
}

TEST_CASE("setProcessing: 再開した時に、止まる前の音を出さない。設定は残る") {
    const Signal l = noise(25), r = noise(26);
    Host h;
    REQUIRE(h.plugin->setProcessing(true) == kResultOk);
    Reference ref;
    for (const auto& [id, plain] : kUneven) h.param(0, id, plain);
    h.run(l, r);
    h.param(0, ParamId::RDelay, 50.0);
    h.run(l, r);
    REQUIRE(h.plugin->setProcessing(false) == kResultOk);
    REQUIRE(h.plugin->setProcessing(true) == kResultOk);
    for (const auto& [id, plain] : kUneven) ref.param(id, plain);
    ref.param(ParamId::RDelay, 50.0);
    SUBCASE("すぐに音が来る") {}
    SUBCASE("先に、パラメータだけの呼び出しが来る") {
        h.param(0, ParamId::LGain, 1.0);
        ref.param(ParamId::LGain, 1.0);
        h.flush();
    }
    CHECK((h.run(l, r) == ref.run(l, r)));
    CHECK((h.run(l, r) == ref.run(l, r)));  // 2 回目のブロックでは消さない
}
