#include "StageShow.h"

#include <algorithm>

namespace hvd
{

namespace
{

constexpr double pi = 3.14159265358979323846;
constexpr double energyStep = 0.25;

double clamp01 (double x) noexcept      { return std::clamp (x, 0.0, 1.0); }
double smooth (double x) noexcept       { x = clamp01 (x); return x * x * (3.0 - 2.0 * x); }
double wave (double turns) noexcept     { return std::sin (2.0 * pi * turns); }

Vec3 times (Vec3 a, Vec3 b) noexcept    { return { a.x * b.x, a.y * b.y, a.z * b.z }; }

/** 몇 마디씩 돌아가며 쓰는 색 두 가지. */
struct Hues { Vec3 main, second; };

constexpr std::array<Hues, 6> hues { {
    { { 1.0, 0.40, 0.12 },  { 1.0, 0.16, 0.20 } },      // 호박, 빨강
    { { 0.16, 0.34, 1.0 },  { 0.85, 0.14, 0.95 } },     // 파랑, 자홍
    { { 0.05, 0.85, 0.80 }, { 0.30, 0.25, 1.0 } },      // 청록, 남보라
    { { 1.0, 0.22, 0.50 },  { 1.0, 0.62, 0.18 } },      // 장미, 금빛
    { { 0.55, 0.20, 1.0 },  { 0.10, 0.60, 1.0 } },      // 보라, 하늘
    { { 1.0, 0.72, 0.35 },  { 0.20, 0.45, 1.0 } },      // 금빛, 파랑
} };

/** 뒤쪽 조명 셋의 원래 색 (SceneRenderer의 stageLights 1, 4, 5). 색을 바꿀 때 이것으로 나눈다. */
constexpr std::array<Vec3, 3> tintedBase { { { 1.0, 0.58, 0.25 }, { 1.0, 0.36, 0.14 }, { 1.0, 0.44, 0.16 } } };

Vec3 retinted (Vec3 base, Vec3 colour, double amount) noexcept
{
    const Vec3 full { colour.x / base.x, colour.y / base.y, colour.z / base.z };
    return mix ({ 1, 1, 1 }, full, amount);
}

/** 가장 최근 것의 지난 시간. 없으면 아주 큰 값. */
double sinceLast (const std::vector<double>& times, double seconds, std::size_t* which = nullptr) noexcept
{
    const auto next = std::upper_bound (times.begin(), times.end(), seconds);

    if (next == times.begin())
        return 1e9;

    if (which != nullptr)
        *which = static_cast<std::size_t> (next - times.begin()) - 1;

    return seconds - *(next - 1);
}

} // namespace

//==============================================================================
StageShow::StageShow (TempoMap grid, std::vector<Cue> cues) : beats (std::move (grid))
{
    if (! beats.isValid())
        beats = TempoMap (120.0, 0.0);

    std::stable_sort (cues.begin(), cues.end(), [] (const Cue& a, const Cue& b) { return a.seconds < b.seconds; });

    for (const auto& cue : cues)
    {
        if (cue.kind == Cue::Kind::kick)
        {
            kicks.push_back (cue.seconds);
            kickPower.push_back (std::min (1.0, cue.velocity));
        }
        else if (cue.kind == Cue::Kind::snare)
        {
            snares.push_back (cue.seconds);
        }
        else if (cue.kind == Cue::Kind::crash && (flashes.empty() || cue.seconds - flashes.back() > 0.34))
        {
            // 이어서 터지면 뒤의 것은 약하게
            const auto rested = flashes.empty() ? 1.0 : clamp01 ((cue.seconds - flashes.back()) / 1.6);
            flashes.push_back (cue.seconds);
            flashPower.push_back (std::min (1.0, cue.velocity) * (0.45 + 0.55 * rested));
        }
    }

    // 곡의 세기: 앞뒤 2초의 타격을 모아, 몰아치는 곳(위에서 열째 몫)이 1이 되게 맞춘다.
    if (! cues.empty())
    {
        firstHit = cues.front().seconds;
        lastHit = cues.back().seconds;
        energyStart = firstHit - 3.0;
        energy.assign (static_cast<std::size_t> ((lastHit - energyStart + 3.0) / energyStep) + 2, 0.0f);

        for (const auto& cue : cues)
        {
            const auto weight = cue.velocity * (cue.kind == Cue::Kind::crash ? 3.0 : cue.kind == Cue::Kind::kick ? 1.2 : 1.0);
            const auto centre = (cue.seconds - energyStart) / energyStep;
            constexpr auto width = 2.2 / energyStep;

            for (auto i = std::max (0, static_cast<int> (centre - 2.0 * width)); i < std::min (static_cast<int> (energy.size()), static_cast<int> (centre + 2.0 * width)); ++i)
            {
                const auto d = (i - centre) / width;
                energy[static_cast<std::size_t> (i)] += static_cast<float> (weight * std::exp (-d * d * 2.0));
            }
        }

        auto sorted = energy;
        std::sort (sorted.begin(), sorted.end());
        const auto loud = sorted[sorted.size() * 9 / 10], quiet = sorted[sorted.size() * 2 / 10] * 0.6f;

        for (auto& e : energy)
            e = std::clamp ((e - quiet) / std::max (0.01f, loud - quiet), 0.0f, 1.0f);
    }

    // 관객: 뒤로 갈수록 촘촘해 보인다. 셋 가운데 둘쯤이 응원봉을 들었다.
    SteadyRandom random (7);

    for (int row = 0; row < 12; ++row)
        for (int seat = 0; seat < 30; ++seat)
        {
            Fan fan;
            fan.place = { (seat - 14.5) * 0.56 + random.around (0.16) + (row % 2) * 0.28, 0.34 + random.around (0.09) + row * 0.022, -5.75 - row * 0.62 + random.around (0.14) };
            fan.row = row;
            fan.size = 0.94 + 0.14 * random.next();
            fan.turn = random.around (0.35);
            fan.phase = random.around (0.07) + 0.012 * row;
            fan.spirit = 0.55 + 0.45 * random.next();
            fan.figure = static_cast<int> (random.next() * 3.0) % 3;

            const auto mood = random.next();
            fan.arms = mood < 0.24 ? 1 : mood < 0.62 ? 2 : mood < 0.76 ? 3 : 0;
            fan.stick = fan.arms != 0 && random.next() < 0.88 ? static_cast<int> (random.next() * 100.0) : -1;
            fans.push_back (fan);
        }

    // 터지는 것과 흔들림은 조명과 같은 타격을 따른다.
    const auto hitsOf = [] (const std::vector<double>& times, const std::vector<double>& powers)
    {
        std::vector<StageEffects::Hit> hits;

        for (std::size_t i = 0; i < times.size(); ++i)
            hits.push_back ({ times[i], powers[i] });

        return hits;
    };

    effects = StageEffects (beats, hitsOf (kicks, kickPower), hitsOf (flashes, flashPower), [this] (double t) { return energyAt (t); });
}

double StageShow::energyAt (double seconds) const noexcept
{
    if (energy.empty())
        return 0.4;

    const auto at = std::clamp ((seconds - energyStart) / energyStep, 0.0, static_cast<double> (energy.size() - 1) - 1e-6);
    const auto i = static_cast<std::size_t> (at);
    const auto next = std::min (i + 1, energy.size() - 1);
    return energy[i] + (energy[next] - energy[i]) * (at - static_cast<double> (i));
}

StageShow::Palette StageShow::paletteAt (double beat) const noexcept
{
    // 네 마디마다 다음 색으로, 바뀔 때는 반 박에 걸쳐
    const auto section = beat / (4.0 * std::max (1, beats.beatsPerBar));
    const auto index = std::floor (section);
    const auto mixing = smooth ((section - index) * 4.0 * beats.beatsPerBar / 0.5);
    const auto hueAt = [] (double i) { const auto n = static_cast<int> (hues.size()); return hues[static_cast<std::size_t> (((static_cast<int> (i) % n) + n) % n)]; };
    const auto before = hueAt (index - 1.0), now = hueAt (index);
    return { mix (before.main, now.main, mixing), mix (before.second, now.second, mixing) };
}

StageShow::Look StageShow::lookAt (double seconds) const
{
    Look look;
    const auto beat = beatAt (seconds);
    const auto e = energyAt (seconds);
    const auto palette = paletteAt (beat);

    // 박에 켜져 사라진다. 빠른 곡은 두 박에 한 번만 켠다 (넓은 빛이 1초에 세 번 넘게 깜빡이면 눈에 해롭다).
    const auto pulses = beat / (beats.bpmAt (seconds) > 150.0 ? 2.0 : 1.0);
    const auto inBeat = pulses - std::floor (pulses);
    const auto onBeat = std::exp (-inBeat * 3.2);
    const auto swell = 0.5 + 0.5 * std::cos (2.0 * pi * (inBeat - 0.12));    // 하늘처럼 넓은 곳은 부드럽게 부푼다
    const auto count = static_cast<long long> (std::floor (pulses));
    const Vec3 white { 1.0, 0.94, 0.86 };

    // 첫 타격 전에는 어둡다가 첫 타격에 켜진다. 마지막 타격 뒤에는 천천히 잦아든다.
    const auto started = smooth ((seconds - firstHit + 0.05) / 0.10);
    const auto ended = 1.0 - 0.55 * smooth ((seconds - lastHit - 0.6) / 2.0);
    const auto open = (0.30 + 0.70 * started) * ended;

    std::size_t which = 0;
    auto kick = 0.0, flash = 0.0;

    if (const auto t = sinceLast (kicks, seconds, &which); t < 1.0)
        kick = kickPower[which] * std::exp (-t / 0.10);

    if (const auto t = sinceLast (flashes, seconds, &which); t < 3.0)
        flash = flashPower[which] * (0.75 * std::exp (-t / 0.09) + 0.25 * std::exp (-t / 0.55));

    // 1. 드럼을 비추는 조명. 앞의 셋(0, 2, 3)은 드럼이 늘 보이게 흰빛으로 두고, 뒤의 셋(1, 4, 5)에 색을 입힌다.
    const auto steady = (0.80 + 0.16 * e + 0.10 * kick) * open;
    const auto alternate = count % 2 == 0;
    const auto accent = [&] (bool turn) { return 0.55 + 0.35 * e + (0.35 + 0.65 * e) * onBeat * (turn ? 1.0 : 0.25); };

    look.lights[0] = Vec3 { 1, 1, 1 } * (steady + 0.85 * flash);
    look.lights[1] = retinted (tintedBase[0], palette.second * 1.25, 0.55) * ((0.60 + 0.35 * accent (alternate)) * open + 0.6 * flash);
    look.lights[2] = Vec3 { 1, 1, 1 } * (steady * 0.95 + 0.7 * flash);
    look.lights[3] = Vec3 { 1, 1, 1 } * (steady * 0.92 + 0.5 * flash);
    look.lights[4] = retinted (tintedBase[1], palette.main * 1.15 + white * (0.5 * flash), 0.92) * ((accent (alternate) + 0.45 * kick) * open + 1.3 * flash);
    look.lights[5] = retinted (tintedBase[2], palette.second * 1.1 + white * (0.4 * flash), 0.92) * ((accent (! alternate) + 0.25 * kick) * open + 1.1 * flash);

    const auto glow = mix (palette.main, palette.second, 0.5 + 0.5 * wave (beat / 16.0));
    look.ambient = (mix ({ 1, 1, 1 }, glow * 1.6, 0.30) * (0.80 + 0.22 * e) + white * (0.9 * flash)) * open;
    look.haze = (mix ({ 1, 1, 1 }, glow * 2.2, 0.85) * (0.90 + 0.45 * e + 0.12 * swell) + white * (1.3 * flash)) * open;
    look.sky = (glow * (1.5 + 1.9 * e + (0.25 + 0.55 * e) * swell) + white * (7.0 * flash)) * open;

    // 2. 객석 뒤의 조명 묶음: 박마다 하나씩 건너가며 켜지고, 크래시에 다 터진다.
    for (int i = 0; i < numLamps; ++i)
    {
        const auto turn = (count + i) % 3 == 0;
        const auto rolling = e > 0.55 && ((count * 2 + static_cast<int> (inBeat * 2.0) + i) % 4 == 0);
        const auto lit = 2.0 + 16.0 * (turn ? onBeat : 0.0) * (0.4 + 0.6 * e) + (rolling ? 9.0 : 0.0);
        look.lamps[static_cast<std::size_t> (i)] = (mix (i % 2 == 0 ? palette.main : palette.second, white, 0.45) * lit + white * (46.0 * flash)) * open;
    }

    // 3. 빛줄기: 여덟은 뒤쪽 트러스에서 내려와 객석과 무대를 훑고, 넷은 무대 앞 끝에서 위로 선다.
    for (int i = 0; i < numBeams; ++i)
    {
        auto& beam = look.beams[static_cast<std::size_t> (i)];
        const auto fromTruss = i < 8;
        const auto turn = (count + i) % (e > 0.5 ? 2 : 4) == 0;
        const auto power = (0.35 + 0.35 * e + (turn ? 1.0 : 0.15) * (0.4 + 0.9 * e) * onBeat + 1.6 * flash) * open;

        if (fromTruss)
        {
            const auto x = (i - 3.5) * 1.75;
            beam.from = { x, 5.6, -11.2 };
            const Vec3 target { x * 0.55 + 3.2 * wave (beat / (e > 0.5 ? 8.0 : 16.0) + i * (0.5 + 0.12 * wave (beat / 64.0))), 0.35 + 0.75 * wave (beat / 12.0 + i * 0.25), -5.2 };
            beam.direction = normalised (target - beam.from);
            beam.spread = 0.040;
        }
        else
        {
            const auto k = i - 8;
            beam.from = { (k - 1.5) * 2.6, 0.02, -4.75 };
            beam.direction = normalised (Vec3 { (k - 1.5) * 0.10 + 0.55 * wave (beat / 8.0 + k * 0.25), 1.0, -0.12 + 0.10 * wave (beat / 16.0) });
            beam.spread = 0.050;
        }

        beam.colour = (mix (i % 2 == 0 ? palette.main : palette.second, white, 0.12) * 1.25 + white * (1.2 * flash)) * power;
    }

    look.rims[0] = (mix (palette.main, white, 0.18) * (60.0 + 50.0 * e + 80.0 * onBeat * (alternate ? 1.0 : 0.25)) + white * (180.0 * flash)) * open;
    look.rims[1] = (mix (palette.second, white, 0.18) * (60.0 + 50.0 * e + 80.0 * onBeat * (alternate ? 0.25 : 1.0)) + white * (180.0 * flash)) * open;
    look.fill = (mix ({ 1.0, 0.86, 0.72 }, glow, 0.35) * (11.0 + 3.0 * e + 3.0 * onBeat) + white * (26.0 * flash)) * open;

    // 4. 불기둥이 솟는 동안에는 무대와 객석이 불빛에 물든다.
    if (const auto fire = effects.fireAt (seconds); fire > 0.0)
    {
        const Vec3 blaze { 1.0, 0.40, 0.10 };
        look.lights[1] = look.lights[1] + Vec3 { 0.5, 0.35, 0.2 } * fire;
        look.lights[4] = look.lights[4] + Vec3 { 1.3, 1.1, 0.8 } * fire;
        look.lights[5] = look.lights[5] + Vec3 { 0.6, 0.5, 0.35 } * fire;
        look.ambient = look.ambient + blaze * (0.35 * fire);
        look.haze = look.haze + blaze * (1.3 * fire);
        look.sky = look.sky + blaze * (2.0 * fire);

        for (auto& rim : look.rims)
            rim = rim + blaze * (190.0 * fire);
    }

    return look;
}

//==============================================================================
StageShow::Pattern StageShow::patternAt (const Fan& fan, double beat) const noexcept
{
    const auto of = [&] (double section) -> Pattern
    {
        const auto x = fan.place.x, back = -5.75 - fan.place.z;     // 가운데에서 옆으로, 맨 앞줄에서 뒤로 (미터)
        const auto crestOf = [] (double turns) { return std::pow (0.5 + 0.5 * std::cos (2.0 * pi * turns), 4.0); };
        const auto kind = ((static_cast<int> (section) % 4) + 4) % 4;

        if (kind == 0)
            return {};

        if (kind == 1)      // 파도: 네 박에 한 번씩 왼쪽에서 오른쪽으로
        {
            const auto crest = crestOf (beat / 4.0 - x / 14.0 - back / 40.0);
            return { crest, crest };
        }

        if (kind == 2)      // 줄무늬: 박마다 두 색이 자리를 바꾼다
        {
            const auto stripe = static_cast<int> (std::floor (x / 2.6)) % 2 == 0 ? 0.0 : 1.0;
            const auto count = std::floor (beat), turn = smooth ((beat - count) / 0.18);
            const auto now = std::abs (std::fmod (count, 2.0)) < 0.5 ? stripe : 1.0 - stripe;
            return { now * turn + (1.0 - now) * (1.0 - turn), 0.0 };
        }

        // 물결: 앞줄 가운데에서 퍼진다
        const auto crest = crestOf (beat / 4.0 - std::hypot (x, back * 1.4) / 9.0);
        return { crest, crest * 0.8 };
    };

    // 색과 함께 네 마디마다 바뀐다.
    const auto section = beat / (4.0 * std::max (1, beats.beatsPerBar)), index = std::floor (section);
    const auto mixing = smooth ((section - index) * 4.0 * beats.beatsPerBar / 0.5);
    const auto now = of (index);

    if (mixing >= 1.0)
        return now;

    const auto before = of (index - 1.0);
    return { before.second + (now.second - before.second) * mixing, before.crest + (now.crest - before.crest) * mixing };
}

StageShow::FanPose StageShow::fanAt (const Fan& fan, double beat, double e) const noexcept
{
    const auto b = beat - fan.phase;
    const auto hop = std::abs (std::sin (pi * b));                          // 박마다 뛴다
    const auto height = (0.015 + 0.13 * smooth ((e - 0.35) / 0.45)) * fan.spirit;
    const auto lean = 0.075 * wave (b / 4.0) * fan.spirit;                  // 두 박마다 좌우로
    const auto crest = patternAt (fan, beat).crest;                         // 파도가 지나가면 일어선다
    const auto place = fan.place + Vec3 { 0.05 * wave (b / 4.0) * fan.spirit, height * hop + 0.13 * crest, 0 };

    const auto up = normalised (Vec3 { lean, 1.0, 0.05 });
    const auto body = makeFrame (place, up, { std::cos (fan.turn), 0, std::sin (fan.turn) });

    FanPose pose;
    pose.body = matrixOf (body.x * fan.size, body.y * fan.size, body.z * fan.size, body.o);

    for (int side = 0; side < 2; ++side)
    {
        // 잔잔할 때는 응원봉을 좌우로 흔들고, 몰아칠 때는 박마다 앞으로 찌른다.
        const auto sign = side == 0 ? -1.0 : 1.0;
        const auto swinging = 0.42 * wave (b / 4.0 + 0.02 * sign);
        const auto thrusting = 0.55 * std::pow (0.5 + 0.5 * std::cos (2.0 * pi * b), 1.5) - 0.12;
        const auto excited = smooth ((e - 0.40) / 0.30);
        const auto sideways = swinging * (1.0 - 0.75 * excited) * (1.0 - 0.6 * crest) + 0.10 * sign;
        const auto forward = 0.10 + thrusting * excited * (1.0 - 0.6 * crest);

        const auto arm = normalised (body.y + body.x * sideways + Vec3 { 0, 0, 1 } * forward);
        const auto shoulder = body.at (sign * 0.185 * fan.size, 0, 0);
        const auto f = makeFrame (shoulder, arm, body.x);
        const auto size = fan.size * (0.90 + 0.10 * hop + 0.12 * crest);
        pose.arms[static_cast<std::size_t> (side)] = matrixOf (f.x * size, f.y * size, f.z * size, f.o);
    }

    return pose;
}

Vec3 StageShow::stickColour (const Fan& fan, double seconds) const noexcept
{
    const auto beat = beatAt (seconds);
    const auto palette = paletteAt (beat);
    const auto pattern = patternAt (fan, beat);

    // 객석이 한꺼번에 바뀐다. 크래시에는 모두 하얗게 켜졌다가 제 색으로 돌아온다.
    std::size_t which = 0;
    const auto sinceCrash = sinceLast (flashes, seconds, &which);
    const auto flash = sinceCrash < 2.0 ? flashPower[which] * std::exp (-sinceCrash / 0.22) : 0.0;
    const auto inBeat = beat - std::floor (beat);
    const auto glow = 0.82 + 0.28 * std::exp (-inBeat * 3.0) + 0.75 * pattern.crest + 0.004 * (fan.stick % 37);

    // 가장 밝은 색을 1로 맞춰 어느 색이든 같은 세기로 빛난다.
    auto colour = mix (palette.main, palette.second, pattern.second);
    colour = colour * (1.0 / std::max ({ colour.x, colour.y, colour.z }));
    return mix (colour, { 1.0, 0.97, 0.92 }, 0.65 * flash) * (glow * (1.0 + 1.6 * flash));
}

} // namespace hvd
