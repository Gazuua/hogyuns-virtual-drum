#pragma once

#include <cstdint>
#include <functional>
#include <memory>
#include <string>

#include "core/DrummerMotion.h"

/** 3D 드럼 세트를 그래픽 카드로 그린다. 드러머의 눈높이에서 보고, 카메라는 움직이지 않는다.

    그리는 법: 안 움직이는 것(북, 스탠드, 무대)은 조명마다 한 장씩 미리 곱게 그려 둔다. 프레임마다
    스틱·심벌·페달과 그것들의 그림자만 여러 번 겹쳐 그리고(움직임 번짐, 부드러운 가장자리) 미리 그린 것에 얹는다.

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
        int framePasses = 16;           // 프레임마다
    };

    explicit SceneRenderer (const hvd::DrumScene& scene);
    ~SceneRenderer();

    /** 그래픽 카드를 열고 미리 그릴 것을 그린다 (몇 초). shouldStop은 가끔 묻고, progress에는 0 ~ 1을 알린다.
        실패하면 이유, 성공하거나 멈췄으면 빈 글. */
    std::string open (const Settings& settings, const std::function<bool()>& shouldStop, const std::function<void (float)>& progress);

    /** 이 시각의 그림을 그리기 시작한다. 그래픽 카드가 그리는 동안 다음 프레임을 맡길 수 있게, 그림은 framesBehind번 뒤에 나온다. */
    void begin (const hvd::DrummerMotion& motion, double seconds);

    /** 맡긴 것 가운데 가장 오래된 그림을 받는다: 위에서 아래로, 화소마다 파랑·초록·빨강·(안 씀). 실패하면 이유. */
    std::string finish (std::uint8_t* pixels);

    static constexpr int framesBehind = 2;

    /** 그래픽 카드와 걸린 시간 (보고서용, 영문). */
    std::string describe() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
