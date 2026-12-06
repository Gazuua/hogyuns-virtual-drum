#include "Shortcuts.h"

#include "Session.h"
#include "Text.h"
#include "TrackControls.h"

namespace shortcuts
{

namespace
{

/** 단축키 하나: 그 키를 누르면 드럼 쪽(입력 스레드)이 보는 물리 키들(codes). 이 가운데 하나라도 키 배열에 있으면 쓰지 않는다. */
struct KeyDef
{
    Action action;
    juce::String name;
    int keyCode = 0;
    bool ctrl = false;
    std::vector<hvd::KeyCode> codes;
};

constexpr hvd::KeyCode spaceCode = 0x39, leftControl = 0x1d, rightControl = 0x11d;
constexpr hvd::KeyCode f3Code = 0x3d, f4Code = 0x3e, homeCode = 0x147, escapeCode = 0x01;

/** 키의 차례는 툴팁에 먼저 적을 차례다. F3 · F4는 왼손이 닿고 F1(탭 템포) · F2(메트로놈)에 이어진다.
    Ctrl+Space는 Space가 드럼 키인 키 배열(기본 배열 포함)에서는 꺼진다. 미디어 재생 키(E0 22)를 키 배열에 적었으면 그것도 넘긴다. */
const std::vector<KeyDef>& keyDefs()
{
    static const std::vector<KeyDef> defs {
        { Action::playPause, "F3", juce::KeyPress::F3Key, false, { f3Code } },
        { Action::playPause, "Ctrl+Space", juce::KeyPress::spaceKey, true, { spaceCode, leftControl, rightControl } },
        { Action::playPause, ko ("미디어 재생 키"), juce::KeyPress::playKey, false, { 0x122 } },
        { Action::toStart, "F4", juce::KeyPress::F4Key, false, { f4Code } },
        { Action::toStart, "Home", juce::KeyPress::homeKey, false, { homeCode, 0x47 } },    // 숫자판 7(NumLock 끔)도 Home으로 온다
        { Action::soundOff, "Esc", juce::KeyPress::escapeKey, false, { escapeCode } },
    };

    return defs;
}

bool usedByKeymap (const hvd::Mapping* mapping, hvd::KeyCode code)
{
    if (mapping == nullptr || code >= hvd::numKeyCodes)
        return false;

    if (! mapping->onPress[code].empty())
        return true;

    return std::any_of (mapping->pedals.begin(), mapping->pedals.end(), [code] (const hvd::Pedal& pedal) { return pedal.key == code; });
}

bool isFree (const KeyDef& def, const hvd::Mapping* mapping)
{
    return std::none_of (def.codes.begin(), def.codes.end(), [mapping] (hvd::KeyCode code) { return usedByKeymap (mapping, code); });
}

bool matches (const KeyDef& def, const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();

    if (mods.isAltDown() || mods.isShiftDown() || mods.isCtrlDown() != def.ctrl)
        return false;

    return key.getKeyCode() == def.keyCode;
}

juce::String keysText (Action action, const hvd::Mapping* mapping, bool& anyOff)
{
    juce::StringArray on;
    anyOff = false;

    for (const auto& def : keyDefs())
    {
        if (def.action != action)
            continue;

        if (isFree (def, mapping))
            on.add (def.name);
        else
            anyOff = true;
    }

    return on.joinIntoString (ko (" · "));
}

/** 그 키가 드럼 키인지 (화면마다 받는 키의 목록에 "꺼짐"을 적으려고). */
bool anyUsed (const hvd::Mapping* mapping, std::initializer_list<hvd::KeyCode> codes)
{
    return std::any_of (codes.begin(), codes.end(), [mapping] (hvd::KeyCode code) { return usedByKeymap (mapping, code); });
}

} // namespace

bool isDrumKey (const juce::KeyPress& key, const hvd::Mapping* mapping)
{
    if (mapping == nullptr || key.getModifiers().isCtrlDown() || key.getModifiers().isAltDown())
        return false;

    // JUCE의 키 → 물리 키 (확장 키, 숫자판의 같은 자리)
    struct Pair { int keyCode; hvd::KeyCode extended, numpad; };
    const Pair pairs[] = {
        { juce::KeyPress::leftKey, 0x14b, 0x4b },     { juce::KeyPress::rightKey, 0x14d, 0x4d },
        { juce::KeyPress::upKey, 0x148, 0x48 },       { juce::KeyPress::downKey, 0x150, 0x50 },
        { juce::KeyPress::pageUpKey, 0x149, 0x49 },   { juce::KeyPress::pageDownKey, 0x151, 0x51 },
        { juce::KeyPress::homeKey, 0x147, 0x47 },     { juce::KeyPress::endKey, 0x14f, 0x4f },
        { juce::KeyPress::deleteKey, 0x153, 0x53 },   { juce::KeyPress::insertKey, 0x152, 0x52 },
        { juce::KeyPress::returnKey, 0x1c, 0x11c },
    };

    for (const auto& pair : pairs)
        if (key.getKeyCode() == pair.keyCode)
            return usedByKeymap (mapping, pair.extended) || usedByKeymap (mapping, pair.numpad);

    return false;
}

std::optional<Action> actionOf (const juce::KeyPress& key, const hvd::Mapping* mapping)
{
    for (const auto& def : keyDefs())
        if (matches (def, key))
            return isFree (def, mapping) ? std::optional<Action> (def.action) : std::nullopt;

    return std::nullopt;
}

juce::StringArray keysOf (Action action, const hvd::Mapping* mapping)
{
    juce::StringArray keys;

    for (const auto& def : keyDefs())
        if (def.action == action && isFree (def, mapping))
            keys.add (def.name);

    return keys;
}

juce::String withKey (const juce::String& text, const juce::String& key)
{
    return key.isEmpty() ? text : text + " (" + key + ")";
}

juce::String tooltip (const juce::String& text, Action action, const hvd::Mapping* mapping)
{
    return withKey (text, keysOf (action, mapping)[0]);
}

juce::String keymapKeyOf (const hvd::Mapping* mapping, hvd::KeyAction::Type type)
{
    if (mapping == nullptr)
        return {};

    for (std::size_t code = 0; code < hvd::numKeyCodes; ++code)
        for (const auto& action : mapping->onPress[code])
            if (action.type == type)
                return juce::String::fromUTF8 (hvd::keyLabel (static_cast<hvd::KeyCode> (code)).c_str());

    return {};
}

bool perform (Action action, Session& session)
{
    switch (action)
    {
        case Action::playPause:
            if (transport::hasTrack (session))
            {
                transport::togglePlay (session);
                return true;
            }

            // 곡 없는 악보를 드럼만 치는 중이면 멈춘다 (다시 켜는 것은 악보 화면의 Enter나 [자동연주]).
            if (session.isScoreAutoplaying())
            {
                session.stopScore();
                return true;
            }

            return false;

        case Action::toStart:
            if (! transport::hasTrack (session))
                return false;

            transport::rewind (session);
            return true;

        case Action::soundOff:
            session.allSoundOff();
            return true;
    }

    return false;
}

std::vector<Row> rows (const hvd::Mapping* mapping)
{
    std::vector<Row> list;
    auto off = false;

    const auto everywhere = ko ("어디서나");
    const auto play = keysText (Action::playPause, mapping, off);
    list.push_back ({ everywhere, play, ko ("반주 재생 · 멈춤"), play.isEmpty() });
    const auto start = keysText (Action::toStart, mapping, off);
    list.push_back ({ everywhere, start, ko ("처음으로 (구간 반복 중이면 구간 시작)"), start.isEmpty() });
    const auto escape = keysText (Action::soundOff, mapping, off);
    list.push_back ({ everywhere, escape.isNotEmpty() ? escape : juce::String ("Esc"), ko ("소리 끄기 (화면에 풀 것이 없을 때)"), escape.isEmpty() });

    // 키 배열이 정한 키 (키 배열 화면에서 바꾼다)
    const auto keymap = ko ("키 배열");
    const auto tap = keymapKeyOf (mapping, hvd::KeyAction::Type::tapTempo);
    const auto metronome = keymapKeyOf (mapping, hvd::KeyAction::Type::metronome);
    list.push_back ({ keymap, tap.isNotEmpty() ? tap : ko ("없음"), ko ("탭 템포"), tap.isEmpty() });
    list.push_back ({ keymap, metronome.isNotEmpty() ? metronome : ko ("없음"), ko ("메트로놈 켜고 끄기"), metronome.isEmpty() });

    // 악보 화면 (악보 줄이 보이면 연주 화면도 방향키와 PageUp · PageDown)
    const auto score = ko ("악보");
    list.push_back ({ score, "Enter", ko ("자동연주 시작 · 멈춤"), anyUsed (mapping, { 0x1c, 0x11c }) });
    list.push_back ({ score, ko ("← →"), ko ("한 마디 앞 · 뒤 (연주 화면의 악보 줄도)"), false });
    list.push_back ({ score, ko ("PageUp · PageDown"), ko ("구간 앞 · 뒤 (연주 화면의 악보 줄도)"), false });
    list.push_back ({ score, "Esc", ko ("고른 마디 풀기, 다시 누르면 편집 완료"), false });
    list.push_back ({ score, ko ("Ctrl+Z · Ctrl+Y"), ko ("편집: 되돌리기 · 다시"), false });
    list.push_back ({ score, ko ("Ctrl+C · Ctrl+V"), ko ("편집: 마디 복사 · 붙이기"), false });
    list.push_back ({ score, "Delete", ko ("편집: 고른 마디 비우기"), false });

    return list;
}

} // namespace shortcuts
