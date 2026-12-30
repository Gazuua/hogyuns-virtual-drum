#include "KitCopier.h"

#include <filesystem>
#include <system_error>
#include <vector>

#include "Text.h"

namespace
{

/** 소리 파일이면 to를 from과 같은 파일로 만든다 (하드 링크). kit.json처럼 고쳐 쓰는 파일은 링크하지 않는다. */
bool shareSample (const juce::File& from, const juce::File& to)
{
    if (! from.hasFileExtension ("flac;wav;aif;aiff;ogg;mp3"))
        return false;

    const auto pathOf = [] (const juce::File& file) { return std::filesystem::path (file.getFullPathName().toWideCharPointer()); };
    std::error_code error;
    std::filesystem::create_hard_link (pathOf (from), pathOf (to), error);
    return ! error;
}

} // namespace

KitCopier::~KitCopier()
{
    cancel();

    if (thread.joinable())
        thread.join();
}

bool KitCopier::start (const juce::File& from, const juce::File& to)
{
    if (busy.load())
        return false;

    if (thread.joinable())
        thread.join();

    busy.store (true);
    finished.store (false);
    cancelled.store (false);
    progress.store (0.0f);
    result = {};
    thread = std::thread ([this, from, to] { run (from, to); });
    return true;
}

std::optional<KitCopier::Result> KitCopier::takeResult()
{
    if (! busy.load() || ! finished.load())
        return std::nullopt;

    if (thread.joinable())
        thread.join();

    busy.store (false);
    return result;
}

void KitCopier::run (juce::File from, juce::File to)
{
    // 먼저 파일과 크기를 센다 (진행을 크기로 센다: 샘플 몇 개가 거의 전부다).
    std::vector<juce::File> files;
    juce::int64 total = 0, done = 0;

    for (const auto& entry : juce::RangedDirectoryIterator (from, true, "*", juce::File::findFiles))
    {
        files.push_back (entry.getFile());
        total += entry.getFileSize();
    }

    for (const auto& file : files)
    {
        if (cancelled.load())
        {
            result.cancelled = true;
            break;
        }

        const auto target = to.getChildFile (file.getRelativePathFrom (from));

        if (! target.getParentDirectory().createDirectory() || ! (shareSample (file, target) || file.copyFileTo (target)))
        {
            result.error = ko ("파일을 복사하지 못했습니다: ") + file.getFileName();
            break;
        }

        done += file.getSize();
        progress.store (total > 0 ? static_cast<float> (static_cast<double> (done) / static_cast<double> (total)) : 1.0f);
    }

    finished.store (true);
}
