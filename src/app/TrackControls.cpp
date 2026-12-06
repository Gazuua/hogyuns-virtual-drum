#include "TrackControls.h"

namespace transport
{

bool hasTrack (Session& session)
{
    return session.getTrackFile() != juce::File() && session.getTrack().getLength() > 0.0;
}

void togglePlay (Session& session)
{
    auto& track = session.getTrack();
    track.setPlaying (! track.isPlaying());
}

void rewind (Session& session)
{
    auto& track = session.getTrack();
    track.seek (track.isLoopEnabled() ? track.getLoopStart() : 0.0);
}

juce::String playText (Session& session)
{
    return session.getTrack().isPlaying() ? ko ("멈춤") : ko ("재생");    // 자리를 남기는 일시정지
}

bool load (Session& session, const juce::File& file)
{
    session.setSetting ("trackFolder", file.getParentDirectory().getFullPathName());

    // 곡을 통째로 읽으므로 잠깐 걸린다.
    juce::String error;

    {
        const ui::WaitCursor wait;
        error = session.loadTrack (file);
    }

    if (error.isNotEmpty())
    {
        ui::showMessage (ko ("음악을 열지 못했습니다"), error, ui::NoticeKind::warning);
        return false;
    }

    return true;
}

void chooseAndLoad (Session& session, std::unique_ptr<juce::FileChooser>& holder, std::function<void()> onLoaded)
{
    const juce::File startFolder (session.getSetting ("trackFolder",
                                                      juce::File::getSpecialLocation (juce::File::userMusicDirectory).getFullPathName())
                                      .toString());

    ui::chooseFile (holder, ko ("반주로 쓸 음악 파일 고르기"), startFolder, ui::audioFilePatterns(),
                    juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [&session, onLoaded = std::move (onLoaded)] (const juce::File& file)
                    {
                        if (load (session, file) && onLoaded != nullptr)
                            onLoaded();
                    });
}

} // namespace transport

//==============================================================================
TrackBar::TrackBar()
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
}

float TrackBar::xOf (double seconds) const
{
    return length > 0.0 ? static_cast<float> (getWidth()) * static_cast<float> (juce::jlimit (0.0, 1.0, seconds / length)) : 0.0f;
}

void TrackBar::setState (double positionSeconds, double lengthSeconds, double loopStartSeconds, double loopEndSeconds, bool loopOn)
{
    const auto restSame = lengthSeconds == length && loopStartSeconds == loopStart && loopEndSeconds == loopEnd && loopOn == loopEnabled;

    if (restSame && positionSeconds == position)
        return;

    // 자리만 바뀌었으면 재생선이 지나간 곳만 다시 그린다 (재생 중에 파형과 마디선을 틱마다 통째로 그리지 않는다).
    const auto crossed = restSame ? areaBetween (position, positionSeconds) : getLocalBounds();

    position = positionSeconds;
    length = lengthSeconds;
    loopStart = loopStartSeconds;
    loopEnd = loopEndSeconds;
    loopEnabled = loopOn;
    repaint (crossed);
}

juce::Rectangle<int> TrackBar::areaBetween (double fromSeconds, double toSeconds) const
{
    // 재생선(폭 2)과 그 가장자리의 번짐까지
    const auto from = xOf (fromSeconds), to = xOf (toSeconds);
    const auto left = juce::jmin (from, to) - 2.0f, right = juce::jmax (from, to) + 2.0f;
    return juce::Rectangle<float> (left, 0.0f, right - left, static_cast<float> (getHeight())).getSmallestIntegerContainer();
}

void TrackBar::update (const hvd::TrackPlayer& track)
{
    setState (track.getPosition(), track.getLength(), track.getLoopStart(), track.getLoopEnd(), track.isLoopEnabled());
}

void TrackBar::update (Session& session)
{
    setWaveform (session.getTrackWaveform());

    // 마디선은 악보가 바뀌었을 때만 다시 센다.
    const auto* score = session.isTrackOfScore() ? session.getScores().getCurrent() : nullptr;
    const auto serial = session.getScores().getSerial();

    if ((score != nullptr) != barsShown || (score != nullptr && serial != barsSerial))
    {
        barsShown = score != nullptr;
        barsSerial = serial;
        barSeconds.clear();

        if (score != nullptr)
        {
            const auto numBars = score->barCount();
            barSeconds.reserve (static_cast<std::size_t> (numBars) + 1);

            for (int bar = 0; bar <= numBars; ++bar)
                barSeconds.push_back (score->secondsOfTick (static_cast<double> (bar) * score->ticksPerBar()));
        }

        repaint();
    }

    update (session.getTrack());
}

void TrackBar::setWaveform (const std::shared_ptr<const hvd::TrackWaveform>& newWaveform)
{
    if (newWaveform == waveform)
        return;

    waveform = newWaveform;
    repaint();
}

void TrackBar::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();
    const auto bounds = getLocalBounds().toFloat();
    const auto radius = juce::jmin (6.0f, t.controlRadius, bounds.getHeight() * 0.5f);

    // 둥근 양 끝을 그릴 때는 막대의 모양으로 자른다 (끝에 닿은 구간과 파형이 모서리 밖으로 나가지 않게).
    // 재생선이 지나간 가운데 토막만 다시 그릴 때는 자르지 않는다. 그 일은 틱마다 있고, 모양으로 자르기는 네모로 자르기보다 무겁다.
    if (const auto clip = g.getClipBounds().toFloat(); clip.getX() < radius || clip.getRight() > bounds.getRight() - radius)
    {
        juce::Path outline;
        outline.addRoundedRectangle (bounds, radius);
        g.reduceClipRegion (outline);
    }

    // 오목한 자리: well 면에 line 테두리 (그 위에 구간 · 지나온 쪽 · 파형을 그린다)
    g.setColour (t.well);
    g.fillRect (bounds);
    g.setColour (t.line);
    g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);

    if (length <= 0.0)
        return;

    const auto x = xOf (position);
    const auto wave = hasWaveform();
    const auto loop = loopEnd > loopStart ? juce::Rectangle<float> (xOf (loopStart), 0.0f, xOf (loopEnd) - xOf (loopStart), bounds.getHeight())
                                          : juce::Rectangle<float>();

    // 반복 구간의 바탕
    if (! loop.isEmpty())
    {
        g.setColour (t.accent.withAlpha (loopEnabled ? 0.30f : 0.13f));
        g.fillRect (loop);
    }

    // 지나온 부분. 파형이 있으면 바탕은 옅게만 깔고 파형의 색으로 가른다.
    g.setColour (t.info.withAlpha (wave ? 0.14f : 0.35f));
    g.fillRect (bounds.withRight (x));

    if (wave)
        drawWaveform (g, x);

    // 반복 구간의 테두리: 파형이 빽빽한 곳에서도 어디부터 어디까지인지 보인다.
    if (! loop.isEmpty())
    {
        g.setColour (t.accent.withAlpha (loopEnabled ? 0.9f : 0.4f));
        g.fillRect (loop.withHeight (juce::jmax (2.0f, bounds.getHeight() * 0.05f)));
        g.fillRect (loop.withWidth (1.0f));
        g.fillRect (loop.withLeft (loop.getRight() - 1.0f));
    }

    // 악보의 마디선: 너무 촘촘하면 2, 4, 8마디마다. 네 번째마다(악보의 한 줄) 조금 진하게.
    if (barSeconds.size() > 1)
    {
        const auto perBar = (xOf (barSeconds.back()) - xOf (barSeconds.front())) / static_cast<float> (barSeconds.size() - 1);
        const auto clip = g.getClipBounds().toFloat().expanded (1.0f, 0.0f);
        auto step = 1;

        while (perBar * static_cast<float> (step) < 4.0f && step < 64)
            step *= 2;

        for (std::size_t bar = 0; bar < barSeconds.size(); bar += static_cast<std::size_t> (step))
        {
            if (barSeconds[bar] < 0.0 || barSeconds[bar] > length)
                continue;

            const auto lineX = xOf (barSeconds[bar]);

            if (lineX < clip.getX() || lineX > clip.getRight())    // 재생선이 지나간 곳만 다시 그릴 때
                continue;

            const auto strong = (bar / static_cast<std::size_t> (step)) % 4 == 0;
            g.setColour (t.text.withAlpha (strong ? 0.34f : 0.16f));
            g.fillRect (lineX - 0.5f, strong ? 0.0f : bounds.getHeight() * 0.35f, 1.0f,
                        strong ? bounds.getHeight() : bounds.getHeight() * 0.65f);
        }
    }

    // 지금 위치
    g.setColour (t.text);
    g.fillRect (x - 1.0f, 0.0f, 2.0f, bounds.getHeight());
}

void TrackBar::drawWaveform (juce::Graphics& g, float playheadX) const
{
    const auto& t = ui::theme();
    const auto width = static_cast<float> (getWidth()), height = static_cast<float> (getHeight());

    // 다시 그릴 곳에만(양옆으로 한 줄씩 더), 실제 화소 한 줄마다 기둥 하나를 세운다.
    const auto clip = g.getClipBounds().toFloat();
    const auto step = 1.0f / juce::jmax (1.0f, g.getInternalContext().getPhysicalPixelScaleFactor());
    const auto first = juce::jmax (0, static_cast<int> (std::floor (clip.getX() / step)) - 1);
    const auto end = juce::jmin (static_cast<int> (std::ceil (width / step)), static_cast<int> (std::ceil (clip.getRight() / step)) + 1);

    if (end <= first)
        return;

    // 곡에서 가장 큰 꼭대기가 막대의 높이(위아래 여백을 뺀)를 채운다.
    const auto centre = height * 0.5f;
    const auto reach = juce::jmax (1.0f, centre - juce::jmin (5.0f, height * 0.12f));
    const auto gain = waveform->highestPeak > 0.0f ? reach / waveform->highestPeak : 0.0f;
    const auto perColumn = static_cast<double> (step) / static_cast<double> (width);     // 기둥 하나가 덮는 곡의 비율
    const auto split = juce::jlimit (first, end, juce::roundToInt (playheadX / step));   // 여기부터 남은 쪽
    const auto xAt = [step] (int column) { return static_cast<float> (column) * step; };

    // 한 겹(꼭대기 또는 평균 크기)의 from ~ to 기둥을 가운데 줄의 위아래로 마주 보게 이은 모양. least는 조용한 곳에도 남길 높이.
    const auto shapeOf = [&] (const std::vector<float>& values, int from, int to, float least)
    {
        juce::Path shape;

        if (to <= from)
            return shape;

        std::vector<float> reaches (static_cast<std::size_t> (to - from));

        for (int column = from; column < to; ++column)
            reaches[static_cast<std::size_t> (column - from)]
                = juce::jmax (least, gain * hvd::TrackWaveform::highestBetween (values, column * perColumn, (column + 1) * perColumn));

        shape.startNewSubPath (xAt (from), centre);

        for (int column = from; column < to; ++column)    // 위쪽을 왼쪽에서 오른쪽으로
        {
            const auto top = centre - reaches[static_cast<std::size_t> (column - from)];
            shape.lineTo (xAt (column), top);
            shape.lineTo (xAt (column + 1), top);
        }

        for (int column = to; --column >= from;)          // 아래쪽을 되짚어
        {
            const auto bottom = centre + reaches[static_cast<std::size_t> (column - from)];
            shape.lineTo (xAt (column + 1), bottom);
            shape.lineTo (xAt (column), bottom);
        }

        shape.closeSubPath();
        return shape;
    };

    // 꼭대기는 옅게, 평균 크기는 그 안에 진하게: 꼭대기가 눌린 곡도 큰 구간과 작은 구간이 갈려 보인다.
    // 지나온 쪽은 진행 색, 남은 쪽은 무채색. 조용한 곳에는 가운데 줄이 남는다.
    const auto fill = [&] (juce::Colour colour, float peakAlpha, float levelAlpha, int from, int to)
    {
        g.setColour (colour.withAlpha (peakAlpha));
        g.fillPath (shapeOf (waveform->peaks, from, to, 0.5f));
        g.setColour (colour.withAlpha (levelAlpha));
        g.fillPath (shapeOf (waveform->levels, from, to, 0.0f));
    };

    fill (t.info, 0.30f, 0.62f, first, split);
    fill (t.textFaint, 0.22f, 0.42f, split, end);
}

void TrackBar::seekTo (const juce::MouseEvent& event)
{
    if (length > 0.0 && getWidth() > 0 && onSeek)
        onSeek (length * juce::jlimit (0.0, 1.0, static_cast<double> (event.position.x) / getWidth()));
}

void TrackBar::mouseDown (const juce::MouseEvent& event)    { seekTo (event); }
void TrackBar::mouseDrag (const juce::MouseEvent& event)    { seekTo (event); }

//==============================================================================
TrackStrip::TrackStrip (Session& sessionToUse)
    : session (sessionToUse)
{
    ui::setupButton (*this, openButton, ko ("반주 열기"), [this] { transport::chooseAndLoad (session, chooser, [this] { update(); }); });
    openButton.setTooltip (ko ("곡에 맞춰 칠 음악 파일 (끌어 놓아도 됨)"));
    ui::setupButton (*this, playButton, ko ("재생"), [this]
    {
        transport::togglePlay (session);
        playButton.setButtonText (transport::playText (session));
    });
    ui::setupButton (*this, rewindButton, ko ("처음으로"), [this] { transport::rewind (session); });
    ui::setButtonKind (openButton, ui::ButtonKind::quiet);
    ui::setButtonKind (rewindButton, ui::ButtonKind::quiet);

    ui::setupLabel (*this, nameLabel, {}, ui::Text::detail);
    nameLabel.setMinimumHorizontalScale (1.0f);
    ui::setupLabel (*this, timeLabel, {}, ui::Text::caption);
    timeLabel.setJustificationType (juce::Justification::centredRight);

    bar.onSeek = [this] (double seconds) { session.getTrack().seek (seconds); };
    addChildComponent (bar);

    update();
}

void TrackStrip::update()
{
    auto& track = session.getTrack();
    const auto nowHasTrack = transport::hasTrack (session);

    if (nowHasTrack != hasTrack || session.getTrackFile() != shownFile)
    {
        hasTrack = nowHasTrack;
        shownFile = session.getTrackFile();
        openButton.setVisible (! hasTrack);

        for (auto* component : std::initializer_list<juce::Component*> { &playButton, &rewindButton, &nameLabel, &timeLabel, &bar })
            component->setVisible (hasTrack);

        // 드럼 뺀 반주는 파일 이름이 16진수라 원곡의 이름을 보인다.
        const auto original = session.getBackings().getOriginalFile (shownFile);
        nameLabel.setText (original.getFileNameWithoutExtension(), juce::dontSendNotification);
        nameLabel.setTooltip (original.getFileName() + (original != shownFile ? ui::separator() + ko ("드럼 뺀 반주") : juce::String()));
        tickCount = 0;
        resized();
    }

    if (! hasTrack)
        return;

    bar.update (session);

    // 글자는 열 번에 한 번 (곡이 끝나 저절로 멈추면 버튼 글자도 맞춘다).
    if (tickCount++ % 10 != 0)
        return;

    auto time = ui::formatMinutes (track.getPosition()) + " / " + ui::formatMinutes (track.getLength());

    // 속도가 100%가 아니면 붙인다. 속도 올리기 중이면 화살표도.
    const auto training = session.getLoopTrainer().isOn();

    if (const auto speed = juce::roundToInt (track.getSpeed() * 100.0f); speed != 100 || training)
        time << ui::separator() << ui::formatPercent (speed) << (training ? ko (" ↑") : juce::String());

    timeLabel.setText (time, juce::dontSendNotification);

    if (const auto text = transport::playText (session); playButton.getButtonText() != text)
        playButton.setButtonText (text);
}

void TrackStrip::resized()
{
    auto row = getLocalBounds();

    if (! hasTrack)
    {
        openButton.setBounds (row.removeFromLeft (96));
        return;
    }

    playButton.setBounds (row.removeFromLeft (64));
    row.removeFromLeft (ui::space::tight);
    rewindButton.setBounds (row.removeFromLeft (76));
    row.removeFromLeft (ui::space::small);

    nameLabel.setBounds (row.removeFromLeft (juce::jlimit (60, 220, ui::textWidth (nameLabel) + ui::space::small)));
    row.removeFromLeft (ui::space::small);
    timeLabel.setBounds (row.removeFromRight (140));
    row.removeFromRight (ui::space::small);
    bar.setBounds (row.withSizeKeepingCentre (row.getWidth(), 24));    // 파형이 읽히는 높이. 줄(28)보다 조금 낮다
}

void TrackStrip::paint (juce::Graphics& g)
{
    // 음악 파일을 끌고 들어오면 줄 전체를 액센트로 두른다.
    if (dragOver)
    {
        const auto& t = ui::theme();
        g.setColour (t.accent.withAlpha (0.10f));
        g.fillRoundedRectangle (getLocalBounds().toFloat(), t.controlRadius);
        g.setColour (t.accent);
        g.drawRoundedRectangle (getLocalBounds().toFloat().reduced (0.75f), t.controlRadius, 1.5f);
    }
}

bool TrackStrip::isInterestedInFileDrag (const juce::StringArray& files)
{
    return files.size() == 1 && ui::isAudioFile (juce::File (files[0]));
}

void TrackStrip::fileDragEnter (const juce::StringArray&, int, int)
{
    dragOver = true;
    repaint();
}

void TrackStrip::fileDragExit (const juce::StringArray&)
{
    dragOver = false;
    repaint();
}

void TrackStrip::filesDropped (const juce::StringArray& files, int, int)
{
    dragOver = false;
    repaint();

    if (isInterestedInFileDrag (files) && transport::load (session, juce::File (files[0])))
        update();
}
