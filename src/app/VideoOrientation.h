#pragma once

#include <functional>

#include "Session.h"
#include "Ui.h"

/** 영상의 방향(가로 1920×1080, 세로 1080×1920)과 드럼 그림(2D, 3D)을 고르는 ▾ 메뉴.
    [영상 만들기 | 가로 ▾], [● 녹화 | 가로 3D ▾]가 함께 쓴다.
    값은 설정 "videoPortrait"와 "video3d"다 (반주·녹음, 연습 기록, 악보 화면이 같은 값을 본다). */
namespace videoorientation
{

inline bool isPortrait (Session& session)
{
    return static_cast<bool> (session.getSetting ("videoPortrait", false));
}

/** 드러머의 눈높이에서 본 3D 그림으로 만들지. */
inline bool is3d (Session& session)
{
    return static_cast<bool> (session.getSetting ("video3d", false));
}

/** 악보로 만드는 영상의 위쪽에 악보를 그릴지 (설정 "videoScore"). 악보 화면만 본다. */
inline bool showsScore (Session& session)
{
    return static_cast<bool> (session.getSetting ("videoScore", true));
}

inline juce::String label (bool portrait)
{
    return portrait ? ko ("세로") : ko ("가로");
}

/** ▾ 칸의 글: "가로", "세로", "가로 3D", "세로 3D". */
inline juce::String menuText (Session& session)
{
    return label (isPortrait (session)) + (is3d (session) ? " 3D" : "");
}

/** ▾ 칸의 툴팁. */
inline juce::String menuTooltip()
{
    return ko ("영상 방향 · 2D와 3D");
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

inline void set3d (Session& session, bool view3d)
{
    session.setSetting ("video3d", view3d);
}

/** 메뉴: 가로 · 세로, 2D · 3D (고른 것에 체크). 고르면 설정에 적고 onChanged를 부른다. */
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

    menu.addSectionHeader (ko ("드럼 그림"));

    for (const auto choice : { false, true })
    {
        juce::PopupMenu::Item item (choice ? ko ("3D  드러머 시점 · 오래 걸림") : ko ("2D  위에서 본 그림"));
        item.setTicked (choice == is3d (session)).setAction ([&session, choice, onChanged]
        {
            set3d (session, choice);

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
