#include "ScorePlayer.h"

#include <algorithm>
#include <cmath>

#include "core/ScorePerform.h"
#include "core/StandardPads.h"

namespace
{

constexpr double lookAheadSeconds = 0.3;    // 실제 시간으로 이만큼 앞의 타격까지 넘겨 둔다
constexpr double jumpSeconds = 0.25;        // 넘겨 둔 자리와 지금 자리가 이보다 더 어긋나면 곡을 옮긴 것으로 본다
constexpr int endlessBars = 64;             // 끝에서 멈추지 않을 때 악보의 끝 너머로 박을 넘겨 둘 마디 수
constexpr double freeLeadInSeconds = 0.1;   // 곡 없이 칠 때 첫 음표 앞에 두는 틈. 첫 음표와 그 꾸밈음도 제때(샘플 자리에) 울리게 미리 넘긴다

} // namespace

ScorePlayer::ScorePlayer (hvd::Engine& engineToUse, hvd::TrackPlayer& trackToFollow, AudioHost& audioToUse)
    : engine (engineToUse),
      track (trackToFollow),
      audio (audioToUse)
{
}

void ScorePlayer::setVoices (hvd::ScoreVoices voicesToPlay)
{
    if (voices != voicesToPlay)
    {
        voices = voicesToPlay;
        eventsStale = true;    // 다음 pump가 넘겨 둔 타격을 지우고 지금 자리부터 다시 넘긴다
    }
}

std::vector<ScorePlayer::Event> ScorePlayer::eventsOf (const hvd::Score& score, const hvd::Kit& kit, hvd::ScoreVoices voices)
{
    std::vector<Event> events;
    const auto& pads = kit.pads;

    const auto padNamed = [&pads] (std::string_view id)
    {
        for (std::size_t i = 0; i < pads.size(); ++i)
            if (pads[i].id == id)
                return static_cast<int> (i);

        return -1;
    };

    // 음표마다 칠 패드: voices에 없는 악기는 빼고, 킷에 그 패드가 없으면 같은 악기 묶음을 대표하는 패드로. 그것도 없으면 뺀다.
    std::vector<int> padOfNote (score.notes.size(), -1);

    for (std::size_t i = 0; i < score.notes.size(); ++i)
    {
        const auto& note = score.notes[i];

        if (hvd::ScoreVoice voice; hvd::scoreVoiceOfPad (note.pad, voice) && (voices & hvd::voiceBit (voice)) == 0)
            continue;

        auto pad = padNamed (note.pad);

        if (hvd::DrumPart part; pad < 0 && hvd::drumPartOfPad (note.pad, part))
            pad = padNamed (hvd::preferredPadOf (part));

        padOfNote[i] = pad;
    }

    // 타격은 hvd::strokesOf가 정한다 (꾸밈음, 더블·롤, 악센트, 크레센도). 시각 순으로 온다.
    for (const auto& stroke : hvd::strokesOf (score))
        if (const auto pad = padOfNote[static_cast<std::size_t> (stroke.note)]; pad >= 0)
            events.push_back ({ stroke.seconds, static_cast<std::uint16_t> (pad), stroke.velocity });

    std::stable_sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.seconds < b.seconds; });
    return events;
}

void ScorePlayer::rebuildEvents (const Context& context)
{
    events.clear();
    eventsBuilt = true;
    eventsStale = false;
    eventsScoreSerial = context.scoreSerial;
    eventsKitSerial = context.kit != nullptr ? context.kit->serial : 0;
    eventsTrackSeconds = context.trackSeconds;

    if (context.score == nullptr)
        return;

    const auto& score = *context.score;

    if (context.kit != nullptr)
        events = eventsOf (score, *context.kit, voices);

    // 메트로놈의 박: 곡이 이어진 악보는 곡의 처음부터 끝까지 (첫 마디 앞의 박도), 곡 없는 악보는 첫 마디부터 마지막 마디까지.
    // 첫 마디의 한 마디 앞부터 놓는다 (카운트인이 거기서 센다. 평소에는 거기서 시작하지 않으니 울리지 않는다).
    // 끝에서 멈추지 않는 동안(곡 없는 악보에 받아 적기)에는 끝 너머까지 놓는다.
    if (score.tempo.isValid())
    {
        const auto perBar = score.beatsPerBar();
        const auto lastBar = score.secondsOfTick (static_cast<double> (score.barCount()) * score.ticksPerBar());
        const auto barBefore = score.secondsOfTick (-static_cast<double> (score.ticksPerBar()));
        const auto from = score.hasSong() ? std::min (0.0, barBefore) : barBefore;
        const auto beyond = score.secondsOfTick (static_cast<double> (score.barCount() + endlessBars) * score.ticksPerBar());
        const auto to = score.hasSong() ? std::max ({ context.trackSeconds, score.songSeconds, lastBar })
                                        : freeEndless ? beyond : lastBar - 1.0e-6;
        const auto firstBeat = static_cast<std::int64_t> (std::ceil (score.tempo.beatAt (from) - 1.0e-9));
        constexpr std::int64_t mostBeats = 20000;    // 템포가 잘못 적힌 악보에서도 끝이 있게

        for (auto beat = firstBeat; beat < firstBeat + mostBeats; ++beat)
        {
            const auto seconds = score.tempo.secondsAt (static_cast<double> (beat));

            if (seconds > to)
                break;

            const auto inBar = ((beat % perBar) + perBar) % perBar;
            events.push_back ({ seconds, 0, 1.0f, inBar == 0 ? Event::Kind::accentClick : Event::Kind::click });
        }

        std::stable_sort (events.begin(), events.end(), [] (const Event& a, const Event& b) { return a.seconds < b.seconds; });
    }
}

double ScorePlayer::post (double from, double to, double aheadSeconds, double speed, std::uint64_t clock, double sampleRate)
{
    auto next = std::upper_bound (events.begin(), events.end(), from, [] (double value, const Event& event) { return value < event.seconds; });

    for (; next != events.end() && next->seconds <= to; ++next)
    {
        // 음표는 자동연주가 켜져 있을 때, 박은 메트로놈이 켜져 있을 때만 넘긴다. 카운트인의 박은 메트로놈이 꺼져 있어도 넘긴다.
        const auto isNote = next->kind == Event::Kind::note;
        const auto counting = ! isNote && next->seconds >= countInFrom - 1.0e-9 && next->seconds < countInUntil - 1.0e-9;

        if (isNote ? ! enabled : ! (clicks || counting))
            continue;

        const auto wait = aheadSeconds + (next->seconds - from) / speed;

        hvd::EngineCommand command;
        command.time = clock + static_cast<std::uint64_t> (std::llround (std::max (0.0, wait) * sampleRate));

        if (isNote)
        {
            command.type = hvd::EngineCommand::Type::hitAt;
            command.pad = next->pad;
            command.velocity = next->velocity;
            command.origin.source = hvd::HitSource::autoplay;
            command.kitSerial = eventsKitSerial;
        }
        else
        {
            command.type = hvd::EngineCommand::Type::clickAt;
            command.pad = static_cast<std::uint16_t> ((next->kind == Event::Kind::accentClick ? 1 : 0) | (counting ? 2 : 0));
        }

        if (! engine.postFromControl (command))
            return next == events.begin() ? from : std::max (from, std::prev (next)->seconds);    // 큐가 찼다. 다음에 이어서 넘긴다

        numPosted += isNote ? 1 : 0;
    }

    return to;
}

void ScorePlayer::dropPosted()
{
    // 넘겨 둔 타격을 지운다 (울리던 소리는 둔다). 곡을 옮기거나 멈췄을 때 옛 자리의 타격이 울리지 않게 한다.
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::cancelAutoplay;
    engine.postFromControl (command);
}

void ScorePlayer::stopFollowing()
{
    if (following)
    {
        dropPosted();
        following = false;
    }
}

void ScorePlayer::pump (const Context& context)
{
    const auto kitSerial = context.kit != nullptr ? context.kit->serial : 0u;

    const auto flags = (enabled ? 1 : 0) | (clicks ? 2 : 0);
    const auto stale = ! eventsBuilt || eventsStale || eventsScoreSerial != context.scoreSerial || eventsKitSerial != kitSerial
                    || (context.followsTrack && eventsTrackSeconds != context.trackSeconds);

    if (stale)
        rebuildEvents (context);

    if (stale || flags != postedFlags)
    {
        // 악보나 킷이 바뀌었거나, 자동연주나 메트로놈을 켜고 껐다. 넘겨 둔 것은 옛것이므로 지우고 지금 자리부터 다시 넘긴다.
        stopFollowing();

        if (freeRunning && freeStartSeconds > -1.0e8)
        {
            dropPosted();
            postedUntil = -1.0e9;    // runFree가 지금 자리로 맞춘다
        }
    }

    postedFlags = flags;

    if (freeRunning)
        runFree (context);
    else
        follow (context);
}

void ScorePlayer::follow (const Context& context)
{
    const auto sync = audio.getTrackSync();

    // 넘길 것이 없거나(자동연주도 메트로놈도 꺼짐), 곡이 멈췄거나, 옮기라는 요청이 아직 소리에 닿지 않았으면
    // (그 전의 자리는 옛 자리다) 넘겨 둔 것을 지우고 기다린다.
    if (! (enabled || clicks) || context.score == nullptr || ! context.followsTrack || ! sync.active || ! track.isPlaying()
        || ! sync.reflects (track.getRequestSerial()))
    {
        stopFollowing();
        return;
    }

    const auto clock = engine.getClock();
    const auto sampleRate = engine.getSampleRate();
    const auto speed = static_cast<double> (std::clamp (sync.speed, 0.25f, 4.0f));
    const auto now = sync.positionAt (clock, sampleRate);    // 지금 장치로 나가는 곡의 자리
    const auto reach = lookAheadSeconds * speed;             // 곡의 시간으로 이만큼 앞까지 넘긴다

    const auto loopStart = track.getLoopStart(), loopEnd = track.getLoopEnd();
    const auto looping = track.isLoopEnabled() && loopEnd > loopStart + 0.05;

    if (following)
    {
        // 지금 자리에서 넘겨 둔 데까지의 거리 (곡의 시간). 이음매 너머까지 넘겨 뒀고 아직 돌지 않았으면 이음매를 거쳐 잰다.
        const auto beforeSeam = wrapPosted && now > postedUntil + 1.0e-6;
        const auto ahead = beforeSeam ? (loopEnd - now) + (postedUntil - loopStart) : postedUntil - now;

        if (wrapPosted && ! beforeSeam)
            wrapPosted = false;    // 이음매를 돌았다

        // 넘겨 둔 자리가 지금보다 뒤이거나 너무 앞이면 곡을 옮긴 것이다 (또는 화면이 오래 멈췄다). 지금 자리에서 다시 시작한다.
        if (ahead < -0.05 || ahead > reach + jumpSeconds || (beforeSeam && (! looping || now > loopEnd + 0.05)))
            stopFollowing();
    }

    if (! following)
    {
        following = true;
        wrapPosted = false;
        postedUntil = now;
    }

    // 넘겨 둔 데부터 reach 앞까지 넘긴다. 구간 반복의 끝을 넘으면 처음으로 이어서 넘긴다.
    const auto beforeSeam = wrapPosted && now > postedUntil + 1.0e-6;
    auto ahead = beforeSeam ? (loopEnd - now) + (postedUntil - loopStart) : postedUntil - now;
    auto remaining = reach - ahead;

    // 구간의 끝에 놓인 음표는 치지 않는다: 그 순간 곡은 구간의 처음으로 가고, 거기의 음표(첫 박)를 친다.
    const auto seam = loopEnd - 1.0e-6;

    while (remaining > 1.0e-6)
    {
        const auto canWrap = looping && ! wrapPosted && postedUntil <= seam && now <= loopEnd;
        const auto to = canWrap ? std::min (postedUntil + remaining, seam) : postedUntil + remaining;
        const auto reached = post (postedUntil, to, ahead / speed, speed, clock, sampleRate);
        const auto advanced = reached - postedUntil;

        ahead += advanced;
        remaining -= advanced;
        postedUntil = reached;

        if (reached < to)
            break;    // 큐가 찼다

        if (canWrap && to >= seam && remaining > 1.0e-6)
        {
            // 이음매: 끝 바로 다음은 구간의 처음이다. 처음 자리의 음표도 넘기도록 조금 앞에서 잇는다.
            postedUntil = loopStart - 1.0e-6;
            wrapPosted = true;
            continue;
        }

        break;
    }
}

void ScorePlayer::startFree (double fromTick, double speed)
{
    freeRunning = true;
    ++freeRun;
    freeSpeed = std::clamp (speed, 0.25, 4.0);
    freeStartClock = engine.getClock();
    freeStartSeconds = -1.0e9;    // runFree가 악보를 받아 정한다
    postedUntil = fromTick;       // 그때까지는 틱을 담아 둔다
    following = false;
}

void ScorePlayer::setFreeEndless (bool shouldGoOn)
{
    if (freeEndless != shouldGoOn)
    {
        freeEndless = shouldGoOn;
        eventsStale = true;    // 박을 놓는 범위가 달라진다
    }
}

void ScorePlayer::stopFree()
{
    if (! freeRunning)
        return;

    freeRunning = false;
    dropPosted();
}

double ScorePlayer::freeLinearAt (std::uint64_t clock) const
{
    return freeStartSeconds + (engine.secondsAt (clock) - engine.secondsAt (freeStartClock)) * freeSpeed;
}

double ScorePlayer::freePosition (double linear) const
{
    if (! freeLooping || linear < freeLoopEnd)
        return linear;

    return freeLoopStart + std::fmod (linear - freeLoopStart, freeLoopEnd - freeLoopStart);
}

void ScorePlayer::setFreeLoop (double startSeconds, double endSeconds)
{
    const auto on = endSeconds > startSeconds + 0.05;

    if (on == freeLooping && (! on || (startSeconds == freeLoopStart && endSeconds == freeLoopEnd)))
        return;

    // 치는 중이면 지금 자리(접은 자리)에서 이어 간다: 곧게 세는 자리를 거기서 다시 시작하고, 넘겨 둔 것은 지운다.
    if (freeRunning && freeStartSeconds > -1.0e8)
    {
        const auto clock = engine.getClock();
        freeStartSeconds = freePosition (freeLinearAt (clock));
        freeStartClock = clock;
        dropPosted();
        postedUntil = -1.0e9;    // runFree가 지금 자리로 맞춘다
    }

    freeLooping = on;
    freeLoopStart = startSeconds;
    freeLoopEnd = endSeconds;
}

double ScorePlayer::getFreeTick (const hvd::Score& score) const
{
    if (! freeRunning || freeStartSeconds < -1.0e8)
        return 0.0;

    return score.tickOfSeconds (freePosition (freeLinearAt (engine.getClock())));
}

bool ScorePlayer::freeSecondsAt (std::uint64_t clock, double& seconds) const
{
    if (! freeRunning || freeStartSeconds < -1.0e8)
        return false;

    seconds = freePosition (freeLinearAt (clock));
    return true;
}

std::uint64_t ScorePlayer::freePassAt (std::uint64_t clock) const
{
    auto lap = 0.0;

    if (const auto linear = freeLinearAt (clock); freeLooping && freeStartSeconds > -1.0e8 && linear >= freeLoopEnd)
        lap = std::floor ((linear - freeLoopStart) / (freeLoopEnd - freeLoopStart));

    return (static_cast<std::uint64_t> (freeRun) << 24) | static_cast<std::uint64_t> (std::min (lap, 16777215.0));
}

void ScorePlayer::runFree (const Context& context)
{
    if (context.score == nullptr)
    {
        freeRunning = false;
        return;
    }

    const auto clock = engine.getClock();
    const auto sampleRate = engine.getSampleRate();

    if (freeStartSeconds < -1.0e8)
    {
        // 처음: 시작 틱을 악보의 시각으로 바꾸고, 그 조금 앞에서 시작한다 (그 자리의 음표와 플램의 꾸밈음도 넘긴다).
        freeStartSeconds = context.score->secondsOfTick (postedUntil) - freeLeadInSeconds;
        freeStartClock = clock;
        postedUntil = freeStartSeconds;
    }

    // 자리는 구간을 돌아도 접지 않고 곧게 센다. 넘길 때만 바퀴마다 악보의 시각으로 접는다.
    const auto now = freeLinearAt (clock);

    if (postedUntil < -1.0e8)
        postedUntil = now;    // 듣는 중에 악보가 바뀌었다: 지금 자리부터 다시 넘긴다

    if (enabled || clicks)
    {
        const auto to = now + lookAheadSeconds * freeSpeed;
        const auto loopLength = freeLoopEnd - freeLoopStart;

        while (postedUntil < to - 1.0e-9)
        {
            // 이 토막이 몇 번째 바퀴인지와 어디까지인지: 구간 반복이면 구간의 끝에서 끊고, 다음 토막은 구간의 처음부터다.
            auto offset = 0.0;         // 곧게 센 자리에서 이만큼 빼면 악보의 시각이다
            auto segmentEnd = to;
            auto lapStart = false;

            if (freeLooping)
            {
                if (postedUntil >= freeLoopEnd - 1.0e-9)
                {
                    offset = std::floor ((postedUntil - freeLoopStart + 1.0e-9) / loopLength) * loopLength;
                    lapStart = std::abs (postedUntil - offset - freeLoopStart) < 1.0e-6;
                }

                segmentEnd = std::min (to, freeLoopEnd + offset);
            }

            // 바퀴의 처음이면 그 자리의 음표도 넘기도록 조금 앞에서 잇는다. 구간의 끝에 놓인 음표는 치지 않는다.
            const auto from = postedUntil - offset - (lapStart ? 1.0e-6 : 0.0);
            const auto until = freeLooping ? std::min (segmentEnd - offset, freeLoopEnd - 1.0e-6) : segmentEnd - offset;
            const auto reached = until > from ? post (from, until, (postedUntil - now) / freeSpeed, freeSpeed, clock, sampleRate) : until;

            if (reached < until - 1.0e-12)
            {
                postedUntil = std::max (postedUntil, reached + offset);    // 큐가 찼다. 다음에 이어서 넘긴다
                break;
            }

            postedUntil = segmentEnd;
        }
    }
    else
    {
        postedUntil = now;    // 꺼 둔 동안 지나간 음표는 켰을 때 몰아서 치지 않는다 (넘겨 둔 것은 pump가 지웠다)
    }

    // 마지막 마디의 끝을 지나면 멈춘다.
    const auto end = context.score->secondsOfTick (static_cast<double> (context.score->barCount()) * context.score->ticksPerBar());

    if (! freeLooping && ! freeEndless && now > end + 0.25)
        freeRunning = false;
}
