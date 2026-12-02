#include "RhythmGame.h"

#include <algorithm>
#include <cmath>

namespace hvd
{

namespace
{

constexpr double scoreWeights[numJudgements] = { 0.0, 1.0, 0.7, 0.4, 0.0 };

} // namespace

void RhythmGame::start (std::vector<ChartNote> newNotes, const JudgeWindows& newWindows, double playbackSpeed, bool relaxedLanes)
{
    notes = std::move (newNotes);
    std::stable_sort (notes.begin(), notes.end(), [] (const ChartNote& a, const ChartNote& b) { return a.seconds < b.seconds; });

    results.assign (notes.size(), Judgement::pending);
    windows = newWindows;
    speed = playbackSpeed > 0.0 ? playbackSpeed : 1.0;
    relaxed = relaxedLanes;

    firstPending = 0;
    counts.fill (0);
    combo = 0;
    maxCombo = 0;
    offsetSum = 0.0;
    timedHits = 0;
    earlyHits = 0;
    lateHits = 0;
}

bool RhythmGame::laneMatches (Lane played, Lane wanted) const noexcept
{
    if (played == wanted)
        return true;

    return relaxed && ((isTomLane (played) && isTomLane (wanted)) || (isCymbalLane (played) && isCymbalLane (wanted)));
}

void RhythmGame::record (std::size_t index, Judgement judgement) noexcept
{
    results[index] = judgement;
    ++counts[static_cast<std::size_t> (judgement)];

    if (judgement == Judgement::miss)
    {
        combo = 0;
    }
    else
    {
        ++combo;
        maxCombo = std::max (maxCombo, combo);
    }

    while (firstPending < notes.size() && results[firstPending] != Judgement::pending)
        ++firstPending;
}

RhythmGame::HitResult RhythmGame::hit (Lane lane, double songSeconds) noexcept
{
    const auto reach = windows.good * speed;

    // 판정 구간 안의 노트 가운데 가장 가까운 것을 고른다. 이미 맞힌 노트도 견준다. 그게 가장 가까우면 이 타격은
    // 그 노트에 붙은 여분(두 번 누름, 플램의 꾸밈음, 누르고 있어 이어진 타격)이라 버린다. 다음 노트를 내주면
    // 그 노트를 치려던 타격이 또 다음 노트로 밀려 줄줄이 빠른 판정이 된다.
    // relaxed에서는 같은 레인의 노트를 perfect 구간만큼 가깝게 쳐 준다. 거의 같은 자리일 때만 앞선다.
    const auto sameLaneBonus = relaxed ? windows.perfect * speed : 0.0;
    const auto first = std::lower_bound (notes.begin(), notes.end(), songSeconds - reach,
                                         [] (const ChartNote& note, double seconds) { return note.seconds < seconds; });

    auto best = notes.size();
    auto bestScore = 0.0;

    for (auto i = static_cast<std::size_t> (first - notes.begin()); i < notes.size() && notes[i].seconds <= songSeconds + reach; ++i)
    {
        if (! laneMatches (lane, notes[i].lane))
            continue;

        const auto score = std::abs (notes[i].seconds - songSeconds) - (notes[i].lane == lane ? sameLaneBonus : 0.0);

        // 똑같이 가까우면 아직 치지 않은 노트 (같은 자리에 노트가 둘일 때)
        if (best == notes.size() || score < bestScore
            || (score == bestScore && results[i] == Judgement::pending && results[best] != Judgement::pending))
        {
            best = i;
            bestScore = score;
        }
    }

    HitResult result;

    if (best == notes.size() || results[best] != Judgement::pending)
        return result;

    const auto offset = (songSeconds - notes[best].seconds) / speed;
    const auto distance = std::abs (offset);

    result.note = static_cast<int> (best);
    result.offsetSeconds = offset;
    result.judgement = distance <= windows.perfect ? Judgement::perfect
                     : distance <= windows.great   ? Judgement::great
                                                   : Judgement::good;

    offsetSum += offset;
    ++timedHits;

    if (offset < -windows.perfect)
        ++earlyHits;
    else if (offset > windows.perfect)
        ++lateHits;

    record (best, result.judgement);
    return result;
}

int RhythmGame::advance (double songSeconds) noexcept
{
    const auto reach = windows.good * speed;
    auto missed = 0;

    for (auto i = firstPending; i < notes.size() && notes[i].seconds + reach < songSeconds; ++i)
    {
        if (results[i] == Judgement::pending)
        {
            record (i, Judgement::miss);
            ++missed;
        }
    }

    return missed;
}

int RhythmGame::getJudgedCount() const noexcept
{
    return counts[1] + counts[2] + counts[3] + counts[4];
}

double RhythmGame::getAccuracy() const noexcept
{
    const auto judged = getJudgedCount();

    if (judged == 0)
        return 1.0;

    auto sum = 0.0;

    for (int i = 1; i < numJudgements; ++i)
        sum += scoreWeights[i] * counts[static_cast<std::size_t> (i)];

    return sum / judged;
}

int RhythmGame::getScore() const noexcept
{
    if (notes.empty())
        return 0;

    auto sum = 0.0;

    for (int i = 1; i < numJudgements; ++i)
        sum += scoreWeights[i] * counts[static_cast<std::size_t> (i)];

    const auto total = static_cast<double> (notes.size());
    return static_cast<int> (std::lround (1000000.0 * (0.9 * sum / total + 0.1 * maxCombo / total)));
}

char RhythmGame::getGrade() const noexcept
{
    if (notes.empty())
        return 'D';

    auto sum = 0.0;

    for (int i = 1; i < numJudgements; ++i)
        sum += scoreWeights[i] * counts[static_cast<std::size_t> (i)];

    const auto accuracy = sum / static_cast<double> (notes.size());

    return accuracy >= 0.95 ? 'S'
         : accuracy >= 0.88 ? 'A'
         : accuracy >= 0.78 ? 'B'
         : accuracy >= 0.65 ? 'C'
                            : 'D';
}

} // namespace hvd
