// 자체 검사의 한 부분: 작은 킷과 키 배열을 임시 폴더에 만들어 킷·키 배열·믹서 화면을 열고,
// 화면에서 고친 것이 맞는 줄과 맞는 항목에 들어가는지, 화면끼리 값이 어긋나지 않는지 본다.

#include "SelfTestChecks.h"

#include "DocumentBar.h"
#include "Documents.h"
#include "KeyboardView.h"
#include "KeysPage.h"
#include "KitArt.h"
#include "KitPage.h"
#include "KitView.h"
#include "MainComponent.h"
#include "MixerPage.h"

namespace
{

/** id가 같은 부품을 자식의 자식까지 찾는다. 없으면 nullptr. */
template <typename Type>
Type* findById (juce::Component& parent, const juce::String& id)
{
    for (auto* child : parent.getChildren())
    {
        if (child->getComponentID() == id)
            if (auto* found = dynamic_cast<Type*> (child))
                return found;

        if (auto* found = findById<Type> (*child, id))
            return found;
    }

    return nullptr;
}

/** 그 종류의 첫 부품을 자식의 자식까지 찾는다. 없으면 nullptr. */
template <typename Type>
Type* findFirst (juce::Component& parent)
{
    for (auto* child : parent.getChildren())
    {
        if (auto* found = dynamic_cast<Type*> (child))
            return found;

        if (auto* found = findFirst<Type> (*child))
            return found;
    }

    return nullptr;
}

bool writeTone (const juce::File& file)
{
    constexpr double sampleRate = 48000.0;
    constexpr int frames = 4800;
    juce::AudioBuffer<float> buffer (1, frames);

    for (int i = 0; i < frames; ++i)
        buffer.setSample (0, i, 0.5f * static_cast<float> (std::sin (6.283185307179586 * 220.0 * i / sampleRate)));

    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

    if (stream == nullptr)
        return false;

    juce::WavAudioFormat wav;
    const auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                                                     .withNumChannels (1)
                                                                                     .withBitsPerSample (16));

    return writer != nullptr && writer->writeFromAudioSampleBuffer (buffer, 0, frames);
}

} // namespace

bool checkEditPages (const juce::File& temp, juce::String& report)
{
    report << "\n[edit pages]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("edit-pages");
    const auto kitFolder = root.getChildFile ("kits").getChildFile ("small");
    const auto otherFolder = root.getChildFile ("kits").getChildFile ("other");
    const auto keymapFile = root.getChildFile ("keymaps").getChildFile ("test.json");

    // 스네어는 모아 둔 소리 셋 가운데 아무것도 고르지 않은 상태(직접 고른 샘플)다. 이펙트의 저음은 믹서 슬라이더보다 넓은 값이다.
    const juce::String kitText (R"json({
      "name": "Small (test kit)",
      "fx": { "eqLow": 15, "reverb": 0.3 },
      "pads": [
        { "id": "kick", "name": "Kick", "samples": ["samples/tone.wav"] },
        { "id": "snare", "name": "Snare", "samples": ["samples/tone.wav"],
          "sounds": [
            { "id": "a", "name": "A", "layers": [ { "upTo": 1.0, "samples": ["samples/tone.wav"] } ] },
            { "id": "b", "name": "B", "layers": [ { "upTo": 1.0, "samples": ["samples/tone.wav"] } ] },
            { "id": "c", "name": "C", "layers": [ { "upTo": 1.0, "samples": ["samples/tone.wav"] } ] } ] },
        { "id": "crash1", "name": "Crash", "samples": ["samples/tone.wav"] },
        { "id": "hihat_closed", "name": "Closed", "samples": ["samples/tone.wav"] },
        { "id": "hihat_open", "name": "Open", "samples": ["samples/tone.wav"] },
        { "id": "hihat_pedal", "name": "Pedal", "samples": ["samples/tone.wav"] }
      ]
    })json");

    const juce::String otherKitText (R"json({ "name": "Other kit", "pads": [ { "id": "kick", "name": "Kick", "samples": ["samples/tone.wav"] } ] })json");

    const juce::String keymapText (R"json({
      "name": "test",
      "tempo": 120,
      "bindings": [
        {"key": "KeyD", "pad": "snare", "velocity": 1.0},
        {"key": "KeyE", "pad": "crash1", "velocity": 0.6, "stroke": "repeat", "intervalMs": 60},
        {"key": "F11", "pad": "snare", "stroke": "pattern", "steps": "X-x-|o.o.", "division": 4},
        {"key": "F12", "pad": "kick", "stroke": "pattern", "steps": "X...", "division": 4},
        {"key": "Tab", "action": "pedal", "swap": {"hihat_closed": "hihat_open", "crash1": "snare"}, "releasePad": "hihat_pedal"}
      ]
    })json");

    kitFolder.getChildFile ("samples").createDirectory();
    otherFolder.getChildFile ("samples").createDirectory();
    keymapFile.getParentDirectory().createDirectory();
    expect (writeTone (kitFolder.getChildFile ("samples").getChildFile ("tone.wav"))
                && writeTone (otherFolder.getChildFile ("samples").getChildFile ("tone.wav"))
                && writeTone (root.getChildFile ("dropped.wav"))
                && kitFolder.getChildFile ("kit.json").replaceWithText (kitText)
                && otherFolder.getChildFile ("kit.json").replaceWithText (otherKitText)
                && keymapFile.replaceWithText (keymapText),
            "a small kit, another kit and a keymap are written");

    MainComponent::Options options;
    options.dataRoot = root;
    options.keymapFile = keymapFile;
    options.rememberSettings = false;
    options.startKeyboard = false;
    options.backingsFolder = root.getChildFile ("backings");
    options.backupsFolder = root.getChildFile ("backups");

    MainComponent main (options);
    auto& session = main.getSession();
    session.selectKit ("small");
    session.sendSynchronousChangeMessage();    // 화면들이 새 킷과 키 배열을 읽게 한다 (평소에는 다음 메시지 때)

    const auto keysIndex = MainComponent::pageIndexFromName ("keys");
    const auto kitIndex = MainComponent::pageIndexFromName ("kit");
    const auto mixerIndex = MainComponent::pageIndexFromName ("mixer");
    [[maybe_unused]] auto& keysPage = main.getPage (keysIndex);
    [[maybe_unused]] auto& kitPage = main.getPage (kitIndex);
    [[maybe_unused]] auto& mixerPage = main.getPage (mixerIndex);

    [[maybe_unused]] const auto key = [] (const char* name) { return *hvd::keyFromName (name); };

    // 키 배열 문서에서 그 키의 줄들
    [[maybe_unused]] const auto linesOf = [&session] (const juce::String& keyName)
    {
        juce::Array<juce::var> lines;
        const auto& keymap = session.getKeymapDocument();

        for (int i = 0; i < keymap.getNumBindings(); ++i)
            if (keymap.getBinding (i)["key"].toString() == keyName)
                lines.add (keymap.getBinding (i));

        return lines;
    };

    [[maybe_unused]] const auto stepsOf = [&linesOf] (const juce::String& keyName) { return linesOf (keyName)[0]["steps"].toString(); };

    expect (session.getKit() != nullptr && session.getKitFolderName() == "small" && session.getMapping() != nullptr,
            "the small kit and the keymap are in use");

    // 글자 칸에 적는 동안(연주가 멈춘 동안)과 키 지정으로 잡힌 키는 키 화면의 "누른 키 따라가기"가 따라가지 않는다.
    {
        const auto pressesBefore = session.getKeyPressCount();
        session.setPlayingSuspended (true);
        session.handleKey (key ("KeyX"), true);
        session.handleKey (key ("KeyX"), false);
        session.setPlayingSuspended (false);
        expect (session.getKeyPressCount() == pressesBefore && session.getLastKey() != key ("KeyX"),
                "a key typed into a text box is not followed on the keys page");

        session.armKeyCapture ([] (hvd::KeyCode) {});
        session.handleKey (key ("Escape"), true);
        session.handleKey (key ("Escape"), false);
        session.poll();
        expect (session.getKeyPressCount() == pressesBefore && session.getLastKey() != key ("Escape"),
                "a key caught for key assignment is not followed either");
    }

    main.showPage (keysIndex);
    auto* keyboard = findFirst<KeyboardView> (keysPage);
    auto* stepsEditor = findFirst<juce::TextEditor> (keysPage);
    expect (keyboard != nullptr && keyboard->onKeyClicked != nullptr && stepsEditor != nullptr, "the keys page has its keyboard and pattern box");

    if (keyboard != nullptr && keyboard->onKeyClicked != nullptr && stepsEditor != nullptr)
    {
        // 패턴 칸: 쉼(-)과 마디선(|)을 지우지 않고, 엔터 없이 다른 키를 골라도 적던 것이 그 줄에 들어간다.
        keyboard->onKeyClicked (key ("F11"));
        expect (stepsEditor->isVisible() && stepsEditor->getText() == "X-x-|o.o.", "the pattern box shows the steps as written");

        if (stepsEditor->onFocusLost != nullptr)
            stepsEditor->onFocusLost();

        expect (stepsOf ("F11") == "X-x-|o.o.", "leaving the pattern box keeps its rests and bar lines");

        stepsEditor->setText ("XxXx", false);
        keyboard->onKeyClicked (key ("F12"));

        if (stepsEditor->onFocusLost != nullptr)
            stepsEditor->onFocusLost();    // 포커스를 잃었다는 알림은 키를 바꾼 뒤에 온다

        expect (stepsOf ("F11") == "XxXx", "a pattern typed without Enter is kept when another key is picked");
        expect (stepsOf ("F12") == "X...", "and it is not written to the newly picked key");

        // 박이 아니라 밀리초로 적힌 반복 간격은 그 값대로 보인다.
        keyboard->onKeyClicked (key ("KeyE"));
        auto shownMs = false;

        for (auto* child : keysPage.getChildren())
            if (auto* combo = dynamic_cast<juce::ComboBox*> (child); combo != nullptr && combo->isVisible() && combo->getText() == "60ms")
                shownMs = true;

        expect (shownMs, "a repeat of 60ms shows as 60ms, not as a note value");

        // 페달 줄에서 칸 하나만 바꾸면 그 항목만 바뀌고, 화면에 안 보이는 둘째 쌍과 다른 항목은 그대로다.
        keyboard->onKeyClicked (key ("Tab"));

        if (auto* splash = findById<juce::ComboBox> (keysPage, "splashPad"))
        {
            splash->setSelectedItemIndex (2, juce::sendNotificationSync);    // 없음, Kick, Snare
            const auto line = linesOf ("Tab")[0];
            expect (line["splash"] == "snare" && line["swap"]["hihat_closed"] == "hihat_open" && line["swap"]["crash1"] == "snare"
                        && line["releasePad"] == "hihat_pedal" && ! line.hasProperty ("releasedSwap"),
                    "changing one pedal field keeps the others, a second swap pair too");
        }
        else
        {
            expect (false, "the pedal splash box is found");
        }

        // 첫 쌍을 바꾸거나 빼도 둘째 쌍은 남고, 쌍이 하나도 없으면 빈 {} 대신 항목을 지운다.
        auto& keymap = session.getKeymapDocument();
        auto tab = -1;

        for (int i = 0; i < keymap.getNumBindings(); ++i)
            if (keymap.getBinding (i)["key"] == "Tab")
                tab = i;

        keymap.setBindingSwapPair (tab, "swap", "hihat_closed", "hihat_pedal");
        const auto changed = keymap.getBinding (tab)["swap"];
        keymap.setBindingSwapPair (tab, "swap", {}, "snare");
        const auto dropped = keymap.getBinding (tab)["swap"];
        keymap.setBindingSwapPair (tab, "releasedSwap", {}, {});

        const auto pairs = [] (const juce::var& swap) { return swap.getDynamicObject() != nullptr ? swap.getDynamicObject()->getProperties().size() : -1; };
        expect (changed["hihat_closed"] == "hihat_pedal" && changed["crash1"] == "snare" && pairs (changed) == 2
                    && pairs (dropped) == 1 && dropped["crash1"] == "snare"
                    && ! keymap.getBinding (tab).hasProperty ("releasedSwap"),
                "a swap pair is changed alone and an empty swap is not written");

        // 빠른 지정: 패드 하나를 치는 키에 지정하면 동작을 더하지 않고 패드를 바꾼다.
        auto* quickPad = findById<juce::ComboBox> (keysPage, "quickPad");
        auto* quickButton = findById<juce::Button> (keysPage, "quickAssign");

        if (quickPad != nullptr && quickButton != nullptr && quickButton->onClick != nullptr)
        {
            quickPad->setSelectedItemIndex (0, juce::dontSendNotification);    // Kick
            quickButton->onClick();
            session.handleKey (key ("KeyD"), true);
            session.handleKey (key ("KeyD"), false);
            session.poll();

            const auto lines = linesOf ("KeyD");
            expect (lines.size() == 1 && lines[0]["pad"] == "kick" && ! lines[0].hasProperty ("pads"), "quick assign on a key with one pad changes that pad");
        }
        else
        {
            expect (false, "the quick assign controls are found");
        }
    }

    // 한 화면에서 바꾼 패드 음량이 다른 화면에도 보인다 (킷 화면 ↔ 믹서).
    {
        main.showPage (mixerIndex);
        session.setPadValue (1, "volume", 2.0);    // 킷 화면에서 스네어 음량을 바꾼 것과 같다
        main.showPage (kitIndex);
        main.showPage (mixerIndex);
        auto* fader = findById<juce::Slider> (mixerPage, "volume:snare");
        expect (fader != nullptr && std::abs (fader->getValue() - 2.0) < 1.0e-6, "the mixer shows a volume changed on the kit page");

        main.showPage (kitIndex);
        session.setPadValue (0, "volume", 0.5);    // 믹서에서 킥 음량을 바꾼 것과 같다 (킷 화면은 킥을 고른 채)
        main.showPage (mixerIndex);
        main.showPage (kitIndex);
        auto* volume = findById<juce::Slider> (kitPage, "volume");
        expect (volume != nullptr && std::abs (volume->getValue() - 0.5) < 1.0e-6, "the kit page shows a volume changed in the mixer");
    }

    // 믹서의 EQ 슬라이더는 킷 파일이 받는 범위를 다 보이고, 다른 이펙트를 움직여도 손으로 적은 값을 깎지 않는다.
    {
        main.showPage (mixerIndex);
        auto* eqLow = findById<juce::Slider> (mixerPage, "eqLow");
        auto* reverb = findById<juce::Slider> (mixerPage, "reverbLevel");
        expect (eqLow != nullptr && std::abs (eqLow->getValue() - 15.0) < 1.0e-6, "the mixer shows an EQ value of 15dB as written");

        if (reverb != nullptr)
            reverb->setValue (0.4, juce::sendNotificationSync);

        expect (std::abs (session.getKitDocument().getFx().eqLowDb - 15.0f) < 1.0e-4f, "moving the reverb keeps the EQ value");
    }

    // 믹서에서 잠깐 끈 이펙트는 믹서를 떠나면 되살아난다. 뮤트·솔로는 남지만 상태 줄에 보인다.
    {
        main.showPage (mixerIndex);

        if (auto* fxToggle = findById<juce::Button> (mixerPage, "fxToggle"))
            fxToggle->setToggleState (false, juce::sendNotificationSync);

        const auto bypassed = session.getFx() == hvd::FxSettings {};
        main.showPage (0);
        expect (bypassed && session.getFx() == session.getKitDocument().getFx() && ! (session.getFx() == hvd::FxSettings {}),
                "effects turned off for a moment come back when leaving the mixer");

        session.setPadSolo (0, true);
        main.refreshStatus();
        auto soloShown = false;

        for (auto* child : main.getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child); label != nullptr && label->getText().contains (ko ("솔로")))
                soloShown = true;

        expect (soloShown, "a solo left on in the mixer shows in the status line");

        // 킷 화면에서 고른 패드(킥이 아닌 패드)가 솔로 때문에 조용하면 들어 보기 옆에 알린다.
        main.showPage (kitIndex);

        if (auto* list = findFirst<juce::ListBox> (kitPage))
            list->selectRow (1);

        auto noteShown = false;

        for (auto* child : kitPage.getChildren())
            if (auto* label = dynamic_cast<juce::Label*> (child); label != nullptr && label->getText() == ko ("다른 패드 솔로"))
                noteShown = true;

        expect (noteShown, "the kit page tells that the pad is silent because of a solo");
        session.setPadSolo (0, false);
    }

    // 직접 고른 샘플에서 [<]를 누르면 모아 둔 소리의 마지막으로 간다.
    {
        main.showPage (kitIndex);
        auto* list = findFirst<juce::ListBox> (kitPage);
        auto* previous = findById<juce::Button> (kitPage, "previousSound");

        if (list != nullptr && previous != nullptr && previous->onClick != nullptr)
        {
            list->selectRow (1);    // 스네어
            expect (session.getKitDocument().getPadSoundIndex ("snare") == -1, "the snare plays samples picked by hand");
            previous->onClick();
            expect (session.getKitDocument().getPadSoundIndex ("snare") == 2, "[<] from samples picked by hand goes to the last sound");

            // 넘겨 본 뒤 [처음 소리로]는 넘기기 전 소리(여기서는 직접 고른 샘플)로 돌아간다. 음량 등 다른 값은 그대로다.
            session.sendSynchronousChangeMessage();
            auto* kit = dynamic_cast<KitPage*> (&kitPage);
            const auto volumeBefore = session.getKitDocument().getPadNumber ("snare", "volume", 1.0);

            if (kit != nullptr)
            {
                kit->browseNextSound();
                session.sendSynchronousChangeMessage();
                const auto shown = kit->canGoBackToFirstSound();
                kit->goBackToFirstSound();
                session.sendSynchronousChangeMessage();
                expect (shown && session.getKitDocument().getPadSoundIndex ("snare") == -1
                            && session.getKitDocument().countSamples ("snare") > 0
                            && std::abs (session.getKitDocument().getPadNumber ("snare", "volume", 1.0) - volumeBefore) < 1.0e-9
                            && ! kit->canGoBackToFirstSound(),
                        "[first sound] goes back to the sound before browsing and keeps the other values");
            }
            else
            {
                expect (false, "the kit page is found");
            }
        }
        else
        {
            expect (false, "the pad list and the sound buttons are found");
        }
    }

    // 화면 안 되돌리기 · 다시 (킷): 고친 것을 한 단계씩 되돌리고 다시 한다. 백업 되살리기와는 따로다.
    {
        main.showPage (kitIndex);
        auto* bar = findFirst<DocumentBar> (kitPage);

        if (bar != nullptr)
        {
            bar->checkFile();
            const auto before = session.getKitDocument().getPadNumber ("kick", "pitch", 0.0);
            session.setPadValue (0, "pitch", before + 3.0);
            session.markKitEdited();    // 마우스를 놓기 전처럼 아직 저장하지 않은 편집

            const auto undone = bar->undo();    // 미뤄 둔 편집을 저장한 뒤 그 앞으로
            session.sendSynchronousChangeMessage();
            const auto afterUndo = session.getKitDocument().getPadNumber ("kick", "pitch", 0.0);
            const auto redone = bar->redo();
            session.sendSynchronousChangeMessage();
            const auto afterRedo = session.getKitDocument().getPadNumber ("kick", "pitch", 0.0);

            expect (undone && std::abs (afterUndo - before) < 1.0e-9 && redone && std::abs (afterRedo - (before + 3.0)) < 1.0e-9,
                    "undo and redo on the kit page step a kit edit back and forth, even one not saved yet");

            session.setPadValue (0, "pitch", before);
            session.saveKit (true);
        }
        else
        {
            expect (false, "the kit page has its document bar");
        }

        // Ctrl을 누른 채 친 키는 킷 화면에서 단축키다 (Ctrl+Z의 Z가 드럼을 치지 않게).
        main.showPage (keysIndex);
        main.showPage (kitIndex);
        const auto pressesBefore = session.getKeyPressCount();
        session.handleKey (key ("ControlLeft"), true);
        session.handleKey (key ("KeyZ"), true);
        session.handleKey (key ("KeyZ"), false);
        session.handleKey (key ("ControlLeft"), false);
        const auto zPlayed = session.getKeyPressCount() > pressesBefore + 1;
        main.showPage (mixerIndex);
        session.handleKey (key ("ControlLeft"), true);
        session.handleKey (key ("KeyZ"), true);
        session.handleKey (key ("KeyZ"), false);
        session.handleKey (key ("ControlLeft"), false);
        expect (! zPlayed && session.getKeyPressCount() >= pressesBefore + 2, "Ctrl+Z on the kit page is a shortcut, on other pages the keys still play");

        // 키 배열이 Ctrl을 연주 키로 쓰면(심벌 멈춤) 킷·키 배열 화면에서도 Ctrl을 누른 채 친 키는 연주이고, Ctrl+Z는 되돌리지 않는다.
        // 사용자의 키 배열이 그렇다: 왼쪽 Ctrl이 멈춤, Z가 킥.
        const auto line = session.getKeymapDocument().addBinding (juce::JSON::parse (R"({"key": "ControlLeft", "action": "choke", "pads": ["crash1"]})"));
        session.saveKeymap();
        session.sendSynchronousChangeMessage();
        main.showPage (kitIndex);

        if (bar != nullptr)
        {
            const auto pitch = session.getKitDocument().getPadNumber ("kick", "pitch", 0.0);
            session.setPadValue (0, "pitch", pitch + 2.0);
            session.saveKit (true);
            bar->checkFile();
            const auto pressed = session.getKeyPressCount();
            session.handleKey (key ("ControlLeft"), true);
            session.handleKey (key ("KeyZ"), true);
            session.handleKey (key ("KeyZ"), false);
            session.handleKey (key ("ControlLeft"), false);
            const auto bothPlayed = session.getKeyPressCount() == pressed + 2;

            if (auto* kit = dynamic_cast<KitPage*> (&kitPage))
                kit->shortcutPressed (juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0));

            session.sendSynchronousChangeMessage();
            expect (session.playsControlKeys() && bothPlayed && bar->canUndo()
                        && std::abs (session.getKitDocument().getPadNumber ("kick", "pitch", 0.0) - (pitch + 2.0)) < 1.0e-9,
                    "with Ctrl as a playing key, Ctrl+Z on the kit page plays both keys and does not undo");

            session.setPadValue (0, "pitch", pitch);
            session.saveKit (true);
        }

        session.getKeymapDocument().removeBinding (line);
        session.saveKeymap();
        session.sendSynchronousChangeMessage();
        expect (! session.playsControlKeys(), "the Ctrl line is gone again");
    }

    // 킷 화면 샘플 카드: 파일 목록을 펼치면 가장 작은 창에서도 [샘플 바꾸기] · [샘플 더하기]와 목록이 보인다.
    {
        const auto size = main.getBounds();
        main.setSize (1000, 680);
        main.showPage (kitIndex);
        auto* kit = dynamic_cast<KitPage*> (&kitPage);

        if (auto* list = findFirst<juce::ListBox> (kitPage))
            list->selectRow (1);    // 스네어 (샘플이 있다)

        if (kit != nullptr)
        {
            kit->showSampleFiles (true);
            auto* replace = findById<juce::Button> (kitPage, "replaceSamples");
            auto* append = findById<juce::Button> (kitPage, "appendSamples");
            auto* files = findById<juce::Viewport> (kitPage, "sampleFiles");
            const auto shownInPage = [&kitPage] (juce::Component* component)
            {
                return component != nullptr && component->isVisible() && component->getHeight() > 0
                    && kitPage.getLocalBounds().contains (kitPage.getLocalArea (component->getParentComponent(), component->getBounds()));
            };

            expect (shownInPage (replace) && shownInPage (append) && shownInPage (files),
                    "with the sample files shown, the replace and add buttons and the list fit the smallest window");

            kit->showSampleFiles (false);
            expect (replace != nullptr && ! replace->isVisible() && files != nullptr && ! files->isVisible(), "folding the sample files hides them again");
        }
        else
        {
            expect (false, "the kit page is found");
        }

        main.setBounds (size);
    }

    // 문서가 하나도 없으면(악보 화면) 목록은 "악보 없음"이고 [복제] · [백업]은 꺼진다. 고른 것이 있으면 켜진다.
    {
        juce::StringArray names;
        DocumentBar::Source source;
        source.noun = ko ("악보");
        source.names = [&names] { return names; };
        source.current = [&names] { return names.isEmpty() ? juce::String() : names[0]; };
        DocumentBar bar (source);
        bar.setSize (600, 40);
        bar.refresh();

        const auto emptyOk = bar.getEmptyText() == ko ("악보 없음") && ! bar.isCopyOn() && ! bar.isBackupOn();
        names.add ("one");
        bar.refresh();
        expect (emptyOk && bar.isCopyOn() && bar.isBackupOn(),
                "with no document the list reads \"none\" and copy and backup are off, and on again once one is chosen");
    }

    // 화면 안 되돌리기 (키 배열): 동작을 지운 것을 되돌린다.
    {
        main.showPage (keysIndex);
        auto* bar = findFirst<DocumentBar> (keysPage);

        if (bar != nullptr)
        {
            bar->checkFile();
            const auto linesBefore = session.getKeymapDocument().getNumBindings();
            session.getKeymapDocument().removeBinding (0);
            session.markKeymapEdited();
            const auto undone = bar->undo();
            session.sendSynchronousChangeMessage();
            expect (undone && session.getKeymapDocument().getNumBindings() == linesBefore, "undo on the keys page brings back a removed key action");

            // [누른 키 따라가기]를 켠 동안에도 Ctrl+Z는 키 배열 화면의 되돌리기다 (쉬는 것은 F3 · Home · Esc 같은 앱 단축키뿐).
            if (auto* keys = dynamic_cast<KeysPage*> (&keysPage))
            {
                const auto wasFollowing = keys->getFollowButton().getToggleState();
                keys->getFollowButton().setToggleState (true, juce::dontSendNotification);
                bar->checkFile();
                session.getKeymapDocument().removeBinding (0);
                session.markKeymapEdited();
                const auto watching = keysPage.isWatchingKeys() && ! session.playsControlKeys();
                main.keyPressed (juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0));
                session.sendSynchronousChangeMessage();
                expect (watching && session.getKeymapDocument().getNumBindings() == linesBefore, "Ctrl+Z undoes on the keys page while it follows pressed keys");
                keys->getFollowButton().setToggleState (wasFollowing, juce::dontSendNotification);
            }
            else
            {
                expect (false, "the keys page is found");
            }
        }
        else
        {
            expect (false, "the keys page has its document bar");
        }
    }

    // 믹서: 이펙트 칸을 접으면 이펙트 조절이 숨고 패드 줄이 더 들어간다.
    {
        main.showPage (mixerIndex);

        if (auto* mixer = dynamic_cast<MixerPage*> (&mixerPage))
        {
            const auto wasShown = mixer->areEffectsShown();
            mixer->setEffectsShown (true);
            const auto withEffects = mixer->getNumVisibleStrips();
            auto* eqLow = findById<juce::Slider> (mixerPage, "eqLow");
            const auto eqShown = eqLow != nullptr && eqLow->isVisible();
            mixer->setEffectsShown (false);
            const auto folded = mixer->getNumVisibleStrips();
            expect (eqShown && eqLow != nullptr && ! eqLow->isVisible() && folded >= withEffects,
                    "folding the mixer's effects hides them and leaves at least as many pad strips in view");
            mixer->setEffectsShown (wasShown);
        }
        else
        {
            expect (false, "the mixer page is found");
        }

        // 팬 손잡이 옆의 값 글("C")을 눌러 위로 끌어도 손잡이가 돈다 (작은 손잡이를 잡기 어려워서).
        auto* fader = findById<juce::Slider> (mixerPage, "volume:snare");
        auto* strip = fader != nullptr ? fader->getParentComponent() : nullptr;
        juce::Label* panCaption = nullptr;
        juce::Slider* panKnob = nullptr;

        if (strip != nullptr)
        {
            for (auto* child : strip->getChildren())
            {
                if (auto* label = dynamic_cast<juce::Label*> (child); label != nullptr && panCaption == nullptr)
                    panCaption = label;

                if (auto* slider = dynamic_cast<juce::Slider*> (child); slider != nullptr && slider != fader && panKnob == nullptr)
                    panKnob = slider;
            }
        }

        auto captionTakesClicks = true, unused = true;

        if (panCaption != nullptr)
            panCaption->getInterceptsMouseClicks (captionTakesClicks, unused);

        if (panCaption != nullptr && panKnob != nullptr && ! captionTakesClicks)    // 눌림이 값 글을 지나 줄(strip)로 간다
        {
            const auto at = panCaption->getBounds().getCentre().toFloat();
            const auto now = juce::Time::getCurrentTime();
            const auto event = [&] (juce::Point<float> position, bool dragged)
            {
                return juce::MouseEvent (juce::Desktop::getInstance().getMainMouseSource(), position, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier),
                                         juce::MouseInputSource::defaultPressure, 0.0f, 0.0f, 0.0f, 0.0f, strip, strip, now, at, now, 1, dragged);
            };

            const auto before = panKnob->getValue();
            strip->mouseDown (event (at, false));
            strip->mouseDrag (event (at.translated (0.0f, -40.0f), true));
            strip->mouseUp (event (at.translated (0.0f, -40.0f), true));
            const auto moved = panKnob->getValue() > before + 0.05;
            panKnob->setValue (before, juce::sendNotificationSync);
            expect (moved, "dragging the value beside a mixer knob turns the knob");
        }
        else
        {
            expect (false, "the pan knob and its value are found in a mixer strip");
        }
    }

    // 소리 파일을 패드 목록의 한 줄 위에 놓으면 그 패드에 들어간다.
    {
        main.showPage (kitIndex);

        if (auto* list = findFirst<juce::ListBox> (kitPage))
        {
            list->selectRow (0);    // 킥을 고른 채
            const auto row = list->getRowPosition (2, true);    // 크래시
            const auto at = kitPage.getLocalPoint (list, row.getCentre());
            const juce::StringArray files (root.getChildFile ("dropped.wav").getFullPathName());

            auto* target = dynamic_cast<juce::FileDragAndDropTarget*> (&kitPage);

            if (target != nullptr)
            {
                target->fileDragEnter (files, at.x, at.y);
                target->fileDragMove (files, at.x, at.y);
                target->filesDropped (files, at.x, at.y);
            }

            const auto crashSamples = juce::JSON::toString (session.getKitDocument().findPad ("crash1")["samples"]);
            const auto kickSamples = juce::JSON::toString (session.getKitDocument().findPad ("kick")["samples"]);
            expect (crashSamples.contains ("dropped") && ! kickSamples.contains ("dropped"), "a file dropped on a pad in the list goes to that pad");
        }
    }

    // 킷 목록은 폴더 이름이 아니라 킷의 이름(괄호 앞)을 보이고, 이름을 바꾸면 목록도 바뀐다. 고르기는 그대로 폴더로 한다.
    {
        main.showPage (kitIndex);
        auto* bar = findFirst<DocumentBar> (kitPage);
        auto* combo = bar != nullptr ? findFirst<juce::ComboBox> (*bar) : nullptr;
        expect (combo != nullptr && combo->getText() == "Small", "the kit list shows the kit's name");

        session.getKitDocument().setName ("Renamed");
        session.saveKit (true);
        session.sendSynchronousChangeMessage();
        expect (combo != nullptr && combo->getText() == "Renamed" && session.getKitFolderName() == "small", "a renamed kit shows its new name in the list");

        if (combo != nullptr)
        {
            for (int i = 0; i < combo->getNumItems(); ++i)
                if (combo->getItemText (i) == "Other kit")
                    combo->setSelectedItemIndex (i, juce::sendNotificationSync);
        }

        expect (session.getKitFolderName() == "other", "picking a kit by its name opens its folder");
        session.selectKit ("small");

        // 이름은 맨 위 객체의 "name"만 읽는다. 패드 안의 "name"이 먼저 나와도, 이스케이프가 있어도.
        const auto late = root.getChildFile ("late.json");
        late.replaceWithText (R"json({ "pads": [ { "id": "kick", "name": "inner" } ], "name": "Late \"quoted\" (x)" })json");
        expect (readDocumentName (late) == "Late \"quoted\" (x)", "a document name after other names is read");
    }

    // 킷 화면의 [복제]가 끝나면 킷을 바꾸지 않아도(알림으로 넘어간 갈래) 킷 화면 목록에 새 킷이 있다.
    // 킷을 다시 읽은 것이 아니므로 documentsSerial은 그대로다 (연주 화면이 그림을 다시 만들지 않는다).
    // 다른 화면에 있는 동안 밖에서 더한 킷 폴더도 킷 화면을 열면 목록에 있다.
    {
        report << "\n[kit list after a copy]\n";
        main.showPage (kitIndex);
        auto* bar = findFirst<DocumentBar> (kitPage);
        auto* combo = bar != nullptr ? findFirst<juce::ComboBox> (*bar) : nullptr;
        const auto listed = [combo] (const juce::String& name)
        {
            if (combo != nullptr)
                for (int i = 0; i < combo->getNumItems(); ++i)
                    if (combo->getItemText (i) == name)
                        return true;

            return false;
        };

        const auto kitBefore = session.getKitFolderName();
        const auto serialBefore = session.getDocumentsSerial();
        const auto started = session.startKitCopy ("Listed copy").isEmpty();

        for (int i = 0; i < 500 && session.isCopyingKit(); ++i)
        {
            juce::Thread::sleep (10);
            session.poll();
        }

        session.sendSynchronousChangeMessage();
        const auto notice = session.takeKitCopyNotice();    // 화면의 알림은 띄우지 않는다 (킷도 바꾸지 않은 채)
        expect (started && notice.has_value() && notice->ok && listed ("Listed copy") && session.getKitFolderName() == kitBefore
                    && session.getDocumentsSerial() == serialBefore,
                "after a copy finishes on the kit page, the new kit is in its list without switching or reloading the kit");

        main.showPage (mixerIndex);
        const auto outside = root.getChildFile ("kits").getChildFile ("outside");
        outside.createDirectory();
        outside.getChildFile ("kit.json").replaceWithText (otherKitText.replace ("Other kit", "Outside kit"));
        const auto hiddenStale = ! listed ("Outside kit");
        main.showPage (kitIndex);
        expect (hiddenStale && listed ("Outside kit"), "a kit folder added while the kit page was hidden is listed once it is shown");
    }

    return ok;
}

namespace selftest
{

/** 킷·키 배열과 상관없는 알림(반주 열기, 연주 기록)에는 연주 화면이 드럼 그림을 다시 만들지 않아 흔들리던 심벌이 멈추지 않는다.
    킷이나 키 배열을 다시 읽으면 다시 만든다. */
bool checkPageRebuilds (MainComponent& main, const juce::File& temp, juce::String& report)
{
    report << "\n[page rebuilds]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    auto& session = main.getSession();
    const auto playIndex = MainComponent::pageIndexFromName ("play");
    main.showPage (playIndex);

    KitView* view = nullptr;

    for (auto* child : main.getPage (playIndex).getChildren())
        if (auto* found = dynamic_cast<KitView*> (child))
            view = found;

    expect (view != nullptr && ! view->getItems().empty(), "the play page has a drum picture");

    if (view == nullptr || view->getItems().empty())
        return false;

    session.dispatchPendingMessages();    // 앞에서 쌓인 알림을 먼저 보낸다

    // 심벌 하나를 친 것처럼 흔든다.
    const auto* items = view->getItems().data();
    auto pad = view->getItems().front().pad;

    for (const auto& item : view->getItems())
    {
        if (kitart::isCymbalKind (KitView::kindOf (item.id)))
        {
            pad = item.pad;
            break;
        }
    }

    view->flash (pad, 1.0f);
    view->fade();

    // 킷·키 배열과 상관없는 알림. 화면 타이머가 돌지 않는 사이에 열고 닫으므로 연주 로그에는 남지 않는다.
    const auto serial = session.getDocumentsSerial();
    const auto song = temp.getChildFile ("rebuild-check.wav");
    expect (writeSineWav (song, 1.0, 48000.0) && session.loadTrack (song).isEmpty(), "a track opens");
    session.startTake();
    session.stopTake();
    session.dispatchPendingMessages();
    expect (view->getItems().data() == items && view->fade(), "opening a track or recording a take keeps the drum picture and its swing");

    session.unloadTrack();
    session.dispatchPendingMessages();
    expect (session.getDocumentsSerial() == serial, "those notices do not count as a kit or keymap change");

    // 킷이나 키 배열을 다시 읽으면 다시 만든다 (자리 목록이 새로 생기고 움직임은 멈춘다).
    session.reloadKit();
    session.dispatchPendingMessages();
    expect (session.getDocumentsSerial() != serial && view->getItems().data() != items && ! view->fade(),
            "reloading the kit rebuilds the drum picture");

    const auto afterKitSerial = session.getDocumentsSerial();
    const auto* afterKit = view->getItems().data();
    session.reloadKeymap();
    session.dispatchPendingMessages();
    expect (session.getDocumentsSerial() != afterKitSerial && view->getItems().data() != afterKit, "reloading the keymap rebuilds it too");

    return ok;
}

} // namespace selftest
