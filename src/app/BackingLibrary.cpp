#include "BackingLibrary.h"

#include <atomic>

#include "MusicFile.h"
#include "Text.h"

namespace
{

constexpr const char* backingSuffix = ".backing.ogg";
constexpr juce::uint32 cleanUpAfterMs = 5000;     // 켜고 이만큼 뒤에 지난 실행이 남긴 임시 파일을 치운다
constexpr juce::uint32 saveRetryMs = 30000;       // index.json을 저장하지 못했을 때 다시 해 보는 간격

/** 읽지 못한 index.json을 남겨 둔다. 같은 파일(수정 시각이 같은 것)은 한 번만 남긴다. */
juce::File keepBrokenCopy (const juce::File& file)
{
    const auto copy = file.getSiblingFile ("index.broken-" + file.getLastModificationTime().formatted ("%Y%m%d-%H%M%S") + ".json");

    if (! copy.existsAsFile())
        file.copyFileTo (copy);

    return copy;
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
/** 반주를 만드는 스레드. 하나를 켜 두고 곡이 오면 만든다. 켠 뒤 일이 없을 때 지난 실행이 남긴 임시 파일을 한 번 치운다. */
class BackingLibrary::Worker final : public juce::Thread,
                                      public DrumSeparator::Caller
{
public:
    explicit Worker (BackingLibrary& ownerToUse) : juce::Thread ("HVD backing"), owner (ownerToUse) {}

    void run() override    { owner.workerLoop (*this); }

    bool shouldStop() const noexcept override
    {
        return cancelled.load (std::memory_order_relaxed) || threadShouldExit();
    }

    void pause (int milliseconds) override                 { wait (milliseconds); }
    void setStage (const juce::String& stage) override     { owner.setStage (*this, stage); }
    void setFraction (float value) override                { fraction.store (value, std::memory_order_relaxed); }

    BackingLibrary& owner;
    std::atomic<bool> cancelled { false };    // 지금 하는 곡을 그만둬야 하는지
    std::atomic<float> fraction { 0.0f };     // 지금 단계의 진행 정도
};

//==============================================================================
BackingLibrary::BackingLibrary (const juce::File& dataRoot, const juce::File& folderToUse)
    : folder (folderToUse != juce::File() ? folderToUse : dataRoot.getChildFile ("backings")),
      createdMs (juce::Time::getMillisecondCounter()),
      separator (dataRoot)
{
}

BackingLibrary::~BackingLibrary()
{
    if (worker != nullptr)
    {
        cancel();
        worker->signalThreadShouldExit();
        worker->notify();
        worker->stopThread (8000);
    }

    separator.stop();

    // 다 만들었지만 아직 적지 않은 반주도 색인에 남긴다 (끌 때).
    applyFinished();
    saveIndex();
}

juce::String BackingLibrary::makeId (const juce::File& songFile)
{
    return juce::String::toHexString (songFile.getFullPathName().toLowerCase().hashCode64());
}

juce::String BackingLibrary::backingIdOf (const juce::File& file)
{
    const auto name = file.getFileName();
    return name.endsWithIgnoreCase (backingSuffix) ? name.dropLastCharacters (juce::String (backingSuffix).length()) : juce::String();
}

juce::String BackingLibrary::keyOf (const juce::String& path, juce::int64 size)
{
    return path.fromLastOccurrenceOf ("\\", false, false).fromLastOccurrenceOf ("/", false, false).toLowerCase() + "|" + juce::String (size);
}

//==============================================================================
BackingLibrary::IndexRead BackingLibrary::readIndexFile (const juce::File& file, std::map<juce::String, Entry>& entries)
{
    // 다른 프로세스가 새 파일로 바꿔 넣는 순간에는 열리지 않을 수 있어 몇 번 다시 해 본다.
    for (int attempt = 0;; ++attempt)
    {
        if (! file.existsAsFile())
            return IndexRead::missing;

        if (juce::FileInputStream stream (file); stream.openedOk())
        {
            juce::var parsed;

            if (juce::JSON::parse (stream.readEntireStreamAsString(), parsed).failed() || ! parsed.isObject())
                return IndexRead::broken;

            entries.clear();

            // 아는 항목만 읽는다. 리듬 게임 때의 색인에는 별점, 노트 수, 최고 기록 등이 더 있다.
            if (const auto* object = parsed.getDynamicObject())
            {
                for (const auto& property : object->getProperties())
                {
                    if (! property.value.isObject())
                        continue;

                    Entry entry;
                    entry.file = property.value["file"].toString();
                    entry.size = static_cast<juce::int64> (property.value["size"]);
                    entry.tempo = static_cast<double> (property.value["tempo"]);
                    entry.chart = property.value["chart"].toString();
                    entries[property.name.toString()] = std::move (entry);
                }
            }

            return IndexRead::ok;
        }

        if (attempt >= 3)
            return IndexRead::busy;

        juce::Thread::sleep (30);
    }
}

const std::map<juce::String, BackingLibrary::Entry>& BackingLibrary::getIndex() const
{
    if (! indexLoaded)
    {
        std::map<juce::String, Entry> disk;

        switch (readIndexFile (getIndexFile(), disk))
        {
            case IndexRead::ok:
                // 아직 저장하지 않은 내 변경은 그대로 둔다.
                for (const auto& id : dirty)
                    if (const auto mine = index.find (id); mine != index.end())
                        disk[id] = mine->second;

                index = std::move (disk);
                indexLoaded = true;
                byNameAndSize.clear();
                tableMade = false;
                break;

            case IndexRead::broken:
                noteBrokenIndex();
                indexLoaded = true;    // 빈 색인으로 이어 간다. 다음 저장이 새 파일을 쓴다
                break;

            case IndexRead::missing:
                indexLoaded = true;
                break;

            case IndexRead::busy:
                break;                 // 다음에 다시 읽는다
        }
    }

    return index;
}

const BackingLibrary::Entry* BackingLibrary::findEntry (const juce::String& id) const
{
    const auto& entries = getIndex();
    const auto found = entries.find (id);
    return found != entries.end() ? &found->second : nullptr;
}

void BackingLibrary::setEntry (const juce::String& id, const Entry& entry) const
{
    getIndex();    // 읽기 전이면 읽어 둔다 (읽으면서 이 항목을 덮지 않게)
    index[id] = entry;
    dirty.insert (id);

    if (tableMade && entry.file.isNotEmpty())
        byNameAndSize[keyOf (entry.file, entry.size)].addIfNotAlreadyThere (id);
}

void BackingLibrary::noteBrokenIndex() const
{
    const auto copy = keepBrokenCopy (getIndexFile());
    indexProblem = ko ("반주 목록 파일(index.json)을 읽지 못해 새로 만듭니다. 원래 파일은 ") + copy.getFileName() + ko ("로 남겼습니다.");
}

juce::String BackingLibrary::takeIndexProblem()
{
    return std::exchange (indexProblem, {});
}

bool BackingLibrary::saveIndex()
{
    if (dirty.empty())
        return true;

    lastSaveAttemptMs = juce::Time::getMillisecondCounter();
    lastSaveFailed = true;

    // 또 하나 켠 프로그램이 그사이 쓴 것을 지우지 않게, 디스크의 것을 다시 읽어 내가 바꾼 항목만 얹는다.
    std::map<juce::String, Entry> merged;
    const auto read = readIndexFile (getIndexFile(), merged);

    if (read == IndexRead::busy)
        return false;

    if (read == IndexRead::broken)
        noteBrokenIndex();

    if (read != IndexRead::ok)
        merged = index;

    for (const auto& id : dirty)
        if (const auto mine = index.find (id); mine != index.end())
            merged[id] = mine->second;

    auto* root = new juce::DynamicObject();
    const juce::var json (root);

    for (const auto& [id, entry] : merged)
    {
        auto* item = new juce::DynamicObject();
        item->setProperty ("file", entry.file);
        item->setProperty ("size", entry.size);

        if (entry.tempo > 0.0)
            item->setProperty ("tempo", entry.tempo);

        if (entry.chart.isNotEmpty())
            item->setProperty ("chart", entry.chart);

        root->setProperty (id, juce::var (item));
    }

    folder.createDirectory();

    if (! getIndexFile().replaceWithText (juce::JSON::toString (json, false, 4)))
        return false;

    index = std::move (merged);
    indexLoaded = true;
    byNameAndSize.clear();
    tableMade = false;
    dirty.clear();
    lastSaveFailed = false;
    return true;
}

//==============================================================================
juce::File BackingLibrary::getBackingFile (const juce::File& songFile) const
{
    if (songFile == juce::File())
        return {};

    const auto id = makeId (songFile);

    if (const auto own = fileOf (id); own.existsAsFile())
        return own;

    // 옮기기 전의 반주를 쓰는 곡
    auto tempo = 0.0;

    if (const auto* known = findEntry (id))
    {
        if (known->chart.isNotEmpty())
            if (const auto earlier = fileOf (known->chart); earlier.existsAsFile())
                return earlier;

        tempo = known->tempo;
    }

    // 음악 폴더를 옮긴 곡: 색인에서 파일 이름과 크기가 같은 곡의 반주를 쓴다.
    const auto size = songFile.getSize();

    if (size <= 0)
        return {};

    if (! tableMade)
    {
        for (const auto& [key, entry] : getIndex())
            if (entry.file.isNotEmpty())
                byNameAndSize[keyOf (entry.file, entry.size)].add (key);

        tableMade = true;
    }

    const auto same = byNameAndSize.find (keyOf (songFile.getFullPathName(), size));

    if (same == byNameAndSize.end())
        return {};

    const auto candidates = same->second;    // 아래에서 색인을 읽다가 표가 다시 만들어질 수 있어 베껴 둔다
    juce::String backingId;

    for (const auto& key : candidates)
    {
        const auto* candidate = findEntry (key);

        if (candidate == nullptr)
            continue;

        const auto candidateId = candidate->chart.isNotEmpty() ? candidate->chart : key;

        if (! fileOf (candidateId).existsAsFile())
            continue;

        // 이름과 크기가 같은 다른 곡의 반주가 또 있으면 어느 것인지 모르므로 잇지 않는다.
        if (backingId.isNotEmpty() && candidateId != backingId)
            return {};

        backingId = candidateId;

        if (tempo <= 0.0)
            tempo = candidate->tempo;
    }

    if (backingId.isEmpty())
        return {};

    // 반주 파일은 그대로 두고 새 항목이 옛 반주를 가리키게 한다 (연주 로그의 옛 경로로도 원곡을 찾을 수 있게).
    Entry moved;
    moved.file = songFile.getFullPathName();
    moved.size = size;
    moved.tempo = tempo;
    moved.chart = backingId;
    setEntry (id, moved);
    return fileOf (backingId);
}

juce::File BackingLibrary::getOriginalFile (const juce::File& file) const
{
    const auto id = backingIdOf (file);

    if (id.isEmpty())
        return file;

    // 색인에 그 곡의 원래 경로가 있다. 원곡 파일이 지금 없어도 이름은 쓸 수 있다.
    const auto* entry = findEntry (id);
    return entry != nullptr && juce::File::isAbsolutePath (entry->file) ? juce::File (entry->file) : file;
}

float BackingLibrary::getTempoHint (const juce::File& songFile) const
{
    const auto backingId = backingIdOf (songFile);
    const auto* entry = findEntry (backingId.isNotEmpty() ? backingId : makeId (songFile));
    return entry != nullptr ? static_cast<float> (entry->tempo) : 0.0f;
}

juce::File BackingLibrary::locateIn (const juce::File& backingsFolder, const juce::File& file)
{
    if (file == juce::File() || file.existsAsFile() || backingIdOf (file).isEmpty())
        return file;

    const auto here = backingsFolder.getChildFile (file.getFileName());
    return here.existsAsFile() ? here : file;
}

void BackingLibrary::removeLeftovers (const juce::File& tempFolder, const juce::File& backingsFolder, juce::Time changedBefore)
{
    juce::Array<juce::File> stale;

    // 반주를 만들던 임시 폴더(곡마다 WAV 수백 MB)와 드럼 분리 도구의 큐 폴더. 안의 파일이 바뀐 때도 본다.
    if (tempFolder.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator (tempFolder, false, "hvd-backing-*;hvd-chart-*;hvd-separator-*", juce::File::findDirectories))
            if (lastChangeIn (entry.getFile()) < changedBefore)
                stale.add (entry.getFile());

    // 쓰다 만 반주 파일
    if (backingsFolder.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator (backingsFolder, false, "*.part", juce::File::findFiles))
            if (entry.getModificationTime() < changedBefore)
                stale.add (entry.getFile());

    for (const auto& file : stale)
        file.deleteRecursively();
}

//==============================================================================
void BackingLibrary::startWorker()
{
    if (worker != nullptr)
        return;

    // 분리 앞뒤의 일(곡 풀기, OGG로 쓰기)이 CPU를 쓰므로 화면보다 낮은 우선순위로 돈다.
    worker = std::make_unique<Worker> (*this);
    worker->startThread (juce::Thread::Priority::low);
}

void BackingLibrary::makeBacking (const juce::File& songFile)
{
    {
        const juce::ScopedLock scope (lock);

        if (progress.running)
            return;

        waiting = songFile;
        progress = {};
        progress.running = true;
        progress.song = songFile;
    }

    startWorker();
    worker->notify();
}

void BackingLibrary::cancel()
{
    const juce::ScopedLock scope (lock);

    // 스레드가 아직 집지 않은 곡은 여기서 거둔다. 만들던 곡은 스레드가 그만두며 running을 내린다.
    if (waiting.has_value())
    {
        waiting.reset();
        progress = {};
    }
    else if (worker != nullptr && progress.running)
    {
        worker->cancelled.store (true, std::memory_order_relaxed);
    }
}

BackingLibrary::Progress BackingLibrary::getProgress() const
{
    const juce::ScopedLock scope (lock);
    auto copy = progress;
    copy.fraction = worker != nullptr && copy.running ? worker->fraction.load (std::memory_order_relaxed) : 0.0f;
    return copy;
}

void BackingLibrary::setStage (Worker& thread, const juce::String& stage)
{
    const juce::ScopedLock scope (lock);
    progress.stage = stage;
    thread.fraction.store (0.0f, std::memory_order_relaxed);
}

juce::String BackingLibrary::takeResult (juce::File& song)
{
    const auto result = std::exchange (lastResult, std::nullopt);
    song = result.has_value() ? result->song : juce::File();
    return result.has_value() ? result->error : juce::String();
}

void BackingLibrary::poll()
{
    // 켜고 몇 초 뒤에 스레드를 띄워 지난 실행이 남긴 임시 파일을 치운다 (켜는 동안의 디스크 읽기와 겹치지 않게).
    if (worker == nullptr && juce::Time::getMillisecondCounter() - createdMs >= cleanUpAfterMs)
        startWorker();

    const auto running = applyFinished();

    // 저장하지 못했으면 조금 뒤에 다시 한다 (그동안 바뀐 것은 메모리에 있고, 끌 때도 저장한다).
    if (! dirty.empty() && (! lastSaveFailed || juce::Time::getMillisecondCounter() - lastSaveAttemptMs >= saveRetryMs))
        saveIndex();

    // 끝났거나 그만뒀으면 알린다.
    if (std::exchange (wasRunning, running) && ! running)
        sendChangeMessage();
}

bool BackingLibrary::applyFinished()
{
    std::optional<Result> result;
    auto running = false;

    // 스레드는 결과를 내놓으며 running을 내린다. 둘을 함께 봐야 결과보다 알림이 앞서지 않는다.
    {
        const juce::ScopedLock scope (lock);
        result = std::exchange (finished, std::nullopt);
        running = progress.running;
    }

    if (! result.has_value())
        return running;

    if (result->error.isEmpty())
    {
        // 원래 경로와 크기를 적는다. 알고 있던 템포는 둔다. 이제 제 반주가 있으니 옮기기 전 반주를 가리키던 것은 지운다.
        Entry entry;

        if (const auto* known = findEntry (result->id))
            entry = *known;

        entry.file = result->song.getFullPathName();
        entry.size = result->size;
        entry.chart = {};
        setEntry (result->id, entry);
    }

    lastResult = std::move (result);
    wasRunning = true;    // 두 poll() 사이에 시작해 끝났어도 알린다
    return running;
}

//==============================================================================
void BackingLibrary::workerLoop (Worker& thread)
{
    auto cleaned = false;

    while (! thread.threadShouldExit())
    {
        std::optional<juce::File> song;

        {
            const juce::ScopedLock scope (lock);
            song = std::exchange (waiting, std::nullopt);

            if (song.has_value())
                thread.cancelled.store (false, std::memory_order_relaxed);
        }

        if (! song.has_value())
        {
            // 한 시간 넘게 안 바뀐 것만 지워, 함께 도는 다른 프로그램의 것은 건드리지 않는다.
            if (! std::exchange (cleaned, true))
                removeLeftovers (juce::File::getSpecialLocation (juce::File::tempDirectory), folder,
                                 juce::Time::getCurrentTime() - juce::RelativeTime::hours (1.0));
            else
                thread.wait (-1);

            continue;
        }

        auto result = process (*song, thread);

        const juce::ScopedLock scope (lock);
        thread.fraction.store (0.0f, std::memory_order_relaxed);
        progress = {};

        if (result.finished)
            finished = std::move (result);
    }
}

BackingLibrary::Result BackingLibrary::process (const juce::File& song, Worker& thread)
{
    Result result;
    result.song = song;
    result.id = makeId (song);
    result.size = song.getSize();

    // 멈추라고 해서 생긴 오류는 결과로 남기지 않는다.
    const auto failed = [&result, &thread] (const juce::String& error)
    {
        result.error = error;
        result.finished = ! thread.shouldStop();
        return result;
    };

    if (! separator.isInstalled())
        return failed (ko ("드럼 분리 도구가 설치돼 있지 않습니다"));

    // 임시 폴더는 일마다 따로 짓는다. 같은 곡을 또 하나 켠 프로그램이 함께 만들어도 부딪히지 않게.
    const auto work = juce::File::getSpecialLocation (juce::File::tempDirectory)
                          .getChildFile ("hvd-backing-" + result.id + "-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
    work.createDirectory();
    const juce::ScopeGuard cleanUp { [&work] { work.deleteRecursively(); } };

    const auto stop = [&thread] { return thread.shouldStop(); };

    setStage (thread, ko ("드럼 분리 준비 중"));

    if (auto error = separator.start (thread); error.isNotEmpty())
        return failed (error);

    setStage (thread, ko ("곡 읽는 중"));
    const auto input = work.getChildFile ("input.wav");

    if (auto error = writeAsWav (song, input, stop); error.isNotEmpty())
        return failed (error);

    // 도구는 드럼만 남긴 소리도 함께 쓴다. 여기서는 나머지(반주)만 쓴다.
    const auto backing = work.getChildFile ("backing.wav");

    if (auto error = separator.separate (input, work.getChildFile ("drums.wav"), backing, thread); error.isNotEmpty())
        return failed (error);

    if (thread.shouldStop())
        return result;

    setStage (thread, ko ("반주 저장 중"));
    folder.createDirectory();

    if (! writeAsOgg (backing, fileOf (result.id), stop))
        return failed (ko ("반주 파일을 쓰지 못했습니다"));

    result.finished = true;
    return result;
}
