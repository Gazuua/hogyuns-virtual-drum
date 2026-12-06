#pragma once

#include <array>
#include <functional>

#include "ScoreControls.h"
#include "Ui.h"

/** 악보 화면의 편집 막대: | 칸 [8분|16분|셋잇단|32분|6잇단] | [되돌리기] [다시] | [마디 5–6 ×] [복사] [붙이기] [되풀이] [비우기] [마디 ▾] ... [?] [완료].
    누른 것을 알리기만 하고 악보는 화면(ScorePage)이 고친다. [편집]을 누르면 도구 줄(ScoreToolbar) 자리에 보인다.
    자리가 모자라면(1200px보다 좁은 창) 고치기 버튼은 아이콘만(이름은 툴팁), 칸은 [칸 16분 ▾] 목록 하나로 접는다. */
class ScoreEditBar final : public juce::Component
{
public:
    ScoreEditBar();

    std::function<void()> onGridChanged;    // 찍는 칸을 바꿨다 (getCellsPerBeat)
    std::function<void()> onUndo, onRedo, onCopy, onPaste, onRepeat, onClear, onBars, onDone;
    std::function<void()> onUnselect;       // 고른 마디 칩의 [×] (Esc와 같다)
    std::function<void()> onPickBars;       // 고른 마디가 없을 때 칩을 눌렀다: 지금 마디를 고른다

    /** 악보가 겹박자인지. 칸 버튼의 글과 수가 바뀐다 (겹박자: 8분 · 16분 · 2잇단 · 4잇단). 고른 칸은 같은 자리의 버튼으로 둔다. */
    void setCompound (bool compound);

    /** 고른 칸이 박을 나누는 수 (16분이면 4, 셋잇단이면 3). */
    int getCellsPerBeat() const noexcept;

    /** 고른 칸을 바꾼다 (버튼 순서: 0 = 8분, 1 = 16분 ...). 메뉴와 버튼이 부른다. */
    void selectGrid (int index);

    /** 고른 마디 (0부터, 없으면 -1)와 붙일 것이 있는지, 되돌리기 · 다시가 되는지. */
    void setState (int firstBar, int lastBar, bool canPaste, bool canUndo, bool canRedo);

    /** [마디 ▾] 버튼: 마디 메뉴를 그 아래에 띄운다. */
    juce::Component& getBarsButton() noexcept    { return barsButton; }

    /** 좁은 모양인지 (고치기 버튼이 아이콘만, 칸이 목록 하나). 검사용. */
    bool isNarrow() const noexcept               { return narrow; }

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    /** 고른 마디: 밝은 알약 "마디 5–6 ×". 고른 것이 없으면 점선 "마디 고르기" (누르면 지금 마디를 고른다). */
    class SelectionChip final : public juce::Component,
                                public juce::SettableTooltipClient
    {
    public:
        SelectionChip();

        void setBars (int firstBar, int lastBar);
        int getIdealWidth() const;

        std::function<void()> onClose, onPick;

        void paint (juce::Graphics&) override;
        void mouseMove (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        juce::Rectangle<int> closeArea() const;
        juce::String text() const;

        int first = -1, last = -1;
        bool overClose = false;    // 마우스가 [×] 위에 있는지 (밝힘)
    };

    void showGridMenu();
    void showGuide();
    int wideWidth() const;      // 글자를 다 넣은 넓은 모양의 폭

    juce::Label gridCaption;
    std::array<juce::TextButton, 5> gridButtons;
    scorecontrols::DropButton gridDrop;     // 좁은 창: [칸 16분 ▾]
    int gridIndex = 1;                      // 고른 칸 버튼 (처음에는 16분)
    bool compound = false;                  // 칸 버튼이 겹박자의 것으로 적혀 있는지
    bool narrow = false;

    juce::TextButton undoButton, redoButton, copyButton, pasteButton, repeatButton, clearButton, doneButton;
    scorecontrols::DropButton barsButton;
    ui::IconButton guideButton { ui::Icon::info, ko ("편집 안내") };
    SelectionChip selection;
    std::array<int, 3> dividers {};         // 나눔선의 x (paint)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreEditBar)
};
