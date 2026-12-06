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

/** 메뉴를 띄운다. 고르면 설정에 적고 onChanged를 부른다. */
inline void showMenu (Session& session, juce::Component& target, std::function<void()> onChanged)
{
    const auto portrait = isPortrait (session);
    juce::PopupMenu menu;
    menu.addSectionHeader (ko ("영상 방향"));
    menu.addItem (1, ko ("가로") + "  1920" + juce::String::fromUTF8 ("\xc3\x97") + "1080", true, ! portrait);
    menu.addItem (2, ko ("세로") + "  1080" + juce::String::fromUTF8 ("\xc3\x97") + "1920", true, portrait);

    juce::Component::SafePointer<juce::Component> safe (&target);
    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&target),
                        [&session, safe, onChanged = std::move (onChanged)] (int result)
                        {
                            if (result <= 0 || safe == nullptr)
                                return;

                            setPortrait (session, result == 2);

                            if (onChanged != nullptr)
                                onChanged();
                        });
}

} // namespace videoorientation
