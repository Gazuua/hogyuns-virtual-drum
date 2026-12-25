// Session의 악보: 곡과 잇기, 자동연주, 구간, MIDI·종이 악보, 받아 적기, 마디 옮기기, 고르기·고치기·되돌리기, 악보 영상 (Session.h).

#include "Session.h"

#include <algorithm>
#include <cmath>
#include <utility>

#include "PlayLog.h"
#include "ScoreImport.h"
#include "ScoreMidi.h"
#include "ScorePlayer.h"
#include "ScoreSheet.h"
#include "Text.h"
#include "VideoExport.h"
#include "core/ScoreEdit.h"
#include "core/ScorePerform.h"
#include "core/StandardPads.h"

void Session::auditionScoreNote (int note)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr || shownKit == nullptr || ! juce::isPositiveAndBelow (note, static_cast<int> (score->notes.size())))
        return;

    const auto& padId = score->notes[static_cast<std::size_t> (note)].pad;
    auto pad = shownKit->findPad (padId);

    if (hvd::DrumPart part; pad < 0 && hvd::drumPartOfPad (padId, part))
        pad = shownKit->findPad (hvd::preferredPadOf (part));

    if (pad < 0)
        return;

    // 그 음표의 타격들 (시각 순). 가장 이른 것(꾸밈음)을 조금 뒤에 울리고 나머지는 제 간격으로 예약한다.
    const auto clock = engine.getClock();
    const auto sampleRate = engine.getSampleRate();
    auto first = 0.0;
    auto any = false;

    for (const auto& stroke : hvd::strokesOf (*score))
    {
        if (stroke.note != note)
            continue;

        if (! std::exchange (any, true))
            first = stroke.seconds;

        hvd::EngineCommand command;
        command.type = hvd::EngineCommand::Type::hitAt;
        command.pad = static_cast<std::uint16_t> (pad);
        command.velocity = stroke.velocity;
        command.time = clock + static_cast<std::uint64_t> (std::llround ((0.02 + stroke.seconds - first) * sampleRate));
        command.origin.source = hvd::HitSource::screen;
        command.kitSerial = shownKit->serial;
        engine.postFromControl (command);
    }
}

//==============================================================================
namespace
{

// 자동연주는 고른 자리보다 이만큼 앞에서 곡을 튼다. 첫 음표를 엔진에 미리 넘길 틈이다.
constexpr double scoreLeadInSeconds = 0.25;

juce::File songFileOf (const hvd::Score& score)
{
    return juce::File::createFileWithoutCheckingPath (juce::String (juce::CharPointer_UTF8 (score.songFile.c_str())));
}

} // namespace

bool Session::isTrackOfScore() const
{
    if (trackOfScoreKnown && trackOfScoreFile == trackFile && trackOfScoreSerial == scores.getSerial())
        return trackOfScore;

    trackOfScoreKnown = true;
    trackOfScoreFile = trackFile;
    trackOfScoreSerial = scores.getSerial();
    trackOfScore = false;

    const auto* score = scores.getCurrent();

    if (score == nullptr || ! score->hasSong() || trackFile == juce::File())
        return false;

    // 경로가 같거나, 파일 이름과 크기가 같으면(음악 폴더를 옮긴 곡) 그 곡이다.
    const auto song = getSongFile();
    const auto linked = songFileOf (*score);
    trackOfScore = song == linked
                || (song.getFileName().equalsIgnoreCase (linked.getFileName()) && score->songSize > 0 && song.getSize() == score->songSize);
    return trackOfScore;
}

double Session::getScoreTick() const
{
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return -1.0;

    if (scorePlayer.isFree())
        return scorePlayer.getFreeTick (*score);

    return isTrackOfScore() ? score->tickOfSeconds (track.getPosition()) : -1.0;
}

juce::String Session::playScore (double fromTick, double countInTicks)
{
    if (scores.getCurrent() == nullptr)
        return ko ("고른 악보가 없습니다");

    endScoreAutoplay();
    steppedTick = -1.0;    // 다른 자리에서 시작한다. 방향키로 온 것이면 moveScoreTo가 다시 적는다

    if (scores.getCurrent()->hasSong() && ! isTrackOfScore())
    {
        // 악보의 곡이 열려 있지 않으면 연다. 곡을 열면서 그 곡의 다른 악보가 골라졌으면 듣자고 한 악보로 되돌린다.
        const auto song = songFileOf (*scores.getCurrent());
        const auto name = scores.getCurrentName();

        if (song.existsAsFile() && loadTrack (song).isEmpty() && scores.getCurrentName() != name)
            scores.select (name);
    }

    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return ko ("고른 악보가 없습니다");

    auto start = std::max (0.0, fromTick);
    const auto lead = std::max (0.0, countInTicks);
    scoreArmed = true;
    scoreFree = ! isTrackOfScore();
    scorePlayer.setEnabled (true);

    if (scoreFree)
    {
        // 곡이 없는 악보이거나 곡 파일을 찾지 못했다: 드럼만 친다. 되풀이하는 마디들이 있으면 그 안에서 시작한다
        // (카운트인은 그 앞의 한 마디에서 세고 들어간다).
        track.setPlaying (false);
        applyFreeLoop();

        if (auto first = 0, last = 0; ! score->hasSong() && getScoreLoop (first, last))
        {
            const auto perBar = static_cast<double> (score->ticksPerBar());

            if (start < first * perBar || start >= (last + 1) * perBar)
                start = first * perBar;
        }

        // 받아 적는 동안에는 악보의 끝에서 멈추지 않는다 (마디를 옮겨 다시 시작해도).
        scorePlayer.setFreeEndless (recordingKind == ScoreRecording::overdub);
        scorePlayer.startFree (start - lead);
    }
    else
    {
        // 곡의 처음 가까이면 그만큼 무음이 먼저 나온다.
        track.seekWithLeadIn (score->secondsOfTick (start - lead) - scoreLeadInSeconds);
        track.setPlaying (true);
    }

    // 카운트인: start에 닿을 때까지의 박은 메트로놈이 꺼져 있어도 울린다. 닿으면 poll이 끈다.
    countingIn = lead > 0.0;
    countInEndSeconds = score->secondsOfTick (start);
    scorePlayer.setCountIn (score->secondsOfTick (start - lead), countingIn ? countInEndSeconds : score->secondsOfTick (start - lead));

    applyScoreTempo();
    sendChangeMessage();
    return {};
}

void Session::setScoreLoop (int firstBar, int numBars)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return;

    const auto perBar = static_cast<double> (score->ticksPerBar());
    const auto total = score->barCount();
    firstBar = juce::jlimit (0, total - 1, firstBar);
    numBars = juce::jlimit (0, total - firstBar, numBars);

    if (score->hasSong())
    {
        // 반주의 구간 반복이 곧 악보의 구간 반복이다.
        if (! isTrackOfScore())
            return;

        if (numBars > 0)
            track.setLoop (score->secondsOfTick (firstBar * perBar), score->secondsOfTick ((firstBar + numBars) * perBar), true);
        else
            track.setLoop (track.getLoopStart(), track.getLoopEnd(), false);
    }
    else
    {
        freeLoopFirst = firstBar;
        freeLoopBars = numBars;
        freeLoopName = scores.getCurrentName();
        applyFreeLoop();
    }

    sendChangeMessage();
}

bool Session::getScoreLoop (int& firstBar, int& lastBar) const
{
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return false;

    if (score->hasSong())
    {
        if (! isTrackOfScore() || ! track.isLoopEnabled() || track.getLoopEnd() <= track.getLoopStart() + 0.05)
            return false;

        // 마디에 딱 맞지 않게 정한 구간(반주 화면의 [구간 시작] [구간 끝])은 그것이 걸친 마디들로 본다.
        const auto perBar = static_cast<double> (score->ticksPerBar());
        const auto from = score->tickOfSeconds (track.getLoopStart()) / perBar, to = score->tickOfSeconds (track.getLoopEnd()) / perBar;
        firstBar = juce::jmax (0, static_cast<int> (std::floor (from + 0.02)));
        lastBar = juce::jmax (firstBar, static_cast<int> (std::ceil (to - 0.02)) - 1);
        return true;
    }

    if (freeLoopBars <= 0 || freeLoopName != scores.getCurrentName() || freeLoopFirst >= score->barCount())
        return false;

    firstBar = freeLoopFirst;
    lastBar = juce::jmin (score->barCount(), freeLoopFirst + freeLoopBars) - 1;
    return true;
}

void Session::applyFreeLoop()
{
    const auto* score = scores.getCurrent();

    if (auto first = 0, last = 0; score != nullptr && ! score->hasSong() && getScoreLoop (first, last))
    {
        const auto perBar = static_cast<double> (score->ticksPerBar());
        scorePlayer.setFreeLoop (score->secondsOfTick (first * perBar), score->secondsOfTick ((last + 1) * perBar));
    }
    else
    {
        scorePlayer.setFreeLoop (0.0, 0.0);
    }
}

juce::String Session::exportScoreAsMidi (const juce::File& file, juce::String* note)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return ko ("고른 악보가 없습니다");

    auto skipped = 0;
    const auto error = writeScoreMidi (*score, shownKit, file, &skipped);

    if (error.isEmpty() && note != nullptr && skipped > 0)
        *note = ko ("MIDI 번호를 모르는 패드의 음표 ") + juce::String (skipped) + ko ("개는 뺐습니다.");

    return error;
}

juce::String Session::importScoreFromMidi (const juce::File& file, juce::String* note)
{
    hvd::Score score;
    auto unknown = 0;

    if (const auto error = readScoreMidi (file, shownKit, score, &unknown); error.isNotEmpty())
        return error;

    if (note != nullptr && unknown > 0)
        *note = ko ("드럼 세트에 없는 음 ") + juce::String (unknown) + ko ("개는 뺐습니다.");

    const auto name = file.getFileNameWithoutExtension();
    return addScore (std::move (score), name);
}

namespace
{

/** 고른 악보를 종이 악보로 적는다. 제목은 악보의 이름, 한 줄의 마디 수와 음표 색은 악보 화면에서 고른 대로다. */
juce::String exportSheet (const Session& session, const juce::File& file, bool asPdf, scoresheet::Result* made)
{
    const auto& scores = session.getScores();
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return ko ("고른 악보가 없습니다");

    scoresheet::Options options;
    options.title = score->name.empty() ? scores.getCurrentName() : fromUtf8 (score->name);
    options.barsPerRow = static_cast<int> (session.getSetting ("scoreBarsPerRow", 4));
    options.coloured = static_cast<bool> (session.getSetting ("scoreColours", true));

    auto result = asPdf ? scoresheet::writePdf (*score, options, file) : scoresheet::writeImages (*score, options, file);
    const auto error = result.error;

    if (made != nullptr)
        *made = std::move (result);

    return error;
}

} // namespace

juce::String Session::exportScoreAsPdf (const juce::File& file, scoresheet::Result* made)
{
    return exportSheet (*this, file, true, made);
}

juce::String Session::exportScoreAsImages (const juce::File& file, scoresheet::Result* made)
{
    return exportSheet (*this, file, false, made);
}

void Session::setAutoplayVoices (hvd::ScoreVoices voices)
{
    voices &= hvd::allVoices;

    if (voices == scorePlayer.getVoices())
        return;

    scorePlayer.setVoices (voices);
    setSetting ("autoplayVoices", static_cast<int> (voices));
    sendChangeMessage();
}

//==============================================================================
Session::ScoreRecording Session::getScoreRecordingTarget() const
{
    const auto* score = scores.getCurrent();

    // 고른 악보의 곡이 열려 있거나, 곡 없는 악보에 음표가 있으면 거기에 더한다.
    if (score != nullptr && (score->hasSong() ? isTrackOfScore() : ! score->notes.empty()))
        return ScoreRecording::overdub;

    // 아니면 열려 있는 곡의 새 악보.
    if (trackFile != juce::File())
        return ScoreRecording::newForSong;

    // 열린 곡이 없다: 곡 없는 빈 악보는 친 것으로 채우고, 곡이 이어진 악보는 그 곡을 열어 더한다.
    if (score != nullptr)
        return score->hasSong() ? ScoreRecording::overdub : ScoreRecording::freehand;

    return ScoreRecording::none;
}

std::optional<double> Session::getScoreRecordingStartTick() const
{
    if (recordingKind != ScoreRecording::overdub || scores.getCurrent() == nullptr)
        return std::nullopt;

    return scores.getCurrent()->tickOfSeconds (countInEndSeconds);
}

juce::String Session::startScoreRecording (double fromTick)
{
    if (isScoreRecording())
        return {};

    auto kind = getScoreRecordingTarget();

    if (kind == ScoreRecording::none)
        return ko ("곡을 열거나 악보 화면에서 새 악보를 만드세요.");

    stopScore();
    recordedHits.clear();
    recordedCommitted = 0;
    numRecorded = 0;
    recordingPass = 0;
    recordingPassKey = 0;
    recordingMessage.clear();
    recordingCommittedAt = juce::Time::getMillisecondCounterHiRes();
    recordingSong = getSongFile();
    recordingIgnoreBefore = -1.0e18;
    recordingTrimBars = false;
    ++recordingGroup;

    if (kind == ScoreRecording::freehand && engine.isMetronomeOn())
    {
        // 메트로놈을 켜 두었다: 그 박이 곧 악보의 박이다. 빈 악보의 템포를 프로그램 템포로 맞추고, 그 악보에 더하듯
        // 처음부터 받아 적는다 (친 것이 바로 칸에 놓인다). 메트로놈이 꺼져 있으면 마칠 때 친 것에서 박자를 찾는다.
        const auto bpm = juce::jlimit (30.0, 300.0, static_cast<double> (engine.getTempo()));

        scores.change ([bpm] (hvd::Score& score)
        {
            const auto beatsPerBar = score.tempo.beatsPerBar;
            score.tempo = hvd::TempoMap (bpm, 0.0);
            score.tempo.beatsPerBar = beatsPerBar;
        }, recordingGroup);

        kind = ScoreRecording::overdub;
        fromTick = 0.0;
        recordingTrimBars = true;
    }

    if (kind == ScoreRecording::overdub)
    {
        // 이미 적힌 음표는 드럼이 쳐 주고, 친 것이 거기에 더해진다. 카운트인을 켜 두었으면 한 마디 앞에서 세고 들어간다.
        const auto countIn = static_cast<bool> (getSetting ("countIn", true)) && scores.getCurrent() != nullptr;
        const auto lead = countIn ? static_cast<double> (scores.getCurrent()->ticksPerBar()) : 0.0;

        recordingKind = kind;    // playScore가 받아 적는 중인 것을 안다 (곡 없는 악보는 끝에서 멈추지 않는다)

        if (const auto error = playScore (fromTick, lead); error.isNotEmpty())
        {
            recordingKind = ScoreRecording::none;
            return error;
        }

        const auto& score = *scores.getCurrent();

        // 카운트인 마디에서 친 것은 적지 않는다. 첫 칸에 조금 일찍 친 것(반 칸 안)은 적는다.
        if (countingIn)
            recordingIgnoreBefore = countInEndSeconds - 0.125 * score.tempo.beatSecondsAt (countInEndSeconds);

        recordingBase = score;
        recordingSerial = scores.getSerial();
    }
    else if (kind == ScoreRecording::newForSong)
    {
        // 곡을 지금 자리에서 튼다. 끝에 가 있으면 처음부터.
        if (track.getLength() > 0.0 && track.getPosition() > track.getLength() - 0.1)
            track.seek (0.0);

        track.setPlaying (true);
    }
    else
    {
        recordingStartClock = engine.getClock();
    }

    recordingName = scores.getCurrentName();
    recordingKind = kind;
    sendChangeMessage();
    return {};
}

juce::String Session::stopScoreRecording()
{
    if (! isScoreRecording())
        return {};

    drainHitEvents();    // 방금 친 것까지 담는다
    const auto kind = std::exchange (recordingKind, ScoreRecording::none);
    juce::String error;

    if (kind == ScoreRecording::overdub)
    {
        commitRecording (true);
        stopScore();

        // 빈 악보에 받아 적었으면 마디 수를 친 데까지로 줄인다 (받아 적은 것과 함께 되돌려진다).
        if (std::exchange (recordingTrimBars, false) && scores.getCurrentName() == recordingName && scores.getCurrent() != nullptr
            && ! scores.getCurrent()->notes.empty())
            scores.change ([] (hvd::Score& score) { score.numBars = 0; }, recordingGroup);
    }
    else
    {
        std::vector<hvd::PlayedHit> hits;
        hits.reserve (recordedHits.size());

        for (auto& recorded : recordedHits)
            hits.push_back (std::move (recorded.hit));

        if (kind == ScoreRecording::newForSong)
        {
            // 친 것에서 템포와 첫 박을 찾아 그 곡의 새 악보를 만든다 (연주 가져오기와 같은 길).
            if (getSongFile() == recordingSong)
                track.setPlaying (false);

            if (! hits.empty())
                error = importHitsAsScore (*this, std::move (hits), recordingSong);
        }
        else if (! hits.empty())
        {
            error = fillScoreFromRecording (hits);
        }
    }

    recordedHits.clear();
    recordedCommitted = 0;
    sendChangeMessage();
    return error;
}

juce::String Session::fillScoreFromRecording (const std::vector<hvd::PlayedHit>& hits)
{
    auto made = makeFreeScoreFromHits (hits, static_cast<double> (engine.getTempo()));

    if (made.error.isNotEmpty())
        return made.error;

    // 받아 적기 시작한 빈 악보가 그대로면 그 악보를 채운다. 그 사이 다른 악보를 골랐으면 새 악보로 남긴다.
    const auto* score = scores.getCurrent();

    if (score != nullptr && scores.getCurrentName() == recordingName && ! score->hasSong() && score->notes.empty())
    {
        return changeScore ([&made] (hvd::Score& target)
        {
            target.tempo = made.score.tempo;
            target.notes = made.score.notes;
            target.numBars = made.score.numBars;
        });
    }

    const auto name = ko ("받아 적기");
    made.score.name = name.toStdString();
    return addScore (std::move (made.score), name);
}

void Session::noteRecordedHit (const hvd::HitEvent& event)
{
    // 사람이 친 것만 (누르고 있어 이어진 타격도: 정박 보정이 간격을 보고 가른다). 자동연주가 친 것은 적지 않는다.
    const auto source = event.origin.source;

    if (shownKit == nullptr || ! (source == hvd::HitSource::key || source == hvd::HitSource::mouse || source == hvd::HitSource::midi))
        return;

    auto seconds = 0.0;
    std::uint64_t passKey = 0;

    if (recordingKind == ScoreRecording::freehand)
    {
        if (event.time < recordingStartClock)
            return;

        seconds = engine.secondsAt (event.time) - engine.secondsAt (recordingStartClock);
    }
    else if (recordingKind == ScoreRecording::overdub && scoreFree)
    {
        if (! scorePlayer.freeSecondsAt (event.time, seconds))
            return;

        passKey = scorePlayer.freePassAt (event.time) + 1;    // 다시 시작할 때마다, 구간이 한 바퀴 돌 때마다 달라진다
    }
    else
    {
        // 곡 위치는 그 타격을 낸 조각의 짝으로 구한다 (구간이 돌아도 그 앞의 자리로). 연주 로그의 song과 같은 값이다.
        const auto sync = audio.getTrackSyncAt (event.time);

        if (! sync.active)
            return;

        seconds = sync.positionAt (event.time, engine.getSampleRate());
        passKey = (static_cast<std::uint64_t> (sync.serial) << 32) | sync.lapAt (event.time);
    }

    // 카운트인 마디에서 친 것은 적지 않는다.
    if (countingIn && seconds < recordingIgnoreBefore)
        return;

    // 구간이 한 바퀴 돌았거나 곡을 옮겼으면 새 토막이다.
    if (passKey != recordingPassKey)
    {
        recordingPassKey = passKey;
        ++recordingPass;
    }

    recordedHits.push_back ({ { seconds, shownKit->pads[event.pad].id, event.velocity, event.origin.generated }, event.time, recordingPass });
    ++numRecorded;
}

void Session::commitRecording (bool everything)
{
    const auto* current = scores.getCurrent();

    // 받아 적는 사이에 다른 악보를 골랐으면 얹지 않는다.
    if (current == nullptr || scores.getCurrentName() != recordingName)
    {
        recordedHits.clear();
        recordedCommitted = 0;
        return;
    }

    if (scores.getSerial() != recordingSerial)
    {
        // 다른 길로 악보가 바뀌었다 (이름 바꾸기, 되돌리기, 밖에서 고친 파일): 그 모습을 바탕으로 삼는다.
        // 이미 얹은 것은 거기에 들어 있으므로 다시 얹지 않는다.
        recordingBase = *current;
        recordedHits.erase (recordedHits.begin(), recordedHits.begin() + static_cast<std::ptrdiff_t> (recordedCommitted));
        recordedCommitted = 0;
        recordingSerial = scores.getSerial();
        ++recordingGroup;
    }

    // 방금 친 것은 다음에 얹는다. 지금 얹으면 조금 일찍 친 음표를 자동연주가 제 칸에서 한 번 더 친다.
    // 음표는 친 자리에서 두 칸까지 뒤에 놓일 수 있으므로 적어도 그만큼(느린 곡, 느리게 튼 곡에서는 0.5초보다 길다) 기다린다.
    const auto clock = engine.getClock();
    const auto bpm = std::max (20.0, recordingBase.tempo.bpmAt (0.0));
    const auto speed = scoreFree ? 1.0 : static_cast<double> (std::clamp (track.getSpeed(), 0.25f, 4.0f));
    const auto recent = static_cast<std::uint64_t> (std::max (0.5, 30.0 / bpm / speed) * engine.getSampleRate());
    auto count = recordedHits.size();

    if (! everything)
        while (count > 0 && recordedHits[count - 1].time + recent > clock)
            --count;

    if (count <= recordedCommitted)
        return;

    recordedCommitted = count;
    recordingCommittedAt = juce::Time::getMillisecondCounterHiRes();

    // 받아 적기 전의 악보에 지금까지 친 것 전부를 토막마다 다시 얹는다 (친 것이 늘면 칸을 고르는 기준도 나아진다).
    std::vector<std::vector<hvd::PlayedHit>> passes;

    for (std::size_t i = 0; i < count; ++i)
    {
        if (passes.empty() || recordedHits[i].pass != recordedHits[i - 1].pass)
            passes.emplace_back();

        passes.back().push_back (recordedHits[i].hit);
    }

    auto merged = recordingBase;
    addHitsToScore (merged, passes, static_cast<bool> (getSetting ("recordReplace", false)));
    scores.change ([&merged] (hvd::Score& score) { score.notes = merged.notes; }, recordingGroup);

    if (scores.getSerial() != recordingSerial)
    {
        recordingSerial = scores.getSerial();
        sendChangeMessage();
    }
}

double Session::getStepTick (const hvd::Score& score) const
{
    const auto tick = getScoreTick();    // 첫 마디 앞이면 음수

    if (steppedTick < 0.0 || steppedRequest != track.getRequestSerial() || steppedScore != scores.getSerial())
        return tick;

    // 옮긴 직후의 곡 위치는 아직 옮긴 자리보다 앞이다: 들리는 소리를 따라 늦게 알리고, 자동연주는 조금 앞에서 시작한다.
    // 그 위치로 세면 키를 누르고 있는 동안(0.03초마다) 같은 마디로만 다시 간다. 그동안은 옮긴 자리에서 센다.
    const auto elapsed = juce::Time::getMillisecondCounter() - steppedMs;
    const auto behind = score.secondsOfTick (steppedTick) - score.secondsOfTick (tick);
    const auto arriving = behind > 0.0 && behind < scoreLeadInSeconds + 0.1 && elapsed < 2000;

    return elapsed < 400 || arriving ? steppedTick : tick;
}

void Session::moveScoreTo (const hvd::Score& score, double tick)
{
    // 자동연주 중이면 거기서부터 이어 치고, 아니면 곡의 자리만 옮긴다 (틀어 둔 곡은 계속 간다).
    if (scoreArmed)
        playScore (tick);
    else
        track.seek (score.secondsOfTick (tick));

    steppedTick = tick;
    steppedMs = juce::Time::getMillisecondCounter();
    steppedRequest = track.getRequestSerial();
    steppedScore = scores.getSerial();
}

int Session::stepScoreBar (int direction)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr || direction == 0 || ! (scorePlayer.isFree() || isTrackOfScore()))
        return -1;

    const auto perBar = static_cast<double> (score->ticksPerBar());
    const auto tick = getStepTick (*score);
    const auto bar = std::floor (tick / perBar);
    const auto wellInside = tick - bar * perBar > 0.5 * hvd::ticksPerBeat;
    const auto target = juce::jlimit (0.0, static_cast<double> (score->barCount() - 1),
                                      direction > 0 ? bar + 1.0 : (wellInside ? bar : bar - 1.0));

    moveScoreTo (*score, target * perBar);
    return static_cast<int> (target);
}

int Session::stepScoreSection (int direction)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr || direction == 0 || ! (scorePlayer.isFree() || isTrackOfScore()))
        return -1;

    const auto perBar = static_cast<double> (score->ticksPerBar());
    const auto bar = static_cast<int> (std::floor (std::max (0.0, getStepTick (*score)) / perBar));
    const auto target = hvd::sectionBarFrom (*score, bar, direction);

    moveScoreTo (*score, target * perBar);
    return target;
}

void Session::stopScore()
{
    if (! scoreArmed)
        return;

    if (! scoreFree && isTrackOfScore())
        track.setPlaying (false);

    endScoreAutoplay();
    sendChangeMessage();
}

void Session::endScoreAutoplay()
{
    scoreArmed = false;
    countingIn = false;
    scorePlayer.setCountIn (0.0, 0.0);
    scorePlayer.setFreeEndless (false);
    scorePlayer.stopFree();
    scorePlayer.setEnabled (false);    // 다음 pump가 넘겨 둔 타격을 지운다
}

void Session::scoreChanged()
{
    setSetting ("score", scores.getCurrentName());
    applyScoreTempo();
    sendChangeMessage();
}

juce::String Session::selectScore (const juce::String& name)
{
    endScoreAutoplay();
    const auto error = scores.select (name);
    scoreChanged();
    return error;
}

juce::String Session::addScore (hvd::Score score, const juce::String& wantedName)
{
    endScoreAutoplay();
    const auto error = scores.add (std::move (score), wantedName);
    scoreChanged();
    return error;
}

juce::String Session::duplicateScore (const juce::String& newName)
{
    endScoreAutoplay();
    const auto error = scores.duplicate (newName);
    scoreChanged();
    return error;
}

juce::String Session::removeScore()
{
    endScoreAutoplay();
    const auto error = scores.removeCurrent();
    scoreChanged();
    return error;
}

juce::String Session::restoreScoreBackup (const juce::File& backup)
{
    endScoreAutoplay();
    const auto error = scores.restore (backup);
    scoreChanged();
    return error;
}

juce::String Session::changeScore (const std::function<void (hvd::Score&)>& edit)
{
    // 자동연주 중이면 ScorePlayer가 악보가 바뀐 것을 알아채고 지금 자리부터 고친 악보로 이어 친다.
    const auto serial = scores.getSerial();
    const auto error = scores.change (edit);

    if (scores.getSerial() != serial)
        scoreChanged();

    return error;
}

juce::String Session::undoScore()
{
    const auto error = scores.undo();
    scoreChanged();
    return error;
}

juce::String Session::redoScore()
{
    const auto error = scores.redo();
    scoreChanged();
    return error;
}

juce::String Session::newScore (const juce::String& name)
{
    hvd::Score score;
    score.name = name.trim().toStdString();
    score.tempo = hvd::TempoMap (juce::jlimit (30.0, 300.0, static_cast<double> (engine.getTempo())), 0.0);
    score.numBars = 8;
    return addScore (std::move (score), name);
}

void Session::useScoreOfSong()
{
    if (const auto name = scores.findForSong (getSongFile()); name.isNotEmpty() && name != scores.getCurrentName())
        if (scores.select (name).isEmpty())
            setSetting ("score", name);

    applyScoreTempo();
}

void Session::applyScoreTempo()
{
    // 메트로놈과 템포를 따르는 주법(1/16 반복)이 곡에 맞게 된다.
    if (const auto* score = scores.getCurrent(); score != nullptr && score->tempo.isValid() && (isTrackOfScore() || ! score->hasSong()))
        engine.setTempo (static_cast<float> (score->tempo.bpmAt (isTrackOfScore() ? track.getPosition() : 0.0)));
}

juce::String Session::startScoreVideo (int firstBar, int numBars, const juce::File& output)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return ko ("고른 악보가 없습니다");

    if (shownKit == nullptr)
        return ko ("킷을 읽지 못해 영상을 만들 수 없습니다");

    if (videoExport.isRunning())
        return ko ("이미 영상을 만들고 있습니다");

    // 구간: firstBar부터 numBars마디 (0이면 끝까지). 앞에 조금, 뒤에 심벌이 사라질 만큼 둔다.
    const auto bars = score->barCount();
    const auto first = juce::jlimit (0, bars - 1, firstBar);
    const auto last = numBars > 0 ? juce::jmin (bars, first + numBars) : bars;
    const auto perBar = static_cast<double> (score->ticksPerBar());
    const auto from = score->secondsOfTick (first * perBar), to = score->secondsOfTick (last * perBar);
    const auto start = from - VideoExport::leadSeconds;
    const auto end = to + (last == bars ? VideoExport::tailSeconds : VideoExport::sectionTailSeconds);

    // 깔 곡: 악보의 곡 (옮겼으면 지금 열려 있는 그 곡). 드럼을 빼고 틀기로 해 두었으면 그 곡의 드럼 뺀 반주.
    juce::File song;

    if (score->hasSong())
    {
        song = songFileOf (*score);

        if (! song.existsAsFile() && isTrackOfScore())
            song = getSongFile();

        if (const auto backing = drumless ? backings.getBackingFile (song) : juce::File(); backing.existsAsFile())
            song = backing;
    }

    // 악보의 음표를 타격으로 적은 로그를 만든다. 영상 만들기는 연주 로그를 읽어 그림과 소리를 다시 만든다.
    constexpr double logStart = 10.0;    // 로그의 시각으로 영상이 시작하는 때

    juce::StringArray lines;
    lines.add (PlayLog::Line (logStart, "start").integer ("version", 3).toString());
    lines.add (PlayLog::Line (logStart, "kit").text ("folder", getKitFolderName()).toString());
    lines.add (PlayLog::Line (logStart, "keymap").text ("name", getKeymapName()).toString());

    if (song.existsAsFile())
    {
        lines.add (PlayLog::Line (logStart, "track").text ("file", song.getFullPathName()).toString());
        lines.add (PlayLog::Line (logStart, "play").number ("song", start, 4).number ("speed", 1.0, 3).toString());
    }

    auto numHits = 0;

    for (const auto& event : ScorePlayer::eventsOf (*score, *shownKit))
    {
        if (event.seconds < from - 0.05 || event.seconds >= to)
            continue;

        lines.add (PlayLog::Line (logStart + event.seconds - start, "hit")
                       .text ("pad", fromUtf8 (shownKit->pads[event.pad].id)).number ("v", event.velocity, 3).text ("src", "auto").toString());
        ++numHits;
    }

    if (numHits == 0)
        return ko ("그 구간에 음표가 없습니다");

    scoreVideoLog = juce::File::getSpecialLocation (juce::File::tempDirectory)
                        .getChildFile ("hvd-score-video-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()) + ".jsonl");
    lastScoreVideoLog = scoreVideoLog;

    if (! scoreVideoLog.replaceWithText (lines.joinIntoString ("\n") + "\n", false, false, "\n"))
        return ko ("영상을 만들 준비를 하지 못했습니다");

    const auto label = score->name.empty() ? scores.getCurrentName() : fromUtf8 (score->name);
    auto request = makeVideoRequest (label + ko (" 악보"), output);
    request.logFile = scoreVideoLog;
    request.startSeconds = logStart;
    request.endSeconds = logStart + (end - start);
    request.score = std::make_shared<const hvd::Score> (*score);
    request.scoreSecondsAtStart = start;
    request.showScore = static_cast<bool> (getSetting ("videoScore", true));

    const auto error = launchVideo (request);

    if (error.isNotEmpty())
        std::exchange (scoreVideoLog, juce::File()).deleteFile();

    return error;
}
