#include "ScoreControls.h"

#include <cmath>
#include <optional>
#include <utility>

#include "Format.h"
#include "Text.h"

namespace scorecontrols
{

namespace
{

// 메뉴에 보이는 순서 (hvd::ScoreVoice 순서와 같다)
const char* const voiceNames[hvd::numScoreVoices] = { "킥", "스네어", "하이햇", "탐", "크래시", "라이드", "하이햇 페달" };

bool isCountInOn (Session& session)     { return static_cast<bool> (session.getSetting ("countIn", true)); }
bool isReplaceOn (Session& session)     { return static_cast<bool> (session.getSetting ("recordReplace", false)); }

/** 지금(받아 적는 중이면 그 일, 아니면 누르면 할 일) 받아 적는 곳의 종류. 메트로놈을 켠 곡 없는 빈 악보는 더하기와 같다. */
Session::ScoreRecording targetOf (Session& session)
{
    return session.isScoreRecording() ? session.getScoreRecordingKind() : session.getScoreRecordingTarget();
}

/** 받아 적는 곳을 짧게 (메뉴 머리 줄): "이 악보에 더하기", "이 곡의 새 악보", "이 악보에 적기". */
juce::String targetName (Session::ScoreRecording kind)
{
    switch (kind)
    {
        case Session::ScoreRecording::overdub:       return ko ("이 악보에 더하기");
        case Session::ScoreRecording::newForSong:    return ko ("이 곡의 새 악보");
        case Session::ScoreRecording::freehand:      return ko ("이 악보에 적기");
        case Session::ScoreRecording::none:          break;
    }

    return {};
}

} // namespace

juce::String voicesText (hvd::ScoreVoices voices)
{
    voices &= hvd::allVoices;

    if (voices == hvd::allVoices)   return ko ("전부");
    if (voices == hvd::feetVoices)  return ko ("발만");
    if (voices == hvd::handVoices)  return ko ("손만");
    if (voices == 0)                return ko ("없음");

    auto count = 0, last = 0;

    for (int i = 0; i < hvd::numScoreVoices; ++i)
    {
        if ((voices & (1u << i)) != 0)
        {
            ++count;
            last = i;
        }
    }

    return count == 1 ? ko (voiceNames[last]) : ko ("악기 ") + juce::String (count);
}

void showVoicesMenu (Session& session, juce::Component& target)
{
    const auto voices = session.getAutoplayVoices();
    juce::PopupMenu menu;

    menu.addSectionHeader (ko ("자동연주가 칠 악기"));
    menu.addItem (ko ("전부"), true, voices == hvd::allVoices, [&session] { session.setAutoplayVoices (hvd::allVoices); });

    juce::PopupMenu::Item feet (ko ("발만"));
    feet.setTicked (voices == hvd::feetVoices).setAction ([&session] { session.setAutoplayVoices (hvd::feetVoices); });
    feet.shortcutKeyDescription = ko ("킥 · 페달");
    menu.addItem (std::move (feet));

    menu.addItem (ko ("손만"), true, voices == hvd::handVoices, [&session] { session.setAutoplayVoices (hvd::handVoices); });
    menu.addSeparator();

    // 악기 하나씩 켜고 끄기 (킥만 맡기면 킥은 드럼이 치고 나머지는 직접 친다)
    juce::PopupMenu each;

    for (int i = 0; i < hvd::numScoreVoices; ++i)
    {
        const auto bit = 1u << i;
        each.addItem (ko (voiceNames[i]), true, (voices & bit) != 0,
                      [&session, bit] { session.setAutoplayVoices (session.getAutoplayVoices() ^ bit); });
    }

    menu.addSubMenu (ko ("악기 하나씩"), each);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
}

void showRecordMenu (Session& session, juce::Component& target)
{
    makeRecordMenu (session).showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
}

juce::PopupMenu makeRecordMenu (Session& session)
{
    juce::PopupMenu menu;
    const auto name = targetName (targetOf (session));
    menu.addSectionHeader (name.isNotEmpty() ? ko ("받아 적기 · ") + name : ko ("받아 적기"));

    const auto countIn = isCountInOn (session), replace = isReplaceOn (session);

    juce::PopupMenu::Item countItem (ko ("카운트인"));
    countItem.setTicked (countIn).setAction ([&session, countIn] { session.setSetting ("countIn", ! countIn); });
    countItem.shortcutKeyDescription = ko ("한 마디 세기");
    menu.addItem (std::move (countItem));

    juce::PopupMenu::Item replaceItem (ko ("덮어쓰기"));
    replaceItem.setTicked (replace).setAction ([&session, replace] { session.setSetting ("recordReplace", ! replace); });
    replaceItem.shortcutKeyDescription = ko ("친 악기의 옛 음표 지움");
    menu.addItem (std::move (replaceItem));
    return menu;
}

void updatePlayButton (juce::TextButton& button, Session& session)
{
    const auto* score = session.getScores().getCurrent();
    const auto recording = session.isScoreRecording();

    button.setButtonText (session.isScoreAutoplaying() && ! recording ? ko ("멈춤") : ko ("자동연주"));
    button.setEnabled (! recording && score != nullptr && (! score->hasSong() || session.isTrackOfScore()));
}

void setupRecordButton (juce::Component& parent, juce::TextButton& button, std::function<void()> onClick)
{
    ui::setupButton (parent, button, ko ("받아 적기"), std::move (onClick));
    ui::setButtonKind (button, ui::ButtonKind::record);    // 받아 적는 중(켜짐)이면 녹음 중 모양
}

juce::String recordTooltip (Session::ScoreRecording kind)
{
    using Kind = Session::ScoreRecording;

    return kind == Kind::overdub      ? ko ("치는 대로 악보에 더합니다. 한 마디 세고 시작하고, 적힌 음표는 드럼이 쳐 주고, 구간을 돌리면 겹쳐 쌓입니다")
         : kind == Kind::newForSong ? ko ("곡을 틀고, 마칠 때 친 것으로 이 곡의 새 악보를 만듭니다")
         : kind == Kind::freehand   ? ko ("곡 없이 받아 적습니다. 메트로놈을 켜 두면 한 마디 세고 그 박에 맞춰 적고, 꺼 두면 친 것에서 박자를 찾습니다")
                                    : ko ("곡을 열거나 악보 화면에서 새 악보를 만들면 쓸 수 있습니다");
}

void updateRecordButton (juce::TextButton& button, Session& session)
{
    using Kind = Session::ScoreRecording;

    const auto recording = session.isScoreRecording();
    const auto kind = targetOf (session);

    button.setButtonText (recording ? ko ("마치기") : ko ("받아 적기"));
    button.setToggleState (recording, juce::dontSendNotification);    // 받아 적는 중이면 빨간 바탕
    button.setEnabled (kind != Kind::none);
    button.setTooltip (recordTooltip (kind));
}

void toggleRecording (Session& session, double fromTick)
{
    if (session.isScoreRecording())
    {
        if (const auto error = session.stopScoreRecording(); error.isNotEmpty())
            ui::showMessage (ko ("악보를 만들지 못했습니다"), error, ui::NoticeKind::warning);

        return;
    }

    if (const auto error = session.startScoreRecording (fromTick); error.isNotEmpty())
        ui::showMessage (ko ("받아 적기를 시작하지 못했습니다"), error, ui::NoticeKind::warning);
}

juce::String recordingText (Session& session)
{
    if (! session.isScoreRecording())
        return {};

    // 카운트인 동안에는 아직 적지 않는다.
    if (session.isCountingIn())
        return ko ("한 마디 세는 중");

    const auto fresh = session.getScoreRecordingKind() == Session::ScoreRecording::newForSong;
    return (fresh ? ko ("새 악보 받아 적는 중") : ko ("받아 적는 중")) + ui::separator() + ui::withCommas (session.getNumRecordedHits()) + ko ("타");
}

//==============================================================================
AutoplayButton::AutoplayButton (Session& sessionToUse)
    : session (sessionToUse)
{
    setText (ko ("자동연주"));
    setIcon (ui::Icon::play);
    setKind (ui::ButtonKind::secondary);
    setMenuText (ko ("악기"), voicesText (session.getAutoplayVoices()));

    onClick = [this]
    {
        if (! recording && onPlay != nullptr)
            onPlay();
    };

    onMenu = [this] { showVoicesMenu (session, *getMenuTarget()); };

    // 받아 적는 동안 대신 보이는 목록 버튼 하나: [▶ 자동연주(옅게) 악기 전부 ▾], 켜진 모양
    ui::setButtonIcon (listButton, ui::Icon::play);
    listButton.setPrefix (ko ("자동연주"));
    listButton.setToggleState (true, juce::dontSendNotification);
    listButton.setTooltip (ko ("받아 적는 동안 드럼이 칠 악기"));
    listButton.onClick = [this] { showVoicesMenu (session, listButton); };
    addChildComponent (listButton);
}

int AutoplayButton::getIdealWidth() const
{
    // 받아 적기를 시작하고 마쳐도 폭이 같다 (도구 줄이 움직이지 않게).
    return juce::jmax (SplitButton::getIdealWidth(), listButton.getIdealWidth());
}

void AutoplayButton::update (bool canPlay, const juce::String& disabledReason)
{
    const auto wasRecording = std::exchange (recording, session.isScoreRecording());
    const auto playing = session.isScoreAutoplaying() && ! recording;

    if (getMainButton().getButtonText() != (playing ? ko ("멈춤") : ko ("자동연주")))
    {
        setText (playing ? ko ("멈춤") : ko ("자동연주"));
        setIcon (playing ? ui::Icon::stop : ui::Icon::play);
    }

    if (const auto voices = voicesText (session.getAutoplayVoices()); voices != shownVoices)
    {
        shownVoices = voices;
        setMenuText (ko ("악기"), voices);
        listButton.setButtonText (voices.startsWith (ko ("악기")) ? voices : ko ("악기 ") + voices);
    }

    // 받아 적는 동안에는 자동연주가 함께 돌므로 재생 · 멈춤 버튼이 아니라 켜진 악기 목록 하나만 보인다.
    if (wasRecording != recording)
    {
        getMainButton().setVisible (! recording);
        getMenuTarget()->setVisible (! recording);
        listButton.setVisible (recording);
        repaint();
    }

    setEnabled (recording || canPlay);
    setTooltips (canPlay ? (playing ? ko ("자동연주 멈춤 (Enter)") : ko ("드럼이 악보대로 칩니다 (Enter). 마디를 누르면 거기서부터 칩니다"))
                         : disabledReason,
                 ko ("자동연주가 대신 칠 악기. 킥만 고르면 킥은 드럼이 치고 나머지는 직접 칩니다"));
}

void AutoplayButton::resized()
{
    SplitButton::resized();
    listButton.setBounds (getLocalBounds());
}

void AutoplayButton::paintOverChildren (juce::Graphics& g)
{
    // 두 칸 사이 나눔선은 두 칸이 보일 때만
    if (! recording)
        SplitButton::paintOverChildren (g);
}

//==============================================================================
RecordButton::RecordButton (Session& sessionToUse)
    : session (sessionToUse)
{
    split.setText (ko ("받아 적기"));
    split.setKind (ui::ButtonKind::record);
    split.setMenuText ({}, {});
    split.onClick = [this] { if (onClick != nullptr) onClick(); };
    split.onMenu = [this] { showRecordMenu (session, *split.getMenuTarget()); };
    addAndMakeVisible (split);

    ui::setupButton (*this, stopButton, ko ("마치기"), [this] { if (onClick != nullptr) onClick(); });
    ui::setButtonKind (stopButton, ui::ButtonKind::recording);
    stopButton.setTooltip (ko ("받아 적기를 마칩니다"));
    stopButton.setVisible (false);

    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    update();
}

void RecordButton::update()
{
    const auto recording = session.isScoreRecording();
    const auto kind = targetOf (session);

    split.setVisible (! recording);
    stopButton.setVisible (recording);
    split.setEnabled (kind != Session::ScoreRecording::none);
    split.setTooltips (recordTooltip (kind), ko ("받아 적기 설정: 카운트인, 덮어쓰기"));
}

int RecordButton::getIdealWidth() const
{
    return juce::jmax (split.getIdealWidth(), ui::idealButtonWidth (stopButton));
}

void RecordButton::resized()
{
    split.setBounds (getLocalBounds());
    stopButton.setBounds (getLocalBounds());
}

//==============================================================================
RecordTarget::RecordTarget (Session& sessionToUse)
    : session (sessionToUse)
{
    // 누르기는 받지 않지만 마우스는 받는다 (툴팁이 뜨게).
    setInterceptsMouseClicks (true, false);
    setTooltip (ko ("친 것이 적힐 곳. 카운트인 · 덮어쓰기는 [받아 적기 ▾]에서"));
}

bool RecordTarget::update (double fromTick)
{
    using Kind = Session::ScoreRecording;

    const auto recording = session.isScoreRecording();
    auto kind = targetOf (session);
    const auto* score = session.getScores().getCurrent();

    // 받아 적는 동안에는 Session이 시작한 자리를 적는다 (다른 화면에서 시작했거나, 메트로놈 박에 맞춰 처음부터 적는 것도).
    if (recording)
        if (const auto started = session.getScoreRecordingStartTick())
            fromTick = *started;

    if (score != nullptr)
        startBar = juce::jlimit (0, juce::jmax (0, score->barCount() - 1), static_cast<int> (std::floor (juce::jmax (0.0, fromTick) / score->ticksPerBar() + 1.0e-6)));

    juce::StringArray newParts;
    auto adds = false;

    if (kind == Kind::freehand && session.getEngine().isMetronomeOn())
    {
        // 메트로놈을 켠 곡 없는 빈 악보: 그 박에 맞춰 처음부터 더한다 (Session::startScoreRecording).
        newParts.add (targetName (kind));
        newParts.add (ko ("메트로놈 박에"));
        adds = true;
    }
    else if (kind == Kind::freehand)
    {
        newParts.add (targetName (kind));
        newParts.add (ko ("친 박자로"));
    }
    else if (kind == Kind::overdub)
    {
        newParts.add (targetName (kind));
        newParts.add (juce::String (startBar + 1) + ko ("마디부터"));
        adds = true;
    }
    else if (kind == Kind::newForSong)
    {
        newParts.add (targetName (kind));
    }

    const auto newOverwrite = adds && isReplaceOn (session);

    // 받아 적는 동안에는 덮어쓰기가 꺼져 있는 것도 적는다 (켜진 것은 꼬리표). 자리가 모자라면 이것부터 뺀다.
    const auto newOffNote = adds && recording && ! newOverwrite;

    if (newOffNote)
        newParts.add (ko ("덮어쓰기 끔"));

    if (newParts != parts || recording != active || newOverwrite != overwrite)
    {
        parts = newParts;
        active = recording;
        overwrite = newOverwrite;
        offNote = newOffNote;
        repaint();
        return true;
    }

    return false;
}

juce::String RecordTarget::getText() const
{
    return parts.joinIntoString (ui::separator());
}

juce::String RecordTarget::shownText() const
{
    if (! compact || ! offNote || parts.size() < 2)
        return getText();

    auto shorter = parts;
    shorter.remove (shorter.size() - 1);
    return shorter.joinIntoString (ui::separator());
}

void RecordTarget::setCompact (bool shouldBeCompact)
{
    if (shouldBeCompact != compact)
    {
        compact = shouldBeCompact;
        repaint();
    }
}

namespace
{
const juce::String overwriteTag()    { return ko ("덮어쓰기 켬"); }
constexpr int flagWidth = 14, flagGap = 6, tagPad = 7;
}

int RecordTarget::getIdealWidth() const
{
    if (parts.isEmpty())
        return 0;

    const auto font = ui::font (ui::type::caption);
    auto width = flagWidth + flagGap + ui::textWidth (font, shownText());

    if (overwrite)
        width += ui::textWidth (font, ui::separator()) + 2 * tagPad + ui::textWidth (ui::font (ui::type::caption, true), overwriteTag());

    return width + 2;
}

void RecordTarget::paint (juce::Graphics& g)
{
    if (parts.isEmpty())
        return;

    const auto& t = ui::theme();
    const auto colour = active ? t.quiet : t.faint;
    const auto font = ui::font (ui::type::caption);
    auto area = getLocalBounds();

    ui::icons::draw (g, ui::Icon::flag, area.removeFromLeft (flagWidth).toFloat().withSizeKeepingCentre (14.0f, 14.0f), colour);
    area.removeFromLeft (flagGap);

    g.setColour (colour);
    g.setFont (font);
    const auto text = shownText();
    const auto tagWidth = overwrite ? ui::textWidth (font, ui::separator()) + 2 * tagPad + ui::textWidth (ui::font (ui::type::caption, true), overwriteTag()) : 0;
    g.drawText (text, area.removeFromLeft (juce::jmin (area.getWidth() - tagWidth, ui::textWidth (font, text))), juce::Justification::centredLeft, true);

    if (overwrite)
    {
        // 덮어쓰기 켬: 노란 꼬리표 (친 악기의 옛 음표를 지운다)
        g.drawText (ui::separator(), area.removeFromLeft (ui::textWidth (font, ui::separator())), juce::Justification::centred, false);
        const auto tag = area.toFloat().withSizeKeepingCentre (area.toFloat().getWidth(), 20.0f).reduced (0.5f);
        g.setColour (t.spark.withAlpha (t.dark ? 0.10f : 0.18f));
        g.fillRoundedRectangle (tag, 5.0f);
        g.setColour (t.spark.withAlpha (t.dark ? 0.55f : 0.9f));
        g.drawRoundedRectangle (tag, 5.0f, 1.0f);
        g.setColour (t.warning);
        g.setFont (ui::font (ui::type::caption, true));
        g.drawText (overwriteTag(), tag, juce::Justification::centred, false);
    }
}

//==============================================================================
DropButton::DropButton()
{
    ui::noFocus (*this);
}

void DropButton::setPrefix (const juce::String& newPrefix)
{
    prefix = newPrefix;
    repaint();
}

namespace
{
constexpr int dropPadLeft = 10, dropPadRight = 7, dropChevron = 14, dropGap = 5, dropIconGap = 6;
}

int DropButton::getIdealWidth() const
{
    auto width = dropPadLeft + ui::textWidth (ui::buttonFont (*this), getButtonText()) + dropGap + dropChevron + dropPadRight;

    if (ui::getButtonIcon (*this).has_value())
        width += ui::size::icon + dropIconGap;

    if (prefix.isNotEmpty())
        width += ui::textWidth (ui::font (ui::type::caption), prefix) + dropGap;

    return width;
}

void DropButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& t = ui::theme();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), highlighted, down);

    const auto quiet = ui::getButtonKind (*this) == ui::ButtonKind::quiet && ! getToggleState() && ! highlighted;
    const auto ink = ! isEnabled() ? t.disabledText : quiet ? t.quiet : t.text;
    auto area = getLocalBounds().withTrimmedLeft (dropPadLeft).withTrimmedRight (dropPadRight);

    ui::icons::draw (g, ui::Icon::chevronDown, area.removeFromRight (dropChevron).toFloat().withSizeKeepingCentre (14.0f, 14.0f),
                     isEnabled() ? t.muted : t.disabledText);
    area.removeFromRight (dropGap);

    if (const auto icon = ui::getButtonIcon (*this))
    {
        ui::icons::draw (g, *icon, area.removeFromLeft (ui::size::icon).toFloat().withSizeKeepingCentre (16.0f, 16.0f), ink);
        area.removeFromLeft (dropIconGap);
    }

    if (prefix.isNotEmpty())
    {
        const auto prefixFont = ui::font (ui::type::caption);
        g.setColour (isEnabled() ? t.muted : t.disabledText);
        g.setFont (prefixFont);
        g.drawText (prefix, area.removeFromLeft (juce::jmin (area.getWidth(), ui::textWidth (prefixFont, prefix))), juce::Justification::centredLeft, false);
        area.removeFromLeft (dropGap);
    }

    g.setColour (ink);
    g.setFont (ui::buttonFont (*this));
    g.drawText (getButtonText(), area, juce::Justification::centredLeft, true);
}

} // namespace scorecontrols
