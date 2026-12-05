#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <vector>

#include "core/Score.h"
#include "core/ScoreLayout.h"

/** 오선 드럼 악보를 그린다. 한 줄에 마디 몇 개(기본 넷)를 놓고 세로로 넘긴다.

    음표 길이·쉼표·꼬리는 hvd::layoutBars가 정한 대로 그린다. 그림은 이미지 없이 코드로 그리고, 색은 테마에서 읽는다
    (머리는 악기 색). 악보는 바뀔 때만 다시 그리고(버퍼에 그려 둔다), 재생선은 그 위에 따로 얹어 그 자리만 다시 그린다.

    두 가지로 쓴다: 악보 화면(높이에 들어가는 만큼의 줄, 휠로 넘김)과 연주 화면의 악보 줄(setFixedRows (2): 지금 줄과 다음 줄).
*/
class ScoreView final : public juce::Component
{
public:
    ScoreView();

    /** 그릴 악보. nullptr이면 비운다. serial(악보가 바뀔 때마다 달라지는 번호)이 달라졌을 때만 다시 조판한다.
        그리는 데 쓰는 것은 여기서 모두 옮겨 두므로, 부른 뒤에 악보가 없어져도 된다. */
    void setScore (const hvd::Score* scoreToShow, std::uint32_t serial);

    /** 재생선의 자리(틱). 음수면 숨긴다. follow이면 재생선이 든 줄이 맨 위에 오게 넘긴다 (다음 줄이 미리 보인다). */
    void setPlayhead (double tick, bool follow);

    /** 한 줄의 마디 수 (1 ~ 8). */
    void setBarsPerRow (int bars);
    int getBarsPerRow() const noexcept                { return barsPerRow; }

    /** 보이는 줄 수를 정한다 (연주 화면의 악보 줄). 0이면 높이에 들어가는 만큼 보이고 휠로 넘긴다. */
    void setFixedRows (int rows);

    /** 머리를 악기 색으로 칠할지. 끄면 글자색 한 가지. */
    void setColoured (bool shouldColour);

    /** 맨 위에 보이는 줄 (0부터). */
    int getFirstRow() const noexcept                  { return firstRow; }
    void setFirstRow (int row);

    /** 마디를 눌렀을 때. bar는 0부터. */
    std::function<void (int bar)> onBarClicked;

    /** 그 폭에서 한 줄의 높이. 연주 화면이 악보 줄의 자리를 잡을 때 쓴다. */
    static int rowHeightFor (int width, int barsPerRow);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;

private:
    /** 재생선: 세로줄 하나와 위의 세모. 악보 위에 얹어 자리만 옮긴다. */
    class Playhead final : public juce::Component
    {
    public:
        Playhead();
        void paint (juce::Graphics&) override;
    };

    /** 한 줄의 치수. 오선 줄 사이(space)가 모든 크기의 기준이다. */
    struct Metrics
    {
        float space = 10.0f;          // 오선의 줄과 줄 사이
        float rowHeight = 126.0f;
        float left = 0.0f;            // 줄의 왼쪽 끝 (오선이 시작하는 곳)
        float lead = 28.0f;           // 음자리표가 차지하는 폭
        float barWidth = 200.0f;
        float padLeft = 15.0f, padRight = 5.0f;    // 마디 안에서 첫 칸 앞과 마지막 뒤의 여백
    };

    Metrics metricsFor (int width, int height) const;
    int numRows() const noexcept;
    int numVisibleRows() const noexcept;
    float rowTop (int row) const noexcept;             // 보이는 줄의 위쪽 y (firstRow 기준)
    float midOf (int row) const noexcept;              // 그 줄 오선 가운데 줄의 y
    float barLeft (int barInRow) const noexcept;
    float xOfTick (int barInRow, double tickInBar) const noexcept;
    void updatePlayhead();

    void drawRow (juce::Graphics&, int row) const;
    void drawBeat (juce::Graphics&, const hvd::LaidBeat&, float beatLeft, float beatWidth, float mid) const;
    void drawHead (juce::Graphics&, const hvd::LaidHead&, float x, float y) const;
    void drawRest (juce::Graphics&, const hvd::LaidRest&, float x, float mid) const;
    juce::Colour colourOf (const hvd::LaidHead&) const;

    // 지금 그리는 악보에서 옮겨 둔 것
    bool hasScore = false;
    std::uint32_t scoreSerial = 0;
    int beatsPerBar = 4;
    double ticksPerBar = 3840.0;
    std::vector<hvd::ScoreMark> marks;    // 구간 이름표 (bar 순)
    std::vector<hvd::LaidBar> bars;       // 악보 전체의 조판

    int barsPerRow = 4;
    int fixedRows = 0;
    int firstRow = 0;
    bool coloured = true;
    double playheadTick = -1.0;
    Metrics metrics;
    Playhead playhead;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreView)
};
