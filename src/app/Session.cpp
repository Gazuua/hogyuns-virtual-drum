// Session: 만들기와 없애기, 미뤄 둔 저장, 화면 타이머가 부르는 poll과 타격 받기, 전체 음량.
// 나머지 멤버는 주제별 파일에 있다: SessionKit, SessionInput, SessionScore, SessionMedia.

#include "Session.h"

#include <algorithm>
#include <cmath>
#include <future>
#include <limits>
#include <utility>

#include "Json.h"
#include "KitLoader.h"
#include "SampleCache.h"
#include "StartupTrace.h"
#include "Text.h"

namespace
{

using json::numberOr;

} // namespace

//==============================================================================
Session::Session (const Options& options)
    : dataRoot (options.dataRoot),
      remember (options.rememberSettings),
      appSettings (options.rememberSettings),
      backings (options.dataRoot, options.backingsFolder),
      loopTrainer (track, backings),
      scores (options.scoresFolder != juce::File() ? options.scoresFolder : options.dataRoot.getChildFile ("scores"), backups),
      scorePlayer (engine, track, audio)
{
    startuptrace::mark ("session");    // 여기까지: 화면 틀과 세션의 멤버 만들기 (설정 읽기, 오디오 장치 관리자, 엔진 등)

    for (auto& pad : midiPads)
        pad.store (-1, std::memory_order_relaxed);

    backups.setFolders (options.backupsFolder, dataRoot);

    if (options.canUpdate)
        updater.enable ({ JUCE_APPLICATION_VERSION_STRING, dataRoot,
                          juce::File::getSpecialLocation (juce::File::tempDirectory).getChildFile ("HogyunsVirtualDrum-update"), updates::feedAddress() });

    // 연주 로그. 파일은 처음 칠 때 만든다.
    playLogFolder = options.playLogFolder;

    if (options.playLogFolder != juce::File() && options.writePlayLog && static_cast<bool> (getSetting ("playLog", true)))
    {
        sessionLog.start (options.playLogFolder);
        startupLogFile = options.startupLogFile;
    }

    // 켤 때 미리 읽기 시작한 킷(findSavedKitFile)과 같은 규칙으로 정한다.
    kitFolder = kitFileFor (dataRoot, getSetting ("kit", "default").toString()).getParentDirectory();

    keymapFile = options.keymapFile;

    if (keymapFile == juce::File())
    {
        keymapFile = getKeymapsFolder().getChildFile (getSetting ("keymap", "default").toString() + ".json");

        if (! keymapFile.existsAsFile())
            keymapFile = getKeymapsFolder().getChildFile ("default.json");
    }

    audio.setMasterGain (juce::jlimit (0.0f, AudioHost::maxMasterGain,
                                       static_cast<float> (numberOr (getSetting ("masterGain", {}), AudioHost::defaultMasterGain))));
    track.setGain (static_cast<float> (numberOr (getSetting ("trackGain", 0.7), 0.7)));
    drumless = static_cast<bool> (getSetting ("drumless", false));
    scorePlayer.setVoices (static_cast<hvd::ScoreVoices> (static_cast<int> (getSetting ("autoplayVoices", static_cast<int> (hvd::allVoices)))) & hvd::allVoices);

    // 반주 화면의 속도 올리기 설정
    loopTrainer.setSettings (LoopTrainer::Settings::fromVar (getSetting ("speedTrainer", {})));

    // 세기 레이어의 경계에서 크기를 잇는다. 끄려면 settings.json에 "smoothLayers": false
    engine.setSmoothLayerSteps (static_cast<bool> (getSetting ("smoothLayers", true)));

    // 킷은 오디오 장치를 여는 동안 다른 스레드에서 읽는다. 둘 다 0.1초쯤 걸리고 서로 기다릴 일이 없다.
    // 평소처럼 켤 때는 창을 만들기 전에 이미 읽기 시작해 두었다 (Main의 preloadKit).
    auto earlyKit = takePreloadedKit (getKitFile());

    if (! earlyKit.valid())
        earlyKit = std::async (std::launch::async, [file = getKitFile()] { return loadKit (file); });

    audio.start (remember);    // 열지 못했으면 poll이 다시 열고, 그동안의 문제는 getAudioError()가 알린다
    audio.getDeviceManager().addMidiInputDeviceCallback ({}, this);
    startuptrace::mark ("audio");

    useLoadedKit (earlyKit.get());
    startuptrace::mark ("kit");

    // 등록해 둔 페달
    if (const auto saved = getSetting ("pedal", {}); saved.isObject())
    {
        PedalSetup setup;
        setup.device = saved["device"].toString();

        if (const auto* names = saved["keys"].getArray())
            for (const auto& name : *names)
                if (const auto key = hvd::keyFromName (name.toString().toStdString()))
                    setup.keys.push_back (*key);

        pedal = setup;
        applyPedal();
    }

    if (options.startKeyboard)
    {
        // 창 핸들을 알기 전에는 키를 받지 않는다.
        keyboard.setRequireActiveWindow (true);
        keyboardRegistered = keyboard.start ([this] (hvd::KeyCode key, bool down) { handleKey (key, down); },
                                             [this] (hvd::RawKeyboard::MouseButton button, int x, int y) { handleMouse (button, x, y); });
    }
    else
    {
        keyboardRegistered = true;    // 검사 모드에서는 입력 스레드를 쓰지 않는다
    }

    startuptrace::mark ("input");
}

Session::~Session()
{
    // 받아 적는 중에 닫혀도 그때까지 친 것은 악보로 남긴다.
    stopScoreRecording();

    // 마우스를 놓기 전에 닫혀도 고친 것은 남긴다. 키 배열은 다시 적용하지 않고 파일에만 쓴다.
    if (kitEdited)
        saveKit (false);

    if (keymapEdited && keymapDocument.save())
        noteContent (keymapFile, rememberedKeymap);

    appSettings.saveIfPending();

    keyboard.stop();       // 입력 스레드가 엔진에 더 보내지 않게 먼저 멈춘다
    sessionLog.stop();
    audio.getDeviceManager().removeMidiInputDeviceCallback ({}, this);
    audio.stop();          // 오디오 콜백이 엔진과 킷을 더 쓰지 않게 멈춘다 (녹음 중이면 파일도 닫는다)
    engine.detachKit();    // 이제 ownedKits와 ownedTracks가 지워져도 안전하다
    track.detachTrack();
}

//==============================================================================
void Session::savePendingEdits()
{
    if (kitEdited && juce::Time::getMillisecondCounter() - kitEditedMs >= kitSaveDelayMs)
        saveKit (false);    // kitEdited를 지운다

    if (std::exchange (keymapEdited, false))
        saveKeymap();

    appSettings.saveIfPending();
}

void Session::updateMessages()
{
    messages.clear();

    if (appSettings.couldNotRead())
        messages.add (ko ("settings.json을 읽지 못해 기본값으로 켰습니다. 고쳐서 다시 켤 때까지 설정을 저장하지 않습니다."));

    messages.addArray (kitMessages);
    messages.addArray (keymapMessages);
    messages.addArray (recordingMessages);
    messages.addArray (backingMessages);
}

//==============================================================================
void Session::poll()
{
    releaseRetired();

    // 소리 장치를 잃었거나 멈췄으면 다시 연다 (1초에 한 번 살핀다).
    audio.watchDevice();

    // 장치가 꽂히거나 빠졌으면 페달이 연결돼 있는지 다시 본다.
    if (keyboard.getDeviceChangeCount() != seenDeviceChanges)
        updatePedalConnection();

    // 로그에는 상황, 키, 타격의 순서로 적는다. 그래야 누른 키가 그 키가 낸 타격보다 앞에 온다.
    sessionLog.logSituation();
    sessionLog.logKeys();
    drainHitEvents();
    loopTrainer.update (getSongFile());    // 원곡과 드럼 뺀 반주를 바꿔도 같은 곡이다
    sessionLog.flushIfDue();

    backings.poll();
    finishKitCopy();

    // 드럼 뺀 반주를 다 만들었거나 만들지 못했다.
    {
        juce::File made;
        const auto error = backings.takeResult (made);

        if (made != juce::File())
            backingMade (made, error);
    }

    if (const auto problem = backings.takeIndexProblem(); problem.isNotEmpty())
    {
        backingMessages.add (problem);
        updateMessages();
        sendChangeMessage();
    }

    outputPeak = audio.takePeak();

    // 녹음 중에 장치가 다른 샘플레이트로 다시 열렸다. 그때까지 녹음한 것으로 파일을 닫는다.
    if (audio.takeRecordingCut())
    {
        recordingMessages.add (ko ("녹음: 장치가 다른 샘플레이트로 다시 열려 멈췄습니다 (") + audio.getRecordingFile().getFileName() + ")");
        stopRecording();
        updateMessages();
    }

    // 키 지정용으로 잡아 둔 키가 있으면 화면 쪽에 넘긴다.
    if (const auto key = capturedKey.exchange (-1, std::memory_order_relaxed); key >= 0 && captureCallback != nullptr)
    {
        auto callback = std::move (captureCallback);
        captureCallback = nullptr;
        callback (static_cast<hvd::KeyCode> (key));
    }

    if (takes.isPlaying() && ! takes.pump())
        sendChangeMessage();    // 다시 재생이 끝났다

    // 지난번에 고른 악보를 다시 고른다 (켤 때가 아니라 창이 뜬 뒤에 읽는다).
    if (std::exchange (scoreRestorePending, false) && scores.getCurrent() == nullptr)
        if (const auto name = getSetting ("score", {}).toString(); name.isNotEmpty() && scores.getNames().contains (name))
            if (scores.select (name).isEmpty())
                scoreChanged();

    // 악보의 자동연주: 곧 울릴 음표를 엔진에 넘긴다. 곡이 멈췄거나 끝까지 쳤으면 그만둔다.
    // 메트로놈이 켜져 있으면 악보의 박도 넘긴다: 곡이 진행되는 동안 메트로놈이 곡의 박에 맞춰 울린다.
    applyFreeLoop();
    scorePlayer.setClicks (engine.isMetronomeOn());
    scorePlayer.pump ({ scores.getCurrent(), scores.getSerial(), isTrackOfScore(), shownKit, track.getLength() });
    engine.setMetronomeFollowing (scorePlayer.isFeedingClicks());

    if (scoreArmed && ! (scoreFree ? scorePlayer.isFree() : isTrackOfScore() && track.isPlaying()))
    {
        endScoreAutoplay();
        sendChangeMessage();
    }

    // 카운트인은 시작하려던 자리에 닿으면 끝난다 (구간을 돌아 그 마디를 다시 지날 때는 세지 않는다).
    if (countingIn)
    {
        auto now = 0.0;
        auto known = false;

        if (scoreFree)
        {
            known = scorePlayer.freeSecondsAt (engine.getClock(), now);
        }
        else if (const auto sync = audio.getTrackSync(); sync.active && sync.reflects (track.getRequestSerial()))
        {
            now = sync.positionAt (engine.getClock(), engine.getSampleRate());
            known = true;
        }

        if (! scoreArmed || (known && now >= countInEndSeconds))
        {
            countingIn = false;
            scorePlayer.setCountIn (0.0, 0.0);
        }
    }

    // 받아 적기: 곡이 멈췄거나 끝났으면(다른 악보나 곡을 골랐어도) 마치고, 아니면 1초쯤마다 그동안 친 것을 악보에 얹는다.
    if (isScoreRecording())
    {
        const auto going = recordingKind == ScoreRecording::overdub ? scoreArmed && scores.getCurrentName() == recordingName
                         : recordingKind == ScoreRecording::newForSong ? track.isPlaying() && getSongFile() == recordingSong
                                                                       : scores.getCurrentName() == recordingName;

        if (! going)
        {
            if (const auto error = stopScoreRecording(); error.isNotEmpty())
                recordingMessage = error;
        }
        else if (recordingKind == ScoreRecording::overdub && recordedHits.size() > recordedCommitted
                 && juce::Time::getMillisecondCounterHiRes() - recordingCommittedAt > 1000.0)
        {
            commitRecording (false);
        }
    }

    if (kitNotPosted)
        postKitToEngine();

    // 고친 문서와 설정은 마우스를 놓은 뒤에 저장한다 (킷은 잠깐 더 기다린다). 밖에서 고친 파일을 살피기 전에 한다.
    if ((kitEdited || keymapEdited || appSettings.isPending()) && ! juce::ModifierKeys::currentModifiers.isAnyMouseButtonDown())
        savePendingEdits();

    // 킷이나 키 배열 파일을 밖에서 고쳐 저장하면 바로 다시 읽는다.
    if (++pollCount % 30 == 0)
    {
        if (getKitFile().getLastModificationTime() != kitFileTime)
            reloadKit();
        else if (keymapFile.getLastModificationTime() != keymapFileTime)
            reloadKeymap();
        else if (scores.reloadIfChanged())
            sendChangeMessage();
    }
}

void Session::releaseRetired()
{
    auto releasedKit = false;

    while (const auto* retired = engine.popRetiredKit())
    {
        std::erase_if (ownedKits, [retired] (const auto& kit) { return kit.get() == retired; });
        releasedKit = true;
    }

    // 내려놓은 킷만 쓰던 샘플은 상한까지만 남겨 둔다 (그 킷이나 소리로 되돌아가면 다시 디코드하지 않게).
    if (releasedKit)
        trimSampleCache();

    while (const auto* retired = track.popRetiredTrack())
        std::erase_if (ownedTracks, [retired] (const auto& data) { return data.get() == retired; });
}

void Session::drainHitEvents()
{
    const auto sampleRate = engine.getSampleRate();
    const auto measuring = engine.isMetronomeOn() && ! takes.isPlaying();
    const auto logging = sessionLog.isActive();
    const auto training = loopTrainer.isOn();
    hvd::HitEvent event;

    while (engine.popHitEvent (event))
    {
        lastHitMs = juce::Time::getMillisecondCounter();

        // 다른 킷이 낸 것은 패드 번호가 맞지 않으므로 버린다 (킷을 바꾸는 순간에 낸 것).
        if (shownKit == nullptr || event.kitSerial != shownKit->serial || event.pad >= shownKit->pads.size())
            continue;

        // 곡 위치는 그 타격을 낸 조각의 짝으로 구한다. 꺼내기 전에 구간이 돌거나 자리를 옮겨도 그 앞의 자리로 적힌다.
        const auto sync = logging || training ? audio.getTrackSyncAt (event.time) : AudioHost::TrackSync();

        if (logging)
            sessionLog.logHit (event, *shownKit, sync);

        if (onHit != nullptr)
            onHit (event);

        if (isScoreRecording())
            noteRecordedHit (event);

        if (training && sync.active)
            loopTrainer.addHit (event, *shownKit, sync.positionAt (event.time, sampleRate), sync.lapAt (event.time));

        takes.add (event, *shownKit);

        if (measuring && hvd::isPlayedByHand (event.origin))
        {
            // 가장 가까운 16분음표 자리에서 얼마나 벗어났는지 잰다. 메트로놈이 악보의 박을 따르는 중이면 그 박의 길이로 잰다
            // (곡을 느리게 틀면 박도 그만큼 길다).
            auto beatsPerMinute = static_cast<double> (engine.getTempo());

            if (const auto* score = scores.getCurrent(); score != nullptr && engine.isMetronomeFollowing() && score->tempo.isValid())
                beatsPerMinute = scoreFree ? score->tempo.bpmAt (0.0)
                                           : score->tempo.bpmAt (track.getPosition()) * static_cast<double> (std::clamp (track.getSpeed(), 0.25f, 4.0f));

            const auto grid = sampleRate * 60.0 / std::max (1.0, beatsPerMinute) / 4.0;
            timing.add (static_cast<float> (hvd::gridOffsetMs (event.time, engine.getLastBeatTime(), grid, sampleRate)));
        }
    }

    // 속도 올리기: 이 조각까지 들린 이음매로 바퀴를 마친다. 그 앞의 타격은 위에서 모두 넘겼다.
    if (training)
        loopTrainer.reachLap (audio.getTrackSync().laps);
}

//==============================================================================
void Session::setMasterGain (float gain)
{
    audio.setMasterGain (juce::jlimit (0.0f, AudioHost::maxMasterGain, gain));
    markSettingEdited ("masterGain", audio.getMasterGain());
}
