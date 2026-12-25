#pragma once

#include <array>
#include <optional>
#include <string>
#include <string_view>
#include <vector>

#include "DrumScene.h"
#include "TempoMap.h"

namespace hvd
{

/** 친 기록 하나. 시각은 영상의 초 (음수면 영상이 시작하기 전). */
struct SceneHit
{
    double seconds = 0.0;
    std::string pad;            // 패드 id
    double velocity = 1.0;
    int key = -1;               // 누른 키. 모르면 -1. 킥에서 어느 발인지 가르는 데 쓴다
};

/** 이 시각부터 하이햇이 열린 정도 (hihatOpenness의 값: 닫힘 0, 반열림 0.45, 열림 1). */
struct SceneHatMove
{
    double seconds = 0.0;
    double openness = 0.0;
};

/** 울리는 심벌을 잡았다. */
struct SceneChoke
{
    double seconds = 0.0;
    std::string pad;
};

/** 3D 드러머의 움직임: 친 기록에서 두 스틱, 두 비터, 발판, 심벌의 흔들림과 몸의 그루브를 만든다.

    소리가 나는 순간에 스틱의 팁과 비터가 정확히 닿는다. 어느 시각이든 바로 구할 수 있어(앞 프레임이 필요 없다)
    한 프레임 안에서 여러 순간을 그려 움직임을 번지게 할 수 있다.

    - 손: 기록에 어느 손인지가 없어서, 옮겨 다니는 빠르기와 자리(하이햇은 오른손, 스네어는 왼손 …)로 짐작해 나눈다.
    - 휘두르기: 팔이 먼저 올라갔다 내려오고 스틱이 채찍처럼 뒤따른다. 틈이 길수록, 센 박일수록 크게 휘두른다.
      이어 치는 하이햇이나 라이드는 박에 놓인 것을 크게, 사이의 것은 손목을 든 채 가볍게 쳐서 팔이 박을 탄다.
    - 몸: 치는 동안 박마다 어깨가 오르내리고 뒤꿈치가 들썩인다. 팔을 들면 그쪽 어깨도 따라 올라간다.
    - 발: 트윈 페달. 가장 많이 쓴 킥 키가 오른발, 다른 킥 키가 왼발이다. 한 키로 아주 빠르게 이어 치면 두 발로 번갈아 밟는다. */
class DrummerMotion
{
public:
    enum Side { left = 0, right = 1 };

    /** rightKickKey: 오른발로 볼 킥 키 (mostUsedKickKey). hits와 moves, chokes는 시각 순서가 아니어도 된다.
        beats: 영상의 시각에 맞춘 박 격자. 없으면 120 BPM으로 본다. */
    DrummerMotion (const DrumScene& scene, std::vector<SceneHit> hits, int rightKickKey,
                   std::vector<SceneHatMove> hatMoves = {}, const std::vector<SceneChoke>& chokes = {}, TempoMap beats = {});

    struct Pose
    {
        std::array<Matrix, numSceneParts> parts;
        std::array<Matrix, 2> sticks;               // 왼손, 오른손. 원점이 팁, y축이 손잡이 쪽, x축이 드러머의 오른쪽
        std::array<Vec3, 2> shoulders;              // 왼쪽, 오른쪽 어깨
        std::array<double, 2> pivots {};            // 스틱을 젖힐 때 손가락 사이에서 돌아간 각도. 손목은 그만큼 덜 젖혀진다
        std::array<double, 2> heels {};             // 뒤꿈치를 든 정도 (0 디딤 ~ 1 킥을 밟기 직전)
    };

    Pose poseAt (double seconds) const;

    /** 스틱이 닿는 순간. */
    struct Contact
    {
        double seconds = 0.0;
        double velocity = 0.0;
        bool resting = false;       // 치는 것이 아니라 쉬는 자리
        Vec3 tip, direction, grip;  // 팁의 자리, 손잡이 쪽 방향, 쥔 자리
        int piece = -1;             // 친 것 (ScenePiece). 쉬는 자리면 -1
        double power = 0.0;         // 얼마나 크게 휘둘러 치는지 (0 ~ 1)
    };

    struct Step
    {
        double seconds = 0.0;
        double velocity = 0.0;
    };

    /** 그 손이 거치는 자리들, 그 발이 밟는 때들 (시각 순서). */
    const std::vector<Contact>& getContacts (Side side) const noexcept    { return hands[side]; }
    const std::vector<Step>& getSteps (Side side) const noexcept          { return feet[side]; }

    /** 가만히 앉아 있을 때의 어깨. */
    static constexpr Vec3 restingShoulder (Side side) noexcept    { return { side == left ? -0.21 : 0.21, 1.07, 0.62 }; }

    /** 비터가 헤드에 닿은 자세일 때의 각도(라디안). 놓인 메시는 곧게 서 있다. */
    static constexpr double beaterHitAngle = -17.0 * 3.14159265358979323846 / 180.0;

private:
    struct Swing { double seconds, amount; Vec3 axis; double stopped; };
    struct HatChange { double seconds, gap; };

    struct Hand
    {
        Matrix stick;
        Vec3 place;             // 스틱을 들지 않았다면 손이 있을 자리
        double raised = 0.0;    // 거기서 들어 올린 높이
        double pivot = 0.0;
    };

    /** 이어 치는 것 가운데 박에 놓인 것과 사이의 것을 갈라 힘을 정하고, 사이의 것은 손목을 든 자세로 바꾼다. */
    void shapeStrokes (std::vector<Contact>& contacts) const;

    Hand handAt (Side side, double seconds) const;
    double heelAt (Side side, double seconds) const;
    double bounceAt (double seconds) const noexcept;        // 0 박 위 ~ 1 박과 박 사이
    double driveAt (double seconds) const noexcept;         // 몸을 흔드는 정도. 치지 않는 동안에는 잦아든다
    double pressAt (Side side, double seconds) const;       // 0 들림 ~ 1 끝까지 밟음 (조금 넘치기도 한다)
    double hatGapAt (double seconds) const;
    Vec3 swingAt (int piece, double seconds) const;         // 축 × 각도

    const DrumScene& scene;
    std::array<std::vector<Contact>, 2> hands;
    std::array<std::vector<Step>, 2> feet;
    std::vector<double> strokes;            // 손발이 친 때 (시각 순서)
    std::vector<HatChange> hatChanges;
    TempoMap beats;
    std::array<std::vector<Swing>, numScenePieces> swings;
};

/** 3D 그림에서 이 패드를 어디에 칠지: 북이나 심벌, 심벌이면 어디쯤인지. 그릴 자리가 없는 패드면 없음. */
struct SceneTarget
{
    ScenePiece piece = ScenePiece::snare;
    double reach = 0.0;             // 심벌: 가운데에서 끝까지의 몫
    double stickAngle = 9.5;        // 스틱이 면과 이루는 각도(도)
    double leftCost = 0.0, rightCost = 0.0;    // 그 손으로 칠 때의 불편함
    bool foot = false;              // 발로 내는 소리 (킥, 하이햇 페달, 풋 스플래시)
    double hatOpenness = 0.0;       // 하이햇: 칠 때 열린 정도
};

std::optional<SceneTarget> sceneTargetOf (std::string_view padId);

/** 킥을 가장 많이 친 키. 없으면 -1. */
int mostUsedKickKey (const std::vector<SceneHit>& hits);

} // namespace hvd
