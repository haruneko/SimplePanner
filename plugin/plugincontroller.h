#pragma once

#include "public.sdk/source/vst/vsteditcontroller.h"

#include <vector>

namespace Steinberg {
namespace SimplePanner {

//------------------------------------------------------------------------
// SimplePannerController
//------------------------------------------------------------------------
class SimplePannerController : public Vst::EditController
{
public:
    // EditController のオーバーライド
    tresult PLUGIN_API initialize(FUnknown* context) SMTG_OVERRIDE;
    tresult PLUGIN_API setComponentState(IBStream* state) SMTG_OVERRIDE;
    // 値を変え、開いている画面に知らせる。Link はここでは働かない(REQUIREMENTS「Link L/R Gain」)
    tresult PLUGIN_API setParamNormalized(Vst::ParamID tag, Vst::ParamValue value) SMTG_OVERRIDE;
    IPlugView* PLUGIN_API createView(const char* name) SMTG_OVERRIDE;

    void editorAttached(Vst::EditorView* editor) SMTG_OVERRIDE;
    void editorRemoved(Vst::EditorView* editor) SMTG_OVERRIDE;
    void editorDestroyed(Vst::EditorView* editor) SMTG_OVERRIDE;

    // Create function
    static FUnknown* createInstance(void* /*context*/)
    {
        return (Vst::IEditController*)new SimplePannerController;
    }

private:
    std::vector<Vst::EditorView*> mEditors; // 開いている画面
};

} // namespace SimplePanner
} // namespace Steinberg
