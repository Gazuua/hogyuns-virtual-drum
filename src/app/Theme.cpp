#include "Theme.h"

#include "core/PadKinds.h"

#include <cmath>

namespace ui
{

namespace
{

juce::Colour rgb (juce::uint32 value)    { return juce::Colour (0xff000000u | value); }

/** 불꽃 세 색은 세 테마 모두 아이콘의 값이다. */
void setFlames (Theme& t)
{
    t.flame = rgb (0xff8c1a);
    t.flameShade = rgb (0xe2600e);
    t.flameText = rgb (0x1c0e02);
    t.ember = rgb (0xff4b3a);
    t.emberFill = rgb (0xd8301e);
    t.emberFillInk = rgb (0xffffff);
    t.spark = rgb (0xffd43b);
}

void setShadows (Theme& t, float floatingAlpha, float topAlpha)
{
    t.shadow = juce::Colours::black.withAlpha (topAlpha);
    t.elevation.floating = juce::DropShadow (juce::Colours::black.withAlpha (floatingAlpha), 28, { 0, 10 });
    t.elevation.top = juce::DropShadow (juce::Colours::black.withAlpha (topAlpha), 32, { 0, 14 });
}

void setCommonStage (Theme& t)
{
    t.stage.rugShadow = juce::Colours::black.withAlpha (t.dark ? 0.40f : 0.18f);
}

/** 남색 기 도는 거의 검정. graphite와 같은 구조에 푸른 회색. */
Theme makeMidnight()
{
    Theme t;
    t.id = "midnight";
    t.dark = true;

    t.background = rgb (0x090c11);
    t.edge = rgb (0x0e1218);
    t.panel = rgb (0x121821);
    t.stand = rgb (0x0b0e13);       // 악보 바탕: 무대 2 전과 같다
    t.lip = rgb (0x18202a);
    t.card = rgb (0x161c26);
    t.field = rgb (0x171e28);
    t.raised = rgb (0x202834);
    t.select = rgb (0x2e3846);
    t.segmentTrack = rgb (0x0c1016);
    t.segmentOn = t.select;
    t.segmentOnLine = juce::Colours::transparentBlack;
    t.well = rgb (0x090c11);

    t.menu = rgb (0x1c232e);
    t.tip = rgb (0x26303d);
    t.tipLine = rgb (0x3b4656);
    t.dialog = rgb (0x19202a);

    t.line = rgb (0x212833);
    t.lineStrong = rgb (0x343e4c);
    t.onLine = rgb (0x536073);

    t.text = rgb (0xe6edf3);
    t.quiet = rgb (0xc9d1d9);
    t.muted = rgb (0x9da7b3);
    t.faint = rgb (0x838d99);

    setFlames (t);
    t.emberInk = rgb (0xff8f84);
    t.dangerFill = rgb (0x2a151a);
    t.warning = t.spark;

    t.on = rgb (0xe6edf3);
    t.onInk = rgb (0x0e1117);
    t.switchKnob = rgb (0x8792a0);
    t.knob = t.on;
    t.disabledFill = rgb (0x121821);
    t.disabledText = t.faint;

    t.controlOutline = juce::Colours::transparentBlack;
    t.hover = juce::Colours::white.withAlpha (0.06f);
    t.pressed = juce::Colours::white.withAlpha (0.11f);
    setShadows (t, 0.5f, 0.6f);
    t.good = rgb (0x56d364);
    t.info = rgb (0x6cb6ff);

    t.kick = rgb (0xf47067);
    t.snare = rgb (0xf0b357);
    t.hihat = rgb (0x4fd1e0);
    t.tom = rgb (0x6bd68f);
    t.ride = rgb (0x6cb6ff);
    t.cymbal = rgb (0xb794f6);
    t.otherPad = rgb (0x8b98a8);

    // 무대와 영상: 무대 2 전의 값 그대로 (러그 테두리와 영상에 옛 액센트 #7c8cff). 키 캡 테두리만 중성으로 바꿨다.
    const auto oldAccent = rgb (0x7c8cff);
    t.stage.floor = rgb (0x080a0f);
    t.stage.plankFar = rgb (0x161b27);
    t.stage.plankNear = rgb (0x1d2333);
    t.stage.plankLine = juce::Colours::black.withAlpha (0.45f);
    t.stage.rugFar = rgb (0x1c2240);
    t.stage.rugNear = rgb (0x29315c);
    t.stage.rugTrim = oldAccent.withAlpha (0.55f);
    t.stage.light = rgb (0x9fb0ff).withAlpha (0.14f);
    t.stage.vignette = juce::Colours::black.withAlpha (0.70f);
    t.stage.nameText = rgb (0xe6edf3);
    t.stage.nameHalo = juce::Colours::black.withAlpha (0.75f);
    t.stage.keycap = rgb (0x0e1117).withAlpha (0.94f);
    t.stage.keycapEdge = juce::Colours::white.withAlpha (0.35f);    // 키 캡은 graphite처럼 중성 (UI의 불빛과 둘째 액센트가 겹치지 않게)
    t.stage.keycapText = rgb (0xe6edf3);

    t.video = { rgb (0x0e1117), rgb (0x0b0e13), oldAccent, rgb (0xe6edf3), rgb (0x9da7b3), rgb (0x2b3442), rgb (0x6cb6ff) };

    setCommonStage (t);
    t.link();
    return t;
}

/** 무대 2: 아이콘 북면의 숯색 바탕, 불꽃 세 색. 사용자가 고른 기본 테마. */
Theme makeGraphite()
{
    Theme t;
    t.id = "graphite";
    t.dark = true;

    t.background = rgb (0x0c0c0e);
    t.edge = rgb (0x131315);
    t.panel = rgb (0x18181b);
    t.stand = rgb (0x161618);       // 악보 바탕: 무대 2 전과 같다
    t.lip = rgb (0x1f1f23);
    t.card = rgb (0x1c1c20);
    t.field = rgb (0x1d1d21);
    t.raised = rgb (0x27272c);
    t.select = rgb (0x36363c);
    t.segmentTrack = rgb (0x111113);
    t.segmentOn = t.select;
    t.segmentOnLine = juce::Colours::transparentBlack;
    t.well = rgb (0x0c0c0e);

    t.menu = rgb (0x232327);
    t.tip = rgb (0x2e2e33);
    t.tipLine = rgb (0x45454c);
    t.dialog = rgb (0x202024);

    t.line = rgb (0x26262b);
    t.lineStrong = rgb (0x3a3a41);
    t.onLine = rgb (0x5a5a62);

    t.text = rgb (0xf3f1ee);
    t.quiet = rgb (0xd6d4d8);
    t.muted = rgb (0xa9a8ae);
    t.faint = rgb (0x85848b);

    setFlames (t);
    t.emberInk = rgb (0xff8f84);
    t.dangerFill = rgb (0x2a1715);
    t.warning = t.spark;

    t.on = rgb (0xf1efea);
    t.onInk = rgb (0x161618);
    t.switchKnob = rgb (0x8a898f);
    t.knob = t.on;
    t.disabledFill = rgb (0x1a1a1d);
    t.disabledText = t.faint;

    t.controlOutline = juce::Colours::transparentBlack;
    t.hover = juce::Colours::white.withAlpha (0.06f);
    t.pressed = juce::Colours::white.withAlpha (0.11f);
    setShadows (t, 0.5f, 0.6f);
    t.good = rgb (0x5ed38a);
    t.info = rgb (0x64a8ff);

    t.kick = rgb (0xff6961);
    t.snare = rgb (0xffb340);
    t.hihat = rgb (0x5ac8e0);
    t.tom = rgb (0x63d47a);
    t.ride = rgb (0x64a8ff);
    t.cymbal = rgb (0xbf8cf2);
    t.otherPad = rgb (0x8e8e93);

    // 무대와 영상: 무대 2 전의 값 그대로 (옛 액센트 #ff9f0a가 든 것도)
    const auto oldAccent = rgb (0xff9f0a);
    t.stage.floor = rgb (0x0f0e0d);
    t.stage.plankFar = rgb (0x26221f);
    t.stage.plankNear = rgb (0x302a26);
    t.stage.plankLine = juce::Colours::black.withAlpha (0.45f);
    t.stage.rugFar = rgb (0x2a2a2d);
    t.stage.rugNear = rgb (0x3a3a3e);
    t.stage.rugTrim = oldAccent.withAlpha (0.45f);
    t.stage.light = rgb (0xffe7c0).withAlpha (0.14f);
    t.stage.vignette = juce::Colours::black.withAlpha (0.66f);
    t.stage.nameText = rgb (0xf5f5f7);
    t.stage.nameHalo = juce::Colours::black.withAlpha (0.75f);
    t.stage.keycap = rgb (0x1c1c1e).withAlpha (0.94f);
    t.stage.keycapEdge = juce::Colours::white.withAlpha (0.35f);
    t.stage.keycapText = rgb (0xf5f5f7);

    t.video = { rgb (0x1c1c1e), rgb (0x161618), oldAccent, rgb (0xf5f5f7), rgb (0xa1a1a6), rgb (0x3d3d41), rgb (0x64a8ff) };

    setCommonStage (t);
    t.link();
    return t;
}

/** 밝은 바탕, 흰 카드. graphite와 같은 구조이고 불꽃 세 색은 채움과 줄에만 쓴다 (글자는 읽히게 어둡게). */
Theme makeLight()
{
    Theme t;
    t.id = "light";
    t.dark = false;

    t.background = rgb (0xeef0f3);
    t.edge = rgb (0xf7f8fa);
    t.panel = rgb (0xffffff);
    t.stand = rgb (0xe9ebef);       // 악보 바탕: 무대 2 전과 같다
    t.lip = rgb (0xdde1e7);
    t.card = rgb (0xf7f8fa);
    t.field = rgb (0xffffff);
    t.raised = rgb (0xffffff);
    t.select = rgb (0xe1e5eb);
    t.segmentTrack = rgb (0xe4e7eb);
    t.segmentOn = rgb (0xffffff);           // 회색 묶음 위의 흰 알약
    t.segmentOnLine = rgb (0xb8bfc9);
    t.well = rgb (0xe9ebef);

    t.menu = rgb (0xffffff);
    t.tip = rgb (0xffffff);
    t.tipLine = rgb (0xb8bfc9);
    t.dialog = rgb (0xffffff);

    t.line = rgb (0xd5dae1);
    t.lineStrong = rgb (0xb8bfc9);
    t.onLine = rgb (0x8e98a6);

    t.text = rgb (0x111827);
    t.quiet = rgb (0x374151);
    t.muted = rgb (0x4b5563);
    t.faint = rgb (0x5f6b7a);

    setFlames (t);
    t.emberInk = rgb (0xb42318);
    t.dangerFill = rgb (0xfdecea);
    t.warning = rgb (0x8a4f00);

    t.on = rgb (0x111827);
    t.onInk = rgb (0xffffff);
    t.switchKnob = rgb (0xffffff);
    t.knob = rgb (0xffffff);
    t.disabledFill = rgb (0xf1f3f5);
    t.disabledText = rgb (0x7d8795);

    t.controlOutline = rgb (0x8e98a6);    // 흰 바탕에서 3:1에 가깝게 (부품 경계)
    t.hover = juce::Colours::black.withAlpha (0.04f);
    t.pressed = juce::Colours::black.withAlpha (0.08f);
    setShadows (t, 0.12f, 0.18f);
    t.good = rgb (0x1a7f45);
    t.info = rgb (0x1f6fd1);

    t.kick = rgb (0xe5484d);
    t.snare = rgb (0xe58a00);
    t.hihat = rgb (0x0ea5b7);
    t.tom = rgb (0x2e9d57);
    t.ride = rgb (0x2f7fe0);
    t.cymbal = rgb (0x8b5cf6);
    t.otherPad = rgb (0x7c8796);

    // 무대와 영상: 무대 2 전의 값 그대로 (옛 액센트 #2563eb가 든 것도)
    const auto oldAccent = rgb (0x2563eb);
    t.stage.floor = rgb (0xc9c4bb);
    t.stage.plankFar = rgb (0xe4dfd6);
    t.stage.plankNear = rgb (0xd9d2c6);
    t.stage.plankLine = juce::Colours::black.withAlpha (0.10f);
    t.stage.rugFar = rgb (0xd5dbe5);
    t.stage.rugNear = rgb (0xc3ccdb);
    t.stage.rugTrim = oldAccent.withAlpha (0.35f);
    t.stage.light = juce::Colours::white.withAlpha (0.30f);
    t.stage.vignette = juce::Colours::black.withAlpha (0.16f);
    t.stage.nameText = rgb (0x111827);
    t.stage.nameHalo = juce::Colours::white.withAlpha (0.80f);
    t.stage.keycap = rgb (0x1f2937).withAlpha (0.94f);
    t.stage.keycapEdge = juce::Colours::white.withAlpha (0.30f);
    t.stage.keycapText = rgb (0xffffff);

    t.video = { rgb (0xf3f4f6), rgb (0xe9ebef), oldAccent, rgb (0x111827), rgb (0x4b5563), rgb (0xe1e4e9), rgb (0x2f7fe0) };

    setCommonStage (t);
    t.link();
    return t;
}

Theme& current()
{
    static Theme theme = makeGraphite();
    return theme;
}

float relativeLuminance (juce::Colour colour)
{
    const auto channel = [] (juce::uint8 value)
    {
        const auto c = static_cast<double> (value) / 255.0;
        return c <= 0.03928 ? c / 12.92 : std::pow ((c + 0.055) / 1.055, 2.4);
    };

    return static_cast<float> (0.2126 * channel (colour.getRed()) + 0.7152 * channel (colour.getGreen()) + 0.0722 * channel (colour.getBlue()));
}

/** 그 크기와 굵기의 맑은 고딕 / 이름 있는 글꼴. */
juce::FontOptions optionsFor (const juce::String& typeface, bool bold, bool italic = false)
{
    const auto flags = (bold ? juce::Font::bold : juce::Font::plain) | (italic ? juce::Font::italic : juce::Font::plain);
    return juce::FontOptions (typeface, 12.0f, flags);
}

} // namespace

//==============================================================================
void Theme::link()
{
    surface = panel;
    surfaceRaised = raised;
    surfaceSunken = well;
    track = select;
    border = line;
    selection = select;
    textMuted = muted;
    textFaint = faint;
    accent = flame;
    accentText = flameText;
    danger = ember;
    tabTrack = segmentTrack;
    tabSelectedFill = select;
    tabSelectedText = text;

    controlRadius = radius.control;
    panelRadius = radius.panel;
    tabs = TabStyle::underline;
}

juce::Colour Theme::padTint (juce::Colour padColour) const
{
    return raised.interpolatedWith (padColour, dark ? 0.34f : 0.20f);
}

juce::Colour Theme::textOn (juce::Colour fill) const
{
    return fill.getPerceivedBrightness() > 0.62f ? juce::Colour (0xff111111) : juce::Colours::white;
}

const Theme& theme()
{
    return current();
}

void setTheme (const juce::String& id)
{
    current() = makeTheme (id);
}

Theme makeTheme (const juce::String& id)
{
    if (id == "midnight")
        return makeMidnight();

    if (id == "light")
        return makeLight();

    return makeGraphite();
}

juce::StringArray themeIds()
{
    return { "midnight", "graphite", "light" };
}

juce::String themeDisplayName (const juce::String& id)
{
    if (id == "midnight")    return "Midnight";
    if (id == "light")       return "Light";
    return "Graphite";
}

float contrastRatio (juce::Colour a, juce::Colour b)
{
    const auto la = relativeLuminance (a), lb = relativeLuminance (b);
    return (juce::jmax (la, lb) + 0.05f) / (juce::jmin (la, lb) + 0.05f);
}

//==============================================================================
juce::Font font (float px, bool bold)
{
    // 기본 글꼴 이름은 LookAndFeel이 맑은 고딕으로 잇는다. withPointHeight는 em 크기다 (웹 글자 크기와 같다).
    return juce::Font (optionsFor (juce::Font::getDefaultSansSerifFontName(), bold).withPointHeight (juce::jmax (type::minimum, px)));
}

juce::Font numberFont (float px, bool bold)
{
    return juce::Font (optionsFor ("Segoe UI", bold).withPointHeight (juce::jmax (type::minimum, px)));
}

juce::Font monoFont (float px)
{
    return juce::Font (optionsFor (juce::Font::getDefaultMonospacedFontName(), false).withPointHeight (juce::jmax (type::minimum, px)));
}

juce::Font fontOfHeight (float height, bool bold, bool italic)
{
    return juce::Font (optionsFor (juce::Font::getDefaultSansSerifFontName(), bold, italic).withHeight (juce::jmax (1.0f, height)));
}

juce::Font fontFor (Text style)
{
    switch (style)
    {
        case Text::title:      return font (type::title, true);
        case Text::section:    return font (type::section, true);
        case Text::heading:    return font (type::heading, true);
        case Text::body:       return font (type::body);
        case Text::detail:     return font (type::caption);
        case Text::caption:    return font (type::caption);
        case Text::hint:       return font (type::body);
        case Text::small:      return font (type::small);
        case Text::warning:    return font (type::caption);
        case Text::number:     return numberFont (type::number, true);
    }

    return font (type::body);
}

void drawTextLine (juce::Graphics& g, const juce::String& text, juce::Rectangle<int> area, juce::Justification justification)
{
    // 줄 하나, 가로 배율 1: 넘치면 JUCE가 끝을 줄임표로 바꾼다.
    g.drawFittedText (text, area, justification, 1, 1.0f);
}

juce::StringArray wrapText (const juce::String& text, const juce::Font& f, int width, int maxLines, int firstWidth)
{
    juce::StringArray lines;
    juce::String current;
    maxLines = juce::jmax (1, maxLines);

    const auto widthOfLine = [&lines, width, firstWidth] { return lines.isEmpty() && firstWidth > 0 ? firstWidth : width; };

    juce::StringArray paragraphs;
    paragraphs.addLines (text);

    for (const auto& paragraph : paragraphs)
    {
        juce::StringArray words;
        words.addTokens (paragraph, " ", {});
        words.removeEmptyStrings();

        for (const auto& word : words)
        {
            const auto candidate = current.isEmpty() ? word : current + " " + word;

            if (current.isEmpty() || textWidth (f, candidate) <= widthOfLine())
            {
                current = candidate;
                continue;
            }

            lines.add (current);
            current = word;
        }

        lines.add (current);
        current = {};
    }

    lines.removeEmptyStrings();

    // 줄 수를 넘는 글은 마지막 줄에 붙인다 (그릴 때 끝을 줄인다).
    while (lines.size() > maxLines)
    {
        lines.set (maxLines - 1, lines[maxLines - 1] + " " + lines[maxLines]);
        lines.remove (maxLines);
    }

    return lines;
}

void drawTextBlock (juce::Graphics& g, const juce::String& text, const juce::Font& f, juce::Colour colour,
                    juce::Rectangle<int> area, juce::Justification justification, int maxLines)
{
    g.setFont (f);
    g.setColour (colour);

    if (maxLines <= 1 || (! text.containsChar ('\n') && textWidth (f, text) <= area.getWidth()))
    {
        // 한 줄: 적힌 줄바꿈도 띄어쓰기로 (JUCE는 줄 수를 1로 줘도 줄바꿈에서 줄을 나눈다)
        g.drawFittedText (text.replaceCharacter ('\n', ' '), area, justification, 1, 1.0f);
        return;
    }

    // 줄마다 그 줄의 글을 따로 그린다. 넘치는 줄(긴 낱말, 남은 글을 붙인 마지막 줄)은 끝을 줄인다.
    const auto lines = wrapText (text, f, area.getWidth(), maxLines);
    const auto lineHeight = juce::roundToInt (f.getHeight());
    const auto block = juce::Rectangle<int> (area.getWidth(), lineHeight * lines.size()).withY (0);
    auto top = justification.getOnlyVerticalFlags() == juce::Justification::top ? area.getY()
             : justification.getOnlyVerticalFlags() == juce::Justification::bottom ? area.getBottom() - block.getHeight()
             : area.getCentreY() - block.getHeight() / 2;

    for (const auto& line : lines)
    {
        g.drawFittedText (line, juce::Rectangle<int> (area.getX(), top, area.getWidth(), lineHeight),
                          juce::Justification (justification.getOnlyHorizontalFlags() | juce::Justification::verticallyCentred), 1, 1.0f);
        top += lineHeight;
    }
}

int textWidth (const juce::Font& f, const juce::String& text)
{
    return juce::roundToInt (std::ceil (juce::GlyphArrangement::getStringWidth (f, text)));
}

//==============================================================================
juce::Colour instrumentColour (hvd::Instrument instrument)
{
    const auto& t = theme();

    switch (instrument)
    {
        case hvd::Instrument::kick:     return t.kick;
        case hvd::Instrument::snare:    return t.snare;
        case hvd::Instrument::hihat:    return t.hihat;
        case hvd::Instrument::tom:      return t.tom;
        case hvd::Instrument::ride:     return t.ride;
        case hvd::Instrument::crash:
        case hvd::Instrument::china:    return t.cymbal;
        case hvd::Instrument::other:    break;
    }

    return t.otherPad;
}

juce::Colour padColour (const juce::String& padId)
{
    return instrumentColour (hvd::instrumentOfPad (padId.toStdString()));
}

} // namespace ui
