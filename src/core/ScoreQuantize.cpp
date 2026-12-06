#include "ScoreQuantize.h"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <map>
#include <span>
#include <string_view>

namespace hvd
{

namespace
{

constexpr double flamSeconds = 0.040;            // 같은 칸에 놓인 둘이 이 안에 여리게-세게로 이어졌으면 플램
constexpr double graceSeconds = 0.050;           // 이어서 낸 타격이 앞 타격의 이 안이고 더 세면 꾸밈음 뒤의 본음
constexpr std::size_t maxGraceNotes = 2;         // 본음 앞의 꾸밈음: 플램 하나, 드래그 둘
constexpr double attachSeconds = 0.5;            // 이어서 낸 타격은 그 패드를 이 안에 친 것이 있어야 붙인다
constexpr double uncertainBeyond = 0.35;         // 놓인 칸에서 칸 길이의 이만큼 넘게 벗어나면 애매한 음표
constexpr std::size_t minimumHitsForLean = 8;    // 이보다 적게 친 것에서는 치우침을 재지 않는다

// 이어서 낸 타격이 앞 타격에서 칸 길이의 이만큼 넘게 떨어져 있으면 리듬으로 친 것이다: 따로 음표로 적는다.
constexpr double rhythmicGap = 0.8;

// 드문 칸 가려 보기
constexpr std::size_t minimumHitsForWeights = 48;    // 곧은 박에 친 것이 이보다 적으면 가려 보지 않는다
constexpr double narrowestRareCell = 0.2;            // 드문 칸으로 보는 폭의 절반은 이보다 좁히지 않는다 (칸 길이에 대한 비율)
constexpr double uncertainNearBoundary = 0.08;       // 가려 볼 때는 두 칸의 경계에서 이 안에 친 것이 애매한 음표다

// 박 하나를 다른 격자로 놓기 (곧은 곡의 셋잇단 박, 셋잇단 느낌 곡의 곧은 박):
// 다른 격자에 놓을 때의 벗어남이 제 격자에 놓을 때의 이 비율 아래여야 한다.
constexpr double tripletRatio = 0.6;

// 두 격자의 자리 사이(박의 1/3 자리와 가장 가까운 division 칸)가 clear보다 좁으면 그 비율만큼 기준을 낮추고,
// blind보다 좁으면 가르지 않는다.
constexpr double tripletClearMs = 40.0, tripletBlindMs = 20.0;

/** 이어서 낸 타격 하나. */
struct Follower
{
    double seconds = 0.0;
    float velocity = 1.0f;
};

/** 음표 하나가 될 것: 사람이 한 번 친 것, 또는 이어서 낸 타격 가운데 리듬으로 친 것 (splitRhythmicFollowers). */
struct Stroke
{
    double seconds = 0.0;               // 친 때
    const std::string* pad = nullptr;
    float velocity = 1.0f;
    bool flam = false;
    bool byHand = true;                 // 사람이 친 것 (떼어 낸 것은 false)
    double lastSeconds = 0.0;           // 이 타격과 거기에 이어진 타격 가운데 마지막 것의 때
    std::vector<Follower> followers;    // 이어서 낸 타격 (시각 순)

    double beats = 0.0;                 // 박 격자에서의 자리 (치우침을 빼고 본 것)
    std::int64_t tick = 0;              // 놓인 칸
    int cells = 4;                      // 놓인 박의 칸 수
    bool uncertain = false;
};

/** 칸마다의 무게: 곧은 박의 칸 가운데 하나 걸러 하나(16분음표 칸이면 8분음표 자리가 아닌 칸)에 얼마나 드물게 치는지와
    치는 때의 흔들림. 드물게 치는 칸일수록, 흔들림이 클수록 그 칸으로 보는 폭을 좁힌다.

    빠른 곡에서는 거의 8분음표만 치는데 한 칸(195 BPM의 16분음표 77ms)에 견주어 흔들림(20ms 남짓)이 커서,
    가장 가까운 칸에 놓으면 8분음표로 친 것의 열에 하나가 옆의 16분음표 칸으로 간다. */
struct CellWeights
{
    double rareShare = 0.5;         // 드문 칸에 친 비율 (어림)
    double spread = 0.0;            // 흔들림: 칸 길이에 대한 표준편차
    double rareHalfWidth = 0.5;     // 드문 칸으로 보는 폭의 절반 (칸 길이에 대한 비율). 0.5면 가장 가까운 칸이다
    double uncertainWidth = 0.5 - uncertainBeyond;    // 두 칸의 경계에서 이 안에 친 것이 애매한 음표다
};

/** phases: 곧은 박에 친 타격마다, 두 칸(자주 치는 칸 하나와 드문 칸 하나)을 주기로 한 자리 (0 ~ 2, 0과 2가 자주 치는 칸, 1이 드문 칸).
    두 칸에 친 것을 흔들림이 같은 정규분포 둘로 보고 비율과 흔들림을 어림한다 (EM). 어느 칸에 친 것인지는 두 분포의
    가능성이 같아지는 자리에서 갈린다: 드문 칸에서 0.5 - 흔들림² × ln(자주 치는 비율 / 드문 비율) 떨어진 곳. */
CellWeights weighCells (const std::vector<double>& phases)
{
    CellWeights weights;

    if (phases.size() < minimumHitsForWeights)
        return weights;

    auto share = 0.3, variance = 0.25 * 0.25;

    for (int round = 0; round < 16; ++round)
    {
        auto rare = 0.0, squares = 0.0;

        for (const auto phase : phases)
        {
            const auto toCommon = std::min (phase, 2.0 - phase), toRare = std::abs (phase - 1.0);
            const auto asRare = share * std::exp (-toRare * toRare / (2.0 * variance));
            const auto asCommon = (1.0 - share) * std::exp (-toCommon * toCommon / (2.0 * variance));
            const auto weight = asRare + asCommon > 0.0 ? asRare / (asRare + asCommon) : (toRare < toCommon ? 1.0 : 0.0);

            rare += weight;
            squares += weight * toRare * toRare + (1.0 - weight) * toCommon * toCommon;
        }

        // 드문 칸이 더 잦을 수는 없다 (그러면 가려 보지 않는다). 흔들림은 칸의 5% ~ 40%로 본다.
        const auto count = static_cast<double> (phases.size());
        share = std::clamp (rare / count, 0.001, 0.5);
        variance = std::clamp (squares / count, 0.05 * 0.05, 0.4 * 0.4);
    }

    weights.rareShare = share;
    weights.spread = std::sqrt (variance);
    weights.rareHalfWidth = std::clamp (0.5 - variance * std::log ((1.0 - share) / share), narrowestRareCell, 0.5);
    weights.uncertainWidth = std::max (uncertainNearBoundary, 1.1 * variance);    // 두 칸의 가능성이 세 배 안쪽으로 비슷한 폭
    return weights;
}

/** 박 안에서의 자리. */
struct Spot
{
    std::int64_t beat = 0;
    double fraction = 0.0;       // 박의 처음부터 (0 ~ 1)
    double beatSeconds = 0.0;
};

/** 타격을 시각 순으로 훑어, 사람이 친 것마다 음표가 될 것을 만들고 이어서 낸 타격을 같은 패드의 바로 앞 것에 붙인다. */
std::vector<Stroke> collectStrokes (const std::vector<PlayedHit>& hits)
{
    std::vector<const PlayedHit*> ordered;
    ordered.reserve (hits.size());

    for (const auto& hit : hits)
        if (std::isfinite (hit.seconds) && std::isfinite (hit.velocity))
            ordered.push_back (&hit);

    std::stable_sort (ordered.begin(), ordered.end(), [] (const PlayedHit* a, const PlayedHit* b) { return a->seconds < b->seconds; });

    std::vector<Stroke> strokes;
    std::map<std::string_view, std::size_t> latest;    // 패드마다 가장 최근에 친 것

    for (const auto* hit : ordered)
    {
        if (hit->generated)
        {
            // 그 패드를 0.5초 안에 친 것이 없으면 붙일 데가 없다: 버린다.
            if (const auto found = latest.find (hit->pad); found != latest.end())
            {
                if (auto& stroke = strokes[found->second]; hit->seconds - stroke.lastSeconds <= attachSeconds)
                {
                    stroke.followers.push_back ({ hit->seconds, hit->velocity });
                    stroke.lastSeconds = hit->seconds;
                }
            }

            continue;
        }

        Stroke stroke;
        stroke.seconds = stroke.lastSeconds = hit->seconds;
        stroke.pad = &hit->pad;
        stroke.velocity = hit->velocity;

        latest.insert_or_assign (hit->pad, strokes.size());
        strokes.push_back (std::move (stroke));
    }

    return strokes;
}

/** 키 하나로 치는 플램과 드래그: 누른 때 여린 꾸밈음이 나고 본음은 조금 뒤에 이어서 나온다.
    앞 타격의 50ms 안에 더 세게 이어진 타격(둘까지)은 본음으로 보고, 그 세기를 음표의 세기로 삼는다.
    그 뒤로도 50ms 안에 타격이 이어지면 점점 세지는 빠른 롤이다: 그대로 둔다. */
void absorbGraceNotes (Stroke& stroke)
{
    std::size_t count = 0;
    auto seconds = stroke.seconds;
    auto velocity = stroke.velocity;

    while (count < stroke.followers.size() && count < maxGraceNotes)
    {
        const auto& next = stroke.followers[count];

        if (next.seconds - seconds > graceSeconds || ! (next.velocity > velocity))
            break;

        seconds = next.seconds;
        velocity = next.velocity;
        ++count;
    }

    if (count == 0 || (count < stroke.followers.size() && stroke.followers[count].seconds - seconds <= graceSeconds))
        return;

    stroke.velocity = velocity;
    stroke.flam = true;
    stroke.followers.erase (stroke.followers.begin(), stroke.followers.begin() + static_cast<std::ptrdiff_t> (count));
}

/** 박 하나에 든 타격들을 몇 칸에 놓을지: division, 또는 다른 격자에 훨씬 잘 맞으면 그 격자의 칸 수.
    다른 격자는 곧은 곡에서는 셋잇단(3, allowTriplets), 셋잇단 느낌의 곡(division 3)에서는 16분음표(4, allowStraight)다.

    두 격자에 놓을 때의 벗어남(절댓값의 합)을 견준다. 어느 쪽으로 놓아도 박 위인 타격은 세지 않는다.
    다른 격자로 가려면 그 격자의 둘째 자리와 마지막 자리(셋잇단은 박의 1/3과 2/3, 16분음표는 1/4과 3/4)에 모두 타격이 놓여야 한다.
    한 자리에 함께 친 둘(킥과 크래시의 당김음)은 함께 흔들리므로 증거 하나로 본다.
    빠른 곡에서는 두 격자의 자리가 가까워(190 BPM에서 1/4 자리와 1/3 자리가 26ms) 흔들림만으로도 다른 격자처럼 보인다.
    그래서 그 사이가 좁을수록 기준을 낮춘다.

    셋잇단 느낌의 곡에서는 제 격자를 박의 1/6마다로 본다 (셋잇단과 그 사이의 여섯잇단 자리). 그런 곡의 촘촘한 필인은 여섯잇단인데,
    그 자리(박의 1/6, 5/6)는 셋잇단 자리보다 16분음표 자리(1/4, 3/4)에 가까워서 셋잇단 자리하고만 견주면 곧은 박으로 보인다. */
int cellsOfBeat (std::span<const Spot> spots, int division, bool allowTriplets, bool allowStraight)
{
    const auto shuffled = division == 3;

    if (shuffled ? ! allowStraight : ! allowTriplets)
        return division;

    const auto other = shuffled ? 4 : 3;
    const auto own = shuffled ? 6 : division;
    const auto mark = 1.0 / other;    // 다른 격자의 둘째 자리
    const auto apartMs = std::abs (mark - std::round (mark * division) / division) * spots.front().beatSeconds * 1000.0;

    if (apartMs < tripletBlindMs)
        return division;

    auto hasSecond = false, hasLast = false;
    auto offOther = 0.0, offOwn = 0.0;

    for (const auto& spot : spots)
    {
        const auto there = std::lround (spot.fraction * other), here = std::lround (spot.fraction * own);

        hasSecond = hasSecond || there == 1;
        hasLast = hasLast || there == other - 1;

        if ((there == 0 || there == other) && (here == 0 || here == own))
            continue;

        offOther += std::abs (spot.fraction - static_cast<double> (there) / other);
        offOwn += std::abs (spot.fraction - static_cast<double> (here) / own);
    }

    return hasSecond && hasLast && offOther < tripletRatio * std::min (1.0, apartMs / tripletClearMs) * offOwn ? other : division;
}

/** 시각 순의 타격들을 박마다 칸에 놓는다 (lean초만큼 당겨서 본다).
    놓인 칸에서 벗어난 정도(초, 늦으면 양수)의 가운뎃값을 돌려준다.
    weights를 주면 곧은 박에서 드문 칸을 가려 본다. phases를 주면 곧은 박에 친 타격의 자리(두 칸을 주기로 0 ~ 2)를 담는다. */
double place (std::vector<Stroke>& strokes, const TempoMap& tempo, int division, const QuantizeOptions& options, double lean,
              const CellWeights* weights = nullptr, std::vector<double>* phases = nullptr)
{
    std::vector<Spot> spots;
    spots.reserve (strokes.size());

    for (auto& stroke : strokes)
    {
        const auto beats = tempo.beatAt (stroke.seconds - lean);
        const auto whole = std::floor (beats);
        spots.push_back ({ static_cast<std::int64_t> (whole), beats - whole, tempo.beatSecondsAt (stroke.seconds - lean) });

        stroke.beats = beats;
    }

    std::vector<double> apart;
    apart.reserve (strokes.size());

    for (std::size_t begin = 0; begin < spots.size();)
    {
        auto end = begin + 1;

        while (end < spots.size() && spots[end].beat == spots[begin].beat)
            ++end;

        const auto cells = cellsOfBeat ({ spots.data() + begin, end - begin }, division, options.allowTriplets, options.allowStraight);

        // 곧은 박의 칸은 하나 걸러 하나가 드문 칸이다 (칸 수가 짝수일 때: 16분음표 칸이면 8분음표 자리 사이의 칸).
        const auto straight = cells == division && division % 2 == 0;

        for (auto i = begin; i < end; ++i)
        {
            // 박의 끝에 더 가까우면 slot이 cells가 된다: 다음 박의 첫 칸이다.
            const auto position = spots[i].fraction * cells;
            auto slot = std::round (position);
            auto uncertain = std::abs (position - slot) > uncertainBeyond;

            if (straight && phases != nullptr)
                phases->push_back (position - 2.0 * std::floor (position / 2.0));

            if (straight && weights != nullptr)
            {
                // 아래 칸과 위 칸 가운데 하나는 드문 칸이다. 드문 칸은 rareHalfWidth 안에 친 것만 가져간다.
                const auto lower = std::floor (position);
                const auto within = position - lower;
                const auto lowerIsRare = static_cast<std::int64_t> (lower) % 2 != 0;
                const auto boundary = lowerIsRare ? weights->rareHalfWidth : 1.0 - weights->rareHalfWidth;

                slot = within < boundary ? lower : lower + 1.0;
                uncertain = std::abs (within - boundary) < weights->uncertainWidth;
            }

            strokes[i].tick = spots[i].beat * ticksPerBeat + static_cast<std::int64_t> (slot) * (ticksPerBeat / cells);
            strokes[i].cells = cells;
            strokes[i].uncertain = uncertain;
            apart.push_back ((position - slot) / cells * spots[i].beatSeconds);
        }

        begin = end;
    }

    if (apart.empty())
        return 0.0;

    const auto middle = apart.begin() + static_cast<std::ptrdiff_t> (apart.size() / 2);
    std::nth_element (apart.begin(), middle, apart.end());
    return *middle;
}

/** 같은 패드를 띄워 이어 친 둘이 같은 칸에 놓였으면 뒤의 것을 다음 칸으로 옮긴다 (칸에 놓은 뒤에 부른다. strokes는 시각 순).

    칸 길이의 절반 넘게 띄워 친 둘은 음표 둘이다 (플램이나 겹쳐 친 것이 아니다). 빠른 곡에서 16분음표 둘을 이어 칠 때
    뒤의 것이 조금 이르면 앞의 것과 같은 칸에 놓이는데, 그대로 두면 하나로 합쳐져 사라진다. 다음 칸이 비어 있으면 뒤의 것을
    거기에 놓고 애매한 음표로 표시한다. 다음 칸에 그 패드의 음표가 이미 있으면 그대로 둔다 (합쳐진다). */
void separateCrowded (std::vector<Stroke>& strokes, const TempoMap& tempo)
{
    std::map<std::string_view, std::vector<std::size_t>> byPad;    // 패드마다 친 순서대로

    for (std::size_t i = 0; i < strokes.size(); ++i)
        byPad[*strokes[i].pad].push_back (i);

    for (const auto& [pad, indices] : byPad)
    {
        for (std::size_t k = 1; k < indices.size(); ++k)
        {
            const auto& earlier = strokes[indices[k - 1]];
            auto& later = strokes[indices[k]];

            if (later.tick != earlier.tick)
                continue;

            const auto cells = std::max (1, later.cells);
            const auto cellTicks = ticksPerBeat / cells;
            const auto cellSeconds = tempo.beatSecondsAt (later.seconds) / cells;

            if (later.seconds - earlier.seconds < 0.5 * cellSeconds)
                continue;

            if (k + 1 < indices.size() && strokes[indices[k + 1]].tick <= later.tick + cellTicks)
                continue;

            later.tick += cellTicks;
            later.uncertain = true;
        }
    }
}

/** 이어서 낸 타격 가운데 리듬으로 친 것을 음표로 떼어 낸다 (칸에 놓은 뒤에 부른다).

    키를 누르고 있어 이어진 1/16 반복이나, 빠른 곡에서 16분음표 둘로 치는 더블(간격 85ms는 170 BPM의 16분음표다)은
    앞 타격에서 칸 하나쯤 떨어져 있다. 간격이 칸 길이의 80%를 넘는 타격은 따로 음표로 적고, 그보다 촘촘한 것(롤, 스웰,
    느린 곡의 더블)은 앞 음표에 붙여 둔다. 떼어 낸 음표는 앞 음표가 놓인 칸에서 간격만큼 뒤의 칸에 놓는다:
    사람이 친 첫 타가 흔들린 만큼 함께 흔들리므로, 제 시각이 아니라 첫 타의 칸을 따라간다. */
void splitRhythmicFollowers (std::vector<Stroke>& strokes, const TempoMap& tempo)
{
    const auto count = strokes.size();    // 떼어 내 뒤에 붙인 것은 다시 보지 않는다

    for (std::size_t i = 0; i < count; ++i)
    {
        if (strokes[i].followers.empty())
            continue;

        const auto cells = std::max (1, strokes[i].cells);
        const auto cellTicks = ticksPerBeat / cells;
        const auto cellSeconds = tempo.beatSecondsAt (strokes[i].seconds) / cells;
        const auto followers = std::move (strokes[i].followers);
        strokes[i].followers.clear();

        auto anchor = i;    // 지금 음표: 촘촘하게 이어진 타격이 붙는 곳
        auto previous = strokes[i].seconds;

        for (const auto& follower : followers)
        {
            const auto gap = follower.seconds - previous;
            previous = follower.seconds;

            if (! (cellSeconds > 0.0) || gap < rhythmicGap * cellSeconds)
            {
                strokes[anchor].followers.push_back (follower);
                continue;
            }

            const auto steps = std::max<std::int64_t> (1, std::llround ((follower.seconds - strokes[anchor].seconds) / cellSeconds));

            Stroke note;
            note.seconds = note.lastSeconds = follower.seconds;
            note.pad = strokes[anchor].pad;
            note.velocity = follower.velocity;
            note.byHand = false;
            note.tick = strokes[anchor].tick + steps * cellTicks;
            note.cells = cells;

            strokes.push_back (std::move (note));
            anchor = strokes.size() - 1;
        }
    }
}

/** 같은 칸에 놓인 같은 패드는 센 쪽만 남긴다 (칸, 패드, 친 때 순으로 줄 세운 뒤에 부른다). 합친 수를 돌려준다.
    여리게-세게로 40ms 안에 이어 친 둘은 플램이다: 뒤의 것에 표시를 달고, 합친 것으로 세지 않는다. */
int mergeSameCell (std::vector<Stroke>& strokes)
{
    auto numMerged = 0;
    std::size_t numKept = 0;

    for (std::size_t i = 0; i < strokes.size(); ++i)
    {
        auto& next = strokes[i];

        if (numKept > 0 && strokes[numKept - 1].tick == next.tick && *strokes[numKept - 1].pad == *next.pad)
        {
            auto& kept = strokes[numKept - 1];

            if (next.velocity > kept.velocity)
            {
                // 뒤에 친 것이 남는다. 앞의 것에 이어진 타격은 남은 음표보다 먼저 난 것이라 함께 버린다.
                // 플램은 사람이 이어 친 둘이다. 떼어 낸 음표(반복의 뒤 타)와 겹친 것은 그냥 합친다.
                const auto flam = kept.byHand && next.byHand && next.seconds - kept.seconds <= flamSeconds;

                kept = std::move (next);
                kept.flam = kept.flam || flam;
                numMerged += flam ? 0 : 1;
            }
            else
            {
                // 앞에 친 것이 남는다. 뒤의 것에 이어진 타격을 넘겨받는다.
                kept.followers.insert (kept.followers.end(), next.followers.begin(), next.followers.end());
                ++numMerged;
            }

            continue;
        }

        if (numKept != i)
            strokes[numKept] = std::move (next);

        ++numKept;
    }

    strokes.resize (numKept);
    return numMerged;
}

} // namespace

QuantizeResult quantizeHits (const std::vector<PlayedHit>& hits, const TempoMap& tempo, const QuantizeOptions& options)
{
    QuantizeResult result;

    if (! tempo.isValid())
        return result;

    // 칸의 틱이 정수로 떨어지는 칸 수만 받는다 (2, 3, 4, 6, 8 …).
    const auto division = options.division > 0 && ticksPerBeat % options.division == 0 ? options.division : 4;

    auto strokes = collectStrokes (hits);

    for (auto& stroke : strokes)
        absorbGraceNotes (stroke);

    // 치우침은 그대로 놓아 보았을 때 칸에서 벗어난 정도의 가운뎃값이다. 그만큼 당겨서 다시 놓는다.
    auto lean = 0.0;

    if (options.removeLean && strokes.size() >= minimumHitsForLean)
        lean = place (strokes, tempo, division, options, 0.0);

    // 가장 가까운 칸에 놓아 보면서 곧은 박에 친 자리들을 모으고, 드문 칸을 가려 볼 만하면 그 무게로 다시 놓는다.
    std::vector<double> phases;
    place (strokes, tempo, division, options, lean, nullptr, &phases);
    result.leanMs = lean * 1000.0;

    if (options.weighRareCells)
    {
        const auto weights = weighCells (phases);

        if (weights.rareHalfWidth < 0.5 || weights.spread > 0.0)
            place (strokes, tempo, division, options, lean, &weights);

        result.rareCellShare = weights.rareShare;
        result.rareCellWidth = weights.rareHalfWidth;
        result.spreadCells = weights.spread;
    }

    // 박마다 놓은 칸 수
    std::map<std::int64_t, int> cellsOfBeats;

    for (const auto& stroke : strokes)
        cellsOfBeats[static_cast<std::int64_t> (std::floor (stroke.beats))] = stroke.cells;

    for (const auto& [beat, cells] : cellsOfBeats)
    {
        if (cells == division)
            continue;

        result.numTripletBeats += cells == 3 ? 1 : 0;
        result.numStraightBeats += cells == 4 ? 1 : 0;
    }

    separateCrowded (strokes, tempo);
    splitRhythmicFollowers (strokes, tempo);

    std::stable_sort (strokes.begin(), strokes.end(), [] (const Stroke& a, const Stroke& b)
    {
        return a.tick != b.tick ? a.tick < b.tick : *a.pad != *b.pad ? *a.pad < *b.pad : a.seconds < b.seconds;
    });

    result.numMerged = mergeSameCell (strokes);
    result.notes.reserve (strokes.size());

    for (const auto& stroke : strokes)
    {
        ScoreNote note;
        note.tick = stroke.tick;
        note.pad = *stroke.pad;
        note.velocity = stroke.velocity;

        if (stroke.flam)                             note.flags |= ScoreNote::flam;
        if (stroke.uncertain)                        note.flags |= ScoreNote::uncertain;
        if (stroke.velocity < options.ghostBelow)    note.flags |= ScoreNote::ghost;

        for (const auto& follower : stroke.followers)
            note.extras.push_back ({ static_cast<float> ((follower.seconds - stroke.seconds) * 1000.0), follower.velocity });

        result.numUncertain += stroke.uncertain ? 1 : 0;
        result.notes.push_back (std::move (note));
    }

    return result;
}

} // namespace hvd
