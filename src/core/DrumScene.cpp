#include "DrumScene.h"

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <utility>

namespace hvd
{

namespace
{

using Material = SceneMaterial;

constexpr double pi = 3.14159265358979323846;
constexpr double turn = 2.0 * pi;

struct ProfilePoint { double radius, height; };
using Profile = std::vector<ProfilePoint>;

//==============================================================================
/** 돌려 만든 면, 막대, 상자를 메시에 보탠다. */
class MeshWriter
{
public:
    explicit MeshWriter (SceneMesh& target) : mesh (target) {}

    /** 돌려 만든 면. 옆모습은 바깥 아래에서 위로, 위에서는 안쪽으로 도는 순서로 준다. closed면 끝과 처음을 잇는다. */
    void lathe (const Frame& frame, const Profile& profile, int segments, Material material, double tag = 0.0, bool closed = false)
    {
        const auto size = static_cast<int> (profile.size());
        const auto count = closed ? size : size - 1;
        const auto pointAt = [&] (int i) { return profile[static_cast<std::size_t> (i % size)]; };

        struct Slope { double r = 0.0, h = 0.0; bool valid = false; };
        std::vector<Slope> slopes;

        for (int i = 0; i < count; ++i)
        {
            const auto a = pointAt (i), b = pointAt (i + 1);
            const auto dr = b.radius - a.radius, dh = b.height - a.height;
            const auto size2 = std::hypot (dr, dh);
            const auto scale = size2 > 0.0 ? 1.0 / size2 : 1.0;
            slopes.push_back ({ dh * scale, -dr * scale, true });
        }

        const auto slopeAt = [&] (int i)
        {
            if (closed)
                return slopes[static_cast<std::size_t> ((i + count) % count)];

            return i >= 0 && i < count ? slopes[static_cast<std::size_t> (i)] : Slope {};
        };

        // 이웃한 면과 거의 이어지면 법선을 고르게 잇고, 꺾이면 모서리로 둔다.
        const auto blended = [] (const Slope& own, const Slope& other)
        {
            if (! other.valid || own.r * other.r + own.h * other.h < 0.8)
                return own;

            const auto r = own.r + other.r, h = own.h + other.h, size2 = std::hypot (r, h);
            return Slope { r / size2, h / size2, true };
        };

        for (int i = 0; i < count; ++i)
        {
            const auto a = pointAt (i), b = pointAt (i + 1);
            const auto own = slopeAt (i);
            const auto na = blended (own, slopeAt (i - 1)), nb = blended (own, slopeAt (i + 1));

            for (int j = 0; j < segments; ++j)
            {
                const auto put = [&] (ProfilePoint p, const Slope& n, int step)
                {
                    const auto angle = static_cast<double> (step) / segments * turn;
                    const auto c = std::cos (angle), s = std::sin (angle);
                    const Vec3 local { p.radius * c, p.height, p.radius * s };
                    vertex (frame.at (local.x, local.y, local.z), frame.direction (n.r * c, n.h, n.r * s), frame.direction (-s, 0.0, c), local, material, tag);
                };

                if (a.radius > 1e-6)
                {
                    put (a, na, j);
                    put (b, nb, j);
                    put (a, na, j + 1);
                }

                if (b.radius > 1e-6)
                {
                    put (a, na, j + 1);
                    put (b, nb, j);
                    put (b, nb, j + 1);
                }
            }
        }
    }

    /** a에서 b까지의 막대. 끝 모서리를 조금 깎는다. */
    void tube (Vec3 a, Vec3 b, double radius, Material material, double tag, int segments, double endRadius)
    {
        const auto size = length (b - a);
        const auto edge = std::min (radius, endRadius) * 0.25;
        lathe (makeFrame (a, b - a),
               { { 0, 0 }, { radius - edge, 0 }, { radius, edge }, { endRadius, size - edge }, { endRadius - edge, size }, { 0, size } },
               segments, material, tag);
    }

    void tube (Vec3 a, Vec3 b, double radius, Material material = Material::chrome, double tag = 0.0, int segments = 20)
    {
        tube (a, b, radius, material, tag, segments, radius);
    }

    void ball (Vec3 centre, double radius, Material material = Material::chrome, double tag = 0.0, double stretch = 1.0, int segments = 20)
    {
        Profile profile;

        for (int i = 0; i <= 14; ++i)
        {
            const auto angle = -pi / 2.0 + i / 14.0 * pi;
            profile.push_back ({ std::max (0.0, radius * std::cos (angle)), radius * stretch * std::sin (angle) });
        }

        lathe (makeFrame (centre, { 0, 1, 0 }), profile, segments, material, tag);
    }

    /** 모서리를 조금 깎은 상자. frame의 원점이 가운데다. */
    void box (const Frame& frame, Vec3 size, Material material, double tag = 0.0, double bevel = 0.0025)
    {
        using Triple = std::array<double, 3>;
        const Triple half { size.x / 2.0, size.y / 2.0, size.z / 2.0 };
        const auto cut = std::min ({ bevel, half[0] * 0.45, half[1] * 0.45, half[2] * 0.45 });

        const auto face = [&] (const std::array<Triple, 4>& corners, const Triple& normal)
        {
            for (const auto i : { 0, 1, 2, 0, 2, 3 })
            {
                const auto& p = corners[static_cast<std::size_t> (i)];
                vertex (frame.at (p[0], p[1], p[2]), frame.direction (normal[0], normal[1], normal[2]),
                        std::abs (normal[0]) > 0.6 ? frame.y : frame.x, { p[0], p[1], p[2] }, material, tag);
            }
        };

        for (std::size_t a = 0; a < 3; ++a)
        {
            const auto u = (a + 1) % 3, v = (a + 2) % 3;

            // 여섯 면
            for (const auto side : { -1.0, 1.0 })
            {
                const auto corner = [&] (double du, double dv)
                {
                    Triple p {};
                    p[a] = side * half[a];
                    p[u] = du * (half[u] - cut);
                    p[v] = dv * (half[v] - cut);
                    return p;
                };

                Triple normal {};
                normal[a] = side;
                face ({ corner (-1, -1), corner (1, -1), corner (1, 1), corner (-1, 1) }, normal);
            }
        }

        for (std::size_t a = 0; a < 3; ++a)
        {
            const auto u = (a + 1) % 3, v = (a + 2) % 3;

            // 깎은 모서리 열둘
            for (const auto su : { -1.0, 1.0 })
                for (const auto sv : { -1.0, 1.0 })
                {
                    const auto corner = [&] (double along, bool inner)
                    {
                        Triple p {};
                        p[a] = along * (half[a] - cut);
                        p[u] = su * (half[u] - (inner ? cut : 0.0));
                        p[v] = sv * (half[v] - (inner ? 0.0 : cut));
                        return p;
                    };

                    Triple normal {};
                    normal[u] = su * std::sqrt (0.5);
                    normal[v] = sv * std::sqrt (0.5);
                    face ({ corner (-1, false), corner (1, false), corner (1, true), corner (-1, true) }, normal);
                }
        }
    }

private:
    void vertex (Vec3 p, Vec3 n, Vec3 t, Vec3 local, Material material, double tag)
    {
        for (const auto value : { p.x, p.y, p.z, n.x, n.y, n.z, t.x, t.y, t.z, local.x, local.y, local.z, static_cast<double> (material), tag })
            mesh.data.push_back (static_cast<float> (value));
    }

    SceneMesh& mesh;
};

//==============================================================================
/** 객석을 흩뜨릴 때 쓰는 난수. 언제 만들어도 같은 모습이 된다. */
class Scatter
{
public:
    double next() noexcept
    {
        state = static_cast<std::uint32_t> (static_cast<std::uint64_t> (state) * 1664525u + 1013904223u);
        return state / 4294967296.0;
    }

private:
    std::uint32_t state = 7;
};

//==============================================================================
/** 드럼 세트를 짓는다. */
class SceneBuilder
{
public:
    explicit SceneBuilder (DrumScene& target, std::array<DrumScene::Spot, numScenePieces>& spotsToFill)
        : scene (target), spots (spotsToFill), out (target.fixed) {}

    void build()
    {
        kickDrum();

        placeDrum (ScenePiece::snare,    { -0.225, 0.655, 0.015 },  { 0.03, 1.0, 0.07 },   0.178,  0.165, 10);
        placeDrum (ScenePiece::tomHigh,  { -0.158, 0.885, -0.455 }, { 0.06, 1.0, 0.34 },   0.1525, 0.205, 6, 0.0);
        placeDrum (ScenePiece::tomMid,   { 0.192, 0.885, -0.455 },  { -0.05, 1.0, 0.34 },  0.165,  0.215, 6, 0.0);
        placeDrum (ScenePiece::tomFloor, { 0.415, 0.625, -0.015 },  { -0.03, 1.0, 0.035 }, 0.2032, 0.39,  8);
        floorLegs (spot (ScenePiece::tomFloor), 0.39, 0.4);
        placeDrum (ScenePiece::tomLow,   { 0.80, 0.615, 0.215 },    { -0.06, 1.0, 0.03 },  0.2286, 0.41,  8, 0.2);
        floorLegs (spot (ScenePiece::tomLow), 0.41, 0.9);
        tomHolder();
        snareStand();

        placeCymbal (ScenePiece::crash1, { -0.545, 1.10, -0.505 }, { 0.20, 1.0, 0.30 },  { .radius = 0.2286, .tone = 0.1 });
        boomStand (ScenePiece::crash1, -0.80, -0.80, 0.98, 0.6);
        placeCymbal (ScenePiece::crash2, { 0.515, 1.17, -0.73 },   { -0.16, 1.0, 0.34 }, { .radius = 0.2286, .tone = 0.2, .layer = 1 });
        boomStand (ScenePiece::crash2, 0.66, -1.12, 1.04, 0.35);
        placeCymbal (ScenePiece::ride,   { 0.685, 0.945, -0.335 }, { -0.20, 1.0, 0.24 }, { .radius = 0.254, .bell = 0.235, .bow = 0.020, .tone = 0.5 });
        boomStand (ScenePiece::ride, 1.02, -0.66, 0.86, 0.1);
        placeCymbal (ScenePiece::china,  { 1.09, 1.10, -0.52 },    { -0.32, 1.0, 0.30 }, { .radius = 0.2032, .bow = 0.018, .tone = 0.7, .china = true, .layer = 1 });
        boomStand (ScenePiece::china, 1.34, -0.92, 0.98, 0.9);

        // 뒤쪽의 작은 크래시 셋
        smallCrash (ScenePiece::crashBright, -0.225, 1.055, -0.93, 0.15, 0, 0.5);
        smallCrash (ScenePiece::crashTrash,  0.03,   1.085, -0.98, 0.25, 1, 1.5);
        smallCrash (ScenePiece::crashStack,  0.262,  1.055, -0.93, 0.35, 0, 2.5);

        hihat();
        twinPedal();
        stage();
        drumStick();
    }

private:
    DrumScene::Spot& spot (ScenePiece piece)        { return spots[static_cast<std::size_t> (piece)]; }
    DrumScene::Part& part (ScenePart index)         { return scene.parts[static_cast<std::size_t> (index)]; }
    MeshWriter writer (ScenePart index)             { return MeshWriter (part (index).mesh); }

    //==============================================================================
    void kickDrum()
    {
        const Vec3 centre { kickX, kickRadius + 0.012, kickZ };
        const auto f = makeFrame (centre, { 0, 0, 1 }, { 1, 0, 0 });
        const auto r = kickRadius, d = 0.42;
        const auto id = nextObject++;

        out.lathe (f, { { r * 0.985, -d }, { r * 0.985, 0 } }, 160, Material::shell, id);
        out.lathe (f, { { r * 0.99, -0.004 }, { r * 0.96, -0.001 }, { 0, -0.001 } }, 128, Material::kickHead, id);

        for (const auto y : { -0.030, -d - 0.012 })
            out.lathe (f, { { r * 0.99, y }, { r + 0.010, y }, { r + 0.0125, y + 0.003 }, { r + 0.0125, y + 0.039 }, { r + 0.010, y + 0.042 }, { r * 0.985, y + 0.042 } },
                       160, Material::hoop, id, true);

        for (int i = 0; i < 10; ++i)
        {
            const auto angle = (i + 0.5) / 10.0 * turn;
            const auto c = std::cos (angle), s = std::sin (angle);

            if (s < -0.93)
                continue;

            const auto along = f.direction (c, 0, s), across = f.direction (-s, 0, c);
            const auto claw = [&] (double y, Vec3 size, double radius)
            {
                out.box ({ f.at (c * radius, y, s * radius), along, f.y, across }, size, Material::chrome, id, 0.004);
            };

            claw (-0.006, { 0.012, 0.050, 0.024 }, r + 0.019);
            claw (-0.115, { 0.026, 0.055, 0.022 }, r + 0.012);
            claw (-d + 0.115, { 0.026, 0.055, 0.022 }, r + 0.012);

            const auto rod = [&] (double y) { return f.at (c * (r + 0.024), y, s * (r + 0.024)); };
            out.tube (rod (0.012), rod (-0.10), 0.0034);
            out.tube (rod (0.012), rod (0.024), 0.0055, Material::chrome, 0, 6);
        }

        scene.cylinders.push_back ({ centre + f.y * -0.003, r * 0.99, f.y, d });
        spot (ScenePiece::kick) = { centre, f.y, r, {} };
    }

    /** 스네어와 탐. lugOffset은 러그의 첫 자리(칸의 몫). */
    void placeDrum (ScenePiece piece, Vec3 centre, Vec3 up, double r, double d, int lugs, double lugOffset = 0.5)
    {
        const auto f = makeFrame (centre, up, { 1, 0, 0 });
        const Frame bottom { f.at (0, -d, 0), f.x, f.y * -1.0, f.z };
        const auto id = nextObject++;
        spot (piece) = { centre, f.y, r, {} };

        out.lathe (f, { { r * 0.985, -d + 0.012 }, { r * 0.985, -0.012 } }, 128, Material::shell, id);
        out.lathe (f, { { r, -0.014 }, { r * 0.99, -0.003 }, { r * 0.975, 0 }, { r * 0.95, 0.0002 }, { r * 0.5, 0.0002 }, { 0, 0.0002 } }, 128, Material::head, id);
        out.lathe (bottom, { { r, -0.014 }, { r * 0.975, 0 }, { 0, 0.0002 } }, 64, Material::head, id);

        const Profile hoop { { r + 0.002, -0.020 }, { r + 0.019, -0.020 }, { r + 0.0195, -0.018 }, { r + 0.019, -0.0165 }, { r + 0.0065, -0.0165 },
                             { r + 0.0055, 0.009 }, { r + 0.0095, 0.0095 }, { r + 0.0118, 0.0115 }, { r + 0.0118, 0.0140 }, { r + 0.0095, 0.0158 },
                             { r + 0.0045, 0.0152 }, { r + 0.0022, 0.012 } };
        out.lathe (f, hoop, 160, Material::chrome, id, true);
        out.lathe (bottom, hoop, 96, Material::chrome, id, true);

        for (int i = 0; i < lugs; ++i)
        {
            const auto angle = (i + lugOffset) / lugs * turn;
            const auto c = std::cos (angle), s = std::sin (angle);
            const auto rodRadius = r + 0.0125;

            const auto column = [&] (double from, double to, double radius, int segments = 14)
            {
                out.tube (f.at (c * rodRadius, from, s * rodRadius), f.at (c * rodRadius, to, s * rodRadius), radius, Material::chrome, id, segments);
            };

            const auto lug = [&] (double from, double to)
            {
                const auto overshoot = to > from ? 0.004 : -0.004;
                out.box ({ f.at (c * (r + 0.008), (from + to) / 2.0, s * (r + 0.008)), f.direction (c, 0, s), f.y, f.direction (-s, 0, c) },
                         { 0.020, std::abs (to - from), 0.020 }, Material::chrome, id, 0.006);
                column (from - overshoot, to + overshoot, 0.0085);
            };

            const auto shallow = d < 0.24;    // 얕은 북은 러그 하나가 위아래를 함께 잡는다

            if (shallow)
            {
                lug (-d * 0.5 - 0.022, -d * 0.5 + 0.022);
            }
            else
            {
                lug (-0.105, -0.058);
                lug (-d + 0.058, -d + 0.105);
            }

            column (shallow ? -d * 0.5 + 0.02 : -0.06, -0.004, 0.0032);
            column (-0.0165, -0.0125, 0.0070);
            column (-0.0125, -0.0015, 0.0046, 6);
            column (shallow ? -d * 0.5 - 0.02 : -d + 0.06, -d + 0.004, 0.0032);
            column (-d + 0.0165, -d + 0.0125, 0.0070);
            column (-d + 0.0125, -d + 0.002, 0.0046, 6);
        }

        scene.cylinders.push_back ({ centre + f.y * -0.003, r * 0.975, f.y, d - 0.006 });
    }

    void floorLegs (const DrumScene::Spot& drum, double depth, double firstAngle)
    {
        const auto o = drum.centre;

        for (int i = 0; i < 3; ++i)
        {
            const auto angle = firstAngle + i / 3.0 * turn;
            const auto c = std::cos (angle), s = std::sin (angle), r = drum.radius + 0.030;
            const Vec3 top { o.x + c * r, o.y - 0.07, o.z + s * r }, knee { o.x + c * r, 0.13, o.z + s * r };
            const Vec3 foot { o.x + c * (r + 0.045), 0.03, o.z + s * (r + 0.045) };

            out.tube (top, knee, 0.0062);
            out.ball (knee, 0.0064);
            out.tube (knee, foot, 0.0062);
            out.tube ({ foot.x, 0, foot.z }, { foot.x, 0.045, foot.z }, 0.016, Material::black, 0, 20, 0.011);

            const Frame bracket { { o.x + c * (drum.radius + 0.02), o.y - depth * 0.55, o.z + s * (drum.radius + 0.02) }, { c, 0, s }, { 0, 1, 0 }, { -s, 0, c } };
            out.box (bracket, { 0.035, 0.06, 0.034 }, Material::chrome, 0, 0.006);
            out.tube (bracket.o + Vec3 { c * 0.012 - s * 0.017, 0, s * 0.012 + c * 0.017 },
                      bracket.o + Vec3 { c * 0.012 - s * 0.045, 0, s * 0.012 + c * 0.045 }, 0.005);
        }
    }

    void tomHolder()
    {
        const Vec3 base { 0.018, kickRadius * 2.0 + 0.01, -0.50 };
        const Vec3 top { base.x, 0.80, base.z };
        out.box (level (base), { 0.075, 0.018, 0.075 }, Material::chrome, 0, 0.006);
        out.tube (base, top, 0.0145);
        out.ball (top, 0.020);

        for (const auto side : { -1.0, 1.0 })
        {
            const Vec3 joint { base.x + side * 0.028, 0.775, base.z };
            out.ball (joint, 0.019);
            out.tube ({ base.x, 0.775, base.z }, joint, 0.013);
            out.tube (joint, { base.x + side * 0.075, 0.80, base.z + 0.02 }, 0.0095);
        }
    }

    void snareStand()
    {
        const auto& snare = spot (ScenePiece::snare);
        const Vec3 base { snare.centre.x, 0, snare.centre.z - 0.01 }, basket { base.x, 0.42, base.z };
        out.tube ({ base.x, 0.06, base.z }, basket, 0.0125);
        tripod (base, 0.24, 0.52, 0.21);
        out.ball (basket, 0.02);

        for (int i = 0; i < 3; ++i)
        {
            const auto angle = 0.9 + i * 2.094;
            const auto c = std::cos (angle), s = std::sin (angle), r = snare.radius + 0.012;
            const Vec3 arm { base.x + c * r, 0.475, base.z + s * r };
            out.tube (basket, arm, 0.006);
            out.tube (arm, { arm.x + c * 0.006, 0.515, arm.z + s * 0.006 }, 0.0095, Material::black);
        }

        // 스네어 줄을 거는 레버
        out.box ({ { snare.centre.x - snare.radius - 0.012, 0.575, snare.centre.z + 0.02 }, { -1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } },
                 { 0.022, 0.07, 0.034 }, Material::chrome, 0, 0.005);
    }

    //==============================================================================
    struct CymbalOptions
    {
        double radius = 0.2;
        double bell = 0.205;        // 종의 반지름 (심벌 반지름의 몫)
        double bow = -1.0;          // 휜 높이. 음수면 반지름의 10분의 1
        double tone = 0.0;          // 빛깔 (0 밝은 금색 ~ 1 짙은 갈색)
        bool china = false;
        int layer = 0;
    };

    static CymbalShape shapeOf (const CymbalOptions& options)
    {
        return { options.radius, options.radius * options.bell, options.radius * 0.088, options.bow >= 0.0 ? options.bow : options.radius * 0.10, options.china };
    }

    static void cymbalMesh (MeshWriter target, Vec3 hole, Vec3 up, const CymbalShape& shape, double tag)
    {
        constexpr auto bellSteps = 12;
        constexpr auto thickness = 0.0011, holeRadius = 0.006;
        const auto bowSteps = shape.china ? 26 : 22;
        std::vector<double> radii;

        for (int i = 0; i <= bellSteps; ++i)
            radii.push_back (holeRadius + (shape.bellRadius - holeRadius) * i / bellSteps);

        for (int i = 1; i <= bowSteps; ++i)
            radii.push_back (shape.bellRadius + (shape.radius - shape.bellRadius) * i / bowSteps);

        Profile profile;

        for (const auto r : radii)
            profile.push_back ({ r, shape.heightAt (r) - thickness });

        for (auto r = radii.rbegin(); r != radii.rend(); ++r)
            profile.push_back ({ *r, shape.heightAt (*r) });

        target.lathe (makeFrame (hole, up, { 1, 0, 0 }), profile, 144, Material::cymbal, tag);
    }

    static ScenePart partOf (ScenePiece piece)
    {
        return static_cast<ScenePart> (static_cast<int> (piece) - static_cast<int> (ScenePiece::crash1));
    }

    void placeCymbal (ScenePiece piece, Vec3 hole, Vec3 up, const CymbalOptions& options)
    {
        const auto shape = shapeOf (options);
        const auto normal = normalised (up);
        const auto id = nextObject++;
        spot (piece) = { hole, normal, shape.radius, shape };

        auto& moving = part (partOf (piece));
        moving.pivot = hole;
        moving.bakedLayer = options.layer;
        cymbalMesh (writer (partOf (piece)), hole, up, shape, id + options.tone);

        Profile outline;

        for (const auto r : { 0.006, shape.bellRadius * 0.6, shape.bellRadius, shape.bellRadius + (shape.radius - shape.bellRadius) * 0.5, shape.radius * 0.80, shape.radius * 0.9, shape.radius })
            outline.push_back ({ r, shape.heightAt (r) });

        MeshWriter (moving.shadowMesh).lathe (makeFrame (hole, up, { 1, 0, 0 }), outline, 72, Material::cymbal);
        scene.discs.push_back ({ hole + normal * -(shape.bellHeight + shape.bow * 0.92), shape.radius * 0.985, normal, id });
    }

    void smallCrash (ScenePiece piece, double x, double y, double z, double tone, int layer, double standAngle)
    {
        placeCymbal (piece, { x, y, z }, { -x * 0.35, 1.0, 0.42 }, { .radius = 0.127, .bow = 0.012, .tone = tone, .layer = layer });
        straightStand (piece, standAngle);
    }

    //==============================================================================
    /** 심벌을 물고 있는 펠트와 나비너트. 아래 끝의 자리를 돌려준다. */
    Vec3 mount (const DrumScene::Spot& cymbal)
    {
        const auto f = makeFrame (cymbal.centre, cymbal.normal);
        const auto rod = [&] (double from, double to, double radius, Material material) { out.tube (f.at (0, from, 0), f.at (0, to, 0), radius, material); };

        rod (-0.012, -0.028, 0.020, Material::felt);
        rod (-0.028, -0.032, 0.015, Material::chrome);
        rod (-0.032, -0.085, 0.0065, Material::chrome);
        rod (0, 0.013, 0.0175, Material::felt);
        rod (0.013, 0.022, 0.0085, Material::chrome);
        rod (0, 0.046, 0.0033, Material::chrome);

        for (const auto side : { -1.0, 1.0 })
            out.box ({ f.at (side * 0.013, 0.022, 0), f.x, normalised (f.y + f.x * (side * 0.5)), f.z }, { 0.013, 0.017, 0.0035 }, Material::chrome, 0, 0.0015);

        return f.at (0, -0.085, 0);
    }

    void tripod (Vec3 base, double height, double firstAngle, double spread = 0.30)
    {
        const Vec3 top { base.x, height, base.z }, low { base.x, 0.10, base.z };
        out.tube ({ base.x, height - 0.03, base.z }, { base.x, height + 0.025, base.z }, 0.021);
        out.tube ({ base.x, 0.085, base.z }, { base.x, 0.115, base.z }, 0.019);

        for (int i = 0; i < 3; ++i)
        {
            const auto angle = firstAngle + i * turn / 3.0;
            const auto c = std::cos (angle), s = std::sin (angle);
            const Vec3 across { -s * 0.009, 0, c * 0.009 };    // 다리는 두 겹이다
            const Vec3 foot { base.x + c * spread, 0.018, base.z + s * spread };

            for (const auto side : { -1.0, 1.0 })
            {
                out.tube ({ top.x + c * 0.02 + across.x * side, top.y, top.z + s * 0.02 + across.z * side },
                          { foot.x + across.x * side, 0.022, foot.z + across.z * side }, 0.0052, Material::chrome, 0, 12);

                const auto brace = mix (top, foot, 0.60);
                out.tube ({ low.x + c * 0.018 + across.x * side * 0.6, 0.10, low.z + s * 0.018 + across.z * side * 0.6 },
                          { brace.x + across.x * side * 0.6, brace.y, brace.z + across.z * side * 0.6 }, 0.004, Material::chrome, 0, 10);
            }

            out.tube ({ foot.x - c * 0.018, 0.014, foot.z - s * 0.018 }, { foot.x + c * 0.022, 0.014, foot.z + s * 0.022 }, 0.0145, Material::black);
        }
    }

    /** 나비 모양 조임쇠. */
    static void wing (MeshWriter target, Vec3 from, Vec3 direction, double scale = 1.0)
    {
        target.tube (from, from + direction * (0.030 * scale), 0.0045 * scale);
        const auto f = makeFrame (from + direction * (0.032 * scale), direction);

        for (const auto side : { -1.0, 1.0 })
            target.box ({ f.at (side * 0.012 * scale, 0.004 * scale, 0), f.x, f.y, f.z }, { 0.016 * scale, 0.014 * scale, 0.004 * scale }, Material::chrome, 0, 0.0015);
    }

    /** 팔이 꺾인 스탠드. (baseX, baseZ)에 서서 jointHeight에서 꺾인다. */
    void boomStand (ScenePiece piece, double baseX, double baseZ, double jointHeight, double firstAngle)
    {
        const auto end = mount (spot (piece));
        const Vec3 joint { baseX, jointHeight, baseZ };
        out.ball (end, 0.017);
        wing (out, end, normalised ({ 0.7, 0.2, 0.7 }), 0.8);

        const auto direction = normalised (joint - end);
        out.tube (end, joint + direction * 0.12, 0.0063);
        out.ball (joint, 0.023);
        wing (out, joint, normalised ({ -0.6, 0.1, 0.8 }));

        out.tube ({ baseX, 0.62, baseZ }, joint, 0.0095);
        out.tube ({ baseX, 0.60, baseZ }, { baseX, 0.66, baseZ }, 0.018);
        wing (out, { baseX, 0.63, baseZ }, normalised ({ 0.5, 0, 0.85 }));
        out.tube ({ baseX, 0.06, baseZ }, { baseX, 0.62, baseZ }, 0.0125);
        tripod ({ baseX, 0, baseZ }, 0.36, firstAngle);
    }

    void straightStand (ScenePiece piece, double firstAngle)
    {
        const auto end = mount (spot (piece));
        out.ball (end, 0.015);
        out.tube ({ end.x, 0.70, end.z }, end, 0.0085);
        out.tube ({ end.x, 0.68, end.z }, { end.x, 0.74, end.z }, 0.017);
        wing (out, { end.x, 0.71, end.z }, normalised ({ 0.4, 0, 0.9 }));
        out.tube ({ end.x, 0.06, end.z }, { end.x, 0.70, end.z }, 0.0118);
        tripod ({ end.x, 0, end.z }, 0.36, firstAngle, 0.27);
    }

    //==============================================================================
    void hihat()
    {
        const Vec3 hole { -0.605, 0.875, -0.045 };
        const CymbalOptions options { .radius = 0.178, .bell = 0.22, .bow = 0.013, .tone = 0.3 };
        placeCymbal (ScenePiece::hihat, hole, { 0.012, 1.0, 0.02 }, options);

        // 아래 심벌은 스탠드에 놓여 있다. 닫히면 두 심벌의 끝이 닿는다.
        const auto shape = shapeOf (options);
        const auto id = scene.discs.back().object;
        const auto drop = (shape.bellHeight + shape.bow) * 2.0 + 0.003;
        cymbalMesh (out, { hole.x, hole.y - drop, hole.z }, { 0, -1, 0 }, shape, id + 0.35);

        const auto x = hole.x, y = hole.y, z = hole.z;
        const auto up = [x, z] (double height) { return Vec3 { x, height, z }; };

        part (ScenePart::hihatRod).pivot = hole;
        auto rod = writer (ScenePart::hihatRod);
        rod.tube (up (y - 0.03), up (y + 0.20), 0.0033);
        rod.tube (up (y + 0.001), up (y + 0.012), 0.016, Material::felt);
        rod.tube (up (y + 0.012), up (y + 0.050), 0.0095);
        rod.tube (up (y + 0.05), up (y + 0.066), 0.0125);
        wing (rod, up (y + 0.058), normalised ({ 0.3, 0, 1 }), 0.85);

        const auto seat = y - drop;
        out.tube (up (seat - 0.004), up (seat - 0.018), 0.021, Material::felt);
        out.tube (up (seat - 0.018), up (seat - 0.03), 0.024, Material::chrome, 0, 24, 0.014);
        out.tube (up (0.50), up (seat - 0.03), 0.0088);
        out.tube (up (0.48), up (0.545), 0.0175);
        wing (out, up (0.51), normalised ({ 0.6, 0, 0.8 }));
        out.tube (up (0.05), up (0.50), 0.0125);
        tripod ({ x, 0, z }, 0.30, -0.5, 0.26);
        pedalBoard (ScenePart::hihatBoard, { x - 0.005, 0, z + 0.02 }, normalised ({ 0.10, 0, 1 }), 0.29);
    }

    struct Board { Vec3 side, toe; };

    /** 발판. 뒤꿈치 쪽 경첩을 중심으로 앞이 내려간다. 놓인 자세가 들린 자세다. */
    Board pedalBoard (ScenePart index, Vec3 origin, Vec3 direction, double size)
    {
        constexpr auto width = 0.092, heelHeight = 0.030, toeHeight = 0.118, travel = 0.066;
        const auto side = normalised (cross ({ 0, 1, 0 }, direction));
        const auto toe = origin + direction * 0.02 + Vec3 { 0, toeHeight, 0 };
        const auto heel = origin + direction * size + Vec3 { 0, heelHeight, 0 };
        const auto along = normalised (heel - toe);
        const auto facing = normalised (cross (side, along));
        const auto up = facing.y > 0.0 ? facing : facing * -1.0;
        const auto boardLength = length (heel - toe);
        const Frame f { mix (toe, heel, 0.5), side, up, along };

        auto& moving = part (index);
        moving.pivot = heel;
        moving.axis = side;
        moving.down = std::asin (travel / boardLength);

        // 앞이 내려가는 쪽으로 돌게 부호를 정한다.
        if (transform (rotationAbout (heel, side, 0.1), toe).y > toe.y)
            moving.down = -moving.down;

        auto board = writer (index);
        board.box (f, { width, 0.009, boardLength }, Material::plate, 0, 0.004);

        for (int i = 0; i < 7; ++i)
            board.box ({ f.at (0, 0.0055, -boardLength * 0.40 + i * boardLength * 0.125), side, up, along }, { width * 0.74, 0.004, 0.012 }, Material::black, 0, 0.0015);

        board.box ({ f.at (0, 0.010, -boardLength * 0.5 + 0.006), side, up, along }, { width * 0.5, 0.018, 0.010 }, Material::chrome, 0, 0.003);

        out.box ({ origin + direction * (size + 0.035) + Vec3 { 0, 0.016, 0 }, side, { 0, 1, 0 }, direction }, { width, 0.022, 0.070 }, Material::plate, 0, 0.005);
        out.tube (heel + side * (-width * 0.5), heel + side * (width * 0.5), 0.006);
        out.box ({ origin + direction * (size * 0.5) + Vec3 { 0, 0.005, 0 }, side, { 0, 1, 0 }, direction }, { width * 1.12, 0.007, size + 0.09 }, Material::black, 0, 0.002);
        return { side, toe };
    }

    /** 비터: 축에서 위로 뻗고 펠트가 헤드(-z)를 본다. */
    void beater (ScenePart index, Vec3 axle)
    {
        part (index).pivot = axle;
        auto arm = writer (index);
        const auto [x, y, z] = axle;
        arm.tube ({ x, y - 0.020, z }, { x, y + 0.232, z }, 0.0042);
        arm.tube ({ x - 0.013, y, z }, { x + 0.013, y, z }, 0.021, Material::chrome, 0, 28);
        arm.box (level ({ x, y - 0.006, z + 0.020 }), { 0.018, 0.034, 0.020 }, Material::chrome, 0, 0.004);
        arm.tube ({ x, y + 0.170, z }, { x, y + 0.192, z }, 0.0085);
        arm.lathe (makeFrame ({ x, y + 0.190, z + 0.022 }, { 0, 0, -1 }),
                   { { 0, 0 }, { 0.017, 0.001 }, { 0.024, 0.009 }, { 0.026, 0.022 }, { 0.026, 0.040 }, { 0.021, 0.050 }, { 0.010, 0.0535 }, { 0, 0.054 } },
                   32, Material::redFelt);
    }

    /** 트윈 페달: 오른발 페달이 킥에 붙고, 왼발 페달이 이음축으로 왼쪽 비터를 돌린다. */
    void twinPedal()
    {
        const auto axleY = 0.245, axleZ = kickZ + 0.090;
        const Vec3 right { kickX + 0.036, axleY, axleZ }, left { kickX - 0.036, axleY, axleZ };
        const auto rightBoard = pedalBoard (ScenePart::rightBoard, { right.x, 0, axleZ }, { 0, 0, 1 }, 0.285);

        for (const auto x : { kickX - 0.088, kickX + 0.098 })
        {
            out.tube ({ x, 0.01, axleZ }, { x, axleY + 0.012, axleZ }, 0.0105);
            out.ball ({ x, axleY + 0.012, axleZ }, 0.0135);
        }

        out.tube ({ kickX - 0.105, axleY, axleZ }, { kickX + 0.112, axleY, axleZ }, 0.0068, Material::chrome, 0, 8);
        out.box (level ({ kickX + 0.005, 0.012, axleZ - 0.02 }), { 0.215, 0.016, 0.060 }, Material::black, 0, 0.003);
        out.box (level ({ kickX + 0.005, 0.034, kickZ + 0.012 }), { 0.060, 0.030, 0.050 }, Material::chrome, 0, 0.005);
        beater (ScenePart::rightBeater, right);
        beater (ScenePart::leftBeater, left);
        writer (ScenePart::rightBoard).tube ({ right.x, axleY - 0.012, axleZ + 0.022 }, rightBoard.toe + Vec3 { 0, 0.012, 0 }, 0.0042);

        // 왼발 페달
        const Vec3 origin { -0.405, 0, -0.235 };
        const auto leftBoard = pedalBoard (ScenePart::leftBoard, origin, normalised ({ 0.20, 0, 1 }), 0.285);
        const auto side = leftBoard.side;
        const Vec3 axle { origin.x, 0.205, origin.z };

        for (const auto s : { -1.0, 1.0 })
        {
            const auto post = axle + side * (s * 0.058);
            out.tube ({ post.x, 0.01, post.z }, { post.x, 0.214, post.z }, 0.0100);
            out.ball ({ post.x, 0.216, post.z }, 0.0125);
        }

        const auto towardsKick = side.x > 0.0 ? 1.0 : -1.0;
        const auto nearEnd = axle + side * (0.085 * towardsKick), farEnd = axle + side * (-0.066 * towardsKick);
        out.tube (farEnd, nearEnd, 0.0068, Material::chrome, 0, 8);
        out.tube (axle + side * -0.014, axle + side * 0.014, 0.021, Material::chrome, 0, 28);
        writer (ScenePart::leftBoard).tube (axle + Vec3 { 0, -0.012, 0.020 }, leftBoard.toe + Vec3 { 0, 0.012, 0 }, 0.0042);

        // 이음축과 양 끝의 유니버설 조인트
        const Vec3 kickEnd { kickX - 0.128, axleY, axleZ };
        const auto direction = normalised (kickEnd - nearEnd);
        const auto from = nearEnd + direction * 0.030, to = kickEnd + direction * -0.030;
        out.ball (nearEnd, 0.0135);
        out.ball (kickEnd, 0.0135);
        out.tube (nearEnd, from, 0.0120);
        out.tube (kickEnd, to, 0.0120);
        out.tube (from, mix (from, to, 0.58), 0.0098);
        out.tube (mix (from, to, 0.50), to, 0.0070, Material::chrome, 0, 6);
        out.tube (mix (from, to, 0.555), mix (from, to, 0.605), 0.0135);
        out.tube ({ kickX - 0.105, axleY, axleZ }, kickEnd, 0.0075);
    }

    //==============================================================================
    void stage()
    {
        // 무대 바닥과 그 앞면
        out.box (level ({ 0, -0.5, -3.36 }), { 14, 1, 0.1 }, Material::black);
        floorQuad (-7, 7, -3.3, 5);

        // 모니터 스피커
        for (const auto x : { -1.25, 1.15 })
        {
            const auto up = normalised ({ 0, 1, 0.55 });
            out.box ({ { x, 0.15, -2.55 }, { 1, 0, 0 }, up, normalised (cross ({ 1, 0, 0 }, up)) }, { 0.55, 0.30, 0.34 }, Material::black, 0, 0.01);
        }

        crowd();

        // 객석 뒤의 조명
        const std::array<double, 6> lampX { -6.6, -3.5, -0.55, 2.6, 5.6, 8.4 };

        for (std::size_t i = 0; i < lampX.size(); ++i)
            for (const auto a : { -1.0, 1.0 })
                for (const auto b : { -1.0, 1.0 })
                    out.ball ({ lampX[i] + a * 0.115, 1.86 + 0.12 * static_cast<double> (i % 2) + b * 0.115, -12.5 }, 0.062, Material::lamp, static_cast<double> ((i + 1) % 2), 1, 12);

        // 둘레
        Profile dome;

        for (int i = 0; i < 21; ++i)
        {
            const auto angle = pi / 2.0 - i / 20.0 * pi;
            dome.push_back ({ std::max (0.0, 40.0 * std::cos (angle)), 40.0 * std::sin (angle) });
        }

        out.lathe (makeFrame ({ 0, 0, 0 }, { 0, 1, 0 }), dome, 40, Material::sky);
    }

    void floorQuad (double x0, double x1, double z0, double z1)
    {
        const std::array<std::pair<double, double>, 6> corners { { { x0, z0 }, { x0, z1 }, { x1, z1 }, { x0, z0 }, { x1, z1 }, { x1, z0 } } };

        for (const auto& [x, z] : corners)
            for (const auto value : { x, 0.0, z, 0.0, 1.0, 0.0, 1.0, 0.0, 0.0, x, 0.0, z, static_cast<double> (Material::floor), 0.0 })
                scene.fixed.data.push_back (static_cast<float> (value));
    }

    void crowd()
    {
        Scatter random;

        for (int row = 0; row < 9; ++row)
            for (int seat = 0; seat < 26; ++seat)
            {
                const auto x = (seat - 12.5) * 0.52 + (random.next() - 0.5) * 0.3 + (row % 2) * 0.26;
                const auto z = -4.4 - row * 0.62 + (random.next() - 0.5) * 0.25;
                const auto y = 0.60 + (random.next() - 0.5) * 0.18 - row * 0.02;

                out.ball ({ x, y, z }, 0.105, Material::crowd, 0, 1.2, 14);
                out.tube ({ x, y - 0.75, z }, { x, y - 0.13, z }, 0.23, Material::crowd, 0, 12, 0.16);

                if (random.next() >= 0.17)
                    continue;

                // 팔을 든 사람
                const auto side = random.next() < 0.5 ? -1.0 : 1.0;
                const auto elbowOut = random.next(), elbowUp = random.next(), handOut = random.next(), handUp = random.next();
                const Vec3 elbow { x + side * (0.27 + 0.10 * elbowOut), y + 0.02 + 0.06 * elbowUp, z };
                const Vec3 hand { x + side * (0.12 + 0.24 * handOut), y + 0.27 + 0.12 * handUp, z + 0.06 };
                out.tube ({ x + side * 0.19, y - 0.24, z }, elbow, 0.046, Material::crowd, 0, 10, 0.036);
                out.ball (elbow, 0.037, Material::crowd, 0, 1, 10);
                out.tube (elbow, hand, 0.036, Material::crowd, 0, 10, 0.024);
                out.ball (hand, 0.043, Material::crowd, 0, 1.25, 10);
            }
    }

    void drumStick()
    {
        MeshWriter (scene.stick).lathe (makeFrame ({ 0, 0, 0 }, { 0, 1, 0 }),
                                        { { 0, 0 }, { 0.0026, 0.0006 }, { 0.0046, 0.0040 }, { 0.0048, 0.0075 }, { 0.0036, 0.0125 }, { 0.0032, 0.016 },
                                          { 0.0040, 0.040 }, { 0.0072, 0.105 }, { 0.0073, 0.390 }, { 0.0066, 0.402 }, { 0.0040, 0.4065 }, { 0, DrumScene::stickLength } },
                                        32, Material::wood, 99);
    }

    /** 돌리지 않은 자리. */
    static Frame level (Vec3 origin)    { return { origin, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }; }

    static constexpr double kickX = 0.02, kickZ = -0.30, kickRadius = 0.305;

    DrumScene& scene;
    std::array<DrumScene::Spot, numScenePieces>& spots;
    MeshWriter out;
    int nextObject = 1;
};

} // namespace

//==============================================================================
Vec3 SceneMesh::position (int vertex) const noexcept
{
    const auto* p = data.data() + static_cast<std::size_t> (vertex) * floatsPerVertex;
    return { p[0], p[1], p[2] };
}

double CymbalShape::heightAt (double r) const noexcept
{
    if (r < bellRadius)
    {
        constexpr auto cap = 0.92;    // 종은 공의 윗부분이다
        const auto q = r / bellRadius * cap;
        return -bellHeight * (1.0 - std::sqrt (1.0 - q * q)) / (1.0 - std::sqrt (1.0 - cap * cap));
    }

    const auto bowAt = [this] (double at) { return -bellHeight - bow * std::pow ((at - bellRadius) / (radius - bellRadius), 1.45); };
    const auto lip = radius * 0.80;

    if (china && r > lip)
        return bowAt (lip) + (r - lip) * 0.62 * std::min (1.0, (r - lip) / (radius * 0.05));

    return bowAt (r);
}

DrumScene::DrumScene()
{
    SceneBuilder (*this, spots).build();
}

} // namespace hvd
