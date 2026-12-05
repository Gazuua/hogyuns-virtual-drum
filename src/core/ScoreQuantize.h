#pragma once

#include <string>
#include <vector>

#include "Score.h"
#include "TempoMap.h"

namespace hvd
{

/** 친 타격 하나 (연주 로그에서 읽은 것, 또는 받아 적는 동안 엔진이 낸 것). */
struct PlayedHit
{
    double seconds = 0.0;       // 곡 안의 위치. 곡 없이 쳤으면 박 격자와 같은 시계의 초
    std::string pad;            // 패드 id
    float velocity = 1.0f;
    bool generated = false;     // 사람이 누른 때가 아니라 이어서 낸 타격: 더블·플램·드래그의 뒤 타, 반복·버즈 롤·스웰의 둘째 타부터
};

struct QuantizeOptions
{
    int division = 4;               // 박의 칸 수: 2(8분음표), 4(16분음표), 8(32분음표). 셋잇단 느낌의 곡은 3이나 6. 960을 나누지 못하는 수는 4로 본다
    bool allowTriplets = true;      // 셋잇단이 훨씬 잘 맞는 박은 그 박만 3칸으로 놓는다
    bool removeLean = true;         // 평소에 빠르거나 늦는 만큼(가운뎃값)을 먼저 뺀다
    float ghostBelow = 0.5f;        // 세기가 이 아래면 고스트 표시를 단다
};

struct QuantizeResult
{
    std::vector<ScoreNote> notes;   // tick 순, 같은 틱에서는 pad 순
    double leanMs = 0.0;            // 먼저 뺀 치우침 (양수면 늦게 치는 편)
    int numUncertain = 0;           // 칸의 경계 가까이에서 친 음표 수 (ScoreNote::uncertain)
    int numMerged = 0;              // 같은 칸의 같은 패드라 하나로 합친 타격 수
};

/** 친 것을 박 격자의 칸에 맞춰 악보의 음표로 만든다 (정박 보정). tempo가 격자를 정한다 (박 0이 틱 0).

    1. 사람이 친 타격(generated가 아닌 것)이 가장 가까운 칸에서 벗어난 정도의 가운뎃값을 구해 모든 타격에서 뺀다 (removeLean).
       사람이 친 것이 여덟 번보다 적으면 재지 않는다.
    2. 사람이 친 타격을 박마다 가장 가까운 칸에 놓는다. 칸은 박을 division으로 나눈 것이고,
       allowTriplets이면 그 박의 타격들이 3칸(셋잇단)에 훨씬 잘 맞을 때만 그 박을 3칸으로 놓는다:
       셋잇단의 둘째·셋째 자리(박의 1/3, 2/3)에 모두 타격이 놓이고, 3칸에서 벗어난 정도(절댓값의 합)가 division 칸에서 벗어난 정도의 60% 아래일 때.
       두 격자의 자리가 가까우면(빠른 곡, 잔 칸) 가르기 어렵다. 박의 1/3 자리와 가장 가까운 division 칸 사이가 40ms보다 좁으면
       그 비율만큼 기준을 낮추고, 20ms보다 좁으면 3칸으로 놓지 않는다.
       박의 경계(다음 박의 첫 칸)에 더 가까운 타격은 다음 박에 놓는다.
    3. 같은 칸에 같은 패드가 둘이면 센 쪽만 남긴다 (numMerged). 다만 40ms 안에 여리게-세게로 이어 친 둘은 플램이다:
       센 쪽 하나에 ScoreNote::flam을 단다 (numMerged에는 세지 않는다).
    4. 이어서 낸 타격(generated)은 칸에 놓지 않는다. 같은 패드의 바로 앞 음표(사람이 친 것)에 extras로 붙인다
       (afterMs = 그 음표를 친 때로부터의 간격). 붙일 음표가 없으면(그 음표나 거기에 붙은 타격이 0.5초 안에 없다) 버린다.
       같은 칸에서 합쳐져 사라진 타격에 이어진 것은 남은 음표에 붙인다 (남은 음표보다 먼저 난 것은 버린다).
       키 하나로 치는 플램과 드래그는 꾸밈음이 사람이 친 타격이고 본음이 이어서 낸 타격이다. 앞 타격의 50ms 안에 더 세게 이어진
       타격(둘까지)은 extras로 붙이지 않고, 음표에 flam을 달고 세기를 그 타격의 것으로 바꾼다.
       그 뒤로도 50ms 안에 타격이 이어지면 점점 세지는 롤이다: 모두 extras로 둔다.
    5. 세기는 친 그대로 둔다. ghostBelow보다 여리면 ScoreNote::ghost를 단다.
    6. 놓인 칸까지의 거리가 칸 길이의 35%를 넘으면(옆 칸과 헷갈릴 만하면) ScoreNote::uncertain을 단다.

    tempo가 유효하지 않으면 빈 결과를 돌려준다. 틱이 음수인 음표(첫 마디 앞에서 친 것)도 그대로 돌려준다.
*/
QuantizeResult quantizeHits (const std::vector<PlayedHit>& hits, const TempoMap& tempo, const QuantizeOptions& options = {});

} // namespace hvd
