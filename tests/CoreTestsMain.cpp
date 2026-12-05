// 코어 자동 테스트만 돌리는 콘솔 프로그램 (scripts/test.ps1). 본 프로그램의 `--coretests`와 같은 검사다.
//
//   hvd_core_tests [보고서 파일]
//   hvd_core_tests --tempofit <타격 파일>
//
// 결과를 화면에 적고, 보고서 파일을 주면 거기에도 쓴다. 모두 통과하면 0, 실패가 있으면 1, 보고서를 못 쓰면 2.
//
// --tempofit은 박자 찾기(hvd::fitTempo)를 실제 연주로 견줘 볼 때 쓴다. 타격 파일은 한 줄에 "초 악기"
// (악기는 kick, snare, hihat, ride, crash, tom_high, tom_mid, tom_floor)이고, "hint <BPM>" 줄로 알고 있는 템포를 줄 수 있다.
// 한 줄을 낸다: found bpm firstBeat division cell strength medianAbsMs

#include "CoreTests.h"

#include <cstdio>
#include <cwchar>
#include <filesystem>
#include <fstream>
#include <sstream>
#include <string>
#include <vector>

#include "core/TempoFit.h"

namespace
{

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

        if (hvd::DrumPart part; hvd::drumPartFromName (second, part))
            hits.push_back ({ std::stod (first), part });
    }

    const auto fit = hvd::fitTempo (hits, options);
    std::printf ("%d %.4f %.4f %d %.5f %.3f %.2f\n", fit.found ? 1 : 0, fit.map.bpmAt (0.0), fit.map.secondsAt (0.0),
                 fit.division, fit.cellSeconds, fit.strength, fit.medianAbsMs);
    return 0;
}

} // namespace

int wmain (int argc, wchar_t** argv)
{
    if (argc > 2 && std::wcscmp (argv[1], L"--tempofit") == 0)
        return fitTempoOfFile (argv[2]);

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
