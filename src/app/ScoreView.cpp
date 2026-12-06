#include "ScoreView.h"

#include "Text.h"
#include "Theme.h"
#include "core/ScoreEdit.h"

namespace
{

// 치수는 모두 오선의 줄 사이(space)의 배수다.
// 한 줄의 세로 띠 (가운데 줄에서 위로): 오선 ±2, 꼬리 5.6, 악센트·열림 표시 6.4, 마디 번호와 구간 이름표 6.9 ~ 8.4.
// 아래로는 하이햇 페달이 3까지 내려가고, 그 아래 3.2 ~ 4.7이 세기 띠다 (크레센도·디크레센도의 쐐기).
constexpr float rowSpaces = 13.4f;       // 한 줄의 높이
constexpr float laneSpaces = 3.2f;       // 가운데 줄에서 아래로 이만큼부터 줄의 끝까지가 세기 띠
constexpr float hairpinSpaces = 3.95f;   // 쐐기의 가운데
constexpr float hairpinOpening = 1.7f;   // 쐐기가 벌어진 쪽의 폭
constexpr float midSpaces = 8.7f;        // 줄의 위에서 오선 가운데 줄까지
constexpr float beamSpaces = 5.6f;       // 가운데 줄에서 기둥 끝(꼬리)까지
constexpr float leadSpaces = 2.8f;       // 음자리표 자리
constexpr float sideMargin = 12.0f;      // 좌우 여백 (px)
constexpr float numberBandSpaces = 2.7f; // 줄의 위에서 마디 번호 띠의 아래까지 (누르면 마디를 고른다)
constexpr float secondShift = 1.06f;     // 2도로 붙은 머리를 기둥의 오른쪽에 놓을 때 옮기는 폭
constexpr float bottomSpaces = 1.0f;     // 악보 화면: 마지막 줄의 세기 띠 아래 여백
constexpr float pageMaxSpace = 12.0f;    // 악보 화면의 줄 사이 상한 (연주 화면 · 종이 · 영상은 10)
constexpr float headHalf = 7.0f;         // 재생선 머리(세모)의 반 폭 (px)

float spaceFor (int width, int barsPerRow, float maximum = 10.0f)
{
    const auto rowWidth = juce::jmax (100.0f, static_cast<float> (width) - 2.0f * sideMargin);
    return juce::jlimit (5.0f, maximum, rowWidth / static_cast<float> (juce::jmax (1, barsPerRow)) / 25.0f);
}

/** 줄 수가 정해진 악보(연주 화면의 악보 줄)는 그 줄들이 높이에 다 들어가게 줄인다. */
float spaceFor (int width, int height, int barsPerRow, int fixedRows)
{
    const auto space = spaceFor (width, barsPerRow);

    if (fixedRows <= 0 || height <= 0)
        return space;

    return juce::jlimit (4.0f, space, static_cast<float> (height) / (static_cast<float> (fixedRows) * rowSpaces));
}

/** 악보 화면: 줄 사이를 폭으로 정한 뒤(12까지) 높이에 정수 줄이 쐐기 띠까지 다 들어가게 줄인다.
    남는 높이에 한 줄을 더 넣되, 줄 사이가 폭으로 정한 것의 82%보다 작아지면 그 줄은 뺀다 (1120 창에서 네 줄). */
float fittedSpace (int width, int height, int barsPerRow, int& rows)
{
    const auto byWidth = spaceFor (width, barsPerRow, pageMaxSpace);
    rows = 1;

    if (height <= 0)
        return byWidth;

    const auto spaceForRows = [height] (int count) { return static_cast<float> (height) / (static_cast<float> (count) * rowSpaces + bottomSpaces); };
    rows = juce::jmax (1, static_cast<int> (std::ceil ((static_cast<float> (height) / byWidth - bottomSpaces) / rowSpaces - 0.05f)));

    while (rows > 1 && spaceForRows (rows) < 0.82f * byWidth)
        --rows;

    return juce::jlimit (4.0f, byWidth, spaceForRows (rows));
}

} // namespace

//==============================================================================
ScoreView::Playhead::Playhead()
{
    setInterceptsMouseClicks (false, false);
}

void ScoreView::Playhead::paint (juce::Graphics& g)
{
    // 불빛 2px 줄에 양옆 1px 어두운 테: 음표 머리(특히 스네어의 주황) 위에서도 갈린다. 머리 세모도 어두운 테를 두른다.
    const auto& t = ui::theme();
    const auto area = getLocalBounds().toFloat();
    const auto x = area.getCentreX();
    const auto top = area.getY() + 1.0f;

    g.setColour (t.background);
    g.fillRect (juce::Rectangle<float> (x - 2.0f, top + 4.0f, 4.0f, area.getBottom() - top - 4.0f));
    g.setColour (t.flame);
    g.fillRect (juce::Rectangle<float> (x - 1.0f, top + 4.0f, 2.0f, area.getBottom() - top - 4.0f));

    juce::Path head;
    head.addTriangle (x - headHalf, top, x + headHalf, top, x, top + 1.2f * headHalf);
    g.fillPath (head);
    g.setColour (t.background);
    g.strokePath (head, juce::PathStrokeType (1.2f, juce::PathStrokeType::mitered));
    g.setColour (t.flame);
    g.fillPath (head);
}

ScoreView::HoverMark::HoverMark()
{
    setInterceptsMouseClicks (false, false);
}

void ScoreView::HoverMark::paint (juce::Graphics& g)
{
    // 놓일 자리: 점선 고리 (불빛은 '지금'에만 쓴다)
    const auto& t = ui::theme();
    const auto area = getLocalBounds().toFloat().reduced (1.5f);
    g.setColour (t.on.withAlpha (0.12f));
    g.fillEllipse (area);

    juce::Path ring, dashed;
    ring.addEllipse (area);
    const float dashes[] = { 3.0f, 2.5f };
    juce::PathStrokeType (1.5f).createDashedStroke (dashed, ring, dashes, 2);
    g.setColour (t.on.withAlpha (0.85f));
    g.fillPath (dashed);
}

ScoreView::HoverName::HoverName()
{
    setInterceptsMouseClicks (false, false);
}

juce::String ScoreView::HoverName::mainText() const
{
    return detail.isNotEmpty() ? text + ko (" · ") + detail : text;
}

int ScoreView::HoverName::getIdealWidth() const
{
    const auto font = ui::font (ui::type::caption);
    return 8 + ui::textWidth (font, mainText()) + (hint.isNotEmpty() ? 8 + ui::textWidth (font, hint) : 0) + 8;
}

void ScoreView::HoverName::paint (juce::Graphics& g)
{
    // 악기 이름 · 자리, 그리고 옅은 안내 (음표 위: "Alt+휠 소리")
    const auto& t = ui::theme();
    const auto area = getLocalBounds().toFloat().reduced (0.5f);
    g.setColour (t.menu.withAlpha (0.96f));
    g.fillRoundedRectangle (area, t.radius.control);
    g.setColour (t.lineStrong);
    g.drawRoundedRectangle (area, t.radius.control, 1.0f);

    const auto font = ui::font (ui::type::caption);
    auto inside = getLocalBounds().reduced (8, 0);
    g.setFont (font);
    g.setColour (t.text);
    g.drawText (mainText(), inside.removeFromLeft (ui::textWidth (font, mainText())), juce::Justification::centredLeft, false);

    if (hint.isNotEmpty())
    {
        inside.removeFromLeft (8);
        g.setColour (t.muted);
        g.drawText (hint, inside, juce::Justification::centredLeft, false);
    }
}

ScoreView::BandHover::BandHover()
{
    setInterceptsMouseClicks (false, false);
}

void ScoreView::BandHover::paint (juce::Graphics& g)
{
    // 마디 번호 띠에 마우스를 올린 마디: 눈금자처럼 옅게 밝힌다 (누르거나 끌면 마디를 고른다)
    const auto& t = ui::theme();
    const auto area = getLocalBounds().toFloat().reduced (1.0f, 0.5f);
    g.setColour (t.on.withAlpha (0.07f));
    g.fillRoundedRectangle (area, 3.0f);
    g.setColour (t.on.withAlpha (0.22f));
    g.fillRect (area.withTop (area.getBottom() - 1.0f));
}

//==============================================================================
ScoreView::ScoreView()
{
    setOpaque (false);
    setBufferedToImage (true);    // 악보는 바뀔 때만 다시 그린다. 재생선이 움직일 때는 그 자리만 버퍼에서 다시 찍힌다
    addChildComponent (bandHover);
    addChildComponent (hoverMark);
    addChildComponent (hoverName);
    addChildComponent (playhead);
    metrics = metricsFor (800, 0);
}

void ScoreView::setScore (const hvd::Score* scoreToShow, std::uint32_t serial)
{
    if (serial == scoreSerial && hasScore == (scoreToShow != nullptr))
        return;

    scoreSerial = serial;
    hasScore = scoreToShow != nullptr;
    focusNote = -1;
    measuredBar = -1;
    bars.clear();
    marks.clear();
    hairpins.clear();
    tempoMarks.clear();
    notePads.clear();
    noteTicks.clear();

    if (hasScore)
    {
        beatsPerBar = scoreToShow->beatsPerBar();
        ticksPerBar = static_cast<double> (scoreToShow->ticksPerBar());
        marks = scoreToShow->marks;
        hairpins = scoreToShow->hairpins;
        notePads.reserve (scoreToShow->notes.size());
        noteTicks.reserve (scoreToShow->notes.size());

        for (const auto& note : scoreToShow->notes)
        {
            notePads.push_back (note.pad);
            noteTicks.push_back (note.tick);
        }

        // 템포가 바뀌는 악보: 기준점이 든 마디마다 그 템포를 적는다 (첫 마디에도).
        if (const auto& anchors = scoreToShow->tempo.getAnchors(); anchors.size() > 1)
            for (const auto& anchor : anchors)
                tempoMarks.push_back ({ juce::jmax (0, static_cast<int> (std::floor ((anchor.beat + 1.0e-6) / beatsPerBar))), anchor.bpm });
        bars = hvd::layoutBars (*scoreToShow, 0, scoreToShow->barCount());
    }

    firstRow = juce::jlimit (0, juce::jmax (0, numRows() - 1), firstRow);

    // 고른 마디가 악보 밖으로 나갔으면 푼다.
    if (selectionFirst >= static_cast<int> (bars.size()))
        selectBars (-1, -1);
    else if (selectionFirst >= 0)
        selectionLast = juce::jmin (selectionLast, static_cast<int> (bars.size()) - 1);

    hideHover();
    showBandAt (-1);

    // 음표나 쐐기를 끄는 중에 악보가 바뀌었으면 그 손짓은 버린다 (번호가 달라졌을 수 있다). 마디 고르기는 이어 간다.
    if (press == Press::note || press == Press::lane)
    {
        press = Press::none;
        dragging = false;
    }

    updatePlayhead();

    // 마우스가 그대로 올라 있으면 (Alt+휠로 소리를 바꿨을 때 등) 새 악보로 곁의 이름을 다시 적는다.
    if (hasScore && fixedRows == 0 && isShowing() && isMouseOver (true) && ! isMouseButtonDown (true))
        updateHover (getMouseXYRelative().toFloat());

    repaint();
}

void ScoreView::setBarsPerRow (int barsToShow)
{
    if (const auto wanted = juce::jlimit (1, 8, barsToShow); wanted != barsPerRow)
    {
        barsPerRow = wanted;
        resized();
        repaint();
    }
}

void ScoreView::setFixedRows (int rows)
{
    fixedRows = juce::jmax (0, rows);
    resized();
    repaint();
}

void ScoreView::setLoopBars (int firstBar, int lastBar)
{
    if (firstBar < 0 || lastBar < firstBar)
        firstBar = lastBar = -1;

    if (firstBar != loopFirst || lastBar != loopLast)
    {
        loopFirst = firstBar;
        loopLast = lastBar;
        repaint();
    }
}

void ScoreView::setFocusNote (int note)
{
    if (focusNote != note)
    {
        focusNote = note;
        repaint();
    }
}

void ScoreView::setColoured (bool shouldColour)
{
    if (coloured != shouldColour)
    {
        coloured = shouldColour;
        repaint();
    }
}

void ScoreView::setPalette (const ui::Theme* paletteToUse)
{
    if (palette != paletteToUse)
    {
        palette = paletteToUse;
        repaint();
    }
}

const ui::Theme& ScoreView::colours() const noexcept
{
    return palette != nullptr ? *palette : ui::theme();
}

juce::Colour ScoreView::soft (juce::Colour colour, float alpha) const noexcept
{
    return palette != nullptr ? colour : colour.withAlpha (alpha);
}

void ScoreView::setFirstRow (int row)
{
    if (const auto wanted = juce::jlimit (0, juce::jmax (0, numRows() - 1), row); wanted != firstRow)
    {
        firstRow = wanted;
        showBandAt (-1);
        updatePlayhead();
        repaint();

        if (onRowsScrolled != nullptr)
            onRowsScrolled();
    }
}

void ScoreView::showBar (int bar)
{
    if (bar < 0 || bars.empty())
        return;

    const auto row = juce::jmin (bar, static_cast<int> (bars.size()) - 1) / barsPerRow;
    if (row < firstRow || row >= firstRow + numVisibleRows())
        setFirstRow (row);
}

void ScoreView::setPlayhead (double tick, bool follow)
{
    playheadTick = tick;

    // 첫 마디 앞(곡의 앞부분)이면 첫 줄을 보인다.
    if (follow && hasScore)
        setFirstRow (tick >= 0.0 ? static_cast<int> (std::floor (tick / ticksPerBar)) / barsPerRow : 0);

    updatePlayhead();
}

int ScoreView::rowHeightFor (int width, int barsPerRow)
{
    return juce::roundToInt (rowSpaces * spaceFor (width, barsPerRow));
}

//==============================================================================
ScoreView::Metrics ScoreView::metricsFor (int width, int height) const
{
    Metrics m;

    if (fixedRows > 0)
    {
        m.space = spaceFor (width, height, barsPerRow, fixedRows);
        m.visibleRows = fixedRows;
    }
    else
    {
        m.space = fittedSpace (width, height, barsPerRow, m.visibleRows);    // 악보 화면: 다 보이는 줄만
    }

    m.rowHeight = rowSpaces * m.space;
    m.left = sideMargin;
    m.lead = leadSpaces * m.space;
    m.barWidth = (juce::jmax (100.0f, static_cast<float> (width) - 2.0f * sideMargin) - m.lead) / static_cast<float> (barsPerRow);
    m.padLeft = 1.5f * m.space;
    m.padRight = 0.5f * m.space;
    return m;
}

int ScoreView::numRows() const noexcept
{
    return (static_cast<int> (bars.size()) + barsPerRow - 1) / barsPerRow;
}

int ScoreView::numVisibleRows() const noexcept
{
    return juce::jmax (1, metrics.visibleRows);
}

float ScoreView::rowTop (int row) const noexcept
{
    return static_cast<float> (row - firstRow) * metrics.rowHeight;
}

float ScoreView::midOf (int row) const noexcept
{
    return rowTop (row) + midSpaces * metrics.space;
}

float ScoreView::barLeft (int barInRow) const noexcept
{
    return metrics.left + metrics.lead + static_cast<float> (barInRow) * metrics.barWidth;
}

float ScoreView::xOfTick (int barInRow, double tickInBar) const noexcept
{
    const auto inner = metrics.barWidth - metrics.padLeft - metrics.padRight;
    return barLeft (barInRow) + metrics.padLeft + static_cast<float> (tickInBar / ticksPerBar) * inner;
}

void ScoreView::resized()
{
    metrics = metricsFor (getWidth(), getHeight());
    updatePlayhead();
}

bool ScoreView::getPlayheadArea (juce::Rectangle<float>& area) const
{
    if (! hasScore || playheadTick < 0.0 || bars.empty())
        return false;

    const auto bar = juce::jlimit (0, static_cast<int> (bars.size()) - 1, static_cast<int> (std::floor (playheadTick / ticksPerBar)));
    const auto row = bar / barsPerRow;

    if (row < firstRow || row >= firstRow + numVisibleRows())
        return false;

    const auto x = xOfTick (bar % barsPerRow, juce::jlimit (0.0, ticksPerBar, playheadTick - bar * ticksPerBar));
    area = { x - 6.0f, rowTop (row) + 0.9f * metrics.space, 12.0f, metrics.rowHeight - 1.6f * metrics.space };
    return true;
}

void ScoreView::updatePlayhead()
{
    juce::Rectangle<float> area;
    const auto shown = getPlayheadArea (area);

    if (shown)
        playhead.setBounds (area.withSizeKeepingCentre (2.0f * headHalf + 4.0f, area.getHeight()).getSmallestIntegerContainer());

    playhead.setVisible (shown);

    // 재생선 머리가 마디 번호 자리에 오면 번호를 재생선 오른쪽으로 비킨다. 화면에 놓인 악보만 (영상은 재생선을 따로 그린다).
    auto bar = -1, left = 0;

    if (shown && getParentComponent() != nullptr)
    {
        const auto at = juce::jlimit (0, static_cast<int> (bars.size()) - 1, static_cast<int> (std::floor (playheadTick / ticksPerBar)));
        const auto x = area.getCentreX();

        if (at != measuredBar || metrics.space != measuredSpace || scoreSerial != measuredSerial)
        {
            measuredBar = at;
            measuredSpace = metrics.space;
            measuredSerial = scoreSerial;
            measuredNumber = numberWidth (at);
            measuredLabels = labelsWidth (at);
        }

        const auto numberLeft = barLeft (at % barsPerRow) + 0.3f * metrics.space;
        const auto numberRight = numberLeft + measuredNumber;
        const auto bandRight = juce::jmax (numberRight, barLeft (at % barsPerRow) + measuredLabels);    // 이름표 · 템포까지

        if (x + headHalf > numberLeft - 1.0f && x - headHalf < bandRight + 1.0f)
        {
            bar = at;
            left = juce::roundToInt (x + headHalf + 4.0f);
        }
    }

    if (bar != dodgeBar || left != dodgeLeft)
    {
        repaintNumberBand (dodgeBar);
        dodgeBar = bar;
        dodgeLeft = left;
        repaintNumberBand (dodgeBar);
    }
}

float ScoreView::labelsWidth (int bar) const
{
    // 마디 번호 뒤의 구간 이름표와 템포가 마디 왼쪽 끝에서 어디까지 오는지 (drawRow와 같은 셈, 번호가 제자리일 때)
    const auto s = metrics.space;
    auto right = 2.6f * s;
    auto any = false;

    for (const auto& mark : marks)
    {
        if (mark.bar == bar)
        {
            right += juce::GlyphArrangement::getStringWidth (ui::fontOfHeight (juce::jmax (11.0f, 1.1f * s), true), juce::String::fromUTF8 (mark.text.c_str())) + 1.2f * s + 0.8f * s;
            any = true;
        }
    }

    for (const auto& [tempoBar, bpm] : tempoMarks)
    {
        if (tempoBar == bar)
        {
            right += 6.0f * s;
            any = true;
        }
    }

    return any ? right : 0.0f;
}

float ScoreView::numberWidth (int bar) const
{
    return juce::GlyphArrangement::getStringWidth (ui::fontOfHeight (juce::jmax (11.0f, 1.05f * metrics.space)), juce::String (bar + 1));
}

void ScoreView::repaintNumberBand (int bar)
{
    if (bar < 0)
        return;

    const auto row = bar / barsPerRow;
    repaint (juce::Rectangle<float> (barLeft (bar % barsPerRow), rowTop (row), metrics.barWidth, numberBandSpaces * metrics.space).getSmallestIntegerContainer());
}

//==============================================================================
void ScoreView::setEditing (bool shouldEdit)
{
    if (editing == shouldEdit)
        return;

    editing = shouldEdit;
    press = Press::none;
    dragging = false;
    hideHover();
    setMouseCursor (editing ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);
}

void ScoreView::setGrid (int cellsPerBeat)
{
    // 칸의 틱이 정수로 떨어지는 것만 (2, 3, 4, 6, 8)
    grid = cellsPerBeat > 0 && hvd::ticksPerBeat % cellsPerBeat == 0 ? cellsPerBeat : 4;
    hideHover();
}

bool ScoreView::getSelectedBars (int& firstBar, int& lastBar) const noexcept
{
    firstBar = selectionFirst;
    lastBar = selectionLast;
    return selectionFirst >= 0 && selectionLast >= selectionFirst;
}

void ScoreView::selectBars (int firstBar, int lastBar)
{
    const auto count = static_cast<int> (bars.size());
    const auto first = firstBar < 0 || count == 0 ? -1 : juce::jlimit (0, count - 1, juce::jmin (firstBar, lastBar));
    const auto last = first < 0 ? -1 : juce::jlimit (first, count - 1, juce::jmax (firstBar, lastBar));

    if (first == selectionFirst && last == selectionLast)
        return;

    selectionFirst = first;
    selectionLast = last;
    repaint();

    if (onSelectionChanged != nullptr)
        onSelectionChanged();
}

int ScoreView::barAt (juce::Point<float> point) const
{
    if (! hasScore || bars.empty() || point.y < 0.0f)
        return -1;

    const auto row = firstRow + static_cast<int> (std::floor (point.y / metrics.rowHeight));
    const auto column = static_cast<int> (std::floor ((point.x - metrics.left - metrics.lead) / metrics.barWidth));
    const auto bar = row * barsPerRow + juce::jlimit (0, barsPerRow - 1, column);
    return bar >= 0 && bar < static_cast<int> (bars.size()) ? bar : -1;
}

bool ScoreView::isInNumberBand (juce::Point<float> point) const
{
    const auto inRow = point.y - std::floor (point.y / metrics.rowHeight) * metrics.rowHeight;
    return inRow < numberBandSpaces * metrics.space;
}

bool ScoreView::isInLane (juce::Point<float> point) const
{
    const auto inRow = point.y - std::floor (point.y / metrics.rowHeight) * metrics.rowHeight;
    return inRow > (midSpaces + laneSpaces) * metrics.space;
}

std::int64_t ScoreView::tickAt (juce::Point<float> point) const
{
    const auto bar = barAt (point);

    if (bar < 0)
        return -1;

    const auto inner = metrics.barWidth - metrics.padLeft - metrics.padRight;
    const auto fraction = juce::jlimit (0.0f, 0.9999f, (point.x - barLeft (bar % barsPerRow) - metrics.padLeft) / inner);
    return static_cast<std::int64_t> (bar) * static_cast<std::int64_t> (ticksPerBar)
         + static_cast<std::int64_t> (static_cast<double> (fraction) * ticksPerBar);
}

int ScoreView::hairpinAt (juce::Point<float> point) const
{
    if (! isInLane (point))
        return -1;

    const auto tick = tickAt (point);

    for (std::size_t i = 0; i < hairpins.size(); ++i)
        if (tick >= hairpins[i].from && tick < hairpins[i].to)
            return static_cast<int> (i);

    return -1;
}

juce::Point<float> ScoreView::lanePoint (std::int64_t tick) const
{
    const auto at = pointOf (tick, 0);
    return { at.x, at.y + hairpinSpaces * metrics.space };
}

bool ScoreView::spotAt (juce::Point<float> point, std::int64_t& tick, int& step) const
{
    const auto bar = barAt (point);

    if (bar < 0)
        return false;

    // 높이 → 찍을 수 있는 자리 가운데 가장 가까운 것
    const auto mid = midOf (bar / barsPerRow);
    step = hvd::nearestStaffStep (static_cast<double> ((mid - point.y) / (metrics.space * 0.5f)));

    // 가로 → 마디 안의 칸 (마디를 넘기지 않는다)
    const auto cells = beatsPerBar * grid;
    const auto inner = metrics.barWidth - metrics.padLeft - metrics.padRight;
    const auto position = (point.x - barLeft (bar % barsPerRow) - metrics.padLeft) / inner * static_cast<float> (cells);
    const auto cell = juce::jlimit (0, cells - 1, juce::roundToInt (position));

    tick = static_cast<std::int64_t> (bar) * static_cast<std::int64_t> (ticksPerBar) + static_cast<std::int64_t> (cell) * (hvd::ticksPerBeat / grid);
    return true;
}

juce::Point<float> ScoreView::pointOf (std::int64_t tick, int step) const
{
    const auto perBar = static_cast<std::int64_t> (ticksPerBar);
    const auto bar = static_cast<int> (std::floor (static_cast<double> (tick) / ticksPerBar));
    const auto barInRow = ((bar % barsPerRow) + barsPerRow) % barsPerRow;
    const auto row = (bar - barInRow) / barsPerRow;

    return { xOfTick (barInRow, static_cast<double> (tick - static_cast<std::int64_t> (bar) * perBar)),
             midOf (row) - static_cast<float> (step) * metrics.space * 0.5f };
}

juce::Point<float> ScoreView::barNumberPoint (int bar) const
{
    const auto barInRow = ((bar % barsPerRow) + barsPerRow) % barsPerRow;
    return { barLeft (barInRow) + metrics.barWidth * 0.5f, rowTop ((bar - barInRow) / barsPerRow) + numberBandSpaces * metrics.space * 0.5f };
}

int ScoreView::noteAt (juce::Point<float> point) const
{
    auto step = 0;
    return noteAt (point, step);
}

int ScoreView::noteAt (juce::Point<float> point, int& step) const
{
    const auto bar = barAt (point);

    if (bar < 0)
        return -1;

    const auto s = metrics.space;
    const auto mid = midOf (bar / barsPerRow);
    const auto beatWidth = (metrics.barWidth - metrics.padLeft - metrics.padRight) / static_cast<float> (beatsPerBar);
    const auto firstBeatLeft = barLeft (bar % barsPerRow) + metrics.padLeft;
    const auto& beats = bars[static_cast<std::size_t> (bar)].beats;

    auto found = -1;
    auto nearest = 1.0e9f;

    for (std::size_t b = 0; b < beats.size(); ++b)
    {
        const auto beatLeft = firstBeatLeft + static_cast<float> (b) * beatWidth;
        const auto division = static_cast<float> (juce::jmax (1, beats[b].division));

        for (const auto& chord : beats[b].chords)
        {
            const auto x = beatLeft + beatWidth * static_cast<float> (chord.slot) / division;
            auto previousStep = -1000;
            auto previousShifted = false;

            // 머리의 자리는 drawBeat와 같다: 바로 아래 머리와 2도 안으로 붙으면 기둥의 오른쪽
            for (const auto& head : chord.heads)
            {
                const auto shifted = head.place.step - previousStep <= 1 && ! previousShifted;
                const auto headX = shifted ? x + secondShift * s : x;
                const auto headY = mid - static_cast<float> (head.place.step) * s * 0.5f;
                const auto dx = std::abs (point.x - headX), dy = std::abs (point.y - headY);

                if (dx <= 0.75f * s && dy <= 0.5f * s && dx + dy < nearest)
                {
                    nearest = dx + dy;
                    found = head.note;
                    step = head.place.step;
                }

                previousStep = head.place.step;
                previousShifted = shifted;
            }
        }
    }

    return found;
}

void ScoreView::showHoverAt (std::int64_t tick, int step)
{
    const auto s = metrics.space;
    const auto at = pointOf (tick, step);
    hoverMark.setBounds (juce::Rectangle<float> (at.x - 0.75f * s, at.y - 0.55f * s, 1.5f * s, 1.1f * s).getSmallestIntegerContainer());
    hoverMark.setVisible (true);
}

void ScoreView::showNameAt (juce::Point<float> head, const std::string& pad, std::int64_t tick, const juce::String& hint)
{
    const auto name = onPadName != nullptr && ! pad.empty() ? onPadName (pad) : juce::String();

    if (name.isEmpty())
    {
        hoverName.setVisible (false);
        return;
    }

    // 자리: "2마디 3박" (박 안의 칸은 적지 않는다)
    juce::String detail;

    if (tick >= 0)
    {
        const auto bar = static_cast<int> (static_cast<double> (tick) / ticksPerBar);
        const auto beat = static_cast<int> ((static_cast<double> (tick) - bar * ticksPerBar) / hvd::ticksPerBeat);
        detail = juce::String (bar + 1) + ko ("마디 ") + juce::String (beat + 1) + ko ("박");
    }

    hoverName.text = name;
    hoverName.detail = detail;
    hoverName.hint = hint;

    // 머리의 오른쪽 위. 오른쪽 끝에서는 왼쪽 위로 넘긴다.
    const auto s = metrics.space;
    const auto width = hoverName.getIdealWidth();
    auto x = juce::roundToInt (head.x + 1.1f * s);

    if (x + width > getWidth())
        x = juce::roundToInt (head.x - 1.1f * s) - width;

    hoverName.setBounds (x, juce::roundToInt (head.y - 1.2f * s) - 22, width, 22);
    hoverName.setVisible (true);
    hoverName.repaint();
}

void ScoreView::showBandAt (int bar)
{
    if (bar < 0 || bar >= static_cast<int> (bars.size()))
    {
        bandHover.setVisible (false);
        return;
    }

    const auto row = bar / barsPerRow;
    bandHover.setBounds (juce::Rectangle<float> (barLeft (bar % barsPerRow), rowTop (row), metrics.barWidth, numberBandSpaces * metrics.space)
                             .getSmallestIntegerContainer());
    bandHover.setVisible (true);
}

void ScoreView::hideHover()
{
    hoverMark.setVisible (false);
    hoverName.setVisible (false);
}

void ScoreView::updateHover (juce::Point<float> point)
{
    std::int64_t tick = 0;
    auto step = 0;

    // 마디 번호 띠: 눈금자처럼 그 마디의 띠를 밝히고 손 모양 커서 (누르거나 끌어 마디를 고른다)
    const auto inBand = hasScore && fixedRows == 0 && isInNumberBand (point) && barAt (point) >= 0;
    showBandAt (inBand ? barAt (point) : -1);
    setMouseCursor (inBand ? juce::MouseCursor::PointingHandCursor
                           : editing ? juce::MouseCursor::CrosshairCursor : juce::MouseCursor::NormalCursor);

    // 마디 번호 띠와 세기 띠에서는 보이지 않는다 (거기는 누르면 다른 일을 한다).
    if (! editing || isInNumberBand (point) || isInLane (point))
    {
        hideHover();
        return;
    }

    // 음표 위: 놓일 자리는 보이지 않고, 그 음표가 어느 악기인지와 휠 안내를 적는다.
    if (const auto note = noteAt (point, step); note >= 0)
    {
        hoverMark.setVisible (false);
        const auto bar = barAt (point);
        const auto mid = midOf (bar / barsPerRow);
        const auto known = juce::isPositiveAndBelow (note, static_cast<int> (notePads.size()));
        showNameAt ({ point.x, mid - static_cast<float> (step) * metrics.space * 0.5f },
                    known ? notePads[static_cast<std::size_t> (note)] : std::string(),
                    known ? noteTicks[static_cast<std::size_t> (note)] : -1, ko ("Alt+휠 소리"));
        return;
    }

    if (! spotAt (point, tick, step))
    {
        hideHover();
        return;
    }

    // 빈 자리: 놓일 음표와 그 자리의 악기 이름
    showHoverAt (tick, step);
    const auto pads = hvd::padsAtStaffStep (step);
    showNameAt (pointOf (tick, step), pads.empty() ? std::string() : std::string (pads.front()), tick, {});
}

void ScoreView::mouseMove (const juce::MouseEvent& event)
{
    updateHover (event.position);
}

void ScoreView::mouseExit (const juce::MouseEvent&)
{
    hideHover();
    showBandAt (-1);
}

void ScoreView::mouseDown (const juce::MouseEvent& event)
{
    press = Press::none;
    dragging = false;

    if (! hasScore || bars.empty())
        return;

    const auto point = event.position;
    hideHover();

    // 마디 번호 띠: 마디를 고른다 (편집 중이 아니어도). Shift를 누르고 있으면 고른 데서 잇는다.
    // 오른쪽 단추로 누르면 그 마디를 고르고(고른 마디 안이면 그대로) 마디 메뉴를 청한다.
    if (isInNumberBand (point))
    {
        const auto bar = barAt (point);

        if (bar >= 0 && event.mods.isPopupMenu())
        {
            if (bar < selectionFirst || bar > selectionLast)
            {
                selectionAnchor = bar;
                selectBars (bar, bar);
            }

            if (onBarsRightClicked != nullptr)
                onBarsRightClicked (bar);
        }
        else if (bar >= 0)
        {
            press = Press::bars;

            if (! (event.mods.isShiftDown() && selectionAnchor >= 0 && selectionFirst >= 0))
                selectionAnchor = bar;

            selectBars (juce::jmin (selectionAnchor, bar), juce::jmax (selectionAnchor, bar));
        }

        return;
    }

    if (! editing)
    {
        if (const auto bar = barAt (point); bar >= 0 && onBarClicked != nullptr)
            onBarClicked (bar);

        return;
    }

    pressedAt = point;

    // 세기 띠: 옆으로 끌면 쐐기를 놓고, 놓여 있는 쐐기를 누르면 지운다 (오른쪽 단추는 뒤집는다).
    if (isInLane (point))
    {
        auto step = 0;
        pressedHairpin = hairpinAt (point);

        if (event.mods.isPopupMenu())
        {
            if (pressedHairpin >= 0 && onHairpinRightClicked != nullptr)
                onHairpinRightClicked (pressedHairpin);
        }
        else if (spotAt (point, laneStart, step))
        {
            laneNow = laneStart;
            press = Press::lane;
        }

        return;
    }

    pressedNote = noteAt (point, pressedStep);

    if (event.mods.isPopupMenu())
    {
        if (pressedNote >= 0 && onNoteRightClicked != nullptr)
            onNoteRightClicked (pressedNote);

        return;
    }

    if (pressedNote >= 0)
    {
        press = Press::note;    // 떼면 뺀다. 옆으로 끌면 옮긴다
        return;
    }

    // 빈 자리는 누르는 순간 넣는다 (소리가 바로 난다).
    std::int64_t tick = 0;
    auto step = 0;

    if (spotAt (point, tick, step) && onSpotClicked != nullptr)
        onSpotClicked (tick, step);
}

void ScoreView::mouseDrag (const juce::MouseEvent& event)
{
    if (press == Press::bars)
    {
        if (const auto bar = barAt (event.position); bar >= 0)
            selectBars (juce::jmin (selectionAnchor, bar), juce::jmax (selectionAnchor, bar));
    }
    else if (press == Press::note)
    {
        dragging = dragging || std::abs (event.position.x - pressedAt.x) > 0.6f * metrics.space;

        // 옮겨 갈 칸을 보인다 (자리는 그 음표의 자리 그대로).
        std::int64_t tick = 0;
        auto step = 0;

        if (dragging && spotAt ({ event.position.x, pressedAt.y }, tick, step))
            showHoverAt (tick, pressedStep);
    }
    else if (press == Press::lane)
    {
        // 놓일 쐐기를 미리 그린다. 다른 줄로 끌고 가면 그 줄까지 잇는다.
        // 누른 칸 안에서 조금 움직인 것은 끈 것이 아니다 (놓여 있는 쐐기를 눌러 지우려던 것일 수 있다).
        std::int64_t tick = 0;
        auto step = 0;
        const auto was = laneNow;

        if (spotAt (event.position, tick, step))
            laneNow = tick;

        if (laneNow != was)
            repaint();
    }
}

void ScoreView::mouseUp (const juce::MouseEvent& event)
{
    const auto was = std::exchange (press, Press::none);
    hideHover();

    if (was == Press::lane)
    {
        if (laneNow != laneStart)
        {
            repaint();    // 미리 그린 쐐기를 지운다

            // 누른 칸부터 놓은 칸까지 (그 칸도 든다). 오른쪽(뒤)으로 끌었으면 크레센도, 왼쪽(앞)으로 끌었으면 디크레센도.
            const auto cell = static_cast<std::int64_t> (hvd::ticksPerBeat / grid);

            if (onHairpinDrawn != nullptr)
                onHairpinDrawn (juce::jmin (laneStart, laneNow), juce::jmax (laneStart, laneNow) + cell, laneNow > laneStart);
        }
        else if (pressedHairpin >= 0 && onHairpinClicked != nullptr)
        {
            onHairpinClicked (pressedHairpin);
        }

        return;
    }

    if (was != Press::note)
        return;

    if (! std::exchange (dragging, false))
    {
        if (onNoteClicked != nullptr)
            onNoteClicked (pressedNote);

        return;
    }

    std::int64_t tick = 0;
    auto step = 0;

    if (spotAt ({ event.position.x, pressedAt.y }, tick, step) && onNoteDragged != nullptr)
        onNoteDragged (pressedNote, tick);
}

void ScoreView::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (fixedRows > 0 || wheel.deltaY == 0.0f)
    {
        juce::Component::mouseWheelMove (event, wheel);
        return;
    }

    // 휠은 늘 줄을 넘긴다. 고치는 중에 음표 위에서 Alt를 누른 채 돌리면 그 음표의 소리를 바꾼다
    // (넘기다가 음표 위를 지나도 음표가 바뀌지 않게).
    if (editing && event.mods.isAltDown() && onNoteWheeled != nullptr)
    {
        if (const auto note = noteAt (event.position); note >= 0)
            onNoteWheeled (note, wheel.deltaY > 0.0f ? 1 : -1);

        return;
    }

    hideHover();
    setFirstRow (firstRow + (wheel.deltaY < 0.0f ? 1 : -1));
}

juce::String ScoreView::getTooltip()
{
    // 마우스를 올린 자리에서 할 수 있는 일. 연주 화면의 악보 줄(누를 수 없다)에서는 알리지 않는다.
    if (! hasScore || bars.empty() || fixedRows > 0)
        return {};

    const auto point = getMouseXYRelative().toFloat();

    if (barAt (point) < 0)
        return {};

    if (isInNumberBand (point))
        return ko ("눌러서 · 끌어서 마디 고르기 · 오른쪽 단추: 마디 메뉴");

    if (! editing)
        return {};

    if (isInLane (point))
        return hairpinAt (point) >= 0 ? ko ("눌러서 지우기 · 오른쪽 단추: 뒤집기")
                                      : ko ("오른쪽으로 끌면 크레센도 · 왼쪽으로 끌면 디크레센도");

    if (noteAt (point) >= 0)
        return ko ("눌러서 지우기 · Alt+휠: 다른 소리 · 오른쪽 단추: 음표 메뉴 · 끌기: 옆 칸으로");

    return ko ("눌러서 음표 넣기");
}

//==============================================================================
juce::Colour ScoreView::colourOf (const hvd::LaidHead& head) const
{
    const auto& t = colours();
    auto colour = t.text;

    if (coloured)
    {
        if (! head.place.known)
        {
            colour = t.otherPad;
        }
        else
        {
            switch (head.place.part)
            {
                case hvd::DrumPart::kick:      colour = t.kick;    break;
                case hvd::DrumPart::snare:     colour = t.snare;   break;
                case hvd::DrumPart::hihat:     colour = t.hihat;   break;
                case hvd::DrumPart::ride:      colour = t.ride;    break;
                case hvd::DrumPart::crash:     colour = t.cymbal;  break;
                case hvd::DrumPart::tomHigh:
                case hvd::DrumPart::tomMid:
                case hvd::DrumPart::tomFloor:  colour = t.tom;     break;
            }
        }
    }

    return head.uncertain ? colour.withMultipliedAlpha (0.45f) : colour;    // 보정이 애매했던 음표는 옅게
}

void ScoreView::drawHead (juce::Graphics& g, const hvd::LaidHead& head, float x, float y) const
{
    const auto s = metrics.space;
    const auto colour = colourOf (head);
    g.setColour (colour);

    switch (head.place.head)
    {
        case hvd::NoteHead::normal:
        {
            juce::Path oval;
            oval.addEllipse (-0.59f * s, -0.42f * s, 1.18f * s, 0.84f * s);
            g.fillPath (oval, juce::AffineTransform::rotation (-0.38f).translated (x, y));
            break;
        }

        case hvd::NoteHead::cross:
        case hvd::NoteHead::circledCross:
        {
            const auto d = 0.45f * s;
            juce::Path cross;
            cross.startNewSubPath (x - d, y - d);
            cross.lineTo (x + d, y + d);
            cross.startNewSubPath (x - d, y + d);
            cross.lineTo (x + d, y - d);
            g.strokePath (cross, juce::PathStrokeType (0.21f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

            if (head.place.head == hvd::NoteHead::circledCross)
                g.drawEllipse (x - 0.68f * s, y - 0.68f * s, 1.36f * s, 1.36f * s, 0.13f * s);

            break;
        }

        case hvd::NoteHead::diamond:
        {
            juce::Path diamond;
            diamond.startNewSubPath (x - 0.6f * s, y);
            diamond.lineTo (x, y - 0.5f * s);
            diamond.lineTo (x + 0.6f * s, y);
            diamond.lineTo (x, y + 0.5f * s);
            diamond.closeSubPath();
            g.strokePath (diamond, juce::PathStrokeType (0.18f * s, juce::PathStrokeType::mitered));
            break;
        }
    }

    // 고스트 노트: 괄호
    if (head.ghost)
    {
        juce::Path parens;
        parens.startNewSubPath (x - 0.78f * s, y - 0.58f * s);
        parens.quadraticTo (x - 1.08f * s, y, x - 0.78f * s, y + 0.58f * s);
        parens.startNewSubPath (x + 0.78f * s, y - 0.58f * s);
        parens.quadraticTo (x + 1.08f * s, y, x + 0.78f * s, y + 0.58f * s);
        g.strokePath (parens, juce::PathStrokeType (0.14f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

void ScoreView::drawRest (juce::Graphics& g, const hvd::LaidRest& rest, float x, float mid) const
{
    const auto s = metrics.space;
    g.setColour (colours().textMuted);

    if (rest.beams <= 0)
    {
        // 4분쉼표: 지그재그
        juce::Path shape;
        shape.startNewSubPath (x - 0.26f * s, mid - 1.3f * s);
        shape.lineTo (x + 0.32f * s, mid - 0.55f * s);
        shape.quadraticTo (x - 0.34f * s, mid - 0.15f * s, x + 0.16f * s, mid + 0.36f * s);
        shape.lineTo (x + 0.34f * s, mid + 0.6f * s);
        shape.quadraticTo (x - 0.54f * s, mid + 0.24f * s, x - 0.06f * s, mid + 1.15f * s);
        g.strokePath (shape, juce::PathStrokeType (0.23f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
    else
    {
        // 8분·16분·32분쉼표: 비스듬한 기둥에 점(과 갈고리)이 꼬리 수만큼
        const auto top = mid - 0.56f * s;
        const auto length = (1.35f + 0.54f * static_cast<float> (rest.beams - 1)) * s;
        const auto topX = x + 0.42f * s;

        juce::Path stem;
        stem.startNewSubPath (topX, top);
        stem.lineTo (topX - length * 0.36f, top + length);
        g.strokePath (stem, juce::PathStrokeType (0.17f * s, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

        for (int i = 0; i < rest.beams; ++i)
        {
            const auto dotX = x - (0.22f + 0.19f * static_cast<float> (i)) * s;
            const auto dotY = mid - (0.4f - 0.54f * static_cast<float> (i)) * s;
            g.fillEllipse (dotX - 0.22f * s, dotY - 0.22f * s, 0.44f * s, 0.44f * s);

            juce::Path hook;
            hook.startNewSubPath (dotX, dotY + 0.14f * s);
            hook.quadraticTo (dotX + 0.34f * s, dotY + 0.22f * s, topX - 0.19f * static_cast<float> (i) * s, dotY - 0.16f * s);
            g.strokePath (hook, juce::PathStrokeType (0.14f * s));
        }
    }

    if (rest.dotted)
        g.fillEllipse (x + 0.75f * s, mid - 0.4f * s, 0.3f * s, 0.3f * s);
}

void ScoreView::drawBeat (juce::Graphics& g, const hvd::LaidBeat& beat, float beatLeft, float beatWidth, float mid) const
{
    const auto& t = colours();
    const auto s = metrics.space;
    const auto ink = soft (t.text, 0.9f);
    const auto beamY = mid - beamSpaces * s;
    const auto division = static_cast<float> (juce::jmax (1, beat.division));
    const auto xOfSlot = [=] (int slot) { return beatLeft + beatWidth * static_cast<float> (slot) / division; };

    for (const auto& rest : beat.rests)
        drawRest (g, rest, xOfSlot (rest.slot) + 0.3f * s, mid);

    struct Stem
    {
        float x = 0.0f;
        int beams = 0;
    };

    std::vector<Stem> stems;
    stems.reserve (beat.chords.size());

    for (const auto& chord : beat.chords)
    {
        const auto x = xOfSlot (chord.slot);
        const auto stemX = x + 0.53f * s;
        auto lowestY = -1.0e9f;
        auto lowestStep = 0;
        auto previousStep = -1000;
        auto previousShifted = false;
        auto open = false;

        for (const auto& head : chord.heads)
        {
            const auto step = head.place.step;
            const auto y = mid - static_cast<float> (step) * s * 0.5f;

            // 바로 아래 머리와 2도 안으로 붙으면(같은 자리 포함) 기둥의 오른쪽에 놓는다.
            const auto shifted = step - previousStep <= 1 && ! previousShifted;
            const auto headX = shifted ? x + secondShift * s : x;

            // 덧줄: 오선 위아래로 벗어난 자리
            g.setColour (soft (t.textFaint, 0.7f));

            for (int line = 6; line <= step; line += 2)
                g.fillRect (juce::Rectangle<float> (headX - 0.95f * s, mid - static_cast<float> (line) * s * 0.5f - 0.5f, 1.9f * s, 1.0f));

            for (int line = -6; line >= step; line -= 2)
                g.fillRect (juce::Rectangle<float> (headX - 0.95f * s, mid - static_cast<float> (line) * s * 0.5f - 0.5f, 1.9f * s, 1.0f));

            drawHead (g, head, headX, y);

            // 짚은 음표(애매한 음표를 차례로 볼 때): 불티 2px 고리에 안팎 1px 어두운 테 (주황 스네어 머리와 가른다)
            if (head.note == focusNote && focusNote >= 0)
            {
                const auto ring = juce::Rectangle<float> (headX - 1.3f * s, y - 1.1f * s, 2.6f * s, 2.2f * s);
                g.setColour (t.background);
                g.drawEllipse (ring, 4.0f);
                g.setColour (t.dark ? t.spark : t.warning);    // 밝은 바탕에서는 불티가 옅어 주의 글자색으로
                g.drawEllipse (ring, 2.0f);
            }

            if (y > lowestY)
            {
                lowestY = y;
                lowestStep = step;
            }

            open = open || head.place.openMark;
            previousStep = step;
            previousShifted = shifted;
        }

        if (chord.heads.empty())
            continue;

        // 기둥
        g.setColour (ink);
        g.fillRect (juce::Rectangle<float> (stemX - 0.065f * s, beamY, 0.13f * s, lowestY - 0.1f * s - beamY));

        // 점음표: 가장 아래 머리 옆 (줄 위의 머리면 조금 올려 칸에 찍는다)
        if (chord.dotted)
            g.fillEllipse (x + 1.05f * s, lowestY - (lowestStep % 2 == 0 ? 0.4f : 0.15f) * s, 0.3f * s, 0.3f * s);

        // 기둥의 사선: 하나는 더블, 셋은 롤
        for (int i = 0; i < chord.slashes; ++i)
        {
            const auto y = beamY + (2.0f + 0.42f * static_cast<float> (i)) * s;
            juce::Path slash;
            slash.startNewSubPath (stemX - 0.5f * s, y + 0.22f * s);
            slash.lineTo (stemX + 0.5f * s, y - 0.22f * s);
            g.strokePath (slash, juce::PathStrokeType (0.2f * s));
        }

        // 플램: 왼쪽에 작은 꾸밈음 하나 (기둥에 빗금). 드래그: 꾸밈음 둘을 꼬리로 이은 것.
        if (chord.flam || chord.drag)
        {
            const auto graceY = lowestY;
            const auto count = chord.drag ? 2 : 1;
            const auto firstX = x - (chord.drag ? 2.05f : 1.25f) * s;

            for (int i = 0; i < count; ++i)
            {
                const auto graceX = firstX + 0.85f * s * static_cast<float> (i);
                juce::Path oval;
                oval.addEllipse (-0.36f * s, -0.26f * s, 0.72f * s, 0.52f * s);
                g.fillPath (oval, juce::AffineTransform::rotation (-0.38f).translated (graceX, graceY));
                g.fillRect (juce::Rectangle<float> (graceX + 0.3f * s, graceY - 1.9f * s, 0.09f * s, 1.9f * s));
            }

            if (chord.drag)
            {
                for (int level = 0; level < 2; ++level)
                    g.fillRect (juce::Rectangle<float> (firstX + 0.3f * s, graceY - (1.9f - 0.3f * static_cast<float> (level)) * s, 0.94f * s, 0.16f * s));
            }
            else
            {
                juce::Path slash;
                slash.startNewSubPath (firstX - 0.1f * s, graceY - 0.9f * s);
                slash.lineTo (firstX + 0.75f * s, graceY - 1.5f * s);
                g.strokePath (slash, juce::PathStrokeType (0.1f * s));
            }
        }

        // 기둥 끝 위의 표시: 악센트, 열림(○)
        auto markY = beamY - 0.8f * s;

        if (chord.accent)
        {
            juce::Path accent;
            accent.startNewSubPath (stemX - 0.5f * s, markY - 0.34f * s);
            accent.lineTo (stemX + 0.5f * s, markY);
            accent.lineTo (stemX - 0.5f * s, markY + 0.34f * s);
            g.strokePath (accent, juce::PathStrokeType (0.15f * s, juce::PathStrokeType::mitered, juce::PathStrokeType::rounded));
            markY -= 0.95f * s;
        }

        if (open)
        {
            g.setColour (coloured ? t.hihat : ink);
            g.drawEllipse (stemX - 0.31f * s, markY - 0.31f * s, 0.62f * s, 0.62f * s, 0.14f * s);
            g.setColour (ink);
        }

        stems.push_back ({ stemX, chord.beams });
    }

    // 꼬리: 박 안에서 꼬리가 있는 기둥이 이어지면 줄(빔)로 잇고, 홀로 있으면 깃발을 단다.
    g.setColour (ink);
    const auto beamThickness = 0.4f * s;
    const auto beamAt = [=] (int level) { return beamY + 0.62f * s * static_cast<float> (level); };

    for (std::size_t i = 0; i < stems.size();)
    {
        if (stems[i].beams <= 0)
        {
            ++i;
            continue;
        }

        auto end = i;

        while (end + 1 < stems.size() && stems[end + 1].beams > 0)
            ++end;

        if (end == i)
        {
            // 깃발
            for (int flag = 0; flag < stems[i].beams; ++flag)
            {
                const auto x = stems[i].x;
                const auto y = beamY + 0.65f * s * static_cast<float> (flag);
                juce::Path shape;
                shape.startNewSubPath (x, y);
                shape.cubicTo (x + 0.1f * s, y + 0.55f * s, x + 0.85f * s, y + 0.7f * s, x + 0.64f * s, y + 1.6f * s);
                shape.cubicTo (x + 0.74f * s, y + 0.95f * s, x + 0.26f * s, y + 0.8f * s, x, y + 0.72f * s);
                shape.closeSubPath();
                g.fillPath (shape);
            }
        }
        else
        {
            for (int level = 0; level < 3; ++level)
            {
                for (auto k = i; k <= end; ++k)
                {
                    if (stems[k].beams <= level)
                        continue;

                    const auto y = beamAt (level);
                    const auto joinsNext = k < end && stems[k + 1].beams > level;
                    const auto joinsPrevious = k > i && stems[k - 1].beams > level;

                    if (joinsNext)
                        g.fillRect (juce::Rectangle<float> (stems[k].x - 0.065f * s, y, stems[k + 1].x - stems[k].x + 0.13f * s, beamThickness));
                    else if (! joinsPrevious)    // 이 단계의 꼬리를 혼자 가진 기둥: 묶음 안쪽으로 짧은 꼬리
                        g.fillRect (k > i ? juce::Rectangle<float> (stems[k].x - 0.75f * s, y, 0.75f * s + 0.065f * s, beamThickness)
                                          : juce::Rectangle<float> (stems[k].x - 0.065f * s, y, 0.75f * s + 0.065f * s, beamThickness));
                }
            }
        }

        i = end + 1;
    }

    // 잇단음표의 숫자
    if (beat.isTuplet() && ! stems.empty())
    {
        const auto centre = stems.size() > 1 ? (stems.front().x + stems.back().x) * 0.5f : beatLeft + beatWidth * 0.5f;
        g.setFont (ui::fontOfHeight (juce::jmax (11.0f, 1.15f * s), true, true));
        g.drawText (juce::String (beat.tuplet), juce::Rectangle<float> (centre - 1.5f * s, beamY - 1.75f * s, 3.0f * s, 1.5f * s),
                    juce::Justification::centred, false);
    }
}

void ScoreView::drawHairpin (juce::Graphics& g, int row, std::int64_t from, std::int64_t to, bool louder, juce::Colour colour) const
{
    const auto perBar = static_cast<std::int64_t> (ticksPerBar);
    const auto numBars = juce::jmin (barsPerRow, static_cast<int> (bars.size()) - row * barsPerRow);
    const auto rowFrom = static_cast<std::int64_t> (row) * barsPerRow * perBar;
    const auto rowTo = rowFrom + static_cast<std::int64_t> (numBars) * perBar;
    const auto begin = juce::jmax (from, rowFrom), end = juce::jmin (to, rowTo);

    if (numBars <= 0 || end <= begin || to <= from)
        return;

    // 이 줄에 걸친 만큼만 그린다. 앞줄에서 이어진 쐐기는 벌어진 채로 시작한다.
    const auto xAt = [this, rowFrom, perBar] (std::int64_t tick, bool isEnd)
    {
        auto bar = static_cast<int> ((tick - rowFrom) / perBar);
        auto inBar = static_cast<double> ((tick - rowFrom) - static_cast<std::int64_t> (bar) * perBar);

        if (isEnd && inBar == 0.0 && bar > 0)
        {
            --bar;    // 마디의 끝에서 끝나는 쐐기는 그 마디의 끝까지 그린다 (다음 마디의 첫 칸까지 가지 않는다)
            inBar = ticksPerBar;
        }

        return xOfTick (bar, inBar);
    };

    const auto s = metrics.space;
    const auto y = midOf (row) + hairpinSpaces * s;
    const auto length = static_cast<float> (to - from);
    const auto openAt = [&] (std::int64_t tick)
    {
        const auto progress = static_cast<float> (tick - from) / length;
        return 0.5f * hairpinOpening * s * (louder ? progress : 1.0f - progress);
    };

    const auto x1 = xAt (begin, false) - 0.6f * s, x2 = juce::jmax (x1 + 0.8f * s, xAt (end, true) - 0.8f * s);
    const auto open1 = openAt (begin), open2 = openAt (end);

    juce::Path wedge;
    wedge.startNewSubPath (x1, y - open1);
    wedge.lineTo (x2, y - open2);
    wedge.startNewSubPath (x1, y + open1);
    wedge.lineTo (x2, y + open2);
    g.setColour (colour);
    g.strokePath (wedge, juce::PathStrokeType (juce::jmax (1.2f, 0.15f * s), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
}

void ScoreView::drawRow (juce::Graphics& g, int row) const
{
    const auto& t = colours();
    const auto s = metrics.space;
    const auto mid = midOf (row);
    const auto firstBar = row * barsPerRow;
    const auto numBars = juce::jmin (barsPerRow, static_cast<int> (bars.size()) - firstBar);

    if (numBars <= 0)
        return;

    const auto left = metrics.left;
    const auto right = barLeft (numBars);
    const auto top = mid - 2.0f * s, height = 4.0f * s;

    // 고른 마디: 이 줄에 걸친 만큼 옅은 중성 바탕과 테두리, 위쪽에 밝은 막대 (불빛은 '지금'에만 쓴다)
    if (const auto from = juce::jmax (firstBar, selectionFirst), to = juce::jmin (firstBar + numBars - 1, selectionLast); selectionFirst >= 0 && from <= to)
    {
        const auto box = juce::Rectangle<float> (barLeft (from - firstBar) + 1.0f, rowTop (row) + 0.2f * s,
                                                 static_cast<float> (to - from + 1) * metrics.barWidth - 2.0f, metrics.rowHeight - 0.5f * s);
        g.setColour (t.on.withAlpha (0.05f));
        g.fillRoundedRectangle (box, 4.0f);
        g.setColour (t.on.withAlpha (0.32f));
        g.drawRoundedRectangle (box.reduced (0.5f), 4.0f, 1.0f);
        g.setColour (t.on);
        g.fillRoundedRectangle (box.withHeight (3.0f), 1.5f);
    }

    // 오선
    g.setColour (soft (t.textFaint, 0.55f));

    for (int line = -2; line <= 2; ++line)
        g.fillRect (juce::Rectangle<float> (left, mid + static_cast<float> (line) * s - 0.5f, right - left, 1.0f));

    // 왼쪽 끝 세로줄과 타악기 음자리표
    g.setColour (soft (t.textFaint, 0.85f));
    g.fillRect (juce::Rectangle<float> (left, top, 1.2f, height));
    g.setColour (soft (t.text, 0.9f));
    g.fillRect (juce::Rectangle<float> (left + 0.9f * s, mid - s, 0.36f * s, 2.0f * s));
    g.fillRect (juce::Rectangle<float> (left + 1.55f * s, mid - s, 0.36f * s, 2.0f * s));

    std::size_t mark = 0;

    for (int b = 0; b < numBars; ++b)
    {
        const auto index = firstBar + b;
        const auto x = barLeft (b);

        // 되풀이해 듣는 마디: 줄의 맨 위에 띠, 처음과 끝에 턱 (반주 줄의 구간과 같은 중성색)
        if (index >= loopFirst && index <= loopLast)
        {
            const auto y = mid - 8.66f * s, thick = juce::jmax (1.5f, 0.2f * s);
            g.setColour (t.quiet);
            g.fillRect (juce::Rectangle<float> (x, y, metrics.barWidth, thick));

            if (index == loopFirst)
                g.fillRect (juce::Rectangle<float> (x, y, thick, 0.9f * s));

            if (index == loopLast)
                g.fillRect (juce::Rectangle<float> (x + metrics.barWidth - thick, y, thick, 0.9f * s));
        }

        // 마디 번호와 구간 이름표
        // 재생선 머리가 번호 자리에 있으면 번호는 재생선 오른쪽으로 비킨다 (updatePlayhead).
        const auto numberX = index == dodgeBar ? static_cast<float> (dodgeLeft) : x + 0.3f * s;
        g.setColour (t.textFaint);
        g.setFont (ui::fontOfHeight (juce::jmax (11.0f, 1.05f * s)));
        const auto numberArea = juce::Rectangle<float> (numberX, mid - 8.4f * s, 3.0f * s, 1.5f * s);
        g.drawText (juce::String (index + 1), numberArea, juce::Justification::centredLeft, false);

        while (mark < marks.size() && marks[mark].bar < index)
            ++mark;

        auto labelX = juce::jmax (x + 2.6f * s, numberX + numberWidth (index) + 0.8f * s);    // 번호 뒤에 이름표, 그 뒤에 템포

        if (mark < marks.size() && marks[mark].bar == index)
        {
            const auto text = juce::String::fromUTF8 (marks[mark].text.c_str());
            const auto font = ui::fontOfHeight (juce::jmax (11.0f, 1.1f * s), true);
            const auto width = juce::GlyphArrangement::getStringWidth (font, text) + 1.2f * s;
            const auto box = juce::Rectangle<float> (labelX, mid - 8.4f * s, width, 1.5f * s);
            g.setColour (t.textMuted);
            g.drawRoundedRectangle (box, 0.35f * s, 1.0f);
            g.setColour (t.text);
            g.setFont (font);
            g.drawText (text, box, juce::Justification::centred, false);
            labelX = box.getRight() + 0.8f * s;
        }

        // 템포가 바뀌는 마디: 그 마디부터의 템포를 적는다.
        for (const auto& [tempoBar, bpm] : tempoMarks)
        {
            if (tempoBar != index)
                continue;

            const auto rounded = std::round (bpm);
            const auto text = (std::abs (bpm - rounded) < 0.05 ? juce::String (static_cast<int> (rounded)) : juce::String (bpm, 1)) + " BPM";
            g.setColour (t.textMuted);
            g.setFont (ui::fontOfHeight (juce::jmax (11.0f, 1.05f * s)));
            g.drawText (text, juce::Rectangle<float> (labelX, mid - 8.4f * s, 8.0f * s, 1.5f * s), juce::Justification::centredLeft, false);
        }

        // 박마다
        const auto& bar = bars[static_cast<std::size_t> (index)];
        const auto beatWidth = (metrics.barWidth - metrics.padLeft - metrics.padRight) / static_cast<float> (beatsPerBar);

        for (std::size_t beat = 0; beat < bar.beats.size(); ++beat)
            drawBeat (g, bar.beats[beat], x + metrics.padLeft + static_cast<float> (beat) * beatWidth, beatWidth, mid);

        // 마디줄. 악보의 끝은 굵은 줄을 덧댄다.
        g.setColour (soft (t.textFaint, 0.85f));
        const auto end = x + metrics.barWidth;

        if (index + 1 == static_cast<int> (bars.size()))
        {
            g.fillRect (juce::Rectangle<float> (end - 0.55f * s, top, 1.2f, height));
            g.fillRect (juce::Rectangle<float> (end - 0.26f * s, top, 0.26f * s, height));
        }
        else
        {
            g.fillRect (juce::Rectangle<float> (end - 0.6f, top, 1.2f, height));
        }
    }

    // 크레센도·디크레센도. 세기 띠를 끄는 중이면 놓일 쐐기를 강조색으로 미리 그린다.
    for (const auto& hairpin : hairpins)
        drawHairpin (g, row, hairpin.from, hairpin.to, hairpin.louder, soft (t.text, 0.85f));

    if (press == Press::lane && laneNow != laneStart)
        drawHairpin (g, row, juce::jmin (laneStart, laneNow), juce::jmax (laneStart, laneNow) + static_cast<std::int64_t> (hvd::ticksPerBeat / grid),
                     laneNow > laneStart, t.on);
}

void ScoreView::paint (juce::Graphics& g)
{
    if (! hasScore || bars.empty())
        return;

    const auto clip = g.getClipBounds();
    const auto visible = numVisibleRows();

    for (int row = firstRow; row < firstRow + visible && row < numRows(); ++row)
    {
        // 다시 그릴 곳에 걸친 줄만 그린다 (재생선이 지나간 자리).
        const auto area = juce::Rectangle<float> (0.0f, rowTop (row), static_cast<float> (getWidth()), metrics.rowHeight).getSmallestIntegerContainer();

        if (area.intersects (clip))
            drawRow (g, row);
    }
}
