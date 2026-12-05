#include "ChartLibrary.h"

#include "ChartFile.h"
#include "MusicFile.h"
#include "Text.h"
#include "core/DrumTranscriber.h"

namespace
{

constexpr const char* songPatterns = "*.mp3;*.wav;*.flac;*.ogg;*.wma;*.aif;*.aiff";
constexpr juce::int64 smallestSongBytes = 300 * 1024;    // 이보다 작은 파일은 효과음으로 보고 건너뛴다
constexpr juce::uint32 saveIntervalMs = 30000;           // 분석하는 동안 index.json을 저장하는 간격

/** 항목이 가리키는 채보 파일 이름. 음악 폴더를 옮긴 곡은 옮기기 전의 id다. */
juce::String chartIdOf (const juce::String& id, const juce::var& entry)
{
    const auto chart = entry["chart"].toString();
    return chart.isNotEmpty() ? chart : id;
}

void readBest (Song& song, const juce::var& entry)
{
    if (const auto* best = entry["best"].getArray())
    {
        for (int level = 0; level < juce::jmin (hvd::numChartLevels, best->size()); ++level)
        {
            song.bestScore[static_cast<std::size_t> (level)] = static_cast<int> (best->getReference (level)["score"]);
            song.bestGrade[static_cast<std::size_t> (level)] = best->getReference (level)["grade"].toString();
        }
    }
}

/** 단계마다 점수가 높은 기록을 고른다. */
juce::var higherBest (const juce::var& a, const juce::var& b)
{
    const auto* first = a.getArray();
    const auto* second = b.getArray();
    const auto count = juce::jmax (first != nullptr ? first->size() : 0, second != nullptr ? second->size() : 0);
    juce::Array<juce::var> best;

    for (int level = 0; level < count; ++level)
    {
        const auto x = first != nullptr && level < first->size() ? first->getReference (level) : juce::var();
        const auto y = second != nullptr && level < second->size() ? second->getReference (level) : juce::var();
        best.add ((static_cast<int> (y["score"]) > static_cast<int> (x["score"]) ? y : x).clone());
    }

    return best;
}

/** 내 항목과 디스크의 항목을 합친다. 요약은 내가 바꿨으면 내 것, 아니면 디스크의 것. 최고 기록은 단계마다 큰 쪽. */
juce::var combineEntries (const juce::var& mine, const juce::var& theirs, bool mineHasNewSummary)
{
    if (! theirs.isObject())
        return mine;

    if (! mine.isObject())
        return theirs;

    auto merged = (mineHasNewSummary ? mine : theirs).clone();
    merged.getDynamicObject()->setProperty ("best", higherBest (mine["best"], theirs["best"]));
    return merged;
}

/** 읽지 못한 index.json을 남겨 둔다. 같은 파일(수정 시각이 같은 것)은 한 번만 남긴다. */
juce::File keepBrokenCopy (const juce::File& file)
{
    const auto copy = file.getSiblingFile ("index.broken-" + file.getLastModificationTime().formatted ("%Y%m%d-%H%M%S") + ".json");

    if (! copy.existsAsFile())
        file.copyFileTo (copy);

    return copy;
}

void summariseChart (const hvd::Chart& chart, Song& song)
{
    song.tempo = chart.tempo;
    song.duration = chart.duration;

    for (int level = 0; level < hvd::numChartLevels; ++level)
    {
        const auto notes = hvd::makeChartVariant (chart, static_cast<hvd::ChartLevel> (level));
        song.noteCounts[static_cast<std::size_t> (level)] = static_cast<int> (notes.size());
        song.stars[static_cast<std::size_t> (level)] = hvd::rateChartDifficulty (notes);
    }
}

/** 채보의 요약(채보가 있는지부터)을 지운다. 최고 기록과 곡 정보는 둔다. */
void clearSummary (Song& song)
{
    song.chartId = song.id;
    song.hasChart = song.precise = song.hasBacking = false;
    song.tempo = 0.0f;
    song.duration = 0.0;
    song.stars.fill (-1.0f);
    song.noteCounts.fill (0);
    song.note = {};
}

/** 색인에 없는 채보 파일에서 요약을 다시 만든다 (채보를 다 만들고 색인에 적기 전에 프로그램이 끝났다). */
bool recoverFromChartFile (Song& song, const juce::File& chartsFolder, const std::function<bool (const juce::String&)>& chartFileExists)
{
    hvd::Chart chart;
    juce::var header;

    if (! readChartFile (chartsFolder.getChildFile (song.id + ".json"), chart, &header))
        return false;

    // 크기를 적어 둔 채보는 곡 파일이 그대로인지 본다.
    if (header.hasProperty ("size") && static_cast<juce::int64> (header["size"]) != song.size)
        return false;

    summariseChart (chart, song);
    song.hasChart = true;
    song.precise = header["method"].toString() == "stem";
    song.note = header["note"].toString();
    song.hasBacking = chartFileExists (song.id + ".backing.ogg");
    return true;
}

/** 폴더나 그 바로 안의 것 가운데 가장 늦게 바뀐 때. */
juce::Time lastChangeIn (const juce::File& folder)
{
    auto latest = folder.getLastModificationTime();

    for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*", juce::File::findFilesAndDirectories))
        latest = juce::jmax (latest, entry.getModificationTime());

    return latest;
}

} // namespace

//==============================================================================
/** 곡을 하나씩 꺼내 채보를 만드는 스레드. 여러 개가 함께 돈다. */
class ChartLibrary::Worker final : public juce::Thread,
                                    public DrumSeparator::Caller
{
public:
    Worker (ChartLibrary& ownerToUse, int indexToUse)
        : juce::Thread ("HVD chart analysis"), owner (ownerToUse), index (indexToUse)
    {
    }

    void run() override    { owner.workerLoop (*this); }

    bool shouldStop() const noexcept override
    {
        return cancelled.load (std::memory_order_relaxed) || threadShouldExit();
    }

    void pause (int milliseconds) override                 { wait (milliseconds); }
    void setStage (const juce::String& stage) override     { owner.setStage (*this, stage); }
    void setFraction (float value) override                { fraction.store (value, std::memory_order_relaxed); }

    ChartLibrary& owner;
    const int index;
    std::atomic<bool> cancelled { false };    // 지금 하는 곡을 그만둬야 하는지
    std::atomic<float> fraction { 0.0f };     // 지금 단계의 진행 정도
};

/** 음악 폴더를 훑는 스레드. 하나를 켜 두고 부탁이 오면 훑는다. 켠 뒤 처음에는 지난 실행이 남긴 임시 파일을 치운다. */
class ChartLibrary::Scanner final : public juce::Thread
{
public:
    explicit Scanner (ChartLibrary& ownerToUse) : juce::Thread ("HVD song scan"), owner (ownerToUse) {}

    void run() override    { owner.scannerLoop (*this); }

private:
    ChartLibrary& owner;
};

//==============================================================================
ChartLibrary::ChartLibrary (const juce::File& dataRootToUse, const juce::File& chartsFolderToUse)
    : chartsFolder (chartsFolderToUse != juce::File() ? chartsFolderToUse : dataRootToUse.getChildFile ("charts")),
      musicFolder (juce::File::getSpecialLocation (juce::File::userMusicDirectory)),
      separator (dataRootToUse)
{
    scanner = std::make_unique<Scanner> (*this);
    scanner->startThread (juce::Thread::Priority::low);
}

ChartLibrary::~ChartLibrary()
{
    scanner->signalThreadShouldExit();
    scanner->notify();
    scanner->stopThread (4000);

    stopWorkers();

    // 다 만들었지만 아직 반영하지 않은 채보도 색인에 남긴다 (끌 때, 일괄 도구를 멈출 때).
    applyResults();
    saveIndex();
}

juce::String ChartLibrary::makeId (const juce::File& file)
{
    return juce::String::toHexString (file.getFullPathName().toLowerCase().hashCode64());
}

//==============================================================================
ChartLibrary::IndexRead ChartLibrary::readIndexFile (const juce::File& file, juce::var& parsed)
{
    // 다른 프로세스가 새 파일로 바꿔 넣는 순간에는 열리지 않을 수 있어 몇 번 다시 해 본다.
    for (int attempt = 0;; ++attempt)
    {
        if (! file.existsAsFile())
            return IndexRead::missing;

        juce::FileInputStream stream (file);

        if (stream.openedOk())
        {
            parsed = juce::var();
            return juce::JSON::parse (stream.readEntireStreamAsString(), parsed).wasOk() && parsed.isObject() ? IndexRead::ok
                                                                                                               : IndexRead::broken;
        }

        if (attempt >= 3)
            return IndexRead::busy;

        juce::Thread::sleep (30);
    }
}

const juce::var& ChartLibrary::getIndex() const
{
    if (! indexLoaded)
    {
        juce::var disk;
        const auto read = readIndexFile (getIndexFile(), disk);
        adoptIndex (disk, read);
    }

    return index;
}

juce::var ChartLibrary::entryOf (const juce::String& id) const
{
    return getIndex()[juce::Identifier (id)];
}

void ChartLibrary::adoptIndex (const juce::var& disk, IndexRead read) const
{
    if (! index.isObject())
        index = juce::var (new juce::DynamicObject());

    switch (read)
    {
        case IndexRead::ok:
        {
            // 디스크의 것을 바탕으로, 아직 저장하지 않은 내 변경을 얹는다.
            auto merged = disk;

            for (const auto& [id, summaryChanged] : dirty)
                merged.getDynamicObject()->setProperty (id, combineEntries (index[juce::Identifier (id)], merged[juce::Identifier (id)], summaryChanged));

            index = merged;
            indexLoaded = true;
            break;
        }

        case IndexRead::broken:
            noteBrokenIndex();
            indexLoaded = true;    // 메모리에 있는 것으로 이어 간다. 다음 저장이 새 파일을 쓴다
            break;

        case IndexRead::missing:
            indexLoaded = true;
            break;

        case IndexRead::busy:
            break;                 // 다음에 다시 읽는다
    }
}

void ChartLibrary::noteBrokenIndex() const
{
    const auto copy = keepBrokenCopy (getIndexFile());
    indexProblem = ko ("채보 목록 파일(index.json)을 읽지 못해 새로 만듭니다. 원래 파일은 ") + copy.getFileName()
                 + ko ("로 남겼습니다. 최고 기록은 그 안에 있습니다.");
}

juce::String ChartLibrary::takeIndexProblem()
{
    return std::exchange (indexProblem, {});
}

void ChartLibrary::setEntry (const juce::String& id, const juce::var& entry, bool summaryChanged)
{
    if (auto* object = getIndex().getDynamicObject())
        object->setProperty (id, entry);

    auto& flag = dirty[id];
    flag = flag || summaryChanged;
}

bool ChartLibrary::saveIndex()
{
    if (dirty.empty())
        return true;

    lastSaveAttemptMs = juce::Time::getMillisecondCounter();
    lastSaveFailed = true;

    // 채보 일괄 도구나 또 하나 켠 프로그램이 그사이 쓴 것을 지우지 않게, 디스크의 것을 다시 읽어 내가 바꾼 항목만 얹는다.
    juce::var disk;
    const auto read = readIndexFile (getIndexFile(), disk);

    if (read == IndexRead::busy)
        return false;

    if (read == IndexRead::broken)
        noteBrokenIndex();

    auto merged = read == IndexRead::ok ? disk : getIndex();

    if (auto* object = merged.getDynamicObject())
        for (const auto& [id, summaryChanged] : dirty)
            object->setProperty (id, combineEntries (entryOf (id), merged[juce::Identifier (id)], summaryChanged));

    getChartsFolder().createDirectory();

    if (! getIndexFile().replaceWithText (juce::JSON::toString (merged, false, 4)))
        return false;

    index = merged;
    indexLoaded = true;
    dirty.clear();
    lastSaveFailed = false;
    return true;
}

void ChartLibrary::saveIndexIfDue()
{
    if (dirty.empty())
        return;

    // 분석하는 동안은 30초에 한 번만 저장한다 (2천 곡이 넘으면 한 번에 수십 ms). 저장하지 못했을 때도 30초 뒤에 다시
    // (그동안 바뀐 것은 메모리에 있고, 끌 때도 저장한다).
    const auto wait = isBusy() || lastSaveFailed ? saveIntervalMs : 0u;

    if (juce::Time::getMillisecondCounter() - lastSaveAttemptMs >= wait)
        saveIndex();
}

juce::var ChartLibrary::makeEntry (const Song& song)
{
    auto* entry = new juce::DynamicObject();
    entry->setProperty ("file", song.file.getFullPathName());
    entry->setProperty ("size", song.size);

    if (song.chartId.isNotEmpty() && song.chartId != song.id)
        entry->setProperty ("chart", song.chartId);

    entry->setProperty ("precise", song.precise);
    entry->setProperty ("tempo", juce::roundToInt (song.tempo * 10.0f) / 10.0);
    entry->setProperty ("duration", juce::roundToInt (song.duration * 10.0) / 10.0);

    if (song.note.isNotEmpty())
        entry->setProperty ("note", song.note);

    juce::Array<juce::var> stars, notes, best;

    for (int level = 0; level < hvd::numChartLevels; ++level)
    {
        const auto i = static_cast<std::size_t> (level);
        stars.add (juce::roundToInt (song.stars[i] * 10.0f) / 10.0);
        notes.add (song.noteCounts[i]);

        auto* record = new juce::DynamicObject();
        record->setProperty ("score", song.bestScore[i]);
        record->setProperty ("grade", song.bestGrade[i]);
        best.add (juce::var (record));
    }

    entry->setProperty ("stars", stars);
    entry->setProperty ("notes", notes);
    entry->setProperty ("best", best);
    return juce::var (entry);
}

void ChartLibrary::applySummary (Song& song, const juce::var& entry, const std::function<bool (const juce::String&)>& chartFileExists)
{
    if (! entry.isObject())
        return;

    // 최고 기록은 채보를 다시 만들어도 남긴다.
    readBest (song, entry);

    // 음악 파일이 바뀌었거나 채보 파일이 없으면 채보가 없는 것으로 본다.
    const auto chartId = chartIdOf (song.id, entry);

    if (static_cast<juce::int64> (entry["size"]) != song.size || ! chartFileExists (chartId + ".json"))
        return;

    song.chartId = chartId;
    song.hasChart = true;
    song.precise = static_cast<bool> (entry["precise"]);
    song.tempo = static_cast<float> (static_cast<double> (entry["tempo"]));
    song.duration = static_cast<double> (entry["duration"]);
    song.note = entry["note"].toString();
    song.hasBacking = chartFileExists (chartId + ".backing.ogg");

    const auto* stars = entry["stars"].getArray();
    const auto* notes = entry["notes"].getArray();

    for (int level = 0; level < hvd::numChartLevels; ++level)
    {
        const auto i = static_cast<std::size_t> (level);

        if (stars != nullptr && level < stars->size())
            song.stars[i] = static_cast<float> (static_cast<double> (stars->getReference (level)));

        if (notes != nullptr && level < notes->size())
            song.noteCounts[i] = static_cast<int> (notes->getReference (level));
    }
}

void ChartLibrary::summarise (const hvd::Chart& chart, Song& song)
{
    summariseChart (chart, song);
}

//==============================================================================
void ChartLibrary::setMusicFolder (const juce::File& folder)
{
    musicFolder = folder;
    rescan();
}

void ChartLibrary::rescan()
{
    const auto request = ++scanRequest;    // 다른 스레드가 훑던 것은 버린다

    {
        const juce::ScopedLock scope (lock);
        finishedScan.reset();
    }

    auto result = scanSongs (musicFolder, chartsFolder, {});
    result.request = request;
    applyScan (std::move (result));
}

void ChartLibrary::rescanInBackground()
{
    {
        const juce::ScopedLock scope (lock);
        folderToScan = musicFolder;
        finishedScan.reset();
        backgroundRequest = ++scanRequest;
    }

    scanner->notify();
}

bool ChartLibrary::isScanning() const
{
    return scanRequest.load() != appliedScanRequest;
}

void ChartLibrary::scannerLoop (Scanner& thread)
{
    auto handled = 0;
    auto cleaned = false;

    while (! thread.threadShouldExit())
    {
        auto request = 0;
        juce::File folder;

        {
            const juce::ScopedLock scope (lock);
            request = backgroundRequest;
            folder = folderToScan;
        }

        // rescanInBackground()로 부탁한 것만 훑는다. 그 뒤에 다른 훑기(rescan)가 있었으면 곧바로 그만둔다.
        if (request != handled)
        {
            auto result = scanSongs (folder, chartsFolder, [this, &thread, request]
            {
                return thread.threadShouldExit() || scanRequest.load() != request;
            });

            result.request = request;
            handled = request;

            if (! result.stopped)
            {
                const juce::ScopedLock scope (lock);
                finishedScan = std::make_unique<ScanResult> (std::move (result));
            }

            continue;
        }

        // 켜고 몇 초 뒤에 지난 실행이 남긴 임시 파일을 치운다 (켜는 동안의 디스크 읽기와 겹치지 않게).
        // 한 시간 넘게 안 바뀐 것만 지워, 함께 도는 다른 프로그램(채보 일괄 도구)의 것은 건드리지 않는다.
        if (! cleaned)
        {
            if (! thread.wait (5000))
            {
                removeLeftovers (juce::File::getSpecialLocation (juce::File::tempDirectory), chartsFolder,
                                 juce::Time::getCurrentTime() - juce::RelativeTime::hours (1.0));
                cleaned = true;
            }

            continue;
        }

        thread.wait (-1);
    }
}

ChartLibrary::ScanResult ChartLibrary::scanSongs (const juce::File& musicFolder, const juce::File& chartsFolder,
                                                  const std::function<bool()>& shouldStop)
{
    ScanResult result;
    const auto stopRequested = [&shouldStop] { return shouldStop != nullptr && shouldStop(); };

    // 채보 폴더의 파일 이름을 한 번에 읽어 둔다. 곡마다 채보와 반주가 있는지 따로 묻지 않는다.
    if (chartsFolder.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator (chartsFolder, false, "*", juce::File::findFiles))
            result.chartFiles.insert (entry.getFile().getFileName().toLowerCase());

    const auto exists = [&result] (const juce::String& name) { return result.chartFiles.count (name.toLowerCase()) > 0; };
    result.read = readIndexFile (chartsFolder.getChildFile ("index.json"), result.disk);

    // 음악 파일. 크기는 폴더를 훑을 때 함께 받는다.
    if (musicFolder.isDirectory())
    {
        for (const auto& entry : juce::RangedDirectoryIterator (musicFolder, true, songPatterns, juce::File::findFiles))
        {
            if (stopRequested())
            {
                result.stopped = true;
                return result;
            }

            if (entry.getFileSize() < smallestSongBytes)
                continue;

            Song song;
            song.file = entry.getFile();
            song.size = entry.getFileSize();
            song.title = song.file.getFileNameWithoutExtension();
            song.folder = song.file.getParentDirectory().getRelativePathFrom (musicFolder);
            song.id = song.chartId = makeId (song.file);

            if (song.folder == ".")
                song.folder = {};

            result.songs.push_back (std::move (song));
        }
    }

    // 색인을 읽지 못했으면(다른 프로세스가 쓰는 중) 요약은 화면 스레드가 메모리의 색인으로 붙인다.
    if (result.read != IndexRead::busy)
    {
        const auto* entries = result.disk.getDynamicObject();

        // 옮긴 곡을 찾는 표: (파일 이름, 크기) → 항목들. 필요할 때 한 번만 만든다.
        std::map<juce::String, juce::StringArray> byNameAndSize;
        auto madeTable = false;

        for (auto& song : result.songs)
        {
            if (stopRequested())
            {
                result.stopped = true;
                return result;
            }

            if (const auto own = entries != nullptr ? entries->getProperty (song.id) : juce::var(); own.isObject())
            {
                applySummary (song, own, exists);
                continue;
            }

            // 색인에 없는데 채보 파일이 있다: 채보를 다 만들고 색인에 적기 전에 끝났다.
            if (exists (song.id + ".json"))
            {
                if (recoverFromChartFile (song, chartsFolder, exists))
                    result.newEntries[song.id] = makeEntry (song);

                continue;
            }

            // 음악 폴더를 옮겼다: 이름과 크기가 같고 원래 자리에는 없는 곡의 채보와 최고 기록을 이어 쓴다.
            // 채보 파일은 그대로 두고 새 항목이 옛 채보를 가리키게 한다 (연주 로그의 옛 경로로도 찾을 수 있게).
            if (entries == nullptr)
                continue;

            if (! std::exchange (madeTable, true))
            {
                for (const auto& property : entries->getProperties())
                {
                    const auto path = property.value["file"].toString();

                    if (path.isNotEmpty())
                        byNameAndSize[path.fromLastOccurrenceOf ("\\", false, false).fromLastOccurrenceOf ("/", false, false).toLowerCase()
                                      + "|" + juce::String (static_cast<juce::int64> (property.value["size"]))]
                            .add (property.name.toString());
                }
            }

            const auto found = byNameAndSize.find (song.file.getFileName().toLowerCase() + "|" + juce::String (song.size));

            if (found == byNameAndSize.end())
                continue;

            juce::var moved;
            juce::String chartId;
            auto ambiguous = false;

            for (const auto& key : found->second)
            {
                const auto entry = entries->getProperty (key);
                const auto candidate = chartIdOf (key, entry);
                const auto oldPath = entry["file"].toString();

                if (! exists (candidate + ".json") || (juce::File::isAbsolutePath (oldPath) && juce::File (oldPath).existsAsFile()))
                    continue;

                // 이름과 크기가 같은 다른 곡이 있으면 어느 것인지 모르므로 잇지 않는다. (한 번 옮겨 둔 항목은 같은 채보를 가리킨다)
                if (chartId.isNotEmpty() && candidate != chartId)
                {
                    ambiguous = true;
                    break;
                }

                chartId = candidate;
                moved = moved.isObject() ? combineEntries (moved, entry, false) : entry.clone();
            }

            if (ambiguous || ! moved.isObject())
                continue;

            moved.getDynamicObject()->setProperty ("file", song.file.getFullPathName());
            moved.getDynamicObject()->setProperty ("chart", chartId);
            applySummary (song, moved, exists);
            result.newEntries[song.id] = moved;
        }
    }

    std::sort (result.songs.begin(), result.songs.end(), [] (const Song& a, const Song& b)
    {
        const auto folders = a.folder.compareNatural (b.folder);
        return folders != 0 ? folders < 0 : a.title.compareNatural (b.title) < 0;
    });

    return result;
}

void ChartLibrary::applyScan (ScanResult&& result)
{
    // 1. 디스크의 색인을 받아들이고, 아직 저장하지 않은 내 변경을 얹는다.
    adoptIndex (result.disk, result.read);

    // 2. 훑다가 새로 만든 항목 (옮긴 곡, 색인에서 빠졌던 채보). 그사이 이 프로세스가 적은 항목이 있으면 그것을 둔다.
    for (const auto& [id, entry] : result.newEntries)
        if (! entryOf (id).isObject())
            setEntry (id, entry, true);

    // 3. 디스크와 다를 수 있는 곡(아직 저장하지 않은 변경, 색인을 못 읽었을 때)은 메모리의 색인으로 요약을 다시 붙인다.
    //    훑은 뒤에 생긴 채보 파일도 있을 수 있어, 목록에 없는 이름은 직접 확인한다.
    const auto exists = [this, &result] (const juce::String& name)
    {
        return result.chartFiles.count (name.toLowerCase()) > 0 || chartsFolder.getChildFile (name).existsAsFile();
    };

    for (auto& song : result.songs)
    {
        if (result.read == IndexRead::ok && dirty.count (song.id) == 0)
            continue;

        if (const auto entry = entryOf (song.id); entry.isObject())
        {
            clearSummary (song);
            applySummary (song, entry, exists);
        }
    }

    // 4. 곡 번호가 바뀐다. 앞 목록의 번호를 새 번호로 바꾸는 표를 남기고, 분석에 실패한 까닭은 이어 둔다.
    std::map<juce::String, int> positions;

    for (std::size_t i = 0; i < result.songs.size(); ++i)
        positions[result.songs[i].id] = static_cast<int> (i);

    previousToCurrent.clear();

    for (const auto& song : songs)
    {
        const auto found = positions.find (song.id);
        previousToCurrent.push_back (found != positions.end() ? found->second : -1);

        if (found != positions.end() && song.error.isNotEmpty())
            result.songs[static_cast<std::size_t> (found->second)].error = song.error;
    }

    songs = std::move (result.songs);
    ++listVersion;
    scanned = true;
    appliedScanRequest = result.request;

    if (! result.newEntries.empty())
        saveIndex();

    sendChangeMessage();
}

int ChartLibrary::mapFromPreviousList (int oldIndex) const
{
    return oldIndex >= 0 && oldIndex < static_cast<int> (previousToCurrent.size()) ? previousToCurrent[static_cast<std::size_t> (oldIndex)] : -1;
}

void ChartLibrary::removeLeftovers (const juce::File& tempFolder, const juce::File& chartsFolder, juce::Time changedBefore)
{
    juce::Array<juce::File> stale;

    // 받아 적기의 임시 폴더(곡마다 WAV 수백 MB)와 드럼 분리 도구의 큐 폴더. 안의 파일이 바뀐 때도 본다.
    if (tempFolder.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator (tempFolder, false, "hvd-chart-*;hvd-separator-*", juce::File::findDirectories))
            if (lastChangeIn (entry.getFile()) < changedBefore)
                stale.add (entry.getFile());

    // 쓰다 만 반주 파일
    if (chartsFolder.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator (chartsFolder, false, "*.part", juce::File::findFiles))
            if (entry.getModificationTime() < changedBefore)
                stale.add (entry.getFile());

    for (const auto& file : stale)
        file.deleteRecursively();
}

int ChartLibrary::findSong (const juce::File& file) const
{
    for (std::size_t i = 0; i < songs.size(); ++i)
        if (songs[i].file == file)
            return static_cast<int> (i);

    return -1;
}

bool ChartLibrary::loadChart (int songIndex, hvd::Chart& chart) const
{
    if (songIndex < 0 || songIndex >= getNumSongs())
        return false;

    return readChartFile (getChartsFolder().getChildFile (getSong (songIndex).chartId + ".json"), chart);
}

juce::String ChartLibrary::backingIdOf (const juce::File& file) const
{
    const auto name = file.getFileName();
    return file.getParentDirectory() == getChartsFolder() && name.endsWith (".backing.ogg") ? name.upToFirstOccurrenceOf (".", false, false)
                                                                                           : juce::String();
}

juce::File ChartLibrary::getOriginalFile (const juce::File& file) const
{
    const auto id = backingIdOf (file);

    if (id.isEmpty())
        return file;

    // 색인에 그 곡의 원래 경로가 있다. 원곡 파일이 지금 없어도 이름은 쓸 수 있다.
    const auto path = entryOf (id)["file"].toString();
    return juce::File::isAbsolutePath (path) ? juce::File (path) : file;
}

bool ChartLibrary::loadChartForFile (const juce::File& songFile, hvd::Chart& chart) const
{
    if (const auto backingId = backingIdOf (songFile); backingId.isNotEmpty())
        return readChartFile (getChartsFolder().getChildFile (backingId + ".json"), chart);

    const auto id = makeId (songFile);

    if (readChartFile (getChartsFolder().getChildFile (id + ".json"), chart))
        return true;

    // 음악 폴더를 옮긴 곡은 옮기기 전의 채보를 쓴다.
    const auto chartId = chartIdOf (id, entryOf (id));
    return chartId != id && readChartFile (getChartsFolder().getChildFile (chartId + ".json"), chart);
}

juce::File ChartLibrary::getBackingFile (int songIndex) const
{
    if (songIndex < 0 || songIndex >= getNumSongs())
        return {};

    const auto file = getChartsFolder().getChildFile (getSong (songIndex).chartId + ".backing.ogg");
    return file.existsAsFile() ? file : juce::File();
}

float ChartLibrary::getTempoHint (const juce::File& songFile) const
{
    const auto backingId = backingIdOf (songFile);
    return static_cast<float> (static_cast<double> (entryOf (backingId.isNotEmpty() ? backingId : makeId (songFile))["tempo"]));
}

void ChartLibrary::recordResult (int songIndex, int level, int score, char grade)
{
    if (songIndex < 0 || songIndex >= getNumSongs() || level < 0 || level >= hvd::numChartLevels)
        return;

    auto& song = songs[static_cast<std::size_t> (songIndex)];
    const auto i = static_cast<std::size_t> (level);

    if (score <= song.bestScore[i])
        return;

    song.bestScore[i] = score;
    song.bestGrade[i] = juce::String::charToString (static_cast<juce::juce_wchar> (grade));

    setEntry (song.id, makeEntry (song), false);
    saveIndex();
    sendChangeMessage();
}

//==============================================================================
bool ChartLibrary::isSeparatorInstalled() const
{
    return separator.isInstalled();
}

juce::String ChartLibrary::getSeparatorDevice() const
{
    return separator.getDevice();
}

void ChartLibrary::setNumWorkers (int count)
{
    numWorkers.store (juce::jlimit (1, 8, count), std::memory_order_relaxed);
}

void ChartLibrary::stopWorkers()
{
    cancelAnalysis();

    for (auto& worker : workers)
        worker->signalThreadShouldExit();

    for (auto& worker : workers)
    {
        worker->notify();
        worker->stopThread (8000);
    }

    workers.clear();
    separator.stop();
}

void ChartLibrary::analyse (const std::vector<int>& songIndices, bool evenIfDone)
{
    {
        const juce::ScopedLock scope (lock);

        if (activeJobs == 0 && jobs.empty())
        {
            progress.done = 0;
            progress.total = 0;
            progress.failed = 0;
        }

        for (const auto songIndex : songIndices)
        {
            if (songIndex < 0 || songIndex >= getNumSongs())
                continue;

            const auto& song = getSong (songIndex);

            if (song.hasChart && ! evenIfDone)
                continue;

            // 기다리는 곡이나 지금 만들고 있는 곡은 다시 넣지 않는다 (두 일꾼이 같은 채보를 함께 쓰지 않게).
            const auto queued = std::any_of (jobs.begin(), jobs.end(), [&song] (const Job& job) { return job.id == song.id; });

            if (! queued && activeIds.count (song.id) == 0)
            {
                jobs.push_back ({ song.file, song.id, song.title });
                ++progress.total;
            }
        }
    }

    // 모자라는 만큼 스레드를 더 만든다. (줄였을 때 남는 스레드는 일을 받지 않고 쉰다)
    // 받아 적기는 CPU를 꽉 쓰므로 화면보다 낮은 우선순위로 돈다.
    const auto wanted = static_cast<std::size_t> (numWorkers.load (std::memory_order_relaxed));

    while (workers.size() < wanted)
    {
        workers.push_back (std::make_unique<Worker> (*this, static_cast<int> (workers.size())));
        workers.back()->startThread (juce::Thread::Priority::low);
    }

    for (auto& worker : workers)
        worker->notify();
}

void ChartLibrary::cancelAnalysis()
{
    const juce::ScopedLock scope (lock);
    jobs.clear();

    for (auto& worker : workers)
        worker->cancelled.store (true, std::memory_order_relaxed);

    // 처리 중인 곡은 그만두면 workerLoop가 하나씩 뺀다. 그사이 다 만든 곡은 done에 든다.
    progress.total = progress.done + activeJobs;
}

bool ChartLibrary::isAnalysing (int songIndex) const
{
    if (songIndex < 0 || songIndex >= getNumSongs())
        return false;

    const auto& id = getSong (songIndex).id;
    const juce::ScopedLock scope (lock);
    return activeIds.count (id) > 0 || std::any_of (jobs.begin(), jobs.end(), [&id] (const Job& job) { return job.id == id; });
}

bool ChartLibrary::isBusy() const
{
    const juce::ScopedLock scope (lock);
    return activeJobs > 0 || ! jobs.empty();
}

ChartLibrary::Progress ChartLibrary::getProgress() const
{
    const juce::ScopedLock scope (lock);
    auto copy = progress;
    copy.running = activeJobs > 0 || ! jobs.empty();
    copy.fraction = 0.0f;

    // 한 곡만 처리하고 있을 때는 그 곡의 진행 정도를 보여 준다. (쉬는 스레드의 값은 0이다)
    if (activeJobs == 1)
        for (const auto& worker : workers)
            copy.fraction = juce::jmax (copy.fraction, worker->fraction.load (std::memory_order_relaxed));

    return copy;
}

void ChartLibrary::setStage (Worker& worker, const juce::String& stage)
{
    const juce::ScopedLock scope (lock);

    // 여러 곡을 함께 처리할 때는 단계가 곡마다 달라서 하나로 보여 줄 수 없다.
    progress.stage = activeJobs <= 1 ? stage : ko ("여러 곡을 함께 처리하는 중");
    worker.fraction.store (0.0f, std::memory_order_relaxed);
}

void ChartLibrary::poll()
{
    std::unique_ptr<ScanResult> scan;

    {
        const juce::ScopedLock scope (lock);
        scan = std::move (finishedScan);
    }

    if (scan != nullptr && scan->request == scanRequest.load())
        applyScan (std::move (*scan));

    if (applyResults())
        sendChangeMessage();

    saveIndexIfDue();
}

bool ChartLibrary::applyResults()
{
    std::vector<Result> finished;

    {
        const juce::ScopedLock scope (lock);
        finished.swap (results);
    }

    for (const auto& result : finished)
    {
        const auto found = std::find_if (songs.begin(), songs.end(), [&result] (const Song& song) { return song.id == result.id; });
        auto* song = found != songs.end() ? &*found : nullptr;

        if (song != nullptr)
            song->error = result.error;

        if (result.error.isNotEmpty())
            continue;

        // 목록에 없는 곡(분석하는 동안 음악 폴더를 바꿨다)도 색인에는 적는다. 최고 기록은 있던 것을 둔다.
        auto summary = result.summary;
        summary.file = result.file;
        summary.id = summary.chartId = result.id;
        summary.size = result.size;
        summary.hasChart = true;
        summary.hasBacking = getChartsFolder().getChildFile (result.id + ".backing.ogg").existsAsFile();

        if (const auto existing = entryOf (result.id); existing.isObject())
        {
            readBest (summary, existing);
        }
        else if (song != nullptr)
        {
            summary.bestScore = song->bestScore;
            summary.bestGrade = song->bestGrade;
        }

        if (song != nullptr)
        {
            summary.title = song->title;
            summary.folder = song->folder;
            *song = summary;
        }

        setEntry (result.id, makeEntry (summary), true);
    }

    return ! finished.empty();
}

//==============================================================================
void ChartLibrary::workerLoop (Worker& worker)
{
    while (! worker.threadShouldExit())
    {
        Job job;
        auto haveJob = false;

        {
            const juce::ScopedLock scope (lock);

            if (worker.index < numWorkers.load (std::memory_order_relaxed) && ! jobs.empty())
            {
                job = jobs.front();
                jobs.pop_front();
                activeIds.insert (job.id);
                haveJob = true;
                ++activeJobs;
                progress.title = job.title;
                worker.cancelled.store (false, std::memory_order_relaxed);
            }
        }

        if (! haveJob)
        {
            worker.wait (300);
            continue;
        }

        auto result = process (job, worker);

        const juce::ScopedLock scope (lock);
        --activeJobs;
        activeIds.erase (job.id);
        worker.fraction.store (0.0f, std::memory_order_relaxed);

        // 다 만든 채보는 멈춘 뒤에도 넘긴다. 그만둔 곡은 전체 수에서 뺀다 (진행 줄이 남지 않게).
        if (result.finished)
        {
            progress.failed += result.error.isNotEmpty() ? 1 : 0;
            results.push_back (std::move (result));
            ++progress.done;
        }
        else
        {
            progress.total = juce::jmax (progress.done, progress.total - 1);
        }
    }
}

ChartLibrary::Result ChartLibrary::process (const Job& job, Worker& worker)
{
    Result result;
    result.id = job.id;
    result.file = job.file;
    result.size = job.file.getSize();

    // 임시 폴더는 일마다 따로 짓는다. 같은 곡을 다른 프로그램(채보 일괄 도구)이 함께 처리해도 부딪히지 않게.
    const auto work = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("hvd-chart-" + job.id + "-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
    work.createDirectory();
    const juce::ScopeGuard cleanUp { [&work] { work.deleteRecursively(); } };

    const auto stop = [&worker] { return worker.shouldStop(); };
    std::vector<float> left, right;
    auto sampleRate = 0.0;
    auto precise = false;
    juce::String note;

    // 1. 드럼 분리 도구가 있으면 드럼만 남긴 소리를 만든다.
    if (getUseSeparator() && isSeparatorInstalled())
    {
        juce::File drums, backing;
        note = separate (job, work, worker, drums, backing);

        if (note.isEmpty())
        {
            if (auto error = decodeStereo (drums, left, right, sampleRate, 1200.0, stop); error.isEmpty())
                precise = true;
            else
                note = error;
        }

        if (worker.shouldStop())
            return result;

        if (precise)
        {
            setStage (worker, ko ("반주 저장 중"));
            getChartsFolder().createDirectory();
            writeAsOgg (backing, getChartsFolder().getChildFile (job.id + ".backing.ogg"), stop);

            if (worker.shouldStop())
                return result;
        }
    }

    // 2. 없거나 실패했으면 완성곡에서 바로 받아 적는다.
    if (! precise)
    {
        setStage (worker, ko ("곡 읽는 중"));
        const auto error = decodeStereo (job.file, left, right, sampleRate, 1200.0, stop);

        if (worker.shouldStop())
            return result;

        if (error.isNotEmpty())
        {
            result.error = error;
            result.finished = true;
            return result;
        }
    }

    setStage (worker, ko ("받아 적는 중"));

    hvd::TranscribeOptions options;
    options.isolatedDrums = precise;
    const auto chart = hvd::transcribeDrums (left.data(), right.data(), left.size(), sampleRate, options, &worker.fraction, &worker.cancelled);

    if (worker.shouldStop())
        return result;

    result.finished = true;

    if (chart.notes.size() < 8)
    {
        result.error = ko ("드럼 소리를 거의 찾지 못했습니다");
        return result;
    }

    auto* header = new juce::DynamicObject();
    header->setProperty ("version", 1);
    header->setProperty ("file", job.file.getFullPathName());
    header->setProperty ("size", result.size);    // 색인이 없어졌을 때 이 채보가 지금 곡의 것인지 보는 데 쓴다
    header->setProperty ("title", job.title);
    header->setProperty ("method", precise ? "stem" : "mix");

    if (note.isNotEmpty())
        header->setProperty ("note", note);

    getChartsFolder().createDirectory();

    if (! writeChartFile (getChartsFolder().getChildFile (job.id + ".json"), chart, juce::var (header)))
    {
        result.error = ko ("채보 파일을 쓸 수 없습니다");
        return result;
    }

    summarise (chart, result.summary);
    result.summary.precise = precise;
    result.summary.note = note;
    return result;
}

juce::String ChartLibrary::separate (const Job& job, const juce::File& work, Worker& worker, juce::File& drums, juce::File& backing)
{
    setStage (worker, ko ("드럼 분리 준비 중"));

    if (auto error = separator.start (worker); error.isNotEmpty())
        return error;

    setStage (worker, ko ("곡 읽는 중"));
    const auto input = work.getChildFile ("input.wav");

    if (auto error = writeAsWav (job.file, input, [&worker] { return worker.shouldStop(); }); error.isNotEmpty())
        return error;

    drums = work.getChildFile ("drums.wav");
    backing = work.getChildFile ("backing.wav");
    return separator.separate (input, drums, backing, worker);
}
