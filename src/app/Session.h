#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <atomic>
#include <functional>
#include <memory>
#include <optional>
#include <vector>

#include "AppSettings.h"
#include "AudioHost.h"
#include "BackingLibrary.h"
#include "Backups.h"
#include "LoopTrainer.h"
#include "Documents.h"
#include "RawKeyboard.h"
#include "ScorePlayer.h"
#include "ScoreStore.h"
#include "SessionLog.h"
#include "TakeRecorder.h"
#include "Updater.h"
#include "KitCopier.h"
#include "KitLoader.h"
#include "VideoExport.h"
#include "core/Engine.h"
#include "core/InputTiming.h"
#include "core/Mapping.h"
#include "core/MetronomeTiming.h"
#include "core/MouseTargets.h"
#include "core/Performer.h"
#include "core/ScoreQuantize.h"
#include "core/SpscQueue.h"
#include "core/TrackPlayer.h"
#include "core/TrackWaveform.h"

namespace scoresheet { struct Result; }    // ScoreSheet.h

/** 화면 뒤에서 돌아가는 프로그램 전체. 엔진, 오디오 출력, 키보드 입력, 킷과 키 배열 파일을 가지고 서로 잇는다.

    화면 쪽은 이 객체의 함수를 화면 스레드에서 부르고, 바뀐 것이 있으면 ChangeListener로 알림을 받는다.
    handleKey()와 handleMouse()만 입력 스레드에서 불린다.
*/
class Session final : public juce::ChangeBroadcaster,
                      private juce::MidiInputCallback
{
public:
    struct Options
    {
        juce::File dataRoot;                // kits/ 와 keymaps/ 가 들어 있는 폴더
        juce::File keymapFile;              // 비어 있으면 설정에 저장된 키 배열(없으면 keymaps/default.json)
        bool rememberSettings = true;       // 장치 설정과 프로그램 설정을 불러오고 저장할지
        bool startKeyboard = true;          // 키보드 입력 스레드를 시작할지
        juce::File backingsFolder;          // 드럼 뺀 반주를 둘 폴더. 비어 있으면 dataRoot/backings
        juce::File scoresFolder;            // 악보를 둘 폴더. 비어 있으면 dataRoot/scores
        juce::File playLogFolder;           // 연주 로그를 두는 폴더. 비어 있으면 로그를 남기지 않는다
        bool writePlayLog = true;           // false이면 그 폴더의 로그를 읽기만 하고(연습 기록 화면) 새로 남기지는 않는다
        juce::File backupsFolder;           // 킷과 키 배열의 이전 내용을 둘 폴더. 비어 있으면 남기지 않는다
        juce::File startupLogFile;          // 켜지는 데 걸린 시간을 적을 파일. 평소처럼 켤 때만 준다
        bool canUpdate = false;             // 설치 파일로 깐 앱을 평소처럼 켰을 때만: 새 버전을 확인하고 받는다
    };

    explicit Session (const Options& options);
    ~Session() override;

    /** 화면 타이머가 1초에 60번쯤 부른다. 엔진이 알려 온 일을 처리하고 파일이 바뀌었는지 살핀다. */
    void poll();

    //==============================================================================
    hvd::Engine& getEngine() noexcept                        { return engine; }
    hvd::TrackPlayer& getTrack() noexcept                    { return track; }
    AudioHost& getAudio() noexcept                           { return audio; }
    hvd::RawKeyboard& getKeyboard() noexcept                 { return keyboard; }
    BackingLibrary& getBackings() noexcept                   { return backings; }
    LoopTrainer& getLoopTrainer() noexcept                   { return loopTrainer; }
    Updater& getUpdater() noexcept                           { return updater; }

    /** 마지막으로 소리가 난 때부터 흐른 시간. 업데이트가 치는 도중에 앱을 끄지 않게 본다. */
    juce::uint32 msSinceLastHit() const noexcept             { return juce::Time::getMillisecondCounter() - lastHitMs; }
    juce::File getDataRoot() const                           { return dataRoot; }

    const hvd::Kit* getKit() const noexcept                  { return shownKit; }
    std::shared_ptr<const hvd::Mapping> getMapping() const   { return shownMapping; }
    KitDocument& getKitDocument() noexcept                   { return kitDocument; }
    KeymapDocument& getKeymapDocument() noexcept             { return keymapDocument; }

    /** 킷이나 키 배열을 다시 읽을 때(고르기, 다시 읽기, 밖에서 고친 파일, 화면에서 고쳐 저장)와 고친 킷을 저장하지 못했을 때 오르는 번호.
        알림은 반주 열기, 녹음, 영상 같은 다른 일에도 오므로, 화면은 이 번호가 바뀌었을 때만 패드와 키로 만든 것을 다시 만든다. */
    std::uint32_t getDocumentsSerial() const noexcept        { return documentsSerial; }

    /** 킷 폴더가 늘어난 때(다른 스레드의 복제가 끝남) 오르는 번호. 킷을 다시 읽지 않았으므로 documentsSerial은 그대로다:
        연주 화면은 그림을 다시 만들지 않고, 킷 화면은 목록만 다시 읽는다. */
    std::uint32_t getKitListSerial() const noexcept          { return kitListSerial; }

    const juce::StringArray& getMessages() const noexcept    { return messages; }

    /** 오디오 장치의 지금 문제 (장치를 잃음, 다른 장치로 내는 중 등). 없으면 빈 글. */
    juce::String getAudioError() const                       { return audio.getProblem(); }
    bool isKeyboardRegistered() const noexcept               { return keyboardRegistered; }

    struct KitStats
    {
        int numSamples = 0;
        double totalSeconds = 0.0;
        double averageTrimMs = 0.0;
        juce::int64 memoryBytes = 0;
    };

    const KitStats& getKitStats() const noexcept             { return kitStats; }

    /** 소리 장치가 멈춘 동안 바꾼 킷을 아직 엔진에 넘기지 못했는지 (검사용). */
    bool isKitWaitingForEngine() const noexcept              { return kitNotPosted; }

    //==============================================================================
    // 킷
    juce::File getKitsFolder() const                         { return dataRoot.getChildFile ("kits"); }
    juce::File getKitFile() const                            { return kitFolder.getChildFile ("kit.json"); }
    juce::StringArray getKitFolderNames() const;
    juce::String getKitFolderName() const                    { return kitFolder.getFileName(); }

    /** 다른 킷으로 바꾼다. 읽지 못하면 지금 킷을 그대로 두고 이유를 돌려준다. */
    juce::String selectKit (const juce::String& folderName);

    /** 지금 킷을 통째로 복사해 새 킷을 만들고 그 킷으로 바꾼다. 실패하면 이유를 돌려준다 (화면 스레드에서 끝까지 복사한다). */
    juce::String duplicateKit (const juce::String& newName);

    /** 같은 복제를 다른 스레드에서 한다 (샘플 파일은 함께 쓴다, KitCopier. 오래 걸려도 화면이 멈추지 않는다. 진행은 상태 등).
        다 되면 poll()이 새 이름을 적고 알림을 takeKitCopyNotice로 한 번 내준다. 킷은 바꾸지 않는다: 그동안 연주하고 있을 수 있어
        (킷을 바꾸면 샘플을 다시 읽고 울리는 소리가 끊긴다) 바꾸기는 알림을 받은 화면이 정한다. 시작하지 못하면 이유를 돌려준다. */
    juce::String startKitCopy (const juce::String& newName);
    bool isCopyingKit() const noexcept                        { return kitCopier.isBusy(); }
    float getKitCopyProgress() const noexcept                 { return kitCopier.getProgress(); }
    void cancelKitCopy() noexcept                             { kitCopier.cancel(); }

    /** 끝난 복제의 알림 (한 번만): 다 됐으면 ok, 킷 이름(text), 새 킷 폴더(folder), 복사한 킷 폴더(source). 못 했으면 까닭(text).
        취소했으면 없다. */
    struct KitCopyNotice
    {
        juce::String text;
        bool ok = false;
        juce::String folder, source;
    };

    std::optional<KitCopyNotice> takeKitCopyNotice()          { return std::exchange (kitCopyNotice, std::nullopt); }

    /** 지금 킷을 ZIP 파일 하나로 내보낸다 (다른 킷에서 빌려 쓰는 샘플도 넣는다, KitPack) / ZIP 파일에서 킷을 가져와 그 킷으로 바꾼다. */
    juce::String exportKit (const juce::File& zipFile) const;
    juce::String importKit (const juce::File& zipFile);

    /** 킷 파일과 샘플을 다시 읽는다. 전에 읽은 샘플 파일은 다시 디코드하지 않으므로, 새 파일이 많을 때만 오래 걸린다. */
    void reloadKit();

    /** 켜지는 시간을 적어 둘 파일 (logs/startup.jsonl). 검사와 도구 실행, 연주 로그를 끈 때는 빈 값. */
    juce::File getStartupLogFile() const;

    /** 설정에 적힌 킷의 파일 (없으면 기본 킷). 세션을 만들기 전에 킷을 미리 읽기 시작할 때 쓴다. */
    static juce::File findSavedKitFile (const juce::File& dataRoot);

    /** 킷 폴더 이름의 kit.json. 그 킷이 없으면 기본 킷의 것. 켤 때 미리 읽는 킷과 세션이 쓰는 킷이 같은 규칙을 쓴다. */
    static juce::File kitFileFor (const juce::File& dataRoot, const juce::String& folderName);

    /** 패드 설정 하나를 바꾼다. 소리에는 바로 반영되고, 파일에는 saveKit()을 불러야 저장된다.
        field: volume, pan, pitch(반음), reverbSend, startMs, velocityCurve */
    void setPadValue (int pad, const juce::Identifier& field, double value);
    double getPadValue (int pad, const juce::Identifier& field) const;
    juce::String getPadId (int pad) const;

    void setPadMuted (int pad, bool shouldBeMuted);
    void setPadSolo (int pad, bool shouldBeSolo);
    bool isPadMuted (int pad) const;
    bool isPadSolo (int pad) const;

    /** 드럼 전체에 거는 이펙트. 킷 파일에 함께 저장된다. */
    hvd::FxSettings getFx() const                            { return engine.getFxSettings(); }
    void setFx (const hvd::FxSettings& settings);

    /** 고친 킷 문서를 저장한다. 샘플 구성이 바뀌었으면 reload를 true로 준다. */
    bool saveKit (bool reload);

    /** 킷 문서를 고쳤다 (소리에는 이미 반영됨). poll()이 마우스를 놓고 잠깐(kitSaveDelayMs) 더 고치지 않으면 saveKit (false)로
        저장한다. 슬라이더를 끌거나 배치를 휠로 바꾸는 동안 큰 킷 파일을 거듭 쓰지 않으려는 것이다.
        다른 화면으로 넘어가도 저장은 밀리지 않고, 끝낼 때 남은 것도 저장한다. */
    void markKitEdited() noexcept                            { kitEdited = true; kitEditedMs = juce::Time::getMillisecondCounter(); }

    /** 패드를 한 번 친다. source는 연주 로그에 남길 출처다 (연주 화면에서 마우스로 친 것은 mouse). */
    void previewPad (int pad, float velocity, hvd::HitSource source = hvd::HitSource::screen, bool followPedals = true);
    void allSoundOff();

    /** 패드들의 소리를 멈춘다 (연주 화면에서 오른쪽 단추로 심벌을 잡는 것). */
    void chokePads (const std::vector<std::uint16_t>& pads);

    //==============================================================================
    // 연주 화면의 마우스. 클릭은 입력 스레드가 Raw Input으로 받아 키처럼 바로 친다 (화면 스레드가 바빠도 밀리지 않는다).
    // 화면은 지금 보이는 자리들을 setMouseTargets()로 넘기고, 화면 스레드로 오는 클릭은 그 자리에서는 무시한다.

    /** 지금 보이는 자리들. 연주 화면이 가려지거나 배치를 고치는 동안에는 nullptr을 준다. */
    void setMouseTargets (std::shared_ptr<const hvd::MouseTargets> targets);

    /** 화면 스레드가 지금 처리하는 클릭을 입력 스레드가 맡았는지. true이면 화면 쪽은 그 클릭으로 치지 않고 기록과 맞춰 본다.
        입력 스레드는 창이 맨 앞에 있는 동안만 마우스를 받으므로, 창을 앞으로 가져온 클릭은 맡지 않는다. */
    bool isMouseTakenByInput() const;

    /** 입력 스레드가 친 클릭 하나 (시각은 juce::Time::getMillisecondCounterHiRes()). 화면 쪽은 자기가 받은 클릭과 맞춰 보고,
        입력 스레드가 놓친 클릭은 대신 친다. */
    using RawClick = hvd::RawClick;

    bool popRawClick (RawClick& click) noexcept              { return rawClicks.pop (click); }

    /** 화면 쪽이 받은 클릭과 입력 스레드가 친 자리가 거듭 어긋날 때 부른다. 이 뒤로는 화면 쪽이 클릭을 받는다.
        layout은 그때의 화면 배치(모니터들과 창의 배율)를 나타내는 값이다. 0이 아니면 배치가 바뀔 때 다시 맡긴다. */
    void giveUpMouseTakeover (std::int64_t layout = 0);

    /** 맡기기를 그만둔 뒤 화면 배치가 바뀌었으면(모니터를 바꾸거나 창을 다른 배율의 모니터로 옮김) 다시 맡긴다. */
    void retryMouseTakeover (std::int64_t layout);
    bool hasGivenUpMouseTakeover() const noexcept            { return ! mouseTakeover.load (std::memory_order_relaxed); }

    /** 페달을 따르지 않는 자리(하이햇 닫힘 고정)로 이 패드를 쳤으면 그 자리 번호를 돌려주고 지운다. 아니면 -1. */
    int takeMouseSpot (int pad);
    void noteMouseSpot (int pad, int spot);

    //==============================================================================
    // 백업: 킷 파일과 키 배열 파일이 바뀔 때마다(프로그램이 저장했든 밖에서 고쳤든) 바뀌기 전의 내용을 남긴다.
    const FileBackups& getBackups() const noexcept           { return backups; }

    /** 백업 하나로 지금 킷(또는 키 배열) 파일을 되돌린다. 되돌리기 전의 상태도 백업으로 남는다. 실패하면 이유를 돌려준다. */
    juce::String restoreKitBackup (const juce::File& backup);
    juce::String restoreKeymapBackup (const juce::File& backup);

    /** 한 번에 많이 바꾸는 동작(기본 배치로, 이펙트 초기화, 패드 삭제, 샘플 교체, 키 동작 삭제) 바로 앞에 부른다.
        미뤄 둔 편집을 먼저 저장하고, 지금 파일을 20초 규칙과 상관없이 백업으로 남긴다. */
    void keepKitBackup();
    void keepKeymapBackup();

    /** 화면 안 되돌리기 · 다시: 지금 킷(키 배열) 파일의 내용을 text로 바꾸고 다시 읽는다. 바뀌기 전 내용은 보통 규칙대로 백업에 남는다.
        고치고 아직 저장하지 않은 것은 먼저 저장해 두어야 한다 (flushKitEdit, flushKeymapEdit). 실패하면 이유를 돌려준다. */
    juce::String replaceKitText (const juce::String& text);
    juce::String replaceKeymapText (const juce::String& text);

    /** 고치고 아직 파일에 적지 않은 것(마우스를 놓기 전 등)을 바로 저장한다. 고친 것이 없으면 아무것도 하지 않는다. */
    void flushKitEdit();
    void flushKeymapEdit();

    //==============================================================================
    // 키 배열
    juce::File getKeymapsFolder() const                      { return dataRoot.getChildFile ("keymaps"); }
    juce::File getKeymapFile() const                         { return keymapFile; }
    juce::StringArray getKeymapNames() const;
    juce::String getKeymapName() const                       { return keymapFile.getFileNameWithoutExtension(); }

    /** 다른 키 배열로 바꾼다. 읽지 못하면 지금 것을 그대로 두고 이유를 돌려준다. */
    juce::String selectKeymap (const juce::String& name);
    juce::String duplicateKeymap (const juce::String& newName);

    /** 고친 키 배열 문서를 저장하고 바로 적용한다. */
    bool saveKeymap();
    void reloadKeymap();

    /** 키 배열 문서를 고쳤다. poll()이 마우스를 놓은 뒤에 saveKeymap()으로 저장하고 적용한다. */
    void markKeymapEdited() noexcept                         { keymapEdited = true; }

    //==============================================================================
    // 키 입력
    /** 키 하나가 눌리거나 떼어졌을 때. 입력 스레드가 부른다. */
    void handleKey (hvd::KeyCode key, bool down);

    /** 연주 화면 창 위에서 마우스 단추를 눌렀을 때. 입력 스레드가 부른다. x, y는 모니터의 실제 화소다. */
    void handleMouse (hvd::RawKeyboard::MouseButton button, int x, int y);

    bool isKeyHeld (hvd::KeyCode key) const noexcept;
    int getHeldKeyCount() const noexcept                     { return heldCount.load (std::memory_order_relaxed); }
    int getMaxHeldKeyCount() const noexcept                  { return maxHeldCount.load (std::memory_order_relaxed); }
    void resetMaxHeldKeyCount() noexcept                     { maxHeldCount.store (0, std::memory_order_relaxed); }
    hvd::KeyCode getLastKey() const noexcept                 { return lastKey.load (std::memory_order_relaxed); }
    std::uint32_t getKeyPressCount() const noexcept          { return keyPressCount.load (std::memory_order_relaxed); }

    /** 글자를 입력하는 동안에는 키를 눌러도 연주하지 않게 한다. */
    void setPlayingSuspended (bool shouldSuspend) noexcept   { playingSuspended.store (shouldSuspend, std::memory_order_relaxed); }

    /** 켜 두면 Ctrl을 누른 채 친 키는 연주하지 않는다 (악보를 고치는 동안의 Ctrl+Z 등. Z가 킥이어도 울리지 않게). */
    void setControlShortcuts (bool shouldUse) noexcept       { controlShortcuts.store (shouldUse, std::memory_order_relaxed); }

    /** 지금 키 배열이 Ctrl(왼쪽·오른쪽)을 연주 키로 쓰는지 (멈춤 등). 그러면 Ctrl+Z는 단축키가 아니라 연주다. */
    bool playsControlKeys() const;

    /** 다음에 누르는 키 하나를 연주하지 않고 callback으로 넘긴다 (키 지정용). */
    void armKeyCapture (std::function<void (hvd::KeyCode)> callback);
    void cancelKeyCapture();
    bool isKeyCaptureArmed() const noexcept                  { return captureArmed.load (std::memory_order_relaxed); }

    //==============================================================================
    // 페달 (풋스위치). 키보드로 인식되는 장치 하나를 골라, 그 스위치들을 키보드의 키와 따로 다룬다.
    // 스위치는 키 배열에서 Pedal1, Pedal2… 라는 키로 지정한다.
    struct PedalSetup
    {
        juce::String device;                // 장치의 제조사·제품 번호. 비어 있으면 등록된 페달이 없다
        std::vector<hvd::KeyCode> keys;     // 스위치가 보내는 키. 차례로 Pedal1, Pedal2…
    };

    const PedalSetup& getPedal() const noexcept              { return pedal; }
    void setPedal (const PedalSetup& newPedal);
    bool isPedalConnected() const;

    /** 지금 페달 상태에서 이 패드를 치면 실제로 울리는 패드 (페달을 뗀 하이햇 닫힘 → 반열림 등). */
    int padAfterPedals (int pad) const
    {
        return pad >= 0 ? static_cast<int> (performer.swappedForScreen (static_cast<std::uint16_t> (pad))) : pad;
    }

    /** 검사용: 풋스위치가 꽂혀 있는 것으로 친다 (화면을 찍을 때 페달 모드를 보이려고). */
    void pretendFootswitchConnected()                       { performer.setFootswitchConnected (true); }

    /** 페달 등록을 시작한다. 끝낼 때까지 누르는 키는 연주하지 않는다.
        처음 누른 키의 장치가 페달이 되고, 그 장치의 스위치를 밟은 순서대로 Pedal1, Pedal2…로 삼는다. */
    void beginPedalLearning()                                { keyboard.beginPedalLearning(); }
    bool isPedalLearning() const noexcept                    { return keyboard.isPedalLearning(); }

    /** 등록하는 동안 지금까지 밟은 것. Esc를 눌렀으면 cancelled가 true가 된다. */
    PedalSetup getPedalLearning (bool& cancelled) const;

    /** 등록을 마친다. keep이 true이고 밟은 스위치가 있으면 그것을 페달로 삼고 true를 돌려준다. */
    bool endPedalLearning (bool keep);

    /** 장치가 누름과 뗌을 알려 오는 간격을 최근 입력에서 어림한다. ofPedal이 false이면 키보드의 것. */
    hvd::ReportInterval getReportInterval (bool ofPedal) const;

    //==============================================================================
    // 전체 음량 (드럼과 메트로놈에 곱하는 배율. 0 ~ AudioHost::maxMasterGain)
    /** 소리에는 바로 반영하고, settings.json에는 마우스를 놓은 뒤에 적는다 (markSettingEdited). */
    void setMasterGain (float gain);
    float getMasterGain() const noexcept                     { return audio.getMasterGain(); }

    /** 마지막 poll() 사이에 내보낸 소리의 최대 크기(0 ~ 1). 레벨 미터와 상태 표시가 함께 쓴다. */
    float getOutputPeak() const noexcept                     { return outputPeak; }

    //==============================================================================
    // 반주
    /** 음악 파일을 읽어 반주로 쓴다. 통째로 메모리에 올리므로 몇 초 걸릴 수 있다. 실패하면 이유를 돌려준다.
        드럼을 빼고 틀기로 해 두었으면(setDrumless) 그 곡의 드럼 뺀 반주를 열고, 아직 없으면 원곡을 열어 두고 만들기 시작한다. */
    juce::String loadTrack (const juce::File& file);
    void unloadTrack();
    juce::File getTrackFile() const                          { return trackFile; }

    /** 지금 반주의 원곡 파일. 드럼 뺀 반주를 틀고 있어도 그 곡이다. 곡이 없으면 빈 File. */
    juce::File getSongFile() const                           { return backings.getOriginalFile (trackFile); }

    /** 지금 틀고 있는 파일의 파형 (진행 막대의 바탕). 곡을 열거나 원곡과 드럼 뺀 반주를 바꿀 때 새로 만든다. 곡이 없으면 nullptr. */
    const std::shared_ptr<const hvd::TrackWaveform>& getTrackWaveform() const noexcept    { return trackWaveform; }

    //==============================================================================
    // 드럼 빼기: 원곡 대신 그 곡의 드럼 뺀 반주(BackingLibrary)를 튼다. 고른 것은 설정("drumless")에 남아 다음에 여는 곡에도 쓴다.
    /** 켜면 지금 곡을 드럼 뺀 반주로, 끄면 원곡으로 바꾼다 (자리, 재생, 구간, 속도는 그대로).
        켰는데 반주가 아직 없으면 만들기 시작하고, 다 되면 poll()이 바꿔 튼다. */
    void setDrumless (bool shouldBeDrumless);
    bool wantsDrumless() const noexcept                      { return drumless; }

    /** 지금 틀고 있는 것이 드럼 뺀 반주인지. */
    bool isTrackDrumless() const                             { return trackFile != juce::File() && getSongFile() != trackFile; }

    /** 드럼 빼기가 되지 않은 까닭 (분리 도구가 없다, 분리에 실패했다, 원곡을 못 읽는다). 없으면 빈 글. */
    juce::String getDrumlessProblem() const                  { return drumlessProblem; }

    /** 반주 음량 (0 ~ 1.5). 소리에는 바로 반영하고, settings.json에는 마우스를 놓은 뒤에 적는다. */
    void setTrackGain (float gain);

    //==============================================================================
    // 악보: 악보 파일들과 지금 고른 악보(ScoreStore), 자동연주(ScorePlayer).
    // 고르기·더하기·고치기는 아래 함수로 한다 (자동연주를 그만두고, 고른 악보를 설정에 적고, 화면에 알린다).
    const ScoreStore& getScores() const noexcept             { return scores; }
    ScorePlayer& getScorePlayer() noexcept                   { return scorePlayer; }

    juce::String selectScore (const juce::String& name);                          // 빈 이름이면 고른 것을 푼다
    juce::String addScore (hvd::Score score, const juce::String& wantedName);     // 새 악보를 저장하고 고른다
    juce::String duplicateScore (const juce::String& newName);
    juce::String removeScore();                                                   // 지금 악보를 지운다 (백업은 남는다)
    juce::String restoreScoreBackup (const juce::File& backup);
    juce::String changeScore (const std::function<void (hvd::Score&)>& edit);     // 지금 악보를 고쳐 저장한다 (자동연주는 고친 악보로 이어 간다)
    juce::String undoScore();                                                     // 고치기 전으로
    juce::String redoScore();
    juce::String newScore (const juce::String& name);                             // 곡 없는 빈 악보: 프로그램 템포, 여덟 마디

    /** 지금 반주가 지금 악보에 이어진 곡인지 (원곡이든 그 곡의 드럼 뺀 반주든). */
    bool isTrackOfScore() const;

    /** 악보의 재생선(틱): 자동연주가 곡 없이 치는 중이면 그 자리, 지금 반주가 악보의 곡이면 들리는 곡의 자리. 둘 다 아니면 음수. */
    double getScoreTick() const;

    /** 자동연주: 지금 악보를 fromTick부터 드럼이 대신 친다. 곡이 이어진 악보는 그 곡을 (열려 있지 않으면 열어) 그 자리
        조금 앞에서 함께 틀고, 곡이 없거나 곡 파일을 찾지 못한 악보는 드럼만 친다. 곡이 멈추거나 끝나면, 다른 곡을 열거나
        다른 악보를 고르면 그만둔다. 그냥 곡을 틀었을 때(반주 줄의 [재생])는 치지 않고 재생선만 간다. 실패하면 이유.
        countInTicks가 0보다 크면 그만큼 앞에서 시작하고(카운트인), fromTick에 닿을 때까지의 박은 메트로놈이 꺼져 있어도 울린다.
        곡의 처음보다 앞이면 그만큼 무음이 먼저 나온다. */
    juce::String playScore (double fromTick, double countInTicks = 0.0);
    void stopScore();
    bool isScoreAutoplaying() const noexcept                 { return scoreArmed; }

    /** 카운트인 중인지: 받아 적기가 한 마디 앞에서 시작해 시작할 자리에 닿기 전이다. */
    bool isCountingIn() const noexcept                       { return countingIn; }

    /** 악보의 마디들을 되풀이해 듣는다 (자동연주, 받아 적기, 곡만 틀 때도). numBars가 0이면 끈다.
        곡이 이어진 악보는 반주의 구간 반복을 그 마디들로 정한다 (반주 화면의 구간 반복과 같은 것이다. 그 곡이 열려 있어야 한다).
        곡 없는 악보는 자동연주가 그 마디들을 돈다. */
    void setScoreLoop (int firstBar, int numBars);

    /** 되풀이하는 마디들 (0부터, 끝 마디 포함). 되풀이하지 않으면 false. 반주 화면에서 정한 구간도 그것이 걸친 마디들로 나온다. */
    bool getScoreLoop (int& firstBar, int& lastBar) const;

    /** 지금 악보를 MIDI 파일로 내보낸다. 못 하면 이유를 돌려준다. note에는 알릴 것(MIDI 번호를 몰라 뺀 음표)이 담긴다. */
    juce::String exportScoreAsMidi (const juce::File& file, juce::String* note = nullptr);

    /** 드럼 MIDI 파일을 새 악보로 들여와 고른다 (곡 없는 악보). 못 하면 이유를 돌려준다. note에는 알릴 것(모르는 음)이 담긴다. */
    juce::String importScoreFromMidi (const juce::File& file, juce::String* note = nullptr);

    /** 지금 악보를 종이 악보(A4 세로)로 내보낸다: PDF 파일 하나, 또는 쪽마다 PNG 한 장 (여러 쪽이면 "<이름>-1.png" …).
        한 줄의 마디 수와 음표 색은 악보 화면에서 고른 대로다 (설정의 "scoreBarsPerRow", "scoreColours").
        못 하면 이유를 돌려준다. made에는 쪽 수와 쓴 파일들이 담긴다 (ScoreSheet.h). */
    juce::String exportScoreAsPdf (const juce::File& file, scoresheet::Result* made = nullptr);
    juce::String exportScoreAsImages (const juce::File& file, scoresheet::Result* made = nullptr);

    /** 자동연주가 대신 칠 악기 (hvd::ScoreVoice의 비트들, 설정의 "autoplayVoices"). 기본은 전부.
        킥만 고르면 킥은 드럼이 치고 나머지는 직접 친다. 받아 적는 동안의 자동연주도 따른다. 악보 영상은 늘 전부 친다. */
    hvd::ScoreVoices getAutoplayVoices() const noexcept      { return scorePlayer.getVoices(); }
    void setAutoplayVoices (hvd::ScoreVoices voices);

    /** 고른 악보의 음표 하나(Score::notes의 번호)를 들려준다: 그 음표가 내는 타격 그대로 (꾸밈음, 더블·롤, 악센트, 크레센도).
        악보를 찍거나 표시를 바꿨을 때 쓴다. 킷에 그 패드가 없으면 그 악기를 대신 치는 패드로 친다. */
    void auditionScoreNote (int note);

    /** 받아 적기: 친 것이 악보가 된다. 무엇을 하게 되는지는 그때의 곡과 악보로 정해진다 (getScoreRecordingTarget).

        - overdub: 고른 악보에 더한다. 악보의 곡이 열려 있을 때(곡과 함께), 곡 없는 악보에 음표가 있을 때(드럼만).
          fromTick부터 자동연주와 함께 틀고(이미 적힌 음표는 드럼이 쳐 준다), 사람이 친 것을 1초쯤마다 칸에 놓아 악보에 얹는다.
          구간을 돌리면 바퀴마다 쌓인다. 받아 적은 것 전체가 되돌리기 한 번이다. 곡이 멈추거나 끝나면 저절로 마친다.
        - newForSong: 열려 있는 곡의 새 악보를 만든다 (그 곡의 악보를 고르지 않았을 때, 곡 없는 빈 악보를 골라 둔 때도).
          곡을 지금 자리에서 틀고, 마칠 때 친 것에서 템포와 첫 박을 찾는다 (연주 가져오기와 같은 길). 곡이 멈추면 마친다.
        - freehand: 곡 없는 빈 악보에 적는다 (열린 곡이 없을 때). 아무것도 틀지 않는다. 마칠 때 친 것에서 템포와 첫 박을
          찾아 그 악보를 채운다. 박자를 찾지 못하면 프로그램 템포로, 처음 친 것을 첫 박에 놓는다.
          메트로놈이 켜져 있으면 그 박이 곧 악보의 박이다: 악보의 템포를 프로그램 템포로 맞추고 overdub으로 받아 적는다
          (친 것이 바로 칸에 놓인다).

        카운트인(설정의 "countIn", 기본 켬): overdub은 한 마디 앞에서 시작해 박을 세어 준다. 그 마디에서 친 것은 적지 않는다.
        덮어쓰기(설정의 "recordReplace", 기본 끔): 친 악기마다, 처음 친 칸부터 마지막으로 친 칸까지에 있던 그 악기의 음표를 지운다.
        곡 없는 악보에 더할 때는 악보의 끝에서 멈추지 않고 이어 적는다 (구간을 돌릴 때는 그 구간만).

        시작하지 못하면 이유를 돌려준다. */
    enum class ScoreRecording { none, overdub, newForSong, freehand };
    ScoreRecording getScoreRecordingTarget() const;
    juce::String startScoreRecording (double fromTick);

    /** 받아 적기를 마친다: 남은 것을 악보에 넣고 곡을 멈춘다. 악보를 만들지 못했으면 이유를 돌려준다. */
    juce::String stopScoreRecording();
    bool isScoreRecording() const noexcept                   { return recordingKind != ScoreRecording::none; }
    ScoreRecording getScoreRecordingKind() const noexcept    { return recordingKind; }
    int getNumRecordedHits() const noexcept                  { return numRecorded; }

    /** 악보에 더하며 받아 적는 동안 (overdub): 받아 적기를 시작한 자리(틱, 카운트인이 끝나는 곳). 아니면 없다.
        곡 없는 빈 악보에 메트로놈을 켜고 받아 적으면 누른 자리가 아니라 처음(0)이다. */
    std::optional<double> getScoreRecordingStartTick() const;

    /** 받아 적기가 저절로 끝나며(곡이 끝남) 악보를 만들지 못한 이유. 읽으면 지워진다. */
    juce::String takeRecordingMessage()                      { return std::exchange (recordingMessage, {}); }

    /** 재생선을 마디 단위로 옮긴다 (좌우 방향키): direction이 양수면 다음 마디의 처음으로, 음수면 앞으로.
        앞으로 갈 때 마디의 처음에서 반 박 넘게 지나 있으면 그 마디의 처음으로 간다 (한 번 더 누르면 앞 마디).
        지금 반주가 악보의 곡이거나 자동연주가 드럼만 치는 중일 때만 옮긴다. 옮겨 간 마디(0부터)를 돌려주고, 아니면 -1. */
    int stepScoreBar (int direction);

    /** 재생선을 구간 단위로 옮긴다 (PageUp / PageDown): 구간 이름표가 달린 마디로, 이름표가 없으면 네 마디씩 (hvd::sectionBarFrom).
        stepScoreBar처럼 자동연주 중이면 거기서부터 이어 치고, 옮겨 간 마디를 돌려준다 (악보의 곡이 열려 있지 않으면 -1). */
    int stepScoreSection (int direction);

    //==============================================================================
    // 녹음 (WAV)
    juce::String startRecording (bool includeTrack);
    void stopRecording();
    juce::File getRecordingsFolder() const                   { return dataRoot.getChildFile ("recordings"); }

    //==============================================================================
    // 영상 만들기: 연주 로그의 한 구간을 드럼 그림과 소리로 다시 만들어 MP4로 저장한다 (VideoExport.h).
    // 녹음 폴더에 "곡 이름 날짜-시각.mp4"로 저장한다. 시작하지 못하면 이유를 돌려준다.
    // output을 주면 그 파일로 저장한다.
    juce::String startVideo (const juce::File& logFile, double startSeconds, double endSeconds, const juce::String& title,
                             const juce::File& output = {});
    void cancelVideo();

    /** 지금 악보를 영상으로 만든다: 드럼이 악보대로 치고(곡이 이어진 악보는 곡과 함께), 그림 위쪽에 악보가 재생선과 함께 지나간다.
        firstBar부터 numBars마디 (numBars가 0이면 끝까지). 앞에 1.5초, 뒤에 심벌이 사라질 만큼을 둔다.
        드럼을 빼고 틀기로 해 두었고 그 곡의 드럼 뺀 반주가 있으면 그 반주를 깐다. 실패하면 이유를 돌려준다. */
    juce::String startScoreVideo (int firstBar = 0, int numBars = 0, const juce::File& output = {});

    /** 마지막 악보 영상이 음표를 적어 둔 임시 파일의 자리. 영상이 끝나면(그만둬도) 지워져 있다 (검사용). */
    juce::File getScoreVideoLog() const                      { return lastScoreVideoLog; }
    bool isMakingVideo() const noexcept                      { return videoExport.isRunning(); }
    float getVideoProgress() const noexcept                  { return videoExport.getProgress(); }
    juce::File getVideoFile() const                          { return videoExport.getOutput(); }

    /** 마지막으로 만든 영상의 결과: "저장: 파일 이름" 또는 실패한 이유. 만드는 중이거나 만든 적이 없으면 빈 글. */
    juce::String getVideoMessage() const                     { return videoMessage; }
    bool didVideoFail() const                                { return videoExport.getError().isNotEmpty(); }
    juce::String getVideoReport() const                      { return videoExport.getReport(); }    // 검사용 (영문)

    /** 녹화: 누른 때부터 멈춘 때까지 친 것을 영상으로 만든다 (곡 없이 칠 때는 이쪽). 못 하면 이유를 돌려준다. */
    juce::String beginVideoMark();
    juce::String endVideoMark();
    bool isVideoMarking() const noexcept                     { return videoMarkStart >= 0.0; }
    double getVideoMarkSeconds() const noexcept              { return isVideoMarking() ? sessionLog.nowSeconds() - videoMarkStart : 0.0; }

    //==============================================================================
    // 연주 기록과 다시 재생 (TakeRecorder)
    void startTake();
    void stopTake();
    bool isTakeRecording() const noexcept                    { return takes.isRecording(); }
    bool hasTake() const noexcept                            { return takes.hasTake(); }
    int getTakeHitCount() const noexcept                     { return takes.getHitCount(); }
    double getTakeLength() const noexcept                    { return takes.getLength(); }

    void playTake();
    void stopTakePlayback();
    bool isTakePlaying() const noexcept                      { return takes.isPlaying(); }
    double getTakePlaybackSeconds() const noexcept           { return takes.getPlaybackSeconds(); }

    juce::String exportTakeAsMidi (const juce::File& file) const;
    /** 돌려주는 글은 오류나 덧붙이는 말(건너뛴 노트). 불러왔는지는 imported에. */
    juce::String importTakeFromMidi (const juce::File& file, bool* imported = nullptr);

    //==============================================================================
    // 타이밍: 메트로놈이 켜져 있을 때 타격이 16분음표 격자에서 얼마나 벗어났는지
    /** 엔진이 낸 타격마다 불린다 (화면 스레드, poll() 안에서). */
    std::function<void (const hvd::HitEvent&)> onHit;

    const hvd::MetronomeTiming& getTiming() const noexcept   { return timing; }
    void resetTiming()                                       { timing.reset(); }

    //==============================================================================
    // 연주 로그: 켜져 있는 동안 친 것(타격, 키)과 그때의 상황(곡의 위치, 템포, 킷 등)을 파일에 적어 둔다.
    // 파일은 처음으로 무언가를 쳤을 때 만든다. 설정의 "playLog"를 false로 두면 남기지 않는다.
    // 무엇을 언제 적는지는 SessionLog가 정한다.
    bool isPlayLogActive() const noexcept                    { return sessionLog.isActive(); }
    juce::File getPlayLogFolder() const                      { return playLogFolder; }
    juce::File getPlayLogFile() const                        { return sessionLog.getFile(); }

    /** 아직 디스크에 넘기지 않은 로그를 넘긴다. */
    void flushPlayLog()                                      { sessionLog.flush(); }

    //==============================================================================
    // 프로그램 설정 (화면 쪽이 기억해 둘 값). 파일은 AppSettings가 맡는다.
    juce::var getSetting (const juce::Identifier& name, const juce::var& fallback) const    { return appSettings.get (name, fallback); }
    void setSetting (const juce::Identifier& name, const juce::var& value)                  { appSettings.set (name, value); }

    /** 프로그램 설정 파일(settings.json). 화면 테마처럼 세션을 만들기 전에 읽어야 하는 값에도 쓴다. */
    static juce::File getSettingsFile()                                                     { return AppSettings::getFile(); }

    /** 설정 값을 바로 바꾸고, settings.json에는 poll()이 마우스를 놓은 뒤에 적는다 (슬라이더로 고르는 값). */
    void markSettingEdited (const juce::Identifier& name, const juce::var& value)           { appSettings.setLater (name, value); }

private:
    void handleIncomingMidiMessage (juce::MidiInput* source, const juce::MidiMessage& message) override;

    void savePendingEdits();
    void updateMessages();

    /** file을 읽어 반주로 건다. keepPlace이면 자리, 재생, 구간을 그대로 둔다 (같은 곡의 원곡과 드럼 뺀 반주를 바꿀 때). */
    juce::String setTrackFrom (const juce::File& file, bool keepPlace);
    void startMakingBacking (const juce::File& song);
    void useScoreOfSong();       // 연 곡에 이어진 악보가 있으면 고른다
    void applyScoreTempo();      // 지금 반주가 악보의 곡이면(곡이 없는 악보도) 프로그램 템포를 악보의 템포로
    void endScoreAutoplay();     // 자동연주를 그만둔다 (반주는 건드리지 않는다)
    double getStepTick (const hvd::Score& score) const;           // 방향키가 셀 자리: 지금 자리, 방금 옮겼으면 옮긴 자리
    void moveScoreTo (const hvd::Score& score, double tick);      // 방향키로 옮긴다
    void applyFreeLoop();        // 곡 없는 악보의 되풀이 구간을 자동연주기에 알린다
    void noteRecordedHit (const hvd::HitEvent& event);    // 받아 적는 중에 사람이 친 것
    void commitRecording (bool everything);               // 받아 적은 것을 악보에 얹는다 (everything이 아니면 방금 친 것은 다음에)
    juce::String fillScoreFromRecording (const std::vector<hvd::PlayedHit>& hits);    // 곡 없는 빈 악보를 친 것으로 채운다
    void scoreChanged();         // 악보를 고르거나 고친 뒤: 고른 악보를 설정에 적고 템포를 맞추고 알린다
    void backingMade (const juce::File& song, const juce::String& error);

    void applyKeymap();
    void applyPedal();
    void updatePedalConnection();
    void pushPadParams (int pad);
    void pushAllPadParams();
    void applyFxFromDocument();
    void releaseRetired();
    void drainHitEvents();
    void rebuildMidiTable();
    void useLoadedKit (KitLoadResult result);    // 읽어 둔 킷으로 바꾼다 (reloadKit의 뒷부분)
    void postKitToEngine();                      // shownKit을 엔진에 넘긴다. 큐가 차 있으면 다음 poll에 다시 보낸다
    void useKeymapSpec (const hvd::MappingSpec& spec);    // 키 배열을 지금 킷에 맞춰 풀어 쓴다
    void rememberFileTimes();

    /** 파일의 지금 내용을 기억한다. 전에 기억한 것과 달라졌으면 전의 내용을 백업으로 남긴다. */
    struct Remembered
    {
        juce::File file;
        juce::String text;
    };

    void noteContent (const juce::File& file, Remembered& remembered, bool evenIfRecent = false);
    void keepBackupNow (const juce::File& file, Remembered& remembered);
    juce::String restoreBackup (const juce::File& backup, const juce::File& target, Remembered& remembered);

    juce::File dataRoot;
    juce::File kitFolder;
    juce::File keymapFile;
    bool remember = true;

    hvd::Engine engine;
    hvd::TrackPlayer track;
    AudioHost audio { engine, track };
    hvd::Performer performer { engine };
    hvd::RawKeyboard keyboard;
    bool keyboardRegistered = false;

    // 엔진에 넘긴 킷들. 엔진이 내려놓았다고 알려 올 때까지 지우지 않는다.
    std::vector<std::unique_ptr<const hvd::Kit>> ownedKits;
    const hvd::Kit* shownKit = nullptr;
    std::uint32_t lastKitSerial = 0;      // 마지막으로 붙인 킷 번호 (Kit::serial)
    bool kitNotPosted = false;            // shownKit을 엔진에 아직 넘기지 못했다 (큐가 찼다)
    KitStats kitStats;
    KitDocument kitDocument;
    std::vector<bool> muted, solo;

    std::shared_ptr<const hvd::Mapping> shownMapping;
    KeymapDocument keymapDocument;
    std::uint32_t documentsSerial = 0;    // getDocumentsSerial()
    std::uint32_t kitListSerial = 0;      // getKitListSerial()
    float loadedTempo = 0.0f;    // 키 배열 파일에서 마지막으로 읽은 템포
    std::optional<hvd::MappingSpec> keymapSpec;    // 마지막으로 읽은 키 배열. 파일을 못 읽는 동안 킷이 바뀌면 이것을 새 킷에 붙인다

    juce::Time kitFileTime, keymapFileTime;
    juce::StringArray kitMessages, keymapMessages, recordingMessages, backingMessages, messages;
    int pollCount = 0;
    juce::uint32 lastHitMs = 0;
    Updater updater;

    // 마우스를 놓은 뒤에 저장할 것 (화면 스레드)
    static constexpr juce::uint32 kitSaveDelayMs = 300;
    bool kitEdited = false, keymapEdited = false;
    juce::uint32 kitEditedMs = 0;    // 킷을 마지막으로 고친 때 (juce::Time::getMillisecondCounter)

    // 키 입력 (입력 스레드와 주고받는 값은 atomic)
    std::array<std::atomic<bool>, hvd::numKeyCodes> held {};
    std::atomic<int> heldCount { 0 };
    std::atomic<int> maxHeldCount { 0 };
    std::atomic<std::uint32_t> keyPressCount { 0 };
    std::atomic<hvd::KeyCode> lastKey { hvd::invalidKey };
    std::atomic<bool> playingSuspended { false };
    std::atomic<bool> controlShortcuts { false };
    std::atomic<bool> captureArmed { false };
    std::atomic<int> capturedKey { -1 };
    std::function<void (hvd::KeyCode)> captureCallback;
    std::array<bool, hvd::numKeyCodes> forwarded {};    // 누름을 연주 로직에 넘긴 키. handleKey()를 부르는 스레드에서만 쓴다

    // 마우스 (화면 스레드가 자리를 넘기고 입력 스레드가 읽는다)
    std::atomic<std::shared_ptr<const hvd::MouseTargets>> mouseTargets;
    std::array<std::atomic<int>, hvd::Engine::maxPads> mouseSpots {};    // 패드마다 마지막으로 친 고정 자리의 번호 + 1. 0이면 없음
    hvd::SpscQueue<RawClick, 64> rawClicks;          // 입력 스레드 → 화면 스레드
    std::atomic<bool> mouseTakeover { true };        // false면 입력 스레드는 클릭을 치지 않는다
    std::int64_t mouseGiveUpLayout = 0;              // 맡기기를 그만둔 때의 화면 배치 (화면 스레드)
    PedalSetup pedal;
    std::uint32_t seenDeviceChanges = 0;    // 페달 연결을 마지막으로 확인했을 때의 장치 변경 횟수

    // MIDI 입력: 노트 번호 → 패드 번호 (-1이면 없음). 표를 만든 킷의 번호를 함께 보낸다 (다시 만드는 동안은 맞지 않는 번호)
    std::array<std::atomic<int>, 128> midiPads {};
    std::atomic<std::uint32_t> midiKitSerial { 0 };

    // 반주
    std::vector<std::unique_ptr<const hvd::TrackData>> ownedTracks;
    juce::File trackFile;
    std::shared_ptr<const hvd::TrackWaveform> trackWaveform;    // trackFile의 파형
    bool drumless = false;           // 드럼 뺀 반주로 틀기로 했는지 (설정의 "drumless")
    juce::String drumlessProblem;    // 지금 곡의 드럼 빼기가 되지 않은 까닭

    TakeRecorder takes { engine, track };
    VideoExport videoExport;
    juce::String videoMessage;
    juce::File scoreVideoLog;        // 악보 영상을 만드는 동안 쓰는 임시 로그 (악보의 음표를 타격으로 적은 것)
    juce::File lastScoreVideoLog;    // 마지막 악보 영상이 쓴 임시 로그의 자리 (검사용)

    VideoExport::Request makeVideoRequest (const juce::String& title, const juce::File& output);
    juce::String launchVideo (const VideoExport::Request& request);
    double videoMarkStart = -1.0;    // 녹화를 누른 때의 로그 시각. 녹화 중이 아니면 음수
    hvd::MetronomeTiming timing;
    float outputPeak = 0.0f;
    AppSettings appSettings;

    // 백업
    FileBackups backups;
    Remembered rememberedKit, rememberedKeymap;

    // 연주 로그
    SessionLog sessionLog { *this, engine, track, audio };
    juce::File playLogFolder;
    juce::File startupLogFile;    // 켜지는 시간 기록. 평소처럼 켜고 연주 로그를 남길 때만

    // 드럼 뺀 반주
    BackingLibrary backings;

    // 반주 구간을 돌며 속도 올리기
    LoopTrainer loopTrainer;    // backings 다음에 만든다 (생성자)

    // 악보
    ScoreStore scores;          // backups 다음에 만든다 (생성자)
    ScorePlayer scorePlayer;
    bool scoreArmed = false;            // 자동연주 중이다 (playScore부터 곡이 멈추거나 끝까지 칠 때까지)
    bool scoreFree = false;             // 그 자동연주가 곡 없이 드럼만 치는 것인지

    // 방향키로 마지막에 옮긴 자리. 곡의 위치가 거기에 닿을 때까지 다음 마디를 여기서 센다 (getStepTick)
    double steppedTick = -1.0;
    juce::uint32 steppedMs = 0;
    std::uint32_t steppedRequest = 0, steppedScore = 0;
    bool countingIn = false;            // 카운트인 중이다 (playScore에 countInTicks를 준 뒤 fromTick에 닿을 때까지)
    double countInEndSeconds = 0.0;     // 카운트인이 끝나는 악보의 시각 (fromTick의 자리)
    bool scoreRestorePending = true;    // 지난번에 고른 악보(설정의 "score")를 첫 poll에 다시 고른다

    // 곡 없는 악보에서 되풀이하는 마디들 (곡이 이어진 악보는 반주의 구간 반복이 맡는다)
    int freeLoopFirst = 0, freeLoopBars = 0;
    juce::String freeLoopName;          // 그 구간을 정한 악보. 다른 악보를 고르면 구간은 없는 것이다

    // 받아 적기
    struct RecordedHit
    {
        hvd::PlayedHit hit;
        std::uint64_t time = 0;         // 엔진 시계
        int pass = 0;                   // 이어서 친 토막의 번호: 구간이 한 바퀴 돌거나 곡을 옮기면 달라진다
    };

    ScoreRecording recordingKind = ScoreRecording::none;
    std::vector<RecordedHit> recordedHits;
    std::size_t recordedCommitted = 0;      // 이만큼은 악보에 얹었다 (overdub)
    int numRecorded = 0;                    // 받아 적은 타격 수 (화면에 보인다)
    hvd::Score recordingBase;               // 받아 적기 전의 악보 (overdub)
    juce::String recordingName;             // 받아 적는 악보 (overdub, freehand)
    juce::File recordingSong;               // 받아 적는 곡 (newForSong)
    std::uint32_t recordingSerial = 0;      // 마지막으로 얹은 뒤의 악보 번호. 달라졌으면 다른 길로 고쳐진 것이다
    std::uint64_t recordingStartClock = 0;  // 시작한 때의 엔진 시계 (freehand)
    int recordingGroup = 0;                 // 되돌리기 한 번으로 묶는 번호
    int recordingPass = 0;                  // 지금 치는 토막의 번호
    std::uint64_t recordingPassKey = 0;     // 그 토막의 표: 반주의 요청 번호와 바퀴 수, 곡 없이 칠 때는 시작한 횟수
    double recordingCommittedAt = 0.0;      // 마지막으로 얹은 때 (ms)
    juce::String recordingMessage;

    // 다른 스레드의 킷 복제 (startKitCopy). 마무리는 poll()의 finishKitCopy.
    void finishKitCopy();
    KitCopier kitCopier;
    juce::String kitCopyName, kitCopyFolder, kitCopySource;
    std::optional<KitCopyNotice> kitCopyNotice;
    double recordingIgnoreBefore = 0.0;     // 카운트인 중에 이 시각(악보의 시각)보다 앞에서 친 것은 적지 않는다
    bool recordingTrimBars = false;         // 빈 악보에 받아 적었다: 마칠 때 마디 수를 친 데까지로 줄인다

    // isTrackOfScore()의 답. 반주 파일이나 악보가 바뀔 때만 다시 셈한다 (파일 크기를 묻는다).
    mutable juce::File trackOfScoreFile;
    mutable std::uint32_t trackOfScoreSerial = 0;
    mutable bool trackOfScore = false, trackOfScoreKnown = false;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (Session)
};
