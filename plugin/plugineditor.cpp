#include "plugineditor.h"
#include "parameter_text.h"
#include "parameter_utils.h"

namespace Steinberg {
namespace SimplePanner {

//------------------------------------------------------------------------
// GUI Dimensions
//------------------------------------------------------------------------
constexpr int32 kEditorWidth = 600;
constexpr int32 kEditorHeight = 400;

//------------------------------------------------------------------------
// Shift を押しながらつかむと細かく動かせるつまみ
//------------------------------------------------------------------------
namespace {

class FineKnob : public CKnob
{
public:
    using CKnob::CKnob;

    CMouseEventResult onMouseDown(CPoint& where, const CButtonState& buttons) SMTG_OVERRIDE
    {
        // VSTGUI は円を描くドラッグのとき Shift を無視する。Alt を足すと直線のドラッグになり、Shift が効く
        CButtonState state = buttons;
        if ((state & kZoomModifier) && getFrame()->getKnobMode() != kLinearMode)
            state |= kAlt;
        return CKnob::onMouseDown(where, state);
    }

    void onMouseWheelEvent(MouseWheelEvent& event) SMTG_OVERRIDE
    {
        // VSTGUI は横のホイールでも、値を動かさずに操作の始まりと終わりだけを伝えてしまう
        if (event.deltaY != 0.)
            CKnob::onMouseWheelEvent(event);
    }
};

//------------------------------------------------------------------------
// 普通の(縦の)ホイールでも動く横のスライダー
//------------------------------------------------------------------------
class WheelSlider : public CSlider
{
public:
    using CSlider::CSlider;

    void onMouseWheelEvent(MouseWheelEvent& event) SMTG_OVERRIDE
    {
        // VSTGUI の横のスライダーは deltaX だけを見て、正の向きを左とする。
        // 右へ回したときも、向こうへ回したときも、右へ動かす
        event.deltaX = -(event.deltaX != 0. ? event.deltaX : event.deltaY);
        CSlider::onMouseWheelEvent(event);
    }
};

//------------------------------------------------------------------------
// ホイールの 1 目盛りで動く量(正規化値)
//------------------------------------------------------------------------
float wheelStep(Vst::ParamID tag)
{
    switch (tag)
    {
        case kParamLeftPan:
        case kParamRightPan: return 2.0f / (ParamRange::kPanMax - ParamRange::kPanMin);
        case kParamLeftDelay:
        case kParamRightDelay: return 1.0f / (ParamRange::kDelayMax - ParamRange::kDelayMin);
        default: return 1.0f / (ParamRange::kGainMax - ParamRange::kGainMin);
    }
}

} // namespace

//------------------------------------------------------------------------
// SimplePannerEditor - Constructor
//------------------------------------------------------------------------
SimplePannerEditor::SimplePannerEditor(void* controller)
: Vst::VSTGUIEditor(controller)
, mLeftPanSlider(nullptr)
, mRightPanSlider(nullptr)
, mLeftGainKnob(nullptr)
, mRightGainKnob(nullptr)
, mLeftDelayKnob(nullptr)
, mRightDelayKnob(nullptr)
, mMasterGainKnob(nullptr)
, mLinkToggle(nullptr)
, mLeftPanLabel(nullptr)
, mRightPanLabel(nullptr)
, mLeftGainLabel(nullptr)
, mRightGainLabel(nullptr)
, mLeftDelayLabel(nullptr)
, mRightDelayLabel(nullptr)
, mMasterGainLabel(nullptr)
{
    // Set editor size
    ViewRect viewRect(0, 0, kEditorWidth, kEditorHeight);
    setRect(viewRect);

    // ダブルクリックか Ctrl+クリックで初期値に戻す(VSTGUI の既定は Ctrl+クリックだけ)。
    // ボタンの素早い 2 回目のクリックは、普通のクリックとして扱う
    CControl::CheckDefaultValueEventFunc = [](CControl* control, MouseDownEvent& event) {
        const bool isDial = dynamic_cast<CKnobBase*>(control) || dynamic_cast<CSliderBase*>(control);
        return isDial && event.buttonState.isLeft() &&
               (event.clickCount == 2 || event.modifiers.is(ModifierKey::Control));
    };
}

//------------------------------------------------------------------------
// SimplePannerEditor - Destructor
//------------------------------------------------------------------------
SimplePannerEditor::~SimplePannerEditor()
{
    // Controls will be released by CFrame
}

//------------------------------------------------------------------------
// open
//------------------------------------------------------------------------
bool PLUGIN_API SimplePannerEditor::open(void* parent, const PlatformType& platformType)
{
    // Create CFrame (main window)
    CRect frameSize(0, 0, kEditorWidth, kEditorHeight);
    CFrame* newFrame = new CFrame(frameSize, this);

    if (!newFrame)
        return false;

    // Open the frame
    if (!newFrame->open(parent, platformType))
    {
        newFrame->forget();
        return false;
    }

    // Set the frame
    frame = newFrame;

    // Create the UI
    if (!createUI())
    {
        close();
        return false;
    }

    return true;
}

//------------------------------------------------------------------------
// close
//------------------------------------------------------------------------
void PLUGIN_API SimplePannerEditor::close()
{
    // 操作の途中で閉じられても、操作の終わりをホストに伝える
    while (!mGestures.empty())
        finishGesture(mGestures.size() - 1);

    // Clear control pointers (CFrame will handle deletion)
    mLeftPanSlider = nullptr;
    mRightPanSlider = nullptr;
    mLeftGainKnob = nullptr;
    mRightGainKnob = nullptr;
    mLeftDelayKnob = nullptr;
    mRightDelayKnob = nullptr;
    mMasterGainKnob = nullptr;
    mLinkToggle = nullptr;
    mLeftPanLabel = nullptr;
    mRightPanLabel = nullptr;
    mLeftGainLabel = nullptr;
    mRightGainLabel = nullptr;
    mLeftDelayLabel = nullptr;
    mRightDelayLabel = nullptr;
    mMasterGainLabel = nullptr;

    // Close and release the frame
    if (frame)
    {
        frame->close();
        frame->forget();
        frame = nullptr;
    }
}

//------------------------------------------------------------------------
// createUI
//------------------------------------------------------------------------
bool SimplePannerEditor::createUI()
{
    CFrame* frm = getFrame();
    if (!frm)
        return false;

    // Set background color - Dark gray
    frm->setBackgroundColor(CColor(60, 60, 60, 255)); // #3C3C3C

    // === Left Channel Group ===
    CRect leftGroupRect(20, 40, 300, 220);
    CViewContainer* leftGroup = new CViewContainer(leftGroupRect);
    leftGroup->setBackgroundColor(CColor(80, 80, 80, 255)); // #505050 - Medium gray
    frm->addView(leftGroup);

    // Left Channel Title
    CRect leftTitleRect(0, 5, 280, 25);
    CTextLabel* leftTitle = new CTextLabel(leftTitleRect, "LEFT CHANNEL");
    leftTitle->setFont(kNormalFontBig);
    leftTitle->setFontColor(CColor(176, 176, 176, 255)); // #B0B0B0 - Light gray
    leftTitle->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    leftTitle->setFrameColor(CColor(0, 0, 0, 0)); // No frame
    leftTitle->setStyle(CTextLabel::kNoDrawStyle);
    leftTitle->setTextTruncateMode(CTextLabel::kTruncateNone);
    leftTitle->sizeToFit();
    leftTitle->setHoriAlign(CHoriTxtAlign::kCenterText);
    leftGroup->addView(leftTitle);

    // Left Pan Label
    CRect leftPanLabelRect(40, 40, 240, 55);
    mLeftPanLabel = new CTextLabel(leftPanLabelRect, "C");
    mLeftPanLabel->setFont(kNormalFont);
    mLeftPanLabel->setFontColor(CColor(255, 255, 255, 255)); // White value text
    mLeftPanLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    mLeftPanLabel->setFrameColor(CColor(0, 0, 0, 0));
    mLeftPanLabel->setStyle(CTextLabel::kNoDrawStyle);
    mLeftPanLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    leftGroup->addView(mLeftPanLabel);

    // Left Pan "L" label
    CRect leftPanLLabelRect(25, 58, 35, 73);
    CTextLabel* leftPanLLabel = new CTextLabel(leftPanLLabelRect, "L");
    leftPanLLabel->setFont(kNormalFontSmall);
    leftPanLLabel->setFontColor(CColor(176, 176, 176, 255)); // #B0B0B0 - Light gray
    leftPanLLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    leftPanLLabel->setFrameColor(CColor(0, 0, 0, 0));
    leftPanLLabel->setStyle(CTextLabel::kNoDrawStyle);
    leftPanLLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    leftGroup->addView(leftPanLLabel);

    // Left Pan Slider
    CRect leftPanSliderRect(40, 60, 240, 75);
    mLeftPanSlider = new WheelSlider(leftPanSliderRect, this, kParamLeftPan, 40, 240, nullptr, nullptr);
    mLeftPanSlider->setMin(0.0f);
    mLeftPanSlider->setMax(1.0f);
    mLeftPanSlider->setDefaultValue(0.0f); // Full Left = -100
    mLeftPanSlider->setDrawStyle(CSlider::kDrawFrame | CSlider::kDrawBack | CSlider::kDrawValue); // Enable color drawing
    mLeftPanSlider->setBackColor(CColor(30, 30, 30, 255)); // Track: Very dark (much darker than bg 80,80,80)
    mLeftPanSlider->setFrameColor(CColor(20, 20, 20, 255)); // Border: Almost black
    mLeftPanSlider->setValueColor(CColor(255, 255, 255, 255)); // Handle: White (maximum contrast)
    mLeftPanSlider->setFrameWidth(1.0); // Frame width
    leftGroup->addView(mLeftPanSlider);

    // Left Pan "R" label
    CRect leftPanRLabelRect(245, 58, 255, 73);
    CTextLabel* leftPanRLabel = new CTextLabel(leftPanRLabelRect, "R");
    leftPanRLabel->setFont(kNormalFontSmall);
    leftPanRLabel->setFontColor(CColor(176, 176, 176, 255)); // #B0B0B0 - Light gray
    leftPanRLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    leftPanRLabel->setFrameColor(CColor(0, 0, 0, 0));
    leftPanRLabel->setStyle(CTextLabel::kNoDrawStyle);
    leftPanRLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    leftGroup->addView(leftPanRLabel);

    // Initialize Left Pan Label
    if (getController())
    {
        float panValue = getController()->getParamNormalized(kParamLeftPan);
        mLeftPanSlider->setValue(panValue);
        mLeftPanLabel->setText(formatPanValue(panValue).c_str());
    }

    // Left Gain Label
    CRect leftGainLabelRect(110, 85, 170, 100);
    mLeftGainLabel = new CTextLabel(leftGainLabelRect, "0.0 dB");
    mLeftGainLabel->setFont(kNormalFont);
    mLeftGainLabel->setFontColor(CColor(255, 255, 255, 255)); // White value text
    mLeftGainLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    mLeftGainLabel->setFrameColor(CColor(0, 0, 0, 0));
    mLeftGainLabel->setStyle(CTextLabel::kNoDrawStyle);
    mLeftGainLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    leftGroup->addView(mLeftGainLabel);

    // Left Gain Knob (60x60px)
    CRect leftGainKnobRect(110, 105, 170, 165);
    mLeftGainKnob = new FineKnob(leftGainKnobRect, this, kParamLeftGain, nullptr, nullptr);
    mLeftGainKnob->setMin(0.0f);
    mLeftGainKnob->setMax(1.0f);
    mLeftGainKnob->setDefaultValue(dbToNormalized(0.0f)); // 0dB default
    mLeftGainKnob->setZoomFactor(10.0f); // Shift+drag for fine adjustment
    mLeftGainKnob->setColorHandle(CColor(220, 220, 220, 255)); // Very light gray handle (higher visibility)
    mLeftGainKnob->setCoronaColor(CColor(160, 160, 160, 255)); // Light gray corona (brighter)
    mLeftGainKnob->setDrawStyle(CKnob::kHandleCircleDrawing | CKnob::kCoronaDrawing);
    leftGroup->addView(mLeftGainKnob);

    // Initialize Left Gain Label
    if (getController())
    {
        float gainValue = getController()->getParamNormalized(kParamLeftGain);
        mLeftGainKnob->setValue(gainValue);
        mLeftGainLabel->setText(formatGainValue(gainValue).c_str());
    }

    // Left Delay Label
    CRect leftDelayLabelRect(195, 85, 255, 100);
    mLeftDelayLabel = new CTextLabel(leftDelayLabelRect, "0.0 ms");
    mLeftDelayLabel->setFont(kNormalFont);
    mLeftDelayLabel->setFontColor(CColor(255, 255, 255, 255)); // White value text
    mLeftDelayLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    mLeftDelayLabel->setFrameColor(CColor(0, 0, 0, 0));
    mLeftDelayLabel->setStyle(CTextLabel::kNoDrawStyle);
    mLeftDelayLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    leftGroup->addView(mLeftDelayLabel);

    // Left Delay Knob (60x60px)
    CRect leftDelayKnobRect(195, 105, 255, 165);
    mLeftDelayKnob = new FineKnob(leftDelayKnobRect, this, kParamLeftDelay, nullptr, nullptr);
    mLeftDelayKnob->setMin(0.0f);
    mLeftDelayKnob->setMax(1.0f);
    mLeftDelayKnob->setDefaultValue(0.0f); // 0ms default (no delay)
    mLeftDelayKnob->setZoomFactor(10.0f); // Shift+drag for fine adjustment
    mLeftDelayKnob->setColorHandle(CColor(220, 220, 220, 255)); // Very light gray handle (higher visibility)
    mLeftDelayKnob->setCoronaColor(CColor(160, 160, 160, 255)); // Light gray corona (brighter)
    mLeftDelayKnob->setDrawStyle(CKnob::kHandleCircleDrawing | CKnob::kCoronaDrawing);
    leftGroup->addView(mLeftDelayKnob);

    // Initialize Left Delay Label
    if (getController())
    {
        float delayValue = getController()->getParamNormalized(kParamLeftDelay);
        mLeftDelayKnob->setValue(delayValue);
        mLeftDelayLabel->setText(formatDelayValue(delayValue).c_str());
    }

    // === Right Channel Group ===
    CRect rightGroupRect(320, 40, 580, 220);
    CViewContainer* rightGroup = new CViewContainer(rightGroupRect);
    rightGroup->setBackgroundColor(CColor(80, 80, 80, 255)); // #505050 - Medium gray
    frm->addView(rightGroup);

    // Right Channel Title
    CRect rightTitleRect(0, 5, 260, 25);
    CTextLabel* rightTitle = new CTextLabel(rightTitleRect, "RIGHT CHANNEL");
    rightTitle->setFont(kNormalFontBig);
    rightTitle->setFontColor(CColor(176, 176, 176, 255)); // #B0B0B0 - Light gray
    rightTitle->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    rightTitle->setFrameColor(CColor(0, 0, 0, 0)); // No frame
    rightTitle->setStyle(CTextLabel::kNoDrawStyle);
    rightTitle->setTextTruncateMode(CTextLabel::kTruncateNone);
    rightTitle->sizeToFit();
    rightTitle->setHoriAlign(CHoriTxtAlign::kCenterText);
    rightGroup->addView(rightTitle);

    // Right Pan Label
    CRect rightPanLabelRect(30, 40, 230, 55);
    mRightPanLabel = new CTextLabel(rightPanLabelRect, "C");
    mRightPanLabel->setFont(kNormalFont);
    mRightPanLabel->setFontColor(CColor(255, 255, 255, 255)); // White value text
    mRightPanLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    mRightPanLabel->setFrameColor(CColor(0, 0, 0, 0));
    mRightPanLabel->setStyle(CTextLabel::kNoDrawStyle);
    mRightPanLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    rightGroup->addView(mRightPanLabel);

    // Right Pan "L" label
    CRect rightPanLLabelRect(15, 58, 25, 73);
    CTextLabel* rightPanLLabel = new CTextLabel(rightPanLLabelRect, "L");
    rightPanLLabel->setFont(kNormalFontSmall);
    rightPanLLabel->setFontColor(CColor(176, 176, 176, 255)); // #B0B0B0 - Light gray
    rightPanLLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    rightPanLLabel->setFrameColor(CColor(0, 0, 0, 0));
    rightPanLLabel->setStyle(CTextLabel::kNoDrawStyle);
    rightPanLLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    rightGroup->addView(rightPanLLabel);

    // Right Pan Slider
    CRect rightPanSliderRect(30, 60, 230, 75);
    mRightPanSlider = new WheelSlider(rightPanSliderRect, this, kParamRightPan, 30, 230, nullptr, nullptr);
    mRightPanSlider->setMin(0.0f);
    mRightPanSlider->setMax(1.0f);
    mRightPanSlider->setDefaultValue(1.0f); // Full Right = +100
    mRightPanSlider->setDrawStyle(CSlider::kDrawFrame | CSlider::kDrawBack | CSlider::kDrawValue); // Enable color drawing
    mRightPanSlider->setBackColor(CColor(30, 30, 30, 255)); // Track: Very dark (much darker than bg 80,80,80)
    mRightPanSlider->setFrameColor(CColor(20, 20, 20, 255)); // Border: Almost black
    mRightPanSlider->setValueColor(CColor(255, 255, 255, 255)); // Handle: White (maximum contrast)
    mRightPanSlider->setFrameWidth(1.0); // Frame width
    rightGroup->addView(mRightPanSlider);

    // Right Pan "R" label
    CRect rightPanRLabelRect(235, 58, 245, 73);
    CTextLabel* rightPanRLabel = new CTextLabel(rightPanRLabelRect, "R");
    rightPanRLabel->setFont(kNormalFontSmall);
    rightPanRLabel->setFontColor(CColor(176, 176, 176, 255)); // #B0B0B0 - Light gray
    rightPanRLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    rightPanRLabel->setFrameColor(CColor(0, 0, 0, 0));
    rightPanRLabel->setStyle(CTextLabel::kNoDrawStyle);
    rightPanRLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    rightGroup->addView(rightPanRLabel);

    // Initialize Right Pan Label
    if (getController())
    {
        float panValue = getController()->getParamNormalized(kParamRightPan);
        mRightPanSlider->setValue(panValue);
        mRightPanLabel->setText(formatPanValue(panValue).c_str());
    }

    // Right Gain Label
    CRect rightGainLabelRect(100, 85, 160, 100);
    mRightGainLabel = new CTextLabel(rightGainLabelRect, "0.0 dB");
    mRightGainLabel->setFont(kNormalFont);
    mRightGainLabel->setFontColor(CColor(255, 255, 255, 255)); // White value text
    mRightGainLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    mRightGainLabel->setFrameColor(CColor(0, 0, 0, 0));
    mRightGainLabel->setStyle(CTextLabel::kNoDrawStyle);
    mRightGainLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    rightGroup->addView(mRightGainLabel);

    // Right Gain Knob (60x60px)
    CRect rightGainKnobRect(100, 105, 160, 165);
    mRightGainKnob = new FineKnob(rightGainKnobRect, this, kParamRightGain, nullptr, nullptr);
    mRightGainKnob->setMin(0.0f);
    mRightGainKnob->setMax(1.0f);
    mRightGainKnob->setDefaultValue(dbToNormalized(0.0f)); // 0dB default
    mRightGainKnob->setZoomFactor(10.0f); // Shift+drag for fine adjustment
    mRightGainKnob->setColorHandle(CColor(220, 220, 220, 255)); // Very light gray handle (higher visibility)
    mRightGainKnob->setCoronaColor(CColor(160, 160, 160, 255)); // Light gray corona (brighter)
    mRightGainKnob->setDrawStyle(CKnob::kHandleCircleDrawing | CKnob::kCoronaDrawing);
    rightGroup->addView(mRightGainKnob);

    // Initialize Right Gain Label
    if (getController())
    {
        float gainValue = getController()->getParamNormalized(kParamRightGain);
        mRightGainKnob->setValue(gainValue);
        mRightGainLabel->setText(formatGainValue(gainValue).c_str());
    }

    // Right Delay Label
    CRect rightDelayLabelRect(185, 85, 245, 100);
    mRightDelayLabel = new CTextLabel(rightDelayLabelRect, "0.0 ms");
    mRightDelayLabel->setFont(kNormalFont);
    mRightDelayLabel->setFontColor(CColor(255, 255, 255, 255)); // White value text
    mRightDelayLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    mRightDelayLabel->setFrameColor(CColor(0, 0, 0, 0));
    mRightDelayLabel->setStyle(CTextLabel::kNoDrawStyle);
    mRightDelayLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    rightGroup->addView(mRightDelayLabel);

    // Right Delay Knob (60x60px)
    CRect rightDelayKnobRect(185, 105, 245, 165);
    mRightDelayKnob = new FineKnob(rightDelayKnobRect, this, kParamRightDelay, nullptr, nullptr);
    mRightDelayKnob->setMin(0.0f);
    mRightDelayKnob->setMax(1.0f);
    mRightDelayKnob->setDefaultValue(0.0f); // 0ms default (no delay)
    mRightDelayKnob->setZoomFactor(10.0f); // Shift+drag for fine adjustment
    mRightDelayKnob->setColorHandle(CColor(220, 220, 220, 255)); // Very light gray handle (higher visibility)
    mRightDelayKnob->setCoronaColor(CColor(160, 160, 160, 255)); // Light gray corona (brighter)
    mRightDelayKnob->setDrawStyle(CKnob::kHandleCircleDrawing | CKnob::kCoronaDrawing);
    rightGroup->addView(mRightDelayKnob);

    // Initialize Right Delay Label
    if (getController())
    {
        float delayValue = getController()->getParamNormalized(kParamRightDelay);
        mRightDelayKnob->setValue(delayValue);
        mRightDelayLabel->setText(formatDelayValue(delayValue).c_str());
    }

    // === Master Section ===
    CRect masterRect(20, 240, 580, 360);
    CViewContainer* masterGroup = new CViewContainer(masterRect);
    masterGroup->setBackgroundColor(CColor(80, 80, 80, 255)); // #505050 - Medium gray
    frm->addView(masterGroup);

    // Master Title
    CRect masterTitleRect(0, 5, 560, 25);
    CTextLabel* masterTitle = new CTextLabel(masterTitleRect, "MASTER");
    masterTitle->setFont(kNormalFontBig);
    masterTitle->setFontColor(CColor(176, 176, 176, 255)); // #B0B0B0 - Light gray
    masterTitle->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    masterTitle->setFrameColor(CColor(0, 0, 0, 0)); // No frame
    masterTitle->setStyle(CTextLabel::kNoDrawStyle);
    masterTitle->setTextTruncateMode(CTextLabel::kTruncateNone);
    masterTitle->sizeToFit();
    masterTitle->setHoriAlign(CHoriTxtAlign::kCenterText);
    masterGroup->addView(masterTitle);

    // Master Gain Label
    CRect masterGainLabelRect(250, 35, 310, 50);
    mMasterGainLabel = new CTextLabel(masterGainLabelRect, "0.0 dB");
    mMasterGainLabel->setFont(kNormalFont);
    mMasterGainLabel->setFontColor(CColor(255, 255, 255, 255)); // White value text
    mMasterGainLabel->setBackColor(CColor(80, 80, 80, 0)); // Transparent
    mMasterGainLabel->setFrameColor(CColor(0, 0, 0, 0));
    mMasterGainLabel->setStyle(CTextLabel::kNoDrawStyle);
    mMasterGainLabel->setHoriAlign(CHoriTxtAlign::kCenterText);
    masterGroup->addView(mMasterGainLabel);

    // Master Gain Knob (60x60px)
    CRect masterGainKnobRect(250, 55, 310, 115);
    mMasterGainKnob = new FineKnob(masterGainKnobRect, this, kParamMasterGain, nullptr, nullptr);
    mMasterGainKnob->setMin(0.0f);
    mMasterGainKnob->setMax(1.0f);
    mMasterGainKnob->setDefaultValue(dbToNormalized(0.0f)); // 0dB default
    mMasterGainKnob->setZoomFactor(10.0f); // Shift+drag for fine adjustment
    mMasterGainKnob->setColorHandle(CColor(220, 220, 220, 255)); // Very light gray handle (higher visibility)
    mMasterGainKnob->setCoronaColor(CColor(160, 160, 160, 255)); // Light gray corona (brighter)
    mMasterGainKnob->setDrawStyle(CKnob::kHandleCircleDrawing | CKnob::kCoronaDrawing);
    masterGroup->addView(mMasterGainKnob);

    // Initialize Master Gain Label
    if (getController())
    {
        float gainValue = getController()->getParamNormalized(kParamMasterGain);
        mMasterGainKnob->setValue(gainValue);
        mMasterGainLabel->setText(formatGainValue(gainValue).c_str());
    }

    // Link L/R Gain Toggle Button (80x25px)
    CRect linkToggleRect(350, 60, 430, 85);
    mLinkToggle = new CTextButton(linkToggleRect, this, kParamLinkGain, "", CTextButton::kOnOffStyle);

    // OFF state styling (UNLINKED)
    mLinkToggle->setTextColor(CColor(200, 200, 200, 255)); // Light gray text when OFF
    auto gradientOff = VSTGUI::owned(CGradient::create(0.0, 1.0, CColor(96, 96, 96, 255), CColor(96, 96, 96, 255))); // #606060
    mLinkToggle->setGradient(gradientOff);

    // ON state styling (LINKED)
    mLinkToggle->setTextColorHighlighted(CColor(255, 255, 255, 255)); // White text when ON
    auto gradientOn = VSTGUI::owned(CGradient::create(0.0, 1.0, CColor(76, 175, 80, 255), CColor(76, 175, 80, 255))); // #4CAF50 Green
    mLinkToggle->setGradientHighlighted(gradientOn);

    mLinkToggle->setFrameWidth(1.0);
    mLinkToggle->setFrameColor(CColor(80, 80, 80, 255));
    mLinkToggle->setFrameColorHighlighted(CColor(100, 200, 100, 255));
    mLinkToggle->setRoundRadius(3.0);

    masterGroup->addView(mLinkToggle);

    // Initialize Link Toggle state and title
    updateParameter(kParamLinkGain);

    for (Vst::ParamID id = 0; id < kParamCount; ++id)
    {
        controlFor(id)->setWantsFocus(false); // DAW に向けたキーで値を変えない
        controlFor(id)->setWheelInc(wheelStep(id));
    }

    return true;
}

//------------------------------------------------------------------------
// Link が ON なら、片方のゲインの操作で両方を動かす
//------------------------------------------------------------------------
std::vector<Vst::ParamID> SimplePannerEditor::targetsOf(Vst::ParamID tag)
{
    const bool isLinked =
        getController() && isLinkOn(static_cast<float>(getController()->getParamNormalized(kParamLinkGain)));
    if (isLinked && tag == kParamLeftGain)
        return {kParamLeftGain, kParamRightGain};
    if (isLinked && tag == kParamRightGain)
        return {kParamRightGain, kParamLeftGain};
    return {tag};
}

//------------------------------------------------------------------------
// valueChanged - from IControlListener
//------------------------------------------------------------------------
void SimplePannerEditor::valueChanged(CControl* control)
{
    if (!control || !getController())
        return;

    const auto tag = static_cast<Vst::ParamID>(control->getTag());
    const float value = control->getValueNormalized();

    // 操作の途中で Link が切り替わっても、つかんだ時の組のまま動かす
    std::vector<Vst::ParamID> targets;
    for (const Gesture& gesture : mGestures)
        if (gesture.tag == tag)
            targets = gesture.targets;
    if (targets.empty())
        targets = targetsOf(tag);

    // setParamNormalized が画面に、performEdit がホストと音に伝える
    for (Vst::ParamID id : targets)
    {
        getController()->setParamNormalized(id, value);
        getController()->performEdit(id, value);
    }
}

//------------------------------------------------------------------------
// controlBeginEdit - from IControlListener
//------------------------------------------------------------------------
void SimplePannerEditor::controlBeginEdit(CControl* control)
{
    if (!control || !getController())
        return;

    // Notify controller that parameter editing has begun
    // This is important for DAW automation recording
    const auto tag = static_cast<Vst::ParamID>(control->getTag());
    const Gesture gesture{tag, targetsOf(tag)};
    for (Vst::ParamID id : gesture.targets)
        if (!isInGesture(id)) // 重なった操作は、ホストにはまとめて 1 回と伝える
            getController()->beginEdit(id);
    mGestures.push_back(gesture);
}

//------------------------------------------------------------------------
// controlEndEdit - from IControlListener
//------------------------------------------------------------------------
void SimplePannerEditor::controlEndEdit(CControl* control)
{
    if (!control)
        return;

    for (size_t i = 0; i < mGestures.size(); ++i)
    {
        if (mGestures[i].tag == static_cast<Vst::ParamID>(control->getTag()))
        {
            finishGesture(i);
            return;
        }
    }
}

//------------------------------------------------------------------------
void SimplePannerEditor::finishGesture(size_t index)
{
    const Gesture gesture = mGestures[index];
    mGestures.erase(mGestures.begin() + static_cast<std::ptrdiff_t>(index));
    for (Vst::ParamID id : gesture.targets)
    {
        if (getController() && !isInGesture(id))
            getController()->endEdit(id);
        updateParameter(id); // 操作中に見送ったホストからの変更を反映する
    }
}

//------------------------------------------------------------------------
bool SimplePannerEditor::isInGesture(Vst::ParamID id) const
{
    for (const Gesture& gesture : mGestures)
        for (Vst::ParamID target : gesture.targets)
            if (target == id)
                return true;
    return false;
}

//------------------------------------------------------------------------
CControl* SimplePannerEditor::controlFor(Vst::ParamID tag) const
{
    switch (tag)
    {
        case kParamLeftPan: return mLeftPanSlider;
        case kParamLeftGain: return mLeftGainKnob;
        case kParamLeftDelay: return mLeftDelayKnob;
        case kParamRightPan: return mRightPanSlider;
        case kParamRightGain: return mRightGainKnob;
        case kParamRightDelay: return mRightDelayKnob;
        case kParamMasterGain: return mMasterGainKnob;
        case kParamLinkGain: return mLinkToggle;
        default: return nullptr;
    }
}

//------------------------------------------------------------------------
void SimplePannerEditor::updateParameter(Vst::ParamID tag)
{
    CControl* control = controlFor(tag);
    if (!control || !getController())
        return;

    // 利用者がつかんでいる部品は動かさない
    if (!control->isEditing())
    {
        auto value = static_cast<float>(getController()->getParamNormalized(tag));
        if (tag == kParamLinkGain) // ボタンは途中の値を OFF の色で描くので、0 か 1 にして渡す
            value = isLinkOn(value) ? 1.0f : 0.0f;
        if (control->getValueNormalized() != value)
        {
            control->setValueNormalized(value);
            control->invalid();
        }
    }
    updateValueDisplay(tag);
}

//------------------------------------------------------------------------
// updateValueDisplay
//------------------------------------------------------------------------
void SimplePannerEditor::updateValueDisplay(Vst::ParamID tag)
{
    if (!getController())
        return;

    const auto normalized = static_cast<float>(getController()->getParamNormalized(tag));
    std::string text;

    switch (tag)
    {
        case kParamLeftPan:
            text = formatPanValue(normalized);
            if (mLeftPanLabel)
                mLeftPanLabel->setText(text.c_str());
            break;

        case kParamRightPan:
            text = formatPanValue(normalized);
            if (mRightPanLabel)
                mRightPanLabel->setText(text.c_str());
            break;

        case kParamLeftGain:
            text = formatGainValue(normalized);
            if (mLeftGainLabel)
                mLeftGainLabel->setText(text.c_str());
            break;

        case kParamRightGain:
            text = formatGainValue(normalized);
            if (mRightGainLabel)
                mRightGainLabel->setText(text.c_str());
            break;

        case kParamLeftDelay:
            text = formatDelayValue(normalized);
            if (mLeftDelayLabel)
                mLeftDelayLabel->setText(text.c_str());
            break;

        case kParamRightDelay:
            text = formatDelayValue(normalized);
            if (mRightDelayLabel)
                mRightDelayLabel->setText(text.c_str());
            break;

        case kParamMasterGain:
            text = formatGainValue(normalized);
            if (mMasterGainLabel)
                mMasterGainLabel->setText(text.c_str());
            break;

        case kParamLinkGain:
            if (mLinkToggle)
                mLinkToggle->setTitle(isLinkOn(normalized) ? "LINKED" : "UNLINKED");
            break;

        default:
            break;
    }
}

} // namespace SimplePanner
} // namespace Steinberg
