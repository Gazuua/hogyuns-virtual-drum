#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <memory>
#include <span>

#include "Format.h"
#include "Icons.h"
#include "LookAndFeel.h"
#include "Text.h"
#include "Theme.h"
#include "Toast.h"
#include "Widgets.h"

namespace statusjobs { enum class Job; }    // StatusJobs.h

/** 화면 여러 곳에서 함께 쓰는 작은 도우미들. 색과 크기는 Theme.h의 토큰을 쓴다. */
namespace ui
{

/** 화면 한 장. 탭으로 바꿔 가며 보여 준다. */
class Page : public juce::Component
{
public:
    /** 글자나 빈 곳을 눌러도 포커스가 화면 안의 글자 입력 칸으로 넘어가지 않게, 클릭이 여기서 멈춘다.
        그러지 않으면 JUCE가 화면 안에서 포커스를 받을 첫 부품을 찾아 넘기고, 드럼 키가 그 칸에 글자로 들어간다. */
    Page()    { setMouseClickGrabsKeyboardFocus (false); }

    /** 보이는 동안 1초에 60번쯤 불린다. */
    virtual void tick() {}

    /** 탭을 눌러 이 화면이 보이게 됐을 때 불린다. */
    virtual void pageShown() {}

    /** 다른 화면으로 넘어가 이 화면이 가려질 때 불린다. */
    virtual void pageHidden() {}

    /** Esc를 눌렀을 때 불린다. 이 화면이 처리했으면 true를 돌려준다. */
    virtual bool escapePressed() { return false; }

    /** 그 밖의 키를 눌렀을 때 불린다 (Ctrl+Z 같은 단축키). 연주 키는 입력 스레드가 따로 받는다. */
    virtual void shortcutPressed (const juce::KeyPress&) {}

    /** 이 화면이 보이는 동안 아래 상태 줄 가운데에 놓을 도구 (예: 연주 화면의 '보기' 묶음과 오른쪽 끝 [소리 끄기]).
        화면이 만들어 갖고 있고, MainComponent가 그 화면이 보일 때 상태 줄에 붙였다가 떠날 때 뗀다.
        MainComponent는 왼쪽 글(킷 · 키 배열)과 오른쪽 글(솔로/뮤트 · 지연 · CPU) 사이의 자리 전부를 준다 (높이 size::compact 26).
        도구는 자기 resized()에서 그 안에 왼쪽 묶음과 오른쪽 끝 버튼을 스스로 놓는다. 양옆 글이 바뀌면 폭도 바뀐다. 없으면 nullptr. */
    virtual juce::Component* getStatusTools() { return nullptr; }

    /** 돌아가는 일(받아 적기, 녹음, 영상 만들기 ...)을 이 화면에 지금 보이는 버튼으로 멈출 수 있는지.
        아니면 윗줄 상태 등 끝에 [■]가 붙는다. 배치 편집 · 편집 막대처럼 그 버튼이 숨거나 꺼진 동안에는 false다. */
    virtual bool canStopJob (statusjobs::Job) const { return false; }

    /** 누른 키를 살펴보는 중이라 앱 전체의 단축키(F3, Home, Esc 등)를 쓰지 않는지 (키 배열 화면의 [누른 키 따라가기]). */
    virtual bool isWatchingKeys() const { return false; }

    /** 다른 화면으로 넘어간다 ("play", "track" 등 MainComponent의 화면 이름). MainComponent가 채운다. */
    std::function<void (const juce::String& pageName)> showPageNamed;
};

/** 연주 중에 스페이스나 엔터가 조작 부품을 건드리지 않도록 키보드 포커스를 갖지 않게 한다. */
inline void noFocus (juce::Component& component)
{
    component.setWantsKeyboardFocus (false);
    component.setMouseClickGrabsKeyboardFocus (false);
}

inline void setupButton (juce::Component& parent, juce::Button& button, const juce::String& text, std::function<void()> onClick)
{
    button.setButtonText (text);
    button.onClick = std::move (onClick);
    noFocus (button);
    parent.addAndMakeVisible (button);
}

/** 글 꼬리표의 크기, 굵기, 색을 쓰임에 맞춘다. 넘치는 글은 가로로 누르지 않고 끝을 줄인다. */
inline void setTextStyle (juce::Label& label, Text style)
{
    const auto& t = theme();
    auto colour = t.text;

    switch (style)
    {
        case Text::title:
        case Text::section:
        case Text::heading:
        case Text::body:
        case Text::detail:
        case Text::number:     break;
        case Text::caption:
        case Text::hint:
        case Text::small:      colour = t.muted;    break;
        case Text::warning:    colour = t.warning;  break;
    }

    label.setFont (fontFor (style));
    label.setColour (juce::Label::textColourId, colour);
    label.setMinimumHorizontalScale (1.0f);
}

inline void setupLabel (juce::Component& parent, juce::Label& label, const juce::String& text, Text style = Text::body)
{
    label.setText (text, juce::dontSendNotification);
    setTextStyle (label, style);
    parent.addAndMakeVisible (label);
}

/** 꼬리표의 글이 지금 글꼴로 차지하는 폭 (꼬리표의 안쪽 여백까지). 글 길이에 맞춰 자리를 줄 때 쓴다.
    넘치는 글은 줄임표가 되므로(가로로 누르지 않는다) 여백까지 넣어야 다 보인다. */
inline int textWidth (const juce::Label& label)
{
    const auto border = label.getBorderSize();
    return textWidth (label.getFont(), label.getText()) + border.getLeft() + border.getRight();
}

/** 큰 칸(패널): panel 면에 1px line 테두리를 두른 둥근 네모 (평평한 높이). */
inline void fillPanel (juce::Graphics& g, juce::Rectangle<float> area)
{
    const auto& t = theme();
    g.setColour (t.panel);
    g.fillRoundedRectangle (area, t.radius.panel);
    g.setColour (t.line);
    g.drawRoundedRectangle (area.reduced (0.5f), t.radius.panel, 1.0f);
}

inline void fillPanel (juce::Graphics& g, juce::Rectangle<int> area)    { fillPanel (g, area.toFloat()); }

/** 오목한 자리(진행 막대, 그래프, 값 타일): well 면에 1px line 테두리를 두른 둥근 네모. 패널과 면 대비가 작아 테두리로 가른다. */
inline void fillWell (juce::Graphics& g, juce::Rectangle<float> area, float radius)
{
    const auto& t = theme();
    g.setColour (t.well);
    g.fillRoundedRectangle (area, radius);
    g.setColour (t.line);
    g.drawRoundedRectangle (area.reduced (0.5f), radius, 1.0f);
}

/** 가로 슬라이더: 오른쪽에 값 상자, 더블 클릭하면 기본값으로 돌아간다. */
inline void setupSlider (juce::Component& parent, juce::Slider& slider, double minimum, double maximum, double step,
                         double defaultValue, const juce::String& suffix = {}, int decimals = 2)
{
    slider.setSliderStyle (juce::Slider::LinearHorizontal);
    slider.setTextBoxStyle (juce::Slider::TextBoxRight, false, 64, 22);
    slider.setRange (minimum, maximum, step);
    slider.setNumDecimalPlacesToDisplay (decimals);
    slider.setTextValueSuffix (suffix);
    slider.setDoubleClickReturnValue (true, defaultValue);
    slider.setValue (defaultValue, juce::dontSendNotification);
    slider.setScrollWheelEnabled (false);    // 화면을 굴리다가 값이 바뀌는 일을 막는다 (값은 바로 저장되므로)
    noFocus (slider);
    parent.addAndMakeVisible (slider);
}

/** 작은 돌림 손잡이. */
inline void setupKnob (juce::Component& parent, juce::Slider& slider, double minimum, double maximum, double step, double defaultValue)
{
    slider.setSliderStyle (juce::Slider::RotaryHorizontalVerticalDrag);
    slider.setTextBoxStyle (juce::Slider::NoTextBox, false, 0, 0);
    slider.setRange (minimum, maximum, step);
    slider.setDoubleClickReturnValue (true, defaultValue);
    slider.setValue (defaultValue, juce::dontSendNotification);
    slider.setPopupDisplayEnabled (true, true, nullptr);
    slider.setScrollWheelEnabled (false);
    noFocus (slider);
    parent.addAndMakeVisible (slider);
}

inline void setupCombo (juce::Component& parent, juce::ComboBox& combo, std::function<void()> onChange)
{
    combo.onChange = std::move (onChange);
    noFocus (combo);
    parent.addAndMakeVisible (combo);
}

/** 켜고 끄는 설정: 스위치 + 글자 (ToggleStyle::switchLeft). 칩 모양은 SwitchChip, 체크 상자는 setToggleStyle (checkbox). */
inline void setupToggle (juce::Component& parent, juce::ToggleButton& toggle, const juce::String& text,
                         std::function<void()> onClick, bool initial = false)
{
    toggle.setButtonText (text);
    toggle.setToggleState (initial, juce::dontSendNotification);
    toggle.onClick = std::move (onClick);
    noFocus (toggle);
    parent.addAndMakeVisible (toggle);
}

/** 보기 전환: 붙은 버튼 묶음. 하나를 누르면 onSelect (번호)가 불린다. 고른 칸은 setToggleState로 정한다. */
inline void setupSegmented (juce::Component& parent, std::span<juce::TextButton> buttons, const juce::StringArray& texts,
                            int radioGroup, std::function<void (int)> onSelect)
{
    const auto last = static_cast<int> (buttons.size()) - 1;

    for (int i = 0; i <= last; ++i)
    {
        auto& button = buttons[static_cast<std::size_t> (i)];
        setupButton (parent, button, texts[i], [onSelect, i] { if (onSelect) onSelect (i); });
        button.setClickingTogglesState (true);
        button.setRadioGroupId (radioGroup);
        button.setConnectedEdges ((i > 0 ? juce::Button::ConnectedOnLeft : 0) | (i < last ? juce::Button::ConnectedOnRight : 0));
        setButtonKind (button, ButtonKind::segment);
    }
}

/** 한 줄 배치: 왼쪽에 항목 이름(captionWidth), 나머지에 조절 부품. area의 위에서 height만큼 떼어 쓴다. */
inline void placeLabelled (juce::Rectangle<int>& area, juce::Label& caption, juce::Component& control,
                           int captionWidth, int height = space::control, int gapBelow = space::tight)
{
    auto row = area.removeFromTop (height);
    caption.setBounds (row.removeFromLeft (captionWidth));
    control.setBounds (row);
    area.removeFromTop (gapBelow);
}

/** 오래 걸리는 일을 하는 동안 모래시계 커서를 보인다. */
struct WaitCursor
{
    WaitCursor()     { juce::MouseCursor::showWaitCursor(); }
    ~WaitCursor()    { juce::MouseCursor::hideWaitCursor(); }

    JUCE_DECLARE_NON_COPYABLE (WaitCursor)
};

/** 파일 고르기 창을 띄운다. 고르면(취소가 아니면) onChosen이 불린다. holder는 창이 떠 있는 동안 살아 있어야 한다. */
inline void chooseFile (std::unique_ptr<juce::FileChooser>& holder, const juce::String& title, const juce::File& start,
                        const juce::String& patterns, int flags, std::function<void (const juce::File&)> onChosen)
{
    holder = std::make_unique<juce::FileChooser> (title, start, patterns);
    holder->launchAsync (flags, [onChosen = std::move (onChosen)] (const juce::FileChooser& chooser)
    {
        if (const auto file = chooser.getResult(); file != juce::File() && onChosen)
            onChosen (file);
    });
}

/** chooseFile과 같고, 고른 파일을 모두 넘긴다 (여럿 고르기, 저장 창). */
inline void chooseFiles (std::unique_ptr<juce::FileChooser>& holder, const juce::String& title, const juce::File& start,
                         const juce::String& patterns, int flags, std::function<void (const juce::Array<juce::File>&)> onChosen)
{
    holder = std::make_unique<juce::FileChooser> (title, start, patterns);
    holder->launchAsync (flags, [onChosen = std::move (onChosen)] (const juce::FileChooser& chooser)
    {
        if (const auto files = chooser.getResults(); ! files.isEmpty() && files.getFirst() != juce::File() && onChosen != nullptr)
            onChosen (files);
    });
}

/** 소리 파일로 읽을 수 있는 확장자인지. */
inline bool isAudioFile (const juce::File& file)
{
    return file.hasFileExtension ("wav;flac;mp3;ogg;aif;aiff;wma");
}

inline const char* audioFilePatterns()    { return "*.wav;*.flac;*.mp3;*.ogg;*.aif;*.aiff"; }

//==============================================================================
/** 알린다: 결과(title, 예: "악보를 만들지 못했습니다")를 창 없는 알림(ui::notify)으로 띄운다. 종류는 부르는 쪽이 정한다.
    내용(text)이 짧은 한 줄이면 "결과 · 내용"으로 함께 보이고, 길면 [자세히]로 창에 연다.
    title은 일이 어떻게 됐는지를 적는다 ("MIDI 내보내기" 같은 일 이름만 적지 않는다). */
inline void showMessage (const juce::String& title, const juce::String& text, NoticeKind kind)
{
    JUCE_ASSERT_MESSAGE_THREAD

    // 알림을 받을 곳이 없으면(창이 뜨기 전) 전처럼 창에 제목과 내용을 함께 띄운다.
    if (! canNotify())
    {
        juce::AlertWindow::showMessageBoxAsync (kind == NoticeKind::warning ? juce::MessageBoxIconType::WarningIcon : juce::MessageBoxIconType::InfoIcon,
                                                title, text, ko ("확인"));
        return;
    }

    if (text.isEmpty())
    {
        notify (title, kind);
        return;
    }

    if (constexpr auto shortLength = 48; ! text.containsAnyOf ("\r\n") && text.length() <= shortLength)
    {
        notify (title + ko (" · ") + text.trimEnd().trimCharactersAtEnd ("."), kind);
        return;
    }

    notify (title, kind, ko ("자세히"), [title, text, kind]
    {
        juce::AlertWindow::showMessageBoxAsync (kind == NoticeKind::warning ? juce::MessageBoxIconType::WarningIcon : juce::MessageBoxIconType::InfoIcon,
                                                title, text, ko ("확인"));
    });
}

/** 물어보는 창의 버튼이 키보드 포커스를 갖지 않게 한다. 포커스를 가진 버튼은 엔터로 눌려(Button::keyPressed),
    엔터를 뺀 위험한 동작도 실행되고 글 입력 칸에는 바로 적히지 않는다. 키는 창이 받아 버튼의 단축키로만 누른다. */
inline void noFocusOnButtons (juce::AlertWindow& window)
{
    for (int i = 0; i < window.getNumButtons(); ++i)
        if (auto* button = window.getButton (i))
            noFocus (*button);
}

/** promptForText가 띄우는 창. 만들기만 한다 (자체 검사가 키와 포커스를 본다). okText가 비면 "확인". */
inline std::unique_ptr<juce::AlertWindow> makeTextPrompt (juce::Component* parent, const juce::String& title,
                                                          const juce::String& message, const juce::String& initial,
                                                          const juce::String& okText = {})
{
    auto window = std::make_unique<juce::AlertWindow> (title, message, juce::MessageBoxIconType::NoIcon, parent);
    window->addTextEditor ("text", initial);
    window->addButton (okText.isNotEmpty() ? okText : ko ("확인"), 1, juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton (ko ("취소"), 0, juce::KeyPress (juce::KeyPress::escapeKey));
    noFocusOnButtons (*window);
    return window;
}

/** 글 한 줄을 물어본다. 버튼은 동작 이름(okText, 예: "복제")과 "취소"다. 동작 버튼을 누르면 onOk가 불린다. */
inline void promptForText (juce::Component* parent, const juce::String& title, const juce::String& message,
                           const juce::String& initial, std::function<void (juce::String)> onOk, const juce::String& okText = {})
{
    auto* window = makeTextPrompt (parent, title, message, initial, okText).release();

    window->enterModalState (true,
                             juce::ModalCallbackFunction::create ([window, onOk = std::move (onOk)] (int result)
                             {
                                 if (result == 1)
                                     onOk (window->getTextEditorContents ("text"));
                             }),
                             true);

    // 창이 뜨자마자 친 글자가 입력 칸에 들어가게 한다 (처음 글은 모두 골라져 있어 바로 덮어 적힌다).
    if (auto* editor = window->getTextEditor ("text"))
        editor->grabKeyboardFocus();
}

/** confirm이 띄우는 창. 만들기만 한다 (자체 검사가 키와 포커스를 본다). */
inline std::unique_ptr<juce::AlertWindow> makeConfirmWindow (juce::Component* parent, const juce::String& title, const juce::String& message,
                                                             const juce::String& confirmText, bool dangerous)
{
    auto window = std::make_unique<juce::AlertWindow> (title, message, dangerous ? juce::MessageBoxIconType::WarningIcon
                                                                                 : juce::MessageBoxIconType::QuestionIcon, parent);
    window->addButton (confirmText, 1, dangerous ? juce::KeyPress() : juce::KeyPress (juce::KeyPress::returnKey));
    window->addButton (ko ("취소"), 0, juce::KeyPress (juce::KeyPress::escapeKey));

    if (dangerous)
        if (auto* button = window->getButton (0))
            setButtonKind (*button, ButtonKind::destroy);

    noFocusOnButtons (*window);
    return window;
}

/** 할 일을 물어본다. 버튼은 동작 이름(confirmText, 예: "삭제")과 "취소"다. 동작 버튼을 누르면 onConfirm이 불린다.
    dangerous이면(되돌리기 어려운 일) 경고 그림을 붙이고, 동작 버튼을 위험 모양(emberFill 채움)으로 그리고, 엔터로는 실행하지 않는다.
    모달 창은 되돌릴 수 없는 일을 묻는 확인에만 쓴다. 알리기만 하면 되는 것은 ui::notify (Toast.h). */
inline void confirm (juce::Component* parent, const juce::String& title, const juce::String& message,
                     const juce::String& confirmText, std::function<void()> onConfirm, bool dangerous = false)
{
    auto* window = makeConfirmWindow (parent, title, message, confirmText, dangerous).release();

    window->enterModalState (true,
                             juce::ModalCallbackFunction::create ([onConfirm = std::move (onConfirm)] (int result)
                             {
                                 if (result == 1)
                                     onConfirm();
                             }),
                             true);
}

} // namespace ui
