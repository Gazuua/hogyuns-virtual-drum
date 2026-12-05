#pragma once

#include <juce_core/juce_core.h>

#include <vector>

#include "PracticeLog.h"
#include "core/Score.h"
#include "core/ScoreQuantize.h"

class Session;

/** 연주 하나(연주 로그에서 읽은 것)로 만든 악보. */
struct ScoreImport
{
    hvd::Score score;
    juce::String error;         // 비어 있지 않으면 만들지 못했다
    int numUncertain = 0;       // 칸의 경계 가까이에서 쳐서 옆 칸일 수 있는 음표
    int numMerged = 0;          // 같은 칸의 같은 패드라 하나로 합친 타격
    int numReplayed = 0;        // 같은 곳을 다시 쳐서 뺀 앞의 타격
    double leanMs = 0.0;        // 먼저 뺀 치우침
    bool reusedGrid = false;    // 같은 곡의 악보에서 박 격자를 가져왔다
    int division = 4;           // 박을 나눈 칸 수 (셋잇단 느낌의 곡은 3)

    // 드문 칸을 가려 본 값 (hvd::QuantizeResult)
    double rareCellShare = 0.5, rareCellWidth = 0.5;
    double spreadMs = 0.0;      // 치는 때의 흔들림 (표준편차)
};

/** 같은 곳을 여러 번 쳤으면(구간 반복, 되감아 다시 치기) 마지막에 친 것만 남긴다.
    hits는 친 순서다 (곡의 자리가 seconds). 곡의 자리가 1초 넘게 뒤로 가면 다시 치기 시작한 것으로 보고, 그때부터 친 곳
    (가장 앞 자리 ~ 가장 뒤 자리)에 앞서 쳐 둔 것을 지운다. 지운 타격 수를 돌려준다. */
int keepLastPasses (std::vector<hvd::PlayedHit>& hits);

/** 연주를 악보로 만든다: 사람이 친 타격에서 템포와 첫 박을 찾고(hvd::fitTempo) 칸에 맞춰 음표로 바꾼다(hvd::quantizeHits).

    song은 그 연주의 원래 곡이다 (악보에 이어 둔다). hintBpm은 알고 있는 템포(두 배·절반을 고를 때 쓴다, 모르면 0).
    sameSong은 같은 곡의 다른 악보다: 찾은 템포가 그 악보의 템포와 맞으면(두 배·절반도) 그 악보의 박 격자를 그대로 쓴다.
    사용자가 박자를 고쳐 둔 것(두 배·절반, 마디줄)이 새로 가져온 악보에도 이어진다.
    같은 곳을 여러 번 친 연주는 마지막에 친 것으로 적는다 (keepLastPasses). 셋잇단 느낌의 곡은 박을 셋으로 나눠 놓는다.
    첫 마디 앞에서 친 것이 있으면 첫 마디를 마디 단위로 앞당겨 모든 음표가 악보 안에 들게 한다. */
ScoreImport makeScoreFromTake (const PracticeTake& take, const juce::File& song, double hintBpm, const hvd::Score* sameSong);

/** 연주를 악보로 만들어 저장하고 고른다. 실패하면 이유를 돌려준다. made에 만든 결과를 받을 수 있다. */
juce::String importTakeAsScore (Session& session, const PracticeTake& take, ScoreImport* made = nullptr);
