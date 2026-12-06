#include "AccessibilityKeys.h"
#include "BackingLibrary.h"
#include "Documents.h"
#include "Json.h"
#include "KeymapLoader.h"
#include "KitLoader.h"
#include "LookAndFeel.h"
#include "LoudnessTool.h"
#include "MouseRouter.h"
#include "MainComponent.h"
#include "MusicFile.h"
#include "PlayPage.h"
#include "PracticePage.h"
#include "SampleCache.h"
#include "ScoreCheck.h"
#include "ScoreFile.h"
#include "ScorePage.h"
#include "ScoreSheet.h"
#include "SfzImport.h"
#include "StartupTrace.h"
#include "Text.h"
#include "TrackControls.h"
#include "VideoExport.h"
#include "WindowIcon.h"

#include "core/ScoreEdit.h"

#include "../../tests/CoreTests.h"

// 킷·키 배열·믹서 화면을 작은 킷으로 열어 보는 검사 (EditPagesCheck.cpp)
bool checkEditPages (const juce::File& temp, juce::String& report);

#include <deque>

namespace
{

/** kits/default/kit.json 이 들어 있는 폴더(데이터 폴더)를 실행 파일 위치에서 위로 올라가며 찾는다.
    못 찾으면 실행 파일의 폴더를 돌려주고 found를 false로 한다. 현재 폴더는 켜는 방법마다 달라 쓰지 않는다. */
juce::File findDataRoot (bool* found = nullptr)
{
    const auto exeFolder = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getParentDirectory();
    auto folder = exeFolder;

    for (int depth = 0; depth < 8; ++depth)
    {
        if (folder.getChildFile ("kits").getChildFile ("default").getChildFile ("kit.json").existsAsFile())
        {
            if (found != nullptr)
                *found = true;

            return folder;
        }

        const auto parent = folder.getParentDirectory();

        if (parent == folder)
            break;

        folder = parent;
    }

    if (found != nullptr)
        *found = false;

    return exeFolder;
}

/** 창 없이(--mousecheck는 작은 검사 창으로) 한 가지 일만 하고 끝나는 도구·검사 옵션. */
constexpr const char* toolOptions[] = { "--loudness", "--video", "--makescore", "--scorevideo", "--scoresheet", "--coretests", "--mousecheck", "--selftest",
                                        "--screenshot" };

/** 평소처럼 켤 때도 쓰는 옵션. */
constexpr const char* windowOptions[] = { "--theme", "--keymap" };

bool hasToolOption (const juce::StringArray& args)
{
    return std::any_of (std::begin (toolOptions), std::end (toolOptions), [&args] (const char* option) { return args.contains (option); });
}

/** 도구 옵션 없이 준 '--' 옵션 가운데 평소 실행이 모르는 것. 없으면 빈 문자열. */
juce::String findUnknownOption (const juce::StringArray& args)
{
    if (hasToolOption (args))
        return {};

    for (const auto& arg : args)
        if (arg.startsWith ("--") && std::none_of (std::begin (windowOptions), std::end (windowOptions), [&arg] (const char* option) { return arg == option; }))
            return arg;

    return {};
}

/** 명령줄의 경로를 현재 폴더 기준으로 푼다. 빈 경로는 빈 File()이다 (현재 폴더가 되지 않게). */
juce::File resolvePath (const juce::String& path)
{
    if (path.trim().isEmpty())
        return {};

    return juce::File::getCurrentWorkingDirectory().getChildFile (path);
}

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

/** MP3의 음악 데이터가 시작하는 자리를 찾는 규칙을 만든 바이트로 확인한다. 문제가 없으면 true. */
bool checkMp3Start (juce::String& report)
{
    // 192kbps, 44.1kHz 레이어 3 프레임(626바이트)의 머리만 있고 속은 비어 있는 가짜 프레임들
    const auto appendFrames = [] (juce::MemoryBlock& block, int count)
    {
        for (int i = 0; i < count; ++i)
        {
            const juce::uint8 frame[626] = { 0xff, 0xfb, 0xb0, 0x00 };
            block.append (frame, sizeof (frame));
        }
    };

    const auto appendId3 = [] (juce::MemoryBlock& block, int bodySize)
    {
        const juce::uint8 head[10] = { 'I', 'D', '3', 3, 0, 0,
                                       0, 0, static_cast<juce::uint8> (bodySize >> 7), static_cast<juce::uint8> (bodySize & 0x7f) };
        block.append (head, sizeof (head));
        block.setSize (block.getSize() + static_cast<std::size_t> (bodySize), true);
    };

    const auto startOf = [] (const juce::MemoryBlock& block)
    {
        juce::MemoryInputStream stream (block, false);
        return findMp3AudioStart (stream);
    };

    // 1. 태그 바로 뒤에 음악이 오는 보통 파일: 손댈 것이 없다
    juce::MemoryBlock plain;
    appendId3 (plain, 300);
    appendFrames (plain, 4);

    // 2. 태그와 음악 사이에 덩어리가 끼어 있고, 그 안에 프레임 머리처럼 보이는 글자(FF FE …)가 있는 파일
    juce::MemoryBlock stuffed;
    appendId3 (stuffed, 300);
    const juce::uint8 junk[] = { 'I', 'T', 'A', 'G', 0, 0, 0, 0, 0x01, 0xff, 0xfe, 0xb3, 0x30, 0xf3, 0x30, 0, 0, 0xff, 0xfb, 0xb0, 0x00, 0, 0 };
    stuffed.append (junk, sizeof (junk));
    stuffed.setSize (stuffed.getSize() + 2000, true);
    const auto expected = static_cast<juce::int64> (stuffed.getSize());
    appendFrames (stuffed, 4);

    // 3. 태그가 없고 처음부터 음악인 파일, 4. 음악이 아닌 파일
    juce::MemoryBlock bare, noise;
    appendFrames (bare, 4);
    noise.setSize (5000, true);

    const auto ok = startOf (plain) == 0 && startOf (stuffed) == expected && startOf (bare) == 0 && startOf (noise) == 0;

    report << "\n[mp3 start]\n" << (ok ? "ok" : "FAILED") << " (stuffed file: audio found at " << startOf (stuffed)
           << ", expected " << expected << ")\n";
    return ok;
}

/** 킷의 모든 패드를 장치 없이 직접 재생해 보고 약한 타격과 센 타격의 크기를 적는다. */
bool checkKitOffline (const juce::File& kitFile, juce::String& report)
{
    report << "\n[kit offline render]\n";

    auto loaded = loadKit (kitFile);

    if (loaded.kit == nullptr)
    {
        report << "FAILED: " << loaded.error << "\n";
        return false;
    }

    hvd::Engine engine;
    engine.prepare (48000.0);

    hvd::EngineCommand setKit;
    setKit.type = hvd::EngineCommand::Type::setKit;
    setKit.kit = loaded.kit.get();
    engine.postFromControl (setKit);

    constexpr int numFrames = 9600;    // 0.2초
    std::vector<float> left (numFrames), right (numFrames);
    auto ok = true;

    const auto playPeak = [&] (int pad, float velocity)
    {
        hvd::EngineCommand allOff;
        allOff.type = hvd::EngineCommand::Type::allSoundOff;
        engine.postFromControl (allOff);

        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        float* channels[] = { left.data(), right.data() };
        engine.render (channels, 2, numFrames);    // 앞 소리를 지운다

        hvd::EngineCommand hit;
        hit.pad = static_cast<std::uint16_t> (pad);
        hit.velocity = velocity;
        engine.postFromInput (hit);

        std::fill (left.begin(), left.end(), 0.0f);
        std::fill (right.begin(), right.end(), 0.0f);
        engine.render (channels, 2, numFrames);

        auto peak = 0.0f;

        for (int i = 0; i < numFrames; ++i)
            peak = std::max ({ peak, std::abs (left[static_cast<std::size_t> (i)]), std::abs (right[static_cast<std::size_t> (i)]) });

        return peak;
    };

    for (int pad = 0; pad < static_cast<int> (loaded.kit->pads.size()); ++pad)
    {
        const auto& settings = loaded.kit->pads[static_cast<std::size_t> (pad)];
        const auto name = juce::String (settings.id).paddedRight (' ', 14);

        // 믹서에서 음량을 0으로 내린 패드는 소리가 안 나는 것이 맞다. 사용자가 고친 값이라 실패로 치지 않는다.
        if (settings.volume <= 0.0f)
        {
            report << name << " skipped (volume 0)\n";
            continue;
        }

        const auto soft = playPeak (pad, 0.3f);
        const auto hard = playPeak (pad, 1.0f);
        const auto padOk = soft > 0.0f && (hard > soft || (settings.velocityCurve <= 0.0f && hard >= soft));    // 곡선 0이면 세기와 상관없이 같다
        ok = ok && padOk;

        report << name
               << " soft " << juce::String (juce::Decibels::gainToDecibels (soft), 1).paddedLeft (' ', 6) << " dB"
               << "   hard " << juce::String (juce::Decibels::gainToDecibels (hard), 1).paddedLeft (' ', 6) << " dB"
               << (padOk ? "" : "   FAILED") << "\n";
    }

    engine.detachKit();
    return ok;
}

/** 킷 화면에서 패드 하나의 소리를 다음 것으로 넘긴 것과 같은 킷 파일을 temp 폴더에 만든다.
    샘플 경로는 원래 킷 폴더 기준의 절대 경로로 바꾼다. 바꾼 패드의 id를 돌려준다. 바꿀 패드가 없으면 빈 문자열. */
juce::String writeKitWithOtherSound (const juce::File& kitFile, const juce::File& target)
{
    juce::var root;

    if (juce::JSON::parse (kitFile.loadFileAsString(), root).failed() || root["pads"].getArray() == nullptr)
        return {};

    const auto folder = kitFile.getParentDirectory();
    const auto absolute = [&folder] (const juce::var& list)
    {
        if (auto* files = list.getArray())
            for (auto& file : *files)
                file = folder.getChildFile (file.toString()).getFullPathName();
    };

    juce::String changed;

    for (auto& pad : *root["pads"].getArray())
    {
        auto* object = pad.getDynamicObject();
        const auto* sounds = pad["sounds"].getArray();

        // 스네어를 먼저 고른다 (소리가 많고 파일이 24개).
        if (object != nullptr && sounds != nullptr && sounds->size() >= 2 && changed.isEmpty() && pad["id"].toString() == "snare")
        {
            auto next = 0;

            for (int i = 0; i < sounds->size(); ++i)
                if ((*sounds)[i]["id"].toString() == pad["sound"].toString())
                    next = (i + 1) % sounds->size();

            object->setProperty ("sound", (*sounds)[next]["id"]);
            object->setProperty ("layers", juce::JSON::parse (juce::JSON::toString ((*sounds)[next]["layers"])));
            changed = pad["id"].toString();
        }

        absolute (pad["samples"]);

        if (const auto* layers = pad["layers"].getArray())
            for (const auto& layer : *layers)
                absolute (layer["samples"]);
    }

    if (changed.isNotEmpty())
        target.replaceWithText (juce::JSON::toString (root));

    return changed;
}

/** 두 킷이 같은 소리를 내는지: 패드, 레이어, 샘플 번호와 샘플 내용이 모두 같은지. */
bool sameKitContent (const hvd::Kit& a, const hvd::Kit& b)
{
    if (a.samples.size() != b.samples.size() || a.pads.size() != b.pads.size())
        return false;

    for (std::size_t i = 0; i < a.samples.size(); ++i)
    {
        const auto& x = *a.samples[i];
        const auto& y = *b.samples[i];

        if (x.sampleRate != y.sampleRate || x.left != y.left || x.right != y.right)
            return false;
    }

    for (std::size_t i = 0; i < a.pads.size(); ++i)
    {
        const auto& x = a.pads[i];
        const auto& y = b.pads[i];

        if (x.id != y.id || x.layers.size() != y.layers.size())
            return false;

        for (std::size_t j = 0; j < x.layers.size(); ++j)
            if (x.layers[j].upTo != y.layers[j].upTo || x.layers[j].nominal != y.layers[j].nominal || x.layers[j].samples != y.layers[j].samples)
                return false;
    }

    return true;
}

/** 킷을 읽는 데 걸리는 시간(처음, 같은 킷을 다시, 소리 하나를 바꾼 킷)과, 읽어 둔 샘플을 다시 써도 같은 킷이 되는지. */
bool checkKitLoading (const juce::File& kitFile, const juce::File& temp, juce::String& report)
{
    report << "\n[kit loading]\n";

    const auto timed = [] (const juce::File& file, KitLoadResult& result)
    {
        const auto start = juce::Time::getMillisecondCounterHiRes();
        result = loadKit (file);
        return juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - start);
    };

    const auto describe = [] (const KitLoadResult& result)
    {
        return juce::String (result.decodedFiles) + " decoded, " + juce::String (result.reusedFiles) + " reused";
    };

    const auto changedFile = temp.getChildFile ("changed-sound").getChildFile ("kit.json");
    changedFile.getParentDirectory().createDirectory();
    const auto changedPad = writeKitWithOtherSound (kitFile, changedFile);

    clearSampleCache();

    KitLoadResult first, again, changed;
    const auto firstMs = timed (kitFile, first);
    const auto againMs = timed (kitFile, again);
    const auto changedMs = changedPad.isNotEmpty() ? timed (changedFile, changed) : -1;

    auto ok = first.kit != nullptr && again.kit != nullptr && changed.kit != nullptr;

    report << "first " << firstMs << " ms (" << describe (first) << ")\n"
           << "same kit again " << againMs << " ms (" << describe (again) << ")\n"
           << "one sound changed (" << changedPad << ") " << changedMs << " ms (" << describe (changed) << ")\n";

    // 기본 킷의 샘플을 함께 쓰는 프리셋으로 바꾸기 (kit.json만 있는 킷). 기본 킷과 같은 소리인 "음량맞춤"이 먼저다.
    auto presets = kitFile.getParentDirectory().getParentDirectory().findChildFiles (juce::File::findDirectories, false, "*",
                                                                                     juce::File::FollowSymlinks::no);
    std::stable_partition (presets.begin(), presets.end(), [] (const juce::File& folder) { return folder.getFileName() == ko ("음량맞춤"); });

    for (const auto& folder : presets)
    {
        const auto presetFile = folder.getChildFile ("kit.json");

        if (folder == kitFile.getParentDirectory() || ! presetFile.loadFileAsString().contains ("../default/"))
            continue;

        KitLoadResult preset;
        const auto presetMs = timed (presetFile, preset);
        report << "preset that shares the default samples (" << folder.getFileName() << ") " << presetMs << " ms ("
               << describe (preset) << ")\n";
        ok = ok && preset.kit != nullptr;
        break;
    }

    if (! ok)
    {
        report << "FAILED: kit not loaded\n";
        return false;
    }

    // 다시 읽은 킷은 같은 샘플을 함께 쓴다. 소리를 바꾼 킷은 바뀐 패드의 파일만 새로 읽는다.
    auto shared = again.kit->samples.size() == first.kit->samples.size();

    for (std::size_t i = 0; shared && i < first.kit->samples.size(); ++i)
        shared = again.kit->samples[i] == first.kit->samples[i];

    ok = ok && shared && again.decodedFiles == 0 && again.reusedFiles == first.decodedFiles
      && changed.decodedFiles > 0 && changed.decodedFiles < first.decodedFiles && first.warnings == again.warnings;
    report << (shared ? "ok      " : "FAILED  ") << "the same kit read again shares the decoded samples\n";

    // 처음부터 디코드한 것과 내용이 같다.
    again = {};
    clearSampleCache();
    KitLoadResult fresh;
    timed (kitFile, fresh);
    const auto sameAsFresh = fresh.kit != nullptr && sameKitContent (*first.kit, *fresh.kit) && first.warnings == fresh.warnings
                          && first.memoryBytes == fresh.memoryBytes && first.totalSeconds == fresh.totalSeconds;
    report << (sameAsFresh ? "ok      " : "FAILED  ") << "kit from shared samples is the same as a fresh decode\n";

    first = {};
    fresh = {};
    clearSampleCache();
    timed (changedFile, fresh);
    const auto changedSame = fresh.kit != nullptr && sameKitContent (*changed.kit, *fresh.kit);
    report << (changedSame ? "ok      " : "FAILED  ") << "kit with a changed sound is the same as a fresh decode\n";

    changed = {};
    fresh = {};
    trimSampleCache();
    const auto stats = getSampleCacheStats();
    constexpr double megabyte = 1024.0 * 1024.0;
    report << "kept for later: " << stats.numSamples << " samples, " << juce::String (static_cast<double> (stats.unusedBytes) / megabyte, 1)
           << " MB not used by any kit (limit " << juce::roundToInt (static_cast<double> (sampleCacheUnusedBytes) / megabyte) << " MB)\n";

    return ok && sameAsFresh && changedSame && stats.unusedBytes <= sampleCacheUnusedBytes;
}

/** 440 Hz 사인파가 든 WAV 파일을 만든다. 크기는 levels의 값마다 secondsEach초씩 이어진다 (조용한 구간과 큰 구간이 있는 곡). */
bool writeSineWav (const juce::File& file, std::initializer_list<float> levels, double secondsEach, double sampleRate)
{
    const auto framesEach = juce::jmax (1, static_cast<int> (secondsEach * sampleRate));
    const auto frames = framesEach * static_cast<int> (levels.size());
    juce::AudioBuffer<float> buffer (2, frames);

    for (int i = 0; i < frames; ++i)
    {
        const auto value = levels.begin()[i / framesEach] * static_cast<float> (std::sin (6.283185307179586 * 440.0 * i / sampleRate));
        buffer.setSample (0, i, value);
        buffer.setSample (1, i, value);
    }

    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

    if (stream == nullptr)
        return false;

    juce::WavAudioFormat wav;
    const auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                                                     .withNumChannels (2)
                                                                                     .withBitsPerSample (16));

    return writer != nullptr && writer->writeFromAudioSampleBuffer (buffer, 0, frames);
}

/** 크기가 고른(0.5) 사인파 WAV. */
bool writeSineWav (const juce::File& file, double seconds, double sampleRate)
{
    return writeSineWav (file, { 0.5f }, seconds, sampleRate);
}

/** 믹서에서 음량을 0으로 내렸거나 세기 곡선이 0인 패드가 있어도 킷 재생 검사가 실패하지 않는지 (사용자가 고칠 수 있는 값이다). */
bool checkQuietPads (const juce::File& temp, juce::String& report)
{
    const auto folder = temp.getChildFile ("quiet-kit");
    folder.createDirectory();
    writeSineWav (folder.getChildFile ("tone.wav"), 0.2, 48000.0);
    folder.getChildFile ("kit.json").replaceWithText (R"({"name": "quiet", "pads": [
        {"id": "kick", "name": "Kick", "volume": 0, "samples": ["tone.wav"]},
        {"id": "snare", "name": "Snare", "velocityCurve": 0, "samples": ["tone.wav"]}]})");

    juce::String details;
    const auto ok = checkKitOffline (folder.getChildFile ("kit.json"), details);
    report << (ok ? "ok      " : "FAILED  ") << "a pad turned down to 0 or with a flat velocity curve is not a failure\n";

    if (! ok)
        report << details;

    return ok;
}

/** 소리 파일의 길이(초)와 최대 크기를 잰다. 못 읽으면 길이가 0이다. */
std::pair<double, float> measureAudioFile (const juce::File& file)
{
    juce::AudioFormatManager formats;
    formats.registerBasicFormats();

    std::unique_ptr<juce::AudioFormatReader> reader (formats.createReaderFor (file));

    if (reader == nullptr || reader->lengthInSamples <= 0)
        return { 0.0, 0.0f };

    const auto frames = static_cast<int> (reader->lengthInSamples);
    juce::AudioBuffer<float> buffer (2, frames);
    reader->read (&buffer, 0, frames, 0, true, true);
    return { frames / reader->sampleRate, buffer.getMagnitude (0, frames) };
}

/** 저장한 킷(after)이 원래 킷(before)의 항목을 모두 그대로 가지는지. 패드는 id로 짝짓고, 검사에서 바꾼 패드 값(changed)은
    보지 않는다. 더한 패드와 항목은 상관없다. */
bool keepsKitEntries (const juce::var& before, const juce::var& after, const juce::String& changed)
{
    const auto same = [] (const juce::var& a, const juce::var& b) { return juce::JSON::toString (a, true) == juce::JSON::toString (b, true); };
    const auto* kitObject = before.getDynamicObject();
    const auto* beforePads = before["pads"].getArray();
    const auto* afterPads = after["pads"].getArray();

    if (kitObject == nullptr || beforePads == nullptr || afterPads == nullptr)
        return false;

    for (const auto& entry : kitObject->getProperties())
        if (entry.name.toString() != "pads" && ! same (entry.value, after[entry.name]))
            return false;

    for (const auto& pad : *beforePads)
    {
        const auto match = std::find_if (afterPads->begin(), afterPads->end(), [&pad] (const juce::var& other) { return other["id"] == pad["id"]; });

        if (match == afterPads->end() || pad.getDynamicObject() == nullptr)
            return false;

        for (const auto& entry : pad.getDynamicObject()->getProperties())
            if (entry.name.toString() != changed && ! same (entry.value, (*match)[entry.name]))
                return false;
    }

    return true;
}

/** 편집 화면이 쓰는 문서 클래스로 킷과 키 배열 파일을 고쳐 저장하고, 다시 읽어 그대로인지 확인한다. */
bool checkDocuments (const juce::File& dataRoot, const juce::File& temp, juce::String& report)
{
    report << "\n[documents]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    // 키 배열: 줄을 하나 넣고 저장한 뒤 다시 읽는다.
    const auto keymapCopy = temp.getChildFile ("keymap.json");
    dataRoot.getChildFile ("keymaps").getChildFile ("default.json").copyFileTo (keymapCopy);

    KeymapDocument keymap;
    expect (keymap.load (keymapCopy), "keymap: load");
    const auto numBindings = keymap.getNumBindings();

    auto* binding = new juce::DynamicObject();
    binding->setProperty ("key", "F9");
    binding->setProperty ("pad", "kick");
    const auto added = keymap.addBinding (juce::var (binding));
    keymap.setBindingProperty (added, "velocity", 0.5);
    expect (keymap.save(), "keymap: save");

    const auto reloaded = loadKeymap (keymapCopy);
    expect (reloaded.ok && static_cast<int> (reloaded.spec.bindings.size()) == numBindings + 1, "keymap: one more binding after reload");
    expect (reloaded.ok && ! reloaded.spec.bindings.empty() && reloaded.spec.bindings.back().key == "F9"
                && std::abs (reloaded.spec.bindings.back().velocity - 0.5f) < 1.0e-6f,
            "keymap: new binding kept its values");

    // 키 배열 줄 편집: 동작이나 주법을 바꾸면 쓰지 않게 된 항목만 지우고, 모르는 항목은 남긴다.
    {
        const juce::StringArray padIds { "kick", "snare", "hihat_closed", "hihat_open", "hihat_pedal", "crash1", "ride", "ride_bell" };
        auto* line = new juce::DynamicObject();
        line->setProperty ("key", "F10");
        line->setProperty ("pad", "snare");
        line->setProperty ("stroke", "repeat");
        line->setProperty ("rate", "1/8");
        line->setProperty ("accentEvery", 4);
        line->setProperty ("swellMs", 800);
        line->setProperty ("note", "kept");
        const auto at = keymap.addBinding (juce::var (line));
        const auto has = [&keymap, at] (const char* name) { return keymap.getBinding (at).hasProperty (name); };

        keymap.setBindingStroke (at, "flam");
        expect (keymap.getBinding (at)["stroke"] == "flam" && ! has ("rate") && ! has ("accentEvery") && has ("swellMs") && has ("note"),
                "keymap line: stroke change drops the other stroke's values");
        keymap.setBindingStroke (at, "pattern");
        expect (keymap.getBinding (at)["steps"] == "X.x." && static_cast<int> (keymap.getBinding (at)["division"]) == 4, "keymap line: pattern starts with steps");
        keymap.setBindingStroke (at, "single");
        expect (! has ("stroke") && ! has ("steps") && ! has ("division"), "keymap line: single needs no stroke values");

        keymap.setBindingPads (at, { "snare", "kick" });
        expect (keymap.getBindingPads (at) == juce::StringArray ("snare", "kick") && has ("pads") && ! has ("pad"), "keymap line: two pads as a list");
        keymap.setBindingPads (at, { "snare" });
        expect (keymap.getBindingPads (at) == juce::StringArray ("snare") && has ("pad") && ! has ("pads"), "keymap line: one pad as pad");

        keymap.setBindingAction (at, "choke", padIds);
        expect (keymap.getBinding (at)["action"] == "choke" && keymap.getBindingPads (at) == juce::StringArray ("crash1", "ride", "ride_bell")
                    && ! has ("velocity") && ! has ("swellMs") && has ("note"),
                "keymap line: choke starts with the cymbals except the hi-hat");
        keymap.setBindingAction (at, "pedal", padIds);
        expect (keymap.getBindingPads (at).isEmpty() && keymap.getBinding (at)["swap"]["hihat_closed"] == "hihat_open"
                    && keymap.getBinding (at)["releasePad"] == "hihat_pedal",
                "keymap line: pedal starts as the hi-hat pedal");
        keymap.setBindingAction (at, "hit", padIds);
        expect (! has ("action") && ! has ("swap") && ! has ("releasePad") && keymap.getBindingPads (at) == juce::StringArray ("kick")
                    && static_cast<double> (keymap.getBinding (at)["velocity"]) == 1.0 && has ("note"),
                "keymap line: back to hit with the first pad");
        keymap.removeBinding (at);
    }

    // 킷: 값을 바꾸고, 패드를 추가해 킷 폴더 밖의 샘플을 넣는다.
    const auto kitFolder = temp.getChildFile ("kit");
    kitFolder.createDirectory();
    const auto kitCopy = kitFolder.getChildFile ("kit.json");
    dataRoot.getChildFile ("kits").getChildFile ("default").getChildFile ("kit.json").copyFileTo (kitCopy);

    // 화면이 모르는 항목(손으로 적은 것, 나중 판의 것)을 킷 전체와 패드 하나에 더해 둔다. 저장한 뒤에도
    // 이것들과 배치(view, fixedView), 모아 둔 소리가 그대로여야 한다.
    juce::var kitBefore;
    juce::JSON::parse (kitCopy.loadFileAsString(), kitBefore);

    if (auto* object = kitBefore.getDynamicObject())
        object->setProperty ("x-selftest", "kept");

    if (auto* pads = kitBefore["pads"].getArray(); pads != nullptr && ! pads->isEmpty())
        if (auto* pad = pads->getReference (0).getDynamicObject())
            pad->setProperty ("x-selftest", "kept");

    kitCopy.replaceWithText (juce::JSON::toString (kitBefore));

    const auto outsideSample = temp.getChildFile ("outside.wav");
    expect (writeSineWav (outsideSample, 0.2, 44100.0), "kit: write a sample outside the kit folder");

    KitDocument kit;
    expect (kit.load (kitCopy), "kit: load");
    const auto numPads = kit.getPadIds().size();
    kit.setPadNumber ("snare", "volume", 0.5);
    kit.setPadNumber ("kick", "volume", 7.5);    // 예전 한도(4)를 넘는 값도 그대로 읽혀야 한다

    const auto newPad = kit.addPad ("test pad");
    expect (kit.setPadSamples (newPad, juce::Array<juce::File> (outsideSample), false).isEmpty(), "kit: set samples of the new pad");
    expect (kitFolder.getChildFile ("samples").getChildFile (newPad).getChildFile ("outside.wav").existsAsFile(),
            "kit: outside sample was copied into the kit folder");
    expect (kit.save(), "kit: save");
    expect (keepsKitEntries (kitBefore, juce::JSON::parse (kitCopy.loadFileAsString()), "volume"),
            "kit: saving keeps the layout, the collected sounds and entries the program does not know");

    // 다른 패드의 샘플은 이 임시 폴더에 없으므로 경고가 나오는 것이 맞다. 새 패드만 소리가 난다.
    const auto loaded = loadKit (kitCopy);
    expect (loaded.kit != nullptr && static_cast<int> (loaded.kit->pads.size()) == numPads + 1, "kit: one more pad after reload");

    if (loaded.kit != nullptr)
    {
        const auto snare = loaded.kit->findPad ("snare");
        const auto added2 = loaded.kit->findPad (newPad.toStdString());
        expect (snare >= 0 && std::abs (loaded.kit->pads[static_cast<std::size_t> (snare)].volume - 0.5f) < 1.0e-6f, "kit: changed volume was saved");
        const auto kick = loaded.kit->findPad ("kick");
        expect (kick >= 0 && std::abs (loaded.kit->pads[static_cast<std::size_t> (kick)].volume - 7.5f) < 1.0e-6f, "kit: a volume above 4 is kept (limit 10)");
        expect (added2 >= 0 && loaded.kit->pads[static_cast<std::size_t> (added2)].layers.size() == 1, "kit: new pad plays its sample");
    }

    // 모아 둔 소리: 패드의 "sounds" 가운데 하나를 고르면 그 소리의 샘플 구성이 "layers"가 된다.
    {
        const auto soundsFolder = temp.getChildFile ("sounds-kit");
        soundsFolder.createDirectory();
        const auto soundsFile = soundsFolder.getChildFile ("kit.json");

        soundsFile.replaceWithText (R"({
          "name": "sounds",
          "pads": [
            { "id": "hihat_closed", "name": "closed", "sound": "a",
              "layers": [ { "upTo": 1.0, "samples": [ "a_closed.wav" ] } ],
              "sounds": [
                { "id": "a", "name": "A", "family": "lib-a/hat", "layers": [ { "upTo": 1.0, "samples": [ "a_closed.wav" ] } ] },
                { "id": "b", "name": "B", "family": "lib-b/hat",
                  "layers": [ { "upTo": 0.5, "samples": [ "b_closed_soft.wav" ] }, { "upTo": 1.0, "samples": [ "b_closed.wav" ] } ] } ] },
            { "id": "hihat_open", "name": "open", "sound": "a",
              "layers": [ { "upTo": 1.0, "samples": [ "a_open.wav" ] } ],
              "sounds": [
                { "id": "a", "name": "A", "family": "lib-a/hat", "layers": [ { "upTo": 1.0, "samples": [ "a_open.wav" ] } ] },
                { "id": "b", "name": "B", "family": "lib-b/hat", "layers": [ { "upTo": 1.0, "samples": [ "b_open.wav" ] } ] } ] },
            { "id": "kick", "name": "kick", "samples": [ "kick.wav" ] }
          ]
        })");

        KitDocument sounds;
        expect (sounds.load (soundsFile), "sounds: load");
        expect (sounds.getPadSounds ("hihat_closed").size() == 2 && sounds.getPadSounds ("kick").isEmpty(), "sounds: listed per pad");
        expect (sounds.getPadSoundIndex ("hihat_closed") == 0 && sounds.getPadSoundIndex ("kick") == -1, "sounds: current sound found");

        // 같은 악기에서 나온 소리를 가진 다른 패드도 함께 바뀐다
        expect (sounds.selectPadSound ("hihat_closed", 1, true) == 2, "sounds: choosing one changes its family too");
        expect (sounds.getPadSoundIndex ("hihat_closed") == 1 && sounds.getPadSoundIndex ("hihat_open") == 1
                    && sounds.countLayers ("hihat_closed") == 2 && sounds.countSamples ("hihat_open") == 1
                    && sounds.findPad ("hihat_open")["layers"][0]["samples"][0].toString() == "b_open.wav",
                "sounds: the pads now play the chosen sound");

        // 혼자만 바꿀 수도 있고, 모아 둔 원본은 그대로 남는다
        expect (sounds.selectPadSound ("hihat_closed", 0, false) == 1 && sounds.getPadSoundIndex ("hihat_open") == 1
                    && sounds.findPad ("hihat_closed")["sounds"][1]["layers"].size() == 2,
                "sounds: one pad can be changed alone");
        expect (sounds.selectPadSound ("hihat_closed", 5, true) == 0 && sounds.selectPadSound ("kick", 0, true) == 0, "sounds: bad choices are ignored");

        // 저장했다가 다시 읽어도 그대로이고, 샘플을 직접 고르면 "모아 둔 소리"가 아니게 된다
        expect (sounds.save() && sounds.load (soundsFile) && sounds.getPadSoundIndex ("hihat_open") == 1, "sounds: saved and read back");
        expect (sounds.setPadSamples ("hihat_open", juce::Array<juce::File> (outsideSample), false).isEmpty()
                    && sounds.getPadSoundIndex ("hihat_open") == -1 && sounds.getPadSounds ("hihat_open").size() == 2,
                "sounds: choosing files by hand leaves the collection");
    }

    // SFZ 가져오기: 건반 둘, 세기 구간 둘, 초크 그룹이 든 작은 SFZ를 만들어 읽는다.
    const auto sfzFolder = temp.getChildFile ("sfz");
    sfzFolder.getChildFile ("samples").createDirectory();
    writeSineWav (sfzFolder.getChildFile ("samples").getChildFile ("kick 1.wav"), 0.2, 44100.0);
    writeSineWav (sfzFolder.getChildFile ("samples").getChildFile ("snare.wav"), 0.2, 44100.0);

    const auto sfzFile = sfzFolder.getChildFile ("test kit.sfz");
    sfzFile.replaceWithText ("// test\n<control> default_path=samples/\n<global> volume=-6\n"
                             "<group> key=36\n<region> sample=kick 1.wav lovel=0 hivel=63\n"
                             "<region> sample=kick 1.wav lovel=64 hivel=127\n"
                             "<group> key=d2 group=1 off_by=2\n<region> sample=snare.wav\n"
                             "<region> sample=missing.wav key=60 trigger=release\n");

    const auto kitsFolder = temp.getChildFile ("kits");
    kitsFolder.createDirectory();
    const auto imported = importSfz (sfzFile, kitsFolder);
    expect (imported.error.isEmpty() && imported.numPads == 2 && imported.numSamples == 2 && imported.numMissing == 0, "sfz: two pads, two samples");

    const auto sfzKit = loadKit (kitsFolder.getChildFile (imported.kitFolderName).getChildFile ("kit.json"));
    expect (sfzKit.kit != nullptr && sfzKit.warnings.isEmpty(), "sfz: imported kit loads without warnings");

    if (sfzKit.kit != nullptr)
    {
        const auto kick = sfzKit.kit->findPad ("kick");
        const auto snare = sfzKit.kit->findPad ("snare");
        expect (kick >= 0 && sfzKit.kit->pads[static_cast<std::size_t> (kick)].layers.size() == 2, "sfz: note 36 became the kick with two velocity layers");
        expect (kick >= 0 && std::abs (sfzKit.kit->pads[static_cast<std::size_t> (kick)].volume - 0.5f) < 0.01f, "sfz: volume opcode applied");
        expect (snare >= 0 && sfzKit.kit->pads[static_cast<std::size_t> (snare)].group >= 0
                    && sfzKit.kit->pads[static_cast<std::size_t> (snare)].cutsMask != 0, "sfz: note d2 became the snare with choke settings");
    }

    return ok;
}

/** 킷과 키 배열의 백업: 내용이 바뀔 때만 남기고, 잇달아 저장할 때는 하나만 남기고, 오래된 것은 솎아 내는지 본다. */
bool checkBackups (const juce::File& temp, juce::String& report)
{
    report << "\n[backups]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto dataRoot = temp.getChildFile ("backup-data");
    const auto original = dataRoot.getChildFile ("kits").getChildFile ("default").getChildFile ("kit.json");

    FileBackups backups;
    expect (! backups.keep (original, "a"), "nothing is kept when no folder is set");
    backups.setFolders (temp.getChildFile ("backup-store"), dataRoot);

    const juce::Time start (2026, 10, 20, 10, 10, 0);    // 10시 10분: 아래의 세 백업이 같은 한 시간 안에 든다
    const auto after = [start] (double seconds) { return start + juce::RelativeTime::seconds (seconds); };

    expect (backups.getFolderFor (original).getFileName() == "kits__default__kit.json", "one folder for each file, named after its path");
    expect (backups.keep (original, "one", false, after (0)), "first content is kept");
    expect (! backups.keep (original, "one", false, after (60)), "same content is not kept again");
    expect (! backups.keep (original, "two", false, after (5)), "a save right after another is not kept");
    expect (backups.keep (original, "two", true, after (5)), "unless it must be (before a restore)");
    expect (backups.keep (original, "three", false, after (60)), "later content is kept");

    auto entries = backups.list (original);
    expect (entries.size() == 3 && entries.front().file.loadFileAsString() == "three" && entries.back().file.loadFileAsString() == "one",
            "backups are listed newest first");
    expect (entries.size() == 3 && entries.front().time == after (60) && entries.front().file.getFileName() == "20261120-101100.json",
            "file names carry the time");

    // 다섯 시간 뒤: 앞의 셋은 같은 한 시간 안의 것이므로 가장 새것 하나만 남는다.
    expect (backups.keep (original, "four", false, after (5 * 3600)), "content five hours later is kept");
    entries = backups.list (original);
    expect (entries.size() == 2 && entries.back().file.loadFileAsString() == "three", "older than an hour: one per hour remains");

    // 닷새 뒤: 첫날의 둘 가운데 가장 새것 하나만 남는다.
    expect (backups.keep (original, "five", false, after (5 * 86400)), "content five days later is kept");
    entries = backups.list (original);
    expect (entries.size() == 2 && entries.back().file.loadFileAsString() == "four", "older than two days: one per day remains");

    return ok;
}

/** 드럼 뺀 반주 목록을 임시 폴더에서 본다 (사용자의 backings/는 쓰지 않는다). 드럼 분리 도구는 띄우지 않는다.
    리듬 게임 때의 색인 읽기, 원곡 찾기와 옛 charts 경로, 옮긴 음악 폴더, 프로그램 둘이 index.json을 함께 쓰기,
    깨진 색인, 도구 없이 만들기, 반주 저장, 남은 임시 파일. */
bool checkBackingLibrary (const juce::File& temp, juce::String& report)
{
    report << "\n[backing library]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("backing-library");
    const auto folder = root.getChildFile ("backings");
    const auto music = root.getChildFile ("music");
    const auto indexFile = folder.getChildFile ("index.json");
    folder.createDirectory();

    const auto idOf = [] (const juce::File& song) { return BackingLibrary::makeId (song); };
    const auto backingOf = [&folder] (const juce::File& song) { return folder.getChildFile (BackingLibrary::makeId (song) + ".backing.ogg"); };
    const auto readIndex = [&indexFile] { return juce::JSON::parse (indexFile.loadFileAsString()); };
    const auto about = [] (double value, double wanted) { return std::abs (value - wanted) < 0.01; };

    // 곡과 반주는 이름과 크기만 본다. 소리는 없어도 된다.
    const auto makeFile = [] (const juce::File& file, int bytes)
    {
        const juce::MemoryBlock data (static_cast<std::size_t> (bytes), true);
        return file.getParentDirectory().createDirectory().wasOk() && file.replaceWithData (data.getData(), data.getSize());
    };

    // 리듬 게임 때의 색인: 곡마다 채보의 요약과 최고 기록이 함께 들어 있다.
    const auto writeOldIndex = [&indexFile] (const std::vector<std::pair<juce::File, double>>& songs)
    {
        auto* index = new juce::DynamicObject();
        const juce::var holder (index);

        for (const auto& [song, tempo] : songs)
        {
            auto* best = new juce::DynamicObject();
            best->setProperty ("score", 901234);
            best->setProperty ("grade", "A");

            auto* entry = new juce::DynamicObject();
            entry->setProperty ("file", song.getFullPathName());
            entry->setProperty ("size", song.getSize());
            entry->setProperty ("precise", true);
            entry->setProperty ("tempo", tempo);
            entry->setProperty ("duration", 237.3);
            entry->setProperty ("stars", juce::Array<juce::var> { 1.3, 2.2, 2.6, 3.1 });
            entry->setProperty ("notes", juce::Array<juce::var> { 577, 1272, 1699, 1963 });
            entry->setProperty ("best", juce::Array<juce::var> { juce::var (best) });
            index->setProperty (BackingLibrary::makeId (song), juce::var (entry));
        }

        return indexFile.replaceWithText (juce::JSON::toString (holder, false, 4));
    };

    // 1. id는 곡 경로(소문자)로 만든다. 이미 만든 반주 파일의 이름이라 달라지면 안 된다.
    expect (idOf (juce::File ("C:\\Music\\Album\\Song One.mp3")) == "705f8f414814b6ea"
                && idOf (juce::File ("c:\\music\\ALBUM\\song one.MP3")) == "705f8f414814b6ea"
                && idOf (juce::File (ko ("D:\\노래\\앨범\\곡 하나.flac"))) == "40bb2d4f7ad6b1af",
            "song ids are made as before");

    const auto album = music.getChildFile ("album");
    const auto one = album.getChildFile ("Song One.mp3");
    const auto two = album.getChildFile ("Song Two.mp3");
    const auto three = album.getChildFile ("Song Three.mp3");
    const auto four = album.getChildFile ("Song Four.mp3");
    const auto unknown = album.getChildFile ("No Backing.mp3");              // 색인에만 있고 반주는 없는 곡
    const auto twinA = music.getChildFile ("a").getChildFile ("Twin.mp3");    // 이름과 크기가 같은 두 곡
    const auto twinB = music.getChildFile ("b").getChildFile ("Twin.mp3");
    const auto stray = folder.getChildFile ("0123abcd.backing.ogg");          // 색인에 없는 반주
    const auto oldPlace = root.getChildFile ("charts").getChildFile (idOf (one) + ".backing.ogg");    // 옛 연주 로그에 적힌 자리 (파일은 없다)

    expect (makeFile (one, 5000) && makeFile (two, 7000) && makeFile (three, 9000) && makeFile (four, 11000) && makeFile (unknown, 13000)
                && makeFile (twinA, 3000) && makeFile (twinB, 3000) && makeFile (stray, 100)
                && makeFile (backingOf (one), 100) && makeFile (backingOf (two), 100) && makeFile (backingOf (three), 100) && makeFile (backingOf (four), 100)
                && makeFile (backingOf (twinA), 100) && makeFile (backingOf (twinB), 100)
                && writeOldIndex ({ { one, 164.7 }, { two, 120.0 }, { three, 0.0 }, { four, 98.0 }, { unknown, 140.0 }, { twinA, 100.0 }, { twinB, 100.0 } }),
            "songs, their backings and an index from the rhythm game are written");

    const auto indexText = indexFile.loadFileAsString();

    // 2. 리듬 게임 때의 색인을 그대로 읽는다.
    {
        BackingLibrary library (root, folder);
        expect (library.getBackingFile (one) == backingOf (one) && library.getBackingFile (unknown) == juce::File()
                    && library.getBackingFile (album.getChildFile ("New.mp3")) == juce::File(),
                "a song's backing is found by the song's path");
        expect (about (library.getTempoHint (one), 164.7) && about (library.getTempoHint (backingOf (one)), 164.7) && about (library.getTempoHint (unknown), 140.0)
                    && library.getTempoHint (three) == 0.0f && library.getTempoHint (album.getChildFile ("New.mp3")) == 0.0f,
                "the tempo kept in the old index is known, for a song and for its backing");

        // 3. 반주 파일은 이름으로 원곡을 알아본다. 옛 연주 로그에 적힌 charts 폴더의 경로도.
        expect (library.getOriginalFile (backingOf (one)) == one && library.getOriginalFile (oldPlace) == one,
                "a backing file is known by its song, at its old place too");
        expect (library.getOriginalFile (one) == one && library.getOriginalFile (stray) == stray && library.getOriginalFile ({}) == juce::File(),
                "other files are left as they are");

        // 4. 옛 자리에 없는 반주는 반주 폴더에서 찾는다.
        const auto gone = root.getChildFile ("charts").getChildFile ("ffff.backing.ogg");
        expect (library.locate (oldPlace) == backingOf (one) && library.locate (backingOf (one)) == backingOf (one) && library.locate (gone) == gone
                    && library.locate (one) == one && library.locate (album.getChildFile ("New.mp3")) == album.getChildFile ("New.mp3"),
                "a backing logged at its old place is found in the backings folder");

        library.poll();
    }

    expect (indexFile.loadFileAsString() == indexText, "reading leaves index.json as it was");

    // 5. 음악 폴더를 옮긴 곡: 이름과 크기가 같은 곡의 반주를 쓰고 색인에 적어 둔다.
    const auto moved = music.getChildFile ("moved");
    const auto movedOne = moved.getChildFile ("Song One.mp3");
    const auto movedTwo = moved.getChildFile ("Song Two.mp3");
    const auto movedThree = moved.getChildFile ("Song Three.mp3");
    const auto movedFour = moved.getChildFile ("Song Four.mp3");
    expect (album.moveFileTo (moved) && movedOne.existsAsFile() && ! one.existsAsFile(), "the album folder is moved");

    {
        BackingLibrary library (root, folder);
        expect (library.getBackingFile (movedOne) == backingOf (one) && about (library.getTempoHint (movedOne), 164.7),
                "a moved song uses the backing and the tempo it had");
        library.poll();    // 저장한다

        const auto saved = readIndex();
        const auto entry = saved[juce::Identifier (idOf (movedOne))];
        expect (entry["chart"].toString() == idOf (one) && entry["file"].toString() == movedOne.getFullPathName()
                    && static_cast<juce::int64> (entry["size"]) == 5000 && about (static_cast<double> (entry["tempo"]), 164.7),
                "the moved song is written down with the backing it uses");

        const auto kept = saved[juce::Identifier (idOf (one))];
        expect (kept["file"].toString() == one.getFullPathName() && static_cast<juce::int64> (kept["size"]) == 5000 && about (static_cast<double> (kept["tempo"]), 164.7)
                    && ! kept.hasProperty ("stars") && ! kept.hasProperty ("best") && saved[juce::Identifier (idOf (unknown))].isObject(),
                "saving keeps every song and drops what only the rhythm game used");
    }

    {
        BackingLibrary library (root, folder);
        expect (library.getBackingFile (movedOne) == backingOf (one) && about (library.getTempoHint (movedOne), 164.7)
                    && library.getOriginalFile (backingOf (one)) == one,
                "read again, the moved song still finds its backing");

        // 6. 이름과 크기가 같은 곡의 반주가 둘이면 어느 것인지 몰라 잇지 않는다.
        const auto twinC = music.getChildFile ("c").getChildFile ("Twin.mp3");
        expect (makeFile (twinC, 3000) && library.getBackingFile (twinC) == juce::File() && library.getBackingFile (twinA) == backingOf (twinA),
                "a song is not given one of two backings that both fit");
    }

    // 7. 프로그램을 둘 켜 두고 저마다 색인에 적어도 서로의 것을 지우지 않는다.
    {
        BackingLibrary first (root, folder), second (root, folder);
        expect (first.getTempoHint (two) > 0.0f && second.getTempoHint (two) > 0.0f, "two programs read the index");
        expect (first.getBackingFile (movedTwo) == backingOf (two) && second.getBackingFile (movedThree) == backingOf (three),
                "each finds a moved song");
        first.poll();
        second.poll();

        const auto saved = readIndex();
        expect (saved[juce::Identifier (idOf (movedTwo))]["chart"].toString() == idOf (two)
                    && saved[juce::Identifier (idOf (movedThree))]["chart"].toString() == idOf (three),
                "two programs saving index.json keep each other's songs");
    }

    // 8. 읽지 못하는 index.json은 남겨 두고 새로 만든다. 색인은 처음 쓸 때 읽는다.
    {
        const juce::String brokenText ("{ \"broken\": ");
        const auto brokenCopies = [&folder]
        {
            juce::Array<juce::File> copies;
            folder.findChildFiles (copies, juce::File::findFiles, false, "index.broken-*.json");
            return copies;
        };

        BackingLibrary writer (root, folder);
        const auto readBefore = writer.getTempoHint (four) > 0.0f;    // 색인을 읽어 둔다
        expect (readBefore && indexFile.replaceWithText (brokenText), "index.json is broken after one program read it");

        BackingLibrary reader (root, folder);
        expect (reader.getBackingFile (one) == backingOf (one) && reader.takeIndexProblem().isEmpty(),
                "a backing is found by its name before the index is read");
        expect (reader.getTempoHint (one) == 0.0f && reader.takeIndexProblem().isNotEmpty() && reader.takeIndexProblem().isEmpty(),
                "a broken index is reported once");
        expect (brokenCopies().size() == 1 && brokenCopies()[0].loadFileAsString() == brokenText, "the broken index is kept");

        // 색인을 읽어 둔 쪽에 새로 적을 것이 생기면, 읽어 둔 것으로 새 파일을 쓴다.
        expect (writer.getBackingFile (movedFour) == backingOf (four), "the other program finds a moved song");
        writer.poll();

        const auto saved = readIndex();
        expect (saved.isObject() && saved[juce::Identifier (idOf (one))].isObject()
                    && saved[juce::Identifier (idOf (movedFour))]["chart"].toString() == idOf (four) && brokenCopies().size() == 1,
                "index.json is written anew from what was read before");
    }

    // 9. 반주 만들기: 드럼 분리 도구가 없으면 까닭을 알리고 끝난다 (root 아래에는 tools/가 없다. 검사에서는 도구를 띄우지 않는다).
    {
        struct Listener final : juce::ChangeListener
        {
            void changeListenerCallback (juce::ChangeBroadcaster*) override    { ++count; }
            int count = 0;
        };

        // 만드는 스레드가 끝낼 때까지 기다린다. 끝난 결과는 poll()이 받는다.
        const auto waitUntilIdle = [] (BackingLibrary& library)
        {
            for (int waited = 0; waited < 10000 && library.getProgress().running; waited += 10)
            {
                juce::Thread::sleep (10);
                library.poll();
            }

            library.poll();
            return ! library.getProgress().running;
        };

        Listener listener;
        BackingLibrary library (root, folder);
        library.addChangeListener (&listener);
        library.makeBacking (movedOne);
        const auto ended = waitUntilIdle (library);
        library.dispatchPendingMessages();

        juce::File song, none;
        const auto error = library.takeResult (song);
        report << "without the separator: " << error << "\n";
        expect (! library.isSeparatorInstalled() && ended && error.isNotEmpty() && song == movedOne,
                "making a backing without the separator ends with the reason");
        expect (library.takeResult (none).isEmpty() && none == juce::File(), "the result is handed over once");
        expect (listener.count == 1, "the end is announced");

        library.makeBacking (movedTwo);
        library.cancel();
        expect (waitUntilIdle (library), "nothing is left running after cancelling");
        library.removeChangeListener (&listener);
    }

    // 10. 반주 저장: OGG로 쓰고, 멈추면 쓰다 만 파일을 남기지 않는다.
    const auto tone = root.getChildFile ("tone.wav");
    juce::Array<juce::File> parts;
    expect (writeSineWav (tone, 1.0, 44100.0) && writeAsOgg (tone, folder.getChildFile ("saved.ogg"))
                && measureAudioFile (folder.getChildFile ("saved.ogg")).first > 0.9,
            "a backing is saved as OGG");
    expect (! writeAsOgg (tone, folder.getChildFile ("stopped.ogg"), [] { return true; }) && ! folder.getChildFile ("stopped.ogg").existsAsFile()
                && folder.findChildFiles (parts, juce::File::findFiles, false, "*.part") == 0,
            "a stopped backing save leaves no file behind");

    // 11. 남은 임시 파일: 정한 때보다 오래된 것만 지운다. 리듬 게임 때의 임시 폴더(hvd-chart-*)도 치운다.
    const auto fakeTemp = root.getChildFile ("temp");
    const auto leftover = fakeTemp.getChildFile ("hvd-backing-0123-4567");
    const auto oldLeftover = fakeTemp.getChildFile ("hvd-chart-0123-4567");
    const auto queue = fakeTemp.getChildFile ("hvd-separator-89ab");
    const auto unrelated = fakeTemp.getChildFile ("other");
    const auto part = folder.getChildFile ("x.backing.ogg.1234.part");
    leftover.getChildFile ("input.wav").create();
    oldLeftover.getChildFile ("input.wav").create();
    queue.createDirectory();
    unrelated.createDirectory();
    part.create();

    BackingLibrary::removeLeftovers (fakeTemp, folder, juce::Time::getCurrentTime() - juce::RelativeTime::hours (1.0));
    expect (leftover.isDirectory() && oldLeftover.isDirectory() && queue.isDirectory() && part.existsAsFile(), "fresh temporary files are kept");

    BackingLibrary::removeLeftovers (fakeTemp, folder, juce::Time::getCurrentTime() + juce::RelativeTime::minutes (1.0));
    expect (! leftover.exists() && ! oldLeftover.exists() && ! queue.exists() && ! part.exists() && unrelated.isDirectory() && backingOf (one).existsAsFile(),
            "old temporary files are removed, backings stay");

    return ok;
}

/** 드럼 빼기: 드럼 뺀 반주가 있는 곡을 원곡과 반주로 오가며 틀어도 구간과 속도가 그대로인지, 드럼을 빼기로 해 두면
    곡을 열 때 반주가 열리는지 본다. 분리 도구는 돌리지 않는다 (반주는 미리 만들어 둔다). */
bool checkDrumless (const juce::File& temp, juce::String& report)
{
    report << "\n[drumless backing]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("drumless");
    const auto kitFolder = root.getChildFile ("kits").getChildFile ("default");
    const auto keymapFile = root.getChildFile ("keymaps").getChildFile ("test.json");
    const auto song = root.getChildFile ("music").getChildFile ("song.wav");
    const auto other = root.getChildFile ("music").getChildFile ("other.wav");
    const auto backingsFolder = root.getChildFile ("backings");
    const auto backing = backingsFolder.getChildFile (BackingLibrary::makeId (song) + ".backing.ogg");

    kitFolder.getChildFile ("samples").createDirectory();
    keymapFile.getParentDirectory().createDirectory();
    song.getParentDirectory().createDirectory();
    backingsFolder.createDirectory();

    auto written = writeSineWav (kitFolder.getChildFile ("samples").getChildFile ("kick.wav"), 0.2, 48000.0)
                && kitFolder.getChildFile ("kit.json").replaceWithText (R"({"name": "small", "pads": [{"id": "kick", "name": "Kick", "samples": ["samples/kick.wav"]}]})")
                && keymapFile.replaceWithText (R"({"name": "test", "tempo": 120, "bindings": [{"key": "Space", "pad": "kick", "velocity": 1.0}]})")
                && writeSineWav (song, 12.0, 44100.0) && writeSineWav (other, 6.0, 44100.0) && writeAsOgg (song, backing);

    // 색인: 반주의 원곡이 어느 파일인지
    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty ("file", song.getFullPathName());
        entry->setProperty ("size", song.getSize());
        auto* index = new juce::DynamicObject();
        index->setProperty (BackingLibrary::makeId (song), juce::var (entry));
        written = written && backingsFolder.getChildFile ("index.json").replaceWithText (juce::JSON::toString (juce::var (index)));
    }

    expect (written, "a song with a drumless backing, and a song without one, are written");

    Session::Options options;
    options.dataRoot = root;
    options.keymapFile = keymapFile;
    options.rememberSettings = false;
    options.startKeyboard = false;
    options.backingsFolder = backingsFolder;

    Session session (options);
    auto& track = session.getTrack();

    expect (session.loadTrack (song).isEmpty() && session.getTrackFile() == song && ! session.isTrackDrumless() && ! session.wantsDrumless(),
            "the song opens as it is");

    // 켜면 같은 곡의 반주로 바뀌고, 구간과 속도는 그대로다. 속도 올리기도 이어진다 (같은 곡이다).
    track.setSpeed (0.8f);
    track.setLoop (2.0, 4.0, true);
    const auto training = session.getLoopTrainer().start (session.getSongFile());
    const auto trainedSpeed = track.getSpeed();

    session.setDrumless (true);
    session.poll();
    expect (session.getTrackFile() == backing && session.isTrackDrumless() && session.getSongFile() == song && session.wantsDrumless(),
            "turning drumless on swaps to the backing of the same song");
    expect (std::abs (track.getSpeed() - trainedSpeed) < 0.001f && track.isLoopEnabled()
                && std::abs (track.getLoopStart() - 2.0) < 1.0e-6 && std::abs (track.getLoopEnd() - 4.0) < 1.0e-6,
            "speed and loop stay through the swap");
    expect (training && session.getLoopTrainer().isOn(), "the speed trainer keeps going through the swap");
    session.getLoopTrainer().stop();

    // 드럼을 빼기로 해 둔 동안에는 곡을 열면 반주가 열린다.
    expect (session.loadTrack (song).isEmpty() && session.getTrackFile() == backing && session.getDrumlessProblem().isEmpty(),
            "with drumless on, opening the song opens its backing");

    // 반주가 없는 곡: 여기에는 분리 도구가 없으므로 원곡이 열리고 까닭이 남는다.
    expect (session.loadTrack (other).isEmpty() && session.getTrackFile() == other && ! session.isTrackDrumless()
                && session.getDrumlessProblem().isNotEmpty(),
            "a song with no backing opens as it is and says why");

    // 끄면 원곡으로 돌아간다.
    session.loadTrack (song);
    track.setLoop (1.0, 3.0, true);
    session.setDrumless (false);
    expect (session.getTrackFile() == song && ! session.isTrackDrumless() && ! session.wantsDrumless()
                && track.isLoopEnabled() && std::abs (track.getLoopStart() - 1.0) < 1.0e-6,
            "turning drumless off swaps back to the song, loop kept");

    // 반주 파일을 바로 열면 그대로 열린다 (옛 연주의 구간 연습).
    expect (session.loadTrack (backing).isEmpty() && session.isTrackDrumless() && session.getSongFile() == song,
            "a backing file opened directly plays as it is");

    return ok;
}

/** 반주의 파형: 곡을 열면 만들어지고(조용한 구간과 큰 구간이 갈린다), 다른 곡이나 그 곡의 드럼 뺀 반주로 바꾸면 지금 트는 것의
    파형이 되고, 곡을 닫으면 없어진다. 진행 막대가 그 파형을 그리는지도 본다. */
bool checkTrackWaveform (const juce::File& temp, juce::String& report)
{
    report << "\n[track waveform]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("waveform");
    const auto kitFolder = root.getChildFile ("kits").getChildFile ("default");
    const auto keymapFile = root.getChildFile ("keymaps").getChildFile ("test.json");
    const auto song = root.getChildFile ("music").getChildFile ("song.wav");
    const auto other = root.getChildFile ("music").getChildFile ("other.wav");
    const auto flat = root.getChildFile ("music").getChildFile ("flat.wav");
    const auto backingsFolder = root.getChildFile ("backings");
    const auto backing = backingsFolder.getChildFile (BackingLibrary::makeId (song) + ".backing.ogg");

    kitFolder.getChildFile ("samples").createDirectory();
    keymapFile.getParentDirectory().createDirectory();
    song.getParentDirectory().createDirectory();
    backingsFolder.createDirectory();

    // 곡: 2초씩 조용하게(0.05), 크게(0.8), 무음. 그 곡의 드럼 뺀 반주로는 크기가 고른(0.25) 소리를 둔다.
    auto written = writeSineWav (kitFolder.getChildFile ("samples").getChildFile ("kick.wav"), 0.2, 48000.0)
                && kitFolder.getChildFile ("kit.json").replaceWithText (R"({"name": "small", "pads": [{"id": "kick", "name": "Kick", "samples": ["samples/kick.wav"]}]})")
                && keymapFile.replaceWithText (R"({"name": "test", "tempo": 120, "bindings": [{"key": "Space", "pad": "kick", "velocity": 1.0}]})")
                && writeSineWav (song, { 0.05f, 0.8f, 0.0f }, 2.0, 44100.0) && writeSineWav (other, 5.0, 44100.0)
                && writeSineWav (flat, { 0.25f }, 6.0, 44100.0) && writeAsOgg (flat, backing);

    {
        auto* entry = new juce::DynamicObject();
        entry->setProperty ("file", song.getFullPathName());
        entry->setProperty ("size", song.getSize());
        auto* index = new juce::DynamicObject();
        index->setProperty (BackingLibrary::makeId (song), juce::var (entry));
        written = written && backingsFolder.getChildFile ("index.json").replaceWithText (juce::JSON::toString (juce::var (index)));
    }

    expect (written, "a song with a quiet, a loud and a silent part, its backing, and another song are written");

    Session::Options options;
    options.dataRoot = root;
    options.keymapFile = keymapFile;
    options.rememberSettings = false;
    options.startKeyboard = false;
    options.backingsFolder = backingsFolder;

    Session session (options);

    // 곡의 from ~ to (0 ~ 1) 사이 칸들의 꼭대기 가운데 가장 작은 것과 큰 것
    using Wave = std::shared_ptr<const hvd::TrackWaveform>;

    const auto lowest = [] (const Wave& wave, double from, double to)
    {
        const auto count = static_cast<double> (wave->size());
        return *std::min_element (wave->peaks.begin() + static_cast<int> (from * count), wave->peaks.begin() + static_cast<int> (to * count));
    };

    const auto highest = [] (const Wave& wave, double from, double to)
    {
        return hvd::TrackWaveform::highestBetween (wave->peaks, from, to);
    };

    const auto isSong = [&lowest, &highest] (const Wave& wave)
    {
        return wave != nullptr && wave->size() == 4000 && std::abs (wave->seconds - 6.0) < 0.01
            && lowest (wave, 0.02, 0.31) > 0.04f && highest (wave, 0.02, 0.31) < 0.06f      // 조용한 구간
            && lowest (wave, 0.36, 0.64) > 0.75f && highest (wave, 0.36, 0.64) < 0.81f      // 큰 구간
            && highest (wave, 0.69, 0.98) == 0.0f                                           // 무음
            && std::abs (wave->highestPeak - 0.8f) < 0.01f;
    };

    expect (session.getTrackWaveform() == nullptr, "no waveform while no track is open");

    const auto opened = session.loadTrack (song).isEmpty();
    const auto songWave = session.getTrackWaveform();
    expect (opened && songWave != nullptr && songWave->size() == 4000 && std::abs (songWave->seconds - 6.0) < 0.01,
            "opening a track makes its waveform");
    expect (isSong (songWave), "the quiet, loud and silent parts are told apart");

    if (songWave != nullptr)
    {
        auto levelsBelowPeaks = true;

        for (std::size_t bin = 0; bin < songWave->size(); ++bin)
            levelsBelowPeaks = levelsBelowPeaks && songWave->levels[bin] <= songWave->peaks[bin] + 1.0e-6f;

        expect (levelsBelowPeaks && hvd::TrackWaveform::highestBetween (songWave->levels, 0.36, 0.64) > 0.4f, "the average level sits inside the peaks");
    }

    // 다른 곡을 열면 그 곡의 파형으로 바뀐다. 앞의 것은 들고 있는 쪽이 놓을 때까지 그대로다.
    session.loadTrack (other);
    const auto otherWave = session.getTrackWaveform();
    expect (otherWave != nullptr && otherWave != songWave && std::abs (otherWave->seconds - 5.0) < 0.01
                && lowest (otherWave, 0.0, 1.0) > 0.45f && highest (otherWave, 0.0, 1.0) < 0.51f && isSong (songWave),
            "another track brings its own waveform");

    // 드럼 빼기로 원곡과 반주를 바꿔 틀면 지금 트는 것의 파형이 된다.
    session.loadTrack (song);
    session.setDrumless (true);
    session.poll();
    const auto backingWave = session.getTrackWaveform();
    expect (session.isTrackDrumless() && backingWave != nullptr && std::abs (backingWave->seconds - 6.0) < 0.05
                && lowest (backingWave, 0.05, 0.95) > 0.2f && highest (backingWave, 0.05, 0.95) < 0.3f,
            "swapping to the drumless backing shows the backing's waveform");

    session.setDrumless (false);
    expect (! session.isTrackDrumless() && session.getTrackWaveform() != backingWave && isSong (session.getTrackWaveform()),
            "swapping back shows the song's again");

    // 진행 막대: 큰 구간에서 파형이 높게, 조용한 구간에서 낮게 그려진다. 지나온 쪽과 남은 쪽은 색이 다르다.
    // 그 곡의 악보(0.5초부터 2초마다 한 마디)도 두어 마디선이 파형 위에 함께 그려지게 한다.
    // (곡의 길이는 오디오 스레드가 곡을 받아야 정해지므로, 장치 없이도 그려지게 여기서 준다.)
    {
        hvd::Score score;
        score.tempo = hvd::TempoMap (120.0, 0.5);
        score.songFile = song.getFullPathName().toStdString();
        score.songSize = song.getSize();
        score.numBars = 2;
        session.addScore (std::move (score), "waveform");

        TrackBar bar;
        bar.setSize (600, 64);
        bar.update (session);
        bar.setState (0.0, 6.0, 0.0, 0.0, false);
        auto image = bar.createComponentSnapshot (bar.getLocalBounds(), true, 1.0f);

        const auto drawnIn = [&image] (int x)    // 그 세로줄에서 바탕과 다른 화소의 수
        {
            auto count = 0;

            for (int y = 0; y < image.getHeight(); ++y)
                count += image.getPixelAt (x, y) != ui::theme().surfaceSunken ? 1 : 0;

            return count;
        };

        const auto quiet = drawnIn (100), loud = drawnIn (300), silent = drawnIn (500);
        report << "bar columns drawn: quiet " << quiet << ", loud " << loud << ", silent " << silent << " of " << image.getHeight() << " px\n";
        expect (bar.hasWaveform() && loud > 40 && quiet < loud / 4 && quiet >= silent && silent >= 1,
                "the progress bar draws the waveform taller where the track is louder");
        expect (session.isTrackOfScore() && drawnIn (50) == image.getHeight(), "the bar lines of the song's score are drawn over it");

        bar.setState (3.0, 6.0, 0.0, 0.0, false);
        image = bar.createComponentSnapshot (bar.getLocalBounds(), true, 1.0f);
        expect (image.getPixelAt (260, 32) != image.getPixelAt (340, 32) && image.getPixelAt (260, 12) != image.getPixelAt (340, 12),
                "the played side and the rest are drawn in different colours");

        // 재생 중에는 재생선이 지나간 곳만 다시 그린다. 그곳만 다시 그린 그림이 통째로 그린 그림과 같아야 한다.
        // 가운데(파형의 큰 구간, 반복 구간의 시작 2.45초, 마디선 2.5초가 든 곳)와 둥근 양 끝에서, 화면 배율마다 본다.
        const auto sameImage = [] (const juce::Image& first, const juce::Image& second)
        {
            if (first.getBounds() != second.getBounds() || first.getFormat() != second.getFormat())
                return false;

            const juce::Image::BitmapData a (first, juce::Image::BitmapData::readOnly), b (second, juce::Image::BitmapData::readOnly);
            const auto lineBytes = static_cast<std::size_t> (a.width) * static_cast<std::size_t> (a.pixelStride);

            for (int y = 0; y < a.height; ++y)
                if (std::memcmp (a.getLinePointer (y), b.getLinePointer (y), lineBytes) != 0)
                    return false;

            return true;
        };

        struct Move { double from, to; };
        auto patchedRight = true;

        for (const auto scale : { 1.0f, 1.25f, 1.5f, 2.0f })
        {
            for (const auto move : { Move { 2.4, 2.6 }, Move { 0.0, 0.03 }, Move { 5.96, 6.0 } })
            {
                bar.setState (move.from, 6.0, 2.45, 4.5, true);
                auto patched = bar.createComponentSnapshot (bar.getLocalBounds(), true, scale);
                const auto crossed = bar.areaBetween (move.from, move.to).getIntersection (bar.getLocalBounds());
                bar.setState (move.to, 6.0, 2.45, 4.5, true);
                const auto whole = bar.createComponentSnapshot (bar.getLocalBounds(), true, scale);
                const auto changed = ! sameImage (patched, whole);

                // 창에서는 그 자리에 깔린 화면이 먼저 다시 그려진다. 여기서는 비운다.
                patched.clear ((crossed.toFloat() * scale).getSmallestIntegerContainer());

                {
                    juce::Graphics g (patched);
                    g.addTransform (juce::AffineTransform::scale (scale));
                    g.reduceClipRegion (crossed);
                    bar.paintEntireComponent (g, true);
                }

                if (! (changed && crossed.getWidth() < 60 && sameImage (patched, whole)))
                {
                    patchedRight = false;
                    report << "not the same picture: scale " << scale << ", playhead from " << move.from << " s to " << move.to << " s\n";
                }
            }
        }

        expect (patchedRight, "repainting only what the playhead crossed gives the same picture as painting the bar whole");

        // 그리는 데 걸리는 시간 (재생 중에는 재생선이 지나간 곳만 다시 그린다. 이것은 통째로 그릴 때다)
        const auto paintStart = juce::Time::getMillisecondCounterHiRes();

        for (int i = 0; i < 20; ++i)
            image = bar.createComponentSnapshot (bar.getLocalBounds(), true, 1.0f);

        report << "bar painted whole (600 x 64): " << juce::String ((juce::Time::getMillisecondCounterHiRes() - paintStart) / 20.0, 2) << " ms\n";

        // 곡을 닫으면 파형도 없어진다.
        session.unloadTrack();
        bar.update (session);
        expect (session.getTrackWaveform() == nullptr && ! bar.hasWaveform(), "closing the track clears the waveform");
    }

    // 파형을 만드는 데 걸리는 시간: 곡을 열 때 화면 스레드에서 곡을 한 번 훑는다 (곡 파일을 읽는 시간에 더해진다).
    {
        hvd::TrackData longTrack;
        longTrack.samples.resize (static_cast<std::size_t> (240 * 44100) * 2);
        auto seed = 12345u;

        for (auto& sample : longTrack.samples)
            sample = static_cast<std::int16_t> ((seed = seed * 1664525u + 1013904223u) >> 16);

        const auto start = juce::Time::getMillisecondCounterHiRes();
        const auto wave = hvd::makeTrackWaveform (longTrack);
        report << "waveform of a 4 min track: " << juce::String (juce::Time::getMillisecondCounterHiRes() - start, 1) << " ms ("
               << static_cast<int> (wave.size()) << " bins)\n";
    }

    return ok;
}

/** 프로그램에 물려 있는 키 배열 파일을 밖에서 고쳐 보고, 고치기 전의 내용이 남는지와 그것으로 되돌아가는지 본다.
    (자체 검사의 키 배열은 임시 폴더에 따로 만든 것이나 --keymap 파일의 사본이라 사용자의 파일은 건드리지 않는다.) */
bool checkBackupRoundTrip (Session& session, juce::String& report)
{
    report << "\n[backup and restore]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto file = session.getKeymapFile();
    const auto before = file.loadFileAsString();
    const auto changed = before.replace ("\"tempo\": 120", "\"tempo\": 121");

    expect (changed != before && file.replaceWithData (changed.toRawUTF8(), changed.getNumBytesAsUTF8()), "keymap file changed from outside");
    session.reloadKeymap();    // 화면 타이머가 파일이 바뀐 것을 알아챘을 때 부르는 것과 같은 길

    auto entries = session.getBackups().list (file);
    expect (entries.size() == 1 && entries.front().file.loadFileAsString() == before, "the content before the change was kept");
    expect (std::abs (session.getEngine().getTempo() - 121.0f) < 0.01f, "the changed file is in use");

    expect (! entries.empty() && session.restoreKeymapBackup (entries.front().file).isEmpty(), "restored from the backup");
    expect (file.loadFileAsString() == before, "the file is back to what it was");
    expect (std::abs (session.getEngine().getTempo() - 120.0f) < 0.01f, "the restored file is in use");

    entries = session.getBackups().list (file);
    expect (entries.size() == 2 && entries.front().file.loadFileAsString() == changed, "the state before the restore was kept too");

    return ok;
}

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

/** 작은 킷과 키 배열을 임시 폴더에 만들어 세션을 따로 열고, 사용자의 파일을 지키는 일들을 본다.
    - 읽지 못하는 킷은 고르지 않고, 읽지 못한 파일을 화면에서 고쳐도 예전 내용으로 덮지 않고, 킷을 다시 읽어도 키가 죽지 않는다.
    - 한 번에 많이 바꾸는 동작 바로 앞의 상태는 20초 규칙과 상관없이 백업으로 남는다. */
bool checkSmallKitFiles (const juce::File& temp, juce::String& report)
{
    report << "\n[unreadable kit and keymap]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("unreadable");
    const auto kitFolder = root.getChildFile ("kits").getChildFile ("default");
    const auto kitFile = kitFolder.getChildFile ("kit.json");
    const auto brokenKitFile = root.getChildFile ("kits").getChildFile ("broken").getChildFile ("kit.json");
    const auto keymapFile = root.getChildFile ("keymaps").getChildFile ("test.json");
    const auto brokenKeymapFile = root.getChildFile ("keymaps").getChildFile ("broken.json");

    const juce::String kitText (R"({"name": "small", "pads": [{"id": "kick", "name": "Kick", "samples": ["samples/kick.wav"]}]})");
    const juce::String brokenKitText (R"({"name": "broken", "pads": [)");
    const juce::String keymapText (R"({"name": "test", "tempo": 120, "bindings": [{"key": "Space", "pad": "kick", "velocity": 1.0}]})");
    const auto brokenKeymapText = keymapText.dropLastCharacters (1);
    const auto brokenOwnKitText = kitText.dropLastCharacters (1);

    kitFolder.getChildFile ("samples").createDirectory();
    brokenKitFile.getParentDirectory().createDirectory();
    keymapFile.getParentDirectory().createDirectory();
    expect (writeSineWav (kitFolder.getChildFile ("samples").getChildFile ("kick.wav"), 0.2, 48000.0)
                && kitFile.replaceWithText (kitText) && brokenKitFile.replaceWithText (brokenKitText) && keymapFile.replaceWithText (keymapText)
                && brokenKeymapFile.replaceWithText (brokenKeymapText),
            "a small kit and a keymap, and a broken one of each, are written");

    Session::Options options;
    options.dataRoot = root;
    options.keymapFile = keymapFile;
    options.rememberSettings = false;
    options.startKeyboard = false;
    options.backingsFolder = root.getChildFile ("backings");
    options.backupsFolder = root.getChildFile ("backups");

    Session session (options);
    expect (session.getKit() != nullptr && session.getMapping() != nullptr, "the small kit and the keymap are in use");

    // 1. 키 배열 파일이 밖에서 깨지면, 킷을 다시 읽어도 키가 살아 있고, 화면에서 고쳐도 그 파일을 덮지 않는다.
    keymapFile.replaceWithText (brokenKeymapText);
    session.reloadKeymap();
    session.reloadKit();
    const auto space = hvd::keyFromName ("Space");
    expect (space && session.getMapping() != nullptr && ! session.getMapping()->onPress[*space].empty(), "keys still play after the kit is read again");

    session.getKeymapDocument().setBindingProperty (0, "note", "edited after a failed read");
    session.markKeymapEdited();
    session.poll();
    expect (keymapFile.loadFileAsString() == brokenKeymapText, "an edit does not write over a keymap file that cannot be read");

    keymapFile.replaceWithText (keymapText);
    session.reloadKeymap();
    session.getKeymapDocument().setBindingProperty (0, "note", "edited after the file was fixed");
    session.markKeymapEdited();
    session.poll();
    expect (keymapFile.loadFileAsString().contains ("edited after the file was fixed"), "an edit is saved again once the keymap file reads");

    // 2. 읽지 못하는 킷·키 배열을 고르면 지금 것을 그대로 쓴다. 설정도 바꾸지 않는다 (다음에 킷 없이 켜지지 않게).
    //    실패는 부른 쪽에 돌려주고, 지금 킷의 경고 띠에는 남기지 않는다.
    const auto mentionsBroken = [&session] { return session.getMessages().joinIntoString ("\n").contains ("broken"); };

    const auto kitError = session.selectKit ("broken");
    expect (session.getKitFolderName() == "default" && session.getSetting ("kit", "default").toString() == "default",
            "a kit that cannot be read is not selected");
    expect (session.getKit() != nullptr && session.getMapping() != nullptr && kitError.contains ("broken") && ! mentionsBroken(),
            "the kit in use keeps playing and the failure is reported once");

    const auto keymapSetting = session.getSetting ("keymap", {}).toString();
    const auto keymapError = session.selectKeymap ("broken");
    expect (session.getKeymapFile() == keymapFile && session.getSetting ("keymap", {}).toString() == keymapSetting,
            "a keymap that cannot be read is not selected");
    expect (space && session.getMapping() != nullptr && ! session.getMapping()->onPress[*space].empty() && keymapError.contains ("broken") && ! mentionsBroken(),
            "the keymap in use keeps playing and the failure is reported once");

    // 3. 지금 킷 파일이 밖에서 깨지면, 화면에서 고쳐도 그 파일을 덮지 않는다. 고쳐 놓으면 다시 저장된다.
    kitFile.replaceWithText (brokenOwnKitText);
    session.reloadKit();    // 화면 타이머가 파일이 바뀐 것을 알아챘을 때와 같은 길
    session.setPadValue (0, "volume", 0.25);
    expect (! session.saveKit (false) && kitFile.loadFileAsString() == brokenOwnKitText, "an edit does not write over a kit file that cannot be read");
    expect (session.getKit() != nullptr && session.getMapping() != nullptr, "the kit read before keeps playing");

    kitFile.replaceWithText (kitText);
    session.reloadKit();
    session.setPadValue (0, "volume", 0.25);
    expect (session.saveKit (false) && kitFile.loadFileAsString().contains ("0.25"), "an edit is saved again once the kit file reads");

    // 킷을 읽은 뒤(읽는 사이 포함) 밖에서 바뀐 파일에 화면의 편집을 저장하면, 저장한 파일을 다시 읽어 소리도 파일과 맞춘다.
    const auto* kitBefore = session.getKit();
    kitFile.setLastModificationTime (kitFile.getLastModificationTime() + juce::RelativeTime::seconds (2.0));
    session.setPadValue (0, "volume", 0.3);
    expect (session.saveKit (false) && session.getKit() != kitBefore && kitFile.loadFileAsString().contains ("0.3"),
            "an edit saved over a kit file changed from outside is read again");

    // 4. 한 번에 많이 바꾸는 동작(여기서는 이펙트 초기화) 바로 앞의 상태는, 바로 전 백업과 20초 안이라도 남는다.
    report << "\n[backup before a big change]\n";
    const auto& backups = session.getBackups();
    const auto isRecent = [] (const std::vector<FileBackups::Entry>& entries)
    {
        return ! entries.empty() && (juce::Time::getCurrentTime() - entries.front().time).inSeconds() < 20.0;
    };

    session.setPadValue (0, "volume", 0.5);
    session.saveKit (false);
    session.setPadValue (0, "volume", 0.75);
    session.saveKit (false);
    const auto beforeReset = kitFile.loadFileAsString();
    expect (isRecent (backups.list (kitFile)) && backups.list (kitFile).front().file.loadFileAsString() != beforeReset,
            "the last kit edit has no backup yet (a backup was kept less than 20 seconds ago)");

    session.keepKitBackup();
    session.setFx ({});
    session.saveKit (false);
    expect (kitFile.loadFileAsString() != beforeReset && backups.list (kitFile).front().file.loadFileAsString() == beforeReset,
            "the kit right before a reset is kept");

    // 키 배열: 아직 저장하지 않은 편집까지 남는다 (편집하고 바로 키 동작을 지운 경우).
    session.getKeymapDocument().setBindingProperty (0, "note", "edited right before removal");
    session.markKeymapEdited();
    expect (isRecent (backups.list (keymapFile)), "a keymap backup was kept less than 20 seconds ago");

    session.keepKeymapBackup();
    session.getKeymapDocument().removeBinding (0);
    session.markKeymapEdited();
    session.poll();
    const auto keymapBackups = backups.list (keymapFile);
    expect (! keymapFile.loadFileAsString().contains ("Space") && ! keymapBackups.empty()
                && keymapBackups.front().file.loadFileAsString().contains ("edited right before removal"),
            "the keymap right before a removal is kept, with the edit not yet saved");

    // 5. 복제는 숨긴 폴더에 다 복사한 뒤 이름을 바꾼다. 도중에 꺼져 남은 숨긴 폴더는 목록에 나오지 않고 다음 복제가 지운다.
    report << "\n[kit duplicate]\n";
    const auto kitsFolder = root.getChildFile ("kits");
    const auto leftover = kitsFolder.getChildFile (".copying");
    leftover.createDirectory();
    leftover.getChildFile ("kit.json").replaceWithText (kitText);
    const auto halfCopyListed = session.getKitFolderNames().contains (".copying");

    expect (! halfCopyListed && session.duplicateKit ("small copy").isEmpty() && session.getKitFolderName() == "small copy"
                && kitsFolder.getChildFile ("small copy").getChildFile ("samples").getChildFile ("kick.wav").existsAsFile() && ! leftover.exists(),
            "a kit is copied whole under its name, and a half-done copy is not listed");

    return ok;
}

/** 연습 기록: 아는 내용의 로그를 로그 기록기로 직접 써 놓고, 연주로 제대로 읽히는지와 박자가 맞게 재지는지 본다.
    타격은 grid(그 곡의 박 격자)의 박에 놓는다. songLength는 로그에 적을 곡 길이(초)다.
    로그는 folder에 남긴다 (연습 기록 화면이 이어서 읽는다). */
bool checkPracticeLog (const juce::File& folder, const juce::File& song, const hvd::TempoMap& grid, double songLength, juce::String& report)
{
    report << "\n[practice log]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto beat = [&grid] (int number) { return grid.secondsAt (static_cast<double> (number)); };

    const auto before = folder.findChildFiles (juce::File::findFiles, false, "play-*.jsonl");

    PlayLog log;
    log.start (folder);
    expect (log.begin(), "a log file for the practice check was made");
    const auto file = log.getFile();

    auto clock = 100.0;    // 로그의 시각(초). 곡의 위치와는 따로 흐른다
    const auto hit = [&log, &clock] (const char* pad, const char* source, const char* key, double songSeconds)
    {
        PlayLog::Line line (clock, "hit");
        line.text ("pad", pad).number ("v", 0.9, 3).text ("src", source);

        if (key != nullptr)
            line.text ("key", key);

        if (songSeconds > -1000.0)
            line.number ("song", songSeconds, 4);

        log.write (line);
    };

    log.write (PlayLog::Line (clock, "start").integer ("version", 1).text ("time", "2026-11-25T21:00:00.000+09:00"));
    hit ("snare", "key", "KeyD", -2000.0);    // 곡 없이 친 것: 연주에 들지 않는다
    log.write (PlayLog::Line (clock, "track").text ("file", song.getFullPathName()).number ("length", songLength, 3));
    log.write (PlayLog::Line (clock, "play").number ("song", 0.0, 4).number ("speed", 1.0, 3));

    // 첫 연주: 박마다 10ms 늦게 서른 번 (키보드와 마우스를 번갈아), 프로그램이 대신 친 것 셋, 키를 누르고 있어 이어진 연타 다섯
    const char* const pads[] = { "kick", "snare", "hihat_closed" };

    for (int i = 0; i < 30; ++i)
    {
        clock += 0.5;
        hit (pads[i % 3], i % 2 == 0 ? "key" : "mouse", i % 2 == 0 ? "KeyX" : nullptr, beat (i + 4) + 0.010);
    }

    for (int i = 0; i < 3; ++i)
        hit ("kick", "auto", nullptr, beat (i + 4));

    for (int i = 0; i < 5; ++i)
    {
        clock += 0.06;
        hit ("crash1", "key", "KeyE", beat (35) + 0.06 * i);
    }

    // 곡을 처음으로 되감아 다시 틀면 새 연주다. 이번에는 절반 속도로, 박마다 곡의 시간으로 10ms 빠르게(실제로는 20ms) 스물다섯 번.
    clock += 1.0;
    log.write (PlayLog::Line (clock, "pause").number ("song", beat (36), 4).number ("speed", 1.0, 3));
    log.write (PlayLog::Line (clock, "play").number ("song", 0.0, 4).number ("speed", 0.5, 3));

    for (int i = 0; i < 25; ++i)
    {
        clock += 1.0;
        hit ("snare", "key", "KeyD", beat (i + 4) - 0.010);
    }

    log.stop();

    const auto takes = readPracticeTakes (file);
    expect (takes.size() == 2, "the log reads as two takes (the song was restarted)");

    if (takes.size() != 2)
        return false;

    const auto& first = takes[0];
    const auto& second = takes[1];

    expect (first.song == song && first.track == song && ! first.fromGame, "the take knows its song");
    expect (first.numPlayed == 35 && first.numByKey == 20 && first.numByMouse == 15, "hits are counted by how they were played");
    expect (first.numRolled == 4 && first.hits.size() == 31, "hits of a held key are left out of the timing, hits by the program are not counted");
    expect (std::abs (first.time.toMilliseconds() - juce::Time::fromISO8601 ("2026-11-25T21:00:00.000+09:00").toMilliseconds() - 500) < 5,
            "the take knows when it was played");

    const auto firstReport = hvd::analysePractice (first.hits, grid);
    const auto secondReport = hvd::analysePractice (second.hits, grid);
    report << "first take: median " << juce::String (firstReport.all.medianMs, 1) << " ms, within " << juce::String (hvd::PracticeReport::tightMs, 0) << " ms " << juce::String (firstReport.all.withinPercent, 0)
           << "%, sections " << static_cast<int> (firstReport.sections.size()) << "; second take: median " << juce::String (secondReport.all.medianMs, 1)
           << " ms at speed " << juce::String (second.slowestSpeed, 2) << "\n";

    expect (std::abs (firstReport.all.medianMs - 10.0f) < 1.0f && firstReport.all.withinPercent > 90.0f, "ten milliseconds late reads as ten milliseconds late");
    expect (second.numPlayed == 25 && std::abs (second.slowestSpeed - 0.5f) < 0.01f, "the second take was played at half speed");
    expect (std::abs (secondReport.all.medianMs + 20.0f) < 1.0f, "at half speed, ten milliseconds of the song early is twenty milliseconds early");
    expect (firstReport.sections.size() >= 2, "the take is split into sections of the song");

    // 곡의 구간을 로그의 시각으로 바꾸기 (구간만 영상으로 만들 때)
    double wholeStart = 0.0, wholeEnd = 0.0, partStart = 0.0, partEnd = 0.0;
    expect (logRangeOf (first, first.firstSeconds, first.lastSeconds, wholeStart, wholeEnd)
            && std::abs (wholeStart - first.logStartSeconds) < 0.001 && std::abs (wholeEnd - first.logEndSeconds) < 0.001,
            "the whole song range of a take maps to its whole time in the log");

    if (firstReport.sections.size() >= 2)
    {
        const auto& section = firstReport.sections[1];
        expect (logRangeOf (first, section.startSeconds, section.endSeconds, partStart, partEnd)
                && partStart > wholeStart && partEnd <= wholeEnd + 0.5 && partEnd > partStart,
                "a section of the song maps to a part of the take in the log");
    }

    expect (! logRangeOf (first, first.lastSeconds + 100.0, first.lastSeconds + 110.0, partStart, partEnd), "a range nobody played in has no place in the log");

    const auto after = folder.findChildFiles (juce::File::findFiles, false, "play-*.jsonl");
    expect (after.size() == before.size() + 1, "the check left one more log in the folder");
    return ok;
}

/** 연습 기록 (version 3부터의 로그): 이어서 낸 타격(gen)만 박자에서 빼고, 사람이 같은 키로 빠르게 두 번 친 것은 센다.
    그 전 로그는 같은 키·패드가 0.09초 안에 잇따르면 이어진 타격으로 짐작한다 (checkPracticeLog). 로그는 folder에 남긴다. */
bool checkPracticeLogGenerated (const juce::File& folder, const juce::File& song, const hvd::TempoMap& grid, double songLength, juce::String& report)
{
    report << "\n[practice log with generated hits]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    PlayLog log;
    log.start (folder);
    expect (log.begin(), "a log file for the check was made");
    const auto file = log.getFile();

    auto clock = 100.0;
    const auto hit = [&log, &clock] (double songSeconds, bool generated)
    {
        PlayLog::Line line (clock, "hit");
        line.text ("pad", "snare").number ("v", 0.9, 3).text ("src", "key").text ("key", "KeyD").number ("song", songSeconds, 4);

        if (generated)
            line.integer ("gen", 1);

        log.write (line);
    };

    log.write (PlayLog::Line (clock, "start").integer ("version", 3).text ("time", "2026-12-02T21:00:00.000+09:00"));
    log.write (PlayLog::Line (clock, "track").text ("file", song.getFullPathName()).number ("length", songLength, 3));
    log.write (PlayLog::Line (clock, "play").number ("song", 0.0, 4).number ("speed", 1.0, 3));

    // 박마다 스물네 번, 그 가운데 네 번은 같은 키를 60ms 뒤에 한 번 더 (사람이 빨리 두 번 친 것).
    // 그리고 키를 누르고 있어 이어진 타격 여섯 번 (gen).
    for (int i = 0; i < 24; ++i)
    {
        clock += 0.5;
        const auto beat = grid.secondsAt (static_cast<double> (i + 4));
        hit (beat, false);

        if (i % 6 == 0)
        {
            clock += 0.06;
            hit (beat + 0.06, false);
        }
    }

    for (int i = 0; i < 6; ++i)
    {
        clock += 0.07;
        hit (grid.secondsAt (30.0) + 0.07 * i, i > 0);
    }

    log.stop();

    const auto takes = readPracticeTakes (file);
    expect (takes.size() == 1, "the log reads as one take");

    if (takes.size() != 1)
        return false;

    report << "played " << takes[0].numPlayed << ", generated " << takes[0].numRolled << ", timed " << static_cast<int> (takes[0].hits.size()) << "\n";
    expect (takes[0].numPlayed == 34 && takes[0].numRolled == 5 && takes[0].hits.size() == 29,
            "only hits marked as generated are left out of the timing, quick presses by hand stay");
    return ok;
}

/** 문제 띠와 설정 창의 문구: 한국어로, 전체 경로와 파일 속 키 이름 없이. 샘플 폴더를 옮겨 파일이 없으면 "파일 없음"으로,
    까닭마다 한 줄로 알린다. 띠의 줄이 잘려도 툴팁으로 전부 읽힌다. 메인 화면을 만든 뒤에 부른다 (설정 창 문구). */
bool checkProblemText (const juce::File& temp, juce::String& report)
{
    report << "\n[problem text]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    // 샘플 폴더를 옮겨 버린 킷 (프리셋이 쓰는 ../default 폴더가 없어진 것과 같다)
    const auto folder = temp.getChildFile ("moved-kit");
    folder.createDirectory();
    const auto kitFile = folder.getChildFile ("kit.json");
    kitFile.replaceWithText (R"({"name": "moved", "pads": [
        {"id": "kick", "name": "Kick", "samples": ["../gone/kick_1.wav", "../gone/kick_2.wav"]},
        {"id": "snare", "name": "Snare", "samples": ["../gone/snare_1.wav"]}]})");

    const auto kit = loadKit (kitFile);
    const auto kitText = kit.warnings.joinIntoString (" / ");
    report << "kit warnings: " << kitText << "\n";
    expect (kit.kit != nullptr && kit.warnings.contains (ko ("샘플 3개: 파일 없음 (kick_1.wav 등)")),
            "missing samples are told as missing files, in one line");
    expect (kit.warnings.contains (ko ("Kick: 낼 소리가 없음")), "pads are told by their names");
    expect (! kitText.contains ("gone") && ! kitText.contains (temp.getFullPathName()), "kit warnings carry no folder paths");

    const auto missing = loadKit (temp.getChildFile ("no-kit").getChildFile ("kit.json"));
    expect (missing.kit == nullptr && missing.error == ko ("kit.json이 없음: no-kit"), "a missing kit file is told by its folder name");

    // 키 배열: 화면의 키 이름으로
    hvd::MappingSpec spec;
    hvd::BindingSpec binding;
    binding.key = "KeyP";
    binding.pads = { "no_such_pad" };
    spec.bindings.push_back (binding);

    std::vector<std::string> warnings;
    hvd::resolveMapping (spec, *kit.kit, warnings);
    const auto keyText = warnings.empty() ? juce::String() : fromUtf8 (warnings.front());
    report << "keymap warning: " << keyText << "\n";
    expect (keyText.startsWith (ko ("P 키: ")) && ! keyText.contains ("KeyP"), "keymap warnings name the key as it is shown");

    // 띠가 좁아 잘린 줄도 툴팁으로 읽는다
    NoticeBand band;
    band.setLines ({ keyText, kitText });
    expect (band.getTooltip().contains (keyText) && band.getTooltip().contains (kitText), "the problem band shows every line in full as a tooltip");

    // 설정 창 (JUCE의 장치 고르기) 문구
    expect (TRANS ("Audio buffer size:") == ko ("버퍼 크기") && TRANS ("Active MIDI inputs:") == ko ("MIDI 입력"),
            "the audio settings speak Korean");

    folder.deleteRecursively();
    return ok;
}

/** 연습 기록: 곡을 옮긴 줄(seek)로 연주를 나누는지 본다. 구간 반복이 돌아간 것은 같은 연주이고, 사람이 5초 넘게
    되감은 것은 새 연주다. "loop"가 없는 옛 로그는 전처럼 멈췄다 다시 틀 때만 나뉜다. 로그는 folder에 둔다. */
bool checkPracticeSeeks (const juce::File& folder, juce::String& report)
{
    report << "\n[practice log seeks]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    // marked가 false이면 2026-12-02 전의 로그처럼 이동 줄에 "loop"를 적지 않는다.
    const auto writeLog = [&folder] (bool marked)
    {
        PlayLog log;
        log.start (folder.getChildFile (marked ? "marked" : "old"));

        if (! log.begin())
            return juce::File();

        auto clock = 100.0;
        const auto hits = [&log, &clock] (double fromSong, int count)
        {
            for (int i = 0; i < count; ++i)
            {
                clock += 1.0;
                log.write (PlayLog::Line (clock, "hit").text ("pad", "snare").number ("v", 0.9, 3).text ("src", "key")
                                                       .text ("key", "KeyD").number ("song", fromSong + i, 4));
            }
        };
        const auto seek = [&log, &clock, marked] (double from, double to, bool looped)
        {
            PlayLog::Line line (clock + 0.5, "seek");
            line.number ("song", to, 4).number ("from", from, 4);

            if (marked)
                line.flag ("loop", looped);

            log.write (line);
        };

        log.write (PlayLog::Line (clock, "start").integer ("version", 2).text ("time", "2026-12-02T21:00:00.000+09:00"));
        log.write (PlayLog::Line (clock, "track").text ("file", folder.getChildFile ("song.wav").getFullPathName()).number ("length", 240.0, 3));
        log.write (PlayLog::Line (clock, "play").number ("song", 0.0, 4).number ("speed", 1.0, 3));
        hits (10.0, 25);                   // 10 ~ 34초
        seek (35.0, 20.0, true);           // 반복 구간이 돌아감: 같은 연주
        hits (20.0, 25);                   // 20 ~ 44초
        seek (45.0, 0.0, false);           // [처음으로]: 새 연주
        hits (0.0, 25);                    // 0 ~ 24초
        seek (25.0, 21.0, false);          // 4초만 되감음: 같은 연주
        hits (21.0, 5);
        seek (26.0, 60.0, false);          // 앞으로 옮김: 같은 연주
        hits (60.0, 20);                   // 60 ~ 79초
        seek (80.0, 10.0, false);          // 끌어서 뒤로 갔다가 2초 앞으로 돌아옴: 같은 연주
        seek (10.0, 78.0, false);
        hits (78.0, 5);
        log.write (PlayLog::Line (clock + 0.5, "pause").number ("song", 83.0, 4).number ("speed", 1.0, 3));
        log.write (PlayLog::Line (clock + 1.0, "play").number ("song", 0.0, 4).number ("speed", 1.0, 3));
        hits (0.0, 20);                    // 멈췄다 처음부터 다시 틈: 새 연주
        log.stop();
        return log.getFile();
    };

    const auto counts = [] (const std::vector<PracticeTake>& takes)
    {
        juce::StringArray played;

        for (const auto& take : takes)
            played.add (juce::String (take.numPlayed));

        return played.joinIntoString (", ");
    };

    const auto now = readPracticeTakes (writeLog (true));
    report << "takes in the marked log: " << counts (now) << "\n";
    expect (now.size() == 3 && now[0].numPlayed == 50 && now[1].numPlayed == 55 && now[2].numPlayed == 20,
            "a rewind while playing starts a new take, a loop return or a short or forward move does not");
    expect (now.size() == 3 && now[1].logStartSeconds > now[0].logEndSeconds && now[1].firstSeconds == 0.0,
            "the take after the rewind starts where it was rewound");

    const auto before = readPracticeTakes (writeLog (false));
    report << "takes in the old log: " << counts (before) << "\n";
    expect (before.size() == 2 && before[0].numPlayed == 105 && before[1].numPlayed == 20, "an old log without loop marks reads as before");
    return ok;
}

/** 설정 파일: 손으로 고치다 틀린 settings.json은 기본값으로 켜되 덮어쓰지 않는다. 빈 파일과 없는 파일은 새로 쓴다.
    사용자의 설정 파일은 건드리지 않고 folder 안의 파일로 본다. */
bool checkSettingsFile (const juce::File& folder, juce::String& report)
{
    report << "\n[settings file]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    folder.createDirectory();
    const auto file = folder.getChildFile ("settings.json");
    const auto savedText = [&file] (const char* name)
    {
        juce::var saved;
        return json::loadJsonObject (file, saved) ? saved[name].toString() : juce::String ("(unreadable)");
    };

    // 쉼표 하나가 빠진 파일
    const juce::String broken ("{\n  \"kit\": \"Sonor\"\n  \"playLog\": false\n}\n");
    file.replaceWithText (broken);
    const auto brokenOnDisk = file.loadFileAsString();    // 줄바꿈이 CRLF로 적힌다

    {
        AppSettings settings (true, file);
        expect (settings.couldNotRead() && settings.get ("kit", "default").toString() == "default", "an unreadable settings file starts with the defaults");

        settings.set ("padView", "kit");
        settings.setLater ("masterGain", 1.2);
        settings.saveIfPending();
        expect (file.loadFileAsString() == brokenOnDisk && settings.get ("padView", {}).toString() == "kit",
                "an unreadable settings file is left as it was, the values still change for this run");
    }

    // 고친 파일은 그대로 읽고, 바꾼 값을 보태 쓴다
    file.replaceWithText ("{\n  \"kit\": \"Sonor\",\n  \"playLog\": false\n}\n");

    {
        AppSettings settings (true, file);
        settings.set ("padView", "kit");
        expect (! settings.couldNotRead() && settings.get ("kit", "default").toString() == "Sonor"
                    && savedText ("kit") == "Sonor" && savedText ("playLog") == juce::var (false).toString() && savedText ("padView") == "kit",
                "a readable settings file keeps its values when saved");
    }

    // 빈 파일과 없는 파일은 잃을 것이 없으니 새로 쓴다
    file.deleteFile();
    file.create();

    {
        AppSettings settings (true, file);
        settings.set ("padView", "tiles");
        expect (! settings.couldNotRead() && savedText ("padView") == "tiles", "an empty settings file is written anew");
    }

    file.deleteFile();

    {
        AppSettings settings (true, file);
        settings.set ("padView", "tiles");
        expect (! settings.couldNotRead() && savedText ("padView") == "tiles", "a missing settings file is made");
    }

    // 기억하지 않는 설정(자체 검사, 도구)은 읽지도 쓰지도 않는다
    file.replaceWithText (broken);

    {
        AppSettings settings (false, file);
        settings.set ("padView", "kit");
        expect (! settings.couldNotRead() && file.loadFileAsString() == brokenOnDisk, "settings that are not remembered leave the file alone");
    }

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

/** 자체 검사가 남긴 연주 로그를 읽어, 친 것과 그때의 상황이 제대로 적혔는지 본다.
    takeHits는 키로 친 타격의 수(단타 8번 + 반복 키), songHits는 곡을 틀어 두고 시각을 정해 넘긴 타격들의 곡 위치다. */
bool checkPlayLog (const juce::File& folder, int takeHits, const std::vector<double>& songHits, juce::String& report)
{
    report << "\n[play log]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto files = folder.findChildFiles (juce::File::findFiles, false, "*.jsonl");
    expect (files.size() == 1, "one log file was made");

    if (files.isEmpty())
        return false;

    juce::StringArray lines;
    lines.addLines (files[0].loadFileAsString());
    lines.removeEmptyStrings();

    juce::Array<juce::var> entries;
    auto allParsed = true;

    for (const auto& line : lines)
    {
        juce::var parsed;

        if (juce::JSON::parse (line, parsed).wasOk() && parsed.isObject() && parsed.hasProperty ("t") && parsed["e"].isString())
            entries.add (parsed);
        else
            allParsed = false;
    }

    report << "file: " << files[0].getFileName() << ", " << lines.size() << " lines, " << files[0].getSize() << " bytes\n";
    expect (allParsed && ! entries.isEmpty(), "every line is a JSON object with t and e");

    if (entries.isEmpty())
        return false;

    // event인 줄 가운데 name의 값이 value인 것의 수. name을 주지 않으면 event인 줄 모두.
    const auto count = [&entries] (const char* event, const char* name = nullptr, const juce::String& value = {})
    {
        auto total = 0;

        for (const auto& entry : entries)
            if (entry["e"].toString() == event && (name == nullptr || entry[name].toString() == value))
                ++total;

        return total;
    };

    expect (entries.getFirst()["e"].toString() == "start", "the file begins when the first hit is played");
    expect (count ("audio", "open", "1") >= 1 || count ("audio", "open", "true") >= 1, "audio device is written down");
    expect (count ("kit", "folder", "default") >= 1 && count ("keymap") >= 1 && count ("tempo") >= 1, "kit, keymap and tempo are written down");

    // 키로 친 것: 단타 8번(스페이스 두 번 포함)과 반복 키
    const auto repeats = count ("hit", "key", "Digit2");
    report << "hits by key " << count ("hit", "src", "key") << " (Space " << count ("hit", "key", "Space") << ", repeat key " << repeats
           << "), replayed " << count ("hit", "src", "replay") << ", by the program " << count ("hit", "src", "auto")
           << ", key downs " << count ("down") << ", ups " << count ("up") << "\n";

    expect (count ("hit", "src", "key") == takeHits && count ("hit", "key", "Space") == 2, "hits carry the key that played them");
    expect (repeats == takeHits - 8 && repeats >= 3, "hits of a held repeat key carry that key");
    expect (count ("start", "version", "3") == 1 && count ("hit", "gen", "1") == repeats - 1,
            "hits after the first of a held repeat key are marked as generated");
    expect (count ("down") == 9 && count ("up") == 9, "key presses and releases are logged");
    expect (count ("hit", "src", "replay") == takeHits, "replayed hits are marked as replay");
    expect (! songHits.empty() && count ("hit", "src", "auto") == static_cast<int> (songHits.size()), "hits made by the program are marked as auto");

    // 누른 키는 그 키가 낸 타격보다 앞에, 바로 가까이에 있다.
    auto downAt = -1.0, hitAt = -1.0;

    for (const auto& entry : entries)
    {
        if (entry["key"].toString() != "Space")
            continue;

        if (entry["e"].toString() == "down" && downAt < 0.0)
            downAt = static_cast<double> (entry["t"]);
        else if (entry["e"].toString() == "hit" && hitAt < 0.0)
            hitAt = static_cast<double> (entry["t"]);
    }

    report << "first Space: down at " << juce::String (downAt, 4) << " s, hit at " << juce::String (hitAt, 4) << " s\n";
    expect (downAt >= 0.0 && hitAt >= downAt && hitAt - downAt < 0.05, "a key press is followed at once by its hit");

    // 곡과 함께 친 타격에는 곡 안의 위치가 붙는다. 시각을 정해 넘긴 타격은 곡의 그 자리에 놓여야 한다.
    auto withSong = 0, inPlace = 0;
    auto worstMs = 0.0;

    for (const auto& entry : entries)
    {
        if (entry["e"].toString() != "hit" || ! entry.hasProperty ("song"))
            continue;

        ++withSong;
        const auto position = static_cast<double> (entry["song"]);
        auto nearest = 1.0e9;

        for (const auto wanted : songHits)
            nearest = std::min (nearest, std::abs (wanted - position));

        worstMs = std::max (worstMs, nearest * 1000.0);
        inPlace += nearest < 0.005 ? 1 : 0;
    }

    report << "hits with a song position: " << withSong << ", where they were placed: " << inPlace
           << ", farthest from its place: " << juce::String (worstMs, 2) << " ms\n";
    expect (withSong >= 5 && withSong == static_cast<int> (songHits.size()) && inPlace == withSong,
            "hits made while a song plays carry the position in the song");

    // 반주의 진행
    auto sawTrack = false, sawSong = false, sawHalfSpeed = false;

    for (const auto& entry : entries)
    {
        const auto event = entry["e"].toString();

        if (event == "track")
        {
            sawTrack = sawTrack || entry["file"].toString().endsWith ("track.wav");
            sawSong = sawSong || entry["file"].toString().endsWith ("test song.wav");
        }
        else if (event == "play")
        {
            sawHalfSpeed = sawHalfSpeed || std::abs (static_cast<double> (entry["speed"]) - 0.5) < 0.001;
        }
    }

    report << "track lines " << count ("track") << ", play " << count ("play") << ", pause " << count ("pause")
           << ", seek " << count ("seek") << "\n";

    expect (sawTrack && sawSong, "opened tracks are written down");

    // 곡을 연 줄은 그 뒤의 반주 줄보다 늦은 시각이면 안 된다. 영상은 t로 줄 세우므로 곡을 연 것이 재생 뒤로 가면 반주가 빠진다.
    auto trackLinesInOrder = true;

    for (int i = 0; i < entries.size(); ++i)
    {
        if (entries[i]["e"].toString() != "track")
            continue;

        for (auto j = i + 1; j < entries.size(); ++j)
        {
            const auto next = entries[j]["e"].toString();

            if (next == "track" || next == "play" || next == "pause" || next == "seek" || next == "speed")
            {
                trackLinesInOrder = trackLinesInOrder && static_cast<double> (entries[j]["t"]) >= static_cast<double> (entries[i]["t"]);
                break;
            }
        }
    }

    expect (trackLinesInOrder, "an opened track is not written later than the playing that follows it");
    expect (sawHalfSpeed && count ("pause") >= 1, "playing and stopping a track is written down with its speed");

    return ok;
}

} // namespace

class DrumApplication final : public juce::JUCEApplication
{
public:
    DrumApplication() = default;

    const juce::String getApplicationName() override       { return "Hogyun's Virtual Drum"; }
    const juce::String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }

    /** 평소처럼 켠 본 프로그램(HogyunsVirtualDrum.exe)은 하나만 뜬다. 두 번째는 켜져 있는 창을 앞으로 불러오고 끝난다
        (두 창이 장치와 키, settings.json을 두고 다투지 않게). 도구·검사 실행과 이름이 다른 실행 파일(…Dev 빌드,
        previous)은 본 프로그램이 켜져 있어도 돈다. */
    bool moreThanOneInstanceAllowed() override
    {
        const auto args = getCommandLineParameterArray();
        const auto name = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFileNameWithoutExtension();

        if (! name.equalsIgnoreCase ("HogyunsVirtualDrum") || hasToolOption (args) || findUnknownOption (args).isNotEmpty())
            return true;

        // 먼저 켜진 쪽이 창을 앞으로 가져올 수 있게 한다. 방금 사용자가 켠 이 프로세스에는 그럴 권한이 있다.
        allowOtherProgramsToComeForward();
        return false;
    }

    void anotherInstanceStarted (const juce::String&) override
    {
        if (mainWindow != nullptr)
            mainWindow->toFront (true);    // 최소화돼 있으면 되살린다
    }

    void initialise (const juce::String&) override
    {
        startuptrace::mark ("main");    // 여기까지: 실행 파일과 DLL 읽기, JUCE 준비
        const auto args = getCommandLineParameterArray();

        // 옵션 이름을 잘못 쓰면 평소 창을 띄우지 않고 끝낸다 (기다리던 스크립트가 창이 닫힐 때까지 멈추지 않게).
        if (const auto unknown = findUnknownOption (args); unknown.isNotEmpty())
        {
            std::fprintf (stderr, "unknown option: %s\n", unknown.toRawUTF8());
            setApplicationReturnValue (1);
            quit();
            return;
        }

        // --theme <id>: 화면 테마(midnight, graphite, light). 주지 않으면 기본 테마이고,
        // 평소처럼 켤 때는 settings.json의 "theme"을 따른다. 글꼴(맑은 고딕)도 여기서 정해진다.
        const auto themeIndex = args.indexOf ("--theme");
        const auto themeArgument = themeIndex >= 0 ? args[themeIndex + 1] : juce::String();
        ui::setTheme (themeArgument.isNotEmpty() ? themeArgument : juce::String (ui::defaultThemeId));
        lookAndFeel = std::make_unique<ui::LookAndFeel>();
        juce::LookAndFeel::setDefaultLookAndFeel (lookAndFeel.get());

        // --keymap <파일>: 저장해 둔 키 배열 대신 이 키 배열을 쓴다.
        if (const auto index = args.indexOf ("--keymap"); index >= 0 && args[index + 1].isNotEmpty())
            keymapFile = resolvePath (args[index + 1]);

        // --loudness <보고서> [--kit <킷 폴더>] [--keymap <파일>] [--match <킷 폴더> | --targets] [--pads <id,id>] [--apply] [--layers] [--no-smooth]:
        // 패드마다 실제로 치는 세기로 쳐서 크기를 재고, 음량을 맞춘다 (LoudnessTool.h). 주지 않으면 지금 고른 킷과 키 배열.
        if (const auto index = args.indexOf ("--loudness"); index >= 0)
        {
            const auto root = findDataRoot();
            juce::var settings;
            juce::JSON::parse (Session::getSettingsFile().loadFileAsString(), settings);

            const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };
            const auto kitFileOf = [&root] (const juce::String& name)
            {
                const auto folder = juce::File::isAbsolutePath (name) ? juce::File (name) : root.getChildFile ("kits").getChildFile (name);
                return folder.getChildFile ("kit.json");
            };

            LoudnessOptions options;
            options.kitFile = kitFileOf (valueOf ("--kit").isNotEmpty() ? valueOf ("--kit") : settings.getProperty ("kit", "default").toString());
            options.keymapFile = keymapFile != juce::File() ? keymapFile
                                                            : root.getChildFile ("keymaps").getChildFile (settings.getProperty ("keymap", "default").toString() + ".json");
            options.referenceKitFile = valueOf ("--match").isNotEmpty() ? kitFileOf (valueOf ("--match")) : juce::File();
            options.useTargets = args.contains ("--targets");
            options.pads = juce::StringArray::fromTokens (valueOf ("--pads"), ",", {});
            options.pads.trim();
            options.pads.removeEmptyStrings();
            options.apply = args.contains ("--apply");
            options.showLayers = args.contains ("--layers");
            options.smoothLayers = ! args.contains ("--no-smooth");
            options.backupsRoot = root.getChildFile ("backups");
            options.dataRoot = root;

            auto ok = false;
            writeReport (args[index + 1], runLoudnessTool (options, ok));
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        // --makescore <보고서> [--log <연주 로그>] [--take <번호>] [--out <악보 파일>] [--all]:
        // 연주 로그의 연주 하나를 악보로 만들어 보고(화면의 [연주 가져오기]와 같은 길) 템포, 음표 수, 애매한 음표 수를 적는다.
        // --take는 그 로그에서 곡에 맞춰 친 연주의 번호(1부터, 주지 않으면 마지막), 로그를 주지 않으면 연주가 있는 가장 최근 것.
        // --out을 주면 악보 파일로 적는다. --all은 로그 폴더의 연주(300타 이상)를 모두 만들어 한 줄씩 적는다.
        if (const auto index = args.indexOf ("--makescore"); index >= 0)
        {
            const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };

            ScoreToolOptions options;
            options.dataRoot = findDataRoot();
            options.logFile = resolvePath (valueOf ("--log"));
            options.out = resolvePath (valueOf ("--out"));
            options.take = valueOf ("--take").getIntValue();
            options.all = args.contains ("--all");

            auto ok = false;
            writeReport (args[index + 1], runScoreTool (options, ok));
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        // --scorevideo <보고서> --out <MP4> [--score <demo|악보 파일>] [--track <곡>] [--bars <첫 마디>-<끝 마디>] [--portrait]:
        // 악보를 영상으로 만든다 (악보 화면의 [영상 만들기]와 같은 길: 드럼이 악보대로 치고 그림 위쪽에 악보가 지나간다).
        // --score를 주지 않으면 보기 악보이고 --track의 곡에 이어진다. 마디는 1부터, 주지 않으면 전체. 사용자의 악보 폴더는 읽지 않는다.
        if (const auto index = args.indexOf ("--scorevideo"); index >= 0)
        {
            const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };
            const auto bars = juce::StringArray::fromTokens (valueOf ("--bars"), "-", {});
            const auto firstBar = juce::jmax (1, bars[0].getIntValue());
            const auto lastBar = bars.size() > 1 ? bars[1].getIntValue() : 0;

            makeScoreVideo (args[index + 1], resolvePath (valueOf ("--out")), valueOf ("--score"), resolvePath (valueOf ("--track")),
                            firstBar - 1, lastBar >= firstBar ? lastBar - firstBar + 1 : 0, args.contains ("--portrait"));
            return;
        }

        // --scoresheet <보고서> --out <PDF 또는 PNG 파일> [--score <demo|악보 파일>] [--per-row <한 줄 마디 수>] [--plain]:
        // 악보를 종이 악보로 내보낸다 (악보 화면 ⋯ 메뉴의 [내보내기]와 같은 길). 파일 이름이 .pdf면 PDF, 아니면 쪽마다 PNG 한 장.
        // --score를 주지 않으면 보기 악보. --plain은 음표 머리를 색 없이. 사용자의 악보 폴더와 설정은 읽지 않는다.
        if (const auto index = args.indexOf ("--scoresheet"); index >= 0)
        {
            const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };
            makeScoreSheet (args[index + 1], resolvePath (valueOf ("--out")), valueOf ("--score"), valueOf ("--per-row").getIntValue(), args.contains ("--plain"));
            return;
        }

        // --video <보고서> --out <MP4> [--log <연주 로그>] [--take <번호>] [--from <초>] [--to <초>] [--size <가로x세로>] [--fps <30|60>]:
        // 연주 로그의 한 구간을 영상으로 만든다 (VideoExport.h). --take는 그 로그에서 곡에 맞춰 친 연주의 번호(1부터, 오래된 것부터),
        // --from과 --to는 로그의 시각(t)이다. 로그를 주지 않으면 가장 최근 것.
        if (const auto index = args.indexOf ("--video"); index >= 0)
        {
            const auto root = findDataRoot();
            juce::var settings;
            juce::JSON::parse (Session::getSettingsFile().loadFileAsString(), settings);

            const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };
            const auto reportPath = args[index + 1];
            juce::String note;

            VideoExport::Request request;
            request.dataRoot = root;
            request.fallbackKit = settings.getProperty ("kit", "default").toString();
            request.fallbackKeymap = settings.getProperty ("keymap", "default").toString();
            request.masterGain = static_cast<float> (json::numberOr (settings.getProperty ("masterGain", {}), AudioHost::defaultMasterGain));
            request.trackGain = static_cast<float> (json::numberOr (settings.getProperty ("trackGain", {}), 0.7));
            request.smoothLayers = static_cast<bool> (settings.getProperty ("smoothLayers", true));
            request.showLabels = static_cast<bool> (settings.getProperty ("kitLabels", true));
            request.output = resolvePath (valueOf ("--out"));

            // 드럼 뺀 반주는 원곡의 이름으로 적고, 로그에 적힌 자리에 없으면 반주 폴더에서 찾는다.
            const auto backings = std::make_shared<BackingLibrary> (root);
            request.trackTitle = [backings] (const juce::File& file) { return backings->getOriginalFile (file).getFileNameWithoutExtension(); };
            request.locateTrack = [backings] (const juce::File& file) { return backings->locate (file); };

            if (valueOf ("--log").isNotEmpty())
            {
                request.logFile = resolvePath (valueOf ("--log"));
            }
            else
            {
                // 가장 최근 로그. --take를 주었으면 곡에 맞춰 친 연주가 있는 가장 최근 로그다
                // (마지막 로그는 프로그램을 켜고 몇 번 쳐 본 것뿐일 때가 많다).
                auto logs = root.getChildFile ("logs").findChildFiles (juce::File::findFiles, false, "play-*.jsonl");
                logs.sort();
                request.logFile = logs.isEmpty() ? juce::File() : logs.getLast();

                if (valueOf ("--take").isNotEmpty())
                    for (int i = logs.size(); --i >= 0;)
                        if (! readPracticeTakes (logs[i]).empty())
                        {
                            request.logFile = logs[i];
                            break;
                        }

                note << "log " << request.logFile.getFileName() << "\n";
            }

            if (const auto size = juce::StringArray::fromTokens (valueOf ("--size"), "x", {}); size.size() == 2)
            {
                request.width = size[0].getIntValue();
                request.height = size[1].getIntValue();
            }

            if (valueOf ("--fps").isNotEmpty())
                request.framesPerSecond = valueOf ("--fps").getIntValue();

            if (valueOf ("--take").isNotEmpty())
            {
                const auto takes = readPracticeTakes (request.logFile);
                const auto number = valueOf ("--take").getIntValue();

                if (juce::isPositiveAndBelow (number - 1, static_cast<int> (takes.size())))
                {
                    const auto& take = takes[static_cast<std::size_t> (number - 1)];
                    request.startSeconds = take.logStartSeconds - VideoExport::leadSeconds;
                    request.endSeconds = take.logEndSeconds + VideoExport::tailSeconds;

                    // --song-from <초> --song-to <초>: 그 연주에서 곡의 이 구간만 (연습 기록에서 구간을 골라 만드는 것과 같다)
                    if (valueOf ("--song-from").isNotEmpty() && valueOf ("--song-to").isNotEmpty())
                    {
                        if (logRangeOf (take, valueOf ("--song-from").getDoubleValue(), valueOf ("--song-to").getDoubleValue(), request.startSeconds, request.endSeconds))
                            request.endSeconds += VideoExport::sectionTailSeconds;
                        else
                            note << "nothing was played in that part of the song\n";
                    }
                    note << "take " << number << " of " << static_cast<int> (takes.size()) << ", " << take.numPlayed << " hits\n";
                }
                else
                {
                    // 없는 연주로 시작하면 0초 구간이 되어 엉뚱한 이유("구간이 너무 짧습니다")로 실패한다. 여기서 끝낸다.
                    writeReport (reportPath, note + "FAILED: no take " + juce::String (number) + " (" + juce::String (static_cast<int> (takes.size()))
                                                 + " in the log)\n");
                    setApplicationReturnValue (1);
                    quit();
                    return;
                }
            }
            else
            {
                request.startSeconds = valueOf ("--from").getDoubleValue();
                request.endSeconds = valueOf ("--to").getDoubleValue();
            }

            note << "log t " << juce::String (request.startSeconds, 2) << " .. " << juce::String (request.endSeconds, 2) << "\n";

            videoTool = std::make_unique<VideoExport>();
            videoTool->onFinished = [this, reportPath, note]
            {
                const auto failure = videoTool->getError();
                auto report = note + videoTool->getReport();

                if (failure.isEmpty())
                    report << "file " << juce::String (static_cast<double> (videoTool->getOutput().getSize()) / (1024.0 * 1024.0), 1) << " MB\nALL OK\n";
                else
                    report << "FAILED: " << failure << "\n";

                writeReport (reportPath, report);
                setApplicationReturnValue (failure.isEmpty() ? 0 : 1);
                quit();
            };

            if (request.output == juce::File() || request.output.isDirectory() || ! videoTool->start (request))
            {
                writeReport (reportPath, note + "FAILED: could not start (is --out given, and is it a file name?)\n");
                setApplicationReturnValue (1);
                quit();
                return;
            }

            // 인코더가 멈추면 창 없는 프로세스가 영영 남지 않게, 구간 길이에 맞춘 시간 제한을 둔다 (보통은 구간의 3분의 1쯤 걸린다).
            const auto limitSeconds = 120.0 + 3.0 * juce::jmax (0.0, request.endSeconds - request.startSeconds);

            juce::Timer::callAfterDelay (juce::roundToInt (limitSeconds * 1000.0), [this, reportPath, note, limitSeconds]
            {
                if (videoTool == nullptr || ! videoTool->isRunning())
                    return;

                videoTool->onFinished = nullptr;
                videoTool->cancel();
                writeReport (reportPath, note + "FAILED: TIMEOUT, the video was not made in " + juce::String (juce::roundToInt (limitSeconds)) + " s\n");
                setApplicationReturnValue (1);
                quit();
            });

            return;
        }

        // --coretests <보고서 파일>: 코어 자동 테스트만 돌리고 끝낸다.
        if (const auto index = args.indexOf ("--coretests"); index >= 0)
        {
            std::string log;
            const auto failures = hvd::runCoreTests (log);
            writeReport (args[index + 1], juce::String (log));
            setApplicationReturnValue (failures == 0 ? 0 : 1);
            quit();
            return;
        }

        // --mousecheck <보고서 파일>: 작은 창을 잠깐 띄워, 화면 쪽이 계산한 실제 화소 좌표(입력 스레드가 마우스 클릭을 받을 때 쓴다)가
        // Windows가 알려 주는 좌표와 맞는지 본다. 화면 스레드가 바쁠 때 입력 쪽 클릭 처리가 기다리지 않는지,
        // 팝업 메뉴나 대화 상자가 떠 있으면 입력 스레드에 클릭을 맡기지 않는지도 본다.
        if (const auto index = args.indexOf ("--mousecheck"); index >= 0)
        {
            runMouseCheck (args[index + 1]);
            return;
        }

        // --selftest <보고서 파일> [--pretend-no-device]: 창 없이 킷, 키 처리, 편집, 오디오 장치, 녹음, 반주, 리플레이를 검사하고 끝낸다.
        // 장치는 실제로 돌리지만 무음을 내보내므로 소리는 나지 않는다. 종료 코드: 0 통과, 1 실패,
        // 3 장치를 열지 못해(다른 프로그램이 독점 모드로 쓰는 중 등) 장치가 있어야 하는 검사를 건너뛰고 나머지는 통과.
        // --pretend-no-device는 장치를 연 뒤 바로 닫아 그 건너뛰는 길을 검사한다.
        if (const auto index = args.indexOf ("--selftest"); index >= 0)
        {
            runSelfTest (args[index + 1], args.contains ("--pretend-no-device"));
            return;
        }

        // --screenshot <PNG 파일> [--page play|kit|keys|mixer|track|practice] [--after <ms>] [--press <키,키>]: 화면을 그려 PNG로 저장하고 끝낸다.
        // --after로 찍을 때까지 기다릴 시간을 정한다.
        // --press는 찍기 전에 누를 키 이름이다(예: Pedal1). 주지 않으면 Space, J, D를 누른다.
        // --footswitch는 풋스위치가 꽂혀 있는 것으로 친다. --track <음악>은 그 곡을 반주로 열어 3분의 1쯤에 둔다.
        // --size <가로x세로>는 창 크기(기본 1120x760, 가장 작은 창은 1000x680).
        // --state <상태,상태>는 찍기 전에 만들 화면 상태다: tiles(연주 화면 타일 보기), edit(연주 화면의 배치 편집, 악보 화면의 편집), notice(문제 띠 한 줄), drumless(반주 화면의 [드럼 빼기]),
        // hover(악보를 고치는 중에 마우스를 빈 칸에 올린 모습), loop(--track의 곡에 구간 반복).
        // --score <demo|악보 파일>은 그 악보를 고른다. demo는 보기 악보이고 --track의 곡에 이어진다. 악보 파일은 사본을 쓰고,
        // --track을 주지 않으면 그 악보의 곡을 연다. 주지 않으면 악보가 없는 화면이다 (사용자의 악보 폴더는 읽지 않는다).
        if (const auto index = args.indexOf ("--screenshot"); index >= 0)
        {
            const auto pageIndex = args.indexOf ("--page");
            const auto afterIndex = args.indexOf ("--after");
            const auto pressIndex = args.indexOf ("--press");
            const auto trackIndex = args.indexOf ("--track");
            const auto sizeIndex = args.indexOf ("--size");
            const auto stateIndex = args.indexOf ("--state");
            const auto scoreIndex = args.indexOf ("--score");
            const auto pageName = pageIndex >= 0 ? args[pageIndex + 1] : juce::String ("play");

            screenshotSize = {};
            screenshotStates = stateIndex >= 0 ? juce::StringArray::fromTokens (args[stateIndex + 1], ",", {}) : juce::StringArray();
            screenshotStates.trim();
            screenshotStates.removeEmptyStrings();

            if (const auto size = juce::StringArray::fromTokens (sizeIndex >= 0 ? args[sizeIndex + 1] : juce::String(), "x", {}); size.size() == 2)
                screenshotSize = { size[0].getIntValue(), size[1].getIntValue() };

            std::vector<hvd::KeyCode> pressKeys;

            if (pressIndex >= 0)
                for (const auto& name : juce::StringArray::fromTokens (args[pressIndex + 1], ",", {}))
                    if (const auto key = hvd::keyFromName (name.trim().toStdString()))
                        pressKeys.push_back (*key);

            saveScreenshot (args[index + 1], MainComponent::pageIndexFromName (pageName), afterIndex >= 0 ? args[afterIndex + 1].getIntValue() : 360,
                            pressKeys, args.contains ("--footswitch"), trackIndex >= 0 ? resolvePath (args[trackIndex + 1]) : juce::File(),
                            scoreIndex >= 0 ? args[scoreIndex + 1] : juce::String());
            return;
        }

        if (themeArgument.isEmpty())
        {
            ui::setTheme (savedThemeId());
            lookAndFeel->applyTheme();
        }

        auto foundDataRoot = false;
        MainComponent::Options options;
        options.dataRoot = findDataRoot (&foundDataRoot);
        options.keymapFile = keymapFile;

        // 데이터 폴더를 못 찾았으면(실행 파일을 저장소 밖에 복사해 켬 등) 로그와 백업을 실행 파일 옆에 흩뜨리지 않는다.
        if (foundDataRoot)
        {
            options.playLogFolder = options.dataRoot.getChildFile ("logs");    // 연주 로그. 검사와 도구 실행에서는 남기지 않는다
            options.backupsFolder = options.dataRoot.getChildFile ("backups"); // 킷과 키 배열의 이전 내용. 마찬가지다
            options.startupLogFile = options.playLogFolder.getChildFile ("startup.jsonl");    // 켜지는 데 걸린 시간
        }

        // 킷(샘플 디코드)은 창을 만들고 오디오 장치를 여는 동안 다른 스레드에서 읽어 둔다.
        preloadKit (Session::findSavedKitFile (options.dataRoot));

        startuptrace::mark ("look");
        mainWindow = std::make_unique<MainWindow> (getApplicationName(), options);

        if (! foundDataRoot)
            ui::showMessage (ko ("데이터 폴더 없음"), ko ("킷 폴더(kits/default)를 찾지 못했습니다. 저장소 안의 실행 파일로 켜세요."));
    }

    void shutdown() override
    {
        if (reportWriteFailed)
            setApplicationReturnValue (2);

        mainWindow = nullptr;
        videoTool = nullptr;
        headless = nullptr;
        checkProbe = nullptr;
        checkWindow = nullptr;

        // 화면을 모두 없앤 뒤에 그리기 객체를 내려놓는다.
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        lookAndFeel = nullptr;
    }

    /** 닫기 단추, Alt+F4, 그리고 Windows가 끌 때(로그오프, 업데이트 재시작: WM_QUERYENDSESSION). Windows는 이 함수가
        돌아간 뒤 언제든 프로세스를 끝낼 수 있으므로, 메시지 루프를 기다리지 않고 여기서 창을 바로 닫는다.
        창을 닫으며 창 자리, 미뤄 둔 킷·설정 저장, 연주 로그의 끝, 녹음 중인 WAV가 마무리된다. */
    void systemRequestedQuit() override
    {
        mainWindow = nullptr;
        quit();
    }

    class MainWindow final : public juce::DocumentWindow
    {
    public:
        MainWindow (const juce::String& name, const MainComponent::Options& options)
            : DocumentWindow (name,
                              juce::Desktop::getInstance().getDefaultLookAndFeel()
                                                          .findColour (juce::ResizableWindow::backgroundColourId),
                              allButtons)
        {
            startuptrace::mark ("frame");    // 여기까지: 창 틀 만들기
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent (options), true);
            setResizable (true, true);
            setResizeLimits (1000, 680, 4000, 3000);
            centreWithSize (getWidth(), getHeight());

            // 지난번에 닫을 때의 크기와 자리로 연다.
            if (auto* main = dynamic_cast<MainComponent*> (getContentComponent()))
                main->restoreWindowState (*this);

            setVisible (true);
            applyWindowIcons (getWindowHandle());
            startuptrace::mark ("shown");

            if (auto* content = getContentComponent())
                content->grabKeyboardFocus();
        }

        ~MainWindow() override
        {
            accessibilitykeys::suppressShortcuts (false);

            if (auto* main = dynamic_cast<MainComponent*> (getContentComponent()))
                main->saveWindowState (*this);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

        void activeWindowStatusChanged() override
        {
            DocumentWindow::activeWindowStatusChanged();

            // Shift를 페달로 거듭 누르면 Windows가 고정 키 창을 띄워 이 창이 뒤로 간다. 앞에 있는 동안만 그 단축키를 끈다.
            accessibilitykeys::suppressShortcuts (isActiveWindow());
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

private:
    /** settings.json에 적어 둔 화면 테마. 없으면 빈 문자열. */
    static juce::String savedThemeId()
    {
        juce::var parsed;
        const auto file = Session::getSettingsFile();

        if (file.existsAsFile() && juce::JSON::parse (file.loadFileAsString(), parsed).wasOk() && parsed.isObject())
            return parsed["theme"].toString();

        return {};
    }

    /** 보고서를 쓴다. 쓰지 못하면 끝날 때 종료 코드를 2로 한다 (shutdown). */
    static void writeReport (const juce::String& path, const juce::String& text)
    {
        if (path.isNotEmpty() && ! resolvePath (path).replaceWithText (text))
            reportWriteFailed = true;
    }

    static inline bool reportWriteFailed = false;

    MainComponent::Options headlessOptions() const
    {
        MainComponent::Options options;
        options.dataRoot = findDataRoot();
        options.keymapFile = keymapFile;
        options.rememberSettings = false;    // 검사는 사용자의 설정을 읽지도 바꾸지도 않는다
        options.startKeyboard = false;
        return options;
    }

    static constexpr int selfTestLimitMs = 240000;    // 자체 검사 전체의 시간 제한
    static constexpr int maxVideoWaits = 2400;        // 영상 하나를 기다리는 한도 (50ms마다, 2분)

    /** 자체 검사가 단계 사이에 들고 다니는 것들. */
    struct SelfTest
    {
        juce::String report;
        juce::String reportPath;
        juce::File temp;
        bool ok = true;
        int takeHits = 0;
        int hitsBeforeReplay = 0;
        juce::File song;                       // 틀어 두고 타격을 놓아 본 곡
        std::vector<double> songHits;          // 시각을 정해 넘긴 타격들의 곡 위치
        int hitsBeforeSong = 0;
        double videoStart = 0.0;               // 영상으로 만들어 보는 구간의 시작 (로그의 시각)
        juce::var portraitBefore;              // 세로 영상 설정의 원래 값
        std::unique_ptr<SessionLog> earlyLog;  // 파일이 생기기 전에 튼 반주를 보는 따로 된 로그
        std::vector<std::pair<juce::File, juce::String>> untouched;    // 검사가 바꾸면 안 되는 사용자 파일과 처음 내용
        double trackStartMs = 0.0;             // 반주를 튼 때 (반 속도 검사가 실제로 흐른 시간으로 잰다)

        struct Step
        {
            int delayMs;
            std::function<void (Session&)> action;
        };

        std::deque<Step> steps;                // 아직 돌지 않은 단계
        bool stepsRunning = false;
        bool finished = false;                 // finishSelfTest를 불렀는지 (시간 제한과 겹치지 않게)
        bool deviceSkipped = false;            // 장치를 열지 못해 장치가 있어야 하는 검사를 건너뛰었는지
        int videoWaits = 0;                    // 지금 만드는 영상을 기다린 횟수 (50ms마다)

        void expect (bool condition, const juce::String& what)
        {
            ok = ok && condition;
            report << (condition ? "ok      " : "FAILED  ") << what << "\n";
        }
    };

    /** 앞 단계가 끝나고 delayMs 뒤에 action을 실행하도록 줄 세운다. 앞 단계가 늦어져도 단계 사이의 간격은 그대로다. */
    void schedule (const std::shared_ptr<SelfTest>& test, int delayMs, std::function<void (Session&)> action)
    {
        test->steps.push_back ({ delayMs, std::move (action) });

        if (! std::exchange (test->stepsRunning, true))
            runNextStep (test);
    }

    void runNextStep (const std::shared_ptr<SelfTest>& test)
    {
        if (test->steps.empty())
        {
            test->stepsRunning = false;
            return;
        }

        auto step = std::move (test->steps.front());
        test->steps.pop_front();

        juce::Timer::callAfterDelay (step.delayMs, [this, test, action = std::move (step.action)]
        {
            if (headless == nullptr)
                return;

            action (headless->getSession());

            // 단계마다 그때까지의 보고서를 써 둔다. 검사가 멈추거나 죽어도 어디까지 했는지 남는다.
            writeReport (test->reportPath, test->report + "\n(still running)\n");
            runNextStep (test);
        });
    }

    static int totalHits (Session& session)
    {
        auto hits = 0;

        if (const auto* kit = session.getKit())
            for (int pad = 0; pad < static_cast<int> (kit->pads.size()); ++pad)
                hits += static_cast<int> (session.getEngine().getHitCount (pad));

        return hits;
    }

    void runSelfTest (const juce::String& reportPath, bool pretendNoDevice)
    {
        auto test = std::make_shared<SelfTest>();
        test->reportPath = reportPath;
        test->temp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("hvd-selftest-" + juce::String (juce::Time::currentTimeMillis()));
        test->temp.createDirectory();

        // 평소 20초쯤 걸린다. 어느 단계가 끝나지 않으면(영상 인코더가 멈추는 등) 이 시간 뒤에 그때까지의 결과로 맺는다.
        juce::Timer::callAfterDelay (selfTestLimitMs, [this, test]
        {
            if (test->finished)
                return;

            test->report << "\n";
            test->expect (false, "TIMEOUT: the self test did not finish in " + juce::String (selfTestLimitMs / 1000) + " s");
            finishSelfTest (test);
        });

        // 1. 코어 자동 테스트
        std::string coreLog;
        test->ok = hvd::runCoreTests (coreLog) == 0 && test->ok;
        test->report << "[core tests]\n" << juce::String (coreLog) << "\n";

        // 2. 키보드 메시지 처리 규칙
        test->ok = checkKeyboardRules (test->report) && test->ok;
        test->ok = checkMp3Start (test->report) && test->ok;

        // 3. 킷을 장치 없이 재생, 편집용 문서로 고쳐 저장
        auto options = headlessOptions();

        // 사용자가 맞춘 배치가 든 기본 킷과 기본 키 배열은 검사가 읽기만 한다. 끝에서 그대로인지 본다.
        for (const auto& file : { options.dataRoot.getChildFile ("kits").getChildFile ("default").getChildFile ("kit.json"),
                                  options.dataRoot.getChildFile ("keymaps").getChildFile ("default.json") })
            test->untouched.emplace_back (file, file.loadFileAsString());

        // 키 배열은 사용자가 고쳐 쓰는 파일이다. 아래에서 누르는 키들이 무엇을 치는지가 검사와 어긋나지 않도록,
        // 검사는 자기 키 배열을 따로 만들어 쓴다. 실행할 때 --keymap을 주었으면 그 파일의 사본을 쓴다
        // (검사가 키 배열을 고쳐 저장하므로 사용자의 파일은 읽기만 한다).
        if (options.keymapFile != juce::File())
        {
            const auto copy = test->temp.getChildFile ("selftest-keymap.json");
            options.keymapFile.copyFileTo (copy);
            options.keymapFile = copy;
        }
        else
        {
            options.keymapFile = test->temp.getChildFile ("selftest-keymap.json");
            options.keymapFile.replaceWithText (R"({
              "name": "selftest",
              "tempo": 120,
              "beatsPerBar": 4,
              "bindings": [
                {"key": "Space", "pad": "kick", "velocity": 1.0},
                {"key": "KeyS", "pad": "snare", "velocity": 1.0},
                {"key": "KeyJ", "pad": "hihat_closed", "velocity": 0.9},
                {"key": "KeyQ", "pad": "crash1", "velocity": 1.0},
                {"key": "Digit2", "pad": "snare", "velocity": 0.9, "stroke": "repeat", "rate": "1/16", "accentEvery": 4, "softVelocity": 0.6}
              ]
            })");
        }

        options.backingsFolder = test->temp.getChildFile ("backings");    // 사용자의 반주 폴더는 건드리지 않는다
        options.scoresFolder = test->temp.getChildFile ("scores");        // 악보 폴더도
        options.playLogFolder = test->temp.getChildFile ("logs");    // 연주 로그도 임시 폴더에 남겨 끝에서 읽어 본다
        options.backupsFolder = test->temp.getChildFile ("backups"); // 백업도 마찬가지
        const auto kitFile = options.dataRoot.getChildFile ("kits").getChildFile ("default").getChildFile ("kit.json");
        test->ok = checkKitLoading (kitFile, test->temp, test->report) && test->ok;
        test->ok = checkKitOffline (kitFile, test->report) && test->ok;
        test->ok = checkQuietPads (test->temp, test->report) && test->ok;
        test->ok = checkDocuments (options.dataRoot, test->temp, test->report) && test->ok;
        test->ok = checkBackups (test->temp, test->report) && test->ok;
        test->ok = checkBackingLibrary (test->temp, test->report) && test->ok;
        test->ok = checkDrumless (test->temp, test->report) && test->ok;
        test->ok = checkTrackWaveform (test->temp, test->report) && test->ok;
        test->ok = checkScores (test->temp, test->report) && test->ok;

        // 4. 실제 화면 구성 요소로 킷, 키 배열, 오디오 장치를 연다
        headless = std::make_unique<MainComponent> (options);
        auto& session = headless->getSession();

        if (pretendNoDevice)
            session.getAudio().getDeviceManager().closeAudioDevice();

        // 켜지는 시간 기록: 세션이 구간을 순서대로 적었는지 (오디오 → 킷 → 화면)
        {
            juce::StringArray names;
            auto inOrder = true;
            auto last = 0.0;

            for (const auto& mark : startuptrace::marks())
            {
                names.add (juce::String (mark.name));
                inOrder = inOrder && mark.ms >= last;
                last = mark.ms;
            }

            test->report << "\n[startup]\n";

            for (const auto& mark : startuptrace::marks())
                test->report << juce::String (mark.name).paddedRight (' ', 8) << juce::String (mark.ms, 1).paddedLeft (' ', 8) << " ms\n";

            test->expect (inOrder && names.indexOf ("audio") >= 0 && names.indexOf ("audio") < names.indexOf ("kit") && names.indexOf ("kit") < names.indexOf ("pages"),
                          "startup phases are timed in order");
            test->expect (session.getStartupLogFile() == juce::File(), "a test run leaves no startup log");
        }

        test->report << "\n[kit and keymap]\ndata root: " << options.dataRoot.getFullPathName() << "\n";

        if (const auto* kit = session.getKit())
        {
            const auto& stats = session.getKitStats();
            test->report << "kit: " << fromUtf8 (kit->name) << "\n"
                         << "license: " << fromUtf8 (kit->license) << "\n"
                         << "pads: " << static_cast<int> (kit->pads.size()) << ", samples: " << stats.numSamples
                         << ", total " << juce::String (stats.totalSeconds, 1) << " s, "
                         << juce::String (static_cast<double> (stats.memoryBytes) / 1.0e6, 1) << " MB in memory\n"
                         << "leading silence trimmed: " << juce::String (stats.averageTrimMs, 2) << " ms on average\n";

            // 세기 레이어의 경계를 잇는 데 쓸 크기를 샘플을 읽을 때 재 둔다.
            auto layers = 0, measured = 0;

            for (const auto& pad : kit->pads)
                for (const auto& layer : pad.layers)
                    measured += (++layers, layer.measured ? 1 : 0);

            test->report << "layers with a loudness: " << measured << " of " << layers << "\n";

            if (measured != layers)
            {
                test->ok = false;
                test->report << "FAILED: some layers have no loudness\n";
            }
        }
        else
        {
            test->ok = false;
            test->report << "FAILED: no kit\n";
        }

        // 같은 킷을 다시 읽는 데 걸리는 시간. 그동안 화면이 멈춘다 (킷 파일을 밖에서 고쳤을 때, 킷 화면에서 소리를 바꿀 때).
        const auto reloadStart = juce::Time::getMillisecondCounterHiRes();
        session.reloadKit();
        test->report << "kit reload in the session: " << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - reloadStart) << " ms\n";

        for (const auto& message : session.getMessages())
            test->report << "message: " << message << "\n";

        test->ok = session.getMessages().isEmpty() && test->ok;

        // 모든 화면을 한 번씩 만들어 그려 본다 (그리다가 죽는 일이 없는지).
        for (int page = 0; page < MainComponent::numPages; ++page)
        {
            headless->showPage (page);
            const auto image = headless->createComponentSnapshot (headless->getLocalBounds(), true, 1.0f);
            test->ok = image.isValid() && test->ok;
        }

        headless->showPage (0);
        test->report << "pages drawn: " << MainComponent::numPages << "\n";

        // 키 지정을 기다리는 채로 키 배열 화면을 떠나면 그만둔다. 그대로 두면 다른 화면에서 누른 키가 키 배열에 더해진다.
        headless->showPage (MainComponent::pageIndexFromName ("keys"));
        session.armKeyCapture ([] (hvd::KeyCode) {});
        headless->showPage (0);
        test->expect (! session.isKeyCaptureArmed(), "leaving the keys page stops waiting for a key");
        session.cancelKeyCapture();
        test->ok = checkPageRebuilds (*headless, test->temp, test->report) && test->ok;

        // 5. Raw Input 등록이 되는지 (받은 키는 버린다)
        const auto registered = session.getKeyboard().start ([] (hvd::KeyCode, bool) {});
        session.getKeyboard().stop();
        test->ok = registered && test->ok;
        test->report << "\n[raw input]\nregistration: " << (registered ? "ok" : "FAILED") << "\n";
        test->ok = checkMouseListening (test->report) && test->ok;

        // Windows 접근성 단축키(고정 키 등)를 드럼 창이 앞에 있는 동안 끄고 되돌린다. 사용자 설정에는 적지 않는다.
        {
            const auto before = accessibilitykeys::currentFlags();
            const auto saved = accessibilitykeys::savedFlags();
            accessibilitykeys::suppressShortcuts (true);
            accessibilitykeys::suppressShortcuts (true);    // 두 번 불러도 끄기 전 값을 잃지 않는다
            const auto off = accessibilitykeys::areShortcutsOff();
            const auto savedWhileOff = accessibilitykeys::savedFlags();
            accessibilitykeys::suppressShortcuts (false);

            test->expect (off, "accessibility shortcuts are off while the drum window is in front");
            test->expect (savedWhileOff == saved, "turning them off is not written to the user's settings");
            test->expect (accessibilitykeys::currentFlags() == before, "they come back as they were");
        }

        // 장치를 열지 못했으면(다른 프로그램이 독점 모드로 쓰는 중 등) 소리가 나야 하는 6~13단계는 돌리지 않는다.
        // 코드의 실패와 섞이지 않게 건너뛴 것으로 따로 적고 종료 코드도 3으로 가른다.
        if (! session.getAudio().getStatus().open)
        {
            test->deviceSkipped = true;
            test->report << "\n[audio device]\nSKIPPED: the output device is not open"
                         << (session.getAudioError().isNotEmpty() ? " (" + session.getAudioError() + ")" : juce::String()) << "\n";
            finishSelfTest (test);
            return;
        }

        // 6. 실제 장치로 키 → 소리. 장치에는 무음을 내보내고, 그 앞 단계의 소리 크기를 잰다.
        //    동시에 WAV 녹음과 연주 기록도 돌린다.
        schedule (test, 300, [test] (Session& s)
        {
            s.getAudio().setOutputMuted (true);
            s.getAudio().resetCounters();
            s.startTake();
            test->expect (s.getAudio().startRecording (test->temp.getChildFile ("recording.wav"), true).isEmpty(), "recording started");
        });

        // 킥, 스네어, 하이햇, 크래시 키를 순서대로 눌러 본다.
        const hvd::KeyCode keys[] = { 0x39 /* Space */, 0x1f /* S */, 0x24 /* J */, 0x1f, 0x39, 0x1f, 0x24, 0x10 /* Q */ };

        for (const auto key : keys)
            schedule (test, 140, [key] (Session& s) { s.handleKey (key, true); s.handleKey (key, false); });

        // 이어서 반복 키(스네어 16분음표)를 0.5초 동안 누르고 있다가 뗀다. 템포 120에서 네댓 번 울려야 한다.
        constexpr hvd::KeyCode repeatKey = 0x03;    // Digit2
        schedule (test, 340, [] (Session& s) { s.handleKey (repeatKey, true); });
        schedule (test, 500, [] (Session& s) { s.handleKey (repeatKey, false); });

        schedule (test, 700, [test] (Session& s)
        {
            s.poll();
            s.stopTake();
            const auto readWhileOpen = measureAudioFile (test->temp.getChildFile ("recording.wav")).first;    // 녹음 중에도 머리의 길이를 고쳐 둔다
            s.getAudio().stopRecording();

            auto& audio = s.getAudio();
            const auto peak = audio.getMaxPeak();
            const auto hits = totalHits (s);
            const auto repeats = hits - 8;
            test->takeHits = s.getTakeHitCount();

            test->report << "\n[audio device]\n" << audio.describe() << "\n"
                         << "callbacks: " << audio.getCallbackCount()
                         << ", late callbacks: " << audio.getLateCallbackCount()
                         << ", single hits: 8, repeat hits while held 0.5 s: " << repeats
                         << ", output peak before muting: " << juce::String (juce::Decibels::gainToDecibels (peak), 1) << " dB"
                         << ", dropped commands: " << static_cast<int> (s.getEngine().getDroppedCommandCount())
                         << ", stolen voices: " << static_cast<int> (s.getEngine().getStolenVoiceCount()) << "\n";

            // 단타 8번에 반복 타격 3~6번. 반복은 키를 뗀 뒤에 멈춰 있어야 한다.
            test->expect (audio.getStatus().open && audio.getCallbackCount() > 0, "device is running");
            test->expect (peak > 0.01f, "drums reached the output stage");
            // 여기까지는 드럼만 냈다(반주와 메트로놈 없음). 리미터가 걸려 있으면 천장을 넘지 않는다.
            test->expect (peak <= hvd::PeakLimiter::ceiling + 0.001f, "drum limiter keeps the drums under the ceiling");
            test->expect (repeats >= 3 && repeats <= 6, "repeat key played 3 to 6 hits");
            test->expect (s.getEngine().getActiveRunnerCount() == 0, "repeat stopped after key up");

            test->report << "\n[recording and take]\n";
            const auto [seconds, recordedPeak] = measureAudioFile (test->temp.getChildFile ("recording.wav"));
            test->report << "recorded " << juce::String (seconds, 2) << " s, peak "
                         << juce::String (juce::Decibels::gainToDecibels (recordedPeak), 1) << " dB\n";
            test->expect (seconds > 1.5 && recordedPeak > 0.01f, "WAV recording contains the drums");
            test->report << "read while recording: " << juce::String (readWhileOpen, 2) << " s\n";
            test->expect (readWhileOpen >= 1.0 && readWhileOpen <= seconds, "a recording in progress reads back up to the last second");
            test->expect (s.getAudio().getDroppedSeconds() == 0.0, "nothing was dropped from the recording");
            test->expect (test->takeHits == hits, "take recorded every hit");

            // 7. 반주: 사인파 파일을 만들어 열고 재생한다.
            test->report << "\n[backing track]\n";
            const auto trackFile = test->temp.getChildFile ("track.wav");
            test->expect (writeSineWav (trackFile, 3.0, 44100.0) && s.loadTrack (trackFile).isEmpty(), "track loaded");
            audio.resetCounters();
            s.getTrack().setSpeed (0.5f);
            s.getTrack().setPlaying (true);
            test->trackStartMs = juce::Time::getMillisecondCounterHiRes();

            // 로그 파일이 생기기 전에 튼 반주는 처음 칠 때 튼 때의 시각으로 적혀야 한다. 검사의 로그는 이미 파일이 있어
            // 로그를 하나 따로 돌린다. 재생 요청을 오디오 스레드가 받은 뒤에 한 번 더 살핀다.
            test->earlyLog = std::make_unique<SessionLog> (s, s.getEngine(), s.getTrack(), s.getAudio());
            test->earlyLog->start (test->temp.getChildFile ("early log"));
            test->earlyLog->logSituation();

            juce::Timer::callAfterDelay (150, [test]
            {
                if (test->earlyLog != nullptr)
                    test->earlyLog->logSituation();
            });
        });

        schedule (test, 600, [test] (Session& s)
        {
            const auto position = s.getTrack().getPosition();
            const auto peak = s.getAudio().getMaxPeak();
            const auto elapsed = (juce::Time::getMillisecondCounterHiRes() - test->trackStartMs) / 1000.0;
            test->report << "after " << juce::String (elapsed, 2) << " s at half speed: position " << juce::String (position, 2) << " s, peak "
                         << juce::String (juce::Decibels::gainToDecibels (peak), 1) << " dB\n";
            test->expect (position > 0.5 * elapsed - 0.1 && position < 0.5 * elapsed + 0.05, "track advanced at half speed");
            test->expect (peak > 0.05f, "track reached the output stage");

            // 0.6초째에 처음 친다. 재생 줄에서 이어 간 곡 위치가 지금의 위치와 맞아야 한다
            // (로그는 0.03초 넘게 어긋나야 이동으로 적는다).
            if (auto& early = test->earlyLog; early != nullptr)
            {
                early->logSituation();
                const auto sync = s.getAudio().getTrackSync();
                const auto now = sync.positionAt (s.getEngine().getClock(), s.getEngine().getSampleRate());
                early->writePlay (early->beginLine ("hit").text ("pad", "kick").number ("v", 1.0, 3).text ("src", "key"));
                early->stop();
                early = nullptr;

                juce::StringArray lines;
                const auto files = test->temp.getChildFile ("early log").findChildFiles (juce::File::findFiles, false, "*.jsonl");

                if (files.size() == 1)
                    lines.addLines (files[0].loadFileAsString());

                juce::var start, opened, played;

                for (const auto& line : lines)
                {
                    const auto parsed = juce::JSON::parse (line);
                    const auto event = parsed["e"].toString();

                    if (event == "start" && start.isVoid())
                        start = parsed;
                    else if (event == "track" && opened.isVoid())
                        opened = parsed;
                    else if (event == "play" && played.isVoid() && ! opened.isVoid())
                        played = parsed;
                }

                const auto startT = static_cast<double> (start["t"]);
                const auto playT = static_cast<double> (played["t"]);
                const auto song = static_cast<double> (played["song"]) + static_cast<double> (played["speed"]) * (startT - playT);
                test->report << "first hit after the track played: play line " << juce::String (startT - playT, 3) << " s earlier, song "
                             << juce::String (song, 3) << " s at the first hit (track " << juce::String (now, 3) << " s)\n";
                test->expect (static_cast<int> (start["version"]) >= 2 && ! played.isVoid() && static_cast<double> (opened["t"]) <= playT
                                  && startT - playT > 0.3 && std::abs (song - now) < 0.03 && sync.active,
                              "a track played before the log file is written at the time it played");
            }

            // 반주 화면과 연주 화면의 반주 줄이 함께 쓰는 동작. 반복 구간은 재생기의 값 하나만 본다.
            test->expect (transport::hasTrack (s) && transport::playText (s) == ko ("멈춤"), "the track strip sees a playing track");
            s.getTrack().setLoop (1.0, 2.0, true);
            test->expect (s.getTrack().isLoopEnabled() && s.getTrack().getLoopStart() == 1.0 && s.getTrack().getLoopEnd() == 2.0,
                          "the player keeps the loop for every screen");

            // 속도 올리기: 정한 시작 속도에서 시작하고, 아직 친 것이 없어 박자를 잴 수 없다.
            // 켜 둔 동안 손으로 바꾼 속도는 이어 받고, 구간을 끄면 그만둔다.
            auto& trainer = s.getLoopTrainer();
            const auto savedSettings = trainer.getSettings();
            auto settings = savedSettings;
            settings.startPercent = 60;
            trainer.setSettings (settings);
            test->expect (trainer.start (s.getTrackFile()) && trainer.isOn() && std::abs (s.getTrack().getSpeed() - 0.6f) < 0.01f && ! trainer.hasTiming(),
                          "speed trainer starts at the chosen speed");
            s.getTrack().setSpeed (0.8f);
            trainer.update (s.getTrackFile());
            test->expect (std::abs (trainer.getRule().speed - 0.8f) < 0.01f, "speed trainer follows a speed changed by hand");
            checkTrainerLaps (*test, s);
            trainer.setSettings (savedSettings);
            s.getTrack().setLoop (1.0, 2.0, false);
            trainer.update (s.getTrackFile());
            test->expect (! trainer.isOn(), "speed trainer stops when the loop is turned off");

            transport::togglePlay (s);
            test->expect (! s.getTrack().isPlaying() && transport::playText (s) == ko ("재생"), "the strip stops the track");
            s.unloadTrack();
            test->expect (! transport::hasTrack (s), "the strip sees the track closed");

            // 8. 연주 기록을 MIDI로 내보내고 다시 읽은 뒤, 엔진으로 다시 친다.
            test->report << "\n[midi and replay]\n";
            const auto midiFile = test->temp.getChildFile ("take.mid");
            test->expect (s.exportTakeAsMidi (midiFile).isEmpty() && midiFile.getSize() > 0, "take exported as MIDI");
            test->expect (s.importTakeFromMidi (midiFile).isEmpty() && s.getTakeHitCount() == test->takeHits, "MIDI import gives the same hits");

            s.poll();
            test->hitsBeforeReplay = totalHits (s);
            s.playTake();
            test->expect (s.isTakePlaying(), "replay started");
        });

        // 기록은 2초 남짓이다. 넉넉히 기다린 뒤 다 쳤는지 본다.
        schedule (test, 3600, [test] (Session& s)
        {
            s.poll();
            const auto replayed = totalHits (s) - test->hitsBeforeReplay;
            test->report << "replayed hits: " << replayed << " of " << test->takeHits << "\n";
            test->expect (replayed == test->takeHits, "replay played every hit");
            test->expect (! s.isTakePlaying(), "replay finished");

            // 9. 곡에 타격 놓기: 곡을 틀어 두고, 프로그램이 대신 치는 타격을 곡의 정한 자리에 울리게 시각을 정해 넘긴다.
            //    연주 로그에 그 자리가 곡 위치로 적혀야 한다.
            test->report << "\n[hits on a song]\n";
            test->song = test->temp.getChildFile ("music").getChildFile ("test song.wav");
            test->song.getParentDirectory().createDirectory();
            test->expect (writeSineWav (test->song, 12.0, 44100.0) && s.loadTrack (test->song).isEmpty(), "song loaded");
            s.getTrack().setSpeed (1.0f);
            s.getTrack().setPlaying (true);
        });

        // 오디오 스레드가 재생을 받아들인 뒤에 넘긴다. 그 전의 곡 위치는 요청 전의 옛 자리다.
        schedule (test, 400, [test] (Session& s)
        {
            auto& engine = s.getEngine();
            const auto sync = s.getAudio().getTrackSync();
            const auto rate = engine.getSampleRate();
            const auto clock = engine.getClock();
            const auto now = sync.positionAt (clock, rate);
            const auto* kit = s.getKit();
            const auto pad = kit != nullptr ? kit->findPad ("snare") : -1;

            test->expect (sync.active && sync.reflects (s.getTrack().getRequestSerial()) && pad >= 0, "the song is playing");
            test->hitsBeforeSong = totalHits (s);

            // 0.3초 뒤부터 0.2초마다 여덟 번
            for (int i = 0; i < 8 && pad >= 0; ++i)
            {
                const auto place = now + 0.3 + 0.2 * i;

                hvd::EngineCommand command;
                command.type = hvd::EngineCommand::Type::hitAt;
                command.pad = static_cast<std::uint16_t> (pad);
                command.velocity = 0.8f;
                command.time = clock + static_cast<std::uint64_t> (std::llround ((place - now) * rate));
                command.origin.source = hvd::HitSource::autoplay;

                if (engine.postFromControl (command))
                    test->songHits.push_back (place);
            }
        });

        schedule (test, 2300, [this, test] (Session& session)
        {
            session.poll();
            const auto played = totalHits (session) - test->hitsBeforeSong;
            test->report << "hits placed on the song: " << played << " of " << static_cast<int> (test->songHits.size())
                         << ", song at " << juce::String (session.getTrack().getPosition(), 2) << " s\n";
            test->expect (test->songHits.size() == 8 && played == 8, "hits handed over with a time were played while the song ran");
            test->expect (session.getTrack().isPlaying() && session.getTrack().getPosition() > 2.0, "the song kept playing");
            session.getTrack().setPlaying (false);
            test->expect (session.getAudio().getLateCallbackCount() < 5, "almost no late audio callbacks");

            // 10. 연주 로그: 지금까지 한 것이 파일에 제대로 적혔는지 읽어 본다.
            session.poll();
            session.flushPlayLog();
            test->ok = checkPlayLog (test->temp.getChildFile ("logs"), test->takeHits, test->songHits, test->report) && test->ok;

            // 11. 백업과 되돌리기
            test->ok = checkBackupRoundTrip (session, test->report) && test->ok;

            // 고쳤다고 알려 두면 다음 poll()이 마우스를 놓은 뒤에 저장한다 (창이 없으니 단추는 떨어져 있다).
            session.getKeymapDocument().setBindingProperty (0, "note", "saved after release");
            session.markKeymapEdited();
            session.poll();
            test->expect (session.getKeymapFile().loadFileAsString().contains ("saved after release"), "a marked keymap edit is saved by poll");

            // 12. 연습 기록: 로그에서 연주를 읽어 박자를 재고, 화면이 그것을 보여 주는지.
            //     로그에는 템포 120, 첫 박이 1초인 곡에 맞춰 친 것을 적는다. 화면은 친 것에서 박 격자를 찾아 잰다.
            const hvd::TempoMap grid (120.0, 1.0);
            constexpr double songLength = 40.0;
            auto& practice = dynamic_cast<PracticePage&> (headless->getPage (MainComponent::pageIndexFromName ("practice")));
            test->ok = checkPracticeLog (test->temp.getChildFile ("logs"), test->song, grid, songLength, test->report) && test->ok;
            test->ok = checkPracticeLogGenerated (test->temp.getChildFile ("logs-v3"), test->song, grid, songLength, test->report) && test->ok;
            test->ok = checkProblemText (test->temp, test->report) && test->ok;
            test->ok = checkPracticeSeeks (test->temp.getChildFile ("seek logs"), test->report) && test->ok;
            test->ok = checkSettingsFile (test->temp.getChildFile ("settings"), test->report) && test->ok;
            test->ok = checkDialogKeys (test->report) && test->ok;
            headless->showPage (MainComponent::pageIndexFromName ("practice"));
            test->expect (practice.getNumTakes() == 2, "practice page lists the takes found in the log folder");
            test->expect (headless->createComponentSnapshot (headless->getLocalBounds(), true, 1.0f).isValid(), "practice page draws a take");

            // 흐름 그래프에서 구간을 고르면 버튼이 구간 영상으로 바뀌고, 그 구간의 로그 시각이 나온다. Esc로 푼다.
            double sectionStart = 0.0, sectionEnd = 0.0;
            test->expect (practice.selectSections (0, 1, sectionStart, sectionEnd) && sectionEnd > sectionStart, "sections picked in the flow chart map to the log");
            practice.tick();
            const auto pickedText = practice.getVideoButtonText();
            test->expect (headless->createComponentSnapshot (headless->getLocalBounds(), true, 1.0f).isValid(), "practice page draws the picked sections");
            test->expect (practice.escapePressed(), "escape clears the picked sections");
            practice.tick();
            test->expect (pickedText != practice.getVideoButtonText(), "the video button tells a section clip from the whole take");

            // 13. 영상 만들기: 로그의 첫 연주 3초를 영상으로 만들어 본다 (로그 읽기, 소리 다시 내기, 그림, MP4 쓰기).
            // 이 검사가 남긴 로그에서 첫 타격을 찾아 그 앞뒤를 쓴다.
            auto firstHit = -1.0;
            juce::StringArray logLines;
            logLines.addLines (session.getPlayLogFile().loadFileAsString());

            for (const auto& line : logLines)
            {
                juce::var parsed;

                if (line.contains ("\"e\":\"hit\"") && juce::JSON::parse (line, parsed).wasOk())
                {
                    firstHit = static_cast<double> (parsed["t"]);
                    break;
                }
            }

            if (firstHit < 0.0)
            {
                test->expect (false, "a hit in the log to make a video of");
                finishSelfTest (test);
                return;
            }

            const auto videoFile = test->temp.getChildFile ("take.mp4");
            test->videoStart = firstHit - 0.5;
            test->expect (session.startVideo (session.getPlayLogFile(), test->videoStart, test->videoStart + 3.0, "selftest", videoFile).isEmpty(),
                          "video export started");
            waitForVideo (test, videoFile, 0);
        });

        // 리플레이는 화면 타이머가 돌아야 진행된다 (Session::poll). 창이 없어도 MainComponent의 타이머는 돈다.
    }

    /** 속도 올리기는 반주기가 이음매를 낸 바퀴로 센다. 이음매 뒤의 타격은 다음 바퀴로 간다. 스무 번 친 것으로는 박 격자를
        찾지 못해, 여덟 번 이상 친 바퀴 둘마다 속도를 올린다. 반주가 재생 중이고 속도 올리기가 켜져 있을 때 부른다. */
    static void checkTrainerLaps (SelfTest& test, Session& s)
    {
        auto& trainer = s.getLoopTrainer();
        const auto* kit = s.getKit();
        const auto pad = kit != nullptr ? kit->findPad ("snare") : -1;
        const auto speedBefore = trainer.getRule().speed;
        const auto lap = s.getTrack().getLapCount();

        hvd::HitEvent event;
        event.pad = static_cast<std::uint16_t> (juce::jmax (0, pad));
        event.velocity = 0.8f;
        event.origin.source = hvd::HitSource::mouse;

        if (kit != nullptr && pad >= 0)
            for (int i = 0; i < 20; ++i)
                trainer.addHit (event, *kit, 1.0 + 0.05 * i, lap + (i < 10 ? 0u : 1u));    // 열한 번째부터 다음 바퀴

        const auto afterOneLap = trainer.getRule().speed;
        trainer.reachLap (lap + 2);
        test.expect (pad >= 0 && afterOneLap == speedBefore && trainer.getRule().speed > speedBefore + 0.01f,
                     "speed trainer counts the laps the player turned");

        s.getTrack().setSpeed (speedBefore);    // 뒤 검사가 보던 속도로 되돌린다
        trainer.update (s.getTrackFile());
    }

    /** 영상의 [세로]는 반주·녹음 화면과 연습 기록 화면에 하나씩 있다. 한쪽에서 바꾸면 다른 쪽도 그 화면을 볼 때 따라간다. */
    void checkPortraitToggles (SelfTest& test)
    {
        auto& session = headless->getSession();
        auto& trackPage = headless->getPage (MainComponent::pageIndexFromName ("track"));
        auto& practicePage = headless->getPage (MainComponent::pageIndexFromName ("practice"));
        test.report << "\n[portrait toggles]\n";

        const auto toggleOf = [] (juce::Component& page) -> juce::ToggleButton*
        {
            for (auto* child : page.getChildren())
                if (auto* toggle = dynamic_cast<juce::ToggleButton*> (child); toggle != nullptr && toggle->getButtonText() == ko ("세로"))
                    return toggle;

            return nullptr;
        };

        auto* onTrack = toggleOf (trackPage);
        auto* onPractice = toggleOf (practicePage);

        if (onTrack == nullptr || onPractice == nullptr)
        {
            test.expect (false, "both pages have a portrait toggle");
            return;
        }

        const auto before = static_cast<bool> (session.getSetting ("videoPortrait", false));

        // 사용자가 누른 것처럼: 체크를 바꾸고 누름 처리를 부른다.
        const auto click = [] (juce::ToggleButton& toggle)
        {
            toggle.setToggleState (! toggle.getToggleState(), juce::dontSendNotification);
            toggle.onClick();
        };

        headless->showPage (MainComponent::pageIndexFromName ("track"));
        click (*onTrack);
        headless->showPage (MainComponent::pageIndexFromName ("practice"));
        practicePage.tick();
        test.expect (onPractice->getToggleState() == ! before, "the practice page follows a portrait change made on the track page");

        click (*onPractice);
        headless->showPage (MainComponent::pageIndexFromName ("track"));
        trackPage.tick();
        test.expect (onTrack->getToggleState() == before, "the track page follows a portrait change made on the practice page");

        session.setSetting ("videoPortrait", before);    // 검사가 바꾼 설정을 되돌린다
    }

    /** 영상이 다 만들어지면 파일을 확인하고, 다음 영상을 만들거나 검사를 맺는다.
        stage 0: 첫 연주, 1: 같은 구간을 세로로, 2와 3: 곡을 틀어 둔 채 처음 친 옛 로그와 새 로그 */
    void waitForVideo (const std::shared_ptr<SelfTest>& test, const juce::File& videoFile, int stage)
    {
        juce::Timer::callAfterDelay (50, [this, test, videoFile, stage]
        {
            if (headless == nullptr)
                return;

            auto& session = headless->getSession();

            if (session.isMakingVideo() && ++test->videoWaits < maxVideoWaits)
            {
                waitForVideo (test, videoFile, stage);
                return;
            }

            if (std::exchange (test->videoWaits, 0) >= maxVideoWaits)
            {
                session.cancelVideo();
                test->expect (false, "TIMEOUT: a video was not made in " + juce::String (maxVideoWaits / 20) + " s");
                finishSelfTest (test);
                return;
            }

            char head[8] {};

            if (juce::FileInputStream stream (videoFile); stream.openedOk())
                stream.read (head, 8);

            const char* const names[] = { "video export finished", "portrait video export finished", "video of an old log finished",
                                          "video of a new log finished", "video of a score finished" };
            test->report << "video: " << (session.didVideoFail() ? session.getVideoMessage() : juce::String ("made")) << ", "
                         << videoFile.getSize() / 1024 << " KB\n";
            test->expect (! session.didVideoFail() && session.getVideoMessage().isNotEmpty(), names[juce::jlimit (0, 4, stage)]);
            test->expect (videoFile.getSize() > 20 * 1024 && juce::String (head + 4, 4) == "ftyp", "the video is an MP4 file");

            // 드럼 그림은 화면 배율처럼 키워 그린다 (이름표가 영상 크기에 맞게 커진다). 세로 영상은 드럼이 높이의 38% 넘게 찬다
            // (기본 킷에서 앞뒤를 벌리기 전 3분의 1쯤, 벌린 뒤 42%).
            if (stage <= 1)
            {
                const auto note = session.getVideoReport().fromFirstOccurrenceOf ("kit drawn at ", false, false);
                const auto filling = note.fromFirstOccurrenceOf ("filling ", false, false).getIntValue();
                test->report << "kit drawn at " << note.upToFirstOccurrenceOf ("\n", false, false) << "\n";

                if (stage == 0)
                    test->expect (note.startsWith ("1.50x"), "a 1080p video draws the kit one and a half times the screen size");
                else
                    test->expect (note.startsWith ("2.00x") && filling >= 38,"a portrait video draws the kit twice the screen size and fills more of the height");
            }

            if (stage == 0)
            {
                // 같은 구간을 세로 영상으로 한 번 더 (세로 배치로 그리는 길).
                const auto tall = test->temp.getChildFile ("take-portrait.mp4");
                test->portraitBefore = session.getSetting ("videoPortrait", false);
                session.setSetting ("videoPortrait", true);
                test->expect (session.startVideo (session.getPlayLogFile(), test->videoStart, test->videoStart + 2.0, "selftest", tall).isEmpty(),
                              "portrait video export started");
                waitForVideo (test, tall, 1);
                return;
            }

            if (stage == 1)
                session.setSetting ("videoPortrait", test->portraitBefore);    // 검사가 바꾼 설정을 되돌린다

            if (stage == 2 || stage == 3)
            {
                // 보고서의 "track sync within 0.01 ms", "backing played 2.11 s"를 읽는다.
                const auto videoReport = session.getVideoReport();
                const auto backing = videoReport.fromFirstOccurrenceOf ("backing played ", false, false).getDoubleValue();
                const auto syncMs = videoReport.fromFirstOccurrenceOf ("track sync within ", false, false).getDoubleValue();
                const auto expected = stage == 2 ? 2.11 : 1.10;
                test->report << (stage == 2 ? "old" : "new") << " log: backing played " << juce::String (backing, 2) << " s of "
                             << juce::String (expected, 2) << " s, track sync within " << juce::String (syncMs, 2) << " ms\n";

                if (stage == 2)
                    test->expect (backing > 2.0 && syncMs < 5.0, "the backing of an old log plays from the start of the clip");
                else
                    test->expect (std::abs (backing - expected) < 0.05 && syncMs < 5.0,
                                  "the backing of a new log starts when the track was played, read from the backings folder");
            }

            if (stage == 1 || stage == 2)
            {
                // 곡을 틀어 둔 채 처음 친 로그. 첫 타격(199.99초) 1.5초 앞부터 만든다.
                // stage 1: 2026-12-02 전의 로그(version 1). 곡을 연 줄이 재생 줄보다 몇 ms 늦고, 재생 줄은 첫 타격 때의 것이다.
                //          언제 틀었는지 몰라 그 전에도 곡이 흘렀다고 보고 구간 처음부터 깐다.
                // stage 2: version 2. 재생 줄이 튼 때(199.5초)의 것이라 거기서부터 깐다.
                //          곡은 드럼 뺀 반주다. 로그에는 옛 자리(charts 폴더)로 적혀 있고 파일은 반주 폴더에 있다.
                const auto old = stage == 1;
                const auto folder = test->temp.getChildFile (old ? "old log" : "new log");
                const auto song = folder.getChildFile ("log song.wav");
                const auto log = folder.getChildFile ("play.jsonl");
                const auto backing = session.getBackings().getFolder().getChildFile ("0123abcd.backing.ogg");
                const auto logged = old ? song : test->temp.getChildFile ("charts").getChildFile (backing.getFileName());
                folder.createDirectory();
                backing.getParentDirectory().createDirectory();

                juce::StringArray lines;
                lines.add (PlayLog::Line (200.0, "start").integer ("version", old ? 1 : 2).text ("time", "2026-12-01T21:00:00.000+09:00").toString());
                lines.add (PlayLog::Line (200.0, "kit").text ("folder", "default").toString());
                lines.add (PlayLog::Line (200.0, "tempo").number ("bpm", 120.0, 2).integer ("beatsPerBar", 4).flag ("metronome", false).toString());
                lines.add (PlayLog::Line (old ? 200.003 : 199.5, "track").text ("file", logged.getFullPathName()).number ("length", 12.0, 3).toString());
                lines.add (PlayLog::Line (old ? 199.997 : 199.5, "play").number ("song", old ? 5.0 : 4.5, 4).number ("speed", 1.0, 3).toString());

                for (int i = 0; i < 4; ++i)
                    lines.add (PlayLog::Line (199.99 + 0.5 * i, "hit").text ("pad", i % 2 == 0 ? "snare" : "kick").number ("v", 0.9, 3)
                                                                       .text ("src", "key").number ("song", 4.993 + 0.5 * i, 4).toString());

                const auto clip = test->temp.getChildFile (old ? "old-log.mp4" : "new-log.mp4");
                test->expect (writeSineWav (song, 12.0, 44100.0) && (old || writeAsOgg (song, backing))
                                  && log.replaceWithText (lines.joinIntoString ("\n") + "\n")
                                  && session.startVideo (log, 199.99 - VideoExport::leadSeconds, 200.6, "selftest", clip).isEmpty(),
                              old ? "video of an old log started" : "video of a new log started");
                waitForVideo (test, clip, stage + 1);
                return;
            }

            if (stage == 3)
            {
                // 악보 영상: 보기 악보의 첫 두 마디(곡의 2초 ~ 6초)를 곡과 함께. 앞에 1.5초, 뒤에 1초가 붙어 6.5초다.
                // 드럼은 악보의 음표대로 치고, 그림 위쪽에 악보 두 줄이 놓인다.
                const auto clip = test->temp.getChildFile ("score.mp4");

                test->expect (session.addScore (makeDemoScore (test->song), "video").isEmpty()
                                  && session.startScoreVideo (0, 2, clip).isEmpty() && session.isMakingVideo(),
                              "video of a score started");
                waitForVideo (test, clip, 4);
                return;
            }

            if (stage == 4)
            {
                const auto videoReport = session.getVideoReport();
                const auto hits = videoReport.fromFirstOccurrenceOf ("hits ", false, false).getIntValue();
                const auto length = videoReport.fromFirstOccurrenceOf ("length ", false, false).getDoubleValue();
                const auto backing = videoReport.fromFirstOccurrenceOf ("backing played ", false, false).getDoubleValue();
                const auto syncMs = videoReport.fromFirstOccurrenceOf ("track sync within ", false, false).getDoubleValue();
                const auto expectedHits = static_cast<int> (hvd::copyBars (*session.getScores().getCurrent(), 0, 2).notes.size());

                test->report << "score video: " << hits << " hits of " << expectedHits << " notes, " << juce::String (length, 2) << " s, backing "
                             << juce::String (backing, 2) << " s, track sync within " << juce::String (syncMs, 2) << " ms, "
                             << videoReport.fromFirstOccurrenceOf ("score drawn at ", true, false).upToFirstOccurrenceOf ("\n", false, false) << "\n";
                test->expect (hits == expectedHits && std::abs (length - 6.5) < 0.01, "the drums of the score video play the notes of the chosen bars");
                test->expect (std::abs (backing - 6.5) < 0.1 && syncMs < 5.0, "the song of the score runs under them in its place");
                test->expect (videoReport.contains ("score drawn at "), "the score is drawn above the kit");
                // 이 실행이 쓴 파일만 본다 (다른 실행이 같은 때에 영상을 만들고 있을 수 있다).
                test->expect (session.getScoreVideoLog() != juce::File() && ! session.getScoreVideoLog().existsAsFile(),
                              "the notes written out for the video are cleaned up");
            }

            finishSelfTest (test);
        });
    }

    void finishSelfTest (const std::shared_ptr<SelfTest>& test)
    {
        if (std::exchange (test->finished, true))
            return;

        if (headless != nullptr)
        {
        {
            checkDeviceRecovery (*test);
            checkNoticeBand (*test);
            checkPortraitToggles (*test);
        }
        }

        test->earlyLog = nullptr;    // 세션을 읽으므로 세션보다 먼저
        headless = nullptr;

        // 14. 읽지 못하는 킷과 키 배열, 큰 변경 앞의 백업. 세션을 따로 열므로 화면 세션을 닫은 뒤에 한다 (오디오 장치를 겹쳐 열지 않게).
        test->ok = checkSmallKitFiles (test->temp, test->report) && test->ok;
        test->ok = checkEditPages (test->temp, test->report) && test->ok;

        // 15. 검사가 사용자의 기본 킷과 기본 키 배열을 다시 쓰지 않았는지
        auto untouched = true;

        for (const auto& [file, text] : test->untouched)
            untouched = untouched && file.loadFileAsString() == text;

        test->report << "\n[user files]\n";
        test->expect (untouched, "kits/default/kit.json and keymaps/default.json are as they were");

        if (test->deviceSkipped)
            test->report = "DEVICE CHECKS SKIPPED: the output device could not be opened (another program may be using it in exclusive mode).\n"
                           "Sound, recording, backing track, replay, play log and video were not checked.\n\n"
                         + test->report;

        test->report << "\nresult: " << (! test->ok ? "FAILED" : (test->deviceSkipped ? "DEVICE CHECKS SKIPPED (the rest passed)" : "ALL OK")) << "\n";
        writeReport (test->reportPath, test->report);
        test->temp.deleteRecursively();

        setApplicationReturnValue (! test->ok ? 1 : (test->deviceSkipped ? 3 : 0));
        quit();
    }

    /** 소리 장치를 잃거나 다른 장치로 옮겨 간 뒤 되살아나는지. 장치를 닫았다 여니 검사 끝에 부른다. */
    void checkDeviceRecovery (SelfTest& test)
    {
        auto& session = headless->getSession();
        auto& audio = session.getAudio();
        auto& manager = audio.getDeviceManager();
        test.report << "\n[device recovery]\n";

        const auto flowing = [&audio]
        {
            const auto before = audio.getCallbackCount();

            for (int i = 0; i < 200 && audio.getCallbackCount() - before < 5; ++i)
                juce::Thread::sleep (5);

            return audio.getCallbackCount() - before >= 5;
        };

        // 장치가 열리지 않았으면(다른 프로그램이 독점 모드로 쓰는 중) 장치를 닫았다 여는 검사는 건너뛴다.
        if (! test.deviceSkipped)
        {
            // 1. 장치가 닫혔다 (빠짐, 세션 만료). 알리고, 살피면 고른 장치로 다시 연다. 같은 레이트로 열리면 녹음은 이어진다.
            //    장치가 멈춘 동안 지시 큐가 차서 넘기지 못한 킷은 장치가 돌아온 뒤에 넘긴다.
            const auto reopens = audio.getReopenCount();
            test.expect (audio.startRecording (test.temp.getChildFile ("across a reopen.wav"), false).isEmpty(), "recording before losing the device");
            manager.closeAudioDevice();
            const auto lost = session.getAudioError();

            for (int i = 0; i < 300; ++i)
                session.chokePads ({ 0 });

            session.reloadKit();
            const auto waiting = session.isKitWaitingForEngine();
            audio.watchDevice (true);
            const auto back = audio.getStatus().open && flowing();
            session.poll();

            test.report << "while lost: " << lost << "\n";
            test.expect (lost.isNotEmpty() && waiting, "a lost device is reported, and a kit changed meanwhile waits");
            test.expect (back && audio.getReopenCount() == reopens + 1 && session.getAudioError().isEmpty(), "the chosen device opens again and the report clears");
            test.expect (! session.isKitWaitingForEngine(), "the waiting kit reaches the engine");
            test.expect (! audio.takeRecordingCut() && audio.isRecording(), "a recording goes on when the device comes back at the same rate");
            audio.stopRecording();

            // 2. 고른 장치가 빠져 JUCE가 다른 장치로 옮겨 갔다 (고른 설정은 그대로). 고른 장치가 목록에 있으면 되돌아간다.
            const auto chosenType = manager.getCurrentAudioDeviceType();
            const juce::String otherType (chosenType == "Windows Audio" ? "Windows Audio (Low Latency Mode)" : "Windows Audio");
            manager.setCurrentAudioDeviceType (otherType, false);
            const auto moved = manager.getCurrentAudioDevice() != nullptr && manager.getCurrentAudioDeviceType() == otherType;
            const auto elsewhere = session.getAudioError();
            audio.watchDevice (true);

            test.report << "on another device: " << elsewhere << "\n";
            test.expect (moved && elsewhere.isNotEmpty(), "running on another device is reported");
            test.expect (manager.getCurrentAudioDeviceType() == chosenType && audio.getStatus().open && flowing() && session.getAudioError().isEmpty(),
                         "it moves back to the chosen device");
        }

        // 3. 대체 장치로 옮겨 간 동안 MIDI 장치를 열면 JUCE가 대체 장치를 고른 장치로 적는다. 파일에는 고른 장치를 남기고 MIDI만 받는다.
        juce::XmlElement chosen ("DEVICESETUP"), fallback ("DEVICESETUP");
        chosen.setAttribute ("deviceType", "Windows Audio (Exclusive Mode)");
        chosen.setAttribute ("audioOutputDeviceName", "Speakers");
        chosen.setAttribute ("audioDeviceBufferSize", 144);
        fallback.setAttribute ("deviceType", "Windows Audio (Exclusive Mode)");
        fallback.setAttribute ("audioOutputDeviceName", "Monitor");
        fallback.setAttribute ("audioDeviceBufferSize", 480);
        fallback.setAttribute ("defaultMidiOutput", "synth");
        fallback.createNewChildElement ("MIDIINPUT")->setAttribute ("name", "pads");

        const auto kept = AudioHost::settingsToKeep (&chosen, fallback, false);
        const auto picked = AudioHost::settingsToKeep (&chosen, fallback, true);
        test.expect (kept->getStringAttribute ("audioOutputDeviceName") == "Speakers" && kept->getIntAttribute ("audioDeviceBufferSize") == 144
                         && kept->getChildByName ("MIDIINPUT") != nullptr && kept->getStringAttribute ("defaultMidiOutput") == "synth",
                     "a fallback device is not saved as the chosen one, its MIDI settings are");
        test.expect (picked->getStringAttribute ("audioOutputDeviceName") == "Monitor", "a device picked in the settings window is saved");
    }

    /** 문제 띠는 화면 아래에 따로 자리를 차지해 아래 줄(반주 줄, 킷의 추가·삭제)을 가리지 않는다.
        마우스 맡기기를 그만두게 해 문제 한 줄을 만든다. 검사 끝에 부르므로 다른 검사에 닿지 않는다. */
    void checkNoticeBand (SelfTest& test)
    {
        // 맡기기를 그만둔 뒤 화면 배치(모니터, 창의 배율)가 바뀌면 다시 맡긴다. 같은 배치면 그대로 둔다.
        auto& session = headless->getSession();
        session.giveUpMouseTakeover (5);
        session.retryMouseTakeover (5);
        const auto stays = session.hasGivenUpMouseTakeover();
        session.retryMouseTakeover (6);
        test.expect (stays && ! session.hasGivenUpMouseTakeover(), "the input side takes clicks again after the screen layout changes");

        session.giveUpMouseTakeover();
        headless->refreshStatus();

        const NoticeBand* band = nullptr;

        for (const auto* child : headless->getChildren())
            if (const auto* found = dynamic_cast<const NoticeBand*> (child))
                band = found;

        auto covers = band == nullptr || ! band->isVisible();

        for (int page = 0; page < MainComponent::numPages; ++page)
            covers = covers || band->getBounds().intersects (headless->getPage (page).getBounds());

        test.report << "\n[notice band]\n";
        test.expect (! covers, "the notice band does not cover the pages");

        // 펼친 띠처럼 같은 창에서 위에 겹친 부품이 가린 자리는 입력 스레드에 넘기지 않는다 (클릭은 그 부품이 받는다).
        juce::Component window, drums, cover, below;
        window.setBounds (0, 0, 400, 300);
        window.addAndMakeVisible (drums);
        window.addAndMakeVisible (cover);
        window.addChildComponent (below, 0);    // 그림 아래에 깔린 것은 셈하지 않는다
        drums.setBounds (0, 40, 400, 200);
        below.setBounds (drums.getBounds());
        below.setVisible (true);

        const auto areaWith = [&] (juce::Rectangle<int> bounds)
        {
            cover.setBounds (bounds);
            return MouseRouter::visibleScreenArea (drums);
        };

        test.expect (areaWith ({ 0, 260, 400, 40 }) == drums.getScreenBounds(), "a part beside the drums does not cut them");
        test.expect (areaWith ({ 0, 180, 400, 120 }) == drums.getScreenBounds().withBottom (180), "a band over the bottom of the drums cuts it off");
        test.expect (areaWith ({ 100, 100, 50, 50 }).isEmpty(), "a part over the middle of the drums stops the input side");

        cover.setInterceptsMouseClicks (false, false);
        test.expect (areaWith ({ 0, 180, 400, 120 }) == drums.getScreenBounds(), "a part that ignores clicks does not cut the drums");
    }

    void runMouseCheck (const juce::String& path)
    {
        checkWindow = std::make_unique<juce::DocumentWindow> ("HVD mouse check", juce::Colours::black, 0, true);
        checkWindow->setUsingNativeTitleBar (true);
        checkProbe = std::make_unique<juce::Component>();

        auto* content = new juce::Component();
        content->setSize (480, 300);
        content->addAndMakeVisible (*checkProbe);
        checkProbe->setBounds (37, 53, 201, 103);
        checkWindow->setContentOwned (content, true);
        checkWindow->setTopLeftPosition (120, 120);
        checkWindow->setAlwaysOnTop (true);    // 다른 창이 가리면 WindowFromPoint가 그 창을 찾아 잴 수 없다
        checkWindow->setVisible (true);
        applyWindowIcons (checkWindow->getWindowHandle());

        auto check = std::make_shared<MouseCheck>();

        juce::Timer::callAfterDelay (600, [this, path, check]
        {
            auto& report = check->report;

            if (auto* peer = checkWindow->getPeer())
            {
                // 제목 줄과 작업 표시줄의 아이콘이 실행 파일에 든 것의 제 크기 그림인지
                check->expect (countWindowIcons (peer->getNativeHandle()) == 2, "the window carries the program icon in both sizes");

                const auto& displays = juce::Desktop::getInstance().getDisplays();
                const auto fromJuce = displays.logicalToPhysical (checkProbe->localAreaToGlobal (checkProbe->getLocalBounds().toFloat()));
                int x = 0, y = 0;
                double scale = 1.0;

                if (hvd::RawKeyboard::clientOriginOf (peer->getNativeHandle(), x, y, scale))
                {
                    // Windows 쪽: 창 클라이언트 영역의 왼쪽 위 + 창 안의 자리(논리 좌표) × 창의 배율
                    const auto inWindow = peer->getComponent().getLocalArea (checkProbe.get(), checkProbe->getLocalBounds()).toFloat();
                    const auto s = static_cast<float> (scale);
                    const juce::Rectangle<float> fromWindows (static_cast<float> (x) + inWindow.getX() * s, static_cast<float> (y) + inWindow.getY() * s,
                                                              inWindow.getWidth() * s, inWindow.getHeight() * s);

                    report << "scale " << scale << "\n"
                           << "juce    " << fromJuce.toString() << "\n"
                           << "windows " << fromWindows.toString() << "\n";

                    check->expect (std::abs (fromJuce.getX() - fromWindows.getX()) <= 1.5f && std::abs (fromJuce.getY() - fromWindows.getY()) <= 1.5f
                                     && std::abs (fromJuce.getRight() - fromWindows.getRight()) <= 1.5f
                                     && std::abs (fromJuce.getBottom() - fromWindows.getBottom()) <= 1.5f,
                                   "physical coordinates match Windows");

                    // 연주 자리는 창의 배율 하나로 바꾼다 (배율이 다른 모니터에 걸친 창에서도 맞게).
                    const auto target = MouseRouter::makeTarget (*checkProbe, checkProbe->getLocalBounds().toFloat(), hvd::MouseTarget::Shape::rectangle, 0, 0);
                    report << "target  " << target.left << " " << target.top << " " << target.right << " " << target.bottom << "\n";
                    check->expect (std::abs (target.left - fromWindows.getX()) <= 0.5f && std::abs (target.top - fromWindows.getY()) <= 0.5f
                                     && std::abs (target.right - fromWindows.getRight()) <= 0.5f && std::abs (target.bottom - fromWindows.getBottom()) <= 0.5f,
                                   "mouse targets use the window's own scale");

                    startBusyMouseCheck (check, fromWindows.getCentre().roundToInt(), peer->getNativeHandle());
                }
            }

            if (! check->worker.joinable())
                check->expect (false, "window found");

            // 화면 스레드가 바쁜 시간(300ms)이 지나 일꾼 스레드가 끝날 때를 넉넉히 기다린다.
            juce::Timer::callAfterDelay (500, [this, path, check]
            {
                finishBusyMouseCheck (*check);
                checkCoveringWindows (*check);

                // 팝업 메뉴를 닫은 뒤에는 다시 받는다.
                juce::Timer::callAfterDelay (100, [this, path, check]
                {
                    const auto area = MouseRouter::visibleScreenArea (*checkProbe);
                    check->expect (! MouseRouter::isCoveredByOtherWindow (*checkProbe, area), "takes clicks again after the menu closed");

                    writeReport (path, check->report + "result: " + (check->ok ? "ALL OK" : "FAILED") + "\n");
                    setApplicationReturnValue (check->ok ? 0 : 1);
                    checkWindow = nullptr;
                    checkProbe = nullptr;
                    quit();
                });
            });
        });
    }

    /** --mousecheck가 단계 사이에 들고 다니는 것들. */
    struct MouseCheck
    {
        juce::String report;
        bool ok = true;

        std::thread worker;
        std::atomic<bool> workerDone { false };
        double newPathMs = -1.0, oldPathMs = -1.0;
        int handlerCalls = 0;
        bool oldPathFoundWindow = false;

        void expect (bool condition, const juce::String& what)
        {
            ok = ok && condition;
            report << (condition ? "ok      " : "FAILED  ") << what << "\n";
        }
    };

    static constexpr int busyMouseCheckMs = 300;

    /** 화면 스레드를 잠깐 붙잡아 둔 동안 다른 스레드에서 입력 스레드의 클릭 처리(processRawMouse)와
        WindowFromPoint만 따로 부를 때 걸리는 시간을 잰다. point는 검사 창 안의 한 점(모니터의 실제 화소). */
    void startBusyMouseCheck (const std::shared_ptr<MouseCheck>& check, juce::Point<int> point, void* window)
    {
        check->worker = std::thread ([check, point, window]
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (50));    // 화면 스레드가 바빠질 때까지

            hvd::RawKeyboard probe;    // 스레드는 띄우지 않는다. 창을 정해 두지 않았으므로 맨 앞 창 확인은 지나간다
            probe.setMouseHandlerForTesting ([check] (hvd::RawKeyboard::MouseButton, int, int) { ++check->handlerCalls; });

            constexpr unsigned leftButtonDown = 0x0001;    // RI_MOUSE_LEFT_BUTTON_DOWN
            const auto start = juce::Time::getMillisecondCounterHiRes();
            probe.processRawMouse (leftButtonDown, point.x, point.y);
            check->newPathMs = juce::Time::getMillisecondCounterHiRes() - start;

            check->oldPathMs = hvd::RawKeyboard::windowFromPointMs (point.x, point.y, window, check->oldPathFoundWindow);
            check->workerDone.store (true);
        });

        juce::Thread::sleep (busyMouseCheckMs);    // 화면 스레드가 그림을 그리거나 킷을 읽는 중인 것처럼
    }

    static void finishBusyMouseCheck (MouseCheck& check)
    {
        if (! check.worker.joinable())
            return;

        // 다른 프로그램의 창이 답하지 않아 아직 끝나지 않았으면 기다리지 않는다 (그 창 때문에 화면 스레드가 묶이지 않게).
        if (! check.workerDone.load())
        {
            check.worker.detach();
            check.expect (false, "timing thread finished");
            return;
        }

        check.worker.join();
        check.report << "while the UI thread was busy for " << busyMouseCheckMs << " ms:\n"
                     << "  click handling on the input side " << juce::String (check.newPathMs, 3) << " ms\n"
                     << "  WindowFromPoint (window check) " << juce::String (check.oldPathMs, 1) << " ms"
                     << (check.oldPathFoundWindow ? "" : " (another window was on top at that point)") << "\n";

        check.expect (check.handlerCalls == 1 && check.newPathMs >= 0.0 && check.newPathMs < 5.0,
                      "input side does not wait for the UI thread");
    }

    /** 다른 창이 연주 자리를 가리거나 입력을 붙잡고 있으면 입력 스레드에 클릭을 맡기지 않는다. */
    void checkCoveringWindows (MouseCheck& check)
    {
        const auto area = MouseRouter::visibleScreenArea (*checkProbe);
        const auto covered = [this, &area] { return MouseRouter::isCoveredByOtherWindow (*checkProbe, area); };

        check.expect (! area.isEmpty() && ! covered(), "takes clicks when nothing covers the window");

        // 클릭을 받지 않는 창(툴팁 같은 것)이 겹친 것은 괜찮다. 클릭을 받는 창이 겹치면 받지 않는다.
        juce::Component overlay;
        overlay.setBounds (area.reduced (20));
        overlay.addToDesktop (juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresMouseClicks);
        overlay.setVisible (true);
        check.expect (! covered(), "a window that ignores clicks (tooltip) does not count");

        overlay.removeFromDesktop();
        overlay.addToDesktop (juce::ComponentPeer::windowIsTemporary);
        overlay.setVisible (true);
        check.expect (covered(), "a window over the drums blocks the input side");

        overlay.setTopLeftPosition (area.getRight() + 40, area.getY());
        check.expect (! covered(), "a window beside the drums does not");
        overlay.removeFromDesktop();

        // 대화 상자와 팝업 메뉴는 모달이다. 떠 있는 동안은 그 밖을 눌러도 화면이 클릭을 받지 않는다.
        juce::Component dialog;
        dialog.enterModalState (false);
        check.expect (covered(), "a modal dialog blocks the input side");
        dialog.exitModalState (0);
        check.expect (! covered(), "and stops blocking when it closes");

        juce::PopupMenu menu;
        menu.addItem (1, "mouse check");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area.withSizeKeepingCentre (2, 2)));
        check.expect (covered(), "an open popup menu blocks the input side");
        juce::PopupMenu::dismissAllActiveMenus();
    }

    void saveScreenshot (const juce::String& path, int page, int afterMs, std::vector<hvd::KeyCode> pressKeys, bool footswitch,
                         juce::File trackFile, const juce::String& scoreArgument)
    {
        // 연습 기록 화면은 사용자의 연주 로그를 읽어서 그린다. 읽기만 하고, 이 실행에서는 로그를 남기지 않는다.
        auto options = headlessOptions();
        options.playLogFolder = options.dataRoot.getChildFile ("logs");
        options.writePlayLog = false;

        // 악보는 임시 폴더에 둔다 (사용자의 악보 폴더는 읽지도 쓰지도 않는다).
        screenshotScores = juce::File::getSpecialLocation (juce::File::tempDirectory)
                               .getChildFile ("hvd-screenshot-scores-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
        options.scoresFolder = screenshotScores;

        headless = std::make_unique<MainComponent> (options);
        headless->getSession().getAudio().setOutputMuted (true);

        if (scoreArgument.isNotEmpty())
        {
            hvd::Score score;
            auto name = juce::String ("demo");

            if (scoreArgument == "demo")
            {
                score = makeDemoScore (trackFile);
            }
            else
            {
                const auto file = resolvePath (scoreArgument);
                name = file.getFileNameWithoutExtension();

                if (! readScoreFile (file, score))
                {
                    std::fprintf (stderr, "score not read: %s\n", file.getFullPathName().toRawUTF8());
                    screenshotStatesApplied = false;
                }
                else if (trackFile == juce::File() && score.hasSong())
                {
                    trackFile = juce::File::createFileWithoutCheckingPath (fromUtf8 (score.songFile));
                }
            }

            if (const auto error = headless->getSession().addScore (std::move (score), name); error.isNotEmpty())
                screenshotStatesApplied = false;
        }

        if (screenshotSize.x > 0 && screenshotSize.y > 0)
            headless->setSize (juce::jlimit (400, 4000, screenshotSize.x), juce::jlimit (300, 3000, screenshotSize.y));

        headless->showPage (page);

        if (footswitch)
            headless->getSession().pretendFootswitchConnected();

        if (trackFile.existsAsFile())
            headless->getSession().loadTrack (trackFile);

        juce::Timer::callAfterDelay (250, [this, page, pressKeys = std::move (pressKeys)]
        {
            if (headless == nullptr)
                return;

            applyScreenshotStates (page);

            // 패드가 켜진 모습도 보이도록 키 몇 개를 누른 뒤에 찍는다. 기본은 Space, J, D.
            auto& session = headless->getSession();

            // 반주는 재생기가 곡을 받은 뒤에 옮긴다.
            if (session.getTrack().getLength() > 0.0)
                session.getTrack().seek (session.getTrack().getLength() / 3.0);

            for (const auto key : pressKeys.empty() ? std::vector<hvd::KeyCode> { 0x39, 0x24, 0x20 } : pressKeys)
                session.handleKey (key, true);
        });

        juce::Timer::callAfterDelay (juce::jmax (300, afterMs), [this, path]
        {
            auto file = resolvePath (path);
            file.deleteFile();

            if (headless != nullptr)
            {
                headless->refreshStatus();
                const auto image = headless->createComponentSnapshot (headless->getLocalBounds(), true, 2.0f);

                if (auto stream = file.createOutputStream())
                {
                    juce::PNGImageFormat png;
                    png.writeImageToStream (image, *stream);
                }
            }

            setApplicationReturnValue (file.existsAsFile() && screenshotStatesApplied ? 0 : 1);
            headless = nullptr;
            screenshotScores.deleteRecursively();
            quit();
        });
    }

    /** --scorevideo: 창 없이 세션을 열어 악보 하나를 영상으로 만들고 끝낸다. 악보는 임시 폴더에 둔다. */
    void makeScoreVideo (const juce::String& reportPath, const juce::File& output, const juce::String& scoreArgument, const juce::File& trackFile,
                         int firstBar, int numBars, bool portrait)
    {
        auto options = headlessOptions();
        screenshotScores = juce::File::getSpecialLocation (juce::File::tempDirectory)
                               .getChildFile ("hvd-score-video-scores-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
        options.scoresFolder = screenshotScores;

        headless = std::make_unique<MainComponent> (options);
        auto& session = headless->getSession();
        session.getAudio().setOutputMuted (true);
        session.setSetting ("videoPortrait", portrait);

        hvd::Score score;
        juce::String failure;

        if (scoreArgument.isEmpty() || scoreArgument == "demo")
            score = makeDemoScore (trackFile);
        else if (! readScoreFile (resolvePath (scoreArgument), score))
            failure = "score not read: " + scoreArgument;

        if (failure.isEmpty())
            failure = session.addScore (std::move (score), "video");

        if (failure.isEmpty())
            failure = session.startScoreVideo (firstBar, numBars, output);

        if (failure.isNotEmpty())
        {
            writeReport (reportPath, "FAILED: " + failure + "\n");
            finishScoreVideo (1);
            return;
        }

        waitForScoreVideo (reportPath, juce::Time::getMillisecondCounterHiRes());
    }

    void waitForScoreVideo (const juce::String& reportPath, double startedAt)
    {
        juce::Timer::callAfterDelay (100, [this, reportPath, startedAt]
        {
            if (headless == nullptr)
                return;

            auto& session = headless->getSession();
            const auto seconds = (juce::Time::getMillisecondCounterHiRes() - startedAt) / 1000.0;

            if (session.isMakingVideo() && seconds < 1800.0)
            {
                waitForScoreVideo (reportPath, startedAt);
                return;
            }

            const auto timedOut = session.isMakingVideo();

            if (timedOut)
                session.cancelVideo();

            const auto failed = timedOut || session.didVideoFail();
            writeReport (reportPath, (failed ? "FAILED: " + (timedOut ? juce::String ("TIMEOUT") : session.getVideoMessage()) + "\n" : juce::String())
                                         + session.getVideoReport() + "made in " + juce::String (seconds, 1) + " s\n");
            finishScoreVideo (failed ? 1 : 0);
        });
    }

    void finishScoreVideo (int exitCode)
    {
        headless = nullptr;
        screenshotScores.deleteRecursively();
        setApplicationReturnValue (exitCode);
        quit();
    }

    /** --scoresheet: 창 없이 세션을 열어 악보 하나를 종이 악보(PDF나 PNG)로 내보내고 끝낸다. 악보는 임시 폴더에 둔다. */
    void makeScoreSheet (const juce::String& reportPath, const juce::File& output, const juce::String& scoreArgument, int barsPerRow, bool plain)
    {
        auto options = headlessOptions();
        screenshotScores = juce::File::getSpecialLocation (juce::File::tempDirectory)
                               .getChildFile ("hvd-score-sheet-scores-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
        options.scoresFolder = screenshotScores;

        headless = std::make_unique<MainComponent> (options);
        auto& session = headless->getSession();
        session.getAudio().setOutputMuted (true);

        // 악보 화면에서 고르는 것들. 이 실행의 설정은 파일에 남지 않는다.
        if (barsPerRow > 0)
            session.setSetting ("scoreBarsPerRow", barsPerRow);

        session.setSetting ("scoreColours", ! plain);

        hvd::Score score;
        juce::String failure;

        if (scoreArgument.isEmpty() || scoreArgument == "demo")
            score = makeDemoScore ({});
        else if (! readScoreFile (resolvePath (scoreArgument), score))
            failure = "score not read: " + scoreArgument;

        const auto numBars = score.barCount();

        if (failure.isEmpty() && (output == juce::File() || output.isDirectory()))
            failure = "no file to write (is --out given, and is it a file name?)";

        if (failure.isEmpty())
            failure = session.addScore (std::move (score), "sheet");

        scoresheet::Result made;
        const auto began = juce::Time::getMillisecondCounterHiRes();

        if (failure.isEmpty())
            failure = output.hasFileExtension ("pdf") ? session.exportScoreAsPdf (output, &made) : session.exportScoreAsImages (output, &made);

        const auto seconds = (juce::Time::getMillisecondCounterHiRes() - began) / 1000.0;
        juce::String report;

        if (failure.isNotEmpty())
        {
            report << "FAILED: " << failure << "\n";
        }
        else
        {
            const auto layout = scoresheet::layoutFor (numBars, static_cast<int> (session.getSetting ("scoreBarsPerRow", 4)));
            juce::StringArray rowsOnPages;

            for (const auto& page : layout.pages)
                rowsOnPages.add (juce::String (page.numRows));

            report << numBars << " bars, " << layout.barsPerRow << " to a row, " << (plain ? "plain" : "coloured") << " heads\n"
                   << "pages " << made.numPages << ", rows " << made.numRows << " (" << rowsOnPages.joinIntoString (", ") << "), row height "
                   << juce::String (layout.rowHeight * 0.254f, 1) << " mm, drawn at " << juce::String (layout.scale, 3) << "x\n";

            for (const auto& file : made.files)
                report << "file " << file.getFileName() << " " << juce::String (static_cast<double> (file.getSize()) / 1024.0, 1) << " KB\n";

            report << "made in " << juce::String (seconds, 2) << " s\nALL OK\n";
        }

        writeReport (reportPath, report);
        finishScoreVideo (failure.isEmpty() ? 0 : 1);
    }

    /** --screenshot --state의 상태를 만든다. 화면의 단추를 누른 것과 같은 길이다. 못 만든 것이 있으면 종료 코드가 1이다. */
    void applyScreenshotStates (int pageIndex)
    {
        auto& page = headless->getPage (pageIndex);

        for (const auto& state : screenshotStates)
        {
            auto done = false;

            if (state == "tiles")
                done = pressButton (page, ko ("타일"));
            else if (state == "edit")
                done = pressButton (page, ko ("배치 편집")) || pressButton (page, ko ("편집"));    // 연주 화면의 배치 편집, 악보 화면의 편집
            else if (state == "notice")
                done = (headless->getSession().giveUpMouseTakeover(), true);    // 마우스 맡기기를 그만두면 문제 띠에 한 줄이 뜬다
            else if (state == "drumless")
                done = (headless->getSession().setDrumless (true), true);    // --track으로 준 곡의 드럼 뺀 반주로 바꾼다 (없으면 만들기 시작한다)
            else if (state == "hover")
                done = hoverOnScore (page);    // 악보를 고치는 중에 마우스를 빈 칸에 올린 모습 (놓일 음표와 악기 이름)
            else if (auto& track = headless->getSession().getTrack(); state == "loop" && track.getLength() > 0.0)
                done = (track.setLoop (track.getLength() * 0.25, track.getLength() * 0.45, true), true);    // 찍는 자리(3분의 1)를 걸친 구간을 반복한다

            if (! done)
            {
                std::fprintf (stderr, "screenshot state not made: %s\n", state.toRawUTF8());
                screenshotStatesApplied = false;
            }
        }
    }

    /** 악보 화면에서, 보이는 첫 줄의 둘째 마디에 있는 스네어 자리의 빈 칸에 마우스를 올린 것처럼 한다. 악보 화면이 아니면 false. */
    bool hoverOnScore (juce::Component& page)
    {
        auto* scorePage = dynamic_cast<ScorePage*> (&page);
        const auto* score = headless->getSession().getScores().getCurrent();

        if (scorePage == nullptr || score == nullptr)
            return false;

        auto& view = scorePage->getScoreView();
        const auto bar = view.getFirstRow() * view.getBarsPerRow() + 1;
        view.hoverAt (view.pointOf (static_cast<std::int64_t> (bar) * score->ticksPerBar() + 240, 1));
        return true;
    }

    /** parent 아래에서 글이 text인 단추를 찾아 누른다 (onClick). 못 찾으면 false. */
    static bool pressButton (juce::Component& parent, const juce::String& text)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getButtonText() == text && button->onClick != nullptr)
            {
                button->onClick();
                return true;
            }

            if (pressButton (*child, text))
                return true;
        }

        return false;
    }

    std::unique_ptr<ui::LookAndFeel> lookAndFeel;    // 맨 먼저 만들고 맨 나중에 없앤다
    std::unique_ptr<VideoExport> videoTool;    // --video
    juce::File keymapFile;
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<MainComponent> headless;
    std::unique_ptr<juce::DocumentWindow> checkWindow;    // --mousecheck
    std::unique_ptr<juce::Component> checkProbe;
    juce::Point<int> screenshotSize;                      // --screenshot --size. 0이면 기본 크기
    juce::StringArray screenshotStates;                   // --screenshot --state
    juce::File screenshotScores;                          // --screenshot 동안 악보를 두는 임시 폴더
    bool screenshotStatesApplied = true;
};

START_JUCE_APPLICATION (DrumApplication)
