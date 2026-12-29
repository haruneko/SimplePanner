#pragma once

#include "public.sdk/source/vst/vstguieditor.h"
#include "vstgui/vstgui.h"
#include "plugids.h"

#include <vector>

namespace Steinberg {
namespace SimplePanner {

using namespace VSTGUI;

//------------------------------------------------------------------------
// SimplePannerEditor - Custom GUI Editor
//------------------------------------------------------------------------
class SimplePannerEditor : public Vst::VSTGUIEditor, public IControlListener
{
public:
    SimplePannerEditor(void* controller);
    virtual ~SimplePannerEditor();

    //--- from VSTGUIEditor ---------------
    bool PLUGIN_API open(void* parent, const PlatformType& platformType = PlatformType::kDefaultNative) SMTG_OVERRIDE;
    void PLUGIN_API close() SMTG_OVERRIDE;

    //--- IControlListener implementation -----------
    void valueChanged(CControl* control) SMTG_OVERRIDE;
    void controlBeginEdit(CControl* control) SMTG_OVERRIDE;
    void controlEndEdit(CControl* control) SMTG_OVERRIDE;

    // CFrame からも同じ通知が来る。ホストへは controlBeginEdit / controlEndEdit から 1 回だけ伝える
    void beginEdit(VSTGUI_INT32) SMTG_OVERRIDE {}
    void endEdit(VSTGUI_INT32) SMTG_OVERRIDE {}

    // パラメータの今の値を、部品と文字に反映する。ホストには何も伝えない
    void updateParameter(Vst::ParamID tag);

protected:
    //--- GUI Creation -------------------
    bool createUI();
    void updateValueDisplay(Vst::ParamID tag);

private:
    //--- Editing ------------------------
    // 1 回の操作(つかんでから離すまで)と、それで動かすパラメータ。Link が ON のゲインは左右の 2 つ
    struct Gesture
    {
        Vst::ParamID tag;
        std::vector<Vst::ParamID> targets;
    };
    std::vector<Vst::ParamID> targetsOf(Vst::ParamID tag);
    void finishGesture(size_t index);
    bool isInGesture(Vst::ParamID id) const;
    CControl* controlFor(Vst::ParamID tag) const;

    std::vector<Gesture> mGestures;

    //--- GUI Controls -------------------
    CSlider* mLeftPanSlider;
    CSlider* mRightPanSlider;
    CKnob* mLeftGainKnob;
    CKnob* mRightGainKnob;
    CKnob* mLeftDelayKnob;
    CKnob* mRightDelayKnob;
    CKnob* mMasterGainKnob;
    CTextButton* mLinkToggle;

    //--- Value Display Labels -----------
    CTextLabel* mLeftPanLabel;
    CTextLabel* mRightPanLabel;
    CTextLabel* mLeftGainLabel;
    CTextLabel* mRightGainLabel;
    CTextLabel* mLeftDelayLabel;
    CTextLabel* mRightDelayLabel;
    CTextLabel* mMasterGainLabel;
};

} // namespace SimplePanner
} // namespace Steinberg
