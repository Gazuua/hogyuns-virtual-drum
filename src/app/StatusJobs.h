#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <functional>
#include <optional>
#include <vector>

#include "Widgets.h"

/** 윗줄 가운데 상태 등에 띄울 '돌아가는 일'. 세션을 한 번 읽은 것(Jobs)에서 띄울 하나를 고른다 (choose).
    앞선 차례: 받아 적기 > 녹음 > MIDI 기록 > 녹화 > 영상 만들기 > 드럼 빼기 > 킷 복제 > 자동연주 > 다시 듣기.
    여럿이 돌면 앞선 하나와 "+n"이고, 툴팁에 전부 적는다. 그 일을 멈출 버튼이 지금 화면에 없을 때만 [■]를 붙인다. */
namespace statusjobs
{

enum class Job
{
    scoreRecording,     // 받아 적기 (카운트인 포함)
    wavRecording,       // 녹음 (WAV)
    takeRecording,      // MIDI 기록
    videoMarking,       // 녹화 (누른 때부터 친 것을 영상으로)
    makingVideo,        // 영상 만드는 중
    makingBacking,      // 드럼 빼는 중
    copyingKit,         // 킷 복제 중 (샘플까지 복사)
    autoplay,           // 자동연주
    takePlayback        // MIDI 기록 다시 듣기
};

inline constexpr int numJobs = 9;

/** 세션에서 읽은 지금 상태. */
struct Jobs
{
    std::array<bool, numJobs> running {};

    bool countingIn = false;        // 받아 적기 전에 한 마디 세는 중
    int countInBeats = 0;           // 그 마디의 박 수
    int countInBeat = -1;           // 지금 박 (0부터, 아직 없으면 -1)
    bool newScore = false;          // 곡의 새 악보를 받아 적는 중
    int recordedHits = 0;
    double wavSeconds = 0.0;
    int takeHits = 0;
    double markSeconds = 0.0;
    float videoProgress = 0.0f;     // 0 ~ 1
    float backingProgress = -1.0f;  // 0 ~ 1, 모르면 음수
    float kitCopyProgress = 0.0f;   // 0 ~ 1
    juce::String autoplayVoices;    // 자동연주가 대신 치는 악기 ("킥"). 전부면 빈 글

    bool is (Job job) const noexcept    { return running[static_cast<std::size_t> (job)]; }
    void set (Job job, bool on = true)  { running[static_cast<std::size_t> (job)] = on; }
};

/** 상태 등에 띄울 것. job이 비면 아무것도 돌지 않는다. */
struct Lamp
{
    ui::StatusLamp::State state;
    std::optional<Job> job;
    bool stop = false;              // [■]를 붙인다
    bool stopRecord = false;        // [■]가 녹음 계열(받아 적기 · 카운트인, 녹음, MIDI 기록, 녹화)이라 불씨 색
    juce::String stopTooltip;       // "녹음 정지"
    juce::String tooltip;           // 도는 일 전부, 한 줄에 하나
};

/** canStopHere는 지금 화면에 그 일을 멈출 버튼이 보이는지다 (ui::Page::canStopJob). 있으면 [■]를 붙이지 않는다.
    드럼 빼기는 [■]가 없다 (반주 화면의 [드럼 빼기]로 끈다). */
Lamp choose (const Jobs&, const std::function<bool (Job)>& canStopHere);

/** 한 줄 설명: "받아 적는 중 · 37타". 툴팁과 검사에 쓴다. */
juce::String describe (Job, const Jobs&);

/** 자리가 모자랄 때 차례로 줄인 모양. 맨 앞은 state 그대로, 갈수록 좁다. 쓰는 쪽은 들어가는 첫 것을 고른다 (모두 넘치면 마지막).
    숫자 꼬리 → "+n" → 박 점이 있으면(카운트인) 글을 "세는 중"으로 → 박 점 대신 "2/4" → 앞머리 없이 글만. 툴팁에는 늘 전부 있다. */
std::vector<ui::StatusLamp::State> shortenings (const ui::StatusLamp::State& state);

} // namespace statusjobs
