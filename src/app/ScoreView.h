#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <functional>
#include <utility>
#include <vector>

#include "core/Score.h"
#include "core/ScoreLayout.h"

namespace ui { struct Theme; }    // Theme.h

/** 오선 드럼 악보를 그린다. 한 줄에 마디 몇 개(기본 넷)를 놓고 세로로 넘긴다.

    음표 길이·쉼표·꼬리는 hvd::layoutBars가 정한 대로 그린다. 그림은 이미지 없이 코드로 그리고, 색은 테마에서 읽는다
    (머리는 악기 색). 악보는 바뀔 때만 다시 그리고(버퍼에 그려 둔다), 재생선은 그 위에 따로 얹어 그 자리만 다시 그린다.

    두 가지로 쓴다: 악보 화면(높이에 다 들어가는 정수 줄, 휠로 넘김)과 연주 화면의 악보 줄(setFixedRows (2): 지금 줄과 다음 줄).
    악보 화면에서는 줄 사이를 폭으로 정한 뒤(12px까지) 마지막 줄의 세기 띠까지 다 들어가게 줄인다. 잘린 줄은 그리지 않는다.

    고치기(setEditing): 빈 자리를 누르면 그 칸·그 자리를 알리고(onSpotClicked), 음표를 누르면 그 음표를 알린다(onNoteClicked).
    음표 위에서 Alt를 누른 채 휠을 돌리거나 오른쪽 단추를 누른 것, 음표를 옆 칸으로 끌어 놓은 것도 알린다 (휠만 돌리면 넘긴다). 줄 위쪽의 마디 번호 띠를
    누르거나 끌면 마디를 고른다. 오선 아래의 세기 띠를 옆으로 끌면 크레센도(오른쪽으로)나 디크레센도(왼쪽으로)를 놓는다.
    악보를 바꾸는 일은 받는 쪽(악보 화면)이 한다: 여기서는 어디를 눌렀는지만 안다.
    마우스를 올린 자리에서 무엇을 할 수 있는지는 툴팁으로 알린다.
*/
class ScoreView final : public juce::Component,
                        public juce::TooltipClient
{
public:
    ScoreView();

    /** 그릴 악보. nullptr이면 비운다. serial(악보가 바뀔 때마다 달라지는 번호)이 달라졌을 때만 다시 조판한다.
        그리는 데 쓰는 것은 여기서 모두 옮겨 두므로, 부른 뒤에 악보가 없어져도 된다. */
    void setScore (const hvd::Score* scoreToShow, std::uint32_t serial);

    /** 재생선의 자리(틱). 음수면 숨긴다. follow이면 재생선이 든 줄이 맨 위에 오게 넘긴다 (다음 줄이 미리 보인다). */
    void setPlayhead (double tick, bool follow);

    /** 재생선이 그려지는 곳 (이 부품 안의 좌표: 가운데가 선이다). 보이지 않으면 false. 영상에서는 재생선을 따로 그린다. */
    bool getPlayheadArea (juce::Rectangle<float>& area) const;

    /** 한 줄의 마디 수 (1 ~ 8). */
    void setBarsPerRow (int bars);
    int getBarsPerRow() const noexcept                { return barsPerRow; }

    /** 보이는 줄 수를 정한다 (연주 화면의 악보 줄). 0이면 높이에 들어가는 만큼 보이고 휠로 넘긴다. */
    void setFixedRows (int rows);

    /** 머리를 악기 색으로 칠할지. 끄면 글자색 한 가지. */
    void setColoured (bool shouldColour);

    /** 화면 테마 대신 이 색으로 그린다 (종이 악보: ScoreSheet). 선도 옅게 하지 않고 받은 색 그대로 긋는다
        (옅은 가는 선은 인쇄하면 끊겨 보인다). nullptr이면 화면 테마로 돌아간다. 넘긴 것은 이 부품보다 오래 살아야 한다. */
    void setPalette (const ui::Theme* paletteToUse);

    /** 되풀이해 듣는 마디들을 줄 위쪽에 표시한다 (0부터, 끝 마디 포함). 없으면 -1. */
    void setLoopBars (int firstBar, int lastBar);

    /** 맨 위에 보이는 줄 (0부터). */
    int getFirstRow() const noexcept                  { return firstRow; }
    void setFirstRow (int row);

    /** 악보 전체의 줄 수와 한 번에 다 보이는 줄 수 (위치 막대가 쓴다). */
    int getNumRows() const noexcept                   { return numRows(); }
    int getNumVisibleRows() const noexcept            { return numVisibleRows(); }

    /** 줄의 위치를 넘겼을 때 (휠, setFirstRow). */
    std::function<void()> onRowsScrolled;

    /** 줄 사이 (오선의 줄과 줄 사이, px). */
    float getStaffSpace() const noexcept              { return metrics.space; }

    /** 그 마디가 온전히 보이지 않으면 그 줄이 맨 위에 오게 넘긴다. */
    void showBar (int bar);

    /** 마디를 눌렀을 때 (고치는 중이 아닐 때). bar는 0부터. */
    std::function<void (int bar)> onBarClicked;

    //==============================================================================
    // 고치기

    /** 켜면 악보를 눌러 고친다. 끄면 누른 마디를 알리기만 한다 (onBarClicked).
        줄 위쪽의 마디 번호 띠는 어느 때나 마디를 고른다 (누르거나 끌어서). */
    void setEditing (bool shouldEdit);
    bool isEditing() const noexcept                   { return editing; }

    /** 찍는 칸: 박을 나눈 수 (2 = 8분음표, 4 = 16분음표, 3 = 셋잇단, 8 = 32분음표). */
    void setGrid (int cellsPerBeat);
    int getGrid() const noexcept                      { return grid; }

    /** 고른 마디들 (0부터, 양 끝 포함). 고른 것이 없으면 false. */
    bool getSelectedBars (int& firstBar, int& lastBar) const noexcept;

    /** 마디를 고른다. firstBar가 음수면 푼다. */
    void selectBars (int firstBar, int lastBar);

    std::function<void (int note)> onNoteClicked;                         // 음표를 눌렀다. note는 Score::notes의 번호
    std::function<void (std::int64_t tick, int step)> onSpotClicked;      // 빈 자리를 눌렀다: 찍는 칸의 틱과 오선의 자리
    std::function<void (int note, int direction)> onNoteWheeled;          // 음표 위에서 Alt+휠을 돌렸다 (위로 +1, 아래로 -1)
    std::function<void (int note)> onNoteRightClicked;                    // 음표를 오른쪽 단추로 눌렀다
    std::function<void (int note, std::int64_t toTick)> onNoteDragged;    // 음표를 옆 칸으로 끌어 놓았다
    std::function<void()> onSelectionChanged;                             // 고른 마디가 바뀌었다
    std::function<void (int bar)> onBarsRightClicked;                     // 마디 번호 띠를 오른쪽 단추로 눌렀다 (그 마디가 골라져 있다. 편집 중이 아니어도)

    // 세기 띠(오선 아래): 끌어 놓은 구간과, 놓여 있는 쐐기를 누른 것. hairpin은 Score::hairpins의 번호
    std::function<void (std::int64_t fromTick, std::int64_t toTick, bool louder)> onHairpinDrawn;
    std::function<void (int hairpin)> onHairpinClicked;
    std::function<void (int hairpin)> onHairpinRightClicked;

    /** 음표 하나(Score::notes의 번호)를 불티색 고리로 짚는다 (애매한 음표를 차례로 볼 때). 음수면 지운다.
        악보가 바뀌면 지워진다 (번호가 달라질 수 있다). */
    void setFocusNote (int note);
    int getFocusNote() const noexcept               { return focusNote; }

    /** 패드 id가 화면에 보일 이름 (지금 킷의 이름). 고치는 중에 마우스를 올린 자리나 음표가 어느 악기인지 곁에 적는 데 쓴다.
        정해 두지 않으면 이름을 적지 않는다. */
    std::function<juce::String (const std::string& pad)> onPadName;

    /** 마우스가 그 자리에 있을 때의 표시를 한다: 놓일 음표와 그 자리의 악기 이름, 음표 위에서는 그 음표의 악기 이름.
        mouseMove가 부른다 (검사도 부른다). */
    void hoverAt (juce::Point<float> point)         { updateHover (point); }

    /** 마우스를 올린 자리 곁에 적힌 악기 이름 (보이지 않으면 빈 글. 검사용). 곁에 자리("2마디 3박")와 안내도 적힌다. */
    juce::String getHoverName() const               { return hoverName.isVisible() ? hoverName.text : juce::String(); }
    juce::String getHoverHint() const               { return hoverName.isVisible() ? hoverName.hint : juce::String(); }

    /** 재생선을 비켜 마디 번호를 옮긴 마디 (없으면 -1. 검사용). */
    int getDodgedBar() const noexcept               { return dodgeBar; }

    /** 그 틱(from)에서 시작하는 세기 띠의 자리 (이 부품 안의 좌표: 쐐기가 그려지는 높이). */
    juce::Point<float> lanePoint (std::int64_t tick) const;

    /** 그 자리에 그려진 크레센도·디크레센도의 번호. 세기 띠가 아니거나 없으면 -1. */
    int hairpinAt (juce::Point<float> point) const;

    /** 그 자리(이 부품 안의 좌표)에 그려진 음표의 번호. 없으면 -1. */
    int noteAt (juce::Point<float> point) const;

    /** 그 자리가 가리키는 찍는 칸의 틱과 오선의 자리. 악보 밖이면 false. */
    bool spotAt (juce::Point<float> point, std::int64_t& tick, int& step) const;

    /** 그 틱·그 자리가 그려지는 곳 (이 부품 안의 좌표). 보이는 줄이 아니어도 계산한 값을 준다. */
    juce::Point<float> pointOf (std::int64_t tick, int step) const;

    /** 그 마디의 번호 띠 가운데 (마디를 고를 때 누르는 곳). */
    juce::Point<float> barNumberPoint (int bar) const;

    /** 그 폭에서 한 줄의 높이. 연주 화면이 악보 줄의 자리를 잡을 때 쓴다. */
    static int rowHeightFor (int width, int barsPerRow);

    void paint (juce::Graphics&) override;
    void resized() override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
    juce::String getTooltip() override;

private:
    /** 재생선: 세로줄 하나와 위의 세모 (불빛, 둘레에 어두운 테). 악보 위에 얹어 자리만 옮긴다. */
    class Playhead final : public juce::Component
    {
    public:
        Playhead();
        void paint (juce::Graphics&) override;
    };

    /** 마우스를 올린 자리에 놓일 음표를 흐리게 보인다 (끄는 동안에는 옮겨 갈 자리). */
    class HoverMark final : public juce::Component
    {
    public:
        HoverMark();
        void paint (juce::Graphics&) override;
    };

    /** 마우스를 올린 자리의 악기 이름: 작은 글 상자. 놓일 음표나 올려 둔 음표의 오른쪽 위에 뜬다. */
    class HoverName final : public juce::Component
    {
    public:
        HoverName();
        void paint (juce::Graphics&) override;
        int getIdealWidth() const;

        juce::String text, detail, hint;    // 악기 이름, 자리("2마디 3박"), 옅은 안내("Alt+휠 소리")

    private:
        juce::String mainText() const;
    };

    /** 마디 번호 띠에 마우스를 올린 마디를 옅게 밝힌다 (누르면 마디를 고르는 곳이라는 표시). */
    class BandHover final : public juce::Component
    {
    public:
        BandHover();
        void paint (juce::Graphics&) override;
    };

    /** 한 줄의 치수. 오선 줄 사이(space)가 모든 크기의 기준이다. */
    struct Metrics
    {
        float space = 10.0f;          // 오선의 줄과 줄 사이
        float rowHeight = 126.0f;
        int visibleRows = 1;          // 다 보이는 줄 수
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
    int barAt (juce::Point<float> point) const;                // 그 자리의 마디. 악보 밖이면 -1
    bool isInNumberBand (juce::Point<float> point) const;      // 줄 위쪽의 마디 번호 띠인지
    bool isInLane (juce::Point<float> point) const;            // 오선 아래의 세기 띠인지
    std::int64_t tickAt (juce::Point<float> point) const;      // 그 자리의 틱 (칸에 맞추지 않는다). 악보 밖이면 -1
    int noteAt (juce::Point<float> point, int& step) const;
    void showHoverAt (std::int64_t tick, int step);
    void showNameAt (juce::Point<float> head, const std::string& pad, std::int64_t tick, const juce::String& hint);    // 그 머리의 오른쪽 위에 악기 이름을 적는다
    void showBandAt (int bar);                                                // 마디 번호 띠를 밝힌다 (음수면 감춘다)
    float numberWidth (int bar) const;                                        // 마디 번호 글의 폭
    float labelsWidth (int bar) const;                                        // 마디 왼쪽 끝에서 이름표 · 템포 글의 끝까지 (없으면 0)
    void repaintNumberBand (int bar);
    void hideHover();
    void updateHover (juce::Point<float> point);

    void drawRow (juce::Graphics&, int row) const;
    void drawHairpin (juce::Graphics&, int row, std::int64_t from, std::int64_t to, bool louder, juce::Colour) const;
    void drawBeat (juce::Graphics&, const hvd::LaidBeat&, float beatLeft, float beatWidth, float mid) const;
    void drawHead (juce::Graphics&, const hvd::LaidHead&, float x, float y) const;
    void drawRest (juce::Graphics&, const hvd::LaidRest&, float x, float mid) const;
    juce::Colour colourOf (const hvd::LaidHead&) const;
    const ui::Theme& colours() const noexcept;                       // 그리는 색: 받은 색(setPalette), 없으면 화면 테마
    juce::Colour soft (juce::Colour, float alpha) const noexcept;    // 옅게 긋는 선의 색. 받은 색으로 그릴 때는 그대로

    // 지금 그리는 악보에서 옮겨 둔 것
    bool hasScore = false;
    std::uint32_t scoreSerial = 0;
    int beatsPerBar = 4;
    double ticksPerBar = 3840.0;
    std::vector<hvd::ScoreMark> marks;    // 구간 이름표 (bar 순)
    std::vector<hvd::ScoreHairpin> hairpins;    // 크레센도·디크레센도 (Score::hairpins 그대로)
    std::vector<std::pair<int, double>> tempoMarks;    // 템포가 바뀌는 마디와 그 템포 (bar 순). 템포가 하나뿐이면 비어 있다
    std::vector<hvd::LaidBar> bars;       // 악보 전체의 조판
    std::vector<std::string> notePads;    // 음표마다의 패드 (Score::notes의 번호로)
    std::vector<std::int64_t> noteTicks;  // 음표마다의 틱

    int barsPerRow = 4;
    int fixedRows = 0;
    int firstRow = 0;
    bool coloured = true;
    const ui::Theme* palette = nullptr;
    int loopFirst = -1, loopLast = -1;
    int focusNote = -1;                   // 고리로 짚은 음표
    double playheadTick = -1.0;
    int dodgeBar = -1, dodgeLeft = 0;     // 재생선을 비켜 번호를 옮긴 마디와 그 번호의 왼쪽 끝

    // 재생선이 있는 마디의 번호 · 이름표 폭 (글자 폭 재기는 마디나 크기, 악보가 바뀔 때만)
    int measuredBar = -1;
    float measuredSpace = 0.0f, measuredNumber = 0.0f, measuredLabels = 0.0f;
    std::uint32_t measuredSerial = 0;
    Metrics metrics;
    Playhead playhead;

    // 고치기
    enum class Press { none, bars, note, lane };

    bool editing = false;
    int grid = 4;
    int selectionFirst = -1, selectionLast = -1, selectionAnchor = -1;
    Press press = Press::none;
    int pressedNote = -1, pressedStep = 0;
    juce::Point<float> pressedAt;
    bool dragging = false;

    // 세기 띠를 끄는 중: 누른 칸과 지금 칸, 눌렀을 때 그 자리에 있던 쐐기
    std::int64_t laneStart = 0, laneNow = 0;
    int pressedHairpin = -1;
    HoverMark hoverMark;
    HoverName hoverName;
    BandHover bandHover;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreView)
};
