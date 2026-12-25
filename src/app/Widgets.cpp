#include "Widgets.h"

namespace ui
{

namespace
{

void noFocusOn (juce::Component& component)
{
    component.setWantsKeyboardFocus (false);
    component.setMouseClickGrabsKeyboardFocus (false);
}

const juce::Identifier tailProperty { "uiTailWidth" };
constexpr int tailGap = 6;

} // namespace

//==============================================================================
SwitchChip::SwitchChip (const juce::String& text)
    : juce::ToggleButton (text)
{
    setToggleStyle (*this, ToggleStyle::chip);
    noFocusOn (*this);
}

void SwitchChip::setTailWidth (int width)
{
    tailWidth = juce::jmax (0, width);
    getProperties().set (tailProperty, tailWidth > 0 ? tailWidth + tailGap : 0);
    repaint();
}

int SwitchChip::getIdealWidth() const
{
    return idealButtonWidth (*this) + (tailWidth > 0 ? tailWidth + tailGap : 0);
}

void SwitchChip::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    getLookAndFeel().drawToggleButton (g, *this, highlighted, down);

    if (tailWidth > 0 && paintTail != nullptr)
        paintTail (g, getLocalBounds().withTrimmedRight (11).removeFromRight (tailWidth));
}

//==============================================================================
IconButton::IconButton (Icon icon, const juce::String& tooltip, ButtonKind kind)
{
    setButtonIcon (*this, icon);
    setButtonKind (*this, kind);
    setTooltip (tooltip);
    setTitle (tooltip);    // 화면 읽기 프로그램용 이름
    noFocusOn (*this);
}

void IconButton::setIcon (Icon icon)
{
    setButtonIcon (*this, icon);
}

//==============================================================================
SplitButton::SplitButton()
{
    for (auto* part : { static_cast<juce::TextButton*> (&mainPart), static_cast<juce::TextButton*> (&menuPart) })
    {
        noFocusOn (*part);
        addAndMakeVisible (*part);
    }

    mainPart.setConnectedEdges (juce::Button::ConnectedOnRight);
    menuPart.setConnectedEdges (juce::Button::ConnectedOnLeft);
    mainPart.onClick = [this] { if (onClick) onClick(); };
    menuPart.onClick = [this] { if (onMenu) onMenu(); };
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void SplitButton::setText (const juce::String& text)
{
    mainPart.setButtonText (text);
}

void SplitButton::setIcon (std::optional<Icon> icon)
{
    if (icon.has_value())
        setButtonIcon (mainPart, *icon);
    else
        clearButtonIcon (mainPart);
}

void SplitButton::setKind (ButtonKind kind)
{
    setButtonKind (mainPart, kind);

    // ▾ 칸은 보조 버튼 모양 (조용한 묶음이면 조용하게). 녹음 · 주요 버튼의 색은 본 버튼에만 쓴다.
    setButtonKind (menuPart, kind == ButtonKind::quiet ? ButtonKind::quiet : ButtonKind::secondary);
    repaint();
}

void SplitButton::setMenuText (const juce::String& prefix, const juce::String& value)
{
    menuPart.prefix = prefix;
    menuPart.value = value;
    resized();
    repaint();
}

void SplitButton::setTooltips (const juce::String& main, const juce::String& menu)
{
    mainPart.setTooltip (main);
    menuPart.setTooltip (menu);
}

int SplitButton::getIdealWidth() const
{
    return idealButtonWidth (mainPart) + menuPart.getIdealWidth();
}

void SplitButton::setMenuHidden (bool shouldHide)
{
    if (menuHidden == shouldHide)
        return;

    menuHidden = shouldHide;
    menuPart.setVisible (! menuHidden);
    mainPart.setConnectedEdges (menuHidden ? 0 : juce::Button::ConnectedOnRight);
    resized();
    repaint();
}

void SplitButton::resized()
{
    auto area = getLocalBounds();
    // 좁으면 절반까지. 본 칸이 짧으면(녹화) 그 글이 들어가고 남는 만큼 더 쓴다.
    const auto room = juce::jmax (area.getWidth() / 2, area.getWidth() - idealButtonWidth (mainPart));
    const auto menuWidth = juce::jmin (menuPart.getIdealWidth(), room);
    menuPart.setBounds (area.removeFromRight (menuWidth));
    mainPart.setBounds (menuHidden ? getLocalBounds() : area);
}

void SplitButton::paintOverChildren (juce::Graphics& g)
{
    if (menuHidden)
        return;

    // 두 칸 사이 1px 틈에 나눔선
    const auto& t = theme();
    const auto x = static_cast<float> (menuPart.getX()) - 1.0f;
    const auto inset = juce::jmin (7.0f, static_cast<float> (getHeight()) * 0.25f);

    g.setColour (isEnabled() ? t.lineStrong.brighter (t.dark ? 0.12f : 0.0f) : t.line);
    g.fillRect (juce::Rectangle<float> (x, inset, 1.0f, static_cast<float> (getHeight()) - 2.0f * inset));
}

void SplitButton::enablementChanged()
{
    mainPart.setEnabled (isEnabled());
    menuPart.setEnabled (isEnabled());
}

void SplitButton::MenuPart::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& t = theme();
    getLookAndFeel().drawButtonBackground (g, *this, findColour (juce::TextButton::buttonColourId), highlighted, down);

    auto area = getLocalBounds();
    const auto chevronColour = isEnabled() ? t.muted : t.disabledText;

    if (prefix.isEmpty() && value.isEmpty())
    {
        icons::draw (g, Icon::chevronDown, area.toFloat().withSizeKeepingCentre (14.0f, 14.0f), chevronColour);
        return;
    }

    area.removeFromLeft (9);
    area.removeFromRight (7);
    icons::draw (g, Icon::chevronDown, area.removeFromRight (14).toFloat().withSizeKeepingCentre (14.0f, 14.0f), chevronColour);
    area.removeFromRight (5);

    if (prefix.isNotEmpty())
    {
        const auto prefixFont = font (type::caption);
        g.setFont (prefixFont);
        g.setColour (isEnabled() ? t.muted : t.disabledText);
        g.drawText (prefix, area.removeFromLeft (juce::jmin (area.getWidth(), textWidth (prefixFont, prefix))), juce::Justification::centredLeft, false);
        area.removeFromLeft (5);
    }

    g.setFont (font (getHeight() < 24 ? type::caption : type::body));
    g.setColour (isEnabled() ? t.text : t.disabledText);
    g.drawFittedText (value, area, juce::Justification::centredLeft, 1, 1.0f);
}

int SplitButton::MenuPart::getIdealWidth() const
{
    if (prefix.isEmpty() && value.isEmpty())
        return 28;

    auto width = 9 + 5 + 14 + 7;

    if (prefix.isNotEmpty())
        width += textWidth (font (type::caption), prefix) + 5;

    return width + textWidth (font (type::body), value);
}

//==============================================================================
Chip::Chip (Kind kindToUse)
    : kind (kindToUse)
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    setRepaintsOnMouseActivity (true);
}

void Chip::setKind (Kind newKind)               { kind = newKind; repaint(); }
void Chip::setText (const juce::String& newText) { text = newText; repaint(); }
void Chip::setIcon (std::optional<Icon> newIcon) { icon = newIcon; repaint(); }
void Chip::setNavigation (bool shown)            { navigation = shown; repaint(); }
void Chip::setClickable (bool shouldClick)       { clickable = shouldClick; setMouseCursor (juce::MouseCursor::NormalCursor); repaint(); }

int Chip::getIdealWidth() const
{
    auto width = 10 + textWidth (font (type::caption, true), text) + 10;

    if (icon.has_value())
        width += 14 + 6;

    if (navigation)
        width += 2 * navWidth;

    return width;
}

juce::Rectangle<int> Chip::areaOf (Part part) const
{
    auto area = getLocalBounds();
    auto next = navigation ? area.removeFromRight (navWidth) : juce::Rectangle<int>();
    auto previous = navigation ? area.removeFromRight (navWidth) : juce::Rectangle<int>();

    switch (part)
    {
        case Part::main:        return area;
        case Part::previous:    return previous;
        case Part::next:        return next;
        case Part::none:        break;
    }

    return {};
}

Chip::Part Chip::partAt (juce::Point<int> point) const
{
    for (const auto part : { Part::main, Part::previous, Part::next })
        if (areaOf (part).contains (point))
            return part;

    return Part::none;
}

void Chip::paint (juce::Graphics& g)
{
    const auto& t = theme();
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    const auto radius = juce::jmin (t.radius.chip, bounds.getHeight() * 0.5f);
    const auto enabled = isEnabled();

    juce::Colour fill, outline, ink;

    switch (kind)
    {
        case Kind::warning:    fill = t.spark.withAlpha (t.dark ? 0.08f : 0.16f); outline = t.spark.withAlpha (t.dark ? 0.45f : 0.9f); ink = t.warning; break;
        case Kind::record:     fill = t.ember.withAlpha (0.12f); outline = t.ember.withAlpha (0.5f); ink = t.emberInk; break;
        case Kind::neutral:    fill = t.field; outline = t.lineStrong; ink = t.text; break;
        case Kind::call:       fill = t.flame; outline = t.flame; ink = t.flameText; break;
    }

    if (! enabled)
    {
        fill = t.disabledFill;
        outline = t.line;
        ink = t.disabledText;
    }

    g.setColour (fill);
    g.fillRoundedRectangle (bounds, radius);

    if (enabled && clickable && hot != Part::none)
    {
        g.saveState();
        juce::Path shape;
        shape.addRoundedRectangle (bounds, radius);
        g.reduceClipRegion (shape);
        g.setColour (pressed == hot ? t.pressed : t.hover);
        g.fillRect (areaOf (hot));
        g.restoreState();
    }

    g.setColour (outline);
    g.drawRoundedRectangle (bounds, radius, 1.0f);

    auto main = areaOf (Part::main).reduced (10, 0);

    if (icon.has_value())
    {
        icons::draw (g, *icon, main.removeFromLeft (14).toFloat().withSizeKeepingCentre (14.0f, 14.0f), ink);
        main.removeFromLeft (6);
    }

    g.setColour (ink);
    g.setFont (font (type::caption, true));
    g.drawFittedText (text, main, juce::Justification::centredLeft, 1, 1.0f);

    if (navigation)
    {
        const auto previous = areaOf (Part::previous), next = areaOf (Part::next);
        g.setColour (outline);
        g.fillRect (juce::Rectangle<int> (previous.getX(), 1, 1, getHeight() - 2));
        icons::draw (g, Icon::chevronLeft, previous.toFloat().withSizeKeepingCentre (14.0f, 14.0f), ink);
        icons::draw (g, Icon::chevronRight, next.toFloat().withSizeKeepingCentre (14.0f, 14.0f), ink);
    }
}

void Chip::mouseMove (const juce::MouseEvent& event)
{
    const auto part = clickable ? partAt (event.getPosition()) : Part::none;

    if (part != hot)
    {
        hot = part;
        setMouseCursor (part != Part::none ? juce::MouseCursor::PointingHandCursor : juce::MouseCursor::NormalCursor);
        repaint();
    }
}

void Chip::mouseExit (const juce::MouseEvent&)
{
    hot = Part::none;
    repaint();
}

void Chip::mouseDown (const juce::MouseEvent& event)
{
    pressed = clickable && isEnabled() ? partAt (event.getPosition()) : Part::none;
    repaint();
}

void Chip::mouseUp (const juce::MouseEvent& event)
{
    const auto part = pressed;
    pressed = Part::none;
    repaint();

    if (part == Part::none || part != partAt (event.getPosition()) || ! event.mouseWasClicked())
        return;

    if (part == Part::main && onClick)
        onClick();
    else if (part == Part::previous && onPrevious)
        onPrevious();
    else if (part == Part::next && onNext)
        onNext();
}

//==============================================================================
StatusLamp::StopButton::StopButton()
    : juce::Button ({})
{
    noFocusOn (*this);
}

void StatusLamp::StopButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    const auto& t = theme();
    const auto circle = getLocalBounds().toFloat().reduced (0.5f);

    g.setColour (recordKind ? t.emberFill : t.select);
    g.fillEllipse (circle);

    if (highlighted || down)
    {
        g.setColour (down ? t.pressed : t.hover);
        g.fillEllipse (circle);
    }

    icons::draw (g, Icon::stop, circle.withSizeKeepingCentre (12.0f, 12.0f), recordKind ? t.emberFillInk : t.text);
}

StatusLamp::StatusLamp()
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    addChildComponent (stopButton);
    stopButton.onClick = [this] { if (onStop) onStop(); };
    setVisible (false);
}

void StatusLamp::setState (const State& newState)
{
    if (newState == state)
        return;

    state = newState;
    stopButton.recordKind = state.kind == Kind::record || stopRecordColour;
    setVisible (isActive());
    stopButton.repaint();
    repaint();
}

void StatusLamp::clear()
{
    setState ({});
}

void StatusLamp::setStop (bool shown, const juce::String& tooltip, bool recordColour)
{
    if (stopShown == shown && stopButton.getTooltip() == tooltip && stopRecordColour == recordColour)
        return;

    stopShown = shown;
    stopRecordColour = recordColour;
    stopButton.recordKind = state.kind == Kind::record || stopRecordColour;
    stopButton.setTooltip (tooltip);
    stopButton.setTitle (tooltip);
    stopButton.setVisible (shown);
    resized();
    repaint();
}

namespace
{

int leadWidthOf (const StatusLamp::State& state)
{
    if (state.kind == StatusLamp::Kind::record)
        return 8 + 8;

    if (state.beats > 0)
        return state.beats * 7 + (state.beats - 1) * 4 + 8;

    if (state.icon.has_value())
        return 14 + 8;

    return 0;
}

int tailWidthOf (const StatusLamp::State& state)
{
    return state.tail.isEmpty() ? 0 : 8 + textWidth (font (type::body, true), juce::String::fromUTF8 ("\xc2\xb7")) + 8 + textWidth (numberFont (type::body, true), state.tail);
}

int moreWidthOf (const StatusLamp::State& state)
{
    return state.more > 0 ? 8 + textWidth (numberFont (type::small, true), "+" + juce::String (state.more)) + 12 : 0;
}

} // namespace

int StatusLamp::getIdealWidth() const
{
    if (! isActive())
        return 0;

    return 14 + leadWidthOf (state) + textWidth (font (type::body, true), state.text) + tailWidthOf (state) + moreWidthOf (state)
         + (stopShown ? 3 + 24 + 3 : 14);
}

void StatusLamp::resized()
{
    const auto side = juce::jmin (24, getHeight() - 6);
    stopButton.setBounds (getLocalBounds().removeFromRight (side + 3).withTrimmedRight (3).withSizeKeepingCentre (side, side));
}

void StatusLamp::paint (juce::Graphics& g)
{
    if (! isActive())
        return;

    const auto& t = theme();
    const auto bounds = getLocalBounds().toFloat().reduced (0.5f);
    const auto radius = bounds.getHeight() * 0.5f;

    juce::Colour fill = t.field, outline = t.lineStrong, ink = t.text;

    if (state.kind == Kind::record)
    {
        fill = t.dark ? t.field.interpolatedWith (t.ember, 0.12f) : t.dangerFill;
        outline = t.ember.withAlpha (0.5f);
        ink = t.emberInk;
    }
    else if (state.kind == Kind::warning)
    {
        fill = t.field.interpolatedWith (t.spark, t.dark ? 0.08f : 0.16f);
        outline = t.spark.withAlpha (t.dark ? 0.45f : 0.9f);
        ink = t.warning;
    }

    g.setColour (fill);
    g.fillRoundedRectangle (bounds, radius);

    // 진행: 바탕이 왼쪽부터 차오른다
    if (state.progress >= 0.0f)
    {
        g.saveState();
        juce::Path shape;
        shape.addRoundedRectangle (bounds, radius);
        g.reduceClipRegion (shape);
        g.setColour (t.select);
        g.fillRect (bounds.withWidth (bounds.getWidth() * juce::jlimit (0.0f, 1.0f, state.progress)));
        g.restoreState();
    }

    g.setColour (outline);
    g.drawRoundedRectangle (bounds, radius, 1.0f);

    auto area = getLocalBounds().withTrimmedLeft (14).withTrimmedRight (stopShown ? 3 + 24 + 3 : 14);

    // 앞머리
    if (state.kind == Kind::record)
    {
        const auto dot = area.removeFromLeft (8).toFloat().withSizeKeepingCentre (8.0f, 8.0f);
        g.setColour (t.ember.withAlpha (0.22f));
        g.fillEllipse (dot.expanded (3.0f));
        g.setColour (t.ember);
        g.fillEllipse (dot);
        area.removeFromLeft (8);
    }
    else if (state.beats > 0)
    {
        for (int i = 0; i < state.beats; ++i)
        {
            const auto dot = area.removeFromLeft (7).toFloat().withSizeKeepingCentre (7.0f, 7.0f);
            g.setColour (i < state.beat ? t.text : (i == state.beat ? t.flame : t.onLine));
            g.fillEllipse (dot);

            if (i < state.beats - 1)
                area.removeFromLeft (4);
        }

        area.removeFromLeft (8);
    }
    else if (state.icon.has_value())
    {
        icons::draw (g, *state.icon, area.removeFromLeft (14).toFloat().withSizeKeepingCentre (14.0f, 14.0f), ink);
        area.removeFromLeft (8);
    }

    // 꼬리: "+n" 먼저 오른쪽 끝에, 숫자 꼬리는 자리가 모자라면 뺀다.
    if (state.more > 0)
    {
        const auto badgeText = "+" + juce::String (state.more);
        const auto badgeFont = numberFont (type::small, true);
        const auto badge = area.removeFromRight (textWidth (badgeFont, badgeText) + 12).toFloat().withSizeKeepingCentre (static_cast<float> (textWidth (badgeFont, badgeText) + 12), 18.0f);
        g.setColour (t.on.withAlpha (0.10f));
        g.fillRoundedRectangle (badge, 9.0f);
        g.setColour (t.quiet);
        g.setFont (badgeFont);
        g.drawText (badgeText, badge, juce::Justification::centred, false);
        area.removeFromRight (8);
    }

    const auto textFont = font (type::body, true);
    const auto wantedText = textWidth (textFont, state.text);
    const auto tailWidth = tailWidthOf (state);
    const auto showTail = tailWidth > 0 && wantedText + tailWidth <= area.getWidth();

    g.setColour (ink);
    g.setFont (textFont);
    g.drawFittedText (state.text, area.removeFromLeft (juce::jmin (area.getWidth(), wantedText)), juce::Justification::centredLeft, 1, 1.0f);

    if (showTail)
    {
        area.removeFromLeft (8);
        g.setColour (ink.withMultipliedAlpha (0.7f));
        const auto dotText = juce::String::fromUTF8 ("\xc2\xb7");
        g.drawText (dotText, area.removeFromLeft (textWidth (textFont, dotText)), juce::Justification::centred, false);
        area.removeFromLeft (8);
        g.setColour (ink);
        g.setFont (numberFont (type::body, true));
        g.drawText (state.tail, area, juce::Justification::centredLeft, false);
    }
}

} // namespace ui
