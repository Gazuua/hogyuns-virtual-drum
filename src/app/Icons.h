#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

/** 코드로 그리는 아이콘. 24 격자의 선 아이콘이고 획은 1.75(24 기준), 끝과 꺾임은 둥글다.
    글꼴 기호(◀ ▶ ⋯)는 쓰지 않는다. 버튼에 붙일 때는 ui::setButtonIcon (LookAndFeel.h). */
namespace ui
{

enum class Icon
{
    // 재생
    play, pause, stop, record, toStart, loop, speed, metronome, tempo, beat,
    // 화면 틀
    gear, more, clock, warning, info, flag, close, check, plus, minus,
    chevronDown, chevronUp, chevronLeft, chevronRight,
    // 고치기
    copy, paste, repeat, clear, undo, redo, edit, trash, move, importIn, refresh,
    // 그 밖
    video, folder, volume, mute, grid, drum, keys, note, bars
};

namespace icons
{
    inline constexpr int count = static_cast<int> (Icon::bars) + 1;

    /** 아이콘을 area 가운데에 정사각형으로 그린다 (변은 area의 짧은 변). */
    void draw (juce::Graphics&, Icon, juce::Rectangle<float> area, juce::Colour colour);

    /** 그 크기로 그린 모양 (획을 채운 경로). 검사와 그림 합치기에 쓴다. 0..24 격자를 size로 줄인다. */
    juce::Path outline (Icon, float size);

    /** 이름 ("play", "chevronDown"...). 검사와 부품 모음 화면에 쓴다. */
    const char* name (Icon);
}

} // namespace ui
