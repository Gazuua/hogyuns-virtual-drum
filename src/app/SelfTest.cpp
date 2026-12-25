// --selftest: 창 없이 앱 전체를 검사한다 (DrumApplication의 멤버). 장치 없이 도는 검사는 SelfTestChecks.h.

#include "DrumApplication.h"

#include "AppMark.h"
#include "CommandLine.h"
#include "MouseRouter.h"
#include "MusicFile.h"
#include "PlayLog.h"
#include "PracticePage.h"
#include "TrackPage.h"
#include "ScoreCheck.h"
#include "ScoreDemo.h"
#include "SelfTestChecks.h"
#include "SessionLog.h"
#include "Shortcuts.h"
#include "Text.h"
#include "TrackControls.h"
#include "core/ScoreEdit.h"

#include "../../tests/CoreTests.h"

using namespace selftest;

void DrumApplication::schedule (const std::shared_ptr<SelfTest>& test, int delayMs, std::function<void (Session&)> action)
{
    test->steps.push_back ({ delayMs, std::move (action) });

    if (! std::exchange (test->stepsRunning, true))
        runNextStep (test);
}

void DrumApplication::runNextStep (const std::shared_ptr<SelfTest>& test)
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

int DrumApplication::totalHits (Session& session)
{
    auto hits = 0;

    if (const auto* kit = session.getKit())
        for (int pad = 0; pad < static_cast<int> (kit->pads.size()); ++pad)
            hits += static_cast<int> (session.getEngine().getHitCount (pad));

    return hits;
}

void DrumApplication::runSelfTest (const juce::String& reportPath, bool pretendNoDevice)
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
    test->ok = ui::checkAppMark (options.dataRoot.getChildFile ("assets").getChildFile ("icon-mark.svg"), test->report) && test->ok;
    test->ok = checkBackingLibrary (test->temp, test->report) && test->ok;
    test->ok = checkDrumless (test->temp, test->report) && test->ok;
    test->ok = checkTrackWaveform (test->temp, test->report) && test->ok;
    test->ok = checkUpdates (test->temp, test->report) && test->ok;
    test->ok = checkSceneFrames (test->report) && test->ok;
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
    test->ok = checkPlayPage (*headless, test->temp, test->report) && test->ok;
    test->ok = checkDesign (*headless, test->report) && test->ok;
    test->ok = checkShell (*headless, test->temp, test->report) && test->ok;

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

    // 다시 듣는 도중의 Esc(소리 끄기)는 울리는 소리만 멈춘다: 미리 넘겨 둔 타격을 지우지 않아 아래에서 다 친 것으로 나온다.
    schedule (test, 600, [test] (Session& s)
    {
        s.poll();
        const auto handled = shortcuts::perform (shortcuts::Action::soundOff, s);
        test->expect (handled && s.isTakePlaying(), "Esc during the replay keeps it going");
    });

    // 기록은 2초 남짓이다. 넉넉히 기다린 뒤 다 쳤는지 본다.
    schedule (test, 3000, [test] (Session& s)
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
        test->expect (practice.canPracticeSelection(), "picked sections offer [practice the sections] instead of leaving the page at once");
        test->expect (practice.escapePressed(), "escape clears the picked sections");
        practice.tick();
        test->expect (pickedText != practice.getVideoButtonText() && ! practice.canPracticeSelection(), "the video button tells a section clip from the whole take");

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

void DrumApplication::checkTrainerLaps (SelfTest& test, Session& s)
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

void DrumApplication::checkPortraitToggles (SelfTest& test)
{
    // 영상 방향(가로 · 세로)은 반주·녹음 화면 [녹화 | 가로 ▾]와 연습 기록 화면 [영상 만들기 | 가로 ▾]의 메뉴가 같은 설정 하나를 쓴다.
    auto& session = headless->getSession();
    auto* trackPage = dynamic_cast<TrackPage*> (&headless->getPage (MainComponent::pageIndexFromName ("track")));
    auto* practicePage = dynamic_cast<PracticePage*> (&headless->getPage (MainComponent::pageIndexFromName ("practice")));
    test.report << "\n[portrait toggles]\n";

    if (trackPage == nullptr || practicePage == nullptr)
    {
        test.expect (false, "both pages choose the video orientation");
        return;
    }

    const auto before = static_cast<bool> (session.getSetting ("videoPortrait", false));

    // 사용자가 메뉴에서 고른 것처럼
    headless->showPage (MainComponent::pageIndexFromName ("track"));
    trackPage->setVideoPortrait (! before);
    headless->showPage (MainComponent::pageIndexFromName ("practice"));
    practicePage->tick();
    test.expect (practicePage->showsVideoPortrait() == ! before, "the practice page follows a portrait change made on the track page");

    // ▾ 칸의 글도 바뀐다 ("가로" → "세로")
    const auto view3dBefore = session.getSetting ("video3d", false);
    session.setSetting ("video3d", false);
    trackPage->tick();
    practicePage->tick();
    const auto labelOf = [] (bool portrait) { return portrait ? ko ("세로") : ko ("가로"); };
    test.expect (trackPage->getVideoMenuText() == labelOf (! before) && practicePage->getVideoMenuText() == labelOf (! before),
                 "both menu parts read the chosen orientation");

    practicePage->setVideoPortrait (before);
    headless->showPage (MainComponent::pageIndexFromName ("track"));
    trackPage->tick();
    test.expect (trackPage->showsVideoPortrait() == before && trackPage->getVideoMenuText() == labelOf (before),
                 "the track page follows a portrait change made on the practice page");

    // 2D · 3D도 같은 칸에 보인다.
    session.setSetting ("video3d", true);
    trackPage->tick();
    practicePage->tick();
    test.expect (trackPage->getVideoMenuText() == labelOf (before) + " 3D" && practicePage->getVideoMenuText() == labelOf (before) + " 3D",
                 "both menu parts tell the 3D drums");

    session.setSetting ("videoPortrait", before);    // 검사가 바꾼 설정을 되돌린다
    session.setSetting ("video3d", view3dBefore);

    // 반주 · 녹음 화면: MIDI 기록 칸은 기본 접힘(머리만), 펼치면 버튼이 보인다 (기록하거나 다시 듣는 동안에는 늘 펼친다).
    // 박자 연습 칸은 아직 친 것이 없고 메트로놈이 꺼져 있으면 [메트로놈 켜기]를 둔다.
    test.report << "\n[track page]\n";
    const auto midiBefore = session.getSetting ("trackMidi", false);
    const auto metronomeBefore = session.getEngine().isMetronomeOn();
    headless->showPage (MainComponent::pageIndexFromName ("track"));

    const auto findButton = [] (juce::Component& parent, const juce::String& text) -> juce::Button*
    {
        for (auto* child : parent.getChildren())
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->isVisible() && button->getButtonText() == text)
                return button;

        return nullptr;
    };

    trackPage->setMidiShown (false);
    const auto foldedHidden = ! trackPage->isMidiShown() && findButton (*trackPage, ko ("기록")) == nullptr;
    trackPage->setMidiShown (true);
    const auto openShown = findButton (*trackPage, ko ("기록")) != nullptr && findButton (*trackPage, ko ("내보내기")) != nullptr;
    trackPage->setMidiShown (false);
    test.expect (foldedHidden && openShown, "the MIDI take card folds to its head and opens again");

    session.resetTiming();
    session.getEngine().setMetronomeOn (false);
    for (int i = 0; i < 6; ++i)
        trackPage->tick();
    const auto offered = trackPage->getMetronomeButton().isVisible();
    trackPage->getMetronomeButton().onClick();
    test.expect (offered && session.getEngine().isMetronomeOn() && ! trackPage->getMetronomeButton().isVisible(),
                 "with nothing played the timing card offers the metronome, and the button turns it on and hides");

    session.getEngine().setMetronomeOn (metronomeBefore);
    session.setSetting ("trackMidi", midiBefore);
}

void DrumApplication::waitForVideo (const std::shared_ptr<SelfTest>& test, const juce::File& videoFile, int stage)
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
                                      "video of a new log finished", "video of a score finished", "3D video finished" };
        if (stage == 5 && session.didVideoFail() && session.getVideoMessage().contains ("OpenGL 4.3"))
        {
            session.setSetting ("video3d", test->view3dBefore);
            test->report << "3D video skipped: " << session.getVideoMessage() << "\n";
            finishSelfTest (test);
            return;
        }

        test->report << "video: " << (session.didVideoFail() ? session.getVideoMessage() : juce::String ("made")) << ", "
                     << videoFile.getSize() / 1024 << " KB\n";
        test->expect (! session.didVideoFail() && session.getVideoMessage().isNotEmpty(), names[juce::jlimit (0, 5, stage)]);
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

            // 같은 악보의 첫 마디를 악보 없이: 드럼은 악보대로 치고, 악보는 그리지 않는다.
            const auto plain = test->temp.getChildFile ("score-hidden.mp4");
            session.setSetting ("videoScore", false);
            test->expect (session.startScoreVideo (0, 1, plain).isEmpty(), "video of a score without the score started");
            waitForVideo (test, plain, 5);
            return;
        }

        if (stage == 5)
        {
            session.setSetting ("videoScore", true);
            const auto videoReport = session.getVideoReport();
            const auto notes = static_cast<int> (hvd::copyBars (*session.getScores().getCurrent(), 0, 1).notes.size());
            test->expect (videoReport.fromFirstOccurrenceOf ("hits ", false, false).getIntValue() == notes && ! videoReport.contains ("score drawn at ")
                              && videoReport.contains ("kit drawn at "),
                          "with the score hidden the drums still play its notes, and only the kit is drawn");

            // 첫 연주를 드러머 시점의 3D 그림으로 1초. 그래픽 카드가 그리지 못하는 PC에서는 그 까닭을 적고 넘어간다.
            const auto clip = test->temp.getChildFile ("take-3d.mp4");
            test->view3dBefore = session.getSetting ("video3d", false);
            session.setSetting ("video3d", true);
            test->expect (session.startVideo (session.getPlayLogFile(), test->videoStart, test->videoStart + 1.0, "selftest", clip).isEmpty(),
                          "3D video export started");
            waitForVideo (test, clip, 6);
            return;
        }

        if (stage == 6)
        {
            session.setSetting ("video3d", test->view3dBefore);
            const auto videoReport = session.getVideoReport();
            const auto strokesOf = [&videoReport] (const char* limb) { return videoReport.fromFirstOccurrenceOf (limb, false, false).getIntValue(); };
            const auto strokes = strokesOf ("left hand ") + strokesOf ("right hand ") + strokesOf ("left foot ") + strokesOf ("right foot ");
            test->report << videoReport.fromFirstOccurrenceOf ("encoded in ", true, false);
            test->expect (strokes > 0 && videoReport.contains ("frames 60 of 60"), "the drummer of the 3D video plays the hits of the log");
        }

        finishSelfTest (test);
    });
}

void DrumApplication::finishSelfTest (const std::shared_ptr<SelfTest>& test)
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

void DrumApplication::checkDeviceRecovery (SelfTest& test)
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

void DrumApplication::checkNoticeBand (SelfTest& test)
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
