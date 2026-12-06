#include "ScoreTool.h"

#include <algorithm>
#include <cmath>

#include "BackingLibrary.h"
#include "PracticeLog.h"
#include "ScoreFile.h"
#include "ScoreImport.h"
#include "Text.h"
#include "core/ScoreLayout.h"

juce::String runScoreTool (const ScoreToolOptions& options, bool& ok)
{
    juce::String report;
    BackingLibrary backings (options.dataRoot);
    ok = true;

    // 연주 하나를 악보로 만들고 한 줄로 적는다.
    const auto describe = [&backings] (const PracticeTake& take, const juce::File& out, bool& made)
    {
        const auto song = backings.getOriginalFile (take.song);
        const auto result = makeScoreFromTake (take, song, backings.getTempoHint (song), nullptr);
        juce::String line;
        made = result.error.isEmpty();

        if (! made)
            return "not made: " + result.error;

        const auto& score = result.score;
        auto beats = 0, tripletBeats = 0, flams = 0, ghosts = 0, withExtras = 0, extras = 0;

        for (const auto& bar : hvd::layoutBars (score, 0, score.barCount()))
        {
            for (const auto& beat : bar.beats)
            {
                beats += beat.chords.empty() ? 0 : 1;
                tripletBeats += ! beat.chords.empty() && beat.isTuplet() ? 1 : 0;
            }
        }

        for (const auto& note : score.notes)
        {
            flams += (note.flags & hvd::ScoreNote::flam) != 0 ? 1 : 0;
            ghosts += (note.flags & hvd::ScoreNote::ghost) != 0 ? 1 : 0;
            withExtras += note.extras.empty() ? 0 : 1;
            extras += static_cast<int> (note.extras.size());
        }

        // 박자표와 기준점 수. 템포가 바뀌는 곡으로 읽었으면(기준점이 여럿) 가장 느린 템포와 가장 빠른 템포도 적는다.
        const auto& anchors = score.tempo.getAnchors();
        const auto [slowest, fastest] = std::minmax_element (anchors.begin(), anchors.end(),
                                                             [] (const hvd::TempoAnchor& a, const hvd::TempoAnchor& b) { return a.bpm < b.bpm; });
        juce::String meter;
        meter << score.beatsPerBar() << "/4, " << static_cast<int> (anchors.size()) << (anchors.size() == 1 ? " anchor" : " anchors");

        if (anchors.size() > 1)
            meter << " " << juce::String (slowest->bpm, 2) << " ~ " << juce::String (fastest->bpm, 2) << " BPM";

        const auto notes = static_cast<int> (score.notes.size());
        line << juce::String (score.tempo.bpmAt (0.0), 2) << " BPM, first beat " << juce::String (score.tempo.secondsAt (0.0), 3) << " s, " << meter << ", "
             << score.barCount() << " bars, " << notes << " notes of " << take.numPlayed << " hits, uncertain " << result.numUncertain
             << " (" << juce::String (100.0 * result.numUncertain / juce::jmax (1, notes), 1) << "%), merged " << result.numMerged
             << ", replayed " << result.numReplayed << ", lean " << juce::String (result.leanMs, 1) << " ms, "
             << result.division << " cells a beat, triplet beats " << tripletBeats << " of " << beats
             << ", beats set in other cells: 3 x " << result.numTripletBeats << " (" << result.numRunBeats << " by runs), 4 x " << result.numStraightBeats
             << ", 8 x " << result.numThirtySecondBeats << ", 6 x " << result.numSextupletBeats
             << ", flams " << flams << ", ghosts " << ghosts << ", notes with followers " << withExtras << " (" << extras << " hits)"
             << ", rare cells " << juce::String (100.0 * result.rareCellShare, 1) << "% width " << juce::String (result.rareCellWidth, 2)
             << " spread " << juce::String (result.spreadMs, 1) << " ms";

        if (out != juce::File())
            line << (writeScoreFile (out, score) ? ", written" : ", NOT WRITTEN");

        // 사람이 친 타격이 8분음표 하나(16분음표 두 칸) 안의 어디에 놓였는지: 16분음표 칸의 10분의 1마다 센 것.
        // 0과 10 둘레가 8분음표 자리와 그 사이의 16분음표 자리다. 그 사이(5, 15 둘레)가 두꺼우면 칸을 잘못 고르기 쉽다.
        int phases[20] {};
        auto timed = 0;

        auto taken = readTakeHits (take);
        keepLastPasses (taken);

        for (const auto& hit : taken)
        {
            if (hit.generated)
                continue;

            const auto cells = score.tempo.beatAt (hit.seconds - result.leanMs / 1000.0) * 4.0;
            const auto inEighth = cells - 2.0 * std::floor (cells / 2.0);    // 0 ~ 2
            ++phases[juce::jlimit (0, 19, static_cast<int> (std::floor (inEighth * 10.0 + 0.5)) % 20)];
            ++timed;
        }

        line << "\n    place in the eighth, per mille:";

        for (const auto count : phases)
            line << " " << juce::roundToInt (1000.0 * count / juce::jmax (1, timed));

        return line;
    };

    auto logs = options.dataRoot.getChildFile ("logs").findChildFiles (juce::File::findFiles, false, "play-*.jsonl");
    logs.sort();

    if (options.all)
    {
        auto number = 0;

        for (const auto& log : logs)
        {
            for (const auto& take : readPracticeTakes (log, options.minimumHits))
            {
                // out을 주었으면 그 폴더에 take-<번호>.json으로 적는다.
                auto made = false;
                const auto file = options.out != juce::File() ? options.out.getChildFile ("take-" + juce::String (number + 1).paddedLeft ('0', 2) + ".json")
                                                              : juce::File();
                report << "take " << ++number << " (" << log.getFileName() << "): " << describe (take, file, made) << "\n";
            }
        }

        report << number << " takes\n";
        return report;
    }

    auto logFile = options.logFile;

    if (logFile == juce::File())
        for (int i = logs.size(); --i >= 0 && logFile == juce::File();)
            if (! readPracticeTakes (logs[i]).empty())
                logFile = logs[i];

    const auto takes = readPracticeTakes (logFile);
    const auto index = options.take > 0 ? options.take - 1 : static_cast<int> (takes.size()) - 1;

    if (! juce::isPositiveAndBelow (index, static_cast<int> (takes.size())))
    {
        ok = false;
        return "FAILED: no such take in " + logFile.getFileName() + " (" + juce::String (static_cast<int> (takes.size())) + " takes)\n";
    }

    report << "log " << logFile.getFileName() << ", take " << index + 1 << " of " << static_cast<int> (takes.size()) << "\n"
           << describe (takes[static_cast<std::size_t> (index)], options.out, ok) << "\n";
    return report;
}
