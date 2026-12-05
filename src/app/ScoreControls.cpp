#include "ScoreControls.h"

#include "Format.h"
#include "Text.h"

namespace scorecontrols
{

void setupRecordButton (juce::Component& parent, juce::TextButton& button, std::function<void()> onClick)
{
    ui::setupButton (parent, button, ko ("받아 적기"), std::move (onClick));
    ui::setButtonKind (button, ui::ButtonKind::danger);
}

void updateRecordButton (juce::TextButton& button, Session& session)
{
    using Kind = Session::ScoreRecording;

    const auto recording = session.isScoreRecording();
    const auto kind = recording ? session.getScoreRecordingKind() : session.getScoreRecordingTarget();

    button.setButtonText (recording ? ko ("마치기") : ko ("받아 적기"));
    button.setToggleState (recording, juce::dontSendNotification);    // 받아 적는 중이면 빨간 바탕
    button.setEnabled (kind != Kind::none);
    button.setTooltip (kind == Kind::overdub      ? ko ("치는 대로 악보에 더합니다. 적힌 음표는 드럼이 쳐 주고, 구간을 돌리면 겹쳐 쌓입니다")
                       : kind == Kind::newForSong ? ko ("곡을 틀고, 마칠 때 친 것으로 이 곡의 새 악보를 만듭니다")
                       : kind == Kind::freehand   ? ko ("곡 없이 친 것에서 박자를 찾아 악보에 적습니다. 메트로놈에 맞춰 치면 잘 맞습니다")
                                                  : ko ("곡을 열거나 악보 화면에서 새 악보를 만들면 쓸 수 있습니다"));
}

void toggleRecording (Session& session, double fromTick)
{
    if (session.isScoreRecording())
    {
        if (const auto error = session.stopScoreRecording(); error.isNotEmpty())
            ui::showMessage (ko ("악보를 만들지 못했습니다"), error);

        return;
    }

    if (const auto error = session.startScoreRecording (fromTick); error.isNotEmpty())
        ui::showMessage (ko ("받아 적기를 시작하지 못했습니다"), error);
}

juce::String recordingText (Session& session)
{
    if (! session.isScoreRecording())
        return {};

    const auto fresh = session.getScoreRecordingKind() == Session::ScoreRecording::newForSong;
    return (fresh ? ko ("새 악보 받아 적는 중") : ko ("받아 적는 중")) + ui::separator() + ui::withCommas (session.getNumRecordedHits()) + ko ("타");
}

} // namespace scorecontrols
