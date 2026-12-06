#pragma once

#include <juce_core/juce_core.h>

#include "core/Score.h"

/** 자체 검사의 한 부분 (ScoreCheck.cpp): 악보를 파일로 적고 읽기, 악보 폴더 다루기, 연주 로그의 연주를 악보로 만들기,
    박자 고치기, 곡과 잇기, 자동연주, 악보 화면과 연주 화면의 악보 줄, 종이 악보(PDF와 그림). 임시 폴더에 작은 킷과 곡을 만들어 세션을 따로 연다.
    소리 장치가 열리지 않으면 자동연주의 타이밍 검사는 건너뛴다 (실패로 세지 않는다). */
bool checkScores (const juce::File& temp, juce::String& report);

/** 화면을 찍어 볼 때 쓰는 보기 악보 (--screenshot --score demo): 48마디, 120 BPM, 첫 박이 2초.
    악보에 나올 수 있는 표기를 두루 넣었다 (심벌과 북, 열림·반열림, 고스트, 악센트, 플램, 롤, 셋잇단, 32분음표, 애매한 음표, 구간 이름표).
    song을 주면 그 곡에 이어 둔다. */
hvd::Score makeDemoScore (const juce::File& song);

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
