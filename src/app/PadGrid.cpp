#include "PadGrid.h"

#include "Theme.h"

namespace
{

constexpr int numColumns = 6;
constexpr int gap = 8;
constexpr int maxTileHeight = 96;    // 이름 한 줄과 키 캡 두 줄이 들어가는 높이. 넘치는 높이로 키우지 않는다
constexpr int stripe = 4;            // 왼쪽 악기 색 띠
constexpr int capHeight = 20;        // 키 캡
constexpr int capGap = 4;

} // namespace

PadGrid::PadGrid()
{
    // 키보드 입력은 입력 스레드가 직접 받으므로 이 컴포넌트가 포커스를 가져갈 필요가 없다.
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
}

void PadGrid::setTiles (std::vector<Tile> newTiles)
{
    tiles = std::move (newTiles);
    brightness.assign (tiles.size(), 0.0f);
    repaint();
}

void PadGrid::flash (int index, float strength)
{
    if (index >= 0 && index < static_cast<int> (brightness.size()))
        brightness[static_cast<std::size_t> (index)] = juce::jlimit (0.0f, 1.0f, strength);
}

bool PadGrid::fade()
{
    auto changed = false;

    for (std::size_t i = 0; i < brightness.size(); ++i)
    {
        auto& value = brightness[i];

        if (value <= 0.0f)
            continue;

        // 밝기가 바뀐 타일만 다시 그린다 (꺼지는 단계까지).
        value = value < 0.02f ? 0.0f : value * 0.86f;
        repaint (getTileBounds (static_cast<int> (i)));
        changed = true;
    }

    return changed;
}

juce::Rectangle<int> PadGrid::getTileBounds (int index) const
{
    const auto numRows = juce::jmax (1, (static_cast<int> (tiles.size()) + numColumns - 1) / numColumns);
    const auto tileWidth = (getWidth() - gap * (numColumns - 1)) / numColumns;
    const auto tileHeight = juce::jmin (maxTileHeight, (getHeight() - gap * (numRows - 1)) / numRows);

    return { (index % numColumns) * (tileWidth + gap),
             (index / numColumns) * (tileHeight + gap),
             tileWidth,
             tileHeight };
}

void PadGrid::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();

    for (int i = 0; i < static_cast<int> (tiles.size()); ++i)
    {
        if (! g.clipRegionIntersects (getTileBounds (i)))
            continue;

        const auto& tile = tiles[static_cast<std::size_t> (i)];
        const auto level = brightness[static_cast<std::size_t> (i)];
        const auto bounds = getTileBounds (i).toFloat();
        const auto radius = t.radius.card;
        const auto colour = tile.colour.isTransparent() ? t.muted : tile.colour;

        // 카드 면에 테두리. 친 타일은 그 악기 색으로 번쩍인다 (어느 악기를 쳤는지 색으로 보인다).
        const auto fill = tile.hasSound ? t.card.interpolatedWith (colour, level * 0.55f) : t.disabledFill;
        g.setColour (fill);
        g.fillRoundedRectangle (bounds, radius);
        g.setColour (level > 0.15f ? colour.withAlpha (0.4f + 0.5f * level) : t.line);
        g.drawRoundedRectangle (bounds.reduced (0.5f), radius, 1.0f);

        // 왼쪽 악기 색 띠
        {
            g.saveState();
            juce::Path shape;
            shape.addRoundedRectangle (bounds, radius);
            g.reduceClipRegion (shape);
            g.setColour (tile.hasSound ? colour : t.disabledText);
            g.fillRect (bounds.withWidth (static_cast<float> (stripe)));
            g.restoreState();
        }

        auto content = getTileBounds (i).withTrimmedLeft (stripe).reduced (12, 10);

        // 타일이 밝아지면 글자색을 바탕에 맞춰 바꿔 어느 밝기에서도 읽히게 한다.
        const auto nameColour = ! tile.hasSound ? t.disabledText : (level > 0.15f ? t.textOn (fill) : t.text);
        g.setColour (nameColour);
        g.setFont (ui::font (ui::type::body, true));
        g.drawText (tile.name, content.removeFromTop (20), juce::Justification::centredLeft, true);
        content.removeFromTop (6);

        // 키는 드럼 그림과 같은 키 캡으로 이름 아래에 늘어놓는다. 자리가 모자라면 줄을 바꾸고, 넘치는 키는 "+n"으로 줄인다.
        const auto keyFont = ui::numberFont (ui::type::small, true);
        const auto moreFont = ui::font (ui::type::small);
        const auto maxLines = juce::jmax (1, (content.getHeight() + capGap) / (capHeight + capGap));
        auto line = 0, x = content.getX();
        auto shown = 0;

        for (int k = 0; k < tile.keys.size(); ++k)
        {
            const auto& key = tile.keys[k];
            const auto width = juce::jmax (capHeight, ui::textWidth (keyFont, key) + 12);

            // 마지막 줄에서는 뒤에 남은 키 수("+n")를 적을 자리를 남긴다.
            const auto lastLine = line == maxLines - 1;
            const auto reserve = lastLine && k < tile.keys.size() - 1 ? ui::textWidth (moreFont, "+" + juce::String (tile.keys.size() - k)) + capGap : 0;

            if (x > content.getX() && x + width + reserve > content.getRight())
            {
                if (line + 1 >= maxLines)
                    break;

                ++line;
                x = content.getX();
            }

            const auto cap = juce::Rectangle<int> (x, content.getY() + line * (capHeight + capGap), juce::jmin (width, content.getWidth()), capHeight).toFloat();
            g.setColour (tile.hasSound ? t.field : t.disabledFill);
            g.fillRoundedRectangle (cap, 5.0f);
            g.setColour (t.lineStrong);
            g.drawRoundedRectangle (cap.reduced (0.5f), 5.0f, 1.0f);
            g.setColour (tile.hasSound ? t.text : t.disabledText);
            g.setFont (keyFont);
            g.drawFittedText (key, cap.toNearestInt().reduced (4, 0), juce::Justification::centred, 1, 1.0f);

            x += width + capGap;
            ++shown;
        }

        if (const auto hidden = tile.keys.size() - shown; hidden > 0)
        {
            const auto y = content.getY() + line * (capHeight + capGap);
            g.setColour (t.muted);
            g.setFont (moreFont);
            g.drawText ("+" + juce::String (hidden), juce::Rectangle<int> (x, y, juce::jmax (0, content.getRight() - x), capHeight),
                        juce::Justification::centredLeft, false);
        }
    }
}

void PadGrid::mouseDown (const juce::MouseEvent& event)
{
    for (int i = 0; i < static_cast<int> (tiles.size()); ++i)
    {
        if (getTileBounds (i).contains (event.getPosition()))
        {
            if (event.mods.isRightButtonDown())
            {
                if (onPadChoked)
                    onPadChoked (i);
            }
            else if (event.mods.isLeftButtonDown() && onPadClicked)
            {
                onPadClicked (i);
            }

            return;
        }
    }
}
