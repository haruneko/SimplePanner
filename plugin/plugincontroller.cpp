#include "plugincontroller.h"
#include "panner_engine.h"
#include "parameter_text.h"
#include "parameter_utils.h"
#include "plugids.h"
#include "plugineditor.h"
#include "pluginstate.h"

#include "public.sdk/source/vst/utility/stringconvert.h"

#include <algorithm>
#include <cstring>

namespace Steinberg {
namespace SimplePanner {

namespace {

//------------------------------------------------------------------------
// ホスト側の一覧やオートメーションにも、画面と同じ文字で値を出す
//------------------------------------------------------------------------
class PannerParameter : public Vst::Parameter
{
public:
    // 単位は表示の文字に含める。units にも入れると二重に出すホストがありうる
    PannerParameter(ParameterID id, const Vst::TChar* title, double defaultValue, int32 stepCount)
        : Vst::Parameter(title, id, nullptr, defaultValue, stepCount), mId(id)
    {
    }

    void toString(Vst::ParamValue normalized, Vst::String128 string) const SMTG_OVERRIDE
    {
        Vst::StringConvert::convert(formatParameter(mId, static_cast<float>(normalized)), string);
    }
    bool fromString(const Vst::TChar* string, Vst::ParamValue& normalized) const SMTG_OVERRIDE
    {
        return parseParameter(mId, Vst::StringConvert::convert(string), normalized);
    }
    Vst::ParamValue toPlain(Vst::ParamValue normalized) const SMTG_OVERRIDE
    {
        const Range r = range();
        return r.min + normalized * (r.max - r.min);
    }
    Vst::ParamValue toNormalized(Vst::ParamValue plain) const SMTG_OVERRIDE
    {
        const Range r = range();
        return clampNormalized((plain - r.min) / (r.max - r.min));
    }

private:
    struct Range
    {
        double min, max;
    };
    Range range() const
    {
        switch (mId)
        {
            case kParamLeftPan:
            case kParamRightPan: return {ParamRange::kPanMin, ParamRange::kPanMax};
            case kParamLeftGain:
            case kParamRightGain:
            case kParamMasterGain: return {ParamRange::kGainMin, ParamRange::kGainMax};
            case kParamLeftDelay:
            case kParamRightDelay: return {ParamRange::kDelayMin, ParamRange::kDelayMax};
            default: return {0.0, 1.0};
        }
    }

    ParameterID mId;
};

} // namespace

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerController::initialize(FUnknown* context)
{
    tresult result = EditController::initialize(context);
    if (result != kResultOk)
        return result;

    const ParameterValues defaults = defaultValues();
    const auto add = [&](ParameterID id, const Vst::TChar* title, int32 stepCount = 0) {
        parameters.addParameter(new PannerParameter(id, title, defaults[id], stepCount));
    };
    add(kParamLeftPan, STR16("Left Pan"));       // -100 to +100
    add(kParamLeftGain, STR16("Left Gain"));     // -60dB to +6dB
    add(kParamLeftDelay, STR16("Left Delay"));   // 0ms to 100ms
    add(kParamRightPan, STR16("Right Pan"));
    add(kParamRightGain, STR16("Right Gain"));
    add(kParamRightDelay, STR16("Right Delay"));
    add(kParamMasterGain, STR16("Master Gain"));
    add(kParamLinkGain, STR16("Link L/R Gain"), 1); // On/Off

    return kResultTrue;
}

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerController::setComponentState(IBStream* state)
{
    ParameterValues values{};
    if (!readState(state, values))
        return kResultFalse;

    for (uint32 id = 0; id < kParamCount; ++id)
        setParamNormalized(id, values[id]);
    return kResultOk;
}

//------------------------------------------------------------------------
tresult PLUGIN_API SimplePannerController::setParamNormalized(Vst::ParamID tag, Vst::ParamValue value)
{
    const tresult result = EditController::setParamNormalized(tag, value);
    if (result == kResultTrue)
        for (Vst::EditorView* editor : mEditors)
            static_cast<SimplePannerEditor*>(editor)->updateParameter(tag);
    return result;
}

//------------------------------------------------------------------------
IPlugView* PLUGIN_API SimplePannerController::createView(const char* name)
{
    // Check if editor view is requested
    if (name && strcmp(name, Vst::ViewType::kEditor) == 0)
        return new SimplePannerEditor(static_cast<Vst::EditController*>(this));
    return nullptr;
}

//------------------------------------------------------------------------
void SimplePannerController::editorAttached(Vst::EditorView* editor)
{
    mEditors.push_back(editor);
}

//------------------------------------------------------------------------
void SimplePannerController::editorRemoved(Vst::EditorView* editor)
{
    mEditors.erase(std::remove(mEditors.begin(), mEditors.end(), editor), mEditors.end());
}

//------------------------------------------------------------------------
void SimplePannerController::editorDestroyed(Vst::EditorView* editor)
{
    editorRemoved(editor); // removed を呼ばずに捨てるホストへの備え
}

} // namespace SimplePanner
} // namespace Steinberg
