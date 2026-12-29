#include "ids.h"
#include "plugin.h"
#include "public.sdk/source/main/pluginfactory.h"

using namespace Steinberg;
using namespace Steinberg::Vst;

BEGIN_FACTORY_DEF("Hal@shurabaP", "https://github.com/haruneko/SimplePanner", "")
DEF_CLASS2(INLINE_UID_FROM_FUID(spn::kPluginUid), PClassInfo::kManyInstances, kVstAudioEffectClass,
           "SimplePanner", 0, PlugType::kFxSpatial, SPN_VERSION, kVstVersionString,
           spn::Plugin::create)
END_FACTORY
