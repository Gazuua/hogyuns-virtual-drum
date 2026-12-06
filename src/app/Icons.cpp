#include "Icons.h"

#include <array>

namespace ui::icons
{

namespace
{

/** 아이콘 하나: 선으로 긋는 것과 채우는 것. 둘 다 0..24 격자. */
struct Shape
{
    juce::Path stroke, fill;
};

juce::Path svg (const char* data)
{
    return juce::Drawable::parseSVGPath (data);
}

void addSvg (juce::Path& path, const char* data)
{
    path.addPath (svg (data));
}

void addCircle (juce::Path& path, float cx, float cy, float r)
{
    path.addEllipse (cx - r, cy - r, r * 2.0f, r * 2.0f);
}

void addRect (juce::Path& path, float x, float y, float w, float h, float r)
{
    path.addRoundedRectangle (x, y, w, h, r);
}

Shape make (Icon icon)
{
    Shape s;
    auto& st = s.stroke;
    auto& fi = s.fill;

    switch (icon)
    {
        case Icon::play:            addSvg (fi, "M8 5.5v13l10.5-6.5z"); break;
        case Icon::pause:           addRect (fi, 6.5f, 5.0f, 3.6f, 14.0f, 1.0f); addRect (fi, 13.9f, 5.0f, 3.6f, 14.0f, 1.0f); break;
        case Icon::stop:            addRect (fi, 6.5f, 6.5f, 11.0f, 11.0f, 2.0f); break;
        case Icon::record:          addCircle (fi, 12.0f, 12.0f, 6.0f); break;
        case Icon::toStart:         addSvg (st, "M6 5.5v13"); addSvg (fi, "M18 6v12l-8.5-6z"); addSvg (st, "M18 6v12l-8.5-6z"); break;
        case Icon::loop:            addSvg (st, "M4 12a6 6 0 0 1 6-6h8"); addSvg (st, "M15 3l3 3-3 3"); addSvg (st, "M20 12a6 6 0 0 1-6 6H6"); addSvg (st, "M9 21l-3-3 3-3"); break;
        case Icon::speed:           addSvg (st, "M4.5 17a7.5 7.5 0 1 1 15 0"); addSvg (st, "M12 17l3.6-4.4"); break;
        case Icon::metronome:       addSvg (st, "M9.2 3.5h5.6l3.7 17h-13z"); addSvg (st, "M7 16.5h10"); addSvg (st, "M12 14l5-8"); break;
        case Icon::tempo:           addSvg (st, "M12 4v4M5.5 7.5l2.3 2.3M18.5 7.5l-2.3 2.3"); addCircle (st, 12.0f, 15.0f, 5.5f); addSvg (st, "M12 15l2-2"); break;
        case Icon::beat:            addSvg (st, "M5 19V9M10 19V5M15 19v-7M20 19V8"); break;

        case Icon::gear:
            addCircle (st, 12.0f, 12.0f, 3.0f);
            addCircle (st, 12.0f, 12.0f, 6.5f);
            addSvg (st, "M12 2.5v3M12 18.5v3M2.5 12h3M18.5 12h3M5.3 5.3l2.1 2.1M16.6 16.6l2.1 2.1M5.3 18.7l2.1-2.1M16.6 7.4l2.1-2.1");
            break;

        case Icon::more:            addCircle (fi, 5.5f, 12.0f, 1.6f); addCircle (fi, 12.0f, 12.0f, 1.6f); addCircle (fi, 18.5f, 12.0f, 1.6f); break;
        case Icon::clock:           addSvg (st, "M3.5 12a8.5 8.5 0 1 0 2.5-6"); addSvg (st, "M3.5 4.5V8.5h4"); addSvg (st, "M12 8v4.3l3 1.8"); break;
        case Icon::warning:         addSvg (st, "M12 4L2.8 19.5h18.4z"); addSvg (st, "M12 10v4"); addCircle (fi, 12.0f, 16.9f, 1.1f); break;
        case Icon::info:            addCircle (st, 12.0f, 12.0f, 8.5f); addSvg (st, "M12 11v5"); addCircle (fi, 12.0f, 7.9f, 1.1f); break;
        case Icon::flag:            addSvg (st, "M6 21V4"); addSvg (st, "M6 4.5h11l-2.5 4 2.5 4H6"); break;
        case Icon::close:           addSvg (st, "M7 7l10 10M17 7L7 17"); break;
        case Icon::check:           addSvg (st, "M5 12.5l4.5 4.5L19 7.5"); break;
        case Icon::plus:            addSvg (st, "M12 5v14M5 12h14"); break;
        case Icon::minus:           addSvg (st, "M5 12h14"); break;
        case Icon::chevronDown:     addSvg (st, "M6 9l6 6 6-6"); break;
        case Icon::chevronUp:       addSvg (st, "M6 15l6-6 6 6"); break;
        case Icon::chevronLeft:     addSvg (st, "M15 6l-6 6 6 6"); break;
        case Icon::chevronRight:    addSvg (st, "M9 6l6 6-6 6"); break;

        case Icon::copy:            addRect (st, 8.0f, 8.0f, 12.0f, 12.0f, 2.0f); addSvg (st, "M16 8V6a2 2 0 0 0-2-2H6a2 2 0 0 0-2 2v8a2 2 0 0 0 2 2h2"); break;
        case Icon::paste:           addRect (st, 5.0f, 5.0f, 14.0f, 16.0f, 2.0f); addSvg (st, "M9 3.5h6v3H9z"); break;
        case Icon::repeat:          addSvg (st, "M17 3l3 3-3 3"); addSvg (st, "M4 11V9.5A3.5 3.5 0 0 1 7.5 6H20"); addSvg (st, "M7 21l-3-3 3-3"); addSvg (st, "M20 13v1.5a3.5 3.5 0 0 1-3.5 3.5H4"); break;
        case Icon::clear:           addSvg (st, "M4.5 15.5l9-9 6 6-7 7H8.5z"); addSvg (st, "M9 11l6 6"); addSvg (st, "M13 21h7"); break;
        case Icon::undo:            addSvg (st, "M9 14L4 9l5-5"); addSvg (st, "M4 9h10.5a5.5 5.5 0 0 1 0 11H11"); break;
        case Icon::redo:            addSvg (st, "M15 14l5-5-5-5"); addSvg (st, "M20 9H9.5a5.5 5.5 0 0 0 0 11H13"); break;
        case Icon::edit:            addSvg (st, "M4 20h4L19 9l-4-4L4 16z"); addSvg (st, "M13 7l4 4"); break;
        case Icon::trash:           addSvg (st, "M4 7h16"); addSvg (st, "M9 7V4.5h6V7"); addSvg (st, "M6.5 7l1 13h9l1-13"); break;
        case Icon::move:            addSvg (st, "M12 3v18M3 12h18"); addSvg (st, "M9 6l3-3 3 3M9 18l3 3 3-3M6 9l-3 3 3 3M18 9l3 3-3 3"); break;
        case Icon::importIn:        addSvg (st, "M12 3.5v11"); addSvg (st, "M7.5 10l4.5 4.5 4.5-4.5"); addSvg (st, "M4 16.5v2a2 2 0 0 0 2 2h12a2 2 0 0 0 2-2v-2"); break;
        case Icon::refresh:         addSvg (st, "M19.5 12a7.5 7.5 0 1 1-2.2-5.3"); addSvg (st, "M19.5 4v4h-4"); break;

        case Icon::video:           addRect (st, 3.0f, 6.0f, 13.0f, 12.0f, 2.0f); addSvg (st, "M16 10.5l5-3v9l-5-3"); break;
        case Icon::folder:          addSvg (st, "M3 7a1.5 1.5 0 0 1 1.5-1.5H9l2 2.5h8.5A1.5 1.5 0 0 1 21 9.5v9a1.5 1.5 0 0 1-1.5 1.5h-15A1.5 1.5 0 0 1 3 18.5z"); break;
        case Icon::volume:          addSvg (st, "M4 9.5h3.5L12 6v12l-4.5-3.5H4z"); addSvg (st, "M15.5 9.2a4 4 0 0 1 0 5.6"); addSvg (st, "M18 6.8a7.5 7.5 0 0 1 0 10.4"); break;
        case Icon::mute:            addSvg (st, "M4 9.5h3.5L12 6v12l-4.5-3.5H4z"); addSvg (st, "M16 9.5l5 5M21 9.5l-5 5"); break;

        case Icon::grid:
            addRect (st, 4.0f, 4.0f, 7.0f, 7.0f, 1.5f);
            addRect (st, 13.0f, 4.0f, 7.0f, 7.0f, 1.5f);
            addRect (st, 4.0f, 13.0f, 7.0f, 7.0f, 1.5f);
            addRect (st, 13.0f, 13.0f, 7.0f, 7.0f, 1.5f);
            break;

        case Icon::drum:
            st.addEllipse (4.0f, 5.0f, 16.0f, 6.0f);
            addSvg (st, "M4 8v8c0 1.7 3.6 3 8 3s8-1.3 8-3V8");
            addSvg (st, "M8 10.7v7.8M16 10.7v7.8");
            break;

        case Icon::keys:            addRect (st, 3.5f, 6.0f, 17.0f, 12.0f, 2.5f); addSvg (st, "M7.5 10h2M11 10h2M14.5 10h2M8 14h8"); break;
        case Icon::note:            addSvg (st, "M9 17.5V6l10-2v11.5"); addCircle (st, 6.5f, 17.5f, 2.5f); addCircle (st, 16.5f, 15.5f, 2.5f); break;
        case Icon::bars:            addSvg (st, "M4 6h16M4 18h16"); addSvg (st, "M8 6v12M16 6v12"); break;
    }

    return s;
}

const Shape& shapeOf (Icon icon)
{
    static const auto shapes = []
    {
        std::array<Shape, count> made;

        for (int i = 0; i < count; ++i)
            made[static_cast<std::size_t> (i)] = make (static_cast<Icon> (i));

        return made;
    }();

    return shapes[static_cast<std::size_t> (juce::jlimit (0, count - 1, static_cast<int> (icon)))];
}

constexpr float strokeWidth = 1.75f;

} // namespace

void draw (juce::Graphics& g, Icon icon, juce::Rectangle<float> area, juce::Colour colour)
{
    const auto side = juce::jmin (area.getWidth(), area.getHeight());

    if (side <= 0.0f)
        return;

    const auto scale = side / 24.0f;
    const auto box = area.withSizeKeepingCentre (side, side);
    const auto transform = juce::AffineTransform::scale (scale).translated (box.getX(), box.getY());
    const auto& shape = shapeOf (icon);

    g.setColour (colour);

    if (! shape.fill.isEmpty())
    {
        auto fill = shape.fill;
        fill.applyTransform (transform);
        g.fillPath (fill);
    }

    if (! shape.stroke.isEmpty())
    {
        auto stroke = shape.stroke;
        stroke.applyTransform (transform);
        g.strokePath (stroke, juce::PathStrokeType (strokeWidth * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded));
    }
}

juce::Path outline (Icon icon, float size)
{
    const auto scale = size / 24.0f;
    const auto& shape = shapeOf (icon);
    juce::Path result;

    if (! shape.fill.isEmpty())
    {
        auto fill = shape.fill;
        fill.applyTransform (juce::AffineTransform::scale (scale));
        result.addPath (fill);
    }

    if (! shape.stroke.isEmpty())
    {
        auto stroke = shape.stroke;
        stroke.applyTransform (juce::AffineTransform::scale (scale));
        juce::Path stroked;
        juce::PathStrokeType (strokeWidth * scale, juce::PathStrokeType::curved, juce::PathStrokeType::rounded).createStrokedPath (stroked, stroke);
        result.addPath (stroked);
    }

    return result;
}

const char* name (Icon icon)
{
    static const char* const names[count] = {
        "play", "pause", "stop", "record", "toStart", "loop", "speed", "metronome", "tempo", "beat",
        "gear", "more", "clock", "warning", "info", "flag", "close", "check", "plus", "minus",
        "chevronDown", "chevronUp", "chevronLeft", "chevronRight",
        "copy", "paste", "repeat", "clear", "undo", "redo", "edit", "trash", "move", "importIn", "refresh",
        "video", "folder", "volume", "mute", "grid", "drum", "keys", "note", "bars"
    };

    return names[juce::jlimit (0, count - 1, static_cast<int> (icon))];
}

} // namespace ui::icons
