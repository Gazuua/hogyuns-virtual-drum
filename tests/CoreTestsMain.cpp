// 코어 자동 테스트만 돌리는 콘솔 프로그램 (scripts/test.ps1). 본 프로그램의 `--coretests`와 같은 검사다.
//
//   hvd_core_tests [보고서 파일]
//
// 결과를 화면에 적고, 보고서 파일을 주면 거기에도 쓴다. 모두 통과하면 0, 실패가 있으면 1, 보고서를 못 쓰면 2.

#include "CoreTests.h"

#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>

int wmain (int argc, wchar_t** argv)
{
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
