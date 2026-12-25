#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "core/DrummerMotion.h"
#include "core/StagePeople.h"
#include "core/StageShow.h"

/** 무대에 서는 사람들의 모양. 빚는 데 1초쯤 걸린다 (여러 스레드로). */
struct StageCast
{
    StageCast();

    std::vector<std::unique_ptr<hvd::BandMember>> performers;
    std::unique_ptr<hvd::CrowdMeshes> crowd;
};

/** 3D 공연 무대를 그래픽 카드로 그린다. 드러머의 눈높이에서 보고, 카메라는 자리를 옮기지 않는다.

    그리는 법: 안 움직이는 것(북, 스탠드, 무대)은 조명마다 한 장씩 미리 곱게 그려 둔다. 그래서 조명의 밝기와 색은
    곱하기만으로 바뀐다. 프레임마다 심벌·페달과 그것들의 그림자, 밴드, 관객을 여러 번 겹쳐 그리고
    (움직임 번짐, 부드러운 가장자리) 미리 그린 것에 얹는다. 빛줄기와 불기둥은 마지막에 한 번만 그린다.
    빠르게 움직이는 스틱은 겹마다 더 잘게 나눠 얹는다.
    카메라의 흔들림은 조금 넓게 그린 그림을 다 그린 뒤에 옮기고 돌려서 낸다. 그래서 미리 그린 것을 그대로 쓴다.

    창과 상관없이 제 스레드에서 돈다. open부터 없앨 때까지 한 스레드에서만 부른다. */
class SceneRenderer
{
public:
    struct Settings
    {
        int width = 1920, height = 988;
        int framesPerSecond = 60;
        int fixedPasses = 420;          // 안 움직이는 것을 겹쳐 그리는 횟수
        int cymbalPasses = 260;         // 가만히 있는 심벌이 되비치는 빛
        int framePasses = 6;            // 프레임마다
        int stickPasses = 4;            // 그 한 겹마다 스틱만 더 잘게 나눠 그리는 횟수 (빨리 휘두를 때 매끈하게 번진다)
    };

    SceneRenderer (const hvd::DrumScene& scene, const StageCast& cast);
    ~SceneRenderer();

    /** 그래픽 카드를 열고 미리 그릴 것을 그린다 (몇 초). shouldStop은 가끔 묻고, progress에는 0 ~ 1을 알린다.
        실패하면 이유, 성공하거나 멈췄으면 빈 글. */
    std::string open (const Settings& settings, const std::function<bool()>& shouldStop, const std::function<void (float)>& progress);

    /** 이 시각의 그림을 그리기 시작한다. 그래픽 카드가 그리는 동안 다음 프레임을 맡길 수 있게, 그림은 framesBehind번 뒤에 나온다. */
    void begin (const hvd::DrummerMotion& motion, const hvd::StageShow& show, const hvd::Confetti& confetti, double seconds);

    /** 맡긴 것 가운데 가장 오래된 그림을 받는다: 위에서 아래로, 화소마다 파랑·초록·빨강·(안 씀). 실패하면 이유. */
    std::string finish (std::uint8_t* pixels);

    static constexpr int framesBehind = 2;

    /** 그래픽 카드와 걸린 시간 (보고서용, 영문). */
    std::string describe() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
