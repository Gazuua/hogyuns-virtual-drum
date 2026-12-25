// 코어 자동 테스트: 3D 드럼 세트의 모양(DrumScene)과 드러머의 움직임(DrummerMotion).

#include "CoreTestList.h"
#include "CoreTestSupport.h"

#include "core/DrummerMotion.h"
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

} // namespace coretests
