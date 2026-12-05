#pragma once

#include <cmath>

#include "Score.h"

namespace hvd
{

/** 악보의 박 격자를 고치는 일들. 음표가 울리는 시각은 그대로 두고 박과 마디를 세는 법만 바꾼다. */

/** 모든 음표를 beats박만큼 뒤로 센다 (틱에 더한다). 박 격자도 함께 옮겨 음표의 시각은 그대로다. */
inline void renumberBeats (Score& score, int beats)
{
    if (beats == 0)
        return;

    for (auto& note : score.notes)
        note.tick += static_cast<std::int64_t> (beats) * ticksPerBeat;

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

} // namespace hvd
