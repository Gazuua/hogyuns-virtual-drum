#pragma once

#include <array>
#include <vector>

#include "SceneMath.h"
#include "StageEffects.h"
#include "TempoMap.h"

namespace hvd
{

/** 공연의 연출: 곡의 박과 친 기록에서 조명의 밝기와 색, 빛줄기, 관객의 움직임을 셈한다.

    박마다 관객이 뛰고 빛줄기가 돌며, 색은 몇 마디마다 바뀐다. 킥에는 뒤쪽 조명이 두근거리고 크래시에는 무대 전체가 번쩍인다.
    응원봉은 몇 마디마다 함께 바뀐다: 한 색, 객석을 지나가는 파도, 번갈아 바뀌는 줄무늬, 가운데서 퍼지는 물결.
    무대 전체의 번쩍임은 1초에 세 번을 넘지 않는다. 어느 시각이든 바로 구할 수 있다. */
class StageShow
{
public:
    /** 타격 하나. 영상의 시각(초). */
    struct Cue
    {
        enum class Kind { kick, snare, crash, other } kind = Kind::other;
        double seconds = 0.0;
        double velocity = 1.0;
    };

    /** beats: 영상의 시각에 맞춘 박 격자. 없으면 120 BPM으로 본다. */
    StageShow (TempoMap beats, std::vector<Cue> cues);

    static constexpr int numLights = 6;     // SceneRenderer의 무대 조명과 같은 순서
    static constexpr int numBeams = 12;
    static constexpr int numLamps = 7;      // 객석 뒤의 조명 묶음

    struct Beam
    {
        Vec3 from, direction, colour;       // 색에 밝기가 곱해져 있다
        double spread = 0.05;               // 퍼지는 각도의 탄젠트
    };

    struct Look
    {
        std::array<Vec3, numLights> lights;     // 조명마다 원래 색에 곱할 값
        Vec3 ambient, haze, sky;                // 드럼 둘레의 빛, 객석 쪽의 연무, 객석 뒤 하늘에 곱할 값
        std::array<Vec3, numLamps> lamps;       // 켜진 색 (빛나는 세기까지)
        std::array<Beam, numBeams> beams;
        std::array<Vec3, 2> rims;               // 밴드의 테두리를 비추는 앞쪽 조명 둘의 색
        Vec3 fill;                              // 밴드의 등을 비추는 빛
    };

    Look lookAt (double seconds) const;

    double beatAt (double seconds) const noexcept       { return beats.beatAt (seconds); }

    /** 불기둥, 연기, 꽃가루의 때와 카메라의 흔들림. */
    const StageEffects& getEffects() const noexcept     { return effects; }

    /** 곡의 세기: 앞뒤 몇 초 동안 친 양. 0 ~ 1 */
    double energyAt (double seconds) const noexcept;

    //==============================================================================
    struct Fan
    {
        Vec3 place;                 // 어깨 사이
        double size = 1.0;
        double turn = 0.0;          // 고개를 돌린 각도
        double phase = 0.0;         // 박에서 앞서거나 늦는 정도 (박)
        double spirit = 1.0;        // 얼마나 신났는지
        int figure = 0;             // 몸 모양의 번호 (0 ~ 2)
        int row = 0;                // 앞에서 몇째 줄인지
        int arms = 0;               // 든 팔: 0 없음, 1 왼팔, 2 오른팔, 3 둘 다
        int stick = -1;             // 응원봉의 밝기가 조금씩 다르게 하는 번호. 없으면 -1
    };

    const std::vector<Fan>& getFans() const noexcept    { return fans; }

    struct FanPose
    {
        Matrix body;
        std::array<Matrix, 2> arms;     // 왼팔, 오른팔 (어깨가 원점, 위로 뻗은 팔)
    };

    FanPose fanAt (const Fan& fan, double beat, double energy) const noexcept;

    /** 응원봉의 색 (빛나는 세기까지). */
    Vec3 stickColour (const Fan& fan, double seconds) const noexcept;

private:
    struct Palette { Vec3 main, second; };
    Palette paletteAt (double beat) const noexcept;

    /** 응원봉의 무늬: 둘째 색이 섞이는 몫과, 파도가 지나가며 일어서는 정도 (0 ~ 1). */
    struct Pattern { double second = 0.0, crest = 0.0; };
    Pattern patternAt (const Fan& fan, double beat) const noexcept;

    TempoMap beats;
    std::vector<double> kicks, snares, flashes;
    std::vector<double> kickPower, flashPower;
    std::vector<float> energy;          // energyStep초마다
    double energyStart = 0.0;
    double firstHit = 0.0, lastHit = 0.0;
    std::vector<Fan> fans;
    StageEffects effects;
};

} // namespace hvd
