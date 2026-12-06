// Session의 킷, 패드 값, 이펙트, 키 배열, 백업 (Session.h).

#include "Session.h"

#include <algorithm>
#include <utility>

#include "Documents.h"
#include "Json.h"
#include "KeymapLoader.h"
#include "KitLoader.h"
#include "Text.h"

namespace
{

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
    if (kitCopier.isBusy())
        return ko ("킷을 복제하는 중입니다");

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

juce::String Session::startKitCopy (const juce::String& newName)
{
    if (kitCopier.isBusy())
        return ko ("킷을 복제하는 중입니다");

    const auto folderName = toFileName (newName);

    if (folderName.isEmpty())
        return ko ("이름을 적어 주세요");

    if (getKitsFolder().getChildFile (folderName).exists())
        return ko ("같은 이름의 킷이 이미 있습니다: ") + folderName;

    // duplicateKit과 같이 숨긴 폴더에 다 복사한 뒤 이름을 바꾼다 (도중에 꺼져도 반쯤 복사된 킷이 목록에 나오지 않는다).
    const auto copying = getKitsFolder().getChildFile (".copying");
    copying.deleteRecursively();

    if (! copying.createDirectory() || ! kitCopier.start (kitFolder, copying))
        return ko ("킷 폴더를 복사하지 못했습니다");

    kitCopyName = newName.trim();
    kitCopyFolder = folderName;
    kitCopySource = kitFolder.getFileName();
    sendChangeMessage();
    return {};
}

void Session::finishKitCopy()
{
    const auto result = kitCopier.takeResult();

    if (! result.has_value())
        return;

    const auto copying = getKitsFolder().getChildFile (".copying");
    const auto target = getKitsFolder().getChildFile (kitCopyFolder);

    if (result->cancelled)
    {
        copying.deleteRecursively();
        sendChangeMessage();
        return;
    }

    auto error = result->error;

    if (error.isEmpty())
    {
        KitDocument copy;

        if (copy.load (copying.getChildFile ("kit.json")))
        {
            copy.setName (kitCopyName);
            copy.save();
        }

        if (target.exists() || ! copying.moveFileTo (target))
            error = ko ("킷 폴더를 옮기지 못했습니다");
    }

    // 킷은 바꾸지 않는다 (복사하는 동안 연주하고 있을 수 있다). 바꾸기는 알림을 받은 화면이 정한다.
    // 킷 목록만 늘었다고 알린다 (documentsSerial을 올리면 연주 화면이 그림을 다시 만든다).
    if (error.isNotEmpty())
        copying.deleteRecursively();
    else
        ++kitListSerial;

    kitCopyNotice = error.isEmpty() ? KitCopyNotice { kitCopyName, true, kitCopyFolder, kitCopySource } : KitCopyNotice { error, false, {}, {} };
    sendChangeMessage();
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

void Session::allSoundOff()
{
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::allSoundOff;
    engine.postFromControl (command);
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
// 화면 안 되돌리기 · 다시 (DocumentBar)
juce::String Session::replaceKitText (const juce::String& text)
{
    const auto file = getKitFile();

    // 줄바꿈은 받은 글 그대로 둔다 (기억해 둔 파일 내용이다).
    if (! file.replaceWithText (text, false, false, nullptr))
        return ko ("킷 파일을 쓰지 못했습니다: ") + file.getFileName();

    noteContent (file, rememberedKit);    // 바뀌기 전 내용은 보통 규칙대로 백업에 남는다
    kitEdited = false;
    reloadKit();
    return {};
}

juce::String Session::replaceKeymapText (const juce::String& text)
{
    if (! keymapFile.replaceWithText (text, false, false, nullptr))
        return ko ("키 배열 파일을 쓰지 못했습니다: ") + keymapFile.getFileName();

    noteContent (keymapFile, rememberedKeymap);
    keymapEdited = false;
    reloadKeymap();
    return {};
}

void Session::flushKitEdit()
{
    if (kitEdited)
        saveKit (false);
}

void Session::flushKeymapEdit()
{
    if (std::exchange (keymapEdited, false))
        saveKeymap();
}
