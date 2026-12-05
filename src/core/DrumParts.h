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

//==============================================================================
/** 악보의 자동연주가 대신 칠 악기를 고르는 단위. 악기 묶음보다 성기고(탐 셋이 하나),
    하이햇은 손으로 치는 것과 발로 밟는 것(페달, 풋 스플래시)을 가른다. */
enum class ScoreVoice : std::uint8_t
{
    kick = 0,
    snare,
    hihat,
    tom,
    crash,
    ride,
    hihatPedal
};

constexpr int numScoreVoices = 7;

/** 고른 악기들 (비트 하나가 ScoreVoice 하나). */
using ScoreVoices = std::uint32_t;

constexpr ScoreVoices voiceBit (ScoreVoice voice) noexcept    { return 1u << static_cast<unsigned> (voice); }

inline constexpr ScoreVoices allVoices = (1u << numScoreVoices) - 1u;
inline constexpr ScoreVoices feetVoices = voiceBit (ScoreVoice::kick) | voiceBit (ScoreVoice::hihatPedal);    // 발: 킥과 하이햇 페달
inline constexpr ScoreVoices handVoices = allVoices & ~feetVoices;                                            // 손: 나머지

/** 패드가 어느 악기인지. 짐작할 수 없으면 false (그런 패드는 자동연주가 늘 친다). */
bool scoreVoiceOfPad (std::string_view padId, ScoreVoice& voice) noexcept;

} // namespace hvd
