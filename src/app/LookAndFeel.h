#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>

#include "Icons.h"
#include "Theme.h"

namespace ui
{

/** 버튼의 종류. 모양과 색이 정해진다. 켜고 끄는 버튼(setClickingTogglesState)은 켜진 동안 select 바탕과 onLine 테두리다.
    불빛(flame)은 주요 버튼 하나에만, 불씨(ember)는 녹음 계열에만 쓴다. */
enum class ButtonKind
{
    secondary,  // 보조(기본): raised 면, 흰 글자
    primary,    // 주요: 불빛 채움, 굵은 어두운 글자. 화면마다 하나 ([완료], [반주 열기] 같은 그 화면의 첫 동작)
    quiet,      // 조용한: 글자만(quiet 색), 올리면 바탕 (폴더 열기, 백업, 새로 고침, 묶음 안의 작은 버튼)
    danger,     // 위험: 어두운 빨강 바탕에 emberInk 글자 (삭제, 초기화, 기본 배치로). 켜지면 emberFill 채움
    tab,        // 화면을 고르는 탭: 밑줄형. 고른 탭은 굵은 흰 글자와 불빛 밑줄 2px
    segment,    // 보기 전환: 붙은 버튼 묶음(setConnectedEdges) 안에서 고른 칸을 select로 채움
    record,     // 녹음 계열 시작 (받아 적기, 녹음, 녹화): raised 면 + 불씨 점 + 흰 글자. 켜지면 녹음 중 모양
    recording,  // 녹음 중 / 멈추기 ([마치기], [정지]): emberFill 채움 + 굵은 흰 글자, 네모 아이콘
    destroy     // 확인 창의 위험 동작: emberFill 채움 + 굵은 흰 글자
};

void setButtonKind (juce::Button&, ButtonKind);
ButtonKind getButtonKind (const juce::Button&);

/** 버튼 글자 앞에 아이콘을 붙인다. 글자가 비어 있으면 아이콘만 가운데에 그린다 (그때는 툴팁을 꼭 단다).
    record · recording 종류는 아이콘을 정하지 않으면 점 · 네모가 붙는다. */
void setButtonIcon (juce::Button&, Icon);
void clearButtonIcon (juce::Button&);
std::optional<Icon> getButtonIcon (const juce::Button&);

/** 좁은 자리에 놓는 부품: 탭은 13px 글자, 버튼은 여백이 줄어든다 (1200px보다 좁은 창). */
void setCompact (juce::Component&, bool compact);
bool isCompact (const juce::Component&);

/** 켜고 끄는 버튼(juce::ToggleButton)의 모양. 기본은 글자 + 스위치. */
enum class ToggleStyle
{
    switchLeft,     // 스위치(26x14) + 글자
    chip,           // 테두리 칩 안에 스위치 + 글자 (SwitchChip). 켜지면 밝은 테두리
    checkbox        // 체크 상자 + 글자 (메뉴 같은 목록 안의 선택)
};

void setToggleStyle (juce::Button&, ToggleStyle);
ToggleStyle getToggleStyle (const juce::Button&);

/** 스위치 하나 (26x14가 기준). 켜지면 on 홈에 어두운 손잡이, 꺼지면 lineStrong 홈. */
void drawSwitch (juce::Graphics&, juce::Rectangle<float> area, bool on, bool enabled, bool highlighted);

/** 체크 상자 하나 (18px가 기준). 켜지면 on 채움에 onInk 체크. */
void drawCheckBox (juce::Graphics&, juce::Rectangle<float> box, bool on, bool enabled, bool highlighted);

/** 버튼(글자 · 아이콘 · 여백)이 바라는 폭. 자리를 정할 때 쓴다. ToggleButton이면 스위치 · 칩까지 넣는다. */
int idealButtonWidth (const juce::Button&);

/** 버튼 글자의 글꼴 (종류 · 높이 · 켜짐에 따라). */
juce::Font buttonFont (const juce::Button&);

/** 글자 입력 칸에 커서가 있는 동안에는 연주를 멈춘다. 칸이 이 폭 이상이면 칸 안 오른쪽에 typingHint()를 띄우고,
    좁은 칸(값 상자 등)이면 상태 표시줄에 적는다. */
inline constexpr int typingHintMinWidth = 180;

/** "연주 멈춤 · Esc" */
juce::String typingHint();

/** 앱 전체의 그리기. 색은 지금 테마(ui::theme())에서 읽는다. */
class LookAndFeel final : public juce::LookAndFeel_V4
{
public:
    LookAndFeel();

    /** 지금 테마의 색을 JUCE 부품들의 colour id에 옮긴다. */
    void applyTheme();

    //==============================================================================
    juce::Font getTextButtonFont (juce::TextButton&, int buttonHeight) override;
    void drawButtonBackground (juce::Graphics&, juce::Button&, const juce::Colour& backgroundColour,
                               bool highlighted, bool down) override;
    void drawButtonText (juce::Graphics&, juce::TextButton&, bool highlighted, bool down) override;

    void drawToggleButton (juce::Graphics&, juce::ToggleButton&, bool highlighted, bool down) override;
    void drawTickBox (juce::Graphics&, juce::Component&, float x, float y, float w, float h,
                      bool ticked, bool isEnabled, bool highlighted, bool down) override;

    //==============================================================================
    void drawComboBox (juce::Graphics&, int width, int height, bool isButtonDown,
                       int buttonX, int buttonY, int buttonW, int buttonH, juce::ComboBox&) override;
    juce::Font getComboBoxFont (juce::ComboBox&) override;
    void positionComboBoxText (juce::ComboBox&, juce::Label&) override;

    //==============================================================================
    int getSliderThumbRadius (juce::Slider&) override;
    void drawLinearSlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float minSliderPos, float maxSliderPos,
                           juce::Slider::SliderStyle, juce::Slider&) override;
    void drawRotarySlider (juce::Graphics&, int x, int y, int width, int height,
                           float sliderPos, float rotaryStartAngle, float rotaryEndAngle, juce::Slider&) override;
    juce::Label* createSliderTextBox (juce::Slider&) override;
    void drawLabel (juce::Graphics&, juce::Label&) override;
    void drawBubble (juce::Graphics&, juce::BubbleComponent&, const juce::Point<float>& tip,
                     const juce::Rectangle<float>& body) override;

    //==============================================================================
    void fillTextEditorBackground (juce::Graphics&, int width, int height, juce::TextEditor&) override;
    void drawTextEditorOutline (juce::Graphics&, int width, int height, juce::TextEditor&) override;

    //==============================================================================
    int getDefaultScrollbarWidth() override;
    void drawScrollbar (juce::Graphics&, juce::ScrollBar&, int x, int y, int width, int height, bool isScrollbarVertical,
                        int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown) override;

    //==============================================================================
    void drawPopupMenuBackground (juce::Graphics&, int width, int height) override;
    int getPopupMenuBorderSize() override;
    juce::Font getPopupMenuFont() override;
    void drawPopupMenuItem (juce::Graphics&, const juce::Rectangle<int>& area,
                            bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                            const juce::String& text, const juce::String& shortcutKeyText,
                            const juce::Drawable* icon, const juce::Colour* textColour) override;
    void getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                    int& idealWidth, int& idealHeight) override;
    void drawPopupMenuSectionHeader (juce::Graphics&, const juce::Rectangle<int>& area, const juce::String& sectionName) override;

    //==============================================================================
    juce::Rectangle<int> getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea) override;
    void drawTooltip (juce::Graphics&, const juce::String& text, int width, int height) override;

    void drawAlertBox (juce::Graphics&, juce::AlertWindow&, const juce::Rectangle<int>& textArea, juce::TextLayout&) override;
    int getAlertWindowButtonHeight() override;
    juce::Font getAlertWindowTitleFont() override;
    juce::Font getAlertWindowMessageFont() override;
    juce::Font getAlertWindowFont() override;

    void drawCallOutBoxBackground (juce::CallOutBox&, juce::Graphics&, const juce::Path&, juce::Image&) override;
    float getCallOutBoxCornerSize (const juce::CallOutBox&) override;

    std::unique_ptr<juce::DropShadower> createDropShadowerForComponent (juce::Component&) override;

    void drawTableHeaderBackground (juce::Graphics&, juce::TableHeaderComponent&) override;
    void drawTableHeaderColumn (juce::Graphics&, juce::TableHeaderComponent&, const juce::String& columnName, int columnId,
                                int width, int height, bool isMouseOver, bool isMouseDown, int columnFlags) override;

private:
    void drawTab (juce::Graphics&, juce::Button&, bool highlighted, bool down);
    void drawSegment (juce::Graphics&, juce::Button&, bool highlighted, bool down);

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (LookAndFeel)
};

} // namespace ui
