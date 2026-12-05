#pragma once

#include <juce_core/juce_core.h>

#include <functional>
#include <map>
#include <optional>
#include <vector>

#include "Backups.h"
#include "core/Score.h"

/** 악보 파일들(<악보 폴더>/<파일 이름>.json)과 지금 고른 악보. 화면 스레드에서만 쓴다.

    목록에 보이는 이름은 파일 안의 "name"이고, 파일 이름은 처음 만들 때 정해져 그대로 간다 (킷, 키 배열과 같다).
    악보는 고칠 때마다 바로 저장하고, 바뀌기 전의 내용은 백업 규칙대로 남긴다 (FileBackups).
*/
class ScoreStore
{
public:
    ScoreStore (const juce::File& folderToUse, FileBackups& backupsToUse);

    juce::File getFolder() const                      { return folder; }

    /** 악보들의 파일 이름(확장자 없이), 이름 순. */
    juce::StringArray getNames() const;

    /** 파일 이름 → 파일 안의 이름. 읽지 못하면 파일 이름. */
    juce::String labelOf (const juce::String& name) const;

    /** 고르지 않고 악보 하나를 읽는다. 지금 고른 것이면 그것을 준다. 읽지 못하면 false. */
    bool read (const juce::String& name, hvd::Score& score) const;

    //==============================================================================
    /** 지금 고른 악보. 없으면 nullptr / 빈 글. */
    const hvd::Score* getCurrent() const noexcept     { return current.has_value() ? &*current : nullptr; }
    juce::String getCurrentName() const               { return currentName; }
    juce::File getCurrentFile() const                 { return currentName.isNotEmpty() ? fileOf (currentName) : juce::File(); }

    /** 고른 악보가 바뀌거나 그 내용이 바뀔 때마다 오른다. 화면과 자동연주가 다시 읽을 때를 안다. */
    std::uint32_t getSerial() const noexcept          { return serial; }

    /** 파일 이름으로 고른다. 빈 이름이면 고른 것을 푼다. 읽지 못하면 지금 것을 그대로 두고 이유를 돌려준다. */
    juce::String select (const juce::String& name);

    /** 새 악보를 파일로 저장하고 고른다. 파일 이름은 wantedName에서 만들고, 이미 있으면 번호를 붙인다. 실패하면 이유. */
    juce::String add (hvd::Score score, const juce::String& wantedName);

    /** 지금 악보를 새 이름으로 복사해 그것을 고른다. */
    juce::String duplicate (const juce::String& newName);

    /** 지금 악보의 내용을 고치고 저장한다. edit가 악보를 바꾼다. 저장하지 못하면 고치기 전으로 두고 이유를 돌려준다.
        edit가 아무것도 바꾸지 않았으면 저장하지 않고, 되돌릴 것으로도 남기지 않는다.
        group이 0이 아니면 같은 group으로 잇달아 고친 것은 되돌리기 한 번으로 묶인다 (받아 적는 동안 조금씩 더해지는 음표). */
    juce::String change (const std::function<void (hvd::Score&)>& edit, int group = 0);

    /** 고치기 전으로 되돌리기와 다시 하기 (change로 고친 것만, 200번까지). 다른 악보를 고르면 되돌릴 것이 없어진다. */
    bool canUndo() const noexcept                     { return ! undoStack.empty(); }
    bool canRedo() const noexcept                     { return ! redoStack.empty(); }
    juce::String undo();
    juce::String redo();

    /** 지금 악보 파일을 지운다 (지우기 전의 내용은 백업으로 남는다). 고른 것은 풀린다. */
    juce::String removeCurrent();

    /** 백업 하나로 지금 악보를 되돌린다. 되돌리기 전의 내용도 백업으로 남는다. */
    juce::String restore (const juce::File& backup);

    /** 밖에서 고친 파일을 다시 읽는다 (고른 악보의 파일이 바뀌었을 때만). 다시 읽었으면 true. */
    bool reloadIfChanged();

    //==============================================================================
    /** 그 곡에 이어진 악보의 파일 이름. 없으면 빈 글, 여럿이면 가장 최근에 고친 것.
        경로가 같거나(대소문자 무시), 파일 이름과 크기가 같으면(음악 폴더를 옮긴 곡) 그 곡의 악보다. */
    juce::String findForSong (const juce::File& song) const;

private:
    /** 목록에 쓰는 것만 파일 머리에서 읽어 둔다 (파일이 바뀌면 다시). */
    struct Info
    {
        juce::Time modified;
        juce::int64 size = -1;
        juce::String label, songFile;
        juce::int64 songSize = 0;
    };

    juce::File fileOf (const juce::String& name) const    { return folder.getChildFile (name + ".json"); }
    const Info& infoOf (const juce::String& name) const;
    juce::String save (const hvd::Score& score, const juce::File& file);
    void adopt (const juce::String& name, hvd::Score score);
    juce::String replaceCurrent (hvd::Score next);    // 지금 악보를 next로 바꿔 저장한다 (이전 내용은 백업으로)
    void clearHistory();

    const juce::File folder;
    FileBackups& backups;

    std::optional<hvd::Score> current;
    juce::String currentName;
    juce::String savedText;         // 지금 악보 파일에 마지막으로 쓴(읽은) 내용. 바뀌기 전의 것을 백업으로 남길 때 쓴다
    juce::Time savedTime;           // 그 파일의 수정 시각
    std::uint32_t serial = 0;
    std::vector<hvd::Score> undoStack, redoStack;    // 지금 악보를 고치기 전의 모습들, 되돌린 모습들
    int undoGroup = 0;                               // 되돌릴 것의 맨 위를 남긴 묶음 (0이면 묶지 않는다)

    mutable std::map<juce::String, Info> infos;
};
