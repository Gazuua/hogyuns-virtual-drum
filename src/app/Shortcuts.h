#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <optional>
#include <vector>

#include "core/Mapping.h"

class Session;

/** 앱 전체의 단축키: 재생 · 멈춤, 처음으로, 소리 끄기. 화면마다 따로 받는 키(악보의 Enter, 방향키 등)는 그 화면이 받는다.

    드럼 키와 겹치지 않게 한다: 지금 키 배열이 쓰는 키는 단축키로 쓰지 않고 넘긴다(그 키는 연주된다).
    F키는 드럼을 치는 F키와 같은 넷 묶음에 있어도 끈다 (빗나가 눌러 곡이 멈추거나 튀지 않게).
    그래서 키 배열에 따라 어떤 키는 꺼진다. 같은 동작에 키를 여럿 두어 하나는 남게 했다.
    툴팁의 단축키 표기는 withKey의 꼴 하나다: "재생 (F3)". */
namespace shortcuts
{

enum class Action
{
    playPause,    // 반주 재생 · 멈춤 (곡 없이 드럼만 치는 자동연주는 멈춤)
    toStart,      // 처음으로 (구간 반복이 켜져 있으면 구간 시작)
    soundOff      // 소리 끄기 (Esc: 화면이 먼저 받아 고른 마디 풀기 · 편집 마치기에 쓰고, 남으면 소리를 끈다)
};

/** 이 키가 단축키이면 그 동작. 키 배열이 그 키(또는 F키의 같은 묶음)를 쓰면 비어 있다. */
std::optional<Action> actionOf (const juce::KeyPress&, const hvd::Mapping*);

/** 화면이 받는 키(방향키, PageUp · PageDown, Home · End, Enter, Delete, Insert, Esc)가 지금 키 배열의 드럼 키인지.
    드럼 키이면 그 키는 연주되므로 화면의 단축키로 쓰지 않는다 (MainComponent가 화면에 넘기지 않는다).
    숫자판의 키(NumLock을 끈 4 · 6 등)도 같은 키로 온다. Ctrl · Alt를 누른 키는 보지 않는다 (false). */
bool isDrumKey (const juce::KeyPress&, const hvd::Mapping*);

/** 동작에 쓸 수 있는 키의 이름들 ("F3", "Ctrl+Space"). 꺼진 키는 빠진다. */
juce::StringArray keysOf (Action, const hvd::Mapping*);

/** 툴팁 꼴: "재생 (F3)". key가 비면 text 그대로. 단축키를 적는 툴팁은 모두 이 꼴로 쓴다. */
juce::String withKey (const juce::String& text, const juce::String& key);

/** withKey (text, 그 동작의 첫 키). */
juce::String tooltip (const juce::String& text, Action, const hvd::Mapping*);

/** 키 배열에서 그 동작(탭 템포, 메트로놈)을 붙인 첫 키의 이름 ("F1"). 없으면 빈 글. */
juce::String keymapKeyOf (const hvd::Mapping*, hvd::KeyAction::Type);

/** 동작을 한다. 할 것이 없으면(곡이 없는데 재생) false.
    소리 끄기는 악보의 자동연주 · 받아 적기가 미리 넘겨 둔 음표와 박은 두고 울리는 소리만 멈춘다. */
bool perform (Action, Session&);

/** 설정 창 단축키 목록의 한 줄 (키 하나). off이면 그 키는 꺼졌고, 까닭은 why에 있다. */
struct Row
{
    juce::String section;    // "어디서나", "키 배열", "악보"
    juce::String keys;       // "F3"
    juce::String what;       // "반주 재생 · 멈춤"
    bool off = false;
    juce::String why;        // "드럼 키" ...
    juce::String sectionNote;    // 묶음 제목 뒤에 옅게 붙는 꼬리말 (그 묶음의 줄마다 같은 글)
};

std::vector<Row> rows (const hvd::Mapping*);

} // namespace shortcuts
