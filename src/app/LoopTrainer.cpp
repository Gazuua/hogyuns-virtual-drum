#include "LoopTrainer.h"

#include "BackingLibrary.h"
#include "Format.h"
#include "Text.h"

juce::var LoopTrainer::Settings::toVar() const
{
    auto* object = new juce::DynamicObject();
    object->setProperty ("start", startPercent);
    object->setProperty ("target", targetPercent);
    object->setProperty ("step", stepPercent);
    object->setProperty ("pass", passPercent);
    return juce::var (object);
}

LoopTrainer::Settings LoopTrainer::Settings::fromVar (const juce::var& value)
{
    Settings settings;
    const auto read = [&value] (const char* name, int fallback)
    {
        const auto item = value.getProperty (name, {});
        return item.isInt() || item.isInt64() || item.isDouble() ? static_cast<int> (item) : fallback;
    };

    settings.startPercent = read ("start", settings.startPercent);
    settings.targetPercent = read ("target", settings.targetPercent);
    settings.stepPercent = read ("step", settings.stepPercent);
    settings.passPercent = read ("pass", settings.passPercent);
    return settings;
}

namespace
{
constexpr std::size_t maxSongHits = 4000;    // 박 격자를 찾는 데 쓰는 타격 수의 한도
}

LoopTrainer::LoopTrainer (hvd::TrackPlayer& trackToDrive, const BackingLibrary& backingsToRead)
    : track (trackToDrive),
      backings (backingsToRead)
{
}

void LoopTrainer::setSettings (const Settings& newSettings)
{
    rule.startSpeed = static_cast<float> (newSettings.startPercent) / 100.0f;
    rule.targetSpeed = static_cast<float> (newSettings.targetPercent) / 100.0f;
    rule.step = static_cast<float> (newSettings.stepPercent) / 100.0f;
    rule.passPercent = static_cast<float> (newSettings.passPercent);
    rule.clampSettings();
}

LoopTrainer::Settings LoopTrainer::getSettings() const
{
    Settings settings;
    settings.startPercent = juce::roundToInt (rule.startSpeed * 100.0f);
    settings.targetPercent = juce::roundToInt (rule.targetSpeed * 100.0f);
    settings.stepPercent = juce::roundToInt (rule.step * 100.0f);
    settings.passPercent = juce::roundToInt (rule.passPercent);
    return settings;
}

bool LoopTrainer::start (const juce::File& songFile)
{
    const auto loopStart = track.getLoopStart(), loopEnd = track.getLoopEnd();

    if (songFile == juce::File() || loopEnd <= loopStart)
        return false;

    song = songFile;
    tempoHint = backings.getTempoHint (song);
    timing = {};
    songHits.clear();

    rule.start();
    track.setSpeed (rule.speed);
    track.setLoop (loopStart, loopEnd, true);

    on = true;
    lap = track.getLapCount();
    lapHits.clear();
    lapPlayed = 0;
    return true;
}

void LoopTrainer::stop()
{
    on = false;
    lapHits.clear();
    lapPlayed = 0;
}

void LoopTrainer::addHit (const hvd::HitEvent& event, const hvd::Kit& kit, double songSeconds, std::uint32_t hitLap)
{
    // 사람이 친 것만 센다. 누르고 있어 이어진 타격과 더블·플램의 뒤 타는 엔진이 표시해 준다 (연습 기록과 같은 규칙).
    if (! on || ! track.isPlaying() || event.pad >= kit.pads.size() || ! hvd::isPlayedByHand (event.origin))
        return;

    // 이음매 뒤의 타격이면 앞 바퀴를 먼저 마친다. 앞 바퀴의 늦게 넘어온 타격은 지금 바퀴에 넣는다.
    reachLap (hitLap);

    ++lapPlayed;

    if (hvd::DrumPart part; hvd::drumPartOfPad (kit.pads[event.pad].id, part))
    {
        lapHits.push_back ({ songSeconds, part, track.getSpeed() });

        if (songHits.size() < maxSongHits)
            songHits.push_back ({ songSeconds, part });
    }
}

void LoopTrainer::update (const juce::File& currentSong)
{
    if (! on)
        return;

    // 구간 반복을 끄거나 다른 곡을 열면(리듬 게임 포함) 그만둔다.
    if (currentSong != song || ! track.isLoopEnabled())
    {
        stop();
        return;
    }

    // 속도를 손으로 바꿨으면(반주 화면의 속도 슬라이더) 그 속도에서 이어 간다.
    if (std::abs (track.getSpeed() - rule.speed) > 0.004f)
        rule.noteSpeedChanged (track.getSpeed());
}

void LoopTrainer::reachLap (std::uint32_t laps)
{
    // 여러 바퀴가 한꺼번에 지났으면(화면이 오래 멈춤) 그동안의 타격을 한 바퀴로 마친다.
    if (! on || static_cast<std::int32_t> (laps - lap) <= 0)
        return;

    finishLap();
    lap = laps;
}

void LoopTrainer::finishLap()
{
    auto percent = -1.0f;

    // 박 격자는 켠 뒤로 친 것 전부에서 찾는다. 못 찾으면(아직 적게 쳤거나 고르지 않다) 박자를 재지 않는다.
    if (! lapHits.empty())
    {
        hvd::TempoFitOptions options;
        options.hintBpm = tempoHint;
        timing = hvd::fitTempo (songHits, options);

        if (timing.found)
            if (const auto report = hvd::analysePractice (lapHits, timing.map, timing.division); report.all.count > 0)
                percent = report.all.withinPercent;
    }

    if (rule.finishLap (lapPlayed, percent))
        track.setSpeed (rule.speed);

    lapHits.clear();
    lapPlayed = 0;
}

juce::String LoopTrainer::getStatusText() const
{
    if (! on)
        return {};

    const auto dot = ui::separator();
    auto text = ui::formatPercent (rule.speed * 100.0f);

    if (rule.atTarget())
        return text + dot + ko ("끝 속도");

    if (! timing.found)
        return text + dot + ko ("박자 찾는 중, 두 바퀴마다 올림");

    if (rule.lastPercent >= 0.0f)
        text << dot << ko ("지난 바퀴 ") << ui::formatPercent (rule.lastPercent);

    return text + dot + ui::formatPercent (rule.passPercent) + ko (" 넘으면 올림");
}
