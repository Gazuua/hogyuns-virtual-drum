#pragma once

#include <functional>

#include "Session.h"
#include "Ui.h"

/** 영상 방향(가로 1920×1080, 세로 1080×1920)을 고르는 ▾ 메뉴. [영상 만들기 | 가로 ▾], [● 녹화 | 가로 ▾]가 함께 쓴다.
    값은 설정 "videoPortrait" 하나다 (반주·녹음, 연습 기록, 악보 화면이 같은 값을 본다). */
namespace videoorientation
{

inline bool isPortrait (Session& session)
{
    return static_cast<bool> (session.getSetting ("videoPortrait", false));
}

/** ▾ 칸의 글: "가로", "세로". */
inline juce::String label (bool portrait)
{
    return portrait ? ko ("세로") : ko ("가로");
}

inline void setPortrait (Session& session, bool portrait)
{
    session.setSetting ("videoPortrait", portrait);
}

/** 크기 글: "1920×1080" (곱하기는 ×, 띄우지 않는다). */
inline juce::String sizeText (bool portrait)
{
    return portrait ? ko ("1080×1920") : ko ("1920×1080");
}

/** 메뉴: 가로 · 세로 (고른 것에 체크). 고르면 설정에 적고 onChanged를 부른다. */
inline juce::PopupMenu makeMenu (Session& session, std::function<void()> onChanged)
{
    const auto portrait = isPortrait (session);
    juce::PopupMenu menu;
    menu.addSectionHeader (ko ("영상 방향"));

    for (const auto choice : { false, true })
    {
        juce::PopupMenu::Item item (label (choice) + "  " + sizeText (choice));
        item.setTicked (choice == portrait).setAction ([&session, choice, onChanged]
        {
            setPortrait (session, choice);

            if (onChanged != nullptr)
                onChanged();
        });
        menu.addItem (std::move (item));
    }

    return menu;
}

/** 메뉴를 target 아래에 띄운다. target이 없어지면 onChanged는 부르지 않는다. */
inline void showMenu (Session& session, juce::Component& target, std::function<void()> onChanged)
{
    juce::Component::SafePointer<juce::Component> safe (&target);
    makeMenu (session, [safe, onChanged = std::move (onChanged)]
              {
                  if (safe != nullptr && onChanged != nullptr)
                      onChanged();
              })
        .showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target));
}

} // namespace videoorientation
