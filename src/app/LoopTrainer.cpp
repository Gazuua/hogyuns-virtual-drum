#include "LoopTrainer.h"

#include "ChartLibrary.h"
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

LoopTrainer::LoopTrainer (hvd::TrackPlayer& trackToDrive, const ChartLibrary& chartsToRead)
    : track (trackToDrive),
      charts (chartsToRead)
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
    hasChart = charts.loadChartForFile (song, chart) && chart.beats.size() >= 8;

    rule.start();
    track.setSpeed (rule.speed);
    track.setLoop (loopStart, loopEnd, true);

    on = true;
    lap = track.getLapCount();
    lapHits.clear();
    lapPlayed = 0;
    lastHits.clear();
    return true;
}

void LoopTrainer::stop()
{
    on = false;
    lapHits.clear();
    lapPlayed = 0;
}

void LoopTrainer::addHit (const hvd::HitEvent& event, const hvd::Kit& kit, double songSeconds, double engineSeconds, std::uint32_t hitLap)
{
    const auto source = event.origin.source;

    if (! on || ! track.isPlaying() || event.pad >= kit.pads.size()
        || (source != hvd::HitSource::key && source != hvd::HitSource::mouse && source != hvd::HitSource::midi))
        return;

    // 이음매 뒤의 타격이면 앞 바퀴를 먼저 마친다. 앞 바퀴의 늦게 넘어온 타격은 지금 바퀴에 넣는다.
    reachLap (hitLap);

    // 같은 키로 같은 패드를 아주 촘촘하게 잇따라 친 것은 누르고 있어서 이어진 타격이다 (연습 기록과 같은 규칙).
    if (lastHits.size() < kit.pads.size())
        lastHits.resize (kit.pads.size());

    auto& last = lastHits[event.pad];
    const auto rolled = source == hvd::HitSource::key && event.origin.key != hvd::invalidKey && event.origin.key == last.key
                        && engineSeconds - last.seconds < hvd::heldRollGapSeconds;
    last = { source == hvd::HitSource::key ? event.origin.key : hvd::invalidKey, engineSeconds };

    if (rolled)
        return;

    ++lapPlayed;

    if (hvd::Lane lane; hasChart && hvd::laneForPadId (kit.pads[event.pad].id, lane))
        lapHits.push_back ({ songSeconds, lane, track.getSpeed() });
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

    if (hasChart && ! lapHits.empty())
    {
        const auto report = hvd::analysePractice (lapHits, chart);

        if (report.all.count > 0)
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

    if (! hasChart)
        return text + dot + ko ("채보 없음, 두 바퀴마다 올림");

    if (rule.lastPercent >= 0.0f)
        text << dot << ko ("지난 바퀴 ") << ui::formatPercent (rule.lastPercent);

    return text + dot + ui::formatPercent (rule.passPercent) + ko (" 넘으면 올림");
}
