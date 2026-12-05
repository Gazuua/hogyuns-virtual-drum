#include "ScorePlayer.h"

#include <algorithm>
#include <cmath>

#include "core/StandardPads.h"

namespace
{

constexpr double lookAheadSeconds = 0.3;    // 실제 시간으로 이만큼 앞의 타격까지 넘겨 둔다
constexpr double jumpSeconds = 0.25;        // 넘겨 둔 자리와 지금 자리가 이보다 더 어긋나면 곡을 옮긴 것으로 본다
constexpr double freeLeadInSeconds = 0.1;   // 곡 없이 칠 때 첫 음표 앞에 두는 틈. 첫 음표도 제때(샘플 자리에) 울리게 미리 넘긴다
constexpr double flamGraceSeconds = 0.03;   // 플램 표시가 붙은 음표의 꾸밈음: 이만큼 앞에
constexpr float flamGraceScale = 0.4f;      // 이 세기로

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

    for (const auto& note : score.notes)
    {
        hvd::DrumPart part;
        const auto hasPart = hvd::drumPartOfPad (note.pad, part);

        if (hvd::ScoreVoice voice; hvd::scoreVoiceOfPad (note.pad, voice) && (voices & hvd::voiceBit (voice)) == 0)
            continue;

        // 킷에 그 패드가 없으면 같은 악기 묶음을 대표하는 패드로 친다. 그것도 없으면 건너뛴다.
        auto pad = padNamed (note.pad);

        if (pad < 0 && hasPart)
            pad = padNamed (hvd::preferredPadOf (part));

        if (pad < 0)
            continue;

        const auto seconds = score.secondsOfTick (static_cast<double> (note.tick));
        events.push_back ({ seconds, static_cast<std::uint16_t> (pad), note.velocity });

        if ((note.flags & hvd::ScoreNote::flam) != 0)
            events.push_back ({ seconds - flamGraceSeconds, static_cast<std::uint16_t> (pad), note.velocity * flamGraceScale });

        for (const auto& extra : note.extras)
            events.push_back ({ seconds + static_cast<double> (extra.afterMs) / 1000.0, static_cast<std::uint16_t> (pad), extra.velocity });
    }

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

    if (context.score != nullptr && context.kit != nullptr)
        events = eventsOf (*context.score, *context.kit, voices);
}

double ScorePlayer::post (double from, double to, double aheadSeconds, double speed, std::uint64_t clock, double sampleRate)
{
    auto next = std::upper_bound (events.begin(), events.end(), from, [] (double value, const Event& event) { return value < event.seconds; });

    for (; next != events.end() && next->seconds <= to; ++next)
    {
        const auto wait = aheadSeconds + (next->seconds - from) / speed;

        hvd::EngineCommand command;
        command.type = hvd::EngineCommand::Type::hitAt;
        command.pad = next->pad;
        command.velocity = next->velocity;
        command.time = clock + static_cast<std::uint64_t> (std::llround (std::max (0.0, wait) * sampleRate));
        command.origin.source = hvd::HitSource::autoplay;
        command.kitSerial = eventsKitSerial;

        if (! engine.postFromControl (command))
            return next == events.begin() ? from : std::max (from, std::prev (next)->seconds);    // 큐가 찼다. 다음에 이어서 넘긴다

        ++numPosted;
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

    if (! eventsBuilt || eventsStale || eventsScoreSerial != context.scoreSerial || eventsKitSerial != kitSerial)
    {
        // 악보나 킷이 바뀌었다. 넘겨 둔 것은 옛 악보의 것이므로 지우고 지금 자리부터 다시 넘긴다.
        rebuildEvents (context);
        stopFollowing();

        if (freeRunning && freeStartSeconds > -1.0e8)
        {
            dropPosted();
            postedUntil = -1.0e9;    // runFree가 지금 자리로 맞춘다
        }
    }

    if (freeRunning)
        runFree (context);
    else
        follow (context);
}

void ScorePlayer::follow (const Context& context)
{
    const auto sync = audio.getTrackSync();

    // 꺼졌거나, 곡이 멈췄거나, 옮기라는 요청이 아직 소리에 닿지 않았으면(그 전의 자리는 옛 자리다) 넘겨 둔 것을 지우고 기다린다.
    if (! enabled || context.score == nullptr || ! context.followsTrack || ! sync.active || ! track.isPlaying()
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

void ScorePlayer::stopFree()
{
    if (! freeRunning)
        return;

    freeRunning = false;
    dropPosted();
}

double ScorePlayer::getFreeTick (const hvd::Score& score) const
{
    if (! freeRunning || freeStartSeconds < -1.0e8)
        return 0.0;

    const auto elapsed = engine.secondsAt (engine.getClock()) - engine.secondsAt (freeStartClock);
    return score.tickOfSeconds (freeStartSeconds + elapsed * freeSpeed);
}

bool ScorePlayer::freeSecondsAt (std::uint64_t clock, double& seconds) const
{
    if (! freeRunning || freeStartSeconds < -1.0e8)
        return false;

    seconds = freeStartSeconds + (engine.secondsAt (clock) - engine.secondsAt (freeStartClock)) * freeSpeed;
    return true;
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

    const auto now = freeStartSeconds + (engine.secondsAt (clock) - engine.secondsAt (freeStartClock)) * freeSpeed;

    if (postedUntil < -1.0e8)
        postedUntil = now;    // 듣는 중에 악보가 바뀌었다: 지금 자리부터 다시 넘긴다

    if (enabled)
    {
        const auto to = now + lookAheadSeconds * freeSpeed;

        if (to > postedUntil)
            postedUntil = post (postedUntil, to, (postedUntil - now) / freeSpeed, freeSpeed, clock, sampleRate);
    }
    else
    {
        if (wasEnabled)
            dropPosted();

        postedUntil = now;    // 꺼 둔 동안 지나간 음표는 켰을 때 몰아서 치지 않는다
    }

    wasEnabled = enabled;

    // 마지막 마디의 끝을 지나면 멈춘다.
    const auto end = context.score->secondsOfTick (static_cast<double> (context.score->barCount()) * context.score->ticksPerBar());

    if (now > end + 0.25)
        freeRunning = false;
}
