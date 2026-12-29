// 値の表示のテスト
#include "parameter_text.h"
#include "parameter_utils.h"

#include <gtest/gtest.h>

using namespace Steinberg::SimplePanner;

//------------------------------------------------------------------------
// Pan Slider Formatting Tests
//------------------------------------------------------------------------

TEST(ParameterText, FormatPanValue_Center)
{
    // Center position (normalized 0.5 for left pan, which maps to 0.0 in plain value)
    float normalized = panToNormalized(0.0f);
    std::string result = formatPanValue(normalized);
    EXPECT_EQ(result, "C");
}

TEST(ParameterText, FormatPanValue_FullLeft)
{
    // Full left (-100)
    float normalized = panToNormalized(-100.0f);
    std::string result = formatPanValue(normalized);
    EXPECT_EQ(result, "L100");
}

TEST(ParameterText, FormatPanValue_FullRight)
{
    // Full right (+100)
    float normalized = panToNormalized(100.0f);
    std::string result = formatPanValue(normalized);
    EXPECT_EQ(result, "R100");
}

TEST(ParameterText, FormatPanValue_HalfLeft)
{
    // Half left (-50)
    float normalized = panToNormalized(-50.0f);
    std::string result = formatPanValue(normalized);
    EXPECT_EQ(result, "L50");
}

TEST(ParameterText, FormatPanValue_HalfRight)
{
    // Half right (+50)
    float normalized = panToNormalized(50.0f);
    std::string result = formatPanValue(normalized);
    EXPECT_EQ(result, "R50");
}

TEST(ParameterText, FormatPanValue_NearCenter)
{
    // Very close to center should still show "C"
    float normalized = panToNormalized(0.4f);
    std::string result = formatPanValue(normalized);
    EXPECT_EQ(result, "C");

    normalized = panToNormalized(-0.4f);
    result = formatPanValue(normalized);
    EXPECT_EQ(result, "C");
}

//------------------------------------------------------------------------
// Gain Knob Formatting Tests
//------------------------------------------------------------------------

TEST(ParameterText, FormatGainValue_Unity)
{
    // 0dB (unity gain)
    float normalized = dbToNormalized(0.0f);
    std::string result = formatGainValue(normalized);
    EXPECT_EQ(result, "+0.0 dB");
}

TEST(ParameterText, FormatGainValue_Mute)
{
    // -60dB (mute, displayed as -∞)
    float normalized = dbToNormalized(-60.0f);
    std::string result = formatGainValue(normalized);
    EXPECT_EQ(result, "-∞ dB");
}

TEST(ParameterText, FormatGainValue_Positive)
{
    // +6dB (max)
    float normalized = dbToNormalized(6.0f);
    std::string result = formatGainValue(normalized);
    EXPECT_EQ(result, "+6.0 dB");
}

TEST(ParameterText, FormatGainValue_Negative)
{
    // -12dB
    float normalized = dbToNormalized(-12.0f);
    std::string result = formatGainValue(normalized);
    EXPECT_EQ(result, "-12.0 dB");
}

TEST(ParameterText, FormatGainValue_SlightlyAboveMute)
{
    // -59dB should not be treated as -∞
    float normalized = dbToNormalized(-59.0f);
    std::string result = formatGainValue(normalized);
    EXPECT_EQ(result, "-59.0 dB");
}

TEST(ParameterText, FormatGainValue_Precision)
{
    // Test decimal precision
    float normalized = dbToNormalized(-3.5f);
    std::string result = formatGainValue(normalized);
    EXPECT_EQ(result, "-3.5 dB");
}

//------------------------------------------------------------------------
// Delay Knob Formatting Tests
//------------------------------------------------------------------------

TEST(ParameterText, FormatDelayValue_Zero)
{
    // 0ms (no delay)
    float normalized = delayMsToNormalized(0.0f);
    std::string result = formatDelayValue(normalized);
    EXPECT_EQ(result, "0.0 ms");
}

TEST(ParameterText, FormatDelayValue_Max)
{
    // 100ms (max delay)
    float normalized = delayMsToNormalized(100.0f);
    std::string result = formatDelayValue(normalized);
    EXPECT_EQ(result, "100.0 ms");
}

TEST(ParameterText, FormatDelayValue_Mid)
{
    // 50ms
    float normalized = delayMsToNormalized(50.0f);
    std::string result = formatDelayValue(normalized);
    EXPECT_EQ(result, "50.0 ms");
}

TEST(ParameterText, FormatDelayValue_Precision)
{
    // 25.5ms - test decimal precision
    float normalized = delayMsToNormalized(25.5f);
    std::string result = formatDelayValue(normalized);
    EXPECT_EQ(result, "25.5 ms");
}

TEST(ParameterText, FormatDelayValue_Small)
{
    // 0.5ms
    float normalized = delayMsToNormalized(0.5f);
    std::string result = formatDelayValue(normalized);
    EXPECT_EQ(result, "0.5 ms");
}

//------------------------------------------------------------------------
// Boundary Tests
//------------------------------------------------------------------------

TEST(ParameterText, FormatValues_Boundaries)
{
    // Test normalized value boundaries (0.0 and 1.0)

    // Pan at 0.0 should be full left
    std::string pan = formatPanValue(0.0f);
    EXPECT_EQ(pan, "L100");

    // Pan at 1.0 should be full right
    pan = formatPanValue(1.0f);
    EXPECT_EQ(pan, "R100");

    // Gain at 0.0 should be -60dB (-∞)
    std::string gain = formatGainValue(0.0f);
    EXPECT_EQ(gain, "-∞ dB");

    // Gain at 1.0 should be +6dB
    gain = formatGainValue(1.0f);
    EXPECT_EQ(gain, "+6.0 dB");

    // Delay at 0.0 should be 0ms
    std::string delay = formatDelayValue(0.0f);
    EXPECT_EQ(delay, "0.0 ms");

    // Delay at 1.0 should be 100ms
    delay = formatDelayValue(1.0f);
    EXPECT_EQ(delay, "100.0 ms");
}

TEST(ParameterText, FormatGainValue_NeverShowsMinusZero)
{
    EXPECT_EQ(formatGainValue(dbToNormalized(-0.04f)), "+0.0 dB");
    EXPECT_EQ(formatGainValue(dbToNormalized(-0.06f)), "-0.1 dB");
}

//------------------------------------------------------------------------
// Parsing Tests
//------------------------------------------------------------------------

TEST(ParameterText, Parse_AcceptsWhatFormatWrites)
{
    for (unsigned id = 0; id < kParamCount; ++id)
    {
        for (float v : {0.0f, 0.25f, 0.5f, 0.75f, 1.0f})
        {
            const auto param = static_cast<ParameterID>(id);
            const std::string text = formatParameter(param, v);
            double parsed = -1.0;
            EXPECT_TRUE(parseParameter(param, text, parsed)) << text;
            EXPECT_EQ(formatParameter(param, static_cast<float>(parsed)), text);
        }
    }
}

TEST(ParameterText, Parse_PlainNumbersAndClamping)
{
    double v = -1.0;
    EXPECT_TRUE(parseParameter(kParamLeftPan, "-50", v));
    EXPECT_NEAR(v, 0.25, 1e-6);
    EXPECT_TRUE(parseParameter(kParamLeftGain, "20", v));
    EXPECT_EQ(v, 1.0);
    EXPECT_TRUE(parseParameter(kParamLeftDelay, "10ms", v));
    EXPECT_NEAR(v, 0.1, 1e-6);
}

TEST(ParameterText, Parse_RejectsGarbage)
{
    double v = 0.3;
    for (const char* text : {"", "abc", "L", "Cx", "L-5", "10 dB", "1 2"})
        EXPECT_FALSE(parseParameter(kParamLeftPan, text, v)) << text;
    EXPECT_FALSE(parseParameter(kParamLeftGain, "3 ms", v));
    EXPECT_FALSE(parseParameter(kParamLeftDelay, "", v));
    EXPECT_FALSE(parseParameter(kParamLinkGain, "maybe", v));
    EXPECT_EQ(v, 0.3);
}
