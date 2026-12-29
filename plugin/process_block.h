#pragma once

#include <array>

#include "pluginterfaces/vst/ivstaudioprocessor.h"
#include "spn/params.h"

namespace spn {

class Panner;

// パラメータごとの、最後に適用した正規化値。並びは paramTable と同じ。
using LastValues = std::array<Steinberg::Vst::ParamValue, kParamCount>;

// 1 ブロックの変更をサンプル位置の順に適用しながら、音を中核へ渡す(DESIGN §4.1、§4.2)。
// 点と点の間は直線とみなす。last は次のブロックの直線の始まりになるので、呼ぶ側が持ち続ける。
// オーディオスレッドで呼ぶ。確保・ロック・例外なし。
void processBlock(Panner& panner, LastValues& last, Steinberg::Vst::ProcessData& data) noexcept;

}  // namespace spn
