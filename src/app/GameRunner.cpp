#include "GameRunner.h"

#include <algorithm>
#include <utility>

#include "Text.h"
#include "core/StandardPads.h"

namespace
{

constexpr double leadInSeconds = 3.0;         // 첫 노트가 내려올 시간을 주려고 곡 앞에 두는 준비 시간
constexpr double inputDelaySeconds = 0.004;   // 키를 누른 뒤 엔진이 타격을 내기까지 걸리는 평균 시간
constexpr double tailSeconds = 3.0;           // 마지막 노트 뒤에 더 틀어 두는 시간
constexpr double fadeSeconds = 1.5;
constexpr double autoplayLookAhead = 0.3;
constexpr double autoplayLateAllowance = 0.03;   // 이만큼 지난 시범 노트는 바로 친다 (계속할 때 반주가 소리를 줄이며 지나간 자리)
constexpr double missGraceSeconds = 0.012;       // 놓침은 이만큼 더 기다려 정한다. 그사이 친 타격이 아직 넘어오지 않았을 수 있다

} // namespace

GameRunner::GameRunner (Session& sessionToUse)
    : session (sessionToUse)
{
    lanePads.fill (-1);
    refreshPads();
}

GameRunner::~GameRunner()
{
    stop();
}

void GameRunner::refreshPads()
{
    padLanes.clear();
    lanePads.fill (-1);
    openHatPad = -1;

    const auto* kit = session.getKit();

    if (kit == nullptr)
        return;

    for (std::size_t i = 0; i < kit->pads.size(); ++i)
    {
        const auto& pad = kit->pads[i];
        auto lane = hvd::Lane::snare;
        auto known = false;

        // 킷 파일의 패드에 "lane"을 적어 두면 그것을 따른다.
        if (const auto custom = session.getKitDocument().getPadProperty (juce::String (pad.id), "lane").toString(); custom.isNotEmpty())
            known = hvd::laneFromName (custom.toStdString(), lane);

        if (! known)
            known = hvd::laneForPadId (pad.id, lane);

        padLanes.push_back (known ? static_cast<int> (lane) : -1);

        if (! known || pad.layers.empty())
            continue;

        auto& chosen = lanePads[static_cast<std::size_t> (lane)];

        if (chosen < 0 || pad.id == hvd::preferredPadOf (lane))
            chosen = static_cast<int> (i);

        if (pad.id == "hihat_open")
            openHatPad = static_cast<int> (i);
    }
}

int GameRunner::laneOfPad (int pad) const noexcept
{
    return pad >= 0 && pad < static_cast<int> (padLanes.size()) ? padLanes[static_cast<std::size_t> (pad)] : -1;
}

juce::String GameRunner::start (const juce::File& audio, Setup newSetup)
{
    stop();

    if (newSetup.notes.empty())
        return ko ("칠 노트가 없습니다");

    setup = std::move (newSetup);
    setup.speed = juce::jlimit (0.5, 1.0, setup.speed);
    usingTrack = audio != juce::File();

    auto& track = session.getTrack();

    if (usingTrack)
    {
        // 판 전의 반주를 적어 둔다. 다시 하기처럼 앞 판의 곡이 열린 채 시작하면 처음 판 전에 적은 것을 그대로 둔다.
        const TrackBefore before { true, session.getTrackFile(), track.getPosition(), track.getLoopStart(), track.getLoopEnd(),
                                   track.isLoopEnabled(), track.getSpeed() };
        const auto keepBefore = trackBefore.kept && audioFile != juce::File() && before.file == audioFile;

        if (session.getTrackFile() != audio)
            if (const auto error = session.loadTrack (audio); error.isNotEmpty())
                return error;

        if (! keepBefore)
            trackBefore = before;

        audioFile = audio;
        track.setPlaying (false);
        track.setLoop (0.0, 0.0, false);
        track.setSpeed (static_cast<float> (setup.speed));
        track.seekWithLeadIn (-leadInSeconds * setup.speed);
        track.setPlaying (true);
        trackRequest = track.getRequestSerial();
    }
    else
    {
        startClock = session.getEngine().getClock();
        pausedSeconds = 0.0;
    }

    refreshPads();

    const auto status = session.getAudio().getStatus();
    latency = status.sampleRate > 0.0 ? static_cast<double> (status.outputLatency) / status.sampleRate : 0.0;

    // 노트는 판정 쪽이 시간순으로 정렬해 한 벌만 갖는다. 끝 시각과 시범 연주도 그것을 본다.
    game.start (std::move (setup.notes), setup.windows, setup.speed, setup.relaxedLanes);
    setup.notes = {};

    const auto& notes = game.getNotes();
    const auto lastNote = notes.empty() ? 0.0 : notes.back().seconds;
    endSeconds = setup.duration > 0.0 ? std::min (setup.duration, lastNote + tailSeconds) : lastNote + tailSeconds;

    feedback.clear();
    assisted = setup.autoplay;
    nextAutoNote = 0;
    trackStarted = false;
    songSeconds = -leadInSeconds * setup.speed;
    savedTrackGain = -1.0f;
    state = State::playing;

    session.onHit = [this] (const hvd::HitEvent& event) { handleHit (event); };

    // 연주 로그: 무엇을 어떤 설정으로 시작했는지. 타격마다의 곡 위치는 Session이 적는다.
    session.writeLogPlay (session.beginLogLine ("game").text ("state", "start")
                                                       .text ("song", setup.song.getFullPathName())
                                                       .text ("audio", audio.getFullPathName())
                                                       .integer ("level", setup.level)
                                                       .number ("speed", setup.speed, 3)
                                                       .flag ("auto", setup.autoplay)
                                                       .integer ("notes", static_cast<juce::int64> (notes.size()))
                                                       .number ("offsetMs", setup.offsetMs, 1)
                                                       .number ("leadIn", leadInSeconds, 2));
    return {};
}

void GameRunner::logResult (const char* stateName)
{
    session.writeLogNote (session.beginLogLine ("game").text ("state", stateName)
                                                       .number ("song", songSeconds, 3)
                                                       .integer ("score", game.getScore())
                                                       .number ("accuracy", game.getAccuracy(), 4)
                                                       .integer ("perfect", game.getCount (hvd::Judgement::perfect))
                                                       .integer ("great", game.getCount (hvd::Judgement::great))
                                                       .integer ("good", game.getCount (hvd::Judgement::good))
                                                       .integer ("miss", game.getCount (hvd::Judgement::miss))
                                                       .integer ("maxCombo", game.getMaxCombo())
                                                       .flag ("assisted", assisted));
}

void GameRunner::releaseTrack()
{
    // 타격을 그만 받고, 곡을 멈추고, 판이 바꾼 속도와 음량(끝에서 줄인 것)을 되돌린다.
    session.onHit = nullptr;

    if (usingTrack)
    {
        session.getTrack().setPlaying (false);
        session.getTrack().setSpeed (1.0f);

        if (savedTrackGain >= 0.0f)
            session.getTrack().setGain (savedTrackGain);
    }

    savedTrackGain = -1.0f;
}

void GameRunner::stop()
{
    if (state == State::idle)
        return;

    releaseTrack();

    if (setup.autoplay)
        session.allSoundOff();    // 엔진에 미리 넘겨 둔 시범 타격을 지운다 (끝까지 간 판은 남은 것이 없다)

    if (state != State::finished)
        logResult ("stop");       // 끝까지 간 판은 finish()에서 이미 적었다

    state = State::idle;
}

void GameRunner::stopAndRestoreTrack()
{
    stop();

    if (! std::exchange (trackBefore.kept, false))
        return;

    // 판 사이 다른 곡을 열었으면 그것을 그대로 둔다.
    if (audioFile == juce::File() || session.getTrackFile() != audioFile)
        return;

    if (trackBefore.file == juce::File())
    {
        session.unloadTrack();
        return;
    }

    // 판 전의 곡을 다시 읽지 못하면(옮기거나 지웠으면) 이 판의 곡을 그대로 둔다.
    if (trackBefore.file != audioFile && session.loadTrack (trackBefore.file).isNotEmpty())
        return;

    auto& track = session.getTrack();
    track.setSpeed (trackBefore.speed);
    track.setLoop (trackBefore.loopStart, trackBefore.loopEnd, trackBefore.loopOn);
    track.seek (trackBefore.position);
}

void GameRunner::finish()
{
    releaseTrack();
    game.advance (1.0e9);    // 남은 노트는 놓친 것으로 친다
    state = State::finished;
    logResult ("finish");
}

void GameRunner::setPaused (bool shouldPause)
{
    if (shouldPause && state == State::playing)
    {
        state = State::paused;
        pauseClock = session.getEngine().getClock();

        // 장치로 나가던 곡 위치. 반주가 아직 요청을 받지 않았으면 마지막으로 본 위치.
        pausedAt = songSeconds + latency * setup.speed;
        renderedSecondsAt (pauseClock, pausedAt);

        // 시범 연주가 미리 넘겨 둔 타격(0.3초 앞까지)은 아래에서 지운다. 아직 울리지 않은 노트부터 다시 걸게 되돌린다.
        if (setup.autoplay)
            nextAutoNote = std::min (nextAutoNote, firstNoteFrom (pausedAt));

        if (usingTrack)
        {
            session.getTrack().setPlaying (false);
            trackRequest = session.getTrack().getRequestSerial();
        }

        if (setup.autoplay)
            session.allSoundOff();

        session.writeLogNote (session.beginLogLine ("game").text ("state", "pause").number ("song", songSeconds, 3));
    }
    else if (! shouldPause && state == State::paused)
    {
        if (usingTrack && session.getTrackFile() != audioFile)
        {
            // 멈춘 사이 다른 곡을 열었으면 이 판의 곡을 다시 연다. 못 열면(파일이 없어졌으면) 판을 그만둔다.
            if (session.loadTrack (audioFile).isNotEmpty())
            {
                stop();
                return;
            }
        }

        state = State::playing;
        session.writeLogNote (session.beginLogLine ("game").text ("state", "resume").number ("song", songSeconds, 3));

        if (usingTrack)
        {
            auto& track = session.getTrack();

            // 멈춘 사이 다른 화면에서 반주를 틀거나 옮기거나 속도·구간을 바꿨으면, 이 판의 속도로 멈춘 자리에 다시 놓는다.
            // 그대로 이으면 판정이 옮겨진 자리로 건너뛴다.
            if (track.getRequestSerial() != trackRequest || track.getSpeed() != static_cast<float> (setup.speed) || track.isLoopEnabled())
            {
                track.setLoop (0.0, 0.0, false);
                track.setSpeed (static_cast<float> (setup.speed));
                track.seekWithLeadIn (pausedAt);
            }

            track.setPlaying (true);
            trackRequest = track.getRequestSerial();
        }
        else
            pausedSeconds += session.getEngine().secondsAt (session.getEngine().getClock()) - session.getEngine().secondsAt (pauseClock);
    }
}

void GameRunner::setAutoplay (bool shouldAutoplay)
{
    if ((state != State::playing && state != State::paused) || setup.autoplay == shouldAutoplay)
        return;

    setup.autoplay = shouldAutoplay;
    session.writeLogNote (session.beginLogLine ("game").text ("state", "auto").flag ("on", shouldAutoplay)
                                                       .number ("song", songSeconds, 3));

    if (shouldAutoplay)
    {
        assisted = true;

        // 지금 위치 다음의 노트부터 대신 친다. 반주가 아직 요청을 받지 않았으면 마지막으로 본 위치에서.
        auto now = songSeconds + latency * setup.speed;
        renderedSecondsAt (session.getEngine().getClock(), now);
        nextAutoNote = firstNoteFrom (now + 0.02);
    }

    // 끌 때는 이미 엔진에 넘겨 둔 타격(0.3초 안쪽)까지만 울리고 멈춘다.
}

bool GameRunner::renderedSecondsAt (std::uint64_t clock, double& seconds) const noexcept
{
    const auto sampleRate = session.getEngine().getSampleRate();

    if (usingTrack)
    {
        // 시작·계속을 건 직후에는 오디오 스레드가 아직 한 조각도 내지 않았을 수 있다. 그때의 값은 그만두거나
        // 멈춘 옛 자리라, 그것으로 판정하면 그 앞의 노트가 모두 놓친 것이 되거나 판이 바로 끝난다.
        const auto sync = session.getAudio().getTrackSync();

        if (! sync.reflects (trackRequest))
            return false;

        seconds = sync.positionAt (clock, sampleRate);
        return true;
    }

    const auto& engine = session.getEngine();
    const auto elapsed = engine.secondsAt (clock) - engine.secondsAt (startClock) - pausedSeconds;
    seconds = (elapsed - leadInSeconds) * setup.speed;
    return true;
}

double GameRunner::humanCompensation() const noexcept
{
    return (latency + inputDelaySeconds + setup.offsetMs / 1000.0) * setup.speed;
}

std::size_t GameRunner::firstNoteFrom (double seconds) const noexcept
{
    const auto& notes = game.getNotes();
    const auto found = std::lower_bound (notes.begin(), notes.end(), seconds,
                                         [] (const hvd::ChartNote& note, double at) { return note.seconds < at; });
    return static_cast<std::size_t> (found - notes.begin());
}

void GameRunner::handleHit (const hvd::HitEvent& event)
{
    if (state != State::playing)
        return;

    const auto laneIndex = laneOfPad (event.pad);

    if (laneIndex < 0)
        return;

    const auto lane = static_cast<hvd::Lane> (laneIndex);
    hvd::RhythmGame::HitResult result;

    // 치는 사람은 "들리는" 곡에 맞춰 친다. 들리는 소리는 출력 지연만큼 전에 만든 것이므로 그만큼을 뺀다.
    // 시범 연주가 친 것은 엔진이 정확한 시각에 냈으므로 보정하지 않는다 (오토 모드인지가 아니라 누가 쳤는지로 정한다).
    // 반주가 아직 시작·계속을 받지 않았으면 그 전(판을 시작하기 전, 멈춘 동안)의 타격이라 판정하지 않는다.
    if (auto seconds = 0.0; renderedSecondsAt (event.time, seconds))
    {
        const auto byAutoplay = event.origin.source == hvd::HitSource::autoplay;
        result = game.hit (lane, seconds - (byAutoplay ? 0.0 : humanCompensation()));
    }

    Feedback item;
    item.judgement = result.judgement;
    item.lane = result.note >= 0 ? game.getNotes()[static_cast<std::size_t> (result.note)].lane : lane;
    item.offsetMs = static_cast<float> (result.offsetSeconds * 1000.0);
    item.velocity = event.velocity;
    feedback.push_back (item);
}

void GameRunner::pumpAutoplay()
{
    auto& engine = session.getEngine();
    const auto sampleRate = engine.getSampleRate();
    const auto clock = engine.getClock();
    auto now = 0.0;

    if (! renderedSecondsAt (clock, now))
        return;

    const auto& notes = game.getNotes();

    while (nextAutoNote < notes.size())
    {
        const auto& note = notes[nextAutoNote];

        if (note.seconds > now + autoplayLookAhead * setup.speed)
            break;

        auto pad = lanePads[static_cast<std::size_t> (note.lane)];

        if (note.lane == hvd::Lane::hihat && (note.flags & hvd::ChartNote::openHat) != 0 && openHatPad >= 0)
            pad = openHatPad;

        // 조금 지난 노트는 바로 치고, 많이 지난 것(화면이 오래 멈춤)은 건너뛴다.
        if (pad >= 0 && note.seconds >= now - autoplayLateAllowance * setup.speed)
        {
            hvd::EngineCommand command;
            command.type = hvd::EngineCommand::Type::hitAt;
            command.pad = static_cast<std::uint16_t> (pad);
            command.velocity = juce::jlimit (0.2f, 1.0f, note.velocity);
            command.time = clock + static_cast<std::uint64_t> (std::llround (std::max (0.0, note.seconds - now) / setup.speed * sampleRate));
            command.origin.source = hvd::HitSource::autoplay;

            if (! engine.postFromControl (command))
                break;    // 큐가 꽉 찼으면 다음 번에 이어서 보낸다
        }

        ++nextAutoNote;
    }
}

void GameRunner::tick()
{
    tickAt (session.getEngine().getClock());
}

void GameRunner::tickAt (std::uint64_t clock)
{
    if (state != State::playing)
        return;

    auto rendered = 0.0;

    if (! renderedSecondsAt (clock, rendered))
        return;    // 반주가 시작·계속을 받을 때까지 기다린다 (길어야 오디오 한 조각)

    songSeconds = rendered - latency * setup.speed;

    if (usingTrack)
    {
        const auto sync = session.getAudio().getTrackSync();
        trackStarted = trackStarted || sync.active;

        // 곡이 끝까지 가서 재생기가 스스로 멈췄으면 끝낸다.
        if (trackStarted && ! sync.active)
        {
            finish();
            return;
        }
    }

    if (setup.autoplay)
        pumpAutoplay();

    // 놓침은 타격과 같은 기준(사람의 타격이면 판정 보정까지 뺀 곡 시각)으로 정한다. 들리는 위치로 정하면 보정을
    // 늦게 둔 만큼 늦은 쪽 판정 구간이 줄어든다. 오토 모드 중에는 시범 타격의 기준을 따른다.
    const auto judgeSeconds = rendered - (setup.autoplay ? 0.0 : humanCompensation()) - missGraceSeconds * setup.speed;

    for (auto missed = game.advance (judgeSeconds); missed > 0; --missed)
    {
        Feedback item;
        item.judgement = hvd::Judgement::miss;
        feedback.push_back (item);
    }

    // 마지막 노트가 지나가면 곡 소리를 서서히 줄이고 끝낸다.
    const auto remaining = (endSeconds - songSeconds) / setup.speed;

    if (usingTrack && remaining < fadeSeconds)
    {
        auto& track = session.getTrack();

        if (savedTrackGain < 0.0f)
            savedTrackGain = track.getGain();

        track.setGain (savedTrackGain * static_cast<float> (juce::jlimit (0.0, 1.0, remaining / fadeSeconds)));
    }

    // 마지막 노트의 판정이 끝난 뒤에 끝낸다 (끝 시각이 마지막 노트에 붙은 곡에서 늦은 쪽 판정 구간이 잘리지 않게).
    if (remaining <= 0.0 && game.isFinished())
        finish();
}

std::vector<GameRunner::Feedback> GameRunner::takeFeedback()
{
    std::vector<Feedback> items;
    items.swap (feedback);
    return items;
}
