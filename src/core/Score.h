#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <string>
#include <vector>

#include "TempoMap.h"

namespace hvd
{

/** 악보에서 자리를 세는 단위: 박(4분음표) 하나가 960틱이다.
    16분음표 240, 셋잇단 8분음표 320, 32분음표 120, 여섯잇단 16분음표 160. */
inline constexpr int ticksPerBeat = 960;

/** 음표 하나를 친 뒤에 이어지는 타격 (더블의 둘째 타, 버즈 롤, 스웰).
    칸에 맞추지 않고 친 그대로의 간격으로 둔다. 자동연주가 그대로 다시 낸다. */
struct ScoreExtraHit
{
    float afterMs = 0.0f;      // 음표의 자리에서 얼마나 뒤인지
    float velocity = 1.0f;
};

/** 악보의 음표 하나: 어느 칸에 어느 패드를 얼마나 세게. 드럼은 음 길이가 없어서 놓인 자리만 있다. */
struct ScoreNote
{
    static constexpr std::uint8_t flam = 1;         // 꾸밈음이 앞에 붙는다
    static constexpr std::uint8_t uncertain = 2;    // 보정할 때 칸의 경계 가까이에서 친 것 (옆 칸일 수 있다)
    static constexpr std::uint8_t accent = 4;       // 악센트 표시. 자동연주가 그 음표를 더 세게 친다
    static constexpr std::uint8_t ghost = 8;        // 고스트 노트 (괄호)
    static constexpr std::uint8_t roll = 16;        // 롤: 그려진 길이만큼 잘게 이어 친다 (기둥의 사선 셋)
    static constexpr std::uint8_t diddle = 32;      // 더블: 그려진 길이를 둘로 나눠 두 번 친다 (기둥의 사선 하나)
    static constexpr std::uint8_t drag = 64;        // 드래그: 꾸밈음 둘이 앞에 붙는다

    std::int64_t tick = 0;     // 악보의 처음(첫 마디의 첫 박)부터
    std::string pad;           // 패드 id ("snare", "hihat_closed" …)
    float velocity = 1.0f;     // 0 ~ 1
    std::uint8_t flags = 0;
    std::vector<ScoreExtraHit> extras;
};

/** 크레센도·디크레센도 (오선 아래의 쐐기). from부터 to 앞까지의 음표가 점점 세지거나 여려진다.
    크레센도는 여리게 시작해 끝에서 제 세기가 되고, 디크레센도는 제 세기에서 시작해 여려진다 (ScorePerform.h의 hairpinGainAt). */
struct ScoreHairpin
{
    std::int64_t from = 0, to = 0;    // 틱. to는 구간에 들지 않는다
    bool louder = true;               // true면 크레센도, false면 디크레센도
};

/** 구간 이름표 ("인트로", "A", "사비"). 그 마디 위에 적는다. */
struct ScoreMark
{
    int bar = 0;               // 0부터
    std::string text;
};

/** 드럼 악보 하나.

    틱 0이 첫 마디의 첫 박이고 tempo의 박 0이다. 곡에 이어진 악보는 tempo가 곡 안의 시각과 박을 잇는다
    (연주에서 찾은 템포와 첫 박). 곡이 없는 악보는 tempo의 템포만 쓰고 박 0이 0초다.
*/
struct Score
{
    std::string name;

    std::string songFile;          // 이어진 곡의 경로. 없으면 빈 글
    std::int64_t songSize = 0;     // 그 파일의 크기 (옮긴 곡을 알아보는 데 쓴다)
    double songSeconds = 0.0;      // 곡 길이

    TempoMap tempo { 120.0, 0.0 };

    /** 겹박자 (6/8, 9/8, 12/8): 박이 점4분음표다. 박을 셋으로 나눈 칸이 8분음표, 여섯으로 나눈 칸이 16분음표로 적힌다
        (잇단음표가 아니다). 틱과 템포는 그대로 박(960틱)으로 세고, 그리는 법과 박자표만 달라진다. */
    bool compound = false;

    int numBars = 0;               // 마디 수. 음표가 놓인 마지막 마디보다 작으면 그 마디까지로 본다
    std::vector<ScoreNote> notes;  // tick 순, 같은 틱에서는 pad 순 (sortNotes)
    std::vector<ScoreMark> marks;  // bar 순
    std::vector<ScoreHairpin> hairpins;    // from 순. 서로 겹치지 않는다 (ScoreEdit.h의 addHairpin이 지킨다)

    bool hasSong() const noexcept                 { return ! songFile.empty(); }
    int beatsPerBar() const noexcept              { return std::max (1, tempo.beatsPerBar); }
    int ticksPerBar() const noexcept              { return beatsPerBar() * ticksPerBeat; }

    /** 박자표의 위와 아래: 홑박자는 박 수 / 4, 겹박자는 (박 수 × 3) / 8. */
    int signatureTop() const noexcept             { return compound ? beatsPerBar() * 3 : beatsPerBar(); }
    int signatureBottom() const noexcept          { return compound ? 8 : 4; }

    /** 틱이 든 마디 (0부터). 틱 0 앞은 음수 마디다. */
    int barOfTick (std::int64_t tick) const noexcept
    {
        return static_cast<int> (std::floor (static_cast<double> (tick) / static_cast<double> (ticksPerBar())));
    }

    /** 마디 수: numBars와 음표가 놓인 마지막 마디 가운데 큰 쪽. 적어도 1. */
    int barCount() const noexcept
    {
        auto last = 0;

        for (const auto& note : notes)
            last = std::max (last, barOfTick (note.tick) + 1);

        return std::max ({ 1, numBars, last });
    }

    /** 틱 → 곡 안의 시각(초). 곡이 없는 악보에서는 처음부터 흐른 시간이다. */
    double secondsOfTick (double tick) const noexcept
    {
        return tempo.secondsAt (tick / ticksPerBeat);
    }

    /** 곡 안의 시각(초) → 틱(소수). */
    double tickOfSeconds (double seconds) const noexcept
    {
        return tempo.beatAt (seconds) * ticksPerBeat;
    }

    /** 음표를 tick 순으로, 같은 틱에서는 pad 순으로 줄 세운다. */
    void sortNotes()
    {
        std::stable_sort (notes.begin(), notes.end(), [] (const ScoreNote& a, const ScoreNote& b)
        {
            return a.tick != b.tick ? a.tick < b.tick : a.pad < b.pad;
        });
    }
};

} // namespace hvd
