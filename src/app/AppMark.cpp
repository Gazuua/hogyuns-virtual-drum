#include "AppMark.h"

#include <juce_gui_basics/juce_gui_basics.h>

#include <array>
#include <utility>

namespace ui
{
namespace
{
// path는 tools/icon_art.py가 assets/icon-mark.svg를 쓸 때 함께 적는다. 손으로 고치지 않는다.
// icon_art.py: flame
constexpr const char* flamePath = "M4.5 10C3 8.6 5.1 4.8 7.4 3C7.7 4.6 8 5.9 8.6 6.7C9.8 4.1 11 1.7 12.5 0.1C12.8 2 14.1 4.3 15.4 6.7C16 5.9 16.3 4.6 16.6 3C18.9 4.8 21 8.6 19.5 10L19.1 9.5L18.8 9.1L18.4 8.7L18 8.3L17.6 8L17.2 7.6L16.7 7.3L16.2 7.1L15.7 6.8L15.2 6.6L14.7 6.4L14.2 6.3L13.6 6.2L13.1 6.1L12.5 6L12 6L11.5 6L10.9 6.1L10.4 6.2L9.8 6.3L9.3 6.4L8.8 6.6L8.3 6.8L7.8 7.1L7.3 7.3L6.8 7.6L6.4 8L6 8.3L5.6 8.7L5.2 9.1L4.9 9.5Z";
// icon_art.py: ring
constexpr const char* ringPath = "M20 15C20 19.4 16.4 23 12 23C7.6 23 4 19.4 4 15C4 10.6 7.6 7 12 7C16.4 7 20 10.6 20 15ZM18 15C18 11.7 15.3 9 12 9C8.7 9 6 11.7 6 15C6 18.3 8.7 21 12 21C15.3 21 18 18.3 18 15Z";
// icon_art.py: bolt
constexpr const char* boltPath = "M11.5 10L14 10L13 14L14.5 14L10.5 20L11.5 16L9.5 16Z";
// icon_art.py: head
constexpr const char* headPath = "M18 15C18 18.3 15.3 21 12 21C8.7 21 6 18.3 6 15C6 11.7 8.7 9 12 9C15.3 9 18 11.7 18 15Z";

const std::array<juce::Path, 4>& paths()
{
    static const std::array<juce::Path, 4> parsed { juce::Drawable::parseSVGPath (flamePath),
                                                    juce::Drawable::parseSVGPath (ringPath),
                                                    juce::Drawable::parseSVGPath (boltPath),
                                                    juce::Drawable::parseSVGPath (headPath) };
    return parsed;
}

/** path를 transform으로 옮기며 촘촘한 직선으로 나눈다. JUCE는 칠할 때 곡선을 0.6px 오차로 나누어
    24px 마크의 테가 팔각형처럼 보인다. 미리 0.05px 오차로 나눠 두면 그 직선을 그대로 칠한다. */
juce::Path flattened (const juce::Path& source, const juce::AffineTransform& transform)
{
    juce::Path out;
    out.setUsingNonZeroWinding (source.isUsingNonZeroWinding());

    for (juce::PathFlatteningIterator line (source, transform, 0.05f); line.next();)
    {
        if (line.subPathIndex == 0)
            out.startNewSubPath (line.x1, line.y1);

        out.lineTo (line.x2, line.y2);

        if (line.closesSubPath)
            out.closeSubPath();
    }

    return out;
}
} // namespace

const juce::Path& getAppMarkPath (AppMarkPart part)
{
    return paths()[static_cast<std::size_t> (part)];
}

void drawAppMark (juce::Graphics& g, juce::Rectangle<float> area, const AppMarkColours& colours)
{
    const auto side = juce::jmin (area.getWidth(), area.getHeight());

    if (side <= 0.0f)
        return;

    const auto origin = area.getCentre() - juce::Point<float> (side, side) * 0.5f;
    const auto transform = juce::AffineTransform::scale (side / appMarkSize).translated (origin);

    for (const auto& [part, colour] : { std::pair (AppMarkPart::head, colours.head), std::pair (AppMarkPart::flame, colours.flame),
                                        std::pair (AppMarkPart::ring, colours.ember), std::pair (AppMarkPart::bolt, colours.spark) })
    {
        if (colour.isTransparent())
            continue;

        g.setColour (colour);
        g.fillPath (flattened (getAppMarkPath (part), transform));
    }
}

bool checkAppMark (const juce::File& markSvg, juce::String& report)
{
    auto ok = true;
    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    report << "[app mark]\n";

    const juce::Rectangle<float> box (appMarkSize, appMarkSize);
    const std::array<std::pair<AppMarkPart, const char*>, 4> parts { { { AppMarkPart::flame, "flame" }, { AppMarkPart::ring, "ring" },
                                                                       { AppMarkPart::bolt, "bolt" }, { AppMarkPart::head, "head" } } };

    for (const auto& [part, name] : parts)
    {
        const auto& path = getAppMarkPath (part);
        expect (! path.isEmpty() && box.contains (path.getBounds()), juce::String ("the mark's ") + name + " is inside the 24px box");
    }

    // 조각마다 다른 색으로 그려, 조각 안에 온전히 든 화소가 그 색인지 본다. 헤드는 칠하지 않으면 비어 있어야 한다.
    const auto size = static_cast<int> (appMarkSize);
    juce::Image image (juce::Image::ARGB, size, size, true);
    {
        juce::Graphics g (image);
        drawAppMark (g, box, { juce::Colours::red, juce::Colours::lime, juce::Colours::blue, {} });
    }

    // 화소를 5 x 5 점으로 본다. 오목한 가장자리(헤드 구멍, 불꽃 골)가 점 사이로 파고드는 화소도 걸러진다.
    const auto covered = [] (const juce::Path& path, int x, int y)
    {
        for (int i = 0; i < 25; ++i)
            if (! path.contains (static_cast<float> (x) + 0.02f + 0.24f * static_cast<float> (i % 5),
                                 static_cast<float> (y) + 0.02f + 0.24f * static_cast<float> (i / 5), 0.02f))
                return false;

        return true;
    };

    // 곡선은 직선으로 나눠 칠하므로 곡선 가장자리의 화소는 조금 덜 덮일 수 있다. 색이 맞고 거의 덮였으면 된다.
    const auto painted = [] (juce::Colour pixel, juce::Colour wanted)
    {
        return pixel.withAlpha (wanted.getAlpha()) == wanted && pixel.getAlpha() >= 216;
    };

    const std::array<std::pair<AppMarkPart, juce::Colour>, 3> drawn { { { AppMarkPart::flame, juce::Colours::red },
                                                                        { AppMarkPart::ring, juce::Colours::lime },
                                                                        { AppMarkPart::bolt, juce::Colours::blue } } };
    const auto boltBounds = getAppMarkPath (AppMarkPart::bolt).getBounds();
    int checked = 0, wrong = 0, emptyHead = 0, paintedHead = 0;
    juce::String firstWrong;

    for (int y = 0; y < size; ++y)
    {
        for (int x = 0; x < size; ++x)
        {
            const auto pixel = image.getPixelAt (x, y);

            for (const auto& [part, colour] : drawn)
            {
                if (covered (getAppMarkPath (part), x, y))
                {
                    ++checked;

                    if (! painted (pixel, colour) && wrong++ == 0)
                        firstWrong = ", first at " + juce::String (x) + "," + juce::String (y) + " #" + pixel.toDisplayString (true);
                }
            }

            const juce::Rectangle<float> cell (static_cast<float> (x), static_cast<float> (y), 1.0f, 1.0f);

            if (covered (getAppMarkPath (AppMarkPart::head), x, y) && ! boltBounds.intersects (cell))
            {
                ++emptyHead;
                paintedHead += pixel.getAlpha() != 0 ? 1 : 0;
            }
        }
    }

    expect (checked > 40 && wrong == 0, "drawAppMark paints each part in its own colour (" + juce::String (checked) + " pixels, "
                                            + juce::String (wrong) + " wrong" + firstWrong + ")");
    expect (emptyHead > 20 && paintedHead == 0, "the head stays empty unless it is given a colour (" + juce::String (emptyHead) + " pixels)");

    // 아이콘 파일의 마크와 같은 모양인지 (tools/icon_art.py가 둘을 함께 쓴다)
    if (markSvg.existsAsFile())
    {
        juce::StringArray fromSvg;

        if (const auto xml = juce::XmlDocument::parse (markSvg))
            for (auto* element : xml->getChildWithTagNameIterator ("path"))
                fromSvg.add (element->getStringAttribute ("d"));

        expect (fromSvg == juce::StringArray (flamePath, ringPath, boltPath), "the mark matches " + markSvg.getFileName());
    }

    return ok;
}

} // namespace ui
