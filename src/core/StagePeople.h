#pragma once

#include <array>
#include <vector>

#include "BodySculpt.h"
#include "DrummerMotion.h"

namespace hvd
{

/** 뼈마다의 행렬 (놓인 자세 → 움직인 자세). */
using BonePose = std::vector<Matrix>;

/** 두 마디 팔다리의 꺾이는 자리: start에서 end까지를 길이 a, b로 잇고 pole 쪽으로 꺾는다. 닿지 않으면 곧게 편다. */
Vec3 bendJoint (Vec3 start, Vec3 end, double a, double b, Vec3 pole) noexcept;

//==============================================================================
/** 드럼 앞에 서서 객석을 보는 연주자 하나. 드러머 자리에서는 뒷모습이 보인다. */
class BandMember
{
public:
    enum class Role { singer, guitarist, bassist };

    explicit BandMember (Role role);

    /** beat: 박 번호(소수), energy: 곡의 세기 (0 잔잔함 ~ 1 몰아침). */
    BonePose poseAt (double beat, double energy) const;

    Vec3 getPlace() const noexcept    { return place; }

    SkinnedMesh mesh;

    enum Bone
    {
        pelvis = 0, chest, head,
        leftUpperArm, leftForearm, leftHand, rightUpperArm, rightForearm, rightHand,
        leftThigh, leftShin, leftFoot, rightThigh, rightShin, rightFoot,
        hairTail, instrument,
        numBones
    };

private:
    void sculpt();

    Role role;
    Vec3 place;             // 무대에서 선 자리
    double facing = 0.0;    // 몸을 돌린 각도 (양수면 왼쪽)
    std::array<Frame, numBones> rest;
};

//==============================================================================
/** 드러머의 팔과 다리. 카메라가 드러머의 눈이라 몸통과 머리는 그리지 않는다. */
class DrummerBody
{
public:
    DrummerBody();

    struct Pose
    {
        std::array<BonePose, 2> arms, legs;     // 왼쪽, 오른쪽. 팔: 위팔, 아래팔, 손. 다리: 허벅지, 정강이, 발
    };

    Pose poseAt (const DrummerMotion& motion, const DrumScene& scene, const DrummerMotion::Pose& drums, double seconds) const;

    std::array<SkinnedMesh, 2> arms, legs;

private:
    /** 왼발이 트윈 페달에 가 있는 정도 (0이면 하이햇 페달). */
    static double leftFootOnKick (const DrummerMotion& motion, double seconds) noexcept;

    std::array<std::array<Frame, 3>, 2> armRest, legRest;
};

//==============================================================================
/** 관객 한 사람을 이루는 모양들. 멀리 작게 보여 성기게 빚는다. StageShow::fanAt의 행렬로 놓는다. */
struct CrowdMeshes
{
    CrowdMeshes();

    static constexpr int numShapes = 3;

    /** 어깨 사이가 원점이고 얼굴은 무대(+z) 쪽이다. 앞의 셋은 가까운 줄, 뒤의 셋은 같은 모양을 더 성기게 빚은 것. */
    std::array<SkinnedMesh, numShapes * 2> figures;
    SkinnedMesh arm;                        // 어깨가 원점이고 +y로 뻗은 팔
    SkinnedMesh stick;                      // 그 손에 쥔 응원봉의 빛나는 부분
    SkinnedMesh lamp;                       // 무대 조명의 전구
};

} // namespace hvd
