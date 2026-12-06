#include "StatusJobs.h"

#include "Format.h"
#include "Text.h"

namespace statusjobs
{

namespace
{

using Kind = ui::StatusLamp::Kind;

constexpr Job order[numJobs] = { Job::scoreRecording, Job::wavRecording, Job::takeRecording, Job::videoMarking,
                                 Job::makingVideo, Job::makingBacking, Job::autoplay, Job::takePlayback };

juce::String percentOf (float fraction)
{
    return ui::formatPercent (juce::jlimit (0.0f, 1.0f, fraction) * 100.0f);
}

/** 상태 등의 모양: 글, 숫자 꼬리, 종류, 앞머리. */
ui::StatusLamp::State stateOf (Job job, const Jobs& jobs)
{
    ui::StatusLamp::State state;

    switch (job)
    {
        case Job::scoreRecording:
            if (jobs.countingIn)
            {
                // 카운트인: 박 점이 하나씩 켜진다. 아직 적지 않으므로 녹음 색이 아니다.
                state.text = ko ("한 마디 세는 중");
                state.beats = juce::jlimit (1, 12, jobs.countInBeats);
                state.beat = juce::jlimit (-1, state.beats - 1, jobs.countInBeat);
                return state;
            }

            state.kind = Kind::record;
            state.text = ko ("받아 적는 중");
            state.tail = ui::withCommas (jobs.recordedHits) + ko ("타");
            return state;

        case Job::wavRecording:
            state.kind = Kind::record;
            state.text = ko ("녹음 중");
            state.tail = ui::formatTime (jobs.wavSeconds);
            return state;

        case Job::takeRecording:
            state.kind = Kind::record;
            state.text = ko ("MIDI 기록 중");
            state.tail = ui::withCommas (jobs.takeHits) + ko ("타");
            return state;

        case Job::videoMarking:
            state.kind = Kind::record;
            state.text = ko ("녹화 중");
            state.tail = ui::formatTime (jobs.markSeconds);
            return state;

        case Job::makingVideo:
            state.icon = ui::Icon::video;
            state.text = ko ("영상 만드는 중");
            state.tail = percentOf (jobs.videoProgress);
            state.progress = juce::jlimit (0.0f, 1.0f, jobs.videoProgress);
            return state;

        case Job::makingBacking:
            state.icon = ui::Icon::drum;
            state.text = ko ("드럼 빼는 중");

            if (jobs.backingProgress >= 0.0f)
            {
                state.tail = percentOf (jobs.backingProgress);
                state.progress = juce::jlimit (0.0f, 1.0f, jobs.backingProgress);
            }

            return state;

        case Job::autoplay:
            state.icon = ui::Icon::play;
            state.text = ko ("자동연주 중");
            state.tail = jobs.autoplayVoices;
            return state;

        case Job::takePlayback:
            state.icon = ui::Icon::play;
            state.text = ko ("다시 듣는 중");
            return state;
    }

    return state;
}

juce::String stopTooltipOf (Job job)
{
    switch (job)
    {
        case Job::scoreRecording:   return ko ("받아 적기 마치기");
        case Job::wavRecording:     return ko ("녹음 정지");
        case Job::takeRecording:    return ko ("MIDI 기록 정지");
        case Job::videoMarking:     return ko ("녹화 정지");
        case Job::makingVideo:      return ko ("영상 만들기 취소");
        case Job::makingBacking:    return {};
        case Job::autoplay:         return ko ("자동연주 멈춤");
        case Job::takePlayback:     return ko ("다시 듣기 정지");
    }

    return {};
}

} // namespace

bool pageCanStop (Job job, const juce::String& page)
{
    switch (job)
    {
        case Job::scoreRecording:   return page == "play" || page == "score";                         // [마치기]
        case Job::wavRecording:
        case Job::takeRecording:
        case Job::videoMarking:
        case Job::takePlayback:     return page == "track";                                           // [정지]
        case Job::makingVideo:      return page == "track" || page == "practice" || page == "score";  // [취소]
        case Job::makingBacking:    return true;                                                      // [■] 없음
        case Job::autoplay:         return page == "play" || page == "score";                         // [멈춤]
    }

    return true;
}

juce::String describe (Job job, const Jobs& jobs)
{
    const auto state = stateOf (job, jobs);
    auto text = state.text;

    if (job == Job::scoreRecording && jobs.newScore && ! jobs.countingIn)
        text = ko ("새 악보 받아 적는 중");

    if (job == Job::autoplay && state.tail.isNotEmpty())
        return text + ko (" · 악기 ") + state.tail;

    return state.tail.isNotEmpty() ? text + ko (" · ") + state.tail : text;
}

std::vector<ui::StatusLamp::State> shortenings (const ui::StatusLamp::State& state)
{
    std::vector<ui::StatusLamp::State> list { state };
    auto next = state;

    const auto add = [&list, &next]
    {
        if (! (next == list.back()))
            list.push_back (next);
    };

    next.tail.clear();
    add();

    next.more = 0;
    add();

    // 카운트인: 박 점은 두고 글을 줄인 뒤, 그래도 넓으면 박 점 대신 지금 박 "2/4"
    if (next.beats > 0)
    {
        next.text = ko ("세는 중");
        add();

        next.tail = juce::String (juce::jmax (-1, next.beat) + 1) + "/" + juce::String (next.beats);    // 첫 박 전에는 "0/4"
        next.beats = 0;
        next.beat = -1;
        add();
    }

    next.tail.clear();
    next.beats = 0;
    next.beat = -1;
    next.icon.reset();
    add();

    return list;
}

Lamp choose (const Jobs& jobs, const juce::String& page)
{
    Lamp lamp;
    juce::StringArray lines;

    for (const auto job : order)
    {
        if (! jobs.is (job))
            continue;

        lines.add (describe (job, jobs));

        if (! lamp.job.has_value())
            lamp.job = job;
        else
            ++lamp.state.more;
    }

    if (! lamp.job.has_value())
        return {};

    const auto more = lamp.state.more;
    lamp.state = stateOf (*lamp.job, jobs);
    lamp.state.more = more;
    lamp.stop = ! pageCanStop (*lamp.job, page);
    lamp.stopTooltip = lamp.stop ? stopTooltipOf (*lamp.job) : juce::String();
    lamp.tooltip = lines.joinIntoString ("\n");
    return lamp;
}

} // namespace statusjobs
