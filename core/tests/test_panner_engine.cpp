// 信号の流れ全体のテスト
#include "panner_engine.h"
#include "parameter_utils.h"

#include <gtest/gtest.h>

#include <cmath>
#include <limits>
#include <vector>

using namespace Steinberg::SimplePanner;

namespace {

constexpr double kRate = 48000.0;

struct Stereo
{
    std::vector<float> left, right;
};

Stereo noise(std::size_t n)
{
    Stereo s;
    unsigned x = 1;
    const auto next = [&x] {
        x = x * 1664525u + 1013904223u;
        return static_cast<float>(x >> 8) / 8388608.0f - 1.0f;
    };
    for (std::size_t i = 0; i < n; ++i)
    {
        s.left.push_back(next());
        s.right.push_back(next());
    }
    return s;
}

Stereo run(PannerEngine& e, const Stereo& in, std::size_t block = 512)
{
    Stereo out{std::vector<float>(in.left.size()), std::vector<float>(in.left.size())};
    for (std::size_t i = 0; i < in.left.size(); i += block)
    {
        const std::size_t n = std::min(block, in.left.size() - i);
        e.process(&in.left[i], &in.right[i], &out.left[i], &out.right[i], static_cast<int>(n));
    }
    return out;
}

PannerEngine engine(const ParameterValues& values, double rate = kRate)
{
    PannerEngine e;
    e.prepare(rate);
    e.reset(values);
    return e;
}

Stereo constant(std::size_t n, float left, float right)
{
    return {std::vector<float>(n, left), std::vector<float>(n, right)};
}

} // namespace

TEST(PannerEngine, Default_IsBitExactPassThrough)
{
    for (double rate : {22050.0, 44100.0, 48000.0, 96000.0, 384000.0})
    {
        PannerEngine e = engine(defaultValues(), rate);
        const Stereo in = noise(4000);
        const Stereo out = run(e, in);
        EXPECT_TRUE(out.left == in.left) << rate;
        EXPECT_TRUE(out.right == in.right) << rate;
    }
}

// 0 dB の正規化値(10/11)は float でも double でもぴったり表せない
TEST(PannerEngine, ZeroDb_IsExactForBothPrecisions)
{
    for (double zero : {60.0 / 66.0, static_cast<double>(60.0f / 66.0f)})
    {
        ParameterValues v = defaultValues();
        v[kParamLeftGain] = v[kParamRightGain] = v[kParamMasterGain] = zero;
        PannerEngine e = engine(v);
        const Stereo in = noise(100);
        EXPECT_TRUE(run(e, in).left == in.left);
    }
}

TEST(PannerEngine, ReturnsToExactPassThroughAfterMoving)
{
    PannerEngine e = engine(defaultValues());
    const ParameterValues home = defaultValues();
    for (unsigned id = 0; id < kParamCount; ++id)
        e.setParameter(static_cast<ParameterID>(id), 0.4);
    run(e, noise(5000));
    for (unsigned id = 0; id < kParamCount; ++id)
        e.setParameter(static_cast<ParameterID>(id), home[id]);
    run(e, noise(48000));
    const Stereo in = noise(1000);
    const Stereo out = run(e, in);
    EXPECT_TRUE(out.left == in.left);
    EXPECT_TRUE(out.right == in.right);
}

TEST(PannerEngine, DelaysAreIndependentAndSampleAccurate)
{
    ParameterValues v = defaultValues();
    v[kParamLeftDelay] = delayMsToNormalized(10.0f);
    v[kParamRightDelay] = delayMsToNormalized(100.0f);
    PannerEngine e = engine(v);
    const Stereo in = noise(10000);
    const Stereo out = run(e, in);
    for (std::size_t i = 0; i < in.left.size(); ++i)
    {
        ASSERT_EQ(out.left[i], i < 480 ? 0.0f : in.left[i - 480]) << i;
        ASSERT_EQ(out.right[i], i < 4800 ? 0.0f : in.right[i - 4800]) << i;
    }
}

TEST(PannerEngine, SwapsChannels)
{
    ParameterValues v = defaultValues();
    v[kParamLeftPan] = 1.0;
    v[kParamRightPan] = 0.0;
    PannerEngine e = engine(v);
    const Stereo in = noise(1000);
    const Stereo out = run(e, in);
    EXPECT_TRUE(out.left == in.right);
    EXPECT_TRUE(out.right == in.left);
}

TEST(PannerEngine, CenterIsMinus3dBAndMasterApplies)
{
    ParameterValues v = defaultValues();
    v[kParamLeftPan] = v[kParamRightPan] = 0.5;
    v[kParamMasterGain] = dbToNormalized(-6.0f);
    PannerEngine e = engine(v);
    const Stereo out = run(e, constant(10, 1.0f, 0.5f));
    const float expected = 1.5f * std::sqrt(0.5f) * std::pow(10.0f, -6.0f / 20.0f);
    EXPECT_NEAR(out.left[5], expected, 1e-5f);
    EXPECT_NEAR(out.right[5], expected, 1e-5f);
}

TEST(PannerEngine, MinGain_BecomesExactSilence)
{
    PannerEngine e = engine(defaultValues());
    e.setParameter(kParamMasterGain, 0.0);
    const Stereo out = run(e, constant(48000, 1.0f, 1.0f));
    EXPECT_GT(out.left[100], 0.0f);
    EXPECT_EQ(out.left.back(), 0.0f);
    EXPECT_EQ(out.right.back(), 0.0f);
}

TEST(PannerEngine, GainAndPanChangesDoNotJump)
{
    PannerEngine e = engine(defaultValues());
    const Stereo in = constant(24000, 1.0f, 1.0f);
    float last = 1.0f;
    for (double target : {0.0, 1.0, 0.5})
    {
        e.setParameter(kParamLeftGain, target);
        e.setParameter(kParamLeftPan, 1.0 - target);
        for (float x : run(e, in).left)
        {
            ASSERT_LT(std::abs(x - last), 0.03f);
            last = x;
        }
    }
}

// 平滑化の速さは、サンプルレートによらず時定数 10 ms
TEST(PannerEngine, SmoothingTimeIsTheSameAtAnySampleRate)
{
    for (double rate : {44100.0, 48000.0, 96000.0, 192000.0})
    {
        PannerEngine e = engine(defaultValues(), rate);
        e.setParameter(kParamLeftGain, dbToNormalized(-20.0f));
        const Stereo out = run(e, constant(static_cast<std::size_t>(rate / 100), 1.0f, 1.0f));
        EXPECT_NEAR(linearToDb(out.left.back()), -20.0f * (1.0f - std::exp(-1.0f)), 0.1f) << rate;
    }
}

TEST(PannerEngine, SameOutputForAnyBlockSize)
{
    const Stereo in = noise(20000);
    ParameterValues v = defaultValues();
    v[kParamLeftDelay] = 0.123;
    const auto render = [&](std::size_t block) {
        PannerEngine e = engine(v);
        e.setParameter(kParamLeftPan, 0.7);
        e.setParameter(kParamMasterGain, 0.5);
        return run(e, in, block);
    };
    const Stereo reference = render(20000);
    for (std::size_t block : {1, 7, 64, 4096})
        EXPECT_TRUE(render(block).left == reference.left) << block;
}

TEST(PannerEngine, WorksInPlace)
{
    ParameterValues v = defaultValues();
    v[kParamLeftPan] = 0.3;
    v[kParamRightDelay] = 0.01;
    const Stereo in = noise(5000);
    PannerEngine a = engine(v), b = engine(v);
    const Stereo expected = run(a, in);
    Stereo io = in;
    b.process(io.left.data(), io.right.data(), io.left.data(), io.right.data(), 5000);
    EXPECT_TRUE(io.left == expected.left);
    EXPECT_TRUE(io.right == expected.right);
}

TEST(PannerEngine, ResetClearsDelayedSound)
{
    ParameterValues v = defaultValues();
    v[kParamLeftDelay] = 0.1;
    v[kParamRightDelay] = 0.1;
    PannerEngine e = engine(v);
    run(e, constant(1000, 1.0f, 1.0f));
    e.reset(v);
    const auto out = run(e, constant(1000, 0.0f, 0.0f));
    for (float x : out.left)
        ASSERT_EQ(x, 0.0f);
    for (float x : out.right)
        ASSERT_EQ(x, 0.0f);
}

TEST(PannerEngine, BadValuesAreContained)
{
    EXPECT_EQ(clampNormalized(std::numeric_limits<double>::quiet_NaN()), 0.0);
    EXPECT_EQ(clampNormalized(-1.0), 0.0);
    EXPECT_EQ(clampNormalized(2.0), 1.0);
    PannerEngine e = engine(defaultValues());
    for (double bad : {std::numeric_limits<double>::quiet_NaN(), std::numeric_limits<double>::infinity(), -5.0, 7.0})
    {
        for (unsigned id = 0; id <= kParamCount; ++id)
            e.setParameter(static_cast<ParameterID>(id), bad);
        for (float x : run(e, noise(8000)).left)
            ASSERT_TRUE(std::isfinite(x));
    }
}
