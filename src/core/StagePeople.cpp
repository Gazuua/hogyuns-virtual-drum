#include "StagePeople.h"

#include <algorithm>

namespace hvd
{

namespace
{

constexpr double pi = 3.14159265358979323846;

using Material = SceneMaterial;
using Look = BodySculpt::Look;

/** 셰이더의 색 표(SceneShaders.cpp의 dyes)와 같은 순서. */
enum Dye { ink = 0, charcoal, ivory, crimson, navy, brownHair, honeyHair, wineHair, cherry, powderBlue, maple, gold };

double clamp01 (double x) noexcept      { return std::clamp (x, 0.0, 1.0); }
double smooth (double x) noexcept       { x = clamp01 (x); return x * x * (3.0 - 2.0 * x); }

/** 놓인 자리를 움직인 자리로. stretch는 뼈의 길이(y축) 방향으로 늘이는 배율. */
Matrix boneMatrix (const Frame& rest, const Frame& posed, double stretch = 1.0) noexcept
{
    const auto column = [&] (Vec3 axis)
    {
        return posed.x * dot (axis, rest.x) + posed.y * (dot (axis, rest.y) * stretch) + posed.z * dot (axis, rest.z);
    };

    const auto x = column ({ 1, 0, 0 }), y = column ({ 0, 1, 0 }), z = column ({ 0, 0, 1 });
    return matrixOf (x, y, z, posed.o - (x * rest.o.x + y * rest.o.y + z * rest.o.z));
}

/** a에서 b로 뻗은 뼈. */
Frame boneFrame (Vec3 a, Vec3 b, Vec3 hint) noexcept    { return makeFrame (a, b - a, hint); }

/** 왼쪽 것은 오른쪽 것을 거울에 비춘 것이다. */
Vec3 mirrored (Vec3 v) noexcept     { return { -v.x, v.y, v.z }; }
Vec3 sided (Vec3 v, int side) noexcept    { return side == DrummerMotion::left ? mirrored (v) : v; }

/** y축 둘레로 돌린다. */
Vec3 turned (Vec3 v, double angle) noexcept
{
    const auto c = std::cos (angle), s = std::sin (angle);
    return { v.x * c + v.z * s, v.y, -v.x * s + v.z * c };
}

/** 몸통의 자세: 돌리고(yaw), 앞으로 숙이고(lean), 옆으로 기울인(tilt) 자리. 앞은 -z. */
Frame torsoFrame (Vec3 origin, double yaw, double lean, double tilt) noexcept
{
    const auto up = turned (normalised (Vec3 { std::sin (tilt), std::cos (tilt) * std::cos (lean), -std::sin (lean) }), yaw);
    return makeFrame (origin, up, turned ({ 1, 0, 0 }, yaw));
}

//==============================================================================
// 서 있는 연주자가 놓인 자세 (키 1.68m, 팔은 옆으로 조금 벌림, 앞은 -z)
constexpr Vec3 pelvisAt { 0, 0.93, 0 }, chestAt { 0, 1.10, 0 }, neckAt { 0, 1.44, 0.005 };
constexpr Vec3 shoulderAt { 0.165, 1.365, 0.0 }, armDirection { 0.62, -0.7846, 0.0 };
constexpr Vec3 hipAt { 0.085, 0.88, 0.0 }, kneeAt { 0.095, 0.48, -0.012 }, ankleAt { 0.10, 0.085, 0.02 };
constexpr double upperArmLength = 0.265, forearmLength = 0.24, thighLength = 0.4003, shinLength = 0.3963;
constexpr Vec3 hairPivot { 0, 1.60, 0.08 };

} // namespace

Vec3 bendJoint (Vec3 start, Vec3 end, double a, double b, Vec3 pole) noexcept
{
    const auto to = end - start;
    const auto size = std::max (1e-6, length (to));
    const auto reach = std::clamp (size, std::abs (a - b) + 1e-6, (a + b) * 0.9995);
    const auto along = to * (1.0 / size);
    const auto base = (a * a - b * b + reach * reach) / (2.0 * reach);
    const auto height = std::sqrt (std::max (0.0, a * a - base * base));
    const auto side = pole - along * dot (pole, along);
    const auto sideSize = length (side);
    return start + along * (base * size / reach) + (sideSize > 1e-6 ? side * (height / sideSize) : Vec3 {});
}

//==============================================================================
BandMember::BandMember (Role roleToPlay) : role (roleToPlay)
{
    switch (role)
    {
        case Role::singer:      place = { 0.10, 0.0, -3.30 };   facing = 0.0;    break;
        case Role::guitarist:   place = { -1.75, 0.0, -2.75 };  facing = -0.35;  break;
        case Role::bassist:     place = { 1.95, 0.0, -2.80 };   facing = 0.35;   break;
    }

    for (const auto side : { 0, 1 })
    {
        const auto at = [side] (Vec3 v) { return sided (v, side); };
        const auto shoulder = at (shoulderAt), direction = at (armDirection);
        const auto elbow = shoulder + direction * upperArmLength, wrist = elbow + direction * forearmLength;
        const auto arm = side == 0 ? leftUpperArm : rightUpperArm;
        const auto leg = side == 0 ? leftThigh : rightThigh;
        const Vec3 front { 0, 0, -1 };

        rest[static_cast<std::size_t> (arm)] = boneFrame (shoulder, elbow, front);
        rest[static_cast<std::size_t> (arm + 1)] = boneFrame (elbow, wrist, front);
        rest[static_cast<std::size_t> (arm + 2)] = boneFrame (wrist, wrist + direction, front);
        rest[static_cast<std::size_t> (leg)] = boneFrame (at (hipAt), at (kneeAt), front);
        rest[static_cast<std::size_t> (leg + 1)] = boneFrame (at (kneeAt), at (ankleAt), front);
        rest[static_cast<std::size_t> (leg + 2)] = { at (ankleAt), { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    }

    const auto upright = [] (Vec3 origin) { return Frame { origin, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }; };
    rest[pelvis] = upright (pelvisAt);
    rest[chest] = upright (chestAt);
    rest[head] = upright (neckAt);
    rest[hairTail] = upright (hairPivot);
    rest[instrument] = upright (chestAt);

    sculpt();
}

void BandMember::sculpt()
{
    const auto singer = role == Role::singer, guitarist = role == Role::guitarist;
    const auto hair = singer ? honeyHair : guitarist ? brownHair : wineHair;
    const auto top = singer ? crimson : guitarist ? ivory : navy;

    const auto skin = [] (int bone, double blend = 0.02) { return Look { bone, Material::skin, 0, blend }; };
    const auto cloth = [] (int bone, int dye, double blend = 0.03) { return Look { bone, Material::cloth, dye, blend }; };
    const auto lock = [hair] (int bone, double blend = 0.025) { return Look { bone, Material::hair, hair, blend }; };

    // 1. 몸과 옷
    BodySculpt body;
    body.limb ({ -0.065, 0.915, 0 }, { 0.065, 0.915, 0 }, 0.108, 0.108, cloth (pelvis, singer ? ink : charcoal), { 0, 0, 1 }, 0.92);
    body.limb ({ 0, 0.99, 0 }, { 0, 1.12, 0 }, 0.118, 0.122, cloth (chest, top, 0.05), { 0, 0, 1 }, 0.80);
    body.limb ({ -0.055, 1.235, 0 }, { 0.055, 1.235, 0 }, 0.118, 0.118, cloth (chest, top, 0.06), { 0, 0, 1 }, 0.84);
    body.limb ({ -0.125, 1.352, 0.004 }, { 0.125, 1.352, 0.004 }, 0.058, 0.058, cloth (chest, top, 0.06));
    body.limb ({ 0, 1.36, 0.008 }, { 0, 1.50, 0 }, 0.054, 0.046, skin (head, 0.03));

    for (const auto side : { 0, 1 })
    {
        const auto at = [side] (Vec3 v) { return sided (v, side); };
        const auto arm = side == 0 ? static_cast<int> (leftUpperArm) : static_cast<int> (rightUpperArm);
        const auto leg = side == 0 ? static_cast<int> (leftThigh) : static_cast<int> (rightThigh);
        const auto shoulder = at (shoulderAt), direction = at (armDirection);
        const auto elbow = shoulder + direction * upperArmLength, wrist = elbow + direction * forearmLength;
        const auto longSleeve = ! guitarist;

        // 팔. 기타는 소매를 걷었다.
        body.limb (shoulder, elbow, 0.054, 0.045, cloth (arm, top, 0.04));
        body.limb (elbow, longSleeve ? wrist : elbow + direction * 0.05, 0.044, longSleeve ? 0.034 : 0.043, cloth (arm + 1, top, 0.02));

        if (! longSleeve)
            body.limb (elbow, wrist, 0.036, 0.024, skin (arm + 1, 0.0));

        body.limb (wrist, wrist + direction * 0.055, 0.025, 0.030, skin (arm + 2, 0.01), at ({ 0, 0, 1 }), 0.72);
        body.limb (wrist + direction * 0.055, wrist + direction * 0.095, 0.029, 0.022, skin (arm + 2, 0.015), at ({ 0, 0, 1 }), 0.72);
        body.limb (wrist + direction * 0.03, wrist + direction * 0.06 + Vec3 { 0, 0, -0.03 }, 0.012, 0.010, skin (arm + 2, 0.01));

        // 다리: 보컬은 무릎까지 오는 부츠, 다른 둘은 바지
        const auto hip = at (hipAt), knee = at (kneeAt), ankle = at (ankleAt);

        if (singer)
        {
            body.limb (hip, knee, 0.078, 0.050, cloth (leg, ink, 0.03));
            body.limb (knee, ankle, 0.052, 0.045, cloth (leg + 1, ink, 0.01));
            body.limb (knee + Vec3 { 0, -0.02, 0 }, mix (knee, ankle, 0.35), 0.060, 0.062, cloth (leg + 1, charcoal, 0.01));
        }
        else
        {
            body.limb (hip, knee, 0.086, 0.060, cloth (leg, charcoal, 0.03));
            body.limb (knee, ankle, 0.058, 0.048, cloth (leg + 1, charcoal, 0.02));
        }

        body.limb (ankle + Vec3 { 0, -0.03, 0.025 }, at ({ 0.115, 0.045, -0.13 }), 0.046, 0.040, cloth (leg + 2, ink, 0.02), { 0, 1, 0 }, 0.9);
        body.slab ({ at ({ 0.108, 0.014, -0.05 }), { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, { 0.09, 0.028, 0.27 }, 0.013, cloth (leg + 2, ink, 0.004));
    }

    if (singer)
    {
        // 치마와 허리띠
        body.flare ({ 0, 1.02, 0 }, { 0, 0.60, 0.005 }, 0.120, 0.235, 0.88, cloth (pelvis, ink, 0.01));
        body.limb ({ -0.05, 1.025, 0 }, { 0.05, 1.025, 0 }, 0.113, 0.113, cloth (pelvis, gold, 0.0), { 0, 0, 1 }, 0.86);
        body.limb ({ -0.05, 1.05, 0 }, { 0.05, 1.05, 0 }, 0.117, 0.117, cloth (chest, top, 0.0), { 0, 0, 1 }, 0.86);
    }
    else
    {
        // 기타 끈: 왼쪽 어깨에서 등을 가로질러 오른쪽 허리로
        const std::array<Vec3, 7> strap { { { -0.115, 1.25, -0.125 }, { -0.105, 1.415, -0.03 }, { -0.075, 1.415, 0.055 }, { 0.01, 1.29, 0.115 },
                                            { 0.09, 1.13, 0.112 }, { 0.145, 1.03, 0.03 }, { 0.12, 0.98, -0.115 } } };

        for (std::size_t i = 0; i + 1 < strap.size(); ++i)
        {
            const auto middle = (strap[i] + strap[i + 1]) * 0.5;
            body.limb (strap[i], strap[i + 1], 0.030, 0.030, cloth (chest, guitarist ? ink : gold, 0.0), normalised (Vec3 { middle.x * 0.4, 0.15, middle.z }), 0.35);
        }
    }

    // 머리
    const Frame upright { { 0, 1.575, -0.008 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    body.ellipsoid (upright, { 0.074, 0.104, 0.090 }, skin (head));
    body.ellipsoid ({ { 0, 1.515, -0.040 }, upright.x, upright.y, upright.z }, { 0.050, 0.046, 0.054 }, skin (head, 0.03));
    body.limb ({ 0, 1.568, -0.096 }, { 0, 1.545, -0.108 }, 0.009, 0.012, skin (head, 0.015));

    // 머리카락: 뒤통수를 덮는 덩어리, 앞머리와 옆머리, 그리고 역할마다 다른 뒷머리
    body.ellipsoid ({ { 0, 1.603, 0.020 }, upright.x, upright.y, upright.z }, { 0.093, 0.101, 0.103 }, lock (head, 0.0));

    for (const auto x : { -0.055, -0.02, 0.018, 0.05 })
        body.limb ({ x * 0.7, 1.690, -0.035 }, { x * 1.25, 1.612, -0.098 }, 0.030, 0.012, lock (head));

    for (const auto side : { -1.0, 1.0 })
        body.limb ({ side * 0.076, 1.64, -0.03 }, { side * 0.088, singer ? 1.40 : 1.51, -0.045 }, 0.028, 0.010, lock (head));

    if (singer)
    {
        // 등까지 오는 긴 머리
        for (int i = 0; i < 9; ++i)
        {
            const auto x = (i - 4) / 4.0;
            const auto end = 1.09 + 0.05 * ((i * 5) % 3) + 0.05 * x * x;
            body.limb ({ x * 0.066, 1.61, 0.075 - 0.030 * x * x }, { x * 0.118, 1.36, 0.105 - 0.030 * x * x }, 0.040, 0.034, lock (hairTail));
            body.limb ({ x * 0.118, 1.36, 0.105 - 0.030 * x * x }, { x * 0.135, end, 0.128 - 0.028 * x * x }, 0.034, 0.010, lock (hairTail));
        }
    }
    else if (guitarist)
    {
        // 뒷목을 덮는 덥수룩한 머리
        for (int i = 0; i < 7; ++i)
        {
            const auto x = (i - 3) / 3.0;
            body.limb ({ x * 0.070, 1.62, 0.085 - 0.045 * x * x }, { x * 0.102, 1.445 + 0.025 * ((i * 3) % 4), 0.098 - 0.050 * x * x }, 0.040, 0.011, lock (head));
        }

        for (const auto x : { -0.05, 0.01, 0.055 })
            body.limb ({ x * 0.6, 1.69, 0.03 }, { x * 1.5, 1.722, 0.075 }, 0.026, 0.008, lock (head));
    }
    else
    {
        // 묶은 머리
        body.limb ({ 0, 1.655, 0.095 }, { 0, 1.665, 0.130 }, 0.026, 0.024, Look { hairTail, Material::cloth, gold, 0.01 });
        body.limb ({ 0, 1.665, 0.135 }, { 0.005, 1.55, 0.185 }, 0.034, 0.040, lock (hairTail, 0.01));
        body.limb ({ 0.005, 1.55, 0.185 }, { -0.005, 1.34, 0.165 }, 0.040, 0.012, lock (hairTail));
    }

    mesh = body.build (0.0130);

    // 2. 든 것
    BodySculpt held;

    if (singer)
    {
        // 마이크는 오른손에
        const auto shoulder = shoulderAt;
        const auto hand = shoulder + armDirection * (upperArmLength + forearmLength + 0.05) + Vec3 { 0, 0, -0.026 };
        const Vec3 up { 0.7846, 0.62, 0.0 };
        held.limb (hand - up * 0.10, hand + up * 0.07, 0.011, 0.015, { rightHand, Material::black, 0, 0.004 });
        held.ellipsoid (makeFrame (hand + up * 0.095, up), { 0.024, 0.030, 0.024 }, { rightHand, Material::chrome, 0, 0.004 });
        mesh.append (held.build (0.005));
        return;
    }

    // 기타와 베이스. 몸 앞에서 넥이 왼쪽 위로 향한다.
    const auto bass = role == Role::bassist;
    const auto along = normalised (Vec3 { -0.93, 0.36, -0.10 }), out = normalised (Vec3 { -0.08, 0.06, -1.0 });
    const auto across = normalised (cross (out, along));
    const Vec3 centre { 0.10, 1.00, -0.185 };
    const auto at = [&] (double u, double v, double w) { return centre + along * u + across * v + out * w; };
    const auto paint = bass ? powderBlue : cherry;
    const auto wood = [&] (double u0, double v0, double r0, double u1, double v1, double r1, double blend)
    {
        held.plate (at (u0, v0, 0), at (u1, v1, 0), r0, r1, out, 0.046, 0.012, { instrument, Material::paint, paint, blend });
    };

    wood (-0.12, 0.0, 0.158, -0.09, 0.0, 0.155, 0.0);
    wood (0.10, 0.0, 0.122, 0.12, 0.0, 0.118, 0.10);
    wood (0.15, 0.080, 0.042, bass ? 0.30 : 0.25, 0.112, 0.024, 0.05);
    wood (0.15, -0.080, 0.042, 0.23, -0.108, 0.024, 0.05);

    const auto neck = bass ? 0.86 : 0.66;
    held.slab ({ at (0.16 + neck * 0.5, 0, 0.012), along, across, out }, { neck, bass ? 0.048 : 0.052, 0.024 }, 0.010, { instrument, Material::paint, maple, 0.0 });
    held.slab ({ at (0.16 + neck + 0.065, 0.012, 0.006), along, across, out }, { 0.19, 0.080, 0.018 }, 0.008, { instrument, Material::paint, maple, 0.01 });

    for (int i = 0; i < (bass ? 4 : 6); ++i)
        held.limb (at (0.16 + neck + 0.02 + 0.024 * i * (bass ? 1.6 : 1.0), 0.05, 0.006), at (0.16 + neck + 0.02 + 0.024 * i * (bass ? 1.6 : 1.0), 0.078, 0.006),
                   0.006, 0.008, { instrument, Material::chrome, 0, 0.0 });

    mesh.append (held.build (0.0085));
}

BonePose BandMember::poseAt (double beat, double energy) const
{
    const auto singer = role == Role::singer, guitarist = role == Role::guitarist;
    const auto wave = [beat] (double beatsPerTurn, double phase = 0.0) { return std::sin (2.0 * pi * (beat / beatsPerTurn + phase)); };

    // 1. 몸통: 박마다 무릎을 굽히고, 두 박에 한 번 좌우로 흔든다. 역할마다 박을 타는 때가 조금 다르다.
    const auto own = singer ? 0.0 : guitarist ? 0.06 : -0.05;
    const auto down = std::pow (0.5 + 0.5 * std::cos (2.0 * pi * (beat + own)), 1.6);       // 박에 맞춰 내려간다
    const auto amount = 0.45 + 0.75 * energy;
    const auto sway = wave (4.0, own) * amount;
    const auto stroll = wave (32.0, singer ? 0.1 : guitarist ? 0.4 : 0.75);                 // 몇 마디에 걸쳐 조금씩 옮겨 선다

    const auto yaw = facing + 0.16 * sway + 0.22 * stroll;
    const auto standing = place + Vec3 { 0.16 * stroll + 0.018 * sway, 0, 0.05 * wave (24.0, 0.3) };
    const auto drop = 0.030 + 0.050 * amount * down;
    const auto side = turned ({ 1, 0, 0 }, yaw), front = turned ({ 0, 0, -1 }, yaw);

    std::array<Frame, numBones> posed;
    const auto set = [&posed] (int bone, const Frame& f) { posed[static_cast<std::size_t> (bone)] = f; };

    const auto pelvisPlace = standing + Vec3 { 0, pelvisAt.y - drop, 0 } + side * (0.035 * sway);
    posed[pelvis] = torsoFrame (pelvisPlace, yaw, 0.04 + 0.05 * down * amount, -0.05 * sway);

    const auto bow = (singer ? 0.02 : 0.10) + (guitarist ? 0.16 : 0.09) * down * amount;
    posed[chest] = torsoFrame (posed[pelvis].at (0, chestAt.y - pelvisAt.y, 0), yaw - 0.10 * sway, bow, 0.05 * sway);

    // 고개: 박마다 끄덕인다. 기타는 몰아치는 곳에서 크게 흔든다.
    const auto nod = (guitarist ? 0.12 + 0.55 * energy * energy : 0.08 + 0.22 * energy) * down;
    posed[head] = torsoFrame (posed[chest].at (0, neckAt.y - chestAt.y, neckAt.z), yaw - 0.05 * sway + 0.12 * wave (16.0, own), bow * 0.4 + nod + (singer ? -0.05 : 0.10), 0.08 * sway);

    // 늘어뜨린 머리는 조금 늦게 따라 흔들린다.
    const auto late = std::pow (0.5 + 0.5 * std::cos (2.0 * pi * (beat + own - 0.22)), 1.6);
    posed[hairTail] = torsoFrame (posed[head].at (0, hairPivot.y - neckAt.y, hairPivot.z - neckAt.z), yaw - 0.05 * sway,
                                  bow * 0.5 - 0.22 * (late - 0.4) * amount, 0.13 * wave (4.0, own - 0.08) * amount);
    posed[instrument] = posed[chest];
    posed[instrument].o = posed[chest].o + posed[pelvis].x * (0.010 * wave (2.0, own));

    // 2. 다리: 발은 벌리고 선 자리에 있고, 신이 나면 번갈아 뗀다.
    for (const auto leg : { 0, 1 })
    {
        const auto sign = leg == 0 ? -1.0 : 1.0;
        const auto step = std::max (0.0, wave (2.0, leg == 0 ? 0.0 : 0.5)) * smooth ((energy - 0.35) / 0.4) * (singer ? 0.075 : 0.045);
        const auto stance = singer ? 0.115 : 0.175;
        const auto ankle = standing + side * (sign * stance) + front * (leg == 0 ? 0.05 : -0.05) + Vec3 { 0, ankleAt.y + step, 0 };
        const auto hip = posed[pelvis].at (sign * hipAt.x, hipAt.y - pelvisAt.y, 0);
        const auto knee = bendJoint (hip, ankle, thighLength, shinLength, front + side * (sign * 0.35));
        const auto first = leg == 0 ? static_cast<int> (leftThigh) : static_cast<int> (rightThigh);

        set (first, boneFrame (hip, knee, front));
        set (first + 1, boneFrame (knee, ankle, front));

        const auto toes = turned ({ 0, 0, 1 }, yaw - sign * 0.30);
        set (first + 2, makeFrame (ankle, Vec3 { 0, 1, 0 } + toes * (step * 2.5), turned ({ 1, 0, 0 }, yaw - sign * 0.30)));
    }

    // 3. 팔
    const auto reachTo = [&] (int first, double sign, Vec3 hand, Vec3 pole, Vec3 fingers)
    {
        const auto shoulder = posed[chest].at (sign * shoulderAt.x, shoulderAt.y - chestAt.y, 0);
        const auto elbow = bendJoint (shoulder, hand, upperArmLength, forearmLength, pole);
        set (first, boneFrame (shoulder, elbow, front));
        set (first + 1, boneFrame (elbow, hand, front));
        set (first + 2, boneFrame (hand, hand + (length (fingers) > 0.0 ? fingers : hand - elbow), front));
    };

    const auto& c = posed[chest];

    if (singer)
    {
        // 오른손은 마이크를 입에, 왼손은 잔잔하면 내려 두고 신이 나면 들어 흔든다.
        const auto mouth = posed[head].at (0.045, 1.500 - neckAt.y, -0.165);
        reachTo (rightUpperArm, 1.0, mouth + c.x * 0.045 - c.y * 0.05, c.x * 0.8 - c.y, normalised (c.x * -0.55 + c.y * 0.62 - c.z * 0.35));

        const auto raise = smooth ((energy + 0.25 * wave (16.0, 0.6) - 0.45) / 0.25);
        const auto low = c.at (-0.33, 0.93 - chestAt.y + 0.05 * wave (4.0), -0.10);
        const auto high = c.at (-0.30 + 0.16 * wave (2.0), 1.74 - chestAt.y - 0.03 * down, -0.12);
        reachTo (leftUpperArm, -1.0, mix (low, high, raise), c.x * -1.0 + c.y * (0.2 * raise) + c.z * 0.4, {});
    }
    else
    {
        // 왼손은 넥 위를 오가고, 오른손은 줄을 친다 (기타는 8분음표로 크게, 베이스는 작게).
        const auto along = normalised (Vec3 { -0.93, 0.36, -0.10 }), out = normalised (Vec3 { -0.08, 0.06, -1.0 });
        const auto across = normalised (cross (out, along));
        const auto& g = posed[instrument];
        const auto onGuitar = [&] (double u, double v, double w)
        {
            const auto p = Vec3 { 0.10, 1.00, -0.185 } + along * u + across * v + out * w - chestAt;
            return g.at (p.x, p.y, p.z);
        };

        const auto bar = std::floor (beat / 2.0);
        const auto from = 0.5 + 0.5 * std::sin (bar * 2.3), to = 0.5 + 0.5 * std::sin ((bar + 1.0) * 2.3);
        const auto fret = (guitarist ? 0.42 : 0.52) + 0.20 * (from + (to - from) * smooth ((beat / 2.0 - bar - 0.86) / 0.14));
        const auto strum = std::cos (2.0 * pi * 2.0 * beat) * (guitarist ? 0.030 + 0.045 * energy : 0.012);

        reachTo (leftUpperArm, -1.0, onGuitar (fret, -0.045, -0.035), c.x * -0.6 - c.y + c.z * 0.3, normalised (g.y * 0.8 - g.z * 0.6));
        reachTo (rightUpperArm, 1.0, onGuitar (-0.075, 0.075 + strum, 0.050), c.x * 1.0 + c.z * 0.9 - c.y * 0.2, normalised (g.x * -0.75 - g.y * 0.65));
    }

    BonePose result (numBones);

    for (std::size_t i = 0; i < result.size(); ++i)
        result[i] = boneMatrix (rest[i], posed[i]);

    return result;
}

//==============================================================================
namespace
{

// 드러머의 팔이 놓인 자세: 어깨에서 -z로 곧게 뻗는다. 손은 스틱을 쥔 자리가 원점이고 +z가 스틱의 손잡이 끝 쪽이다.
constexpr double drummerForearm = 0.275, drummerUpperArm = 0.30;
constexpr Vec3 wristInHand { -0.018, 0.040, 0.088 };

// 다리가 놓인 자세: 엉덩이에서 아래로 곧게, 발은 앞(-z)으로. 발의 원점은 발목이다.
constexpr double drummerThigh = 0.43, drummerShin = 0.41;
constexpr Vec3 ballOfFoot { 0.0, -0.095, -0.115 };      // 발목에서 본, 페달을 밟는 자리 (신발 바닥)

SkinnedMesh sculptArm()
{
    const Look skin { 1, Material::skin, 0, 0.02 }, sleeve { 0, Material::cloth, ink, 0.02 };
    const auto elbow = -drummerUpperArm, wrist = elbow - drummerForearm;

    BodySculpt arm;
    arm.limb ({ 0, 0, 0 }, { 0, 0, elbow }, 0.043, 0.039, { 0, Material::skin, 0, 0.02 });
    arm.limb ({ 0, 0, 0.02 }, { 0, 0, elbow * 0.50 }, 0.053, 0.055, sleeve);

    // 아래팔: 팔꿈치 쪽이 두툼하고 손목은 납작하다.
    arm.limb ({ 0, 0.002, elbow }, { 0, 0.004, elbow - 0.09 }, 0.041, 0.043, skin, { 0, 1, 0 }, 0.94);
    arm.limb ({ 0, 0.004, elbow - 0.09 }, { 0, 0, wrist }, 0.043, 0.027, skin, { 0, 1, 0 }, 0.84);
    arm.limb ({ 0, 0, wrist + 0.055 }, { 0, 0, wrist + 0.022 }, 0.033, 0.0315, { 1, Material::cloth, crimson, 0.0 }, { 0, 1, 0 }, 0.86);
    auto mesh = arm.build (0.0080);

    // 오른손: 손등이 위, 스틱을 감아쥔 손가락 넷과 스틱을 누르는 엄지
    const Look hand { 2, Material::skin, 0, 0.012 }, finger { 2, Material::skin, 0, 0.004 };
    const auto turn = 0.44;     // 스틱과 손이 이루는 각도
    const Vec3 forward { std::sin (turn), 0, -std::cos (turn) }, across { std::cos (turn), 0, std::sin (turn) }, up { 0, 1, 0 };
    const Vec3 palm { 0.010, 0.029, 0.024 };

    BodySculpt grip;
    grip.limb (palm - forward * 0.028 - across * 0.012, palm + forward * 0.030 - across * 0.014, 0.026, 0.024, hand, up, 0.62);
    grip.limb (palm - forward * 0.026 + across * 0.012, palm + forward * 0.024 + across * 0.017, 0.025, 0.021, hand, up, 0.62);
    grip.limb (wristInHand, palm - forward * 0.028, 0.0265, 0.027, hand, up, 0.80);

    for (int i = 0; i < 4; ++i)
    {
        const auto r = i == 3 ? 0.0072 : 0.0085;
        const auto knuckle = palm + forward * (i == 0 ? 0.040 : i == 1 ? 0.043 : i == 2 ? 0.038 : 0.029) + across * (-0.031 + 0.0195 * i) + up * 0.003;
        const auto bend1 = knuckle + forward * 0.025 - up * 0.019;
        const auto bend2 = bend1 - forward * 0.009 - up * 0.024;
        const auto tip = bend2 - forward * (i == 0 ? 0.020 : 0.028) + up * 0.001;
        grip.limb (knuckle - forward * 0.012, bend1, r * 1.15, r * 1.05, finger);
        grip.limb (bend1, bend2, r * 1.05, r, finger);
        grip.limb (bend2, tip, r, r * 0.85, finger);
    }

    grip.limb (palm - forward * 0.018 - across * 0.026 - up * 0.004, { -0.020, 0.008, -0.002 }, 0.016, 0.0115, hand);
    grip.limb ({ -0.020, 0.008, -0.002 }, { -0.0145, 0.001, -0.034 }, 0.0115, 0.0085, hand);
    mesh.append (grip.build (0.0036));
    return mesh;
}

SkinnedMesh sculptLeg()
{
    const Vec3 knee { 0, -drummerThigh, 0 }, ankle { 0, -drummerThigh - drummerShin, 0 };
    const Look jeans { 0, Material::cloth, navy, 0.03 }, shin { 1, Material::cloth, navy, 0.03 };

    BodySculpt leg;
    leg.limb ({ 0, 0, 0 }, knee, 0.112, 0.070, jeans);
    leg.limb (knee, mix (knee, ankle, 0.4), 0.067, 0.061, shin);
    leg.limb (mix (knee, ankle, 0.4), ankle + Vec3 { 0, 0.03, 0 }, 0.061, 0.054, shin);
    auto mesh = leg.build (0.0130);

    // 신발: 검은 천에 흰 고무 밑창과 앞코, 흰 끈
    const auto at = [ankle] (double x, double y, double z) { return ankle + Vec3 { x, y, z }; };
    const Look canvas { 2, Material::cloth, ink, 0.02 }, rubber { 2, Material::cloth, ivory, 0.006 };

    BodySculpt shoe;
    shoe.limb (at (0, 0.03, 0.005), at (0, -0.045, 0.012), 0.043, 0.041, canvas);
    shoe.limb (at (0, -0.048, 0.012), at (0.004, -0.062, -0.135), 0.039, 0.031, canvas);
    shoe.plate (at (0, -0.083, 0.018), at (0.006, -0.083, -0.150), 0.040, 0.045, { 0, 1, 0 }, 0.024, 0.008, rubber);
    shoe.ellipsoid ({ at (0.006, -0.068, -0.163), { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, { 0.038, 0.020, 0.031 }, rubber);

    for (int i = 0; i < 5; ++i)
        shoe.limb (at (-0.019, -0.010 - 0.0085 * i, -0.036 - 0.019 * i), at (0.021, -0.010 - 0.0085 * i, -0.036 - 0.019 * i), 0.0045, 0.0045, { 2, Material::cloth, ivory, 0.0 });

    mesh.append (shoe.build (0.0062));
    return mesh;
}

SkinnedMesh mirroredMesh (SkinnedMesh mesh)
{
    for (std::size_t i = 0; i < mesh.data.size(); i += SkinnedMesh::floatsPerVertex)
        for (const auto k : { 0u, 3u, 6u, 9u })
            mesh.data[i + k] = -mesh.data[i + k];

    return mesh;
}

} // namespace

DrummerBody::DrummerBody()
{
    const Vec3 up { 0, 1, 0 }, front { 0, 0, -1 };
    armRest[1] = { boneFrame ({ 0, 0, 0 }, { 0, 0, -drummerUpperArm }, up),
                   boneFrame ({ 0, 0, -drummerUpperArm }, { 0, 0, -drummerUpperArm - drummerForearm }, up),
                   Frame { { 0, 0, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };
    legRest[1] = { boneFrame ({ 0, 0, 0 }, { 0, -drummerThigh, 0 }, front),
                   boneFrame ({ 0, -drummerThigh, 0 }, { 0, -drummerThigh - drummerShin, 0 }, front),
                   Frame { { 0, -drummerThigh - drummerShin, 0 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } } };

    arms[1] = sculptArm();
    legs[1] = sculptLeg();
    arms[0] = mirroredMesh (arms[1]);
    legs[0] = mirroredMesh (legs[1]);

    // 놓인 자세의 뼈는 모두 거울면 위에 있어 왼쪽도 같다.
    armRest[0] = armRest[1];
    legRest[0] = legRest[1];
}

double DrummerBody::leftFootOnKick (const DrummerMotion& motion, double seconds) noexcept
{
    // 왼발로 킥을 밟기 조금 전에 옮겨 가 있고, 한동안 안 밟으면 하이햇으로 돌아온다.
    constexpr auto before = 0.75, stay = 1.3, moving = 0.35;
    auto on = 0.0;

    for (const auto& step : motion.getSteps (DrummerMotion::left))
    {
        const auto t = seconds - step.seconds;

        if (t < -before)
            break;

        if (t < stay + moving)
            on = std::max (on, t < 0.0 ? smooth ((t + before) / moving) : 1.0 - smooth ((t - stay) / moving));
    }

    return on;
}

DrummerBody::Pose DrummerBody::poseAt (const DrummerMotion& motion, const DrumScene& scene, const DrummerMotion::Pose& drums, double seconds) const
{
    Pose pose;

    // 1. 팔. 팔꿈치는 진짜 어깨에서 꺾어 정한다. 카메라가 실제 눈보다 조금 뒤에 있어서, 그릴 때는 어깨를 화면 밖에 두고
    //    위팔이 거기까지 닿게 늘인다.
    for (std::size_t side = 0; side < 2; ++side)
    {
        const auto sign = side == DrummerMotion::left ? -1.0 : 1.0;
        const auto& stick = drums.sticks[side];
        const auto along = Vec3 { stick[4], stick[5], stick[6] };           // 팁에서 손잡이 쪽
        const auto grip = transform (stick, { 0, 0.30, 0 });

        // 손등은 위를 보되 엄지 쪽으로 조금 돌아가 있다. 스틱을 젖히면 손도 함께 젖혀진다.
        const Vec3 level { stick[0], stick[1], stick[2] };                  // 드러머의 오른쪽
        const auto up = normalised (cross (along, level));
        const auto roll = 0.30 * sign;
        Frame hand;
        const auto pivot = drums.pivots[side];
        hand.o = grip;
        hand.z = along * std::cos (pivot) + up * std::sin (pivot);
        const auto top = up * std::cos (pivot) - along * std::sin (pivot);
        hand.y = normalised (top * std::cos (roll) + level * std::sin (roll));
        hand.x = cross (hand.y, hand.z);

        const auto wristLocal = sided (wristInHand, static_cast<int> (side));
        const auto wrist = hand.at (wristLocal.x, wristLocal.y, wristLocal.z);

        // 멀리 뻗을 때는 몸이 따라가 팔이 다 펴지지 않는다. 팔꿈치는 바깥과 아래로 꺾인다.
        const auto rest = DrummerMotion::restingShoulder (static_cast<DrummerMotion::Side> (side));
        const auto toWrist = wrist - drums.shoulders[side];
        const auto distance = length (toWrist);
        constexpr auto reach = 0.52, give = 0.06;                           // 이만큼 뻗으면 몸이 나가기 시작한다
        const auto beyond = distance > reach ? (distance - reach) * smooth ((distance - reach) / give) : 0.0;
        const auto joint = drums.shoulders[side] + toWrist * (beyond / distance);
        const auto elbow = bendJoint (joint, wrist, drummerUpperArm, drummerForearm, { sign * 0.80, -0.70, 0.25 });
        const auto shoulder = Vec3 { sign * 0.40, 1.00, 1.00 } + (drums.shoulders[side] - rest) * 0.6;

        const auto upper = boneFrame (shoulder, elbow, { 0, 1, 0 });
        const auto fore = boneFrame (elbow, wrist, hand.y);
        pose.arms[side] = { boneMatrix (armRest[side][0], upper, length (elbow - shoulder) / drummerUpperArm), boneMatrix (armRest[side][1], fore),
                            boneMatrix (armRest[side][2], hand) };
    }

    // 2. 다리. 발은 발판 위에 놓여 함께 움직인다.
    const auto footOn = [&] (ScenePart board, double heel, double reach, double outward)
    {
        const auto& part = scene.getPart (board);
        const auto& matrix = drums.parts[static_cast<std::size_t> (board)];

        // 발판의 뒤꿈치 쪽 끝이 회전축이다. 앞쪽 끝의 방향은 축과 위에서 정해진다.
        const auto towards = normalised (cross (part.axis, { 0, 1, 0 }));
        const auto forward = towards.z < 0.0 ? towards : towards * -1.0;
        constexpr auto rise = 0.33;                                          // 들린 발판의 기울기
        const auto restBall = part.pivot + forward * reach + Vec3 { 0, reach * rise + 0.008, 0 };
        const auto restHeel = part.pivot + Vec3 { 0, 0.008, 0 };
        const auto ball = transform (matrix, restBall), hinge = transform (matrix, restHeel);

        // 뒤꿈치를 조금 들고 앞꿈치로 밟는다. 뒤꿈치가 들리면 무릎까지 함께 올라간다.
        const auto slope = normalised (ball - hinge);
        const auto lift = 0.17 + 0.50 * heel;
        const auto toe = normalised (slope - Vec3 { 0, lift, 0 });

        Frame foot;
        foot.z = turned (toe * -1.0, outward);
        foot.x = normalised (cross ({ 0, 1, 0 }, foot.z));
        foot.y = cross (foot.z, foot.x);
        foot.o = ball - foot.direction (ballOfFoot.x, ballOfFoot.y, ballOfFoot.z);
        return foot;
    };

    const auto onHat = footOn (ScenePart::hihatBoard, drums.heels[0], 0.185, 0.16);
    const auto onKick = footOn (ScenePart::leftBoard, drums.heels[0], 0.185, 0.10);
    const auto moved = leftFootOnKick (motion, seconds);

    std::array<Frame, 2> feet;
    feet[0].o = mix (onHat.o, onKick.o, moved) + Vec3 { 0, 0.07 * std::sin (pi * moved), 0 };
    feet[0].z = normalised (mix (onHat.z, onKick.z, moved));
    feet[0].x = normalised (cross ({ 0, 1, 0 }, feet[0].z));
    feet[0].y = cross (feet[0].z, feet[0].x);
    feet[1] = footOn (ScenePart::rightBoard, drums.heels[1], 0.185, -0.12);

    for (std::size_t side = 0; side < 2; ++side)
    {
        const auto sign = side == DrummerMotion::left ? -1.0 : 1.0;
        const auto ankle = feet[side].o;

        // 무릎은 스네어와 페달을 가리지 않게 바깥으로 벌린다. 엉덩이는 카메라 아래에 있다.
        const auto knee = ankle + normalised (Vec3 { side == DrummerMotion::left ? -0.12 : 0.42, 0.84, 0.42 }) * drummerShin;
        const Vec3 hip { side == DrummerMotion::left ? -0.20 : 0.34, 0.54, 1.02 };

        pose.legs[side] = { boneMatrix (legRest[side][0], boneFrame (hip, knee, { 0, 1, 0 }), length (knee - hip) / drummerThigh),
                            boneMatrix (legRest[side][1], boneFrame (knee, ankle, { 0, 0, -1 })), boneMatrix (legRest[side][2], feet[side]) };
    }

    return pose;
}

//==============================================================================
CrowdMeshes::CrowdMeshes()
{
    const Look skin { 0, Material::skin, 0, 0.02 }, cloth { 0, Material::cloth, 0, 0.05 }, hair { 0, Material::hair, brownHair, 0.02 };
    const Frame upright { {}, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } };
    const auto at = [&upright] (Vec3 o) { auto f = upright; f.o = o; return f; };

    for (std::size_t i = 0; i < numShapes; ++i)
    {
        BodySculpt body;
        body.limb ({ -0.13, -0.015, 0 }, { 0.13, -0.015, 0 }, 0.062, 0.062, cloth);
        body.limb ({ -0.05, -0.16, 0 }, { 0.05, -0.16, 0 }, 0.125, 0.125, cloth, { 0, 0, 1 }, 0.8);
        body.limb ({ 0, -0.20, 0 }, { 0, -0.42, 0 }, 0.135, 0.145, cloth, { 0, 0, 1 }, 0.8);
        body.limb ({ 0, 0.0, 0 }, { 0, 0.13, 0 }, 0.05, 0.047, skin);
        body.ellipsoid (at ({ 0, 0.205, 0.006 }), { 0.076, 0.104, 0.088 }, skin);
        body.ellipsoid (at ({ 0, 0.235, -0.018 }), { 0.092, 0.098, 0.096 }, hair);

        if (i == 1)
            for (const auto x : { -0.075, 0.075 })
                body.limb ({ x, 0.24, -0.02 }, { x * 1.25, -0.02, 0.0 }, 0.042, 0.028, hair);

        if (i == 2)
            body.limb ({ 0, 0.27, -0.10 }, { 0, 0.12, -0.15 }, 0.040, 0.025, hair);

        figures[i] = body.build (0.042);
        figures[i + numShapes] = body.build (0.064);
    }

    BodySculpt raised;
    raised.limb ({ 0, 0, 0 }, { 0.03, 0.25, 0.0 }, 0.048, 0.040, cloth);
    raised.limb ({ 0.03, 0.25, 0.0 }, { 0.0, 0.47, 0.03 }, 0.034, 0.025, skin);
    raised.limb ({ 0.0, 0.47, 0.03 }, { 0.0, 0.53, 0.035 }, 0.034, 0.030, skin);
    arm = raised.build (0.032);

    BodySculpt light;
    light.limb ({ 0.0, 0.565, 0.040 }, { -0.01, 0.80, 0.070 }, 0.017, 0.016, { 0, Material::lamp, 0, 0.0 });
    stick = light.build (0.019);

    BodySculpt bulb;
    bulb.ellipsoid (upright, { 0.075, 0.075, 0.075 }, { 0, Material::lamp, 0, 0.0 });
    lamp = bulb.build (0.030);
}

} // namespace hvd
