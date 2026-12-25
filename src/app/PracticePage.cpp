#include "PracticePage.h"

#include <algorithm>
#include <cmath>

#include "ScoreImport.h"
#include "StatusJobs.h"
#include "VideoOrientation.h"
#include "core/PadKinds.h"

namespace
{

constexpr int maxListWidth = 280;
constexpr int listRowHeight = 44;
constexpr int whenWidth = 120;           // 제목 줄 오른쪽 끝의 친 때
constexpr float axisMs = 80.0f;     // 악기별 줄의 가로 범위: ±80ms
constexpr float chartMs = 70.0f;    // 흐름의 세로 범위: ±70ms
constexpr int minSectionHits = 3;   // 타격이 이보다 적은 구간은 그리지 않는다
constexpr std::size_t maxFitHits = 8000;    // 곡의 박 격자를 찾을 때 쓰는 타격 수의 한도

// 자료를 나타내는 색은 하나만 쓴다. 악기의 색은 이름 옆의 점에만 쓴다 (빨강과 초록이 "나쁨/좋음"으로 읽히지 않게).
juce::Colour markColour()    { return ui::theme().info; }
juce::Colour zeroLine()      { return ui::theme().textFaint; }

struct GroupInfo
{
    const char* name;
    hvd::Instrument instrument;    // 색을 고를 때 쓴다
};

constexpr GroupInfo groupInfos[hvd::numPracticeGroups] = {
    { "킥", hvd::Instrument::kick }, { "스네어", hvd::Instrument::snare }, { "하이햇", hvd::Instrument::hihat },
    { "라이드", hvd::Instrument::ride }, { "크래시", hvd::Instrument::crash }, { "탐", hvd::Instrument::tom },
};

// 악기별 줄에서 이름, 타격 수, 수치가 차지하는 너비. 나머지가 띠를 그리는 자리다.
constexpr int nameWidth = 92, countWidth = 60, verdictWidth = 164;

/** 가운뎃값이 치우치지 않았는지 (박에 맞음과는 다른, 여러 타격의 기준). */
bool isCentred (float medianMs)
{
    return std::abs (medianMs) < ui::timing::centredMs;
}

/** 치우침이 없다는 표시(✓)를 box 안에 그린다. */
void drawCheck (juce::Graphics& g, juce::Rectangle<float> box, juce::Colour colour)
{
    juce::Path tick;
    tick.startNewSubPath (box.getX(), box.getCentreY());
    tick.lineTo (box.getX() + box.getWidth() * 0.38f, box.getBottom());
    tick.lineTo (box.getRight(), box.getY());
    g.setColour (colour);
    g.strokePath (tick, juce::PathStrokeType (juce::jmax (1.6f, box.getWidth() * 0.16f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

} // namespace

//==============================================================================
void TimingRows::setStats (const std::array<hvd::TimingStats, hvd::numPracticeGroups>& newStats)
{
    stats = newStats;
    repaint();
}

int TimingRows::getIdealHeight() const
{
    const auto used = static_cast<int> (std::count_if (stats.begin(), stats.end(), [] (const hvd::TimingStats& item) { return item.count > 0; }));
    return used * rowHeight + axisHeight;
}

void TimingRows::paint (juce::Graphics& g)
{
    const auto stripLeft = static_cast<float> (nameWidth + countWidth);
    const auto stripRight = static_cast<float> (getWidth() - verdictWidth);
    const auto centre = (stripLeft + stripRight) * 0.5f;
    const auto half = juce::jmax (10.0f, (stripRight - stripLeft) * 0.5f);
    const auto xOf = [centre, half] (float ms) { return centre + juce::jlimit (-axisMs, axisMs, ms) / axisMs * half; };

    auto y = 0;

    for (std::size_t group = 0; group < stats.size(); ++group)
    {
        const auto& item = stats[group];

        if (item.count == 0)
            continue;

        auto row = juce::Rectangle<int> (0, y, getWidth(), rowHeight);
        y += rowHeight;

        // 악기 이름: 색 점은 어느 악기인지 알려 주는 표시이고, 글자는 글자 색 그대로다.
        auto nameArea = row.removeFromLeft (nameWidth);
        g.setColour (ui::instrumentColour (groupInfos[group].instrument));
        g.fillRoundedRectangle (nameArea.removeFromLeft (10).withSizeKeepingCentre (8, 8).toFloat(), 2.0f);
        nameArea.removeFromLeft (8);
        g.setColour (ui::theme().text);
        g.setFont (ui::font (ui::type::body));
        g.drawText (ko (groupInfos[group].name), nameArea, juce::Justification::centredLeft);

        g.setColour (ui::theme().textMuted);
        g.setFont (ui::font (ui::type::caption));
        g.drawText (ui::withCommas (item.count) + ko ("타"), row.removeFromLeft (countWidth).withTrimmedRight (14), juce::Justification::centredRight);

        auto verdictArea = row.removeFromRight (verdictWidth).withTrimmedLeft (14);
        const auto strip = row.toFloat();

        // 박에 맞았다고 보는 범위와 박의 자리(0)
        g.setColour (ui::theme().text.withAlpha (0.05f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xOf (-ui::timing::onBeatMs), strip.getY() + 3.0f,
                                                                xOf (ui::timing::onBeatMs), strip.getBottom() - 3.0f));
        g.setColour (zeroLine());
        g.fillRect (centre - 0.5f, strip.getY() + 2.0f, 1.0f, strip.getHeight() - 4.0f);

        // 타격의 가운데 80%가 놓인 범위
        const auto low = xOf (item.lowMs), high = xOf (item.highMs);
        g.setColour (markColour().withAlpha (0.6f));
        g.fillRoundedRectangle (low, strip.getCentreY() - 4.0f, juce::jmax (4.0f, high - low), 8.0f, 4.0f);

        // 가운뎃값
        g.setColour (ui::theme().text);
        g.fillRoundedRectangle (xOf (item.medianMs) - 1.5f, strip.getCentreY() - 8.0f, 3.0f, 16.0f, 1.5f);

        // 치우침(가운뎃값)과 흩어짐을 숫자로. 치우침이 작으면 ✓
        const auto font = ui::font (ui::type::caption);
        const auto lean = ui::formatLean (item.medianMs);
        const auto leanWidth = juce::GlyphArrangement::getStringWidthInt (font, lean);
        g.setFont (font);
        g.drawText (lean, verdictArea.removeFromLeft (leanWidth + 2), juce::Justification::centredLeft, false);

        if (isCentred (item.medianMs))
            drawCheck (g, verdictArea.removeFromLeft (16).toFloat().withSizeKeepingCentre (9.0f, 7.0f).translated (3.0f, 0.0f), ui::theme().good);

        g.setColour (ui::theme().textMuted);
        g.drawText (ui::separator() + ui::plusMinus() + ui::formatMs (item.spreadMs()), verdictArea, juce::Justification::centredLeft, true);
    }

    // 가로축: 가운데가 박, 왼쪽이 빠름, 오른쪽이 늦음
    const auto axis = juce::Rectangle<float> (stripLeft, static_cast<float> (y), stripRight - stripLeft, static_cast<float> (axisHeight));
    g.setFont (ui::font (ui::type::small));
    g.setColour (ui::theme().textMuted);

    for (const auto ms : { -60, -30, 0, 30, 60 })
    {
        const auto x = xOf (static_cast<float> (ms));
        g.drawText ((ms > 0 ? "+" : "") + juce::String (ms), juce::Rectangle<float> (x - 20.0f, axis.getY(), 40.0f, axis.getHeight()), juce::Justification::centred);
    }

    // 띠의 바깥 양쪽에: 왼쪽이 빠름, 오른쪽이 늦음 (단위 ms)
    g.drawText (ko ("빠름"), juce::Rectangle<float> (axis.getX() - 64.0f, axis.getY(), 56.0f, axis.getHeight()), juce::Justification::centredRight);
    g.drawText (ko ("늦음 (ms)"), juce::Rectangle<float> (axis.getRight() + 14.0f, axis.getY(), 80.0f, axis.getHeight()), juce::Justification::centredLeft);
}

//==============================================================================
void FlowChart::setData (std::vector<Point> newPoints, std::vector<hvd::PracticeSection> newSections)
{
    points = std::move (newPoints);
    sections = std::move (newSections);
    hovered = -1;
    pressed = -1;
    dragging = false;

    if (selectFrom >= 0)
    {
        selectFrom = selectTo = -1;

        if (onSelectionChanged != nullptr)
            onSelectionChanged();
    }

    firstSeconds = 0.0;
    lastSeconds = 1.0;

    if (! sections.empty())
    {
        firstSeconds = sections.front().startSeconds;
        lastSeconds = sections.back().endSeconds;
    }

    for (const auto& point : points)
    {
        firstSeconds = juce::jmin (firstSeconds, static_cast<double> (point.seconds));
        lastSeconds = juce::jmax (lastSeconds, static_cast<double> (point.seconds));
    }

    repaint();
}

juce::Rectangle<float> FlowChart::plotArea() const
{
    return getLocalBounds().toFloat().withTrimmedLeft (40.0f).withTrimmedRight (6.0f).withTrimmedTop (4.0f).withTrimmedBottom (18.0f);
}

float FlowChart::xOf (double seconds) const
{
    const auto plot = plotArea();
    return plot.getX() + static_cast<float> ((seconds - firstSeconds) / juce::jmax (1.0, lastSeconds - firstSeconds)) * plot.getWidth();
}

float FlowChart::yOf (float offsetMs) const
{
    // 늦은 것이 위, 빠른 것이 아래
    const auto plot = plotArea();
    return plot.getCentreY() - juce::jlimit (-chartMs, chartMs, offsetMs) / chartMs * plot.getHeight() * 0.5f;
}

void FlowChart::paint (juce::Graphics& g)
{
    const auto plot = plotArea();
    ui::fillWell (g, plot, 4.0f);

    if (points.empty())
        return;

    // 박에 맞았다고 보는 범위
    g.setColour (ui::theme().text.withAlpha (0.045f));
    g.fillRect (plot.getX(), yOf (ui::timing::onBeatMs), plot.getWidth(), yOf (-ui::timing::onBeatMs) - yOf (ui::timing::onBeatMs));

    // 세로축: 0이 박
    g.setFont (ui::font (ui::type::small));

    for (const auto ms : { -60, -30, 0, 30, 60 })
    {
        const auto y = yOf (static_cast<float> (ms));
        g.setColour (ms == 0 ? zeroLine() : ui::theme().border.withAlpha (0.7f));
        g.fillRect (plot.getX(), y - 0.5f, plot.getWidth(), 1.0f);
        g.setColour (ui::theme().textMuted);
        g.drawText ((ms > 0 ? "+" : "") + juce::String (ms), juce::Rectangle<float> (0.0f, y - 8.0f, plot.getX() - 6.0f, 16.0f), juce::Justification::centredRight);
    }

    g.drawText (ko ("늦음"), juce::Rectangle<float> (plot.getX() + 6.0f, plot.getY() + 2.0f, 40.0f, 14.0f), juce::Justification::centredLeft);
    g.drawText (ko ("빠름"), juce::Rectangle<float> (plot.getX() + 6.0f, plot.getBottom() - 16.0f, 40.0f, 14.0f), juce::Justification::centredLeft);

    // 가로축: 곡의 시간
    const auto length = lastSeconds - firstSeconds;
    const auto step = length <= 90.0 ? 15.0 : (length <= 300.0 ? 30.0 : 60.0);

    for (auto seconds = std::ceil (firstSeconds / step) * step; seconds <= lastSeconds; seconds += step)
    {
        const auto x = xOf (seconds);
        g.setColour (ui::theme().border.withAlpha (0.5f));
        g.fillRect (x - 0.5f, plot.getY(), 1.0f, plot.getHeight());
        g.setColour (ui::theme().textMuted);
        g.drawText (ui::formatMinutes (seconds), juce::Rectangle<float> (x - 24.0f, plot.getBottom() + 2.0f, 48.0f, 14.0f), juce::Justification::centred);
    }

    // 마우스가 가리키는 구간
    if (juce::isPositiveAndBelow (hovered, static_cast<int> (sections.size())))
    {
        const auto& section = sections[static_cast<std::size_t> (hovered)];
        g.setColour (ui::theme().text.withAlpha (0.07f));
        g.fillRect (juce::Rectangle<float>::leftTopRightBottom (xOf (section.startSeconds), plot.getY(), xOf (section.endSeconds), plot.getBottom()));
    }

    // 고른 구간 (연습하거나 영상으로 만들 곳): 옅은 흰 면과 양 끝의 흰 선 (고름은 중성 흰색)
    if (double from = 0.0, to = 0.0; getSelection (from, to))
    {
        const auto area = juce::Rectangle<float>::leftTopRightBottom (xOf (from), plot.getY(), xOf (to), plot.getBottom());
        g.setColour (ui::theme().on.withAlpha (0.10f));
        g.fillRect (area);
        g.setColour (ui::theme().on.withAlpha (0.85f));
        g.fillRect (area.withWidth (1.5f));
        g.fillRect (area.withLeft (area.getRight() - 1.5f));
    }

    // 타격 하나하나
    g.setColour (ui::theme().text.withAlpha (0.22f));

    for (const auto& point : points)
        g.fillEllipse (xOf (point.seconds) - 1.2f, yOf (point.offsetMs) - 1.2f, 2.4f, 2.4f);

    // 구간마다: 가운데 80%의 띠와 가운뎃값. 구간끼리 잇지 않고 계단처럼 그린다 (구간 사이의 값을 지어내지 않는다).
    for (const auto& section : sections)
    {
        if (section.stats.count < minSectionHits)
            continue;

        const auto left = xOf (section.startSeconds) + 1.0f, right = xOf (section.endSeconds) - 1.0f;

        if (right - left < 2.0f)
            continue;

        const auto top = yOf (section.stats.highMs), bottom = yOf (section.stats.lowMs);
        g.setColour (markColour().withAlpha (0.28f));
        g.fillRoundedRectangle (left, top, right - left, juce::jmax (2.0f, bottom - top), 2.0f);

        g.setColour (markColour());
        g.fillRect (left, yOf (section.stats.medianMs) - 1.0f, right - left, 2.0f);
    }
}

void FlowChart::mouseMove (const juce::MouseEvent& event)
{
    auto found = -1;

    if (plotArea().contains (event.position))
        for (std::size_t i = 0; i < sections.size(); ++i)
            if (event.position.x >= xOf (sections[i].startSeconds) && event.position.x < xOf (sections[i].endSeconds))
                found = static_cast<int> (i);

    if (found != hovered)
    {
        hovered = found;
        setMouseCursor (found >= 0 ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();

        if (onHover != nullptr)
            onHover (found >= 0 ? &sections[static_cast<std::size_t> (found)] : nullptr);
    }
}

int FlowChart::sectionAt (float x, bool nearest) const
{
    auto best = -1;
    auto bestDistance = 0.0f;

    for (std::size_t i = 0; i < sections.size(); ++i)
    {
        const auto left = xOf (sections[i].startSeconds), right = xOf (sections[i].endSeconds);

        if (x >= left && x < right)
            return static_cast<int> (i);

        const auto distance = x < left ? left - x : x - right;

        if (nearest && (best < 0 || distance < bestDistance))
        {
            best = static_cast<int> (i);
            bestDistance = distance;
        }
    }

    return best;
}

bool FlowChart::getSelection (double& startSeconds, double& endSeconds) const
{
    if (! juce::isPositiveAndBelow (selectFrom, static_cast<int> (sections.size())) || ! juce::isPositiveAndBelow (selectTo, static_cast<int> (sections.size())))
        return false;

    startSeconds = sections[static_cast<std::size_t> (selectFrom)].startSeconds;
    endSeconds = sections[static_cast<std::size_t> (selectTo)].endSeconds;
    return endSeconds > startSeconds;
}

void FlowChart::clearSelection()
{
    if (selectFrom < 0)
        return;

    selectFrom = selectTo = -1;
    repaint();

    if (onSelectionChanged != nullptr)
        onSelectionChanged();
}

void FlowChart::setSelection (int fromSection, int toSection)
{
    const auto count = static_cast<int> (sections.size());

    if (! juce::isPositiveAndBelow (fromSection, count) || ! juce::isPositiveAndBelow (toSection, count))
    {
        clearSelection();
        return;
    }

    selectFrom = juce::jmin (fromSection, toSection);
    selectTo = juce::jmax (fromSection, toSection);
    repaint();

    if (onSelectionChanged != nullptr)
        onSelectionChanged();
}

void FlowChart::mouseDown (const juce::MouseEvent& event)
{
    mouseMove (event);
    dragging = false;
    pressed = -1;

    // 오른쪽 단추: 고른 구간을 푼다.
    if (event.mods.isPopupMenu())
    {
        clearSelection();
        return;
    }

    if (plotArea().contains (event.position))
        pressed = sectionAt (event.position.x, false);
}

void FlowChart::mouseDrag (const juce::MouseEvent& event)
{
    if (pressed < 0)
        return;

    // 조금이라도 끌면 구간을 고르는 것이다. 누른 칸부터 지금 칸까지.
    const auto now = sectionAt (event.position.x, true);

    if (! dragging && now == pressed && event.getDistanceFromDragStart() < 6)
        return;

    dragging = true;
    const auto from = juce::jmin (pressed, now), to = juce::jmax (pressed, now);

    if (from != selectFrom || to != selectTo)
    {
        selectFrom = from;
        selectTo = to;
        repaint();

        if (onSelectionChanged != nullptr)
            onSelectionChanged();
    }
}

void FlowChart::mouseUp (const juce::MouseEvent& event)
{
    // 끌지 않고 눌렀다 뗐으면 그 구간 하나를 고른다 (곡을 열거나 화면을 넘기지 않는다). 빈 곳을 누르면 푼다.
    if (! dragging && ! event.mods.isPopupMenu() && plotArea().contains (event.position))
    {
        if (pressed >= 0 && sectionAt (event.position.x, false) == pressed)
            setSelection (pressed, pressed);
        else if (pressed < 0)
            clearSelection();
    }

    pressed = -1;
    dragging = false;
}

void FlowChart::mouseDoubleClick (const juce::MouseEvent& event)
{
    // 두 번 누르면 그 구간을 바로 연습한다.
    if (const auto section = sectionAt (event.position.x, false);
        plotArea().contains (event.position) && section >= 0 && onSectionDoubleClicked != nullptr)
        onSectionDoubleClicked (sections[static_cast<std::size_t> (section)]);
}

void FlowChart::mouseExit (const juce::MouseEvent&)
{
    if (hovered >= 0)
    {
        hovered = -1;
        repaint();

        if (onHover != nullptr)
            onHover (nullptr);
    }
}

//==============================================================================
PracticePage::PracticePage (Session& sessionToUse)
    : session (sessionToUse)
{
    ui::setupLabel (*this, countLabel, {}, ui::Text::caption);

    list.setModel (this);
    list.setRowHeight (listRowHeight);
    list.setOutlineThickness (0);
    list.setColour (juce::ListBox::backgroundColourId, juce::Colour());    // 칸 바탕이 비치게
    ui::noFocus (list);
    addAndMakeVisible (list);

    reloadButton.onClick = [this] { reload(); };
    folderButton.onClick = [this]
    {
        if (const auto folder = session.getPlayLogFolder(); folder.isDirectory())
            folder.revealToUser();
    };

    addAndMakeVisible (reloadButton);
    addAndMakeVisible (folderButton);

    addAndMakeVisible (timingRows);
    addAndMakeVisible (flowChart);
    flowChart.onHover = [this] (const hvd::PracticeSection* section) { showHover (section); };
    flowChart.onSectionDoubleClicked = [this] (const hvd::PracticeSection& section) { practiceRange (section.startSeconds, section.endSeconds); };
    flowChart.onSelectionChanged = [this]
    {
        updateVideo();
        showHover (nullptr);
        resized();    // [구간 연습]이 나타나거나 사라진다
    };

    ui::setupLabel (*this, hoverLabel, {}, ui::Text::caption);

    // 고른 구간 연습: 곡을 열고 그 구간을 반복하게 한 뒤 연주 화면으로 (그래프를 누르기만 해서는 넘어가지 않는다)
    ui::setupButton (*this, practiceButton, ko ("구간 연습"), [this]
    {
        if (double from = 0.0, to = 0.0; flowChart.getSelection (from, to))
            practiceRange (from, to);
    });
    ui::setButtonIcon (practiceButton, ui::Icon::loop);
    practiceButton.setTooltip (ko ("고른 구간을 반복으로 걸고 연주 화면으로 · 그래프를 두 번 눌러도 됨"));
    practiceButton.setVisible (false);
    showHover (nullptr);

    videoButton.onClick = [this] { toggleVideo(); };
    videoButton.onMenu = [this] { videoorientation::showMenu (session, *videoButton.getMenuTarget(), [this] { updateVideo(); }); };
    videoButton.setIcon (ui::Icon::video);
    videoButton.setTooltips (ko ("이 연주를 MP4로 · 그래프에서 구간을 고르면 그 구간만"), videoorientation::menuTooltip());
    shownPortrait = videoorientation::isPortrait (session);
    videoButton.setMenuText ({}, videoorientation::menuText (session));
    addChildComponent (videoButton);
    ui::setupButton (*this, scoreButton, ko ("악보 만들기"), [this] { makeScore(); });
    ui::setButtonIcon (scoreButton, ui::Icon::note);
    scoreButton.setTooltip (ko ("이 연주를 박자에 맞춰 악보로"));
    ui::setupLabel (*this, videoLabel, {}, ui::Text::caption);
    videoLabel.setJustificationType (juce::Justification::centredRight);
    updateVideo();
}

int PracticePage::listWidth() const
{
    return juce::jlimit (220, maxListWidth, getWidth() / 4);
}

juce::Rectangle<int> PracticePage::detailArea() const
{
    return getLocalBounds().withTrimmedLeft (listWidth() + ui::space::medium);
}

PracticePage::DetailLayout PracticePage::layoutDetail() const
{
    auto area = detailArea().reduced (ui::space::large);

    DetailLayout layout;
    layout.title = area.removeFromTop (26);
    layout.subtitle = area.removeFromTop (20);
    area.removeFromTop (ui::space::medium);
    layout.tiles = area.removeFromTop (80);
    area.removeFromTop (ui::space::large);
    layout.rowsCaption = area.removeFromTop (20);
    layout.rows = area.removeFromTop (timingRows.getIdealHeight());
    area.removeFromTop (ui::space::medium);
    layout.flowCaption = area.removeFromTop (20);
    layout.trend = area.removeFromBottom (20);
    area.removeFromBottom (2);
    layout.hover = area.removeFromBottom (28);
    area.removeFromBottom (2);
    layout.chart = area;
    return layout;
}

void PracticePage::resized()
{
    // 왼쪽 칸: 머리 줄(연주 수, 새로 고침, 폴더)과 목록
    listPanel = getLocalBounds().removeFromLeft (listWidth());
    auto left = listPanel.reduced (ui::space::small, ui::space::medium);
    auto header = left.removeFromTop (ui::space::control);
    folderButton.setBounds (header.removeFromRight (ui::space::control));
    reloadButton.setBounds (header.removeFromRight (ui::space::control));
    countLabel.setBounds (header.withTrimmedLeft (ui::space::small));
    left.removeFromTop (ui::space::tight);
    list.setBounds (left);

    const auto layout = layoutDetail();
    const auto showDetail = juce::isPositiveAndBelow (shown, getNumTakes()) && rows[static_cast<std::size_t> (shown)].hasTiming;

    // 제목 줄 오른쪽: [악보 만들기] [영상 만들기 | 가로 ▾] 그리고 친 때. 그 아랫줄 오른쪽에 만드는 중인지와 결과.
    const auto hasTake = juce::isPositiveAndBelow (shown, getNumTakes());
    auto titleRow = layout.title.withSizeKeepingCentre (layout.title.getWidth(), ui::space::control);
    titleRow.removeFromRight (whenWidth + ui::space::small);
    videoButton.setBounds (titleRow.removeFromRight (videoButton.getIdealWidth()));
    videoButton.setVisible (hasTake);
    titleRow.removeFromRight (ui::space::small);
    scoreButton.setBounds (titleRow.removeFromRight (ui::idealButtonWidth (scoreButton)));
    scoreButton.setVisible (hasTake);
    videoLabel.setBounds (layout.subtitle.withTrimmedLeft (layout.subtitle.getWidth() / 2));
    videoLabel.setVisible (hasTake);

    timingRows.setVisible (showDetail);
    flowChart.setVisible (showDetail);
    hoverLabel.setVisible (showDetail);
    timingRows.setBounds (layout.rows);
    flowChart.setBounds (layout.chart);

    // 그래프 아래 줄: 마우스를 올린 구간의 수치, 또는 고른 구간과 [구간 연습]
    double from = 0.0, to = 0.0;
    const auto picked = showDetail && flowChart.getSelection (from, to);
    auto hoverRow = layout.hover.withTrimmedLeft (40);
    practiceButton.setVisible (picked);

    if (picked)
    {
        const auto width = ui::idealButtonWidth (practiceButton);
        practiceButton.setBounds (hoverRow.removeFromRight (width).withSizeKeepingCentre (width, 26));
        hoverRow.removeFromRight (ui::space::small);
    }

    hoverLabel.setBounds (hoverRow);
}

void PracticePage::paint (juce::Graphics& g)
{
    // 왼쪽 목록 칸과 오른쪽 고른 연주
    ui::fillPanel (g, listPanel);
    const auto panel = detailArea();
    ui::fillPanel (g, panel);

    if (! juce::isPositiveAndBelow (shown, getNumTakes()))
    {
        g.setColour (ui::theme().textMuted);
        g.setFont (ui::font (ui::type::body));
        g.drawFittedText (ko ("기록 없음\n\n곡을 틀고 치면 쌓입니다. 녹음은 필요 없습니다."),
                          panel.reduced (40), juce::Justification::centred, 6);
        return;
    }

    const auto& row = rows[static_cast<std::size_t> (shown)];
    const auto layout = layoutDetail();

    g.setColour (ui::theme().textMuted);
    g.setFont (ui::font (ui::type::caption));
    auto title = layout.title;
    g.drawText (whenLine, title.removeFromRight (whenWidth), juce::Justification::centredRight);
    title.setRight (scoreButton.getX() - ui::space::small);

    g.setColour (ui::theme().text);
    g.setFont (ui::font (ui::type::section, true));
    g.drawText (row.take.getTitle(), title, juce::Justification::centredLeft, true);

    g.setColour (ui::theme().textMuted);
    g.setFont (ui::font (ui::type::caption));
    g.drawText (subtitleText, videoLabel.getText().isEmpty() ? layout.subtitle : layout.subtitle.withWidth (layout.subtitle.getWidth() / 2 - ui::space::small),
                juce::Justification::centredLeft, true);

    if (! row.hasTiming)
    {
        g.setFont (ui::font (ui::type::body));
        g.drawFittedText (ko ("박자를 찾지 못했습니다.\n타격이 너무 적거나 템포가 고르지 않습니다."),
                          panel.reduced (40).withTrimmedTop (80), juce::Justification::centred, 4);
        return;
    }

    // 요약 수치 네 개: 타격 · 박에 맞음 · 치우침 · 흩어짐
    auto tilesArea = layout.tiles;
    const auto tileWidth = (tilesArea.getWidth() - 3 * ui::space::small) / 4;

    for (const auto& tile : tiles)
    {
        auto area = tilesArea.removeFromLeft (tileWidth);
        tilesArea.removeFromLeft (ui::space::small);

        ui::fillWell (g, area.toFloat(), juce::jmin (8.0f, ui::theme().controlRadius));
        area = area.reduced (ui::space::medium, ui::space::small);

        // 윗줄: 무엇인지. 가운데: 값. 아랫줄: 덧붙이는 말 (좁은 창에서도 글자가 겹치지 않게 줄을 나눈다).
        g.setColour (ui::theme().textMuted);
        g.setFont (ui::font (ui::type::caption));
        g.drawText (tile.caption, area.removeFromTop (16), juce::Justification::centredLeft, true);
        g.drawText (tile.note, area.removeFromBottom (16), juce::Justification::centredLeft, true);

        const auto valueFont = ui::numberFont (ui::type::display, true);
        g.setColour (ui::theme().text);
        g.setFont (valueFont);
        g.drawText (tile.value, area, juce::Justification::centredLeft, true);

        if (tile.checked)
        {
            const auto x = static_cast<float> (area.getX()) + juce::GlyphArrangement::getStringWidth (valueFont, tile.value) + 10.0f;
            drawCheck (g, juce::Rectangle<float> (x, static_cast<float> (area.getCentreY()) - 6.0f, 15.0f, 11.0f), ui::theme().good);
        }
    }

    g.setColour (ui::theme().textMuted);
    g.setFont (ui::font (ui::type::caption));
    g.drawText (ko ("악기별"), layout.rowsCaption, juce::Justification::centredLeft);
    g.drawText (ko ("흐름"), layout.flowCaption, juce::Justification::centredLeft);
    paintLegend (g, layout.rowsCaption);
    g.setColour (ui::theme().textMuted);
    g.setFont (ui::font (ui::type::caption));
    g.drawText (trendText, layout.trend, juce::Justification::centredLeft, true);
}

void PracticePage::paintLegend (juce::Graphics& g, juce::Rectangle<int> area) const
{
    // 오른쪽 위의 범례 하나: 띠 = 80% 범위, 눈금 = 중앙값, 점 = 타격, 옅은 칸 = 박에 맞음
    const auto& t = ui::theme();
    const auto font = ui::font (ui::type::caption);
    g.setFont (font);

    struct Entry
    {
        int kind;
        juce::String text;
    };

    const Entry entries[] = { { 0, ko ("80% 범위") }, { 1, ko ("중앙값") }, { 2, ko ("타격") },
                              { 3, ko ("박에 맞음 ") + ui::plusMinus() + ui::formatMs (ui::timing::onBeatMs) } };

    for (int i = static_cast<int> (std::size (entries)) - 1; i >= 0; --i)
    {
        const auto& entry = entries[i];
        const auto textWidth = juce::GlyphArrangement::getStringWidthInt (font, entry.text);
        g.setColour (t.textMuted);
        g.drawText (entry.text, area.removeFromRight (textWidth), juce::Justification::centredLeft, false);

        auto mark = area.removeFromRight (22).toFloat().withTrimmedRight (6.0f);
        const auto c = mark.getCentre();

        switch (entry.kind)
        {
            case 0:  g.setColour (markColour().withAlpha (0.6f)); g.fillRoundedRectangle (mark.withSizeKeepingCentre (14.0f, 7.0f), 3.5f); break;
            case 1:  g.setColour (t.text); g.fillRoundedRectangle (juce::Rectangle<float> (3.0f, 13.0f).withCentre (c), 1.5f); break;
            case 2:  g.setColour (t.text.withAlpha (0.5f)); g.fillEllipse (juce::Rectangle<float> (4.0f, 4.0f).withCentre (c)); break;
            default: g.setColour (t.text.withAlpha (0.12f)); g.fillRect (mark.withSizeKeepingCentre (14.0f, 12.0f)); break;
        }

        area.removeFromRight (ui::space::medium);
    }
}

void PracticePage::pageShown()
{
    reload();
}

void PracticePage::reload()
{
    // 고른 연주를 다시 찾을 수 있게 적어 둔다.
    juce::File shownLog;
    juce::Time shownTime;

    if (juce::isPositiveAndBelow (shown, getNumTakes()))
    {
        shownLog = rows[static_cast<std::size_t> (shown)].take.logFile;
        shownTime = rows[static_cast<std::size_t> (shown)].take.time;
    }

    session.flushPlayLog();

    const auto folder = session.getPlayLogFolder();
    const auto writing = session.getPlayLogFile();    // 지금 적고 있는 파일은 늘 다시 읽는다
    std::map<juce::String, ParsedLog> fresh;
    rows.clear();

    if (folder.isDirectory())
    {
        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "play-*.jsonl", juce::File::findFiles))
        {
            const auto file = entry.getFile();
            const auto key = file.getFullPathName();
            ParsedLog parsed;

            if (const auto found = parsedLogs.find (key);
                found != parsedLogs.end() && file != writing && found->second.size == file.getSize()
                    && found->second.modified == file.getLastModificationTime())
            {
                parsed = found->second;
            }
            else
            {
                parsed.size = file.getSize();
                parsed.modified = file.getLastModificationTime();
                parsed.takes = readPracticeTakes (file);

                // 드럼 뺀 반주에 맞춰 친 연주도 원곡의 연주로 센다 (이름, 박 격자, 박에 맞음 추이).
                for (auto& take : parsed.takes)
                    take.song = session.getBackings().getOriginalFile (take.song);
            }

            for (const auto& take : parsed.takes)
            {
                Row row;
                row.take = take;
                rows.push_back (std::move (row));
            }

            fresh[key] = std::move (parsed);
        }
    }

    parsedLogs = std::move (fresh);

    // 곡마다 그 곡을 친 연주의 타격을 모두 모아 박 격자(템포와 첫 박)를 한 번 찾고, 연주마다 그 격자로 박자를 잰다.
    // 같은 곡의 연주들이 같은 격자를 쓰므로 서로 견줄 수 있다. 타격 수가 그대로인 곡은 지난번에 찾은 것을 쓴다.
    std::map<juce::String, std::vector<hvd::TempoFitHit>> hitsOfSong;

    for (const auto& row : rows)
    {
        auto& hits = hitsOfSong[row.take.song.getFullPathName()];

        for (const auto& hit : row.take.hits)
            hits.push_back ({ hit.seconds, hit.part });
    }

    for (auto& [key, hits] : hitsOfSong)
    {
        auto& timing = songTimings[key];

        if (timing.numHits == static_cast<int> (hits.size()))
            continue;

        timing.numHits = static_cast<int> (hits.size());

        // 아주 많이 친 곡은 고르게 솎아서 찾는다 (격자는 그대로 드러난다).
        if (const auto stride = (hits.size() + maxFitHits - 1) / maxFitHits; stride > 1)
        {
            std::vector<hvd::TempoFitHit> fewer;

            for (std::size_t i = 0; i < hits.size(); i += stride)
                fewer.push_back (hits[i]);

            hits = std::move (fewer);
        }

        hvd::TempoFitOptions options;
        options.hintBpm = session.getBackings().getTempoHint (juce::File (key));
        timing.fit = hvd::fitTempo (hits, options);
    }

    std::erase_if (songTimings, [&hitsOfSong] (const auto& item) { return hitsOfSong.find (item.first) == hitsOfSong.end(); });

    for (auto& row : rows)
    {
        const auto& fit = songTimings[row.take.song.getFullPathName()].fit;
        row.hasTiming = fit.found;

        if (fit.found)
        {
            row.bpm = fit.map.bpmAt (0.0);
            row.report = hvd::analysePractice (row.take.hits, fit.map, fit.division);
        }
    }

    std::sort (rows.begin(), rows.end(), [] (const Row& a, const Row& b) { return a.take.time > b.take.time; });

    auto select = rows.empty() ? -1 : 0;

    for (std::size_t i = 0; i < rows.size(); ++i)
        if (rows[i].take.logFile == shownLog && rows[i].take.time == shownTime)
            select = static_cast<int> (i);

    list.updateContent();
    // 머리 글은 늘 있다: 연주가 없으면 "연주 0" (목록 칸이 아이콘만 떠 있는 빈 칸으로 보이지 않게. 안내는 오른쪽 칸에).
    countLabel.setText (ko ("연주 ") + ui::withCommas (static_cast<int> (rows.size())), juce::dontSendNotification);
    shown = -1;

    if (select >= 0)
        list.selectRow (select);    // selectedRowsChanged가 불린다

    showTake (select);
}

int PracticePage::getNumRows()
{
    return getNumTakes();
}

void PracticePage::paintListBoxItem (int rowNumber, juce::Graphics& g, int width, int height, bool rowIsSelected)
{
    if (! juce::isPositiveAndBelow (rowNumber, getNumTakes()))
        return;

    const auto& row = rows[static_cast<std::size_t> (rowNumber)];

    // 고른 줄: 회색 바탕과 왼쪽 흰 막대 (킷 화면의 패드 목록과 같다)
    if (rowIsSelected)
    {
        const auto rowArea = juce::Rectangle<int> (0, 0, width, height).reduced (2, 1).toFloat();
        g.setColour (ui::theme().select);
        g.fillRoundedRectangle (rowArea, ui::theme().radius.control);
        g.setColour (ui::theme().on);
        g.fillRoundedRectangle (rowArea.withWidth (3.0f).reduced (0.0f, 8.0f), 1.5f);
    }

    // 두 줄: 위에 곡 이름, 아래에 언제 · 타격 수. 오른쪽에 박에 맞은 비율.
    auto area = juce::Rectangle<int> (0, 0, width, height).reduced (ui::space::small, 4);
    const auto accuracy = area.removeFromRight (48);

    g.setColour (ui::theme().text);
    g.setFont (ui::font (ui::type::body));
    g.drawText (row.take.getTitle(), area.removeFromTop (area.getHeight() / 2).withTrimmedRight (ui::space::small), juce::Justification::centredLeft, true);
    g.drawText (row.hasTiming ? ui::formatPercent (row.report.all.withinPercent) : ui::dash(), accuracy, juce::Justification::centredRight);

    g.setColour (ui::theme().textMuted);
    g.setFont (ui::font (ui::type::caption));
    g.drawText (ui::formatWhen (row.take.time, juce::Time::getCurrentTime()) + ui::separator() + ui::withCommas (row.take.numPlayed) + ko ("타"),
                area, juce::Justification::centredLeft, true);
}

juce::String PracticePage::getTooltipForRow (int rowNumber)
{
    if (! juce::isPositiveAndBelow (rowNumber, getNumTakes()) || ! rows[static_cast<std::size_t> (rowNumber)].hasTiming)
        return ko ("박자를 찾지 못함");

    return ko ("박에 맞음 ") + ui::formatPercent (rows[static_cast<std::size_t> (rowNumber)].report.all.withinPercent);
}

void PracticePage::selectedRowsChanged (int lastRowSelected)
{
    if (lastRowSelected != shown)
        showTake (lastRowSelected);
}

void PracticePage::showTake (int index)
{
    shown = juce::isPositiveAndBelow (index, getNumTakes()) ? index : -1;

    if (shown < 0)
    {
        resized();
        repaint();
        return;
    }

    const auto& row = rows[static_cast<std::size_t> (shown)];
    const auto& take = row.take;
    const auto now = juce::Time::getCurrentTime();

    whenLine = ui::formatWhen (take.time, now);

    const auto dot = ui::separator();
    subtitleText = ui::formatMinutes (take.firstSeconds) + " ~ " + ui::formatMinutes (take.lastSeconds);

    if (take.numByKey > 0)    subtitleText << dot << ko ("키보드 ") << ui::withCommas (take.numByKey) << ko ("타");
    if (take.numByMouse > 0)  subtitleText << dot << ko ("마우스 ") << ui::withCommas (take.numByMouse) << ko ("타");
    if (take.numByMidi > 0)   subtitleText << dot << "MIDI " << ui::withCommas (take.numByMidi) << ko ("타");

    if (row.hasTiming)
        subtitleText << dot << juce::String (row.bpm, std::abs (row.bpm - std::round (row.bpm)) < 0.005 ? 0 : 1) << " BPM";

    if (take.slowestSpeed < 0.999f)
        subtitleText << dot << ko ("속도 ") << ui::formatPercent (take.slowestSpeed * 100.0f);

    if (take.fromGame)
        subtitleText << dot << ko ("리듬 게임");

    if (take.numRolled > 0)
        subtitleText << dot << ko ("누른 채 이어진 ") << take.numRolled << ko ("타 뺌");

    if (row.hasTiming)
    {
        const auto& all = row.report.all;
        const auto span = juce::jmax (1.0, take.lastSeconds - take.firstSeconds);

        tiles[0] = { ko ("타격"), ui::withCommas (take.numPlayed), ko ("초당 ") + juce::String (take.numPlayed / span, 1) + ko ("타") };
        tiles[1] = { ko ("박에 맞음"), ui::formatPercent (all.withinPercent), ui::plusMinus() + ui::formatMs (ui::timing::onBeatMs) + ko (" 안") };
        tiles[2] = { ko ("치우침"), ui::formatLean (all.medianMs), ko ("중앙값"), isCentred (all.medianMs) };
        tiles[3] = { ko ("흩어짐"), ui::plusMinus() + ui::formatMs (all.spreadMs()), ko ("80%가 이 안") };

        timingRows.setStats (row.report.groups);

        std::vector<FlowChart::Point> points;
        points.reserve (take.hits.size());

        for (std::size_t i = 0; i < take.hits.size() && i < row.report.offsetsMs.size(); ++i)
            points.push_back ({ static_cast<float> (take.hits[i].seconds), row.report.offsetsMs[i] });

        flowChart.setData (std::move (points), row.report.sections);

        // 같은 곡을 친 다른 기록들과 견준다 (오래된 것부터).
        std::vector<const Row*> same;

        for (const auto& other : rows)
            if (other.hasTiming && other.take.song == take.song)
                same.push_back (&other);

        std::sort (same.begin(), same.end(), [] (const Row* a, const Row* b) { return a->take.time < b->take.time; });

        // 같은 곡을 두 번 넘게 쳤을 때만 박에 맞은 비율의 추이를 보인다. [ ]가 지금 보는 연주다.
        trendText.clear();

        if (same.size() >= 2)
        {
            trendText = ko ("박에 맞음 추이 (") + juce::String (static_cast<int> (same.size())) + ko ("번)   ");
            const auto first = same.size() > 8 ? same.size() - 8 : 0;

            for (auto i = first; i < same.size(); ++i)
            {
                const auto percent = ui::formatPercent (same[i]->report.all.withinPercent);
                trendText << (i > first ? juce::String (juce::CharPointer_UTF8 ("  \xe2\x86\x92  ")) : juce::String())
                          << (same[i] == &row ? "[" + percent + "]" : percent);
            }
        }
    }

    showHover (nullptr);
    resized();
    repaint();
}

void PracticePage::showHover (const hvd::PracticeSection* section)
{
    // 그래프 위에 마우스를 올린 동안에만 그 구간의 수치를 적는다. 아니면 끌어서 고른 구간을 적는다.
    if (section == nullptr)
    {
        juce::String text;

        if (double from = 0.0, to = 0.0; flowChart.getSelection (from, to))
            text << ui::formatMinutes (from) << " ~ " << ui::formatMinutes (to) << ko (" 고름") << ui::separator() << ko ("풀기 Esc");
        else if (flowChart.getNumSections() > 0)
            text << ko ("구간을 누르면 고르기 · 끌면 여러 구간 · 두 번 누르면 연습");

        hoverLabel.setText (text, juce::dontSendNotification);
        return;
    }

    const auto dot = ui::separator();
    const auto& stats = section->stats;
    juce::String text;
    text << ui::formatMinutes (section->startSeconds) << " ~ " << ui::formatMinutes (section->endSeconds) << dot << stats.count << ko ("타");

    if (stats.count >= minSectionHits)
        text << dot << ko ("치우침 ") << ui::formatLean (stats.medianMs) << dot << ko ("흩어짐 ") << ui::plusMinus() << ui::formatMs (stats.spreadMs())
             << dot << ko ("박에 맞음 ") << ui::formatPercent (stats.withinPercent);

    text << dot << ko ("누르면 고르기") << dot << ko ("두 번 누르면 연습");
    hoverLabel.setText (text, juce::dontSendNotification);
}

void PracticePage::tick()
{
    updateVideo();
}

bool PracticePage::selectSections (int fromSection, int toSection, double& logStart, double& logEnd)
{
    flowChart.setSelection (fromSection, toSection);
    double from = 0.0, to = 0.0;

    return juce::isPositiveAndBelow (shown, static_cast<int> (rows.size())) && flowChart.getSelection (from, to)
        && logRangeOf (rows[static_cast<std::size_t> (shown)].take, from, to, logStart, logEnd);
}

bool PracticePage::canStopJob (statusjobs::Job job) const
{
    // 영상을 만드는 동안 [영상 만들기]가 [취소]다 (연주를 고른 동안만 보인다).
    return job == statusjobs::Job::makingVideo && session.isMakingVideo() && videoButton.isVisible() && videoButton.isEnabled();
}

bool PracticePage::escapePressed()
{
    // Esc: 끌어서 고른 구간을 푼다.
    double from = 0.0, to = 0.0;

    if (! flowChart.getSelection (from, to))
        return false;

    flowChart.clearSelection();
    return true;
}

void PracticePage::updateVideo()
{
    const auto making = session.isMakingVideo();
    const auto text = making ? ko ("영상 만드는 중 ") + ui::formatPercent (session.getVideoProgress() * 100.0) : session.getVideoMessage();

    double from = 0.0, to = 0.0;
    const auto buttonText = making ? ko ("취소") : flowChart.getSelection (from, to) ? ko ("구간 영상") : ko ("영상 만들기");

    if (videoButton.getMainButton().getButtonText() != buttonText)
    {
        videoButton.setText (buttonText);
        videoButton.setIcon (making ? std::optional<ui::Icon>() : std::optional<ui::Icon> (ui::Icon::video));

        if (isShowing() || getWidth() > 0)
            resized();
    }

    // 영상 방향과 2D · 3D는 반주·녹음 · 악보 화면에도 있다. 거기서 바꾼 것을 따라간다.
    shownPortrait = videoorientation::isPortrait (session);

    if (const auto choice = videoorientation::menuText (session); choice != videoButton.getMenuValue())
    {
        videoButton.setMenuText ({}, choice);

        if (getWidth() > 0)
            resized();    // 글이 길어지면 칸도 넓어진다
    }

    if (text != videoLabel.getText())
    {
        const auto wasEmpty = videoLabel.getText().isEmpty();
        videoLabel.setText (text, juce::dontSendNotification);
        videoLabel.setTooltip (making || session.didVideoFail() ? text : session.getVideoFile().getFullPathName());

        // 아랫줄의 설명은 이 글이 있을 때 절반만 쓴다.
        if (wasEmpty != text.isEmpty())
            repaint();
    }
}

void PracticePage::makeScore()
{
    if (! juce::isPositiveAndBelow (shown, static_cast<int> (rows.size())))
        return;

    const ui::WaitCursor wait;

    if (const auto error = importTakeAsScore (session, rows[static_cast<std::size_t> (shown)].take); error.isNotEmpty())
    {
        ui::showMessage (ko ("악보를 만들지 못했습니다"), error, ui::NoticeKind::warning);
        return;
    }

    if (showPageNamed != nullptr)
        showPageNamed ("score");
}

void PracticePage::toggleVideo()
{
    if (session.isMakingVideo())
    {
        session.cancelVideo();
        return;
    }

    if (! juce::isPositiveAndBelow (shown, static_cast<int> (rows.size())))
        return;

    // 첫 타격 조금 앞부터 마지막 타격 뒤 심벌이 사라질 때까지. 그래프에서 구간을 골랐으면 그 구간만.
    const auto& take = rows[static_cast<std::size_t> (shown)].take;
    auto start = take.logStartSeconds - VideoExport::leadSeconds;
    auto end = take.logEndSeconds + VideoExport::tailSeconds;

    if (double from = 0.0, to = 0.0; flowChart.getSelection (from, to))
    {
        if (! logRangeOf (take, from, to, start, end))
        {
            ui::showMessage (ko ("영상을 만들지 못했습니다"), ko ("고른 구간에 친 것이 없습니다."), ui::NoticeKind::warning);
            return;
        }

        end += VideoExport::sectionTailSeconds;
    }

    const auto error = session.startVideo (take.logFile, start, end, take.getTitle());

    if (error.isNotEmpty())
        ui::showMessage (ko ("영상을 만들지 못했습니다"), error, ui::NoticeKind::warning);
}

void PracticePage::setVideoPortrait (bool portrait)
{
    videoorientation::setPortrait (session, portrait);
    updateVideo();
}

void PracticePage::practiceRange (double startSeconds, double endSeconds)
{
    if (! juce::isPositiveAndBelow (shown, static_cast<int> (rows.size())))
        return;

    // 그때 틀어 둔 파일로 연다 (드럼 뺀 반주는 옮긴 뒤의 반주 폴더에서도 찾는다). 없으면 원래 곡.
    const auto& take = rows[static_cast<std::size_t> (shown)].take;
    const auto played = session.getBackings().locate (take.track);
    const auto file = played.existsAsFile() ? played : take.song;

    if (! file.existsAsFile())
    {
        ui::showMessage (ko ("곡을 열지 못했습니다"), ko ("파일이 없습니다: ") + file.getFileName(), ui::NoticeKind::warning);
        return;
    }

    if (session.getTrackFile() != file && ! transport::load (session, file))
        return;

    // 곡을 연 직후에는 재생기가 곡을 아직 받지 않았을 수 있으나, 구간과 위치는 재생기가 받는 즉시 쓴다.
    auto& track = session.getTrack();
    track.setPlaying (false);
    track.setLoop (startSeconds, endSeconds, true);
    track.seek (startSeconds);

    if (showPageNamed != nullptr)
        showPageNamed ("play");
}
