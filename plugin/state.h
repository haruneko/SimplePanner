#pragma once

#include <array>

#include "pluginterfaces/base/ibstream.h"
#include "spn/params.h"

namespace spn {

// paramTable() の並びの実際の値。
using PlainValues = std::array<double, kParamCount>;

// 状態の形式は DESIGN §4.4。オーディオスレッドからは呼ばない。
bool writeState(Steinberg::IBStream* stream, const PlainValues& values);
// 知らない ID は飛ばし、無い ID は初期値にする。読めなければ false を返し、values を変えない。
bool readState(Steinberg::IBStream* stream, PlainValues& values);

}  // namespace spn
