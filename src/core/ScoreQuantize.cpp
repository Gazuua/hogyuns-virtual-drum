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

// 셋잇단: 3칸에 놓을 때의 벗어남이 division 칸에 놓을 때의 이 비율 아래여야 한다.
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

/** 사람이 한 번 친 것. 음표 하나가 된다. */
struct Stroke
{
    double seconds = 0.0;               // 친 때
    const std::string* pad = nullptr;
    float velocity = 1.0f;
    bool flam = false;
    double lastSeconds = 0.0;           // 이 타격과 거기에 이어진 타격 가운데 마지막 것의 때
    std::vector<Follower> followers;    // 이어서 낸 타격 (시각 순)

    std::int64_t tick = 0;              // 놓인 칸
    bool uncertain = false;
};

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

/** 박 하나에 든 타격들을 몇 칸에 놓을지: division, 또는 셋잇단 자리에 훨씬 잘 맞으면 3.

    두 격자에 놓을 때의 벗어남(절댓값의 합)을 견준다. 어느 쪽으로 놓아도 박 위인 타격은 세지 않는다.
    3칸으로 가려면 셋잇단의 둘째 자리와 셋째 자리(박의 1/3, 2/3)에 모두 타격이 놓여야 한다. 한 자리에 함께 친 둘
    (킥과 크래시의 당김음)은 함께 흔들리므로 증거 하나로 본다.
    빠른 곡에서는 두 격자의 자리가 가까워(190 BPM에서 1/4 자리와 1/3 자리가 26ms) 흔들림만으로도 셋잇단처럼 보인다.
    그래서 그 사이가 좁을수록 기준을 낮춘다. */
int cellsOfBeat (std::span<const Spot> spots, int division)
{
    constexpr auto third = 1.0 / 3.0;
    const auto apartMs = std::abs (third - std::round (third * division) / division) * spots.front().beatSeconds * 1000.0;

    if (apartMs < tripletBlindMs)
        return division;

    auto hasSecond = false, hasThird = false;
    auto offTriplets = 0.0, offCells = 0.0;

    for (const auto& spot : spots)
    {
        const auto triplet = std::lround (spot.fraction * 3.0), cell = std::lround (spot.fraction * division);

        hasSecond = hasSecond || triplet == 1;
        hasThird = hasThird || triplet == 2;

        if ((triplet == 0 || triplet == 3) && (cell == 0 || cell == division))
            continue;

        offTriplets += std::abs (spot.fraction - static_cast<double> (triplet) / 3.0);
        offCells += std::abs (spot.fraction - static_cast<double> (cell) / division);
    }

    return hasSecond && hasThird && offTriplets < tripletRatio * std::min (1.0, apartMs / tripletClearMs) * offCells ? 3 : division;
}

/** 시각 순의 타격들을 박마다 칸에 놓는다 (lean초만큼 당겨서 본다).
    놓인 칸에서 벗어난 정도(초, 늦으면 양수)의 가운뎃값을 돌려준다. */
double place (std::vector<Stroke>& strokes, const TempoMap& tempo, int division, bool allowTriplets, double lean)
{
    std::vector<Spot> spots;
    spots.reserve (strokes.size());

    for (const auto& stroke : strokes)
    {
        const auto beats = tempo.beatAt (stroke.seconds - lean);
        const auto whole = std::floor (beats);
        spots.push_back ({ static_cast<std::int64_t> (whole), beats - whole, tempo.beatSecondsAt (stroke.seconds - lean) });
    }

    std::vector<double> apart;
    apart.reserve (strokes.size());

    for (std::size_t begin = 0; begin < spots.size();)
    {
        auto end = begin + 1;

        while (end < spots.size() && spots[end].beat == spots[begin].beat)
            ++end;

        const auto cells = allowTriplets ? cellsOfBeat ({ spots.data() + begin, end - begin }, division) : division;

        for (auto i = begin; i < end; ++i)
        {
            // 박의 끝에 더 가까우면 slot이 cells가 된다: 다음 박의 첫 칸이다.
            const auto position = spots[i].fraction * cells;
            const auto slot = std::round (position);

            strokes[i].tick = spots[i].beat * ticksPerBeat + static_cast<std::int64_t> (slot) * (ticksPerBeat / cells);
            strokes[i].uncertain = std::abs (position - slot) > uncertainBeyond;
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
                const auto flam = next.seconds - kept.seconds <= flamSeconds;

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
        lean = place (strokes, tempo, division, options.allowTriplets, 0.0);

    place (strokes, tempo, division, options.allowTriplets, lean);
    result.leanMs = lean * 1000.0;

    std::stable_sort (strokes.begin(), strokes.end(), [] (const Stroke& a, const Stroke& b)
    {
        return a.tick != b.tick ? a.tick < b.tick : *a.pad < *b.pad;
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
