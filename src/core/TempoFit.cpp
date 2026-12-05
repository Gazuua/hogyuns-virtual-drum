#include "TempoFit.h"

#include <algorithm>
#include <array>
#include <cmath>

namespace hvd
{

namespace
{

constexpr double twoPi = 6.283185307179586476925;

constexpr std::size_t minimumHits = 24;
constexpr double minimumSpan = 4.0;    // 초

// 칸의 길이를 이 범위에서 찾는다: 250 BPM의 16분음표 ~ 60 BPM의 8분음표.
constexpr double shortestCell = 0.060, longestCell = 0.500;

// 간격 표: 이 길이 안의 타격 쌍마다 간격을 센다.
constexpr double maxLag = 8.0, lagBin = 0.002;
constexpr double candidateRatio = 1.003;    // 후보 길이를 이 비율로 늘려 가며 훑는다
constexpr std::size_t numCandidates = 4;
constexpr std::size_t scanHits = 1500;      // 후보를 다듬을 때 쓰는 타격 수의 한도

// 박을 이만큼으로 나눈 눈금으로 마디 안의 자리를 센다. 칸은 이 눈금의 3 ~ 48배다.
constexpr int unitsPerBeat = 24, unitsPerBar = unitsPerBeat * 4;

/** 타격들이 주기 period의 한 위상에 모인 정도(0 ~ 1)와 그 위상(라디안). */
struct Resultant
{
    double length = 0.0;
    double phase = 0.0;
};

Resultant resultantOf (const std::vector<double>& times, double period) noexcept
{
    if (times.empty() || period <= 0.0)
        return {};

    const auto turn = twoPi / period;
    auto re = 0.0, im = 0.0;

    for (const auto time : times)
    {
        re += std::cos (time * turn);
        im += std::sin (time * turn);
    }

    return { std::hypot (re, im) / static_cast<double> (times.size()), std::atan2 (im, re) };
}

/** 타격이 많으면 고르게 솎는다. */
std::vector<double> thinned (const std::vector<double>& times, std::size_t limit)
{
    if (times.size() <= limit)
        return times;

    const auto stride = (times.size() + limit - 1) / limit;
    std::vector<double> result;
    result.reserve (limit + 1);

    for (std::size_t i = 0; i < times.size(); i += stride)
        result.push_back (times[i]);

    return result;
}

/** 타격 사이의 간격들이 뚜렷하게 되풀이되는 길이를 몇 개 고른다 (뚜렷한 순).

    8초 안의 타격 쌍마다 간격을 2ms 칸에 세고, 후보 길이마다 그 표가 그 주기로 출렁이는 정도(코사인 성분)를 잰다.
    타격이 고르게 흩어져 있을 때 나올 만큼은 미리 뺀다.
*/
std::vector<double> findCellCandidates (const std::vector<double>& times)
{
    const auto numBins = static_cast<std::size_t> (maxLag / lagBin);
    std::vector<double> table (numBins, 0.0);
    auto tableSum = 0.0;

    for (std::size_t i = 0; i < times.size(); ++i)
    {
        for (std::size_t j = i + 1; j < times.size(); ++j)
        {
            const auto lag = times[j] - times[i];

            if (lag >= maxLag)
                break;

            if (const auto bin = static_cast<std::size_t> (lag / lagBin); bin < numBins)
            {
                const auto weight = 1.0 - lag / maxLag;    // 먼 간격일수록 가볍게
                table[bin] += weight;
                tableSum += weight;
            }
        }
    }

    // 고르게 흩어진 타격이면 칸마다 (1 - 간격 / 최대)에 비례해 쌓인다. 그만큼을 뺀다.
    auto windowSum = 0.0;

    for (std::size_t bin = 0; bin < numBins; ++bin)
        windowSum += 1.0 - (static_cast<double> (bin) + 0.5) * lagBin / maxLag;

    for (std::size_t bin = 0; bin < numBins; ++bin)
        table[bin] -= tableSum / windowSum * (1.0 - (static_cast<double> (bin) + 0.5) * lagBin / maxLag);

    struct Scanned
    {
        double period, power;
    };

    std::vector<Scanned> scan;

    for (auto period = shortestCell; period <= longestCell; period *= candidateRatio)
    {
        // Σ table[k] · cos(θ(k + 1/2)). 코사인은 점화식으로 잇는다: c(k+1) = 2cosθ · c(k) - c(k-1), c(-1) = c(0) = cos(θ/2).
        const auto theta = twoPi * lagBin / period;
        const auto twoCos = 2.0 * std::cos (theta);
        auto previous = std::cos (0.5 * theta), current = previous;
        auto sum = 0.0;

        for (const auto value : table)
        {
            sum += value * current;
            const auto next = twoCos * current - previous;
            previous = current;
            current = next;
        }

        scan.push_back ({ period, sum });
    }

    std::vector<Scanned> peaks;

    for (std::size_t i = 1; i + 1 < scan.size(); ++i)
        if (scan[i].power > 0.0 && scan[i].power >= scan[i - 1].power && scan[i].power > scan[i + 1].power)
            peaks.push_back (scan[i]);

    std::sort (peaks.begin(), peaks.end(), [] (const Scanned& a, const Scanned& b) { return a.power > b.power; });

    std::vector<double> result;

    for (std::size_t i = 0; i < peaks.size() && i < numCandidates; ++i)
        result.push_back (peaks[i].period);

    return result;
}

/** 후보 길이 둘레를 촘촘히 훑어 타격 전체가 가장 잘 모이는 길이를 찾는다.
    전체 길이(span)가 길수록 봉우리가 좁아 촘촘히 훑는다 (봉우리의 폭은 길이² / span쯤이다). */
double refineCell (const std::vector<double>& times, double candidate, double span)
{
    const auto step = candidate * candidate / (6.0 * std::max (span, maxLag));
    const auto reach = candidate * (0.004 + 0.25 * candidate / maxLag);    // 간격 표로 잰 길이는 길수록 덜 정확하다
    auto best = candidate, bestLength = -1.0;

    for (auto period = candidate - reach; period <= candidate + reach; period += step)
    {
        if (const auto length = resultantOf (times, period).length; length > bestLength)
        {
            bestLength = length;
            best = period;
        }
    }

    return best;
}

/** 타격마다 가장 가까운 칸 번호를 매기고, 번호와 시각을 곧은 줄로 이어 칸의 길이를 다듬는다 (최소제곱). */
double polishCell (const std::vector<double>& times, double cell)
{
    auto origin = resultantOf (times, cell).phase / twoPi * cell;

    for (int pass = 0; pass < 4; ++pass)
    {
        auto sumIndex = 0.0, sumTime = 0.0;

        for (const auto time : times)
        {
            sumIndex += std::round ((time - origin) / cell);
            sumTime += time;
        }

        const auto count = static_cast<double> (times.size());
        const auto meanIndex = sumIndex / count, meanTime = sumTime / count;
        auto spread = 0.0, together = 0.0;

        for (const auto time : times)
        {
            const auto index = std::round ((time - origin) / cell) - meanIndex;
            spread += index * index;
            together += index * (time - meanTime);
        }

        if (spread <= 0.0 || together <= 0.0)
            break;

        cell = together / spread;
        origin = meanTime - cell * meanIndex;
    }

    return cell;
}

/** 타격들이 주기 period에 우연이라고 보기 어려울 만큼 모였는지. 타격이 적을수록 더 뚜렷해야 한다. */
bool gathersAt (const std::vector<double>& times, double period) noexcept
{
    return times.size() >= 16 && resultantOf (times, period).length >= std::max (0.15, 2.5 / std::sqrt (static_cast<double> (times.size())));
}

/** 칸 몇 개가 한 박인지 고른다 (칸이 두 박이면 0.5).

    1. 알고 있는 템포가 이 격자의 어느 배수와 맞으면 그것.
    2. 아니면 템포가 범위 안이고 "박다운" 배수 가운데서: 킥이나 스네어나 전체가 그 주기에 모여야 한다
       (곧은 박자에서 칸 셋을 한 박으로 묶으면 아무것도 모이지 않는다).
    3. 그 가운데 135 BPM에 가까운 쪽. 스네어가 두 박마다 오는(백비트) 배수는 더 쳐 준다:
       스네어가 한 박 주기와 두 박 주기에는 모이고 네 박 주기에는 흩어진다.
*/
double chooseCellsPerBeat (const std::vector<TempoFitHit>& sorted, const std::vector<double>& times, double cell, const TempoFitOptions& options)
{
    static constexpr std::array<double, 7> multiples { 0.5, 1.0, 2.0, 3.0, 4.0, 6.0, 8.0 };
    constexpr double usualBpm = 135.0, backbeatBonus = 0.5;

    const auto bpmOf = [cell] (double multiple) { return 60.0 / (cell * multiple); };
    const auto apart = [] (double a, double b) { return std::abs (std::log (a / b)); };
    const auto inRange = [&] (double multiple) { return bpmOf (multiple) >= options.minBpm * 0.999 && bpmOf (multiple) <= options.maxBpm * 1.001; };
    const auto closestTo = [&] (double bpm, bool onlyInRange)
    {
        auto best = 0.0, bestApart = 1.0e9;

        for (const auto multiple : multiples)
        {
            if (onlyInRange && ! inRange (multiple))
                continue;

            if (const auto distance = apart (bpmOf (multiple), bpm); distance < bestApart)
            {
                bestApart = distance;
                best = multiple;
            }
        }

        return best;
    };

    // 알고 있는 템포가 이 격자의 어느 배수와 맞으면(1.5% 안) 그것을 따른다.
    // 너그럽게 보면 셋잇단 쪽 배수(100 BPM의 133.3)가 엉뚱한 값과 맞아 버린다.
    if (options.hintBpm > 0.0)
        if (const auto match = closestTo (options.hintBpm, false); apart (bpmOf (match), options.hintBpm) < std::log (1.015))
            return match;

    std::vector<double> kicks, snares;

    for (const auto& hit : sorted)
    {
        if (hit.part == DrumPart::kick)        kicks.push_back (hit.seconds);
        else if (hit.part == DrumPart::snare)  snares.push_back (hit.seconds);
    }

    auto best = 0.0, bestScore = -1.0e9;

    for (const auto multiple : multiples)
    {
        const auto period = cell * multiple;

        if (! inRange (multiple) || ! (gathersAt (times, period) || gathersAt (kicks, period) || gathersAt (snares, period)))
            continue;

        auto score = -apart (bpmOf (multiple), usualBpm);

        if (gathersAt (snares, period) && gathersAt (snares, period * 2.0))
        {
            const auto two = resultantOf (snares, period * 2.0).length;

            if (two >= 0.6 * resultantOf (snares, period).length && resultantOf (snares, period * 4.0).length < 0.6 * two)
                score += backbeatBonus;
        }

        if (score > bestScore)
        {
            bestScore = score;
            best = multiple;
        }
    }

    if (best > 0.0)
        return best;

    // 박다운 것이 없다 (킥과 스네어를 거의 안 쳤다). 범위 안에서, 그것도 없으면 어느 것이든 흔한 템포에 가까운 쪽.
    if (const auto fallback = closestTo (usualBpm, true); fallback > 0.0)
        return fallback;

    return closestTo (usualBpm, false);
}

/** 박을 몇 칸으로 볼지: 박의 1/3, 2/3 자리에 친 것이 16분음표·8분음표 엇박 자리(1/4, 1/2, 3/4)에 친 것의 두 배를 넘고
    여덟 개를 넘으면 셋잇단(3), 아니면 4. 박 위나 두 자리의 사이에 친 것은 세지 않는다. */
int chooseDivision (const std::vector<double>& times, double firstBeat, double beatSeconds)
{
    auto onThirds = 0, onQuarters = 0;

    for (const auto time : times)
    {
        // 박 안의 자리를 1/12박 단위로: 16분음표 자리는 3, 6, 9이고 셋잇단 자리는 4, 8이다.
        const auto beats = (time - firstBeat) / beatSeconds;
        const auto place = static_cast<int> (std::lround ((beats - std::floor (beats)) * 12.0)) % 12;

        onThirds += place == 4 || place == 8 ? 1 : 0;
        onQuarters += place == 3 || place == 6 || place == 9 ? 1 : 0;
    }

    return onThirds > 8 && onThirds > 2 * onQuarters ? 3 : 4;
}

/** 마디의 첫 박이 origin(칸 하나의 시각)에서 눈금 몇 개 뒤인지 고른다 (4/4로 본다).
    킥과 크래시가 첫 박에, 킥이 3박에, 스네어가 2·4박에 오는 쪽. 어느 악기든 박 위에 많이 오는 쪽. */
int chooseBarStart (const std::vector<TempoFitHit>& hits, double origin, double beatSeconds, double cellsPerBeat)
{
    const auto unit = beatSeconds / unitsPerBeat;
    const auto unitsPerCell = std::max (1, static_cast<int> (std::lround (unitsPerBeat / cellsPerBeat)));
    std::array<double, unitsPerBar> kick {}, snare {}, crash {}, any {};

    for (const auto& hit : hits)
    {
        const auto index = std::llround ((hit.seconds - origin) / unit);
        const auto place = static_cast<std::size_t> (((index % unitsPerBar) + unitsPerBar) % unitsPerBar);

        any[place] += 1.0;

        if (hit.part == DrumPart::kick)        kick[place] += 1.0;
        else if (hit.part == DrumPart::snare)  snare[place] += 1.0;
        else if (hit.part == DrumPart::crash)  crash[place] += 1.0;
    }

    // 조금 이르거나 늦게 친 것도 그 박의 것으로 센다 (눈금 하나는 박의 1/24).
    const auto around = [] (const std::array<double, unitsPerBar>& table, int place)
    {
        const auto at = [&table] (int index) { return table[static_cast<std::size_t> ((index + unitsPerBar) % unitsPerBar)]; };
        return at (place - 1) + at (place) + at (place + 1);
    };

    auto best = 0;
    auto bestScore = -1.0;

    for (int start = 0; start < unitsPerBar; start += unitsPerCell)
    {
        auto score = 0.0;

        for (int beat = 0; beat < 4; ++beat)
        {
            const auto place = start + beat * unitsPerBeat;
            score += 0.3 * around (any, place);

            if (beat == 0)       score += 2.0 * around (kick, place) + 2.0 * around (crash, place);
            else if (beat == 2)  score += 1.0 * around (kick, place);
            else                 score += 1.5 * around (snare, place);
        }

        if (score > bestScore)
        {
            bestScore = score;
            best = start;
        }
    }

    return best;
}

} // namespace

TempoFit fitTempo (const std::vector<TempoFitHit>& hits, const TempoFitOptions& options)
{
    TempoFit result;

    if (hits.size() < minimumHits)
        return result;

    // 시각 순으로 세우고 첫 타격을 0초로 옮겨 센다.
    std::vector<TempoFitHit> sorted (hits);
    std::stable_sort (sorted.begin(), sorted.end(), [] (const TempoFitHit& a, const TempoFitHit& b) { return a.seconds < b.seconds; });

    const auto base = sorted.front().seconds;
    std::vector<double> times;
    times.reserve (sorted.size());

    for (auto& hit : sorted)
    {
        hit.seconds -= base;
        times.push_back (hit.seconds);
    }

    const auto span = times.back();

    if (span < minimumSpan)
        return result;

    // 1 ~ 2. 칸의 후보를 고르고, 후보와 그 절반·3분의 1·4분의 1 가운데 타격 전체가 가장 잘 모이는 것을 고른다.
    const auto sample = thinned (times, scanHits);
    auto cell = 0.0, strength = 0.0;

    for (const auto candidate : findCellCandidates (times))
    {
        const auto refined = refineCell (sample, candidate, span);

        for (const auto part : { 1.0, 2.0, 3.0, 4.0 })
        {
            const auto period = refined / part;

            if (period < shortestCell * 0.9)
                break;

            if (const auto length = resultantOf (times, period).length; length > strength)
            {
                strength = length;
                cell = period;
            }
        }
    }

    // 아무렇게나 친 것도 타격이 적으면 우연히 모여 보인다. 적을수록 더 뚜렷해야 받아들인다.
    if (cell <= 0.0 || strength < std::max (0.25, 3.0 / std::sqrt (static_cast<double> (times.size()))))
        return result;

    cell = polishCell (times, cell);

    // 3. 박의 길이
    const auto cellsPerBeat = chooseCellsPerBeat (sorted, times, cell, options);
    auto beatSeconds = cell * cellsPerBeat;

    // 템포가 정수에 아주 가까우면 정수로 맞춘다 (녹음할 때 정수 템포의 클릭을 쓴 곡이 많다). 타격이 덜 모이게 되면 그만둔다.
    if (const auto bpm = 60.0 / beatSeconds, rounded = std::round (bpm); std::abs (bpm - rounded) <= 0.06)
    {
        const auto snapped = 60.0 / rounded / cellsPerBeat;

        if (resultantOf (times, snapped).length >= resultantOf (times, cell).length - 0.01)
        {
            cell = snapped;
            beatSeconds = 60.0 / rounded;
        }
    }

    // 4. 칸의 위상, 박과 마디의 자리
    const auto resultant = resultantOf (times, cell);
    const auto origin = resultant.phase / twoPi * cell;
    const auto barStart = chooseBarStart (sorted, origin, beatSeconds, cellsPerBeat);
    const auto barSeconds = beatSeconds * 4.0;

    auto firstBeat = base + origin + static_cast<double> (barStart) * beatSeconds / unitsPerBeat;
    firstBeat -= barSeconds * std::floor (firstBeat / barSeconds);    // 0초 이후의 첫 마디

    result.division = chooseDivision (times, firstBeat - base, beatSeconds);

    result.found = true;
    result.map = TempoMap (60.0 / beatSeconds, firstBeat);
    result.cellSeconds = cell;
    result.strength = resultant.length;

    // 칸(박 / division)에서 벗어난 정도의 가운뎃값
    const auto grid = beatSeconds / static_cast<double> (result.division);
    std::vector<double> apart;
    apart.reserve (times.size());

    for (const auto time : times)
    {
        const auto cells = (time + base - firstBeat) / grid;
        apart.push_back (std::abs (cells - std::round (cells)) * grid * 1000.0);
    }

    const auto middle = apart.begin() + static_cast<std::ptrdiff_t> (apart.size() / 2);
    std::nth_element (apart.begin(), middle, apart.end());
    result.medianAbsMs = *middle;
    return result;
}

} // namespace hvd
