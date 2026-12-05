#pragma once

#include <array>
#include <vector>

#include "DrumParts.h"
#include "TempoMap.h"

namespace hvd
{

/** 키를 누르고 있어서 엔진이 이어 치는 타격(롤, 스웰)은 같은 키·패드의 타격이 이보다 촘촘하게 잇따른다(초).
    사람이 키 하나를 이렇게 빨리 거듭 누를 수는 없으므로, 이런 타격은 박자를 잴 때 뺀다.
    연주 로그 version 3부터는 이어서 낸 타격에 gen이 적혀 있어, 이 짐작은 그 전 로그를 읽을 때만 쓴다. */
inline constexpr double heldRollGapSeconds = 0.09;

/** 곡에 맞춰 친 타격 하나 (연주 로그에서 읽은 것). */
struct PracticeHit
{
    double seconds = 0.0;     // 곡 안의 위치
    DrumPart part = DrumPart::snare;
    float speed = 1.0f;       // 그때의 재생 속도. 느리게 틀고 쳤으면 1보다 작다
};

/** 박자를 볼 때 묶는 악기. 탐 셋은 하나로 본다. */
enum class PracticeGroup : std::uint8_t { kick = 0, snare, hihat, ride, crash, toms };

constexpr int numPracticeGroups = 6;

PracticeGroup practiceGroupOf (DrumPart part) noexcept;

/** 타격 무리의 박자 통계.

    차이 = 친 시각 - 박 격자에서 가장 가까운 칸. 음수는 빠름, 양수는 늦음이다.
    곡을 느리게 틀고 쳤어도 실제로 흐른 시간(ms)으로 센다.
*/
struct TimingStats
{
    int count = 0;
    float medianMs = 0.0f;         // 가운뎃값: 빠르거나 늦는 경향
    float lowMs = 0.0f;            // 10%째 값
    float highMs = 0.0f;           // 90%째 값
    float withinPercent = 0.0f;    // ±tightMs 안에 든 비율 (0 ~ 100)

    /** 흩어진 정도: 가운데 80%가 퍼져 있는 폭의 절반. */
    float spreadMs() const noexcept    { return (highMs - lowMs) * 0.5f; }
};

/** 곡의 한 구간(마디 몇 개)의 통계. */
struct PracticeSection
{
    double startSeconds = 0.0;
    double endSeconds = 0.0;
    TimingStats stats;
};

struct PracticeReport
{
    static constexpr float tightMs = 20.0f;    // 이 안이면 박에 맞았다고 본다 (2026-11-28 30에서 좁힘)

    int gridPerBeat = 4;                       // 박 하나를 몇 칸으로 봤는지. 셋잇단 느낌의 곡은 3, 아니면 4(16분음표)
    std::vector<float> offsetsMs;              // 타격마다의 차이 (넘겨받은 타격과 같은 순서)
    TimingStats all;
    std::array<TimingStats, numPracticeGroups> groups;
    std::vector<PracticeSection> sections;     // 곡의 흐름. 친 것이 있는 구간만, 시간 순
};

/** 차이(ms)들의 통계를 낸다. */
TimingStats timingStatsOf (std::vector<float> offsetsMs, float tightMs = PracticeReport::tightMs);

/** 친 것을 곡의 박 격자와 견준다. 격자가 없으면(map.isValid()가 false) 빈 보고서를 돌려준다.
    gridPerBeat는 박 하나의 칸 수(셋잇단 느낌이면 3, 아니면 4), barsPerSection은 "곡의 흐름"에서 한 구간으로 묶을 마디 수다.
    구간은 박 0(첫 마디의 첫 박)부터 센다. */
PracticeReport analysePractice (const std::vector<PracticeHit>& hits, const TempoMap& map, int gridPerBeat = 4, int barsPerSection = 4);

} // namespace hvd
