// 악보 검사(checkScores)의 한 부분: 2. 악보 폴더, 3. 연주를 악보로, 4. 박자 고치기.

#include "ScoreCheckSupport.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "PlayLog.h"
#include "PracticeLog.h"
#include "ScoreDemo.h"
#include "ScoreImport.h"
#include "core/ScoreEdit.h"
#include "core/ScorePerform.h"

namespace
{

/** 검사에서 친 것으로 꾸밀 음표 하나. */
struct Planned
{
    std::int64_t tick = 0;
    std::string pad;
    float velocity = 1.0f;
    std::uint8_t flags = 0;
    int extras = 0;
};

/** 악보의 음표 하나하나가 곡의 어느 시각에 울리는지 (틱이 달라져도 이것은 그대로여야 한다). */
std::vector<double> timesOf (const hvd::Score& score)
{
    std::vector<double> times;

    for (const auto& note : score.notes)
        times.push_back (score.secondsOfTick (static_cast<double> (note.tick)));

    return times;
}

bool sameTimes (const std::vector<double>& a, const std::vector<double>& b)
{
    if (a.size() != b.size())
        return false;

    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::abs (a[i] - b[i]) > 1.0e-4)
            return false;

    return true;
}

} // namespace

void checkScoreStore (ScoreCheckContext& context)
{
    auto& report = context.report;
    const auto expect = [&context] (bool condition, const juce::String& what) { context.expect (condition, what); };
    const auto& root = context.root;
    const auto& keymapFile = context.keymapFile;
    const auto& song = context.song;
    const auto& other = context.other;
    const auto& scoresFolder = context.scoresFolder;
    const auto& first = context.first;

    //==============================================================================
    // 2. 악보 폴더: 더하고, 고르고, 고치고(백업), 되돌리고, 복제하고, 지운다. 곡을 열면 그 곡의 악보가 골라진다.
    Session::Options options;
    options.dataRoot = root;
    options.keymapFile = keymapFile;
    options.rememberSettings = false;
    options.startKeyboard = false;
    options.scoresFolder = scoresFolder;
    options.backupsFolder = root.getChildFile ("backups");
    options.playLogFolder = root.getChildFile ("logs");    // 아래 3에서 만드는 로그를 악보 화면이 읽는다. 이 세션은 남기지 않는다
    options.writePlayLog = false;

    context.session = std::make_unique<Session> (options);    // 7과 8까지 쓴다
    auto& session = *context.session;
    const auto& scores = session.getScores();
    session.getAudio().setOutputMuted (true);

    expect (scores.getCurrent() == nullptr && scores.getNames().isEmpty() && ! session.isTrackOfScore() && session.getScoreTick() < 0.0,
            "no score to begin with");
    expect (session.playScore (0.0).isNotEmpty() && ! session.isScoreAutoplaying(), "autoplay with no score says why not");

    context.firstName = juce::String::fromUTF8 ("검사 악보");    // 6이 쓴다
    const auto& firstName = context.firstName;
    expect (session.addScore (first, firstName).isEmpty() && scores.getCurrentName() == firstName
                && scoresFolder.getChildFile (firstName + ".json").existsAsFile() && scores.getCurrent() != nullptr && sameScore (*scores.getCurrent(), first),
            "a new score is saved under its name and chosen");
    expect (session.addScore (first, firstName).isEmpty() && scores.getCurrentName() == firstName + " 2" && scores.getNames().size() == 2,
            "a second score of the same name gets a number");
    expect (session.selectScore (firstName).isEmpty() && scores.getCurrentName() == firstName, "a score is chosen by its file name");
    expect (session.selectScore ("no such score").isNotEmpty() && scores.getCurrentName() == firstName, "a score that cannot be read leaves the chosen one");

    const auto firstFile = scores.getCurrentFile();
    const auto serialBefore = scores.getSerial();
    expect (session.changeScore ([] (hvd::Score& score) { score.notes.push_back ({ 1920, "kick", 0.8f, 0, {} }); }).isEmpty()
                && scores.getCurrent()->notes.size() == first.notes.size() + 1 && scores.getSerial() != serialBefore
                && firstFile.loadFileAsString().contains ("[1920, \"kick\", 0.8]"),
            "an edit is saved at once");

    const auto backups = session.getBackups().list (firstFile);
    expect (backups.size() == 1, "the score as it was before the edit is kept as a backup");

    if (! backups.empty())
        expect (session.restoreScoreBackup (backups.front().file).isEmpty() && sameScore (*scores.getCurrent(), first)
                    && session.getBackups().list (firstFile).size() == 2,
                "the backup restores the score, and the edited one is kept too");

    expect (scores.labelOf (firstName) == firstName && scores.findForSong (song).isNotEmpty() && scores.findForSong (other).isEmpty(),
            "scores are found by the song they belong to");

    {
        // 음악 폴더를 옮긴 곡: 이름과 크기가 같으면 같은 곡이다.
        const auto moved = root.getChildFile ("moved").getChildFile (song.getFileName());
        moved.getParentDirectory().createDirectory();
        expect (song.copyFileTo (moved) && scores.findForSong (moved).isNotEmpty(), "a song moved to another folder still finds its score");
    }

    {
        // MIDI로 내보내고 그 파일을 들여오면 곡 없는 새 악보가 골라진다 (꾸밈음, 더블·롤, 뒤따르는 타격은 저마다 음표가 된다).
        const auto midiFile = root.getChildFile ("from session.mid");
        const auto namesBefore = scores.getNames().size();
        const auto exported = session.exportScoreAsMidi (midiFile).isEmpty() && midiFile.existsAsFile();
        const auto imported = exported && session.importScoreFromMidi (midiFile).isEmpty();
        const auto* made = scores.getCurrent();

        expect (imported && scores.getNames().size() == namesBefore + 1 && scores.getCurrentName() == "from session" && made != nullptr
                    && ! made->hasSong() && made->notes.size() == hvd::strokesOf (first).size() && hvd::findNote (*made, 0, "kick") >= 0
                    && hvd::findNote (*made, 3840 * 3 + 960, "crash1") >= 0 && std::abs (made->tempo.bpmAt (0.0) - 123.5) < 0.001,
                "the chosen score goes out as a MIDI file, and a MIDI file comes in as a new score");
        session.removeScore();
        session.selectScore (firstName);
    }

    const auto copyName = juce::String::fromUTF8 ("검사 사본");
    expect (session.duplicateScore (copyName).isEmpty() && scores.getCurrentName() == copyName && scores.getCurrent()->name == copyName.toStdString()
                && scores.getNames().size() == 3,
            "a score is duplicated under a new name");
    expect (session.removeScore().isEmpty() && scores.getCurrent() == nullptr && scores.getNames().size() == 2
                && ! scoresFolder.getChildFile (copyName + ".json").exists(),
            "the chosen score is removed");

    // 곡을 열면 그 곡의 악보가 골라지고 템포가 맞춰진다. 다른 곡을 열어도 고른 악보는 그대로다.
    expect (session.loadTrack (song).isEmpty() && scores.getCurrent() != nullptr && session.isTrackOfScore()
                && std::abs (session.getEngine().getTempo() - 123.5f) < 0.01f,
            "opening a song chooses its score and sets the tempo");
    expect (session.loadTrack (other).isEmpty() && scores.getCurrent() != nullptr && ! session.isTrackOfScore() && session.getScoreTick() < 0.0,
            "opening another song keeps the score but does not follow it");

    //==============================================================================
    // 3. 연주를 악보로: 템포 96, 첫 박이 2초인 곡에 맞춰 16마디를 친 로그를 만든다. 조금씩 흔들리고 8ms쯤 늦게 친다.
    const hvd::TempoMap grid (96.0, 2.0);
    std::vector<Planned> plan;

    for (int b = 0; b < 16; ++b)
    {
        const auto base = static_cast<std::int64_t> (b) * 3840;
        const auto fillBar = b == 7, tripletBar = b == 11;

        for (int i = 0; i < 8; ++i)
            if (! (fillBar && i >= 4) && ! (tripletBar && i >= 6))
                plan.push_back ({ base + i * 480, "hihat_closed", 0.9f, 0, 0 });

        plan.push_back ({ base, "kick", 1.0f, 0, 0 });

        if (b % 4 == 0)
            plan.push_back ({ base, "crash1", 1.0f, 0, b == 12 ? 3 : 0 });    // 넷째 크래시는 누르고 있어 이어진다 (스웰)

        plan.push_back ({ base + 960, "snare", 1.0f, b == 9 ? hvd::ScoreNote::flam : std::uint8_t { 0 }, 0 });

        if (b == 5)
            plan.push_back ({ base + 1680, "snare", 0.3f, hvd::ScoreNote::ghost, 0 });

        if (fillBar)
        {
            for (int i = 0; i < 8; ++i)
                plan.push_back ({ base + 1920 + i * 240, "snare", 0.9f, 0, 0 });
        }
        else
        {
            plan.push_back ({ base + 1920, "kick", 1.0f, 0, 0 });
            plan.push_back ({ base + 2400, "kick", 1.0f, 0, 0 });

            if (tripletBar)
            {
                for (int i = 0; i < 3; ++i)
                    plan.push_back ({ base + 2880 + i * 320, "snare", 0.9f, 0, 0 });
            }
            else
            {
                plan.push_back ({ base + 2880, "snare", 1.0f, 0, 0 });
            }
        }
    }

    std::stable_sort (plan.begin(), plan.end(), [] (const Planned& a, const Planned& b) { return a.tick != b.tick ? a.tick < b.tick : a.pad < b.pad; });

    const auto logFolder = root.getChildFile ("logs");
    juce::File logFile;

    {
        struct Line
        {
            double song = 0.0;
            std::string pad;
            float velocity = 1.0f;
            bool generated = false;
        };

        std::vector<Line> lines;
        std::uint32_t seed = 12345;

        for (const auto& note : plan)
        {
            seed = seed * 1664525u + 1013904223u;
            const auto jitter = (static_cast<double> (seed >> 8) / static_cast<double> (1u << 24) - 0.5) * 0.024;    // ±12ms
            const auto at = grid.secondsAt (static_cast<double> (note.tick) / hvd::ticksPerBeat) + 0.008 + jitter;

            // 플램은 플램 키로 친 것처럼: 누른 때의 여린 타격과 28ms 뒤의 본타 (이어서 낸 타격)
            if ((note.flags & hvd::ScoreNote::flam) != 0)
            {
                lines.push_back ({ at - 0.028, note.pad, note.velocity * 0.35f, false });
                lines.push_back ({ at, note.pad, note.velocity, true });
                continue;
            }

            lines.push_back ({ at, note.pad, note.velocity, false });

            for (int i = 0; i < note.extras; ++i)
                lines.push_back ({ at + 0.06 * (i + 1), note.pad, note.velocity * 0.8f, true });
        }

        std::stable_sort (lines.begin(), lines.end(), [] (const Line& a, const Line& b) { return a.song < b.song; });

        PlayLog log;
        log.start (logFolder);
        expect (log.begin(), "a log file for the score check was made");
        logFile = log.getFile();

        log.write (PlayLog::Line (100.0, "start").integer ("version", 3).text ("time", "2026-12-05T21:00:00.000+09:00"));
        log.write (PlayLog::Line (100.0, "track").text ("file", song.getFullPathName()).number ("length", 60.0, 3));
        log.write (PlayLog::Line (100.0, "play").number ("song", 0.0, 4).number ("speed", 1.0, 3));

        for (const auto& line : lines)
        {
            PlayLog::Line hit (100.0 + line.song, "hit");
            hit.text ("pad", juce::String (line.pad)).number ("v", line.velocity, 3).text ("src", "key").text ("key", "KeyD").number ("song", line.song, 4);

            if (line.generated)
                hit.integer ("gen", 1);

            log.write (hit);
        }

        log.stop();
    }

    const auto takes = readPracticeTakes (logFile);
    expect (takes.size() == 1, "the log reads as one take");

    if (takes.size() == 1)
    {
        const auto hits = readTakeHits (takes[0]);
        const auto generated = static_cast<int> (std::count_if (hits.begin(), hits.end(), [] (const hvd::PlayedHit& hit) { return hit.generated; }));
        expect (generated == 4 && hits.size() == plan.size() + 4, "the hits of the take are read with pad, strength and the generated mark");

        const auto made = makeScoreFromTake (takes[0], song, 0.0, nullptr);
        const auto bpm = made.score.tempo.bpmAt (0.0);
        report << "score from a take: " << (made.error.isNotEmpty() ? made.error : juce::String ("made")) << ", " << juce::String (bpm, 2) << " BPM, first beat "
               << juce::String (made.score.tempo.secondsAt (0.0), 3) << " s, notes " << static_cast<int> (made.score.notes.size()) << " of "
               << static_cast<int> (plan.size()) << ", lean " << juce::String (made.leanMs, 1) << " ms, uncertain " << made.numUncertain
               << ", merged " << made.numMerged << "\n";

        expect (made.error.isEmpty() && std::abs (bpm - 96.0) < 0.1, "the tempo is found from the hits");
        expect (made.score.songFile == song.getFullPathName().toStdString() && made.score.songSize == song.getSize()
                    && made.score.name == song.getFileNameWithoutExtension().toStdString(),
                "the score is tied to the song and named after it");

        // 음표가 친 자리의 칸에 놓였는지: 박 격자가 마디째 밀려 있어도 되지만(첫 박의 자리는 짐작이다) 박 안의 자리는 같아야 한다.
        auto placed = made.score.notes.size() == plan.size();
        std::int64_t shift = 0;

        if (placed && ! plan.empty())
        {
            shift = made.score.notes.front().tick - plan.front().tick;

            for (std::size_t i = 0; i < plan.size() && placed; ++i)
            {
                const auto& note = made.score.notes[i];
                placed = note.tick - plan[i].tick == shift && note.pad == plan[i].pad && note.flags == plan[i].flags
                      && static_cast<int> (note.extras.size()) == plan[i].extras && std::abs (note.velocity - plan[i].velocity) < 0.01f;
            }
        }

        report << "bar lines moved by " << juce::String (static_cast<double> (shift) / 960.0, 2) << " beats\n";
        expect (placed, "every hit lands in the cell it was played in: triplets, a flam, a ghost note and a held swell included");
        expect (shift % 3840 == 0, "the first beat of the bar is found (kick and crash on one, snare on two and four)");
        expect (made.numUncertain == 0 && made.numMerged == 0, "no hit is close to a cell boundary, none is merged away");

        // 화면에서 하듯 가져온다: 저장되고 골라진다. 템포를 절반으로 고쳐 두면 같은 곡을 다시 가져올 때 그 박자를 이어 쓴다.
        ScoreImport imported;
        expect (importTakeAsScore (session, takes[0], &imported).isEmpty() && scores.getCurrent() != nullptr
                    && scores.getCurrentName() == song.getFileNameWithoutExtension() && ! imported.reusedGrid,
                "a take is brought in as a score and chosen");

        session.changeScore ([] (hvd::Score& score) { hvd::scaleTempo (score, 0.5); });
        expect (importTakeAsScore (session, takes[0], &imported).isEmpty() && imported.reusedGrid
                    && std::abs (scores.getCurrent()->tempo.bpmAt (0.0) - 48.0) < 0.05,
                "bringing in the same song again keeps the beat that was set by hand");
    }

    //==============================================================================
    // 4. 박자 고치기: 템포를 두 배·절반으로 보거나 마디줄을 밀어도 음표가 울리는 시각은 그대로다.
    {
        auto edited = makeDemoScore ({});
        const auto before = edited;
        const auto times = timesOf (edited);

        hvd::scaleTempo (edited, 2.0);
        expect (std::abs (edited.tempo.bpmAt (0.0) - 240.0) < 1.0e-6 && edited.notes[1].tick == before.notes[1].tick * 2
                    && edited.barCount() == before.barCount() * 2 && sameTimes (timesOf (edited), times),
                "double tempo: twice the ticks and bars, the same times");
        hvd::scaleTempo (edited, 0.5);
        expect (sameScore (edited, before), "halving it again gives the score back");

        hvd::shiftBarLines (edited, 1);
        auto lowest = edited.notes.front().tick;
        auto moved = true;

        for (std::size_t i = 0; i < edited.notes.size(); ++i)
        {
            lowest = std::min (lowest, edited.notes[i].tick);
            moved = moved && (edited.notes[i].tick - before.notes[i].tick + 960) % 3840 == 0;
        }

        expect (lowest >= 0 && moved && sameTimes (timesOf (edited), times) && edited.marks.front().bar == 1,
                "bar lines moved a beat later: a bar is added in front, every note a beat earlier in its bar, the same times");

        hvd::shiftBarLines (edited, -1);
        expect (sameTimes (timesOf (edited), times) && (edited.notes.front().tick - before.notes.front().tick) % 3840 == 0,
                "moved back a beat: the notes are where they were in their bars");
    }
}
