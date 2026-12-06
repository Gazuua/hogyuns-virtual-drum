#include "MixerPage.h"

#include <algorithm>

#include "core/PadKinds.h"

namespace
{

constexpr int minStripWidth = 52, maxStripWidth = 64;    // 패드 줄 폭: 되도록 모든 줄이 들어가게 이 안에서 고른다
constexpr int groupGap = 12;             // 악기 무리 사이
constexpr int groupCaptionHeight = 20;   // 무리 이름 줄
constexpr int fxWidth = 300;             // 이펙트 칸 (펼쳤을 때)
constexpr int fxFoldedWidth = 48;        // 이펙트 칸 (접었을 때)
constexpr int captionWidth = 76;         // 이펙트 칸의 항목 이름 폭
constexpr int legendWidth = 48;          // 패드 줄 왼쪽의 범례 (음량, 팬, 리버브)
constexpr int knobRow = 26;              // 팬 · 리버브 손잡이 한 줄
constexpr int stripButtons = 24;         // 뮤트 · 솔로

/** 패드 줄을 묶는 악기 무리. 색과 같은 규칙(hvd::instrumentOfPad)으로 고른다. */
enum Group
{
    kickGroup,
    snareGroup,
    hihatGroup,
    tomGroup,
    cymbalGroup,
    otherGroup
};

const char* const groupNames[] = { "킥", "스네어", "하이햇", "탐", "심벌", "기타" };

int groupOf (const juce::String& padId)
{
    switch (const auto instrument = hvd::instrumentOfPad (padId.toStdString()))
    {
        case hvd::Instrument::kick:     return kickGroup;
        case hvd::Instrument::snare:    return snareGroup;
        case hvd::Instrument::hihat:    return hihatGroup;
        case hvd::Instrument::tom:      return tomGroup;
        default:                        return hvd::isCymbal (instrument) ? cymbalGroup : otherGroup;
    }
}

/** 패드 이름 버튼: 누르면 그 패드를 들어 본다. 폭이 넉넉하면 오른쪽 위의 작은 ▶가 그것을 알린다 (좁으면 툴팁만).
    이름은 설명 글자로 띄어쓰기와 '+' 뒤에서만 두 줄로 나눈다. 그래도 넘치면 한 단계 작게 쓰고,
    한 낱말이 한 줄에 안 들어가면(사이드스틱) 글자 가운데서 나눈다. */
class PreviewButton final : public juce::TextButton
{
public:
    void paintButton (juce::Graphics& g, bool highlighted, bool down) override
    {
        const auto fill = findColour (juce::TextButton::buttonColourId);
        getLookAndFeel().drawButtonBackground (g, *this, fill, highlighted, down);

        const auto& t = ui::theme();
        const auto ink = isEnabled() ? t.textOn (fill) : t.disabledText;
        const auto showTip = getWidth() >= 60;

        constexpr auto tipSpace = 9, tipReserve = 12;    // ▶ 자리, 그 둘레를 띄운 폭

        if (showTip)
        {
            const auto tip = juce::Rectangle<float> (4.0f, 6.0f).withPosition (static_cast<float> (getWidth() - tipSpace), 5.0f);
            juce::Path triangle;
            triangle.addTriangle (tip.getTopLeft(), tip.getBottomLeft(), { tip.getRight(), tip.getCentreY() });
            g.setColour (ink.withAlpha (highlighted ? 0.9f : 0.5f));
            g.fillPath (triangle);
        }

        const auto area = getLocalBounds().reduced (2, 2);
        auto name = getButtonText().replace ("+", "+ ");

        // "크래시 1"처럼 끝의 짧은 번호는 앞 낱말과 붙여 둔다 (번호 하나만 둘째 줄로 내려가지 않게). 작은 글자로 한 줄에 들어갈 때만.
        if (const auto last = name.lastIndexOfChar (' '); last > 0 && name.length() - last - 1 <= 2
                                                          && ui::textWidth (ui::font (ui::type::small), name) <= area.getWidth())
            name = name.substring (0, last) + juce::String::charToString (static_cast<juce::juce_wchar> (0x00a0)) + name.substring (last + 1);

        const auto firstWidth = showTip ? area.getWidth() - tipReserve : area.getWidth();

        auto f = ui::font (ui::type::caption);
        auto lines = ui::wrapText (name, f, area.getWidth(), 2, firstWidth);

        if (! fits (lines, f, area.getWidth()))
        {
            f = ui::font (ui::type::small);
            lines = ui::wrapText (name, f, area.getWidth(), 2, firstWidth);
        }

        // 한 낱말이 너무 길면 글자 가운데서 두 줄로
        if (! fits (lines, f, area.getWidth()) && lines.size() == 1)
        {
            const auto word = lines[0].trim();
            const auto half = (word.length() + 1) / 2;
            lines = juce::StringArray (word.substring (0, half), word.substring (half));
        }

        const auto lineHeight = juce::roundToInt (f.getHeight());
        auto y = area.getCentreY() - lineHeight * lines.size() / 2;

        g.setColour (ink);
        g.setFont (f);

        for (int i = 0; i < lines.size(); ++i)
        {
            auto line = juce::Rectangle<int> (area.getX(), y, area.getWidth(), lineHeight);

            // 두 줄의 첫 줄: 가운데에 두어도 ▶에 닿지 않으면 그대로, 닿으면 ▶ 자리를 빼고 그 안에 둔다.
            if (showTip && i == 0 && lines.size() > 1 && ui::textWidth (f, lines[i]) > area.getWidth() - 2 * tipReserve)
                line = line.withTrimmedRight (tipReserve);

            ui::drawTextLine (g, lines[i].trim(), line, juce::Justification::centred);
            y += lineHeight;
        }
    }

private:
    static bool fits (const juce::StringArray& lines, const juce::Font& f, int width)
    {
        for (const auto& line : lines)
            if (ui::textWidth (f, line.trim()) > width)
                return false;

        return true;
    }
};

} // namespace

//==============================================================================
void LevelMeter::push (float peak)
{
    const auto next = peak > level ? peak : level * 0.88f;

    if (std::abs (next - level) > 1.0e-4f)
    {
        level = next < 1.0e-4f ? 0.0f : next;
        repaint();
    }
}

void LevelMeter::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();
    const auto bounds = getLocalBounds().toFloat();
    const auto vertical = getHeight() >= getWidth();
    const auto radius = (vertical ? bounds.getWidth() : bounds.getHeight()) * 0.5f;

    // 소리가 없을 때는 슬라이더의 홈보다 옅게 두어 둘째 조절 막대로 보이지 않게 한다.
    g.setColour (t.track.withMultipliedAlpha (0.5f));
    g.fillRoundedRectangle (bounds, radius);

    if (level <= 0.0f)
        return;

    // -48dB ~ 0dB를 막대 길이로 바꾼다.
    const auto decibels = juce::Decibels::gainToDecibels (level, -48.0f);
    const auto fraction = juce::jlimit (0.0f, 1.0f, (decibels + 48.0f) / 48.0f);

    g.setColour (level > 0.95f ? t.danger : (level > 0.6f ? t.warning : t.good));

    if (vertical)
        g.fillRoundedRectangle (bounds.withTop (bounds.getBottom() - bounds.getHeight() * fraction), radius);
    else
        g.fillRoundedRectangle (bounds.withWidth (bounds.getWidth() * fraction), radius);
}

//==============================================================================
/** 패드 줄들을 담는 판. 악기 무리마다 위에 이름을 적는다. */
class MixerPage::StripHolder final : public juce::Component
{
public:
    struct Span
    {
        int x = 0, width = 0;
        juce::String name;
    };

    std::vector<Span> spans;

    void paint (juce::Graphics& g) override
    {
        const auto& t = ui::theme();
        g.setFont (ui::font (ui::type::caption));

        for (const auto& span : spans)
        {
            const auto area = juce::Rectangle<int> (span.x, 0, span.width, groupCaptionHeight);
            g.setColour (t.textMuted);
            g.drawText (span.name, area.reduced (ui::space::tight, 0).withTrimmedBottom (6), juce::Justification::centredLeft, true);
            g.setColour (t.border);
            g.fillRect (area.reduced (ui::space::tight, 0).removeFromBottom (1).translated (0, -2));
        }
    }
};

//==============================================================================
/** 패드 하나의 조절 줄. */
class MixerPage::Strip final : public juce::Component
{
public:
    Strip (MixerPage& ownerToUse, int padToUse, const juce::String& idToUse, const juce::String& name)
        : pad (padToUse), group (groupOf (idToUse)), owner (ownerToUse), id (idToUse)
    {
        ui::noFocus (*this);    // 값 글을 눌러 손잡이를 돌릴 때 포커스를 가져가지 않게
        ui::setupButton (*this, nameButton, name, [this] { owner.session.previewPad (pad, 0.9f); });
        nameButton.setColour (juce::TextButton::buttonColourId, ui::theme().padTint (ui::padColour (id)));
        nameButton.setTooltip (name + ko (" · 들어 보기"));

        fader.setSliderStyle (juce::Slider::LinearVertical);
        fader.setTextBoxStyle (juce::Slider::TextBoxBelow, false, minStripWidth - 6, 18);
        // 패드 음량은 0 ~ 10배. 1.0이 가운데에 오게 해서 자주 쓰는 0 ~ 2를 세밀하게 움직인다.
        fader.setRange (0.0, static_cast<double> (hvd::maxPadVolume), 0.01);
        fader.setSkewFactorFromMidPoint (1.0);
        fader.setDoubleClickReturnValue (true, 1.0);

        // 값 상자는 킷 화면과 같은 꼴(×1.00)
        fader.textFromValueFunction = [] (double value) { return ko ("×") + juce::String (value, 2); };
        fader.valueFromTextFunction = [] (const juce::String& text) { return text.retainCharacters ("0123456789.").getDoubleValue(); };
        fader.updateText();
        fader.setScrollWheelEnabled (false);
        fader.setTooltip (ko ("음량"));
        fader.setComponentID ("volume:" + idToUse);
        ui::noFocus (fader);
        addAndMakeVisible (fader);
        addAndMakeVisible (meter);
        meter.setInterceptsMouseClicks (false, false);

        ui::setupKnob (*this, pan, -1.0, 1.0, 0.01, 0.0);
        ui::setupKnob (*this, send, 0.0, 1.0, 0.01, 1.0);
        pan.setPopupDisplayEnabled (false, false, nullptr);     // 값은 손잡이 아래에 적는다
        send.setPopupDisplayEnabled (false, false, nullptr);
        pan.setTooltip (ko ("팬"));
        send.setTooltip (ko ("리버브로 보내는 양"));

        // 작은 손잡이는 홈을 칩 테두리 색으로 (밝은 테마에서도 보이게)
        pan.setColour (juce::Slider::rotarySliderOutlineColourId, ui::theme().lineStrong);
        send.setColour (juce::Slider::rotarySliderOutlineColourId, ui::theme().lineStrong);

        // 손잡이 오른쪽에 값 ("C", "L20", "100%"). 무엇인지는 왼쪽 범례에 한 번 적는다.
        ui::setupLabel (*this, panCaption, {}, ui::Text::small);
        ui::setupLabel (*this, sendCaption, {}, ui::Text::small);
        panCaption.setFont (ui::numberFont (ui::type::small));
        sendCaption.setFont (ui::numberFont (ui::type::small));
        panCaption.setBorderSize ({});
        sendCaption.setBorderSize ({});
        panCaption.setJustificationType (juce::Justification::centredLeft);
        sendCaption.setJustificationType (juce::Justification::centredLeft);
        panCaption.setInterceptsMouseClicks (false, false);    // 눌림은 줄(Strip)이 받아 손잡이로 넘긴다
        sendCaption.setInterceptsMouseClicks (false, false);
        panCaption.setMinimumHorizontalScale (0.85f);    // 좁은 줄에서 "…"로 자르지 않고 조금 좁혀 쓴다
        sendCaption.setMinimumHorizontalScale (0.85f);

        ui::setupButton (*this, muteButton, "M", [this] { owner.session.setPadMuted (pad, muteButton.getToggleState()); });
        ui::setupButton (*this, soloButton, "S", [this] { owner.session.setPadSolo (pad, soloButton.getToggleState()); });
        muteButton.setClickingTogglesState (true);
        soloButton.setClickingTogglesState (true);
        muteButton.setColour (juce::TextButton::buttonOnColourId, ui::theme().danger);    // 켜지면 빨간 바탕
        muteButton.setTooltip (ko ("뮤트"));
        soloButton.setTooltip (ko ("솔로 · 이 패드만 듣기"));

        const auto bind = [this] (juce::Slider& slider, const char* field)
        {
            slider.onValueChange = [this, &slider, field]
            {
                if (owner.updating)
                    return;

                owner.session.setPadValue (pad, field, slider.getValue());
                owner.session.markKitEdited();
                updateCaptions();
            };
        };

        bind (fader, "volume");
        bind (pan, "pan");
        bind (send, "reverbSend");
        refresh();
    }

    void refresh()
    {
        auto& source = owner.session;

        // 끌고 있는 손잡이는 건드리지 않는다.
        if (! fader.isMouseButtonDown())
            fader.setValue (source.getPadValue (pad, "volume"), juce::dontSendNotification);

        if (! pan.isMouseButtonDown())
            pan.setValue (source.getPadValue (pad, "pan"), juce::dontSendNotification);

        if (! send.isMouseButtonDown())
            send.setValue (source.getPadValue (pad, "reverbSend"), juce::dontSendNotification);

        muteButton.setToggleState (source.isPadMuted (pad), juce::dontSendNotification);
        soloButton.setToggleState (source.isPadSolo (pad), juce::dontSendNotification);
        updateCaptions();
    }

    /** 리버브 양이 0이면 보내기 손잡이는 소리를 바꾸지 못하므로 흐리게 둔다 (움직일 수는 있다). */
    void setReverbOn (bool on)
    {
        send.setAlpha (on ? 1.0f : 0.45f);
        sendCaption.setColour (juce::Label::textColourId, on ? ui::theme().muted : ui::theme().disabledText);
        send.setTooltip (on ? ko ("리버브로 보내는 양") : ko ("리버브로 보내는 양 · 리버브 양이 0이라 지금은 안 들림"));
    }

    /** 범례(MixerPage)가 줄을 맞추는 자리: 이 줄 안에서 팬 · 리버브 손잡이의 세로 가운데. */
    static int panRowCentre (int height)     { return height - stripButtons - ui::space::small - knobRow - ui::space::tight - knobRow / 2; }
    static int sendRowCentre (int height)    { return height - stripButtons - ui::space::small - knobRow / 2; }

    void resized() override
    {
        auto area = getLocalBounds().reduced (2, 0);
        nameButton.setBounds (area.removeFromTop (40));
        area.removeFromTop (ui::space::small);

        auto buttons = area.removeFromBottom (stripButtons);
        muteButton.setBounds (buttons.removeFromLeft (buttons.getWidth() / 2).reduced (1, 0));
        soloButton.setBounds (buttons.reduced (1, 0));
        area.removeFromBottom (ui::space::small);

        // 손잡이 두 줄: 팬, 리버브 (손잡이 오른쪽에 값). 값 글을 눌러 끌어도 손잡이가 움직인다 (mouseDown 등).
        auto sendRow = area.removeFromBottom (knobRow);
        area.removeFromBottom (ui::space::tight);
        auto panRow = area.removeFromBottom (knobRow);
        panArea = panRow;
        sendArea = sendRow;
        // 값 글("L100", "100%")이 다 들어가는 만큼만 키운다. 값 글을 끌어도 돌므로 작아도 잡기 어렵지 않다.
        const auto valueWidth = ui::textWidth (sendCaption.getFont(), "100%") + 2;
        const auto knobSize = juce::jlimit (18, 24, panRow.getWidth() - valueWidth);
        pan.setBounds (panRow.removeFromLeft (knobSize).withSizeKeepingCentre (knobSize, knobSize));
        panCaption.setBounds (panRow.withTrimmedLeft (1));
        send.setBounds (sendRow.removeFromLeft (knobSize).withSizeKeepingCentre (knobSize, knobSize));
        sendCaption.setBounds (sendRow.withTrimmedLeft (1));
        area.removeFromBottom (ui::space::small);

        fader.setBounds (area);

        // 미터: 페이더 홈 바로 오른쪽의 가는 막대 (값 상자와 손잡이 반지름만큼은 비운다)
        const auto thumb = 7;
        const auto track = area.withTrimmedBottom (18 + thumb).withTrimmedTop (thumb);
        meter.setBounds (track.getCentreX() + 4, track.getY(), 3, track.getHeight());
    }

    // 손잡이 옆 값 글을 눌러 끌어도 그 손잡이를 돌린다 (손잡이가 작아 잡기 어렵다). 두 번 누르면 처음 값.
    void mouseDown (const juce::MouseEvent& event) override
    {
        dragged = knobAt (event.getPosition());

        if (dragged != nullptr)
            dragged->mouseDown (event.getEventRelativeTo (dragged));
    }

    void mouseDrag (const juce::MouseEvent& event) override
    {
        if (dragged != nullptr)
            dragged->mouseDrag (event.getEventRelativeTo (dragged));
    }

    void mouseUp (const juce::MouseEvent& event) override
    {
        if (dragged != nullptr)
            dragged->mouseUp (event.getEventRelativeTo (dragged));

        dragged = nullptr;
    }

    void mouseDoubleClick (const juce::MouseEvent& event) override
    {
        if (auto* knob = knobAt (event.getPosition()))
            knob->mouseDoubleClick (event.getEventRelativeTo (knob));
    }

    LevelMeter meter;
    const int pad;
    const int group;

private:
    juce::Slider* knobAt (juce::Point<int> position)
    {
        return panArea.contains (position) ? &pan : sendArea.contains (position) ? &send : nullptr;
    }

    /** 손잡이 옆의 값: 팬 "C" · "L20", 리버브로 보내는 양 "100%". */
    void updateCaptions()
    {
        panCaption.setText (ui::formatPan (pan.getValue()), juce::dontSendNotification);
        sendCaption.setText (ui::formatPercent (send.getValue() * 100.0), juce::dontSendNotification);
    }

    MixerPage& owner;
    juce::String id;
    PreviewButton nameButton;
    juce::TextButton muteButton, soloButton;
    juce::Slider fader, pan, send;
    juce::Label panCaption, sendCaption;
    juce::Rectangle<int> panArea, sendArea;    // 손잡이와 값 글을 합친 줄
    juce::Slider* dragged = nullptr;
};

//==============================================================================
MixerPage::MixerPage (Session& sessionToUse)
    : session (sessionToUse),
      holder (std::make_unique<StripHolder>())
{
    viewport.setViewedComponent (holder.get(), false);
    viewport.setScrollBarsShown (false, true);
    ui::noFocus (viewport);
    addAndMakeVisible (viewport);

    ui::setupLabel (*this, masterCaption, ko ("전체 음량"), ui::Text::caption);
    masterCaption.setJustificationType (juce::Justification::centredRight);
    addAndMakeVisible (masterSlider);
    addAndMakeVisible (masterMeter);
    masterMeter.setInterceptsMouseClicks (false, false);

    ui::setupLabel (*this, kitTitle, {}, ui::Text::section);
    kitTitle.setFont (ui::font (ui::type::section, true));
    kitTitle.setTooltip (ko ("패드 줄과 이펙트 값은 이 킷에 저장"));
    ui::setupLabel (*this, eqTitle, "EQ", ui::Text::heading);
    ui::setupLabel (*this, compTitle, ko ("컴프레서"), ui::Text::heading);
    ui::setupLabel (*this, reverbTitle, ko ("리버브"), ui::Text::heading);
    ui::setupLabel (*this, reductionLabel, {}, ui::Text::caption);
    eqTitle.setTooltip (ko ("드럼 전체의 음색"));
    compTitle.setTooltip (ko ("큰 소리를 눌러 단단하게"));
    reverbTitle.setTooltip (ko ("공간의 울림"));

    // 컴프레서도 리버브처럼 "양" (타격 세기와 헷갈리지 않게)
    const char* const captionTexts[] = { "저음", "중음", "고음", "양", "양", "공간", "고음 감쇠" };

    for (std::size_t i = 0; i < captions.size(); ++i)
        ui::setupLabel (*this, captions[i], ko (captionTexts[i]), ui::Text::caption);

    // 범위와 기본값은 킷 파일이 받는 값(hvd::fxFields)을 따른다. 슬라이더가 더 좁으면 손으로 적은 값이 깎여 저장된다.
    const auto setupFx = [this] (juce::Slider& slider, float hvd::FxSettings::* member, const char* id, double step, const juce::String& suffix, int decimals)
    {
        for (const auto& field : hvd::fxFields)
            if (field.member == member)
                ui::setupSlider (*this, slider, field.minimum, field.maximum, step, field.fallback, suffix, decimals);

        slider.setComponentID (id);
    };

    setupFx (eqLow, &hvd::FxSettings::eqLowDb, "eqLow", 0.1, "dB", 1);
    setupFx (eqMid, &hvd::FxSettings::eqMidDb, "eqMid", 0.1, "dB", 1);
    setupFx (eqHigh, &hvd::FxSettings::eqHighDb, "eqHigh", 0.1, "dB", 1);
    setupFx (comp, &hvd::FxSettings::compAmount, "comp", 0.01, {}, 2);
    setupFx (reverbLevel, &hvd::FxSettings::reverbLevel, "reverbLevel", 0.01, {}, 2);
    setupFx (reverbSize, &hvd::FxSettings::reverbSize, "reverbSize", 0.01, {}, 2);
    setupFx (reverbDamp, &hvd::FxSettings::reverbDamp, "reverbDamp", 0.01, {}, 2);

    for (auto* slider : { &eqLow, &eqMid, &eqHigh, &comp, &reverbLevel, &reverbSize, &reverbDamp })
        slider->onValueChange = [this] { fxChanged(); };

    // 이펙트 켜기/끄기: 값은 그대로 두고 잠깐 꺼서 견줘 듣는다 (파일에는 적지 않는다).
    ui::setupToggle (*this, fxToggle, ko ("이펙트"), [this] { setFxBypassed (! fxToggle.getToggleState()); }, true);
    fxToggle.setTooltip (ko ("잠깐 끄기 · 믹서를 떠나면 다시 켜짐"));
    fxToggle.setComponentID ("fxToggle");

    ui::setupButton (*this, resetFxButton, ko ("초기화"), [this] { resetFx(); });
    ui::setButtonKind (resetFxButton, ui::ButtonKind::danger);
    ui::setButtonIcon (resetFxButton, ui::Icon::refresh);
    resetFxButton.setTooltip (ko ("EQ, 컴프레서, 리버브를 처음 값으로"));

    // 이펙트 칸 접기 · 펼치기
    foldButton.onClick = [this] { setEffectsShown (! effectsShown); };
    foldButton.setComponentID ("effectsFold");
    addAndMakeVisible (foldButton);
    effectsShown = static_cast<bool> (session.getSetting ("mixerEffects", false));

    session.addChangeListener (this);
    rebuild();
}

MixerPage::~MixerPage()
{
    session.removeChangeListener (this);

    // 잠깐 꺼 둔 이펙트를 되살린다 (화면이 사라진 뒤에도 꺼진 채로 남지 않게).
    if (fxBypassed)
        session.getEngine().setFxSettings (session.getKitDocument().getFx());
}

void MixerPage::pageHidden()
{
    // 견줘 들으려고 잠깐 끈 이펙트는 믹서를 떠나면 되살린다. 잊고 꺼진 소리로 연주하지 않게.
    // 뮤트·솔로는 일부러 남겨 둘 수 있어 그대로 두고, 상태 줄에 보인다.
    if (fxBypassed)
        setFxBypassed (false);
}

void MixerPage::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();

    // 패드 줄들과 오른쪽 이펙트 칸
    ui::fillPanel (g, stripsPanel);
    ui::fillPanel (g, fxPanel);

    // 범례: 패드 줄의 음량, 팬, 리버브 자리에 한 번씩
    if (! legendArea.isEmpty() && ! strips.empty())
    {
        const auto top = viewport.getY() + groupCaptionHeight;
        const auto height = juce::jmax (200, viewport.getHeight() - 14) - groupCaptionHeight;
        g.setFont (ui::font (ui::type::caption));
        g.setColour (t.muted);

        const auto put = [&] (const juce::String& text, int centreY)
        {
            g.drawText (text, juce::Rectangle<int> (legendArea.getX(), centreY - 9, legendArea.getWidth(), 18), juce::Justification::centredLeft, false);
        };

        put (ko ("음량"), top + 40 + ui::space::small + 14);
        put (ko ("팬"), top + Strip::panRowCentre (height));
        put (ko ("리버브"), top + Strip::sendRowCentre (height));
    }

    // 접은 이펙트 칸: 위에 [‹], 아래로 세로 글 "이펙트". 잠깐 꺼 둔 채 접었으면 "이펙트 꺼짐"을 경고 색으로.
    if (! effectsShown && ! fxPanel.isEmpty())
    {
        juce::Graphics::ScopedSaveState state (g);
        const auto centre = fxPanel.toFloat().getCentre().withY (static_cast<float> (fxPanel.getY() + 48 + 70));
        g.addTransform (juce::AffineTransform::rotation (juce::MathConstants<float>::halfPi, centre.x, centre.y));
        g.setColour (fxBypassed ? t.warning : t.muted);
        g.setFont (ui::font (ui::type::body));
        g.drawText (fxBypassed ? ko ("이펙트 꺼짐") : ko ("이펙트"), juce::Rectangle<float> (140.0f, 20.0f).withCentre (centre),
                    juce::Justification::centred, false);
    }
}

void MixerPage::mouseUp (const juce::MouseEvent& event)
{
    // 접은 이펙트 칸은 어디를 눌러도 펼친다.
    if (! effectsShown && event.eventComponent == this && fxPanel.contains (event.getPosition()) && event.mouseWasClicked())
        setEffectsShown (true);
}

void MixerPage::setEffectsShown (bool shouldShow)
{
    if (effectsShown == shouldShow)
        return;

    effectsShown = shouldShow;
    session.setSetting ("mixerEffects", effectsShown);
    resized();
    repaint();
}

int MixerPage::getNumVisibleStrips() const
{
    const auto visible = viewport.getViewArea();
    auto count = 0;

    for (const auto& strip : strips)
        if (visible.contains (strip->getBounds()))
            ++count;

    return count;
}

void MixerPage::resized()
{
    auto area = getLocalBounds();

    fxPanel = area.removeFromRight (effectsShown ? fxWidth : fxFoldedWidth);
    area.removeFromRight (ui::space::medium);
    stripsPanel = area;

    //==============================================================================
    // 패드 줄 칸: 윗줄(킷 이름 …… 전체 음량), 왼쪽 범례, 패드 줄들
    auto lane = stripsPanel.reduced (ui::space::large, ui::space::medium);
    auto head = lane.removeFromTop (ui::space::control);
    auto master = head.removeFromRight (juce::jmin (300, head.getWidth() / 2));
    masterMeter.setBounds (master.withTrimmedLeft (captionWidth).withTrimmedRight (52).removeFromBottom (3));
    masterCaption.setBounds (master.removeFromLeft (captionWidth));
    masterSlider.setBounds (master);
    kitTitle.setBounds (head);
    lane.removeFromTop (ui::space::small);

    legendArea = lane.removeFromLeft (legendWidth);
    viewport.setBounds (lane.withTrimmedLeft (-ui::space::tight));
    layoutStrips();

    //==============================================================================
    // 이펙트 칸
    const auto fxComponents = { static_cast<juce::Component*> (&fxToggle), static_cast<juce::Component*> (&eqTitle), static_cast<juce::Component*> (&compTitle),
                                static_cast<juce::Component*> (&reverbTitle), static_cast<juce::Component*> (&reductionLabel), static_cast<juce::Component*> (&resetFxButton),
                                static_cast<juce::Component*> (&eqLow), static_cast<juce::Component*> (&eqMid), static_cast<juce::Component*> (&eqHigh),
                                static_cast<juce::Component*> (&comp), static_cast<juce::Component*> (&reverbLevel), static_cast<juce::Component*> (&reverbSize),
                                static_cast<juce::Component*> (&reverbDamp) };

    for (auto* component : fxComponents)
        component->setVisible (effectsShown);

    for (auto& caption : captions)
        caption.setVisible (effectsShown);

    foldButton.setIcon (effectsShown ? ui::Icon::chevronRight : ui::Icon::chevronLeft);
    foldButton.setTooltip (effectsShown ? ko ("이펙트 접기") : ko ("이펙트 펼치기"));

    if (! effectsShown)
    {
        foldButton.setBounds (fxPanel.withSizeKeepingCentre (ui::space::control, ui::space::control).withY (fxPanel.getY() + ui::space::medium));
        return;
    }

    auto fx = fxPanel.reduced (ui::space::large, ui::space::medium);

    // 윗줄: [이펙트 스위치] …… [›]
    auto titleRow = fx.removeFromTop (ui::space::control);
    foldButton.setBounds (titleRow.removeFromRight (ui::space::control));
    titleRow.removeFromRight (ui::space::small);
    fxToggle.setBounds (titleRow.removeFromLeft (juce::jmin (titleRow.getWidth(), ui::idealButtonWidth (fxToggle) + 4)));
    fx.removeFromTop (ui::space::medium);

    eqTitle.setBounds (fx.removeFromTop (24));
    ui::placeLabelled (fx, captions[0], eqLow, captionWidth);
    ui::placeLabelled (fx, captions[1], eqMid, captionWidth);
    ui::placeLabelled (fx, captions[2], eqHigh, captionWidth);
    fx.removeFromTop (ui::space::small);

    compTitle.setBounds (fx.removeFromTop (24));
    ui::placeLabelled (fx, captions[3], comp, captionWidth);
    reductionLabel.setBounds (fx.removeFromTop (20).withTrimmedLeft (captionWidth));
    fx.removeFromTop (ui::space::tight);

    reverbTitle.setBounds (fx.removeFromTop (24));
    ui::placeLabelled (fx, captions[4], reverbLevel, captionWidth);
    ui::placeLabelled (fx, captions[5], reverbSize, captionWidth);
    ui::placeLabelled (fx, captions[6], reverbDamp, captionWidth);
    fx.removeFromTop (ui::space::medium);

    // [초기화]는 칸 맨 아래 (드문 일, 위험)
    const auto resetWidth = ui::idealButtonWidth (resetFxButton);
    resetFxButton.setBounds (fxPanel.reduced (ui::space::large, ui::space::medium).removeFromBottom (ui::space::control).removeFromLeft (resetWidth));
}

void MixerPage::layoutStrips()
{
    const auto area = viewport.getLocalBounds();
    const auto height = juce::jmax (200, area.getHeight() - 14);    // 가로 스크롤 막대 자리

    // 줄 폭: 모든 줄이 들어가면 그 폭(64까지), 아니면 가장 좁은 폭으로 두고 옆으로 넘긴다.
    auto groups = 0;
    auto lastGroup = -1;

    for (auto& strip : strips)
        if (std::exchange (lastGroup, strip->group) != strip->group)
            ++groups;

    const auto count = juce::jmax (1, static_cast<int> (strips.size()));
    stripWidth = juce::jlimit (minStripWidth, maxStripWidth, (area.getWidth() - groupGap * juce::jmax (0, groups - 1)) / count);

    holder->spans.clear();
    auto x = 0;
    lastGroup = -1;

    for (auto& strip : strips)
    {
        if (strip->group != lastGroup)
        {
            if (lastGroup >= 0)
                x += groupGap;

            holder->spans.push_back ({ x, 0, ko (groupNames[strip->group]) });
            lastGroup = strip->group;
        }

        strip->setBounds (x, groupCaptionHeight, stripWidth, height - groupCaptionHeight);
        holder->spans.back().width = x + stripWidth - holder->spans.back().x;
        x += stripWidth;
    }

    holder->setSize (juce::jmax (area.getWidth(), x), height);
    holder->repaint();
    repaint (legendArea);
}

void MixerPage::rebuild()
{
    shownDocuments = session.getDocumentsSerial();
    const auto* kit = session.getKit();
    juce::StringArray ids;

    if (kit != nullptr)
        for (const auto& pad : kit->pads)
            ids.add (juce::String (pad.id) + "|" + fromUtf8 (pad.name));

    kitTitle.setText (kit != nullptr ? fromUtf8 (kit->name) : ko ("킷 없음"), juce::dontSendNotification);

    // 패드 구성(id와 이름)이 그대로면 값만 다시 읽는다. 끌고 있던 손잡이가 사라지지 않게 하기 위해서다.
    if (ids != stripIds || kit == nullptr)
    {
        strips.clear();
        stripIds = ids;

        if (kit != nullptr)
        {
            const juce::ScopedValueSetter<bool> guard (updating, true);

            for (int i = 0; i < static_cast<int> (kit->pads.size()); ++i)
            {
                const auto& pad = kit->pads[static_cast<std::size_t> (i)];
                strips.push_back (std::make_unique<Strip> (*this, i, juce::String (pad.id), fromUtf8 (pad.name)));
            }

            // 악기별로 묶는다. 무리 안에서는 킷의 순서를 따른다.
            std::stable_sort (strips.begin(), strips.end(), [] (const auto& a, const auto& b) { return a->group < b->group; });

            for (auto& strip : strips)
                holder->addAndMakeVisible (*strip);
        }

        layoutStrips();
    }
    else
    {
        const juce::ScopedValueSetter<bool> guard (updating, true);

        for (auto& strip : strips)
            strip->refresh();
    }

    // 이펙트를 꺼 둔 동안 킷을 다시 읽었으면(엔진이 킷의 값을 받았다) 다시 끈다.
    if (fxBypassed && ! (session.getFx() == hvd::FxSettings {}))
        session.getEngine().setFxSettings ({});

    showFx();
}

void MixerPage::showFx()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);
    // 이펙트를 꺼 둔 동안에도 슬라이더는 킷 파일에 적힌 값을 보인다.
    const auto fx = fxBypassed ? session.getKitDocument().getFx() : session.getFx();

    const auto set = [] (juce::Slider& slider, double value)
    {
        if (! slider.isMouseButtonDown())
            slider.setValue (value, juce::dontSendNotification);
    };

    set (eqLow, fx.eqLowDb);
    set (eqMid, fx.eqMidDb);
    set (eqHigh, fx.eqHighDb);
    set (comp, fx.compAmount);
    set (reverbLevel, fx.reverbLevel);
    set (reverbSize, fx.reverbSize);
    set (reverbDamp, fx.reverbDamp);

    for (auto& strip : strips)
        strip->setReverbOn (fx.reverbLevel > 0.0f);
}

void MixerPage::fxChanged()
{
    if (updating || fxBypassed)
        return;

    hvd::FxSettings fx;
    fx.eqLowDb = static_cast<float> (eqLow.getValue());
    fx.eqMidDb = static_cast<float> (eqMid.getValue());
    fx.eqHighDb = static_cast<float> (eqHigh.getValue());
    fx.compAmount = static_cast<float> (comp.getValue());
    fx.reverbLevel = static_cast<float> (reverbLevel.getValue());
    fx.reverbSize = static_cast<float> (reverbSize.getValue());
    fx.reverbDamp = static_cast<float> (reverbDamp.getValue());

    session.setFx (fx);
    session.markKitEdited();

    for (auto& strip : strips)
        strip->setReverbOn (fx.reverbLevel > 0.0f);
}

void MixerPage::setFxBypassed (bool shouldBypass)
{
    fxBypassed = shouldBypass;
    fxToggle.setToggleState (! fxBypassed, juce::dontSendNotification);
    session.getEngine().setFxSettings (fxBypassed ? hvd::FxSettings {} : session.getKitDocument().getFx());

    // 꺼 둔 동안에는 값을 고칠 수 없게 흐리게 둔다.
    for (auto* component : std::initializer_list<juce::Component*> { &eqTitle, &compTitle, &reverbTitle, &eqLow, &eqMid, &eqHigh, &comp,
                                                                      &reverbLevel, &reverbSize, &reverbDamp, &reductionLabel })
        component->setEnabled (! fxBypassed);

    for (auto& caption : captions)
        caption.setEnabled (! fxBypassed);

    showFx();
    repaint (fxPanel);    // 접은 칸의 "이펙트 꺼짐"
}

void MixerPage::resetFx()
{
    ui::confirm (this, ko ("이펙트 초기화"), ko ("EQ, 컴프레서, 리버브를 처음 값으로 되돌립니다."), ko ("초기화"), [this]
    {
        session.keepKitBackup();
        session.setFx ({});
        session.markKitEdited();

        if (fxBypassed)
            setFxBypassed (false);

        showFx();
    }, true);
}

void MixerPage::tick()
{
    for (auto& strip : strips)
        strip->meter.push (session.getEngine().takePadPeak (strip->pad));

    masterMeter.push (session.getOutputPeak());

    if (++tickCount % 6 == 0)
    {
        const auto reduction = session.getEngine().getGainReductionDb();
        reductionLabel.setText (comp.getValue() > 0.0 && ! fxBypassed ? ko ("줄이는 양 ") + ui::formatDb (reduction) : juce::String(),
                                juce::dontSendNotification);
    }
}
