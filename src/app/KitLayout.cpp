#include "KitLayout.h"

#include "Text.h"
#include "core/KeyCode.h"

namespace kitlayout
{

Built buildItems (const hvd::Kit& kit, const hvd::Mapping* mapping, const KitDocument& document)
{
    Built built;

    for (std::size_t i = 0; i < kit.pads.size(); ++i)
        built.shownAs.push_back (static_cast<int> (i));

    for (std::size_t i = 0; i < kit.pads.size(); ++i)
    {
        const auto& pad = kit.pads[i];

        KitView::Item item;
        item.id = juce::String (pad.id);
        item.name = fromUtf8 (pad.name);
        item.hasSound = ! pad.layers.empty();
        item.pad = static_cast<int> (i);

        if (mapping != nullptr && i < mapping->keysForPad.size())
        {
            juce::StringArray otherKeys;

            for (const auto key : mapping->keysForPad[i])
            {
                auto single = true;

                for (const auto& action : mapping->onPress[key])
                {
                    if (action.type == hvd::KeyAction::Type::hit && action.pad == i)
                    {
                        single = action.stroke.type == hvd::Stroke::Type::single;
                        break;
                    }
                }

                // 그림에는 자리가 좁아 한 번 치는 키의 이름만 적는다. 롤이나 반복 키는 타일 화면에서 볼 수 있다.
                (single ? item.keys : otherKeys).add (fromUtf8 (hvd::keyLabel (key)));
            }

            if (item.keys.isEmpty())
                item.keys = otherKeys;

            while (item.keys.size() > 4)
                item.keys.remove (item.keys.size() - 1);
        }

        // 그림 위의 자리: 킷 파일에 적어 둔 값이 있으면 그것을, 없으면 기본 자리를 쓴다.
        KitView::defaultPlacement (item.id, static_cast<int> (i), item.x, item.y, item.size);

        if (const auto view = read (document, item.id, viewKey))
        {
            item.x = view->x;
            item.y = view->y;
            item.size = view->size;
        }

        // 다른 패드의 자리에 보이는 패드(하이햇 스플래시, 스네어 울림)는 그림에 따로 그리지 않는다.
        if (const auto showAs = document.getPadProperty (item.id, "showAs").toString(); showAs.isNotEmpty())
        {
            if (const auto other = kit.findPad (showAs.toStdString()); other >= 0 && other != static_cast<int> (i))
            {
                built.shownAs[i] = other;
                continue;
            }
        }

        built.items.push_back (std::move (item));
    }

    // 하이햇 닫힘은 그림에 한 자리 더 둔다. 이 자리는 페달을 따르지 않아 언제나 닫힌 소리가 난다.
    // 자리는 킷 파일의 그 패드에 "fixedView"로 적는다. 없으면 하이햇의 왼쪽 위에 둔다.
    for (const auto& source : built.items)
    {
        if (source.id != "hihat_closed")
            continue;

        auto twin = source;
        twin.name = source.name + ko (" 고정");
        twin.keys.clear();
        twin.fixed = true;
        twin.x = juce::jlimit (0.04f, 0.96f, source.x - 0.11f);
        twin.y = juce::jlimit (0.06f, 0.94f, source.y - 0.09f);
        twin.size = 0.12f;

        if (const auto view = read (document, twin.id, fixedViewKey))
        {
            twin.x = view->x;
            twin.y = view->y;
            twin.size = view->size;
        }

        built.items.push_back (std::move (twin));
        break;
    }

    return built;
}

} // namespace kitlayout
