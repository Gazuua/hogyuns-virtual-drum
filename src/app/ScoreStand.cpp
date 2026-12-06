#include "ScoreStand.h"

#include "ScoreControls.h"
#include "TrackControls.h"

namespace
{

// ScoreView의 한 줄: 높이는 줄 사이의 13.4배, 오선 가운데 줄은 줄의 위에서 8.7배 (ScoreView.cpp의 rowSpaces, midSpaces)
constexpr float rowSpaces = 13.4f;
constexpr float midSpaces = 8.7f;

constexpr int rowsGap = 4;        // 머리줄 · 턱과 악보 줄 사이
constexpr int lipHeight = ui::size::lip;
constexpr int narrowPage = 1168;  // 이보다 좁은 화면(1200px 창)에서는 머리줄을 낮춘다

} // namespace

ScoreStand::ScoreStand (Session& sessionToUse)
    : session (sessionToUse)
{
    // 모서리 바깥까지 스스로 칠한다 (재생선이 움직일 때마다 뒤의 화면을 다시 그리지 않게).
    setOpaque (true);

    // [악보]: 켜면 지금 줄과 다음 줄을 보인다. 설정은 "playScore".
    scoreChip.setButtonText (ko ("악보"));
    scoreChip.onClick = [this]
    {
        session.setSetting ("playScore", scoreChip.getToggleState());
        update();
    };
    addAndMakeVisible (scoreChip);

    // 자동연주: 지금 곡의 자리부터 (곡 없는 악보는 처음부터). ▾는 대신 칠 악기. 받아 적는 동안에는 켜진 악기 목록 하나.
    autoplayButton.onPlay = [this] { togglePlay(); };
    addAndMakeVisible (autoplayButton);

    // 받아 적기: 악보에 더할 때는 지금 곡의 자리부터. ▾는 카운트인 · 덮어쓰기. 받아 적는 동안에는 빨간 [마치기].
    recordButton.onClick = [this] { toggleRecording(); };
    addAndMakeVisible (recordButton);

    // 받아 적는 곳: 테두리 없는 글 (누르기는 받지 않는다)
    addChildComponent (recordTarget);

    rows.setFixedRows (2);
    rows.setInterceptsMouseClicks (false, false);
    addChildComponent (rows);

    update();
}

int ScoreStand::headerHeightFor (int pageWidth)
{
    return pageWidth < narrowPage ? ui::size::standHeader - 4 : ui::size::standHeader;
}

int ScoreStand::rowsHeightFor (float space)
{
    return juce::roundToInt (std::ceil (2.0f * rowSpaces * space));
}

int ScoreStand::heightFor (int pageWidth, float space)
{
    const auto header = headerHeightFor (pageWidth);
    return space > 0.0f ? header + rowsGap + rowsHeightFor (space) + rowsGap + lipHeight : header + lipHeight;
}

void ScoreStand::setFolded (bool shouldFold)
{
    if (folded != shouldFold)
    {
        folded = shouldFold;
        update();
    }
}

void ScoreStand::setRowSpace (float space)
{
    if (! juce::approximatelyEqual (rowSpace, space))
    {
        rowSpace = space;
        resized();
    }
}

double ScoreStand::startTick() const
{
    // 악보의 곡이 열려 있으면 지금 곡의 자리, 곡 없는 악보는 처음부터
    return session.isTrackOfScore() ? session.getScoreTick() : 0.0;
}

bool ScoreStand::canPlayNow() const
{
    if (session.isScoreRecording())
        return false;    // 받아 적는 동안의 자동연주는 받아 적기의 일이다

    if (session.isScoreAutoplaying())
        return true;     // 멈추기는 언제나

    const auto* score = session.getScores().getCurrent();
    return ! folded && score != nullptr && (! score->hasSong() || session.isTrackOfScore());
}

bool ScoreStand::togglePlay()
{
    if (session.isScoreRecording())
        return false;

    if (session.isScoreAutoplaying())
    {
        session.stopScore();
    }
    else
    {
        if (! canPlayNow())
            return false;

        if (const auto error = session.playScore (startTick()); error.isNotEmpty())
            ui::showMessage (ko ("자동연주를 시작하지 못했습니다"), error, ui::NoticeKind::warning);
    }

    update();
    return true;
}

void ScoreStand::toggleRecording()
{
    // 배치 편집 중에는 시작하지 않는다 (마치기는 언제나).
    if (folded && ! session.isScoreRecording())
        return;

    scorecontrols::toggleRecording (session, startTick());
    update();
}

bool ScoreStand::canStopAutoplay() const
{
    const auto& main = autoplayButton.getMainButton();
    return session.isScoreAutoplaying() && ! session.isScoreRecording() && autoplayButton.isVisible() && main.isVisible() && main.isEnabled();
}

bool ScoreStand::canFinishRecording() const
{
    return session.isScoreRecording() && recordButton.isVisible() && recordButton.isEnabled() && recordButton.isFinishShown();
}

void ScoreStand::update()
{
    const auto* score = session.getScores().getCurrent();
    const auto hasSong = session.getTrackFile() != juce::File();
    eligible = score != nullptr && (session.isTrackOfScore() || ! score->hasSong());

    const auto chipOn = static_cast<bool> (session.getSetting ("playScore", true));
    scoreChip.setToggleState (chipOn && eligible, juce::dontSendNotification);    // 보일 악보가 없으면 꺼진 모양 (설정은 그대로)
    scoreChip.setEnabled (eligible && ! folded);
    scoreChip.setTooltip (eligible ? ko ("지금 줄과 다음 줄을 보입니다") : hasSong ? ko ("이 곡의 악보가 없음") : ko ("곡이 없음"));

    // 악보 줄: 지금 반주가 악보의 곡일 때(곡 없는 악보는 늘). 접어 두면(배치 편집) 숨긴다.
    const auto wanted = eligible && chipOn && ! folded;

    if (wanted)
    {
        rows.setColoured (static_cast<bool> (session.getSetting ("scoreColours", true)));
        rows.setScore (score, session.getScores().getSerial());
        rows.setPlayhead (session.getScoreTick(), true);

        auto loopFirst = -1, loopLast = -1;
        const auto looping = session.getScoreLoop (loopFirst, loopLast);
        rows.setLoopBars (looping ? loopFirst : -1, looping ? loopLast : -1);
    }
    else
    {
        rows.setScore (nullptr, 0);
    }

    // 머리줄의 글: 악보 이름 · 마디 n / 전체, 악보 없는 곡은 곡 이름 · 악보 없음, 곡이 없으면 "곡 없음".
    juce::String newTitle, newBar;
    auto quiet = false;

    if (eligible)
    {
        const auto numBars = juce::jmax (1, score->barCount());
        const auto tick = session.getScoreTick();
        const auto bar = tick < 0.0 ? 1 : juce::jlimit (1, numBars, score->barOfTick (static_cast<std::int64_t> (tick)) + 1);
        newTitle = fromUtf8 (score->name);
        newBar = juce::String (bar) + " / " + juce::String (numBars);
    }
    else if (hasSong)
    {
        newTitle = session.getSongFile().getFileNameWithoutExtension();
    }
    else
    {
        newTitle = ko ("곡 없음");
        quiet = true;
    }

    // 버튼과 받아 적는 곳: 악보 화면과 같은 부품이 글자 · 켜짐 · 설명을 맞춘다.
    // 배치 편집 중(접어 둠)에는 악보 일을 시작하지 않는다. 받아 적는 중이면 [마치기]와 악기 목록은 남긴다.
    const auto recording = session.isScoreRecording();
    autoplayButton.update (canPlayNow(), folded ? ko ("배치 편집 중에는 쉼")
                                         : score == nullptr ? ko ("악보가 없음")
                                         : ko ("곡을 열거나 곡 없는 악보를 고르면 켜짐"));

    // 곡의 새 악보를 받아 적는 동안에는 드럼이 칠 음표가 없다. 자리는 그대로 두고 숨긴다.
    autoplayButton.setVisible (! (recording && session.getScoreRecordingKind() == Session::ScoreRecording::newForSong));

    recordButton.update();
    recordButton.setEnabled (! folded || recording);
    const auto targetChanged = recordTarget.update (startTick());

    const auto rowsChanged = wanted != rowsShown;
    const auto textChanged = newTitle != title || newBar != barText || quiet != titleQuiet;

    if (textChanged)
    {
        const auto widthChanged = newTitle != title || newBar.length() != barText.length();
        title = newTitle;
        barText = newBar;
        titleQuiet = quiet;

        if (widthChanged)
            layoutHeader();

        repaint (headerArea);
    }

    // 버튼의 폭이나 받아 적는 곳 글이 바뀌었으면 다시 놓는다.
    if (targetChanged || recordButton.getIdealWidth() != laidRecordWidth || autoplayButton.getIdealWidth() != laidAutoplayWidth)
        layoutHeader();

    if (rowsChanged)
    {
        rowsShown = wanted;
        rows.setVisible (wanted);
        resized();
        repaint();

        if (onRowsChanged)
            onRowsChanged();
    }
}

void ScoreStand::resized()
{
    auto area = getLocalBounds();
    headerArea = area.removeFromTop (headerHeightFor (getParentWidth() > 0 ? getParentWidth() : getWidth()));

    if (rowsShown)
    {
        area.removeFromTop (rowsGap);
        rowsArea = area.removeFromTop (rowsHeightFor (rowSpace)).reduced (rowsInset, 0);
        rows.setBounds (rowsArea);
    }
    else
    {
        rowsArea = {};
    }

    layoutHeader();
}

void ScoreStand::layoutHeader()
{
    auto area = headerArea.reduced (10, 0);
    const auto narrow = headerArea.getHeight() < ui::size::standHeader;
    const auto controlHeight = narrow ? 28 : ui::size::control;
    const auto place = [controlHeight] (juce::Component& component, juce::Rectangle<int> slot)
    {
        component.setBounds (slot.withSizeKeepingCentre (slot.getWidth(), controlHeight));
    };

    const auto titleFont = ui::font (ui::type::section, true);
    const auto captionFont = ui::font (ui::type::caption);
    const auto numberFont = ui::numberFont (ui::type::body);

    // 오른쪽: [받아 적기 ▾] · [자동연주 | 악기 ▾] · 받아 적는 곳
    const auto recordWidth = recordButton.getIdealWidth();
    const auto autoplayWidth = autoplayButton.getIdealWidth();
    recordTarget.setCompact (false);
    laidRecordWidth = recordWidth;
    laidAutoplayWidth = autoplayWidth;
    auto targetWidth = recordTarget.getIdealWidth();

    // 왼쪽: [악보] | 제목 · 마디 n / 전체
    const auto chipWidth = scoreChip.getIdealWidth();
    const auto barWidth = barText.isEmpty() ? 0 : 10 + ui::textWidth (captionFont, ko ("마디")) + 4 + ui::textWidth (numberFont, barText) + 2;
    const auto subWidth = barText.isEmpty() && ! titleQuiet && title.isNotEmpty() && ! eligible ? 10 + ui::textWidth (captionFont, ko ("악보 없음")) : 0;
    const auto titleLimit = narrow ? 150 : 260;

    const auto rightWidth = [&] { return recordWidth + 8 + autoplayWidth + (targetWidth > 0 ? 14 + targetWidth : 0); };
    const auto leftFixed = chipWidth + 10 + 1 + 10 + barWidth + subWidth;
    const auto spare = [&] { return area.getWidth() - leftFixed - rightWidth() - 16; };

    // 자리가 모자라면 받아 적는 곳 글을 줄이고 ('덮어쓰기 끔'을 뺀다), 그래도 모자라면 뺀다 (버튼의 설명에도 있다). 그다음 제목을 줄인다.
    if (targetWidth > 0 && spare() < 80)
    {
        recordTarget.setCompact (true);
        targetWidth = recordTarget.getIdealWidth();
    }

    if (spare() < 80)
        targetWidth = 0;

    const auto titleWidth = juce::jlimit (0, juce::jmin (titleLimit, ui::textWidth (titleFont, title) + 2), spare());

    place (scoreChip, area.removeFromLeft (chipWidth));
    area.removeFromLeft (10);
    dividerX = area.getX();
    area.removeFromLeft (1 + 10);
    titleArea = area.removeFromLeft (titleWidth);
    barArea = area.removeFromLeft (barWidth + subWidth);

    place (recordButton, area.removeFromRight (recordWidth));
    area.removeFromRight (8);
    place (autoplayButton, area.removeFromRight (autoplayWidth));
    area.removeFromRight (14);

    recordTarget.setVisible (targetWidth > 0);

    if (targetWidth > 0)
        recordTarget.setBounds (area.removeFromRight (targetWidth).withSizeKeepingCentre (targetWidth, controlHeight));
}

void ScoreStand::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();
    const auto body = getLocalBounds().toFloat();
    const auto radius = t.radius.panel;

    // 둥근 모서리 바깥은 뒤의 화면 (창 바탕과 그림자). 판은 stand 면에 line 테두리, 아래 턱은 lip 면.
    if (paintBehind != nullptr)
        paintBehind (g);
    else
        g.fillAll (t.background);

    juce::Path shape;
    shape.addRoundedRectangle (body, radius);
    g.setColour (t.stand);
    g.fillPath (shape);

    {
        g.saveState();
        g.reduceClipRegion (shape);
        const auto lip = body.withTop (body.getBottom() - static_cast<float> (lipHeight));
        g.setColour (t.lip);
        g.fillRect (lip);
        g.setColour (t.line);
        g.fillRect (lip.withHeight (1.0f));

        if (rowsShown)
            g.fillRect (juce::Rectangle<float> (body.getX(), static_cast<float> (headerArea.getBottom()) - 1.0f, body.getWidth(), 1.0f));

        g.restoreState();
    }

    g.setColour (t.line);
    g.drawRoundedRectangle (body.reduced (0.5f), radius, 1.0f);

    // 머리줄: 나눔선, 제목, 마디 (받아 적는 곳은 RecordTarget이 그린다)
    const auto centreY = headerArea.getCentreY();
    g.setColour (t.line);
    g.fillRect (juce::Rectangle<int> (dividerX, centreY - 9, 1, 18));

    const auto captionFont = ui::font (ui::type::caption);

    if (! titleArea.isEmpty())
    {
        g.setColour (titleQuiet ? t.quiet : t.text);
        g.setFont (ui::font (ui::type::section, true));
        ui::drawTextLine (g, title, titleArea);
    }

    if (! barArea.isEmpty())
    {
        auto area = barArea.withTrimmedLeft (10);
        g.setFont (captionFont);
        g.setColour (t.muted);

        if (barText.isEmpty())
        {
            g.drawText (ko ("악보 없음"), area, juce::Justification::centredLeft, false);
        }
        else
        {
            g.drawText (ko ("마디"), area.removeFromLeft (ui::textWidth (captionFont, ko ("마디"))), juce::Justification::centredLeft, false);
            area.removeFromLeft (4);
            g.setColour (t.text);
            g.setFont (ui::numberFont (ui::type::body));
            g.drawText (barText, area, juce::Justification::centredLeft, false);
        }
    }

    // 악보 줄 왼쪽의 막대: 지금 줄은 불빛, 다음 줄은 회색 (지금 줄이 늘 위다)
    if (rowsShown && ! rowsArea.isEmpty())
    {
        const auto space = juce::jmin (rowSpace, static_cast<float> (rowsArea.getHeight()) / (2.0f * rowSpaces));
        const auto rowHeight = rowSpaces * space;

        for (int row = 0; row < 2; ++row)
        {
            const auto mid = static_cast<float> (rowsArea.getY()) + rowHeight * static_cast<float> (row) + midSpaces * space;
            const auto marker = juce::Rectangle<float> (8.0f, mid - 3.25f * space, 3.0f, 6.5f * space);
            g.setColour (row == 0 ? t.flame : t.onLine);
            g.fillRoundedRectangle (marker, 1.5f);
        }
    }
}
