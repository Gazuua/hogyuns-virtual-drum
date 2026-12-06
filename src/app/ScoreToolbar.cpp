#include "ScoreToolbar.h"

#include "ScoreControls.h"

ScoreToolbar::ScoreToolbar (Session& sessionToUse)
    : session (sessionToUse)
{
    const auto call = [] (std::function<void()>& callback) { return [&callback] { if (callback != nullptr) callback(); }; };

    ui::setupToggle (*this, loopToggle, ko ("구간 반복"), call (onLoop));
    loopToggle.setTooltip (ko ("고른 마디만 되풀이해 듣습니다. 자동연주와 받아 적기가 그 마디들을 돕니다. 마디는 줄 위쪽의 번호를 끌어 고릅니다"));

    scorecontrols::setupRecordButton (*this, recordButton, call (onRecord));

    ui::setupButton (*this, importButton, ko ("연주 가져오기"), call (onImport));
    importButton.setTooltip (ko ("곡을 틀고 친 연주를 박자에 맞춰 악보로 만듭니다"));

    ui::setupButton (*this, editButton, ko ("편집"), call (onEdit));
    editButton.setTooltip (ko ("악보를 눌러 음표를 넣고 뺍니다"));

    ui::setupLabel (*this, statusLabel, {}, ui::Text::caption);

    ui::setupLabel (*this, tempoCaption, ko ("템포"), ui::Text::caption);
    ui::setupButton (*this, halveButton, ko ("절반"), [this] { if (onScaleTempo != nullptr) onScaleTempo (0.5); });
    ui::setupButton (*this, doubleButton, ko ("두 배"), [this] { if (onScaleTempo != nullptr) onScaleTempo (2.0); });
    halveButton.setTooltip (ko ("음표가 너무 성기게 적혔으면 템포를 절반으로 봅니다"));
    doubleButton.setTooltip (ko ("음표가 너무 촘촘하게 적혔으면 템포를 두 배로 봅니다"));

    ui::setupLabel (*this, barCaption, ko ("마디줄"), ui::Text::caption);
    ui::setupButton (*this, earlierButton, ko ("◀"), [this] { if (onShiftBarLines != nullptr) onShiftBarLines (-1); });
    ui::setupButton (*this, laterButton, ko ("▶"), [this] { if (onShiftBarLines != nullptr) onShiftBarLines (1); });
    earlierButton.setTooltip (ko ("마디줄을 한 박 앞으로 옮깁니다"));
    laterButton.setTooltip (ko ("마디줄을 한 박 뒤로 옮깁니다"));

    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void ScoreToolbar::update (const State& state)
{
    loopToggle.setToggleState (state.looping, juce::dontSendNotification);
    loopToggle.setEnabled (state.canLoop);
    scorecontrols::updateRecordButton (recordButton, session);
    importButton.setEnabled (! state.recording);
    editButton.setEnabled (state.hasScore && ! state.recording);
    statusLabel.setText (state.status, juce::dontSendNotification);
    halveButton.setEnabled (state.canHalve);
    doubleButton.setEnabled (state.canDouble);
    earlierButton.setEnabled (state.hasScore && ! state.recording);
    laterButton.setEnabled (state.hasScore && ! state.recording);

    // 악보가 없을 때는 [연주 가져오기]가 이 화면의 주요 버튼이다.
    ui::setButtonKind (importButton, state.hasScore ? ui::ButtonKind::secondary : ui::ButtonKind::primary);
}

void ScoreToolbar::resized()
{
    auto tools = getLocalBounds();
    loopToggle.setBounds (tools.removeFromLeft (100));
    tools.removeFromLeft (ui::space::small);
    recordButton.setBounds (tools.removeFromLeft (92));
    tools.removeFromLeft (ui::space::small);
    importButton.setBounds (tools.removeFromLeft (116));
    tools.removeFromLeft (ui::space::small);
    editButton.setBounds (tools.removeFromLeft (64));

    laterButton.setBounds (tools.removeFromRight (36));
    tools.removeFromRight (ui::space::tight);
    earlierButton.setBounds (tools.removeFromRight (36));
    barCaption.setBounds (tools.removeFromRight (ui::textWidth (barCaption) + ui::space::medium));
    tools.removeFromRight (ui::space::large);
    doubleButton.setBounds (tools.removeFromRight (60));
    tools.removeFromRight (ui::space::tight);
    halveButton.setBounds (tools.removeFromRight (60));
    tempoCaption.setBounds (tools.removeFromRight (ui::textWidth (tempoCaption) + ui::space::medium));
    tools.removeFromRight (ui::space::small);
    statusLabel.setBounds (tools.withTrimmedLeft (ui::space::medium));    // 남는 자리: 받아 적는 중, 영상의 진행과 결과
}
