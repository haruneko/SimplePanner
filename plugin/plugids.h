#pragma once

#include "params.h"
#include "pluginterfaces/base/funknown.h"

namespace Steinberg {
namespace SimplePanner {

//------------------------------------------------------------------------
// Plugin UIDs
// 今後ずっと変えない。変えると、このプラグインを使った曲が開けなくなる(REQUIREMENTS「配布」)。
//------------------------------------------------------------------------
static const FUID ProcessorUID(0x938AF1E8, 0xF1A697D3, 0x75ABA1C4, 0x64ACA00C);
static const FUID ControllerUID(0x30235C79, 0xC0AA649F, 0xBD618727, 0x8493ACE0);

} // namespace SimplePanner
} // namespace Steinberg
