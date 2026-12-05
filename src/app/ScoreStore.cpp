#include "ScoreStore.h"

#include "ScoreFile.h"
#include "Text.h"

namespace
{

constexpr std::size_t maxUndo = 200;

} // namespace

ScoreStore::ScoreStore (const juce::File& folderToUse, FileBackups& backupsToUse)
    : folder (folderToUse),
      backups (backupsToUse)
{
}

juce::StringArray ScoreStore::getNames() const
{
    juce::StringArray names;

    if (folder.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "*.json", juce::File::findFiles))
            names.add (entry.getFile().getFileNameWithoutExtension());

    names.sortNatural();
    return names;
}

const ScoreStore::Info& ScoreStore::infoOf (const juce::String& name) const
{
    const auto file = fileOf (name);
    auto& info = infos[name];

    if (info.size == file.getSize() && info.modified == file.getLastModificationTime())
        return info;

    info = {};
    info.size = file.getSize();
    info.modified = file.getLastModificationTime();
    info.label = name;

    // 음표는 읽지 않아도 된다. 파일의 머리("notes" 앞)만 잘라 객체 하나로 닫아 읽는다. 그렇게 안 읽히면 통째로 읽는다.
    juce::var head;
    const auto text = file.loadFileAsString();
    const auto notesAt = text.indexOf ("\"notes\"");

    const auto isObject = [] (const juce::var& value) { return value.getDynamicObject() != nullptr; };

    if (notesAt < 0 || juce::JSON::parse (text.substring (0, notesAt) + "\"notes\": [] }", head).failed() || ! isObject (head))
        if (juce::JSON::parse (text, head).failed() || ! isObject (head))
            return info;

    if (const auto label = head["name"].toString().trim(); label.isNotEmpty())
        info.label = label;

    info.songFile = head["song"]["file"].toString();
    info.songSize = static_cast<juce::int64> (head["song"]["size"]);
    return info;
}

juce::String ScoreStore::labelOf (const juce::String& name) const
{
    return infoOf (name).label;
}

bool ScoreStore::read (const juce::String& name, hvd::Score& score) const
{
    if (name.isEmpty())
        return false;

    if (name == currentName && current.has_value())
    {
        score = *current;
        return true;
    }

    return readScoreFile (fileOf (name), score);
}

//==============================================================================
void ScoreStore::adopt (const juce::String& name, hvd::Score score)
{
    current = std::move (score);
    currentName = name;
    savedText = fileOf (name).loadFileAsString();
    savedTime = fileOf (name).getLastModificationTime();
    ++serial;
}

void ScoreStore::clearHistory()
{
    undoStack.clear();
    redoStack.clear();
    undoGroup = 0;
}

juce::String ScoreStore::select (const juce::String& name)
{
    if (name.isEmpty())
    {
        if (current.has_value())
        {
            current.reset();
            currentName.clear();
            savedText.clear();
            clearHistory();
            ++serial;
        }

        return {};
    }

    hvd::Score score;

    if (! readScoreFile (fileOf (name), score))
        return ko ("악보를 읽지 못했습니다: ") + name + ".json";

    if (name != currentName)
        clearHistory();

    adopt (name, std::move (score));
    return {};
}

juce::String ScoreStore::save (const hvd::Score& score, const juce::File& file)
{
    if (! writeScoreFile (file, score))
        return ko ("악보를 저장하지 못했습니다: ") + file.getFileName();

    return {};
}

juce::String ScoreStore::add (hvd::Score score, const juce::String& wantedName)
{
    // 파일 이름으로 쓸 수 없는 글자는 뺀다. 이미 있는 이름이면 뒤에 번호를 붙인다.
    auto base = juce::File::createLegalFileName (wantedName.trim()).substring (0, 80).trim();

    if (base.isEmpty())
        base = ko ("악보");

    auto name = base;

    for (int number = 2; fileOf (name).exists(); ++number)
        name = base + " " + juce::String (number);

    if (score.name.empty())
        score.name = wantedName.trim().toStdString();

    score.sortNotes();

    if (const auto error = save (score, fileOf (name)); error.isNotEmpty())
        return error;

    clearHistory();
    adopt (name, std::move (score));
    return {};
}

juce::String ScoreStore::duplicate (const juce::String& newName)
{
    if (! current.has_value())
        return ko ("고른 악보가 없습니다");

    auto copy = *current;
    copy.name = newName.trim().toStdString();
    return add (std::move (copy), newName);
}

juce::String ScoreStore::replaceCurrent (hvd::Score next)
{
    const auto file = getCurrentFile();

    if (const auto error = save (next, file); error.isNotEmpty())
        return error;

    // 바뀌기 전의 내용을 남긴다 (잇달아 고칠 때는 처음 것 하나만: FileBackups의 20초 규칙).
    if (backups.isEnabled() && savedText.isNotEmpty())
        backups.keep (file, savedText);

    adopt (currentName, std::move (next));
    return {};
}

juce::String ScoreStore::change (const std::function<void (hvd::Score&)>& edit, int group)
{
    if (! current.has_value())
        return ko ("고른 악보가 없습니다");

    auto changed = *current;
    edit (changed);
    changed.sortNotes();

    // 바뀐 것이 없으면 그대로 둔다 (빈 자리를 눌렀을 때 등).
    if (scoreToJson (changed) == scoreToJson (*current))
        return {};

    auto before = *current;

    if (const auto error = replaceCurrent (std::move (changed)); error.isNotEmpty())
        return error;

    // 같은 묶음으로 잇달아 고친 것은 처음 고치기 전의 모습 하나만 남긴다.
    if (group == 0 || group != undoGroup || undoStack.empty())
    {
        undoStack.push_back (std::move (before));

        if (undoStack.size() > maxUndo)
            undoStack.erase (undoStack.begin());
    }

    undoGroup = group;
    redoStack.clear();
    return {};
}

juce::String ScoreStore::undo()
{
    if (! current.has_value() || undoStack.empty())
        return {};

    auto now = *current;

    if (const auto error = replaceCurrent (undoStack.back()); error.isNotEmpty())
        return error;

    undoStack.pop_back();
    redoStack.push_back (std::move (now));
    undoGroup = 0;
    return {};
}

juce::String ScoreStore::redo()
{
    if (! current.has_value() || redoStack.empty())
        return {};

    auto now = *current;

    if (const auto error = replaceCurrent (redoStack.back()); error.isNotEmpty())
        return error;

    redoStack.pop_back();
    undoStack.push_back (std::move (now));
    undoGroup = 0;
    return {};
}

juce::String ScoreStore::removeCurrent()
{
    if (! current.has_value())
        return ko ("고른 악보가 없습니다");

    const auto file = getCurrentFile();

    if (backups.isEnabled() && savedText.isNotEmpty())
        backups.keep (file, savedText, true);

    if (! file.deleteFile())
        return ko ("악보를 지우지 못했습니다: ") + file.getFileName();

    infos.erase (currentName);
    return select ({});
}

juce::String ScoreStore::restore (const juce::File& backup)
{
    if (! current.has_value())
        return ko ("고른 악보가 없습니다");

    hvd::Score score;

    if (! readScoreFile (backup, score))
        return ko ("백업을 읽지 못했습니다: ") + backup.getFileName();

    const auto file = getCurrentFile();

    // 되돌리기 전의 상태도 남긴다. 방금 남긴 백업이 있어도 남겨서, 되돌린 것을 다시 되돌릴 수 있게 한다.
    if (backups.isEnabled() && savedText.isNotEmpty())
        backups.keep (file, savedText, true);

    if (! backup.copyFileTo (file))
        return ko ("백업을 복사하지 못했습니다: ") + file.getFileName();

    clearHistory();
    adopt (currentName, std::move (score));
    return {};
}

bool ScoreStore::reloadIfChanged()
{
    if (! current.has_value())
        return false;

    const auto file = getCurrentFile();

    if (! file.existsAsFile() || file.getLastModificationTime() == savedTime)
        return false;

    hvd::Score score;

    if (! readScoreFile (file, score))
    {
        savedTime = file.getLastModificationTime();    // 깨진 파일을 거듭 읽지 않는다. 고쳐지면 시각이 또 바뀐다
        return false;
    }

    if (backups.isEnabled() && savedText.isNotEmpty() && savedText != file.loadFileAsString())
        backups.keep (file, savedText);

    clearHistory();
    adopt (currentName, std::move (score));
    return true;
}

//==============================================================================
juce::String ScoreStore::findForSong (const juce::File& song) const
{
    if (song == juce::File())
        return {};

    const auto path = song.getFullPathName();
    const auto fileName = song.getFileName();
    const auto size = song.getSize();
    juce::String best;
    juce::Time bestTime;

    for (const auto& name : getNames())
    {
        const auto& info = infoOf (name);

        if (info.songFile.isEmpty())
            continue;

        const auto samePath = info.songFile.equalsIgnoreCase (path);
        const auto movedSong = size > 0 && info.songSize == size && juce::File::createFileWithoutCheckingPath (info.songFile).getFileName().equalsIgnoreCase (fileName);

        if ((samePath || movedSong) && (best.isEmpty() || info.modified > bestTime))
        {
            best = name;
            bestTime = info.modified;
        }
    }

    return best;
}
