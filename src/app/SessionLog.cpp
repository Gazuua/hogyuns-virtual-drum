#include "SessionLog.h"

#include <algorithm>
#include <cmath>

#include "Session.h"
#include "Text.h"

// 줄마다 t(초)와 e(무슨 일인지)가 있다. t는 엔진 시계를 초로 바꾼 값이라 타격끼리는 샘플 단위로 정확하다.
//   hit     타격 하나: pad, v(세기), src(key / mouse / midi / screen / replay / auto), key(누른 키), song(곡 안의 위치),
//           gen(1이면 사람이 누른 때가 아니라 이어서 낸 타격: 반복·롤·패턴의 둘째 타부터, 더블·플램의 뒤 타)
//   down/up 키를 누르고 뗀 것: key
//   beat    메트로놈의 박: n
//   choke   울리던 패드를 멈춘 것(멈춤 키, 오른쪽 단추로 잡은 심벌): pad
//   play / pause / seek / speed    반주의 진행: song, speed. seek에는 from(그대로 갔으면 있었을 자리)과
//           loop(구간 반복이 돌아간 것인지, 2026-12-02부터)
//   start, audio, kit, keymap, tempo, track, game, end    그때의 상황
// song은 그 타격의 소리가 곡의 어느 자리에 놓였는지다 (녹음하면 그 자리에 들린다).
// start의 version 2부터: 파일이 생기기 전에 연 곡과 그 진행도 처음 칠 때 그때의 시각으로 적는다. t가 start보다 앞설 수 있다.
// version 3부터: 이어서 낸 타격에 gen을 적는다. 그 전 로그는 같은 키·패드가 아주 촘촘히 잇따르는 것으로 짐작해야 한다.

namespace
{

/** 반주가 진행 중이면 play, 아니면 pause 줄. 그때의 곡 위치와 속도를 담는다. */
PlayLog::Line stateLine (double at, const AudioHost::TrackSync& state)
{
    return PlayLog::Line (at, state.active ? "play" : "pause").number ("song", state.position, 4).number ("speed", state.speed, 3);
}

} // namespace

SessionLog::SessionLog (const Session& sessionToRead, const hvd::Engine& engineToRead,
                        const hvd::TrackPlayer& trackToRead, const AudioHost& audioToRead)
    : session (sessionToRead), engine (engineToRead), track (trackToRead), audio (audioToRead)
{
}

void SessionLog::start (const juce::File& folder)
{
    playLog.start (folder);
    keysWanted.store (playLog.isActive(), std::memory_order_relaxed);
}

void SessionLog::stop()
{
    keysWanted.store (false, std::memory_order_relaxed);
    writeNote (beginLine ("end"));
    playLog.stop();
}

double SessionLog::logSecondsAt (std::uint64_t clock) const noexcept
{
    const auto rate = logRate > 0.0 ? logRate : 48000.0;
    return logBaseSeconds + static_cast<double> (static_cast<std::int64_t> (clock - logBaseClock)) / rate;
}

PlayLog::Line SessionLog::beginLine (const char* event) const
{
    return PlayLog::Line (logSecondsAt (engine.getClock()), event);
}

void SessionLog::writePlay (const PlayLog::Line& line)
{
    if (! playLog.hasFile())
    {
        if (! playLog.begin())
            return;

        logWholeSituation();
        playLog.writeKept();
    }

    playLog.write (line);
}

void SessionLog::flushIfDue()
{
    if (logPollCount % 60 == 0)
        playLog.flush();
}

void SessionLog::logWholeSituation()
{
    playLog.write (beginLine ("start").integer ("version", 3)
                                      .text ("time", juce::Time::getCurrentTime().toISO8601 (true)));
    logAudio (audio.getStatus());
    logKit();
    logKeymap();
    logTempo();
    loggedBeatCount = engine.getBeatCount();

    // 곡과 그 진행: 파일이 생기기 전에 logTransport()가 간직해 둔 줄. 곡이 없으면 빈 곡 줄.
    // 그 뒤에 바뀐 것은 다음 poll에 적는다.
    if (keptTransport.empty())
        logTrackFile (juce::File(), logSecondsAt (engine.getClock()));

    for (const auto& kept : keptTransport)
        playLog.write (kept.line);

    keptTransport.clear();
}

void SessionLog::logAudio (const AudioHost::Status& status)
{
    loggedAudio = status;

    const auto latencyMs = status.sampleRate > 0.0 ? 1000.0 * status.outputLatency / status.sampleRate : 0.0;

    playLog.write (beginLine ("audio").flag ("open", status.open)
                                      .text ("type", status.typeName)
                                      .text ("device", status.deviceName)
                                      .number ("rate", status.sampleRate, 0)
                                      .integer ("buffer", status.bufferSize)
                                      .number ("latencyMs", latencyMs, 2));
}

void SessionLog::logKit()
{
    if (const auto* kit = session.getKit())
        playLog.write (beginLine ("kit").text ("folder", session.getKitFolderName())
                                        .text ("name", fromUtf8 (kit->name))
                                        .integer ("pads", static_cast<juce::int64> (kit->pads.size())));
}

void SessionLog::logKeymap()
{
    playLog.write (beginLine ("keymap").text ("name", session.getKeymapName()));
}

void SessionLog::logTempo()
{
    loggedTempo = engine.getTempo();
    loggedBeatsPerBar = engine.getBeatsPerBar();
    loggedMetronome = engine.isMetronomeOn();

    playLog.write (beginLine ("tempo").number ("bpm", loggedTempo, 2)
                                      .integer ("beatsPerBar", loggedBeatsPerBar)
                                      .flag ("metronome", loggedMetronome));
}

void SessionLog::logTrackFile (const juce::File& file, double at)
{
    loggedTrackFile = file;
    const auto line = PlayLog::Line (at, "track").text ("file", file.getFullPathName())
                                                 .number ("length", file != juce::File() ? track.getLength() : 0.0, 3);

    if (playLog.hasFile())
    {
        playLog.write (line);
        return;
    }

    // 파일이 생기기 전: 앞 곡의 줄은 이제 필요 없다.
    keptTransport.clear();

    if (file != juce::File())
        keptTransport.push_back ({ line, at, {} });
}

void SessionLog::writeTransport (const PlayLog::Line& line, double at, const AudioHost::TrackSync& state)
{
    if (playLog.hasFile())
    {
        playLog.write (line);
        return;
    }

    keptTransport.push_back ({ line, at, state });

    // 곡을 틀어 둔 채 오래 치지 않으면(반복 구간이 돌 때마다 이동 줄) 곡을 연 줄 다음의 가장 오래된 것부터 버린다.
    // 새로 맨 앞이 된 줄은 그때의 상태를 담은 재생·멈춤 줄로 바꾼다. 이동·속도 줄만으로는 재생 중인지 모른다.
    if (keptTransport.size() > maxKeptTransport)
    {
        keptTransport.erase (keptTransport.begin() + 1);
        auto& oldest = keptTransport[1];
        oldest.line = stateLine (oldest.at, oldest.state);
    }
}

void SessionLog::logSituation()
{
    ++logPollCount;

    if (! playLog.isActive())
        return;

    // 장치의 샘플레이트가 바뀌면 그때부터 새 배율로 센다. 로그의 시각은 이어진다.
    if (const auto rate = engine.getSampleRate(); rate > 0.0 && rate != logRate)
    {
        const auto now = engine.getClock();
        logBaseSeconds = logSecondsAt (now);
        logBaseClock = now;
        logRate = rate;
    }

    // 멈춤(멈춤 키, 오른쪽 단추로 잡은 심벌). 영상을 만들 때 그 자리에서 소리를 멈추는 데 쓴다.
    // 시각은 알아챈 때라 한 프레임쯤 늦다. 파일이 아직 없어도 세어 두어, 나중에 한꺼번에 적히지 않게 한다.
    if (const auto* kit = session.getKit())
    {
        const auto known = loggedChokeCounts.size() == kit->pads.size();
        loggedChokeCounts.resize (kit->pads.size());

        for (std::size_t i = 0; i < loggedChokeCounts.size(); ++i)
        {
            const auto count = engine.getChokeCount (static_cast<int> (i));

            if (known && count != loggedChokeCounts[i] && playLog.hasFile())
                playLog.write (beginLine ("choke").text ("pad", juce::String (kit->pads[i].id)));

            loggedChokeCounts[i] = count;
        }
    }

    if (! playLog.hasFile())
    {
        logTransport();    // 반주의 진행은 간직해 둔다
        return;            // 아직 친 것이 없다. 처음 칠 때 그때의 상황을 통째로 적는다
    }

    // 장치와 템포는 0.5초에 한 번만 살핀다 (템포 슬라이더를 끄는 동안 줄이 쏟아지지 않게).
    if (logPollCount % 30 == 0)
    {
        const auto status = audio.getStatus();

        if (status.open != loggedAudio.open || status.typeName != loggedAudio.typeName || status.deviceName != loggedAudio.deviceName
            || status.sampleRate != loggedAudio.sampleRate || status.bufferSize != loggedAudio.bufferSize
            || status.outputLatency != loggedAudio.outputLatency)
            logAudio (status);

        if (engine.getTempo() != loggedTempo || engine.getBeatsPerBar() != loggedBeatsPerBar)
            logTempo();
    }

    if (engine.isMetronomeOn() != loggedMetronome)
        logTempo();

    // 메트로놈의 박. 타격이 박에서 얼마나 벗어났는지 나중에 잴 수 있게 한다.
    if (auto count = engine.getBeatCount(); count != loggedBeatCount)
    {
        auto time = engine.getLastBeatTime();

        // 읽는 사이에 다음 박이 쳐졌으면 다시 읽는다.
        for (int attempt = 0; attempt < 4 && engine.getBeatCount() != count; ++attempt)
        {
            count = engine.getBeatCount();
            time = engine.getLastBeatTime();
        }

        loggedBeatCount = count;

        if (loggedMetronome)
            playLog.write (PlayLog::Line (logSecondsAt (time), "beat").integer ("n", count));
    }

    logTransport();
}

void SessionLog::logTransport()
{
    // 반주. 곡을 연 것은 그 곡의 진행보다 먼저, 닫은 것은 멈춘 것 다음에 같은 시각으로 적는다.
    // 곡 바꾸기·재생·멈춤·이동을 오디오 스레드가 아직 받지 않았으면 sync는 그 전의 값이다. 다음 poll에 적는다.
    auto sync = audio.getTrackSync();

    if (! sync.reflects (track.getRequestSerial()))
        return;

    const auto trackFile = session.getTrackFile();
    const auto loaded = trackFile != juce::File();
    const auto trackChanged = trackFile != loggedTrackFile;
    sync.active = sync.active && loaded;    // 곡을 닫은 직후에는 오디오 쪽의 값이 닫기 전 그대로일 수 있다

    const auto at = logSecondsAt (sync.clock);

    if (trackChanged && loaded)
        logTrackFile (trackFile, at);

    if (sync.active != loggedSync.active || (trackChanged && sync.active))
    {
        writeTransport (stateLine (at, sync), at, sync);
    }
    else if (sync.active)
    {
        const auto expected = loggedSync.positionAt (sync.clock, engine.getSampleRate());

        if (std::abs (sync.speed - loggedSync.speed) > 1.0e-4f)
            writeTransport (PlayLog::Line (at, "speed").number ("song", sync.position, 4).number ("speed", sync.speed, 3), at, sync);
        else if (std::abs (sync.position - expected) > 0.03)
        {
            // 구간 반복이 돌아간 것인지 함께 적는다. 연습 기록은 사람이 되감은 것만 새 연주로 나눈다.
            const auto looped = track.isLoopEnabled()
                             && hvd::TrackPlayer::isLoopReturn (expected, sync.position, track.getLoopStart(),
                                                                std::min (track.getLoopEnd(), track.getLength()));
            writeTransport (PlayLog::Line (at, "seek").number ("song", sync.position, 4).number ("from", expected, 4).flag ("loop", looped), at, sync);
        }
    }
    else if (loaded && ! trackChanged && std::abs (sync.position - loggedSync.position) > 0.03)
    {
        writeTransport (PlayLog::Line (at, "seek").number ("song", sync.position, 4).number ("from", loggedSync.position, 4).flag ("loop", false), at, sync);
    }

    if (trackChanged && ! loaded)
        logTrackFile (juce::File(), at);

    loggedSync = sync;
}

void SessionLog::logKeys()
{
    LoggedKey entry;

    while (loggedKeys.pop (entry))
        playLog.writeOrKeep (PlayLog::Line (logSecondsAt (entry.clock), entry.down ? "down" : "up")
                                 .text ("key", fromUtf8 (hvd::keyName (entry.key))));
}

void SessionLog::logHit (const hvd::HitEvent& event, const hvd::Kit& kit, const AudioHost::TrackSync& sync)
{
    static constexpr const char* sources[] = { "screen", "key", "midi", "replay", "auto", "mouse" };    // HitSource의 순서
    const auto source = static_cast<std::size_t> (event.origin.source);

    PlayLog::Line line (logSecondsAt (event.time), "hit");
    line.text ("pad", juce::String (kit.pads[event.pad].id))
        .number ("v", event.velocity, 3)
        .text ("src", source < std::size (sources) ? sources[source] : "screen");

    if (event.origin.source == hvd::HitSource::key && event.origin.key != hvd::invalidKey)
        line.text ("key", fromUtf8 (hvd::keyName (event.origin.key)));

    if (event.origin.generated)
        line.integer ("gen", 1);    // 누르고 있어 이어진 타격, 더블·플램의 뒤 타

    // 반주가 진행 중이면 이 타격의 소리가 곡의 어느 자리에 놓였는지 적는다. 준비 시간 동안에는 음수다.
    if (sync.active && session.getTrackFile() != juce::File())
        line.number ("song", sync.positionAt (event.time, engine.getSampleRate()), 4);

    writePlay (line);
}
