#pragma once

#include <array>
#include <functional>

#include "Ui.h"

/** 악보 화면의 편집 막대: 찍는 칸, 되돌리기 · 다시, 고른 마디 고치기(복사 · 붙이기 · 되풀이 · 비우기 · 마디 메뉴), 완료.
    누른 것을 알리기만 하고 악보는 화면(ScorePage)이 고친다. [편집]을 누르면 도구 줄(ScoreToolbar) 자리에 보인다. */
class ScoreEditBar final : public juce::Component
{
public:
    ScoreEditBar();

    std::function<void()> onGridChanged;    // 찍는 칸을 바꿨다 (getCellsPerBeat)
    std::function<void()> onUndo, onRedo, onCopy, onPaste, onRepeat, onClear, onBars, onDone;

    /** 악보가 겹박자인지. 칸 버튼의 글과 수가 바뀐다 (겹박자: 8분 · 16분 · 2잇단 · 4잇단). 고른 칸은 같은 자리의 버튼으로 둔다. */
    void setCompound (bool compound);

    /** 고른 칸이 박을 나누는 수 (16분이면 4, 셋잇단이면 3). */
    int getCellsPerBeat() const noexcept;

    /** 버튼을 쓸 수 있는지: 고른 마디가 있는지, 붙일 것이 있는지, 되돌리기 · 다시가 되는지. */
    void setState (bool hasBars, bool canPaste, bool canUndo, bool canRedo);

    /** [마디] 버튼: 마디 메뉴를 그 아래에 띄운다. */
    juce::Component& getBarsButton() noexcept    { return barsButton; }

    void resized() override;

private:
    juce::Label gridCaption;
    std::array<juce::TextButton, 5> gridButtons;
    int gridIndex = 1;                      // 고른 칸 버튼 (처음에는 16분)
    bool compound = false;                  // 칸 버튼이 겹박자의 것으로 적혀 있는지
    juce::TextButton undoButton, redoButton, copyButton, pasteButton, repeatButton, clearButton, barsButton, doneButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreEditBar)
};
