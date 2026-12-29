#include "parameter_text.h"
#include "parameter_utils.h"

#include <cmath>
#include <iomanip>
#include <locale>
#include <sstream>

namespace Steinberg {
namespace SimplePanner {

namespace {

std::string fixed1(float value)
{
    std::ostringstream oss;
    oss.imbue(std::locale::classic());
    oss << std::fixed << std::setprecision(1) << value;
    return oss.str();
}

// 先頭の数値を読み、残りが空白か unit だけなら true
bool readNumber(const std::string& text, const std::string& unit, float& value)
{
    std::istringstream iss(text);
    iss.imbue(std::locale::classic());
    if (!(iss >> value) || !std::isfinite(value))
        return false;
    iss.clear();
    std::string rest;
    iss >> rest;
    if (!rest.empty() && rest != unit)
        return false;
    std::string extra;
    return !(iss >> extra);
}

} // namespace

//------------------------------------------------------------------------
std::string formatPanValue(float normalized)
{
    float pan = normalizedToPan(normalized);

    if (std::abs(pan) < 0.5f)
        return "C"; // Center

    int value = static_cast<int>(std::abs(pan) + 0.5f);
    return (pan < 0 ? "L" : "R") + std::to_string(value);
}

//------------------------------------------------------------------------
std::string formatGainValue(float normalized)
{
    float db = normalizedToDb(normalized);

    if (db <= ParamRange::kGainMin)
        return "-∞ dB";
    if (std::abs(db) < 0.05f)
        db = 0.0f; // "-0.0" と出さない
    return (db >= 0 ? "+" : "") + fixed1(db) + " dB";
}

//------------------------------------------------------------------------
std::string formatDelayValue(float normalized)
{
    return fixed1(normalizedToDelayMs(normalized)) + " ms";
}

//------------------------------------------------------------------------
std::string formatParameter(ParameterID id, float normalized)
{
    switch (id)
    {
        case kParamLeftPan:
        case kParamRightPan: return formatPanValue(normalized);
        case kParamLeftGain:
        case kParamRightGain:
        case kParamMasterGain: return formatGainValue(normalized);
        case kParamLeftDelay:
        case kParamRightDelay: return formatDelayValue(normalized);
        case kParamLinkGain: return isLinkOn(normalized) ? "On" : "Off";
        default: return {};
    }
}

//------------------------------------------------------------------------
bool parseParameter(ParameterID id, const std::string& text, double& normalized)
{
    float value = 0.0f;
    switch (id)
    {
        case kParamLeftPan:
        case kParamRightPan:
        {
            if (text.empty())
                return false;
            const char side = text[0];
            if (side == 'C' || side == 'c')
            {
                if (text.size() != 1)
                    return false;
            }
            else if (side == 'L' || side == 'l' || side == 'R' || side == 'r')
            {
                if (!readNumber(text.substr(1), "", value) || value < 0.0f)
                    return false;
                if (side == 'L' || side == 'l')
                    value = -value;
            }
            else if (!readNumber(text, "", value))
                return false;
            normalized = panToNormalized(clampPan(value));
            return true;
        }
        case kParamLeftGain:
        case kParamRightGain:
        case kParamMasterGain:
            if (text == "-∞ dB" || text == "-∞" || text == "-inf")
                value = ParamRange::kGainMin;
            else if (!readNumber(text, "dB", value))
                return false;
            normalized = dbToNormalized(clampGain(value));
            return true;
        case kParamLeftDelay:
        case kParamRightDelay:
            if (!readNumber(text, "ms", value))
                return false;
            normalized = delayMsToNormalized(clampDelay(value));
            return true;
        case kParamLinkGain:
            if (text != "On" && text != "Off")
                return false;
            normalized = text == "On" ? 1.0 : 0.0;
            return true;
        default: return false;
    }
}

} // namespace SimplePanner
} // namespace Steinberg
