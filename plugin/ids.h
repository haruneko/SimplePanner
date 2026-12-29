#pragma once
#include "pluginterfaces/base/funknown.h"

namespace spn {

// 公開後は変えない。変えると既存の曲が開けなくなる(REQUIREMENTS「配布」)。
static const Steinberg::FUID kPluginUid(0x7582B934, 0x30B24654, 0x99AD337A, 0x3763634B);

}  // namespace spn
