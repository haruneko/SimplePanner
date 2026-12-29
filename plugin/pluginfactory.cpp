#include "public.sdk/source/main/pluginfactory.h"
#include "pluginprocessor.h"
#include "plugincontroller.h"
#include "plugids.h"

#define PLUGIN_NAME "SimplePanner"

//------------------------------------------------------------------------
// ベンダー、URL、メール(空)
BEGIN_FACTORY_DEF("Hal@shurabaP", "https://github.com/haruneko/SimplePanner", "")

    DEF_CLASS2(INLINE_UID_FROM_FUID(Steinberg::SimplePanner::ProcessorUID),
               PClassInfo::kManyInstances,
               kVstAudioEffectClass,
               PLUGIN_NAME,
               Vst::kDistributable,
               Vst::PlugType::kFx,
               PANNER_VERSION,
               kVstVersionString,
               Steinberg::SimplePanner::SimplePannerProcessor::createInstance)

    DEF_CLASS2(INLINE_UID_FROM_FUID(Steinberg::SimplePanner::ControllerUID),
               PClassInfo::kManyInstances,
               kVstComponentControllerClass,
               PLUGIN_NAME "Controller",
               0,
               "",
               PANNER_VERSION,
               kVstVersionString,
               Steinberg::SimplePanner::SimplePannerController::createInstance)

END_FACTORY
