#include "BodySculpt.h"

#include <algorithm>
#include <array>
#include <cstdint>
#include <iterator>

namespace hvd
{

namespace
{

double clamp01 (double x) noexcept    { return std::clamp (x, 0.0, 1.0); }

/** 이음매가 k만큼 부드러운 min. */
double blended (double a, double b, double k) noexcept
{
    if (k <= 0.0)
        return std::min (a, b);

    const auto h = std::max (k - std::abs (a - b), 0.0) / k;
    return std::min (a, b) - h * h * k * 0.25;
}

} // namespace

//==============================================================================
double BodySculpt::Piece::distanceTo (Vec3 p) const noexcept
{
    switch (shape)
    {
        case Shape::limb:
        {
            const auto along = b - a;
            const auto size2 = dot (along, along);
            const auto h = size2 > 0.0 ? clamp01 (dot (p - a, along) / size2) : 0.0;
            auto off = p - (a + along * h);

            if (flatness != 1.0)
                off = off + flat * (dot (off, flat) * (1.0 / flatness - 1.0));

            return (length (off) - (ra + (rb - ra) * h)) * std::min (1.0, flatness);
        }

        case Shape::ellipsoid:
        {
            const auto q = p - frame.o;
            const Vec3 scaled { dot (q, frame.x) / radii.x, dot (q, frame.y) / radii.y, dot (q, frame.z) / radii.z };
            const auto k0 = length (scaled);
            const auto k1 = length (Vec3 { scaled.x / radii.x, scaled.y / radii.y, scaled.z / radii.z });
            return k1 > 1e-9 ? k0 * (k0 - 1.0) / k1 : -std::min ({ radii.x, radii.y, radii.z });
        }

        case Shape::slab:
        {
            const auto q = p - frame.o;
            const Vec3 d { std::abs (dot (q, frame.x)) - radii.x + ra, std::abs (dot (q, frame.y)) - radii.y + ra, std::abs (dot (q, frame.z)) - radii.z + ra };
            const Vec3 out { std::max (d.x, 0.0), std::max (d.y, 0.0), std::max (d.z, 0.0) };
            return length (out) + std::min (std::max ({ d.x, d.y, d.z }), 0.0) - ra;
        }

        case Shape::plate:
        {
            const auto along = b - a;
            const auto size2 = dot (along, along);
            const auto h = size2 > 0.0 ? clamp01 (dot (p - a, along) / size2) : 0.0;
            const auto off = p - (a + along * h);
            const auto high = dot (off, flat), rounding = radii.y;
            const auto side = length (off - flat * high) - (ra + (rb - ra) * h) + rounding, top = std::abs (high) - radii.x + rounding;
            return std::hypot (std::max (side, 0.0), std::max (top, 0.0)) + std::min (std::max (side, top), 0.0) - rounding;
        }

        case Shape::flare:
        {
            const auto along = b - a;
            const auto size = length (along);
            const auto h = dot (p - a, along) / size;
            auto off = p - (a + along * (h / size));
            off = off + flat * (dot (off, flat) * (1.0 / flatness - 1.0));

            const auto radius = ra + (rb - ra) * clamp01 (h / size);
            const auto side = (length (off) - radius) * 0.85 * std::min (1.0, flatness);
            return std::max ({ side, -h, h - size });
        }
    }

    return 1e9;
}

Vec3 BodySculpt::Piece::centre() const noexcept
{
    return shape == Shape::ellipsoid || shape == Shape::slab ? frame.o : (a + b) * 0.5;
}

double BodySculpt::Piece::reach() const noexcept
{
    if (shape != Shape::ellipsoid && shape != Shape::slab)
        return length (b - a) * 0.5 + std::max (ra, rb) * std::max (1.0, flatness);

    return length (radii);
}

//==============================================================================
void BodySculpt::limb (Vec3 a, Vec3 b, double radiusA, double radiusB, const Look& look, Vec3 flat, double flatness)
{
    pieces.push_back ({ Piece::Shape::limb, a, b, radiusA, radiusB, normalised (flat), flatness, {}, {}, look });
}

void BodySculpt::ellipsoid (const Frame& frame, Vec3 radii, const Look& look)
{
    pieces.push_back ({ Piece::Shape::ellipsoid, {}, {}, 0.0, 0.0, { 0, 0, 1 }, 1.0, frame, radii, look });
}

void BodySculpt::slab (const Frame& frame, Vec3 size, double rounding, const Look& look)
{
    const auto half = size * 0.5;
    pieces.push_back ({ Piece::Shape::slab, {}, {}, std::min ({ rounding, half.x, half.y, half.z }), 0.0, { 0, 0, 1 }, 1.0, frame, half, look });
}

void BodySculpt::plate (Vec3 a, Vec3 b, double radiusA, double radiusB, Vec3 normal, double thickness, double rounding, const Look& look)
{
    pieces.push_back ({ Piece::Shape::plate, a, b, radiusA, radiusB, normalised (normal), 1.0, {}, { thickness * 0.5, std::min (rounding, thickness * 0.5), 0.0 }, look });
}

void BodySculpt::flare (Vec3 top, Vec3 bottom, double radiusTop, double radiusBottom, double flatness, const Look& look)
{
    pieces.push_back ({ Piece::Shape::flare, top, bottom, radiusTop, radiusBottom, { 0, 0, 1 }, flatness, {}, {}, look });
}

double BodySculpt::distanceAt (Vec3 p) const noexcept
{
    auto d = 1e9;

    for (const auto& piece : pieces)
        d = std::min (d, piece.distanceTo (p));

    return d;
}

double BodySculpt::distanceTo (const Group& group, Vec3 p) noexcept
{
    auto d = 1e9;

    for (const auto* piece : group)
        d = blended (d, piece->distanceTo (p), piece->look.blend);

    return d;
}

Vec3 BodySculpt::gradientOf (const Group& group, Vec3 p, double e) noexcept
{
    // 네 점으로 재는 기울기
    const auto d1 = distanceTo (group, p + Vec3 { e, -e, -e }), d2 = distanceTo (group, p + Vec3 { -e, -e, e });
    const auto d3 = distanceTo (group, p + Vec3 { -e, e, -e }), d4 = distanceTo (group, p + Vec3 { e, e, e });
    const Vec3 g { d1 - d2 - d3 + d4, -d1 - d2 + d3 + d4, -d1 + d2 - d3 + d4 };
    const auto size = length (g);
    return size > 1e-12 ? g * (1.0 / size) : Vec3 { 0, 1, 0 };
}

//==============================================================================
SkinnedMesh BodySculpt::build (double cell) const
{
    SkinnedMesh mesh;
    std::vector<const Piece*> left;

    for (const auto& piece : pieces)
        left.push_back (&piece);

    // 재질과 색이 같은 것끼리 모아 한 겹씩
    while (! left.empty())
    {
        const auto look = left.front()->look;
        const auto belongs = [&look] (const Piece* piece) { return piece->look.material == look.material && piece->look.colour == look.colour; };
        Group group;
        std::copy_if (left.begin(), left.end(), std::back_inserter (group), belongs);
        std::erase_if (left, belongs);
        buildGroup (group, cell, mesh);
    }

    return mesh;
}

void BodySculpt::buildGroup (const Group& group, double cell, SkinnedMesh& mesh) const
{
    Vec3 low { 1e9, 1e9, 1e9 }, high { -1e9, -1e9, -1e9 };

    for (const auto* piece : group)
    {
        const auto c = piece->centre();
        const auto r = piece->reach() + 2.0 * cell;
        low = { std::min (low.x, c.x - r), std::min (low.y, c.y - r), std::min (low.z, c.z - r) };
        high = { std::max (high.x, c.x + r), std::max (high.y, c.y + r), std::max (high.z, c.z + r) };
    }

    constexpr int block = 4;
    const auto blocksFor = [cell] (double size) { return static_cast<int> (std::ceil (size / cell / block)) + 1; };
    const auto nx = blocksFor (high.x - low.x) * block + 1, ny = blocksFor (high.y - low.y) * block + 1, nz = blocksFor (high.z - low.z) * block + 1;
    const auto index = [nx, ny] (int x, int y, int z) { return (static_cast<std::size_t> (z) * static_cast<std::size_t> (ny) + static_cast<std::size_t> (y)) * static_cast<std::size_t> (nx) + static_cast<std::size_t> (x); };
    const auto pointAt = [low, cell] (double x, double y, double z) { return low + Vec3 { x * cell, y * cell, z * cell }; };

    // 1. 칸의 모서리마다 거리. 겉면에서 먼 덩어리는 한 번만 재고 건너뛴다.
    std::vector<float> field (index (0, 0, nz), 1.0f);

    for (int bz = 0; bz + block < nz; bz += block)
        for (int by = 0; by + block < ny; by += block)
            for (int bx = 0; bx + block < nx; bx += block)
            {
                const auto middle = distanceTo (group, pointAt (bx + block * 0.5, by + block * 0.5, bz + block * 0.5));
                const auto isFar = std::abs (middle) > cell * block * 1.6;

                for (int z = bz; z <= bz + block; ++z)
                    for (int y = by; y <= by + block; ++y)
                        for (int x = bx; x <= bx + block; ++x)
                        {
                            // 옆 덩어리와 함께 쓰는 면은 먼저 잰 값을 둔다. 먼 쪽이 가까운 쪽을 덮지 않는다.
                            auto& value = field[index (x, y, z)];

                            if (! isFar)
                                value = static_cast<float> (distanceTo (group, pointAt (x, y, z)));
                            else if (value == 1.0f)
                                value = middle < 0.0 ? -1.0f : 1.0f;
                        }
            }

    // 2. 겉면이 지나는 칸마다 점 하나. 모서리에서 겉면을 만나는 자리들의 평균이다.
    struct Vertex { Vec3 position; std::array<float, SkinnedMesh::floatsPerVertex> values; bool buried = false; };
    std::vector<Vertex> vertices;
    std::vector<std::int32_t> vertexOf (field.size(), -1);

    for (int z = 0; z + 1 < nz; ++z)
        for (int y = 0; y + 1 < ny; ++y)
            for (int x = 0; x + 1 < nx; ++x)
            {
                Vec3 sum;
                auto crossings = 0;

                for (int axis = 0; axis < 3; ++axis)
                    for (int u = 0; u < 2; ++u)
                        for (int v = 0; v < 2; ++v)
                        {
                            const std::array<int, 3> from = axis == 0 ? std::array { 0, u, v } : axis == 1 ? std::array { u, 0, v } : std::array { u, v, 0 };
                            auto to = from;
                            to[static_cast<std::size_t> (axis)] = 1;
                            const auto d0 = field[index (x + from[0], y + from[1], z + from[2])], d1 = field[index (x + to[0], y + to[1], z + to[2])];

                            if ((d0 < 0.0f) == (d1 < 0.0f))
                                continue;

                            const auto t = static_cast<double> (d0) / static_cast<double> (d0 - d1);
                            sum = sum + mix (Vec3 { double (from[0]), double (from[1]), double (from[2]) }, Vec3 { double (to[0]), double (to[1]), double (to[2]) }, t);
                            ++crossings;
                        }

                if (crossings == 0)
                    continue;

                sum = sum * (1.0 / crossings);
                vertexOf[index (x, y, z)] = static_cast<std::int32_t> (vertices.size());
                vertices.push_back ({ pointAt (x + sum.x, y + sum.y, z + sum.z), {}, false });
            }

    // 3. 점마다 법선, 가려진 정도, 재질, 뼈
    for (auto& vertex : vertices)
    {
        auto p = vertex.position;
        const auto n = gradientOf (group, p, cell * 0.5);
        p = p - n * std::clamp (distanceTo (group, p), -cell * 0.5, cell * 0.5);    // 겉면에 바짝 붙인다
        vertex.buried = distanceAt (p) < -1.5 * cell;                               // 다른 겹 속에 묻힌 곳

        auto hidden = 0.0;

        for (int i = 1; i <= 4; ++i)
        {
            const auto h = 0.012 * i * i;
            hidden += std::max (0.0, h - distanceAt (p + n * h)) / h * 0.33;
        }

        // 가까운 두 뼈가 움직임을 나눈다. 겹이 달라도 같은 자리는 같이 움직이게 모든 덩어리를 본다.
        struct Near { double distance = 1e9; int bone = 0; };
        Near first, second;

        for (const auto& piece : pieces)
        {
            const auto d = piece.distanceTo (p);

            if (piece.look.bone == first.bone && first.distance < 1e9)
            {
                first.distance = std::min (first.distance, d);
            }
            else if (d < first.distance)
            {
                second = first;
                first = { d, piece.look.bone };
            }
            else if (d < second.distance)
            {
                second = { d, piece.look.bone };
            }
        }

        if (second.distance < first.distance)
            std::swap (first, second);

        // 이음매에서 반반, 멀어지면 가까운 뼈만
        constexpr auto jointWidth = 0.035;
        const auto share = second.distance < 1e8 ? 0.5 * clamp01 (1.0 - (second.distance - first.distance) / jointWidth) : 0.0;

        const auto side = normalised (std::abs (n.y) < 0.95 ? cross ({ 0, 1, 0 }, n) : cross ({ 1, 0, 0 }, n));
        const auto open = 1.0 - std::min (0.9, hidden);
        const auto tag = group.front()->look.colour + 0.05 + 0.9 * open;    // 정수 부분이 색 번호, 소수 부분이 트인 정도
        std::size_t at = 0;

        for (const auto value : { p.x, p.y, p.z, n.x, n.y, n.z, side.x, side.y, side.z, p.x, p.y, p.z, static_cast<double> (group.front()->look.material), tag,
                                  static_cast<double> (first.bone), static_cast<double> (second.distance < 1e8 ? second.bone : first.bone), share })
            vertex.values[at++] = static_cast<float> (value);
    }

    // 4. 겉면을 지나는 모서리마다 네모 하나
    for (int z = 1; z + 1 < nz; ++z)
        for (int y = 1; y + 1 < ny; ++y)
            for (int x = 1; x + 1 < nx; ++x)
                for (int axis = 0; axis < 3; ++axis)
                {
                    const auto here = field[index (x, y, z)];
                    const auto next = field[index (x + (axis == 0), y + (axis == 1), z + (axis == 2))];

                    if ((here < 0.0f) == (next < 0.0f))
                        continue;

                    const auto cellAt = [&] (int u, int v)
                    {
                        return vertexOf[axis == 0 ? index (x, y - u, z - v) : axis == 1 ? index (x - u, y, z - v) : index (x - u, y - v, z)];
                    };

                    const std::array<std::int32_t, 4> corners { cellAt (0, 0), cellAt (1, 0), cellAt (1, 1), cellAt (0, 1) };

                    if (std::any_of (corners.begin(), corners.end(), [] (std::int32_t i) { return i < 0; })
                        || std::all_of (corners.begin(), corners.end(), [&vertices] (std::int32_t i) { return vertices[static_cast<std::size_t> (i)].buried; }))
                        continue;

                    for (const auto i : { 0, 1, 2, 0, 2, 3 })
                    {
                        const auto& values = vertices[static_cast<std::size_t> (corners[static_cast<std::size_t> (i)])].values;
                        mesh.data.insert (mesh.data.end(), values.begin(), values.end());
                    }
                }
}

} // namespace hvd
