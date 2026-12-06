// 자체 검사의 한 부분 (장치 없이): 키보드 메시지 규칙, 마우스 받기, 확인 창과 글 입력 창의 키.

#include "SelfTestChecks.h"

#include "MainComponent.h"
#include "RawKeyboard.h"
#include "Text.h"
#include "Ui.h"

namespace selftest
{

/** 키보드 메시지 처리 규칙을 OS를 거치지 않고 확인한다. 문제가 없으면 true. */
bool checkKeyboardRules (juce::String& report)
{
    struct Event
    {
        hvd::KeyCode key;
        bool down;
    };

    std::vector<Event> events;
    hvd::RawKeyboard probe;
    probe.setHandlerForTesting ([&events] (hvd::KeyCode key, bool down) { events.push_back ({ key, down }); });

    constexpr unsigned released = 1;    // RI_KEY_BREAK
    constexpr unsigned extended = 2;    // RI_KEY_E0
    constexpr unsigned pauseKey = 4;    // RI_KEY_E1

    probe.processRawKey (0x24, 0);                      // J 누름
    probe.processRawKey (0x24, 0);                      // 자동 반복: 무시
    probe.processRawKey (0x24, released);               // J 뗌
    probe.processRawKey (0x24, released);               // 이미 뗀 키: 무시
    probe.processRawKey (0x2a, extended);               // 가짜 Shift: 무시
    probe.processRawKey (0x1d, extended);               // 오른쪽 Ctrl 누름
    probe.processRawKey (0x1d, 0);                      // 왼쪽 Ctrl 누름: 오른쪽과 다른 키
    probe.processRawKey (0x1d, pauseKey);               // Pause 키 시퀀스: 무시
    probe.processRawKey (0x00, 0);                      // 잘못된 코드: 무시
    probe.processRawKey (0x1d, extended | released);    // 오른쪽 Ctrl 뗌

    const std::vector<Event> expected {
        { 0x24, true }, { 0x24, false }, { 0x11d, true }, { 0x1d, true }, { 0x11d, false }
    };

    auto ok = events.size() == expected.size();

    for (std::size_t i = 0; ok && i < events.size(); ++i)
        ok = events[i].key == expected[i].key && events[i].down == expected[i].down;

    report << "[keyboard rules]\n" << (ok ? "ok" : "FAILED") << " (" << static_cast<int> (events.size()) << " events)\n";

    //==============================================================================
    // 페달(풋스위치): 등록한 장치에서 온 키만 페달 키로 바뀌는지
    constexpr hvd::RawKeyboard::DeviceId mainKeyboard = 11, footSwitch = 22;
    constexpr unsigned scanA = 0x1e, scanB = 0x30, scanZ = 0x2c, scanEscape = 0x01;

    const auto matches = [&events] (const std::vector<Event>& wanted)
    {
        auto same = events.size() == wanted.size();

        for (std::size_t i = 0; same && i < events.size(); ++i)
            same = events[i].key == wanted[i].key && events[i].down == wanted[i].down;

        return same;
    };

    // 마우스 옆 단추: 키처럼 누름과 뗌을 넘긴다 (RAWMOUSE의 RI_MOUSE_BUTTON_4/5 값)
    constexpr unsigned backDown = 0x0040, backUp = 0x0080, forwardDown = 0x0100, forwardUp = 0x0200;
    events.clear();
    probe.processMouseSideButtons (backDown);
    probe.processMouseSideButtons (backDown);                // 이미 눌림: 무시
    probe.processMouseSideButtons (backUp | forwardDown);    // 한 메시지에 뒤 뗌과 앞 누름
    probe.processMouseSideButtons (forwardUp);
    probe.processMouseSideButtons (backUp);                  // 이미 뗌: 무시

    const auto sideOk = matches ({ { hvd::mouseKey (0), true }, { hvd::mouseKey (0), false }, { hvd::mouseKey (1), true }, { hvd::mouseKey (1), false } });
    report << "mouse side buttons: " << (sideOk ? "ok" : "FAILED") << "\n";
    ok = ok && sideOk;

    // 1. 등록: 처음 밟은 장치의 키만 차례로 적고, 그동안 누른 키는 연주에 넘기지 않는다
    events.clear();
    probe.beginPedalLearning();
    probe.processRawKey (scanA, 0, footSwitch);
    probe.processRawKey (scanA, 0, footSwitch);            // 자동 반복
    probe.processRawKey (scanA, released, footSwitch);
    probe.processRawKey (0x20, 0, mainKeyboard);           // 다른 장치의 키: 적지 않는다
    probe.processRawKey (0x20, released, mainKeyboard);
    probe.processRawKey (scanB, 0, footSwitch);
    probe.processRawKey (scanA, 0, footSwitch);            // 이미 적은 스위치
    probe.processRawKey (scanA, released, footSwitch);

    auto learned = probe.getPedalLearning();
    auto pedalOk = events.empty() && probe.isPedalLearning() && ! learned.cancelled && learned.device == footSwitch
                     && learned.keys == std::vector<hvd::KeyCode> { hvd::KeyCode { scanA }, hvd::KeyCode { scanB } };

    // 등록을 마칠 때 아직 밟고 있던 스위치(B)는 뗄 때까지 아무 일도 하지 않는다
    probe.endPedalLearning();
    probe.setPedal (learned.device, learned.keys);
    probe.processRawKey (scanB, 0, footSwitch);            // 자동 반복
    probe.processRawKey (scanB, released, footSwitch);
    pedalOk = pedalOk && events.empty();

    // 2. 같은 키라도 장치에 따라 다른 키가 된다. 한쪽이 눌려 있어도 다른 쪽이 자동 반복으로 버려지지 않는다
    std::int64_t time = 5'000'000;
    const auto step = [&time] { return time += 8000 * (3 + (time / 8000) % 7); };    // 8ms의 배수만큼씩

    probe.processRawKey (scanA, 0, mainKeyboard, step());
    probe.processRawKey (scanA, 0, footSwitch, step());
    probe.processRawKey (scanA, 0, footSwitch, step());           // 자동 반복
    probe.processRawKey (scanB, 0, footSwitch, step());
    probe.processRawKey (scanA, released, footSwitch, step());
    probe.processRawKey (scanA, released, mainKeyboard, step());
    probe.processRawKey (scanB, released, footSwitch, step());
    probe.processRawKey (scanZ, 0, footSwitch, step());           // 등록하지 않은 키는 그대로 지나간다
    probe.processRawKey (scanZ, released, footSwitch, step());
    probe.processRawKey (scanB, 0, 0, step());                    // 장치를 모르는 입력은 키보드로 본다
    probe.processRawKey (scanB, released, 0, step());

    pedalOk = pedalOk && matches ({ { scanA, true }, { hvd::pedalKey (0), true }, { hvd::pedalKey (1), true },
                                    { hvd::pedalKey (0), false }, { scanA, false }, { hvd::pedalKey (1), false },
                                    { scanZ, true }, { scanZ, false }, { scanB, true }, { scanB, false } });

    // 3. 보고 간격: 8ms 격자 위의 시각으로 스위치를 여러 번 밟으면 8ms로 읽힌다
    for (int i = 0; i < 20; ++i)
    {
        probe.processRawKey (scanA, 0, footSwitch, step());
        probe.processRawKey (scanA, released, footSwitch, step());
    }

    const auto pedalTimes = probe.getReportTimes (true);
    const auto keyboardTimes = probe.getReportTimes (false);
    const auto interval = hvd::estimateReportInterval (pedalTimes);
    pedalOk = pedalOk && pedalTimes.size() == 46 && keyboardTimes.size() == 9 && interval.enough && interval.intervalMs == 8.0;

    // 4. 페달을 지우면 눌린 채 남은 페달 키가 떼어지고, 그 장치의 키는 다시 키보드의 키가 된다
    events.clear();
    probe.processRawKey (scanA, 0, footSwitch);
    probe.setPedal (0, {});
    probe.processRawKey (scanA, released, footSwitch);
    probe.processRawKey (scanA, 0, footSwitch);
    probe.processRawKey (scanA, released, footSwitch);
    pedalOk = pedalOk && matches ({ { hvd::pedalKey (0), true }, { hvd::pedalKey (0), false }, { scanA, true }, { scanA, false } });

    // 5. Esc는 등록 취소
    events.clear();
    probe.beginPedalLearning();
    probe.processRawKey (scanEscape, 0, mainKeyboard);
    probe.processRawKey (scanEscape, released, mainKeyboard);
    learned = probe.getPedalLearning();
    probe.endPedalLearning();
    pedalOk = pedalOk && events.empty() && learned.cancelled && learned.keys.empty();

    // 6. 뗌을 놓친 키. 밟은 채 빠진 장치의 키는 빠질 때 떼고, 잠금 화면을 다녀오는 동안 뗀 키는 다음 누름 앞에 뗀다.
    //    그래야 다시 꽂고 처음 밟은 것, 돌아와 처음 누른 것이 자동 반복으로 버려지지 않는다.
    constexpr unsigned scanL = 0x26;
    events.clear();
    probe.setPedal (footSwitch, std::vector<hvd::KeyCode> { hvd::KeyCode { scanA }, hvd::KeyCode { scanB } });
    time = 20'000'000;
    probe.processRawKey (scanA, 0, footSwitch, time);
    probe.processRawKey (scanA, 0, footSwitch, time += 500'000);              // 자동 반복
    probe.releaseKeysOf (footSwitch);                                         // 밟은 채 빠졌다
    probe.processRawKey (scanA, 0, footSwitch, time += 100'000);              // 다시 꽂고 밟음
    probe.processRawKey (scanA, released, footSwitch, time += 100'000);
    probe.processRawKey (scanL, 0, mainKeyboard, time += 100'000);
    probe.processRawKey (scanL, 0, mainKeyboard, time += 900'000);            // 자동 반복
    probe.processRawKey (scanL, 0, mainKeyboard, time += 10'000'000);         // 잠금 화면에서 돌아와 다시 누름
    probe.processRawKey (scanL, released, mainKeyboard, time += 100'000);
    probe.setPedal (0, {});

    const auto missedOk = matches ({ { hvd::pedalKey (0), true }, { hvd::pedalKey (0), false }, { hvd::pedalKey (0), true }, { hvd::pedalKey (0), false },
                                     { scanL, true }, { scanL, false }, { scanL, true }, { scanL, false } });
    report << "missed releases: " << (missedOk ? "ok" : "FAILED") << "\n";
    ok = ok && missedOk;

    // 7. 화면 스레드가 페달을 다시 등록하는 동안 들어온 키가 예전 장치와 새 키 표가 섞인 것으로 바뀌지 않는다.
    //    표 A는 풋스위치의 A → Pedal1, 표 B는 키보드의 B, A. 섞이면 풋스위치의 A가 Pedal2가 된다.
    {
        hvd::RawKeyboard racing;
        auto mixed = 0;
        racing.setHandlerForTesting ([&mixed] (hvd::KeyCode key, bool) { mixed += key == hvd::pedalKey (1) ? 1 : 0; });

        const std::vector<hvd::KeyCode> tableA { scanA, scanB }, tableB { scanB, scanA };
        std::atomic<bool> stopWriting { false };
        std::thread writer ([&]
        {
            for (auto i = 0; ! stopWriting.load(); ++i)
                racing.setPedal (i % 2 == 0 ? footSwitch : mainKeyboard, i % 2 == 0 ? tableA : tableB);
        });

        for (std::int64_t i = 0; i < 100000; ++i)
        {
            racing.processRawKey (scanA, 0, footSwitch, 30'000'000 + i * 2);
            racing.processRawKey (scanA, released, footSwitch, 30'000'000 + i * 2 + 1);
        }

        stopWriting.store (true);
        writer.join();
        report << "pedal table while it changes: " << (mixed == 0 ? "ok" : "FAILED") << " (" << mixed << " mixed)\n";
        ok = ok && mixed == 0;
    }

    // 장치 이름이 같으면 같은 값, 다르면 다른 값
    pedalOk = pedalOk && hvd::RawKeyboard::deviceIdOf ("") == 0
                && hvd::RawKeyboard::deviceIdOf ("VID_046D&PID_C31C") == hvd::RawKeyboard::deviceIdOf ("VID_046D&PID_C31C")
                && hvd::RawKeyboard::deviceIdOf ("VID_046D&PID_C31C") != hvd::RawKeyboard::deviceIdOf ("VID_046D&PID_C31D");

    report << "pedal device rules: " << (pedalOk ? "ok" : "FAILED") << " (interval " << interval.intervalMs << " ms from "
           << interval.numSamples << " gaps)\n";

    // 지금 꽂혀 있는 키보드 장치들. 풋스위치도 여기에 나온다.
    const auto devices = hvd::RawKeyboard::listDevices();
    report << "keyboard devices: " << static_cast<int> (devices.size()) << "\n";

    for (const auto& device : devices)
        report << "  " << juce::String (device.identity) << "\n";

    return ok && pedalOk;
}

/** 입력 스레드는 등록한 창이 맨 앞에 있는 동안만 마우스를 받는다. 창 핸들을 바꿔 가며 등록이 따라가는지 본다. */
bool checkMouseListening (juce::String& report)
{
    hvd::RawKeyboard probe;
    probe.setRequireActiveWindow (true);
    const auto started = probe.start ([] (hvd::KeyCode, bool) {}, [] (hvd::RawKeyboard::MouseButton, int, int) {});
    const auto available = probe.isReadingMouse();

    const auto settle = [&probe] (bool wanted)
    {
        for (int i = 0; i < 200 && probe.isListeningToMouse() != wanted; ++i)
            juce::Thread::sleep (5);

        return probe.isListeningToMouse() == wanted;
    };

    // 창을 아직 모르면 받지 않는다. 맨 앞 창이면 받고, 맨 앞이 아닌 창이면 내려놓는다.
    const auto noWindow = settle (false);
    auto* front = hvd::RawKeyboard::foregroundWindow();
    probe.setActiveWindow (front);
    const auto inFront = front == nullptr || settle (true);
    probe.setActiveWindow (reinterpret_cast<void*> (std::uintptr_t { 1 }));    // 어떤 창도 아닌 값
    const auto behind = settle (false);
    probe.stop();

    const auto ok = started && available && noWindow && inFront && behind;
    report << "mouse only while in front: " << (ok ? "ok" : "FAILED") << (front == nullptr ? " (no window in front to try)" : "") << "\n";
    return ok;
}

/** 확인 창과 글 입력 창의 키. 위험한 동작은 엔터로 실행되지 않고, 버튼은 포커스를 갖지 않으며, 글 입력 창은
    입력 칸에 바로 적힌다. 창은 만들기만 하고 띄우지 않는다. */
bool checkDialogKeys (juce::String& report)
{
    report << "\n[dialog keys]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    // 창을 띄우며 포커스를 줄 때(enterModalState) JUCE가 고르는 부품. 없으면 키는 창이 받는다.
    const auto firstFocus = [] (juce::AlertWindow& window) -> juce::Component*
    {
        const auto traverser = window.createKeyboardFocusTraverser();
        return traverser != nullptr ? traverser->getDefaultComponent (&window) : nullptr;
    };

    // 띄운 창에 키를 누른 것처럼: 포커스를 가진 부품부터 위로 올라가며 처음 받은 곳에서 멈춘다 (ComponentPeer::handleKeyPress).
    const auto press = [&firstFocus] (juce::AlertWindow& window, int keyCode)
    {
        auto* target = firstFocus (window);

        for (auto* component = target != nullptr ? target : &window; component != nullptr; component = component->getParentComponent())
            if (component->keyPressed (juce::KeyPress (keyCode)))
                return component;

        return static_cast<juce::Component*> (nullptr);
    };

    const auto buttonsTakeFocus = [] (juce::AlertWindow& window)
    {
        for (int i = 0; i < window.getNumButtons(); ++i)
            if (auto* button = window.getButton (i); button != nullptr && button->getWantsKeyboardFocus())
                return true;

        return false;
    };

    const juce::KeyPress escape (juce::KeyPress::escapeKey), enter (juce::KeyPress::returnKey);

    const auto danger = ui::makeConfirmWindow (nullptr, ko ("패드 삭제"), ko ("검사"), ko ("삭제"), true);
    expect (! buttonsTakeFocus (*danger) && firstFocus (*danger) == nullptr, "a dangerous confirm gives no button the keyboard focus");
    expect (press (*danger, juce::KeyPress::returnKey) == nullptr, "enter does not run a dangerous action");
    expect (danger->getButton (1)->isRegisteredForShortcut (escape), "escape cancels a dangerous action");

    const auto plain = ui::makeConfirmWindow (nullptr, ko ("반주 만들기"), ko ("검사"), ko ("만들기"), false);
    expect (! buttonsTakeFocus (*plain) && plain->getButton (0)->isRegisteredForShortcut (enter)
                && plain->getButton (1)->isRegisteredForShortcut (escape),
            "a plain confirm runs on enter and cancels on escape through its shortcuts");

    const auto prompt = ui::makeTextPrompt (nullptr, ko ("패드 추가"), ko ("검사"), ko ("새 패드"));
    expect (! buttonsTakeFocus (*prompt) && firstFocus (*prompt) == prompt->getTextEditor ("text"), "a text prompt types into its text box first");
    expect (press (*prompt, juce::KeyPress::returnKey) == prompt.get() && press (*prompt, juce::KeyPress::escapeKey) == prompt.get(),
            "enter and escape in the text box reach the prompt's buttons");
    return ok;
}

} // namespace selftest
