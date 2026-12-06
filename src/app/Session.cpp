#include "Session.h"

#include <algorithm>
#include <cmath>
#include <future>
#include <limits>
#include <utility>

#include "Json.h"
#include "KeymapLoader.h"
#include "KitLoader.h"
#include "MusicFile.h"
#include "SampleCache.h"
#include "ScoreImport.h"
#include "ScoreMidi.h"
#include "ScoreSheet.h"
#include "StartupTrace.h"
#include "Text.h"
#include "core/ScoreEdit.h"
#include "core/ScorePerform.h"
#include "core/StandardPads.h"

namespace
{

constexpr double maxTrackSeconds = 20.0 * 60.0;

using json::numberOr;

/** 파일이나 폴더 이름으로 쓸 수 있게 다듬는다. */
juce::String toFileName (const juce::String& name)
{
    return juce::File::createLegalFileName (name.trim()).trim();
}

/** folder 안의 문서 이름: 킷(folders)이면 kit.json이 든 폴더, 키 배열이면 .json 파일. 이름순이고 default가 맨 앞이다. */
juce::StringArray listDocuments (const juce::File& folder, bool folders)
{
    juce::StringArray names;

    // 점으로 시작하는 것은 만드는 중인 것이다 (복제·가져오기 도중의 폴더).
    if (folders)
    {
        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findDirectories))
            if (! entry.getFile().getFileName().startsWithChar ('.') && entry.getFile().getChildFile ("kit.json").existsAsFile())
                names.add (entry.getFile().getFileName());
    }
    else
    {
        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*.json", juce::File::findFiles))
            if (! entry.getFile().getFileName().startsWithChar ('.'))
                names.add (entry.getFile().getFileNameWithoutExtension());
    }

    names.sortNatural();

    if (const auto index = names.indexOf ("default"); index > 0)
        names.move (index, 0);

    return names;
}

/** 킷 폴더나 키 배열 파일 from을 to로 복사하고, 복사본(document)의 이름을 newName으로 바꾼다. 복사하지 못하면 false. */
template <typename Document>
bool copyDocument (const juce::File& from, const juce::File& to, const juce::File& document, const juce::String& newName)
{
    if (! (from.isDirectory() ? from.copyDirectoryTo (to) : from.copyFileTo (to)))
        return false;

    Document copy;

    if (copy.load (document))
    {
        copy.setName (newName.trim());
        copy.save();
    }

    return true;
}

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
juce::StringArray Session::getKitFolderNames() const
{
    return listDocuments (getKitsFolder(), true);
}

juce::String Session::selectKit (const juce::String& folderName)
{
    const auto folder = getKitsFolder().getChildFile (folderName);

    if (! folder.getChildFile ("kit.json").existsAsFile() || folder == kitFolder)
        return {};

    // 읽은 뒤에 바꾼다. 못 읽으면 지금 킷을 그대로 쓰고 설정도 두어, 화면에서 고친 것이 엉뚱한 킷에 저장되거나
    // 다음에 킷 없이 켜지지 않게 한다. 실패는 부른 쪽이 한 번 알린다 (지금 킷의 경고 띠에 남기지 않는다).
    stopTakePlayback();
    auto result = loadKit (folder.getChildFile ("kit.json"));

    if (result.kit == nullptr)
        return folderName + ": " + result.error;

    kitFolder = folder;
    setSetting ("kit", folderName);
    muted.clear();
    solo.clear();
    useLoadedKit (std::move (result));
    return {};
}

juce::String Session::duplicateKit (const juce::String& newName)
{
    const auto folderName = toFileName (newName);

    if (folderName.isEmpty())
        return ko ("이름을 적어 주세요");

    const auto target = getKitsFolder().getChildFile (folderName);

    if (target.exists())
        return ko ("같은 이름의 킷이 이미 있습니다: ") + folderName;

    // 숨긴 폴더에 다 복사한 뒤 이름을 바꾼다. 샘플까지 복사해 오래 걸리는데, 그 사이에 꺼져도
    // 반쯤 복사된 킷이 목록에 나오거나 그 이름을 막지 않는다. 남은 것은 다음 복제가 지운다.
    const auto copying = getKitsFolder().getChildFile (".copying");
    copying.deleteRecursively();

    if (! copyDocument<KitDocument> (kitFolder, copying, copying.getChildFile ("kit.json"), newName) || ! copying.moveFileTo (target))
    {
        copying.deleteRecursively();
        return ko ("킷 폴더를 복사하지 못했습니다");
    }

    return selectKit (folderName);
}

juce::String Session::exportKit (const juce::File& zipFile) const
{
    juce::ZipFile::Builder builder;
    const auto prefix = kitFolder.getFileName() + "/";

    for (const auto& entry : juce::RangedDirectoryIterator (kitFolder, true, "*", juce::File::findFiles))
    {
        const auto file = entry.getFile();

        // 샘플(FLAC, MP3 등)은 이미 압축돼 있으므로 다시 압축하지 않는다.
        const auto level = file.hasFileExtension ("json;txt;wav;aif;aiff") ? 6 : 0;
        builder.addFile (file, level, prefix + file.getRelativePathFrom (kitFolder).replaceCharacter ('\\', '/'));
    }

    zipFile.deleteFile();
    juce::FileOutputStream stream (zipFile);

    if (! stream.openedOk() || ! builder.writeToStream (stream, nullptr))
        return ko ("파일을 쓰지 못했습니다: ") + zipFile.getFullPathName();

    return {};
}

juce::String Session::importKit (const juce::File& zipFile)
{
    juce::ZipFile zip (zipFile);

    if (zip.getNumEntries() == 0)
        return ko ("ZIP 파일을 읽지 못했습니다");

    // 임시 폴더에 풀고, kit.json이 들어 있는 폴더를 kits/ 아래로 옮긴다.
    const auto temp = getKitsFolder().getChildFile (".importing");
    temp.deleteRecursively();

    if (const auto result = zip.uncompressTo (temp); result.failed())
    {
        temp.deleteRecursively();
        return ko ("압축을 풀지 못했습니다: ") + result.getErrorMessage();
    }

    juce::File found;

    for (const auto& entry : juce::RangedDirectoryIterator (temp, true, "kit.json", juce::File::findFiles))
        if (found == juce::File() || entry.getFile().getFullPathName().length() < found.getFullPathName().length())
            found = entry.getFile();

    if (found == juce::File())
    {
        temp.deleteRecursively();
        return ko ("ZIP 안에 kit.json이 없습니다");
    }

    const auto source = found.getParentDirectory();
    auto name = source == temp ? zipFile.getFileNameWithoutExtension() : source.getFileName();
    name = toFileName (name);

    const auto target = getKitsFolder().getNonexistentChildFile (name.isEmpty() ? "imported" : name, {}, false);
    const auto moved = source.moveFileTo (target);
    temp.deleteRecursively();

    if (! moved)
        return ko ("킷 폴더를 옮기지 못했습니다");

    return selectKit (target.getFileName());
}

void Session::reloadKit()
{
    stopTakePlayback();
    useLoadedKit (loadKit (getKitFile()));
}

juce::File Session::getStartupLogFile() const
{
    return startupLogFile;
}

juce::File Session::findSavedKitFile (const juce::File& dataRoot)
{
    juce::var settings;
    juce::JSON::parse (getSettingsFile().loadFileAsString(), settings);
    return kitFileFor (dataRoot, settings.getProperty ("kit", "default").toString());
}

juce::File Session::kitFileFor (const juce::File& dataRoot, const juce::String& folderName)
{
    const auto kits = dataRoot.getChildFile ("kits");
    const auto saved = kits.getChildFile (folderName).getChildFile ("kit.json");
    return saved.existsAsFile() ? saved : kits.getChildFile ("default").getChildFile ("kit.json");
}

void Session::useLoadedKit (KitLoadResult result)
{
    kitEdited = false;    // 고쳐 두고 아직 저장하지 않은 것은 다시 읽는 문서와 함께 버린다
    kitMessages.clear();
    stopTakePlayback();

    const auto kitFile = getKitFile();

    for (const auto& warning : result.warnings)
        kitMessages.add (ko ("킷: ") + warning);

    if (result.kit != nullptr)
    {
        // 킷이 바뀌는 동안 예전 패드 번호로 치지 않도록 키 배열을 먼저 비운다.
        performer.setMapping (nullptr);
        shownMapping = nullptr;

        // 그때까지 낸 타격은 지금 킷의 패드로 적어 둔다. 바꾼 뒤에 꺼내면 다른 패드로 읽힌다.
        drainHitEvents();
        result.kit->serial = ++lastKitSerial;

        kitStats.numSamples = static_cast<int> (result.kit->samples.size());
        kitStats.totalSeconds = result.totalSeconds;
        kitStats.averageTrimMs = result.averageTrimMs;
        kitStats.memoryBytes = result.memoryBytes;

        shownKit = result.kit.get();
        ownedKits.emplace_back (result.kit.release());
        postKitToEngine();

        kitDocument.load (kitFile);

        if (muted.size() != shownKit->pads.size())
        {
            muted.assign (shownKit->pads.size(), false);
            solo.assign (shownKit->pads.size(), false);
        }

        // 뮤트나 솔로가 걸려 있으면 새 킷에도 이어서 적용한다.
        if (std::find (muted.begin(), muted.end(), true) != muted.end() || std::find (solo.begin(), solo.end(), true) != solo.end())
            pushAllPadParams();

        applyFxFromDocument();
        rebuildMidiTable();
        sessionLog.logKit();
    }
    else
    {
        kitMessages.add (ko ("킷을 읽지 못했습니다: ") + result.error);
        kitDocument.load (kitFile);    // 깨진 파일이면 문서가 저장을 막는다 (예전 내용으로 덮지 않게)
    }

    // 읽기 직전의 시각을 적는다. 킷을 읽는 사이(켤 때는 창을 만드는 내내)에 밖에서 파일이 바뀌었으면 시각이 달라
    // poll이 다시 읽는다. 엔진의 킷은 옛 내용, 문서는 새 내용인 채로 남지 않게 한다.
    kitFileTime = result.fileTime;
    noteContent (kitFile, rememberedKit);
    reloadKeymap();
}

void Session::postKitToEngine()
{
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::setKit;
    command.kit = shownKit;

    // 오디오가 멈춘 동안 큐가 차면 버려진다. 그러면 엔진은 옛 킷을 쓰므로 다음 poll에 다시 보낸다.
    // 그동안 키와 마우스는 새 킷의 번호를 달고 가서 버려진다 (옛 킷의 엉뚱한 패드를 치지 않는다).
    const auto wasPending = std::exchange (kitNotPosted, ! engine.postFromControl (command));

    // 다시 보내는 데 성공했으면, 그 사이에 보낸 패드 설정과 이펙트가 옛 킷에 쓰였거나 버려졌으므로 다시 보낸다.
    if (wasPending && ! kitNotPosted)
    {
        pushAllPadParams();
        applyFxFromDocument();
    }
}

juce::String Session::getPadId (int pad) const
{
    if (shownKit == nullptr || ! juce::isPositiveAndBelow (pad, static_cast<int> (shownKit->pads.size())))
        return {};

    return juce::String (shownKit->pads[static_cast<std::size_t> (pad)].id);
}

double Session::getPadValue (int pad, const juce::Identifier& field) const
{
    // 적지 않은 값은 표의 기본값이다. 세기 곡선은 킷 전체의 값을 먼저 본다. 표에 없는 이름이면 0.
    static const juce::Identifier velocityCurve (hvd::padField::velocityCurve.name);

    auto fallback = 0.0;

    if (field == velocityCurve)
        fallback = numberOr (kitDocument.getProperty (velocityCurve), hvd::padField::velocityCurve.fallback);
    else if (const auto* known = hvd::findPadField (field.toString().toStdString()))
        fallback = known->fallback;

    return kitDocument.getPadNumber (getPadId (pad), field, fallback);
}

void Session::setPadValue (int pad, const juce::Identifier& field, double value)
{
    const auto id = getPadId (pad);

    if (id.isEmpty())
        return;

    kitDocument.setPadNumber (id, field, value);
    pushPadParams (pad);
}

void Session::pushPadParams (int pad)
{
    if (getPadId (pad).isEmpty())
        return;

    const auto index = static_cast<std::size_t> (pad);
    const auto anySolo = std::find (solo.begin(), solo.end(), true) != solo.end();

    namespace field = hvd::padField;
    auto params = hvd::makePadParams (getPadValue (pad, field::volume.name), getPadValue (pad, field::pan.name),
                                      getPadValue (pad, field::pitch.name), getPadValue (pad, field::reverbSend.name),
                                      getPadValue (pad, field::startMs.name), getPadValue (pad, field::velocityCurve.name));
    params.mute = (index < muted.size() && muted[index]) || (anySolo && index < solo.size() && ! solo[index]);

    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::setPadParams;
    command.pad = static_cast<std::uint16_t> (pad);
    command.padParams = params;
    engine.postFromControl (command);
}

void Session::pushAllPadParams()
{
    if (shownKit != nullptr)
        for (int pad = 0; pad < static_cast<int> (shownKit->pads.size()); ++pad)
            pushPadParams (pad);
}

void Session::setPadMuted (int pad, bool shouldBeMuted)
{
    if (juce::isPositiveAndBelow (pad, static_cast<int> (muted.size())))
    {
        muted[static_cast<std::size_t> (pad)] = shouldBeMuted;
        pushPadParams (pad);
    }
}

void Session::setPadSolo (int pad, bool shouldBeSolo)
{
    if (juce::isPositiveAndBelow (pad, static_cast<int> (solo.size())))
    {
        solo[static_cast<std::size_t> (pad)] = shouldBeSolo;
        pushAllPadParams();    // 다른 패드들이 들리는지도 함께 바뀐다
    }
}

bool Session::isPadMuted (int pad) const
{
    return juce::isPositiveAndBelow (pad, static_cast<int> (muted.size())) && muted[static_cast<std::size_t> (pad)];
}

bool Session::isPadSolo (int pad) const
{
    return juce::isPositiveAndBelow (pad, static_cast<int> (solo.size())) && solo[static_cast<std::size_t> (pad)];
}

void Session::setFx (const hvd::FxSettings& fx)
{
    engine.setFxSettings (fx);
    kitDocument.setFx (fx);
}

void Session::applyFxFromDocument()
{
    engine.setFxSettings (kitDocument.getFx());
}

bool Session::saveKit (bool reload)
{
    kitEdited = false;

    // 마지막으로 읽은 뒤 밖에서 바뀐 파일이면(읽는 사이에 바뀐 것 포함) 저장한 뒤 다시 읽어 소리도 파일과 맞춘다.
    const auto changedOutside = getKitFile().getLastModificationTime() != kitFileTime;

    if (! kitDocument.save())
    {
        kitMessages.addIfNotAlreadyThere (kitDocument.hasReadError() ? ko ("킷 파일을 읽지 못해 바꾼 것을 저장하지 않았습니다")
                                                                     : ko ("킷 파일을 저장하지 못했습니다: ") + kitFolder.getFileName());
        ++documentsSerial;    // 화면은 전처럼 문서를 다시 읽는다 (패드 더하기가 실패하면 고른 줄을 목록 안으로 되돌린다)
        updateMessages();
        sendChangeMessage();
        return false;
    }

    if (reload || changedOutside)
    {
        reloadKit();
    }
    else
    {
        kitFileTime = getKitFile().getLastModificationTime();    // 방금 저장한 것을 바깥에서 고친 것으로 보지 않게 한다
        noteContent (getKitFile(), rememberedKit);
    }

    return true;
}

void Session::previewPad (int pad, float velocity, hvd::HitSource source, bool followPedals)
{
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::hit;
    command.pad = static_cast<std::uint16_t> (pad);
    command.velocity = velocity;
    command.origin.source = source;

    // 연주 화면에서 마우스로 친 것은 키로 친 것처럼 페달을 따른다 (하이햇 페달을 떼면 반열림 등).
    if (source == hvd::HitSource::mouse && followPedals)
        command.pad = performer.swappedForScreen (command.pad);

    engine.postFromControl (command);
}

void Session::auditionScoreNote (int note)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr || shownKit == nullptr || ! juce::isPositiveAndBelow (note, static_cast<int> (score->notes.size())))
        return;

    const auto& padId = score->notes[static_cast<std::size_t> (note)].pad;
    auto pad = shownKit->findPad (padId);

    if (hvd::DrumPart part; pad < 0 && hvd::drumPartOfPad (padId, part))
        pad = shownKit->findPad (hvd::preferredPadOf (part));

    if (pad < 0)
        return;

    // 그 음표의 타격들 (시각 순). 가장 이른 것(꾸밈음)을 조금 뒤에 울리고 나머지는 제 간격으로 예약한다.
    const auto clock = engine.getClock();
    const auto sampleRate = engine.getSampleRate();
    auto first = 0.0;
    auto any = false;

    for (const auto& stroke : hvd::strokesOf (*score))
    {
        if (stroke.note != note)
            continue;

        if (! std::exchange (any, true))
            first = stroke.seconds;

        hvd::EngineCommand command;
        command.type = hvd::EngineCommand::Type::hitAt;
        command.pad = static_cast<std::uint16_t> (pad);
        command.velocity = stroke.velocity;
        command.time = clock + static_cast<std::uint64_t> (std::llround ((0.02 + stroke.seconds - first) * sampleRate));
        command.origin.source = hvd::HitSource::screen;
        command.kitSerial = shownKit->serial;
        engine.postFromControl (command);
    }
}

void Session::chokePads (const std::vector<std::uint16_t>& pads)
{
    for (const auto pad : pads)
    {
        hvd::EngineCommand command;
        command.type = hvd::EngineCommand::Type::chokePad;
        command.pad = pad;
        engine.postFromControl (command);
    }
}

void Session::setMouseTargets (std::shared_ptr<const hvd::MouseTargets> targets)
{
    mouseTargets.store (std::move (targets));
}

bool Session::isMouseTakenByInput() const
{
    // 뒤에 있던 창을 눌러 앞으로 가져온 클릭은 입력 스레드가 마우스를 받기 전에 생겼다. 화면 쪽이 치고, 놓친 것으로 세지 않는다.
    return keyboard.isReadingMouse() && keyboard.wasListeningAtCurrentMessage() && mouseTakeover.load (std::memory_order_relaxed)
        && mouseTargets.load() != nullptr;
}

void Session::giveUpMouseTakeover (std::int64_t layout)
{
    mouseTakeover.store (false, std::memory_order_relaxed);
    mouseTargets.store (nullptr);
    mouseGiveUpLayout = layout;
}

void Session::retryMouseTakeover (std::int64_t layout)
{
    if (! hasGivenUpMouseTakeover() || mouseGiveUpLayout == 0 || layout == mouseGiveUpLayout)
        return;

    mouseGiveUpLayout = 0;
    mouseTakeover.store (true, std::memory_order_relaxed);
}

int Session::takeMouseSpot (int pad)
{
    if (! juce::isPositiveAndBelow (pad, hvd::Engine::maxPads))
        return -1;

    return mouseSpots[static_cast<std::size_t> (pad)].exchange (0, std::memory_order_acquire) - 1;
}

void Session::noteMouseSpot (int pad, int spot)
{
    if (juce::isPositiveAndBelow (pad, hvd::Engine::maxPads))
        mouseSpots[static_cast<std::size_t> (pad)].store (spot + 1, std::memory_order_release);
}

void Session::handleMouse (hvd::RawKeyboard::MouseButton button, int x, int y)
{
    // 입력 스레드에서 불린다. 화면이 넘겨 둔 자리에서 누른 자리를 찾아 바로 친다.
    const auto targets = mouseTargets.load();

    if (targets == nullptr || ! mouseTakeover.load (std::memory_order_relaxed))
        return;

    // 화소의 가운데를 누른 것으로 본다.
    const auto* target = targets->find (static_cast<float> (x) + 0.5f, static_cast<float> (y) + 0.5f);

    if (target == nullptr)
        return;

    const auto right = button == hvd::RawKeyboard::MouseButton::right;

    if (right)
    {
        performer.choke (target->chokes);
    }
    else
    {
        // 페달을 따르지 않는 자리는 화면이 그 자리를 번쩍이도록 적어 둔다. 타격보다 먼저 적는다.
        if (! target->followPedals)
            noteMouseSpot (target->pad, target->spot);

        performer.mouseHit (target->pad, target->velocity, target->followPedals);
    }

    rawClicks.push ({ target->spot, right, juce::Time::getMillisecondCounterHiRes() });    // 꽉 차면 버린다 (화면이 가려진 동안)
}

void Session::allSoundOff()
{
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::allSoundOff;
    engine.postFromControl (command);
}

void Session::rebuildMidiTable()
{
    // 다시 만드는 동안 들어온 노트는 어느 킷의 번호인지 모르므로, 엔진이 버리게 맞지 않는 번호를 달아 둔다.
    midiKitSerial.store (std::numeric_limits<std::uint32_t>::max(), std::memory_order_release);

    for (auto& pad : midiPads)
        pad.store (-1, std::memory_order_relaxed);

    if (shownKit == nullptr)
        return;

    for (std::size_t i = 0; i < shownKit->pads.size(); ++i)
    {
        const auto note = shownKit->pads[i].midiNote;

        if (juce::isPositiveAndBelow (note, 128) && midiPads[static_cast<std::size_t> (note)].load (std::memory_order_relaxed) < 0)
            midiPads[static_cast<std::size_t> (note)].store (static_cast<int> (i), std::memory_order_relaxed);
    }

    midiKitSerial.store (shownKit->serial, std::memory_order_release);
}

void Session::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    // MIDI 장치의 스레드에서 불린다. 전자 드럼 패드나 건반으로 패드를 친다.
    if (! message.isNoteOn())
        return;

    const auto kitSerial = midiKitSerial.load (std::memory_order_acquire);
    const auto pad = midiPads[static_cast<std::size_t> (message.getNoteNumber() & 127)].load (std::memory_order_relaxed);

    if (pad < 0)
        return;

    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::hit;
    command.pad = static_cast<std::uint16_t> (pad);
    command.velocity = message.getFloatVelocity();
    command.origin.source = hvd::HitSource::midi;
    command.kitSerial = kitSerial;

    // 장치가 여럿이어도 JUCE가 모든 MIDI 콜백을 midiCallbackLock 안에서 하나씩 부르므로 넣는 쪽은 한 번에 하나다.
    engine.postFromAux (command);
}

//==============================================================================
juce::StringArray Session::getKeymapNames() const
{
    return listDocuments (getKeymapsFolder(), false);
}

juce::String Session::selectKeymap (const juce::String& name)
{
    const auto file = getKeymapsFolder().getChildFile (name + ".json");

    if (! file.existsAsFile() || file == keymapFile)
        return {};

    // 읽을 수 있을 때만 바꾼다. 못 읽으면 지금 키 배열을 그대로 쓰고 설정도 둔다.
    if (const auto check = loadKeymap (file); ! check.ok)
        return check.error;

    keymapFile = file;
    setSetting ("keymap", name);
    reloadKeymap();
    return {};
}

juce::String Session::duplicateKeymap (const juce::String& newName)
{
    const auto fileName = toFileName (newName);

    if (fileName.isEmpty())
        return ko ("이름을 적어 주세요");

    const auto target = getKeymapsFolder().getChildFile (fileName + ".json");

    if (target.exists())
        return ko ("같은 이름의 키 배열이 이미 있습니다: ") + fileName;

    if (! copyDocument<KeymapDocument> (keymapFile, target, target, newName))
        return ko ("키 배열 파일을 복사하지 못했습니다");

    return selectKeymap (fileName);
}

bool Session::saveKeymap()
{
    const auto ok = keymapDocument.save();
    reloadKeymap();

    if (! ok)
    {
        keymapMessages.add (keymapDocument.hasReadError() ? ko ("키 배열 파일을 읽지 못해 바꾼 것을 저장하지 않았습니다")
                                                          : ko ("키 배열 파일을 저장하지 못했습니다: ") + keymapFile.getFileNameWithoutExtension());
        updateMessages();
    }

    return ok;
}

void Session::reloadKeymap()
{
    keymapEdited = false;    // 고쳐 두고 아직 저장하지 않은 것은 다시 읽는 문서와 함께 버린다
    keymapMessages.clear();
    keymapFileTime = keymapFile.getLastModificationTime();

    if (shownKit != nullptr)
    {
        const auto result = loadKeymap (keymapFile);

        for (const auto& warning : result.warnings)
            keymapMessages.add (ko ("키 배열: ") + warning);

        // 못 읽으면 문서가 저장을 막아(JsonDocument::load) 손으로 고치던 파일을 예전 내용으로 덮지 않는다.
        keymapDocument.load (keymapFile);

        if (result.ok)
        {
            keymapSpec = result.spec;
            useKeymapSpec (*keymapSpec);
            sessionLog.logKeymap();
        }
        else
        {
            keymapMessages.add (ko ("키 배열을 읽지 못했습니다: ") + result.error);

            // 킷을 다시 읽어 키가 비었으면 마지막으로 읽은 키 배열을 새 킷에 붙인다. 아니면 쓰던 것을 그대로 쓴다.
            if (shownMapping == nullptr && keymapSpec.has_value())
                useKeymapSpec (*keymapSpec);
        }
    }

    noteContent (keymapFile, rememberedKeymap);

    // 킷을 읽을 때도 여기를 지나므로 킷과 키 배열 모두 이 번호 하나로 알린다.
    ++documentsSerial;
    updateMessages();
    sendChangeMessage();
}

void Session::useKeymapSpec (const hvd::MappingSpec& spec)
{
    std::vector<std::string> warnings;
    shownMapping = hvd::resolveMapping (spec, *shownKit, warnings);

    for (const auto& warning : warnings)
        keymapMessages.add (ko ("키 배열: ") + fromUtf8 (warning));

    performer.setMapping (shownMapping);
    engine.setBeatsPerBar (shownMapping->beatsPerBar);

    // 파일의 템포가 바뀌었을 때만 적용한다. 그래야 탭으로 맞춘 템포가 다시 읽을 때마다 되돌아가지 않는다.
    if (shownMapping->tempo != loadedTempo)
    {
        loadedTempo = shownMapping->tempo;
        engine.setTempo (loadedTempo);
    }
}

//==============================================================================
// 백업
void Session::noteContent (const juce::File& file, Remembered& remembered, bool evenIfRecent)
{
    if (! backups.isEnabled() || ! file.existsAsFile())
        return;

    const auto text = file.loadFileAsString();

    // 같은 파일의 내용이 달라졌으면 달라지기 전의 것을 남긴다. 다른 파일로 바꾼 것(킷이나 키 배열을 고름)은 남길 것이 없다.
    if (remembered.file == file && remembered.text.isNotEmpty() && remembered.text != text)
        backups.keep (file, remembered.text, evenIfRecent);

    remembered.file = file;
    remembered.text = text;
}

juce::String Session::restoreBackup (const juce::File& backup, const juce::File& target, Remembered& remembered)
{
    if (! backup.existsAsFile())
        return ko ("백업 파일이 없습니다: ") + backup.getFileName();

    // 되돌리기 전의 상태를 먼저 남긴다. 방금 남긴 백업이 있어도 남겨서, 되돌린 것을 다시 되돌릴 수 있게 한다.
    if (target.existsAsFile())
        backups.keep (target, target.loadFileAsString(), true);

    if (! backup.copyFileTo (target))
        return ko ("백업을 복사하지 못했습니다: ") + target.getFullPathName();

    remembered.file = target;
    remembered.text = target.loadFileAsString();
    return {};
}

void Session::keepKitBackup()
{
    if (kitEdited)
        saveKit (false);

    keepBackupNow (getKitFile(), rememberedKit);
}

void Session::keepKeymapBackup()
{
    if (std::exchange (keymapEdited, false))
        saveKeymap();

    keepBackupNow (keymapFile, rememberedKeymap);
}

void Session::keepBackupNow (const juce::File& file, Remembered& remembered)
{
    if (! backups.isEnabled() || ! file.existsAsFile())
        return;

    noteContent (file, remembered);    // 밖에서 고친 것이 있으면 그 앞의 내용은 보통 규칙대로 남긴다
    backups.keep (file, remembered.text, true);
}

juce::String Session::restoreKitBackup (const juce::File& backup)
{
    const auto error = restoreBackup (backup, getKitFile(), rememberedKit);

    if (error.isEmpty())
        reloadKit();

    return error;
}

juce::String Session::restoreKeymapBackup (const juce::File& backup)
{
    const auto error = restoreBackup (backup, keymapFile, rememberedKeymap);

    if (error.isEmpty())
        reloadKeymap();

    return error;
}

//==============================================================================
void Session::handleKey (hvd::KeyCode key, bool down)
{
    // 입력 스레드에서 불린다. 화면에 손대지 않고 연주 로직에 넘기기만 한다.
    if (key >= hvd::numKeyCodes)
        return;

    const auto time = hvd::Performer::now();

    if (held[key].exchange (down, std::memory_order_relaxed) != down)
    {
        const auto count = heldCount.fetch_add (down ? 1 : -1, std::memory_order_relaxed) + (down ? 1 : -1);

        if (count > maxHeldCount.load (std::memory_order_relaxed))
            maxHeldCount.store (count, std::memory_order_relaxed);
    }

    if (down)
    {
        // 키 지정을 기다리는 중이면 이 키는 연주하지 않고 화면 쪽에 넘긴다.
        if (captureArmed.exchange (false, std::memory_order_relaxed))
        {
            capturedKey.store (key, std::memory_order_relaxed);
            return;
        }

        if (playingSuspended.load (std::memory_order_relaxed))
            return;

        // 악보를 고치는 동안 Ctrl을 누른 채 친 키는 단축키다 (Ctrl+Z 등).
        constexpr hvd::KeyCode leftControl = 0x1d, rightControl = 0x11d;

        if (controlShortcuts.load (std::memory_order_relaxed) && key != leftControl && key != rightControl
            && (held[leftControl].load (std::memory_order_relaxed) || held[rightControl].load (std::memory_order_relaxed)))
            return;

        // 키 화면의 "누른 키 따라가기"는 연주한 키만 센다. 글자 칸에 적는 키나 키 지정으로 잡힌 키까지 세면
        // 적던 칸이 다른 키로 넘어가 버린다.
        lastKey.store (key, std::memory_order_relaxed);
        keyPressCount.fetch_add (1, std::memory_order_relaxed);

        forwarded[key] = true;
        sessionLog.noteKey (key, true);

        performer.keyDown (key, time);
    }
    else if (forwarded[key])
    {
        // 누름을 넘긴 키만 뗌도 넘긴다. 그래야 뗄 때 치는 방식의 키가 엉뚱하게 울리지 않는다.
        forwarded[key] = false;
        sessionLog.noteKey (key, false);

        performer.keyUp (key, time);
    }
}

bool Session::isKeyHeld (hvd::KeyCode key) const noexcept
{
    return key < hvd::numKeyCodes && held[key].load (std::memory_order_relaxed);
}

void Session::armKeyCapture (std::function<void (hvd::KeyCode)> callback)
{
    captureCallback = std::move (callback);
    capturedKey.store (-1, std::memory_order_relaxed);
    captureArmed.store (true, std::memory_order_relaxed);
}

void Session::cancelKeyCapture()
{
    captureArmed.store (false, std::memory_order_relaxed);
    capturedKey.store (-1, std::memory_order_relaxed);
    captureCallback = nullptr;
}

//==============================================================================
void Session::applyPedal()
{
    if (pedal.keys.size() > static_cast<std::size_t> (hvd::maxPedalKeys))
        pedal.keys.resize (static_cast<std::size_t> (hvd::maxPedalKeys));

    if (pedal.device.isEmpty() || pedal.keys.empty())
        pedal = {};

    keyboard.setPedal (hvd::RawKeyboard::deviceIdOf (pedal.device.toStdString()), pedal.keys);
    updatePedalConnection();
}

void Session::updatePedalConnection()
{
    seenDeviceChanges = keyboard.getDeviceChangeCount();
    performer.setFootswitchConnected (isPedalConnected());
}

void Session::setPedal (const PedalSetup& newPedal)
{
    pedal = newPedal;
    applyPedal();

    auto* saved = new juce::DynamicObject();
    juce::Array<juce::var> names;

    for (const auto key : pedal.keys)
        names.add (fromUtf8 (hvd::keyName (key)));

    saved->setProperty ("device", pedal.device);
    saved->setProperty ("keys", names);
    setSetting ("pedal", juce::var (saved));
}

bool Session::isPedalConnected() const
{
    const auto id = keyboard.getPedalDevice();

    if (id == 0)
        return false;

    const auto devices = hvd::RawKeyboard::listDevices();
    return std::any_of (devices.begin(), devices.end(), [id] (const auto& device) { return device.id == id; });
}

Session::PedalSetup Session::getPedalLearning (bool& cancelled) const
{
    const auto learned = keyboard.getPedalLearning();
    cancelled = learned.cancelled;

    PedalSetup setup;
    setup.keys = learned.keys;

    // 입력 스레드는 장치를 값으로만 알려 준다. 이름은 꽂혀 있는 장치들에서 찾는다.
    if (learned.device != 0)
        for (const auto& device : hvd::RawKeyboard::listDevices())
            if (device.id == learned.device)
                setup.device = juce::String (device.identity);

    return setup;
}

bool Session::endPedalLearning (bool keep)
{
    if (! keyboard.isPedalLearning())
        return false;

    auto cancelled = false;
    const auto learned = getPedalLearning (cancelled);
    keyboard.endPedalLearning();

    if (! keep || cancelled || learned.device.isEmpty() || learned.keys.empty())
        return false;

    setPedal (learned);
    return true;
}

hvd::ReportInterval Session::getReportInterval (bool ofPedal) const
{
    const auto times = keyboard.getReportTimes (ofPedal);
    return hvd::estimateReportInterval (times);
}

//==============================================================================
void Session::setMasterGain (float gain)
{
    audio.setMasterGain (juce::jlimit (0.0f, AudioHost::maxMasterGain, gain));
    markSettingEdited ("masterGain", audio.getMasterGain());
}

juce::String Session::loadTrack (const juce::File& file)
{
    // 드럼을 빼고 틀기로 했으면 그 곡의 드럼 뺀 반주를 연다. 반주 파일을 바로 열라고 한 것은 그대로 연다.
    const auto isSong = backings.getOriginalFile (file) == file;
    const auto backing = drumless && isSong ? backings.getBackingFile (file) : juce::File();
    drumlessProblem.clear();

    // 곡을 새로 열면 자동연주는 그만둔다. 그 곡에 이어진 악보가 있으면 고른다.
    endScoreAutoplay();

    if (backing != juce::File() && setTrackFrom (backing, false).isEmpty())
    {
        useScoreOfSong();
        return {};
    }

    if (const auto error = setTrackFrom (file, false); error.isNotEmpty())
        return error;

    useScoreOfSong();

    // 아직 없으면 원곡을 틀어 두고 만든다. 다 되면 poll()이 바꿔 튼다.
    if (drumless && isSong)
        startMakingBacking (file);

    return {};
}

//==============================================================================
namespace
{

// 자동연주는 고른 자리보다 이만큼 앞에서 곡을 튼다. 첫 음표를 엔진에 미리 넘길 틈이다.
constexpr double scoreLeadInSeconds = 0.25;

juce::File songFileOf (const hvd::Score& score)
{
    return juce::File::createFileWithoutCheckingPath (juce::String (juce::CharPointer_UTF8 (score.songFile.c_str())));
}

} // namespace

bool Session::isTrackOfScore() const
{
    if (trackOfScoreKnown && trackOfScoreFile == trackFile && trackOfScoreSerial == scores.getSerial())
        return trackOfScore;

    trackOfScoreKnown = true;
    trackOfScoreFile = trackFile;
    trackOfScoreSerial = scores.getSerial();
    trackOfScore = false;

    const auto* score = scores.getCurrent();

    if (score == nullptr || ! score->hasSong() || trackFile == juce::File())
        return false;

    // 경로가 같거나, 파일 이름과 크기가 같으면(음악 폴더를 옮긴 곡) 그 곡이다.
    const auto song = getSongFile();
    const auto linked = songFileOf (*score);
    trackOfScore = song == linked
                || (song.getFileName().equalsIgnoreCase (linked.getFileName()) && score->songSize > 0 && song.getSize() == score->songSize);
    return trackOfScore;
}

double Session::getScoreTick() const
{
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return -1.0;

    if (scorePlayer.isFree())
        return scorePlayer.getFreeTick (*score);

    return isTrackOfScore() ? score->tickOfSeconds (track.getPosition()) : -1.0;
}

juce::String Session::playScore (double fromTick, double countInTicks)
{
    if (scores.getCurrent() == nullptr)
        return ko ("고른 악보가 없습니다");

    endScoreAutoplay();

    if (scores.getCurrent()->hasSong() && ! isTrackOfScore())
    {
        // 악보의 곡이 열려 있지 않으면 연다. 곡을 열면서 그 곡의 다른 악보가 골라졌으면 듣자고 한 악보로 되돌린다.
        const auto song = songFileOf (*scores.getCurrent());
        const auto name = scores.getCurrentName();

        if (song.existsAsFile() && loadTrack (song).isEmpty() && scores.getCurrentName() != name)
            scores.select (name);
    }

    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return ko ("고른 악보가 없습니다");

    auto start = std::max (0.0, fromTick);
    const auto lead = std::max (0.0, countInTicks);
    scoreArmed = true;
    scoreFree = ! isTrackOfScore();
    scorePlayer.setEnabled (true);

    if (scoreFree)
    {
        // 곡이 없는 악보이거나 곡 파일을 찾지 못했다: 드럼만 친다. 되풀이하는 마디들이 있으면 그 안에서 시작한다
        // (카운트인은 그 앞의 한 마디에서 세고 들어간다).
        track.setPlaying (false);
        applyFreeLoop();

        if (auto first = 0, last = 0; ! score->hasSong() && getScoreLoop (first, last))
        {
            const auto perBar = static_cast<double> (score->ticksPerBar());

            if (start < first * perBar || start >= (last + 1) * perBar)
                start = first * perBar;
        }

        // 받아 적는 동안에는 악보의 끝에서 멈추지 않는다 (마디를 옮겨 다시 시작해도).
        scorePlayer.setFreeEndless (recordingKind == ScoreRecording::overdub);
        scorePlayer.startFree (start - lead);
    }
    else
    {
        // 곡의 처음 가까이면 그만큼 무음이 먼저 나온다.
        track.seekWithLeadIn (score->secondsOfTick (start - lead) - scoreLeadInSeconds);
        track.setPlaying (true);
    }

    // 카운트인: start에 닿을 때까지의 박은 메트로놈이 꺼져 있어도 울린다. 닿으면 poll이 끈다.
    countingIn = lead > 0.0;
    countInEndSeconds = score->secondsOfTick (start);
    scorePlayer.setCountIn (score->secondsOfTick (start - lead), countingIn ? countInEndSeconds : score->secondsOfTick (start - lead));

    applyScoreTempo();
    sendChangeMessage();
    return {};
}

void Session::setScoreLoop (int firstBar, int numBars)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return;

    const auto perBar = static_cast<double> (score->ticksPerBar());
    const auto total = score->barCount();
    firstBar = juce::jlimit (0, total - 1, firstBar);
    numBars = juce::jlimit (0, total - firstBar, numBars);

    if (score->hasSong())
    {
        // 반주의 구간 반복이 곧 악보의 구간 반복이다.
        if (! isTrackOfScore())
            return;

        if (numBars > 0)
            track.setLoop (score->secondsOfTick (firstBar * perBar), score->secondsOfTick ((firstBar + numBars) * perBar), true);
        else
            track.setLoop (track.getLoopStart(), track.getLoopEnd(), false);
    }
    else
    {
        freeLoopFirst = firstBar;
        freeLoopBars = numBars;
        freeLoopName = scores.getCurrentName();
        applyFreeLoop();
    }

    sendChangeMessage();
}

bool Session::getScoreLoop (int& firstBar, int& lastBar) const
{
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return false;

    if (score->hasSong())
    {
        if (! isTrackOfScore() || ! track.isLoopEnabled() || track.getLoopEnd() <= track.getLoopStart() + 0.05)
            return false;

        // 마디에 딱 맞지 않게 정한 구간(반주 화면의 [구간 시작] [구간 끝])은 그것이 걸친 마디들로 본다.
        const auto perBar = static_cast<double> (score->ticksPerBar());
        const auto from = score->tickOfSeconds (track.getLoopStart()) / perBar, to = score->tickOfSeconds (track.getLoopEnd()) / perBar;
        firstBar = juce::jmax (0, static_cast<int> (std::floor (from + 0.02)));
        lastBar = juce::jmax (firstBar, static_cast<int> (std::ceil (to - 0.02)) - 1);
        return true;
    }

    if (freeLoopBars <= 0 || freeLoopName != scores.getCurrentName() || freeLoopFirst >= score->barCount())
        return false;

    firstBar = freeLoopFirst;
    lastBar = juce::jmin (score->barCount(), freeLoopFirst + freeLoopBars) - 1;
    return true;
}

void Session::applyFreeLoop()
{
    const auto* score = scores.getCurrent();

    if (auto first = 0, last = 0; score != nullptr && ! score->hasSong() && getScoreLoop (first, last))
    {
        const auto perBar = static_cast<double> (score->ticksPerBar());
        scorePlayer.setFreeLoop (score->secondsOfTick (first * perBar), score->secondsOfTick ((last + 1) * perBar));
    }
    else
    {
        scorePlayer.setFreeLoop (0.0, 0.0);
    }
}

juce::String Session::exportScoreAsMidi (const juce::File& file, juce::String* note)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return ko ("고른 악보가 없습니다");

    auto skipped = 0;
    const auto error = writeScoreMidi (*score, shownKit, file, &skipped);

    if (error.isEmpty() && note != nullptr && skipped > 0)
        *note = ko ("MIDI 번호를 모르는 패드의 음표 ") + juce::String (skipped) + ko ("개는 뺐습니다.");

    return error;
}

juce::String Session::importScoreFromMidi (const juce::File& file, juce::String* note)
{
    hvd::Score score;
    auto unknown = 0;

    if (const auto error = readScoreMidi (file, shownKit, score, &unknown); error.isNotEmpty())
        return error;

    if (note != nullptr && unknown > 0)
        *note = ko ("드럼 세트에 없는 음 ") + juce::String (unknown) + ko ("개는 뺐습니다.");

    const auto name = file.getFileNameWithoutExtension();
    return addScore (std::move (score), name);
}

namespace
{

/** 고른 악보를 종이 악보로 적는다. 제목은 악보의 이름, 한 줄의 마디 수와 음표 색은 악보 화면에서 고른 대로다. */
juce::String exportSheet (const Session& session, const juce::File& file, bool asPdf, scoresheet::Result* made)
{
    const auto& scores = session.getScores();
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return ko ("고른 악보가 없습니다");

    scoresheet::Options options;
    options.title = score->name.empty() ? scores.getCurrentName() : fromUtf8 (score->name);
    options.barsPerRow = static_cast<int> (session.getSetting ("scoreBarsPerRow", 4));
    options.coloured = static_cast<bool> (session.getSetting ("scoreColours", true));

    auto result = asPdf ? scoresheet::writePdf (*score, options, file) : scoresheet::writeImages (*score, options, file);
    const auto error = result.error;

    if (made != nullptr)
        *made = std::move (result);

    return error;
}

} // namespace

juce::String Session::exportScoreAsPdf (const juce::File& file, scoresheet::Result* made)
{
    return exportSheet (*this, file, true, made);
}

juce::String Session::exportScoreAsImages (const juce::File& file, scoresheet::Result* made)
{
    return exportSheet (*this, file, false, made);
}

void Session::setAutoplayVoices (hvd::ScoreVoices voices)
{
    voices &= hvd::allVoices;

    if (voices == scorePlayer.getVoices())
        return;

    scorePlayer.setVoices (voices);
    setSetting ("autoplayVoices", static_cast<int> (voices));
    sendChangeMessage();
}

//==============================================================================
Session::ScoreRecording Session::getScoreRecordingTarget() const
{
    const auto* score = scores.getCurrent();

    // 고른 악보의 곡이 열려 있거나, 곡 없는 악보에 음표가 있으면 거기에 더한다.
    if (score != nullptr && (score->hasSong() ? isTrackOfScore() : ! score->notes.empty()))
        return ScoreRecording::overdub;

    // 아니면 열려 있는 곡의 새 악보.
    if (trackFile != juce::File())
        return ScoreRecording::newForSong;

    // 열린 곡이 없다: 곡 없는 빈 악보는 친 것으로 채우고, 곡이 이어진 악보는 그 곡을 열어 더한다.
    if (score != nullptr)
        return score->hasSong() ? ScoreRecording::overdub : ScoreRecording::freehand;

    return ScoreRecording::none;
}

juce::String Session::startScoreRecording (double fromTick)
{
    if (isScoreRecording())
        return {};

    auto kind = getScoreRecordingTarget();

    if (kind == ScoreRecording::none)
        return ko ("곡을 열거나 악보 화면에서 새 악보를 만드세요.");

    stopScore();
    recordedHits.clear();
    recordedCommitted = 0;
    numRecorded = 0;
    recordingPass = 0;
    recordingPassKey = 0;
    recordingMessage.clear();
    recordingCommittedAt = juce::Time::getMillisecondCounterHiRes();
    recordingSong = getSongFile();
    recordingIgnoreBefore = -1.0e18;
    recordingTrimBars = false;
    ++recordingGroup;

    if (kind == ScoreRecording::freehand && engine.isMetronomeOn())
    {
        // 메트로놈을 켜 두었다: 그 박이 곧 악보의 박이다. 빈 악보의 템포를 프로그램 템포로 맞추고, 그 악보에 더하듯
        // 처음부터 받아 적는다 (친 것이 바로 칸에 놓인다). 메트로놈이 꺼져 있으면 마칠 때 친 것에서 박자를 찾는다.
        const auto bpm = juce::jlimit (30.0, 300.0, static_cast<double> (engine.getTempo()));

        scores.change ([bpm] (hvd::Score& score)
        {
            const auto beatsPerBar = score.tempo.beatsPerBar;
            score.tempo = hvd::TempoMap (bpm, 0.0);
            score.tempo.beatsPerBar = beatsPerBar;
        }, recordingGroup);

        kind = ScoreRecording::overdub;
        fromTick = 0.0;
        recordingTrimBars = true;
    }

    if (kind == ScoreRecording::overdub)
    {
        // 이미 적힌 음표는 드럼이 쳐 주고, 친 것이 거기에 더해진다. 카운트인을 켜 두었으면 한 마디 앞에서 세고 들어간다.
        const auto countIn = static_cast<bool> (getSetting ("countIn", true)) && scores.getCurrent() != nullptr;
        const auto lead = countIn ? static_cast<double> (scores.getCurrent()->ticksPerBar()) : 0.0;

        recordingKind = kind;    // playScore가 받아 적는 중인 것을 안다 (곡 없는 악보는 끝에서 멈추지 않는다)

        if (const auto error = playScore (fromTick, lead); error.isNotEmpty())
        {
            recordingKind = ScoreRecording::none;
            return error;
        }

        const auto& score = *scores.getCurrent();

        // 카운트인 마디에서 친 것은 적지 않는다. 첫 칸에 조금 일찍 친 것(반 칸 안)은 적는다.
        if (countingIn)
            recordingIgnoreBefore = countInEndSeconds - 0.125 * score.tempo.beatSecondsAt (countInEndSeconds);

        recordingBase = score;
        recordingSerial = scores.getSerial();
    }
    else if (kind == ScoreRecording::newForSong)
    {
        // 곡을 지금 자리에서 튼다. 끝에 가 있으면 처음부터.
        if (track.getLength() > 0.0 && track.getPosition() > track.getLength() - 0.1)
            track.seek (0.0);

        track.setPlaying (true);
    }
    else
    {
        recordingStartClock = engine.getClock();
    }

    recordingName = scores.getCurrentName();
    recordingKind = kind;
    sendChangeMessage();
    return {};
}

juce::String Session::stopScoreRecording()
{
    if (! isScoreRecording())
        return {};

    drainHitEvents();    // 방금 친 것까지 담는다
    const auto kind = std::exchange (recordingKind, ScoreRecording::none);
    juce::String error;

    if (kind == ScoreRecording::overdub)
    {
        commitRecording (true);
        stopScore();

        // 빈 악보에 받아 적었으면 마디 수를 친 데까지로 줄인다 (받아 적은 것과 함께 되돌려진다).
        if (std::exchange (recordingTrimBars, false) && scores.getCurrentName() == recordingName && scores.getCurrent() != nullptr
            && ! scores.getCurrent()->notes.empty())
            scores.change ([] (hvd::Score& score) { score.numBars = 0; }, recordingGroup);
    }
    else
    {
        std::vector<hvd::PlayedHit> hits;
        hits.reserve (recordedHits.size());

        for (auto& recorded : recordedHits)
            hits.push_back (std::move (recorded.hit));

        if (kind == ScoreRecording::newForSong)
        {
            // 친 것에서 템포와 첫 박을 찾아 그 곡의 새 악보를 만든다 (연주 가져오기와 같은 길).
            if (getSongFile() == recordingSong)
                track.setPlaying (false);

            if (! hits.empty())
                error = importHitsAsScore (*this, std::move (hits), recordingSong);
        }
        else if (! hits.empty())
        {
            error = fillScoreFromRecording (hits);
        }
    }

    recordedHits.clear();
    recordedCommitted = 0;
    sendChangeMessage();
    return error;
}

juce::String Session::fillScoreFromRecording (const std::vector<hvd::PlayedHit>& hits)
{
    auto made = makeFreeScoreFromHits (hits, static_cast<double> (engine.getTempo()));

    if (made.error.isNotEmpty())
        return made.error;

    // 받아 적기 시작한 빈 악보가 그대로면 그 악보를 채운다. 그 사이 다른 악보를 골랐으면 새 악보로 남긴다.
    const auto* score = scores.getCurrent();

    if (score != nullptr && scores.getCurrentName() == recordingName && ! score->hasSong() && score->notes.empty())
    {
        return changeScore ([&made] (hvd::Score& target)
        {
            target.tempo = made.score.tempo;
            target.notes = made.score.notes;
            target.numBars = made.score.numBars;
        });
    }

    const auto name = ko ("받아 적기");
    made.score.name = name.toStdString();
    return addScore (std::move (made.score), name);
}

void Session::noteRecordedHit (const hvd::HitEvent& event)
{
    // 사람이 친 것만 (누르고 있어 이어진 타격도: 정박 보정이 간격을 보고 가른다). 자동연주가 친 것은 적지 않는다.
    const auto source = event.origin.source;

    if (shownKit == nullptr || ! (source == hvd::HitSource::key || source == hvd::HitSource::mouse || source == hvd::HitSource::midi))
        return;

    auto seconds = 0.0;
    std::uint64_t passKey = 0;

    if (recordingKind == ScoreRecording::freehand)
    {
        if (event.time < recordingStartClock)
            return;

        seconds = engine.secondsAt (event.time) - engine.secondsAt (recordingStartClock);
    }
    else if (recordingKind == ScoreRecording::overdub && scoreFree)
    {
        if (! scorePlayer.freeSecondsAt (event.time, seconds))
            return;

        passKey = scorePlayer.freePassAt (event.time) + 1;    // 다시 시작할 때마다, 구간이 한 바퀴 돌 때마다 달라진다
    }
    else
    {
        // 곡 위치는 그 타격을 낸 조각의 짝으로 구한다 (구간이 돌아도 그 앞의 자리로). 연주 로그의 song과 같은 값이다.
        const auto sync = audio.getTrackSyncAt (event.time);

        if (! sync.active)
            return;

        seconds = sync.positionAt (event.time, engine.getSampleRate());
        passKey = (static_cast<std::uint64_t> (sync.serial) << 32) | sync.lapAt (event.time);
    }

    // 카운트인 마디에서 친 것은 적지 않는다.
    if (countingIn && seconds < recordingIgnoreBefore)
        return;

    // 구간이 한 바퀴 돌았거나 곡을 옮겼으면 새 토막이다.
    if (passKey != recordingPassKey)
    {
        recordingPassKey = passKey;
        ++recordingPass;
    }

    recordedHits.push_back ({ { seconds, shownKit->pads[event.pad].id, event.velocity, event.origin.generated }, event.time, recordingPass });
    ++numRecorded;
}

void Session::commitRecording (bool everything)
{
    const auto* current = scores.getCurrent();

    // 받아 적는 사이에 다른 악보를 골랐으면 얹지 않는다.
    if (current == nullptr || scores.getCurrentName() != recordingName)
    {
        recordedHits.clear();
        recordedCommitted = 0;
        return;
    }

    if (scores.getSerial() != recordingSerial)
    {
        // 다른 길로 악보가 바뀌었다 (이름 바꾸기, 되돌리기, 밖에서 고친 파일): 그 모습을 바탕으로 삼는다.
        // 이미 얹은 것은 거기에 들어 있으므로 다시 얹지 않는다.
        recordingBase = *current;
        recordedHits.erase (recordedHits.begin(), recordedHits.begin() + static_cast<std::ptrdiff_t> (recordedCommitted));
        recordedCommitted = 0;
        recordingSerial = scores.getSerial();
        ++recordingGroup;
    }

    // 방금 친 것은 다음에 얹는다. 지금 얹으면 조금 일찍 친 음표를 자동연주가 제 칸에서 한 번 더 친다.
    // 음표는 친 자리에서 두 칸까지 뒤에 놓일 수 있으므로 적어도 그만큼(느린 곡, 느리게 튼 곡에서는 0.5초보다 길다) 기다린다.
    const auto clock = engine.getClock();
    const auto bpm = std::max (20.0, recordingBase.tempo.bpmAt (0.0));
    const auto speed = scoreFree ? 1.0 : static_cast<double> (std::clamp (track.getSpeed(), 0.25f, 4.0f));
    const auto recent = static_cast<std::uint64_t> (std::max (0.5, 30.0 / bpm / speed) * engine.getSampleRate());
    auto count = recordedHits.size();

    if (! everything)
        while (count > 0 && recordedHits[count - 1].time + recent > clock)
            --count;

    if (count <= recordedCommitted)
        return;

    recordedCommitted = count;
    recordingCommittedAt = juce::Time::getMillisecondCounterHiRes();

    // 받아 적기 전의 악보에 지금까지 친 것 전부를 토막마다 다시 얹는다 (친 것이 늘면 칸을 고르는 기준도 나아진다).
    std::vector<std::vector<hvd::PlayedHit>> passes;

    for (std::size_t i = 0; i < count; ++i)
    {
        if (passes.empty() || recordedHits[i].pass != recordedHits[i - 1].pass)
            passes.emplace_back();

        passes.back().push_back (recordedHits[i].hit);
    }

    auto merged = recordingBase;
    addHitsToScore (merged, passes, static_cast<bool> (getSetting ("recordReplace", false)));
    scores.change ([&merged] (hvd::Score& score) { score.notes = merged.notes; }, recordingGroup);

    if (scores.getSerial() != recordingSerial)
    {
        recordingSerial = scores.getSerial();
        sendChangeMessage();
    }
}

int Session::stepScoreBar (int direction)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr || direction == 0 || ! (scorePlayer.isFree() || isTrackOfScore()))
        return -1;

    const auto perBar = static_cast<double> (score->ticksPerBar());
    const auto tick = getScoreTick();
    const auto bar = std::floor (tick / perBar);
    const auto wellInside = tick - bar * perBar > 0.5 * hvd::ticksPerBeat;
    const auto target = juce::jlimit (0.0, static_cast<double> (score->barCount() - 1),
                                      direction > 0 ? bar + 1.0 : (wellInside ? bar : bar - 1.0));

    // 자동연주 중이면 거기서부터 이어 치고, 아니면 곡의 자리만 옮긴다 (틀어 둔 곡은 계속 간다).
    if (scoreArmed)
        playScore (target * perBar);
    else
        track.seek (score->secondsOfTick (target * perBar));

    return static_cast<int> (target);
}

int Session::stepScoreSection (int direction)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr || direction == 0 || ! (scorePlayer.isFree() || isTrackOfScore()))
        return -1;

    const auto perBar = static_cast<double> (score->ticksPerBar());
    const auto bar = static_cast<int> (std::floor (std::max (0.0, getScoreTick()) / perBar));
    const auto target = hvd::sectionBarFrom (*score, bar, direction);

    if (scoreArmed)
        playScore (target * perBar);
    else
        track.seek (score->secondsOfTick (target * perBar));

    return target;
}

void Session::stopScore()
{
    if (! scoreArmed)
        return;

    if (! scoreFree && isTrackOfScore())
        track.setPlaying (false);

    endScoreAutoplay();
    sendChangeMessage();
}

void Session::endScoreAutoplay()
{
    scoreArmed = false;
    countingIn = false;
    scorePlayer.setCountIn (0.0, 0.0);
    scorePlayer.setFreeEndless (false);
    scorePlayer.stopFree();
    scorePlayer.setEnabled (false);    // 다음 pump가 넘겨 둔 타격을 지운다
}

void Session::scoreChanged()
{
    setSetting ("score", scores.getCurrentName());
    applyScoreTempo();
    sendChangeMessage();
}

juce::String Session::selectScore (const juce::String& name)
{
    endScoreAutoplay();
    const auto error = scores.select (name);
    scoreChanged();
    return error;
}

juce::String Session::addScore (hvd::Score score, const juce::String& wantedName)
{
    endScoreAutoplay();
    const auto error = scores.add (std::move (score), wantedName);
    scoreChanged();
    return error;
}

juce::String Session::duplicateScore (const juce::String& newName)
{
    endScoreAutoplay();
    const auto error = scores.duplicate (newName);
    scoreChanged();
    return error;
}

juce::String Session::removeScore()
{
    endScoreAutoplay();
    const auto error = scores.removeCurrent();
    scoreChanged();
    return error;
}

juce::String Session::restoreScoreBackup (const juce::File& backup)
{
    endScoreAutoplay();
    const auto error = scores.restore (backup);
    scoreChanged();
    return error;
}

juce::String Session::changeScore (const std::function<void (hvd::Score&)>& edit)
{
    // 자동연주 중이면 ScorePlayer가 악보가 바뀐 것을 알아채고 지금 자리부터 고친 악보로 이어 친다.
    const auto serial = scores.getSerial();
    const auto error = scores.change (edit);

    if (scores.getSerial() != serial)
        scoreChanged();

    return error;
}

juce::String Session::undoScore()
{
    const auto error = scores.undo();
    scoreChanged();
    return error;
}

juce::String Session::redoScore()
{
    const auto error = scores.redo();
    scoreChanged();
    return error;
}

juce::String Session::newScore (const juce::String& name)
{
    hvd::Score score;
    score.name = name.trim().toStdString();
    score.tempo = hvd::TempoMap (juce::jlimit (30.0, 300.0, static_cast<double> (engine.getTempo())), 0.0);
    score.numBars = 8;
    return addScore (std::move (score), name);
}

void Session::useScoreOfSong()
{
    if (const auto name = scores.findForSong (getSongFile()); name.isNotEmpty() && name != scores.getCurrentName())
        if (scores.select (name).isEmpty())
            setSetting ("score", name);

    applyScoreTempo();
}

void Session::applyScoreTempo()
{
    // 메트로놈과 템포를 따르는 주법(1/16 반복)이 곡에 맞게 된다.
    if (const auto* score = scores.getCurrent(); score != nullptr && score->tempo.isValid() && (isTrackOfScore() || ! score->hasSong()))
        engine.setTempo (static_cast<float> (score->tempo.bpmAt (isTrackOfScore() ? track.getPosition() : 0.0)));
}

juce::String Session::setTrackFrom (const juce::File& file, bool keepPlace)
{
    juce::String error;
    auto data = readTrackData (file, maxTrackSeconds, error);

    if (data == nullptr)
        return error;

    // 진행 막대에 그릴 파형. 곡을 한 번 훑는다 (4분짜리 곡에 12ms쯤). 아래에서 자리를 잇기 전에 만들어 둔다.
    auto waveform = std::make_shared<const hvd::TrackWaveform> (hvd::makeTrackWaveform (*data));

    // 읽는 동안에도 앞의 곡은 흐른다. 바꾸는 순간의 자리에서 잇는다.
    const auto position = track.getPosition();
    const auto loopStart = track.getLoopStart(), loopEnd = track.getLoopEnd();
    const auto loopOn = track.isLoopEnabled();

    if (! keepPlace)
    {
        track.setPlaying (false);
        track.setLoop (0.0, 0.0, false);
    }

    if (! track.setTrack (data.get()))
        return ko ("반주를 바꾸지 못했습니다. 잠시 뒤에 다시 해 보세요.");

    // 재생기는 곡을 바꾼 뒤에 이 이동을 쓴다 (재생 중이면 앞의 곡을 10ms 줄이고 나서).
    if (keepPlace)
    {
        track.setLoop (loopStart, loopEnd, loopOn);
        track.seek (position);
    }

    ownedTracks.emplace_back (data.release());
    trackFile = file;
    trackWaveform = std::move (waveform);
    sendChangeMessage();
    return {};
}

void Session::setDrumless (bool shouldBeDrumless)
{
    drumless = shouldBeDrumless;
    setSetting ("drumless", drumless);
    drumlessProblem.clear();

    if (const auto song = getSongFile(); song != juce::File())
    {
        if (! drumless)
        {
            // 이 곡의 반주를 만들고 있었으면 그만둔다.
            if (const auto progress = backings.getProgress(); progress.running && progress.song == song)
                backings.cancel();

            if (isTrackDrumless())
                drumlessProblem = setTrackFrom (song, true);    // 원곡이 없어졌으면 반주를 그대로 튼다
        }
        else if (! isTrackDrumless())
        {
            if (const auto backing = backings.getBackingFile (song); backing != juce::File())
                drumlessProblem = setTrackFrom (backing, true);
            else
                startMakingBacking (song);
        }
    }

    sendChangeMessage();
}

void Session::startMakingBacking (const juce::File& song)
{
    if (! backings.isSeparatorInstalled())
    {
        drumlessProblem = ko ("드럼 분리 도구가 없습니다");
        return;
    }

    backings.makeBacking (song);    // 다른 곡을 만들고 있으면 받지 않는다. 그 곡이 끝날 때 backingMade()가 이어서 맡긴다
}

void Session::backingMade (const juce::File& song, const juce::String& error)
{
    const auto current = getSongFile();

    if (error.isNotEmpty())
    {
        if (song == current)
            drumlessProblem = error;
    }
    else if (drumless && trackFile == song)    // 아직 그 곡을 원곡으로 틀고 있다
    {
        drumlessProblem = setTrackFrom (backings.getBackingFile (song), true);
    }

    // 만드는 사이에 다른 곡을 열었으면 그 곡의 반주를 이어서 만든다.
    if (drumless && current != juce::File() && current != song && trackFile == current && backings.getBackingFile (current) == juce::File())
        startMakingBacking (current);

    sendChangeMessage();
}

VideoExport::Request Session::makeVideoRequest (const juce::String& title, const juce::File& output)
{
    VideoExport::Request request;
    request.dataRoot = dataRoot;
    request.fallbackKit = getKitFolderName();
    request.fallbackKeymap = getKeymapName();
    request.masterGain = audio.getMasterGain();
    request.trackGain = track.getGain();
    request.smoothLayers = static_cast<bool> (getSetting ("smoothLayers", true));
    request.showLabels = static_cast<bool> (getSetting ("kitLabels", true));
    request.trackTitle = [this] (const juce::File& file) { return backings.getOriginalFile (file).getFileNameWithoutExtension(); };

    // 반주는 영상을 준비하는 스레드가 찾는다. 세션을 붙잡지 않게 폴더만 넘긴다.
    request.locateTrack = [folder = backings.getFolder()] (const juce::File& file) { return BackingLibrary::locateIn (folder, file); };

    // 세로 영상(쇼츠용): 1080 x 1920
    if (static_cast<bool> (getSetting ("videoPortrait", false)))
    {
        request.width = 1080;
        request.height = 1920;
    }

    // 파일 이름: "곡 이름 20261129-231500.mp4". 곡이 없으면 녹음처럼 "hvd-..."
    const auto stamp = juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S");
    const auto name = juce::File::createLegalFileName (title.trim()).substring (0, 80).trim();
    request.output = output != juce::File() ? output
                                            : getRecordingsFolder().getChildFile ((name.isNotEmpty() ? name + " " : juce::String ("hvd-")) + stamp + ".mp4");
    return request;
}

juce::String Session::launchVideo (const VideoExport::Request& request)
{
    videoMessage.clear();
    videoExport.onFinished = [this]
    {
        const auto failure = videoExport.getError();
        videoMessage = failure.isNotEmpty() ? failure : ko ("저장: ") + videoExport.getOutput().getFileName();

        // 악보 영상의 임시 로그는 다 쓴 뒤에 지운다.
        if (scoreVideoLog != juce::File())
            std::exchange (scoreVideoLog, juce::File()).deleteFile();

        sendChangeMessage();
    };

    if (! videoExport.start (request))
        return ko ("영상 만들기를 시작하지 못했습니다");

    sendChangeMessage();
    return {};
}

juce::String Session::startVideo (const juce::File& logFile, double startSeconds, double endSeconds, const juce::String& title,
                                  const juce::File& output)
{
    if (videoExport.isRunning())
        return ko ("이미 영상을 만들고 있습니다");

    // 방금 친 것까지 파일에 넘겨 둔다 (로그는 1초에 한 번쯤만 쓴다).
    sessionLog.flush();

    auto request = makeVideoRequest (title, output);
    request.logFile = logFile;
    request.startSeconds = startSeconds;
    request.endSeconds = endSeconds;
    return launchVideo (request);
}

juce::String Session::startScoreVideo (int firstBar, int numBars, const juce::File& output)
{
    const auto* score = scores.getCurrent();

    if (score == nullptr)
        return ko ("고른 악보가 없습니다");

    if (shownKit == nullptr)
        return ko ("킷을 읽지 못해 영상을 만들 수 없습니다");

    if (videoExport.isRunning())
        return ko ("이미 영상을 만들고 있습니다");

    // 구간: firstBar부터 numBars마디 (0이면 끝까지). 앞에 조금, 뒤에 심벌이 사라질 만큼 둔다.
    const auto bars = score->barCount();
    const auto first = juce::jlimit (0, bars - 1, firstBar);
    const auto last = numBars > 0 ? juce::jmin (bars, first + numBars) : bars;
    const auto perBar = static_cast<double> (score->ticksPerBar());
    const auto from = score->secondsOfTick (first * perBar), to = score->secondsOfTick (last * perBar);
    const auto start = from - VideoExport::leadSeconds;
    const auto end = to + (last == bars ? VideoExport::tailSeconds : VideoExport::sectionTailSeconds);

    // 깔 곡: 악보의 곡 (옮겼으면 지금 열려 있는 그 곡). 드럼을 빼고 틀기로 해 두었으면 그 곡의 드럼 뺀 반주.
    juce::File song;

    if (score->hasSong())
    {
        song = songFileOf (*score);

        if (! song.existsAsFile() && isTrackOfScore())
            song = getSongFile();

        if (const auto backing = drumless ? backings.getBackingFile (song) : juce::File(); backing.existsAsFile())
            song = backing;
    }

    // 악보의 음표를 타격으로 적은 로그를 만든다. 영상 만들기는 연주 로그를 읽어 그림과 소리를 다시 만든다.
    constexpr double logStart = 10.0;    // 로그의 시각으로 영상이 시작하는 때

    juce::StringArray lines;
    lines.add (PlayLog::Line (logStart, "start").integer ("version", 3).toString());
    lines.add (PlayLog::Line (logStart, "kit").text ("folder", getKitFolderName()).toString());
    lines.add (PlayLog::Line (logStart, "keymap").text ("name", getKeymapName()).toString());

    if (song.existsAsFile())
    {
        lines.add (PlayLog::Line (logStart, "track").text ("file", song.getFullPathName()).toString());
        lines.add (PlayLog::Line (logStart, "play").number ("song", start, 4).number ("speed", 1.0, 3).toString());
    }

    auto numHits = 0;

    for (const auto& event : ScorePlayer::eventsOf (*score, *shownKit))
    {
        if (event.seconds < from - 0.05 || event.seconds >= to)
            continue;

        lines.add (PlayLog::Line (logStart + event.seconds - start, "hit")
                       .text ("pad", fromUtf8 (shownKit->pads[event.pad].id)).number ("v", event.velocity, 3).text ("src", "auto").toString());
        ++numHits;
    }

    if (numHits == 0)
        return ko ("그 구간에 음표가 없습니다");

    scoreVideoLog = juce::File::getSpecialLocation (juce::File::tempDirectory)
                        .getChildFile ("hvd-score-video-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt64()) + ".jsonl");
    lastScoreVideoLog = scoreVideoLog;

    if (! scoreVideoLog.replaceWithText (lines.joinIntoString ("\n") + "\n", false, false, "\n"))
        return ko ("영상을 만들 준비를 하지 못했습니다");

    const auto label = score->name.empty() ? scores.getCurrentName() : fromUtf8 (score->name);
    auto request = makeVideoRequest (label + ko (" 악보"), output);
    request.logFile = scoreVideoLog;
    request.startSeconds = logStart;
    request.endSeconds = logStart + (end - start);
    request.score = std::make_shared<const hvd::Score> (*score);
    request.scoreSecondsAtStart = start;

    const auto error = launchVideo (request);

    if (error.isNotEmpty())
        std::exchange (scoreVideoLog, juce::File()).deleteFile();

    return error;
}

juce::String Session::beginVideoMark()
{
    if (! sessionLog.isActive())
        return ko ("연주 로그가 꺼져 있어 녹화할 수 없습니다");

    if (videoExport.isRunning())
        return ko ("이미 영상을 만들고 있습니다");

    videoMarkStart = sessionLog.nowSeconds();
    videoMessage.clear();
    sendChangeMessage();
    return {};
}

juce::String Session::endVideoMark()
{
    const auto start = std::exchange (videoMarkStart, -1.0);
    const auto end = sessionLog.nowSeconds();
    sendChangeMessage();

    if (start < 0.0)
        return {};

    const auto log = sessionLog.getFile();

    if (log == juce::File())
        return ko ("친 것이 없습니다");

    return startVideo (log, start, end, backings.getOriginalFile (trackFile).getFileNameWithoutExtension());
}

void Session::cancelVideo()
{
    videoExport.cancel();
    videoMessage.clear();
    sendChangeMessage();
}

void Session::unloadTrack()
{
    track.setPlaying (false);
    track.setTrack (nullptr);
    trackFile = juce::File();
    trackWaveform.reset();
    drumlessProblem.clear();
    sendChangeMessage();
}

void Session::setTrackGain (float gain)
{
    track.setGain (juce::jlimit (0.0f, 1.5f, gain));
    markSettingEdited ("trackGain", track.getGain());
}

//==============================================================================
juce::String Session::startRecording (bool includeTrack)
{
    const auto name = "hvd-" + juce::Time::getCurrentTime().formatted ("%Y%m%d-%H%M%S") + ".wav";
    const auto error = audio.startRecording (getRecordingsFolder().getChildFile (name), includeTrack);

    // 지난 녹음의 알림은 새 녹음을 시작하면 지운다.
    if (! recordingMessages.isEmpty())
    {
        recordingMessages.clear();
        updateMessages();
    }

    sendChangeMessage();
    return error;
}

void Session::stopRecording()
{
    const auto wasRecording = audio.isRecording();
    audio.stopRecording();

    if (const auto dropped = audio.getDroppedSeconds(); wasRecording && dropped > 0.0)
    {
        recordingMessages.add (ko ("녹음: 디스크가 밀려 ") + juce::String (dropped, 1) + ko ("초가 빠졌습니다 (") + audio.getRecordingFile().getFileName() + ")");
        updateMessages();
    }

    sendChangeMessage();
}

//==============================================================================
void Session::startTake()
{
    takes.start (audio.getTrackSync());
    sendChangeMessage();
}

void Session::stopTake()
{
    if (! takes.isRecording())
        return;

    drainHitEvents();    // 그때까지 친 것을 마저 담는다
    takes.stop();
    sendChangeMessage();
}

void Session::playTake()
{
    stopTake();

    if (shownKit != nullptr && takes.play (*shownKit))
        sendChangeMessage();
}

void Session::stopTakePlayback()
{
    if (takes.stopPlayback())
        sendChangeMessage();
}

juce::String Session::exportTakeAsMidi (const juce::File& file) const
{
    if (shownKit == nullptr)
        return ko ("기록한 연주가 없습니다");

    return takes.exportMidi (file, *shownKit, engine.getTempo());
}

juce::String Session::importTakeFromMidi (const juce::File& file)
{
    if (shownKit == nullptr)
        return ko ("킷이 없습니다");

    const auto padOfNote = [this] (int note) { return midiPads[static_cast<std::size_t> (note & 127)].load (std::memory_order_relaxed); };
    auto imported = false;
    const auto message = takes.importMidi (file, padOfNote, *shownKit, imported);

    if (imported)
        sendChangeMessage();

    return message;
}
