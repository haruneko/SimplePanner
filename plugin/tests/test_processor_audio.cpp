// 音の出口まで通して確かめるテスト。ホストの呼び方の順番ごとに見る。

#include "parameter_utils.h"
#include "pluginprocessor.h"
#include "plugids.h"

#include "base/source/fstreamer.h"
#include "public.sdk/source/common/memorystream.h"
#include "public.sdk/source/vst/hosting/parameterchanges.h"
#include <gtest/gtest.h>

#include <array>
#include <cmath>
#include <limits>
#include <vector>

using namespace Steinberg;
using namespace Steinberg::Vst;
using namespace Steinberg::SimplePanner;

namespace {

constexpr double kRate = 48000.0;
using State = std::array<double, kParamCount>;

State defaultState()
{
    State s{};
    s[kParamLeftPan] = panToNormalized(ParamDefault::kLeftPan);
    s[kParamLeftGain] = dbToNormalized(ParamDefault::kLeftGain);
    s[kParamRightPan] = panToNormalized(ParamDefault::kRightPan);
    s[kParamRightGain] = dbToNormalized(ParamDefault::kRightGain);
    s[kParamMasterGain] = dbToNormalized(ParamDefault::kMasterGain);
    return s;
}

struct Stereo
{
    std::vector<float> left, right;
};

Stereo impulse(int32 n, float left = 1.0f, float right = 0.5f)
{
    Stereo s{std::vector<float>(static_cast<size_t>(n)), std::vector<float>(static_cast<size_t>(n))};
    s.left[0] = left;
    s.right[0] = right;
    return s;
}

Stereo constant(int32 n, float left, float right)
{
    return {std::vector<float>(static_cast<size_t>(n), left), std::vector<float>(static_cast<size_t>(n), right)};
}

// 1 ブロックずつ呼ぶ最小のホスト
struct Host
{
    IPtr<SimplePannerProcessor> processor = owned(new SimplePannerProcessor);
    ParameterChanges changes{16};
    // 使っていないバスでは、ホストは番地に null を渡してよい
    bool isInputNull = false, isOutputNull = false;
    uint64 silenceFlags = 0; // 最後の process が返したもの

    Host() { EXPECT_EQ(processor->initialize(nullptr), kResultOk); }
    ~Host()
    {
        processor->setActive(false);
        processor->terminate();
    }
    void activate(double rate = kRate)
    {
        ProcessSetup setup{kRealtime, kSample32, 65536, rate};
        EXPECT_EQ(processor->setupProcessing(setup), kResultOk);
        EXPECT_EQ(processor->setActive(true), kResultOk);
    }
    tresult load(const State& s, size_t count = kParamCount)
    {
        MemoryStream stream;
        IBStreamer out(&stream, kLittleEndian);
        out.writeInt32(1);
        for (size_t i = 0; i < count; ++i)
            out.writeDouble(s[i]);
        stream.seek(0, IBStream::kIBSeekSet, nullptr);
        return processor->setState(&stream);
    }
    State save()
    {
        MemoryStream stream;
        EXPECT_EQ(processor->getState(&stream), kResultOk);
        stream.seek(0, IBStream::kIBSeekSet, nullptr);
        IBStreamer in(&stream, kLittleEndian);
        int32 version = 0;
        EXPECT_TRUE(in.readInt32(version));
        State s{};
        for (double& v : s)
            EXPECT_TRUE(in.readDouble(v));
        return s;
    }
    void param(ParamID id, double value, int32 offset = 0)
    {
        int32 index = 0;
        changes.addParameterData(id, index)->addPoint(offset, value, index);
    }
    Stereo process(Stereo in, bool hasInput = true)
    {
        const auto n = static_cast<int32>(in.left.size());
        Stereo out = constant(n, 99.0f, 99.0f);
        float* inputs[] = {isInputNull ? nullptr : in.left.data(), isInputNull ? nullptr : in.right.data()};
        float* outputs[] = {isOutputNull ? nullptr : out.left.data(), isOutputNull ? nullptr : out.right.data()};
        AudioBusBuffers inBus, outBus;
        inBus.numChannels = outBus.numChannels = 2;
        inBus.channelBuffers32 = inputs;
        outBus.channelBuffers32 = outputs;
        ProcessData data;
        data.numSamples = n;
        data.symbolicSampleSize = kSample32;
        data.numInputs = hasInput ? 1 : 0;
        data.inputs = hasInput ? &inBus : nullptr;
        data.numOutputs = 1;
        data.outputs = &outBus;
        data.inputParameterChanges = &changes;
        EXPECT_EQ(processor->process(data), kResultOk);
        changes.clearQueue();
        silenceFlags = outBus.silenceFlags;
        return out;
    }
};

int firstNonZero(const std::vector<float>& v)
{
    for (size_t i = 0; i < v.size(); ++i)
        if (std::abs(v[i]) > 1e-4f)
            return static_cast<int>(i);
    return -1;
}

} // namespace

TEST(ProcessorAudio, Default_PassesInputBitExact)
{
    Host h;
    h.activate();
    Stereo in = constant(1000, 0, 0);
    for (size_t i = 0; i < in.left.size(); ++i)
    {
        in.left[i] = std::sin(0.05f * static_cast<float>(i));
        in.right[i] = std::cos(0.07f * static_cast<float>(i));
    }
    const Stereo out = h.process(in);
    EXPECT_TRUE(out.left == in.left);
    EXPECT_TRUE(out.right == in.right);
}

// ホストが曲を開くときの順番。保存した遅延が、つまみに触るまで効かなかった
TEST(ProcessorAudio, SavedDelay_AppliedWhenStateIsLoadedBeforeActivation)
{
    State s = defaultState();
    s[kParamLeftDelay] = delayMsToNormalized(10.0f);
    s[kParamRightDelay] = delayMsToNormalized(100.0f);
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0})
    {
        Host h;
        EXPECT_EQ(h.load(s), kResultOk);
        h.activate(rate);
        const Stereo out = h.process(impulse(static_cast<int32>(rate / 5)));
        EXPECT_EQ(firstNonZero(out.left), static_cast<int>(rate / 100)) << rate;
        EXPECT_EQ(firstNonZero(out.right), static_cast<int>(rate / 10)) << rate;
    }
}

TEST(ProcessorAudio, Delay_FollowsSampleRateChangeOnReactivation)
{
    State s = defaultState();
    s[kParamLeftDelay] = delayMsToNormalized(10.0f);
    Host h;
    h.load(s);
    h.activate(48000.0);
    h.processor->setActive(false);
    h.activate(96000.0);
    EXPECT_EQ(firstNonZero(h.process(impulse(2000)).left), 960);
}

TEST(ProcessorAudio, StateLoadedWhileActive_ReachesTheSound)
{
    Host h;
    h.activate();
    h.process(constant(512, 1.0f, 1.0f));
    State s = defaultState();
    s[kParamLeftPan] = panToNormalized(100.0f);
    s[kParamLeftGain] = dbToNormalized(-20.0f);
    s[kParamRightPan] = panToNormalized(-100.0f);
    s[kParamRightGain] = dbToNormalized(-6.0f);
    s[kParamMasterGain] = dbToNormalized(-10.0f);
    s[kParamLeftDelay] = delayMsToNormalized(1.0f);
    EXPECT_EQ(h.load(s), kResultOk);
    const Stereo out = h.process(constant(48000, 1.0f, 1.0f));
    EXPECT_NEAR(out.right.back(), std::pow(10.0f, -30.0f / 20.0f), 1e-5f);
    EXPECT_NEAR(out.left.back(), std::pow(10.0f, -16.0f / 20.0f), 1e-5f);
}

// 動き始めてから、最初の音より前に保存した値を渡すホストもありうる
TEST(ProcessorAudio, StateLoadedBeforeFirstBlock_SoundsFromTheFirstSample)
{
    State s = defaultState();
    s[kParamLeftPan] = panToNormalized(100.0f);
    s[kParamMasterGain] = 0.0; // 無音
    for (bool isRestarted : {false, true})
    {
        Host h;
        h.activate();
        h.processor->setProcessing(true);
        if (isRestarted)
        {
            h.process(constant(512, 1.0f, 1.0f));
            h.processor->setProcessing(false);
            h.processor->setProcessing(true);
        }
        EXPECT_EQ(h.load(s), kResultOk);
        h.process(constant(0, 0, 0)); // 値だけを渡す、長さ 0 の呼び出し
        const Stereo out = h.process(constant(512, 1.0f, 1.0f));
        EXPECT_EQ(firstNonZero(out.left), -1) << isRestarted;
        EXPECT_EQ(firstNonZero(out.right), -1) << isRestarted;
    }
}

// パラメータの変化として届いた値も、最初の音より前なら同じ
TEST(ProcessorAudio, ParameterSentBeforeFirstSound_SoundsFromTheFirstSample)
{
    for (bool isFlushed : {false, true}) // 長さ 0 の呼び出しで届くか、最初のブロックの頭で届くか
        for (bool isRestarted : {false, true})
        {
            Host h;
            h.activate();
            h.processor->setProcessing(true);
            if (isRestarted)
            {
                h.process(constant(512, 1.0f, 1.0f));
                h.processor->setProcessing(false);
                h.processor->setProcessing(true);
            }
            h.param(kParamMasterGain, 0.0);
            if (isFlushed)
                h.process(constant(0, 0, 0));
            const Stereo out = h.process(constant(512, 1.0f, 1.0f));
            EXPECT_EQ(firstNonZero(out.left), -1) << isFlushed << isRestarted;
            EXPECT_EQ(firstNonZero(out.right), -1) << isFlushed << isRestarted;
            EXPECT_EQ(h.save()[kParamMasterGain], 0.0);
        }
}

// 最初のブロックに続きの点があれば、頭の値で始めて、そこからなめらかにつなぐ
TEST(ProcessorAudio, FirstBlock_StartsFromThePointAtItsHead)
{
    Host h;
    h.activate();
    h.param(kParamMasterGain, 0.0);
    h.param(kParamMasterGain, dbToNormalized(0.0f), 256);
    h.param(kParamRightGain, 0.0, 256); // 頭に点が無ければ、元の値から始める
    const Stereo out = h.process(constant(48000, 1.0f, 1.0f));
    EXPECT_LT(out.left.front(), 0.01f);
    EXPECT_EQ(out.left.back(), 1.0f);
    EXPECT_EQ(out.right.back(), 0.0f);

    Host late;
    late.activate();
    late.param(kParamMasterGain, 0.0, 256);
    EXPECT_GT(late.process(constant(512, 1.0f, 1.0f)).left.front(), 0.9f);
}

// 鳴っている間の変化は、長さ 0 の呼び出しで届いてもなめらかにつなぐ
TEST(ProcessorAudio, ParameterSentWhilePlaying_IsSmoothed)
{
    for (bool isFlushed : {false, true})
    {
        Host h;
        h.activate();
        h.process(constant(512, 1.0f, 1.0f));
        h.param(kParamMasterGain, 0.0);
        if (isFlushed)
            h.process(constant(0, 0, 0));
        const Stereo out = h.process(constant(48000, 1.0f, 1.0f));
        EXPECT_GT(out.left.front(), 0.9f) << isFlushed;
        EXPECT_EQ(out.left.back(), 0.0f) << isFlushed;
    }
}

// 鳴っている間の読み込みは、これまでどおりなめらかにつなぐ
TEST(ProcessorAudio, StateLoadedWhilePlaying_IsSmoothed)
{
    Host h;
    h.activate();
    h.process(constant(512, 1.0f, 1.0f));
    State s = defaultState();
    s[kParamMasterGain] = dbToNormalized(-20.0f);
    h.load(s);
    const Stereo out = h.process(constant(48000, 1.0f, 1.0f));
    EXPECT_GT(out.left.front(), 0.9f);
    EXPECT_NEAR(out.left.back(), 0.1f, 1e-5f);
}

TEST(ProcessorAudio, Automation_ReachesSoundAndSavedState)
{
    Host h;
    h.activate();
    h.param(kParamLeftGain, 0.0); // -60 dB は完全な無音
    h.param(kParamRightDelay, delayMsToNormalized(5.0f));
    h.param(kParamLinkGain, 1.0);
    const Stereo out = h.process(constant(48000, 1.0f, 1.0f));
    EXPECT_EQ(out.left.back(), 0.0f);
    EXPECT_EQ(out.right.back(), 1.0f);
    EXPECT_EQ(firstNonZero(out.right), 240);
    const State s = h.save();
    EXPECT_EQ(s[kParamLeftGain], 0.0);
    EXPECT_NEAR(s[kParamRightDelay], 0.05, 1e-6);
    EXPECT_EQ(s[kParamLinkGain], 1.0);
}

TEST(ProcessorAudio, UnequalGainsWithLinkOn_AreKept)
{
    State s = defaultState();
    s[kParamLeftGain] = dbToNormalized(-20.0f);
    s[kParamRightGain] = dbToNormalized(0.0f);
    s[kParamLinkGain] = 1.0;
    Host h;
    h.load(s);
    h.activate();
    const Stereo out = h.process(constant(64, 1.0f, 1.0f));
    EXPECT_NEAR(out.left.back(), 0.1f, 1e-5f);
    EXPECT_NEAR(out.right.back(), 1.0f, 1e-5f);
    EXPECT_TRUE(h.save() == s);
}

TEST(ProcessorAudio, BrokenState_IsRejectedWithoutPartialChange)
{
    Host h;
    const State before = h.save();
    State s;
    s.fill(0.25);
    EXPECT_NE(h.load(s, 5), kResultOk);
    EXPECT_TRUE(h.save() == before);
    s[kParamLeftDelay] = std::numeric_limits<double>::quiet_NaN();
    EXPECT_NE(h.load(s), kResultOk);
    EXPECT_TRUE(h.save() == before);
    s[kParamLeftDelay] = 7.0;
    s[kParamRightPan] = -3.0;
    EXPECT_EQ(h.load(s), kResultOk);
    EXPECT_EQ(h.save()[kParamLeftDelay], 1.0);
    EXPECT_EQ(h.save()[kParamRightPan], 0.0);
}

TEST(ProcessorAudio, OnlyStereoToStereo)
{
    Host h;
    SpeakerArrangement mono = SpeakerArr::kMono, stereo = SpeakerArr::kStereo;
    EXPECT_NE(h.processor->setBusArrangements(&mono, 1, &mono, 1), kResultTrue);
    EXPECT_NE(h.processor->setBusArrangements(&mono, 1, &stereo, 1), kResultTrue);
    EXPECT_NE(h.processor->setBusArrangements(nullptr, 0, &stereo, 1), kResultTrue);
    EXPECT_EQ(h.processor->setBusArrangements(&stereo, 1, &stereo, 1), kResultTrue);
    SpeakerArrangement now = 0;
    h.processor->getBusArrangement(kInput, 0, now);
    EXPECT_EQ(now, stereo);
}

TEST(ProcessorAudio, NoInputBus_OutputsSilence)
{
    Host h;
    h.activate();
    const Stereo out = h.process(constant(64, 1.0f, 1.0f), false);
    EXPECT_EQ(firstNonZero(out.left), -1);
    EXPECT_EQ(firstNonZero(out.right), -1);
    EXPECT_EQ(h.silenceFlags, 3u);
    h.process(constant(64, 1.0f, 1.0f));
    EXPECT_EQ(h.silenceFlags, 0u); // 音が出ているのに無音と伝えない
}

TEST(ProcessorAudio, InactiveBusesWithNullBuffers_AreSafe)
{
    Host h;
    h.activate();
    h.isInputNull = true;
    const Stereo out = h.process(constant(64, 1.0f, 1.0f));
    EXPECT_EQ(firstNonZero(out.left), -1);
    EXPECT_EQ(firstNonZero(out.right), -1);
    h.isOutputNull = true;
    h.process(constant(64, 1.0f, 1.0f));
    h.isInputNull = false;
    h.process(constant(64, 1.0f, 1.0f));
}

// setActive を挟まずに止めて、別の位置から再生するホストがありうる
TEST(ProcessorAudio, RestartingProcessing_ClearsDelayedSound)
{
    State s = defaultState();
    s[kParamLeftDelay] = 1.0;
    s[kParamRightDelay] = 1.0;
    Host h;
    h.load(s);
    h.activate();
    h.processor->setProcessing(true);
    h.process(constant(4800, 1.0f, 1.0f));
    h.processor->setProcessing(false);
    h.processor->setProcessing(true);
    const Stereo silent = h.process(constant(4800, 0.0f, 0.0f));
    EXPECT_EQ(firstNonZero(silent.left), -1);
    EXPECT_EQ(firstNonZero(silent.right), -1);
    const Stereo out = h.process(impulse(9600)); // 設定は残る
    EXPECT_EQ(firstNonZero(out.left), 4800);
    EXPECT_EQ(firstNonZero(out.right), 4800);
}

TEST(ProcessorAudio, LastPointOfABlockWins)
{
    Host h;
    h.activate();
    int32 index = 0;
    IParamValueQueue* queue = h.changes.addParameterData(kParamLeftGain, index);
    queue->addPoint(0, 0.0, index);
    queue->addPoint(63, dbToNormalized(-20.0f), index);
    h.process(constant(64, 1.0f, 1.0f));
    EXPECT_NEAR(h.process(constant(48000, 1.0f, 1.0f)).left.back(), 0.1f, 1e-5f);
}

// 遅延は狙った効果なので、補正されないよう遅れとしては報告しない。余韻としては報告する
TEST(ProcessorAudio, DelayIsReportedAsTailNotLatency)
{
    State s = defaultState();
    s[kParamLeftDelay] = 1.0;
    Host h;
    h.load(s);
    h.activate();
    EXPECT_EQ(h.processor->getLatencySamples(), 0u);
    EXPECT_GE(h.processor->getTailSamples(), 4800u);
    EXPECT_LT(h.processor->getTailSamples(), 48000u);
}
