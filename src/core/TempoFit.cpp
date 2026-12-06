#include "TempoFit.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <span>
#include <utility>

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
constexpr int unitsPerBeat = 24;
constexpr int mostBeatsPerBar = 4;

// 칸 몇 개가 한 박인지의 후보 (칸이 두 박이면 0.5).
constexpr std::array<double, 7> beatMultiples { 0.5, 1.0, 2.0, 3.0, 4.0, 6.0, 8.0 };

// 마디가 세 박이라고 보는 기준. 4/4가 훨씬 흔하므로 모두 넘어야 한다.
constexpr std::size_t tripleFewestHits = 32;    // 킥과 스네어가 이보다 적으면 보지 않는다
constexpr double tripleRepeats = 0.4;           // 킥·스네어 가운데 세 박 뒤에도 같은 악기를 친 것의 비율이 이만큼은 되고
constexpr double tripleMargin = 0.15;           // 두 박 뒤, 네 박 뒤에 친 비율보다 이만큼 높아야 한다
constexpr double tripleAccents = 1.25;          // 세 박 마디의 제자리에 놓인 킥·크래시·스네어가 4/4로 볼 때의 이만큼은 돼야 한다

//==============================================================================
/** 박자를 찾을 연주: 시각 순으로 세우고 첫 타격을 0초로 옮긴 것. */
struct Played
{
    std::vector<TempoFitHit> hits;    // 시각 순, 첫 타격이 0초
    std::vector<double> times;        // hits의 시각
    double base = 0.0;                // 첫 타격의 원래 시각
};

Played makePlayed (const std::vector<TempoFitHit>& hits)
{
    Played played;
    played.hits = hits;
    std::stable_sort (played.hits.begin(), played.hits.end(), [] (const TempoFitHit& a, const TempoFitHit& b) { return a.seconds < b.seconds; });

    if (played.hits.empty())
        return played;

    played.base = played.hits.front().seconds;
    played.times.reserve (played.hits.size());

    for (auto& hit : played.hits)
    {
        hit.seconds -= played.base;
        played.times.push_back (hit.seconds);
    }

    return played;
}

/** 타격들이 주기 period의 한 위상에 모인 정도(0 ~ 1)와 그 위상(라디안). */
struct Resultant
{
    double length = 0.0;
    double phase = 0.0;
};

Resultant resultantOf (std::span<const double> times, double period) noexcept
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

/** 그 주기가 "박다운"지: 킥이나 스네어나 타격 전체가 그 주기에 모인다
    (곧은 박자에서 칸 셋을 한 박으로 묶으면 아무것도 모이지 않는다). */
bool isBeatLike (const std::vector<double>& times, const std::vector<double>& kicks, const std::vector<double>& snares, double period) noexcept
{
    return gathersAt (times, period) || gathersAt (kicks, period) || gathersAt (snares, period);
}

bool tempoInRange (double cell, double multiple, const TempoFitOptions& options) noexcept
{
    const auto bpm = 60.0 / (cell * multiple);
    return bpm >= options.minBpm * 0.999 && bpm <= options.maxBpm * 1.001;
}

/** 고른 박의 길이. */
struct BeatChoice
{
    double cellsPerBeat = 1.0;    // 칸 몇 개가 한 박인지 (칸이 두 박이면 0.5)
    bool fromHint = false;        // 알고 있는 템포를 따랐다
};

/** 칸 몇 개가 한 박인지 고른다 (마디는 네 박이고 스네어가 2·4박에 온다고 본다).

    1. 알고 있는 템포가 이 격자의 어느 배수와 맞으면 그것. 다만 그 박에 아무것도 모이지 않는데 박다운 배수가 따로 있으면
       알고 있다는 템포가 틀린 것이다 (곧은 170 BPM을 그 2/3인 113.3 BPM으로 알고 있던 곡이 있었다): 따르지 않는다.
    2. 아니면 템포가 범위 안이고 "박다운" 배수 가운데서: 킥이나 스네어나 전체가 그 주기에 모여야 한다.
    3. 그 가운데 135 BPM에 가까운 쪽. 스네어가 두 박마다 오는(백비트) 배수는 더 쳐 준다:
       스네어가 한 박 주기와 두 박 주기에는 모이고 네 박 주기에는 흩어진다.
*/
BeatChoice chooseCellsPerBeat (const std::vector<double>& times, const std::vector<double>& kicks, const std::vector<double>& snares,
                               double cell, const TempoFitOptions& options)
{
    constexpr double usualBpm = 135.0, backbeatBonus = 0.5;

    const auto bpmOf = [cell] (double multiple) { return 60.0 / (cell * multiple); };
    const auto apart = [] (double a, double b) { return std::abs (std::log (a / b)); };
    const auto inRange = [&] (double multiple) { return tempoInRange (cell, multiple, options); };
    const auto beatLike = [&] (double multiple) { return isBeatLike (times, kicks, snares, cell * multiple); };
    const auto closestTo = [&] (double bpm, bool onlyInRange)
    {
        auto best = 0.0, bestApart = 1.0e9;

        for (const auto multiple : beatMultiples)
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
            if (beatLike (match) || std::none_of (beatMultiples.begin(), beatMultiples.end(), [&] (double multiple) { return inRange (multiple) && beatLike (multiple); }))
                return { match, true };

    auto best = 0.0, bestScore = -1.0e9;

    for (const auto multiple : beatMultiples)
    {
        const auto period = cell * multiple;

        if (! inRange (multiple) || ! beatLike (multiple))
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
        return { best, false };

    // 박다운 것이 없다 (킥과 스네어를 거의 안 쳤다). 범위 안에서, 그것도 없으면 어느 것이든 흔한 템포에 가까운 쪽.
    if (const auto fallback = closestTo (usualBpm, true); fallback > 0.0)
        return { fallback, false };

    return { closestTo (usualBpm, false), false };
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

/** 마디의 첫 박의 자리와, 그 자리에서 킥·크래시·스네어가 제 박에 놓인 정도. */
struct BarStart
{
    int units = 0;           // 마디의 첫 박이 origin에서 눈금 몇 개 뒤인지
    double accents = 0.0;    // 제 박에 놓인 킥·크래시·스네어 (타격 수에 무게를 곱해 더한 것)
};

/** 마디의 첫 박이 origin(칸 하나의 시각)에서 눈금 몇 개 뒤인지 고른다.
    킥과 크래시가 첫 박에, 스네어가 2·4박에(네 박 마디는 킥이 3박에도) 오는 쪽. 세 박 마디는 스네어가 2·3박에 오는 쪽.
    어느 악기든 박 위에 많이 오는 쪽. */
BarStart chooseBarStart (const std::vector<TempoFitHit>& hits, double origin, double beatSeconds, double cellsPerBeat, int beatsPerBar)
{
    const auto unitsPerBar = unitsPerBeat * beatsPerBar;
    const auto unit = beatSeconds / unitsPerBeat;
    const auto unitsPerCell = std::max (1, static_cast<int> (std::lround (unitsPerBeat / cellsPerBeat)));
    using Table = std::array<double, unitsPerBeat * mostBeatsPerBar>;
    Table kick {}, snare {}, crash {}, any {};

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
    const auto around = [unitsPerBar] (const Table& table, int place)
    {
        const auto at = [&table, unitsPerBar] (int index) { return table[static_cast<std::size_t> ((index + unitsPerBar) % unitsPerBar)]; };
        return at (place - 1) + at (place) + at (place + 1);
    };

    BarStart best;
    auto bestScore = -1.0;

    for (int start = 0; start < unitsPerBar; start += unitsPerCell)
    {
        auto score = 0.0, accents = 0.0;

        for (int beat = 0; beat < beatsPerBar; ++beat)
        {
            const auto place = start + beat * unitsPerBeat;
            score += 0.3 * around (any, place);

            auto onBeat = 0.0;

            if (beat == 0)                            onBeat = 2.0 * around (kick, place) + 2.0 * around (crash, place);
            else if (beatsPerBar == 4 && beat == 2)   onBeat = 1.0 * around (kick, place);
            else                                      onBeat = 1.5 * around (snare, place);

            score += onBeat;
            accents += onBeat;
        }

        if (score > bestScore)
        {
            bestScore = score;
            best = { start, accents };
        }
    }

    return best;
}

/** times(시각 순) 가운데 lag 뒤(±tolerance)에도 타격이 있는 것을 센다. 짝이 있을 수 있는 것(끝에서 lag 안쪽이 아닌 것)만 센다. */
struct Repeats
{
    double matched = 0.0, counted = 0.0;
};

void countRepeats (const std::vector<double>& times, double lag, double tolerance, Repeats& repeats) noexcept
{
    if (times.empty())
        return;

    const auto last = times.back();
    std::size_t next = 0;

    for (const auto time : times)
    {
        if (time + lag > last + tolerance)
            break;

        while (next < times.size() && times[next] < time + lag - tolerance)
            ++next;

        repeats.counted += 1.0;
        repeats.matched += next < times.size() && times[next] <= time + lag + tolerance ? 1.0 : 0.0;
    }
}

/** 킥과 스네어가 lag마다 되풀이되는 정도 (0 ~ 1): lag 뒤에도 같은 악기를 친 타격의 비율. */
double repeatShare (const std::vector<double>& kicks, const std::vector<double>& snares, double lag, double tolerance) noexcept
{
    Repeats repeats;
    countRepeats (kicks, lag, tolerance, repeats);
    countRepeats (snares, lag, tolerance, repeats);
    return repeats.counted > 0.0 ? repeats.matched / repeats.counted : 0.0;
}

/** 마디가 세 박인지 본다. 그렇다면 그때의 박의 길이(칸 수)를, 아니면 0을 돌려준다. four는 네 박 마디로 보고 고른 박이다.

    박의 후보(템포가 범위 안인 배수, 알고 있는 템포를 따랐으면 그 박만)마다:
    1. 킥과 스네어가 세 박마다 되풀이되는 정도가 두 박마다, 네 박마다보다 뚜렷이 높아야 한다.
    2. 세 박 마디의 제자리(킥·크래시 첫 박, 스네어 2·3박)에 놓인 타격이 4/4로 볼 때 제자리에 놓인 타격보다 뚜렷이 많아야 한다.
       6/8(킥이 첫 8분음표, 스네어가 넷째 8분음표)을 4분음표 박의 세 박 마디로 읽으면 스네어가 엇박이라 여기서 걸러진다.
       셔플(박 = 칸 셋)을 칸 넷이 한 박인 세 박 마디로 읽는 것도 그렇다.
    여럿이 넘으면 되풀이가 가장 뚜렷한 박이고 (마디의 절반을 한 마디로 읽으면 마디마다 패턴이 달라 덜 되풀이된다),
    그것이 비슷하면(0.1 안) 제자리에 가장 많이 놓이는 박이다 (두 마디를 한 마디로 읽으면 절반만 놓인다).
*/
double findTripleBeat (const std::vector<TempoFitHit>& hits, const std::vector<double>& times, const std::vector<double>& kicks,
                       const std::vector<double>& snares, double cell, const BeatChoice& four, const TempoFitOptions& options)
{
    if (kicks.size() + snares.size() < tripleFewestHits)
        return 0.0;

    const auto origin = resultantOf (times, cell).phase / twoPi * cell;
    const auto tolerance = std::min (0.040, 0.35 * cell);
    const auto inFour = chooseBarStart (hits, origin, cell * four.cellsPerBeat, four.cellsPerBeat, 4).accents;
    auto best = 0.0, bestRepeats = 0.0, bestAccents = 0.0;

    for (const auto multiple : beatMultiples)
    {
        if (four.fromHint ? multiple != four.cellsPerBeat : ! tempoInRange (cell, multiple, options))
            continue;

        const auto beat = cell * multiple;
        const auto everyThree = repeatShare (kicks, snares, 3.0 * beat, tolerance);

        if (everyThree < tripleRepeats
            || everyThree < std::max (repeatShare (kicks, snares, 2.0 * beat, tolerance), repeatShare (kicks, snares, 4.0 * beat, tolerance)) + tripleMargin)
            continue;

        const auto accents = chooseBarStart (hits, origin, beat, multiple, 3).accents;

        if (accents >= tripleAccents * inFour && (everyThree > bestRepeats + 0.1 || (everyThree >= bestRepeats - 0.1 && accents > bestAccents)))
        {
            best = multiple;
            bestRepeats = everyThree;
            bestAccents = accents;
        }
    }

    return best;
}

/** 타격이 격자의 칸(박 / division)에서 벗어난 정도의 가운뎃값 (ms). times는 base만큼 당겨 둔 시각이다. */
double medianAbsMsOf (const std::vector<double>& times, double base, const TempoMap& map, int division)
{
    std::vector<double> apart;
    apart.reserve (times.size());

    for (const auto time : times)
    {
        const auto cells = map.beatAt (time + base) * division;
        apart.push_back (std::abs (cells - std::round (cells)) * map.beatSecondsAt (time + base) / division * 1000.0);
    }

    if (apart.empty())
        return 0.0;

    const auto middle = apart.begin() + static_cast<std::ptrdiff_t> (apart.size() / 2);
    std::nth_element (apart.begin(), middle, apart.end());
    return *middle;
}

/** 템포가 일정하다고 보고 찾은 격자. */
struct Steady
{
    TempoFit fit;
    double cellsPerBeat = 1.0;    // 칸(fit.cellSeconds) 몇 개가 한 박인지
};

Steady fitSteady (const Played& played, const TempoFitOptions& options)
{
    Steady steady;
    auto& result = steady.fit;
    const auto& sorted = played.hits;
    const auto& times = played.times;
    const auto base = played.base;

    if (sorted.size() < minimumHits)
        return steady;

    const auto span = times.back();

    if (span < minimumSpan)
        return steady;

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
        return steady;

    cell = polishCell (times, cell);

    // 3. 박의 길이. 마디가 세 박으로 보이면 박도 그쪽에서 고른 것으로 바꾼다.
    std::vector<double> kicks, snares;

    for (const auto& hit : sorted)
    {
        if (hit.part == DrumPart::kick)        kicks.push_back (hit.seconds);
        else if (hit.part == DrumPart::snare)  snares.push_back (hit.seconds);
    }

    const auto inFour = chooseCellsPerBeat (times, kicks, snares, cell, options);
    const auto inThree = findTripleBeat (sorted, times, kicks, snares, cell, inFour, options);
    const auto beatsPerBar = inThree > 0.0 ? 3 : 4;
    const auto cellsPerBeat = inThree > 0.0 ? inThree : inFour.cellsPerBeat;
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
    const auto barStart = chooseBarStart (sorted, origin, beatSeconds, cellsPerBeat, beatsPerBar).units;
    const auto barSeconds = beatSeconds * beatsPerBar;

    auto firstBeat = base + origin + static_cast<double> (barStart) * beatSeconds / unitsPerBeat;
    firstBeat -= barSeconds * std::floor (firstBeat / barSeconds);    // 0초 이후의 첫 마디

    result.division = chooseDivision (times, firstBeat - base, beatSeconds);

    result.found = true;
    result.map = TempoMap (60.0 / beatSeconds, firstBeat);
    result.map.beatsPerBar = beatsPerBar;
    result.cellSeconds = cell;
    result.strength = resultant.length;
    steady.cellsPerBeat = cellsPerBeat;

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
    return steady;
}

} // namespace

TempoFit fitTempo (const std::vector<TempoFitHit>& hits, const TempoFitOptions& options)
{
    return fitSteady (makePlayed (hits), options).fit;
}

} // namespace hvd
