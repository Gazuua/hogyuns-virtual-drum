#include "ScoreLayout.h"

#include <algorithm>
#include <cstddef>
#include <span>

#include "PadKinds.h"

namespace hvd
{

StaffPlace staffPlaceOf (std::string_view padId) noexcept
{
    const auto has = [padId] (std::string_view word) { return containsIgnoringCase (padId, word); };

    StaffPlace place;
    place.known = drumPartOfPad (padId, place.part);

    switch (instrumentOfPad (padId))
    {
        case Instrument::kick:
            place.step = -3;
            break;

        case Instrument::snare:
            place.step = 1;
            place.head = has ("stick") ? NoteHead::cross : NoteHead::normal;
            break;

        case Instrument::hihat:
        {
            // 발로 치는 것(페달, 풋 스플래시)은 오선 아래에 적는다.
            const auto foot = has ("pedal") || has ("foot") || has ("splash");
            const auto openness = hihatOpenness (padId);

            place.step = foot ? -5 : 5;
            place.head = ! foot && openness > 0.0f && openness < 1.0f ? NoteHead::circledCross : NoteHead::cross;
            place.openMark = foot ? has ("splash") : openness >= 1.0f;
            break;
        }

        case Instrument::tom:
            place.step = place.part == DrumPart::tomHigh ? 3
                       : place.part == DrumPart::tomMid ? 2
                       : has ("low") || has ("4") ? -2 : -1;
            break;

        case Instrument::ride:
            place.step = 4;
            place.head = has ("bell") ? NoteHead::diamond : NoteHead::cross;
            break;

        case Instrument::crash:
            place.step = has ("2") ? 7 : 6;
            place.head = NoteHead::cross;
            break;

        case Instrument::china:
            place.step = 8;
            place.head = NoteHead::cross;
            break;

        case Instrument::other:
            break;
    }

    return place;
}

namespace
{

/** 음표나 쉼표 하나로 적을 수 있는 길이. */
struct NoteValue
{
    int ticks;
    int beams;
    bool dotted;
};

// 긴 것부터. 곧은 박: 4분, 점8분, 8분, 점16분, 16분, 32분. 셋잇단 박: 4분, 셋잇단 4분, 셋잇단 8분, 여섯잇단 16분.
constexpr NoteValue straightValues[] = { { 960, 0, false }, { 720, 1, true }, { 480, 1, false }, { 360, 2, true }, { 240, 2, false }, { 120, 3, false } };
constexpr NoteValue tripletValues[] = { { 960, 0, false }, { 640, 0, false }, { 320, 1, false }, { 160, 2, false } };

// 겹박자의 박(점4분음표): 점4분, 4분, 점8분, 8분, 16분.
constexpr NoteValue compoundValues[] = { { 960, 0, true }, { 640, 0, false }, { 480, 1, true }, { 320, 1, false }, { 160, 2, false } };

/** 칸 수가 division인 박에서 span칸 안에 드는 가장 긴 값. 칸의 경계에 맞는 값만 쓴다. 쉼표에는 점 붙은 값을 쓰지 않는다.
    compound이면 겹박자의 박이다 (셋·여섯으로 나눈 칸이 잇단음표가 아니라 8분·16분음표다). */
NoteValue longestValue (int division, int span, bool allowDotted, bool compound) noexcept
{
    const auto cellTicks = ticksPerBeat / division;
    const auto values = division % 3 != 0 ? std::span<const NoteValue> (straightValues)
                      : compound ? std::span<const NoteValue> (compoundValues) : std::span<const NoteValue> (tripletValues);

    for (const auto& value : values)
        if (value.ticks % cellTicks == 0 && value.ticks <= span * cellTicks && (allowDotted || ! value.dotted))
            return value;

    return values.back();
}

/** 음표들의 자리(박의 처음부터의 틱)가 모두 놓이는 칸 수: 16분음표(4), 셋잇단(3), 32분음표(8), 여섯잇단(6) 순으로 본다. 없으면 0.
    겹박자에서는 8분음표(3), 16분음표(6), 그리고 잇단음표가 되는 2, 4, 8 순이다. */
int divisionFitting (const std::vector<int>& offsets, bool compound) noexcept
{
    constexpr int simple[] = { 4, 3, 8, 6 }, compounded[] = { 3, 6, 2, 4, 8 };

    for (const auto division : compound ? std::span<const int> (compounded) : std::span<const int> (simple))
        if (std::all_of (offsets.begin(), offsets.end(), [division] (int offset) { return offset % (ticksPerBeat / division) == 0; }))
            return division;

    return 0;
}

/** 박 하나를 조판한다. notes: 이 박에 든 음표의 번호 (Score::notes), beatTick: 박이 시작하는 틱. */
LaidBeat layoutBeat (const Score& score, const std::vector<int>& notes, std::int64_t beatTick)
{
    LaidBeat beat;
    const auto compound = score.compound;

    if (notes.empty())
    {
        beat.division = compound ? 3 : 4;
        beat.rests.push_back ({ 0, 0, compound });    // 4분쉼표 (겹박자는 점4분쉼표)
        return beat;
    }

    // 1. 칸 수
    std::vector<int> offsets;
    offsets.reserve (notes.size());

    for (const auto index : notes)
        offsets.push_back (static_cast<int> (score.notes[static_cast<std::size_t> (index)].tick - beatTick));

    const auto fitting = divisionFitting (offsets, compound);
    beat.division = fitting > 0 ? fitting : (compound ? 6 : 4);

    // 잇단음표의 숫자: 홑박자에서는 셋·여섯으로 나눈 박, 겹박자에서는 둘·넷·여덟으로 나눈 박.
    beat.tuplet = (beat.division % 3 == 0) != compound ? beat.division : 0;

    const auto cellTicks = ticksPerBeat / beat.division;

    // 2. 같은 칸의 음표를 기둥 하나로 묶는다.
    struct Placed
    {
        int slot, note;
    };

    std::vector<Placed> placed;
    placed.reserve (notes.size());

    for (std::size_t i = 0; i < notes.size(); ++i)
    {
        // 어느 격자에도 안 놓이는 박은 가장 가까운 16분음표 자리(겹박자는 6칸)로 옮긴다 (박을 넘기지는 않는다).
        const auto slot = fitting > 0 ? offsets[i] / cellTicks
                                      : std::min (beat.division - 1, (offsets[i] + cellTicks / 2) / cellTicks);
        placed.push_back ({ slot, notes[i] });
    }

    std::stable_sort (placed.begin(), placed.end(), [] (const Placed& a, const Placed& b) { return a.slot < b.slot; });

    for (const auto& item : placed)
    {
        if (beat.chords.empty() || beat.chords.back().slot != item.slot)
            beat.chords.emplace_back().slot = item.slot;

        auto& chord = beat.chords.back();
        const auto& note = score.notes[static_cast<std::size_t> (item.note)];

        chord.heads.push_back ({ staffPlaceOf (note.pad), (note.flags & ScoreNote::ghost) != 0, (note.flags & ScoreNote::uncertain) != 0, item.note });
        chord.accent = chord.accent || (note.flags & ScoreNote::accent) != 0;
        chord.flam = chord.flam || (note.flags & ScoreNote::flam) != 0;
        chord.drag = chord.drag || (note.flags & ScoreNote::drag) != 0;

        // 사선: 받아 적은 뒤따르는 타격이 있으면 그 수로, 없으면 표시로.
        const auto slashes = ! note.extras.empty() ? (note.extras.size() == 1 ? 1 : 3)
                           : (note.flags & ScoreNote::roll) != 0 ? 3
                           : (note.flags & ScoreNote::diddle) != 0 ? 1 : 0;
        chord.slashes = std::max (chord.slashes, slashes);
    }

    // 3. 머리는 아래에서 위로. 길이는 다음 기둥이나 박의 끝까지에서 음표 하나로 적을 수 있는 가장 긴 값.
    for (std::size_t i = 0; i < beat.chords.size(); ++i)
    {
        auto& chord = beat.chords[i];
        std::stable_sort (chord.heads.begin(), chord.heads.end(), [] (const LaidHead& a, const LaidHead& b) { return a.place.step < b.place.step; });

        const auto next = i + 1 < beat.chords.size() ? beat.chords[i + 1].slot : beat.division;
        const auto value = longestValue (beat.division, next - chord.slot, true, compound);

        chord.length = value.ticks / cellTicks;
        chord.beams = value.beams;
        chord.dotted = value.dotted;
    }

    // 4. 첫 기둥 앞의 빈칸은 쉼표로 채운다: 곧은 박은 긴 값부터, 셋잇단 박은 칸마다 하나씩.
    const auto first = beat.chords.front().slot;

    for (auto slot = 0; slot < first;)
    {
        const auto value = longestValue (beat.division, beat.isTuplet() ? 1 : first - slot, false, compound);
        beat.rests.push_back ({ slot, value.beams, false });
        slot += value.ticks / cellTicks;
    }

    return beat;
}

} // namespace

std::vector<LaidBar> layoutBars (const Score& score, int firstBar, int numBars)
{
    std::vector<LaidBar> bars;

    if (numBars <= 0)
        return bars;

    const auto beatsPerBar = static_cast<std::size_t> (score.beatsPerBar());
    const auto numBeats = static_cast<std::size_t> (numBars) * beatsPerBar;
    const auto firstTick = static_cast<std::int64_t> (firstBar) * score.ticksPerBar();
    const auto endTick = firstTick + static_cast<std::int64_t> (numBeats) * ticksPerBeat;

    // 박마다 그 박에 든 음표의 번호. 악보의 끝을 넘는 마디에는 음표가 없어 쉼표만 남는다.
    std::vector<std::vector<int>> notesOfBeat (numBeats);

    for (std::size_t i = 0; i < score.notes.size(); ++i)
        if (const auto tick = score.notes[i].tick; tick >= firstTick && tick < endTick)
            notesOfBeat[static_cast<std::size_t> ((tick - firstTick) / ticksPerBeat)].push_back (static_cast<int> (i));

    bars.resize (static_cast<std::size_t> (numBars));

    for (std::size_t beat = 0; beat < numBeats; ++beat)
        bars[beat / beatsPerBar].beats.push_back (layoutBeat (score, notesOfBeat[beat], firstTick + static_cast<std::int64_t> (beat) * ticksPerBeat));

    return bars;
}

} // namespace hvd
