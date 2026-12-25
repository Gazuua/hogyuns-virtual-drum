#pragma once

#include <array>
#include <cmath>
#include <cstdint>

namespace hvd
{

/** 3D 드럼(DrumScene, DrummerMotion)이 쓰는 벡터. 단위는 미터, y가 위, 드러머는 -z(객석)를 본다. */
struct Vec3
{
    double x = 0.0, y = 0.0, z = 0.0;
};

constexpr Vec3 operator+ (Vec3 a, Vec3 b) noexcept      { return { a.x + b.x, a.y + b.y, a.z + b.z }; }
constexpr Vec3 operator- (Vec3 a, Vec3 b) noexcept      { return { a.x - b.x, a.y - b.y, a.z - b.z }; }
constexpr Vec3 operator* (Vec3 a, double s) noexcept    { return { a.x * s, a.y * s, a.z * s }; }

constexpr double dot (Vec3 a, Vec3 b) noexcept          { return a.x * b.x + a.y * b.y + a.z * b.z; }
constexpr Vec3 cross (Vec3 a, Vec3 b) noexcept          { return { a.y * b.z - a.z * b.y, a.z * b.x - a.x * b.z, a.x * b.y - a.y * b.x }; }
inline double length (Vec3 a) noexcept                  { return std::sqrt (dot (a, a)); }
inline Vec3 normalised (Vec3 a) noexcept                { return a * (1.0 / length (a)); }
constexpr Vec3 mix (Vec3 a, Vec3 b, double t) noexcept  { return a * (1.0 - t) + b * t; }

/** 원점과 세 축. 물건을 놓는 자리와 방향. */
struct Frame
{
    Vec3 o, x { 1.0, 0.0, 0.0 }, y { 0.0, 1.0, 0.0 }, z { 0.0, 0.0, 1.0 };

    constexpr Vec3 direction (double a, double b, double c) const noexcept  { return x * a + y * b + z * c; }
    constexpr Vec3 at (double a, double b, double c) const noexcept         { return o + direction (a, b, c); }
};

/** y축이 up을 향하는 자리. x축은 hint 쪽으로 둔다. */
inline Frame makeFrame (Vec3 origin, Vec3 up, Vec3 hint) noexcept
{
    Frame f;
    f.o = origin;
    f.y = normalised (up);
    f.x = normalised (hint - f.y * dot (hint, f.y));
    f.z = cross (f.x, f.y);
    return f;
}

inline Frame makeFrame (Vec3 origin, Vec3 up) noexcept
{
    const auto y = normalised (up);
    return makeFrame (origin, up, std::abs (y.y) < 0.9 ? Vec3 { 0.0, 1.0, 0.0 } : Vec3 { 1.0, 0.0, 0.0 });
}

//==============================================================================
/** 4x4 행렬. OpenGL처럼 열부터 늘어놓는다. */
using Matrix = std::array<float, 16>;

inline constexpr Matrix identityMatrix { 1, 0, 0, 0,  0, 1, 0, 0,  0, 0, 1, 0,  0, 0, 0, 1 };

inline Matrix multiply (const Matrix& a, const Matrix& b) noexcept
{
    Matrix result {};

    for (std::size_t column = 0; column < 4; ++column)
        for (std::size_t row = 0; row < 4; ++row)
        {
            auto sum = 0.0;

            for (std::size_t k = 0; k < 4; ++k)
                sum += static_cast<double> (a[k * 4 + row]) * static_cast<double> (b[column * 4 + k]);

            result[column * 4 + row] = static_cast<float> (sum);
        }

    return result;
}

/** 축 셋과 원점을 그대로 담은 행렬 (물건 → 세계). */
inline Matrix matrixOf (Vec3 x, Vec3 y, Vec3 z, Vec3 origin) noexcept
{
    const auto f = [] (double v) { return static_cast<float> (v); };
    return { f (x.x), f (x.y), f (x.z), 0.0f,  f (y.x), f (y.y), f (y.z), 0.0f,
             f (z.x), f (z.y), f (z.z), 0.0f,  f (origin.x), f (origin.y), f (origin.z), 1.0f };
}

inline Matrix translated (Matrix m, Vec3 by) noexcept
{
    m[12] += static_cast<float> (by.x);
    m[13] += static_cast<float> (by.y);
    m[14] += static_cast<float> (by.z);
    return m;
}

/** point를 지나는 axis 둘레로 angle(라디안)만큼 돌린다. */
inline Matrix rotationAbout (Vec3 point, Vec3 axis, double angle) noexcept
{
    const auto [x, y, z] = normalised (axis);
    const auto c = std::cos (angle), s = std::sin (angle), t = 1.0 - c;
    const Vec3 cx { t * x * x + c, t * x * y + s * z, t * x * z - s * y };
    const Vec3 cy { t * x * y - s * z, t * y * y + c, t * y * z + s * x };
    const Vec3 cz { t * x * z + s * y, t * y * z - s * x, t * z * z + c };
    return matrixOf (cx, cy, cz, point - (cx * point.x + cy * point.y + cz * point.z));
}

inline Vec3 transform (const Matrix& m, Vec3 p) noexcept
{
    const auto row = [&m, p] (std::size_t i)
    {
        return static_cast<double> (m[i]) * p.x + static_cast<double> (m[4 + i]) * p.y + static_cast<double> (m[8 + i]) * p.z + static_cast<double> (m[12 + i]);
    };

    return { row (0), row (1), row (2) };
}

/** 보는 자리의 축들 → 보는 쪽 좌표로 바꾸는 행렬. z는 보는 방향의 반대. */
inline Matrix viewMatrix (Vec3 eye, Vec3 x, Vec3 y, Vec3 z) noexcept
{
    const auto f = [] (double v) { return static_cast<float> (v); };
    return { f (x.x), f (y.x), f (z.x), 0.0f,  f (x.y), f (y.y), f (z.y), 0.0f,
             f (x.z), f (y.z), f (z.z), 0.0f,  f (-dot (x, eye)), f (-dot (y, eye)), f (-dot (z, eye)), 1.0f };
}

/** 원근. tanX, tanY는 화면 절반의 탄젠트, shiftX, shiftY는 화면을 미는 양(-1 ~ 1의 좌표). */
inline Matrix perspective (double tanX, double tanY, double nearZ, double farZ, double shiftX = 0.0, double shiftY = 0.0) noexcept
{
    const auto f = [] (double v) { return static_cast<float> (v); };
    return { f (1.0 / tanX), 0.0f, 0.0f, 0.0f,  0.0f, f (1.0 / tanY), 0.0f, 0.0f,
             f (shiftX), f (shiftY), f ((farZ + nearZ) / (nearZ - farZ)), -1.0f,  0.0f, 0.0f, f (2.0 * farZ * nearZ / (nearZ - farZ)), 0.0f };
}

//==============================================================================
/** 사람이나 꽃가루를 흩뜨리는 난수. 언제 만들어도 같은 모습이 된다. */
class SteadyRandom
{
public:
    explicit SteadyRandom (std::uint32_t seed) noexcept : state (seed) {}

    /** 0 이상 1 미만. */
    double next() noexcept
    {
        state = static_cast<std::uint32_t> (static_cast<std::uint64_t> (state) * 1664525u + 1013904223u);
        return state / 4294967296.0;
    }

    /** -amount ~ amount. */
    double around (double amount) noexcept  { return (next() - 0.5) * 2.0 * amount; }

private:
    std::uint32_t state;
};

} // namespace hvd
