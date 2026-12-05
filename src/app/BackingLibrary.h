#pragma once

#include <juce_events/juce_events.h>

#include <map>
#include <memory>
#include <optional>
#include <set>

#include "DrumSeparator.h"

/** 드럼 뺀 반주를 맡는다: 곡에서 드럼을 분리해 나머지를 <반주 폴더>/<id>.backing.ogg로 저장하고, 곡의 반주를 찾아 준다.
    음악 파일은 읽기만 한다. 분리는 드럼 분리 도구(tools/demucs-env, tools/separate_drums.py)가 한다.

    곡마다의 원래 경로와 크기, 알고 있는 템포는 <반주 폴더>/index.json에 둔다:
        { "<id>": { "file": 원곡 경로, "size": 바이트, "tempo": 템포, "chart": 다른 id의 반주를 쓰면 그 id } }
    리듬 게임이 쓰던 charts/index.json을 그대로 옮겨 놓아도 읽는다 (나머지 항목은 버린다).
    색인은 처음 쓸 때 읽는다. 저장할 때는 디스크의 것을 다시 읽어 이 프로세스가 바꾼 항목만 얹는다
    (또 하나 켠 프로그램이 쓴 것을 지우지 않게). 읽지 못하는 index.json은 index.broken-<시각>.json으로 남겨 두고 새로 만든다.

    따로 적지 않은 함수는 화면 스레드에서 부른다.
*/
class BackingLibrary final : public juce::ChangeBroadcaster
{
public:
    /** folderToUse가 비어 있으면 <데이터 폴더>/backings 를 쓴다. */
    explicit BackingLibrary (const juce::File& dataRoot, const juce::File& folderToUse = {});
    ~BackingLibrary() override;

    juce::File getFolder() const                      { return folder; }

    /** 곡 파일 경로로 만든 id (index.json의 키, 반주 파일 이름). 이미 만든 반주가 이 이름이라 바꾸면 안 된다. */
    static juce::String makeId (const juce::File& songFile);

    /** 곡의 드럼 뺀 반주. 없으면 빈 File.
        음악 폴더를 옮긴 곡은 색인에서 파일 이름과 크기가 같은 곡의 반주를 찾아 쓰고, 다음부터 바로 찾게 색인에 적어 둔다.
        그런 반주가 여럿이면 어느 것인지 몰라 잇지 않는다. */
    juce::File getBackingFile (const juce::File& songFile) const;

    /** 드럼 뺀 반주 파일(이름이 <id>.backing.ogg)이면 그 원곡. 아니거나 원곡을 모르면 file 그대로.
        이름만 보므로 옛 연주 로그에 적힌 charts 폴더의 경로도 알아본다. 반주 파일 이름은 16진수라 화면과 영상에는 이것의 이름을 쓴다. */
    juce::File getOriginalFile (const juce::File& file) const;

    /** 그 곡(또는 그 곡의 드럼 뺀 반주)의 알고 있는 템포: 색인에 적힌 것. 모르면 0.
        연주에서 박 격자를 찾을 때 두 배·절반을 고르는 데 쓴다 (hvd::TempoFitOptions::hintBpm). */
    float getTempoHint (const juce::File& songFile) const;

    /** file이 없고 이름이 반주 꼴이면 반주 폴더의 같은 이름 파일(있을 때). 아니면 file 그대로.
        옛 연주 로그에 적힌 반주 경로로 곡을 열 때 거친다. 폴더와 파일만 보므로 어느 스레드에서 불러도 된다.
        locateIn은 이 객체 없이 폴더만으로 찾는다 (영상을 준비하는 스레드가 쓴다). */
    juce::File locate (const juce::File& file) const  { return locateIn (folder, file); }
    static juce::File locateIn (const juce::File& backingsFolder, const juce::File& file);

    /** index.json을 읽지 못해 새로 만들게 됐으면 그 알림 문구를 한 번 돌려준다. */
    juce::String takeIndexProblem();

    //==============================================================================
    // 반주 만들기. 한 번에 한 곡을 다른 스레드에서 만든다.

    bool isSeparatorInstalled() const                 { return separator.isInstalled(); }

    /** 분리 도구가 계산에 쓰는 장치: "cuda"(그래픽 카드) 또는 "cpu". 아직 띄운 적이 없으면 비어 있다. */
    juce::String getSeparatorDevice() const           { return separator.getDevice(); }

    /** 곡의 반주를 만들기 시작한다. 이미 만들고 있으면 아무것도 하지 않는다. */
    void makeBacking (const juce::File& songFile);

    /** 만들던 것을 그만둔다. 결과는 남지 않는다. */
    void cancel();

    struct Progress
    {
        bool running = false;
        juce::File song;
        juce::String stage;
        float fraction = 0.0f;      // 지금 단계의 진행 정도 (0 ~ 1)
    };

    Progress getProgress() const;

    /** 끝난 반주 만들기의 결과를 한 번 돌려준다: 성공이면 빈 글, 실패면 이유. song은 그 곡이고, 가져갈 결과가 없으면 빈 File이다.
        끝나면(그만둔 것 포함) 변경 알림이 온다. */
    juce::String takeResult (juce::File& song);

    /** 화면 타이머가 부른다. 끝난 반주를 색인에 적고, 바뀐 색인을 저장한다. */
    void poll();

    /** 비정상으로 끝난 실행이 남긴 것 가운데 changedBefore 전에 마지막으로 바뀐 것을 지운다:
        tempFolder의 임시 폴더(hvd-backing-*, 리듬 게임 때의 hvd-chart-*)와 드럼 분리 큐 폴더(hvd-separator-*),
        backingsFolder의 쓰다 만 반주(*.part). 켜고 몇 초 뒤에 한 시간 전 기준으로 한 번 부른다
        (함께 도는 다른 프로그램의 것은 건드리지 않게). */
    static void removeLeftovers (const juce::File& tempFolder, const juce::File& backingsFolder, juce::Time changedBefore);

private:
    struct Entry
    {
        juce::String file;        // 원곡 경로
        juce::int64 size = 0;     // 원곡 파일의 크기
        double tempo = 0.0;       // 알고 있는 템포. 모르면 0
        juce::String chart;       // 다른 id의 반주를 쓰면(음악 폴더를 옮긴 곡) 그 id. 이름은 옛 index.json을 따른다
    };

    struct Result
    {
        juce::File song;
        juce::String id, error;
        juce::int64 size = 0;
        bool finished = false;    // 다 만들었거나 정말 실패했다 (그만둔 것이 아니다)
    };

    enum class IndexRead { ok, missing, busy, broken };

    class Worker;

    void startWorker();
    void workerLoop (Worker& worker);
    Result process (const juce::File& song, Worker& worker);
    void setStage (Worker& worker, const juce::String& stage);
    bool applyFinished();    // 스레드가 끝낸 것을 색인에 적는다. 지금 만들고 있는지를 돌려준다

    // 색인 (index.json)
    static IndexRead readIndexFile (const juce::File& file, std::map<juce::String, Entry>& entries);
    static juce::String backingIdOf (const juce::File& file);    // 이름이 <id>.backing.ogg이면 그 id, 아니면 빈 글
    static juce::String keyOf (const juce::String& path, juce::int64 size);
    juce::File getIndexFile() const                  { return folder.getChildFile ("index.json"); }
    juce::File fileOf (const juce::String& id) const { return folder.getChildFile (id + ".backing.ogg"); }
    const std::map<juce::String, Entry>& getIndex() const;    // 처음 쓸 때 읽는다
    const Entry* findEntry (const juce::String& id) const;
    void setEntry (const juce::String& id, const Entry& entry) const;
    void noteBrokenIndex() const;
    bool saveIndex();

    const juce::File folder;
    const juce::uint32 createdMs;

    // 색인. 화면 스레드만 쓴다. 찾는 함수(const)가 처음 쓸 때 읽고 옮긴 곡을 적어 두므로 mutable이다.
    mutable std::map<juce::String, Entry> index;              // id → 항목
    mutable bool indexLoaded = false;
    mutable std::set<juce::String> dirty;                     // 지난 저장 뒤에 이 프로세스가 바꾼 항목
    mutable std::map<juce::String, juce::StringArray> byNameAndSize;    // (파일 이름, 크기) → id들. 옮긴 곡을 찾을 때 만든다
    mutable bool tableMade = false;
    mutable juce::String indexProblem;
    juce::uint32 lastSaveAttemptMs = 0;
    bool lastSaveFailed = false;

    // 만드는 스레드와 주고받는 것 (lock으로 지킨다)
    mutable juce::CriticalSection lock;
    std::optional<juce::File> waiting;       // 스레드가 아직 집지 않은 곡
    std::optional<Result> finished;          // 스레드가 끝낸 것. poll()이 색인에 적는다
    Progress progress;
    bool wasRunning = false;                 // 지난 poll() 때 만들고 있었는지 (화면 스레드)
    std::optional<Result> lastResult;        // takeResult()가 가져갈 것 (화면 스레드)
    std::unique_ptr<Worker> worker;          // 화면 스레드가 처음 쓸 때 만든다

    DrumSeparator separator;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (BackingLibrary)
};
