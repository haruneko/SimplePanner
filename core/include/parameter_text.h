#pragma once

#include "params.h"
#include <string>

namespace Steinberg {
namespace SimplePanner {

//------------------------------------------------------------------------
// 値の表示(UTF-8)。画面とホスト側の一覧で同じものを使う
//------------------------------------------------------------------------
std::string formatPanValue(float normalized);   // "L100" "C" "R50"
std::string formatGainValue(float normalized);  // "-∞ dB" "+0.0 dB" "-3.5 dB"
std::string formatDelayValue(float normalized); // "10.5 ms"

std::string formatParameter(ParameterID id, float normalized);

// 表示の文字列や数字だけの入力を値に直す。読めなければ false を返し、normalized は変えない
bool parseParameter(ParameterID id, const std::string& text, double& normalized);

} // namespace SimplePanner
} // namespace Steinberg
