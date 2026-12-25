#include "StageEffects.h"

#include <algorithm>

namespace hvd
{

namespace
{

constexpr double pi = 3.14159265358979323846;

double clamp01 (double x) noexcept      { return std::clamp (x, 0.0, 1.0); }
double smooth (double x) noexcept       { x = clamp01 (x); return x * x * (3.0 - 2.0 * x); }
double wave (double turns) noexcept     { return std::sin (2.0 * pi * turns); }

/** 한도에 가까워질수록 눌러 넘지 않게 한다. */
double limited (double v, double most) noexcept     { return most * std::tanh (v / most); }

/** seconds까지의 타격을 최근 것부터 훑는다. within초보다 오래되면 그만둔다. */
template <typename Each>
void forRecent (const std::vector<StageEffects::Hit>& hits, double seconds, double within, Each&& each)
{
    auto next = std::upper_bound (hits.begin(), hits.end(), seconds, [] (double at, const StageEffects::Hit& hit) { return at < hit.seconds; });

    while (next != hits.begin() && seconds - (--next)->seconds < within)
        each (seconds - next->seconds, next->power, static_cast<std::size_t> (next - hits.begin()));
}

} // namespace

//==============================================================================
StageEffects::StageEffects (const TempoMap& grid, std::vector<Hit> kickHits, std::vector<Hit> crashHits, const std::function<double (double)>& energyAt)
    : beats (grid), kicks (std::move (kickHits)), crashes (std::move (crashHits))
{
    // 영상이 시작하기 전의 크래시에는 터뜨리지 않는다.
    auto seen = crashes;
    std::erase_if (seen, [] (const Hit& crash) { return crash.seconds < 0.0; });

    if (seen.empty())
        return;

    const auto first = seen.front().seconds, last = seen.back().seconds;

    // 1. 꽃가루: 가운데쯤의 뜨거운 곳 하나와 막바지 하나
    constexpr auto ahead = 8.0;
    const auto heatAfter = [&energyAt] (const Hit& crash)
    {
        auto sum = 0.0;

        for (auto t = 0.25; t < ahead; t += 0.5)
            sum += energyAt (crash.seconds + t) * 0.5 / ahead;

        return sum + 0.2 * crash.power;
    };

    const auto along = [&] (const Hit& crash) { return (crash.seconds - first) / std::max (1.0, last - first); };
    const Hit* middle = nullptr;
    const Hit* late = &seen.front();

    for (const auto& crash : seen)
    {
        if (along (crash) > 0.35 && along (crash) < 0.75 && (middle == nullptr || heatAfter (crash) > heatAfter (*middle)))
            middle = &crash;

        if (heatAfter (crash) + 0.6 * along (crash) > heatAfter (*late) + 0.6 * along (*late))
            late = &crash;
    }

    if (middle != nullptr && late->seconds - middle->seconds > 25.0)
        confetti.push_back (middle->seconds);

    confetti.push_back (late->seconds);

    for (const auto t : confetti)
        blasts.push_back ({ Blast::Kind::flame, t, 1.0 });

    // 2. 나머지: 큰 크래시를 네 마디 넘게 띄워 고른다.
    const auto apart = 4.0 * std::max (1, beats.beatsPerBar) - 0.5;
    const auto farFromOthers = [&] (double seconds)
    {
        return std::none_of (blasts.begin(), blasts.end(), [&] (const Blast& other)
                             { return std::abs (beats.beatAt (other.seconds) - beats.beatAt (seconds)) < apart || std::abs (other.seconds - seconds) < 5.0; });
    };

    for (const auto& crash : seen)
        if (crash.power > 0.5 && energyAt (crash.seconds) > 0.25 && farFromOthers (crash.seconds))
            blasts.push_back ({ Blast::Kind::flame, crash.seconds, 0.72 + 0.28 * energyAt (crash.seconds) });

    std::sort (blasts.begin(), blasts.end(), [] (const Blast& a, const Blast& b) { return a.seconds < b.seconds; });

    // 불기둥과 연기를 번갈아. 꽃가루가 터질 때는 늘 불기둥이다.
    auto smoke = false;

    for (auto& blast : blasts)
    {
        const auto withConfetti = std::find (confetti.begin(), confetti.end(), blast.seconds) != confetti.end();
        blast.kind = smoke && ! withConfetti ? Blast::Kind::smoke : Blast::Kind::flame;
        smoke = blast.kind == Blast::Kind::flame;
    }
}

StageEffects::Jets StageEffects::jetsAt (double seconds) const noexcept
{
    const auto next = std::upper_bound (blasts.begin(), blasts.end(), seconds, [] (double at, const Blast& blast) { return at < blast.seconds; });

    if (next == blasts.begin())
        return {};

    const auto& blast = *(next - 1);
    const auto age = seconds - blast.seconds;
    return age < (blast.kind == Blast::Kind::flame ? 1.8 : 3.6) ? Jets { blast.kind, age, blast.power } : Jets {};
}

double StageEffects::fireAt (double seconds) const noexcept
{
    const auto jets = jetsAt (seconds);

    if (jets.age < 0.0 || jets.kind != Blast::Kind::flame)
        return 0.0;

    const auto flicker = 0.93 + 0.05 * wave (jets.age * 9.0) + 0.02 * wave (jets.age * 17.0 + 0.3);
    return jets.power * smooth (jets.age / 0.10) * (1.0 - smooth ((jets.age - 0.65) / 0.85)) * flicker;
}

StageEffects::Nudge StageEffects::nudgeAt (double seconds) const noexcept
{
    Nudge shaken;

    // 킥: 아래로 툭 눌렸다가 돌아온다.
    forRecent (kicks, seconds, 0.5, [&] (double t, double power, std::size_t)
    {
        shaken.y += 0.0075 * power * (1.0 - std::exp (-t / 0.016)) * std::exp (-t / 0.080) * wave (t * 4.6);
        shaken.zoom += 0.0030 * power * (1.0 - std::exp (-t / 0.012)) * std::exp (-t / 0.10);
    });

    // 크래시: 앞으로 확 당겨지며 조금 돌아간다. 도는 쪽은 번갈아.
    forRecent (crashes, seconds, 1.6, [&] (double t, double power, std::size_t index)
    {
        const auto way = index % 2 == 0 ? 1.0 : -1.0;
        shaken.zoom += 0.022 * power * (1.0 - std::exp (-t / 0.020)) * std::exp (-t / 0.26);
        shaken.roll += 0.0090 * way * power * std::exp (-t / 0.22) * wave (t * 2.8);
        shaken.x += 0.0050 * way * power * std::exp (-t / 0.16) * wave (t * 4.2);
        shaken.y += 0.0060 * power * std::exp (-t / 0.14) * wave (t * 6.0);
    });

    // 불기둥이 솟는 동안에는 잘게 떨린다.
    const auto fire = fireAt (seconds);
    shaken.x += 0.0010 * fire * wave (seconds * 13.0);
    shaken.y += 0.0012 * fire * wave (seconds * 11.0 + 0.4);

    Nudge nudge;
    nudge.x = limited (shaken.x, 0.0050) + 0.0024 * wave (seconds * 0.11) + 0.0010 * wave (seconds * 0.27 + 0.2);
    nudge.y = limited (shaken.y, 0.0095) + 0.0030 * wave (seconds * 0.09 + 0.3) + 0.0014 * wave (seconds * 0.31);
    nudge.roll = limited (shaken.roll, 0.0062) + 0.0012 * wave (seconds * 0.07 + 0.6);
    nudge.zoom = limited (shaken.zoom, 0.030);
    return nudge;
}

//==============================================================================
namespace
{

constexpr int piecesPerBurst = 1700;
constexpr double rush = 0.42;       // 쏘아 올린 것이 멈추는 데 걸리는 시간의 자
constexpr double floorAt = 0.006;

/** 은박과 종이. 1보다 밝은 것은 반짝이는 은박이다. */
constexpr std::array<Vec3, 7> paperColours { {
    { 1.10, 0.74, 0.22 }, { 0.95, 0.96, 1.05 }, { 1.0, 0.16, 0.34 }, { 0.10, 0.50, 1.0 }, { 0.98, 0.95, 0.88 }, { 1.0, 0.44, 0.10 }, { 0.62, 0.22, 1.0 }
} };

} // namespace

Confetti::Confetti (const DrumScene& scene, const std::vector<double>& times)
{
    // 드럼과 심벌에 얹힐 것은 뺀다: 떨어지다가 헤드를 뚫고 지나가는 것처럼 보인다.
    const auto overDrums = [&scene] (double x, double z)
    {
        for (int i = 0; i < numScenePieces; ++i)
        {
            const auto piece = static_cast<ScenePiece> (i);
            const auto& spot = scene.getSpot (piece);

            // 킥은 누워 있다: 헤드에서 객석 쪽으로 뻗은 통
            const auto inside = piece == ScenePiece::kick ? std::abs (x - spot.centre.x) < spot.radius + 0.10 && z < spot.centre.z + 0.10 && z > spot.centre.z - 0.60
                                                          : std::hypot (x - spot.centre.x, z - spot.centre.z) < spot.radius + 0.12;

            if (inside)
                return true;
        }

        return false;
    };

    SteadyRandom random (23);

    for (const auto time : times)
        for (int i = 0; i < piecesPerBurst; ++i)
        {
            Flight f;
            const auto side = i % 2 == 0 ? -1.0 : 1.0;
            f.launched = time + 0.35 * random.next() * random.next();
            f.from = { side * 3.6, 0.35, -4.5 };

            // 무대와 앞쪽 객석 위에 고르게 퍼진다. 카메라 바로 앞은 비워 둔다.
            f.top = { random.around (4.8), 2.6 + 4.2 * random.next(), -8.6 + 9.1 * random.next() };
            f.fall = 0.75 + 0.55 * random.next();
            f.swayX = 0.10 + 0.14 * random.next();
            f.swayZ = 0.06 + 0.10 * random.next();
            f.swayRate = 0.5 + 0.6 * random.next();
            f.phase = random.next();
            f.axis = normalised (Vec3 { random.around (1.0), random.around (0.35), random.around (1.0) + 0.01 });
            f.spin = (1.2 + 2.2 * random.next()) * (random.next() < 0.5 ? -1.0 : 1.0);
            f.yaw = 2.0 * pi * random.next();
            f.colour = static_cast<int> (random.next() * 0.999 * static_cast<double> (paperColours.size()));
            f.onStage = f.top.z > -4.85;
            f.lands = (f.top.y + f.fall * rush - floorAt) / f.fall;

            if (! overDrums (f.top.x, f.top.z))
                flights.push_back (f);
        }
}

SkinnedMesh Confetti::makeSheet()
{
    SkinnedMesh sheet;

    // 조각: 길이로 두 번 접힌 네모
    const auto add = [&sheet] (Vec3 p, Vec3 normal, double v)
    {
        for (const auto value : { p.x, p.y, p.z, normal.x, normal.y, normal.z, 1.0, 0.0, 0.0, p.x, v, p.z, 0.0, 0.5, 0.0, 0.0, 0.0 })
            sheet.data.push_back (static_cast<float> (value));
    };

    constexpr auto width = 0.017, length = 0.030, curl = 0.35;
    constexpr int folds = 3;

    for (int i = 0; i < folds; ++i)
    {
        const auto at = [&] (int k) { const auto a = (static_cast<double> (k) / folds * 2.0 - 1.0) * curl; return std::pair { Vec3 { 0.0, (1.0 - std::cos (a)) / curl * length, std::sin (a) / curl * length }, Vec3 { 0.0, std::cos (a), -std::sin (a) } }; };
        const auto [p, n] = at (i);
        const auto [q, m] = at (i + 1);
        const Vec3 across { width, 0, 0 };
        add (p - across, n, 0.0);
        add (q + across, m, 1.0);
        add (p + across, n, 0.0);
        add (p - across, n, 0.0);
        add (q - across, m, 1.0);
        add (q + across, m, 1.0);
    }

    return sheet;
}

void Confetti::piecesAt (double seconds, std::vector<Piece>& pieces) const
{
    pieces.clear();

    for (const auto& f : flights)
    {
        const auto t = seconds - f.launched;

        if (t < 0.0 || (! f.onStage && t > f.lands))
            continue;

        // 쏘아 올라 멈추고, 그 뒤로는 고르게 떨어진다.
        const auto flown = std::min (t, f.lands);
        const auto risen = 1.0 - std::exp (-flown / rush);
        const auto settled = smooth ((t - f.lands + 0.30) / 0.30);
        auto place = mix (f.from, f.top, risen);
        place.y = std::max (floorAt, place.y - f.fall * (flown - rush * risen));

        const auto loose = risen * (1.0 - settled);
        place.x += f.swayX * loose * wave (f.swayRate * flown + f.phase);
        place.z += f.swayZ * loose * wave (f.swayRate * 0.8 * flown + f.phase * 3.0);

        // 뒤집히며 돌다가 바닥에서는 납작하게 눕는다.
        const auto turned = rotationAbout ({}, f.axis, 2.0 * pi * (f.spin * flown + f.phase));
        const auto normal = normalised (mix (transform (turned, { 0, 1, 0 }), { 0.02, 1.0, 0.01 }, settled) + Vec3 { 0, 1e-4, 0 });
        const Vec3 hint = mix (transform (turned, { 1, 0, 0 }), { std::cos (f.yaw), 0, std::sin (f.yaw) }, settled);
        const auto frame = makeFrame (place, normal, std::abs (dot (normalised (hint + Vec3 { 1e-5, 0, 0 }), normal)) < 0.98 ? hint : Vec3 { normal.y, -normal.x, 0.1 });
        pieces.push_back ({ matrixOf (frame.x, frame.y, frame.z, frame.o), paperColours[static_cast<std::size_t> (f.colour)] });
    }
}

} // namespace hvd
