#pragma once

#include "pluginterfaces/vst/ivstaudioprocessor.h"

namespace spn {

class Panner;

// 1 ブロックの変更をサンプル位置の順に適用しながら、音を中核へ渡す(DESIGN §4.1、§4.2)。
// オーディオスレッドで呼ぶ。確保・ロック・例外なし。
void processBlock(Panner& panner, Steinberg::Vst::ProcessData& data) noexcept;

}  // namespace spn
