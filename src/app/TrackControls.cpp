#include "TrackControls.h"

#include "Shortcuts.h"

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
        ui::showMessage (ko ("곡을 열지 못했습니다"), error, ui::NoticeKind::warning);
        return false;
    }

    rememberTrack (session, file);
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

juce::Array<juce::File> recentTracks (Session& session)
{
    juce::Array<juce::File> files;
    const auto saved = session.getSetting ("recentTracks", {});

    if (const auto* list = saved.getArray())
    {
        for (const auto& entry : *list)
        {
            const auto path = entry.toString();

            if (juce::File::isAbsolutePath (path))
                if (const juce::File file (path); file.existsAsFile() && ! files.contains (file))
                    files.add (file);
        }
    }

    return files;
}

void rememberTrack (Session& session, const juce::File& file)
{
    // 드럼 뺀 반주로 열었어도 원곡을 적는다 (다시 열면 [드럼 빼기] 설정대로 반주를 고른다).
    const auto song = session.getBackings().getOriginalFile (file);

    if (song == juce::File())
        return;

    const auto saved = session.getSetting ("recentTracks", {});
    juce::Array<juce::var> list;
    list.add (song.getFullPathName());

    if (const auto* old = saved.getArray())
        for (const auto& entry : *old)
            if (const auto path = entry.toString(); path.isNotEmpty() && ! path.equalsIgnoreCase (song.getFullPathName()) && list.size() < maxRecentTracks)
                list.add (path);

    // 같은 곡을 다시 열어 차례가 그대로면 설정 파일을 다시 쓰지 않는다.
    if (const auto* old = saved.getArray(); old != nullptr && *old == list)
        return;

    session.setSetting ("recentTracks", juce::var (list));
}

void showRecentMenu (Session& session, juce::Component& target, std::function<void()> onLoaded)
{
    juce::PopupMenu menu;
    menu.addSectionHeader (ko ("최근 곡"));

    const auto files = recentTracks (session);

    if (files.isEmpty())
        menu.addItem (ko ("아직 없음"), false, false, [] {});

    // 곡 이름은 화면에만 보인다 (로그나 파일에 따로 적지 않는다).
    for (const auto& file : files)
        menu.addItem (file.getFileNameWithoutExtension(), true, file == session.getSongFile(), [&session, file, onLoaded]
        {
            if (load (session, file) && onLoaded != nullptr)
                onLoaded();
        });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
}

} // namespace transport

//==============================================================================
namespace
{

constexpr float handleRadius = 5.0f;     // 재생선 위 손잡이
constexpr float handleReach = 9.0f;      // 손잡이를 잡는 폭 (재생선 양옆)
constexpr int dragThreshold = 3;         // 이만큼 끌어야 옮기기 시작한다 (재생 중 손잡이)

} // namespace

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

void TrackBar::setSeekByHandleWhilePlaying (bool shouldUseHandle)
{
    handleOnly = shouldUseHandle;
    updateTooltip();
    repaint();
}

void TrackBar::setPlaying (bool isPlaying)
{
    if (playing == isPlaying)
        return;

    playing = isPlaying;
    updateTooltip();
    setMouseCursor (handleOnly && playing ? juce::MouseCursor::NormalCursor : juce::MouseCursor::PointingHandCursor);
}

void TrackBar::updateTooltip()
{
    setTooltip (! handleOnly ? juce::String() : (playing ? ko ("재생 중에는 손잡이를 끌어 옮김") : ko ("눌러 옮김")));
}

bool TrackBar::isOnHandle (float x) const
{
    return length > 0.0 && std::abs (x - xOf (position)) <= handleReach;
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
    // 재생선(폭 2)과 어두운 테, 손잡이까지
    const auto reach = handleOnly ? handleRadius + 2.0f : 3.0f;
    const auto from = xOf (fromSeconds), to = xOf (toSeconds);
    const auto left = juce::jmin (from, to) - reach, right = juce::jmax (from, to) + reach;
    return juce::Rectangle<float> (left, 0.0f, right - left, static_cast<float> (getHeight())).getSmallestIntegerContainer();
}

void TrackBar::update (const hvd::TrackPlayer& track)
{
    setPlaying (track.isPlaying());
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
    const auto radius = juce::jmin (6.0f, t.radius.control, bounds.getHeight() * 0.5f);

    // 둥근 양 끝을 그릴 때는 막대의 모양으로 자른다 (끝에 닿은 구간과 파형이 모서리 밖으로 나가지 않게).
    // 재생선이 지나간 가운데 토막만 다시 그릴 때는 자르지 않는다. 그 일은 틱마다 있고, 모양으로 자르기는 네모로 자르기보다 무겁다.
    if (const auto clip = g.getClipBounds().toFloat(); clip.getX() < radius || clip.getRight() > bounds.getRight() - radius)
    {
        juce::Path outline;
        outline.addRoundedRectangle (bounds, radius);
        g.reduceClipRegion (outline);
    }

    // 오목한 자리: well 면에 line 테두리 (그 위에 구간 · 파형 · 재생선을 그린다)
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

    // 반복 구간의 바탕: 중성색으로 옅게 (불빛은 재생선에만 쓴다). 끈 구간은 더 옅게.
    if (! loop.isEmpty())
    {
        g.setColour (t.on.withAlpha (loopEnabled ? 0.08f : 0.035f));
        g.fillRect (loop);
    }

    // 지나온 부분. 파형이 없으면 바탕을 조금 밝혀 가른다.
    if (! wave)
    {
        g.setColour (t.on.withAlpha (0.16f));
        g.fillRect (bounds.withRight (x));
    }
    else
    {
        drawWaveform (g, x);
    }

    // 반복 구간의 테두리: 파형이 빽빽한 곳에서도 어디부터 어디까지인지 보인다.
    if (! loop.isEmpty())
    {
        g.setColour (t.on.withAlpha (loopEnabled ? 0.55f : 0.22f));
        g.fillRect (loop.withHeight (2.0f));
        g.setColour (t.on.withAlpha (loopEnabled ? 0.4f : 0.16f));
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
            g.setColour (t.text.withAlpha (strong ? 0.26f : 0.12f));
            g.fillRect (lineX - 0.5f, strong ? 0.0f : bounds.getHeight() * 0.35f, 1.0f,
                        strong ? bounds.getHeight() : bounds.getHeight() * 0.65f);
        }
    }

    // 지금 위치: 불빛 2px에 양옆 1px 어두운 테 (밝은 파형 위에서도 갈린다)
    g.setColour (t.background);
    g.fillRect (x - 2.0f, 0.0f, 4.0f, bounds.getHeight());
    g.setColour (t.flame);
    g.fillRect (x - 1.0f, 0.0f, 2.0f, bounds.getHeight());

    // 손잡이: 재생 중에는 이것을 끌어서만 옮긴다.
    if (handleOnly)
    {
        const auto knob = juce::Rectangle<float> (2.0f * handleRadius, 2.0f * handleRadius).withCentre ({ x, juce::jmin (handleRadius + 1.0f, bounds.getCentreY()) });
        g.setColour (t.background);
        g.fillEllipse (knob.expanded (1.5f));
        g.setColour (t.flame);
        g.fillEllipse (knob);
    }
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
    // 지나온 쪽은 밝은 무채색, 남은 쪽은 어두운 무채색. 조용한 곳에는 가운데 줄이 남는다.
    const auto fill = [&] (juce::Colour colour, float peakAlpha, float levelAlpha, int from, int to)
    {
        g.setColour (colour.withAlpha (peakAlpha));
        g.fillPath (shapeOf (waveform->peaks, from, to, 0.5f));
        g.setColour (colour.withAlpha (levelAlpha));
        g.fillPath (shapeOf (waveform->levels, from, to, 0.0f));
    };

    fill (t.muted, 0.45f, 0.85f, first, split);
    fill (t.faint, 0.22f, 0.45f, split, end);
}

void TrackBar::seekTo (const juce::MouseEvent& event)
{
    if (length > 0.0 && getWidth() > 0 && onSeek)
        onSeek (length * juce::jlimit (0.0, 1.0, static_cast<double> (event.position.x) / getWidth()));
}

void TrackBar::mouseMove (const juce::MouseEvent& event)
{
    if (handleOnly && playing)
        setMouseCursor (isOnHandle (event.position.x) ? juce::MouseCursor::LeftRightResizeCursor : juce::MouseCursor::NormalCursor);
}

void TrackBar::mouseDown (const juce::MouseEvent& event)
{
    dragging = false;

    // 재생 중 반주 줄: 손잡이를 잡았을 때만, 그리고 끌기 시작한 뒤에만 옮긴다 (빗나간 클릭 · 두 번 누르기는 아무것도 하지 않는다).
    if (handleOnly && playing)
    {
        pressSeeks = event.mods.isLeftButtonDown() && isOnHandle (event.position.x);
        return;
    }

    pressSeeks = event.mods.isLeftButtonDown();

    if (pressSeeks)
        seekTo (event);
}

void TrackBar::mouseDrag (const juce::MouseEvent& event)
{
    if (! pressSeeks)
        return;

    if (! dragging && handleOnly && playing && event.getDistanceFromDragStart() < dragThreshold)
        return;

    dragging = true;
    seekTo (event);
}

void TrackBar::mouseUp (const juce::MouseEvent&)
{
    pressSeeks = false;
    dragging = false;
}

//==============================================================================
TrackStrip::PlayButton::PlayButton()
    : juce::Button ({})
{
    ui::noFocus (*this);
}

void TrackStrip::PlayButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& t = ui::theme();
    const auto side = static_cast<float> (juce::jmin (getWidth(), getHeight()));
    const auto circle = getLocalBounds().toFloat().withSizeKeepingCentre (side, side).reduced (0.5f);
    const auto enabled = isEnabled();

    g.setColour (enabled ? t.on : t.raised);
    g.fillEllipse (circle);

    if (enabled && (highlighted || down))
    {
        g.setColour (down ? t.pressed : t.hover);
        g.fillEllipse (circle);
    }

    // 재생 세모는 눈으로 보기에 가운데가 되도록 조금 오른쪽으로
    const auto icon = circle.withSizeKeepingCentre (side * 0.47f, side * 0.47f).translated (showsPause ? 0.0f : side * 0.03f, 0.0f);
    ui::icons::draw (g, showsPause ? ui::Icon::pause : ui::Icon::play, icon, enabled ? t.onInk : t.faint);
}

TrackStrip::TrackStrip (Session& sessionToUse)
    : session (sessionToUse)
{
    // 모서리 바깥까지 스스로 칠한다 (재생선이 움직일 때마다 뒤의 화면을 다시 그리지 않게).
    setOpaque (true);

    playButton.onClick = [this]
    {
        if (! transport::hasTrack (session))
            return;

        transport::togglePlay (session);
        update();
    };
    addAndMakeVisible (playButton);

    ui::setupButton (*this, rewindButton, {}, [this] { transport::rewind (session); });

    // 곡이 없을 때: [반주 열기 | 최근 곡 ▾]
    openButton.setText (ko ("반주 열기"));
    openButton.setIcon (ui::Icon::folder);
    openButton.setMenuText ({}, ko ("최근 곡"));
    openButton.setTooltips (ko ("곡에 맞춰 칠 음악 파일"), ko ("최근에 연 곡"));
    openButton.onClick = [this] { transport::chooseAndLoad (session, chooser, [this] { update(); }); };
    openButton.onMenu = [this] { transport::showRecentMenu (session, *openButton.getMenuTarget(), [this] { update(); }); };
    addChildComponent (openButton);

    ui::setupLabel (*this, nameLabel, {}, ui::Text::heading);
    ui::setupLabel (*this, timeLabel, {}, ui::Text::caption);
    timeLabel.setFont (ui::numberFont (ui::type::caption));
    timeLabel.setJustificationType (juce::Justification::centredLeft);
    timeLabel.setBorderSize ({});

    bar.setSeekByHandleWhilePlaying (true);
    bar.onSeek = [this] (double seconds) { session.getTrack().seek (seconds); };
    addChildComponent (bar);

    // 멈춘 동안에만 바꾼다: 구간 반복 켜고 끄기, 속도 끌기 (두 번 눌러 적기 없음: 글자 칸에 커서가 있으면 연주가 멈춘다)
    loopChip.onClick = [this]
    {
        auto& track = session.getTrack();
        track.setLoop (track.getLoopStart(), track.getLoopEnd(), loopChip.getToggleState());
        updateValues();
    };
    addChildComponent (loopChip);

    speedField.setTypingAllowed (false);
    speedField.setTooltip (ko ("끌어서 바꾸기 (음높이는 그대로)"));
    speedField.setJustificationType (juce::Justification::centredRight);
    speedField.setBorderSize ({ 0, 0, 0, 10 });
    speedField.setFont (ui::numberFont (ui::type::body, true));
    speedField.setColour (juce::Label::textColourId, ui::theme().text);
    speedField.onValueChange = [this] (int percent) { session.getTrack().setSpeed (static_cast<float> (percent) / 100.0f); };
    addChildComponent (speedField);

    update();
}

juce::String TrackStrip::loopText() const
{
    const auto& track = session.getTrack();

    if (track.getLoopEnd() <= track.getLoopStart())
        return {};

    return ui::formatMinutes (track.getLoopStart()) + ko ("–") + ui::formatMinutes (track.getLoopEnd());
}

juce::String TrackStrip::speedText() const
{
    const auto percent = juce::roundToInt (session.getTrack().getSpeed() * 100.0f);
    return ui::formatPercent (percent) + (session.getLoopTrainer().isOn() ? ko (" ↑") : juce::String());
}

void TrackStrip::update()
{
    auto& track = session.getTrack();
    const auto nowHasTrack = transport::hasTrack (session);
    auto relayout = false;

    if (nowHasTrack != hasTrack || session.getTrackFile() != shownFile)
    {
        hasTrack = nowHasTrack;
        shownFile = session.getTrackFile();

        // 어느 길로 열었든 (반주 화면, 연습 기록, 자동연주) 최근 곡에 남긴다.
        if (hasTrack)
            transport::rememberTrack (session, shownFile);

        // 드럼 뺀 반주는 파일 이름이 16진수라 원곡의 이름을 보인다.
        const auto original = session.getBackings().getOriginalFile (shownFile);
        nameLabel.setText (original.getFileNameWithoutExtension(), juce::dontSendNotification);
        nameLabel.setTooltip (original.getFileName() + (original != shownFile ? ui::separator() + ko ("드럼 뺀 반주") : juce::String()));
        tickCount = 0;
        shownSecond = -1;
        relayout = true;
    }

    const auto playing = hasTrack && track.isPlaying();

    if (playing != shownPlaying)
    {
        shownPlaying = playing;
        relayout = true;
    }

    playButton.setEnabled (hasTrack);

    if (playButton.showsPause != playing)
    {
        playButton.showsPause = playing;
        playButton.repaint();
    }

    // 툴팁에 단축키 (F3 · Home 등. 드럼 키로 쓰는 키는 빠진다)
    const auto mapping = session.getMapping();
    playButton.setTooltip (shortcuts::tooltip (playing ? ko ("멈춤") : ko ("재생"), shortcuts::Action::playPause, mapping.get()));
    rewindButton.setTooltip (shortcuts::tooltip (track.isLoopEnabled() ? ko ("구간 처음으로") : ko ("처음으로"), shortcuts::Action::toStart, mapping.get()));

    if (relayout)
    {
        updateValues();
        resized();
        repaint();
    }

    if (hasTrack)
    {
        bar.update (session);

        // 시간은 초가 바뀔 때마다 (옮긴 자리도 바로 보인다)
        if (const auto second = static_cast<int> (std::floor (track.getPosition())); second != shownSecond)
        {
            shownSecond = second;
            timeLabel.setText (ui::formatMinutes (track.getPosition()) + " / " + ui::formatMinutes (track.getLength()), juce::dontSendNotification);
        }
    }

    // 구간 · 속도는 값이 싸므로 틱마다 견주어 바뀌면 바로 다시 적는다 (다른 화면에서 구간을 켜고 와도 바로 맞게).
    // 나머지 글(박자 기록)은 열 번에 한 번.
    const ShownValues values { track.getLoopStart(), track.getLoopEnd(), track.isLoopEnabled(), track.getSpeed(), session.getLoopTrainer().isOn() };
    const auto valuesChanged = values != shownValues;
    shownValues = values;

    if (tickCount++ % 10 == 0 || valuesChanged)
        updateValues();
}

void TrackStrip::updateValues()
{
    const auto& track = session.getTrack();
    auto relayout = false, redraw = false;

    // 구간: 멈춘 동안은 스위치, 재생 중에는 값만
    const auto range = loopText();
    loopChip.setEnabled (range.isNotEmpty());
    loopChip.setToggleState (track.isLoopEnabled() && range.isNotEmpty(), juce::dontSendNotification);
    loopChip.setTooltip (range.isNotEmpty() ? ko ("구간 반복") : ko ("구간은 반주 화면에서 정합니다"));

    if (const auto chipText = range.isNotEmpty() ? ko ("구간 ") + range : ko ("구간"); loopChip.getButtonText() != chipText)
    {
        loopChip.setButtonText (chipText);
        relayout = true;
    }

    const auto loopValue = range.isEmpty() ? juce::String() : (track.isLoopEnabled() ? range : ko ("끔"));
    const auto speedValue = speedText();

    if (loopValue != valuesLoop || speedValue != valuesSpeed)
    {
        valuesLoop = loopValue;
        valuesSpeed = speedValue;
        relayout = true;
    }

    speedField.setValue (juce::roundToInt (track.getSpeed() * 100.0f));

    // 박자 기록: 메트로놈을 켜고 친 것만 (반주 화면의 박자 연습, 연습 기록과 같은 기준)
    juce::String timing;

    if (const auto& record = session.getTiming(); session.getEngine().isMetronomeOn() && record.count > 0)
        timing << ko ("박자 ") << ui::formatSignedMs (record.lastMs) << ko (" · ") << (getWidth() < 1000 ? ko ("오차 ") : ko ("평균 오차 "))
               << ui::formatMs (record.averageAbsMs);

    if (timing != timingText)
    {
        relayout = relayout || timing.isEmpty() != timingText.isEmpty() || ui::textWidth (ui::numberFont (ui::type::caption), timing) > timingArea.getWidth() - 21;
        timingText = timing;
        redraw = true;
    }

    if (relayout)
    {
        resized();
        repaint();
    }
    else if (redraw)
    {
        repaint (timingArea);
    }
}

void TrackStrip::resized()
{
    band = getLocalBounds();
    auto row = band.reduced (juce::jmin (16, getWidth() / 40), 0);
    const auto height = getHeight();
    const auto controlHeight = juce::jlimit (20, 28, height - 8);
    const auto playSide = juce::jlimit (20, ui::size::playButton, height - 8);
    const auto captionFont = ui::font (ui::type::caption);
    const auto numberFont = ui::numberFont (ui::type::caption);

    playButton.setBounds (row.removeFromLeft (playSide).withSizeKeepingCentre (playSide, playSide));

    // 오른쪽 끝의 박자 기록 (메트로놈을 켰을 때만): 박 아이콘 15 + 6 + 글. 자리는 가장 긴 꼴로 잡는다
    // (치는 동안 숫자가 바뀌어도 막대가 줄었다 늘었다 하며 파형을 다시 그리지 않게).
    const auto longestTiming = ko ("박자 +888ms · ") + (getWidth() < 1000 ? ko ("오차 ") : ko ("평균 오차 ")) + "888ms";
    const auto timingWidth = timingText.isEmpty() ? 0 : 15 + 6 + juce::jmax (ui::textWidth (numberFont, timingText), ui::textWidth (numberFont, longestTiming)) + 2;
    const auto dividerWidth = 1 + 2 * 9;

    for (auto* component : std::initializer_list<juce::Component*> { &rewindButton, &nameLabel, &timeLabel, &bar })
        component->setVisible (hasTrack);

    openButton.setVisible (! hasTrack);
    loopChip.setVisible (hasTrack && ! shownPlaying);
    speedField.setVisible (hasTrack && ! shownPlaying);
    dropHint = valuesArea = speedBox = timingArea = {};
    dividerX = 0;

    if (! hasTrack)
    {
        row.removeFromLeft (12);
        const auto openWidth = juce::jmin (openButton.getIdealWidth(), row.getWidth());
        openButton.setBounds (row.removeFromLeft (openWidth).withSizeKeepingCentre (openWidth, juce::jmin (ui::size::control, height - 6)));
        row.removeFromLeft (14);

        if (timingWidth > 0 && row.getWidth() > timingWidth + 140)
        {
            timingArea = row.removeFromRight (timingWidth);
            dividerX = timingArea.getX() - 10;
            row.removeFromRight (dividerWidth);
        }

        dropHint = row;
        return;
    }

    row.removeFromLeft (6);
    const auto rewindSide = juce::jmin (32, height - 2);
    rewindButton.setBounds (row.removeFromLeft (32).withSizeKeepingCentre (rewindSide, rewindSide));
    row.removeFromLeft (8);

    // 구간 · 속도 묶음의 폭: 재생 중에는 값만 (아이콘 14 + 6 + 이름 + 6 + 값), 멈춘 동안은 스위치와 끌기 칸.
    // 두 모양 가운데 넓은 쪽으로 잡는다: 재생을 누르고 멈춰도 막대의 폭이 그대로라 재생선 손잡이가 옆으로 뛰지 않는다.
    const auto valueWidth = [&captionFont, &numberFont] (const juce::String& value, const juce::String& caption)
    {
        return value.isEmpty() ? 0 : 14 + 6 + ui::textWidth (captionFont, caption) + 2 + 6 + ui::textWidth (numberFont, value) + 4;
    };

    const auto loopValueWidth = valueWidth (valuesLoop, ko ("구간"));
    const auto speedValueWidth = valueWidth (valuesSpeed, ko ("속도"));
    const auto speedBoxWidth = 10 + 15 + 6 + ui::textWidth (captionFont, ko ("속도")) + 6 + ui::textWidth (ui::numberFont (ui::type::body, true), "150%") + 10;
    const auto playingWidth = loopValueWidth + (loopValueWidth > 0 ? 14 : 0) + speedValueWidth;
    const auto stoppedWidth = loopChip.getIdealWidth() + 6 + speedBoxWidth;
    const auto groupWidth = juce::jmax (playingWidth, stoppedWidth);
    const auto timeWidth = ui::textWidth (numberFont, "00:00 / 00:00") + 4;
    const auto nameWanted = juce::jlimit (60, 200, ui::textWidth (nameLabel) + 4);

    // 막대에 남는 폭. 좁으면 박자 기록부터 빼고, 그래도 좁으면 곡 이름을 줄인다.
    auto showTiming = timingWidth > 0;
    auto nameWidth = nameWanted;

    const auto barWidth = [&]
    {
        return row.getWidth() - nameWidth - 10 - 10 - timeWidth - 8 - groupWidth - (showTiming ? dividerWidth + timingWidth : 0);
    };

    constexpr int minBar = 120;

    if (barWidth() < minBar)
        showTiming = false;

    if (barWidth() < minBar)
        nameWidth = juce::jmax (48, nameWidth - (minBar - barWidth()));

    if (showTiming)
    {
        timingArea = row.removeFromRight (timingWidth);
        row.removeFromRight (dividerWidth);
        dividerX = timingArea.getX() - 10;
    }

    auto group = row.removeFromRight (groupWidth);
    row.removeFromRight (8);

    if (shownPlaying)
    {
        valuesArea = group;
    }
    else
    {
        loopChip.setBounds (group.removeFromLeft (loopChip.getIdealWidth()).withSizeKeepingCentre (loopChip.getIdealWidth(), controlHeight));
        group.removeFromLeft (6);
        const auto boxWidth = juce::jmin (speedBoxWidth, group.getWidth());
        speedBox = group.removeFromLeft (boxWidth).withSizeKeepingCentre (boxWidth, controlHeight);
        speedField.setBounds (speedBox);
    }

    timeLabel.setBounds (row.removeFromRight (timeWidth));
    row.removeFromRight (10);
    // 곡 이름은 한 줄 (넘치면 끝을 줄임표로, 전체는 툴팁). 라벨은 높이에 맞춰 여러 줄로 감싸므로 높이를 한 줄로 준다.
    const auto nameLine = juce::roundToInt (std::ceil (nameLabel.getFont().getHeight())) + 4;
    nameLabel.setBounds (row.removeFromLeft (nameWidth).withSizeKeepingCentre (nameWidth, juce::jmin (height, nameLine)));
    row.removeFromLeft (10);
    bar.setBounds (row.withSizeKeepingCentre (row.getWidth(), juce::jlimit (16, 34, height - 12)));
}

void TrackStrip::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();
    const auto area = band.toFloat();
    const auto radius = t.radius.card;

    // 둥근 모서리 바깥은 창 바탕, 띠는 edge 면에 line 테두리
    g.fillAll (t.background);
    g.setColour (t.edge);
    g.fillRoundedRectangle (area, radius);
    g.setColour (dragOver ? t.on : t.line);
    g.drawRoundedRectangle (area.reduced (dragOver ? 1.0f : 0.5f), radius, dragOver ? 1.5f : 1.0f);

    if (dragOver)
    {
        g.setColour (t.hover);
        g.fillRoundedRectangle (area, radius);
    }

    const auto captionFont = ui::font (ui::type::caption);
    const auto numberFont = ui::numberFont (ui::type::caption);

    // 곡이 없을 때: 끌어 놓아도 열린다는 안내
    if (! dropHint.isEmpty())
    {
        auto hint = dropHint;
        ui::icons::draw (g, ui::Icon::importIn, hint.removeFromLeft (15).toFloat().withSizeKeepingCentre (15.0f, 15.0f), t.muted);
        hint.removeFromLeft (8);
        g.setColour (t.muted);
        g.setFont (captionFont);
        ui::drawTextLine (g, ko ("끌어 놓아도 열림"), hint);
    }

    // 재생 중의 구간 · 속도: 테두리 없는 값 (누르기를 받지 않는다. 멈춘 동안 바꾼다)
    const auto drawValue = [&] (juce::Rectangle<int>& area, ui::Icon icon, const juce::String& caption, const juce::String& value)
    {
        ui::icons::draw (g, icon, area.removeFromLeft (14).toFloat().withSizeKeepingCentre (14.0f, 14.0f), t.muted);
        area.removeFromLeft (6);
        g.setColour (t.muted);
        g.setFont (captionFont);
        g.drawText (caption, area.removeFromLeft (ui::textWidth (captionFont, caption) + 2), juce::Justification::centredLeft, false);
        area.removeFromLeft (6);
        g.setColour (t.quiet);
        g.setFont (numberFont);
        g.drawText (value, area.removeFromLeft (ui::textWidth (numberFont, value) + 4), juce::Justification::centredLeft, false);
    };

    if (! valuesArea.isEmpty())
    {
        auto values = valuesArea;

        if (valuesLoop.isNotEmpty())
        {
            drawValue (values, ui::Icon::loop, ko ("구간"), valuesLoop);
            values.removeFromLeft (14);
        }

        drawValue (values, ui::Icon::speed, ko ("속도"), valuesSpeed);
    }

    // 멈춘 동안의 속도 칸: field 면에 테두리, 그 위에 끌기 칸(NumberField)이 값을 적는다
    if (! speedBox.isEmpty())
    {
        const auto box = speedBox.toFloat();
        g.setColour (t.field);
        g.fillRoundedRectangle (box, t.radius.chip);
        g.setColour (t.line);
        g.drawRoundedRectangle (box.reduced (0.5f), t.radius.chip, 1.0f);

        auto inside = speedBox.withTrimmedLeft (10);
        ui::icons::draw (g, ui::Icon::speed, inside.removeFromLeft (15).toFloat().withSizeKeepingCentre (15.0f, 15.0f), t.muted);
        inside.removeFromLeft (6);
        g.setColour (t.muted);
        g.setFont (captionFont);
        g.drawText (ko ("속도"), inside, juce::Justification::centredLeft, false);
    }

    // 박자 기록
    if (! timingArea.isEmpty())
    {
        if (dividerX > 0)
        {
            g.setColour (t.line);
            g.fillRect (juce::Rectangle<int> (dividerX, band.getCentreY() - 11, 1, 22));
        }

        const auto& record = session.getTiming();
        const auto onBeat = std::abs (record.lastMs) <= ui::timing::onBeatMs;
        auto timing = timingArea;
        ui::icons::draw (g, ui::Icon::beat, timing.removeFromLeft (15).toFloat().withSizeKeepingCentre (15.0f, 15.0f), onBeat ? t.good : t.muted);
        timing.removeFromLeft (6);
        g.setColour (t.muted);
        g.setFont (numberFont);
        ui::drawTextLine (g, timingText, timing);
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
