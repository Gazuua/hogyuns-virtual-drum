#include "MainComponent.h"

#include "AppMark.h"
#include "Documents.h"
#include "KeysPage.h"
#include "KitPage.h"
#include "MixerPage.h"
#include "PlayPage.h"
#include "PracticePage.h"
#include "ScoreControls.h"
#include "ScorePage.h"
#include "Shortcuts.h"
#include "StartupTrace.h"
#include "TrackPage.h"
#include "UpdatePanel.h"

namespace
{

constexpr int maxMessageLines = 5;

const char* const pageNames[MainComponent::numPages] = { "play", "kit", "keys", "mixer", "track", "score", "practice" };
const char* const pageTitles[MainComponent::numPages] = { "연주", "킷", "키 배열", "믹서", "반주 · 녹음", "악보", "연습 기록" };

//==============================================================================
// 윗줄 오른쪽 묶음의 치수. 좁은 창에서는 아래 plans의 차례대로 줄인다.
constexpr int lampReserve = 170;     // 상태 등 자리로 늘 남겨 두는 폭 (상태 등이 뜨고 져도 윗줄이 움직이지 않게)
constexpr int lampMaxWidth = 320;
constexpr int groupGap = ui::space::large;
constexpr int stepWidth = 26;        // 템포 [−] [+]
constexpr int valueBoxWidth = MasterGainSlider::valueBoxWidth;    // 음량 값 "×1.60"
constexpr int maxMetronomeDots = 8;
constexpr int dotSize = 5, dotGap = 4;

struct RightPlan
{
    int slider;
    bool valueBox, tapShort, tapShown, bpmShown;
};

// 넓은 창부터: 음량 슬라이더를 줄이고, [탭 템포]를 [탭]으로, 음량 값을 빼고,
// 가장 좁으면(1000px쯤) [탭 템포]와 "BPM"도 뺀다 (탭 템포는 키 배열의 키로, 템포는 툴팁으로).
// 슬라이더는 64px 아래로 줄이지 않는다 (0 ~ 3을 끌 길이가 남게).
constexpr RightPlan rightPlans[] = { { 120, true, false, true, true },
                                     { 96, true, false, true, true },
                                     { 80, true, true, true, true },
                                     { 64, true, true, true, true },
                                     { 64, false, true, true, true },
                                     { 64, false, true, false, false } };

int dotsWidth (int beats)
{
    beats = juce::jlimit (1, maxMetronomeDots, beats);
    return beats * dotSize + (beats - 1) * dotGap;
}

//==============================================================================
/** 장치 고르기 안의 목록 글을 한국어로 바꾼다. 항목의 번호(id)는 그대로라 JUCE가 고른 값을 읽는 데는 영향이 없다.
    JUCE가 목록을 다시 만들거나 영어 글로 고른 칸을 맞추면(setText) 다시 바꾸고 번호로 고른다. */
void translateDeviceCombos (juce::Component& parent, const juce::ComboBox* skip)
{
    for (auto* child : parent.getChildren())
    {
        if (auto* combo = dynamic_cast<juce::ComboBox*> (child); combo != nullptr && combo != skip)
        {
            for (int i = 0; i < combo->getNumItems(); ++i)
                if (const auto text = combo->getItemText (i), korean = koreanDeviceText (text); korean != text)
                    combo->changeItemText (combo->getItemId (i), korean);

            // JUCE는 고른 칸을 영어 글로 맞춘다 (그러면 번호가 0이 된다). 글 앞의 숫자가 곧 번호다 (버퍼 크기, 샘플레이트).
            if (const auto shown = combo->getText(); combo->getSelectedId() == 0 && shown.isNotEmpty() && koreanDeviceText (shown) != shown)
                if (const auto id = shown.getIntValue(); id > 0 && combo->indexOfItemId (id) >= 0)
                    combo->setSelectedId (id, juce::dontSendNotification);
        }

        translateDeviceCombos (*child, skip);
    }
}

/** 단축키 목록 (설정 창). 키 하나에 한 줄. 드럼 키와 겹쳐 꺼진 것은 옅게 "꺼짐 (까닭)"을 붙인다. */
class ShortcutList final : public juce::Component
{
public:
    void setRows (std::vector<shortcuts::Row> newRows)
    {
        rows = std::move (newRows);
        repaint();
    }

    int getWantedHeight() const
    {
        juce::String section;
        auto height = 0;

        for (const auto& row : rows)
        {
            if (row.section != section)
            {
                section = row.section;
                height += sectionHeight;
            }

            height += rowHeight;
        }

        return height;
    }

    /** 한 줄에 다 들어가지 않는 줄의 키, 묶음 제목 (검사용: 넘치면 끝이 줄임표로 잘린다). */
    juce::StringArray getClippedRows() const
    {
        juce::StringArray clipped;

        for (const auto& row : rows)
        {
            if (ui::textWidth (ui::numberFont (ui::type::body, true), row.keys) > keysWidth
                || ui::textWidth (ui::font (ui::type::body), lineText (row)) > getWidth() - keysWidth)
                clipped.add (row.keys);

            if (titleWidth (row) + noteWidth (row) > getWidth())
                clipped.addIfNotAlreadyThere (row.section);
        }

        return clipped;
    }

    void paint (juce::Graphics& g) override
    {
        const auto& t = ui::theme();
        auto area = getLocalBounds();
        juce::String section;

        for (const auto& row : rows)
        {
            if (row.section != section)
            {
                section = row.section;
                auto header = area.removeFromTop (sectionHeight).withTrimmedTop (8);
                g.setColour (t.muted);
                g.setFont (titleFont());
                g.drawText (section, header, juce::Justification::centredLeft, false);

                // 꼬리말: 제목 뒤에 옅게
                if (row.sectionNote.isNotEmpty())
                {
                    g.setColour (t.faint);
                    g.setFont (noteFont());
                    g.drawText (noteText (row), header.withTrimmedLeft (titleWidth (row)), juce::Justification::centredLeft, false);
                }
            }

            auto line = area.removeFromTop (rowHeight);
            const auto keys = line.removeFromLeft (keysWidth);
            g.setFont (ui::numberFont (ui::type::body, true));
            g.setColour (row.off ? t.faint : t.text);
            ui::drawTextLine (g, row.keys, keys);

            g.setFont (ui::font (ui::type::body));
            g.setColour (row.off ? t.faint : t.quiet);
            ui::drawTextLine (g, lineText (row), line);
        }
    }

private:
    static juce::String lineText (const shortcuts::Row& row)
    {
        return row.off ? row.what + ko ("  ·  꺼짐 (") + row.why + ")" : row.what;
    }

    static juce::Font titleFont()    { return ui::font (ui::type::caption, true); }
    static juce::Font noteFont()     { return ui::font (ui::type::caption); }
    static juce::String noteText (const shortcuts::Row& row)    { return row.sectionNote.isEmpty() ? juce::String() : ui::separator() + row.sectionNote; }
    static int titleWidth (const shortcuts::Row& row)           { return ui::textWidth (titleFont(), row.section); }
    static int noteWidth (const shortcuts::Row& row)            { return row.sectionNote.isEmpty() ? 0 : ui::textWidth (noteFont(), noteText (row)); }

    static constexpr int rowHeight = 24, sectionHeight = 30, keysWidth = 170;
    std::vector<shortcuts::Row> rows;
};

/** 설정 창: [소리 장치 | 화면 | 단축키 | 업데이트]. 소리 장치는 JUCE의 장치 고르기에 한국어 목록을 씌운 것이다. */
class SettingsPanel final : public juce::Component,
                            private juce::Timer
{
public:
    SettingsPanel (Session& sessionToUse, int firstTab)
        : session (sessionToUse),
          selector (session.getAudio().getDeviceManager(),
                    0, 0,     // 입력은 쓰지 않는다
                    2, 2,     // 출력은 스테레오
                    true, false, true, false)
    {
        ui::setupSegmented (*this, tabs, { ko ("소리 장치"), ko ("화면"), ko ("단축키"), ko ("업데이트") }, 300, [this] (int index) { showTab (index); });

        // 출력 장치와 함께 MIDI 입력 장치도 고른다. 켜 둔 MIDI 장치의 노트로 패드를 칠 수 있다.
        // 장치 고르기는 내용에 맞춰 스스로 높이를 바꾸므로 창도 따라 바꾼다(childBoundsChanged).
        selector.setSize (panelWidth, 420);
        addChildComponent (selector);
        useKoreanDeviceTypes();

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

        const auto mapping = session.getMapping();
        shortcutList.setRows (shortcuts::rows (mapping.get()));
        addChildComponent (shortcutList);
        ui::setupLabel (*this, shortcutNote, ko ("드럼 키와 겹치는 키는 꺼짐 (연주가 먼저). 키 배열은 키 배열 화면에서 바꿈"), ui::Text::caption);

        addChildComponent (updatePanel);

        // 이 창에서 바꾼 장치가 사용자가 고른 장치다. 그동안 장치 되살리기는 쉰다.
        session.getAudio().setChoosingDevice (true);

        showTab (juce::jlimit (0, 3, firstTab));
        updateSize();
        startTimerHz (10);
    }

    ~SettingsPanel() override
    {
        stopTimer();
        session.getAudio().setChoosingDevice (false);
    }

    void paint (juce::Graphics& g) override
    {
        g.setColour (ui::theme().line);
        g.fillRect (getLocalBounds().withHeight (1).withY (tabRowHeight - 1));
    }

    void childBoundsChanged (juce::Component* child) override
    {
        if (child == &selector)
            updateSize();
    }

    void resized() override
    {
        auto row = getLocalBounds().removeFromTop (tabRowHeight).reduced (ui::space::large, 0);
        auto x = row.getX();

        for (auto& tab : tabs)
        {
            const auto width = ui::idealButtonWidth (tab);
            tab.setBounds (juce::Rectangle<int> (x, 0, width, ui::size::control).withCentre ({ x + width / 2, row.getCentreY() }));
            x += width;
        }

        auto content = getLocalBounds().withTrimmedTop (tabRowHeight);
        selector.setBounds (content.withHeight (selector.getHeight()));

        // 화면: 장치 고르기의 항목 이름 칸과 줄을 맞춘다 (이름은 폭의 35% 앞에서 끝나고, 고르는 칸은 거기서 시작한다).
        auto theme = content.withHeight (themeRowHeight).reduced (ui::space::large, 10).withTrimmedTop (ui::space::medium);
        const auto controlX = proportionOfWidth (0.35f);
        themeCaption.setJustificationType (juce::Justification::centredRight);
        themeCaption.setBounds (theme.withRight (controlX - ui::space::tight));
        theme.setLeft (controlX);
        themeCombo.setBounds (theme.removeFromLeft (160));
        theme.removeFromLeft (ui::space::medium);
        themeNote.setBounds (theme);

        auto list = content.reduced (ui::space::xlarge, ui::space::small);
        shortcutNote.setBounds (list.removeFromBottom (36));
        shortcutList.setBounds (list.withHeight (shortcutList.getWantedHeight()));
        updatePanel.setBounds (content.withHeight (UpdatePanel::wantedHeight));
    }

private:
    void showTab (int index)
    {
        currentTab = index;

        for (int i = 0; i < static_cast<int> (tabs.size()); ++i)
            tabs[static_cast<std::size_t> (i)].setToggleState (i == index, juce::dontSendNotification);

        selector.setVisible (index == 0);

        for (auto* part : std::initializer_list<juce::Component*> { &themeCaption, &themeCombo })
            part->setVisible (index == 1);

        themeNote.setVisible (index == 1 && ui::themeIds()[themeCombo.getSelectedItemIndex()] != ui::theme().id);
        shortcutList.setVisible (index == 2);
        shortcutNote.setVisible (index == 2);
        updatePanel.setVisible (index == 3);
        updateSize();
    }

    /** 칸마다 그 내용의 높이로 (창도 따라 바뀐다). */
    void updateSize()
    {
        auto contentHeight = 0;

        switch (currentTab)
        {
            case 0:   contentHeight = selector.getHeight(); break;
            case 1:   contentHeight = themeRowHeight + ui::space::large; break;
            case 3:   contentHeight = UpdatePanel::wantedHeight; break;
            default:  contentHeight = shortcutList.getWantedHeight() + 2 * ui::space::small + 36; break;
        }

        setSize (panelWidth, tabRowHeight + juce::jmax (contentHeight, minContentHeight));
    }

    /** 장치 종류 목록: JUCE의 칸은 영어 이름으로 고른 것을 맞추므로(setText) 글을 바꾸면 고르기가 깨진다.
        그 칸은 숨기고 같은 자리에 한국어 칸을 두어, 고르면 JUCE 칸을 번호로 고른다. */
    void useKoreanDeviceTypes()
    {
        const auto& types = session.getAudio().getDeviceManager().getAvailableDeviceTypes();

        for (auto* child : selector.getChildren())
        {
            auto* combo = dynamic_cast<juce::ComboBox*> (child);

            if (combo == nullptr || combo->getNumItems() != types.size() || types.isEmpty()
                || combo->getItemText (0) != types.getFirst()->getTypeName())
                continue;

            originalTypes = combo;
            break;
        }

        if (originalTypes == nullptr)
            return;

        for (int i = 0; i < originalTypes->getNumItems(); ++i)
            koreanTypes.addItem (koreanDeviceText (originalTypes->getItemText (i)), originalTypes->getItemId (i));

        koreanTypes.setTooltip (ko ("공유 모드: 다른 프로그램과 함께 소리를 냄. 독점 모드: 지연이 가장 짧고, 켜 둔 동안 다른 프로그램 소리는 이 장치로 안 나옴"));
        ui::noFocus (koreanTypes);
        koreanTypes.onChange = [this]
        {
            if (originalTypes != nullptr && koreanTypes.getSelectedId() != originalTypes->getSelectedId())
                originalTypes->setSelectedId (koreanTypes.getSelectedId(), juce::sendNotificationSync);
        };

        selector.addAndMakeVisible (koreanTypes);
        typeLabel.setText (ko ("장치 종류"), juce::dontSendNotification);
        typeLabel.setJustificationType (juce::Justification::centredRight);
        typeLabel.attachToComponent (&koreanTypes, true);
        originalTypes->setVisible (false);
        timerCallback();
    }

    void timerCallback() override
    {
        if (originalTypes != nullptr)
        {
            if (koreanTypes.getBounds() != originalTypes->getBounds())
                koreanTypes.setBounds (originalTypes->getBounds());

            if (koreanTypes.getSelectedId() != originalTypes->getSelectedId() && originalTypes->getSelectedId() > 0)
                koreanTypes.setSelectedId (originalTypes->getSelectedId(), juce::dontSendNotification);
        }

        translateDeviceCombos (selector, originalTypes.getComponent());
    }

    static constexpr int panelWidth = 560, tabRowHeight = 52, themeRowHeight = 64, minContentHeight = 120;

    Session& session;
    int currentTab = 0;
    std::array<juce::TextButton, 4> tabs;
    juce::AudioDeviceSelectorComponent selector;
    juce::Component::SafePointer<juce::ComboBox> originalTypes;
    juce::ComboBox koreanTypes;
    juce::Label typeLabel;
    juce::Label themeCaption, themeNote, shortcutNote;
    juce::ComboBox themeCombo;
    ShortcutList shortcutList;
    UpdatePanel updatePanel { session };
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

bool isTyping()
{
    return dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent()) != nullptr;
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
        { "Hide advanced settings", "고급 설정 접기" },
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

std::unique_ptr<juce::Component> makeSettingsPanel (Session& session, int tab)
{
    return std::make_unique<SettingsPanel> (session, tab);
}

juce::StringArray getClippedShortcutRows (juce::Component& settingsPanel, const hvd::Mapping* mapping)
{
    for (auto* child : settingsPanel.getChildren())
    {
        if (auto* list = dynamic_cast<ShortcutList*> (child))
        {
            list->setRows (shortcuts::rows (mapping));
            return list->getClippedRows();
        }
    }

    return { "no shortcut list" };
}

juce::String koreanDeviceText (const juce::String& text)
{
    // 장치 종류: WASAPI의 세 방식
    if (text == "Windows Audio")                      return ko ("공유 모드");
    if (text == "Windows Audio (Low Latency Mode)")   return ko ("저지연 공유 모드");
    if (text == "Windows Audio (Exclusive Mode)")     return ko ("독점 모드");

    // 버퍼: "144 samples (3.0 ms)" → "144샘플 · 3.0ms"
    if (text.contains (" samples (") && text.endsWith (" ms)"))
        return text.upToFirstOccurrenceOf (" ", false, false) + ko ("샘플 · ")
             + text.fromFirstOccurrenceOf ("(", false, false).upToFirstOccurrenceOf (" ms)", false, false) + "ms";

    // 샘플레이트: "48000 Hz" → "48000Hz"
    if (text.endsWith (" Hz") && text.dropLastCharacters (3).containsOnly ("0123456789"))
        return text.dropLastCharacters (3) + "Hz";

    return text;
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
    const auto radius = expanded ? t.radius.card : bounds.getHeight() * 0.5f;    // 접으면 알림과 같은 알약

    // 불투명한 면에 불티를 살짝 섞고 불티 테두리를 두른다.
    g.setColour (t.field.interpolatedWith (t.spark, t.dark ? 0.08f : 0.12f));
    g.fillRoundedRectangle (bounds, radius);
    g.setColour (t.spark.withAlpha (t.dark ? 0.45f : 0.8f));
    g.drawRoundedRectangle (bounds, radius, 1.0f);

    auto area = getLocalBounds().reduced (ui::space::large, 0);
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
MainComponent::DocumentsLabel::DocumentsLabel()
{
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    ui::noFocus (*this);
}

void MainComponent::DocumentsLabel::setClickable (bool shouldClick)
{
    if (clickable == shouldClick)
        return;

    clickable = shouldClick;
    setMouseCursor (clickable ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
    updateTooltip();
    setColour (juce::Label::textColourId, ui::theme().faint);
}

void MainComponent::DocumentsLabel::setTruncated (bool isTruncated)
{
    if (truncated != isTruncated)
    {
        truncated = isTruncated;
        updateTooltip();
    }
}

void MainComponent::DocumentsLabel::updateTooltip()
{
    // 글이 줄었으면 툴팁 첫 줄에 전부 적는다.
    const auto what = clickable ? ko ("눌러서 킷 · 키 배열 바꾸기") : ko ("킷 · 키 배열 (킷 · 키 배열 화면에서 바꿈)");
    setTooltip (truncated ? getText() + "\n" + what : what);
}

void MainComponent::DocumentsLabel::mouseEnter (const juce::MouseEvent&)
{
    if (clickable)
        setColour (juce::Label::textColourId, ui::theme().text);
}

void MainComponent::DocumentsLabel::mouseExit (const juce::MouseEvent&)
{
    setColour (juce::Label::textColourId, ui::theme().faint);
}

void MainComponent::DocumentsLabel::mouseUp (const juce::MouseEvent& event)
{
    if (clickable && event.mouseWasClicked() && onClick != nullptr)
        onClick();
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

    //==============================================================================
    // 윗줄 오른쪽: [음량 ━━ ×1.60] [− 120 BPM +] [탭 템포] [○ 메트로놈 ····] [톱니]
    addAndMakeVisible (masterSlider);
    masterSlider.setColour (juce::Slider::textBoxBackgroundColourId, juce::Colours::transparentBlack);    // 값은 테두리 없는 글자
    masterSlider.setColour (juce::Slider::textBoxOutlineColourId, juce::Colours::transparentBlack);
    masterSlider.setColour (juce::Slider::textBoxTextColourId, ui::theme().muted);

    ui::setupButton (*this, tempoDownButton, {}, [this] { session.getEngine().setTempo (std::round (session.getEngine().getTempo()) - 1.0f); updateTempoControls(); });
    ui::setupButton (*this, tempoUpButton, {}, [this] { session.getEngine().setTempo (std::round (session.getEngine().getTempo()) + 1.0f); updateTempoControls(); });
    tempoDownButton.setTooltip (ko ("템포 −1"));
    tempoUpButton.setTooltip (ko ("템포 +1"));

    ui::setTextStyle (tempoField, ui::Text::number);
    tempoField.setBorderSize ({ 0, 2, 0, 2 });
    tempoField.setJustificationType (juce::Justification::centredRight);    // "BPM"이 바로 뒤에 붙는다
    tempoField.setTooltip (ko ("템포: 끌어서 바꾸기, 두 번 눌러 적기"));
    tempoField.onValueChange = [this] (int tempo) { session.getEngine().setTempo (static_cast<float> (tempo)); };
    addAndMakeVisible (tempoField);

    // [탭]은 화면 탭과 헷갈리므로 "탭 템포"라 적는다. 좁은 창에서는 초시계 아이콘만.
    ui::setupButton (*this, tapButton, ko ("탭 템포"), [this] { tapTempoFromButton(); });
    ui::setButtonKind (tapButton, ui::ButtonKind::quiet);

    // 메트로놈: 글자 + 스위치 + 박 점. 박 점은 켜져 있을 때만 돌고, 꺼지면 옅게 멈춰 있다
    // (켜고 꺼도 칩의 폭이 같아 윗줄이 움직이지 않는다). 카운트인의 박은 상태 등에만 보인다.
    // ToggleButton은 onClick 전에 켜짐을 이미 바꿔 둔다. 박 점 자리는 updateTempoControls가 맞춘다.
    metronomeChip.setButtonText (ko ("메트로놈"));
    metronomeChip.onClick = [this]
    {
        session.getEngine().setMetronomeOn (metronomeChip.getToggleState());
        session.resetTiming();
        updateTempoControls();
        updateMetronomeDots();
    };
    metronomeChip.paintTail = [this] (juce::Graphics& g, juce::Rectangle<int> area)
    {
        const auto& t = ui::theme();
        const auto on = metronomeChip.getToggleState();
        const auto beats = juce::jlimit (1, maxMetronomeDots, session.getEngine().getBeatsPerBar());
        auto x = static_cast<float> (area.getRight() - dotsWidth (beats));

        for (int i = 0; i < beats; ++i, x += dotSize + dotGap)
        {
            g.setColour (! on ? t.lineStrong : (i == metronomeBeat ? t.flame : t.onLine));
            g.fillEllipse (x, static_cast<float> (area.getCentreY()) - dotSize * 0.5f, dotSize, dotSize);
        }
    };
    addAndMakeVisible (metronomeChip);

    ui::setupButton (*this, settingsButton, {}, [this] { showSettings(); });
    settingsButton.setTooltip (ko ("설정: 소리 장치 · 화면 테마 · 단축키 · 업데이트"));

    // 윗줄 가운데 상태 등: 돌아가는 일이 있을 때만 보인다. [■]는 그 일을 멈출 버튼이 지금 화면에 없을 때만.
    addChildComponent (statusLamp);
    statusLamp.onStop = [this] { stopLampJob(); };

    //==============================================================================
    // 맨 아래 상태 줄: 왼쪽 킷 · 키 배열(누르면 바꾸는 목록), 가운데 화면의 도구, 오른쪽 솔로/뮤트 · 지연 · CPU
    ui::setupLabel (*this, documentsLabel, {}, ui::Text::caption);
    documentsLabel.setColour (juce::Label::textColourId, ui::theme().faint);
    documentsLabel.setTooltip (ko ("눌러서 킷 · 키 배열 바꾸기"));
    documentsLabel.onClick = [this] { makeDocumentsMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&documentsLabel)); };

    ui::setupLabel (*this, rightLabel, {}, ui::Text::caption);
    rightLabel.setFont (ui::numberFont (ui::type::caption));
    rightLabel.setColour (juce::Label::textColourId, ui::theme().faint);
    rightLabel.setJustificationType (juce::Justification::centredRight);

    // 새 버전이 있을 때만 지연 글 왼쪽에 보인다. 누르면 설정 창의 업데이트 칸.
    updateChip.setIcon (ui::Icon::importIn);
    updateChip.onClick = [this] { showSettings (3); };
    updateChip.setTooltip (ko ("새 버전이 있음. 눌러서 바뀐 점 보기"));
    addChildComponent (updateChip);

    // 창 없는 알림: 맨 위 자식. 알림이 있을 때만 보이고, 그 자리만 차지한다.
    addChildComponent (toastHost);

    // 툴팁을 둥글게 그리도록 투명하게 둔다 (불투명하면 네모 모서리가 남는다).
    tooltips.setOpaque (false);

    // 문제 목록: 화면 내용 아래에 한 줄, 펼치면 내용 위로 겹친다.
    notices.onToggle = [this] { layoutNotices(); };
    addChildComponent (notices);

    session.addChangeListener (this);
    seenVideoMessage = session.getVideoMessage();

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

juce::String MainComponent::pageNameOf (int index)
{
    return pageNames[juce::jlimit (0, numPages - 1, index)];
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
    documentsLabel.setClickable (currentPage != pageIndexFromName ("play"));    // 연주 화면은 마우스 드럼 자리 곁이다
    attachStatusTools();
    updateStatusLamp();    // [■]는 화면에 따라 붙고 빠진다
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
    // 상태 줄: [킷 · 키 배열] [화면의 도구 ...........] [끊김] [솔로/뮤트 · 지연 · CPU]
    auto area = statusArea;

    if (area.isEmpty())
        return;

    juce::StringArray right;

    if (typingText.isNotEmpty())  right.add (typingText);
    if (soundText.isNotEmpty())   right.add (soundText);

    right.add (latencyText);
    const auto rightText = right.joinIntoString (ui::separator());

    if (rightLabel.getText() != rightText)
        rightLabel.setText (rightText, juce::dontSendNotification);

    // 지연 · CPU 글은 틱마다 길이가 바뀐다. 가장 긴 모양의 자리를 잡아 두어 도구가 옆으로 움직이지 않게 한다.
    auto rightRoom = ui::textWidth (rightLabel);

    for (const auto& longest : { ko ("지연 888.8ms"), ko ("장치 없음") })
    {
        right.set (right.size() - 1, longest + ui::separator() + "CPU 888%");
        rightRoom = juce::jmax (rightRoom, ui::textWidth (rightLabel.getFont(), right.joinIntoString (ui::separator()))
                                              + rightLabel.getBorderSize().getLeftAndRight() + 4);
    }

    rightLabel.setBounds (area.removeFromRight (juce::jmin (area.getWidth() / 2, rightRoom)));

    if (updateChip.isVisible())
    {
        const auto width = updateChip.getIdealWidth();
        area.removeFromRight (ui::space::small);
        updateChip.setBounds (area.removeFromRight (width).withSizeKeepingCentre (width, ui::size::compact));
    }

    if (dropouts > 0)
    {
        const auto text = ko ("끊김 ") + juce::String (dropouts);
        const auto width = ui::textWidth (ui::font (ui::type::caption, true), text) + 16;
        area.removeFromRight (ui::space::small);
        dropoutChip = area.removeFromRight (width).withSizeKeepingCentre (width, 20);
    }
    else
    {
        dropoutChip = {};
    }

    auto* tools = statusTools.getComponent();
    const auto documentsWidth = ui::textWidth (documentsLabel);

    if (tools == nullptr)
    {
        const auto width = juce::jmin (area.getWidth(), documentsWidth);
        documentsLabel.setBounds (area.removeFromLeft (width));
        documentsLabel.setTruncated (width < documentsWidth);
        return;
    }

    // 도구는 글 사이의 자리 전부를 받는다. 킷 · 키 배열 글은 제 폭대로 두고, 도구가 가장 작게 줄어도(속성 "minWidth")
    // 모자랄 때만 줄인다 (툴팁에 전부 있다). 가장 작은 폭을 알리지 않는 도구에게는 글이 자리의 2/5까지만 쓴다.
    const auto& toolProperties = tools->getProperties();
    const auto limit = toolProperties.contains ("minWidth")
                         ? area.getWidth() - 2 * ui::space::large - static_cast<int> (toolProperties["minWidth"])
                         : area.getWidth() * 2 / 5;
    const auto width = juce::jlimit (0, documentsWidth, limit);
    documentsLabel.setBounds (area.removeFromLeft (width));
    documentsLabel.setTruncated (width < documentsWidth);
    area.removeFromLeft (ui::space::large);
    area.removeFromRight (ui::space::large);
    tools->setBounds (area.withSizeKeepingCentre (juce::jmax (0, area.getWidth()), ui::size::compact));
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

    // 앱 마크: 불꽃 · 테 · 번개를 테마의 불꽃 세 색으로. 밝은 테마에서는 헤드를 어둡게 채워 번개가 묻히지 않게 한다.
    if (g.clipRegionIntersects (appMarkArea))
        ui::drawAppMark (g, appMarkArea.toFloat().withSizeKeepingCentre (26.0f, 26.0f), { t.flame, t.ember, t.spark, t.dark ? juce::Colour() : t.on });

    // 음량 그림
    if (! speakerArea.isEmpty())
        ui::icons::draw (g, ui::Icon::volume, speakerArea.toFloat().withSizeKeepingCentre (16.0f, 16.0f), t.muted);

    // 템포 칸: [− 120 BPM +]. 숫자는 16 굵게(NumberField), "BPM"은 11 옅게.
    if (! tempoArea.isEmpty())
    {
        const auto chip = tempoArea.toFloat().reduced (0.5f);
        g.setColour (t.field);
        g.fillRoundedRectangle (chip, t.radius.chip);
        g.setColour (t.line);
        g.drawRoundedRectangle (chip, t.radius.chip, 1.0f);

        if (! bpmArea.isEmpty())
        {
            g.setColour (t.muted);
            g.setFont (ui::numberFont (ui::type::small, true));
            g.drawText ("BPM", bpmArea.translated (0, 1), juce::Justification::centredLeft, false);
        }
    }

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
    headerBand = bounds.removeFromTop (ui::size::header);
    statusBand = bounds.removeFromBottom (ui::size::status);

    layoutHeader();

    // 창 없는 알림: 윗줄 바로 아래 가운데
    toastHost.setAnchor ({ getWidth() / 2, headerBand.getBottom() }, getWidth() - 96);

    // 아래: 상태 줄 한 줄
    statusArea = statusBand.withTrimmedTop (1).reduced (ui::space::large, 0);
    layoutStatusTools();

    contentArea = bounds.reduced (ui::space::large, ui::space::medium);
    layoutNotices();
}

void MainComponent::layoutHeader()
{
    // 윗줄 세 칸: [마크] [탭] ── [상태 등] ── [음량] [− 120 BPM +] [탭 템포] [메트로놈] [설정]
    auto header = headerBand.withTrimmedBottom (1).withTrimmedLeft (ui::space::large).withTrimmedRight (ui::space::medium);
    const auto narrow = getWidth() < 1200;

    appMarkArea = header.removeFromLeft (ui::size::appMark).withSizeKeepingCentre (ui::size::appMark, ui::size::appMark);
    header.removeFromLeft (narrow ? 10 : 14);

    // 탭: 글자 폭에 맞춘 밑줄 탭. 좁은 창에서는 13px 글자와 좁은 여백.
    tabArea = header.withWidth (0);

    for (auto& button : tabButtons)
    {
        ui::setCompact (button, narrow);
        const auto width = ui::idealButtonWidth (button);
        button.setBounds (header.removeFromLeft (width));
        tabArea = tabArea.getUnion (button.getBounds());
    }

    // 오른쪽 묶음의 폭. 메트로놈 칩은 켜고 꺼도 박 점 자리가 늘 있다 (윗줄이 움직이지 않게).
    const auto bodyFont = ui::font (ui::type::body);
    const auto tapTextWidth = ui::textWidth (bodyFont, ko ("탭 템포")) + 24;
    const auto tapShortWidth = juce::jmax (ui::size::control, ui::textWidth (bodyFont, ko ("탭")) + 20);
    const auto numberWidth = ui::textWidth (ui::numberFont (ui::type::number, true), "300") + 4;
    const auto bpmWidth = 3 + ui::textWidth (ui::numberFont (ui::type::small, true), "BPM") + 2;
    const auto tempoWidthOf = [&] (bool bpm) { return 2 + stepWidth + numberWidth + (bpm ? bpmWidth : 2) + stepWidth + 2; };
    metronomeChip.setTailWidth (dotsWidth (session.getEngine().getBeatsPerBar()));
    const auto metronomeReserve = metronomeChip.getIdealWidth();

    const auto widthOf = [&] (const RightPlan& plan, int metronomeWidth)
    {
        const auto volume = 16 + 6 + plan.slider + (plan.valueBox ? valueBoxWidth : 0);
        const auto tap = plan.tapShown ? (plan.tapShort ? tapShortWidth : tapTextWidth) + ui::space::tight : 0;
        return volume + ui::space::medium + tempoWidthOf (plan.bpmShown) + tap + ui::space::small + metronomeWidth + 6 + ui::size::control;
    };

    const auto freeFor = [&] (const RightPlan& plan) { return header.getRight() - widthOf (plan, metronomeReserve) - tabArea.getRight() - 2 * groupGap; };

    auto plan = rightPlans[std::size (rightPlans) - 1];

    for (const auto& candidate : rightPlans)
    {
        if (freeFor (candidate) >= lampReserve)
        {
            plan = candidate;
            break;
        }
    }

    // 좁으면 글을 줄인다 (아이콘만 두지 않는다: 초시계 아이콘은 악보 화면의 [박자 고치기]와 같아 헷갈린다).
    tapShort = plan.tapShort;
    tapButton.setVisible (plan.tapShown);
    tapButton.setButtonText (tapShort ? ko ("탭") : ko ("탭 템포"));

    // 오른쪽부터 놓는다.
    const auto centreY = headerBand.withTrimmedBottom (1).getCentreY();
    const auto place = [&] (juce::Component& component, int width, int height = ui::size::control)
    {
        component.setBounds (juce::Rectangle<int> (header.getRight() - width, centreY - height / 2, width, height));
        header.removeFromRight (width);
    };

    place (settingsButton, ui::size::control);
    header.removeFromRight (6);
    place (metronomeChip, metronomeChip.getIdealWidth());
    header.removeFromRight (ui::space::small);

    if (plan.tapShown)
    {
        place (tapButton, tapShort ? tapShortWidth : tapTextWidth);
        header.removeFromRight (ui::space::tight);
    }
    else
    {
        tapButton.setBounds ({});
    }

    const auto tempoWidth = tempoWidthOf (plan.bpmShown);
    tempoArea = juce::Rectangle<int> (header.getRight() - tempoWidth, centreY - ui::size::control / 2, tempoWidth, ui::size::control);
    header.removeFromRight (tempoWidth);
    {
        auto inside = tempoArea.reduced (2, 2);
        tempoDownButton.setBounds (inside.removeFromLeft (stepWidth));
        tempoUpButton.setBounds (inside.removeFromRight (stepWidth));
        tempoField.setBounds (inside.removeFromLeft (numberWidth));
        tempoField.setJustificationType (plan.bpmShown ? juce::Justification::centredRight : juce::Justification::centred);
        bpmArea = plan.bpmShown ? inside.withTrimmedLeft (3) : juce::Rectangle<int>();
    }

    header.removeFromRight (ui::space::medium);
    masterSlider.setValueBoxShown (plan.valueBox);
    place (masterSlider, plan.slider + (plan.valueBox ? valueBoxWidth : 0), 28);
    header.removeFromRight (6);
    speakerArea = juce::Rectangle<int> (header.getRight() - 16, centreY - 8, 16, 16);
    header.removeFromRight (16);

    // 가운데: 상태 등. 창 가운데에 두되 양옆 묶음과 groupGap보다 가까워지지 않게 한다.
    header.setLeft (tabArea.getRight() + groupGap);
    header.removeFromRight (groupGap);

    lampRegionWidth = header.getWidth();
    fitLampState();
    laidLampWidth = statusLamp.isActive() ? statusLamp.getIdealWidth() : 0;

    if (statusLamp.isActive() && header.getWidth() > 60)
    {
        const auto width = juce::jmin (statusLamp.getIdealWidth(), header.getWidth(), lampMaxWidth);
        const auto centre = juce::jlimit (header.getX() + width / 2, header.getRight() - width / 2, getWidth() / 2);
        statusLamp.setBounds (juce::Rectangle<int> (width, ui::size::lamp).withCentre ({ centre, centreY }));
    }
    else
    {
        statusLamp.setBounds ({});
    }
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

MainComponent::HeaderParts MainComponent::getHeaderParts() const
{
    HeaderParts parts;
    parts.tabs = tabArea;
    parts.lamp = statusLamp.isVisible() ? statusLamp.getBounds() : juce::Rectangle<int>();
    parts.volume = speakerArea;
    parts.slider = masterSlider.getBounds();
    parts.tempo = tempoArea;
    parts.tap = tapButton.getBounds();
    parts.metronome = metronomeChip.getBounds();
    parts.settings = settingsButton.getBounds();
    parts.valueBox = masterSlider.getTextBoxPosition() != juce::Slider::NoTextBox;
    parts.tapShort = tapShort;
    return parts;
}

MainComponent::StatusParts MainComponent::getStatusParts() const
{
    StatusParts parts;
    parts.documents = documentsLabel.getBounds();
    parts.tools = statusTools != nullptr ? statusTools->getBounds() : juce::Rectangle<int>();
    parts.right = rightLabel.getBounds();
    parts.documentsText = documentsLabel.getText();
    parts.rightText = rightLabel.getText();
    parts.documentsClickable = documentsLabel.isClickable();
    return parts;
}

bool MainComponent::keyPressed (const juce::KeyPress& key)
{
    auto& page = *pages[static_cast<std::size_t> (currentPage)];
    const auto mapping = session.getMapping();

    // 키 배열 화면의 [키 지정]이나 페달 등록이 키를 기다리는 동안에는 그 키가 지정될 키다 (입력 스레드가 받는다).
    // 단축키로도 쓰면 지정하면서 곡이 멈추거나 소리가 꺼진다. 입력 스레드가 키를 먼저 받아 기다림이 끝났을 수 있어
    // 끝난 뒤 잠깐(keysQuietUntil)도 쉰다.
    if (session.isKeyCaptureArmed() || session.isPedalLearning() || juce::Time::currentTimeMillis() < keysQuietUntil)
        return true;

    // 키 배열 화면에서 [누른 키 따라가기]로 키를 살펴보는 동안은 앱 단축키(F3 · Home · Esc 등)를 쉰다 (F3을 눌러 보는 것만으로 곡이 멈추지 않게).
    // Ctrl을 누른 채 친 키(Ctrl+Z · Ctrl+Y)는 화면에 넘긴다 (Ctrl이 드럼 키이면 화면이 받지 않는다).
    if (page.isWatchingKeys())
    {
        if (key.getModifiers().isCtrlDown())
            page.shortcutPressed (key);

        return true;
    }

    // Esc는 보고 있는 화면에 먼저 넘긴다 (고른 마디 풀기, 편집 마치기, 고른 구간 풀기). 화면이 쓰지 않았으면 소리를 끈다.
    // Esc를 드럼 키로 쓰는 키 배열이면 아무것도 하지 않는다 (연주된다).
    if (key == juce::KeyPress::escapeKey)
    {
        if (! shortcuts::isDrumKey (key, mapping.get()) && ! page.escapePressed())
            if (const auto action = shortcuts::actionOf (key, mapping.get()))
                shortcuts::perform (*action, session);

        return true;
    }

    // 앱 전체의 단축키 (재생 · 멈춤, 처음으로). 드럼 키로 쓰는 키는 actionOf가 넘긴다. 글자를 적는 중에는 받지 않는다.
    if (! isTyping())
    {
        if (const auto action = shortcuts::actionOf (key, mapping.get()); action.has_value() && *action != shortcuts::Action::soundOff)
        {
            shortcuts::perform (*action, session);
            return true;
        }
    }

    // 화면이 받는 이동 키(방향키, PageUp 등)가 드럼 키이면 화면에 넘기지 않는다 (치는 순간 곡이 옮겨지지 않게).
    if (! shortcuts::isDrumKey (key, mapping.get()))
        page.shortcutPressed (key);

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
    updateStatusLamp();
}

void MainComponent::updateTempoControls()
{
    auto& engine = session.getEngine();
    tempoField.setValue (juce::roundToInt (engine.getTempo()));

    // 키(F2 등)로 켜고 끈 것을 칩에 맞춘다. 칩의 폭은 켜짐과 상관없고, 마디의 박 수가 바뀌면(박자표) 박 점 자리가 바뀐다.
    if (const auto on = engine.isMetronomeOn(); on != metronomeChip.getToggleState())
        metronomeChip.setToggleState (on, juce::dontSendNotification);

    if (metronomeChip.getTailWidth() != dotsWidth (engine.getBeatsPerBar()))
        layoutHeader();

    // 키 배열이 정한 키를 툴팁에 적는다 ("탭 템포 (F1)").
    const auto mapping = session.getMapping();
    const auto tapTip = shortcuts::withKey (ko ("탭 템포 · 두 번 넘게 눌러 템포 정하기"), shortcuts::keymapKeyOf (mapping.get(), hvd::KeyAction::Type::tapTempo));
    const auto metronomeTip = shortcuts::withKey (ko ("메트로놈"), shortcuts::keymapKeyOf (mapping.get(), hvd::KeyAction::Type::metronome));

    if (tapButton.getTooltip() != tapTip)
        tapButton.setTooltip (tapTip);

    if (metronomeChip.getTooltip() != metronomeTip)
        metronomeChip.setTooltip (metronomeTip);
}

void MainComponent::updateMetronomeDots()
{
    // 켠 뒤로 센 박 가운데 지금 박. 곡의 악보를 따르는 동안은 악보의 박 (마디의 첫 박이 첫 점).
    auto& engine = session.getEngine();
    const auto on = engine.isMetronomeOn();
    const auto count = engine.getBeatCount();

    // 키(F2 등)로 켜고 끈 것을 바로 칩에 보인다 (1초에 60번이라 다음 그림에 맞는다).
    if (on != metronomeChip.getToggleState())
        metronomeChip.setToggleState (on, juce::dontSendNotification);

    if (on && ! metronomeWasOn)
        metronomeBeatBase = count;

    metronomeWasOn = on;
    auto beat = -1;

    if (on && count != metronomeBeatBase)
    {
        const auto perBar = juce::jlimit (1, maxMetronomeDots, engine.getBeatsPerBar());
        beat = static_cast<int> ((count - metronomeBeatBase - 1) % static_cast<std::uint32_t> (perBar));

        if (const auto* score = session.getScores().getCurrent(); score != nullptr && engine.isMetronomeFollowing())
            if (const auto scoreTick = session.getScoreTick(); scoreTick >= 0.0)
                beat = static_cast<int> (std::floor (scoreTick / hvd::ticksPerBeat)) % juce::jlimit (1, maxMetronomeDots, score->beatsPerBar());
    }

    if (beat != metronomeBeat)
    {
        metronomeBeat = beat;
        metronomeChip.repaint();
    }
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

//==============================================================================
statusjobs::Jobs MainComponent::readJobs()
{
    using statusjobs::Job;
    statusjobs::Jobs jobs;
    auto& audio = session.getAudio();

    if (session.isScoreRecording())
    {
        jobs.set (Job::scoreRecording);
        jobs.recordedHits = session.getNumRecordedHits();
        jobs.newScore = session.getScoreRecordingKind() == Session::ScoreRecording::newForSong;
        jobs.countingIn = session.isCountingIn();
    }

    // 카운트인의 박: 세기 시작한 뒤로 낸 클릭 수 (카운트인 클릭은 메트로놈이 꺼져 있어도 박을 센다).
    const auto beats = session.getEngine().getBeatCount();

    if (jobs.countingIn && ! wasCountingIn)
        countInBeatBase = beats;

    wasCountingIn = jobs.countingIn;

    if (jobs.countingIn)
    {
        const auto* score = session.getScores().getCurrent();
        jobs.countInBeats = score != nullptr ? score->beatsPerBar() : session.getEngine().getBeatsPerBar();
        jobs.countInBeat = static_cast<int> (beats - countInBeatBase) - 1;
    }

    jobs.set (Job::wavRecording, audio.isRecording());
    jobs.wavSeconds = audio.isRecording() ? audio.getRecordedSeconds() : 0.0;
    jobs.set (Job::takeRecording, session.isTakeRecording());
    jobs.takeHits = session.getTakeHitCount();
    jobs.set (Job::videoMarking, session.isVideoMarking());
    jobs.markSeconds = session.getVideoMarkSeconds();
    jobs.set (Job::makingVideo, session.isMakingVideo());
    jobs.videoProgress = session.getVideoProgress();

    if (const auto progress = session.getBackings().getProgress(); progress.running)
    {
        jobs.set (Job::makingBacking);
        jobs.backingProgress = progress.fraction > 0.0f ? progress.fraction : -1.0f;
    }

    jobs.set (Job::copyingKit, session.isCopyingKit());
    jobs.kitCopyProgress = session.getKitCopyProgress();

    // 받아 적는 동안의 자동연주는 받아 적기에 딸린 것이라 따로 세지 않는다.
    jobs.set (Job::autoplay, session.isScoreAutoplaying() && ! session.isScoreRecording());

    if (const auto voices = session.getAutoplayVoices(); (voices & hvd::allVoices) != hvd::allVoices)
        jobs.autoplayVoices = scorecontrols::voicesText (voices);

    jobs.set (Job::takePlayback, session.isTakePlaying());
    return jobs;
}

void MainComponent::updateStatusLamp()
{
    const auto& page = *pages[static_cast<std::size_t> (currentPage)];
    const auto lamp = statusjobs::choose (jobsPreview.has_value() ? *jobsPreview : readJobs(),
                                          [&page] (statusjobs::Job job) { return page.canStopJob (job); });

    lampJob = lamp.job;
    lampChosen = lamp.state;
    lampJobStops = lamp.stop;
    statusLamp.setStop (lamp.stop, lamp.stopTooltip, lamp.stopRecord);
    fitLampState();

    if (statusLamp.getTooltip() != lamp.tooltip)
        statusLamp.setTooltip (lamp.tooltip);

    // 폭이 바뀌었으면(꼬리의 자릿수, [■]) 다시 놓는다. 상태 등의 자리는 늘 비워 두므로 다른 부품은 움직이지 않는다.
    if ((statusLamp.isActive() ? statusLamp.getIdealWidth() : 0) != laidLampWidth)
        layoutHeader();
}

void MainComponent::fitLampState()
{
    // 자리가 모자라면 statusjobs::shortenings의 차례로 줄인다: 숫자 꼬리("· 37타") → "+n" → 카운트인 글 → 박 점 → 앞머리.
    // 툴팁에는 그대로 있다. 늘 고른 그대로(lampChosen)에서 시작한다 (창을 넓히면 뺀 것이 돌아온다).
    const auto room = juce::jmin (lampRegionWidth, lampMaxWidth);

    // 고른 것도 자리도 그대로면 지난번 결과 그대로다 (1초에 20번 불리므로 다시 그리지 않게).
    if (lampChosen == fittedFrom && room == fittedRoom && lampJobStops == fittedStop)
        return;

    fittedFrom = lampChosen;
    fittedRoom = room;
    fittedStop = lampJobStops;

    statusLamp.setState (lampChosen);

    if (lampRegionWidth <= 0 || ! statusLamp.isActive() || statusLamp.getIdealWidth() <= room)
        return;

    for (const auto& state : statusjobs::shortenings (lampChosen))
    {
        statusLamp.setState (state);

        if (statusLamp.getIdealWidth() <= room)
            return;
    }
}

void MainComponent::stopLampJob()
{
    using statusjobs::Job;

    // 상태 등은 1초에 20번 맞추므로, 그 사이 일이 저절로 끝났을 수 있다 (곡이 끝나 받아 적기를 마침).
    // 띄운 일이 아직 돌고 있을 때만 멈춘다 (끝난 받아 적기를 다시 켜지 않게).
    const auto shown = lampJob;
    updateStatusLamp();

    if (! shown.has_value() || lampJob != shown)
        return;

    switch (*lampJob)
    {
        case Job::scoreRecording:
            if (session.isScoreRecording())
                scorecontrols::toggleRecording (session, 0.0);    // 마친다
            break;

        case Job::wavRecording:
        {
            const auto file = session.getAudio().getRecordingFile();
            session.stopRecording();
            ui::notify (ko ("녹음했습니다 · ") + file.getFileName(), ui::NoticeKind::done, ko ("폴더 열기"), [file] { file.revealToUser(); });
            break;
        }

        case Job::takeRecording:
            session.stopTake();
            break;

        case Job::videoMarking:
            if (const auto error = session.endVideoMark(); error.isNotEmpty())
                ui::showMessage (ko ("녹화하지 못했습니다"), error, ui::NoticeKind::warning);
            break;

        case Job::makingVideo:
            session.cancelVideo();
            break;

        case Job::makingBacking:
            break;

        case Job::copyingKit:
            session.cancelKitCopy();
            break;

        case Job::autoplay:
            session.stopScore();
            break;

        case Job::takePlayback:
            session.stopTakePlayback();
            break;
    }

    updateStatusLamp();
}

void MainComponent::previewJobs (std::optional<statusjobs::Jobs> jobs)
{
    jobsPreview = std::move (jobs);
    updateStatusLamp();
}

void MainComponent::noticeFinishedWork()
{
    // 영상이 다 만들어지면 어느 화면에서든 여기서 한 번 알린다 (화면들은 알리지 않는다). 취소하면 결과 글이 비어 알리지 않는다.
    if (const auto message = session.getVideoMessage(); message != seenVideoMessage)
    {
        seenVideoMessage = message;

        if (message.isNotEmpty() && ! session.isMakingVideo())
        {
            if (session.didVideoFail())
            {
                ui::showMessage (ko ("영상을 만들지 못했습니다"), message, ui::NoticeKind::warning);
            }
            else
            {
                const auto file = session.getVideoFile();
                ui::notify (ko ("영상을 만들었습니다 · ") + file.getFileName(), ui::NoticeKind::done, ko ("폴더 열기"), [file] { file.revealToUser(); });
            }
        }
    }

    // 킷 복제가 끝났다 (다른 스레드에서 복사하는 동안 화면은 상태 등에 진행을 보였다).
    if (const auto copied = session.takeKitCopyNotice())
    {
        const auto switchTo = [this] (const juce::String& folder)
        {
            if (const auto error = session.selectKit (folder); error.isNotEmpty())
                ui::showMessage (ko ("킷을 바꾸지 못했습니다"), error, ui::NoticeKind::warning);
        };

        const auto done = ko ("킷을 복제했습니다 · ") + copied->text;

        if (! copied->ok)
        {
            ui::showMessage (ko ("킷을 복제하지 못했습니다"), copied->text, ui::NoticeKind::warning);
        }
        else
        {
            switch (copiedKitStepOf (*copied, currentPage, session.getKitFolderName()))
            {
                case CopiedKitStep::switchNow:
                    ui::notify (done, ui::NoticeKind::done);
                    switchTo (copied->folder);
                    break;

                case CopiedKitStep::tellOnly:
                    ui::notify (done + ko (" · 킷 화면에서 고를 수 있습니다"), ui::NoticeKind::done);
                    break;

                case CopiedKitStep::offerSwitch:
                    ui::notify (done, ui::NoticeKind::done, ko ("바꾸기"), [switchTo, folder = copied->folder] { switchTo (folder); });
                    break;
            }
        }
    }

    // 받아 적기가 저절로 끝났는데(곡이 끝남) 악보를 만들지 못했으면 어느 화면에서든 알린다.
    if (const auto message = session.takeRecordingMessage(); message.isNotEmpty())
        ui::showMessage (ko ("악보를 만들지 못했습니다"), message, ui::NoticeKind::warning);
}

//==============================================================================
juce::PopupMenu MainComponent::makeDocumentsMenu()
{
    juce::PopupMenu menu;

    menu.addSectionHeader (ko ("킷"));
    const auto currentKit = session.getKitFolderName();

    for (const auto& folder : session.getKitFolderNames())
    {
        auto label = readDocumentName (session.getKitsFolder().getChildFile (folder).getChildFile ("kit.json"));
        menu.addItem (label.isNotEmpty() ? label : folder, true, folder == currentKit, [this, folder]
        {
            if (const auto error = session.selectKit (folder); error.isNotEmpty())
                ui::showMessage (ko ("킷을 바꾸지 못했습니다"), error, ui::NoticeKind::warning);
        });
    }

    menu.addSectionHeader (ko ("키 배열"));
    const auto currentKeymap = session.getKeymapName();

    for (const auto& name : session.getKeymapNames())
    {
        auto label = readDocumentName (session.getKeymapsFolder().getChildFile (name + ".json"));
        menu.addItem (label.isNotEmpty() ? label : name, true, name == currentKeymap, [this, name]
        {
            if (const auto error = session.selectKeymap (name); error.isNotEmpty())
                ui::showMessage (ko ("키 배열을 바꾸지 못했습니다"), error, ui::NoticeKind::warning);
        });
    }

    return menu;
}

void MainComponent::refreshStatus()
{
    auto& audio = session.getAudio();

    // 왼쪽: 킷 이름 · 키 배열 이름
    juce::String documents;
    juce::String sound;

    if (const auto* kit = session.getKit())
    {
        const auto mapping = session.getMapping();
        documents << fromUtf8 (kit->name) << ui::separator() << (mapping != nullptr ? fromUtf8 (mapping->name) : ko ("키 배열 없음"));

        // 믹서에서 건 뮤트·솔로는 화면을 떠나도 남는다. 소리가 안 나는 까닭을 오른쪽에서 볼 수 있게 한다.
        auto mutedPads = 0, soloPads = 0;

        for (int pad = 0; pad < static_cast<int> (kit->pads.size()); ++pad)
        {
            mutedPads += session.isPadMuted (pad) ? 1 : 0;
            soloPads += session.isPadSolo (pad) ? 1 : 0;
        }

        juce::StringArray parts;

        if (soloPads > 0)   parts.add (ko ("솔로 ") + juce::String (soloPads));
        if (mutedPads > 0)  parts.add (ko ("뮤트 ") + juce::String (mutedPads));

        sound = parts.joinIntoString (ko (" · "));
    }
    else
    {
        documents << ko ("킷 없음");
    }

    // 글자 입력 칸에 커서가 있으면 연주가 멈춘다. 넓은 칸은 칸 안에 알리고, 좁은 칸(값 상자 등)은 여기에 적는다.
    juce::String typing;

    if (auto* editor = dynamic_cast<juce::TextEditor*> (juce::Component::getCurrentlyFocusedComponent());
        editor != nullptr && editor->getWidth() < ui::typingHintMinWidth)
        typing = ui::typingHint();

    // 오른쪽: 버퍼 지연과 CPU. 장치 이름, 샘플레이트, 버퍼 크기는 툴팁으로.
    const auto status = audio.getStatus();
    juce::String latency;

    if (status.open && status.sampleRate > 0.0)
        latency << ko ("지연 ") << juce::String (1000.0 * status.bufferSize / status.sampleRate, 1) << "ms";
    else
        latency << ko ("장치 없음");

    latency << ui::separator() << "CPU " << juce::roundToInt (audio.getCpuUsage() * 100.0) << "%";
    rightLabel.setTooltip (ko ("출력: ") + audio.describe() + ui::separator() + ko ("늦은 콜백 ") + juce::String (audio.getLateCallbackCount()));

    // 끊김: 켜고 2초 뒤부터 생긴 늦은 콜백 수
    if (lateCallbackBaseline < 0 && tick >= 120)
        lateCallbackBaseline = audio.getLateCallbackCount();

    const auto nowDropouts = lateCallbackBaseline >= 0 ? juce::jmax (0, audio.getLateCallbackCount() - lateCallbackBaseline) : 0;
    const auto relayout = documents != documentsLabel.getText() || sound != soundText || typing != typingText || latency != latencyText
                       || nowDropouts != dropouts;

    if (documents != documentsLabel.getText())
        documentsLabel.setText (documents, juce::dontSendNotification);

    soundText = sound;
    typingText = typing;
    latencyText = latency;

    if (nowDropouts != dropouts)
    {
        dropouts = nowDropouts;
        repaint (statusBand);
    }

    if (relayout)
        layoutStatusTools();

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

void MainComponent::updateUpdateChip()
{
    const auto status = session.getUpdater().getStatus();
    juce::String text;

    if (status.step == Updater::Step::downloading && status.size > 0)
        text = ko ("받는 중 ") + juce::String (juce::roundToInt (100.0 * static_cast<double> (status.done) / static_cast<double> (status.size))) + "%";
    else if (status.hasNewVersion())
        text = status.version + ko (" 업데이트");

    if (text == updateChipText)
        return;

    updateChipText = text;
    updateChip.setText (text);
    updateChip.setVisible (text.isNotEmpty());
    layoutStatusTools();
}

void MainComponent::followUpdates()
{
    auto& updater = session.getUpdater();

    if (! updater.isEnabled() || leavingForUpdate)
        return;

    const auto now = juce::Time::currentTimeMillis();

    if (nextUpdateCheckMs == 0)
        nextUpdateCheckMs = now + 5000;    // 켜지는 동안에는 하지 않는다

    // 업데이트하고 처음 켰으면 한 번 알린다.
    if (! versionNoted)
    {
        versionNoted = true;
        const juce::String current (JUCE_APPLICATION_VERSION_STRING);
        const auto last = session.getSetting ("lastVersion", {}).toString();

        if (last != current)
            session.setSetting ("lastVersion", current);

        if (last.isNotEmpty() && updates::compareVersions (current, last) > 0)
            ui::notify (current + ko ("으로 업데이트함"), ui::NoticeKind::done);
    }

    const auto step = updater.getStatus().step;

    if (now >= nextUpdateCheckMs)
    {
        nextUpdateCheckMs = now + 24 * 60 * 60 * 1000;

        if (static_cast<bool> (session.getSetting ("updateCheck", true)) && step != Updater::Step::downloading && step != Updater::Step::downloaded)
            updater.check();
    }

    updateUpdateChip();

    // 다 받았으면 설치하러 앱을 끝낸다. 녹음이나 영상 만들기가 돌거나, 곡을 틀었거나, 치는 중이면 끝날 때까지 기다린다.
    if (step != Updater::Step::downloaded)
        return;

    const auto jobs = readJobs();
    const auto busy = std::any_of (jobs.running.begin(), jobs.running.end(), [] (bool on) { return on; });

    if (busy || session.getTrack().isPlaying() || session.msSinceLastHit() < 3000 || isTyping())
        return;

    if (updater.launchInstaller())
    {
        leavingForUpdate = true;
        juce::MessageManager::callAsync ([] { if (auto* app = juce::JUCEApplication::getInstance()) app->systemRequestedQuit(); });
    }
}

void MainComponent::showSettings (int tab)
{
    if (settingsDialog != nullptr)
    {
        settingsDialog->toFront (true);
        return;
    }

    juce::DialogWindow::LaunchOptions options;
    options.content.setOwned (makeSettingsPanel (session, tab).release());
    options.dialogTitle = ko ("설정");    // 소리 장치, 화면 테마, 단축키. 윗줄 톱니 버튼의 이름과 같게
    options.dialogBackgroundColour = ui::theme().panel;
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
    session.setPlayingSuspended (isTyping());
    keepKeyboardFocus (*this);

    // 키 지정 · 페달 등록이 키를 기다리는 동안과 그 뒤 0.5초는 단축키를 받지 않는다 (keyPressed).
    if (session.isKeyCaptureArmed() || session.isPedalLearning())
        keysQuietUntil = juce::Time::currentTimeMillis() + 500;

    pages[static_cast<std::size_t> (currentPage)]->tick();

    // 메트로놈의 박 점 (켜져 있을 때만)
    updateMetronomeDots();

    ++tick;

    // 상태 등: 카운트인의 박이 보이도록 1초에 20번
    if (tick % 3 == 0)
        updateStatusLamp();

    if (tick % 12 == 0)
    {
        refreshStatus();
        updateTempoControls();    // 키로 템포나 메트로놈을 바꿨을 때 화면에 반영한다
        noticeFinishedWork();
        followUpdates();
    }

    // 창이 다시 만들어져 핸들이 바뀌는 경우에 대비해 주기적으로 맞춰 둔다.
    if (tick % 30 == 0)
        parentHierarchyChanged();
}
