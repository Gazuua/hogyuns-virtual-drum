#pragma once

#include <algorithm>
#include <cmath>
#include <span>
#include <string_view>

#include "Score.h"
#include "ScoreLayout.h"

namespace hvd
{

/** 악보를 고치는 일들: 박 격자 고치기, 음표 찍기, 마디 복사.
    박 격자를 고치는 것은 음표가 울리는 시각은 그대로 두고 박과 마디를 세는 법만 바꾼다. */

/** 모든 음표를 beats박만큼 뒤로 센다 (틱에 더한다). 박 격자도 함께 옮겨 음표의 시각은 그대로다. */
inline void renumberBeats (Score& score, int beats)
{
    if (beats == 0)
        return;

    for (auto& note : score.notes)
        note.tick += static_cast<std::int64_t> (beats) * ticksPerBeat;

    for (auto& hairpin : score.hairpins)
    {
        hairpin.from += static_cast<std::int64_t> (beats) * ticksPerBeat;
        hairpin.to += static_cast<std::int64_t> (beats) * ticksPerBeat;
    }

    auto anchors = score.tempo.getAnchors();

    for (auto& anchor : anchors)
        anchor.beat += static_cast<double> (beats);

    const auto beatsPerBar = score.tempo.beatsPerBar;
    score.tempo.setAnchors (std::move (anchors));
    score.tempo.beatsPerBar = beatsPerBar;
}

/** 틱이 음수인 음표(첫 마디 앞에서 친 것)가 없도록 첫 마디를 마디 단위로 앞당긴다. 당긴 마디 수를 돌려준다. */
inline int keepNotesInBars (Score& score)
{
    std::int64_t lowest = 0;

    for (const auto& note : score.notes)
        lowest = std::min (lowest, note.tick);

    if (lowest >= 0)
        return 0;

    const auto perBar = static_cast<std::int64_t> (score.ticksPerBar());
    const auto bars = static_cast<int> ((-lowest + perBar - 1) / perBar);
    renumberBeats (score, bars * score.beatsPerBar());

    for (auto& mark : score.marks)
        mark.bar += bars;

    if (score.numBars > 0)
        score.numBars += bars;

    return bars;
}

/** 마디줄을 beats박만큼 뒤로 민다 (음수면 앞으로): 지금의 beats번째 박이 첫 마디의 첫 박이 된다.
    그 앞의 음표가 음수 틱이 되면 첫 마디를 앞당겨 다시 0 이상으로 만든다. */
inline void shiftBarLines (Score& score, int beats)
{
    renumberBeats (score, -beats);
    keepNotesInBars (score);
}

/** 템포를 factor배로 본다 (2면 두 배, 0.5면 절반). 박이 그만큼 촘촘해지므로 틱과 마디도 그 배가 된다. */
inline void scaleTempo (Score& score, double factor)
{
    if (! (factor > 0.0) || factor == 1.0)
        return;

    for (auto& note : score.notes)
        note.tick = static_cast<std::int64_t> (std::llround (static_cast<double> (note.tick) * factor));

    for (auto& hairpin : score.hairpins)
    {
        hairpin.from = static_cast<std::int64_t> (std::llround (static_cast<double> (hairpin.from) * factor));
        hairpin.to = static_cast<std::int64_t> (std::llround (static_cast<double> (hairpin.to) * factor));
    }

    auto anchors = score.tempo.getAnchors();

    for (auto& anchor : anchors)
    {
        anchor.bpm *= factor;
        anchor.beat *= factor;
    }

    const auto beatsPerBar = score.tempo.beatsPerBar;
    score.tempo.setAnchors (std::move (anchors));
    score.tempo.beatsPerBar = beatsPerBar;

    for (auto& mark : score.marks)
        mark.bar = static_cast<int> (std::floor (static_cast<double> (mark.bar) * factor));

    score.numBars = static_cast<int> (std::ceil (static_cast<double> (score.numBars) * factor));
}

/** bar번째 마디부터의 템포를 bpm으로 정한다 (그 마디의 첫 박에 기준점을 둔다). 템포가 중간에 바뀌는 곡에 쓴다.
    그 마디 앞의 음표가 울리는 시각은 그대로고, 그 마디부터 다음 기준점까지가 새 템포로 놓인다
    (뒤의 기준점들은 박은 그대로, 시각이 그만큼 밀리거나 당겨진다). 첫 마디(bar 0 이하)면 처음의 템포를 바꾼다: 첫 박의 시각은 그대로다.
    bpm이 0 이하이면 그 마디의 기준점을 지워 앞의 템포가 이어지게 한다 (첫 마디의 것은 지우지 않는다).
    앞과 템포가 같은 기준점은 남기지 않는다. */
inline void setTempoFromBar (Score& score, int bar, double bpm)
{
    auto anchors = score.tempo.getAnchors();

    if (anchors.empty())
        return;

    std::stable_sort (anchors.begin(), anchors.end(), [] (const TempoAnchor& a, const TempoAnchor& b) { return a.beat < b.beat; });

    const auto firstBeat = anchors.front().beat;
    const auto beat = std::max (firstBeat, static_cast<double> (bar) * score.beatsPerBar());
    const auto atFirst = beat <= firstBeat + 1.0e-6;
    constexpr auto slowest = 20.0, fastest = 400.0;

    // 그 박의 기준점을 빼고(첫 기준점은 템포만 바꾼다) 새로 넣는다.
    if (atFirst)
    {
        if (bpm > 0.0)
            anchors.front().bpm = std::clamp (bpm, slowest, fastest);
    }
    else
    {
        std::erase_if (anchors, [beat] (const TempoAnchor& anchor) { return std::abs (anchor.beat - beat) < 1.0e-6; });

        if (bpm > 0.0)
        {
            const auto after = std::find_if (anchors.begin(), anchors.end(), [beat] (const TempoAnchor& anchor) { return anchor.beat > beat; });
            anchors.insert (after, { 0.0, beat, std::clamp (bpm, slowest, fastest) });
        }
    }

    // 시각은 첫 기준점에서부터 템포대로 다시 센다. 앞과 템포가 같은 기준점은 뺀다.
    std::vector<TempoAnchor> cleaned { anchors.front() };

    for (std::size_t i = 1; i < anchors.size(); ++i)
    {
        const auto& previous = cleaned.back();

        if (std::abs (anchors[i].bpm - previous.bpm) < 1.0e-9)
            continue;

        cleaned.push_back ({ previous.seconds + (anchors[i].beat - previous.beat) * 60.0 / previous.bpm, anchors[i].beat, anchors[i].bpm });
    }

    const auto beatsPerBar = score.tempo.beatsPerBar;
    score.tempo.setAnchors (std::move (cleaned));
    score.tempo.beatsPerBar = beatsPerBar;
}

/** 박자표: 한 마디의 박 수를 바꾼다 (4분음표 박, 1 ~ 16). 음표의 틱은 그대로고 마디줄만 다시 놓인다.
    마디 수는 같은 길이를 덮도록 다시 센다. 구간 이름표는 같은 박이 든 마디로 옮긴다. */
inline void setBeatsPerBar (Score& score, int beats)
{
    beats = std::clamp (beats, 1, 16);
    const auto before = score.beatsPerBar();

    if (beats == before)
        return;

    score.tempo.beatsPerBar = beats;

    for (auto& mark : score.marks)
        mark.bar = mark.bar * before / beats;

    if (score.numBars > 0)
        score.numBars = (score.numBars * before + beats - 1) / beats;
}

/** 박자표를 정한다: 한 마디의 박 수와, 겹박자인지 (6/8은 두 박·겹박자, 12/8은 네 박·겹박자, 3/4은 세 박·홑박자).
    음표의 틱은 그대로다. 겹박자는 그리는 법만 바꾼다 (Score::compound). */
inline void setTimeSignature (Score& score, int beats, bool compound)
{
    setBeatsPerBar (score, beats);
    score.compound = compound;
}

/** bar번째 마디의 구간 이름표를 정한다 ("인트로", "A", "사비"). 빈 글이면 지운다. */
inline void setMark (Score& score, int bar, std::string text)
{
    std::erase_if (score.marks, [bar] (const ScoreMark& mark) { return mark.bar == bar; });

    if (! text.empty() && bar >= 0)
        score.marks.push_back ({ bar, std::move (text) });

    std::stable_sort (score.marks.begin(), score.marks.end(), [] (const ScoreMark& a, const ScoreMark& b) { return a.bar < b.bar; });
}

/** bar에서 direction 쪽(양수면 뒤, 음수면 앞)으로 구간 하나를 건너뛴 마디: 구간은 이름표가 달린 마디에서 시작한다.
    앞으로 갈 때 구간의 가운데에 있으면 그 구간의 처음으로, 구간의 처음이면 앞 구간의 처음으로 간다 (첫 구간 앞은 첫 마디).
    뒤에 구간이 더 없으면 제자리다. 이름표가 하나도 없는 악보에서는 네 마디씩 간다. */
inline int sectionBarFrom (const Score& score, int bar, int direction) noexcept
{
    const auto last = score.barCount() - 1;
    bar = std::clamp (bar, 0, last);

    if (direction == 0)
        return bar;

    if (score.marks.empty())
    {
        const auto target = direction > 0 ? (bar / 4 + 1) * 4 : (bar % 4 != 0 ? bar / 4 * 4 : bar - 4);
        return direction > 0 && target > last ? bar : std::clamp (target, 0, last);
    }

    auto target = direction > 0 ? bar : 0;

    for (const auto& mark : score.marks)    // bar 순
    {
        if (direction > 0 && mark.bar > bar && mark.bar <= last)
            return mark.bar;

        if (direction < 0 && mark.bar < bar)
            target = std::max (target, mark.bar);
    }

    return target;
}

//==============================================================================
// 음표 찍기

/** 찍은 음표의 세기. 세기 표시를 바꾸면 그 세기가 된다 (보통, 악센트, 고스트). */
inline constexpr float placedVelocity = 0.9f, accentVelocity = 1.0f, ghostVelocity = 0.35f;

/** 오선의 자리(step)에 찍을 수 있는 패드들. 첫째가 처음 들어가는 것이고, 휠로 차례로 바꾼다.
    찍을 수 없는 자리(가운데 줄, 맨 아랫줄 등)면 비어 있다. 자리는 staffPlaceOf와 같다. */
inline std::span<const char* const> padsAtStaffStep (int step) noexcept
{
    static constexpr const char* china[] = { "china" };
    static constexpr const char* crashHigh[] = { "crash2" };
    static constexpr const char* crash[] = { "crash1", "crash_bright", "crash_trash", "crash_stack" };
    static constexpr const char* hihat[] = { "hihat_closed", "hihat_half", "hihat_open" };
    static constexpr const char* ride[] = { "ride", "ride_bell", "ride_edge" };
    static constexpr const char* tomHigh[] = { "tom_high" };
    static constexpr const char* tomMid[] = { "tom_mid" };
    static constexpr const char* snare[] = { "snare", "snare_rim", "sidestick" };
    static constexpr const char* tomFloor[] = { "tom_floor" };
    static constexpr const char* tomLow[] = { "tom_low" };
    static constexpr const char* kick[] = { "kick" };
    static constexpr const char* pedal[] = { "hihat_pedal" };

    switch (step)
    {
        case 8:     return china;
        case 7:     return crashHigh;
        case 6:     return crash;
        case 5:     return hihat;
        case 4:     return ride;
        case 3:     return tomHigh;
        case 2:     return tomMid;
        case 1:     return snare;
        case -1:    return tomFloor;
        case -2:    return tomLow;
        case -3:    return kick;
        case -5:    return pedal;
        default:    return {};
    }
}

/** 찍을 수 있는 자리 가운데 step에 가장 가까운 것 (마우스의 높이를 자리로 바꿀 때). */
inline int nearestStaffStep (double step) noexcept
{
    constexpr int steps[] = { 8, 7, 6, 5, 4, 3, 2, 1, -1, -2, -3, -5 };
    auto best = steps[0];

    for (const auto candidate : steps)
        if (std::abs (step - candidate) < std::abs (step - best))
            best = candidate;

    return best;
}

/** tick에 놓인 pad의 음표 번호. 없으면 -1. */
inline int findNote (const Score& score, std::int64_t tick, std::string_view pad) noexcept
{
    for (std::size_t i = 0; i < score.notes.size(); ++i)
        if (score.notes[i].tick == tick && score.notes[i].pad == pad)
            return static_cast<int> (i);

    return -1;
}

/** tick에서 오선의 step 자리에 놓인 음표의 번호 (그 자리의 어느 패드든). 없으면 -1. */
inline int findNoteAtStep (const Score& score, std::int64_t tick, int step) noexcept
{
    for (std::size_t i = 0; i < score.notes.size(); ++i)
        if (score.notes[i].tick == tick && staffPlaceOf (score.notes[i].pad).step == step)
            return static_cast<int> (i);

    return -1;
}

enum class NoteToggle { added, removed, none };

/** 그 칸의 그 자리에 음표가 있으면 빼고, 없으면 그 자리의 첫 패드로 넣는다. 찍을 수 없는 자리나 음수 틱이면 none. */
inline NoteToggle toggleNoteAt (Score& score, std::int64_t tick, int step, float velocity = placedVelocity)
{
    if (const auto index = findNoteAtStep (score, tick, step); index >= 0)
    {
        score.notes.erase (score.notes.begin() + index);
        return NoteToggle::removed;
    }

    const auto pads = padsAtStaffStep (step);

    if (pads.empty() || tick < 0)
        return NoteToggle::none;

    ScoreNote note;
    note.tick = tick;
    note.pad = pads.front();
    note.velocity = velocity;
    note.flags = velocity < 0.5f ? ScoreNote::ghost : std::uint8_t { 0 };
    score.notes.push_back (std::move (note));
    score.sortNotes();
    return NoteToggle::added;
}

/** 음표를 같은 자리의 다른 소리로 바꾼다 (하이햇 닫힘·반열림·열림, 스네어·림샷·사이드스틱, 라이드·벨·엣지, 크래시들).
    direction이 양수면 다음 것, 음수면 앞의 것. 그 칸에 이미 있는 패드는 건너뛴다. 바뀐 음표의 번호를 돌려주고, 못 바꿨으면 -1. */
inline int cycleNotePad (Score& score, int index, int direction)
{
    if (index < 0 || index >= static_cast<int> (score.notes.size()))
        return -1;

    auto& note = score.notes[static_cast<std::size_t> (index)];
    const auto pads = padsAtStaffStep (staffPlaceOf (note.pad).step);
    const auto count = static_cast<int> (pads.size());

    if (count < 2)
        return -1;

    auto current = -1;

    for (int i = 0; i < count; ++i)
        if (note.pad == pads[static_cast<std::size_t> (i)])
            current = i;

    const auto step = direction < 0 ? -1 : 1;

    for (int tries = 1; tries <= count; ++tries)
    {
        // 목록에 없는 패드(킷에만 있는 것)는 첫 패드에서부터 고른다.
        const auto next = current < 0 ? (tries - 1) : ((current + step * tries) % count + count) % count;
        const auto* pad = pads[static_cast<std::size_t> (next)];

        if (note.pad == pad || findNote (score, note.tick, pad) >= 0)
            continue;

        const auto tick = note.tick;
        note.pad = pad;
        score.sortNotes();
        return findNote (score, tick, pad);
    }

    return -1;
}

/** 음표의 소리를 pad로 바꾼다 (같은 자리의 다른 소리를 바로 고를 때). 그 칸에 이미 그 패드가 있으면 바꾸지 않는다.
    바뀐 음표의 번호를 돌려주고, 못 바꿨으면 -1. */
inline int setNotePad (Score& score, int index, std::string_view pad)
{
    if (index < 0 || index >= static_cast<int> (score.notes.size()) || pad.empty())
        return -1;

    auto& note = score.notes[static_cast<std::size_t> (index)];

    if (note.pad == pad || findNote (score, note.tick, pad) >= 0)
        return -1;

    const auto tick = note.tick;
    note.pad = std::string (pad);
    score.sortNotes();
    return findNote (score, tick, pad);
}

/** 음표의 세기 표시. */
enum class NoteDynamics { normal, accent, ghost };

inline NoteDynamics dynamicsOf (const ScoreNote& note) noexcept
{
    return (note.flags & ScoreNote::accent) != 0 ? NoteDynamics::accent
         : (note.flags & ScoreNote::ghost) != 0 ? NoteDynamics::ghost : NoteDynamics::normal;
}

/** 음표의 세기 표시를 정한다. 세기도 그 표시의 값이 된다 (보통 0.9, 악센트 1.0, 고스트 0.35).
    악센트는 자동연주가 거기에 더 세게 친다 (ScorePerform.h). */
inline void setNoteDynamics (Score& score, int index, NoteDynamics dynamics)
{
    if (index < 0 || index >= static_cast<int> (score.notes.size()))
        return;

    auto& note = score.notes[static_cast<std::size_t> (index)];
    constexpr auto marks = static_cast<std::uint8_t> (ScoreNote::accent | ScoreNote::ghost);
    const auto mark = dynamics == NoteDynamics::accent ? ScoreNote::accent : dynamics == NoteDynamics::ghost ? ScoreNote::ghost : std::uint8_t { 0 };

    note.flags = static_cast<std::uint8_t> ((note.flags & ~marks) | mark);
    note.velocity = dynamics == NoteDynamics::accent ? accentVelocity : dynamics == NoteDynamics::ghost ? ghostVelocity : placedVelocity;
}

/** 음표의 세기 표시를 바꾼다: 보통 → 악센트 → 고스트 → 보통. 세기도 그 표시의 값이 된다. */
inline void cycleNoteDynamics (Score& score, int index)
{
    if (index < 0 || index >= static_cast<int> (score.notes.size()))
        return;

    const auto now = dynamicsOf (score.notes[static_cast<std::size_t> (index)]);
    setNoteDynamics (score, index, now == NoteDynamics::normal ? NoteDynamics::accent
                                 : now == NoteDynamics::accent ? NoteDynamics::ghost : NoteDynamics::normal);
}

/** 음표 앞의 꾸밈음: 없음, 플램(하나), 드래그(둘). */
enum class NoteGrace { none, flam, drag };

inline NoteGrace graceOf (const ScoreNote& note) noexcept
{
    return (note.flags & ScoreNote::drag) != 0 ? NoteGrace::drag
         : (note.flags & ScoreNote::flam) != 0 ? NoteGrace::flam : NoteGrace::none;
}

inline void setNoteGrace (Score& score, int index, NoteGrace grace)
{
    if (index < 0 || index >= static_cast<int> (score.notes.size()))
        return;

    auto& note = score.notes[static_cast<std::size_t> (index)];
    constexpr auto marks = static_cast<std::uint8_t> (ScoreNote::flam | ScoreNote::drag);
    const auto mark = grace == NoteGrace::flam ? ScoreNote::flam : grace == NoteGrace::drag ? ScoreNote::drag : std::uint8_t { 0 };
    note.flags = static_cast<std::uint8_t> ((note.flags & ~marks) | mark);
}

/** 음표를 나눠 치는 법: 없음, 더블(둘로), 롤(잘게), 친 그대로(받아 적은 뒤따르는 타격이 있다). */
enum class NoteRoll { none, diddle, roll, played };

inline NoteRoll rollOf (const ScoreNote& note) noexcept
{
    return ! note.extras.empty() ? NoteRoll::played
         : (note.flags & ScoreNote::roll) != 0 ? NoteRoll::roll
         : (note.flags & ScoreNote::diddle) != 0 ? NoteRoll::diddle : NoteRoll::none;
}

/** 나눠 치는 법을 정한다. 받아 적은 뒤따르는 타격(extras)은 지워진다. played로는 바꿀 수 없다 (친 것에서만 생긴다). */
inline void setNoteRoll (Score& score, int index, NoteRoll roll)
{
    if (index < 0 || index >= static_cast<int> (score.notes.size()) || roll == NoteRoll::played)
        return;

    auto& note = score.notes[static_cast<std::size_t> (index)];
    constexpr auto marks = static_cast<std::uint8_t> (ScoreNote::roll | ScoreNote::diddle);
    const auto mark = roll == NoteRoll::roll ? ScoreNote::roll : roll == NoteRoll::diddle ? ScoreNote::diddle : std::uint8_t { 0 };
    note.flags = static_cast<std::uint8_t> ((note.flags & ~marks) | mark);
    note.extras.clear();
}

/** 애매한 음표(보정할 때 칸의 경계 가까이에서 친 것)를 이 칸이 맞다고 못박는다: 표시만 지운다. */
inline void confirmNote (Score& score, int index)
{
    if (index >= 0 && index < static_cast<int> (score.notes.size()))
        score.notes[static_cast<std::size_t> (index)].flags
            = static_cast<std::uint8_t> (score.notes[static_cast<std::size_t> (index)].flags & ~ScoreNote::uncertain);
}

/** after번째 음표 다음에 오는 애매한 음표의 번호 (음표가 놓인 순서로). 끝까지 없으면 처음부터 다시 찾는다.
    after가 음수면 처음부터. 애매한 음표가 하나도 없으면 -1. */
inline int nextUncertainNote (const Score& score, int after) noexcept
{
    const auto count = static_cast<int> (score.notes.size());

    for (int step = 1; step <= count; ++step)
    {
        const auto index = ((std::max (-1, after) + step) % count + count) % count;

        if ((score.notes[static_cast<std::size_t> (index)].flags & ScoreNote::uncertain) != 0)
            return index;
    }

    return -1;
}

//==============================================================================
// 크레센도와 디크레센도

/** 이보다 짧은 쐐기는 두지 않는다 (16분음표 하나). */
inline constexpr std::int64_t shortestHairpin = ticksPerBeat / 4;

/** tick이 든 크레센도·디크레센도의 번호. 없으면 -1. */
inline int findHairpinAt (const Score& score, std::int64_t tick) noexcept
{
    for (std::size_t i = 0; i < score.hairpins.size(); ++i)
        if (tick >= score.hairpins[i].from && tick < score.hairpins[i].to)
            return static_cast<int> (i);

    return -1;
}

/** from부터 to 앞까지에 걸친 쐐기를 잘라 낸다: 걸친 것은 바깥쪽만 남기고, 남은 조각이 너무 짧으면 지운다. */
inline void cutHairpins (Score& score, std::int64_t from, std::int64_t to)
{
    if (to <= from)
        return;

    std::vector<ScoreHairpin> kept;
    kept.reserve (score.hairpins.size() + 1);

    for (const auto& hairpin : score.hairpins)
    {
        if (hairpin.to <= from || hairpin.from >= to)
        {
            kept.push_back (hairpin);
            continue;
        }

        if (from - hairpin.from >= shortestHairpin)
            kept.push_back ({ hairpin.from, from, hairpin.louder });

        if (hairpin.to - to >= shortestHairpin)
            kept.push_back ({ to, hairpin.to, hairpin.louder });
    }

    score.hairpins = std::move (kept);
}

/** from부터 to 앞까지에 크레센도(louder)나 디크레센도를 놓는다. 그 구간에 걸쳐 있던 것은 겹치는 만큼 잘려 나간다.
    너무 짧거나(16분음표 하나보다) 첫 마디 앞이면 놓지 않는다. 놓았으면 true. */
inline bool addHairpin (Score& score, std::int64_t from, std::int64_t to, bool louder)
{
    if (from < 0 || to - from < shortestHairpin)
        return false;

    cutHairpins (score, from, to);
    score.hairpins.push_back ({ from, to, louder });
    std::stable_sort (score.hairpins.begin(), score.hairpins.end(), [] (const ScoreHairpin& a, const ScoreHairpin& b) { return a.from < b.from; });
    return true;
}

inline void removeHairpin (Score& score, int index)
{
    if (index >= 0 && index < static_cast<int> (score.hairpins.size()))
        score.hairpins.erase (score.hairpins.begin() + index);
}

/** 음표를 다른 칸으로 옮긴다 (애매한 음표를 옆 칸으로). 그 칸에 같은 패드가 있거나 음수 틱이면 옮기지 않는다.
    옮긴 음표는 애매한 음표가 아니다. 옮겼으면 그 음표의 새 번호, 아니면 -1. */
inline int moveNote (Score& score, int index, std::int64_t toTick)
{
    if (index < 0 || index >= static_cast<int> (score.notes.size()) || toTick < 0)
        return -1;

    auto& note = score.notes[static_cast<std::size_t> (index)];

    if (note.tick == toTick || findNote (score, toTick, note.pad) >= 0)
        return -1;

    const auto pad = note.pad;
    note.tick = toTick;
    note.flags = static_cast<std::uint8_t> (note.flags & ~ScoreNote::uncertain);
    score.sortNotes();
    return findNote (score, toTick, pad);
}

//==============================================================================
// 마디 복사

/** 복사해 둔 마디들. 음표의 틱은 첫 마디의 처음부터 센다. */
struct ScoreClip
{
    int numBars = 0;
    std::vector<ScoreNote> notes;
    std::vector<ScoreHairpin> hairpins;    // 그 마디들 안의 크레센도·디크레센도 (밖으로 걸친 것은 안쪽만)

    bool isEmpty() const noexcept    { return numBars <= 0; }
};

inline ScoreClip copyBars (const Score& score, int firstBar, int numBars)
{
    ScoreClip clip;
    clip.numBars = std::max (0, numBars);

    const auto from = static_cast<std::int64_t> (firstBar) * score.ticksPerBar();
    const auto to = from + static_cast<std::int64_t> (clip.numBars) * score.ticksPerBar();

    for (const auto& note : score.notes)
    {
        if (note.tick >= from && note.tick < to)
        {
            clip.notes.push_back (note);
            clip.notes.back().tick -= from;
        }
    }

    for (const auto& hairpin : score.hairpins)
    {
        const auto begin = std::max (hairpin.from, from), end = std::min (hairpin.to, to);

        if (end - begin >= shortestHairpin)
            clip.hairpins.push_back ({ begin - from, end - from, hairpin.louder });
    }

    return clip;
}

/** 마디들의 음표와 쐐기를 지운다 (마디는 남는다). 지운 음표 수를 돌려준다. */
inline int clearBars (Score& score, int firstBar, int numBars)
{
    const auto from = static_cast<std::int64_t> (firstBar) * score.ticksPerBar();
    const auto to = from + static_cast<std::int64_t> (std::max (0, numBars)) * score.ticksPerBar();
    cutHairpins (score, from, to);
    return static_cast<int> (std::erase_if (score.notes, [from, to] (const ScoreNote& note) { return note.tick >= from && note.tick < to; }));
}

/** atBar부터 clip을 times번 잇달아 넣는다. 그 자리의 마디들은 먼저 비운다. 악보가 그만큼 길어진다. */
inline void pasteBars (Score& score, int atBar, const ScoreClip& clip, int times = 1)
{
    if (clip.isEmpty() || times <= 0 || atBar < 0)
        return;

    clearBars (score, atBar, clip.numBars * times);

    for (int i = 0; i < times; ++i)
    {
        const auto offset = static_cast<std::int64_t> (atBar + i * clip.numBars) * score.ticksPerBar();

        for (const auto& note : clip.notes)
        {
            score.notes.push_back (note);
            score.notes.back().tick += offset;
        }

        for (const auto& hairpin : clip.hairpins)
            score.hairpins.push_back ({ hairpin.from + offset, hairpin.to + offset, hairpin.louder });
    }

    std::stable_sort (score.hairpins.begin(), score.hairpins.end(), [] (const ScoreHairpin& a, const ScoreHairpin& b) { return a.from < b.from; });
    score.numBars = std::max (score.barCount(), atBar + clip.numBars * times);
    score.sortNotes();
}

/** firstBar부터 numBars마디를 그 바로 뒤에 times번 되풀이한다 (뒤에 있던 것은 그만큼 덮인다). */
inline void repeatBars (Score& score, int firstBar, int numBars, int times)
{
    pasteBars (score, firstBar + numBars, copyBars (score, firstBar, numBars), times);
}

/** 박 격자의 기준점들을 박 순으로 줄 세우고, 첫 기준점의 시각에서부터 템포대로 시각을 다시 센다.
    같은 박에 둘이 놓였으면 뒤의 것을 남기고(첫 기준점이면 템포만 받는다), 앞과 템포가 같은 기준점은 뺀다. */
inline void retimeAnchors (Score& score, std::vector<TempoAnchor> anchors)
{
    if (anchors.empty())
        return;

    std::stable_sort (anchors.begin(), anchors.end(), [] (const TempoAnchor& a, const TempoAnchor& b) { return a.beat < b.beat; });
    std::vector<TempoAnchor> cleaned { anchors.front() };

    for (std::size_t i = 1; i < anchors.size(); ++i)
    {
        auto& previous = cleaned.back();

        if (std::abs (anchors[i].beat - previous.beat) < 1.0e-6)
        {
            previous.bpm = anchors[i].bpm;    // 같은 박: 뒤의 템포가 이긴다. 시각은 그대로다

            if (cleaned.size() > 1 && std::abs (cleaned[cleaned.size() - 2].bpm - previous.bpm) < 1.0e-9)
                cleaned.pop_back();

            continue;
        }

        if (std::abs (anchors[i].bpm - previous.bpm) < 1.0e-9)
            continue;

        cleaned.push_back ({ previous.seconds + (anchors[i].beat - previous.beat) * 60.0 / previous.bpm, anchors[i].beat, anchors[i].bpm });
    }

    const auto beatsPerBar = score.tempo.beatsPerBar;
    score.tempo.setAnchors (std::move (cleaned));
    score.tempo.beatsPerBar = beatsPerBar;
}

/** atBar번째 마디 앞에 빈 마디 count개를 넣는다. 그 뒤의 음표·쐐기·이름표·템포 바뀜이 그만큼 뒤로 간다
    (그 자리를 걸친 쐐기는 그만큼 길어진다). 곡이 이어진 악보에서는 뒤의 음표가 곡의 그만큼 뒤에서 울리게 된다. */
inline void insertBars (Score& score, int atBar, int count)
{
    if (count <= 0 || atBar < 0)
        return;

    const auto before = score.barCount();
    const auto at = static_cast<std::int64_t> (atBar) * score.ticksPerBar();
    const auto shift = static_cast<std::int64_t> (count) * score.ticksPerBar();

    for (auto& note : score.notes)
        if (note.tick >= at)
            note.tick += shift;

    for (auto& hairpin : score.hairpins)
    {
        if (hairpin.from >= at)
            hairpin.from += shift;

        if (hairpin.to > at)
            hairpin.to += shift;
    }

    for (auto& mark : score.marks)
        if (mark.bar >= atBar)
            mark.bar += count;

    // 템포 바뀜: 넣는 자리부터의 기준점을 뒤로 민다. 첫 기준점(악보의 처음)은 제자리에 둔다.
    auto anchors = score.tempo.getAnchors();
    std::stable_sort (anchors.begin(), anchors.end(), [] (const TempoAnchor& a, const TempoAnchor& b) { return a.beat < b.beat; });
    const auto atBeat = static_cast<double> (atBar) * score.beatsPerBar();

    for (std::size_t i = 1; i < anchors.size(); ++i)
        if (anchors[i].beat >= atBeat - 1.0e-6)
            anchors[i].beat += static_cast<double> (count) * score.beatsPerBar();

    retimeAnchors (score, std::move (anchors));
    score.numBars = std::max (before, atBar) + count;
}

/** firstBar부터 count마디를 들어낸다: 그 안의 음표·쐐기·이름표는 없어지고 뒤의 것들이 그만큼 앞으로 온다.
    들어낸 마디 안에서 바뀐 템포는 그 자리부터 이어진다. 마디가 하나는 남는다. */
inline void removeBars (Score& score, int firstBar, int count)
{
    const auto before = score.barCount();
    firstBar = std::max (0, firstBar);
    count = std::min (count, before - firstBar);

    if (count <= 0)
        return;

    const auto from = static_cast<std::int64_t> (firstBar) * score.ticksPerBar();
    const auto shift = static_cast<std::int64_t> (count) * score.ticksPerBar();
    const auto to = from + shift;

    clearBars (score, firstBar, count);

    for (auto& note : score.notes)
        if (note.tick >= to)
            note.tick -= shift;

    // 잘라 낸 뒤의 쐐기는 그 구간의 앞이나 뒤에만 있다. 앞뒤의 조각이 맞닿아도 따로 둔다.
    for (auto& hairpin : score.hairpins)
    {
        if (hairpin.from >= to)
        {
            hairpin.from -= shift;
            hairpin.to -= shift;
        }
    }

    std::erase_if (score.marks, [firstBar, count] (const ScoreMark& mark) { return mark.bar >= firstBar && mark.bar < firstBar + count; });

    for (auto& mark : score.marks)
        if (mark.bar >= firstBar + count)
            mark.bar -= count;

    // 템포 바뀜: 들어낸 마디 안의 것은 그 자리(firstBar의 첫 박)로 모으고, 뒤의 것은 앞으로 당긴다.
    auto anchors = score.tempo.getAnchors();
    std::stable_sort (anchors.begin(), anchors.end(), [] (const TempoAnchor& a, const TempoAnchor& b) { return a.beat < b.beat; });
    const auto fromBeat = static_cast<double> (firstBar) * score.beatsPerBar();
    const auto toBeat = fromBeat + static_cast<double> (count) * score.beatsPerBar();

    for (std::size_t i = 1; i < anchors.size(); ++i)
    {
        if (anchors[i].beat >= toBeat - 1.0e-6)
            anchors[i].beat -= toBeat - fromBeat;
        else if (anchors[i].beat > fromBeat)
            anchors[i].beat = fromBeat;
    }

    retimeAnchors (score, std::move (anchors));
    score.numBars = std::max (1, before - count);
}

} // namespace hvd
