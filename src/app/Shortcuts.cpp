#include "Shortcuts.h"

#include "Session.h"
#include "Text.h"
#include "TrackControls.h"

namespace shortcuts
{

namespace
{

/** 단축키 하나: 그 키를 누르면 드럼 쪽(입력 스레드)이 보는 물리 키들(codes). 이 가운데 하나라도 키 배열에 있으면 쓰지 않는다.
    near는 그 곁의 키들: 여기에 드럼을 치는 키가 있으면 빗나가 누르기 쉬우므로 쓰지 않는다 (F키의 같은 넷 묶음). */
struct KeyDef
{
    Action action;
    juce::String name;
    int keyCode = 0;
    bool ctrl = false;
    std::vector<hvd::KeyCode> codes;
    std::vector<hvd::KeyCode> near;
};

constexpr hvd::KeyCode spaceCode = 0x39, leftControl = 0x1d, rightControl = 0x11d;
constexpr hvd::KeyCode f1Code = 0x3b, f2Code = 0x3c, f3Code = 0x3d, f4Code = 0x3e;
constexpr hvd::KeyCode homeCode = 0x147, escapeCode = 0x01, mediaPlayCode = 0x122;

/** 키의 차례는 툴팁에 먼저 적을 차례다. F3은 왼손이 닿고 F1(탭 템포) · F2(메트로놈)와 한 묶음이다.
    F4는 쓰지 않는다: 크래시를 F5에 두는 키 배열에서 바로 옆이라 빗나가면 곡이 튄다.
    Ctrl+Space는 Space가 드럼 키인 키 배열(기본 배열 포함)에서는 꺼진다. 미디어 재생 키(E0 22)를 키 배열에 적었으면 그것도 넘긴다. */
const std::vector<KeyDef>& keyDefs()
{
    static const std::vector<KeyDef> defs {
        { Action::playPause, "F3", juce::KeyPress::F3Key, false, { f3Code }, { f1Code, f2Code, f4Code } },
        { Action::playPause, "Ctrl+Space", juce::KeyPress::spaceKey, true, { spaceCode, leftControl, rightControl }, {} },
        { Action::playPause, ko ("미디어 재생 키"), juce::KeyPress::playKey, false, { mediaPlayCode }, {} },
        { Action::toStart, "Home", juce::KeyPress::homeKey, false, { homeCode, 0x47 }, {} },    // 숫자판 7(NumLock 끔)도 Home으로 온다
        { Action::soundOff, "Esc", juce::KeyPress::escapeKey, false, { escapeCode }, {} },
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

/** 연주하는 동안 치는 키인지 (탭 템포 · 메트로놈 키는 아니다). */
bool playedByKeymap (const hvd::Mapping* mapping, hvd::KeyCode code)
{
    if (mapping == nullptr || code >= hvd::numKeyCodes)
        return false;

    const auto& actions = mapping->onPress[code];
    const auto played = std::any_of (actions.begin(), actions.end(), [] (const hvd::KeyAction& action)
    {
        return action.type != hvd::KeyAction::Type::tapTempo && action.type != hvd::KeyAction::Type::metronome;
    });

    return played || std::any_of (mapping->pedals.begin(), mapping->pedals.end(), [code] (const hvd::Pedal& pedal) { return pedal.key == code; });
}

bool anyUsed (const hvd::Mapping* mapping, const std::vector<hvd::KeyCode>& codes)
{
    return std::any_of (codes.begin(), codes.end(), [mapping] (hvd::KeyCode code) { return usedByKeymap (mapping, code); });
}

/** 꺼진 까닭. 켜져 있으면 빈 글. */
juce::String whyOff (const KeyDef& def, const hvd::Mapping* mapping)
{
    if (anyUsed (mapping, def.codes))
        return ko ("드럼 키");

    if (std::any_of (def.near.begin(), def.near.end(), [mapping] (hvd::KeyCode code) { return playedByKeymap (mapping, code); }))
        return ko ("드럼 키와 한 묶음");

    return {};
}

bool isFree (const KeyDef& def, const hvd::Mapping* mapping)
{
    return whyOff (def, mapping).isEmpty();
}

bool matches (const KeyDef& def, const juce::KeyPress& key)
{
    const auto mods = key.getModifiers();

    if (mods.isAltDown() || mods.isShiftDown() || mods.isCtrlDown() != def.ctrl)
        return false;

    return key.getKeyCode() == def.keyCode;
}

const char* whatOf (Action action)
{
    switch (action)
    {
        case Action::playPause:  return "반주 재생 · 멈춤";
        case Action::toStart:    return "처음으로 (구간 반복 중이면 구간 시작)";
        case Action::soundOff:   return "소리 끄기 (편집 중이면 먼저 편집 완료)";
    }

    return "";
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
        { juce::KeyPress::returnKey, 0x1c, 0x11c },   { juce::KeyPress::escapeKey, escapeCode, escapeCode },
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
            if (session.isScoreAutoplaying() || session.isScoreRecording() || session.isTakePlaying())
            {
                // 자동연주 · 받아 적기 · MIDI 기록 다시 듣기는 음표와 박을 미리 넘겨 두고 다시 넘기지 않는다. allSoundOff는 그 예약까지 지우므로
                // 여기서는 패드마다 울리는 소리를 멈추고 이어 치기만 멈춘다.
                std::vector<std::uint16_t> pads;

                if (const auto* kit = session.getKit())
                    for (std::size_t pad = 0; pad < kit->pads.size(); ++pad)
                        pads.push_back (static_cast<std::uint16_t> (pad));

                session.chokePads (pads);

                hvd::EngineCommand runners;
                runners.type = hvd::EngineCommand::Type::allRunnersStop;
                session.getEngine().postFromControl (runners);
                return true;
            }

            session.allSoundOff();
            return true;
    }

    return false;
}

std::vector<Row> rows (const hvd::Mapping* mapping)
{
    std::vector<Row> list;

    // 키마다 한 줄. 꺼진 키도 까닭과 함께 보인다.
    // 키 배열 화면에서 [누른 키 따라가기]를 켠 동안은 모두 쉰다 (MainComponent::keyPressed): 묶음 제목 뒤에 적는다.
    const auto everywhere = ko ("어디서나");
    const auto whileWatching = ko ("키 배열 화면에서 누른 키를 따라가는 동안은 꺼짐");

    for (const auto& def : keyDefs())
    {
        const auto why = whyOff (def, mapping);
        list.push_back ({ everywhere, def.name, ko (whatOf (def.action)), why.isNotEmpty(), why, whileWatching });
    }

    // 키 배열이 정한 키 (키 배열 화면에서 바꾼다)
    const auto keymap = ko ("키 배열");
    const auto tap = keymapKeyOf (mapping, hvd::KeyAction::Type::tapTempo);
    const auto metronome = keymapKeyOf (mapping, hvd::KeyAction::Type::metronome);
    list.push_back ({ keymap, tap.isNotEmpty() ? tap : ko ("없음"), ko ("탭 템포"), tap.isEmpty(), tap.isEmpty() ? ko ("키 배열에 없음") : juce::String() });
    list.push_back ({ keymap, metronome.isNotEmpty() ? metronome : ko ("없음"), ko ("메트로놈 켜고 끄기"), metronome.isEmpty(),
                      metronome.isEmpty() ? ko ("키 배열에 없음") : juce::String() });

    // 악보 화면 (악보 줄이 보이면 연주 화면의 보면대도 Enter · 방향키 · PageUp · PageDown). 드럼 키이면 화면에 넘기지 않는다 (isDrumKey).
    // 줄마다 설정 창 한 줄에 "꺼짐 (드럼 키)"까지 들어가게 짧게 쓴다 (자체 검사가 본다).
    const auto scoreRow = [&] (const juce::String& section, const juce::String& keys, const juce::String& what, std::vector<hvd::KeyCode> codes)
    {
        const auto off = anyUsed (mapping, codes);
        list.push_back ({ section, keys, what, off, off ? ko ("드럼 키") : juce::String() });
    };

    const auto score = ko ("악보 · 연주 화면의 보면대");
    scoreRow (score, "Enter", ko ("자동연주 시작 · 멈춤"), { 0x1c, 0x11c });
    scoreRow (score, ko ("← →"), ko ("한 마디 앞 · 뒤"), { 0x14b, 0x4b, 0x14d, 0x4d });
    scoreRow (score, ko ("PageUp · PageDown"), ko ("구간 앞 · 뒤"), { 0x149, 0x49, 0x151, 0x51 });

    const auto editing = ko ("악보 편집");
    scoreRow (editing, "Esc", ko ("마디 풀기 → 편집 완료"), { escapeCode });
    // Ctrl+Z 등은 Ctrl이 드럼 키여도 편집 중에는 받는다 (ScorePage::usesControlShortcuts). 킷 · 키 배열 화면은 끈다.
    scoreRow (editing, ko ("Ctrl+Z · Ctrl+Y"), ko ("되돌리기 · 다시"), {});
    scoreRow (editing, ko ("Ctrl+C · Ctrl+V"), ko ("마디 복사 · 붙이기"), {});
    scoreRow (editing, "Delete", ko ("고른 마디 비우기"), { 0x153, 0x53 });

    return list;
}

} // namespace shortcuts
