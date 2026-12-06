#include "ScoreEditBar.h"

#include "Shortcuts.h"

#include <utility>
#include <vector>

namespace
{

// 찍는 칸: 버튼 순서대로 (8분, 16분, 셋잇단, 32분, 여섯잇단).
// 겹박자(박이 점4분음표)에서는 8분(박을 셋으로), 16분(여섯으로), 2잇단, 4잇단이다.
constexpr int grids[] = { 2, 4, 3, 8, 6 };
constexpr int compoundGrids[] = { 3, 6, 2, 4 };

juce::StringArray gridTexts (bool compound)
{
    return compound ? juce::StringArray (ko ("8분"), ko ("16분"), ko ("2잇단"), ko ("4잇단"))
                    : juce::StringArray (ko ("8분"), ko ("16분"), ko ("셋잇단"), ko ("32분"), ko ("6잇단"));
}

constexpr int dividerSpace = 21;    // 나눔선 하나가 차지하는 폭 (양옆 10 + 1)

//==============================================================================
/** 편집 안내: [?]를 누르면 뜨는 작은 창. 손짓과 하는 일을 두 줄로 나란히 적는다. */
class EditGuide final : public juce::Component
{
public:
    EditGuide()
    {
        rows = { { ko ("빈 칸 누르기"), ko ("음표 넣기 (소리가 난다)") },
                 { ko ("음표 누르기"), ko ("음표 빼기") },
                 { ko ("음표 끌기"), ko ("옆 칸으로 옮기기") },
                 { ko ("Alt+휠"), ko ("같은 자리의 다른 소리 (휠은 넘기기)") },
                 { ko ("오른쪽 단추"), ko ("음표 메뉴: 악센트, 플램, 롤, 삭제") },
                 { ko ("마디 번호 띠"), ko ("누르거나 끌어 마디 고르기") },
                 { ko ("오선 아래 끌기"), ko ("크레센도 (오른쪽) · 디크레센도 (왼쪽)") },
                 { ko ("Ctrl+Z · Ctrl+Y"), ko ("되돌리기 · 다시") },
                 { ko ("Esc"), ko ("고른 마디 풀기, 한 번 더: 편집 완료") } };

        setSize (380, 16 + 22 + static_cast<int> (rows.size()) * rowHeight + 10);
        setInterceptsMouseClicks (false, false);
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = ui::theme();
        auto area = getLocalBounds().reduced (14, 0);
        area.removeFromTop (12);

        g.setColour (t.text);
        g.setFont (ui::font (ui::type::heading, true));
        g.drawText (ko ("편집 안내"), area.removeFromTop (22), juce::Justification::centredLeft, false);
        area.removeFromTop (4);

        for (const auto& [gesture, action] : rows)
        {
            auto row = area.removeFromTop (rowHeight);
            g.setColour (t.muted);
            g.setFont (ui::font (ui::type::caption));
            g.drawText (gesture, row.removeFromLeft (112), juce::Justification::centredLeft, true);
            g.setColour (t.text);
            g.setFont (ui::font (ui::type::caption));
            g.drawText (action, row, juce::Justification::centredLeft, true);
        }
    }

private:
    static constexpr int rowHeight = 22;
    std::vector<std::pair<juce::String, juce::String>> rows;
};

} // namespace

//==============================================================================
ScoreEditBar::SelectionChip::SelectionChip()
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setRepaintsOnMouseActivity (true);
}

void ScoreEditBar::SelectionChip::setBars (int firstBar, int lastBar)
{
    if (firstBar == first && lastBar == last)
        return;

    first = firstBar;
    last = lastBar;
    setTooltip (first >= 0 ? shortcuts::withKey (ko ("고른 마디 · 복사 · 붙이기 · 되풀이 · 비우기 · [마디]가 여기에 · ×로 풀기"), "Esc")
                           : ko ("마디 고르기 · 번호를 누르거나 끌기, 여기를 누르면 지금 마디"));
    repaint();
}

juce::String ScoreEditBar::SelectionChip::text() const
{
    if (first < 0)
        return ko ("마디 고르기");

    return ko ("마디 ") + juce::String (first + 1) + (last > first ? juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String (last + 1) : juce::String());
}

int ScoreEditBar::SelectionChip::getIdealWidth() const
{
    return 10 + ui::textWidth (ui::font (ui::type::caption, true), text()) + (first >= 0 ? 4 + 20 + 3 : 10);
}

juce::Rectangle<int> ScoreEditBar::SelectionChip::closeArea() const
{
    return getLocalBounds().removeFromRight (23).withTrimmedRight (3).withSizeKeepingCentre (20, 20);
}

void ScoreEditBar::SelectionChip::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    const auto radius = bounds.getHeight() * 0.5f;
    const auto hot = isMouseOver (true);

    if (first < 0)
    {
        // 고른 것이 없다: 점선 알약 (누르면 지금 마디를 고른다)
        juce::Path outline, dashed;
        outline.addRoundedRectangle (bounds, radius);
        const float dashes[] = { 3.0f, 3.0f };
        juce::PathStrokeType (1.0f).createDashedStroke (dashed, outline, dashes, 2);
        g.setColour (hot ? t.onLine : t.lineStrong);
        g.fillPath (dashed);
        g.setColour (hot ? t.text : t.muted);
        g.setFont (ui::font (ui::type::caption));
        g.drawText (text(), getLocalBounds(), juce::Justification::centred, false);
        return;
    }

    // 골랐다: 밝은 알약 + [×]
    g.setColour (t.on);
    g.fillRoundedRectangle (bounds, radius);
    g.setColour (t.onInk);
    g.setFont (ui::font (ui::type::caption, true));
    g.drawText (text(), getLocalBounds().withTrimmedLeft (10).withTrimmedRight (27), juce::Justification::centredLeft, false);

    const auto close = closeArea().toFloat();

    if (hot && close.contains (getMouseXYRelative().toFloat()))
    {
        g.setColour (t.onInk.withAlpha (0.12f));
        g.fillEllipse (close);
    }

    ui::icons::draw (g, ui::Icon::close, close.withSizeKeepingCentre (13.0f, 13.0f), t.onInk);
}

void ScoreEditBar::SelectionChip::mouseMove (const juce::MouseEvent& event)
{
    // 칩 안에서 [×]로 옮겨 가면 밝힘이 바뀐다 (들어오고 나갈 때만 다시 그리는 것으로는 모자란다).
    if (const auto over = first >= 0 && closeArea().contains (event.getPosition()); over != overClose)
    {
        overClose = over;
        repaint();
    }
}

void ScoreEditBar::SelectionChip::mouseUp (const juce::MouseEvent& event)
{
    if (! event.mouseWasClicked() || ! getLocalBounds().contains (event.getPosition()))
        return;

    if (first < 0)
    {
        if (onPick != nullptr)
            onPick();
    }
    else if (closeArea().contains (event.getPosition()) && onClose != nullptr)
    {
        onClose();
    }
}

//==============================================================================
ScoreEditBar::ScoreEditBar()
{
    ui::setupLabel (*this, gridCaption, ko ("칸"), ui::Text::caption);
    ui::setupSegmented (*this, gridButtons, gridTexts (false), 2, [this] (int index) { selectGrid (index); });
    gridButtons[1].setToggleState (true, juce::dontSendNotification);

    for (auto& button : gridButtons)
        button.setTooltip (ko ("찍을 칸 · 빈 자리를 누르면 이 칸에 맞춰 넣음"));

    gridDrop.setPrefix (ko ("칸"));
    gridDrop.setButtonText (ko ("16분"));
    gridDrop.setTooltip (ko ("찍을 칸"));
    gridDrop.onClick = [this] { showGridMenu(); };
    addChildComponent (gridDrop);

    const auto call = [] (std::function<void()>& callback) { return [&callback] { if (callback != nullptr) callback(); }; };

    struct Tool { juce::TextButton& button; const char* text; ui::Icon icon; const char* tip; std::function<void()>& callback; };
    const Tool tools[] = { { undoButton, "되돌리기", ui::Icon::undo, "되돌리기 (Ctrl+Z)", onUndo },
                           { redoButton, "다시", ui::Icon::redo, "다시 (Ctrl+Y)", onRedo },
                           { copyButton, "복사", ui::Icon::copy, "고른 마디 복사 (Ctrl+C)", onCopy },
                           { pasteButton, "붙이기", ui::Icon::paste, "복사한 마디를 고른 마디부터 붙이기 (Ctrl+V)", onPaste },
                           { repeatButton, "되풀이", ui::Icon::repeat, "고른 마디를 바로 뒤에 한 번 더", onRepeat },
                           { clearButton, "비우기", ui::Icon::clear, "고른 마디의 음표 지우기 (Delete)", onClear } };

    for (const auto& tool : tools)
    {
        ui::setupButton (*this, tool.button, ko (tool.text), call (tool.callback));
        ui::setButtonKind (tool.button, ui::ButtonKind::quiet);
        ui::setButtonIcon (tool.button, tool.icon);
        tool.button.setTooltip (ko (tool.tip));
    }

    selection.onClose = call (onUnselect);
    selection.onPick = call (onPickBars);
    selection.setBars (-1, -1);
    addAndMakeVisible (selection);

    barsButton.setButtonText (ko ("마디"));
    ui::setButtonIcon (barsButton, ui::Icon::bars);
    ui::setButtonKind (barsButton, ui::ButtonKind::quiet);
    barsButton.onClick = call (onBars);
    barsButton.setTooltip (ko ("고른 마디 · 넣기 · 빼기 · 구간 이름표 · 템포 (번호 띠 오른쪽 단추로도)"));
    addAndMakeVisible (barsButton);

    guideButton.onClick = [this] { showGuide(); };
    addAndMakeVisible (guideButton);

    ui::setupButton (*this, doneButton, ko ("완료"), call (onDone));
    ui::setButtonKind (doneButton, ui::ButtonKind::primary);    // 편집 중에는 이것이 이 화면의 주요 버튼이다
    ui::setButtonIcon (doneButton, ui::Icon::check);
    doneButton.setTooltip (ko ("편집 완료 (Esc)"));

    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void ScoreEditBar::setCompound (bool shouldBeCompound)
{
    if (shouldBeCompound == compound)
        return;

    // 버튼의 글과 수를 바꾼다. 고른 칸은 같은 자리의 버튼으로 둔다 (8분은 8분, 16분은 16분).
    compound = shouldBeCompound;
    const auto texts = gridTexts (compound);

    for (int i = 0; i < static_cast<int> (gridButtons.size()); ++i)
        gridButtons[static_cast<std::size_t> (i)].setButtonText (i < texts.size() ? texts[i] : juce::String());

    gridButtons[3].setConnectedEdges (compound ? juce::Button::ConnectedOnLeft : juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
    gridIndex = juce::jmin (gridIndex, texts.size() - 1);
    gridButtons[static_cast<std::size_t> (gridIndex)].setToggleState (true, juce::dontSendNotification);
    gridDrop.setButtonText (texts[gridIndex]);
    resized();
}

int ScoreEditBar::getCellsPerBeat() const noexcept
{
    const auto count = compound ? static_cast<int> (std::size (compoundGrids)) : static_cast<int> (std::size (grids));
    const auto index = juce::jlimit (0, count - 1, gridIndex);
    return compound ? compoundGrids[index] : grids[index];
}

void ScoreEditBar::selectGrid (int index)
{
    const auto texts = gridTexts (compound);
    gridIndex = juce::jlimit (0, texts.size() - 1, index);
    gridButtons[static_cast<std::size_t> (gridIndex)].setToggleState (true, juce::dontSendNotification);
    gridDrop.setButtonText (texts[gridIndex]);

    if (narrow)
        resized();

    if (onGridChanged != nullptr)
        onGridChanged();
}

void ScoreEditBar::showGridMenu()
{
    juce::PopupMenu menu;
    menu.addSectionHeader (ko ("찍을 칸"));
    const auto texts = gridTexts (compound);

    for (int i = 0; i < texts.size(); ++i)
        menu.addItem (texts[i], true, i == gridIndex, [this, i] { selectGrid (i); });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&gridDrop));
}

void ScoreEditBar::showGuide()
{
    auto* parent = getTopLevelComponent();
    juce::CallOutBox::launchAsynchronously (std::make_unique<EditGuide>(), parent->getLocalArea (&guideButton, guideButton.getLocalBounds()), parent);
}

void ScoreEditBar::setState (int firstBar, int lastBar, bool canPaste, bool canUndo, bool canRedo)
{
    const auto hasBars = firstBar >= 0;
    undoButton.setEnabled (canUndo);
    redoButton.setEnabled (canRedo);
    copyButton.setEnabled (hasBars);
    pasteButton.setEnabled (hasBars && canPaste);
    repeatButton.setEnabled (hasBars);
    clearButton.setEnabled (hasBars);

    const auto width = selection.getIdealWidth();
    selection.setBars (firstBar, lastBar);

    if (selection.getIdealWidth() != width)
        resized();
}

int ScoreEditBar::wideWidth() const
{
    auto width = dividerSpace + ui::textWidth (gridCaption) + 2;

    for (int i = 0; i < (compound ? 4 : 5); ++i)
        width += ui::idealButtonWidth (gridButtons[static_cast<std::size_t> (i)]);

    width += 2 * dividerSpace + ui::idealButtonWidth (undoButton) + ui::idealButtonWidth (redoButton);
    width += selection.getIdealWidth() + 6;

    for (const auto* button : { &copyButton, &pasteButton, &repeatButton, &clearButton })
        width += ui::idealButtonWidth (*button);

    return width + barsButton.getIdealWidth() + ui::space::large + ui::size::control + ui::space::small + ui::idealButtonWidth (doneButton);
}

void ScoreEditBar::resized()
{
    // 넓은 모양이 다 들어가지 않으면 좁은 모양: 고치기 버튼은 아이콘만, 칸은 목록 하나 (이름은 툴팁에 있다).
    {
        // 폭은 글자가 있을 때의 것으로 잰다.
        const char* const texts[] = { "되돌리기", "다시", "복사", "붙이기", "되풀이", "비우기" };
        juce::TextButton* const buttons[] = { &undoButton, &redoButton, &copyButton, &pasteButton, &repeatButton, &clearButton };

        for (int i = 0; i < 6; ++i)
            if (buttons[i]->getButtonText().isEmpty())
                buttons[i]->setButtonText (ko (texts[i]));

        narrow = wideWidth() > getWidth();

        if (narrow)
            for (auto* button : buttons)
                button->setButtonText ({});
    }

    auto area = getLocalBounds();
    const auto place = [&area] (juce::Component& component, int width, int height = ui::size::control)
    {
        component.setBounds (juce::Rectangle<int> (area.getX(), area.getCentreY() - height / 2, width, height));
        area.removeFromLeft (width);
    };
    auto divider = 0;
    const auto addDivider = [&] { dividers[static_cast<std::size_t> (divider++)] = area.getX() + 10; area.removeFromLeft (dividerSpace); };

    // 오른쪽 끝: [?] [완료]
    doneButton.setBounds (juce::Rectangle<int> (ui::idealButtonWidth (doneButton), ui::size::control)
                              .withCentre ({ 0, area.getCentreY() }).withRightX (area.getRight()));
    area.removeFromRight (doneButton.getWidth() + ui::space::small);
    guideButton.setBounds (juce::Rectangle<int> (ui::size::control, ui::size::control).withCentre ({ 0, area.getCentreY() }).withRightX (area.getRight()));
    area.removeFromRight (guideButton.getWidth() + ui::space::large);

    addDivider();
    gridCaption.setVisible (! narrow);
    gridDrop.setVisible (narrow);

    for (std::size_t i = 0; i < gridButtons.size(); ++i)
        gridButtons[i].setVisible (! narrow && (i < 4 || ! compound));

    if (narrow)
    {
        place (gridDrop, gridDrop.getIdealWidth());
    }
    else
    {
        place (gridCaption, ui::textWidth (gridCaption) + 2);

        for (int i = 0; i < (compound ? 4 : 5); ++i)
            place (gridButtons[static_cast<std::size_t> (i)], ui::idealButtonWidth (gridButtons[static_cast<std::size_t> (i)]));
    }

    const auto widthOf = [this] (const juce::TextButton& button) { return narrow ? ui::size::control : ui::idealButtonWidth (button); };

    addDivider();
    place (undoButton, widthOf (undoButton));
    place (redoButton, widthOf (redoButton));
    addDivider();
    place (selection, selection.getIdealWidth(), 26);
    area.removeFromLeft (narrow ? 4 : 6);

    for (auto* button : { &copyButton, &pasteButton, &repeatButton, &clearButton })
        place (*button, widthOf (*button));

    place (barsButton, barsButton.getIdealWidth());
}

void ScoreEditBar::paint (juce::Graphics& g)
{
    g.setColour (ui::theme().line);

    for (const auto x : dividers)
        g.fillRect (x, getHeight() / 2 - 10, 1, 20);
}
