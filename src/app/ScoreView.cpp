#include "ScoreView.h"

#include "Theme.h"

namespace
{

// 치수는 모두 오선의 줄 사이(space)의 배수다.
// 한 줄의 세로 띠 (가운데 줄에서 위로): 오선 ±2, 꼬리 5.6, 악센트·열림 표시 6.4, 마디 번호와 구간 이름표 6.9 ~ 8.4.
// 아래로는 하이햇 페달이 3까지 내려간다.
constexpr float rowSpaces = 12.6f;       // 한 줄의 높이
constexpr float midSpaces = 8.7f;        // 줄의 위에서 오선 가운데 줄까지
constexpr float beamSpaces = 5.6f;       // 가운데 줄에서 기둥 끝(꼬리)까지
constexpr float leadSpaces = 2.8f;       // 음자리표 자리
constexpr float sideMargin = 12.0f;      // 좌우 여백 (px)

float spaceFor (int width, int barsPerRow)
{
    const auto rowWidth = juce::jmax (100.0f, static_cast<float> (width) - 2.0f * sideMargin);
    return juce::jlimit (5.0f, 10.0f, rowWidth / static_cast<float> (juce::jmax (1, barsPerRow)) / 25.0f);
}

/** 줄 수가 정해진 악보(연주 화면의 악보 줄)는 그 줄들이 높이에 다 들어가게 줄인다. */
float spaceFor (int width, int height, int barsPerRow, int fixedRows)
{
    const auto space = spaceFor (width, barsPerRow);

    if (fixedRows <= 0 || height <= 0)
        return space;

    return juce::jlimit (4.0f, space, static_cast<float> (height) / (static_cast<float> (fixedRows) * rowSpaces));
}

} // namespace

//==============================================================================
ScoreView::Playhead::Playhead()
{
    setInterceptsMouseClicks (false, false);
}

void ScoreView::Playhead::paint (juce::Graphics& g)
{
    const auto area = getLocalBounds().toFloat();
    const auto x = area.getCentreX();

    g.setColour (ui::theme().accent);
    g.fillRect (juce::Rectangle<float> (x - 1.0f, area.getY() + 6.0f, 2.0f, area.getHeight() - 6.0f));

    juce::Path head;
    head.addTriangle (x - 5.0f, area.getY(), x + 5.0f, area.getY(), x, area.getY() + 7.0f);
    g.fillPath (head);
}

//==============================================================================
ScoreView::ScoreView()
{
    setOpaque (false);
    setBufferedToImage (true);    // 악보는 바뀔 때만 다시 그린다. 재생선이 움직일 때는 그 자리만 버퍼에서 다시 찍힌다
    addChildComponent (playhead);
    metrics = metricsFor (800, 0);
}

void ScoreView::setScore (const hvd::Score* scoreToShow, std::uint32_t serial)
{
    if (serial == scoreSerial && hasScore == (scoreToShow != nullptr))
        return;

    scoreSerial = serial;
    hasScore = scoreToShow != nullptr;
    bars.clear();
    marks.clear();

    if (hasScore)
    {
        beatsPerBar = scoreToShow->beatsPerBar();
        ticksPerBar = static_cast<double> (scoreToShow->ticksPerBar());
        marks = scoreToShow->marks;
        bars = hvd::layoutBars (*scoreToShow, 0, scoreToShow->barCount());
    }

    firstRow = juce::jlimit (0, juce::jmax (0, numRows() - 1), firstRow);
    updatePlayhead();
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

void ScoreView::setColoured (bool shouldColour)
{
    if (coloured != shouldColour)
    {
        coloured = shouldColour;
        repaint();
    }
}

void ScoreView::setFirstRow (int row)
{
    if (const auto wanted = juce::jlimit (0, juce::jmax (0, numRows() - 1), row); wanted != firstRow)
    {
        firstRow = wanted;
        updatePlayhead();
        repaint();
    }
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
    m.space = spaceFor (width, height, barsPerRow, fixedRows);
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
    if (fixedRows > 0)
        return fixedRows;

    return juce::jmax (1, static_cast<int> (std::ceil (static_cast<float> (getHeight()) / metrics.rowHeight)));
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

void ScoreView::updatePlayhead()
{
    if (! hasScore || playheadTick < 0.0 || bars.empty())
    {
        playhead.setVisible (false);
        return;
    }

    const auto bar = juce::jlimit (0, static_cast<int> (bars.size()) - 1, static_cast<int> (std::floor (playheadTick / ticksPerBar)));
    const auto row = bar / barsPerRow;

    if (row < firstRow || row >= firstRow + numVisibleRows())
    {
        playhead.setVisible (false);
        return;
    }

    const auto x = xOfTick (bar % barsPerRow, juce::jlimit (0.0, ticksPerBar, playheadTick - bar * ticksPerBar));
    const auto top = rowTop (row) + 0.9f * metrics.space;
    playhead.setBounds (juce::Rectangle<float> (x - 6.0f, top, 12.0f, metrics.rowHeight - 1.6f * metrics.space).toNearestInt());
    playhead.setVisible (true);
}

void ScoreView::mouseDown (const juce::MouseEvent& event)
{
    if (! hasScore || bars.empty() || onBarClicked == nullptr)
        return;

    const auto row = firstRow + static_cast<int> (std::floor (static_cast<float> (event.y) / metrics.rowHeight));
    const auto column = static_cast<int> (std::floor ((static_cast<float> (event.x) - metrics.left - metrics.lead) / metrics.barWidth));
    const auto bar = row * barsPerRow + juce::jlimit (0, barsPerRow - 1, column);

    if (row >= 0 && bar >= 0 && bar < static_cast<int> (bars.size()))
        onBarClicked (bar);
}

void ScoreView::mouseWheelMove (const juce::MouseEvent& event, const juce::MouseWheelDetails& wheel)
{
    if (fixedRows > 0 || wheel.deltaY == 0.0f)
    {
        juce::Component::mouseWheelMove (event, wheel);
        return;
    }

    setFirstRow (firstRow + (wheel.deltaY < 0.0f ? 1 : -1));
}

//==============================================================================
juce::Colour ScoreView::colourOf (const hvd::LaidHead& head) const
{
    const auto& t = ui::theme();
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
    g.setColour (ui::theme().textMuted);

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
    const auto& t = ui::theme();
    const auto s = metrics.space;
    const auto ink = t.text.withAlpha (0.9f);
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
            const auto headX = shifted ? x + 1.06f * s : x;

            // 덧줄: 오선 위아래로 벗어난 자리
            g.setColour (t.textFaint.withAlpha (0.7f));

            for (int line = 6; line <= step; line += 2)
                g.fillRect (juce::Rectangle<float> (headX - 0.95f * s, mid - static_cast<float> (line) * s * 0.5f - 0.5f, 1.9f * s, 1.0f));

            for (int line = -6; line >= step; line -= 2)
                g.fillRect (juce::Rectangle<float> (headX - 0.95f * s, mid - static_cast<float> (line) * s * 0.5f - 0.5f, 1.9f * s, 1.0f));

            drawHead (g, head, headX, y);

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

        // 플램: 왼쪽에 작은 꾸밈음
        if (chord.flam)
        {
            const auto graceX = x - 1.25f * s, graceY = lowestY;
            juce::Path oval;
            oval.addEllipse (-0.36f * s, -0.26f * s, 0.72f * s, 0.52f * s);
            g.fillPath (oval, juce::AffineTransform::rotation (-0.38f).translated (graceX, graceY));
            g.fillRect (juce::Rectangle<float> (graceX + 0.3f * s, graceY - 1.9f * s, 0.09f * s, 1.9f * s));

            juce::Path slash;
            slash.startNewSubPath (graceX - 0.1f * s, graceY - 0.9f * s);
            slash.lineTo (graceX + 0.75f * s, graceY - 1.5f * s);
            g.strokePath (slash, juce::PathStrokeType (0.1f * s));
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
        g.setFont (juce::FontOptions (juce::jmax (11.0f, 1.15f * s), juce::Font::bold | juce::Font::italic));
        g.drawText (juce::String (beat.division), juce::Rectangle<float> (centre - 1.5f * s, beamY - 1.75f * s, 3.0f * s, 1.5f * s),
                    juce::Justification::centred, false);
    }
}

void ScoreView::drawRow (juce::Graphics& g, int row) const
{
    const auto& t = ui::theme();
    const auto s = metrics.space;
    const auto mid = midOf (row);
    const auto firstBar = row * barsPerRow;
    const auto numBars = juce::jmin (barsPerRow, static_cast<int> (bars.size()) - firstBar);

    if (numBars <= 0)
        return;

    const auto left = metrics.left;
    const auto right = barLeft (numBars);
    const auto top = mid - 2.0f * s, height = 4.0f * s;

    // 오선
    g.setColour (t.textFaint.withAlpha (0.55f));

    for (int line = -2; line <= 2; ++line)
        g.fillRect (juce::Rectangle<float> (left, mid + static_cast<float> (line) * s - 0.5f, right - left, 1.0f));

    // 왼쪽 끝 세로줄과 타악기 음자리표
    g.setColour (t.textFaint.withAlpha (0.85f));
    g.fillRect (juce::Rectangle<float> (left, top, 1.2f, height));
    g.setColour (t.text.withAlpha (0.9f));
    g.fillRect (juce::Rectangle<float> (left + 0.9f * s, mid - s, 0.36f * s, 2.0f * s));
    g.fillRect (juce::Rectangle<float> (left + 1.55f * s, mid - s, 0.36f * s, 2.0f * s));

    std::size_t mark = 0;

    for (int b = 0; b < numBars; ++b)
    {
        const auto index = firstBar + b;
        const auto x = barLeft (b);

        // 마디 번호와 구간 이름표
        g.setColour (t.textFaint);
        g.setFont (juce::FontOptions (juce::jmax (11.0f, 1.05f * s)));
        const auto numberArea = juce::Rectangle<float> (x + 0.3f * s, mid - 8.4f * s, 3.0f * s, 1.5f * s);
        g.drawText (juce::String (index + 1), numberArea, juce::Justification::centredLeft, false);

        while (mark < marks.size() && marks[mark].bar < index)
            ++mark;

        if (mark < marks.size() && marks[mark].bar == index)
        {
            const auto text = juce::String::fromUTF8 (marks[mark].text.c_str());
            const auto font = juce::FontOptions (juce::jmax (11.0f, 1.1f * s), juce::Font::bold);
            const auto width = juce::GlyphArrangement::getStringWidth (juce::Font (font), text) + 1.2f * s;
            const auto box = juce::Rectangle<float> (x + 2.6f * s, mid - 8.4f * s, width, 1.5f * s);
            g.setColour (t.textMuted);
            g.drawRoundedRectangle (box, 0.35f * s, 1.0f);
            g.setColour (t.text);
            g.setFont (font);
            g.drawText (text, box, juce::Justification::centred, false);
        }

        // 박마다
        const auto& bar = bars[static_cast<std::size_t> (index)];
        const auto beatWidth = (metrics.barWidth - metrics.padLeft - metrics.padRight) / static_cast<float> (beatsPerBar);

        for (std::size_t beat = 0; beat < bar.beats.size(); ++beat)
            drawBeat (g, bar.beats[beat], x + metrics.padLeft + static_cast<float> (beat) * beatWidth, beatWidth, mid);

        // 마디줄. 악보의 끝은 굵은 줄을 덧댄다.
        g.setColour (t.textFaint.withAlpha (0.85f));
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
