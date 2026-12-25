#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <optional>

#include "Icons.h"
#include "LookAndFeel.h"
#include "Theme.h"

/** 무대 2의 공용 부품. 모두 키보드 포커스를 갖지 않는다 (연주 키가 부품으로 가지 않게).
    색과 크기는 Theme.h의 토큰, 모양은 LookAndFeel이 그린다. */
namespace ui
{

//==============================================================================
/** 켜고 끄기: 글자 + 26x14 스위치를 테두리 칩에 담는다. 켜지면 밝은 홈 · 흰 글자 · 밝은 테두리, 꺼지면 빈 칩 · 회색 글자.
    꼬리(메트로놈의 박 점 등)를 오른쪽에 그릴 수 있다: setTailWidth로 자리를 잡고 paintTail에서 그린다.
    누르면 켜짐이 바뀌고 onClick이 불린다 (juce::ToggleButton). */
class SwitchChip : public juce::ToggleButton
{
public:
    explicit SwitchChip (const juce::String& text = {});

    /** 꼬리 자리의 폭 (0이면 없음). */
    void setTailWidth (int width);
    int getTailWidth() const noexcept    { return tailWidth; }

    /** 꼬리를 그린다. 영역은 글자 오른쪽, 칩 안쪽 여백 앞이다. 다시 그리려면 repaint(). */
    std::function<void (juce::Graphics&, juce::Rectangle<int>)> paintTail;

    /** 글자, 스위치, 꼬리, 여백을 다 넣은 폭. */
    int getIdealWidth() const;

    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    int tailWidth = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SwitchChip)
};

//==============================================================================
/** 아이콘만 있는 버튼. 무엇인지는 툴팁으로 알린다 (툴팁은 꼭 준다. 단축키가 있으면 함께 적는다).
    종류는 기본이 조용한 버튼이다 (재생 · 처음으로 · 설정 · ⋯ · ‹ ›). */
class IconButton : public juce::TextButton
{
public:
    using Icon = ui::Icon;    // 옛 이름 (IconButton::Icon::refresh)

    IconButton (Icon icon, const juce::String& tooltip, ButtonKind kind = ButtonKind::quiet);

    void setIcon (Icon icon);

private:
    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (IconButton)
};

//==============================================================================
/** 나뉜 버튼: 왼쪽 본 버튼(동작)과 오른쪽 ▾ 칸(그 동작의 설정 메뉴), 사이에 나눔선.
    예: [▶ 자동연주 | 악기 전부 ▾], [● 받아 적기 | ▾], [영상 만들기 | 가로 ▾].
    본 버튼의 글자 · 아이콘 · 종류는 setText · setIcon · setKind로, ▾ 칸의 글은 setMenuText (앞말, 값)로 정한다. */
class SplitButton : public juce::Component
{
public:
    SplitButton();

    void setText (const juce::String& text);
    void setIcon (std::optional<Icon> icon);
    void setKind (ButtonKind kind);

    /** ▾ 칸의 글: 앞말(옅게, 예: "악기")과 값(예: "전부"). 둘 다 비면 ▾만 보인다. */
    void setMenuText (const juce::String& prefix, const juce::String& value);
    juce::String getMenuValue() const    { return menuPart.value; }    // ▾ 칸의 값 (자체 검사)

    /** 본 버튼을 눌렀을 때. */
    std::function<void()> onClick;

    /** ▾ 칸을 눌렀을 때. 메뉴는 getMenuTarget()에 맞춰 띄운다:
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (split.getMenuTarget())). */
    std::function<void()> onMenu;

    juce::Component* getMenuTarget() noexcept    { return &menuPart; }
    juce::TextButton& getMainButton() noexcept    { return mainPart; }
    const juce::TextButton& getMainButton() const noexcept    { return mainPart; }

    void setTooltips (const juce::String& main, const juce::String& menu);

    /** ▾ 칸을 숨긴다 (쓸 수 없을 때). 폭은 그대로 두고 본 칸이 다 쓴다 (옆 부품이 움직이지 않게). */
    void setMenuHidden (bool shouldHide);
    bool isMenuPartHidden() const noexcept    { return menuHidden; }

    /** 두 칸을 다 넣은 폭. */
    int getIdealWidth() const;

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;
    void enablementChanged() override;

private:
    class MenuPart final : public juce::TextButton
    {
    public:
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        int getIdealWidth() const;

        juce::String prefix, value;
    };

    juce::TextButton mainPart;
    MenuPart menuPart;
    bool menuHidden = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (SplitButton)
};

//==============================================================================
/** 작은 칩: 글자(앞에 아이콘)와 붙은 ‹ › 칸. 주의(애매한 음표 n개 ‹ ›), 녹음 계열, 보통 셋.
    칩을 누르면 onClick, ‹ ›를 누르면 onPrevious · onNext. ‹ ›는 setNavigation (true)일 때만 있다. */
class Chip : public juce::Component,
             public juce::SettableTooltipClient
{
public:
    enum class Kind
    {
        neutral,    // 회색 칩
        warning,    // 불티: 노란 테두리와 글자 (애매한 음표, 덮어쓰기 켬)
        record,     // 불씨: 녹음 계열
        call        // 불빛으로 채움: 눌러 주기를 바라는 것 (새 버전 업데이트)
    };

    explicit Chip (Kind kind = Kind::warning);

    void setKind (Kind kind);
    void setText (const juce::String& text);
    void setIcon (std::optional<Icon> icon);
    void setNavigation (bool shown);

    /** 누르기를 받는지 (받지 않으면 표시만). 기본은 받는다. */
    void setClickable (bool clickable);

    std::function<void()> onClick, onPrevious, onNext;

    int getIdealWidth() const;

    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    enum class Part { none, main, previous, next };

    Part partAt (juce::Point<int> point) const;
    juce::Rectangle<int> areaOf (Part part) const;

    Kind kind;
    juce::String text;
    std::optional<Icon> icon;
    bool navigation = false, clickable = true;
    Part hot = Part::none, pressed = Part::none;

    static constexpr int navWidth = 24;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Chip)
};

//==============================================================================
/** 상태 등: 윗줄 가운데의 알약 하나 (높이 30). 돌아가는 일만 띄우고 깜빡이지 않는다. 누를 수 없는 표시이고,
    그 일을 멈출 버튼이 지금 화면에 없을 때만 [■]를 붙인다 (setStop). 여럿이 돌면 앞선 하나와 "+n".
    앞머리는 종류에 따라: 녹음 계열은 불씨 점, 카운트인은 박 점(beats), 그 밖은 아이콘. 진행(0~1)을 주면 바탕이 차오른다. */
class StatusLamp : public juce::Component,
                   public juce::SettableTooltipClient
{
public:
    enum class Kind
    {
        normal,     // field 바탕 (자동연주, 영상 만드는 중, 한 마디 세는 중)
        record,     // 불씨: 받아 적는 중, 녹음 중, 녹화 중
        warning     // 불티
    };

    struct State
    {
        Kind kind = Kind::normal;
        std::optional<Icon> icon;       // 앞머리 아이콘 (record 종류는 점이라 무시)
        juce::String text;              // "받아 적는 중"
        juce::String tail;              // 굵은 숫자 꼬리 "37타", "42%" (숫자 글꼴)
        int more = 0;                   // 함께 도는 일의 수 ("+1")
        float progress = -1.0f;         // 0~1이면 바탕이 차오른다 (영상 만드는 중)
        int beats = 0, beat = -1;       // 박 점 수와 지금 박 (카운트인)

        bool operator== (const State&) const = default;
    };

    StatusLamp();

    /** 보일 내용. text가 비면 숨는다. */
    void setState (const State& state);
    void clear();
    bool isActive() const noexcept    { return state.text.isNotEmpty(); }
    const State& getState() const noexcept    { return state; }

    /** [■] (24 원). 그 일을 멈출 버튼이 지금 화면에 없을 때만 보인다. recordColour면 녹음 계열의 불씨 색이다
        (모양이 녹음 색이 아닌 카운트인도 받아 적기라 [■]는 불씨 색). */
    void setStop (bool shown, const juce::String& tooltip = {}, bool recordColour = false);
    bool hasStop() const noexcept    { return stopShown; }
    bool isStopRecordColoured() const noexcept    { return stopButton.recordKind; }
    std::function<void()> onStop;

    /** 내용을 다 넣은 폭. 자리가 모자라면 꼬리(tail)부터 줄인다. */
    int getIdealWidth() const;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    /** [■]: 24px 원. 녹음 계열이면 emberFill, 아니면 select. */
    class StopButton final : public juce::Button
    {
    public:
        StopButton();
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        bool recordKind = false;
    };

    State state;
    StopButton stopButton;
    bool stopShown = false, stopRecordColour = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (StatusLamp)
};

} // namespace ui
