#pragma once

#include <array>
#include <vector>

#include "SceneMath.h"

namespace hvd
{

/** 3D 드럼 세트의 재질. 셰이더(app/SceneShaders.cpp)의 번호와 같다. */
enum class SceneMaterial : int
{
    sky = 0, head, shell, chrome, cymbal, black, felt, wood, floor, crowd, lamp, hoop, kickHead, redFelt, plate,
    skin, cloth, hair, paint    // 사람과 기타. 색은 물건 번호로 고른다 (셰이더의 색 표)
};

/** 손이나 발로 치는 것들. 북이 먼저, 심벌이 그다음. */
enum class ScenePiece : int
{
    snare = 0, tomHigh, tomMid, tomFloor, tomLow, kick,
    crash1, crash2, ride, china, crashBright, crashTrash, crashStack, hihat
};

constexpr int numScenePieces = 14;

constexpr bool isSceneCymbal (ScenePiece piece) noexcept    { return piece >= ScenePiece::crash1; }

/** 움직이는 부품. 놓인 자리 그대로의 메시를 pivot 둘레로 돌리거나 민다. */
enum class ScenePart : int
{
    crash1 = 0, crash2, ride, china, crashBright, crashTrash, crashStack, hihat,
    hihatRod,               // 위 심벌과 함께 오르내리는 봉과 클러치
    hihatBoard,             // 하이햇 발판
    rightBoard, rightBeater, leftBeater, leftBoard
};

constexpr int numSceneParts = 14;

/** 삼각형 목록. 꼭짓점 하나가 실수 14개: 자리 3, 법선 3, 접선 3, 물건 안의 자리 3, 재질, 물건 번호(소수 부분은 심벌의 빛깔). */
struct SceneMesh
{
    static constexpr int floatsPerVertex = 14;

    std::vector<float> data;

    int numVertices() const noexcept    { return static_cast<int> (data.size()) / floatsPerVertex; }
    Vec3 position (int vertex) const noexcept;
};

/** 되비친 빛을 어림할 때 쓰는 도형들. 북은 원통, 심벌은 원판으로 본다. */
struct SceneCylinder
{
    Vec3 top;               // 윗면의 가운데
    double radius = 0.0;
    Vec3 axis;              // 몸통에서 윗면 쪽
    double depth = 0.0;
};

struct SceneDisc
{
    Vec3 centre;
    double radius = 0.0;
    Vec3 normal;
    int object = 0;         // 자기 자신은 비추지 않게 하는 물건 번호
};

/** 심벌의 옆모습. */
struct CymbalShape
{
    double radius = 0.0, bellRadius = 0.0, bellHeight = 0.0, bow = 0.0;
    bool china = false;     // 끝이 위로 말려 있다

    /** 가운데 구멍에서 r만큼 떨어진 곳의 높이 (꼭대기가 0, 아래로 음수). */
    double heightAt (double r) const noexcept;
};

/** 드러머 자리에서 보는 3D 드럼 세트: 모양, 재질, 자리. 그림은 app/SceneRenderer가, 움직임은 DrummerMotion이 맡는다.
    자리는 정해져 있고 킷의 드럼 배치(view)를 따르지 않는다. 페달은 트윈(두 발)이다. */
class DrumScene
{
public:
    DrumScene();

    /** 친 자리를 정할 때 쓰는 것. 북은 헤드의 가운데와 반지름, 심벌은 구멍의 자리와 반지름. */
    struct Spot
    {
        Vec3 centre;
        Vec3 normal { 0.0, 1.0, 0.0 };
        double radius = 0.0;
        CymbalShape shape;      // 심벌만
    };

    struct Part
    {
        SceneMesh mesh;
        SceneMesh shadowMesh;   // 심벌: 그림자를 드리울 때 쓰는 성긴 모양. 비어 있으면 mesh를 쓴다
        Vec3 pivot;
        int bakedLayer = -1;    // 심벌: 되비친 빛을 구워 둘 그림 (서로 가리는 심벌은 다른 장에 둔다). 아니면 -1
        Vec3 axis;              // 발판: 경첩의 축. down만큼 돌리면 끝까지 밟은 것이다
        double down = 0.0;      // 발판: 끝까지 밟은 각도 (부호까지)
    };

    const Spot& getSpot (ScenePiece piece) const noexcept    { return spots[static_cast<std::size_t> (piece)]; }
    const Part& getPart (ScenePart part) const noexcept      { return parts[static_cast<std::size_t> (part)]; }

    std::array<Part, numSceneParts> parts;
    SceneMesh fixed;            // 안 움직이는 것 전부 (북, 스탠드, 바닥)
    SceneMesh stick;            // 스틱 하나. 원점이 팁, +y가 손잡이 쪽
    std::vector<SceneCylinder> cylinders;
    std::vector<SceneDisc> discs;

    static constexpr double stickLength = 0.407;

private:
    std::array<Spot, numScenePieces> spots;
};

} // namespace hvd
