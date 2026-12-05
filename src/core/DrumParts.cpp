#include "DrumParts.h"

#include "PadKinds.h"

namespace hvd
{

namespace
{

constexpr const char* partNames[numDrumParts] = { "crash", "hihat", "snare", "tom_high", "tom_mid", "tom_floor", "ride", "kick" };

} // namespace

const char* drumPartName (DrumPart part) noexcept
{
    const auto index = static_cast<int> (part);
    return index >= 0 && index < numDrumParts ? partNames[index] : "";
}

bool drumPartFromName (std::string_view name, DrumPart& part) noexcept
{
    for (int i = 0; i < numDrumParts; ++i)
    {
        if (name == partNames[i])
        {
            part = static_cast<DrumPart> (i);
            return true;
        }
    }

    return false;
}

bool drumPartOfPad (std::string_view padId, DrumPart& part) noexcept
{
    switch (instrumentOfPad (padId))
    {
        case Instrument::kick:     part = DrumPart::kick;   return true;
        case Instrument::snare:    part = DrumPart::snare;  return true;
        case Instrument::hihat:    part = DrumPart::hihat;  return true;
        case Instrument::ride:     part = DrumPart::ride;   return true;
        case Instrument::crash:
        case Instrument::china:    part = DrumPart::crash;  return true;
        case Instrument::other:    return false;

        case Instrument::tom:
        {
            const auto has = [padId] (std::string_view word) { return containsIgnoringCase (padId, word); };

            if (has ("floor") || has ("low") || has ("3") || has ("4"))
                part = DrumPart::tomFloor;
            else if (has ("mid") || has ("2"))
                part = DrumPart::tomMid;
            else
                part = DrumPart::tomHigh;

            return true;
        }
    }

    return false;
}

bool isTomPart (DrumPart part) noexcept
{
    return part == DrumPart::tomHigh || part == DrumPart::tomMid || part == DrumPart::tomFloor;
}

bool isCymbalPart (DrumPart part) noexcept
{
    return part == DrumPart::crash || part == DrumPart::hihat || part == DrumPart::ride;
}

bool scoreVoiceOfPad (std::string_view padId, ScoreVoice& voice) noexcept
{
    DrumPart part;

    if (! drumPartOfPad (padId, part))
        return false;

    // 발로 내는 하이햇: 페달, 풋 스플래시.
    const auto has = [padId] (std::string_view word) { return containsIgnoringCase (padId, word); };

    switch (part)
    {
        case DrumPart::kick:        voice = ScoreVoice::kick;   break;
        case DrumPart::snare:       voice = ScoreVoice::snare;  break;
        case DrumPart::hihat:       voice = has ("pedal") || has ("foot") || has ("splash") ? ScoreVoice::hihatPedal : ScoreVoice::hihat; break;
        case DrumPart::tomHigh:
        case DrumPart::tomMid:
        case DrumPart::tomFloor:    voice = ScoreVoice::tom;    break;
        case DrumPart::ride:        voice = ScoreVoice::ride;   break;
        case DrumPart::crash:       voice = ScoreVoice::crash;  break;
    }

    return true;
}

} // namespace hvd
