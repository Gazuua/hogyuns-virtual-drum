#include "TrackPage.h"

#include "Shortcuts.h"
#include "StatusJobs.h"
#include "VideoOrientation.h"

namespace
{

constexpr float timingRangeMs = 60.0f;

} // namespace

//==============================================================================
void TimingView::setTiming (const hvd::MetronomeTiming& newTiming)
{
    if (newTiming.count == shownCount)
        return;

    timing = newTiming;
    shownCount = newTiming.count;
    repaint();
}

void TimingView::setEmptyText (const juce::String& text)
{
    if (text != emptyText)
    {
        emptyText = text;
        repaint();
    }
}

void TimingView::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();
    const auto bounds = getLocalBounds().toFloat();
    ui::fillWell (g, bounds, juce::jmin (6.0f, t.controlRadius));

    // 아직 친 것이 없으면 빈 그래프 대신 가운데에 할 일 한 줄 (그 아래에 화면이 [메트로놈 켜기]를 둘 수 있다)
    if (timing.count == 0)
    {
        auto area = getLocalBounds().withSizeKeepingCentre (getWidth(), 24 + 8 + ui::size::control);
        ui::icons::draw (g, ui::Icon::metronome, area.removeFromTop (24).toFloat().withSizeKeepingCentre (20.0f, 20.0f).translated (0.0f, -26.0f), t.faint);
        g.setColour (t.muted);
        g.setFont (ui::font (ui::type::body));
        g.drawText (emptyText, getLocalBounds().withSizeKeepingCentre (getWidth(), 24).translated (0, -10), juce::Justification::centred, true);
        return;
    }

    const auto centreX = bounds.getCentreX();
    const auto toX = [&bounds, centreX] (float ms)
    {
        return centreX + juce::jlimit (-1.0f, 1.0f, ms / timingRangeMs) * (bounds.getWidth() * 0.5f - 10.0f);
    };

    // "박에 맞음" 범위와 가운데 선
    constexpr auto onBeat = ui::timing::onBeatMs;
    g.setColour (t.good.withAlpha (0.14f));
    g.fillRect (juce::Rectangle<float> (toX (-onBeat), bounds.getY(), toX (onBeat) - toX (-onBeat), bounds.getHeight()));
    g.setColour (t.text.withAlpha (0.5f));
    g.fillRect (centreX - 0.5f, bounds.getY(), 1.0f, bounds.getHeight());

    g.setColour (t.textMuted);
    g.setFont (ui::font (ui::type::caption));
    g.drawText (ko ("빠름"), getLocalBounds().reduced (8, 2), juce::Justification::topLeft);
    g.drawText (ko ("늦음"), getLocalBounds().reduced (8, 2), juce::Justification::topRight);
    g.drawText (ko ("박에 맞음"), juce::Rectangle<float> (toX (-onBeat) + 6.0f, bounds.getY() + 2.0f, centreX - toX (-onBeat) - 8.0f, 14.0f),
                juce::Justification::centredLeft, true);

    // 최근 타격일수록 아래쪽에, 진하게 그린다.
    for (int age = timing.stored() - 1; age >= 0; --age)
    {
        const auto ms = timing.recent (age);
        const auto freshness = 1.0f - static_cast<float> (age) / static_cast<float> (hvd::MetronomeTiming::historySize);
        const auto y = bounds.getY() + 22.0f + (bounds.getHeight() - 34.0f) * freshness;

        g.setColour ((std::abs (ms) <= onBeat ? t.good : t.warning).withAlpha (0.25f + 0.75f * freshness));
        g.fillEllipse (toX (ms) - 4.0f, y - 4.0f, 8.0f, 8.0f);
    }
}

//==============================================================================
TrackPage::TrackPage (Session& sessionToUse)
    : session (sessionToUse)
{
    // 반주
    ui::setupLabel (*this, trackTitle, ko ("반주"), ui::Text::section);
    ui::setupLabel (*this, trackName, {});
    ui::setupLabel (*this, timeLabel, {}, ui::Text::hint);
    timeLabel.setJustificationType (juce::Justification::centredRight);

    // 곡이 없을 때: 반주 칸 전체가 끌어 놓는 자리
    ui::setupLabel (*this, dropLabel, ko ("음악 파일을 끌어 놓기"), ui::Text::hint);
    dropLabel.setJustificationType (juce::Justification::centred);

    ui::setupButton (*this, openButton, ko ("열기"), [this] { transport::chooseAndLoad (session, chooser, [this] { refresh(); }); });
    ui::setButtonIcon (openButton, ui::Icon::folder);
    ui::setButtonKind (openButton, ui::ButtonKind::primary);
    openButton.setTooltip (ko ("반주로 쓸 음악 파일 열기"));
    ui::setupButton (*this, playButton, {}, [this] { transport::togglePlay (session); refresh(); });
    ui::setupButton (*this, rewindButton, ko ("처음으로"), [this] { transport::rewind (session); });
    ui::setButtonIcon (rewindButton, ui::Icon::toStart);
    unloadButton.setTooltip (ko ("곡 빼기"));
    unloadButton.onClick = [this] { session.unloadTrack(); };
    addAndMakeVisible (unloadButton);

    // 드럼 빼기: 원곡 대신 드럼 뺀 반주로 튼다. 곡을 통째로 다시 읽으므로 잠깐 걸린다.
    ui::setupToggle (*this, drumlessToggle, ko ("드럼 빼기"), [this]
    {
        const ui::WaitCursor wait;
        session.setDrumless (drumlessToggle.getToggleState());
    });
    drumlessToggle.setTooltip (ko ("드럼 뺀 반주로 재생 · 처음 트는 곡은 반주를 만드는 동안 원곡"));

    bar.onSeek = [this] (double seconds) { session.getTrack().seek (seconds); };
    addAndMakeVisible (bar);

    // 반주 음량: 소리에는 바로, 설정 파일에는 마우스를 놓은 뒤에 적는다.
    ui::setupLabel (*this, gainCaption, ko ("반주 음량"), ui::Text::caption);
    ui::setupSlider (*this, gainSlider, 0.0, 1.5, 0.01, 0.7);
    gainSlider.textFromValueFunction = [] (double value) { return ko ("×") + juce::String (value, 2); };    // 배율은 ×0.70 꼴
    gainSlider.valueFromTextFunction = [] (const juce::String& text) { return text.retainCharacters ("0123456789.").getDoubleValue(); };
    gainSlider.updateText();
    gainSlider.onValueChange = [this] { session.setTrackGain (static_cast<float> (gainSlider.getValue())); };

    ui::setupLabel (*this, speedCaption, ko ("속도"), ui::Text::caption);
    ui::setupSlider (*this, speedSlider, 50.0, 150.0, 5.0, 100.0, "%", 0);
    speedSlider.setTooltip (ko ("음높이는 그대로"));
    speedSlider.onValueChange = [this] { session.getTrack().setSpeed (static_cast<float> (speedSlider.getValue() / 100.0)); };

    // 반복 구간은 재생기가 가진 값 하나만 쓴다 (연주 화면의 반주 줄, 연습 기록의 구간 연습이 함께 본다).
    ui::setupButton (*this, loopStartButton, ko ("구간 시작"), [this]
    {
        const auto& track = session.getTrack();
        const auto start = track.getPosition();
        setLoop (start, track.getLoopEnd() > start ? track.getLoopEnd() : track.getLength(), track.isLoopEnabled());
    });

    ui::setupButton (*this, loopEndButton, ko ("구간 끝"), [this]
    {
        const auto& track = session.getTrack();
        const auto end = track.getPosition();
        setLoop (end > track.getLoopStart() ? track.getLoopStart() : 0.0, end, true);
    });

    loopStartButton.setTooltip (ko ("지금 자리를 구간 시작으로"));
    loopEndButton.setTooltip (ko ("지금 자리를 구간 끝으로"));
    ui::setupToggle (*this, loopToggle, ko ("구간 반복"), [this]
    {
        const auto& track = session.getTrack();
        setLoop (track.getLoopStart(), track.getLoopEnd(), loopToggle.getToggleState());
    });
    ui::setupLabel (*this, loopLabel, {}, ui::Text::caption);

    // 속도 올리기: 구간을 돌 때마다 박자를 재어, 박에 맞음이 기준을 넘으면 올림 폭만큼 올린다.
    ui::setupToggle (*this, trainToggle, ko ("속도 올리기"), [this]
    {
        auto& trainer = session.getLoopTrainer();

        if (trainToggle.getToggleState())
            trainToggle.setToggleState (trainer.start (session.getSongFile()), juce::dontSendNotification);
        else
            trainer.stop();

        updateLoop();
    });
    trainToggle.setTooltip (ko ("구간을 한 바퀴 돌 때마다 박자를 재어 속도 올리기"));
    ui::setupLabel (*this, trainLabel, {}, ui::Text::caption);

    // 속도 올리기 설정. 끌어서 바꾸고 두 번 눌러 적는다. 켜 둔 동안 바꿔도 되고, 시작은 다음에 켤 때부터.
    // 넷 다 퍼센트라 이름으로 가른다: 시작 70% → 목표 100%, 단계 5%, 통과 80% (박에 맞음).
    const char* const captions[] = { "시작", "목표", "단계", "통과" };
    const char* const tips[] = { "켤 때 속도", "마지막 속도", "한 번에 올리는 폭", "한 바퀴의 박에 맞음이 이 이상이면 올림" };
    ui::NumberField* const fields[] = { &trainStart, &trainTarget, &trainStep, &trainPass };
    const auto settings = session.getLoopTrainer().getSettings();
    const int values[] = { settings.startPercent, settings.targetPercent, settings.stepPercent, settings.passPercent };

    for (std::size_t i = 0; i < trainCaptions.size(); ++i)
    {
        ui::setupLabel (*this, trainCaptions[i], ko (captions[i]), ui::Text::caption);
        trainCaptions[i].setTooltip (ko (tips[i]));
        ui::setTextStyle (*fields[i], ui::Text::body);
        fields[i]->setValue (values[i]);
        fields[i]->setTooltip (ko (tips[i]) + ko (" · 끌기, 두 번 눌러 적기"));
        fields[i]->onValueChange = [this, field = fields[i]] (int) { trainerSettingChanged (*field); };
        addAndMakeVisible (*fields[i]);
    }

    // 녹음 · 녹화: 녹음은 소리(WAV), 녹화는 드럼 그림과 소리(MP4)
    ui::setupLabel (*this, recordTitle, ko ("녹음 · 녹화"), ui::Text::section);
    ui::setupButton (*this, recordButton, {}, [this] { toggleRecording(); });
    recordButton.setTooltip (ko ("드럼 소리를 WAV로 저장 · 메트로놈은 빠짐"));
    videoButton.onClick = [this] { toggleVideo(); };
    videoButton.onMenu = [this] { videoorientation::showMenu (session, *videoButton.getMenuTarget(), [this] { refresh(); }); };
    videoButton.setTooltips (ko ("지금부터 친 것을 MP4로 · 이미 친 연주는 연습 기록에서"), videoorientation::menuTooltip());
    addAndMakeVisible (videoButton);
    ui::setupButton (*this, recordFolderButton, ko ("폴더 열기"), [this]
    {
        session.getRecordingsFolder().createDirectory();
        session.getRecordingsFolder().revealToUser();
    });
    ui::setButtonIcon (recordFolderButton, ui::Icon::folder);
    recordFolderButton.setTooltip (ko ("저장 폴더 열기"));

    ui::setupToggle (*this, recordTrackToggle, ko ("반주 포함"), [this] { session.setSetting ("recordTrack", recordTrackToggle.getToggleState()); },
                     static_cast<bool> (session.getSetting ("recordTrack", true)));
    ui::setupLabel (*this, recordLabel, {}, ui::Text::caption);

    // MIDI 기록: 친 것을 기록해 다시 듣거나 MIDI 파일로 내보낸다.
    ui::setupLabel (*this, takeTitle, ko ("MIDI 기록"), ui::Text::section);
    takeTitle.setTooltip (ko ("친 것을 기록해 다시 듣거나 MIDI 파일로 내보내기"));
    ui::setupButton (*this, takeRecordButton, {}, [this]
    {
        if (session.isTakeRecording())
            session.stopTake();
        else
            session.startTake();
    });

    ui::setupButton (*this, takePlayButton, {}, [this]
    {
        if (session.isTakePlaying())
            session.stopTakePlayback();
        else
            session.playTake();
    });

    ui::setupButton (*this, takeExportButton, ko ("내보내기"), [this] { exportMidi(); });
    ui::setupButton (*this, takeImportButton, ko ("가져오기"), [this] { importMidi(); });
    takeExportButton.setTooltip (ko ("기록을 MIDI 파일로"));
    takeImportButton.setTooltip (ko ("MIDI 파일을 기록으로"));
    ui::setupLabel (*this, takeLabel, {}, ui::Text::caption);

    // 박자 연습
    ui::setupLabel (*this, timingTitle, ko ("박자 연습"), ui::Text::section);
    ui::setupLabel (*this, timingLabel, {}, ui::Text::caption);
    timingLabel.setTooltip (ko ("메트로놈의 16분음표 자리에서 벗어난 정도 · 박에 맞음은 ") + ui::plusMinus()
                            + ui::formatMs (ui::timing::onBeatMs) + ko (" 안"));
    ui::setupButton (*this, timingResetButton, ko ("다시 재기"), [this] { session.resetTiming(); });
    ui::setButtonIcon (timingResetButton, ui::Icon::refresh);
    timingResetButton.setTooltip (ko ("지금까지 잰 것 지우기"));
    addAndMakeVisible (timingView);

    // 아직 친 것이 없고 메트로놈이 꺼져 있으면 그 자리에서 켠다 (윗줄 [메트로놈]과 같다).
    ui::setupButton (*this, metronomeButton, ko ("메트로놈 켜기"), [this] { session.getEngine().setMetronomeOn (true); updateEmptyParts(); });
    ui::setButtonIcon (metronomeButton, ui::Icon::metronome);
    metronomeButton.setTooltip (shortcuts::withKey (ko ("메트로놈 켜기"), shortcuts::keymapKeyOf (session.getMapping().get(), hvd::KeyAction::Type::metronome)));

    // MIDI 기록은 늘 남는 연주 로그(연습 기록)와 겹쳐 잘 쓰지 않는다: 기본은 접어 둔다.
    midiFoldButton.onClick = [this] { setMidiShown (! isMidiShown()); };
    addAndMakeVisible (midiFoldButton);

    // 버튼 종류: 재생이 주요, 녹음 계열은 불씨 점(켜지면 녹음 중 모양), 폴더 열기 · 다시 재기는 조용한 버튼
    ui::setButtonKind (playButton, ui::ButtonKind::primary);
    ui::setButtonKind (recordButton, ui::ButtonKind::record);
    videoButton.setKind (ui::ButtonKind::record);
    ui::setButtonKind (takeRecordButton, ui::ButtonKind::record);
    ui::setButtonKind (recordFolderButton, ui::ButtonKind::quiet);
    ui::setButtonKind (timingResetButton, ui::ButtonKind::quiet);

    session.addChangeListener (this);
    refresh();
}

TrackPage::~TrackPage()
{
    session.removeChangeListener (this);
}

void TrackPage::paint (juce::Graphics& g)
{
    for (const auto& section : sections)
        ui::fillPanel (g, section);

    // 곡이 없을 때의 끌어 놓는 자리 (끌고 들어오면 밝은 테두리)
    if (! hasTrack && ! dropZone.isEmpty())
    {
        const auto& t = ui::theme();
        const auto zone = dropZone.toFloat().reduced (0.5f);
        juce::Path outline;
        outline.addRoundedRectangle (zone, t.controlRadius + 2.0f);

        const float dashes[] = { 6.0f, 4.0f };
        juce::Path dashed;
        juce::PathStrokeType (1.5f).createDashedStroke (dashed, outline, dashes, 2);

        if (dragOver)
        {
            g.setColour (t.hover);
            g.fillPath (outline);
        }

        g.setColour (dragOver ? t.on : t.lineStrong);
        g.fillPath (dashed);
    }
}

void TrackPage::resized()
{
    auto area = getLocalBounds();

    //==============================================================================
    // 반주 (위쪽 전체 폭). 진행 막대는 파형이 읽히게 높이 둔다.
    constexpr int barHeight = 64;
    sections[0] = area.removeFromTop (hasTrack ? 206 + barHeight : 168);    // 곡이 없으면 끌어 놓는 자리만
    auto track = sections[0].reduced (ui::space::large, ui::space::medium);

    auto row = track.removeFromTop (ui::space::control);
    trackTitle.setBounds (row.removeFromLeft (ui::textWidth (trackTitle) + ui::space::small));
    row.removeFromLeft (ui::space::small);

    if (! hasTrack)
    {
        // 곡이 없으면 끌어 놓는 칸 하나: 가운데에 안내와 [열기]
        track.removeFromTop (ui::space::small);
        dropZone = track;
        auto centre = dropZone.withSizeKeepingCentre (dropZone.getWidth(), 24 + ui::space::small + ui::space::control);
        dropLabel.setBounds (centre.removeFromTop (24));
        centre.removeFromTop (ui::space::small);
        openButton.setBounds (centre.withSizeKeepingCentre (ui::idealButtonWidth (openButton), ui::space::control));
    }
    else
    {
        // [열기]  곡 이름 [×]  [드럼 빼기]  ……  0:20 / 1:00
        dropZone = {};
        openButton.setBounds (row.removeFromLeft (ui::idealButtonWidth (openButton)));
        row.removeFromLeft (ui::space::medium);
        timeLabel.setBounds (row.removeFromRight (120));
        row.removeFromRight (ui::space::small);
        drumlessToggle.setBounds (row.removeFromRight (ui::idealButtonWidth (drumlessToggle) + 4));
        row.removeFromRight (ui::space::large);
        const auto nameWidth = juce::jmin (row.getWidth() - ui::space::control - ui::space::tight, ui::textWidth (trackName));
        trackName.setBounds (row.removeFromLeft (juce::jmax (0, nameWidth)));
        row.removeFromLeft (ui::space::tight);
        unloadButton.setBounds (row.removeFromLeft (ui::space::control));

        track.removeFromTop (ui::space::medium);
        row = track.removeFromTop (barHeight);
        const auto playWidth = juce::jmax (92, ui::idealButtonWidth (playButton));
        playButton.setBounds (row.removeFromLeft (playWidth).withSizeKeepingCentre (playWidth, 30));
        row.removeFromLeft (ui::space::small);
        const auto rewindWidth = ui::idealButtonWidth (rewindButton);
        rewindButton.setBounds (row.removeFromLeft (rewindWidth).withSizeKeepingCentre (rewindWidth, 30));
        row.removeFromLeft (ui::space::medium);
        bar.setBounds (row);

        track.removeFromTop (ui::space::medium);
        row = track.removeFromTop (46);
        auto half = row.removeFromLeft (row.getWidth() / 2).withTrimmedRight (ui::space::medium);
        gainCaption.setBounds (half.removeFromTop (18));
        gainSlider.setBounds (half.removeFromTop (26));
        half = row.withTrimmedLeft (ui::space::medium);
        speedCaption.setBounds (half.removeFromTop (18));
        speedSlider.setBounds (half.removeFromTop (26));

        track.removeFromTop (ui::space::medium);
        row = track.removeFromTop (ui::space::control);
        loopStartButton.setBounds (row.removeFromLeft (ui::idealButtonWidth (loopStartButton)));
        row.removeFromLeft (ui::space::tight);
        loopEndButton.setBounds (row.removeFromLeft (ui::idealButtonWidth (loopEndButton)));
        row.removeFromLeft (ui::space::large);
        loopToggle.setBounds (row.removeFromLeft (ui::idealButtonWidth (loopToggle) + 4));
        row.removeFromLeft (ui::space::small);
        loopLabel.setBounds (row);

        // 속도 올리기: [켜기] 시작 [70%] 목표 [100%] 단계 [5%] 통과 [80%]  지난 바퀴 결과
        track.removeFromTop (ui::space::medium);
        row = track.removeFromTop (ui::space::control);
        trainToggle.setBounds (row.removeFromLeft (ui::idealButtonWidth (trainToggle) + 4));
        row.removeFromLeft (ui::space::large);

        ui::NumberField* const fields[] = { &trainStart, &trainTarget, &trainStep, &trainPass };

        for (std::size_t i = 0; i < trainCaptions.size(); ++i)
        {
            trainCaptions[i].setBounds (row.removeFromLeft (ui::textWidth (trainCaptions[i]) + trainCaptions[i].getBorderSize().getLeftAndRight()));
            fields[i]->setBounds (row.removeFromLeft (60));
            row.removeFromLeft (ui::space::large);
        }

        trainLabel.setBounds (row);
    }

    //==============================================================================
    // 아래: 높이가 넉넉하면 [녹음 · 녹화] [MIDI 기록]을 한 줄에 두고 박자 연습을 그 아래 전체 폭으로,
    // 아니면 왼쪽에 둘을 쌓고 오른쪽에 박자 연습. (빈 칸이 크게 남지 않게)
    // MIDI 기록을 접으면 머리만 남는다: 한 줄일 때는 좁은 칸, 쌓을 때는 낮은 칸.
    const auto midiShown = isMidiShown();
    midiShownLaidOut = midiShown;
    area.removeFromTop (ui::space::medium);
    constexpr int cardHeight = 120;
    constexpr int foldedHeight = 26 + 2 * ui::space::medium;
    const auto foldedWidth = ui::textWidth (takeTitle) + ui::space::small + ui::space::control + 2 * ui::space::large;
    const auto inRow = area.getHeight() - cardHeight - ui::space::medium >= 220;
    auto left = inRow ? area.removeFromTop (cardHeight) : area.removeFromLeft (area.getWidth() / 2 - ui::space::medium / 2);
    auto midiCard = inRow ? left.removeFromRight (midiShown ? left.getWidth() / 2 - ui::space::medium / 2 : foldedWidth) : juce::Rectangle<int>();

    if (inRow)
    {
        left.removeFromRight (ui::space::medium);
        area.removeFromTop (ui::space::medium);
    }
    else
    {
        area.removeFromLeft (ui::space::medium);
    }

    // 녹음 · 녹화
    sections[1] = left.removeFromTop (cardHeight);
    auto record = sections[1].reduced (ui::space::large, ui::space::medium);
    row = record.removeFromTop (26);
    recordFolderButton.setBounds (row.removeFromRight (ui::idealButtonWidth (recordFolderButton)).withSizeKeepingCentre (ui::idealButtonWidth (recordFolderButton), 26));
    recordTitle.setBounds (row);
    record.removeFromTop (ui::space::small);

    // [● 녹음] [반주 포함]   [● 녹화 | 가로 ▾]
    row = record.removeFromTop (ui::space::control);
    recordButton.setBounds (row.removeFromLeft (juce::jmax (84, ui::idealButtonWidth (recordButton))));
    row.removeFromLeft (ui::space::small);
    recordTrackToggle.setBounds (row.removeFromLeft (ui::idealButtonWidth (recordTrackToggle) + 4));
    row.removeFromLeft (ui::space::xlarge);
    videoButton.setBounds (row.removeFromLeft (juce::jmin (row.getWidth(), videoButton.getIdealWidth())));
    record.removeFromTop (ui::space::small);
    recordLabel.setBounds (record.removeFromTop (22));

    // MIDI 기록 (접으면 머리 줄만: 제목과 [▾]. 한 줄일 때도 머리 줄 높이의 칸이라 빈 세로 칸이 남지 않는다)
    left.removeFromTop (ui::space::medium);
    sections[2] = inRow ? (midiShown ? midiCard : midiCard.withHeight (foldedHeight)) : (midiShown ? left : left.removeFromTop (foldedHeight));
    auto take = sections[2].reduced (ui::space::large, ui::space::medium);
    row = take.removeFromTop (26);
    midiFoldButton.setBounds (row.removeFromRight (ui::space::control).withSizeKeepingCentre (ui::space::control, 26));
    takeTitle.setBounds (row);
    take.removeFromTop (ui::space::small);
    row = take.removeFromTop (ui::space::control);
    takeRecordButton.setBounds (row.removeFromLeft (juce::jmax (84, ui::idealButtonWidth (takeRecordButton))));
    row.removeFromLeft (ui::space::small);
    takePlayButton.setBounds (row.removeFromLeft (juce::jmax (96, ui::idealButtonWidth (takePlayButton))));
    row.removeFromLeft (ui::space::large);
    takeExportButton.setBounds (row.removeFromLeft (ui::idealButtonWidth (takeExportButton)));
    row.removeFromLeft (ui::space::tight);
    takeImportButton.setBounds (row.removeFromLeft (ui::idealButtonWidth (takeImportButton)));
    take.removeFromTop (ui::space::small);
    takeLabel.setBounds (take.removeFromTop (22));

    // 박자 연습
    sections[3] = area;
    auto timing = sections[3].reduced (ui::space::large, ui::space::medium);
    row = timing.removeFromTop (26);
    timingResetButton.setBounds (row.removeFromRight (ui::idealButtonWidth (timingResetButton)));
    timingTitle.setBounds (row);
    timing.removeFromTop (ui::space::tight);
    timingLabel.setBounds (timing.removeFromTop (22));
    timing.removeFromTop (ui::space::small);
    timingView.setBounds (timing);

    // 빈 그래프의 안내 글 아래에 [메트로놈 켜기]
    const auto metronomeWidth = ui::idealButtonWidth (metronomeButton);
    metronomeButton.setBounds (timing.withSizeKeepingCentre (metronomeWidth, ui::space::control).translated (0, 26));

    repaint();
}

//==============================================================================
void TrackPage::refresh()
{
    auto& track = session.getTrack();
    const auto nowHasTrack = transport::hasTrack (session);

    // 곡이 없으면 반주 칸에는 끌어 놓는 자리와 [열기]만 둔다.
    for (auto* component : std::initializer_list<juce::Component*> { &trackName, &timeLabel, &playButton, &rewindButton, &unloadButton, &drumlessToggle, &bar,
                                                                      &gainCaption, &gainSlider, &speedCaption, &speedSlider,
                                                                      &loopStartButton, &loopEndButton, &loopToggle, &loopLabel, &trainToggle, &trainLabel,
                                                                      &trainCaptions[0], &trainCaptions[1], &trainCaptions[2], &trainCaptions[3],
                                                                      &trainStart, &trainTarget, &trainStep, &trainPass })
        component->setVisible (nowHasTrack);

    dropLabel.setVisible (! nowHasTrack);

    if (nowHasTrack != hasTrack)
    {
        hasTrack = nowHasTrack;
        ui::setButtonKind (openButton, hasTrack ? ui::ButtonKind::secondary : ui::ButtonKind::primary);    // 곡이 없으면 첫 동작
        resized();
    }

    updateTrackName();
    drumlessToggle.setToggleState (session.wantsDrumless() || session.isTrackDrumless(), juce::dontSendNotification);
    playButton.setButtonText (transport::playText (session));
    ui::setButtonIcon (playButton, track.isPlaying() ? ui::Icon::pause : ui::Icon::play);

    // 단축키를 툴팁에 (F3 · Home 등. 드럼 키로 쓰는 키는 빠진다)
    const auto mapping = session.getMapping();
    playButton.setTooltip (shortcuts::tooltip (track.isPlaying() ? ko ("멈춤") : ko ("재생"), shortcuts::Action::playPause, mapping.get()));
    rewindButton.setTooltip (shortcuts::tooltip (track.isLoopEnabled() ? ko ("구간 처음으로") : ko ("처음으로"), shortcuts::Action::toStart, mapping.get()));
    updateLoop();

    if (! gainSlider.isMouseButtonDown())
        gainSlider.setValue (track.getGain(), juce::dontSendNotification);

    speedSlider.setValue (juce::roundToInt (track.getSpeed() * 100.0f), juce::dontSendNotification);

    const auto recording = session.getAudio().isRecording();
    recordButton.setButtonText (recording ? ko ("정지") : ko ("녹음"));
    recordButton.setToggleState (recording, juce::dontSendNotification);    // 녹음 중이면 빨간 바탕
    recordTrackToggle.setEnabled (! recording);

    // 녹화: 누르는 동안 "정지", 영상을 만드는 동안 "취소". [취소]는 녹음 모양(불씨 점)이 아니라 보조 버튼으로
    const auto marking = session.isVideoMarking();
    const auto cancelling = ! marking && session.isMakingVideo();
    videoButton.setText (marking ? ko ("정지") : cancelling ? ko ("취소") : ko ("녹화"));
    videoButton.setKind (cancelling ? ui::ButtonKind::secondary : ui::ButtonKind::record);
    videoButton.getMainButton().setToggleState (marking, juce::dontSendNotification);
    showVideoChoice();

    const auto takeRecording = session.isTakeRecording();
    const auto takePlaying = session.isTakePlaying();
    takeRecordButton.setButtonText (takeRecording ? ko ("정지") : ko ("기록"));
    takeRecordButton.setToggleState (takeRecording, juce::dontSendNotification);
    takePlayButton.setButtonText (takePlaying ? ko ("멈춤") : ko ("다시 듣기"));    // 재생은 멈춤, 녹음 · 기록은 정지
    takePlayButton.setEnabled (session.hasTake() || takeRecording);
    takeExportButton.setEnabled (session.hasTake());
    updateEmptyParts();
}

bool TrackPage::isMidiShown() const
{
    return static_cast<bool> (session.getSetting ("trackMidi", false)) || session.isTakeRecording() || session.isTakePlaying();
}

void TrackPage::setMidiShown (bool shouldShow)
{
    session.setSetting ("trackMidi", shouldShow);
    updateEmptyParts();
}

bool TrackPage::canStopJob (statusjobs::Job job) const
{
    // 녹음 · 녹화 · 기록 · 다시 듣기의 [정지]와 영상의 [취소]는 이 화면에 늘 있다.
    const auto shown = [] (const juce::Component& component) { return component.isVisible() && component.isEnabled(); };

    switch (job)
    {
        case statusjobs::Job::wavRecording:     return shown (recordButton);
        case statusjobs::Job::takeRecording:    return shown (takeRecordButton);
        case statusjobs::Job::takePlayback:     return shown (takePlayButton);
        case statusjobs::Job::videoMarking:
        case statusjobs::Job::makingVideo:      return shown (videoButton);
        default:                                return false;
    }
}

void TrackPage::updateTrackName()
{
    // 드럼 뺀 반주는 파일 이름이 16진수라 원곡의 이름을 보인다. 드럼 빼기가 아직 안 됐으면 그 까닭을 뒤에 적는다.
    const auto song = session.getSongFile();
    auto text = song.getFileName();

    if (const auto progress = session.getBackings().getProgress(); progress.running && progress.song == song)
    {
        text << ui::separator() << ko ("드럼 빼는 중");

        if (progress.fraction > 0.0f)
            text << " " << ui::formatPercent (progress.fraction * 100.0f);
    }
    else if (const auto problem = session.getDrumlessProblem(); problem.isNotEmpty())
    {
        text << ui::separator() << problem;
    }

    if (trackName.getText() != text)
    {
        trackName.setText (text, juce::dontSendNotification);
        resized();    // 이름 뒤의 [×]가 글 끝을 따라간다
    }
}

void TrackPage::setLoop (double start, double end, bool enabled)
{
    session.getTrack().setLoop (start, end, enabled);
    updateLoop();
}

void TrackPage::trainerSettingChanged (ui::NumberField& changed)
{
    // 끝은 시작보다 작지 않게: 바꾼 쪽에 맞춰 다른 쪽을 민다.
    if (trainTarget.getValue() < trainStart.getValue())
        (&changed == &trainStart ? trainTarget : trainStart).setValue (changed.getValue());

    LoopTrainer::Settings settings;
    settings.startPercent = trainStart.getValue();
    settings.targetPercent = trainTarget.getValue();
    settings.stepPercent = trainStep.getValue();
    settings.passPercent = trainPass.getValue();

    session.getLoopTrainer().setSettings (settings);
    session.markSettingEdited ("speedTrainer", settings.toVar());    // 마우스를 놓은 뒤에 저장한다
    updateLoop();
}

void TrackPage::updateLoop()
{
    const auto& track = session.getTrack();
    const auto hasRange = track.getLoopEnd() > track.getLoopStart();
    loopToggle.setEnabled (hasRange);
    loopToggle.setToggleState (track.isLoopEnabled(), juce::dontSendNotification);
    loopLabel.setText (hasRange ? ui::formatTime (track.getLoopStart()) + " ~ " + ui::formatTime (track.getLoopEnd()) : ko ("구간 없음"),
                       juce::dontSendNotification);

    // 속도 올리기는 구간이 있어야 켠다. 구간을 끄거나 곡을 바꾸면 저절로 꺼진다.
    const auto& trainer = session.getLoopTrainer();
    trainToggle.setEnabled (hasRange);
    trainToggle.setToggleState (trainer.isOn(), juce::dontSendNotification);
    trainLabel.setText (trainer.getStatusText(), juce::dontSendNotification);

    if (! speedSlider.isMouseButtonDown())
        speedSlider.setValue (juce::roundToInt (track.getSpeed() * 100.0f), juce::dontSendNotification);
}

bool TrackPage::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && ui::isAudioFile (juce::File (files[0]));
}

void TrackPage::fileDragEnter (const juce::StringArray&, int, int)
{
    dragOver = true;
    repaint();
}

void TrackPage::fileDragExit (const juce::StringArray&)
{
    dragOver = false;
    repaint();
}

void TrackPage::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    repaint();

    if (isInterestedInFileDrag (files) && transport::load (session, juce::File (files[0])))
        refresh();
}

void TrackPage::showVideoChoice()
{
    shownPortrait = videoorientation::isPortrait (session);

    if (const auto text = videoorientation::menuText (session); text != videoButton.getMenuValue())
    {
        videoButton.setMenuText ({}, text);

        if (getWidth() > 0)
            resized();    // 글이 길어지면 칸도 넓어진다
    }
}

void TrackPage::setVideoPortrait (bool portrait)
{
    videoorientation::setPortrait (session, portrait);
    refresh();
}

bool TrackPage::showsVideoPortrait() const
{
    return shownPortrait;
}

void TrackPage::toggleRecording()
{
    if (session.getAudio().isRecording())
    {
        session.stopRecording();
        return;
    }

    if (const auto error = session.startRecording (recordTrackToggle.getToggleState()); error.isNotEmpty())
        ui::showMessage (ko ("녹음을 시작하지 못했습니다"), error, ui::NoticeKind::warning);
}

void TrackPage::toggleVideo()
{
    if (session.isMakingVideo())
    {
        session.cancelVideo();
        return;
    }

    const auto error = session.isVideoMarking() ? session.endVideoMark() : session.beginVideoMark();

    if (error.isNotEmpty())
        ui::showMessage (ko ("녹화하지 못했습니다"), error, ui::NoticeKind::warning);
}

void TrackPage::exportMidi()
{
    const auto suggested = session.getRecordingsFolder().getChildFile ("take-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".mid");
    session.getRecordingsFolder().createDirectory();

    ui::chooseFile (chooser, ko ("기록을 MIDI 파일로 내보내기"), suggested, "*.mid",
                    juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                        | juce::FileBrowserComponent::warnAboutOverwriting,
                    [this] (const juce::File& file)
                    {
                        if (const auto error = session.exportTakeAsMidi (file.withFileExtension ("mid")); error.isNotEmpty())
                            ui::showMessage (ko ("MIDI로 내보내지 못했습니다"), error, ui::NoticeKind::warning);
                    });
}

void TrackPage::importMidi()
{
    ui::chooseFile (chooser, ko ("가져올 MIDI 파일 고르기"), session.getRecordingsFolder(), "*.mid;*.midi",
                    juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [this] (const juce::File& file)
                    {
                        auto imported = false;

                        if (const auto message = session.importTakeFromMidi (file, &imported); message.isNotEmpty())
                            ui::showMessage (imported ? ko ("MIDI를 가져왔습니다") : ko ("MIDI를 가져오지 못했습니다"), message,
                                             imported ? ui::NoticeKind::done : ui::NoticeKind::warning);
                    });
}

void TrackPage::tick()
{
    // 곡의 길이는 오디오 스레드가 곡을 받은 뒤에 정해진다. 열자마자 부른 refresh가 놓쳤으면 여기서 맞춘다.
    if (transport::hasTrack (session) != hasTrack)
        refresh();

    auto& track = session.getTrack();
    bar.update (session);

    // 영상 방향과 2D · 3D는 연습 기록 · 악보 화면에도 있다. 거기서 바꾼 것을 화면에 들어오자마자 따라간다.
    showVideoChoice();

    if (++tickCount % 6 != 0)
        return;

    // 곡 위치는 화면마다 같은 꼴 "0:20 / 1:00" (0.1초는 구간 글에만)
    timeLabel.setText (track.getLength() > 0.0 ? ui::formatMinutes (track.getPosition()) + " / " + ui::formatMinutes (track.getLength())
                                               : juce::String(),
                       juce::dontSendNotification);

    // 곡이 끝나 저절로 멈췄을 때 버튼 글자를 맞춘다. 다른 화면이 구간을 바꿀 수도 있다.
    if (const auto playText = transport::playText (session); playButton.getButtonText() != playText)
    {
        playButton.setButtonText (playText);
        ui::setButtonIcon (playButton, track.isPlaying() ? ui::Icon::pause : ui::Icon::play);
    }

    updateLoop();
    updateTrackName();    // 드럼 빼는 중이면 진행이 바뀐다

    // 녹음: 파일 이름만 적고, 전체 경로는 툴팁으로
    auto& audio = session.getAudio();

    if (session.isVideoMarking())
    {
        recordLabel.setText (ko ("녹화 중 ") + ui::formatMinutes (session.getVideoMarkSeconds()), juce::dontSendNotification);
        recordLabel.setTooltip ({});
    }
    else if (session.isMakingVideo())
    {
        recordLabel.setText (ko ("영상 만드는 중 ") + ui::formatPercent (session.getVideoProgress() * 100.0), juce::dontSendNotification);
        recordLabel.setTooltip ({});
    }
    else if (session.getVideoMessage().isNotEmpty() && ! audio.isRecording())
    {
        recordLabel.setText (session.getVideoMessage(), juce::dontSendNotification);
        recordLabel.setTooltip (session.didVideoFail() ? session.getVideoMessage() : session.getVideoFile().getFullPathName());
    }
    else if (audio.isRecording())
    {
        recordLabel.setText (ko ("녹음 중 ") + ui::formatMinutes (audio.getRecordedSeconds()) + ui::separator() + audio.getRecordingFile().getFileName(),
                             juce::dontSendNotification);
        recordLabel.setTooltip (audio.getRecordingFile().getFullPathName());
    }
    else if (audio.getRecordingFile() != juce::File())
    {
        recordLabel.setText (ko ("저장: ") + audio.getRecordingFile().getFileName(), juce::dontSendNotification);
        recordLabel.setTooltip (audio.getRecordingFile().getFullPathName());
    }
    else
    {
        recordLabel.setText ({}, juce::dontSendNotification);
    }

    juce::String takeText;

    if (session.isTakeRecording())
        takeText << ko ("기록 중") << ui::separator() << session.getTakeHitCount() << ko ("타");
    else if (session.isTakePlaying())
        takeText << ko ("다시 듣는 중 ") << ui::formatMinutes (session.getTakePlaybackSeconds()) << " / " << ui::formatMinutes (session.getTakeLength());
    else if (session.hasTake())
        takeText << session.getTakeHitCount() << ko ("타") << ui::separator() << ui::formatMinutes (session.getTakeLength());

    takeLabel.setText (takeText, juce::dontSendNotification);

    const auto& timing = session.getTiming();
    timingView.setTiming (timing);

    juce::String timingText;

    // 아직 친 것이 없으면 그래프 자리에 안내가 있다 (TimingView::setEmptyText).
    if (timing.count > 0)
    {
        // 최근 타격 가운데 박에 맞은 비율 (연습 기록의 "박에 맞음"과 같은 기준)
        const auto used = timing.stored();
        auto within = 0;

        for (int age = 0; age < used; ++age)
            within += std::abs (timing.recent (age)) <= ui::timing::onBeatMs ? 1 : 0;

        timingText << ko ("마지막 ") << ui::formatSignedMs (timing.lastMs)
                   << ui::separator() << ko ("평균 오차 ") << ui::formatMs (timing.averageAbsMs)
                   << ui::separator() << ko ("박에 맞음 ") << ui::formatPercent (100.0 * within / used);
    }

    timingLabel.setText (timingText, juce::dontSendNotification);
    updateEmptyParts();
}

void TrackPage::updateEmptyParts()
{
    // 아직 친 것이 없으면 그래프 대신 안내, 메트로놈이 꺼져 있으면 [메트로놈 켜기]
    const auto metronomeOn = session.getEngine().isMetronomeOn();
    timingView.setEmptyText (metronomeOn ? ko ("메트로놈에 맞춰 치면 박자가 쌓입니다") : ko ("메트로놈을 켜고 치면 박자가 쌓입니다"));
    metronomeButton.setVisible (timingView.isEmpty() && ! metronomeOn);

    // MIDI 기록 칸: 접으면 머리만 남는다.
    const auto midiShown = isMidiShown();

    for (auto* component : std::initializer_list<juce::Component*> { &takeRecordButton, &takePlayButton, &takeExportButton, &takeImportButton, &takeLabel })
        component->setVisible (midiShown);

    midiFoldButton.setIcon (midiShown ? ui::Icon::chevronUp : ui::Icon::chevronDown);
    midiFoldButton.setTooltip (midiShown ? ko ("MIDI 기록 접기") : ko ("MIDI 기록 펼치기 · 기록 · 다시 듣기 · MIDI 파일"));

    if (midiShown != midiShownLaidOut)
        resized();
}
