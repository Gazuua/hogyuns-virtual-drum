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
    return times.size() >= 8 && resultantOf (times, period).length >= std::max (0.15, 2.5 / std::sqrt (static_cast<double> (times.size())));
}

/** 타격들이 주기 period에 모이지 않는 것이 분명한지: 타격이 넉넉한데(16개 이상) 모인 정도가 아무렇게나 친 것과 다를 바 없다.
    타격이 적으면 알 수 없다 (false). */
bool isScatteredAt (const std::vector<double>& times, double period) noexcept
{
    return times.size() >= 16 && resultantOf (times, period).length < 1.5 / std::sqrt (static_cast<double> (times.size()));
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

    1. 알고 있는 템포가 이 격자의 어느 배수와 맞으면 그것. 다만 그 박에 아무것도 모이지 않는 것이 분명하고
       (킥도 스네어도 넉넉히 쳤는데 타격 전체도 킥도 스네어도 흩어져 있다) 박다운 배수가 따로 있으면, 알고 있다는 템포가
       틀린 것이다 (곧은 170 BPM을 그 2/3인 113.3 BPM으로 알고 있던 곡이 있었다): 따르지 않는다.
       짧게 쳐서 킥이나 스네어가 몇 개 없으면 가릴 근거가 없으므로 알고 있는 템포를 따른다.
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
    const auto scattered = [&] (double multiple)
    {
        return isScatteredAt (times, cell * multiple) && isScatteredAt (kicks, cell * multiple) && isScatteredAt (snares, cell * multiple);
    };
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
            if (! scattered (match) || std::none_of (beatMultiples.begin(), beatMultiples.end(), [&] (double multiple) { return inRange (multiple) && beatLike (multiple); }))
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

//==============================================================================
// 템포가 바뀌는 곡: 마디줄을 하나씩 따라가며 놓는다.
//
// 시각은 모두 첫 타격을 0초로 센 것이고, 자리는 칸 번호(소수)로 센다. 칸은 일정한 격자가 고른 가장 뚜렷한 주기다
// (latticeOf: 박보다 길면 박, 너무 굵으면 나눈 것). 잔 칸(박 / division)보다 굵을 수 있어서, 타격이 격자에 놓였는지를
// 가릴 때는 잔 칸으로도 본다 (8분음표가 칸인 곡에서 16분음표 엇박만 친 구간은 격자에서 벗어난 것이 아니다).
//
// 순서: 마디줄 놓기(Tracker) → 기준점 고르기(simplify)와 다듬기(settleKnots) → 받아들일지 정하기와 박 격자 만들기(followTempo).

constexpr double lookAheadBars = 4.0;          // 마디줄마다 앞으로 이만큼의 타격에 맞춘다
constexpr double endingBars = 6.0;             // 남은 타격이 이보다 짧으면 끝의 몇 마디다 (느려지며 끝나는 곡인지 본다)
constexpr double offLine = 0.3;                // 칸에서 이만큼(칸 길이의 비율) 넘게 떨어진 타격은 칸 사이에 친 것이다
constexpr double coarsestCell = 0.32;          // 따라갈 때의 칸은 이보다(초) 길지 않게 한다
constexpr double maxDrift = 0.02;              // 한 마디 사이에 템포가 이 비율 넘게 달라지면 흐른 것이 아니라 바뀐 것이다
constexpr double fastestChange = 0.72, slowestChange = 1.4;    // 새 템포는 칸 길이가 이 비율 안에서 바뀐 것만 찾는다
constexpr double slowestEnding = 1.06;         // 느려지며 끝나는 곡은 박마다 이 비율까지 길어지는 것만 찾는다
constexpr std::size_t maxPins = 20000;

constexpr double lockTolerance = 0.045;        // 네 마디 창의 치우침이 이 안이면(칸의 35%를 넘지 않게) 일정한 격자가 맞는 것이다 (초)
constexpr int steadyRun = 8;                   // 그런 창이 이만큼 이어져야 일정한 격자가 맞는 구간으로 본다
constexpr double mostlySteady = 0.75;          // 타격이 모여 있는 창 가운데 이만큼은 일정한 격자에 맞아야, 그 격자를 뼈대로 삼는다
constexpr double followAtLeast = 0.100;        // 가장자리 구간은 일정한 격자에서 이만큼(초) 넘게 벗어나야 따라간다
constexpr double turnCost = 3.0;               // 템포를 한 번 바꿔 맞출 때마다, 아무렇게나 친 것도 그만큼은 더 맞아 보인다 (타격 수로)
constexpr double knotTolerance = 0.015;        // 기준점 사이를 곧게 이은 줄에서 마디줄이 이만큼(초) 넘게 벗어나면 기준점을 더 둔다
constexpr double pruneTolerance = 0.010;       // 타격에 맞춰 다듬은 뒤, 양옆을 이은 줄에서 이 안에 있는 기준점은 뺀다
constexpr double clearlyBetter = 0.7;          // 전체를 따라간 격자는 벗어남의 가운뎃값이 이 비율 아래로 줄어야 받아들인다
constexpr double driftApart = 0.020, driftShare = 0.3;    // 그리고 타격의 이 비율 넘게가, 일정한 격자에서 이만큼(초) 넘게 벗어난 곳에 있어야 한다
constexpr double chunkSeconds = 20.0;          // 일정한 격자가 없을 때 처음 맞춰 볼 토막의 길이 (짧으면 박을 세는 법이 흔들린다)

using Hits = std::span<const double>;

/** times(시각 순)에서 [from, to)의 타격. */
Hits hitsBetween (const std::vector<double>& times, double from, double to)
{
    const auto first = std::lower_bound (times.begin(), times.end(), from);
    const auto last = std::lower_bound (first, times.end(), to);
    return Hits (times).subspan (static_cast<std::size_t> (first - times.begin()), static_cast<std::size_t> (last - first));
}

/** 마디줄 하나: 칸 번호와 그 시각. */
struct Pin
{
    double index = 0.0;
    double seconds = 0.0;
    bool fitted = false;    // 이 마디줄에서 시작하는 마디의 템포를 타격에 맞춰 정했다 (아니면 앞의 템포를 이어 간 것이다)
    bool slowing = false;   // 그 마디가 느려지며 끝나는 마디들 가운데 하나다 (Tracker::endSlowing이 한꺼번에 놓았다)
};

/** 시각이 놓인 자리. */
struct Place
{
    double index = 0.0;    // 칸 번호 (소수)
    double cell = 0.0;     // 그곳의 칸 길이
};

/** 마디줄들(시각 순, 둘 이상)이 정하는 격자에서 그 시각의 자리. 마디줄 사이는 곧게 잇고, 밖은 가장자리의 기울기로 잇는다. */
Place placeAt (const std::vector<Pin>& lines, double seconds) noexcept
{
    const auto after = std::upper_bound (lines.begin() + 1, lines.end() - 1, seconds, [] (double value, const Pin& pin) { return value < pin.seconds; });
    const auto& from = *(after - 1);
    const auto& to = *after;
    const auto cell = (to.seconds - from.seconds) / (to.index - from.index);
    return { from.index + (seconds - from.seconds) / cell, cell };
}

/** 그 칸 번호의 시각. */
double secondsAt (const std::vector<Pin>& lines, double index) noexcept
{
    const auto after = std::upper_bound (lines.begin() + 1, lines.end() - 1, index, [] (double value, const Pin& pin) { return value < pin.index; });
    const auto& from = *(after - 1);
    const auto& to = *after;
    return from.seconds + (index - from.index) * (to.seconds - from.seconds) / (to.index - from.index);
}

/** pin을 지나는 격자(칸 길이 cell)에 타격을 놓아 본 것. */
struct PinnedFit
{
    double cell = 0.0;
    double score = 0.0;    // 타격이 칸에 모인 정도 (-1 ~ 1). 칸의 한가운데에 모이면 음수다
    int count = 0;
};

PinnedFit scorePinned (Hits hits, double pin, double cell) noexcept
{
    PinnedFit fit;
    fit.cell = cell;
    fit.count = static_cast<int> (hits.size());

    if (hits.empty() || ! (cell > 0.0))
        return fit;

    auto sum = 0.0;

    for (const auto time : hits)
        sum += std::cos ((time - pin) * twoPi / cell);

    fit.score = sum / static_cast<double> (hits.size());
    return fit;
}

/** pin을 지나는 격자의 칸 길이를 cell 둘레에서 타격에 맞춘다 (칸 번호를 반올림으로 매기고 최소제곱, 몇 번 되풀이). */
PinnedFit fitPinned (Hits hits, double pin, double cell) noexcept
{
    auto fitted = cell;

    for (int pass = 0; pass < 4; ++pass)
    {
        auto squares = 0.0, together = 0.0;

        for (const auto time : hits)
        {
            const auto index = std::round ((time - pin) / fitted);
            squares += index * index;
            together += index * (time - pin);
        }

        if (squares <= 0.0 || together <= 0.0)
            break;

        fitted = together / squares;
    }

    return scorePinned (hits, pin, fitted);
}

/** 느려지며 끝나는 마디들의 격자: junction까지는 칸 길이가 cell이고, 거기서부터는 박마다 길이가 ratio배씩 늘어난다
    (junction 뒤의 k번째 박의 길이 = 박 × ratio^k). */
struct Slowing
{
    double junction = 0.0;
    double ratio = 1.0;         // 1이면 느려지지 않는다
    double cell = 0.0;
    double beatCells = 4.0;     // 박 하나의 칸 수

    /** junction에서 칸 cells개 뒤(음수면 앞)의 시각. */
    double secondsAfter (double cells) const noexcept
    {
        if (cells <= 0.0 || ratio <= 1.0)
            return junction + cells * cell;

        return junction + beatCells * cell * ratio * (std::pow (ratio, cells / beatCells) - 1.0) / (ratio - 1.0);
    }

    /** 그 시각이 junction에서 칸 몇 개 뒤인지. */
    double cellsAfter (double seconds) const noexcept
    {
        if (seconds <= junction || ratio <= 1.0)
            return (seconds - junction) / cell;

        return beatCells * std::log (1.0 + (seconds - junction) * (ratio - 1.0) / (beatCells * cell * ratio)) / std::log (ratio);
    }
};

/** 따라갈 때의 눈금. */
struct Lattice
{
    double cell = 0.0;            // 칸의 길이 (처음 값)
    double cellsPerBeat = 1.0;    // 칸 몇 개가 한 박인지 (1 이상)
    int beatsPerBar = 4;
    int division = 4;

    double barCells() const noexcept    { return cellsPerBeat * beatsPerBar; }

    /** 칸 하나가 잔 칸(박 / division) 몇 개인지. */
    double parts() const noexcept       { return std::max (1.0, std::round (division / cellsPerBeat)); }
};

/** 일정한 격자에서 눈금을 만든다. 칸이 박보다 길면 박을 칸으로 삼는다 (마디줄이 칸 위에 오도록).
    칸이 굵으면(coarsestCell 넘게: 느린 곡의 박이나 8분음표) 잔 칸 쪽으로 나눈다. 굵은 칸에서는 타격이 수십 ms 어긋나도
    놓인 정도가 거의 줄지 않아서, 격자가 제자리에서 벗어난 것을 알아채지 못한다. */
Lattice latticeOf (const Steady& steady) noexcept
{
    Lattice lattice;
    lattice.cellsPerBeat = std::max (1.0, std::round (steady.cellsPerBeat));
    lattice.cell = steady.fit.map.beatSecondsAt (0.0) / lattice.cellsPerBeat;
    lattice.beatsPerBar = steady.fit.map.beatsPerBar;
    lattice.division = steady.fit.division;

    while (lattice.cell > coarsestCell && lattice.cellsPerBeat < lattice.division)
    {
        const auto split = lattice.division % 2 == 0 ? 2.0 : static_cast<double> (lattice.division);
        lattice.cellsPerBeat *= split;
        lattice.cell /= split;
    }

    return lattice;
}

/** 따라간 마디줄(edge)이 other의 격자를 두고 따라갈 만한지. other는 일정한 격자의 줄이거나, 앞의 템포로 그냥 이어 간 줄이다
    (칸 번호는 같은 것으로 센다). trailing이면 edge의 처음이, 아니면 끝이 other 위에 있다.

    - 타격에 맞춰 정한 마디의 끝이 other에서 followAtLeast 넘게 벗어난 적이 있어야 한다.
    - 벗어나기 시작한 곳부터의 타격이 따라간 격자에는 모이고 other에는 모이지 않아야 한다. 칸으로 보아 모인 정도
      (코사인의 합)의 차이가 우연이라고 보기 어려울 만큼 크고, 잔 칸으로 보아도 other 쪽이 절반에 못 미쳐야 한다
      (칸의 한가운데로 옮겨 간 것, 곧 잔 칸의 엇박만 친 구간은 other로도 잘 놓인다). 느려지며 끝나는 마디들은
      처음에는 other에서 조금밖에 벗어나지 않으므로, 벗어난 곳이 모두 그런 마디이면 잔 칸으로는 견주지 않는다.
      마디마다 템포를 바꿔 가며 맞추면 아무렇게나 친 것도 얼마쯤은 놓이므로, 템포를 바꾼 횟수만큼 차이에서 뺀다
      (느려지며 끝나는 마디들은 한꺼번에 놓았고, 잘 놓이는지를 그때 따로 보았으므로 세지 않는다).
*/
bool isWorthFollowing (const std::vector<Pin>& edge, const std::vector<Pin>& other, const std::vector<double>& times, double parts, bool trailing)
{
    if (edge.size() < 2)
        return false;

    const auto apartAt = [&] (std::size_t i) { return std::abs (edge[i].seconds - secondsAt (other, edge[i].index)); };
    const auto otherCell = (other.back().seconds - other.front().seconds) / (other.back().index - other.front().index);
    auto farthest = 0.0;

    for (std::size_t i = 0; i + 1 < edge.size(); ++i)
        if (edge[i].fitted)
            farthest = std::max ({ farthest, apartAt (i), apartAt (i + 1) });

    if (farthest < followAtLeast)
        return false;

    // 벗어나기 시작한 마디부터 바깥쪽 끝까지
    auto from = edge.front().seconds, to = edge.back().seconds;

    if (trailing)
    {
        for (std::size_t i = 1; i < edge.size(); ++i)
        {
            if (apartAt (i) > 0.25 * otherCell)
            {
                from = edge[i - 1].seconds;
                break;
            }
        }
    }
    else
    {
        for (auto i = edge.size() - 1; i-- > 0;)
        {
            if (apartAt (i) > 0.25 * otherCell)
            {
                to = edge[i + 1].seconds;
                break;
            }
        }
    }

    // 그 사이에 템포를 바꿔 맞춘 횟수 (마디의 칸 길이가 앞 마디와 1% 넘게 다른 마디줄)와, 모두 느려지며 끝나는 마디인지
    auto turns = 0;
    auto onlySlowing = true;

    for (std::size_t i = 0; i + 1 < edge.size(); ++i)
        if (edge[i].seconds >= from - 0.25 * otherCell && edge[i].seconds < to - 0.25 * otherCell)
            onlySlowing = onlySlowing && edge[i].slowing;

    for (std::size_t i = 1; i + 1 < edge.size(); ++i)
    {
        if (edge[i].seconds < from || edge[i].seconds > to || edge[i].slowing || edge[i - 1].slowing)
            continue;

        const auto before = (edge[i].seconds - edge[i - 1].seconds) / (edge[i].index - edge[i - 1].index);
        const auto after = (edge[i + 1].seconds - edge[i].seconds) / (edge[i + 1].index - edge[i].index);
        turns += std::abs (after / before - 1.0) > 0.01 ? 1 : 0;
    }

    const auto hits = hitsBetween (times, from, to);
    auto gained = 0.0, fineFollowed = 0.0, fineOther = 0.0;

    for (const auto time : hits)
    {
        const auto followed = placeAt (edge, time).index * twoPi, plain = placeAt (other, time).index * twoPi;
        gained += std::cos (followed) - std::cos (plain);
        fineFollowed += std::cos (followed * parts);
        fineOther += std::cos (plain * parts);
    }

    return gained - turnCost * turns >= std::max (8.0, 2.0 * std::sqrt (static_cast<double> (hits.size())))
        && (onlySlowing || (fineFollowed > 0.0 && fineOther <= 0.5 * fineFollowed));
}

struct TrackSettings
{
    double barCells = 16.0;     // 마디 하나의 칸 수
    double beatCells = 4.0;     // 박 하나의 칸 수
    double steadyCell = 0.0;    // 일정한 격자의 칸 길이 (없으면 0). 맞출 타격이 없는 마디는, 요즘의 템포가 이것과 0.3% 안이면 이 값으로 이어 간다
    double level = 0.5;         // 잘 맞는 창의 점수. 창을 받아들이는 기준이 여기서 나온다
    double parts = 1.0;         // 칸 하나가 잔 칸 몇 개인지
};

/** 마디줄을 하나씩 놓아 간다 (trackForward).

    마디줄마다, 그 마디줄을 지나는 격자에 앞의 타격이 놓이는 칸 길이를 찾아 한 마디를 간다:
    1. 지금의 템포 둘레에서 (keepTempo). 조금씩 흐르는 곡은 여기서 따라간다.
    2. 안 놓이고 남은 타격이 몇 마디뿐이면, 느려지며 끝나는 것인지 본다 (endSlowing). 그렇다면 끝까지 한꺼번에 놓는다.
       앞의 템포로 그냥 이어 간 것보다 뚜렷이 나을 때만이다.
    3. 템포가 바뀐 것인지 본다: 앞의 네 마디 타격이 지금과 다른 한 템포로 모여 있으면 (tempoAhead), 바뀐 자리를 찾는다
       (findJunction). 타격이 놓이지 않아 그냥 이어 온 마디줄들(과 그 앞의 한 마디)부터 두 마디 앞까지 가운데
       "거기까지는 앞의 템포, 거기부터는 새 템포"로 볼 때 타격이 가장 잘 놓이는 자리다.
    4. 템포는 그대로인데 타격이 칸 사이에 모여 있으면 (타격이 없는 동안 격자가 어긋났다) 마디줄을 그리로 옮긴다 (offsetAhead).
    5. 어느 것도 아니면 (타격이 없거나 어수선한 마디) 요즘의 템포로 한 마디를 이어 간다.
*/
class Tracker
{
public:
    Tracker (const std::vector<double>& timesToUse, const TrackSettings& settingsToUse) : times (timesToUse), settings (settingsToUse) {}

    std::vector<Pin> run (double seedSeconds, double seedCell) const
    {
        std::vector<Pin> pins { Pin { 0.0, seedSeconds } };

        if (times.empty() || ! (seedCell > 0.0) || settings.barCells < 1.0)
            return pins;

        const auto last = times.back();
        const auto barCells = settings.barCells;
        auto cell = seedCell;        // 지금의 칸 길이
        auto usual = seedCell;       // 요즘의 칸 길이
        std::size_t unfitted = 0;    // 맞추지 못하고 이어 온 마디 수

        // 맞출 타격이 없는 마디를 이어 가는 칸 길이
        const auto carried = [&] { return settings.steadyCell > 0.0 && std::abs (usual / settings.steadyCell - 1.0) < 0.003 ? settings.steadyCell : usual; };

        while (pins.back().seconds <= last && pins.size() < maxPins)
        {
            auto pin = pins.back().seconds;
            const auto ending = last - pin < endingBars * barCells * cell;    // 끝의 몇 마디
            auto next = keepTempo (pin, cell);    // 이 마디의 칸 길이. 0이면 아직 정하지 못했다
            auto changed = false;                 // 템포가 바뀐 것으로 보았다

            // 끝의 몇 마디: 느려지는 것이면 그 격자로 끝까지 놓는다. 그 마디들을 어중간한 한 템포로 읽지 않도록 먼저 본다.
            if (next <= 0.0 && ending)
                if (endSlowing (pins, cell, carried()))
                    return pins;

            if (next <= 0.0)
            {
                // 템포가 바뀐 것인지. 끝의 몇 마디에서는 새 템포가 아주 잘 놓일 때만.
                if (const auto ahead = tempoAhead (pin, cell); ahead > 0.0)
                {
                    // 그냥 이어 온 마디줄들과, 그 바로 앞의 마디줄부터 본다. 반은 앞의 템포이고 반은 새 템포인 마디는
                    // 앞의 템포로 놓인 것처럼 보일 수 있어서, 바뀐 자리가 그 마디 안일 수 있다.
                    const auto back = std::min ({ unfitted + 1, maxLookBack, pins.size() - 1 });

                    if (const auto junction = findJunction (pin, pin - pins[pins.size() - 1 - back].seconds, cell, ahead, ending); junction.cell > 0.0)
                    {
                        // 바뀌는 자리가 한 마디 넘게 앞이면 이 마디는 그냥 이어 간다 (다음 마디줄에서 다시 본다. 이 마디줄도 후보로 남는다).
                        // 아니면 그 자리 뒤의 마디줄은 버리고, 그 자리에 마디줄을 둔다 (마디 중간의 박일 수도 있다).
                        if (junction.seconds < pin + (barCells - 0.25) * cell)
                        {
                            while (pins.size() > 1 && pins.back().seconds > junction.seconds - 0.25 * cell)
                                pins.pop_back();

                            if (const auto cells = std::max (1.0, std::round ((junction.seconds - pins.back().seconds) / cell));
                                pins.back().seconds <= junction.seconds - 0.25 * cell)
                            {
                                pins.back().fitted = true;
                                pins.push_back ({ pins.back().index + cells, junction.seconds });
                            }

                            pin = pins.back().seconds;
                            next = junction.cell;
                            changed = true;
                        }
                    }
                }
            }

            // 칸의 한가운데 가까이로는 맞추지 못한 마디가 이어진 뒤에만 옮긴다
            // (칸이 8분음표인 곡에서 16분음표 엇박만 잠깐 친 것일 수 있다).
            if (next <= 0.0)
            {
                if (const auto offset = offsetAhead (pin, cell); offset != 0.0 && (std::abs (offset) <= 0.35 * cell || unfitted >= 4))
                {
                    pin += offset;
                    pins.back().seconds = pin;
                    next = keepTempo (pin, cell);
                }
            }

            if (next > 0.0)
            {
                cell = next;
                usual = changed ? next : usual + 0.25 * (next - usual);
                unfitted = 0;
            }
            else
            {
                cell = carried();
                ++unfitted;
            }

            pins.back().fitted = next > 0.0;
            pins.push_back ({ pins.back().index + barCells, pin + barCells * cell });
        }

        return pins;
    }

private:
    static constexpr std::size_t maxLookBack = 16;    // 템포가 바뀐 자리를 이어 온 마디줄 가운데 이만큼 뒤까지 찾는다

    /** pin에서 앞으로 bars마디의 타격 (cell의 격자로 센 마디). */
    Hits window (double pin, double cell, double bars) const
    {
        return hitsBetween (times, pin - 0.5 * cell, pin + (bars * settings.barCells - 0.5) * cell);
    }

    /** 창을 받아들이는 기준: 잘 맞는 창의 점수에 견주어(share), 그리고 타격이 아무렇게나 놓였을 때 우연히 나올 값
        (1 / √타격 수쯤)에 견주어(chance). */
    bool clears (const PinnedFit& fit, int fewest, double share, double chance) const noexcept
    {
        return fit.count >= fewest && fit.score >= std::max (share * settings.level, chance / std::sqrt (static_cast<double> (fit.count)));
    }

    /** pin을 지나는 cell의 격자에 firstBar번째 ~ lastBar번째 앞 마디가 하나하나 놓이는지. 타격이 적은 마디는 보지 않는다.
        reference만큼 놓이지 않고, 그 차이가 우연이라 보기 어려우면 그 마디부터는 다른 템포다. */
    bool barsAgree (double pin, double cell, double firstBar, double lastBar, double reference) const noexcept
    {
        for (auto bar = firstBar; bar < lastBar; bar += 1.0)
        {
            const auto hits = hitsBetween (times, pin + (bar * settings.barCells - 0.5) * cell, pin + ((bar + 1.0) * settings.barCells - 0.5) * cell);
            const auto score = scorePinned (hits, pin, cell).score;

            if (hits.size() >= 5 && score < 0.6 * reference && reference - score > 2.0 / std::sqrt (2.0 * static_cast<double> (hits.size())))
                return false;
        }

        return true;
    }

    /** 지금의 템포 둘레에서 한 마디를 갈 수 있으면 그 칸 길이, 아니면 0.
        앞의 한 마디, 두 마디, 네 마디로 넓혀 가며 본다. 네 마디가 모두 놓이면 그 타격에 칸 길이를 맞춘다.
        더한 마디가 그 격자에 안 놓이면 거기서 멈추고 지금의 칸 길이 그대로다: 템포가 바뀌는 자리의 바로 앞이다
        (한두 마디의 타격으로 칸 길이를 맞추면 흔들림에 휘둘린다). 다만 한두 마디가 지금의 격자에 그럭저럭 놓여도,
        칸 길이를 맞추면 훨씬 잘 놓이고 그 길이가 많이 다르면 놓인 것으로 치지 않는다 (느려지기 시작한 마디). */
    double keepTempo (double pin, double cell) const noexcept
    {
        PinnedFit chosen;
        auto chosenBars = 0.0;

        for (const auto& [bars, fewest] : { std::pair { 1.0, 6 }, std::pair { 2.0, 8 }, std::pair { lookAheadBars, 12 } })
        {
            const auto hits = window (pin, cell, bars);
            const auto refit = fitPinned (hits, pin, cell);
            const auto fit = bars < lookAheadBars ? scorePinned (hits, pin, cell) : refit;
            const auto fits = clears (fit, fewest, 0.6, 2.0) && std::abs (fit.cell / cell - 1.0) <= maxDrift
                           && ! (std::abs (refit.cell / cell - 1.0) > maxDrift && refit.score >= fit.score + 0.15);

            if (chosen.count > 0 && ! (fits && barsAgree (pin, fit.cell, chosenBars, bars, chosen.score)))
                break;

            if (fits)
            {
                chosen = fit;
                chosenBars = bars;
            }
        }

        return chosen.count > 0 ? chosen.cell : 0.0;
    }

    /** 느려지며 끝나는 곡인지 보고, 그렇다면 마지막 마디줄부터 끝까지 그 격자로 놓는다 (true).
        느려지기 시작하는 자리는 마지막 마디줄의 한 마디 앞부터 한 마디 뒤까지의 박 가운데서, 박마다 길어지는 비율은
        0.4%부터 slowestEnding까지 가운데서, 한 마디 앞부터 끝까지의 타격이 가장 잘 놓이는 것을 고른다.
        느려지는 쪽의 타격이 잘 놓여야 하고(여덟 타 이상), 앞의 템포(plainCell)로 그냥 이어 간 것보다 뚜렷이 나아야 한다. */
    bool endSlowing (std::vector<Pin>& pins, double cell, double plainCell) const
    {
        const auto pin = pins.back().seconds;
        const auto beat = settings.beatCells * cell;
        const auto beatsPerBar = std::max (1, static_cast<int> (std::lround (settings.barCells / settings.beatCells)));
        const auto earliest = pins.size() > 1 ? pins[pins.size() - 2].seconds : pin;
        const auto hits = hitsBetween (times, earliest - 0.5 * cell, times.back() + 1.0);

        Slowing best, bestOnBar;
        auto bestTotal = 0.0, bestBarTotal = 0.0;

        for (int number = -beatsPerBar; number < beatsPerBar; ++number)
        {
            Slowing slowing { pin + number * beat, 1.0, cell, settings.beatCells };

            if (slowing.junction < earliest - 0.25 * cell)
                continue;

            // 타격이 그 격자에 놓인 정도: 칸에 놓인 정도와 잔 칸에 놓인 정도(코사인)를 타격마다 더한다
            // (칸이 굵으면 비율이 조금 달라도 표가 안 난다). 느려지는 쪽의 타격이 여덟보다 적거나 칸에 잘 놓이지 않으면 0.
            const auto totalAt = [&] (double ratio)
            {
                slowing.ratio = ratio;
                auto total = 0.0, after = 0.0;
                auto count = 0;

                for (const auto time : hits)
                {
                    const auto turn = slowing.cellsAfter (time) * twoPi;
                    const auto on = std::cos (turn);
                    total += on + (settings.parts > 1.0 ? std::cos (turn * settings.parts) : 0.0);

                    if (time >= slowing.junction - 0.5 * cell)
                    {
                        after += on;
                        ++count;
                    }
                }

                return count >= 8 && after >= 0.7 * settings.level * count ? total : 0.0;
            };

            // 비율을 0.2%씩 훑고, 가장 좋은 것의 둘레를 0.025%씩 다시 훑는다 (박이 여럿 쌓이면 작은 차이도 칸 하나를 넘는다).
            auto ratio = 1.0, total = 0.0;

            for (auto candidate = 1.004; candidate <= slowestEnding + 1.0e-9; candidate += 0.002)
            {
                if (const auto value = totalAt (candidate); value > total)
                {
                    total = value;
                    ratio = candidate;
                }
            }

            if (ratio <= 1.0)
                continue;

            for (auto candidate = ratio - 0.00175; candidate <= ratio + 0.0018; candidate += 0.00025)
            {
                if (const auto value = totalAt (candidate); value > total)
                {
                    total = value;
                    ratio = candidate;
                }
            }

            slowing.ratio = ratio;

            if (total > bestTotal)
            {
                bestTotal = total;
                best = slowing;
            }

            if (number % beatsPerBar == 0 && total > bestBarTotal)
            {
                bestBarTotal = total;
                bestOnBar = slowing;
            }
        }

        // 마디줄에서 느려지기 시작하는 쪽이 거의 못지않으면 그쪽 (느려지는 것은 처음에는 표가 덜 나서 넉넉히 본다)
        const auto slowing = bestOnBar.ratio > 1.0 && bestBarTotal >= 0.9 * bestTotal ? bestOnBar : best;

        if (slowing.ratio <= 1.0)
            return false;

        // 느려지기 시작하는 박이 든 마디의 마디줄부터 다시 놓는다.
        auto ending = std::vector<Pin> (pins.end() - (slowing.junction < pin - 0.25 * cell && pins.size() > 1 ? 2 : 1), pins.end());
        const auto junctionIndex = pins.back().index + std::round ((slowing.junction - pin) / cell);
        const std::vector<Pin> plain { ending.front(), Pin { ending.front().index + settings.barCells, ending.front().seconds + settings.barCells * plainCell } };

        for (auto& line : ending)
            line.fitted = line.slowing = true;

        ending.back().seconds = slowing.secondsAfter (ending.back().index - junctionIndex);

        while (ending.back().seconds <= times.back() && ending.size() < 64)
            ending.push_back ({ ending.back().index + settings.barCells, slowing.secondsAfter (ending.back().index + settings.barCells - junctionIndex), true, true });

        ending.back().fitted = ending.back().slowing = false;

        if (! isWorthFollowing (ending, plain, times, settings.parts, true))
            return false;

        pins.resize (pins.size() - (ending.front().seconds < pin - 0.25 * cell ? 2 : 1));
        pins.insert (pins.end(), ending.begin(), ending.end());
        return true;
    }

    /** 앞의 네 마디 타격이, 어느 마디줄을 지나는지와 상관없이, 지금과 다른 한 템포로 뚜렷이 모여 있으면 그 칸 길이. 아니면 0.
        칸 길이를 창의 끝에서 칸의 1/8씩 어긋나는 간격으로 훑는다. */
    double tempoAhead (double pin, double cell) const noexcept
    {
        const auto hits = window (pin, cell, lookAheadBars);

        if (hits.size() < 24)
            return 0.0;

        const auto reach = std::max (hits.back() - hits.front(), cell);
        auto best = 0.0, bestLength = 0.0;

        for (auto candidate = cell * fastestChange; candidate <= cell * slowestChange; candidate *= 1.0 + candidate / (8.0 * reach))
        {
            if (const auto length = resultantOf (hits, candidate).length; length > bestLength)
            {
                bestLength = length;
                best = candidate;
            }
        }

        const auto count = static_cast<double> (hits.size());
        return bestLength >= std::max (0.75 * settings.level, 3.0 / std::sqrt (count)) && bestLength >= resultantOf (hits, cell).length + 0.2 ? best : 0.0;
    }

    /** pin을 지나는 격자를 [pin, end)의 타격에 맞춘다. 가까운 네 마디부터 맞추고 두 배씩 넓힌다
        (칸 길이가 조금만 달라도 먼 타격은 칸 번호가 틀리게 매겨진다). */
    PinnedFit fitPinnedFar (double pin, double end, double cell) const noexcept
    {
        auto fit = PinnedFit { cell, 0.0, 0 };

        for (auto reach = lookAheadBars * settings.barCells * cell;; reach *= 2.0)
        {
            fit = fitPinned (hitsBetween (times, pin - 0.5 * cell, std::min (end, pin + reach)), pin, fit.cell);

            if (pin + reach >= end)
                return fit;
        }
    }

    /** 템포가 바뀐 자리. */
    struct Junction
    {
        double seconds = 0.0;
        double cell = 0.0;    // 거기서부터의 칸 길이. 0이면 찾지 못했다
    };

    /** 템포가 cell에서 newCell쯤으로 바뀐 자리를 찾는다. 후보는 pin에서 lookBack(초)만큼 뒤(타격이 놓이지 않아 그냥 이어 온
        마디줄들과 그 앞의 한 마디)부터 두 마디 앞까지의 박이다. 후보마다 "거기까지는 앞의 격자, 거기부터는 그 자리를 지나는 새 격자"로
        놓아 보고, 타격이 가장 잘 놓이는 후보를 고른다: 칸에 놓인 정도와 박에 놓인 정도(코사인)를 타격마다 더한다.
        잔 칸을 빠르게 치는 곡은 칸만으로는 가르기 어렵고(흔들림이 칸에 견주어 크다), 박에 놓이는 킥·스네어가 갈라 준다.
        새 격자 쪽이 잘 놓여야 받아들인다 (strict면 아주 잘). 템포는 흔히 마디줄에서 바뀌므로, 마디줄인 후보가 가장 좋은
        후보와 비슷하면(타격 둘쯤의 차이, 또는 2% 안) 마디줄을 고른다. 마디 중간의 박이 그보다 나으면 그 박이다
        (마디의 첫 박을 잘못 짚었거나 마디 중간에서 바뀌는 곡). 박 하나를 잘못 고르면 그 박의 타격 서넛이 놓이지 않으므로
        제자리는 이웃한 박보다 그만큼은 앞선다. */
    Junction findJunction (double pin, double lookBack, double cell, double newCell, bool strict) const noexcept
    {
        const auto bar = settings.barCells * cell, beat = settings.beatCells * cell;
        const auto beatsPerBar = std::max (1, static_cast<int> (std::lround (settings.barCells / settings.beatCells)));
        const auto first = pin - lookBack;
        const auto end = pin + (2.0 + lookAheadBars) * bar - 0.5 * cell;
        const auto onBeats = [this] (Hits hits, double from, double withCell) { const auto fit = scorePinned (hits, from, withCell * settings.beatCells); return fit.score * fit.count; };

        Junction best, bestOnBar;
        auto bestTotal = -1.0e9, bestBarTotal = -1.0e9;

        for (int number = 0; first + number * beat <= pin + 2.0 * bar + 0.25 * cell; ++number)
        {
            const auto line = first + number * beat;
            const auto hitsBefore = hitsBetween (times, first - 0.5 * cell, line - 0.5 * cell);
            const auto after = fitPinnedFar (line, end, newCell);
            const auto before = scorePinned (hitsBefore, first, cell);
            const auto total = after.score * after.count + before.score * before.count
                             + onBeats (hitsBetween (times, line - 0.5 * cell, end), line, after.cell) + onBeats (hitsBefore, first, cell);

            if (! (strict ? clears (after, 24, 0.75, 3.0) : clears (after, 24, 0.6, 2.0)))
                continue;

            if (total > bestTotal)
            {
                bestTotal = total;
                best = { line, after.cell };
            }

            if (number % beatsPerBar == 0 && total > bestBarTotal)
            {
                bestBarTotal = total;
                bestOnBar = { line, after.cell };
            }
        }

        return bestOnBar.cell > 0.0 && bestBarTotal >= bestTotal - std::max (2.0, 0.02 * std::abs (bestTotal)) ? bestOnBar : best;
    }

    /** 앞의 네 마디 타격이 지금의 템포로 모여 있으면, pin을 지나는 격자에서 얼마나 떨어져 모였는지 (초). 모여 있지 않으면 0. */
    double offsetAhead (double pin, double cell) const noexcept
    {
        const auto hits = window (pin, cell, lookAheadBars);

        if (hits.size() < 12)
            return 0.0;

        auto re = 0.0, im = 0.0;

        for (const auto time : hits)
        {
            re += std::cos ((time - pin) * twoPi / cell);
            im += std::sin ((time - pin) * twoPi / cell);
        }

        const auto count = static_cast<double> (hits.size());
        return std::hypot (re, im) / count >= std::max (0.6 * settings.level, 2.5 / std::sqrt (count)) ? std::atan2 (im, re) / twoPi * cell : 0.0;
    }

    const std::vector<double>& times;
    const TrackSettings& settings;
};

/** seedSeconds의 마디줄에서 시작해 마지막 타격을 지날 때까지 마디줄을 하나씩 놓는다 (칸 번호는 씨앗이 0). times는 시각 순이다. */
std::vector<Pin> trackForward (const std::vector<double>& times, double seedSeconds, double seedCell, const TrackSettings& settings)
{
    return Tracker (times, settings).run (seedSeconds, seedCell);
}

/** 같은 일을 거꾸로: seedSeconds의 마디줄에서 첫 타격 앞까지. 돌려주는 마디줄은 시각 순이고 마지막 것이 씨앗이다. */
std::vector<Pin> trackBackward (const std::vector<double>& times, double seedSeconds, double seedCell, const TrackSettings& settings)
{
    std::vector<double> mirrored (times.rbegin(), times.rend());

    for (auto& time : mirrored)
        time = -time;

    const auto pins = trackForward (mirrored, -seedSeconds, seedCell, settings);
    std::vector<Pin> result;
    result.reserve (pins.size());

    // 거울에서 본 "이 마디줄 다음 마디"는 제 방향으로는 앞 마디줄에서 시작하는 마디다.
    for (auto i = pins.size(); i-- > 0;)
        result.push_back ({ -pins[i].index, -pins[i].seconds, i > 0 && pins[i - 1].fitted, i > 0 && pins[i - 1].slowing });

    return result;
}

/** 마디줄 가운데 기준점으로 둘 것을 고른다: 고른 것들을 곧게 이은 줄에서 나머지가 tolerance(초) 넘게 벗어나지 않도록
    (가장 많이 벗어난 마디줄을 더해 가며 둘로 나눈다). 처음과 끝은 늘 남는다. */
std::vector<Pin> simplify (const std::vector<Pin>& pins, double tolerance)
{
    if (pins.size() < 3)
        return pins;

    std::vector<bool> kept (pins.size(), false);
    kept.front() = kept.back() = true;
    std::vector<std::pair<std::size_t, std::size_t>> spans { { 0, pins.size() - 1 } };

    while (! spans.empty())
    {
        const auto [first, last] = spans.back();
        spans.pop_back();

        const auto slope = (pins[last].seconds - pins[first].seconds) / (pins[last].index - pins[first].index);
        auto worst = first;
        auto worstApart = tolerance;

        for (auto i = first + 1; i < last; ++i)
        {
            if (const auto apart = std::abs (pins[i].seconds - (pins[first].seconds + (pins[i].index - pins[first].index) * slope)); apart > worstApart)
            {
                worstApart = apart;
                worst = i;
            }
        }

        if (worst != first)
        {
            kept[worst] = true;
            spans.push_back ({ first, worst });
            spans.push_back ({ worst, last });
        }
    }

    std::vector<Pin> knots;

    for (std::size_t i = 0; i < pins.size(); ++i)
        if (kept[i])
            knots.push_back (pins[i]);

    return knots;
}

/** 기준점의 시각을 타격에 맞춰 다듬는다 (기준점 사이를 곧게 이은 줄과 타격 사이의 최소제곱).
    타격의 칸 번호는 따라간 마디줄(tracked)로 매긴다. 잔 칸에서 멀리 떨어진 타격은 쓰지 않는다.
    fixed인 기준점은 그대로 두고, 나머지도 제자리에 살짝 붙잡아 둔다 (타격이 없는 곳의 기준점이 떠돌지 않게).
    기준점 사이마다 쓴 타격 수를 돌려준다. */
std::vector<int> refineKnots (std::vector<Pin>& knots, const std::vector<bool>& fixed, const std::vector<Pin>& tracked, const std::vector<double>& times, double parts)
{
    const auto count = knots.size();
    std::vector<int> used (count > 0 ? count - 1 : 0, 0);

    if (count < 2 || tracked.size() < 2)
        return used;

    constexpr auto hold = 0.25, fastened = 1.0e9;
    std::vector<double> diagonal (count), above (count, 0.0), right (count);

    for (std::size_t i = 0; i < count; ++i)
    {
        diagonal[i] = fixed[i] ? fastened : hold;
        right[i] = diagonal[i] * knots[i].seconds;
    }

    std::size_t span = 0;

    for (const auto time : times)
    {
        const auto place = placeAt (tracked, time).index * parts;
        const auto index = std::round (place) / parts;

        if (std::abs (place - std::round (place)) > offLine || index < knots.front().index || index > knots.back().index)
            continue;

        while (span + 2 < count && index >= knots[span + 1].index)
            ++span;

        const auto along = (index - knots[span].index) / (knots[span + 1].index - knots[span].index);
        ++used[span];
        diagonal[span] += (1.0 - along) * (1.0 - along);
        diagonal[span + 1] += along * along;
        above[span] += along * (1.0 - along);
        right[span] += (1.0 - along) * time;
        right[span + 1] += along * time;
    }

    // 삼중대각 연립방정식 (위아래가 같은 값)
    for (std::size_t i = 1; i < count; ++i)
    {
        const auto ratio = above[i - 1] / diagonal[i - 1];
        diagonal[i] -= ratio * above[i - 1];
        right[i] -= ratio * right[i - 1];
    }

    std::vector<double> solved (count);
    solved[count - 1] = right[count - 1] / diagonal[count - 1];

    for (auto i = count - 1; i-- > 0;)
        solved[i] = (right[i] - above[i] * solved[i + 1]) / diagonal[i];

    for (std::size_t i = 1; i < count; ++i)
        if (! (solved[i] > solved[i - 1]))
            return used;    // 뒤집혔다 (그럴 일은 없다): 따라간 자리를 그대로 쓴다

    for (std::size_t i = 0; i < count; ++i)
        if (! fixed[i])
            knots[i].seconds = solved[i];

    return used;
}

/** 기준점을 타격에 맞춰 다듬고, 없어도 되는 것을 뺀다. 템포가 바뀐 자리가 아니라 따라간 마디줄이 흔들려서 생긴 것들이다:
    - 양옆의 기준점을 곧게 이은 줄에서 pruneTolerance 안에 있는 기준점.
    - 맨 앞이나 맨 뒤의 구간을 가르는 기준점 가운데, 앞뒤의 템포 차이가 우연이라 볼 만한 것. 가장자리의 구간은 짧고
      (끝의 한 마디) 그 끝은 타격 바깥이라 템포가 흔들림에 휘둘린다. 타격 n개가 t초에 걸친 구간의 템포는 흔들림(20ms로 본다)
      때문에 20ms × √12 / (t × √n)쯤(비율) 불확실하다. 차이가 그 2.5배에 못 미치면 같은 템포로 본다.
    줄에서 가장 덜 벗어난 것부터 하나씩 빼고 다시 다듬는다. fixed인 기준점은 빼지 않는다. */
void settleKnots (std::vector<Pin>& knots, std::vector<bool>& fixed, const std::vector<Pin>& tracked, const std::vector<double>& times, double parts)
{
    constexpr auto jitter = 0.020;

    for (;;)
    {
        const auto used = refineKnots (knots, fixed, tracked, times, parts);

        if (knots.size() < 3)
            return;

        const auto cellOf = [&] (std::size_t span) { return (knots[span + 1].seconds - knots[span].seconds) / (knots[span + 1].index - knots[span].index); };
        const auto unsure = [&] (std::size_t span)
        {
            return jitter * std::sqrt (12.0) / ((knots[span + 1].seconds - knots[span].seconds) * std::sqrt (static_cast<double> (std::max (1, used[span]))));
        };

        std::size_t least = 0;
        auto leastApart = 1.0e9;

        for (std::size_t i = 1; i + 1 < knots.size(); ++i)
        {
            if (fixed[i])
                continue;

            const auto& from = knots[i - 1];
            const auto& to = knots[i + 1];
            const auto onLine = from.seconds + (knots[i].index - from.index) * (to.seconds - from.seconds) / (to.index - from.index);
            const auto apart = std::abs (knots[i].seconds - onLine);
            const auto same = (i == 1 || i + 2 == knots.size()) && std::abs (std::log (cellOf (i) / cellOf (i - 1))) < 2.5 * std::max (unsure (i - 1), unsure (i));

            if ((apart < pruneTolerance || same) && apart < leastApart)
            {
                leastApart = apart;
                least = i;
            }
        }

        if (least == 0)
            return;

        knots.erase (knots.begin() + static_cast<std::ptrdiff_t> (least));
        fixed.erase (fixed.begin() + static_cast<std::ptrdiff_t> (least));
    }
}

/** 타격이 격자의 잔 칸(칸을 parts로 나눈 것)에서 벗어난 정도의 가운뎃값 (초). */
double medianApart (const std::vector<Pin>& lines, const std::vector<double>& times, double parts)
{
    std::vector<double> apart;
    apart.reserve (times.size());

    for (const auto time : times)
    {
        const auto place = placeAt (lines, time);
        const auto fine = place.index * parts;
        apart.push_back (std::abs (fine - std::round (fine)) * std::abs (place.cell) / parts);
    }

    const auto middle = apart.begin() + static_cast<std::ptrdiff_t> (apart.size() / 2);
    std::nth_element (apart.begin(), middle, apart.end());
    return *middle;
}

/** 타격이 격자의 칸에 모인 정도 (0 ~ 1). */
double strengthOn (const std::vector<Pin>& lines, const std::vector<double>& times) noexcept
{
    auto re = 0.0, im = 0.0;

    for (const auto time : times)
    {
        const auto turn = placeAt (lines, time).index * twoPi;
        re += std::cos (turn);
        im += std::sin (turn);
    }

    return std::hypot (re, im) / static_cast<double> (times.size());
}

/** 타격의 자리에서 두 격자(칸 번호는 같은 것으로 센다)가 threshold(초) 넘게 벗어나 있는 타격의 비율. */
double shareApart (const std::vector<Pin>& one, const std::vector<Pin>& other, const std::vector<double>& times, double threshold) noexcept
{
    auto apart = 0;

    for (const auto time : times)
        apart += std::abs (secondsAt (other, placeAt (one, time).index) - time) > threshold ? 1 : 0;

    return static_cast<double> (apart) / static_cast<double> (times.size());
}

/** 전체를 따라간 격자(followed)가 견줄 격자(other)보다 뚜렷이 나은지: 타격이 잔 칸에서 벗어난 정도의 가운뎃값이 30% 넘게
    줄었거나, 10% 넘게 줄면서 칸에 모인 정도가 0.15 넘게 올랐다. 뒤의 것은 가운뎃값이 많이 줄 수 없는 곡을 위한 것이다:
    가운데의 한 구간만 다른 템포인 곡(나머지 타격은 이미 잘 놓여 있다), 잔 칸이 흔들림에 견주어 좁은 빠른 곡. */
bool isClearlyBetter (const std::vector<Pin>& followed, const std::vector<Pin>& other, const std::vector<double>& times, double parts)
{
    const auto ratio = medianApart (followed, times, parts) / std::max (1.0e-9, medianApart (other, times, parts));
    return ratio <= clearlyBetter || (ratio <= 0.9 && strengthOn (followed, times) >= strengthOn (other, times) + 0.15);
}

/** 0초(원래 시계) 이후의 첫 마디줄의 칸 번호. zeroSeconds는 그 0초, barIndex는 마디줄 하나의 칸 번호다. */
double firstBarIndex (const std::vector<Pin>& knots, double zeroSeconds, double barIndex, double barCells) noexcept
{
    return barIndex + std::ceil ((placeAt (knots, zeroSeconds).index - barIndex) / barCells - 1.0e-9) * barCells;
}

/** 기준점들(칸 번호와 시각)로 박 격자를 만든다. zeroIndex의 칸이 박 0이다 (마디줄이어야 한다).
    기준점마다 그 뒤의 템포를 적고, 템포가 그대로인 기준점은 두지 않는다. */
TempoMap makeMap (const std::vector<Pin>& knots, double base, const Lattice& lattice, double zeroIndex)
{
    std::vector<TempoAnchor> anchors;

    for (std::size_t i = 0; i + 1 < knots.size(); ++i)
    {
        const auto bpm = 60.0 * (knots[i + 1].index - knots[i].index) / (lattice.cellsPerBeat * (knots[i + 1].seconds - knots[i].seconds));

        if (! anchors.empty() && std::abs (bpm / anchors.back().bpm - 1.0) < 1.0e-6)
            continue;

        anchors.push_back ({ knots[i].seconds + base, (knots[i].index - zeroIndex) / lattice.cellsPerBeat, bpm });
    }

    // 첫 기준점은 박 0에 둔다 (같은 줄 위에서 옮긴다). 박 0보다 앞에서 끝나는 구간(첫 마디줄 앞의 몇 타)은 두지 않는다:
    // 그 앞은 박 0의 템포로 거슬러 센다.
    while (anchors.size() >= 2 && anchors[1].beat <= 0.0)
        anchors.erase (anchors.begin());

    if (! anchors.empty())
    {
        anchors.front().seconds -= anchors.front().beat * 60.0 / anchors.front().bpm;
        anchors.front().beat = 0.0;
    }

    TempoMap map;
    map.setAnchors (std::move (anchors));
    map.beatsPerBar = lattice.beatsPerBar;
    return map;
}

/** 박 격자로 쓸 수 있는지: 기준점의 시각과 박 번호가 함께 커지고, 템포가 터무니없지 않다. */
bool isSound (const TempoMap& map) noexcept
{
    const auto& anchors = map.getAnchors();

    for (std::size_t i = 0; i < anchors.size(); ++i)
    {
        if (! (anchors[i].bpm >= 20.0 && anchors[i].bpm <= 500.0) || ! std::isfinite (anchors[i].seconds) || ! std::isfinite (anchors[i].beat))
            return false;

        if (i > 0 && ! (anchors[i].seconds > anchors[i - 1].seconds && anchors[i].beat > anchors[i - 1].beat))
            return false;
    }

    return ! anchors.empty();
}

/** 일정한 격자가 연주의 어디에 맞는지 (그 격자의 마디 번호로 센다). */
struct SteadyCore
{
    bool found = false;               // 네 마디 창이 steadyRun번 잇달아 맞는 곳이 있다
    int first = 0, last = 0;          // 그런 곳이 처음 시작하는 마디와, 마지막으로 그런 창의 마디
    int lowest = 0, highest = 0;      // 첫 타격과 마지막 타격이 든 마디
    double steadiness = 1.0;          // 타격이 그 격자의 칸 길이로 모여 있는 창 가운데, 치우침까지 맞는 창의 비율
};

/** 마디줄마다 앞의 네 마디를 본다: 타격이 일정한 격자의 칸 길이로 모여 있고 치우침이 lockTolerance 안이면 맞는 창이다.
    타격이 거의 없는 창은 맞는 것으로 친다 (아니라는 근거가 없다).

    모여 있는데 치우침이 큰 창이 많으면(steadiness가 낮으면) 템포가 조금씩 흐르는 곡이다: 일정한 격자의 템포와 비슷한
    곳마다 타격이 모이기는 하지만 자리가 제각각이다. 템포가 아예 다른 구간의 창은 모이지 않아서 여기에 세지 않는다. */
SteadyCore findSteadyCore (const std::vector<double>& times, double firstLine, const Lattice& lattice, double level)
{
    SteadyCore core;
    const auto bar = lattice.barCells() * lattice.cell;
    const auto tolerance = std::min (lockTolerance, 0.35 * lattice.cell);

    core.lowest = static_cast<int> (std::floor ((times.front() - firstLine) / bar));
    core.highest = static_cast<int> (std::floor ((times.back() - firstLine) / bar));

    std::vector<bool> agrees;
    auto gathered = 0, inPlace = 0;

    for (int number = core.lowest; number <= core.highest; ++number)
    {
        const auto line = firstLine + number * bar;
        const auto hits = hitsBetween (times, line - 0.5 * lattice.cell, line + lookAheadBars * bar - 0.5 * lattice.cell);

        if (hits.size() < 12)
        {
            agrees.push_back (true);
            continue;
        }

        auto re = 0.0, im = 0.0;

        for (const auto time : hits)
        {
            re += std::cos ((time - line) * twoPi / lattice.cell);
            im += std::sin ((time - line) * twoPi / lattice.cell);
        }

        const auto count = static_cast<double> (hits.size());
        const auto together = std::hypot (re, im) / count >= std::max (0.5 * level, 2.0 / std::sqrt (count));
        const auto near = std::abs (std::atan2 (im, re) / twoPi * lattice.cell) <= tolerance;

        agrees.push_back (together && near);
        gathered += together ? 1 : 0;
        inPlace += together && near ? 1 : 0;
    }

    core.steadiness = gathered > 0 ? static_cast<double> (inPlace) / gathered : 1.0;

    // 맞는 창이 steadyRun번 이어지는 첫 곳과 마지막 곳
    const auto total = static_cast<int> (agrees.size());
    auto run = 0, firstRunStart = -1, lastRunEnd = -1;

    for (int i = 0; i < total; ++i)
    {
        run = agrees[static_cast<std::size_t> (i)] ? run + 1 : 0;

        if (run >= steadyRun)
        {
            if (firstRunStart < 0)
                firstRunStart = i - run + 1;

            lastRunEnd = i;
        }
    }

    if (firstRunStart < 0)
        return core;

    core.found = true;
    core.first = core.lowest + firstRunStart;
    core.last = core.lowest + lastRunEnd;
    return core;
}

/** 따라가기를 시작할 마디줄. */
struct Seed
{
    bool found = false;
    double seconds = 0.0;    // 마디줄의 시각
    double level = 0.0;      // 그곳의 타격이 격자에 모인 정도
    Lattice lattice;
};

/** 일정한 격자가 가장 잘 맞는 네 마디의 첫 마디줄. */
Seed seedOnSteady (const std::vector<double>& times, double firstLine, const Lattice& lattice)
{
    Seed seed;
    seed.lattice = lattice;
    const auto bar = lattice.barCells() * lattice.cell;
    auto mostHits = std::size_t (0);

    for (auto line = firstLine + std::floor ((times.front() - firstLine) / bar) * bar; line <= times.back(); line += bar)
    {
        const auto hits = hitsBetween (times, line - 0.5 * lattice.cell, line + lookAheadBars * bar - 0.5 * lattice.cell);
        const auto score = scorePinned (hits, line, lattice.cell).score;

        // 타격이 넉넉한(24타 이상) 창 가운데서 고르고, 그런 창이 없으면 타격이 가장 많은 창
        const auto enough = hits.size() >= 24, hadEnough = mostHits >= 24;

        if (hits.size() >= 12 && (enough != hadEnough ? enough : enough ? score > seed.level : hits.size() > mostHits))
        {
            seed.found = true;
            seed.seconds = line;
            seed.level = score;
            mostHits = hits.size();
        }
    }

    return seed;
}

/** 일정한 격자를 쓸 수 없는 연주에서: 토막(20초, 4분의 3씩 겹친다)마다 따로 일정한 격자를 찾아, 타격이 가장 잘 모인 토막의
    마디줄에서 시작한다. 짧은 토막에서는 박과 마디를 세는 법이 엉뚱하게 나오기도 하므로, 토막들 사이에서 가장 흔한 법
    (박의 칸 수, 마디의 박 수, 박을 나눈 수)으로 나온 토막 가운데서 고른다. */
Seed seedOnChunk (const Played& played, const TempoFitOptions& options)
{
    const auto& times = played.times;
    std::vector<Seed> found;

    for (auto from = 0.0; from < times.back(); from += 0.25 * chunkSeconds)
    {
        const auto first = std::lower_bound (times.begin(), times.end(), from) - times.begin();
        const auto last = std::lower_bound (times.begin(), times.end(), from + chunkSeconds) - times.begin();

        if (last - first < 48)
            continue;

        const std::vector<TempoFitHit> hits (played.hits.begin() + first, played.hits.begin() + last);
        const auto steady = fitSteady (makePlayed (hits), options);

        if (! steady.fit.found)
            continue;

        Seed seed;
        seed.found = true;
        seed.lattice = latticeOf (steady);
        seed.level = steady.fit.strength;

        const auto bar = seed.lattice.barCells() * seed.lattice.cell;
        const auto firstLine = steady.fit.map.secondsAt (0.0);    // played.times와 같은 시계다 (토막의 타격을 그대로 넘겼다)
        seed.seconds = firstLine + std::ceil ((from - firstLine) / bar) * bar;
        found.push_back (seed);
    }

    const auto sameCount = [] (const Seed& a, const Seed& b)
    {
        return a.lattice.cellsPerBeat == b.lattice.cellsPerBeat && a.lattice.beatsPerBar == b.lattice.beatsPerBar && a.lattice.division == b.lattice.division;
    };

    Seed best;
    std::ptrdiff_t mostVotes = 0;

    for (const auto& seed : found)
    {
        const auto votes = std::count_if (found.begin(), found.end(), [&] (const Seed& other) { return sameCount (seed, other); });

        if (votes > mostVotes || (votes == mostVotes && seed.level > best.level))
        {
            mostVotes = votes;
            best = seed;
        }
    }

    return best;
}

/** 씨앗에서 앞뒤로 끝까지 따라간 마디줄 (시각 순, 칸 번호는 씨앗이 0). */
std::vector<Pin> trackAll (const std::vector<double>& times, const Seed& seed, double steadyCell)
{
    const TrackSettings settings { seed.lattice.barCells(), seed.lattice.cellsPerBeat, steadyCell, seed.level, seed.lattice.parts() };
    auto pins = trackBackward (times, seed.seconds, seed.lattice.cell, settings);
    const auto onward = trackForward (times, seed.seconds, seed.lattice.cell, settings);

    pins.back().fitted = onward.front().fitted;
    pins.back().slowing = onward.front().slowing;
    pins.insert (pins.end(), onward.begin() + 1, onward.end());
    return pins;
}

/** 씨앗에서 전체를 따라가 기준점들을 만든다 (칸 번호는 씨앗이 0). */
std::vector<Pin> followAll (const std::vector<double>& times, const Seed& seed, double steadyCell)
{
    const auto pins = trackAll (times, seed, steadyCell);
    auto knots = simplify (pins, knotTolerance);
    std::vector<bool> fixed (knots.size(), false);
    settleKnots (knots, fixed, pins, times, seed.lattice.parts());
    return knots;
}

/** 일정한 격자가 맞는 구간(core)의 앞과 뒤를 따라가 본다. 따라갈 만한 쪽이 있으면 기준점들을 돌려준다
    (칸 번호는 일정한 격자의 것: 박 0의 마디줄이 0). 없으면 빈 것. leadsIn은 앞쪽을 따라갔는지.

    일정한 격자의 구간에서 시작해 바깥으로 따라가고(isWorthFollowing이 받아들일 때만), 기준점을 타격에 맞춰 다듬는다.
    다듬은 기준점이 아직 일정한 격자 위에 있으면(pruneTolerance 안) 거기까지가 일정한 격자다: 그 기준점을 일정한 격자의
    시각에 두고 움직이지 않게 한다. 그래서 템포가 바뀌는 자리의 앞쪽은 일정한 격자 그대로다. */
std::vector<Pin> followEdges (const std::vector<double>& times, const std::vector<Pin>& steadyLine, const Lattice& lattice, const SteadyCore& core,
                              double level, bool& leadsIn)
{
    const auto barCells = lattice.barCells();
    const auto lineOf = [&] (int number) { return Pin { number * barCells, secondsAt (steadyLine, number * barCells) }; };
    const TrackSettings settings { barCells, lattice.cellsPerBeat, lattice.cell, level, lattice.parts() };
    const auto inSteadyCells = [barCells] (std::vector<Pin> pins, int number)
    {
        for (auto& pin : pins)
            pin.index += number * barCells;

        return pins;
    };

    std::vector<Pin> before, after;

    // 맞는 창의 끝 가까이는 이미 다른 템포일 수 있다 (네 마디 창의 뒤쪽 한두 마디가 달라도 맞는 창으로 보인다).
    // 그래서 맞는 구간의 끝에서 네 마디 안쪽으로 들어와 시작한다.
    const auto leadFrom = std::min (core.first + 8, core.last), trailFrom = std::max (core.last - 4, core.first);

    if (core.first > core.lowest)
        if (before = inSteadyCells (trackBackward (times, lineOf (leadFrom).seconds, lattice.cell, settings), leadFrom);
            ! isWorthFollowing (before, steadyLine, times, lattice.parts(), false))
            before.clear();

    if (core.last < core.highest)
        if (after = inSteadyCells (trackForward (times, lineOf (trailFrom).seconds, lattice.cell, settings), trailFrom);
            ! isWorthFollowing (after, steadyLine, times, lattice.parts(), true))
            after.clear();

    if (before.empty() && after.empty())
        return {};

    // 따라간 마디줄과 기준점. 따라가기 시작한 마디줄과 반대쪽 끝은 일정한 격자 위에 있고 움직이지 않는다.
    std::vector<Pin> tracked, knots;
    std::vector<bool> fixed;

    if (before.empty())
    {
        tracked = knots = { lineOf (core.lowest) };
        fixed = { true };
    }
    else
    {
        before.back().seconds = lineOf (leadFrom).seconds;
        tracked = before;
        knots = simplify (before, knotTolerance);
        fixed.assign (knots.size(), false);
        fixed.back() = true;
    }

    if (! after.empty())
        after.front().seconds = lineOf (trailFrom).seconds;

    const auto rest = after.empty() ? std::vector<Pin> { lineOf (core.highest + 1) } : after;
    const auto restKnots = simplify (rest, knotTolerance);
    tracked.insert (tracked.end(), rest.begin(), rest.end());
    knots.insert (knots.end(), restKnots.begin(), restKnots.end());
    fixed.push_back (true);
    fixed.insert (fixed.end(), restKnots.size() - 1, false);

    settleKnots (knots, fixed, tracked, times, lattice.parts());

    // 템포가 바뀌는 자리를 일정한 격자 위에 둔다.
    const auto onSteady = [&] (const Pin& knot) { return std::abs (knot.seconds - secondsAt (steadyLine, knot.index)) <= pruneTolerance; };
    const auto moveJunction = [&] (std::size_t from, std::size_t to)
    {
        knots[to].seconds = secondsAt (steadyLine, knots[to].index);
        fixed[to] = true;
        knots.erase (knots.begin() + static_cast<std::ptrdiff_t> (from));
        fixed.erase (fixed.begin() + static_cast<std::ptrdiff_t> (from));
    };

    if (! after.empty())
        for (auto junction = static_cast<std::size_t> (std::find (fixed.rbegin(), fixed.rend(), true).base() - fixed.begin()) - 1;
             junction + 2 < knots.size() && onSteady (knots[junction + 1]);)
            moveJunction (junction, junction + 1);

    if (! before.empty())
        for (auto junction = static_cast<std::size_t> (std::find (fixed.begin(), fixed.end(), true) - fixed.begin());
             junction >= 2 && onSteady (knots[junction - 1]); --junction)
            moveJunction (junction, junction - 1);

    settleKnots (knots, fixed, tracked, times, lattice.parts());
    leadsIn = ! before.empty();
    return knots;
}

/** 전체를 따라간 격자에서 박과 마디를 세는 법을 다시 찾는다: 격자를 곧게 편 연주(칸이 모두 같은 길이)는 템포가 일정한
    연주이므로 일정한 격자를 찾을 때와 똑같이 찾는다. lattice의 박·마디·칸 수와, 마디줄 하나의 칸 번호(barIndex)를 고친다.
    곧게 펴도 타격이 모이지 않으면 false (lattice와 barIndex는 그대로다). */
bool recountBars (const Played& played, const std::vector<Pin>& knots, const TempoFitOptions& options, Lattice& lattice, double& barIndex)
{
    const auto mean = (knots.back().seconds - knots.front().seconds) / (knots.back().index - knots.front().index);
    std::vector<TempoFitHit> straightened;
    straightened.reserve (played.hits.size());

    for (const auto& hit : played.hits)
        straightened.push_back ({ placeAt (knots, hit.seconds).index * mean, hit.part });

    const auto even = fitSteady (makePlayed (straightened), options);

    if (! even.fit.found)
        return false;

    // 박의 길이를 칸 수로 (1/12칸 단위로 맞아떨어져야 한다: 칸은 박의 1/8 ~ 2배다)
    const auto cells = even.fit.map.beatSecondsAt (0.0) / mean;
    const auto rounded = std::round (cells * 12.0) / 12.0;

    if (rounded > 0.0 && std::abs (cells / rounded - 1.0) < 0.02)
    {
        lattice.cellsPerBeat = rounded;
        lattice.beatsPerBar = even.fit.map.beatsPerBar;
        lattice.division = even.fit.division;
        barIndex = even.fit.map.secondsAt (0.0) / mean;

        if (rounded == std::round (rounded))
            barIndex = std::round (barIndex);    // 박이 칸의 배수이면 마디줄은 칸 위다
    }

    return true;
}

/** 템포가 바뀌는 곡인지 보고, 그렇다면 기준점이 여럿인 격자를 돌려준다. 아니면 steady의 격자를 그대로 돌려준다.

    일정한 격자를 뼈대로 쓸 수 있으면 (찾았고, 타격이 모여 있는 창의 대부분에서 치우침까지 맞으면):
    1. 그 격자가 맞는 구간의 앞과 뒤가 다른 템포인지 본다 (followEdges). 맞는 구간은 그 격자 그대로다.
    2. 전체를 따라간 격자가 뚜렷이 낫고(isClearlyBetter), 타격의 driftShare 넘게가 일정한 격자에서 driftApart 넘게
       벗어난 곳에 있으면 전체를 따라간 격자를 쓴다 (일정한 격자 둘레를 오르내리는 곡).
    쓸 수 없으면 (조금씩 흐르는 곡, 템포가 여러 번 바뀌어 어느 한 템포도 대부분이 아닌 곡) 전체를 따라간다.
    일정한 격자가 있기는 했으면 그것보다 타격이 뚜렷이 잘 모여야 받아들인다. */
TempoFit followTempo (const Played& played, const Steady& steady, const TempoFitOptions& options)
{
    const auto& times = played.times;
    const auto base = played.base;

    if (times.size() < minimumHits || times.back() < minimumSpan)
        return steady.fit;

    const auto finish = [&] (TempoMap map, const std::vector<Pin>& knots, const Lattice& lattice)
    {
        if (! isSound (map))
            return steady.fit;    // 그럴 일은 없지만, 쓸 수 없는 격자를 내보내지는 않는다

        TempoFit fit;
        fit.found = true;
        fit.map = std::move (map);
        fit.division = lattice.division;
        fit.cellSeconds = (knots.back().seconds - knots.front().seconds) / (knots.back().index - knots.front().index);
        fit.strength = strengthOn (knots, times);
        fit.medianAbsMs = medianAbsMsOf (times, base, fit.map, fit.division);
        return fit;
    };

    Seed seed;
    std::vector<Pin> knots;    // 전체를 따라간 격자의 기준점
    auto seedIndex = 0.0;      // knots에서 씨앗의 마디줄의 칸 번호
    auto steadyCell = 0.0;     // 일정한 격자를 뼈대로 쓸 때 그 칸 길이

    if (steady.fit.found)
    {
        const auto lattice = latticeOf (steady);
        const auto barCells = lattice.barCells();
        const auto bar = barCells * lattice.cell;
        const auto firstLine = steady.fit.map.secondsAt (0.0) - base;    // 박 0의 마디줄: 칸 번호 0

        seed = seedOnSteady (times, firstLine, lattice);

        // 가장 잘 맞는 창에서도 타격이 그 격자에 모여 있지 않으면 쓸 수 없는 격자다.
        if (seed.found && seed.level >= 0.3)
        {
            const auto core = findSteadyCore (times, firstLine, lattice, seed.level);
            const std::vector<Pin> steadyLine { Pin { core.lowest * barCells, firstLine + core.lowest * bar },
                                                Pin { (core.highest + 1) * barCells, firstLine + (core.highest + 1) * bar } };

            steadyCell = lattice.cell;
            seedIndex = std::round ((seed.seconds - firstLine) / bar) * barCells;
            knots = followAll (times, seed, steadyCell);

            for (auto& knot : knots)
                knot.index += seedIndex;    // 칸 번호를 일정한 격자의 것으로 (씨앗의 마디줄이 0이었다)

            if (core.steadiness >= mostlySteady)
            {
                auto leadsIn = false;
                const auto edges = core.found ? followEdges (times, steadyLine, lattice, core, seed.level, leadsIn) : std::vector<Pin>();
                const auto& chosen = edges.empty() ? steadyLine : edges;

                if (knots.size() < 3 || ! isClearlyBetter (knots, chosen, times, lattice.parts()) || shareApart (knots, chosen, times, driftApart) < driftShare)
                {
                    if (edges.empty())
                        return steady.fit;    // 템포가 일정한 곡

                    // 일정한 격자에 가장자리만 따라간 것: 박과 마디를 세는 법은 일정한 격자 그대로다.
                    // 처음이 일정한 격자의 구간이면 박 0도 첫 기준점도 그 격자의 것과 똑같다.
                    auto map = makeMap (edges, base, lattice, leadsIn ? firstBarIndex (edges, -base, 0.0, barCells) : 0.0);

                    if (auto anchors = map.getAnchors(); ! leadsIn && ! anchors.empty())
                    {
                        anchors.front() = steady.fit.map.getAnchors().front();
                        map.setAnchors (std::move (anchors));
                        map.beatsPerBar = lattice.beatsPerBar;
                    }

                    return finish (std::move (map), edges, lattice);
                }
            }
            else if (knots.size() < 3 || strengthOn (knots, times) < strengthOn (steadyLine, times) + 0.15
                     || medianApart (knots, times, lattice.parts()) > medianApart (steadyLine, times, lattice.parts()))
            {
                return steady.fit;    // 흐르는 것처럼 보이지만 따라가도 타격이 더 모이지 않는다
            }
        }
    }

    if (knots.empty())
    {
        // 일정한 격자가 없거나 쓸 수 없다: 가장 잘 맞는 토막에서 시작해 전체를 따라간다.
        seed = seedOnChunk (played, options);

        if (! seed.found)
            return steady.fit;

        seedIndex = 0.0;
        knots = followAll (times, seed, 0.0);

        // 따라간 격자가 곧은 줄 하나와 다를 바 없으면 (기준점들이 흔들림을 따라간 것이다) 템포 하나로 한다.
        // 흔들림이 커서 일정한 격자를 찾지 못한 연주가 여기서 템포 하나의 격자를 얻는다.
        if (knots.size() > 2)
        {
            std::vector<Pin> straight { knots.front(), knots.back() };
            std::vector<bool> fixed (2, false);
            settleKnots (straight, fixed, knots, times, seed.lattice.parts());

            if (medianApart (straight, times, seed.lattice.parts()) <= 1.1 * medianApart (knots, times, seed.lattice.parts()))
                knots = std::move (straight);
        }
    }

    if (knots.size() < 2)
        return steady.fit;

    // 전체를 따라간 격자: 박과 마디를 세는 법을 격자를 곧게 편 연주에서 다시 찾는다.
    auto lattice = seed.lattice;
    auto barIndex = seedIndex;    // 마디줄 하나의 칸 번호

    if (! recountBars (played, knots, options, lattice, barIndex) && steadyCell <= 0.0)
        return steady.fit;    // 곧게 펴도 타격이 모이지 않는다: 찾지 못했다

    // 마디의 길이나 자리가 따라갈 때와 달라졌으면 그 마디줄로 한 번 더 따라간다 (기준점이 마디줄에 놓이도록).
    if (const auto barCells = lattice.barCells(); barCells >= 1.0 && barCells == std::round (barCells)
                                                    && (barCells != seed.lattice.barCells() || std::abs (std::remainder (barIndex - seedIndex, barCells)) > 1.0e-6))
    {
        auto again = seed;
        const auto index = barIndex + std::round ((seedIndex - barIndex) / barCells) * barCells;    // 씨앗에 가장 가까운 마디줄
        again.seconds = secondsAt (knots, index);
        again.lattice = lattice;
        again.lattice.cell = placeAt (knots, again.seconds).cell;

        auto recounted = followAll (times, again, steadyCell);

        for (auto& knot : recounted)
            knot.index += index;

        if (recounted.size() >= 2 && medianApart (recounted, times, lattice.parts()) <= 1.15 * medianApart (knots, times, lattice.parts()))
            knots = std::move (recounted);
    }

    auto fit = finish (makeMap (knots, base, lattice, firstBarIndex (knots, -base, barIndex, lattice.barCells())), knots, lattice);

    // 일정한 격자가 있기는 했는데 쓸 수 없어서 토막에서 시작한 것이면, 그 격자보다 뚜렷이 잘 놓여야 한다.
    if (steady.fit.found && steadyCell <= 0.0 && fit.medianAbsMs > 0.85 * steady.fit.medianAbsMs)
        return steady.fit;

    return fit;
}

} // namespace

TempoFit fitTempo (const std::vector<TempoFitHit>& hits, const TempoFitOptions& options)
{
    const auto played = makePlayed (hits);
    const auto steady = fitSteady (played, options);
    return options.followTempoChanges ? followTempo (played, steady, options) : steady.fit;
}

} // namespace hvd
