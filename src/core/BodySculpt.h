#pragma once

#include <vector>

#include "DrumScene.h"

namespace hvd
{

/** 뼈대를 따라 휘는 메시. 꼭짓점 하나가 실수 17개: SceneMesh의 14개, 그리고 뼈 둘의 번호와 둘째 뼈의 몫. */
struct SkinnedMesh
{
    static constexpr int floatsPerVertex = 17;

    std::vector<float> data;

    int numVertices() const noexcept    { return static_cast<int> (data.size()) / floatsPerVertex; }

    /** 다른 메시를 이어 붙인다. */
    void append (const SkinnedMesh& other)    { data.insert (data.end(), other.data.begin(), other.data.end()); }
};

/** 사람과 악기를 빚는다: 끝이 둥근 막대, 타원체, 얇은 판을 찰흙처럼 이어 붙인 덩어리를 삼각형으로 바꾼다.

    덩어리마다 뼈와 재질이 있다. 관절에서는 가까운 두 뼈를 섞어 매끈하게 휜다.
    재질과 색이 같은 덩어리끼리만 섞이고, 다른 것과는 겹쳐 놓인다 (소매와 팔, 머리카락과 얼굴의 경계가 또렷하다). */
class BodySculpt
{
public:
    struct Look
    {
        int bone = 0;
        SceneMaterial material = SceneMaterial::skin;
        int colour = 0;             // 셰이더의 색 표 번호 (천, 머리카락, 칠)
        double blend = 0.02;        // 앞서 놓은 덩어리와 섞이는 폭. 0이면 뚜렷한 이음매
    };

    /** a에서 b까지의 둥근 막대. flat 방향의 두께는 flatness배로 줄인다. */
    void limb (Vec3 a, Vec3 b, double radiusA, double radiusB, const Look& look, Vec3 flat = { 0, 0, 1 }, double flatness = 1.0);

    /** 타원체. frame의 축마다 반지름이 다르다. */
    void ellipsoid (const Frame& frame, Vec3 radii, const Look& look);

    /** 모서리가 둥근 상자. */
    void slab (const Frame& frame, Vec3 size, double rounding, const Look& look);

    /** 판판하게 켠 나무 (기타의 몸통): a에서 b까지의 둥근 막대 모양을 normal 방향으로 thickness만큼 켠 것. */
    void plate (Vec3 a, Vec3 b, double radiusA, double radiusB, Vec3 normal, double thickness, double rounding, const Look& look);

    /** 아래로 퍼지는 원뿔 (치마). top에서 bottom까지 곧게 넓어지고 밑은 평평하다. */
    void flare (Vec3 top, Vec3 bottom, double radiusTop, double radiusBottom, double flatness, const Look& look);

    /** 삼각형으로 바꾼다. cell은 칸의 크기(미터). */
    SkinnedMesh build (double cell) const;

    /** 바깥에서의 거리 어림 (안쪽은 음수). */
    double distanceAt (Vec3 p) const noexcept;

private:
    struct Piece
    {
        enum class Shape { limb, ellipsoid, slab, plate, flare } shape;
        Vec3 a, b;
        double ra = 0.0, rb = 0.0;
        Vec3 flat;
        double flatness = 1.0;
        Frame frame;
        Vec3 radii;
        Look look;

        double distanceTo (Vec3 p) const noexcept;
        double reach() const noexcept;      // 가운데에서 가장 먼 곳까지
        Vec3 centre() const noexcept;
    };

    using Group = std::vector<const Piece*>;

    static double distanceTo (const Group& group, Vec3 p) noexcept;
    static Vec3 gradientOf (const Group& group, Vec3 p, double step) noexcept;
    void buildGroup (const Group& group, double cell, SkinnedMesh& mesh) const;

    std::vector<Piece> pieces;
};

} // namespace hvd
