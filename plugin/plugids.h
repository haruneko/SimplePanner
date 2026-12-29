#pragma once

#include "pluginterfaces/base/funknown.h"
#include "params.h"

namespace Steinberg {
namespace SimplePanner {

//------------------------------------------------------------------------
// Plugin UIDs
// これらは一意である必要があります。本番環境では必ず変更してください。
//------------------------------------------------------------------------
static const FUID ProcessorUID(0xA1B2C3D4, 0xE5F61234, 0x56789ABC, 0xDEF01234);
static const FUID ControllerUID(0x4D3C2B1A, 0x43216F5E, 0xCBA98765, 0x43210FED);

//------------------------------------------------------------------------
// Plugin Information
//------------------------------------------------------------------------
namespace PluginInfo {
    constexpr const char* kName = "SimplePanner";
    constexpr const char* kVendor = "Example Company";
    constexpr const char* kVersion = "1.0.0";
    constexpr const char* kEmail = "info@example.com";
    constexpr const char* kUrl = "https://www.example.com";
}

} // namespace SimplePanner
} // namespace Steinberg
