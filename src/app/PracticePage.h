#pragma once

#include <array>
#include <functional>
#include <map>
#include <vector>

#include "PracticeLog.h"
#include "Session.h"
#include "TrackControls.h"
#include "Ui.h"
#include "core/TempoFit.h"

/** 악기마다 박자가 어땠는지 한 줄씩 보여 준다: 가운데(0)가 박, 왼쪽이 빠름, 오른쪽이 늦음.
    띠는 타격의 가운데 80%가 놓인 범위이고, 흰 눈금은 가운뎃값이다. 오른쪽에 치우침(가운뎃값)과 흩어짐을 숫자로 적는다. */
class TimingRows final : public juce::Component
{
public:
    void setStats (const std::array<hvd::TimingStats, hvd::numPracticeGroups>& newStats);
    void paint (juce::Graphics&) override;

    static constexpr int rowHeight = 26;
    static constexpr int axisHeight = 18;

    /** 타격이 있는 악기 수에 맞는 높이. */
    int getIdealHeight() const;

private:
    std::array<hvd::TimingStats, hvd::numPracticeGroups> stats {};
};

/** 곡이 흐르는 동안 박자가 어떻게 변했는지 보여 준다: 가로는 곡의 시간, 세로는 빠름(아래)과 늦음(위).
    점은 타격 하나하나, 선은 구간(네 마디)마다의 가운뎃값, 띠는 그 구간의 가운데 80%다. */
class FlowChart final : public juce::Component
{
public:
    struct Point
    {
        float seconds = 0.0f;
        float offsetMs = 0.0f;
    };

    void setData (std::vector<Point> newPoints, std::vector<hvd::PracticeSection> newSections);
    void paint (juce::Graphics&) override;
    void mouseMove (const juce::MouseEvent&) override;
    void mouseExit (const juce::MouseEvent&) override;
    void mouseDown (const juce::MouseEvent&) override;
    void mouseDrag (const juce::MouseEvent&) override;
    void mouseUp (const juce::MouseEvent&) override;

    /** 끌어서 고른 구간 (이어진 칸들의 처음과 끝, 곡의 초). 고른 것이 없으면 false. 오른쪽 단추로 푼다. */
    bool getSelection (double& startSeconds, double& endSeconds) const;
    void clearSelection();

    /** 구간을 번호로 고른다 (양 끝 포함). */
    void setSelection (int fromSection, int toSection);
    int getNumSections() const noexcept    { return static_cast<int> (sections.size()); }

    /** 고른 구간이 바뀔 때 불린다. */
    std::function<void()> onSelectionChanged;

    /** 마우스가 가리키는 구간이 바뀔 때 불린다. 가리키는 구간이 없으면 nullptr. */
    std::function<void (const hvd::PracticeSection*)> onHover;

    /** 구간을 눌렀을 때 불린다 (끌지 않고 눌렀다 뗀 것). */
    std::function<void (const hvd::PracticeSection&)> onSectionClicked;

private:
    juce::Rectangle<float> plotArea() const;
    float xOf (double seconds) const;
    float yOf (float offsetMs) const;

    std::vector<Point> points;
    std::vector<hvd::PracticeSection> sections;
    /** x에 있는 구간의 번호. 없으면 -1이고, nearest이면 가장 가까운 구간. */
    int sectionAt (float x, bool nearest) const;

    double firstSeconds = 0.0, lastSeconds = 1.0;
    int hovered = -1;
    int pressed = -1;                       // 누른 구간
    int selectFrom = -1, selectTo = -1;     // 고른 구간들 (양 끝 포함)
    bool dragging = false;
};

/** 연습 기록 화면: 곡을 틀고 따라 친 연주들(연주 로그에서 읽는다)과, 고른 연주의 박자를 보여 준다. */
class PracticePage final : public ui::Page,
                           private juce::ListBoxModel
{
public:
    explicit PracticePage (Session& sessionToUse);

    void paint (juce::Graphics&) override;
    void resized() override;
    void pageShown() override;
    void tick() override;
    bool escapePressed() override;

    /** 로그 폴더를 다시 읽는다. */
    void reload();

    int getNumTakes() const noexcept    { return static_cast<int> (rows.size()); }

    /** 보이는 연주의 흐름 그래프에서 구간을 고르고, 그것이 로그의 어느 시각인지 알려 준다 (검사용).
        영상으로 만들 때와 같은 계산이다. 못 고르면 false. */
    bool selectSections (int fromSection, int toSection, double& logStart, double& logEnd);
    juce::String getVideoButtonText() const    { return videoButton.getButtonText(); }

private:
    struct Row
    {
        PracticeTake take;
        hvd::PracticeReport report;
        bool hasTiming = false;    // 그 곡의 박 격자를 찾아 박자를 쟀는지
        double bpm = 0.0;          // 찾은 템포
    };

    /** 곡 하나의 박 격자. 그 곡을 친 연주들의 타격을 모두 모아 찾는다 (hvd::fitTempo). */
    struct SongTiming
    {
        int numHits = -1;    // 찾을 때 쓴 타격 수. 달라지면 다시 찾는다
        hvd::TempoFit fit;
    };

    struct ParsedLog
    {
        juce::int64 size = -1;
        juce::Time modified;
        std::vector<PracticeTake> takes;
    };

    int getNumRows() override;
    void paintListBoxItem (int rowNumber, juce::Graphics&, int width, int height, bool rowIsSelected) override;
    void selectedRowsChanged (int lastRowSelected) override;
    juce::String getTooltipForRow (int row) override;

    /** 요약 수치 하나: 작은 제목, 큰 값, 값 아래 덧붙이는 말. checked이면 값 옆에 ✓를 그린다. */
    struct Tile
    {
        juce::String caption, value, note;
        bool checked = false;
    };

    /** 오른쪽(고른 연주)에 놓이는 것들의 자리. paint와 resized가 함께 쓴다. */
    struct DetailLayout
    {
        juce::Rectangle<int> title, subtitle, tiles, rowsCaption, rows, flowCaption, chart, hover, trend;
    };

    void paintLegend (juce::Graphics&, juce::Rectangle<int> area) const;

    void showTake (int index);
    void showHover (const hvd::PracticeSection* section);

    /** 고른 연주의 곡을 반주로 열고 그 구간을 반복하게 해 둔 뒤 연주 화면으로 넘어간다. */
    void practiceSection (const hvd::PracticeSection& section);
    juce::Rectangle<int> detailArea() const;
    DetailLayout layoutDetail() const;

    Session& session;
    std::vector<Row> rows;                          // 새것부터
    std::map<juce::String, ParsedLog> parsedLogs;   // 로그 파일 경로 → 읽어 둔 것 (바뀌지 않은 파일은 다시 읽지 않는다)
    std::map<juce::String, SongTiming> songTimings; // 곡 파일 경로 → 그 곡의 박 격자
    int shown = -1;

    // 고른 연주에 대해 적을 글
    juce::String whenLine, subtitleText, trendText;
    std::array<Tile, 4> tiles;

    /** 고른 연주를 영상으로 만든다. 만드는 중이면 그만둔다. */
    void toggleVideo();
    void updateVideo();

    /** 고른 연주를 악보로 만들어 악보 화면으로 넘어간다. */
    void makeScore();

    juce::Label countLabel, hoverLabel, videoLabel;
    juce::TextButton videoButton, scoreButton;
    juce::ToggleButton portraitToggle;
    juce::ListBox list;
    ui::IconButton reloadButton { ui::IconButton::Icon::refresh, ko ("새로 고침") };
    ui::IconButton folderButton { ui::IconButton::Icon::folder, ko ("연주 로그 폴더 열기") };
    TimingRows timingRows;
    FlowChart flowChart;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PracticePage)
};
