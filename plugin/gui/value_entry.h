#pragma once

#define NOMINMAX
#include <windows.h>

#include "public.sdk/source/vst/vsteditcontroller.h"
#include "spn/params.h"
#include "vstgui/lib/controls/ctextedit.h"
#include "vstgui/lib/controls/icontrollistener.h"
#include "vstgui/lib/controls/itexteditlistener.h"

namespace spn::gui {

// VSTGUI の入力欄に、キーの扱い 2 点と、変換中の文字の確定を足したもの(DESIGN §5.5)。
class EntryEdit final : public VSTGUI::CTextEdit {
public:
    explicit EntryEdit(VSTGUI::IControlListener* listener);
    void onKeyboardEvent(VSTGUI::KeyboardEvent& event) override;
    void looseFocus() override;
    // Enter か Esc で閉じるところか。
    bool isClosingByKey() const { return isClosingByKey_; }

private:
    bool isClosingByKey_ = false;
};

// 数値の入力欄。1 つを 6 つの部品で使い回す。開く、確定、閉じた後の始末を受け持つ(DESIGN §5.5)。
// 取り消しは Esc だけで、VSTGUI の標準の動きに任せる。
class ValueEntry final : private VSTGUI::IControlListener, private VSTGUI::ITextEditListener {
public:
    // root に入力欄を足す。parent はホストの窓で、閉じた後のキーの行き先。
    ValueEntry(Steinberg::Vst::EditController& controller, VSTGUI::CViewContainer& root, HWND parent);
    ~ValueEntry();  // 開いていれば確定する
    ValueEntry(const ValueEntry&) = delete;
    ValueEntry& operator=(const ValueEntry&) = delete;

    bool isOpen() const { return edit_->isVisible(); }
    void open(ParamId id);
    // 開いていれば、確定して閉じる。
    void commit();
    // commit に加えて、キーの行き先を親の窓へ戻す。マウスやキーのイベントの外で使う。
    void commitAndReturnFocus();
    // マウスを押したことで欄が閉じていたら、そのイベントの後にキーの行き先を親の窓へ戻す。
    void returnFocusAfterPress();

private:
    void valueChanged(VSTGUI::CControl*) override;
    void onTextEditPlatformControlTookFocus(VSTGUI::CTextEdit*) override {}
    void onTextEditPlatformControlLostFocus(VSTGUI::CTextEdit*) override;
    void returnFocusAfterEvent();

    Steinberg::Vst::EditController& controller_;
    VSTGUI::CViewContainer& root_;
    const HWND parent_;
    EntryEdit* edit_;  // root_ が持つ
    ParamId id_{};
    bool isClosedByPress_ = false;
};

}  // namespace spn::gui
