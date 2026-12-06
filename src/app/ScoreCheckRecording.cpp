// 악보 검사(checkScores)의 한 부분: 6. 받아 적기의 바탕.

#include "ScoreCheckSupport.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "ScoreImport.h"
#include "core/ScoreEdit.h"

void checkRecordingBasis (ScoreCheckContext& context)
{
    auto& report = context.report;
    const auto expect = [&context] (bool condition, const juce::String& what) { context.expect (condition, what); };
    const auto& song = context.song;
    const auto& other = context.other;
    const auto& firstName = context.firstName;
    auto& session = *context.session;
    const auto& scores = session.getScores();

    //==============================================================================
    // 6. 받아 적기의 바탕: 친 것을 악보에 얹기, 곡 없이 친 것으로 악보 만들기, 무엇을 받아 적게 되는지.
    {
        // 템포 120, 곡의 1초가 첫 박: 16분음표 한 칸이 0.125초다.
        hvd::Score base;
        base.tempo = hvd::TempoMap (120.0, 1.0);
        base.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
        base.notes.push_back ({ 1920, "crash1", 0.9f, 0, {} });

        // 첫 바퀴: 첫 마디 앞의 킥(버린다), 첫 박의 킥(적힌 것을 바꾼다), 하이햇, 둘째 박의 스네어.
        // 둘째 바퀴: 같은 스네어를 20ms 늦게, 조금 세게 한 번 더. 그리고 하이햇 하나 더.
        const std::vector<std::vector<hvd::PlayedHit>> passes { { { 0.500, "kick", 1.0f, false },
                                                                  { 1.008, "kick", 0.7f, false },
                                                                  { 1.240, "hihat_closed", 0.9f, false },
                                                                  { 1.512, "snare", 0.8f, false } },
                                                                { { 1.532, "snare", 1.0f, false },
                                                                  { 1.625, "hihat_closed", 0.9f, false } } };
        auto merged = base;
        const auto added = addHitsToScore (merged, passes);

        const auto at = [&merged] (std::int64_t tick, const char* pad) { return hvd::findNote (merged, tick, pad); };
        const auto kickNote = at (0, "kick"), snareNote = at (960, "snare");
        auto flams = 0;

        for (const auto& note : merged.notes)
            flams += (note.flags & hvd::ScoreNote::flam) != 0 ? 1 : 0;

        report << "hits onto a score: " << added << " added, " << static_cast<int> (merged.notes.size()) << " notes, flams " << flams << "\n";
        expect (added == 5 && merged.notes.size() == 5 && kickNote >= 0 && snareNote >= 0 && at (480, "hihat_closed") >= 0
                    && at (1200, "hihat_closed") >= 0 && at (1920, "crash1") >= 0 && merged.notes.front().tick == 0,
                "hits played onto a score land in its cells, and hits before the first bar are left out");
        expect (kickNote >= 0 && std::abs (merged.notes[static_cast<std::size_t> (kickNote)].velocity - 0.7f) < 0.001f,
                "a hit on a note that is already there replaces it");
        expect (snareNote >= 0 && flams == 0 && std::abs (merged.notes[static_cast<std::size_t> (snareNote)].velocity - 1.0f) < 0.001f,
                "the same note played again on a later lap is one note, not a flam");

        // 박을 셋으로 나눠 적은 악보(셔플)에는 셋으로 나눠 놓는다: 박의 2/3 자리(1.333초)는 틱 640이다 (넷으로 나누면 720).
        hvd::Score shuffle;
        shuffle.tempo = hvd::TempoMap (120.0, 1.0);

        for (int beat = 0; beat < 4; ++beat)
        {
            shuffle.notes.push_back ({ beat * 960, "hihat_closed", 0.9f, 0, {} });
            shuffle.notes.push_back ({ beat * 960 + 640, "hihat_closed", 0.9f, 0, {} });
        }

        addHitsToScore (shuffle, { { { 1.0 + 0.5 * 2.0 / 3.0, "snare", 0.9f, false } } });
        expect (hvd::findNote (shuffle, 640, "snare") >= 0, "onto a shuffle score hits land in thirds of a beat");

        // 덮어쓰기: 친 악기의 옛 음표는 처음 친 칸부터 마지막으로 친 칸까지 지워진다. 치지 않은 악기와 그 밖의 칸은 그대로다.
        // 8분음표 스네어 여덟(틱 0 ~ 3360)에 사이드스틱·킥·하이햇이 섞인 마디에서, 스네어를 둘째 박(1.5초)과 넷째 박(2.5초)에만 다시 친다.
        hvd::Score old;
        old.tempo = hvd::TempoMap (120.0, 1.0);

        for (int i = 0; i < 8; ++i)
            old.notes.push_back ({ i * 480, "snare", 0.9f, 0, {} });

        old.notes.push_back ({ 1920, "sidestick", 0.9f, 0, {} });
        old.notes.push_back ({ 1920, "kick", 1.0f, 0, {} });
        old.notes.push_back ({ 1440, "hihat_closed", 0.9f, 0, {} });
        old.sortNotes();

        const std::vector<std::vector<hvd::PlayedHit>> again { { { 1.5, "snare", 1.0f, false }, { 2.5, "snare", 1.0f, false } } };
        auto replaced = old, piled = old;
        addHitsToScore (replaced, again, true);
        addHitsToScore (piled, again, false);

        auto snares = 0;

        for (const auto& note : replaced.notes)
            snares += note.pad == "snare" ? 1 : 0;

        expect (replaced.notes.size() == 7 && snares == 5 && hvd::findNote (replaced, 0, "snare") >= 0 && hvd::findNote (replaced, 480, "snare") >= 0
                    && hvd::findNote (replaced, 960, "snare") >= 0 && hvd::findNote (replaced, 2880, "snare") >= 0 && hvd::findNote (replaced, 3360, "snare") >= 0
                    && hvd::findNote (replaced, 1440, "snare") == -1 && hvd::findNote (replaced, 1920, "sidestick") == -1
                    && hvd::findNote (replaced, 1920, "kick") >= 0 && hvd::findNote (replaced, 1440, "hihat_closed") >= 0,
                "writing over replaces the notes of the played instrument between its first and last hit, and leaves the rest");
        expect (piled.notes.size() == old.notes.size(), "without writing over the old notes stay");

        // 8분음표를 치는 곧은 악보에 여섯잇단 필인(6칸의 박: 틱 160마다)이 있어도 곧은 악보다. 셋잇단 자리의 음표(320, 640)가
        // 16분음표 자리의 음표(없다)보다 많지만 박의 가운데에 음표가 많다: 박의 3/4 자리(1.375초)는 틱 720이다 (셋으로 나누면 640).
        hvd::Score straight;
        straight.tempo = hvd::TempoMap (120.0, 1.0);

        for (int beat = 0; beat < 3; ++beat)
        {
            straight.notes.push_back ({ beat * 960, "hihat_closed", 0.9f, 0, {} });
            straight.notes.push_back ({ beat * 960 + 480, "hihat_closed", 0.9f, 0, {} });
        }

        for (int i = 0; i < 6; ++i)
            straight.notes.push_back ({ 2880 + i * 160, "snare", 0.9f, 0, {} });

        // 그 여섯잇단 필인을 한 번 더 받아 적어도 같은 칸에 놓인다 (100ms씩, 6칸의 박).
        std::vector<hvd::PlayedHit> fill;

        for (int i = 0; i < 6; ++i)
            fill.push_back ({ 2.5 + i * 0.5 / 6.0 + (i % 2 == 0 ? 0.004 : -0.003), "tom_high", 0.9f, false });

        fill.push_back ({ 3.0 + 0.002, "kick", 1.0f, false });

        const auto notesBefore = straight.notes.size();
        addHitsToScore (straight, { { { 1.0 + 0.5 * 0.75, "kick", 0.9f, false } }, fill });

        auto sextuplets = straight.notes.size() == notesBefore + 8;

        for (int i = 0; i < 6 && sextuplets; ++i)
            sextuplets = hvd::findNote (straight, 2880 + i * 160, "tom_high") >= 0;

        expect (hvd::findNote (straight, 720, "kick") >= 0, "a straight score with sextuplet fills still takes hits in quarters of a beat");

        // 겹박자(6/8)의 악보는 비어 있어도 박을 셋으로 나눠 받는다: 박의 2/3 자리(1.333초)는 틱 640이다.
        hvd::Score sixEight;
        sixEight.tempo = hvd::TempoMap (120.0, 1.0);
        hvd::setTimeSignature (sixEight, 2, true);
        addHitsToScore (sixEight, { { { 1.0 + 0.5 * 2.0 / 3.0, "hihat_closed", 0.9f, false } } });
        expect (hvd::findNote (sixEight, 640, "hihat_closed") >= 0, "onto an empty 6/8 score hits land in thirds of a beat");
        expect (sextuplets && hvd::findNote (straight, 3840, "kick") >= 0, "a sextuplet fill written down onto a score lands in sixths of the beat");
    }

    {
        // 곡 없이 친 것: 템포 100으로 네 마디. 받아 적기 시작하고 2.4초(한 마디) 뒤에 들어간다. 박마다 킥·스네어, 8분음표 하이햇.
        std::vector<hvd::PlayedHit> hits;
        const auto beat = 0.6;

        for (int i = 0; i < 16; ++i)
        {
            const auto t = 2.4 + i * beat + (i % 3 == 0 ? 0.006 : -0.004);
            hits.push_back ({ t, i % 2 == 0 ? "kick" : "snare", 1.0f, false });
            hits.push_back ({ t + 0.002, "hihat_closed", 0.9f, false });
            hits.push_back ({ t + beat * 0.5, "hihat_closed", 0.9f, false });

            if (i == 0)
                hits.push_back ({ t + 0.001, "crash1", 0.9f, false });
        }

        std::sort (hits.begin(), hits.end(), [] (const hvd::PlayedHit& a, const hvd::PlayedHit& b) { return a.seconds < b.seconds; });
        const auto made = makeFreeScoreFromHits (hits, 100.0);
        const auto& score = made.score;

        report << "a score from free playing: " << (made.error.isEmpty() ? juce::String ("made") : made.error) << ", "
               << juce::String (score.tempo.bpmAt (0.0), 2) << " BPM, " << static_cast<int> (score.notes.size()) << " notes in " << score.barCount()
               << " bars, first note at tick " << (score.notes.empty() ? -1 : static_cast<int> (score.notes.front().tick)) << "\n";
        expect (made.error.isEmpty() && std::abs (score.tempo.bpmAt (0.0) - 100.0) < 0.5 && score.notes.size() == hits.size() && score.barCount() == 4
                    && ! score.notes.empty() && score.notes.front().tick == 0 && hvd::findNote (score, 0, "crash1") >= 0
                    && hvd::findNote (score, 960, "snare") >= 0 && ! score.hasSong() && std::abs (score.secondsOfTick (0.0)) < 1.0e-9,
                "playing with no song becomes a score: tempo found, the count-in bar left out, beat 0 at zero");

        // 짧게 친 것은 박자를 찾지 못한다: 프로그램 템포(120)로, 처음 친 것을 첫 박에 놓는다.
        const std::vector<hvd::PlayedHit> few { { 0.30, "kick", 1.0f, false },         { 0.55, "hihat_closed", 0.9f, false },
                                                { 0.80, "snare", 1.0f, false },        { 1.05, "hihat_closed", 0.9f, false },
                                                { 1.30, "kick", 1.0f, false },         { 1.80, "snare", 1.0f, false } };
        const auto small = makeFreeScoreFromHits (few, 120.0);
        expect (small.error.isEmpty() && small.score.notes.size() == 6 && std::abs (small.score.tempo.bpmAt (0.0) - 120.0) < 1.0e-6
                    && hvd::findNote (small.score, 0, "kick") >= 0 && hvd::findNote (small.score, 480, "hihat_closed") >= 0
                    && hvd::findNote (small.score, 960, "snare") >= 0 && hvd::findNote (small.score, 1920, "kick") >= 0
                    && hvd::findNote (small.score, 2880, "snare") >= 0,
                "a few hits with no song are set at the program tempo, the first hit on the first beat");
        expect (makeFreeScoreFromHits ({}, 120.0).error.isNotEmpty(), "no hits make no score");
    }

    {
        // 무엇을 받아 적게 되는지: 고른 악보의 곡이 열려 있으면 거기에 더하고, 다른 곡이 열려 있으면 그 곡의 새 악보,
        // 곡 없는 악보는 음표가 있으면 거기에 더하고 비어 있으면(열린 곡도 없으면) 친 것으로 채운다.
        using Kind = Session::ScoreRecording;
        session.selectScore (firstName);
        session.loadTrack (song);
        const auto onItsSong = session.getScoreRecordingTarget();
        session.loadTrack (other);
        session.selectScore (firstName);
        const auto onAnotherSong = session.getScoreRecordingTarget();

        session.newScore ("blank");
        const auto blankWithSong = session.getScoreRecordingTarget();
        session.unloadTrack();
        const auto blankAlone = session.getScoreRecordingTarget();
        session.changeScore ([] (hvd::Score& score) { score.notes.push_back ({ 0, "kick", 1.0f, 0, {} }); });
        const auto freeWithNotes = session.getScoreRecordingTarget();
        session.loadTrack (other);
        const auto freeWithNotesAndSong = session.getScoreRecordingTarget();
        session.removeScore();
        const auto noScore = session.getScoreRecordingTarget();
        session.unloadTrack();
        const auto nothing = session.getScoreRecordingTarget();

        expect (onItsSong == Kind::overdub && onAnotherSong == Kind::newForSong && blankWithSong == Kind::newForSong && blankAlone == Kind::freehand
                    && freeWithNotes == Kind::overdub && freeWithNotesAndSong == Kind::overdub && noScore == Kind::newForSong && nothing == Kind::none,
                "what gets written down follows the song and the score that are open");
        expect (session.startScoreRecording (0.0).isNotEmpty() && ! session.isScoreRecording(), "with no song and no score, writing down says why not");

        session.selectScore (firstName);
        session.loadTrack (song);

        // 마디 되풀이: 곡이 이어진 악보는 반주의 구간 반복이 그 마디들로 정해진다 (곡을 열면 그 곡의 가장 새 악보가 골라진다).
        const auto* opened = scores.getCurrent();
        const auto perBar = opened != nullptr ? static_cast<double> (opened->ticksPerBar()) : 3840.0;
        const auto wantedStart = opened != nullptr ? opened->secondsOfTick (perBar) : 0.0;
        const auto wantedEnd = opened != nullptr ? opened->secondsOfTick (3.0 * perBar) : 0.0;
        auto loopFirst = -1, loopLast = -1;
        const auto noneYet = ! session.getScoreLoop (loopFirst, loopLast);
        session.setScoreLoop (1, 2);
        auto& track = session.getTrack();
        report << "a loop of bars 2 and 3: the song loops " << juce::String (track.getLoopStart(), 3) << " ~ " << juce::String (track.getLoopEnd(), 3)
               << " s (bars start at " << juce::String (wantedStart, 3) << " and " << juce::String (wantedEnd, 3) << " s)\n";
        expect (opened != nullptr && session.isTrackOfScore() && noneYet && track.isLoopEnabled()
                    && std::abs (track.getLoopStart() - wantedStart) < 1.0e-6 && std::abs (track.getLoopEnd() - wantedEnd) < 1.0e-6
                    && session.getScoreLoop (loopFirst, loopLast) && loopFirst == 1 && loopLast == 2,
                "a loop of bars of a score with a song is the loop of the song over those bars");
        session.setScoreLoop (0, 0);
        expect (! track.isLoopEnabled() && ! session.getScoreLoop (loopFirst, loopLast), "and turning it off turns the loop of the song off");
        track.setLoop (0.0, 0.0, false);
    }
}
