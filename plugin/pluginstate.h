#pragma once

#include "panner_engine.h"
#include "pluginterfaces/base/ibstream.h"

namespace Steinberg {
namespace SimplePanner {

//------------------------------------------------------------------------
// 保存形式: 版(int32、1)に続けて 8 個の正規化値(double、ParameterID の順)。リトルエンディアン
//------------------------------------------------------------------------

// 途中で切れているもの、数でない値を含むものは false を返し、values は変えない
bool readState(IBStream* stream, ParameterValues& values);
bool writeState(IBStream* stream, const ParameterValues& values);

} // namespace SimplePanner
} // namespace Steinberg
