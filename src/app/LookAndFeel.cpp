#include "LookAndFeel.h"

#include "Text.h"
#include "WindowIcon.h"

namespace ui
{

namespace
{

const juce::Identifier kindProperty { "uiButtonKind" };
const juce::Identifier iconProperty { "uiButtonIcon" };
const juce::Identifier compactProperty { "uiCompact" };
const juce::Identifier toggleStyleProperty { "uiToggleStyle" };
const juce::Identifier roundedProperty { "uiRoundedWindow" };

/** 붙어 있는 쪽은 모서리를 깎지 않는 둥근 네모. 붙은 버튼 사이에는 1px 틈을 둔다. */
juce::Path controlShape (juce::Rectangle<float> bounds, float radius, bool connectedLeft, bool connectedRight)
{
    if (connectedRight)
        bounds.removeFromRight (1.0f);

    radius = juce::jmin (radius, bounds.getHeight() * 0.5f, bounds.getWidth() * 0.5f);

    juce::Path path;
    path.addRoundedRectangle (bounds.getX(), bounds.getY(), bounds.getWidth(), bounds.getHeight(), radius, radius,
                              ! connectedLeft, ! connectedRight, ! connectedLeft, ! connectedRight);
    return path;
}

void strokeInside (juce::Graphics& g, const juce::Path& shape, juce::Colour colour, float thickness = 1.0f)
{
    if (colour.isTransparent())
        return;

    g.saveState();
    g.reduceClipRegion (shape);
    g.setColour (colour);
    g.strokePath (shape, juce::PathStrokeType (thickness * 2.0f));
    g.restoreState();
}

/** 버튼의 바탕색, 글자색, 테두리, 아이콘 색. */
struct ButtonColours
{
    juce::Colour fill, text, outline, icon;
};

bool isFilledKind (ButtonKind kind)
{
    return kind != ButtonKind::quiet && kind != ButtonKind::tab && kind != ButtonKind::segment;
}

/** 녹음 계열 버튼이 지금 '녹음 중' 모양인지 (recording 종류이거나, 켜진 record 종류). */
bool looksRecording (const juce::Button& button)
{
    const auto kind = getButtonKind (button);
    return kind == ButtonKind::recording || (kind == ButtonKind::record && button.getToggleState());
}

ButtonColours coloursFor (const juce::Button& button)
{
    const auto& t = theme();
    const auto on = button.getToggleState();
    const auto kind = getButtonKind (button);
    const auto none = juce::Colours::transparentBlack;

    // 화면이 직접 정해 둔 색(믹서의 악기 색 등)이 있으면 따른다.
    if (on && button.isColourSpecified (juce::TextButton::buttonOnColourId))
    {
        const auto fill = button.findColour (juce::TextButton::buttonOnColourId);
        const auto text = button.isEnabled() ? t.textOn (fill) : t.disabledText;
        return { button.isEnabled() ? fill : t.disabledFill, text, none, text };
    }

    if (! on && button.isColourSpecified (juce::TextButton::buttonColourId))
    {
        const auto fill = button.findColour (juce::TextButton::buttonColourId);
        const auto text = button.isEnabled() ? t.textOn (fill) : t.disabledText;
        return { button.isEnabled() ? fill : t.disabledFill, text, none, text };
    }

    // 쓸 수 없는 것: 종류와 상관없이 정해진 중성색 (알파를 곱하지 않는다)
    if (! button.isEnabled())
    {
        if (! isFilledKind (kind))
            return { none, t.disabledText, none, t.disabledText };

        return { t.disabledFill, t.disabledText, t.dark ? none : t.line, t.disabledText };
    }

    // 켜진 토글: 중성 회색 면과 밝은 테두리
    const ButtonColours selected { t.select, t.text, t.onLine, t.text };

    switch (kind)
    {
        case ButtonKind::primary:      return { t.flame, t.flameText, none, t.flameText };
        case ButtonKind::destroy:      return { t.emberFill, t.emberFillInk, none, t.emberFillInk };
        case ButtonKind::recording:    return { t.emberFill, t.emberFillInk, none, t.emberFillInk };

        case ButtonKind::record:
            if (on)
                return { t.emberFill, t.emberFillInk, none, t.emberFillInk };

            return { t.raised, t.text, t.controlOutline, t.ember };

        case ButtonKind::danger:
            if (on)
                return { t.emberFill, t.emberFillInk, none, t.emberFillInk };

            return { t.dangerFill, t.emberInk, none, t.emberInk };

        case ButtonKind::quiet:
            return on ? selected : ButtonColours { none, t.quiet, none, t.quiet };

        case ButtonKind::tab:
        case ButtonKind::segment:
        case ButtonKind::secondary:
            break;
    }

    if (on)
        return selected;

    return { t.raised, t.text, t.controlOutline, t.text };
}

/** 아이콘: 정해 둔 것, 없으면 녹음 계열의 점 · 네모. */
std::optional<Icon> iconFor (const juce::Button& button)
{
    if (const auto icon = getButtonIcon (button))
        return icon;

    if (getButtonKind (button) == ButtonKind::record)
        return button.getToggleState() ? Icon::stop : Icon::record;

    if (getButtonKind (button) == ButtonKind::recording)
        return Icon::stop;

    return std::nullopt;
}

/** 아이콘의 크기: 아이콘만 있으면 조금 크게, 버튼이 낮으면 줄인다. */
float iconSizeFor (const juce::Button& button, bool alone)
{
    const auto height = static_cast<float> (button.getHeight());
    const auto wanted = static_cast<float> (alone ? size::iconLarge : size::icon);
    return juce::jmin (wanted, juce::jmax (10.0f, height - 10.0f));
}

/** 버튼 안 글자 양옆 여백. */
int paddingFor (const juce::Button& button)
{
    const auto kind = getButtonKind (button);

    if (kind == ButtonKind::tab)
        return isCompact (button) ? 8 : 11;

    if (kind == ButtonKind::segment)
        return isCompact (button) ? 8 : 10;

    return isCompact (button) ? 8 : 12;
}

constexpr int iconGap = 6;

} // namespace

//==============================================================================
void setButtonKind (juce::Button& button, ButtonKind kind)
{
    button.getProperties().set (kindProperty, static_cast<int> (kind));
    button.repaint();
}

ButtonKind getButtonKind (const juce::Button& button)
{
    return static_cast<ButtonKind> (static_cast<int> (button.getProperties().getWithDefault (kindProperty, 0)));
}

void setButtonIcon (juce::Button& button, Icon icon)
{
    button.getProperties().set (iconProperty, static_cast<int> (icon));
    button.repaint();
}

void clearButtonIcon (juce::Button& button)
{
    button.getProperties().remove (iconProperty);
    button.repaint();
}

std::optional<Icon> getButtonIcon (const juce::Button& button)
{
    if (const auto* value = button.getProperties().getVarPointer (iconProperty))
        return static_cast<Icon> (static_cast<int> (*value));

    return std::nullopt;
}

void setCompact (juce::Component& component, bool compact)
{
    if (compact == isCompact (component))
        return;

    component.getProperties().set (compactProperty, compact);
    component.repaint();
}

bool isCompact (const juce::Component& component)
{
    return static_cast<bool> (component.getProperties().getWithDefault (compactProperty, false));
}

void setToggleStyle (juce::Button& button, ToggleStyle style)
{
    button.getProperties().set (toggleStyleProperty, static_cast<int> (style));
    button.repaint();
}

ToggleStyle getToggleStyle (const juce::Button& button)
{
    return static_cast<ToggleStyle> (static_cast<int> (button.getProperties().getWithDefault (toggleStyleProperty, 0)));
}

juce::String typingHint()
{
    return ko ("연주 멈춤  ·  Esc");
}

juce::Font buttonFont (const juce::Button& button)
{
    const auto kind = getButtonKind (button);
    const auto on = button.getToggleState();
    const auto height = static_cast<float> (button.getHeight());

    if (kind == ButtonKind::tab)
        return font (isCompact (button) ? type::body : type::section, on);

    // −, + 같은 기호 한 글자는 조금 크게
    if (const auto text = button.getButtonText(); text.length() == 1 && ! juce::CharacterFunctions::isLetterOrDigit (text[0]))
        return font (juce::jmin (type::number, height * 0.55f));

    const auto bold = kind == ButtonKind::primary || kind == ButtonKind::recording || kind == ButtonKind::destroy
                   || (kind == ButtonKind::record && on) || (kind == ButtonKind::segment && on);

    // 낮은 버튼(24px 아래)은 한 단계 작게. 아직 크기가 없으면(자리를 재는 중) 보통 크기로 잰다.
    return font (height > 0.0f && height < 24.0f ? type::caption : type::body, bold);
}

int idealButtonWidth (const juce::Button& button)
{
    const auto text = button.getButtonText();

    if (auto* toggle = dynamic_cast<const juce::ToggleButton*> (&button))
    {
        const auto style = getToggleStyle (*toggle);
        const auto mark = style == ToggleStyle::checkbox ? size::checkBox : size::switchWidth;
        const auto chipPad = style == ToggleStyle::chip ? 8 + 11 : 0;
        return chipPad + mark + (text.isNotEmpty() ? 8 + textWidth (font (type::body), text) : 0) + 2;
    }

    const auto icon = iconFor (button);

    if (text.isEmpty())
        return icon.has_value() ? juce::jmax (button.getHeight(), size::control) : 2 * paddingFor (button);

    auto width = 2 * paddingFor (button) + textWidth (buttonFont (button), text);

    if (icon.has_value())
        width += size::icon + iconGap;

    return width;
}

void drawSwitch (juce::Graphics& g, juce::Rectangle<float> area, bool on, bool enabled, bool highlighted)
{
    const auto& t = theme();
    const auto track = area.withSizeKeepingCentre (juce::jmin (area.getWidth(), area.getHeight() * 26.0f / 14.0f), area.getHeight());
    const auto radius = track.getHeight() * 0.5f;
    const auto knobSize = track.getHeight() - 4.0f;

    auto trackColour = on ? t.on : t.lineStrong;
    auto knobColour = on ? t.onInk : t.switchKnob;

    if (! enabled)
    {
        trackColour = on ? t.disabledText : t.disabledFill;
        knobColour = on ? t.disabledFill : t.disabledText;
    }
    else if (highlighted)
    {
        trackColour = trackColour.brighter (t.dark ? 0.15f : -0.05f);
    }

    g.setColour (trackColour);
    g.fillRoundedRectangle (track, radius);

    if (! enabled && ! on)
    {
        g.setColour (t.lineStrong);
        g.drawRoundedRectangle (track.reduced (0.5f), radius - 0.5f, 1.0f);
    }

    const auto knobX = on ? track.getRight() - 2.0f - knobSize : track.getX() + 2.0f;
    g.setColour (knobColour);
    g.fillEllipse (knobX, track.getCentreY() - knobSize * 0.5f, knobSize, knobSize);
}

void drawCheckBox (juce::Graphics& g, juce::Rectangle<float> box, bool on, bool enabled, bool highlighted)
{
    const auto& t = theme();
    const auto radius = juce::jmin (5.0f, box.getWidth() * 0.28f);

    if (on)
    {
        g.setColour (enabled ? t.on : t.disabledText);
        g.fillRoundedRectangle (box, radius);

        juce::Path tick;
        tick.startNewSubPath (box.getX() + box.getWidth() * 0.24f, box.getY() + box.getHeight() * 0.53f);
        tick.lineTo (box.getX() + box.getWidth() * 0.43f, box.getY() + box.getHeight() * 0.71f);
        tick.lineTo (box.getX() + box.getWidth() * 0.78f, box.getY() + box.getHeight() * 0.31f);
        g.setColour (enabled ? t.onInk : t.disabledFill);
        g.strokePath (tick, juce::PathStrokeType (juce::jmax (1.6f, box.getWidth() * 0.13f), juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
        return;
    }

    g.setColour (! enabled ? t.disabledText.withAlpha (0.6f) : (highlighted ? t.quiet : t.faint));
    g.drawRoundedRectangle (box.reduced (0.75f), radius, 1.5f);
}

//==============================================================================
LookAndFeel::LookAndFeel()
{
    // 한글이 깨지지 않도록 기본 글꼴을 맑은 고딕으로 둔다. 숫자 칸은 ui::numberFont가 Segoe UI를 고른다.
    setDefaultSansSerifTypefaceName ("Malgun Gothic");
    applyTheme();
}

void LookAndFeel::applyTheme()
{
    const auto& t = theme();

    setColourScheme ({ t.background, t.panel, t.menu,
                       t.line, t.text, t.select,
                       t.text, t.select, t.text });

    const auto set = [this] (int id, juce::Colour colour) { setColour (id, colour); };
    const auto none = juce::Colours::transparentBlack;
    const auto fieldOutline = t.dark ? t.line : t.controlOutline;

    set (juce::ResizableWindow::backgroundColourId, t.background);
    set (juce::DocumentWindow::textColourId, t.text);

    set (juce::Label::textColourId, t.text);
    set (juce::Label::backgroundColourId, none);
    set (juce::Label::outlineColourId, none);
    set (juce::Label::textWhenEditingColourId, t.text);
    set (juce::Label::backgroundWhenEditingColourId, t.field);
    set (juce::Label::outlineWhenEditingColourId, t.onLine);

    set (juce::TextButton::buttonColourId, t.raised);
    set (juce::TextButton::buttonOnColourId, t.select);
    set (juce::TextButton::textColourOffId, t.text);
    set (juce::TextButton::textColourOnId, t.text);

    set (juce::ToggleButton::textColourId, t.text);
    set (juce::ToggleButton::tickColourId, t.onInk);
    set (juce::ToggleButton::tickDisabledColourId, t.disabledText);

    set (juce::ComboBox::backgroundColourId, t.field);
    set (juce::ComboBox::buttonColourId, t.field);
    set (juce::ComboBox::textColourId, t.text);
    set (juce::ComboBox::outlineColourId, fieldOutline);
    set (juce::ComboBox::arrowColourId, t.muted);
    set (juce::ComboBox::focusedOutlineColourId, t.onLine);

    // 메뉴는 모서리를 둥글게 그리도록 아주 조금 투명하게 둔다 (불투명하면 창이 네모로 잡힌다).
    set (juce::PopupMenu::backgroundColourId, t.menu.withAlpha (0.995f));
    set (juce::PopupMenu::textColourId, t.text);
    set (juce::PopupMenu::headerTextColourId, t.muted);
    set (juce::PopupMenu::highlightedBackgroundColourId, t.select);
    set (juce::PopupMenu::highlightedTextColourId, t.text);

    // 슬라이더: 채움은 중성색 (불빛은 '지금'에만 쓴다)
    set (juce::Slider::backgroundColourId, t.select);
    set (juce::Slider::trackColourId, t.quiet);
    set (juce::Slider::thumbColourId, t.knob);
    set (juce::Slider::rotarySliderFillColourId, t.quiet);
    set (juce::Slider::rotarySliderOutlineColourId, t.select);
    set (juce::Slider::textBoxTextColourId, t.text);
    set (juce::Slider::textBoxBackgroundColourId, t.field);
    set (juce::Slider::textBoxHighlightColourId, t.on.withAlpha (0.25f));
    set (juce::Slider::textBoxOutlineColourId, fieldOutline);

    set (juce::TextEditor::backgroundColourId, t.field);
    set (juce::TextEditor::textColourId, t.text);
    set (juce::TextEditor::highlightColourId, t.on.withAlpha (t.dark ? 0.25f : 0.18f));
    set (juce::TextEditor::highlightedTextColourId, t.text);
    set (juce::TextEditor::outlineColourId, fieldOutline);
    set (juce::TextEditor::focusedOutlineColourId, t.onLine);
    set (juce::TextEditor::shadowColourId, none);
    set (juce::CaretComponent::caretColourId, t.on);

    set (juce::ScrollBar::backgroundColourId, none);
    set (juce::ScrollBar::trackColourId, none);
    set (juce::ScrollBar::thumbColourId, t.faint);

    set (juce::ListBox::backgroundColourId, t.panel);
    set (juce::ListBox::outlineColourId, none);
    set (juce::ListBox::textColourId, t.text);

    set (juce::TableHeaderComponent::backgroundColourId, t.panel);
    set (juce::TableHeaderComponent::textColourId, t.muted);
    set (juce::TableHeaderComponent::outlineColourId, t.line);
    set (juce::TableHeaderComponent::highlightColourId, t.hover);

    set (juce::AlertWindow::backgroundColourId, t.dialog);
    set (juce::AlertWindow::textColourId, t.quiet);
    set (juce::AlertWindow::outlineColourId, t.lineStrong);

    set (juce::TooltipWindow::backgroundColourId, t.tip);
    set (juce::TooltipWindow::textColourId, t.text);
    set (juce::TooltipWindow::outlineColourId, t.tipLine);

    set (juce::BubbleComponent::backgroundColourId, t.tip);
    set (juce::BubbleComponent::outlineColourId, t.tipLine);

    set (juce::GroupComponent::outlineColourId, t.line);
    set (juce::GroupComponent::textColourId, t.muted);

    set (juce::ProgressBar::backgroundColourId, t.well);
    set (juce::ProgressBar::foregroundColourId, t.quiet);
}

//==============================================================================
juce::Font LookAndFeel::getTextButtonFont (juce::TextButton& button, int)
{
    return buttonFont (button);
}

void LookAndFeel::drawButtonBackground (juce::Graphics& g, juce::Button& button, const juce::Colour&,
                                        bool highlighted, bool down)
{
    if (getButtonKind (button) == ButtonKind::tab)
    {
        drawTab (g, button, highlighted, down);
        return;
    }

    if (getButtonKind (button) == ButtonKind::segment)
    {
        drawSegment (g, button, highlighted, down);
        return;
    }

    const auto& t = theme();
    const auto look = coloursFor (button);
    const auto shape = controlShape (button.getLocalBounds().toFloat(), t.radius.control,
                                     button.isConnectedOnLeft(), button.isConnectedOnRight());

    g.setColour (look.fill);
    g.fillPath (shape);

    if (button.isEnabled() && (highlighted || down))
    {
        g.setColour (down ? t.pressed : t.hover);
        g.fillPath (shape);
    }

    strokeInside (g, shape, look.outline);
}

void LookAndFeel::drawButtonText (juce::Graphics& g, juce::TextButton& button, bool highlighted, bool)
{
    const auto& t = theme();
    const auto kind = getButtonKind (button);
    const auto on = button.getToggleState();
    auto look = coloursFor (button);

    if (kind == ButtonKind::tab || kind == ButtonKind::segment)
    {
        const auto colour = ! button.isEnabled() ? t.disabledText : (on || highlighted ? t.text : t.muted);
        look.text = colour;
        look.icon = colour;
    }
    else if (kind == ButtonKind::quiet && highlighted && button.isEnabled() && ! on)
    {
        look.text = t.text;
        look.icon = t.text;
    }

    // 화면이 글자색을 따로 정해 두었으면 따른다.
    const auto textId = on ? juce::TextButton::textColourOnId : juce::TextButton::textColourOffId;

    if (button.isColourSpecified (textId) && button.isEnabled())
        look.text = look.icon = button.findColour (textId);

    const auto text = button.getButtonText();
    const auto icon = iconFor (button);
    const auto fontToUse = buttonFont (button);

    // 아이콘 + 글자를 가운데에. 좁은 버튼(−, + 같은 기호)은 여백을 줄여 글자를 먼저 넣고, 그래도 넘치면 글자 끝을 줄인다.
    const auto iconSide = icon.has_value() ? iconSizeFor (button, false) : 0.0f;
    const auto iconSpace = icon.has_value() ? juce::roundToInt (iconSide) + iconGap : 0;
    const auto wantedText = textWidth (fontToUse, text);
    const auto pad = juce::jmin (paddingFor (button), juce::jmax (2, (button.getWidth() - iconSpace - wantedText) / 2));
    auto area = button.getLocalBounds().reduced (text.isEmpty() ? 0 : pad, 0);

    if (text.isEmpty())
    {
        if (icon.has_value())
        {
            const auto side = iconSizeFor (button, true);
            icons::draw (g, *icon, button.getLocalBounds().toFloat().withSizeKeepingCentre (side, side), look.icon);
        }

        return;
    }

    const auto contentWidth = juce::jmin (area.getWidth(), iconSpace + wantedText);
    auto content = area.withSizeKeepingCentre (contentWidth, area.getHeight());

    if (icon.has_value())
    {
        const auto iconArea = content.removeFromLeft (iconSpace).toFloat().withTrimmedRight (static_cast<float> (iconGap));
        icons::draw (g, *icon, iconArea.withSizeKeepingCentre (iconSide, iconSide), look.icon);
    }

    // 두 줄이 들어갈 만큼 높은 버튼(믹서의 패드 이름)만 낱말로 접고, 아니면 한 줄에 줄임표.
    const auto lines = button.getHeight() >= juce::roundToInt (fontToUse.getHeight() * 2.0f) + 2 ? 2 : 1;
    drawTextBlock (g, text, fontToUse, look.text, content.getWidth() < wantedText ? area.withTrimmedLeft (iconSpace) : content,
                   juce::Justification::centred, lines);
}

void LookAndFeel::drawTab (juce::Graphics& g, juce::Button& button, bool highlighted, bool down)
{
    const auto& t = theme();
    const auto bounds = button.getLocalBounds().toFloat();

    if (! button.getToggleState())
    {
        if (button.isEnabled() && (highlighted || down))
        {
            g.setColour (down ? t.pressed : t.hover);
            g.fillRoundedRectangle (bounds.reduced (2.0f, juce::jmax (4.0f, (bounds.getHeight() - 32.0f) * 0.5f)), t.radius.control);
        }

        return;
    }

    // 고른 탭: 글자 폭만큼 불빛 밑줄 2px (탭의 아래 끝)
    const auto textW = static_cast<float> (textWidth (buttonFont (button), button.getButtonText()));
    const auto lineWidth = juce::jmin (bounds.getWidth() - 4.0f, textW);
    g.setColour (t.flame);
    g.fillRoundedRectangle (juce::Rectangle<float> (lineWidth, 2.0f).withCentre ({ bounds.getCentreX(), bounds.getBottom() - 1.0f }), 1.0f);
}

void LookAndFeel::drawSegment (juce::Graphics& g, juce::Button& button, bool highlighted, bool down)
{
    const auto& t = theme();
    const auto bounds = button.getLocalBounds().toFloat();
    const auto left = button.isConnectedOnLeft(), right = button.isConnectedOnRight();
    const auto radius = t.radius.chip;

    // 묶음의 바탕과 테두리: 붙은 쪽은 모서리를 깎지 않고 틈 없이 잇는다. 테두리는 바깥 둘레만 보이게
    // 붙은 쪽으로 조금 넓힌 모양을 버튼 안으로 잘라 긋는다.
    const auto outer = bounds.withLeft (bounds.getX() - (left ? 2.0f : 0.0f)).withRight (bounds.getRight() + (right ? 2.0f : 0.0f));
    juce::Path track;
    track.addRoundedRectangle (outer.getX(), outer.getY(), outer.getWidth(), outer.getHeight(), radius, radius,
                               ! left, ! right, ! left, ! right);

    g.saveState();
    g.reduceClipRegion (button.getLocalBounds());
    g.setColour (t.segmentTrack);
    g.fillPath (track);
    strokeInside (g, track, t.dark ? t.line : t.controlOutline);
    g.restoreState();

    const auto pill = bounds.reduced (2.0f, 2.0f).withTrimmedLeft (left ? 0.0f : 1.0f).withTrimmedRight (right ? 0.0f : 1.0f);
    const auto pillRadius = juce::jmax (2.0f, t.radius.control);

    if (button.getToggleState())
    {
        // 고른 칸: 어두운 테마는 회색 면, light는 회색 묶음 위의 흰 알약과 테두리
        g.setColour (button.isEnabled() ? t.segmentOn : t.disabledFill);
        g.fillRoundedRectangle (pill, pillRadius);

        if (button.isEnabled() && ! t.segmentOnLine.isTransparent())
        {
            g.setColour (t.segmentOnLine);
            g.drawRoundedRectangle (pill.reduced (0.5f), pillRadius, 1.0f);
        }
    }
    else if (button.isEnabled() && (highlighted || down))
    {
        g.setColour (down ? t.pressed : t.hover);
        g.fillRoundedRectangle (pill, pillRadius);
    }
}

//==============================================================================
void LookAndFeel::drawToggleButton (juce::Graphics& g, juce::ToggleButton& button, bool highlighted, bool down)
{
    juce::ignoreUnused (down);
    const auto& t = theme();
    const auto style = getToggleStyle (button);
    const auto on = button.getToggleState();
    const auto enabled = button.isEnabled();
    auto area = button.getLocalBounds();

    if (style == ToggleStyle::chip)
    {
        const auto chip = area.toFloat().reduced (0.5f);
        g.setColour (! enabled ? t.disabledFill : (on ? t.raised : juce::Colours::transparentBlack));
        g.fillRoundedRectangle (chip, t.radius.chip);

        if (enabled && highlighted)
        {
            g.setColour (t.hover);
            g.fillRoundedRectangle (chip, t.radius.chip);
        }

        g.setColour (on && enabled ? t.onLine : t.lineStrong);
        g.drawRoundedRectangle (chip, t.radius.chip, 1.0f);
        area = area.withTrimmedLeft (8).withTrimmedRight (11);
    }

    const auto height = static_cast<float> (area.getHeight());

    if (style == ToggleStyle::checkbox)
    {
        const auto side = juce::jmin (static_cast<float> (size::checkBox), height - 4.0f);
        drawCheckBox (g, area.removeFromLeft (juce::roundToInt (side)).toFloat().withSizeKeepingCentre (side, side), on, enabled, highlighted);
    }
    else
    {
        const auto switchHeight = juce::jmin (static_cast<float> (size::switchHeight), height - 4.0f);
        const auto switchWidth = switchHeight * size::switchWidth / size::switchHeight;
        drawSwitch (g, area.removeFromLeft (juce::roundToInt (switchWidth)).toFloat().withSizeKeepingCentre (switchWidth, switchHeight),
                    on, enabled, highlighted);
    }

    const auto text = button.getButtonText();

    if (text.isEmpty())
        return;

    area.removeFromLeft (8);

    // 칩 꼬리 자리(SwitchChip의 박 점 등)는 글자가 쓰지 않는다.
    area.removeFromRight (static_cast<int> (button.getProperties().getWithDefault ("uiTailWidth", 0)));

    auto colour = button.findColour (juce::ToggleButton::textColourId);

    if (! button.isColourSpecified (juce::ToggleButton::textColourId))
        colour = on ? t.text : (style == ToggleStyle::chip ? t.muted : t.quiet);

    if (! enabled)
        colour = t.disabledText;

    g.setColour (colour);
    g.setFont (font (height < 24.0f ? type::caption : type::body));
    g.drawFittedText (text, area, juce::Justification::centredLeft, 1, 1.0f);
}

void LookAndFeel::drawTickBox (juce::Graphics& g, juce::Component&, float x, float y, float w, float h,
                               bool ticked, bool isEnabled, bool highlighted, bool)
{
    drawCheckBox (g, { x, y, w, h }, ticked, isEnabled, highlighted);
}

//==============================================================================
void LookAndFeel::drawComboBox (juce::Graphics& g, int width, int height, bool isButtonDown,
                                int, int, int, int, juce::ComboBox& box)
{
    const auto& t = theme();
    const auto bounds = juce::Rectangle<float> (0.0f, 0.0f, static_cast<float> (width), static_cast<float> (height));
    const auto shape = controlShape (bounds, t.radius.control, false, false);
    const auto enabled = box.isEnabled();

    g.setColour (enabled ? box.findColour (juce::ComboBox::backgroundColourId) : t.disabledFill);
    g.fillPath (shape);

    if (enabled && (box.isMouseOver (true) || isButtonDown || box.isPopupActive()))
    {
        g.setColour (isButtonDown || box.isPopupActive() ? t.pressed : t.hover);
        g.fillPath (shape);
    }

    strokeInside (g, shape, box.isPopupActive() ? t.onLine : box.findColour (juce::ComboBox::outlineColourId));

    const auto arrow = juce::Rectangle<float> (static_cast<float> (width) - 26.0f, 0.0f, 18.0f, static_cast<float> (height));
    icons::draw (g, Icon::chevronDown, arrow.withSizeKeepingCentre (14.0f, 14.0f),
                 enabled ? box.findColour (juce::ComboBox::arrowColourId) : t.disabledText);
}

juce::Font LookAndFeel::getComboBoxFont (juce::ComboBox& box)
{
    return font (box.getHeight() < 24 ? type::caption : type::body);
}

void LookAndFeel::positionComboBoxText (juce::ComboBox& box, juce::Label& label)
{
    label.setBounds (6, 1, box.getWidth() - 34, box.getHeight() - 2);
    label.setFont (getComboBoxFont (box));
    label.setMinimumHorizontalScale (1.0f);

    if (! box.isEnabled())
        label.setColour (juce::Label::textColourId, theme().disabledText);
}

//==============================================================================
int LookAndFeel::getSliderThumbRadius (juce::Slider& slider)
{
    return slider.isRotary() ? LookAndFeel_V4::getSliderThumbRadius (slider) : 7;
}

void LookAndFeel::drawLinearSlider (juce::Graphics& g, int x, int y, int width, int height,
                                    float sliderPos, float, float, juce::Slider::SliderStyle style, juce::Slider& slider)
{
    if (style != juce::Slider::LinearHorizontal && style != juce::Slider::LinearVertical)
    {
        LookAndFeel_V4::drawLinearSlider (g, x, y, width, height, sliderPos, 0.0f, 0.0f, style, slider);
        return;
    }

    const auto& t = theme();
    const auto vertical = style == juce::Slider::LinearVertical;
    const auto enabled = slider.isEnabled();
    constexpr float track = 4.0f;

    const auto area = juce::Rectangle<float> (static_cast<float> (x), static_cast<float> (y),
                                              static_cast<float> (width), static_cast<float> (height));
    const auto groove = vertical ? juce::Rectangle<float> (track, area.getHeight()).withCentre (area.getCentre())
                                 : juce::Rectangle<float> (area.getWidth(), track).withCentre (area.getCentre());

    g.setColour (enabled ? slider.findColour (juce::Slider::backgroundColourId) : t.disabledFill);
    g.fillRoundedRectangle (groove, track * 0.5f);

    // 채운 부분: 0을 사이에 둔 범위(팬, EQ)는 0부터, 아니면 맨 앞부터
    const auto minimum = slider.getMinimum(), maximum = slider.getMaximum();
    auto origin = vertical ? groove.getBottom() : groove.getX();

    if (minimum < 0.0 && maximum > 0.0)
        origin = static_cast<float> (slider.getPositionOfValue (0.0));

    const auto fill = vertical ? juce::Rectangle<float>::leftTopRightBottom (groove.getX(), juce::jmin (origin, sliderPos), groove.getRight(), juce::jmax (origin, sliderPos))
                               : juce::Rectangle<float>::leftTopRightBottom (juce::jmin (origin, sliderPos), groove.getY(), juce::jmax (origin, sliderPos), groove.getBottom());

    // 세로 페이더가 여럿 늘어선 믹서에서 너무 시끄럽지 않게 세로는 조금 옅게 채운다.
    g.setColour (enabled ? slider.findColour (juce::Slider::trackColourId).withMultipliedAlpha (vertical ? 0.7f : 1.0f) : t.disabledText);
    g.fillRoundedRectangle (fill, track * 0.5f);

    // 손잡이: 둘레에 바탕색 테를 둘러 홈과 떼어 보인다.
    const auto centre = vertical ? juce::Point<float> (groove.getCentreX(), sliderPos) : juce::Point<float> (sliderPos, groove.getCentreY());
    const auto knob = juce::Rectangle<float> (14.0f, 14.0f).withCentre (centre);
    const auto hot = slider.isMouseOverOrDragging() && enabled;

    g.setColour (t.background.withAlpha (t.dark ? 0.7f : 0.5f));
    g.fillEllipse (knob.expanded (2.5f));
    g.setColour (t.shadow.withAlpha (t.dark ? 0.45f : 0.18f));
    g.fillEllipse (knob.translated (0.0f, 1.0f));
    g.setColour (enabled ? slider.findColour (juce::Slider::thumbColourId) : t.disabledText);
    g.fillEllipse (knob);

    if (! t.dark)
    {
        g.setColour (t.controlOutline);
        g.drawEllipse (knob.reduced (0.5f), 1.0f);
    }

    if (hot)
    {
        g.setColour (t.on.withAlpha (0.18f));
        g.drawEllipse (knob.expanded (3.0f), 3.0f);
    }
}

void LookAndFeel::drawRotarySlider (juce::Graphics& g, int x, int y, int width, int height,
                                    float sliderPos, float rotaryStartAngle, float rotaryEndAngle, juce::Slider& slider)
{
    const auto& t = theme();
    const auto bounds = juce::Rectangle<int> (x, y, width, height).toFloat().reduced (4.0f);
    const auto radius = juce::jmin (bounds.getWidth(), bounds.getHeight()) * 0.5f;
    const auto centre = bounds.getCentre();
    const auto enabled = slider.isEnabled();
    const auto lineWidth = juce::jmax (2.5f, radius * 0.16f);
    const auto arcRadius = radius - lineWidth * 0.5f;
    const auto angle = rotaryStartAngle + sliderPos * (rotaryEndAngle - rotaryStartAngle);

    juce::Path back;
    back.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, rotaryStartAngle, rotaryEndAngle, true);
    g.setColour (enabled ? slider.findColour (juce::Slider::rotarySliderOutlineColourId) : t.disabledFill);
    g.strokePath (back, juce::PathStrokeType (lineWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));

    // 0을 사이에 둔 범위(팬)는 가운데부터 채운다.
    auto originAngle = rotaryStartAngle;

    if (slider.getMinimum() < 0.0 && slider.getMaximum() > 0.0)
        originAngle = rotaryStartAngle + static_cast<float> (slider.valueToProportionOfLength (0.0)) * (rotaryEndAngle - rotaryStartAngle);

    if (std::abs (angle - originAngle) > 0.01f)
    {
        juce::Path value;
        value.addCentredArc (centre.x, centre.y, arcRadius, arcRadius, 0.0f, juce::jmin (originAngle, angle), juce::jmax (originAngle, angle), true);
        g.setColour (enabled ? slider.findColour (juce::Slider::rotarySliderFillColourId) : t.disabledText);
        g.strokePath (value, juce::PathStrokeType (lineWidth, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }

    // 가운데 손잡이와 가리키는 줄
    const auto knobRadius = radius - lineWidth - 3.0f;

    if (knobRadius > 2.0f)
    {
        g.setColour (enabled ? t.raised : t.disabledFill);
        g.fillEllipse (juce::Rectangle<float> (knobRadius * 2.0f, knobRadius * 2.0f).withCentre (centre));

        if (! t.controlOutline.isTransparent())
        {
            g.setColour (t.controlOutline);
            g.drawEllipse (juce::Rectangle<float> (knobRadius * 2.0f, knobRadius * 2.0f).withCentre (centre).reduced (0.5f), 1.0f);
        }

        const auto tip = centre.getPointOnCircumference (knobRadius - 1.0f, angle);
        const auto inner = centre.getPointOnCircumference (knobRadius * 0.35f, angle);
        g.setColour (enabled ? t.text : t.disabledText);
        g.drawLine ({ inner, tip }, 2.0f);
    }
}

juce::Label* LookAndFeel::createSliderTextBox (juce::Slider& slider)
{
    auto* label = LookAndFeel_V4::createSliderTextBox (slider);
    label->setJustificationType (juce::Justification::centred);
    label->setFont (numberFont (type::caption));
    label->setMinimumHorizontalScale (1.0f);
    return label;
}

void LookAndFeel::drawLabel (juce::Graphics& g, juce::Label& label)
{
    // 슬라이더의 값 상자: 오목한 field 면에 얇은 테두리 (누르는 버튼과 다르게 보인다)
    if (auto* slider = dynamic_cast<juce::Slider*> (label.getParentComponent()); slider != nullptr && ! label.isBeingEdited())
    {
        const auto& t = theme();
        const auto bounds = label.getLocalBounds().toFloat();
        const auto shape = controlShape (bounds, t.radius.control, false, false);
        const auto enabled = label.isEnabled();

        g.setColour (enabled ? slider->findColour (juce::Slider::textBoxBackgroundColourId) : t.disabledFill);
        g.fillPath (shape);
        strokeInside (g, shape, slider->findColour (juce::Slider::textBoxOutlineColourId));

        g.setColour (enabled ? slider->findColour (juce::Slider::textBoxTextColourId) : t.disabledText);
        g.setFont (getLabelFont (label));
        g.drawFittedText (label.getText(), label.getLocalBounds().reduced (4, 0), label.getJustificationType(), 1, 1.0f);
        return;
    }

    LookAndFeel_V4::drawLabel (g, label);
}

void LookAndFeel::drawBubble (juce::Graphics& g, juce::BubbleComponent& bubble, const juce::Point<float>&,
                              const juce::Rectangle<float>& body)
{
    const auto radius = theme().radius.control;
    g.setColour (bubble.findColour (juce::BubbleComponent::backgroundColourId));
    g.fillRoundedRectangle (body.reduced (0.5f), radius);
    g.setColour (bubble.findColour (juce::BubbleComponent::outlineColourId));
    g.drawRoundedRectangle (body.reduced (0.5f), radius, 1.0f);
}

//==============================================================================
void LookAndFeel::fillTextEditorBackground (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    // 대화 상자 안의 입력 칸도 같은 모양으로 그린다.
    g.setColour (editor.isEnabled() ? editor.findColour (juce::TextEditor::backgroundColourId) : theme().disabledFill);
    g.fillRoundedRectangle (juce::Rectangle<int> (width, height).toFloat(), theme().radius.control);
}

void LookAndFeel::drawTextEditorOutline (juce::Graphics& g, int width, int height, juce::TextEditor& editor)
{
    if (! editor.isEnabled())
        return;

    const auto& t = theme();
    const auto bounds = juce::Rectangle<int> (width, height).toFloat();
    const auto radius = t.radius.control;

    if (editor.hasKeyboardFocus (true) && ! editor.isReadOnly())
    {
        g.setColour (editor.findColour (juce::TextEditor::focusedOutlineColourId));
        g.drawRoundedRectangle (bounds.reduced (0.75f), radius, 1.5f);

        // 커서가 있는 동안 연주가 멈춘다는 것을 칸 안 오른쪽에 알린다 (적은 글이 가려지지 않을 때만).
        if (width >= typingHintMinWidth)
        {
            const auto hint = typingHint();
            const auto hintFont = font (type::caption);
            const auto hintWidth = textWidth (hintFont, hint) + 16;

            if (editor.getTextWidth() + hintWidth + 16 <= width)
            {
                const auto chip = juce::Rectangle<float> (static_cast<float> (width - hintWidth - 4), 4.0f,
                                                          static_cast<float> (hintWidth), static_cast<float> (height - 8));
                g.setColour (t.select);
                g.fillRoundedRectangle (chip, juce::jmax (2.0f, radius - 2.0f));
                g.setColour (t.quiet);
                g.setFont (hintFont);
                g.drawText (hint, chip, juce::Justification::centred, false);
            }
        }
    }
    else if (const auto outline = editor.findColour (juce::TextEditor::outlineColourId); ! outline.isTransparent())
    {
        g.setColour (outline);
        g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);
    }
}

//==============================================================================
int LookAndFeel::getDefaultScrollbarWidth()
{
    return 10;
}

void LookAndFeel::drawScrollbar (juce::Graphics& g, juce::ScrollBar& bar, int x, int y, int width, int height,
                                 bool isScrollbarVertical, int thumbStartPosition, int thumbSize, bool isMouseOver, bool isMouseDown)
{
    juce::Rectangle<float> thumb;

    if (isScrollbarVertical)
        thumb = { static_cast<float> (x), static_cast<float> (thumbStartPosition), static_cast<float> (width), static_cast<float> (thumbSize) };
    else
        thumb = { static_cast<float> (thumbStartPosition), static_cast<float> (y), static_cast<float> (thumbSize), static_cast<float> (height) };

    thumb = thumb.reduced (2.5f);
    const auto colour = bar.findColour (juce::ScrollBar::thumbColourId);
    g.setColour (colour.withAlpha (isMouseDown ? 0.8f : (isMouseOver ? 0.65f : 0.4f)));
    g.fillRoundedRectangle (thumb, juce::jmin (thumb.getWidth(), thumb.getHeight()) * 0.5f);
}

//==============================================================================
void LookAndFeel::drawPopupMenuBackground (juce::Graphics& g, int width, int height)
{
    const auto& t = theme();
    const auto bounds = juce::Rectangle<int> (width, height).toFloat();
    const auto radius = t.radius.card;

    g.fillAll (juce::Colours::transparentBlack);
    g.setColour (findColour (juce::PopupMenu::backgroundColourId).withAlpha (1.0f));
    g.fillRoundedRectangle (bounds, radius);
    g.setColour (t.lineStrong);
    g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);
}

int LookAndFeel::getPopupMenuBorderSize()
{
    return 4;
}

juce::Font LookAndFeel::getPopupMenuFont()
{
    return font (type::body);
}

void LookAndFeel::drawPopupMenuItem (juce::Graphics& g, const juce::Rectangle<int>& area,
                                     bool isSeparator, bool isActive, bool isHighlighted, bool isTicked, bool hasSubMenu,
                                     const juce::String& text, const juce::String& shortcutKeyText,
                                     const juce::Drawable* icon, const juce::Colour* textColour)
{
    const auto& t = theme();

    if (isSeparator)
    {
        g.setColour (t.lineStrong);
        g.fillRect (area.reduced (8, 0).withHeight (1).withY (area.getCentreY()));
        return;
    }

    auto r = area.reduced (0, 1);

    if (isHighlighted && isActive)
    {
        g.setColour (findColour (juce::PopupMenu::highlightedBackgroundColourId));
        g.fillRoundedRectangle (r.toFloat(), t.radius.control);
    }

    auto colour = isHighlighted && isActive ? findColour (juce::PopupMenu::highlightedTextColourId)
                                            : (textColour != nullptr ? *textColour : findColour (juce::PopupMenu::textColourId));

    if (! isActive)
        colour = t.disabledText;

    r.reduce (10, 0);
    g.setFont (getPopupMenuFont());

    // 체크 자리: 고른 항목에 글자색 체크 (불빛은 쓰지 않는다)
    const auto iconArea = r.removeFromLeft (14).toFloat();

    if (icon != nullptr)
        icon->drawWithin (g, iconArea, juce::RectanglePlacement::centred | juce::RectanglePlacement::onlyReduceInSize, 1.0f);
    else if (isTicked)
        icons::draw (g, Icon::check, iconArea.withSizeKeepingCentre (14.0f, 14.0f), colour);

    r.removeFromLeft (8);

    if (hasSubMenu)
        icons::draw (g, Icon::chevronRight, r.removeFromRight (14).toFloat().withSizeKeepingCentre (14.0f, 14.0f), isActive ? t.muted : t.disabledText);

    if (shortcutKeyText.isNotEmpty())
    {
        const auto shortcutFont = font (type::caption);
        const auto shortcutWidth = textWidth (shortcutFont, shortcutKeyText);
        g.setColour (isActive ? t.muted : t.disabledText);
        g.setFont (shortcutFont);
        g.drawText (shortcutKeyText, r.removeFromRight (shortcutWidth), juce::Justification::centredRight, false);
        r.removeFromRight (12);
    }

    g.setColour (colour);
    g.setFont (getPopupMenuFont());
    g.drawFittedText (text, r, juce::Justification::centredLeft, 1, 1.0f);
}

void LookAndFeel::getIdealPopupMenuItemSize (const juce::String& text, bool isSeparator, int standardMenuItemHeight,
                                             int& idealWidth, int& idealHeight)
{
    if (isSeparator)
    {
        idealWidth = 50;
        idealHeight = 9;
        return;
    }

    idealHeight = juce::jmax (28, standardMenuItemHeight);
    idealWidth = textWidth (getPopupMenuFont(), text) + 10 + 14 + 8 + 10 + 24;
}

void LookAndFeel::drawPopupMenuSectionHeader (juce::Graphics& g, const juce::Rectangle<int>& area, const juce::String& sectionName)
{
    // 메뉴 머리 줄: 작은 옅은 글자와 아래 선
    const auto& t = theme();
    g.setColour (t.muted);
    g.setFont (font (type::small));
    g.drawFittedText (sectionName, area.reduced (10, 0), juce::Justification::centredLeft, 1, 1.0f);
    g.setColour (t.lineStrong.withAlpha (0.8f));
    g.fillRect (area.withTop (area.getBottom() - 1).reduced (2, 0));
}

//==============================================================================
juce::Rectangle<int> LookAndFeel::getTooltipBounds (const juce::String& tipText, juce::Point<int> screenPos, juce::Rectangle<int> parentArea)
{
    juce::AttributedString text;
    text.setJustification (juce::Justification::centredLeft);
    text.append (tipText, font (type::caption), theme().text);

    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (text, 360.0f);

    const auto w = juce::roundToInt (std::ceil (layout.getWidth())) + 18;
    const auto h = juce::jmax (26, juce::roundToInt (std::ceil (layout.getHeight())) + 10);

    return juce::Rectangle<int> (screenPos.x > parentArea.getCentreX() ? screenPos.x - (w + 12) : screenPos.x + 24,
                                 screenPos.y > parentArea.getCentreY() ? screenPos.y - (h + 6) : screenPos.y + 6,
                                 w, h)
        .constrainedWithin (parentArea);
}

void LookAndFeel::drawTooltip (juce::Graphics& g, const juce::String& text, int width, int height)
{
    // 툴팁 창은 투명하게 두고(MainComponent) 둥근 칸을 그린다.
    const auto& t = theme();
    const auto bounds = juce::Rectangle<int> (width, height).toFloat();

    g.setColour (findColour (juce::TooltipWindow::backgroundColourId));
    g.fillRoundedRectangle (bounds.reduced (0.5f), t.radius.control);
    g.setColour (findColour (juce::TooltipWindow::outlineColourId));
    g.drawRoundedRectangle (bounds.reduced (0.5f), t.radius.control, 1.0f);

    juce::AttributedString attributed;
    attributed.setJustification (juce::Justification::centredLeft);
    attributed.append (text, font (type::caption), findColour (juce::TooltipWindow::textColourId));

    juce::TextLayout layout;
    layout.createLayoutWithBalancedLineLengths (attributed, static_cast<float> (width - 18));
    layout.draw (g, bounds.reduced (9.0f, 5.0f));
}

void LookAndFeel::drawAlertBox (juce::Graphics& g, juce::AlertWindow& alert, const juce::Rectangle<int>& textArea, juce::TextLayout& textLayout)
{
    const auto& t = theme();
    const auto bounds = alert.getLocalBounds().toFloat();

    // 창이 뜬 뒤 처음 그릴 때 한 번: Windows 11이 모서리를 둥글게 그리고 테두리를 그 색으로 둔다.
    if (! alert.getProperties().contains (roundedProperty))
        if (auto* peer = alert.getPeer())
            alert.getProperties().set (roundedProperty, applyRoundedCorners (peer->getNativeHandle(), t.lineStrong.getARGB() & 0xffffffu));

    g.setColour (alert.findColour (juce::AlertWindow::backgroundColourId));
    g.fillRect (bounds);

    if (! static_cast<bool> (alert.getProperties().getWithDefault (roundedProperty, false)))
    {
        g.setColour (alert.findColour (juce::AlertWindow::outlineColourId));
        g.drawRect (bounds, 1.0f);
    }

    auto iconSpaceUsed = 0;

    if (alert.getAlertType() != juce::MessageBoxIconType::NoIcon)
    {
        // 옅은 원 안의 아이콘: 경고는 불티, 그 밖은 중성색
        const auto warning = alert.getAlertType() == juce::MessageBoxIconType::WarningIcon;
        const auto colour = warning ? t.warning : t.quiet;
        const auto circle = juce::Rectangle<float> (24.0f, 30.0f, 36.0f, 36.0f);

        g.setColour ((warning ? t.spark : t.on).withAlpha (t.dark ? 0.12f : 0.10f));
        g.fillEllipse (circle);
        icons::draw (g, warning ? Icon::warning : Icon::info, circle.withSizeKeepingCentre (20.0f, 20.0f), colour);

        iconSpaceUsed = 80;
    }

    juce::ignoreUnused (textArea);
    g.setColour (alert.findColour (juce::AlertWindow::textColourId));
    const auto text = juce::Rectangle<int> (1 + iconSpaceUsed, 30, alert.getWidth() - 2 - iconSpaceUsed, alert.getHeight() - getAlertWindowButtonHeight() - 20);
    textLayout.draw (g, text.toFloat());
}

int LookAndFeel::getAlertWindowButtonHeight()    { return size::control; }
juce::Font LookAndFeel::getAlertWindowTitleFont()     { return font (type::section, true); }
juce::Font LookAndFeel::getAlertWindowMessageFont()   { return font (type::body); }
juce::Font LookAndFeel::getAlertWindowFont()          { return font (type::body); }

void LookAndFeel::drawCallOutBoxBackground (juce::CallOutBox& box, juce::Graphics& g, const juce::Path& path, juce::Image& cachedImage)
{
    const auto& t = theme();

    if (cachedImage.isNull())
    {
        cachedImage = juce::Image (juce::Image::ARGB, box.getWidth(), box.getHeight(), true);
        juce::Graphics shadowGraphics (cachedImage);
        t.elevation.top.drawForPath (shadowGraphics, path);
    }

    g.setOpacity (1.0f);
    g.drawImageAt (cachedImage, 0, 0);

    g.setColour (t.menu);
    g.fillPath (path);
    g.setColour (t.lineStrong);
    g.strokePath (path, juce::PathStrokeType (1.0f));
}

float LookAndFeel::getCallOutBoxCornerSize (const juce::CallOutBox&)
{
    return theme().radius.card;
}

std::unique_ptr<juce::DropShadower> LookAndFeel::createDropShadowerForComponent (juce::Component&)
{
    // 떠 있는 창(메뉴 등)의 그림자: 맨 위 높이
    return std::make_unique<juce::DropShadower> (theme().elevation.top);
}

//==============================================================================
void LookAndFeel::drawTableHeaderBackground (juce::Graphics& g, juce::TableHeaderComponent& header)
{
    g.fillAll (header.findColour (juce::TableHeaderComponent::backgroundColourId));
    g.setColour (header.findColour (juce::TableHeaderComponent::outlineColourId));
    g.fillRect (header.getLocalBounds().removeFromBottom (1));
}

void LookAndFeel::drawTableHeaderColumn (juce::Graphics& g, juce::TableHeaderComponent& header, const juce::String& columnName, int,
                                         int width, int height, bool isMouseOver, bool isMouseDown, int columnFlags)
{
    if (isMouseDown || isMouseOver)
    {
        g.setColour (isMouseDown ? theme().pressed : theme().hover);
        g.fillRect (0, 0, width, height - 1);
    }

    auto area = juce::Rectangle<int> (width, height).reduced (6, 0);
    const auto sorted = (columnFlags & (juce::TableHeaderComponent::sortedForwards | juce::TableHeaderComponent::sortedBackwards)) != 0;

    if (sorted)
    {
        const auto forwards = (columnFlags & juce::TableHeaderComponent::sortedForwards) != 0;
        icons::draw (g, forwards ? Icon::chevronUp : Icon::chevronDown, area.removeFromRight (14).toFloat().withSizeKeepingCentre (12.0f, 12.0f), theme().text);
    }

    g.setColour (sorted ? theme().text : header.findColour (juce::TableHeaderComponent::textColourId));
    g.setFont (font (type::caption, sorted));
    g.drawFittedText (columnName, area, juce::Justification::centredLeft, 1, 1.0f);
}

} // namespace ui
