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

    // 자동연주: 지금 곡의 자리부터 (곡 없는 악보는 처음부터). ▾는 대신 칠 악기.
    autoplayButton.setText (ko ("자동연주"));
    autoplayButton.setIcon (ui::Icon::play);
    autoplayButton.onClick = [this]
    {
        if (session.isScoreAutoplaying())
            session.stopScore();
        else if (const auto error = session.playScore (session.isTrackOfScore() ? session.getScoreTick() : 0.0); error.isNotEmpty())
            ui::showMessage (ko ("자동연주를 시작하지 못했습니다"), error, ui::NoticeKind::warning);

        update();
    };
    autoplayButton.onMenu = [this] { scorecontrols::showVoicesMenu (session, *autoplayButton.getMenuTarget()); };
    addAndMakeVisible (autoplayButton);

    // 받아 적기: 악보에 더할 때는 지금 곡의 자리부터 (곡 없는 악보는 처음부터). ▾는 카운트인 · 덮어쓰기.
    recordButton.setText (ko ("받아 적기"));
    recordButton.setKind (ui::ButtonKind::record);    // 받아 적는 중(켜짐)이면 빨간 [마치기]
    recordButton.setMenuText ({}, {});
    recordButton.onClick = [this]
    {
        const auto from = session.isTrackOfScore() ? session.getScoreTick() : 0.0;

        if (! session.isScoreRecording())
        {
            const auto* score = session.getScores().getCurrent();
            recordFromBar = score != nullptr ? juce::jmax (0, score->barOfTick (static_cast<std::int64_t> (juce::jmax (0.0, from)))) + 1 : -1;
            startedHere = true;
        }

        scorecontrols::toggleRecording (session, from);

        // 시작하지 못했으면 이 보면대의 시작 마디를 남기지 않는다 (다음에 악보 화면에서 시작한 것에 붙지 않게).
        if (! session.isScoreRecording())
        {
            startedHere = false;
            recordFromBar = -1;
        }

        update();
    };
    recordButton.onMenu = [this] { showRecordMenu(); };
    addAndMakeVisible (recordButton);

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

void ScoreStand::showRecordMenu()
{
    const auto countIn = static_cast<bool> (session.getSetting ("countIn", true));
    const auto replace = static_cast<bool> (session.getSetting ("recordReplace", false));

    juce::PopupMenu menu;
    menu.addSectionHeader (ko ("받아 적기"));
    menu.addItem (ko ("카운트인 (한 마디 세고 시작)"), true, countIn, [this, countIn] { session.setSetting ("countIn", ! countIn); });
    menu.addItem (ko ("덮어쓰기 (친 악기의 음표를 바꿈)"), true, replace, [this, replace] { session.setSetting ("recordReplace", ! replace); });
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (recordButton.getMenuTarget()));
}

juce::String ScoreStand::targetText (bool& tag) const
{
    // 받아 적는 곳. 악보 화면과 함께 쓰는 글이 ScoreControls에 생기면 그것으로 바꾼다.
    using Kind = Session::ScoreRecording;

    const auto recording = session.isScoreRecording();
    const auto kind = recording ? session.getScoreRecordingKind() : session.getScoreRecordingTarget();
    const auto replace = static_cast<bool> (session.getSetting ("recordReplace", false));
    tag = false;

    switch (kind)
    {
        case Kind::overdub:
        {
            auto text = ko ("이 악보에 더하기");
            auto bar = -1;

            if (recording)
                bar = recordFromBar;
            else if (const auto* score = session.getScores().getCurrent())
                bar = juce::jmax (0, score->barOfTick (static_cast<std::int64_t> (juce::jmax (0.0, session.isTrackOfScore() ? session.getScoreTick() : 0.0)))) + 1;

            if (bar > 0)
                text << ko (" · ") << juce::String (bar) << ko ("마디부터");

            tag = replace;

            if (recording && ! replace)
                text << ko (" · 덮어쓰기 끔");

            return text;
        }

        case Kind::newForSong:  return ko ("새 악보");
        case Kind::freehand:    return ko ("곡 없는 새 악보") + (session.getEngine().isMetronomeOn() ? ko (" · 메트로놈 박에") : juce::String());
        case Kind::none:        break;
    }

    return {};
}

void ScoreStand::update()
{
    const auto* score = session.getScores().getCurrent();
    const auto hasSong = session.getTrackFile() != juce::File();
    eligible = score != nullptr && (session.isTrackOfScore() || ! score->hasSong());

    // 다른 화면(악보 화면)에서 시작한 받아 적기는 시작 마디를 모른다.
    if (const auto recording = session.isScoreRecording(); recording != recordingSeen)
    {
        recordingSeen = recording;

        if (recording && ! startedHere)
            recordFromBar = -1;

        startedHere = false;
    }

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

    auto tag = false;
    const auto newTarget = targetText (tag);
    const auto active = session.isScoreRecording();

    // 배치 편집 중(접어 둠)에는 악보 일을 시작하지 않는다. 받아 적는 중이면 [마치기]는 남긴다.
    // 나눔 버튼은 켜질 때 두 칸을 다 켜므로, 아래에서 ScoreControls가 본 버튼을 다시 맞추기 전에 정한다.
    autoplayButton.setEnabled (! folded);
    recordButton.setEnabled (! folded || active);

    // 버튼: ScoreControls가 글자 · 켜짐 · 설명을 맞춘다.
    auto& autoplayMain = autoplayButton.getMainButton();
    scorecontrols::updatePlayButton (autoplayMain, session);

    // 나눔 버튼의 아이콘과 ▾ 글은 바뀔 때만 (틱마다 다시 놓고 그리지 않게)
    if (const auto icon = session.isScoreAutoplaying() && ! active ? ui::Icon::stop : ui::Icon::play; ui::getButtonIcon (autoplayMain) != icon)
        autoplayButton.setIcon (icon);

    if (const auto voices = scorecontrols::voicesText (session.getAutoplayVoices()); voices != shownVoices)
    {
        shownVoices = voices;
        autoplayButton.setMenuText (ko ("악기"), voices);
    }

    autoplayButton.setTooltips (autoplayMain.isEnabled() || active ? ko ("드럼이 악보대로 칩니다")
                                    : (score == nullptr ? ko ("악보가 없음") : ko ("곡을 열거나 곡 없는 악보를 고르면 켜짐")),
                                ko ("자동연주가 대신 칠 악기"));

    auto& recordMain = recordButton.getMainButton();
    scorecontrols::updateRecordButton (recordMain, session);
    recordButton.setTooltips (recordMain.getTooltip(), ko ("받아 적기 설정"));

    // 자동연주를 쓸 수 없으면 대신 칠 악기도 고를 것이 없다.
    autoplayButton.getMenuTarget()->setEnabled (autoplayMain.isEnabled() || active);

    const auto rowsChanged = wanted != rowsShown;
    const auto textChanged = newTitle != title || newBar != barText || newTarget != target || quiet != titleQuiet || tag != replaceTag || active != targetActive;

    if (textChanged)
    {
        const auto widthChanged = newTitle != title || newBar.length() != barText.length() || newTarget != target || tag != replaceTag;
        title = newTitle;
        barText = newBar;
        target = newTarget;
        titleQuiet = quiet;
        replaceTag = tag;
        targetActive = active;

        if (widthChanged)
            layoutHeader();

        repaint (headerArea);
    }

    // 나눔 버튼의 글이 바뀌어 폭이 달라졌으면 다시 놓는다.
    if (autoplayButton.getWidth() != autoplayButton.getIdealWidth() || recordButton.getWidth() != recordButton.getIdealWidth())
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
    const auto tagWidth = replaceTag ? 6 + ui::textWidth (ui::font (ui::type::caption, true), ko ("덮어쓰기 켬")) + 16 : 0;
    auto targetWidth = target.isEmpty() ? 0 : 14 + 6 + ui::textWidth (captionFont, target) + tagWidth;

    // 왼쪽: [악보] | 제목 · 마디 n / 전체
    const auto chipWidth = scoreChip.getIdealWidth();
    const auto barWidth = barText.isEmpty() ? 0 : 10 + ui::textWidth (captionFont, ko ("마디")) + 4 + ui::textWidth (numberFont, barText) + 2;
    const auto subWidth = barText.isEmpty() && ! titleQuiet && title.isNotEmpty() && ! eligible ? 10 + ui::textWidth (captionFont, ko ("악보 없음")) : 0;
    const auto titleLimit = narrow ? 150 : 260;

    const auto rightWidth = [&] { return recordWidth + 8 + autoplayWidth + (targetWidth > 0 ? 14 + targetWidth : 0); };
    const auto leftFixed = chipWidth + 10 + 1 + 10 + barWidth + subWidth;

    // 자리가 모자라면 받아 적는 곳 글부터 뺀다 (버튼의 설명에도 있다). 그다음 제목을 줄인다.
    if (area.getWidth() - leftFixed - rightWidth() - 16 < 80)
        targetWidth = 0;

    const auto titleWidth = juce::jlimit (0, juce::jmin (titleLimit, ui::textWidth (titleFont, title) + 2),
                                          area.getWidth() - leftFixed - rightWidth() - 16);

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
    targetArea = targetWidth > 0 ? area.removeFromRight (targetWidth) : juce::Rectangle<int>();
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

    // 머리줄: 나눔선, 제목, 마디, 받아 적는 곳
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

    // 받아 적는 곳: 테두리 없는 글. 기다리는 동안은 흐리게, 받아 적는 동안은 밝게. 덮어쓰기가 켜졌을 때만 노란 꼬리표.
    if (! targetArea.isEmpty())
    {
        auto area = targetArea;
        const auto colour = targetActive ? t.quiet : t.faint;
        ui::icons::draw (g, ui::Icon::flag, area.removeFromLeft (14).toFloat().withSizeKeepingCentre (14.0f, 14.0f), colour);
        area.removeFromLeft (6);

        juce::Rectangle<int> tagArea;

        if (replaceTag)
            tagArea = area.removeFromRight (ui::textWidth (ui::font (ui::type::caption, true), ko ("덮어쓰기 켬")) + 16).withSizeKeepingCentre (
                          ui::textWidth (ui::font (ui::type::caption, true), ko ("덮어쓰기 켬")) + 16, 22);

        g.setColour (colour);
        g.setFont (captionFont);
        ui::drawTextLine (g, target, area.withTrimmedRight (replaceTag ? 6 : 0));

        if (! tagArea.isEmpty())
        {
            const auto box = tagArea.toFloat();
            g.setColour (t.spark.withAlpha (t.dark ? 0.10f : 0.18f));
            g.fillRoundedRectangle (box, 5.0f);
            g.setColour (t.spark.withAlpha (t.dark ? 0.45f : 0.9f));
            g.drawRoundedRectangle (box.reduced (0.5f), 5.0f, 1.0f);
            g.setColour (t.warning);
            g.setFont (ui::font (ui::type::caption, true));
            g.drawText (ko ("덮어쓰기 켬"), tagArea, juce::Justification::centred, false);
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
