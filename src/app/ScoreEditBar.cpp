#include "ScoreEditBar.h"

namespace
{

// 찍는 칸: 버튼 순서대로 (8분, 16분, 셋잇단, 32분, 여섯잇단).
// 겹박자(박이 점4분음표)에서는 8분(박을 셋으로), 16분(여섯으로), 2잇단, 4잇단이다.
constexpr int grids[] = { 2, 4, 3, 8, 6 };
constexpr int compoundGrids[] = { 3, 6, 2, 4 };

} // namespace

ScoreEditBar::ScoreEditBar()
{
    ui::setupLabel (*this, gridCaption, ko ("칸"), ui::Text::caption);
    ui::setupSegmented (*this, gridButtons, juce::StringArray (ko ("8분"), ko ("16분"), ko ("셋잇단"), ko ("32분"), ko ("6잇단")), 2,
                        [this] (int index)
                        {
                            gridIndex = index;

                            if (onGridChanged != nullptr)
                                onGridChanged();
                        });
    gridButtons[1].setToggleState (true, juce::dontSendNotification);

    const auto call = [] (std::function<void()>& callback) { return [&callback] { if (callback != nullptr) callback(); }; };
    ui::setupButton (*this, undoButton, ko ("되돌리기"), call (onUndo));
    ui::setupButton (*this, redoButton, ko ("다시"), call (onRedo));
    ui::setupButton (*this, copyButton, ko ("복사"), call (onCopy));
    ui::setupButton (*this, pasteButton, ko ("붙이기"), call (onPaste));
    ui::setupButton (*this, repeatButton, ko ("되풀이"), call (onRepeat));
    ui::setupButton (*this, clearButton, ko ("비우기"), call (onClear));
    ui::setupButton (*this, barsButton, ko ("마디"), call (onBars));
    ui::setupButton (*this, doneButton, ko ("완료"), call (onDone));
    ui::setButtonKind (undoButton, ui::ButtonKind::quiet);
    ui::setButtonKind (redoButton, ui::ButtonKind::quiet);
    undoButton.setTooltip (ko ("되돌리기 (Ctrl+Z)"));
    redoButton.setTooltip (ko ("다시 (Ctrl+Y)"));
    copyButton.setTooltip (ko ("고른 마디를 복사합니다 (Ctrl+C). 마디는 줄 위쪽의 번호를 누르거나 끌어 고릅니다"));
    pasteButton.setTooltip (ko ("복사한 마디를 고른 마디부터 넣습니다 (Ctrl+V)"));
    repeatButton.setTooltip (ko ("고른 마디를 바로 뒤에 한 번 더 넣습니다"));
    clearButton.setTooltip (ko ("고른 마디의 음표를 지웁니다 (Delete)"));
    barsButton.setTooltip (ko ("고른 마디에 할 일: 마디 넣기와 빼기, 구간 이름표, 템포 바꾸기. 번호 띠를 오른쪽 단추로 눌러도 열립니다"));

    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void ScoreEditBar::setCompound (bool shouldBeCompound)
{
    if (shouldBeCompound == compound)
        return;

    // 버튼의 글과 수를 바꾼다. 고른 칸은 같은 자리의 버튼으로 둔다 (8분은 8분, 16분은 16분).
    compound = shouldBeCompound;
    const auto texts = compound ? juce::StringArray (ko ("8분"), ko ("16분"), ko ("2잇단"), ko ("4잇단"))
                                : juce::StringArray (ko ("8분"), ko ("16분"), ko ("셋잇단"), ko ("32분"), ko ("6잇단"));

    for (int i = 0; i < static_cast<int> (gridButtons.size()); ++i)
        gridButtons[static_cast<std::size_t> (i)].setButtonText (i < texts.size() ? texts[i] : juce::String());

    gridButtons[3].setConnectedEdges (compound ? juce::Button::ConnectedOnLeft : juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    gridButtons[4].setVisible (! compound);    // 겹박자의 칸은 넷이다
    gridIndex = juce::jmin (gridIndex, texts.size() - 1);
    gridButtons[static_cast<std::size_t> (gridIndex)].setToggleState (true, juce::dontSendNotification);
}

int ScoreEditBar::getCellsPerBeat() const noexcept
{
    const auto count = compound ? static_cast<int> (std::size (compoundGrids)) : static_cast<int> (std::size (grids));
    const auto index = juce::jlimit (0, count - 1, gridIndex);
    return compound ? compoundGrids[index] : grids[index];
}

void ScoreEditBar::setState (bool hasBars, bool canPaste, bool canUndo, bool canRedo)
{
    undoButton.setEnabled (canUndo);
    redoButton.setEnabled (canRedo);
    copyButton.setEnabled (hasBars);
    pasteButton.setEnabled (hasBars && canPaste);
    repeatButton.setEnabled (hasBars);
    clearButton.setEnabled (hasBars);
}

void ScoreEditBar::resized()
{
    auto editBar = getLocalBounds();
    doneButton.setBounds (editBar.removeFromRight (72));
    editBar.removeFromLeft (ui::space::small);
    gridCaption.setBounds (editBar.removeFromLeft (ui::textWidth (gridCaption) + ui::space::medium));

    for (std::size_t i = 0; i < gridButtons.size(); ++i)
        gridButtons[i].setBounds (editBar.removeFromLeft (i == 2 ? 64 : i == 4 ? 60 : 52));

    // 고치기 버튼 여섯: 글자를 다 넣을 자리가 없으면(좁은 창) 아이콘만 둔다. 무엇인지는 툴팁에 있다.
    struct EditTool { juce::TextButton& button; const char* label; ui::Icon icon; int width; };
    const EditTool editTools[] = { { undoButton, "되돌리기", ui::Icon::undo, 76 }, { redoButton, "다시", ui::Icon::redo, 52 },
                                   { copyButton, "복사", ui::Icon::copy, 64 }, { pasteButton, "붙이기", ui::Icon::paste, 64 },
                                   { repeatButton, "되풀이", ui::Icon::repeat, 64 }, { clearButton, "비우기", ui::Icon::clear, 64 } };
    constexpr auto barsWidth = 56;
    auto withText = 2 * ui::space::large + (ui::space::large - ui::space::tight) + barsWidth;

    for (int i = 0; i < 6; ++i)
        withText += editTools[i].width + (i >= 2 ? ui::space::tight : 0);

    const auto iconsOnly = editBar.getWidth() < withText;

    for (const auto& tool : editTools)
    {
        if (const auto text = iconsOnly ? juce::String() : ko (tool.label); tool.button.getButtonText() != text)
            tool.button.setButtonText (text);

        if (iconsOnly)
            ui::setButtonIcon (tool.button, tool.icon);
        else
            ui::clearButtonIcon (tool.button);
    }

    const auto widthOf = [iconsOnly] (const EditTool& tool) { return iconsOnly ? ui::size::control : tool.width; };

    editBar.removeFromLeft (ui::space::large);
    undoButton.setBounds (editBar.removeFromLeft (widthOf (editTools[0])));
    redoButton.setBounds (editBar.removeFromLeft (widthOf (editTools[1])));
    editBar.removeFromLeft (ui::space::large);

    for (int i = 2; i < 6; ++i)
    {
        editTools[i].button.setBounds (editBar.removeFromLeft (widthOf (editTools[i])));
        editBar.removeFromLeft (ui::space::tight);
    }

    editBar.removeFromLeft (ui::space::large - ui::space::tight);
    barsButton.setBounds (editBar.removeFromLeft (barsWidth));
}
