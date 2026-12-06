#include "ScoreControls.h"

#include "Format.h"
#include "Text.h"

namespace scorecontrols
{

namespace
{

// 메뉴에 보이는 순서 (hvd::ScoreVoice 순서와 같다)
const char* const voiceNames[hvd::numScoreVoices] = { "킥", "스네어", "하이햇", "탐", "크래시", "라이드", "하이햇 페달" };

} // namespace

juce::String voicesText (hvd::ScoreVoices voices)
{
    voices &= hvd::allVoices;

    if (voices == hvd::allVoices)   return ko ("전부");
    if (voices == hvd::feetVoices)  return ko ("발만");
    if (voices == hvd::handVoices)  return ko ("손만");
    if (voices == 0)                return ko ("없음");

    auto count = 0, last = 0;

    for (int i = 0; i < hvd::numScoreVoices; ++i)
    {
        if ((voices & (1u << i)) != 0)
        {
            ++count;
            last = i;
        }
    }

    return count == 1 ? ko (voiceNames[last]) : ko ("악기 ") + juce::String (count);
}

void showVoicesMenu (Session& session, juce::Component& target)
{
    const auto voices = session.getAutoplayVoices();
    juce::PopupMenu menu;

    menu.addItem (ko ("전부"), true, voices == hvd::allVoices, [&session] { session.setAutoplayVoices (hvd::allVoices); });
    menu.addItem (ko ("발만 (킥 · 하이햇 페달)"), true, voices == hvd::feetVoices, [&session] { session.setAutoplayVoices (hvd::feetVoices); });
    menu.addItem (ko ("손만"), true, voices == hvd::handVoices, [&session] { session.setAutoplayVoices (hvd::handVoices); });
    menu.addSeparator();

    for (int i = 0; i < hvd::numScoreVoices; ++i)
    {
        const auto bit = 1u << i;
        menu.addItem (ko (voiceNames[i]), true, (voices & bit) != 0,
                      [&session, bit] { session.setAutoplayVoices (session.getAutoplayVoices() ^ bit); });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
}

void updatePlayButton (juce::TextButton& button, Session& session)
{
    const auto* score = session.getScores().getCurrent();
    const auto recording = session.isScoreRecording();

    button.setButtonText (session.isScoreAutoplaying() && ! recording ? ko ("멈춤") : ko ("자동연주"));
    button.setEnabled (! recording && score != nullptr && (! score->hasSong() || session.isTrackOfScore()));
}

void setupRecordButton (juce::Component& parent, juce::TextButton& button, std::function<void()> onClick)
{
    ui::setupButton (parent, button, ko ("받아 적기"), std::move (onClick));
    ui::setButtonKind (button, ui::ButtonKind::record);    // 받아 적는 중(켜짐)이면 녹음 중 모양
}

void updateRecordButton (juce::TextButton& button, Session& session)
{
    using Kind = Session::ScoreRecording;

    const auto recording = session.isScoreRecording();
    const auto kind = recording ? session.getScoreRecordingKind() : session.getScoreRecordingTarget();

    button.setButtonText (recording ? ko ("마치기") : ko ("받아 적기"));
    button.setToggleState (recording, juce::dontSendNotification);    // 받아 적는 중이면 빨간 바탕
    button.setEnabled (kind != Kind::none);
    button.setTooltip (kind == Kind::overdub      ? ko ("치는 대로 악보에 더합니다. 한 마디 세고 시작하고, 적힌 음표는 드럼이 쳐 주고, 구간을 돌리면 겹쳐 쌓입니다")
                       : kind == Kind::newForSong ? ko ("곡을 틀고, 마칠 때 친 것으로 이 곡의 새 악보를 만듭니다")
                       : kind == Kind::freehand   ? ko ("곡 없이 받아 적습니다. 메트로놈을 켜 두면 한 마디 세고 그 박에 맞춰 적고, 꺼 두면 친 것에서 박자를 찾습니다")
                                                  : ko ("곡을 열거나 악보 화면에서 새 악보를 만들면 쓸 수 있습니다"));
}

void toggleRecording (Session& session, double fromTick)
{
    if (session.isScoreRecording())
    {
        if (const auto error = session.stopScoreRecording(); error.isNotEmpty())
            ui::showMessage (ko ("악보를 만들지 못했습니다"), error, ui::NoticeKind::warning);

        return;
    }

    if (const auto error = session.startScoreRecording (fromTick); error.isNotEmpty())
        ui::showMessage (ko ("받아 적기를 시작하지 못했습니다"), error, ui::NoticeKind::warning);
}

juce::String recordingText (Session& session)
{
    if (! session.isScoreRecording())
        return {};

    // 카운트인 동안에는 아직 적지 않는다.
    if (session.isCountingIn())
        return ko ("한 마디 세는 중");

    const auto fresh = session.getScoreRecordingKind() == Session::ScoreRecording::newForSong;
    return (fresh ? ko ("새 악보 받아 적는 중") : ko ("받아 적는 중")) + ui::separator() + ui::withCommas (session.getNumRecordedHits()) + ko ("타");
}

} // namespace scorecontrols
