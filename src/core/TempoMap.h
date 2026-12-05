#pragma once

#include <algorithm>
#include <vector>

namespace hvd
{

/** 템포가 일정한 구간의 시작: 곡의 seconds가 beat번째 박이고, 거기서부터 bpm으로 간다. */
struct TempoAnchor
{
    double seconds = 0.0;
    double beat = 0.0;
    double bpm = 120.0;
};

/** 곡의 박 격자: 곡 안의 시각과 박 번호를 서로 바꾼다. 박 0이 첫 마디의 첫 박이다.

    템포가 일정한 곡은 기준점 하나로 끝난다. 템포가 바뀌는 곡은 그 자리마다 기준점을 둔다 (시각과 박 번호가 함께 커지게).
    첫 기준점 앞은 첫 기준점의 템포로 거슬러 센다 (음수 박).
*/
class TempoMap
{
public:
    TempoMap() = default;

    /** 템포가 일정한 격자. firstBeatSeconds가 박 0이다. */
    TempoMap (double bpm, double firstBeatSeconds)
    {
        if (bpm > 0.0)
            anchors.push_back ({ firstBeatSeconds, 0.0, bpm });
    }

    bool isValid() const noexcept                                  { return ! anchors.empty(); }
    const std::vector<TempoAnchor>& getAnchors() const noexcept    { return anchors; }

    /** 기준점들을 정한다. 시각 순으로 줄 세우고, 템포가 0 이하인 것은 버린다. */
    void setAnchors (std::vector<TempoAnchor> newAnchors)
    {
        std::erase_if (newAnchors, [] (const TempoAnchor& anchor) { return ! (anchor.bpm > 0.0); });
        std::stable_sort (newAnchors.begin(), newAnchors.end(),
                          [] (const TempoAnchor& a, const TempoAnchor& b) { return a.seconds < b.seconds; });
        anchors = std::move (newAnchors);
    }

    /** 그 시각의 템포. 격자가 없으면 0. */
    double bpmAt (double seconds) const noexcept
    {
        return isValid() ? anchorAt (seconds).bpm : 0.0;
    }

    /** 그 시각의 박 하나 길이(초). 격자가 없으면 0. */
    double beatSecondsAt (double seconds) const noexcept
    {
        return isValid() ? 60.0 / anchorAt (seconds).bpm : 0.0;
    }

    /** 시각 → 박 번호(소수). 격자가 없으면 0. */
    double beatAt (double seconds) const noexcept
    {
        if (! isValid())
            return 0.0;

        const auto& anchor = anchorAt (seconds);
        return anchor.beat + (seconds - anchor.seconds) * anchor.bpm / 60.0;
    }

    /** 박 번호 → 시각. 격자가 없으면 0. */
    double secondsAt (double beat) const noexcept
    {
        if (! isValid())
            return 0.0;

        const auto* chosen = &anchors.front();

        for (const auto& anchor : anchors)
        {
            if (anchor.beat > beat)
                break;

            chosen = &anchor;
        }

        return chosen->seconds + (beat - chosen->beat) * 60.0 / chosen->bpm;
    }

    int beatsPerBar = 4;

private:
    /** seconds가 든 구간의 기준점. 첫 기준점보다 앞이면 첫 기준점. */
    const TempoAnchor& anchorAt (double seconds) const noexcept
    {
        const auto* chosen = &anchors.front();

        for (const auto& anchor : anchors)
        {
            if (anchor.seconds > seconds)
                break;

            chosen = &anchor;
        }

        return *chosen;
    }

    std::vector<TempoAnchor> anchors;
};

} // namespace hvd
