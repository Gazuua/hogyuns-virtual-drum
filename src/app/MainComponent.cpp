#include "MainComponent.h"

#include "KeysPage.h"
#include "KitPage.h"
#include "MixerPage.h"
#include "PlayPage.h"
#include "PracticePage.h"
#include "ScoreControls.h"
#include "ScorePage.h"
#include "StartupTrace.h"
#include "TrackPage.h"

namespace
{

constexpr int maxMessageLines = 5;

const char* const pageNames[MainComponent::numPages] = { "play", "kit", "keys", "mixer", "track", "score", "practice" };
const char* const pageTitles[MainComponent::numPages] = { "연주", "킷", "키 배열", "믹서", "반주 · 녹음", "악보", "연습 기록" };

/** 오디오·MIDI 장치 고르기 아래에 화면 테마 고르기를 붙인 설정 창 내용. */
class SettingsPanel final : public juce::Component
{
public:
    SettingsPanel (Session& sessionToUse)
        : session (sessionToUse),
          selector (session.getAudio().getDeviceManager(),
                    0, 0,     // 입력은 쓰지 않는다
                    2, 2,     // 출력은 스테레오
                    true, false, true, false)
    {
        // 출력 장치와 함께 MIDI 입력 장치도 고른다. 켜 둔 MIDI 장치의 노트로 패드를 칠 수 있다.
        // 장치 고르기는 내용에 맞춰 스스로 높이를 바꾸므로, 그 아래에 테마 줄을 붙인다(childBoundsChanged).
        selector.setSize (540, 420);
        addAndMakeVisible (selector);

        ui::setupLabel (*this, themeCaption, ko ("화면 테마"));

        const auto ids = ui::themeIds();

        for (int i = 0; i < ids.size(); ++i)
            themeCombo.addItem (ui::themeDisplayName (ids[i]), i + 1);

        themeCombo.setSelectedItemIndex (juce::jmax (0, ids.indexOf (ui::theme().id)), juce::dontSendNotification);
        ui::setupCombo (*this, themeCombo, [this, ids]
        {
            const auto id = ids[themeCombo.getSelectedItemIndex()];
            session.setSetting ("theme", id);
            themeNote.setVisible (id != ui::theme().id);
        });

        ui::setupLabel (*this, themeNote, ko ("다시 켜면 바뀜"), ui::Text::caption);
        themeNote.setVisible (false);

        setSize (540, selector.getHeight() + themeRowHeight);

        // 이 창에서 바꾼 장치가 사용자가 고른 장치다. 그동안 장치 되살리기는 쉰다.
        session.getAudio().setChoosingDevice (true);
    }

    ~SettingsPanel() override
    {
        session.getAudio().setChoosingDevice (false);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (ui::theme().border);
        g.fillRect (getLocalBounds().withHeight (1).withY (selector.getBottom()));
    }

    void childBoundsChanged (juce::Component* child) override
    {
        if (child == &selector)
            setSize (getWidth(), selector.getHeight() + themeRowHeight);
    }

    void resized() override
    {
        selector.setBounds (0, 0, getWidth(), selector.getHeight());
        auto bottom = juce::Rectangle<int> (0, selector.getBottom(), getWidth(), themeRowHeight).reduced (ui::space::large, 10);

        // 장치 고르기의 항목 이름 칸과 줄을 맞춘다 (이름은 폭의 35% 앞에서 끝나고, 고르는 칸은 거기서 시작한다).
        const auto controlX = proportionOfWidth (0.35f);
        themeCaption.setJustificationType (juce::Justification::centredRight);
        themeCaption.setBounds (bottom.withRight (controlX - ui::space::tight));
        bottom.setLeft (controlX);
        themeCombo.setBounds (bottom.removeFromLeft (160));
        bottom.removeFromLeft (ui::space::medium);
        themeNote.setBounds (bottom);
    }

private:
    static constexpr int themeRowHeight = 48;

    Session& session;
    juce::AudioDeviceSelectorComponent selector;
    juce::Label themeCaption, themeNote;
    juce::ComboBox themeCombo;
};

/** 창이 앞에 있는데 키보드 포커스가 아무 데도 없거나 창 틀에 가 있으면 main이 되찾는다.
    글자 칸에서 엔터·Esc로 나오거나 그 상태로 다른 창에 다녀오면 그렇게 되는데, 그러면 키가 main에 오지 않아
    Esc(연습 기록에서 고른 구간 풀기 등)가 먹지 않는다. 메뉴나 확인 창이 떠 있을 때는 건드리지 않는다. */
void keepKeyboardFocus (juce::Component& main)
{
    const auto* peer = main.getPeer();

    if (peer == nullptr || ! peer->isFocused() || ! main.isShowing() || juce::Component::getCurrentlyModalComponent() != nullptr)
        return;

    const auto* focused = juce::Component::getCurrentlyFocusedComponent();

    if (focused == nullptr || focused == main.getTopLevelComponent())
        main.grabKeyboardFocus();
}

} // namespace

void useKoreanDeviceSettingsText()
{
    // JUCE는 이 문구들을 TRANS()로 찾는다. 장치 고르기를 만들기 전에 둔다.
    static const char* const pairs[][2] = {
        { "Audio device type:", "장치 종류" },
        { "Output:", "출력" },
        { "Device:", "장치" },
        { "Input:", "입력" },
        { "Sample rate:", "샘플레이트" },
        { "Audio buffer size:", "버퍼 크기" },
        { "Active output channels:", "출력 채널" },
        { "Active input channels:", "입력 채널" },
        { "(no audio output channels found)", "(출력 채널 없음)" },
        { "(no audio input channels found)", "(입력 채널 없음)" },
        { "Active MIDI inputs:", "MIDI 입력" },
        { "No MIDI inputs available", "MIDI 입력 장치 없음" },
        { "MIDI Output:", "MIDI 출력" },
        { "none", "없음" },
        { "Test", "시험음" },
        { "Plays a test tone", "시험음 내기" },
        { "Control Panel", "제어판" },
        { "Opens the device's own control panel", "장치의 제어판 열기" },
        { "Reset Device", "장치 다시 열기" },
        { "Resets the audio interface - sometimes needed after changing a device's properties in its custom control panel",
          "장치 제어판에서 설정을 바꾼 뒤에 필요할 수 있음" },
        { "Show advanced settings...", "고급 설정" },
        { "Bluetooth MIDI", "블루투스 MIDI" },
        { "Scan for bluetooth MIDI devices", "블루투스 MIDI 장치 찾기" },
        { "Error when trying to open audio device!", "오디오 장치를 열지 못했습니다" },
        { "OK", "확인" },
    };

    juce::String text ("language: Korean");

    for (const auto& pair : pairs)
        text << juce::newLine << "\"" << pair[0] << "\" = \"" << ko (pair[1]) << "\"";

    juce::LocalisedStrings::setCurrentMappings (new juce::LocalisedStrings (text, false));
}

//==============================================================================
NoticeBand::NoticeBand()
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

bool NoticeBand::setLines (const juce::StringArray& newLines)
{
    if (newLines == lines)
        return false;

    lines = newLines;
    setTooltip (lines.joinIntoString (juce::newLine));    // 띠가 좁아 끝이 잘린 줄도 전부 읽을 수 있게

    if (lines.isEmpty())
        expanded = false;

    repaint();
    return true;
}

int NoticeBand::getWantedHeight() const
{
    if (lines.isEmpty())
        return 0;

    return expanded ? headerHeight + lines.size() * lineHeight + ui::space::small : headerHeight;
}

void NoticeBand::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    const auto radius = t.radius.chip;

    // 내용 위에 떠 있으므로 불투명한 면에 불티를 살짝 섞고 불티 테두리를 두른다.
    t.elevation.floating.drawForRectangle (g, getLocalBounds().reduced (6));
    g.setColour (t.field.interpolatedWith (t.spark, t.dark ? 0.08f : 0.12f));
    g.fillRoundedRectangle (bounds, radius);
    g.setColour (t.spark.withAlpha (t.dark ? 0.35f : 0.8f));
    g.drawRoundedRectangle (bounds, radius, 1.0f);

    auto area = getLocalBounds().reduced (ui::space::medium, 0);
    auto header = area.removeFromTop (headerHeight);

    ui::icons::draw (g, ui::Icon::warning, header.removeFromLeft (16).toFloat().withSizeKeepingCentre (16.0f, 16.0f), t.warning);
    header.removeFromLeft (ui::space::small);

    const auto toggleText = expanded ? ko ("접기") : ko ("펼치기");
    const auto toggleFont = ui::font (ui::type::caption);
    g.setColour (t.quiet);
    g.setFont (toggleFont);
    g.drawText (toggleText, header.removeFromRight (ui::textWidth (toggleFont, toggleText) + ui::space::small), juce::Justification::centredRight, false);

    const auto title = ko ("문제 ") + juce::String (lines.size()) + ko ("개");
    const auto titleFont = ui::font (ui::type::caption, true);
    g.setColour (t.warning);
    g.setFont (titleFont);
    g.drawText (title, header.removeFromLeft (ui::textWidth (titleFont, title) + ui::space::small), juce::Justification::centredLeft, false);

    g.setColour (t.quiet);
    g.setFont (ui::font (ui::type::caption));

    if (! expanded)
    {
        ui::drawTextLine (g, lines[0], header);
        return;
    }

    area.removeFromLeft (16 + ui::space::small);

    for (const auto& line : lines)
        ui::drawTextLine (g, line, area.removeFromTop (lineHeight));
}

void NoticeBand::mouseUp (const juce::MouseEvent& event)
{
    if (! event.mouseWasClicked() || lines.isEmpty())
        return;

    expanded = ! expanded;

    if (onToggle)
        onToggle();

    repaint();
}

//==============================================================================
MainComponent::MainComponent (const Options& options)
    : session (options)
{
    useKoreanDeviceSettingsText();
    pages[0] = std::make_unique<PlayPage> (session);
    pages[1] = std::make_unique<KitPage> (session);
    pages[2] = std::make_unique<KeysPage> (session);
    pages[3] = std::make_unique<MixerPage> (session);
    pages[4] = std::make_unique<TrackPage> (session);
    pages[5] = std::make_unique<ScorePage> (session);
    pages[6] = std::make_unique<PracticePage> (session);

    for (int i = 0; i < numPages; ++i)
    {
        const auto index = static_cast<std::size_t> (i);
        addChildComponent (*pages[index]);
        pages[index]->showPageNamed = [this] (const juce::String& name) { showPage (pageIndexFromName (name)); };

        ui::setupButton (*this, tabButtons[index], ko (pageTitles[index]), [this, i] { showPage (i); });
        tabButtons[index].setClickingTogglesState (true);
        tabButtons[index].setRadioGroupId (100);
        ui::setButtonKind (tabButtons[index], ui::ButtonKind::tab);
    }

    // 설정은 탭과 떨어진 조용한 버튼이다.
    ui::setupButton (*this, settingsButton, ko ("설정"), [this] { showAudioSettings(); });
    ui::setButtonKind (settingsButton, ui::ButtonKind::quiet);
    settingsButton.setTooltip (ko ("오디오 · MIDI 설정"));

    ui::setupButton (*this, tempoDownButton, ko ("−"), [this] { session.getEngine().setTempo (std::round (session.getEngine().getTempo()) - 1.0f); updateTempoControls(); });
    ui::setupButton (*this, tempoUpButton, "+", [this] { session.getEngine().setTempo (std::round (session.getEngine().getTempo()) + 1.0f); updateTempoControls(); });
    ui::setupButton (*this, tapButton, ko ("탭"), [this] { tapTempoFromButton(); });
    ui::setupButton (*this, metronomeButton, {}, [this]
    {
        session.getEngine().setMetronomeOn (! session.getEngine().isMetronomeOn());
        session.resetTiming();
        updateTempoControls();
    });

    tempoDownButton.setTooltip (ko ("템포 −1"));
    tempoUpButton.setTooltip (ko ("템포 +1"));
    tapButton.setTooltip (ko ("두 번 넘게 눌러 템포 정하기 (F1)"));

    // 트랜스포트(전체 음량, 템포, 메트로놈) 안의 버튼은 한 덩어리로 보이게 바탕 없이 그린다.
    for (auto* button : { &tempoDownButton, &tempoUpButton, &tapButton, &metronomeButton })
        ui::setButtonKind (*button, ui::ButtonKind::quiet);

    ui::setTextStyle (tempoField, ui::Text::number);
    tempoField.onValueChange = [this] (int tempo) { session.getEngine().setTempo (static_cast<float> (tempo)); };
    addAndMakeVisible (tempoField);

    // 전체 음량: 소리에는 바로, 설정 파일에는 마우스를 놓은 뒤에 적는다. 두 번 누르면 기본값.
    addAndMakeVisible (masterSlider);

    // 맨 아래 상태 줄 한 줄: 왼쪽은 킷과 키 배열(그 뒤에 화면의 도구), 오른쪽은 지연과 CPU (자세한 장치 정보는 툴팁)
    ui::setupLabel (*this, statusLabel, {}, ui::Text::caption);
    statusLabel.setColour (juce::Label::textColourId, ui::theme().faint);

    ui::setupLabel (*this, latencyLabel, {}, ui::Text::caption);
    latencyLabel.setFont (ui::numberFont (ui::type::caption));
    latencyLabel.setColour (juce::Label::textColourId, ui::theme().faint);
    latencyLabel.setJustificationType (juce::Justification::centredRight);

    // 윗줄 가운데 상태 등: 돌아가는 일이 있을 때만 보인다 (내용은 다음 단계가 채운다).
    addChildComponent (statusLamp);

    // 창 없는 알림: 맨 위 자식. 알림이 있을 때만 보이고, 그 자리만 차지한다.
    addChildComponent (toastHost);

    // 툴팁을 둥글게 그리도록 투명하게 둔다 (불투명하면 네모 모서리가 남는다).
    tooltips.setOpaque (false);

    // 문제 목록: 화면 내용 아래에 한 줄, 펼치면 내용 위로 겹친다.
    notices.onToggle = [this] { layoutNotices(); };
    addChildComponent (notices);

    session.addChangeListener (this);

    setWantsKeyboardFocus (true);
    setSize (1120, 760);

    showPage (0);
    refreshStatus();
    updateTempoControls();
    startTimerHz (60);
    startuptrace::mark ("pages");
}

MainComponent::~MainComponent()
{
    stopTimer();
    session.removeChangeListener (this);
    settingsDialog.deleteAndZero();

    // 화면들이 세션을 쓰고 있으므로 세션보다 먼저 없앤다.
    for (auto& page : pages)
        page = nullptr;
}

int MainComponent::pageIndexFromName (const juce::String& name)
{
    for (int i = 0; i < numPages; ++i)
        if (name == pageNames[i])
            return i;

    return 0;
}

void MainComponent::showPage (int index)
{
    const auto previous = currentPage;
    currentPage = juce::jlimit (0, numPages - 1, index);

    if (previous != currentPage)
        pages[static_cast<std::size_t> (previous)]->pageHidden();

    for (int i = 0; i < numPages; ++i)
    {
        const auto shown = i == currentPage;
        pages[static_cast<std::size_t> (i)]->setVisible (shown);
        tabButtons[static_cast<std::size_t> (i)].setToggleState (shown, juce::dontSendNotification);
    }

    pages[static_cast<std::size_t> (currentPage)]->pageShown();
    attachStatusTools();
    notices.toFront (false);
    toastHost.toFront (false);
}

void MainComponent::attachStatusTools()
{
    auto* wanted = pages[static_cast<std::size_t> (currentPage)]->getStatusTools();

    if (wanted == statusTools.getComponent())
        return;

    if (auto* old = statusTools.getComponent(); old != nullptr && old->getParentComponent() == this)
        removeChildComponent (old);

    statusTools = wanted;

    if (wanted != nullptr)
        addAndMakeVisible (wanted);

    layoutStatusTools();
}

void MainComponent::layoutStatusTools()
{
    // 상태 줄: [킷 · 키 배열][화면의 도구] ... [끊김][지연 · CPU]. 도구가 있으면 글은 제 폭만큼만 쓴다.
    auto area = statusArea;

    if (area.isEmpty())
        return;

    latencyLabel.setBounds (area.removeFromRight (200));

    if (dropouts > 0)
    {
        const auto text = ko ("끊김 ") + juce::String (dropouts);
        const auto width = ui::textWidth (ui::font (ui::type::caption, true), text) + 16;
        const auto textWidth = ui::textWidth (latencyLabel.getFont(), latencyLabel.getText()) + 8;
        dropoutChip = juce::Rectangle<int> (latencyLabel.getRight() - textWidth - ui::space::small - width,
                                            area.getCentreY() - 10, width, 20);
        area.setRight (dropoutChip.getX() - ui::space::small);
    }
    else
    {
        dropoutChip = {};
    }

    auto* tools = statusTools.getComponent();

    if (tools == nullptr)
    {
        statusLabel.setBounds (area);
        return;
    }

    const auto toolsWidth = juce::jmin (tools->getWidth(), area.getWidth() / 2);
    const auto labelWidth = juce::jmin (ui::textWidth (statusLabel.getFont(), statusLabel.getText()) + 2 * statusLabel.getBorderSize().getLeft() + 4,
                                        area.getWidth() - toolsWidth - ui::space::large);
    statusLabel.setBounds (area.removeFromLeft (juce::jmax (0, labelWidth)));
    area.removeFromLeft (ui::space::large);
    tools->setBounds (area.removeFromLeft (toolsWidth).withSizeKeepingCentre (toolsWidth, ui::size::compact));
}

void MainComponent::paint (juce::Graphics& g)
{
    if (! std::exchange (firstPaintSeen, true))
        startuptrace::mark ("paint");

    const auto& t = ui::theme();
    g.fillAll (t.background);

    // 위아래 띠: edge 면과 안쪽 1px 선
    g.setColour (t.edge);
    g.fillRect (headerBand);
    g.fillRect (statusBand);
    g.setColour (t.line);
    g.fillRect (headerBand.withTop (headerBand.getBottom() - 1));
    g.fillRect (statusBand.withHeight (1));

    // 앱 마크 자리(appMarkArea)는 비워 둔다. 앱 마크(AppMark)가 생기면 여기서 그린다.

    // 트랜스포트: 전체 음량, 템포, 메트로놈을 한 덩어리로
    g.setColour (t.panel);
    g.fillRoundedRectangle (transportArea.toFloat(), t.radius.chip);
    g.setColour (t.line);
    g.drawRoundedRectangle (transportArea.toFloat().reduced (0.5f), t.radius.chip, 1.0f);

    for (const auto x : transportDividers)
        if (x > 0)
            g.fillRect (juce::Rectangle<int> (x, transportArea.getY() + 8, 1, transportArea.getHeight() - 16));

    // 음량 그림
    ui::icons::draw (g, ui::Icon::volume, speakerArea.toFloat().withSizeKeepingCentre (17.0f, 17.0f), t.muted);

    // 끊김 칩: 늦은 콜백이 생기면 불티로
    if (dropouts > 0 && ! dropoutChip.isEmpty())
    {
        const auto chip = dropoutChip.toFloat();
        g.setColour (t.spark.withAlpha (t.dark ? 0.14f : 0.2f));
        g.fillRoundedRectangle (chip, chip.getHeight() * 0.5f);
        g.setColour (t.warning);
        g.setFont (ui::font (ui::type::caption, true));
        g.drawText (ko ("끊김 ") + juce::String (dropouts), dropoutChip, juce::Justification::centred, false);
    }
}

void MainComponent::resized()
{
    auto bounds = getLocalBounds();

    //==============================================================================
    // 윗줄 띠: [마크] [탭] ── [상태 등] ── [음량] [− 120 BPM +] [탭] [메트로놈]  [설정]
    headerBand = bounds.removeFromTop (ui::size::header);
    statusBand = bounds.removeFromBottom (ui::size::status);

    auto header = headerBand.withTrimmedBottom (1).withTrimmedLeft (13).withTrimmedRight (10);
    const auto narrow = getWidth() < 1200;

    appMarkArea = header.removeFromLeft (ui::size::appMark).withSizeKeepingCentre (ui::size::appMark, ui::size::appMark);
    header.removeFromLeft (narrow ? 9 : 13);

    // 탭: 글자 폭에 맞춘 밑줄 탭. 좁은 창에서는 13px 글자와 좁은 여백.
    tabArea = header.withWidth (0);

    for (auto& button : tabButtons)
    {
        ui::setCompact (button, narrow);
        const auto font = ui::font (narrow ? ui::type::body : ui::type::section, true);
        const auto width = ui::textWidth (font, button.getButtonText()) + 2 * (narrow ? 8 : 11);
        button.setBounds (header.removeFromLeft (width));
        tabArea = tabArea.getUnion (button.getBounds());
    }

    settingsButton.setBounds (header.removeFromRight (ui::textWidth (ui::buttonFont (settingsButton), settingsButton.getButtonText()) + 24)
                                  .withSizeKeepingCentre (ui::textWidth (ui::buttonFont (settingsButton), settingsButton.getButtonText()) + 24, ui::size::control));
    header.removeFromRight (ui::space::small);

    // 트랜스포트 안의 고정 폭. 음량 슬라이더는 남는 자리를 쓰고, 좁으면 값 상자를 뺀다.
    constexpr int pad = ui::space::tight;
    const auto tempoText = ui::textWidth (ui::numberFont (ui::type::number, true), "300 BPM") + 16;    // 꼬리표 안쪽 여백 5 + 5
    const auto tapWidth = ui::textWidth (ui::buttonFont (tapButton), tapButton.getButtonText()) + 20;
    const auto metronomeWidth = ui::textWidth (ui::font (ui::type::body), ko ("메트로놈 ●")) + 24;
    const auto speakerWidth = pad + ui::space::small + 17 + ui::space::tight;
    const auto tempoGroupWidth = ui::space::small + 1 + ui::space::small
                               + 26 + tempoText + 26 + ui::space::tight + tapWidth
                               + ui::space::small + 1 + ui::space::small
                               + metronomeWidth;
    const auto fixedWidth = speakerWidth + tempoGroupWidth + pad;
    constexpr int minSlider = 72, sliderWithValue = 150, fullSlider = 200;

    // 상태 등이 쓸 자리를 남기고 음량 슬라이더를 넓힌다.
    const auto lampWidth = statusLamp.isActive() ? juce::jmin (statusLamp.getIdealWidth(), 260) : 0;
    const auto sliderWidth = juce::jlimit (minSlider, fullSlider, header.getWidth() - fixedWidth - lampWidth - 3 * ui::space::large);
    masterSlider.setValueBoxShown (sliderWidth >= sliderWithValue);

    transportArea = header.removeFromRight (fixedWidth + sliderWidth).withSizeKeepingCentre (fixedWidth + sliderWidth, 36);

    auto transport = transportArea.reduced (pad);
    transport.removeFromLeft (ui::space::small);
    speakerArea = transport.removeFromLeft (17);
    transport.removeFromLeft (ui::space::tight);
    masterSlider.setBounds (transport.removeFromLeft (sliderWidth));
    transport.removeFromLeft (ui::space::small);
    transportDividers[0] = transport.getX();
    transport.removeFromLeft (ui::space::small + 1);
    tempoDownButton.setBounds (transport.removeFromLeft (26));
    tempoField.setBounds (transport.removeFromLeft (tempoText));
    tempoUpButton.setBounds (transport.removeFromLeft (26));
    transport.removeFromLeft (ui::space::tight);
    tapButton.setBounds (transport.removeFromLeft (tapWidth));
    transport.removeFromLeft (ui::space::small);
    transportDividers[1] = transport.getX();
    transport.removeFromLeft (ui::space::small + 1);
    metronomeButton.setBounds (transport);

    // 상태 등: 탭과 트랜스포트 사이 가운데 (창 가운데에 가깝게)
    header.removeFromLeft (tabArea.getRight() - header.getX() + ui::space::large);
    header.removeFromRight (ui::space::large);

    if (lampWidth > 0 && header.getWidth() > 80)
    {
        const auto width = juce::jmin (lampWidth, header.getWidth());
        const auto centre = juce::jlimit (header.getX() + width / 2, header.getRight() - width / 2, getWidth() / 2);
        statusLamp.setBounds (juce::Rectangle<int> (width, ui::size::lamp).withCentre ({ centre, headerBand.getCentreY() }));
    }
    else
    {
        statusLamp.setBounds ({});
    }

    // 창 없는 알림: 윗줄 바로 아래 가운데
    toastHost.setAnchor ({ getWidth() / 2, headerBand.getBottom() }, getWidth() - 96);

    //==============================================================================
    // 아래: 상태 줄 한 줄
    statusArea = statusBand.withTrimmedTop (1).reduced (ui::space::large, 0);
    layoutStatusTools();

    contentArea = bounds.reduced (ui::space::large, ui::space::medium);
    layoutNotices();
}

void MainComponent::layoutNotices()
{
    // 문제가 있으면 화면 내용을 접은 띠만큼 줄여, 띠가 아래 줄(반주 줄, 킷의 추가·삭제 등)을 가리지 않게 한다.
    // 펼치면 띠만 위로 자라 내용 위에 겹친다. 그동안 띠가 덮은 자리는 입력 스레드가 치지 않는다 (MouseRouter::visibleScreenArea).
    const auto height = notices.getWantedHeight();
    notices.setVisible (height > 0);

    auto pageArea = contentArea;

    if (height > 0)
    {
        notices.setBounds (contentArea.withTop (contentArea.getBottom() - height));
        pageArea.removeFromBottom (NoticeBand::headerHeight + ui::space::small);
    }

    for (auto& page : pages)
        if (page != nullptr)
            page->setBounds (pageArea);
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    // Esc는 보고 있는 화면에 먼저 넘긴다 (연습 기록에서 고른 구간 풀기).
    if (key == juce::KeyPress::escapeKey)
        pages[static_cast<std::size_t> (currentPage)]->escapePressed();
    else
        pages[static_cast<std::size_t> (currentPage)]->shortcutPressed (key);

    // 연주 키는 입력 스레드가 직접 받는다. 여기서는 키가 다른 곳으로 흘러가
    // 포커스가 옮겨지거나 경고음이 나지 않도록 모두 삼킨다.
    return true;
}

void MainComponent::parentHierarchyChanged()
{
    // 이 창이 맨 앞에 있을 때만 연주되게 한다. 설정 창이 떠 있는 동안에는 치지 않는다.
    if (auto* peer = getPeer())
        session.getKeyboard().setActiveWindow (peer->getNativeHandle());
}

void MainComponent::changeListenerCallback (juce::ChangeBroadcaster*)
{
    refreshStatus();
    updateTempoControls();
}

void MainComponent::updateTempoControls()
{
    auto& engine = session.getEngine();
    tempoField.setValue (juce::roundToInt (engine.getTempo()));

    const auto on = engine.isMetronomeOn();
    metronomeButton.setButtonText (on ? (beatFlashTicks > 0 ? ko ("메트로놈 ●") : ko ("메트로놈 ○")) : ko ("메트로놈"));
    metronomeButton.setToggleState (on, juce::dontSendNotification);    // 켜져 있으면 켜진 모양으로 그린다
}

void MainComponent::restoreWindowState (juce::ResizableWindow& window)
{
    if (const auto saved = session.getSetting ("window", {}).toString(); saved.isNotEmpty())
        window.restoreWindowStateFromString (saved);
}

void MainComponent::saveWindowState (juce::ResizableWindow& window)
{
    session.setSetting ("window", window.getWindowStateAsString());
}

void MainComponent::tapTempoFromButton()
{
    // 버튼을 두 번 이상 누른 간격으로 템포를 정한다. (키로 누르는 탭 템포는 연주 로직이 따로 계산한다)
    const auto now = juce::Time::currentTimeMillis();
    const auto elapsed = now - lastButtonTapMs;
    lastButtonTapMs = now;

    if (elapsed >= 200 && elapsed <= 2000)
        session.getEngine().setTempo (60000.0f / static_cast<float> (elapsed));

    updateTempoControls();
}

void MainComponent::refreshStatus()
{
    auto& audio = session.getAudio();

    // 왼쪽: 킷 이름 · 키 배열 이름
    juce::String text;

    if (const auto* kit = session.getKit())
    {
        const auto mapping = session.getMapping();
        text << fromUtf8 (kit->name) << ui::separator() << (mapping != nullptr ? fromUtf8 (mapping->name) : ko ("키 배열 없음"));

        // 믹서에서 건 뮤트·솔로는 화면을 떠나도 남는다. 소리가 안 나는 까닭을 여기서 볼 수 있게 한다.
        auto mutedPads = 0, soloPads = 0;

        for (int pad = 0; pad < static_cast<int> (kit->pads.size()); ++pad)
        {
            mutedPads += session.isPadMuted (pad) ? 1 : 0;
            soloPads += session.isPadSolo (pad) ? 1 : 0;
        }

        if (soloPads > 0)
            text << ui::separator() << ko ("솔로 ") << soloPads;

        if (mutedPads > 0)
            text << ui::separator() << ko ("뮤트 ") << mutedPads;
    }
    else
    {
        text << ko ("킷 없음");
    }

    if (audio.isRecording())
        text << ui::separator() << ko ("● 녹음 중");

    if (session.isScoreRecording())
        text << ui::separator() << ko ("● ") << scorecontrols::recordingText (session);

    if (session.isVideoMarking())
        text << ui::separator() << ko ("● 녹화 중");
    else if (session.isMakingVideo())
        text << ui::separator() << ko ("영상 만드는 중 ") << ui::formatPercent (session.getVideoProgress() * 100.0);

    // 글자 입력 칸에 커서가 있으면 연주가 멈춘다. 넓은 칸은 칸 안에 알리고, 좁은 칸(값 상자 등)은 여기에 적는다.
    if (auto* editor = dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent());
        editor != nullptr && editor->getWidth() < ui::typingHintMinWidth)
        text << ui::separator() << ui::typingHint();

    if (text != statusLabel.getText())
    {
        statusLabel.setText (text, juce::dontSendNotification);

        if (statusTools != nullptr)
            layoutStatusTools();    // 도구가 글 바로 뒤에 붙으므로 글 폭이 바뀌면 다시 놓는다
    }

    // 오른쪽: 버퍼 지연과 CPU. 장치 이름, 샘플레이트, 버퍼 크기는 툴팁으로.
    const auto status = audio.getStatus();
    juce::String latency;

    if (status.open && status.sampleRate > 0.0)
        latency << juce::String (1000.0 * status.bufferSize / status.sampleRate, 1) << "ms";
    else
        latency << ko ("장치 없음");

    latency << "  ·  CPU " << juce::roundToInt (audio.getCpuUsage() * 100.0) << "%";
    latencyLabel.setText (latency, juce::dontSendNotification);
    latencyLabel.setTooltip (ko ("출력: ") + audio.describe() + ui::separator() + ko ("늦은 콜백 ") + juce::String (audio.getLateCallbackCount()));

    // 끊김: 켜고 2초 뒤부터 생긴 늦은 콜백 수
    if (lateCallbackBaseline < 0 && tick >= 120)
        lateCallbackBaseline = audio.getLateCallbackCount();

    const auto nowDropouts = lateCallbackBaseline >= 0 ? juce::jmax (0, audio.getLateCallbackCount() - lateCallbackBaseline) : 0;

    if (nowDropouts != dropouts)
    {
        dropouts = nowDropouts;
        resized();
        repaint();
    }

    // 문제 목록: 오디오와 키보드 오류를 먼저, 그다음 파일을 읽으며 생긴 경고.
    juce::StringArray lines;

    if (session.getAudioError().isNotEmpty())
        lines.add (ko ("오디오 장치: ") + session.getAudioError());

    if (! session.isKeyboardRegistered())
        lines.add (ko ("키보드 직접 입력을 시작하지 못했습니다."));

    if (session.hasGivenUpMouseTakeover())
        lines.add (ko ("마우스 클릭 자리가 맞지 않아 예전 방식으로 받습니다 (조금 늦을 수 있음)."));

    lines.addArray (session.getMessages());

    if (lines.size() > maxMessageLines)
    {
        const auto hidden = lines.size() - (maxMessageLines - 1);
        lines.removeRange (maxMessageLines - 1, hidden);
        lines.add (ko ("그 밖에 ") + juce::String (hidden) + ko ("개"));
    }

    if (notices.setLines (lines))
        layoutNotices();
}

void MainComponent::showAudioSettings()
{
    if (settingsDialog != nullptr)
    {
        settingsDialog->toFront (true);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (new SettingsPanel (session));
    options.dialogTitle = ko ("설정");    // 오디오 · MIDI 장치와 화면 테마. 윗줄 버튼 이름과 같게
    options.dialogBackgroundColour = ui::theme().background;
    options.componentToCentreAround = this;
    options.escapeKeyTriggersCloseButton = true;
    options.useNativeTitleBar = true;
    options.resizable = false;
    settingsDialog = options.launchAsync();
}

void MainComponent::writeStartupLog()
{
    startuptrace::mark ("ready");    // 처음 그린 뒤 메시지 루프가 도는 때: 이제 쓸 수 있다

    const auto file = session.getStartupLogFile();

    if (file == juce::File())
        return;

    // 한 줄에 한 번의 실행. ms는 프로세스가 만들어진 뒤로 흐른 시간이다.
    auto* times = new juce::DynamicObject();

    for (const auto& mark : startuptrace::marks())
        times->setProperty (juce::Identifier (juce::String (mark.name)), std::round (mark.ms * 10.0) / 10.0);

    auto* line = new juce::DynamicObject();
    line->setProperty ("at", juce::Time::getCurrentTime().formatted ("%Y-%m-%d %H:%M:%S"));
    line->setProperty ("build", juce::File::getSpecialLocation (juce::File::currentExecutableFile).getLastModificationTime().formatted ("%Y-%m-%d %H:%M"));
    line->setProperty ("sinceBoot", juce::roundToInt (startuptrace::secondsSinceBoot()));

    if (auto* device = session.getAudio().getDeviceManager().getCurrentAudioDevice())
        line->setProperty ("audio", device->getTypeName() + ", " + juce::String (device->getCurrentBufferSizeSamples()) + " samples");

    // 이때까지 돈 오디오 콜백 수. 0이 아니면 소리가 이미 나오고 있다.
    line->setProperty ("callbacks", session.getAudio().getCallbackCount());

    line->setProperty ("kit", session.getKitFolderName());
    line->setProperty ("samples", session.getKitStats().numSamples);
    line->setProperty ("ms", juce::var (times));

    file.getParentDirectory().createDirectory();
    const auto format = juce::JSON::FormatOptions().withSpacing (juce::JSON::Spacing::singleLine).withMaxDecimalPlaces (1);
    file.appendText (juce::JSON::toString (juce::var (line), format) + "\n", false, false, "\n");
}

void MainComponent::timerCallback()
{
    if (firstPaintSeen && ! std::exchange (startupLogged, true))
        writeStartupLog();

    session.poll();

    // 글자를 입력하는 칸에 커서가 있는 동안에는 키를 눌러도 연주하지 않는다.
    session.setPlayingSuspended (dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr);
    keepKeyboardFocus (*this);

    pages[static_cast<std::size_t> (currentPage)]->tick();

    // 메트로놈 박에 맞춰 버튼의 점을 잠깐 채운다.
    if (const auto beats = session.getEngine().getBeatCount(); beats != seenBeatCount)
    {
        seenBeatCount = beats;
        beatFlashTicks = 6;
        updateTempoControls();
    }
    else if (beatFlashTicks > 0 && --beatFlashTicks == 0)
    {
        updateTempoControls();
    }

    ++tick;

    if (tick % 12 == 0)
    {
        refreshStatus();
        updateTempoControls();    // 키로 템포나 메트로놈을 바꿨을 때 화면에 반영한다

        // 받아 적기가 저절로 끝났는데(곡이 끝남) 악보를 만들지 못했으면 어느 화면에서든 알린다.
        if (const auto message = session.takeRecordingMessage(); message.isNotEmpty())
            ui::showMessage (ko ("악보를 만들지 못했습니다"), message);
    }

    // 창이 다시 만들어져 핸들이 바뀌는 경우에 대비해 주기적으로 맞춰 둔다.
    if (tick % 30 == 0)
        parentHierarchyChanged();
}
