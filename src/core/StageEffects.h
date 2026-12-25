#pragma once

#include <array>
#include <functional>
#include <vector>

#include "BodySculpt.h"
#include "TempoMap.h"

namespace hvd
{

/** 크래시에 터지는 것들(무대 앞 끝의 불기둥과 연기, 꽃가루)이 언제 터지는지와, 타격에 울리는 카메라.

    곡의 구성은 모른다. 큰 크래시 가운데 네 마디 넘게 떨어진 것을 골라 불기둥과 연기를 번갈아 쏜다.
    꽃가루는 그 뒤로 많이 치는 크래시 둘에 터진다: 가운데쯤에서 하나, 막바지에서 하나 (짧은 영상은 하나만). */
class StageEffects
{
public:
    struct Hit
    {
        double seconds = 0.0;
        double power = 1.0;
    };

    struct Blast
    {
        enum class Kind { flame, smoke } kind = Kind::flame;
        double seconds = 0.0;
        double power = 1.0;
    };

    StageEffects() = default;

    /** kicks와 crashes는 시각 순서. energyAt은 곡의 세기(0 ~ 1). */
    StageEffects (const TempoMap& beats, std::vector<Hit> kicks, std::vector<Hit> crashes, const std::function<double (double)>& energyAt);

    const std::vector<Blast>& getBlasts() const noexcept            { return blasts; }
    const std::vector<double>& getConfettiTimes() const noexcept    { return confetti; }

    //==============================================================================
    static constexpr int numJets = 6;
    static constexpr std::array<double, numJets> jetPlaces { -4.3, -2.75, -0.95, 1.15, 2.95, 4.5 };     // 무대 앞 끝의 x
    static constexpr double jetDepth = -4.82;

    /** 지금 솟고 있는 것. 없으면 age가 음수다. */
    struct Jets
    {
        Blast::Kind kind = Blast::Kind::flame;
        double age = -1.0;
        double power = 0.0;
    };

    Jets jetsAt (double seconds) const noexcept;

    /** 불기둥이 무대를 비추는 세기 (0 ~ 1). */
    double fireAt (double seconds) const noexcept;

    //==============================================================================
    /** 화면을 옮기고 돌리고 당기는 양. x와 y는 화면 높이의 몫, roll은 라디안, zoom은 1에서 더할 배율(음수가 되지 않는다). */
    struct Nudge
    {
        double x = 0.0, y = 0.0, roll = 0.0, zoom = 0.0;
    };

    /** 킥에 살짝 울리고 크래시에 툭 튄다. 늘 손에 든 것처럼 천천히 흐른다. */
    Nudge nudgeAt (double seconds) const noexcept;

    /** 흔들어도 가장자리가 비지 않게 화면보다 넓게 그리는 몫. */
    static constexpr double nudgeRoom = 0.045;

private:
    TempoMap beats;
    std::vector<Hit> kicks, crashes;
    std::vector<Blast> blasts;
    std::vector<double> confetti;
};

//==============================================================================
/** 꽃가루: 무대 앞 양쪽에서 쏘아 올라 팔랑이며 내려와 바닥에 쌓인다. 드럼 위로 떨어질 것은 처음부터 뺀다.
    어느 시각이든 바로 구할 수 있다. */
class Confetti
{
public:
    Confetti (const DrumScene& scene, const std::vector<double>& times);

    struct Piece
    {
        Matrix place;
        Vec3 colour;
    };

    /** 그 시각에 보이는 조각들을 pieces에 담는다 (있던 것은 지운다). */
    void piecesAt (double seconds, std::vector<Piece>& pieces) const;

    /** 조각 하나의 모양. 조금 말려 있다. */
    static SkinnedMesh makeSheet();

private:
    struct Flight
    {
        double launched = 0.0, lands = 0.0;             // 쏜 때와, 거기서 바닥에 닿기까지 걸리는 시간
        Vec3 from, top;                                 // 쏜 자리와 솟아 멈추는 자리
        double fall = 1.0;                              // 떨어지는 빠르기
        double swayX = 0.0, swayZ = 0.0, swayRate = 1.0, phase = 0.0;
        Vec3 axis;                                      // 뒤집히며 도는 축
        double spin = 1.0, yaw = 0.0;
        int colour = 0;
        bool onStage = true;                            // 객석으로 떨어지는 것은 내려가며 사라진다
    };

    std::vector<Flight> flights;
};

} // namespace hvd
