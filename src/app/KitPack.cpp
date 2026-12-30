#include "KitPack.h"

#include <map>
#include <set>
#include <vector>

#include "Text.h"

namespace
{

/** 킷 하나를 묶는 동안의 이름표. ZIP 안의 이름(킷 폴더에서의 경로)과 넣을 파일을 안다. */
class Packer
{
public:
    explicit Packer (const juce::File& folder) : kitFolder (folder)
    {
        for (const auto& entry : juce::RangedDirectoryIterator (kitFolder, true, "*", juce::File::findFiles))
            add (entry.getFile(), slashed (entry.getFile().getRelativePathFrom (kitFolder)));
    }

    struct Entry
    {
        juce::File file;
        juce::String name;
    };

    const std::vector<Entry>& getEntries() const noexcept    { return entries; }

    /** 패드가 쓰는 샘플 목록. 폴더 밖의 파일이면 넣고, 목록의 경로를 ZIP 안의 이름으로 바꾼다. */
    void useSamples (const juce::var& list)
    {
        forEachOutside (list, [this] (juce::var& path, const juce::File& file)
        {
            if (const auto found = outside.find (file.getFullPathName()); found != outside.end())
            {
                path = found->second;
                return;
            }

            if (! file.existsAsFile())
                return;    // 원래 없던 파일. 경로를 그대로 둔다

            const auto name = freeName (nameFor (file));
            add (file, name);
            addCreditsFor (file);
            outside[file.getFullPathName()] = name;
            path = name;
        });
    }

    /** 모아 둔 소리 하나. 샘플이 모두 ZIP에 있으면 경로를 맞추고 true, 하나라도 없으면 false. */
    bool keepSound (const juce::var& sound)
    {
        auto whole = true;

        forEachSampleList (sound, [&] (const juce::var& list)
        {
            forEachOutside (list, [&] (juce::var& path, const juce::File& file)
            {
                if (const auto found = outside.find (file.getFullPathName()); found != outside.end())
                    path = found->second;
                else
                    whole = false;
            });
        });

        return whole;
    }

    /** "layers"가 있으면 레이어마다의 샘플 목록, 없으면 "samples" (KitLoader가 읽는 순서와 같다). */
    template <typename Function>
    static void forEachSampleList (const juce::var& owner, Function&& function)
    {
        if (const auto* layers = owner["layers"].getArray())
            for (const auto& layer : *layers)
                function (layer["samples"]);
        else
            function (owner["samples"]);
    }

private:
    static juce::String slashed (const juce::String& path)    { return path.replaceCharacter ('\\', '/'); }

    void add (const juce::File& file, const juce::String& name)
    {
        entries.push_back ({ file, name });
        names.insert (name.toLowerCase());
    }

    template <typename Function>
    void forEachOutside (const juce::var& list, Function&& function) const
    {
        if (auto* paths = list.getArray())
            for (auto& path : *paths)
                if (const auto file = kitFolder.getChildFile (path.toString()); ! file.isAChildOf (kitFolder))
                    function (path, file);
    }

    /** 다른 킷의 파일이면 그 킷의 폴더. 아니면 빈 파일. */
    juce::File ownerKitOf (const juce::File& file) const
    {
        const auto kits = kitFolder.getParentDirectory();

        if (! file.isAChildOf (kits))
            return {};

        return kits.getChildFile (slashed (file.getRelativePathFrom (kits)).upToFirstOccurrenceOf ("/", false, false));
    }

    /** 다른 킷의 파일은 그 킷에서의 자리 그대로, 그 밖의 파일은 samples 바로 아래. PC의 폴더 이름은 남기지 않는다. */
    juce::String nameFor (const juce::File& file) const
    {
        if (const auto owner = ownerKitOf (file); owner.isDirectory())
            return slashed (file.getRelativePathFrom (owner));

        return "samples/" + file.getFileName();
    }

    /** 이미 쓴 이름이면 번호를 붙인다. */
    juce::String freeName (const juce::String& wanted) const
    {
        const auto dot = wanted.lastIndexOfChar ('.');
        const auto stem = dot > 0 ? wanted.substring (0, dot) : wanted;
        const auto extension = dot > 0 ? wanted.substring (dot) : juce::String();
        auto name = wanted;

        for (int number = 2; names.count (name.toLowerCase()) != 0; ++number)
            name = stem + "-" + juce::String (number) + extension;

        return name;
    }

    void addCreditsFor (const juce::File& sample)
    {
        const auto owner = ownerKitOf (sample);

        if (owner == juce::File() || ! credited.insert (owner.getFullPathName()).second)
            return;

        if (const auto credits = owner.getChildFile ("CREDITS.txt"); credits.existsAsFile())
            add (credits, freeName ("CREDITS.txt"));
    }

    const juce::File kitFolder;
    std::vector<Entry> entries;
    std::set<juce::String> names;                     // 소문자로 (Windows는 대소문자를 가리지 않는다)
    std::map<juce::String, juce::String> outside;     // 폴더 밖의 파일 → ZIP 안의 이름
    std::set<juce::String> credited;
};

} // namespace

juce::String packKit (const juce::File& kitFolder, const juce::File& zipFile)
{
    const auto kitFile = kitFolder.getChildFile ("kit.json");
    juce::var kit;

    if (const auto read = juce::JSON::parse (kitFile.loadFileAsString(), kit); read.failed())
        return ko ("kit.json 형식 오류: ") + read.getErrorMessage();

    Packer packer (kitFolder);
    const auto numOwnFiles = packer.getEntries().size();

    if (const auto* pads = kit["pads"].getArray())
    {
        // 모든 패드가 쓰는 샘플을 먼저 넣는다. 그래야 다른 패드가 쓰는 소리도 목록에 남는다.
        for (const auto& pad : *pads)
            Packer::forEachSampleList (pad, [&] (const juce::var& list) { packer.useSamples (list); });

        for (const auto& pad : *pads)
            if (auto* sounds = pad["sounds"].getArray())
            {
                sounds->removeIf ([&] (const juce::var& sound) { return ! packer.keepSound (sound); });

                if (sounds->isEmpty())
                    pad.getDynamicObject()->removeProperty ("sounds");
            }
    }

    juce::ZipFile::Builder builder;
    const auto prefix = kitFolder.getFileName() + "/";
    const auto withOutside = packer.getEntries().size() > numOwnFiles;

    for (const auto& entry : packer.getEntries())
    {
        // 샘플(FLAC, MP3 등)은 이미 압축돼 있으므로 다시 압축하지 않는다.
        const auto level = entry.file.hasFileExtension ("json;txt;wav;aif;aiff") ? 6 : 0;

        if (withOutside && entry.file == kitFile)
        {
            const auto text = juce::JSON::toString (kit) + "\n";
            builder.addEntry (new juce::MemoryInputStream (text.toRawUTF8(), text.getNumBytesAsUTF8(), true), level,
                              prefix + entry.name, kitFile.getLastModificationTime());
        }
        else
        {
            builder.addFile (entry.file, level, prefix + entry.name);
        }
    }

    zipFile.deleteFile();
    juce::FileOutputStream stream (zipFile);

    if (! stream.openedOk() || ! builder.writeToStream (stream, nullptr))
        return ko ("파일을 쓰지 못했습니다: ") + zipFile.getFullPathName();

    return {};
}
