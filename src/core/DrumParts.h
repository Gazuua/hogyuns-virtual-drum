#pragma once

#include <cstdint>
#include <string_view>

namespace hvd
{

/** 악기 묶음. 비슷한 패드들을 하나로 본다 (예: 닫힌 하이햇, 열린 하이햇 → 하이햇). */
enum class DrumPart : std::uint8_t
{
    crash = 0,
    hihat,
    snare,
    tomHigh,
    tomMid,
    tomFloor,
    ride,
    kick
};

constexpr int numDrumParts = 8;

/** 글로 적을 때의 이름: crash, hihat, snare, tom_high, tom_mid, tom_floor, ride, kick. */
const char* drumPartName (DrumPart part) noexcept;

/** 이름으로 악기 묶음을 찾는다. 모르는 이름이면 false. */
bool drumPartFromName (std::string_view name, DrumPart& part) noexcept;

/** 패드 id로 그 패드가 속한 악기 묶음을 짐작한다 (instrumentOfPad 위에 탐 순서를 얹는다). 짐작할 수 없으면 false. */
bool drumPartOfPad (std::string_view padId, DrumPart& part) noexcept;

/** 탐 셋 / 크래시·하이햇·라이드. */
bool isTomPart (DrumPart part) noexcept;
bool isCymbalPart (DrumPart part) noexcept;

} // namespace hvd
