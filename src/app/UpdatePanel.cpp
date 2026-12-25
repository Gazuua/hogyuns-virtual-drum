#include "UpdatePanel.h"

#include "Text.h"

namespace
{

juce::String megabytes (juce::int64 bytes)
{
    return juce::String (juce::jmax (1, juce::roundToInt (static_cast<double> (bytes) / 1.0e6))) + "MB";
}

} // namespace

UpdatePanel::UpdatePanel (Session& sessionToUse) : session (sessionToUse)
{
    ui::setupLabel (*this, versionLabel, "Hogyun's Virtual Drum " JUCE_APPLICATION_VERSION_STRING, ui::Text::heading);
    ui::setupLabel (*this, stateLabel, {}, ui::Text::body);
    ui::setupLabel (*this, notesLabel, {}, ui::Text::caption);
    notesLabel.setJustificationType (juce::Justification::topLeft);
    notesLabel.setMinimumHorizontalScale (1.0f);
    ui::setupButton (*this, mainButton, ko ("새 버전 확인"), [this] { press(); });
    ui::setupToggle (*this, checkToggle, ko ("켤 때 새 버전 확인"), [this] { this->session.setSetting ("updateCheck", checkToggle.getToggleState()); });
    checkToggle.setToggleState (static_cast<bool> (session.getSetting ("updateCheck", true)), juce::dontSendNotification);
    checkToggle.setTooltip (ko ("GitHub의 릴리스 페이지에 새 버전이 있는지만 봄. 보내는 정보는 없음"));

    refresh();
    startTimerHz (10);
}

void UpdatePanel::press()
{
    auto& updater = session.getUpdater();

    switch (const auto status = updater.getStatus(); status.step)
    {
        case Updater::Step::downloading:   updater.cancel(); break;
        case Updater::Step::available:     updater.download(); break;
        case Updater::Step::failed:        status.hasNewVersion() ? updater.download() : updater.check(); break;
        default:                           updater.check(); break;
    }

    refresh();
}

void UpdatePanel::refresh()
{
    using Step = Updater::Step;
    const auto status = session.getUpdater().getStatus();
    auto kind = ui::ButtonKind::secondary;
    juce::String state, button = ko ("새 버전 확인");
    auto newProgress = -1.0f;
    const auto newVersion = ko ("새 버전 ") + status.version;

    switch (status.step)
    {
        case Step::off:         state = ko ("직접 빌드한 앱이라 여기서 업데이트하지 않음"); break;
        case Step::idle:        state = ko ("아직 확인하지 않음"); break;
        case Step::checking:    state = ko ("확인 중"); break;
        case Step::upToDate:    state = ko ("최신 버전"); break;
        case Step::available:   state = newVersion + ui::separator() + megabytes (status.size); button = ko ("업데이트"); kind = ui::ButtonKind::primary; break;
        case Step::downloaded:  state = ko ("다 받음. 하던 일이 끝나면 다시 켜짐"); button = ko ("업데이트"); break;
        case Step::failed:      state = status.problem; button = ko ("다시 시도"); break;

        case Step::downloading:
            newProgress = status.size > 0 ? juce::jlimit (0.0f, 1.0f, static_cast<float> (static_cast<double> (status.done) / static_cast<double> (status.size))) : 0.0f;
            state = ko ("받는 중 ") + juce::String (juce::roundToInt (newProgress * 100.0f)) + "%" + ui::separator() + megabytes (status.size);
            button = ko ("취소");
            break;
    }

    stateLabel.setText (state, juce::dontSendNotification);
    notesLabel.setText (status.notes.isEmpty() ? juce::String() : ko ("· ") + status.notes.joinIntoString (ko ("\n· ")), juce::dontSendNotification);
    mainButton.setEnabled (status.step != Step::off && status.step != Step::checking && status.step != Step::downloaded);
    checkToggle.setEnabled (status.step != Step::off);

    if (mainButton.getButtonText() != button)
    {
        mainButton.setButtonText (button);
        ui::setButtonKind (mainButton, kind);
        resized();
    }

    if (std::abs (newProgress - progress) > 0.0005f)
    {
        progress = newProgress;
        repaint (barArea);
    }
}

void UpdatePanel::paint (juce::Graphics& g)
{
    if (progress < 0.0f)
        return;

    const auto bar = barArea.toFloat();
    const auto radius = bar.getHeight() * 0.5f;
    g.setColour (ui::theme().field);
    g.fillRoundedRectangle (bar, radius);
    g.setColour (ui::theme().flame);
    g.fillRoundedRectangle (bar.withWidth (juce::jmax (bar.getHeight(), bar.getWidth() * progress)), radius);
}

void UpdatePanel::resized()
{
    auto area = getLocalBounds().reduced (ui::space::xlarge, ui::space::large);
    auto row = area.removeFromTop (ui::size::control);
    const auto width = ui::idealButtonWidth (mainButton);
    mainButton.setBounds (row.removeFromRight (width));
    versionLabel.setBounds (row);
    stateLabel.setBounds (area.removeFromTop (24));
    barArea = area.removeFromTop (ui::space::small).withSizeKeepingCentre (area.getWidth(), 4);
    checkToggle.setBounds (area.removeFromBottom (ui::size::control));
    area.removeFromTop (ui::space::tight);
    notesLabel.setBounds (area);
}
