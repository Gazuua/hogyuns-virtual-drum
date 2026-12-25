#include "DrummerMotion.h"

#include <algorithm>
#include <map>

#include "PadKinds.h"
#include "StandardPads.h"

namespace hvd
{

namespace
{

constexpr double degrees = 3.14159265358979323846 / 180.0;
constexpr double pi = 3.14159265358979323846;

constexpr double gripLength = 0.30;                 // 팁에서 쥔 자리까지
constexpr double openGap = 0.028, halfGap = 0.010;  // 하이햇이 열린 높이

double clamp01 (double x) noexcept      { return std::clamp (x, 0.0, 1.0); }

/** 0에서 1로 부드럽게. */
double smooth (double x) noexcept
{
    x = clamp01 (x);
    return x * x * x * (x * (x * 6.0 - 15.0) + 10.0);
}

/** 타격마다 조금씩 다른 자리를 치게 하는 흩어짐 (-amount ~ amount). 같은 타격이면 늘 같다. */
double scatter (std::size_t hit, int kind, double amount) noexcept
{
    const auto s = std::sin ((static_cast<double> (hit) * 3.7 + kind) * 127.1) * 43758.5453;
    return (s - std::floor (s) - 0.5) * 2.0 * amount;
}

double gapOf (double openness) noexcept
{
    return openness <= 0.0 ? 0.0 : openness < 0.9 ? halfGap : openGap;
}

constexpr Vec3 aimFrom[2] = { { -0.36, 0.80, 0.62 }, { 0.36, 0.80, 0.62 } };    // 스틱이 향하는 자리 (팔꿈치 언저리)

/** 쉬는 동안 스틱을 들고 있는 자리. */
DrummerMotion::Contact restingContact (int side, double seconds)
{
    DrummerMotion::Contact c;
    c.seconds = seconds;
    c.resting = true;
    c.tip = side == DrummerMotion::left ? Vec3 { -0.235, 0.80, 0.10 } : Vec3 { 0.02, 0.80, 0.10 };
    c.direction = normalised (side == DrummerMotion::left ? Vec3 { -0.30, -0.06, 0.9 } : Vec3 { 0.42, -0.06, 0.9 });
    c.grip = c.tip + c.direction * gripLength;
    return c;
}

/** 이 손으로 치면 팁이 닿는 자리와 그때 스틱의 방향. */
DrummerMotion::Contact contactFor (const DrumScene& scene, const SceneHit& hit, const SceneTarget& target, int side, std::size_t index)
{
    const auto& spot = scene.getSpot (target.piece);
    const auto shoulder = aimFrom[side];
    const auto f = makeFrame (spot.centre, spot.normal, { 1, 0, 0 });

    DrummerMotion::Contact c;
    c.seconds = hit.seconds;
    c.velocity = hit.velocity;
    c.piece = static_cast<int> (target.piece);

    if (! isSceneCymbal (target.piece))
    {
        c.tip = f.at ((side == DrummerMotion::left ? -0.018 : 0.018) + scatter (index, 1, 0.012), 0.0045, 0.018 + scatter (index, 2, 0.012));
    }
    else
    {
        // 심벌은 그 손의 어깨 쪽을 친다.
        const auto towards = shoulder - spot.centre;
        const auto x = dot (towards, f.x), z = dot (towards, f.z), size = std::hypot (x, z);
        const auto r = spot.radius * target.reach + scatter (index, 3, 0.008);
        const auto turn = scatter (index, 4, 0.10);
        const auto dx = (x * std::cos (turn) - z * std::sin (turn)) / size, dz = (x * std::sin (turn) + z * std::cos (turn)) / size;
        c.tip = f.at (dx * r, spot.shape.heightAt (r) + 0.0045 + gapOf (target.hatOpenness), dz * r);
    }

    const auto n = spot.normal;
    const auto back = normalised (Vec3 { shoulder.x - c.tip.x, 0.0, shoulder.z - c.tip.z });
    const auto along = normalised (back - n * dot (back, n));
    c.direction = along * std::cos (target.stickAngle * degrees) + n * std::sin (target.stickAngle * degrees);
    c.grip = c.tip + c.direction * gripLength;
    return c;
}

//==============================================================================
/** 스틱을 돌려 드는 각도(라디안)와 손을 들어 올리는 높이(미터)의 꼭대기. 틈이 짧으면 그만큼 덜 든다. */
struct SwingSize { double angle, raise; };

SwingSize swingSize (double power, double gap) noexcept
{
    return { (30.0 + 62.0 * power) * std::pow (std::clamp (gap / 0.32, 0.12, 1.0), 0.7) * degrees,
             (0.05 + 0.31 * power) * std::clamp (gap / 0.42, 0.05, 1.0) };
}

/** 두 타격 사이에서 드는 모양. 틈이 짧으면 한 번에 올랐다 내려오고, 길면 튕긴 뒤 낮게 떠 있다가 크게 치켜들어 내려친다. */
struct SwingShape
{
    bool whips;             // 스틱: 닿는 순간까지 빨라진다. 손: 닿기 직전에 멈춰 스틱을 던진다
    double middle, fall;    // 짧은 틈: 꼭대기가 오는 곳 (틈의 몫)과 내려치는 데 걸리는 가장 긴 시간
    double windUp, top;     // 긴 틈: 치켜들기 시작하는 때와 꼭대기 (타격 몇 초 전)
    double rebound, reboundTop, hover;    // 친 뒤 튕겨 오른 정도와 걸리는 시간, 떠서 기다리는 높이
};

constexpr SwingShape stickSwing { true, 0.55, 0.120, 0.44, 0.120, 0.50, 0.09, 0.20 };
constexpr SwingShape handSwing { false, 0.44, 0.170, 0.54, 0.165, 0.42, 0.16, 0.14 };

/** 두 타격 사이에서 든 정도. 닿은 자리가 0, 꼭대기가 1. */
double liftBetween (const SwingShape& shape, double since, double until, bool fromRest, bool toRest) noexcept
{
    const auto gap = since + until;
    const auto rise = [&shape] (double x) { return shape.whips ? 1.0 - (1.0 - clamp01 (x)) * (1.0 - clamp01 (x)) : smooth (x); };
    const auto drop = [&shape] (double x) { return shape.whips ? 1.0 - std::pow (clamp01 (x), 2.3) : 1.0 - smooth (x); };

    // 짧은 틈
    const auto middle = std::max (gap * shape.middle, gap - shape.fall);
    const auto brief = since < middle ? rise (since / middle) : drop ((since - middle) / (gap - middle));

    // 긴 틈
    auto settled = 0.0;

    if (! fromRest)
    {
        const auto peak = std::min (shape.reboundTop, 0.2 * gap), calm = std::min (0.48, 0.5 * gap);
        settled = since < peak ? shape.rebound * rise (since / peak)
                               : shape.rebound + (shape.hover - shape.rebound) * smooth ((since - peak) / (calm - peak));
    }

    if (toRest)
        return settled * (1.0 - smooth (since / gap));

    const auto top = std::min (shape.top, 0.3 * gap), start = std::min (shape.windUp, 0.62 * gap);
    const auto raised = settled + (1.0 - settled) * smooth ((start - until) / (start - top));
    const auto patient = raised * (until < top ? drop ((top - until) / top) : 1.0);

    return fromRest ? patient : brief + (patient - brief) * smooth ((gap - 0.36) / 0.40);
}

//==============================================================================
struct HandHit
{
    SceneTarget target;
    std::array<DrummerMotion::Contact, 2> by;       // 왼손으로 칠 때, 오른손으로 칠 때
};

/** 타격마다 칠 손을 고른다. 두 손이 마지막으로 친 것을 상태로 두고 가장 편한 길을 찾는다 (그때그때 나은 것 36개만 남긴다). */
std::vector<int> assignHands (const std::vector<HandHit>& hits)
{
    constexpr std::size_t beamWidth = 36;

    struct State
    {
        double cost = 0.0;
        std::array<int, 2> last { -1, -1 };
        int path = -1;
    };

    struct Choice { int side, previous; };

    std::vector<State> states { State {} }, next;
    std::vector<Choice> choices;

    for (int i = 0; i < static_cast<int> (hits.size()); ++i)
    {
        const auto& hit = hits[static_cast<std::size_t> (i)];
        next.clear();

        for (const auto& state : states)
            for (int side = 0; side < 2; ++side)
            {
                const auto other = 1 - side;
                const auto own = state.last[static_cast<std::size_t> (side)], opposite = state.last[static_cast<std::size_t> (other)];
                const auto& me = hit.by[static_cast<std::size_t> (side)];
                auto cost = state.cost + (side == DrummerMotion::left ? hit.target.leftCost : hit.target.rightCost);

                if (own >= 0)
                {
                    // 같은 손으로 이어 치기: 너무 촘촘하거나 멀리 옮겨 가면 힘들다.
                    const auto& before = hits[static_cast<std::size_t> (own)].by[static_cast<std::size_t> (side)];
                    const auto gap = std::max (1e-3, me.seconds - before.seconds);
                    const auto speed = length (me.tip - before.tip) / gap / 3.2;
                    cost += (gap < 0.055 ? 60.0 : 0.0) + std::max (0.0, 0.18 - gap) * 26.0 + speed * speed;
                }

                if (opposite >= 0)
                {
                    // 두 손이 엇갈리면 불편하다.
                    const auto& theirs = hits[static_cast<std::size_t> (opposite)].by[static_cast<std::size_t> (other)];

                    if (me.seconds - theirs.seconds < 0.5)
                        cost += 4.0 * std::max (0.0, side == DrummerMotion::left ? me.grip.x - theirs.grip.x : theirs.grip.x - me.grip.x);
                }

                auto last = state.last;
                last[static_cast<std::size_t> (side)] = i;
                const auto found = std::find_if (next.begin(), next.end(), [&last] (const State& s) { return s.last == last; });

                if (found != next.end() && found->cost <= cost)
                    continue;

                const State made { cost, last, static_cast<int> (choices.size()) };
                choices.push_back ({ side, state.path });

                if (found != next.end())
                    *found = made;
                else
                    next.push_back (made);
            }

        std::stable_sort (next.begin(), next.end(), [] (const State& a, const State& b) { return a.cost < b.cost; });

        if (next.size() > beamWidth)
            next.resize (beamWidth);

        std::swap (states, next);
    }

    std::vector<int> sides (hits.size());
    auto path = states.front().path;

    for (auto i = sides.size(); i-- > 0;)
    {
        sides[i] = choices[static_cast<std::size_t> (path)].side;
        path = choices[static_cast<std::size_t> (path)].previous;
    }

    return sides;
}

/** 심벌이 흔들리는 크기(라디안), 빠르기(Hz), 잦아드는 시간(초). */
struct SwingStyle { double amount, rate, decay; };

SwingStyle swingStyleOf (ScenePiece piece) noexcept
{
    switch (piece)
    {
        case ScenePiece::crash1:        return { 0.23, 1.25, 1.5 };
        case ScenePiece::crash2:        return { 0.23, 1.2, 1.5 };
        case ScenePiece::china:         return { 0.19, 1.5, 1.1 };
        case ScenePiece::ride:          return { 0.065, 1.7, 1.0 };
        case ScenePiece::crashBright:   return { 0.24, 2.3, 0.8 };
        case ScenePiece::crashTrash:    return { 0.24, 2.4, 0.8 };
        case ScenePiece::crashStack:    return { 0.24, 2.2, 0.8 };
        case ScenePiece::hihat:         return { 0.030, 5.2, 0.13 };
        default:                        return { 0.0, 1.0, 1.0 };
    }
}

/** 시각 순서로 늘어놓은 것에서 seconds까지 일어난 것의 수. */
template <typename Item>
std::size_t countUntil (const std::vector<Item>& items, double seconds) noexcept
{
    return static_cast<std::size_t> (std::upper_bound (items.begin(), items.end(), seconds,
                                                       [] (double at, const Item& item) { return at < item.seconds; }) - items.begin());
}

} // namespace

//==============================================================================
std::optional<SceneTarget> sceneTargetOf (std::string_view padId)
{
    using Piece = ScenePiece;
    struct Entry { const char* pad; SceneTarget target; };

    static const Entry entries[] = {
        { "kick",         { Piece::kick,        0.0,  0.0,  0.0,  0.0, true } },
        { "snare",        { Piece::snare,       0.0,  9.5,  0.0,  0.35 } },
        { "snare_rim",    { Piece::snare,       0.0,  5.0,  0.0,  0.5 } },
        { "sidestick",    { Piece::snare,       0.0,  5.0,  0.0,  0.8 } },
        { "hihat_closed", { Piece::hihat,       0.78, 11.0, 0.7,  0.0 } },
        { "hihat_half",   { Piece::hihat,       0.80, 12.0, 0.7,  0.0, false, 0.45 } },
        { "hihat_open",   { Piece::hihat,       0.84, 13.0, 0.5,  0.0, false, 1.0 } },
        { "hihat_pedal",  { Piece::hihat,       0.0,  0.0,  0.0,  0.0, true } },
        { "hihat_splash", { Piece::hihat,       0.0,  0.0,  0.0,  0.0, true, 1.0 } },
        { "tom_high",     { Piece::tomHigh,     0.0,  9.5,  0.1,  0.15 } },
        { "tom_mid",      { Piece::tomMid,      0.0,  9.5,  0.3,  0.0 } },
        { "tom_floor",    { Piece::tomFloor,    0.0,  9.5,  0.9,  0.0 } },
        { "tom_low",      { Piece::tomLow,      0.0,  9.5,  1.4,  0.0 } },
        { "crash1",       { Piece::crash1,      0.84, 17.0, 0.0,  0.35 } },
        { "crash2",       { Piece::crash2,      0.84, 17.0, 1.0,  0.0 } },
        { "china",        { Piece::china,       0.72, 14.0, 1.6,  0.0 } },
        { "ride",         { Piece::ride,        0.56, 12.0, 1.5,  0.0 } },
        { "ride_bell",    { Piece::ride,        0.13, 16.0, 1.5,  0.0 } },
        { "ride_edge",    { Piece::ride,        0.90, 16.0, 1.5,  0.0 } },
        { "crash_bright", { Piece::crashBright, 0.70, 16.0, 0.2,  0.2 } },
        { "crash_trash",  { Piece::crashTrash,  0.70, 16.0, 0.4,  0.1 } },
        { "crash_stack",  { Piece::crashStack,  0.70, 16.0, 0.7,  0.0 } },
    };

    const auto find = [] (std::string_view id) -> std::optional<SceneTarget>
    {
        for (const auto& entry : entries)
            if (id == entry.pad)
                return entry.target;

        return {};
    };

    if (const auto exact = find (padId))
        return exact;

    // 스네어 줄이 떨리는 소리는 치는 것이 아니다.
    if (containsIgnoringCase (padId, "buzz"))
        return {};

    // 이름이 다른 패드: 악기를 짐작해 그 악기를 대표하는 패드의 자리를 친다.
    if (ScoreVoice voice; scoreVoiceOfPad (padId, voice) && voice == ScoreVoice::hihatPedal)
        return find (containsIgnoringCase (padId, "splash") ? "hihat_splash" : "hihat_pedal");

    if (instrumentOfPad (padId) == Instrument::china)
        return find ("china");

    if (const auto openness = hihatOpenness (padId); openness > 0.0f)
        return find (openness < 0.9f ? "hihat_half" : "hihat_open");

    if (DrumPart part; drumPartOfPad (padId, part))
        return find (preferredPadOf (part));

    return {};
}

int mostUsedKickKey (const std::vector<SceneHit>& hits)
{
    std::map<int, int> counts;

    for (const auto& hit : hits)
        if (hit.key >= 0 && instrumentOfPad (hit.pad) == Instrument::kick)
            ++counts[hit.key];

    const auto most = std::max_element (counts.begin(), counts.end(), [] (const auto& a, const auto& b) { return a.second < b.second; });
    return most != counts.end() ? most->first : -1;
}

//==============================================================================
DrummerMotion::DrummerMotion (const DrumScene& sceneToUse, std::vector<SceneHit> hits, int rightKickKey,
                              std::vector<SceneHatMove> hatMoves, const std::vector<SceneChoke>& chokes, TempoMap beatsToUse)
    : scene (sceneToUse), beats (beatsToUse.isValid() ? std::move (beatsToUse) : TempoMap (120.0, 0.0))
{
    const auto earlier = [] (const auto& a, const auto& b) { return a.seconds < b.seconds; };
    std::stable_sort (hits.begin(), hits.end(), earlier);

    std::vector<HandHit> handHits;

    // 같은 시각이면 친 소리가 페달보다 뒤에 와서 이긴다.
    for (const auto& move : hatMoves)
        hatChanges.push_back ({ move.seconds, gapOf (move.openness) });

    // 1. 발과 손으로 나눈다.
    int lastKey = -1;
    auto lastSide = right;

    for (const auto& hit : hits)
    {
        const auto target = sceneTargetOf (hit.pad);

        if (! target.has_value())
            continue;

        strokes.push_back (hit.seconds);

        if (target->piece == ScenePiece::hihat)
        {
            hatChanges.push_back ({ hit.seconds, gapOf (target->hatOpenness) });

            // 풋 스플래시: 발을 튕겨 활짝 벌어졌다가 떼고 있는 자세로 돌아온다.
            if (target->foot && target->hatOpenness > 0.0)
                hatChanges.push_back ({ hit.seconds + 0.25, halfGap });
        }

        if (target->piece == ScenePiece::kick)
        {
            // 어느 키인지 모르는 킥(마우스, 악보의 음표)은 오른발로 본다.
            auto side = hit.key < 0 || hit.key == rightKickKey ? right : left;
            const auto& previous = feet[lastSide];

            if (! previous.empty() && lastKey == hit.key && hit.seconds - previous.back().seconds < 0.15)
                side = lastSide == right ? left : right;

            feet[side].push_back ({ hit.seconds, hit.velocity });
            lastKey = hit.key;
            lastSide = side;
            continue;
        }

        if (target->foot)
            continue;

        HandHit made { *target, {} };

        for (int side = 0; side < 2; ++side)
            made.by[static_cast<std::size_t> (side)] = contactFor (scene, hit, *target, side, handHits.size());

        handHits.push_back (made);
    }

    std::stable_sort (hatChanges.begin(), hatChanges.end(), earlier);

    // 2. 타격마다 칠 손을 고르고, 오래 쉬는 사이에는 쉬는 자리를 넣는다.
    const auto sides = handHits.empty() ? std::vector<int>() : assignHands (handHits);

    for (std::size_t i = 0; i < handHits.size(); ++i)
    {
        const auto& contact = handHits[i].by[static_cast<std::size_t> (sides[i])];
        hands[static_cast<std::size_t> (sides[i])].push_back (contact);

        // 심벌은 친 쪽이 내려가며 흔들린다.
        if (isSceneCymbal (handHits[i].target.piece))
        {
            const auto& spot = scene.getSpot (handHits[i].target.piece);
            auto arm = contact.tip - spot.centre;
            arm = arm - spot.normal * dot (arm, spot.normal);
            swings[static_cast<std::size_t> (handHits[i].target.piece)].push_back (
                { contact.seconds, contact.velocity * length (arm) / spot.radius, normalised (cross (spot.normal, normalised (arm))), 1e9 });
        }
    }

    for (int side = 0; side < 2; ++side)
    {
        auto& contacts = hands[static_cast<std::size_t> (side)];
        shapeStrokes (contacts);
        std::vector<Contact> withRests { restingContact (side, -60.0) };

        for (const auto& contact : contacts)
        {
            const auto before = withRests.back();

            if (contact.seconds - before.seconds > 1.7)
            {
                if (! before.resting)
                    withRests.push_back (restingContact (side, before.seconds + 0.75));

                withRests.push_back (restingContact (side, std::max (withRests.back().seconds + 0.05, contact.seconds - 0.75)));
            }

            withRests.push_back (contact);
        }

        const auto end = withRests.back().seconds;
        withRests.push_back (restingContact (side, end + 0.85));
        withRests.push_back (restingContact (side, end + 1000.0));
        contacts = std::move (withRests);
    }

    // 3. 잡은 심벌은 흔들림도 멈춘다.
    for (const auto& choke : chokes)
        if (const auto target = sceneTargetOf (choke.pad); target.has_value() && isSceneCymbal (target->piece))
            for (auto& swing : swings[static_cast<std::size_t> (target->piece)])
                if (swing.seconds <= choke.seconds)
                    swing.stopped = std::min (swing.stopped, choke.seconds);
}

//==============================================================================
void DrummerMotion::shapeStrokes (std::vector<Contact>& contacts) const
{
    std::vector<bool> between (contacts.size());

    for (std::size_t i = 0; i < contacts.size(); ++i)
    {
        auto& c = contacts[i];
        const auto piece = static_cast<ScenePiece> (c.piece);
        const auto keepsTime = piece == ScenePiece::hihat || piece == ScenePiece::ride;
        const auto steady = keepsTime ? 0.42 : 0.20;        // 북은 촘촘한 연타만. 드문드문 치는 엇박은 온 힘으로 친다
        const auto runs = (i > 0 && contacts[i - 1].piece == c.piece && c.seconds - contacts[i - 1].seconds < steady)
                       || (i + 1 < contacts.size() && contacts[i + 1].piece == c.piece && contacts[i + 1].seconds - c.seconds < steady);

        // 이어 치는 것은 박에 놓인 것만 크게 친다.
        const auto beat = beats.beatAt (c.seconds);
        between[i] = runs && std::abs (beat - std::round (beat)) > 0.18;

        const auto loud = 0.30 + 0.70 * clamp01 ((c.velocity - 0.20) / 0.70);
        c.power = clamp01 ((keepsTime ? 0.90 : 1.0) * loud * (between[i] ? 0.42 : 1.0) * (1.0 + scatter (i, 5, 0.08)));
    }

    // 사이의 것은 손목을 든 채 스틱 끝으로 친다. 팁이 닿는 자리는 그대로다.
    for (std::size_t i = 0; i < contacts.size(); ++i)
        if (between[i])
        {
            auto& c = contacts[i];
            const auto up = normalised (Vec3 { 0, 1, 0 } - c.direction * c.direction.y);
            constexpr auto tilt = 13.0 * degrees;
            c.direction = c.direction * std::cos (tilt) + up * std::sin (tilt);
            c.grip = c.tip + c.direction * gripLength;
        }
}

double DrummerMotion::bounceAt (double seconds) const noexcept
{
    // 빠른 곡은 두 박에 한 번 흔든다.
    const auto rate = beats.getAnchors().front().bpm > 165.0 ? 0.5 : 1.0;
    return 0.5 - 0.5 * std::cos (2.0 * pi * rate * beats.beatAt (seconds));
}

double DrummerMotion::driveAt (double seconds) const noexcept
{
    const auto next = std::lower_bound (strokes.begin(), strokes.end(), seconds);
    auto nearest = 1e9;

    if (next != strokes.end())
        nearest = *next - seconds;

    if (next != strokes.begin())
        nearest = std::min (nearest, seconds - *std::prev (next));

    return 1.0 - 0.5 * smooth ((nearest - 1.0) / 2.0);
}

DrummerMotion::Hand DrummerMotion::handAt (Side side, double seconds) const
{
    const auto& contacts = hands[side];
    const auto next = std::clamp<std::size_t> (countUntil (contacts, seconds), 1, contacts.size() - 1);
    const auto &a = contacts[next - 1], &b = contacts[next];
    const auto gap = b.seconds - a.seconds;
    const auto since = std::max (0.0, seconds - a.seconds), until = std::max (0.0, b.seconds - seconds);

    // 1. 손이 a에서 b로 옮겨 간다. 닿기 직전과 직후에는 거의 멈춰 있다.
    const auto leave = std::min (0.05, gap * 0.14), arrive = std::min (0.065, gap * 0.22);
    const auto window = std::min (gap - leave - arrive, 0.60);
    const auto start = b.resting ? a.seconds + leave : b.seconds - arrive - window;
    const auto moved = smooth ((seconds - start) / std::max (1e-3, window));

    Hand hand;
    hand.place = mix (a.grip, b.grip, moved);
    auto grip = hand.place;
    grip.y += length (a.grip - b.grip) * 0.20 * std::sin (pi * moved);
    auto direction = normalised (mix (a.direction, b.direction, moved));

    // 2. 팔을 들고 스틱을 젖혔다가 내려친다. 친 뒤에는 친 힘으로 튕기고, 치켜들 때는 다음에 칠 힘으로 든다.
    auto angle = 0.0, raise = 0.0;

    if (! (a.resting && b.resting))
    {
        const auto after = swingSize (a.resting ? b.power : a.power, gap), before = swingSize (b.resting ? a.power : b.power, gap);
        const auto turned = smooth (since / (0.55 * gap));
        angle = (after.angle + (before.angle - after.angle) * turned) * liftBetween (stickSwing, since, until, a.resting, b.resting);
        raise = (after.raise + (before.raise - after.raise) * turned) * liftBetween (handSwing, since, until, a.resting, b.resting);
    }

    // 3. 기다리는 동안에도 박을 탄다.
    const auto waiting = (a.resting ? 1.0 : smooth ((since - 0.30) / 0.35)) * (b.resting ? 1.0 : smooth ((until - 0.45) / 0.30));
    const auto bounce = waiting * driveAt (seconds) * bounceAt (seconds);
    angle += 20.0 * degrees * bounce;
    raise += 0.050 * bounce;

    // 손은 위로, 조금 뒤와 바깥으로 든다. 왼손은 하이햇을 치는 오른팔을 피해 더 바깥으로 든다.
    const auto level = normalised (cross ({ 0, 1, 0 }, direction));         // 드러머의 오른쪽
    const auto outward = level * (side == left ? -1.0 : 1.0);
    const auto back = normalised (Vec3 { direction.x, 0.0, direction.z });
    grip = grip + Vec3 { 0, raise, 0 } + back * (raise * 0.30) + outward * (raise * (side == left ? 0.42 : 0.16));
    hand.raised = raise;
    hand.pivot = std::min (22.0 * degrees, 0.26 * angle);

    const auto up = normalised (cross (direction, level) + outward * 0.22);
    direction = direction * std::cos (angle) - up * std::sin (angle);

    const auto f = makeFrame (grip - direction * gripLength, direction, level);
    hand.stick = matrixOf (f.x, f.y, f.z, f.o);
    return hand;
}

double DrummerMotion::heelAt (Side side, double seconds) const
{
    // 밟지 않는 동안에는 박마다 뒤꿈치가 들썩인다. 하이햇 쪽 발이 더 크게 움직인다.
    const auto idle = (side == left ? 0.62 : 0.40) * bounceAt (seconds) * driveAt (seconds);
    const auto& steps = feet[side];
    const auto next = countUntil (steps, seconds);
    const auto since = next > 0 ? seconds - steps[next - 1].seconds : 1e9;
    const auto until = next < steps.size() ? steps[next].seconds - seconds : 1e9;
    auto heel = idle * smooth ((since - 0.14) / 0.22) * smooth ((until - 0.28) / 0.20);

    // 밟기 전: 다리를 들었다가 내리꽂는다.
    const auto start = std::min (0.34, 0.8 * (since + until)), top = std::min (0.115, 0.4 * (since + until));

    if (until < start)
        heel += std::clamp ((since + until) / 0.30, 0.2, 1.0) * smooth ((start - until) / (start - top))
              * (until < top ? 1.0 - (1.0 - until / top) * (1.0 - until / top) : 1.0);

    return heel;
}

double DrummerMotion::pressAt (Side side, double seconds) const
{
    const auto& steps = feet[side];
    const auto next = countUntil (steps, seconds);
    auto press = 0.0;

    // 밟은 뒤: 튕겨 돌아오며 조금 넘친다.
    if (next > 0)
    {
        const auto x = (seconds - steps[next - 1].seconds) / 0.125;
        press = x < 1.0 ? std::pow (1.0 - x, 1.5) : -0.07 * std::sin (std::min (1.0, (x - 1.0) / 1.1) * pi);
    }

    // 밟기 전: 살짝 젖혔다가 내려간다.
    if (next < steps.size())
    {
        const auto until = steps[next].seconds - seconds;
        const auto strike = until < 0.085 ? std::pow (1.0 - until / 0.085, 1.8) : 0.0;
        const auto freeFoot = next == 0 || seconds - steps[next - 1].seconds > 0.125;
        const auto windUp = until >= 0.085 && until < 0.20 && freeFoot ? -0.10 * std::sin ((until - 0.085) / 0.115 * pi) : 0.0;
        press = std::max (press + windUp, strike);
    }

    return press;
}

double DrummerMotion::hatGapAt (double seconds) const
{
    // 소리가 나기 조금 전에 움직이기 시작해 소리가 날 때는 그 자리에 와 있다.
    constexpr auto lead = 0.05, moving = 0.045;
    const auto next = countUntil (hatChanges, seconds + lead);

    if (next == 0)
        return hatChanges.empty() ? halfGap : hatChanges.front().gap;

    const auto now = hatChanges[next - 1].gap;
    const auto was = next > 1 ? hatChanges[next - 2].gap : now;
    return was + (now - was) * smooth ((seconds + lead - hatChanges[next - 1].seconds) / moving);
}

Vec3 DrummerMotion::swingAt (int piece, double seconds) const
{
    const auto& hits = swings[static_cast<std::size_t> (piece)];
    const auto style = swingStyleOf (static_cast<ScenePiece> (piece));
    Vec3 total;

    for (auto i = countUntil (hits, seconds); i-- > 0;)
    {
        const auto& hit = hits[i];
        const auto t = seconds - hit.seconds;

        if (t > 5.0)
            break;

        const auto slow = style.amount * std::exp (-t / style.decay) * std::sin (2.0 * pi * style.rate * t);
        const auto shiver = style.amount * 0.10 * std::exp (-t / 0.10) * std::sin (2.0 * pi * 13.0 * t);
        const auto held = seconds > hit.stopped ? std::exp (-(seconds - hit.stopped) / 0.05) : 1.0;
        total = total + hit.axis * (hit.amount * (slow + shiver) * held);
    }

    const auto angle = length (total);
    return angle > 0.36 ? total * (0.36 / angle) : total;
}

DrummerMotion::Pose DrummerMotion::poseAt (double seconds) const
{
    Pose pose;
    pose.parts.fill (identityMatrix);

    const auto partOf = [&pose] (ScenePart part) -> Matrix& { return pose.parts[static_cast<std::size_t> (part)]; };
    const auto gap = hatGapAt (seconds);
    const Vec3 raised { 0, gap, 0 };

    for (int piece = static_cast<int> (ScenePiece::crash1); piece < numScenePieces; ++piece)
    {
        const auto part = static_cast<ScenePart> (piece - static_cast<int> (ScenePiece::crash1));
        const auto swing = swingAt (piece, seconds);

        if (const auto angle = length (swing); angle > 1e-5)
            partOf (part) = rotationAbout (scene.getPart (part).pivot, swing, angle);
    }

    partOf (ScenePart::hihat) = translated (partOf (ScenePart::hihat), raised);
    partOf (ScenePart::hihatRod) = translated (identityMatrix, raised);

    const auto board = [&] (ScenePart part, double press)
    {
        const auto& moving = scene.getPart (part);
        partOf (part) = rotationAbout (moving.pivot, moving.axis, moving.down * press);
    };

    const auto beater = [&] (ScenePart part, double press)
    {
        constexpr auto restAngle = 44.0 * degrees;
        partOf (part) = rotationAbout (scene.getPart (part).pivot, { 1, 0, 0 }, restAngle + (beaterHitAngle - restAngle) * press);
    };

    const auto leftPress = pressAt (left, seconds), rightPress = pressAt (right, seconds);
    board (ScenePart::hihatBoard, 1.0 - gap / openGap);
    board (ScenePart::leftBoard, std::max (-0.05, leftPress));
    board (ScenePart::rightBoard, std::max (-0.05, rightPress));
    beater (ScenePart::leftBeater, leftPress);
    beater (ScenePart::rightBeater, rightPress);

    const std::array both { handAt (left, seconds), handAt (right, seconds) };
    pose.sticks = { both[left].stick, both[right].stick };
    pose.pivots = { both[left].pivot, both[right].pivot };
    pose.heels = { heelAt (left, seconds), heelAt (right, seconds) };

    // 몸: 박마다 오르내리고 두 박에 한 번씩 좌우로 흔들린다. 손이 간 쪽으로 기울고, 팔을 들면 그쪽 어깨가 올라가며 뒤로 빠진다.
    const auto drive = driveAt (seconds), bounce = bounceAt (seconds);
    const auto middle = mix (both[left].place, both[right].place, 0.5);
    const Vec3 body { 0.22 * (middle.x + 0.10) + 0.028 * drive * std::sin (pi * beats.beatAt (seconds)), 0.034 * drive * (bounce - 0.5),
                      0.25 * (middle.z - 0.30) + 0.020 * drive * (bounce - 0.5) };

    for (const auto side : { left, right })
    {
        const auto mine = both[side].raised, other = both[side == left ? right : left].raised;
        pose.shoulders[side] = restingShoulder (side) + body + Vec3 { 0.0, 0.14 * mine - 0.08 * other, 0.22 * mine - 0.12 * other };
    }

    return pose;
}

} // namespace hvd
