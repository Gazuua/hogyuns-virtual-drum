#include "PracticeStats.h"

#include <algorithm>
#include <cmath>

namespace hvd
{

namespace
{

/** 정렬된 값들에서 fraction(0 ~ 1)째 값. 사이에 놓이면 이웃한 두 값을 잇는다. */
float quantile (const std::vector<float>& sorted, double fraction) noexcept
{
    if (sorted.empty())
        return 0.0f;

    const auto position = fraction * static_cast<double> (sorted.size() - 1);
    const auto below = static_cast<std::size_t> (position);
    const auto above = std::min (below + 1, sorted.size() - 1);
    const auto weight = static_cast<float> (position - static_cast<double> (below));
    return sorted[below] + (sorted[above] - sorted[below]) * weight;
}

} // namespace

PracticeGroup practiceGroupOf (DrumPart part) noexcept
{
    switch (part)
    {
        case DrumPart::kick:     return PracticeGroup::kick;
        case DrumPart::snare:    return PracticeGroup::snare;
        case DrumPart::hihat:    return PracticeGroup::hihat;
        case DrumPart::ride:     return PracticeGroup::ride;
        case DrumPart::crash:    return PracticeGroup::crash;
        case DrumPart::tomHigh:
        case DrumPart::tomMid:
        case DrumPart::tomFloor: return PracticeGroup::toms;
    }

    return PracticeGroup::toms;
}

TimingStats timingStatsOf (std::vector<float> offsetsMs, float tightMs)
{
    TimingStats stats;
    stats.count = static_cast<int> (offsetsMs.size());

    if (offsetsMs.empty())
        return stats;

    std::sort (offsetsMs.begin(), offsetsMs.end());
    stats.medianMs = quantile (offsetsMs, 0.5);
    stats.lowMs = quantile (offsetsMs, 0.1);
    stats.highMs = quantile (offsetsMs, 0.9);

    const auto within = std::count_if (offsetsMs.begin(), offsetsMs.end(), [tightMs] (float value) { return std::abs (value) <= tightMs; });
    stats.withinPercent = 100.0f * static_cast<float> (within) / static_cast<float> (offsetsMs.size());
    return stats;
}

PracticeReport analysePractice (const std::vector<PracticeHit>& hits, const TempoMap& map, int gridPerBeat, int barsPerSection)
{
    PracticeReport report;

    if (! map.isValid())
        return report;

    report.gridPerBeat = std::max (1, gridPerBeat);
    report.offsetsMs.reserve (hits.size());

    const auto grid = static_cast<double> (report.gridPerBeat);
    const auto beatsPerSection = static_cast<double> (std::max (1, barsPerSection) * std::max (1, map.beatsPerBar));

    struct Placed
    {
        long section = 0;
        float offsetMs = 0.0f;
    };

    std::vector<Placed> placed;
    placed.reserve (hits.size());
    std::array<std::vector<float>, numPracticeGroups> byGroup;

    for (const auto& hit : hits)
    {
        const auto position = map.beatAt (hit.seconds);
        const auto cells = position * grid;
        const auto speed = static_cast<double> (std::clamp (hit.speed, 0.25f, 4.0f));

        // 격자 칸에서 벗어난 만큼을 곡의 시간으로 바꾸고, 재생 속도로 나눠 실제로 흐른 시간으로 만든다.
        const auto offsetMs = static_cast<float> ((cells - std::round (cells)) / grid * map.beatSecondsAt (hit.seconds) * 1000.0 / speed);

        report.offsetsMs.push_back (offsetMs);
        byGroup[static_cast<std::size_t> (practiceGroupOf (hit.part))].push_back (offsetMs);
        placed.push_back ({ static_cast<long> (std::floor (position / beatsPerSection)), offsetMs });
    }

    report.all = timingStatsOf (report.offsetsMs);

    for (std::size_t group = 0; group < byGroup.size(); ++group)
        report.groups[group] = timingStatsOf (byGroup[group]);

    // 곡의 흐름: 구간(마디 몇 개)마다 따로 센다.
    std::vector<long> sectionNumbers;

    for (const auto& item : placed)
        sectionNumbers.push_back (item.section);

    std::sort (sectionNumbers.begin(), sectionNumbers.end());
    sectionNumbers.erase (std::unique (sectionNumbers.begin(), sectionNumbers.end()), sectionNumbers.end());

    for (const auto number : sectionNumbers)
    {
        std::vector<float> offsets;

        for (const auto& item : placed)
            if (item.section == number)
                offsets.push_back (item.offsetMs);

        PracticeSection section;
        const auto firstBeat = static_cast<double> (number) * beatsPerSection;
        section.startSeconds = map.secondsAt (firstBeat);
        section.endSeconds = map.secondsAt (firstBeat + beatsPerSection);
        section.stats = timingStatsOf (std::move (offsets));
        report.sections.push_back (section);
    }

    return report;
}

} // namespace hvd
