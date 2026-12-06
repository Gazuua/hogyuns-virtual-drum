// 코어 자동 테스트만 돌리는 콘솔 프로그램 (scripts/test.ps1). 본 프로그램의 `--coretests`와 같은 검사다.
//
//   hvd_core_tests [보고서 파일]
//   hvd_core_tests --tempofit <타격 파일>
//   hvd_core_tests --quantize <타격 파일>
//
// 결과를 화면에 적고, 보고서 파일을 주면 거기에도 쓴다. 모두 통과하면 0, 실패가 있으면 1, 보고서를 못 쓰면 2.
//
// --tempofit은 박자 찾기(hvd::fitTempo)를 실제 연주로 견줘 볼 때 쓴다. 타격 파일은 한 줄에 "초 악기"
// (악기는 kick, snare, hihat, ride, crash, tom_high, tom_mid, tom_floor)이고, "hint <BPM>" 줄로 알고 있는 템포를,
// "follow 1" 줄로 템포가 바뀌는 곡을 따라가게(TempoFitOptions::followTempoChanges) 할 수 있다.
// 첫 줄: found bpm firstBeat division cell strength medianAbsMs beatsPerBar anchors
// 기준점이 여럿이면 이어서 기준점마다 한 줄: anchor seconds beat bpm
//
// --quantize는 정박 보정(hvd::quantizeHits)의 결과를 글 악보로 본다. 타격 파일은 한 줄에 "초 패드 세기 [gen]"
// (gen은 이어서 낸 타격)이고, "tempo <BPM> <첫 박의 초>" 줄이 없으면 사람이 친 타격에서 템포를 찾는다.
// "division <칸 수>" 줄로 박의 칸 수(기본 4)를 정한다.
// 첫 줄: bpm firstBeat notes uncertain merged leanMs, 이어서 division과 다른 칸 수로 놓은 박의 수
//   (3칸, 4칸, 3칸 가운데 이어진 줄을 보고 바꾼 것, 8칸, 6칸)
// 이어서 마디마다 악기 묶음별 한 줄. 박 사이는 빈칸이고 박은 조판과 같은 칸 수(16분음표 넷, 셋잇단이면 셋)로 적는다:
//   x 음표, o 고스트, f 플램, r 뒤따르는 타격이 있는 음표, ? 애매한 음표, . 없음

#include "CoreTests.h"

#include <array>
#include <cstdio>
#include <cstdlib>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <string_view>
#include <vector>

#include "core/DrumParts.h"
#include "core/ScoreLayout.h"
#include "core/ScoreQuantize.h"
#include "core/TempoFit.h"

namespace
{

/** 글 악보의 한 칸에 적을 글자. 한 칸에 같은 악기 묶음의 음표가 둘이면 marks에서 앞선 것을 적는다. */
constexpr std::string_view marks = "?rfxo.";

char markOf (const hvd::ScoreNote& note) noexcept
{
    if ((note.flags & hvd::ScoreNote::uncertain) != 0)    return '?';
    if (! note.extras.empty())                            return 'r';
    if ((note.flags & hvd::ScoreNote::flam) != 0)         return 'f';
    if ((note.flags & hvd::ScoreNote::ghost) != 0)        return 'o';

    return 'x';
}

int quantizeFile (const std::filesystem::path& path)
{
    std::ifstream file (path);

    if (! file)
    {
        std::fputs ("could not read the hits\n", stderr);
        return 2;
    }

    std::vector<hvd::PlayedHit> hits;
    hvd::QuantizeOptions options;
    hvd::TempoMap tempo;
    std::string line;

    while (std::getline (file, line))
    {
        std::istringstream words (line);
        std::string first;

        if (! (words >> first))
            continue;

        if (first == "tempo")
        {
            auto bpm = 0.0, firstBeat = 0.0;

            if (words >> bpm >> firstBeat)
                tempo = hvd::TempoMap (bpm, firstBeat);

            continue;
        }

        if (first == "division")
        {
            words >> options.division;
            continue;
        }

        // 초로 시작하지 않는 줄은 건너뛴다.
        char* end = nullptr;
        hvd::PlayedHit hit;
        hit.seconds = std::strtod (first.c_str(), &end);

        if (end == first.c_str() || *end != '\0' || ! (words >> hit.pad >> hit.velocity))
            continue;

        std::string mark;
        hit.generated = (words >> mark) && mark == "gen";
        hits.push_back (std::move (hit));
    }

    if (! tempo.isValid())
    {
        std::vector<hvd::TempoFitHit> played;

        for (const auto& hit : hits)
            if (hvd::DrumPart part; ! hit.generated && hvd::drumPartOfPad (hit.pad, part))
                played.push_back ({ hit.seconds, part });

        const auto fit = hvd::fitTempo (played);

        if (! fit.found)
        {
            std::fputs ("could not find the tempo\n", stderr);
            return 1;
        }

        tempo = fit.map;
    }

    const auto result = hvd::quantizeHits (hits, tempo, options);
    std::printf ("%.4f %.4f %d %d %d %.2f  %d %d %d %d %d\n", tempo.bpmAt (0.0), tempo.secondsAt (0.0), static_cast<int> (result.notes.size()),
                 result.numUncertain, result.numMerged, result.leanMs,
                 result.numTripletBeats, result.numStraightBeats, result.numRunBeats, result.numThirtySecondBeats, result.numSextupletBeats);

    if (result.notes.empty())
        return 0;

    hvd::Score score;
    score.tempo = tempo;
    score.notes = result.notes;

    const auto firstBar = score.barOfTick (score.notes.front().tick);
    const auto bars = hvd::layoutBars (score, firstBar, score.barOfTick (score.notes.back().tick) - firstBar + 1);

    constexpr std::size_t numRows = hvd::numDrumParts + 1;    // 악기 묶음 여덟과 그 밖의 패드

    for (std::size_t bar = 0; bar < bars.size(); ++bar)
    {
        std::array<std::string, numRows> rows;
        std::array<bool, numRows> used {};

        for (const auto& beat : bars[bar].beats)
        {
            const auto start = rows[0].empty() ? std::size_t (0) : rows[0].size() + 1;

            for (auto& row : rows)
            {
                row.resize (start, ' ');
                row.append (static_cast<std::size_t> (beat.division), '.');
            }

            for (const auto& chord : beat.chords)
            {
                for (const auto& head : chord.heads)
                {
                    const auto row = head.place.known ? static_cast<std::size_t> (head.place.part) : numRows - 1;
                    auto& cell = rows[row][start + static_cast<std::size_t> (chord.slot)];
                    const auto mark = markOf (score.notes[static_cast<std::size_t> (head.note)]);

                    if (marks.find (mark) < marks.find (cell))
                        cell = mark;

                    used[row] = true;
                }
            }
        }

        // 마디 번호는 1부터. 타격이 없는 묶음의 줄은 적지 않고, 마디 사이는 한 줄 띈다.
        auto printed = false;

        for (std::size_t row = 0; row < numRows; ++row)
        {
            if (! used[row])
                continue;

            std::printf ("%4d %-9s |%s|\n", firstBar + static_cast<int> (bar) + 1,
                         row + 1 < numRows ? hvd::drumPartName (static_cast<hvd::DrumPart> (row)) : "other", rows[row].c_str());
            printed = true;
        }

        if (printed)
            std::fputs ("\n", stdout);
    }

    return 0;
}

int fitTempoOfFile (const std::filesystem::path& path)
{
    std::ifstream file (path);

    if (! file)
    {
        std::fputs ("could not read the hits\n", stderr);
        return 2;
    }

    std::vector<hvd::TempoFitHit> hits;
    hvd::TempoFitOptions options;
    std::string line;

    while (std::getline (file, line))
    {
        std::istringstream words (line);
        std::string first, second;

        if (! (words >> first >> second))
            continue;

        if (first == "hint")
        {
            options.hintBpm = std::stod (second);
            continue;
        }

        if (first == "follow")
        {
            options.followTempoChanges = second != "0";
            continue;
        }

        if (hvd::DrumPart part; hvd::drumPartFromName (second, part))
            hits.push_back ({ std::stod (first), part });
    }

    const auto fit = hvd::fitTempo (hits, options);
    const auto& anchors = fit.map.getAnchors();
    std::printf ("%d %.4f %.4f %d %.5f %.3f %.2f %d %d\n", fit.found ? 1 : 0, fit.map.bpmAt (0.0), fit.map.secondsAt (0.0),
                 fit.division, fit.cellSeconds, fit.strength, fit.medianAbsMs, fit.map.beatsPerBar, static_cast<int> (anchors.size()));

    if (anchors.size() > 1)
        for (const auto& anchor : anchors)
            std::printf ("anchor %.4f %.3f %.4f\n", anchor.seconds, anchor.beat, anchor.bpm);

    return 0;
}

} // namespace

int wmain (int argc, wchar_t** argv)
{
    if (argc > 2 && std::wcscmp (argv[1], L"--tempofit") == 0)
        return fitTempoOfFile (argv[2]);

    if (argc > 2 && std::wcscmp (argv[1], L"--quantize") == 0)
        return quantizeFile (argv[2]);

    std::string log;
    const auto failures = hvd::runCoreTests (log);
    std::fwrite (log.data(), 1, log.size(), stdout);

    if (argc > 1)
    {
        std::ofstream report (std::filesystem::path (argv[1]), std::ios::binary);
        report << log;

        if (! report)
        {
            std::fputs ("could not write the report\n", stderr);
            return 2;
        }
    }

    return failures == 0 ? 0 : 1;
}
