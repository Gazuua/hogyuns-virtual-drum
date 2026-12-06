#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include "DrumParts.h"
#include "Score.h"

namespace hvd
{

/** 음표 머리의 모양. */
enum class NoteHead : std::uint8_t
{
    normal,          // 둥근 머리 (북)
    cross,           // × (심벌, 사이드스틱)
    circledCross,    // 동그라미 친 × (하이햇 반열림)
    diamond          // ◇ (라이드 벨)
};

/** 패드가 오선의 어디에 어떤 머리로 놓이는지. */
struct StaffPlace
{
    int step = 0;                         // 가운데 줄이 0, 줄과 칸을 번갈아 위로 +1. 맨 윗줄 4, 맨 아랫줄 -4
    NoteHead head = NoteHead::normal;
    bool openMark = false;                // 머리 위(기둥 끝 위)에 ○ (하이햇 열림, 풋 스플래시)
    DrumPart part = DrumPart::snare;      // 머리 색을 고르는 악기 묶음
    bool known = true;                    // 어느 악기인지 짐작하지 못해 가운데 줄에 놓았으면 false
};

/** 표준 드럼 악보의 자리를 따른다 (위에서부터):
        차이나 8 ×, 크래시 2 7 ×, 크래시 1(과 그 밖의 크래시) 6 ×,
        하이햇 5 (닫힘 ×, 반열림 동그라미 친 ×, 열림 ×와 ○), 라이드 4 (× / 벨 ◇),
        탐 1(high) 3, 탐 2(mid) 2, 스네어 1 (림샷도. 사이드스틱은 ×), 플로어 탐 -1, 로우 탐 -2, 킥 -3,
        하이햇 페달 -5 × (풋 스플래시는 ×와 ○).
    표준 패드가 아니면 이름으로 짐작한 악기(instrumentOfPad, drumPartOfPad)의 자리에 놓고, 이름에 든 낱말로 위의 갈래를 고른다
    (open·half, pedal·foot·splash, bell, stick, 탐의 low·4, 크래시의 2). 악기를 모르면 가운데 줄 (known = false). */
StaffPlace staffPlaceOf (std::string_view padId) noexcept;

//==============================================================================
/** 기둥 하나에 달린 머리 하나. */
struct LaidHead
{
    StaffPlace place;
    bool ghost = false;         // 괄호
    bool uncertain = false;     // 옅게 표시할 것 (보정이 애매했던 음표)
    int note = -1;              // Score::notes에서의 번호
};

/** 한 칸에 함께 놓인 음표들: 기둥 하나. 기둥은 모두 위로 올린다. */
struct LaidChord
{
    int slot = 0;               // 박 안의 칸 (0 ~ division - 1)
    int length = 1;             // 그리는 길이(칸 수): 다음 음표나 박의 끝까지에서, 음표 하나로 적을 수 있는 가장 긴 값
    int beams = 0;              // 꼬리 수: 0(4분음표), 1(8분), 2(16분), 3(32분)
    bool dotted = false;        // 점음표
    bool accent = false;        // 머리 가운데 하나라도 악센트면
    bool flam = false;          // 꾸밈음 하나
    bool drag = false;          // 꾸밈음 둘 (flam보다 먼저 본다)
    int slashes = 0;            // 기둥의 사선: 1 = 더블(표시이거나 뒤따르는 타격 하나), 3 = 롤(표시이거나 뒤따르는 타격 둘 이상)
    std::vector<LaidHead> heads;    // 아래에서 위로 (step 순)
};

struct LaidRest
{
    int slot = 0;
    int beams = 0;              // 0(4분쉼표), 1(8분), 2(16분), 3(32분)
    bool dotted = false;
};

/** 박 하나에 그릴 것. 박 안의 음표들은 꼬리(빔)로 잇는다. */
struct LaidBeat
{
    int division = 4;           // 이 박의 칸 수: 4(16분), 8(32분), 3(셋잇단 8분), 6(여섯잇단). 겹박자에서는 3(8분), 6(16분), 2·4·8(잇단음표)
    int tuplet = 0;             // 꼬리 위에 적을 잇단음표의 숫자. 0이면 잇단음표가 아니다
    std::vector<LaidChord> chords;    // slot 순
    std::vector<LaidRest> rests;      // slot 순. 박에 음표가 없으면 4분쉼표 하나 (겹박자는 점4분쉼표)

    bool isTuplet() const noexcept    { return tuplet != 0; }
};

struct LaidBar
{
    std::vector<LaidBeat> beats;      // 마디의 박 수만큼
};

/** 악보의 마디들을 조판한다: firstBar부터 numBars개 (악보의 끝을 넘는 마디는 쉼표만 든 마디로 채운다).
    음표가 줄 세워져 있지 않아도 된다 (LaidHead::note는 늘 Score::notes의 번호다).

    박마다:
    1. 칸 수를 정한다. 그 박의 음표가 모두 16분음표 자리(240틱의 배수)면 4, 아니고 모두 셋잇단 자리(320)면 3,
       모두 32분음표 자리(120)면 8, 모두 여섯잇단 자리(160)면 6. 어느 것도 아니면 가장 가까운 16분음표 자리로 옮겨 4로 그린다
       (박의 끝에 가까운 것도 다음 박으로 넘기지 않고 마지막 칸에 둔다).
    2. 같은 칸의 음표를 기둥 하나(LaidChord)로 묶는다. 머리는 staffPlaceOf의 자리에, 아래에서 위로.
    3. 길이는 다음 기둥이나 박의 끝까지다. 음표 하나로 적을 수 없는 길이는 그보다 짧은 가장 긴 값으로 적는다
       (쉼표로 메우지 않는다: 드럼은 음 길이가 없다).
         4칸 박: 1 = 16분(꼬리 2), 2 = 8분(1), 3 = 점8분(1, 점), 4 = 4분(0)
         8칸 박: 1 = 32분(3), 2 = 16분(2), 3 = 점16분(2, 점), 4·5 = 8분(1), 6·7 = 점8분(1, 점), 8 = 4분(0)
         3칸 박: 1 = 셋잇단 8분(1), 2 = 셋잇단 4분(0), 3 = 4분(0)
         6칸 박: 1 = 여섯잇단 16분(2), 2·3 = 셋잇단 8분(1), 4·5 = 셋잇단 4분(0), 6 = 4분(0)
    4. 첫 기둥 앞이 비어 있으면 쉼표로 채운다 (긴 값부터. 점쉼표는 쓰지 않는다).
         4칸 박: 1칸 = 16분쉼표, 2칸 = 8분쉼표, 3칸 = 8분쉼표 + 16분쉼표
         8칸 박: 같은 식으로 8분(4칸), 16분(2칸), 32분(1칸) 쉼표
         3칸·6칸 박: 빈 칸마다 그 칸 길이의 쉼표 (셋잇단 8분쉼표, 여섯잇단 16분쉼표)
       박에 음표가 없으면 4분쉼표 하나 (slot 0).
    겹박자(Score::compound: 6/8, 9/8, 12/8)에서는 박이 점4분음표다. 칸 수는 3(8분음표), 6(16분음표), 2, 4, 8 순으로 보고,
    어느 것도 아니면 가장 가까운 16분음표 자리(6칸)로 옮긴다. 3칸·6칸 박은 잇단음표가 아니다:
         3칸 박: 1 = 8분(꼬리 1), 2 = 4분(0), 3 = 점4분(0, 점)
         6칸 박: 1 = 16분(2), 2 = 8분(1), 3 = 점8분(1, 점), 4·5 = 4분(0), 6 = 점4분(0, 점)
    2칸·4칸·8칸 박은 그 숫자의 잇단음표로 적는다 (셋의 자리에 둘, 넷). 빈 박은 점4분쉼표 하나다.

    5. accent·flam·drag는 그 칸의 음표 가운데 하나라도 표시가 있으면 켠다. slashes는 그 칸의 음표 가운데 가장 큰 값이다
       (롤 표시나 extras 둘 이상이면 3, 더블 표시나 extras 하나면 1).
*/
std::vector<LaidBar> layoutBars (const Score& score, int firstBar, int numBars);

} // namespace hvd
