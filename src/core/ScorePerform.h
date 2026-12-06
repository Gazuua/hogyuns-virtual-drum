#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <vector>

#include "Score.h"

namespace hvd
{

/** 악보의 음표가 실제로 내는 타격들. 자동연주, 악보 영상, MIDI 내보내기가 함께 쓴다 (strokesOf).

    음표 하나는 제자리의 타격 하나를 내고, 표시에 따라 타격이 더해진다.
    - 플램: 30ms 앞에 0.4배 세기의 꾸밈음 하나. 드래그: 70ms와 35ms 앞에 0.35배 세기의 꾸밈음 둘.
    - 더블: 그려진 길이의 절반 뒤에 한 번 더 친다 (0.9배).
    - 롤: 그려진 길이를 60ms쯤의 간격으로 고르게 나눠 이어 친다 (둘째 타부터 0.85배). 적어도 두 번.
    - 뒤따르는 타격(extras: 친 것을 받아 적은 롤·스웰)이 있으면 더블·롤 표시 대신 그것을 친 간격 그대로 낸다.
    - 악센트: 꾸밈음이 아닌 타격을 1.3배로 친다. 세기가 1을 넘을 수 있다 (엔진은 가장 센 레이어를 그만큼 더 크게 낸다).
    - 크레센도·디크레센도: 타격마다 그 자리의 배율(hairpinGainAt)을 곱한다.

    "그려진 길이"는 그 음표에서 다음 음표(어느 악기든)나 박의 끝까지다. 조판이 음표의 길이를 정하는 것과 같아서,
    4분음표에 단 롤은 한 박을, 16분음표에 단 롤은 그 한 칸을 채운다.
*/
struct ScoreStroke
{
    double seconds = 0.0;     // 악보의 시각 (곡이 이어진 악보는 곡 안의 위치)
    float velocity = 1.0f;    // 엔진에 넘길 세기
    int note = -1;            // Score::notes의 번호
    bool grace = false;       // 꾸밈음
    bool first = false;       // 음표의 제자리 타격 (꾸밈음도, 뒤따르는 타격도 아니다)
};

namespace perform
{

inline constexpr double flamGraceSeconds = 0.03;
inline constexpr float flamGraceScale = 0.4f;
inline constexpr double dragGraceSeconds[] = { 0.07, 0.035 };
inline constexpr float dragGraceScale = 0.35f;
inline constexpr float diddleScale = 0.9f;
inline constexpr double rollStrokeSeconds = 0.06;
inline constexpr float rollScale = 0.85f;
inline constexpr int mostRollStrokes = 48;
inline constexpr float accentBoost = 1.3f;
inline constexpr float hairpinFloor = 0.35f;    // 크레센도가 시작하는(디크레센도가 끝나는) 세기의 배율
inline constexpr float mostVelocity = 1.5f;     // 넘길 수 있는 가장 큰 세기

} // namespace perform

/** 그 자리(틱)의 크레센도·디크레센도 배율. 쐐기 밖은 1.
    크레센도는 hairpinFloor배에서 시작해 끝에서 1배가 되고, 디크레센도는 1배에서 hairpinFloor배로 간다.
    들리는 크기가 고르게 바뀌도록 dB로 곧게 잇는다. */
inline float hairpinGainAt (const Score& score, double tick) noexcept
{
    for (const auto& hairpin : score.hairpins)
    {
        if (tick < static_cast<double> (hairpin.from) || tick >= static_cast<double> (hairpin.to) || hairpin.to <= hairpin.from)
            continue;

        const auto progress = (tick - static_cast<double> (hairpin.from)) / static_cast<double> (hairpin.to - hairpin.from);
        return static_cast<float> (std::pow (static_cast<double> (perform::hairpinFloor), hairpin.louder ? 1.0 - progress : progress));
    }

    return 1.0f;
}

/** 음표의 "그려진 길이"(틱): 다음 음표(틱이 더 큰 것, 어느 악기든)나 박의 끝까지.
    sortedTicks는 악보의 음표들이 놓인 틱을 줄 세운 것이다 (같은 값이 여럿이어도 된다). */
inline std::int64_t drawnLengthOf (std::int64_t tick, const std::vector<std::int64_t>& sortedTicks) noexcept
{
    const auto beatStart = static_cast<std::int64_t> (std::floor (static_cast<double> (tick) / ticksPerBeat)) * ticksPerBeat;
    auto end = beatStart + ticksPerBeat;

    if (const auto next = std::upper_bound (sortedTicks.begin(), sortedTicks.end(), tick); next != sortedTicks.end())
        end = std::min (end, *next);

    return std::max<std::int64_t> (1, end - tick);
}

/** 롤 하나가 그 길이(초)를 몇 번으로 나눠 치는지: 간격이 60ms에 가장 가깝게, 적어도 두 번. */
inline int rollStrokesFor (double lengthSeconds) noexcept
{
    return std::clamp (static_cast<int> (std::lround (lengthSeconds / perform::rollStrokeSeconds)), 2, perform::mostRollStrokes);
}

/** 악보가 내는 타격들을 시각 순으로 돌려준다. 음표가 줄 세워져 있지 않아도 된다. */
inline std::vector<ScoreStroke> strokesOf (const Score& score)
{
    std::vector<std::int64_t> ticks;
    ticks.reserve (score.notes.size());

    for (const auto& note : score.notes)
        ticks.push_back (note.tick);

    std::sort (ticks.begin(), ticks.end());

    std::vector<ScoreStroke> strokes;
    strokes.reserve (score.notes.size() + score.notes.size() / 4);

    for (std::size_t i = 0; i < score.notes.size(); ++i)
    {
        const auto& note = score.notes[i];
        const auto index = static_cast<int> (i);
        const auto tick = static_cast<double> (note.tick);
        const auto seconds = score.secondsOfTick (tick);
        const auto boost = (note.flags & ScoreNote::accent) != 0 ? perform::accentBoost : 1.0f;

        // 그 시각의 타격 하나: 그 자리의 크레센도 배율을 곱한다.
        const auto add = [&] (double at, float velocity, bool grace, bool first = false)
        {
            const auto gain = hairpinGainAt (score, first ? tick : score.tickOfSeconds (at));
            strokes.push_back ({ at, std::clamp (velocity * gain, 0.0f, perform::mostVelocity), index, grace, first });
        };

        add (seconds, note.velocity * boost, false, true);

        if ((note.flags & ScoreNote::drag) != 0)
        {
            for (const auto before : perform::dragGraceSeconds)
                add (seconds - before, note.velocity * perform::dragGraceScale, true);
        }
        else if ((note.flags & ScoreNote::flam) != 0)
        {
            add (seconds - perform::flamGraceSeconds, note.velocity * perform::flamGraceScale, true);
        }

        if (! note.extras.empty())
        {
            for (const auto& extra : note.extras)
                add (seconds + static_cast<double> (extra.afterMs) / 1000.0, extra.velocity * boost, false);
        }
        else if ((note.flags & (ScoreNote::roll | ScoreNote::diddle)) != 0)
        {
            const auto length = score.secondsOfTick (tick + static_cast<double> (drawnLengthOf (note.tick, ticks))) - seconds;
            const auto isRoll = (note.flags & ScoreNote::roll) != 0;
            const auto count = isRoll ? rollStrokesFor (length) : 2;
            const auto scale = isRoll ? perform::rollScale : perform::diddleScale;

            for (int k = 1; k < count; ++k)
                add (seconds + length * static_cast<double> (k) / static_cast<double> (count), note.velocity * scale * boost, false);
        }
    }

    std::stable_sort (strokes.begin(), strokes.end(), [] (const ScoreStroke& a, const ScoreStroke& b) { return a.seconds < b.seconds; });
    return strokes;
}

} // namespace hvd
