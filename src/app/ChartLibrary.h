#pragma once

#include <juce_audio_formats/juce_audio_formats.h>
#include <juce_events/juce_events.h>

#include <array>
#include <atomic>
#include <deque>
#include <functional>
#include <map>
#include <set>
#include <vector>

#include "DrumSeparator.h"
#include "core/Chart.h"

/** 음악 폴더의 곡 하나와, 그 곡에서 받아 적은 채보의 요약. */
struct Song
{
    juce::File file;
    juce::String title;       // 파일 이름에서 확장자를 뗀 것
    juce::String folder;      // 음악 폴더 아래의 폴더 경로
    juce::String id;          // 곡 파일의 경로로 만든 이름. index.json의 키
    juce::String chartId;     // 채보 파일(<chartId>.json, <chartId>.backing.ogg)의 이름. 음악 폴더를 옮긴 곡은 옮기기 전의 id
    juce::int64 size = 0;     // 곡 파일의 크기 (목록을 훑을 때 잰 것)

    bool hasChart = false;
    bool precise = false;     // 드럼을 분리해서 받아 적었으면 true
    bool hasBacking = false;  // 드럼을 뺀 반주 파일이 있는지
    float tempo = 0.0f;
    double duration = 0.0;
    std::array<float, hvd::numChartLevels> stars { -1.0f, -1.0f, -1.0f, -1.0f };
    std::array<int, hvd::numChartLevels> noteCounts {};
    std::array<int, hvd::numChartLevels> bestScore {};
    std::array<juce::String, hvd::numChartLevels> bestGrade;
    juce::String note;        // 드럼 분리에 실패해 완성곡에서 받아 적었으면 그 까닭
    juce::String error;       // 마지막 분석이 실패한 이유
};

/** 음악 폴더의 곡 목록과 채보를 맡는다. 곡에서 드럼을 받아 적는 일은 따로 둔 스레드들이 한다.

    채보는 <데이터 폴더>/charts/ 에 곡마다 JSON 파일 하나로 저장한다. 음악 파일은 읽기만 한다.
    드럼 분리 도구(tools/demucs-env, tools/separate_drums.py)가 있으면 드럼만 분리한 소리에서 받아 적고,
    없으면 완성곡에서 바로 받아 적는다.

    여러 곡을 함께 처리할 수 있다(setNumWorkers). 드럼 분리는 도구 하나가 한 곡씩 차례로 하고,
    곡을 풀고, 받아 적고, 반주를 저장하는 일이 그 앞뒤에서 겹쳐 돈다. 분리가 빠를수록(GPU) 효과가 크다.

    곡마다의 요약과 최고 기록은 charts/index.json에 둔다. 프로그램과 채보 일괄 도구가 함께 쓰므로, 저장할 때마다
    디스크의 것을 다시 읽어 이 프로세스가 바꾼 항목만 얹는다 (최고 기록은 큰 쪽). 읽지 못하는 index.json은
    index.broken-<시각>.json으로 남겨 두고 새로 만든다. 색인에 없는 채보 파일은 목록을 훑을 때 다시 붙인다.

    공개 함수는 모두 화면 스레드에서 부른다.
*/
class ChartLibrary final : public juce::ChangeBroadcaster
{
public:
    /** chartsFolderToUse가 비어 있으면 <데이터 폴더>/charts 를 쓴다. */
    explicit ChartLibrary (const juce::File& dataRootToUse, const juce::File& chartsFolderToUse = {});
    ~ChartLibrary() override;

    juce::File getChartsFolder() const                { return chartsFolder; }
    juce::File getMusicFolder() const                 { return musicFolder; }

    /** 음악 폴더를 정하고 곡 목록을 다시 만든다 (끝날 때까지 기다린다). */
    void setMusicFolder (const juce::File& folder);

    /** 음악 폴더만 정해 둔다. 곡 목록은 rescan()이나 rescanInBackground()를 부를 때 만든다. */
    void setMusicFolderWithoutScan (const juce::File& folder)    { musicFolder = folder; scanned = false; }

    /** 곡 목록을 다시 만든다. rescan()은 끝날 때까지 기다리고, rescanInBackground()는 다른 스레드에서 훑어
        poll()이 바꿔 넣는다 (그때 변경 알림). 곡 번호는 목록을 바꿔 넣을 때 달라진다 (getListVersion). */
    void rescan();
    void rescanInBackground();
    bool isScanning() const;
    bool hasScanned() const noexcept                  { return scanned; }

    int getNumSongs() const noexcept                  { return static_cast<int> (songs.size()); }
    const Song& getSong (int songIndex) const         { return songs[static_cast<std::size_t> (songIndex)]; }
    int findSong (const juce::File& file) const;

    /** 곡 목록을 바꿔 넣을 때마다 1씩 는다. */
    int getListVersion() const noexcept               { return listVersion; }

    /** 바로 앞 목록의 곡 번호를 지금 목록의 번호로 바꾼다. 없어졌으면 -1. */
    int mapFromPreviousList (int oldIndex) const;

    /** index.json을 읽지 못해 새로 만들게 됐으면 그 알림 문구를 한 번 돌려준다. */
    juce::String takeIndexProblem();

    //==============================================================================
    /** 드럼 분리 도구가 설치돼 있는지. */
    bool isSeparatorInstalled() const;

    /** 분리 도구를 쓸지. 설치돼 있지 않으면 켜도 쓰지 않는다. */
    void setUseSeparator (bool shouldUse) noexcept    { useSeparator.store (shouldUse, std::memory_order_relaxed); }
    bool getUseSeparator() const noexcept             { return useSeparator.load (std::memory_order_relaxed); }

    /** 분리 도구가 계산에 쓰는 장치: "cuda"(그래픽 카드) 또는 "cpu". 아직 띄운 적이 없으면 비어 있다. */
    juce::String getSeparatorDevice() const;

    /** 함께 처리할 곡 수 (1 ~ 8). */
    void setNumWorkers (int count);
    int getNumWorkers() const noexcept                { return numWorkers.load (std::memory_order_relaxed); }

    /** 곡들의 채보를 만든다. evenIfDone이 false이면 이미 채보가 있는 곡은 건너뛴다.
        이미 기다리거나 만들고 있는 곡은 다시 넣지 않는다. */
    void analyse (const std::vector<int>& songIndices, bool evenIfDone);
    void cancelAnalysis();

    /** 그 곡의 채보를 기다리거나 만들고 있는지. */
    bool isAnalysing (int songIndex) const;

    struct Progress
    {
        bool running = false;
        int done = 0, total = 0, failed = 0;
        juce::String title, stage;
        float fraction = 0.0f;      // 지금 곡의 진행 정도 (한 곡씩 처리할 때만)
    };

    Progress getProgress() const;

    /** 화면 타이머가 부른다. 다 훑은 곡 목록과 끝난 분석의 결과를 반영하고, 때가 되면 index.json을 저장한다. */
    void poll();

    //==============================================================================
    bool loadChart (int songIndex, hvd::Chart& chart) const;

    /** 곡 파일의 채보를 곡 목록 없이 바로 읽는다 (음악 폴더를 훑지 않았어도 된다).
        드럼을 뺀 반주 파일(<id>.backing.ogg)을 주면 그 곡의 채보를 읽는다. 채보가 없으면 false. */
    bool loadChartForFile (const juce::File& songFile, hvd::Chart& chart) const;

    /** 드럼을 뺀 반주 파일(<id>.backing.ogg)이면 그 원곡 파일. 아니거나 원곡을 모르면 file 그대로.
        반주 파일 이름은 16진수라, 화면과 영상에는 이것의 이름을 쓴다. */
    juce::File getOriginalFile (const juce::File& file) const;

    /** 드럼을 뺀 반주 파일. 없으면 빈 File. */
    juce::File getBackingFile (int songIndex) const;

    /** 그 곡(또는 그 곡의 드럼을 뺀 반주 파일)의 알고 있는 템포: 색인에 적힌 것. 모르면 0.
        연주에서 박 격자를 찾을 때 두 배·절반을 고르는 데 쓴다 (hvd::TempoFitOptions::hintBpm). */
    float getTempoHint (const juce::File& songFile) const;

    /** 한 판의 결과를 적어 둔다. 지금까지의 최고 점수보다 높으면 바꾸고 바로 저장한다. */
    void recordResult (int songIndex, int level, int score, char grade);

    /** 곡 파일 경로로 만든 id (index.json의 키, 채보 파일 이름). */
    static juce::String makeId (const juce::File& songFile);

    /** 비정상으로 끝난 실행이 남긴 것 가운데 changedBefore 전에 마지막으로 바뀐 것을 지운다:
        tempFolder의 받아 적기 임시 폴더(hvd-chart-*)와 드럼 분리 큐 폴더(hvd-separator-*), chartsFolder의 쓰다 만 반주(*.part).
        켜고 몇 초 뒤에 한 시간 전 기준으로 한 번 부른다 (함께 도는 다른 프로그램의 것은 건드리지 않게). */
    static void removeLeftovers (const juce::File& tempFolder, const juce::File& chartsFolder, juce::Time changedBefore);

private:
    struct Job
    {
        juce::File file;
        juce::String id, title;
    };

    struct Result
    {
        juce::String id, error;
        juce::File file;
        juce::int64 size = 0;
        Song summary;
        bool finished = false;    // 채보를 다 썼거나 정말 실패했다 (멈춰서 그만둔 것이 아니다)
    };

    enum class IndexRead { ok, missing, busy, broken };

    struct ScanResult
    {
        int request = 0;
        bool stopped = false;
        std::vector<Song> songs;
        juce::var disk;                                 // 디스크의 index.json
        IndexRead read = IndexRead::missing;
        std::set<juce::String> chartFiles;              // charts 폴더의 파일 이름 (소문자)
        std::map<juce::String, juce::var> newEntries;   // 훑다가 새로 만든 항목: 옮긴 곡, 색인에서 빠졌던 채보
    };

    class Worker;
    class Scanner;

    void workerLoop (Worker& worker);
    void stopWorkers();
    Result process (const Job& job, Worker& worker);
    juce::String separate (const Job& job, const juce::File& work, Worker& worker, juce::File& drums, juce::File& backing);
    void setStage (Worker& worker, const juce::String& stage);
    bool isBusy() const;
    bool applyResults();    // 끝난 분석의 결과를 곡 목록과 색인에 넣는다. 넣은 것이 있으면 true

    // 곡 목록 훑기
    void scannerLoop (Scanner& scanner);
    static ScanResult scanSongs (const juce::File& musicFolder, const juce::File& chartsFolder, const std::function<bool()>& shouldStop);
    void applyScan (ScanResult&& result);

    // 색인 (index.json)
    static IndexRead readIndexFile (const juce::File& file, juce::var& parsed);
    static void applySummary (Song& song, const juce::var& entry, const std::function<bool (const juce::String&)>& chartFileExists);
    static juce::var makeEntry (const Song& song);
    static void summarise (const hvd::Chart& chart, Song& song);
    juce::File getIndexFile() const                  { return chartsFolder.getChildFile ("index.json"); }
    const juce::var& getIndex() const;       // 처음 쓸 때 읽는다
    juce::var entryOf (const juce::String& id) const;
    juce::String backingIdOf (const juce::File& file) const;    // 드럼을 뺀 반주 파일이면 그 채보 id, 아니면 빈 글
    void adoptIndex (const juce::var& disk, IndexRead read) const;
    void noteBrokenIndex() const;
    void setEntry (const juce::String& id, const juce::var& entry, bool summaryChanged);
    bool saveIndex();
    void saveIndexIfDue();

    juce::File chartsFolder, musicFolder;
    std::vector<Song> songs;
    std::vector<int> previousToCurrent;      // 앞 목록의 곡 번호 → 지금 목록의 번호
    int listVersion = 0;
    bool scanned = false;

    // 색인. 화면 스레드만 쓴다. getIndex()가 처음 쓸 때 읽는다 (2천 곡이 넘으면 수십 ms가 걸려 켤 때는 읽지 않는다).
    mutable juce::var index;                 // id → 요약
    mutable bool indexLoaded = false;
    mutable juce::String indexProblem;
    std::map<juce::String, bool> dirty;      // 지난 저장 뒤에 이 프로세스가 바꾼 항목 → 요약까지 바꿨는지 (아니면 최고 기록만)
    juce::uint32 lastSaveAttemptMs = 0;
    bool lastSaveFailed = false;

    // 분석 스레드들과 주고받는 것 (lock으로 지킨다)
    mutable juce::CriticalSection lock;
    std::deque<Job> jobs;
    std::set<juce::String> activeIds;        // 지금 처리 중인 곡
    std::vector<Result> results;
    Progress progress;
    int activeJobs = 0;
    std::vector<std::unique_ptr<Worker>> workers;    // 화면 스레드만 늘리고 줄인다
    std::atomic<int> numWorkers { 2 };
    std::atomic<bool> useSeparator { true };

    // 곡 목록을 훑는 스레드와 주고받는 것 (scanRequest 말고는 lock으로 지킨다).
    // scanRequest는 훑기마다(이 스레드에서 훑는 것 포함) 늘고, 늦게 끝난 것을 버리는 데 쓴다.
    // 훑는 스레드는 backgroundRequest가 바뀌었을 때만 훑는다.
    std::atomic<int> scanRequest { 0 };
    int appliedScanRequest = 0;
    int backgroundRequest = 0;
    juce::File folderToScan;
    std::unique_ptr<ScanResult> finishedScan;
    std::unique_ptr<Scanner> scanner;

    // 드럼 분리 도구. 하나를 띄워 모든 스레드가 함께 쓴다.
    DrumSeparator separator;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ChartLibrary)
};
