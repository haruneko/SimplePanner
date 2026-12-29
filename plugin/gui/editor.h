#pragma once

#include "public.sdk/source/vst/vsteditcontroller.h"

namespace spn::gui {

// 画面を作る。uidesc が読めなければ nullptr(ホストの代わりの一覧に任せる)。
Steinberg::IPlugView* createEditor(Steinberg::Vst::EditController& controller);

}  // namespace spn::gui
