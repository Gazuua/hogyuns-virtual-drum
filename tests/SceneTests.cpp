// 코어 자동 테스트: 3D 드럼 세트의 모양(DrumScene), 드러머의 움직임(DrummerMotion), 사람(BodySculpt, StagePeople), 연출(StageShow).

#include "CoreTestList.h"
#include "CoreTestSupport.h"

#include "core/DrummerMotion.h"
#include "core/StagePeople.h"
#include "core/StageShow.h"
#include "core/StandardPads.h"

namespace coretests
{

namespace
{

using hvd::DrummerMotion;
using hvd::ScenePart;
using hvd::ScenePiece;
using hvd::Vec3;

/** 세트를 짓는 데 0.1초쯤 걸려 한 번만 짓는다. */
const hvd::DrumScene& sharedScene()
{
    static const hvd::DrumScene scene;
    return scene;
}

/** 면 위의 높이. 면의 테두리 밖이면 아주 큰 값. */
double heightOver (const hvd::DrumScene::Spot& spot, Vec3 p)
{
    const auto from = p - spot.centre;
    const auto height = dot (from, spot.normal);
    return hvd::length (from - spot.normal * height) < spot.radius ? height : 1e9;
}

double tipErrorAt (const DrummerMotion& motion, DrummerMotion::Side side, const DrummerMotion::Contact& contact)
{
    const auto stick = motion.poseAt (contact.seconds).sticks[static_cast<std::size_t> (side)];
    return hvd::length (hvd::transform (stick, {}) - contact.tip);
}

/** 비터의 펠트 끝이 킥 헤드에서 떨어진 거리 (뚫었으면 음수). */
double beaterGapAt (const DrummerMotion& motion, ScenePart beater, double seconds)
{
    const auto& scene = sharedScene();
    const auto& mesh = scene.getPart (beater).mesh;
    const auto matrix = motion.poseAt (seconds).parts[static_cast<std::size_t> (beater)];
    const auto& head = scene.getSpot (ScenePiece::kick);
    auto nearest = 1e9;

    for (int i = 0; i < mesh.numVertices(); ++i)
        nearest = std::min (nearest, dot (hvd::transform (matrix, mesh.position (i)) - head.centre, head.normal));

    return nearest;
}

} // namespace

void testDrumScene()
{
    const auto& scene = sharedScene();

    // 모든 부품에 모양이 있고, 수가 모두 유한하고, 법선이 짧거나 길지 않다 (비스듬한 나비너트의 모서리만 1에서 조금 벗어난다).
    auto finite = true, unit = true, filled = scene.fixed.numVertices() > 0 && scene.stick.numVertices() > 0;

    const auto look = [&] (const hvd::SceneMesh& mesh)
    {
        filled = filled && mesh.numVertices() > 0 && mesh.numVertices() % 3 == 0;

        for (std::size_t i = 0; i < mesh.data.size(); i += hvd::SceneMesh::floatsPerVertex)
        {
            for (std::size_t k = 0; k < hvd::SceneMesh::floatsPerVertex; ++k)
                finite = finite && std::isfinite (mesh.data[i + k]);

            unit = unit && std::abs (std::hypot (mesh.data[i + 3], mesh.data[i + 4], mesh.data[i + 5]) - 1.0f) < 0.3f;
        }
    };

    look (scene.fixed);
    look (scene.stick);

    for (const auto& part : scene.parts)
        look (part.mesh);

    CHECK (filled);
    CHECK (finite);
    CHECK (unit);
    CHECK (scene.cylinders.size() == 6 && scene.discs.size() == 8);

    // 심벌만 되비친 빛을 미리 그려 두고, 그림자용 성긴 모양이 있다.
    for (int i = 0; i < hvd::numSceneParts; ++i)
    {
        const auto& part = scene.parts[static_cast<std::size_t> (i)];
        const auto cymbal = i <= static_cast<int> (ScenePart::hihat);
        CHECK ((part.bakedLayer >= 0) == cymbal && part.shadowMesh.data.empty() != cymbal);
    }

    // 발판은 끝까지 밟아도 바닥을 뚫지 않는다.
    for (const auto board : { ScenePart::hihatBoard, ScenePart::leftBoard, ScenePart::rightBoard })
    {
        const auto& part = scene.getPart (board);
        const auto pressed = hvd::rotationAbout (part.pivot, part.axis, part.down);
        auto lowest = 1e9, before = 1e9;

        for (int i = 0; i < part.mesh.numVertices(); ++i)
        {
            lowest = std::min (lowest, hvd::transform (pressed, part.mesh.position (i)).y);
            before = std::min (before, part.mesh.position (i).y);
        }

        CHECK (lowest > 0.0 && before > 0.0);
    }
}

void testSceneTargets()
{
    // 표준 패드는 모두 칠 자리가 있다.
    for (const auto& pad : hvd::standardPads)
        CHECK (hvd::sceneTargetOf (pad.id).has_value());

    const auto pieceOf = [] (const char* pad) { const auto target = hvd::sceneTargetOf (pad); return target.has_value() ? static_cast<int> (target->piece) : -1; };
    CHECK (pieceOf ("kick") == static_cast<int> (ScenePiece::kick) && hvd::sceneTargetOf ("kick")->foot);
    CHECK (pieceOf ("tom_low") == static_cast<int> (ScenePiece::tomLow));
    CHECK (pieceOf ("ride_bell") == static_cast<int> (ScenePiece::ride));
    CHECK (hvd::sceneTargetOf ("hihat_pedal")->foot && ! hvd::sceneTargetOf ("hihat_open")->foot);

    // 이름이 다른 패드는 악기를 짐작한다.
    CHECK (pieceOf ("Kick_2") == static_cast<int> (ScenePiece::kick));
    CHECK (pieceOf ("clap") == static_cast<int> (ScenePiece::snare));
    CHECK (pieceOf ("tom2") == static_cast<int> (ScenePiece::tomMid));
    CHECK (pieceOf ("splash_small") == static_cast<int> (ScenePiece::crash1));
    CHECK (pieceOf ("china_18") == static_cast<int> (ScenePiece::china));
    CHECK (hvd::sceneTargetOf ("hat_foot")->foot && hvd::sceneTargetOf ("hh_open_2")->hatOpenness == 1.0);

    // 그릴 자리가 없는 것
    CHECK (pieceOf ("cowbell") < 0 && pieceOf ("snare_buzz") < 0);
}

void testDrummerFeet()
{
    constexpr auto mainKey = 5, otherKey = 9;
    std::vector<hvd::SceneHit> hits;

    // 0.4초마다: 주 키, 다른 키, 주 키. 그 뒤 주 키 하나로 0.1초마다 여섯 번.
    hits.push_back ({ 0.0, "kick", 1.0, mainKey });
    hits.push_back ({ 0.4, "kick", 1.0, otherKey });
    hits.push_back ({ 0.8, "kick", 1.0, mainKey });

    for (int i = 0; i < 6; ++i)
        hits.push_back ({ 2.0 + 0.1 * i, "kick", 1.0, mainKey });

    CHECK (hvd::mostUsedKickKey (hits) == mainKey);
    CHECK (hvd::mostUsedKickKey ({ { 0.0, "snare", 1.0, 3 }, { 0.1, "kick", 1.0, -1 } }) == -1);

    const DrummerMotion motion (sharedScene(), hits, mainKey);
    const auto& left = motion.getSteps (DrummerMotion::left);
    const auto& right = motion.getSteps (DrummerMotion::right);
    CHECK (left.size() == 4 && right.size() == 5);                       // 다른 키 하나와 빠른 여섯 번의 절반
    CHECK (left.front().seconds == 0.4 && right.front().seconds == 0.0);
    CHECK (right[2].seconds == 2.0 && left[1].seconds == 2.0 + 0.1);     // 빠르면 두 발로 번갈아

    // 소리가 나는 순간에 비터가 헤드에 닿고, 뚫지 않는다. 쉬는 비터는 떨어져 있다.
    for (const auto& [steps, beater] : { std::pair { &left, ScenePart::leftBeater }, std::pair { &right, ScenePart::rightBeater } })
        for (const auto& step : *steps)
            CHECK (std::abs (beaterGapAt (motion, beater, step.seconds)) < 0.004);

    CHECK (beaterGapAt (motion, ScenePart::rightBeater, 1.4) > 0.05);
    CHECK (beaterGapAt (motion, ScenePart::leftBeater, 0.0) > 0.05);

    // 어느 키인지 모르는 킥은 오른발이다.
    const DrummerMotion unknown (sharedScene(), { { 0.0, "kick", 1.0, -1 }, { 1.0, "kick", 1.0, -1 } }, mainKey);
    CHECK (unknown.getSteps (DrummerMotion::right).size() == 2 && unknown.getSteps (DrummerMotion::left).empty());
}

void testDrummerHands()
{
    // 여러 악기를 돌아다니는 빠른 연주: 8분음표 하이햇에 스네어, 필인, 크래시.
    std::vector<hvd::SceneHit> hits;
    const char* const fill[] = { "snare", "snare", "tom_high", "tom_high", "tom_mid", "tom_mid", "tom_floor", "tom_low" };

    for (int i = 0; i < 16; ++i)
    {
        hits.push_back ({ 0.2 * i, "hihat_closed", 0.9, -1 });

        if (i % 4 == 2)
            hits.push_back ({ 0.2 * i, "snare", 1.0, -1 });
    }

    for (int i = 0; i < 8; ++i)
        hits.push_back ({ 3.2 + 0.1 * i, fill[i], 1.0, -1 });

    hits.push_back ({ 4.0, "crash1", 1.0, -1 });
    hits.push_back ({ 4.0, "crash2", 1.0, -1 });
    hits.push_back ({ 7.5, "ride", 0.8, -1 });

    const auto& scene = sharedScene();
    const DrummerMotion motion (scene, hits, -1);
    auto strokes = 0;
    auto worst = 0.0;

    for (const auto side : { DrummerMotion::left, DrummerMotion::right })
    {
        auto last = -100.0;

        for (const auto& contact : motion.getContacts (side))
        {
            CHECK (contact.seconds >= last);    // 시각 순서이고, 한 손이 같은 순간에 둘을 치지 않는다
            CHECK (contact.resting || contact.seconds > last);
            last = contact.seconds;

            if (contact.resting)
                continue;

            ++strokes;
            worst = std::max (worst, tipErrorAt (motion, side, contact));
        }
    }

    CHECK (strokes == static_cast<int> (hits.size()));
    CHECK (worst < 1e-6);    // 소리가 나는 순간에 팁이 정확히 닿는다

    // 하이햇에 스네어가 겹치면 하이햇은 오른손, 스네어는 왼손이다.
    const auto pieceAt = [&motion] (DrummerMotion::Side side, double seconds)
    {
        for (const auto& contact : motion.getContacts (side))
            if (! contact.resting && std::abs (contact.seconds - seconds) < 1e-9)
                return contact.piece;

        return -1;
    };

    CHECK (pieceAt (DrummerMotion::right, 0.4) == static_cast<int> (ScenePiece::hihat) && pieceAt (DrummerMotion::left, 0.4) == static_cast<int> (ScenePiece::snare));
    CHECK (pieceAt (DrummerMotion::left, 4.0) == static_cast<int> (ScenePiece::crash1) && pieceAt (DrummerMotion::right, 4.0) == static_cast<int> (ScenePiece::crash2));

    // 북을 뚫지 않는다: 팁은 어느 순간에도 헤드 아래로 내려가지 않는다. 스틱은 길이가 그대로다.
    auto lowest = 1e9, shortest = 1e9, longest = 0.0;

    for (int i = 0; i < 2400; ++i)
    {
        const auto pose = motion.poseAt (-0.5 + i / 240.0);

        for (const auto& stick : pose.sticks)
        {
            const auto tip = hvd::transform (stick, {}), end = hvd::transform (stick, { 0, hvd::DrumScene::stickLength, 0 });
            shortest = std::min (shortest, hvd::length (end - tip));
            longest = std::max (longest, hvd::length (end - tip));

            for (const auto piece : { ScenePiece::snare, ScenePiece::tomHigh, ScenePiece::tomMid, ScenePiece::tomFloor, ScenePiece::tomLow })
            {
                const auto height = heightOver (scene.getSpot (piece), tip);

                if (height > -0.2)    // 그보다 아래는 북의 밖(밑)이다
                    lowest = std::min (lowest, height);
            }
        }
    }

    CHECK (lowest > -0.001);
    CHECK (std::abs (shortest - hvd::DrumScene::stickLength) < 1e-4 && std::abs (longest - hvd::DrumScene::stickLength) < 1e-4);

    // 아무것도 치지 않아도 자세가 있다.
    const DrummerMotion idle (scene, {}, -1);
    CHECK (std::isfinite (idle.poseAt (1.0).sticks[0][13]) && idle.poseAt (1.0).parts[0] == hvd::identityMatrix);
}

void testDrummerGroove()
{
    // 120 BPM: 8분음표 하이햇에 2·4박 스네어, 1·3박 킥
    std::vector<hvd::SceneHit> hits;

    for (int i = 0; i < 32; ++i)
        hits.push_back ({ 1.0 + 0.25 * i, "hihat_closed", 0.9, -1 });

    for (int i = 0; i < 16; ++i)
        hits.push_back ({ 1.0 + 0.5 * i, i % 2 == 0 ? "kick" : "snare", 1.0, i % 2 == 0 ? 1 : 2 });

    const auto& scene = sharedScene();
    const DrummerMotion motion (scene, hits, 1, {}, {}, hvd::TempoMap (120.0, 1.0));

    // 치기 전에 손과 팁이 가장 높이 오르는 높이
    const auto swingBefore = [&motion] (DrummerMotion::Side side, double hit, double from)
    {
        auto hand = 0.0, tip = 0.0;
        const auto at = [&motion, side] (double t, double along) { return hvd::transform (motion.poseAt (t).sticks[side], { 0, along, 0 }).y; };

        for (auto t = from; t < hit; t += 0.005)
        {
            hand = std::max (hand, at (t, 0.30) - at (hit, 0.30));
            tip = std::max (tip, at (t, 0.0) - at (hit, 0.0));
        }

        return std::pair { hand, tip };
    };

    // 스네어 백비트는 크게 들어 내려친다. 하이햇은 박에 놓인 것이 사이의 것보다 크다.
    const auto backbeat = swingBefore (DrummerMotion::left, 3.5, 3.0);
    const auto onBeat = swingBefore (DrummerMotion::right, 4.0, 3.75), between = swingBefore (DrummerMotion::right, 4.25, 4.0);
    CHECK (backbeat.first > 0.28 && backbeat.second > 0.50);
    CHECK (onBeat.first > 0.12 && onBeat.second > 0.35 && onBeat.second > between.second + 0.08);

    // 스틱은 튀거나 제 축으로 뒤집히지 않는다.
    auto turned = 0.0, fastest = 0.0;
    std::array<Vec3, 2> rightBefore, tipBefore;
    constexpr auto step = 1.0 / 480.0;

    for (int i = 0; i < 480 * 11; ++i)
    {
        const auto drums = motion.poseAt (-0.5 + i * step);

        for (std::size_t side = 0; side < 2; ++side)
        {
            const auto tip = hvd::transform (drums.sticks[side], {}), right = hvd::transform (drums.sticks[side], { 1, 0, 0 }) - tip;

            if (i > 0)
            {
                turned = std::max (turned, hvd::length (right - rightBefore[side]));
                fastest = std::max (fastest, hvd::length (tip - tipBefore[side]) / step);
            }

            rightBefore[side] = right;
            tipBefore[side] = tip;
        }
    }

    CHECK (turned < 0.15);
    CHECK (fastest > 12.0 && fastest < 27.0);

    // 다 치고 난 뒤에도 박마다 까딱인다.
    auto low = 1e9, high = -1e9;

    for (auto t = 11.0; t < 12.0; t += 0.02)
    {
        const auto y = hvd::transform (motion.poseAt (t).sticks[0], {}).y;
        low = std::min (low, y);
        high = std::max (high, y);
    }

    CHECK (high - low > 0.03 && high - low < 0.25);
}

void testDrummerCymbals()
{
    const auto& scene = sharedScene();
    const std::vector<hvd::SceneHit> hits { { 1.0, "crash1", 1.0, -1 }, { 3.0, "hihat_open", 1.0, -1 } };
    const std::vector<hvd::SceneHatMove> moves { { -4.0, 0.45 }, { 5.0, 0.0 } };
    const DrummerMotion free (scene, hits, -1, moves), held (scene, hits, -1, moves, { { 1.3, "crash1" } });

    // 심벌의 끝이 놓인 자리에서 벗어난 거리
    const auto moved = [&scene] (const DrummerMotion& motion, double seconds)
    {
        const auto& spot = scene.getSpot (ScenePiece::crash1);
        const auto edge = spot.centre + hvd::makeFrame (spot.centre, spot.normal, { 1, 0, 0 }).direction (0, 0, spot.radius);
        return hvd::length (hvd::transform (motion.poseAt (seconds).parts[static_cast<std::size_t> (ScenePart::crash1)], edge) - edge);
    };

    const auto widest = [&moved] (const DrummerMotion& motion, double from, double to)
    {
        auto most = 0.0;

        for (auto t = from; t < to; t += 0.01)
            most = std::max (most, moved (motion, t));

        return most;
    };

    CHECK (moved (free, 0.9) < 1e-9);
    CHECK (widest (free, 1.0, 1.5) > 0.02);
    CHECK (widest (free, 1.7, 2.5) > 0.01 && widest (held, 1.7, 2.5) < 1e-4);    // 잡으면 멈춘다

    // 하이햇은 페달과 친 패드를 따라 벌어진다: 반열림 → 열림 → 닫힘
    const auto raised = [] (const DrummerMotion& motion, double seconds)
    {
        return motion.poseAt (seconds).parts[static_cast<std::size_t> (ScenePart::hihatRod)][13];
    };

    CHECK (std::abs (raised (free, 0.0f) - 0.010f) < 1e-6f);
    CHECK (std::abs (raised (free, 3.0) - 0.028f) < 1e-6f);
    CHECK (std::abs (raised (free, 5.1)) < 1e-6f);

    // 풋 스플래시: 활짝 벌어졌다가 반열림으로 돌아온다.
    const DrummerMotion splash (scene, { { 1.0, "hihat_splash", 0.8, -1 } }, -1, { { 0.5, 0.0 } });
    CHECK (raised (splash, 0.8) < 1e-6f && std::abs (raised (splash, 1.05) - 0.028f) < 1e-6f && std::abs (raised (splash, 1.5) - 0.010f) < 1e-6f);
}

void testBodySculpt()
{
    // 반지름 0.1의 공: 겉면의 점이 모두 그 거리에 있고 법선이 바깥을 본다.
    hvd::BodySculpt ball;
    ball.ellipsoid ({ { 1, 2, 3 }, { 1, 0, 0 }, { 0, 1, 0 }, { 0, 0, 1 } }, { 0.1, 0.1, 0.1 }, { 4, hvd::SceneMaterial::skin, 0, 0.0 });
    const auto mesh = ball.build (0.01);
    auto worst = 0.0, inward = 0.0;
    auto sameBone = true;

    for (std::size_t i = 0; i < mesh.data.size(); i += hvd::SkinnedMesh::floatsPerVertex)
    {
        const auto* v = mesh.data.data() + i;
        const auto from = Vec3 { v[0], v[1], v[2] } - Vec3 { 1, 2, 3 };
        worst = std::max (worst, std::abs (hvd::length (from) - 0.1));
        inward = std::min (inward, dot (from, { v[3], v[4], v[5] }));
        sameBone = sameBone && v[14] == 4.0f && v[15] == 4.0f && v[16] == 0.0f;
    }

    CHECK (mesh.numVertices() > 300 && mesh.numVertices() % 3 == 0);
    CHECK (worst < 0.001 && inward >= 0.0 && sameBone);

    // 뼈가 다른 두 막대는 이음매에서 반반, 끝에서는 제 뼈만 따른다. 재질이 다르면 겹이 따로다.
    hvd::BodySculpt arm;
    arm.limb ({ 0, 0, 0 }, { 0, 0.3, 0 }, 0.04, 0.04, { 0, hvd::SceneMaterial::skin, 0, 0.0 });
    arm.limb ({ 0, 0.3, 0 }, { 0, 0.6, 0 }, 0.04, 0.04, { 1, hvd::SceneMaterial::skin, 0, 0.02 });
    arm.limb ({ 0, 0.0, 0 }, { 0, 0.1, 0 }, 0.05, 0.05, { 0, hvd::SceneMaterial::cloth, 2, 0.0 });
    const auto joined = arm.build (0.01);
    auto middle = 0.0, ends = 0.0;
    auto skins = 0, cloths = 0;

    for (std::size_t i = 0; i < joined.data.size(); i += hvd::SkinnedMesh::floatsPerVertex)
    {
        const auto* v = joined.data.data() + i;
        (v[12] == static_cast<float> (hvd::SceneMaterial::cloth) ? cloths : skins)++;

        if (std::abs (v[1] - 0.3f) < 0.01f)
            middle = std::max (middle, static_cast<double> (v[16]));

        if (v[1] < 0.2f || v[1] > 0.4f)
            ends = std::max (ends, static_cast<double> (v[16]));
    }

    CHECK (skins > 0 && cloths > 0 && middle > 0.35 && ends < 0.01);

    // 두 마디 팔: 길이가 지켜지고 정한 쪽으로 꺾인다. 멀면 곧게 편다.
    const auto elbow = hvd::bendJoint ({ 0, 0, 0 }, { 0, 0, 0.4 }, 0.3, 0.25, { 0, -1, 0 });
    CHECK (std::abs (hvd::length (elbow) - 0.3) < 1e-6 && std::abs (hvd::length (elbow - Vec3 { 0, 0, 0.4 }) - 0.25) < 1e-6 && elbow.y < 0.0);
    CHECK (std::isfinite (hvd::bendJoint ({ 0, 0, 0 }, { 0, 0, 2.0 }, 0.3, 0.25, { 0, 0, 1 }).z));
}

void testStagePeople()
{
    // 연주자: 어느 박에도 자세가 유한하고, 발은 무대를 딛고 있고, 자리를 크게 벗어나지 않는다.
    for (const auto role : { hvd::BandMember::Role::singer, hvd::BandMember::Role::guitarist, hvd::BandMember::Role::bassist })
    {
        const hvd::BandMember member (role);
        CHECK (member.mesh.numVertices() > 10000);

        auto lowest = 1e9, highest = -1e9, farthest = 0.0, jump = 0.0;
        std::vector<Vec3> before;

        for (int step = 0; step < 160; ++step)
        {
            const auto pose = member.poseAt (step * 0.05, step < 80 ? 0.1 : 1.0);
            CHECK (pose.size() == hvd::BandMember::numBones);
            std::vector<Vec3> now;

            for (std::size_t i = 0; i < member.mesh.data.size(); i += hvd::SkinnedMesh::floatsPerVertex * 97)
            {
                const auto* v = member.mesh.data.data() + i;
                const Vec3 rest { v[0], v[1], v[2] };
                const auto p = mix (hvd::transform (pose[static_cast<std::size_t> (v[14])], rest), hvd::transform (pose[static_cast<std::size_t> (v[15])], rest), v[16]);
                now.push_back (p);
                lowest = std::min (lowest, p.y);
                highest = std::max (highest, p.y);
                farthest = std::max (farthest, std::hypot (p.x - member.getPlace().x, p.z - member.getPlace().z));
            }

            // 곡의 세기가 갑자기 바뀌는 자리(80) 말고는 뚝 끊기지 않는다 (박의 20분의 1, 120 BPM에서 25ms).
            if (! before.empty() && step != 80)
                for (std::size_t i = 0; i < now.size(); ++i)
                    jump = std::max (jump, hvd::length (now[i] - before[i]));

            before = now;
        }

        CHECK (lowest > -0.03 && lowest < 0.05);
        CHECK (highest > 1.5 && highest < 2.2 && farthest < 1.3);
        CHECK (jump < 0.12);
    }

    const hvd::CrowdMeshes crowd;

    for (const auto& figure : crowd.figures)
        CHECK (figure.numVertices() > 300);

    CHECK (crowd.arm.numVertices() > 0 && crowd.stick.numVertices() > 0 && crowd.lamp.numVertices() > 0);
}

void testStageShow()
{
    using Cue = hvd::StageShow::Cue;
    std::vector<Cue> cues;

    // 앞 8초는 드문드문, 뒤 8초는 몰아친다. 끝에 크래시를 0.1초마다 열 번.
    for (int i = 0; i < 8; ++i)
        cues.push_back ({ Cue::Kind::snare, 2.0 + i, 0.6 });

    for (int i = 0; i < 64; ++i)
        cues.push_back ({ i % 2 == 0 ? Cue::Kind::kick : Cue::Kind::snare, 10.0 + i / 8.0, 1.0 });

    for (int i = 0; i < 10; ++i)
        cues.push_back ({ Cue::Kind::crash, 18.0 + 0.1 * i, 1.0 });

    const hvd::StageShow show (hvd::TempoMap (120.0, 2.0), cues);
    CHECK (std::abs (show.beatAt (3.0) - 2.0) < 1e-9);
    CHECK (show.energyAt (5.0) < 0.35 && show.energyAt (14.0) > 0.6);

    const auto brightness = [&show] (double t) { const auto sky = show.lookAt (t).sky; return sky.x + sky.y + sky.z; };
    CHECK (brightness (0.5) < brightness (3.0));                                // 첫 타격 전에는 어둡다
    CHECK (brightness (18.0) > 1.8 * brightness (17.8));                        // 크래시에 번쩍인다

    // 번쩍임은 1초에 세 번을 넘지 않는다: 빠르게 이어 친 크래시에서 밝아지는 순간을 센다.
    auto bursts = 0;

    for (int i = 1; i < 1000; ++i)
        if (brightness (17.995 + i * 0.001) > brightness (17.995 + (i - 1) * 0.001) * 1.25)
            ++bursts;

    CHECK (bursts >= 1 && bursts <= 3);

    // 어느 때든 값이 유한하고 음수가 없다.
    auto sound = true;

    for (int i = 0; i < 400; ++i)
    {
        const auto look = show.lookAt (-2.0 + i * 0.06);
        const auto fine = [] (Vec3 v) { return std::isfinite (v.x + v.y + v.z) && v.x >= 0.0 && v.y >= 0.0 && v.z >= 0.0; };

        for (const auto light : look.lights)
            sound = sound && fine (light);

        for (const auto& beam : look.beams)
            sound = sound && fine (beam.colour) && std::abs (hvd::length (beam.direction) - 1.0) < 1e-6;

        sound = sound && fine (look.ambient) && fine (look.haze) && fine (look.sky) && fine (look.rims[0]) && fine (look.fill);
    }

    CHECK (sound);

    // 관객: 신나면 더 높이 뛰고, 무대 앞 끝보다 뒤에 있다.
    CHECK (show.getFans().size() > 200);
    auto calm = 0.0, wild = 0.0;

    for (const auto& fan : show.getFans())
    {
        CHECK (fan.place.z < -4.96);
        calm = std::max (calm, show.fanAt (fan, 0.5 + fan.phase, 0.0).body[13] - fan.place.y);
        wild = std::max (wild, show.fanAt (fan, 0.5 + fan.phase, 1.0).body[13] - fan.place.y);
    }

    CHECK (calm < 0.03 && wild > 0.10);

    // 박도 타격도 없어도 돌아간다.
    const hvd::StageShow empty ({}, {});
    CHECK (std::isfinite (empty.lookAt (1.0).sky.x) && empty.energyAt (1.0) > 0.0);
}

void testStageEffects()
{
    using Cue = hvd::StageShow::Cue;
    using Kind = hvd::StageEffects::Blast::Kind;
    std::vector<Cue> cues { { Cue::Kind::crash, -3.0, 1.0 } };

    // 120 BPM, 두 마디마다 크래시, 박마다 킥. 60초부터 끝까지는 두 배로 친다.
    for (int i = 0; i < 280; ++i)
        cues.push_back ({ Cue::Kind::kick, 0.5 * i, 1.0 });

    for (int i = 0; i < 320; ++i)
        cues.push_back ({ Cue::Kind::snare, 60.0 + 0.25 * i, 1.0 });

    for (int i = 0; i < 35; ++i)
        cues.push_back ({ Cue::Kind::crash, 4.0 * i, 1.0 });

    const hvd::StageShow show (hvd::TempoMap (120.0, 0.0), cues);
    const auto& effects = show.getEffects();
    const auto& blasts = effects.getBlasts();
    CHECK (blasts.size() >= 6 && blasts.size() <= 18);

    // 크래시에 맞춰, 네 마디(8초) 넘게 떨어져서 터진다. 시작하기 전의 크래시에는 터지지 않는다.
    for (std::size_t i = 0; i < blasts.size(); ++i)
    {
        CHECK (blasts[i].seconds >= 0.0 && std::abs (std::remainder (blasts[i].seconds, 4.0)) < 1e-9);
        CHECK (i == 0 || blasts[i].seconds - blasts[i - 1].seconds > 7.7);
    }

    CHECK (std::any_of (blasts.begin(), blasts.end(), [] (const auto& b) { return b.kind == Kind::smoke; }));

    // 꽃가루는 가운데와 막바지에 한 번씩, 불기둥과 함께.
    const auto& confetti = effects.getConfettiTimes();
    CHECK (confetti.size() == 2 && confetti[0] > 45.0 && confetti[0] < 105.0 && confetti[1] > 110.0);

    for (const auto time : confetti)
        CHECK (std::any_of (blasts.begin(), blasts.end(), [time] (const auto& b) { return b.seconds == time && b.kind == Kind::flame; }) && effects.fireAt (time + 0.3) > 0.6);

    CHECK (effects.fireAt (confetti[0] - 0.01) == 0.0 && effects.fireAt (confetti[0] + 2.0) == 0.0 && effects.jetsAt (-1.0).age < 0.0);

    // 카메라: 크래시와 킥이 촘촘해도 화면이 넓게 그린 그림을 벗어나지 않고, 한 프레임에 튀지 않는다.
    std::vector<Cue> frantic;

    for (int i = 0; i < 200; ++i)
    {
        frantic.push_back ({ Cue::Kind::kick, 0.08 * i, 1.0 });
        frantic.push_back ({ Cue::Kind::crash, 0.08 * i, 1.0 });
    }

    const hvd::StageShow wild (hvd::TempoMap (190.0, 0.0), frantic);

    for (const auto* one : { &show, &wild })
        for (const auto shape : { 1080.0 / 1756.0, 1920.0 / 990.0 })
        {
            auto farthest = 0.0, fastest = 0.0;
            hvd::StageEffects::Nudge before;

            for (int i = 0; i < 60 * 30; ++i)
            {
                const auto n = one->getEffects().nudgeAt (i / 60.0);
                CHECK (n.zoom >= 0.0);

                for (const auto a : { -0.5, 0.5 })
                    for (const auto b : { -0.5, 0.5 })
                    {
                        const auto x = a * shape / (1.0 + n.zoom), y = b / (1.0 + n.zoom);
                        const auto turnedX = x * std::cos (n.roll) - y * std::sin (n.roll) + n.x, turnedY = x * std::sin (n.roll) + y * std::cos (n.roll) + n.y;
                        farthest = std::max ({ farthest, std::abs (turnedX) / shape, std::abs (turnedY) });
                    }

                if (i > 0)
                    fastest = std::max (fastest, std::hypot (n.x - before.x, n.y - before.y));

                before = n;
            }

            CHECK (farthest < 0.5 * (1.0 + hvd::StageEffects::nudgeRoom));
            CHECK (fastest > 0.0005 && fastest < 0.009);
        }

    // 꽃가루: 쏘기 전에는 없고, 드럼 헤드를 지나가지 않고, 다 떨어지면 무대 바닥에 눕는다.
    const auto& scene = sharedScene();
    const hvd::Confetti paper (scene, { 1.0 });
    std::vector<hvd::Confetti::Piece> pieces;
    paper.piecesAt (0.9, pieces);
    CHECK (pieces.empty());
    CHECK (hvd::Confetti::makeSheet().numVertices() == 18);

    auto throughDrums = 0, lying = 0;
    auto sound = true;

    for (auto t = 1.6; t < 14.0; t += 0.05)
    {
        paper.piecesAt (t, pieces);

        for (const auto& piece : pieces)
        {
            const auto at = hvd::transform (piece.place, {});
            sound = sound && std::isfinite (at.x + at.y + at.z) && at.y > 0.0 && std::abs (at.x) < 6.0;

            for (const auto drum : { ScenePiece::snare, ScenePiece::tomFloor, ScenePiece::tomLow, ScenePiece::tomHigh, ScenePiece::ride })
                throughDrums += std::abs (heightOver (scene.getSpot (drum), at)) < 0.02 ? 1 : 0;
        }
    }

    for (const auto& piece : pieces)
        lying += hvd::transform (piece.place, {}).y < 0.01 && piece.place[5] > 0.99f ? 1 : 0;

    CHECK (sound && throughDrums == 0);
    CHECK (pieces.size() > 500 && lying == static_cast<int> (pieces.size()));

    // 응원봉은 객석이 함께 바뀐다: 첫 네 마디는 모두 한 색이고, 다음 네 마디에는 파도가 지나간다.
    const auto spreadAt = [&show] (double seconds)
    {
        auto least = 1e9, most = 0.0;

        for (const auto& fan : show.getFans())
            if (fan.stick >= 0)
            {
                const auto c = show.stickColour (fan, seconds);
                const auto hue = c.x / (c.x + c.y + c.z);
                least = std::min (least, hue);
                most = std::max (most, hue);
            }

        return most - least;
    };

    CHECK (spreadAt (6.4) < 1e-6 && spreadAt (11.4) > 0.1);
}

} // namespace coretests
