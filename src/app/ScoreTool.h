#pragma once

#include <juce_core/juce_core.h>

/** --makescore: 연주 로그의 연주를 악보로 만들어 본다 (화면의 [연주 가져오기]와 같은 길).
    all이면 로그 폴더의 연주(minimumHits타 이상)를 모두 만들어 한 줄씩 적는다 (out을 주었으면 그 폴더에 take-<번호>.json으로도 적는다). 아니면 logFile(비어 있으면 연주가 있는 가장 최근 로그)의
    take번째 연주(1부터, 0이면 마지막)를 만들고, out을 주었으면 악보 파일로 적는다. 보고서를 돌려준다. */
struct ScoreToolOptions
{
    juce::File dataRoot, logFile, out;
    int take = 0;
    bool all = false;
    int minimumHits = 300;
};

juce::String runScoreTool (const ScoreToolOptions& options, bool& ok);
