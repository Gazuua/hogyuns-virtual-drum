#pragma once

#include <functional>
#include <vector>

#include "Backups.h"
#include "Ui.h"

/** ⋯ 모양의 버튼: 아이콘 Icon::more (글꼴에 없는 글자를 피한다). */
class MoreButton final : public juce::TextButton
{
public:
    MoreButton();
};

//==============================================================================
/** 킷·키 배열·악보 화면 윗줄 왼쪽의 파일 부품: [목록] [복제] [백업] [⋯], 되돌리기를 켜면 그 뒤에 [↶] [↷].
    ⋯ 메뉴에는 이름 바꾸기, 화면이 더한 항목, 폴더 열기가 차례로 들어간다.
    [백업]은 파일이 바뀔 때마다 남긴 백업 가운데 하나를 되살린다. [↶] [↷]는 그 파일에 고친 것을 한 단계씩 되돌린다
    (파일 내용을 몇 단계 기억한다. 백업과는 따로다). 낱말은 실행 취소가 '되돌리기', 백업 되살리기가 '백업'이다.
    Session을 모르고 Source의 함수로만 일한다. 화면은 이 부품 오른쪽에 제 것을 둔다. */
class DocumentBar final : public juce::Component,
                          private juce::Timer
{
public:
    struct Source
    {
        juce::String noun;                                              // "킷", "키 배열": 창 제목과 알림에 쓴다
        std::function<juce::StringArray()> names;                       // 고를 수 있는 것들 (폴더·파일 이름)
        std::function<juce::String()> current;                          // 지금 고른 것 (폴더·파일 이름)
        std::function<juce::String (const juce::String&)> select;       // 폴더·파일 이름으로 고른다. 실패하면 이유
        std::function<juce::String (const juce::String&)> label;        // 폴더·파일 이름 → 보여 줄 이름 (파일 안의 "name")

        std::function<juce::String()> copyName;                         // 복제 창의 처음 이름
        std::function<juce::String (const juce::String&)> duplicate;    // 실패하면 이유

        std::function<juce::String()> displayName;                      // 이름 바꾸기 창의 처음 이름
        std::function<void (const juce::String&)> rename;               // 앞뒤 빈칸을 뗀, 비어 있지 않은 이름
        juce::String renameNote;                                        // 이름 바꾸기 창의 설명

        std::function<juce::File()> file;                               // 백업과 폴더 열기, 되돌리기의 대상
        std::function<juce::String (const juce::File&)> restore;        // 백업 되살리기. 실패하면 이유
        const FileBackups* backups = nullptr;

        // 화면 안 되돌리기 · 다시. replaceText가 있을 때만 [↶] [↷]가 생긴다 (킷, 키 배열. 악보는 제 되돌리기가 있다).
        std::function<juce::String (const juce::String&)> replaceText;  // 파일 내용을 바꾸고 다시 읽는다. 실패하면 이유
        std::function<void()> flush;                                    // 고치고 아직 저장하지 않은 것을 저장한다 (되돌리기 앞에)
    };

    explicit DocumentBar (Source);
    ~DocumentBar() override;

    /** ⋯ 메뉴에 항목을 더한다. 이름 바꾸기와 폴더 열기 사이에 더한 차례대로 들어간다. */
    void addMenuItem (const juce::String& text, std::function<void()> action, bool separatorBefore = false);

    /** 켜고 끄는 항목: 메뉴를 띄울 때마다 isTicked로 체크 표시를 정한다. */
    void addToggleItem (const juce::String& text, std::function<bool()> isTicked, std::function<void()> action, bool separatorBefore = false);

    /** 딸린 메뉴가 있는 항목: 메뉴를 띄울 때마다 build로 만든다. */
    void addSubmenu (const juce::String& text, std::function<juce::PopupMenu()> build, bool separatorBefore = false);

    /** 목록에 마우스를 올렸을 때 보일 글 (킷의 샘플 수 등). */
    void setInfo (const juce::String& text);

    /** 목록을 다시 채운다. Session이 바뀌었다고 알릴 때 부른다.
        목록에는 파일 안의 이름(괄호 앞)을 보이고, 이름이 겹치거나 비면 폴더·파일 이름을 쓴다. 전체 이름은 툴팁으로 본다. */
    void refresh();

    /** 화면 안 되돌리기 · 다시 (Ctrl+Z, Ctrl+Y). 할 것이 없으면 false. */
    bool undo();
    bool redo();
    bool canUndo() const noexcept    { return ! undoTexts.empty(); }
    bool canRedo() const noexcept    { return ! redoTexts.empty(); }

    /** 파일이 바뀌었는지 지금 본다 (평소에는 0.4초마다, 화면이 숨어 있어도 본다). 바뀌었으면 바뀌기 전 내용을 되돌리기에 쌓는다.
        그래서 다른 화면에서 고친 것(믹서의 음량, 연주 화면의 배치)도 따로 한 단계씩이다. */
    void checkFile();

    /** [↶] [↷]의 툴팁에 Ctrl+Z · Ctrl+Y를 적을지. 키 배열이 Ctrl을 연주 키로 쓰면 화면이 끈다 (단축키를 받지 않는다). */
    void setShortcutsShown (bool shown);

    /** 기억하는 단계 수. */
    static constexpr int maxUndoSteps = 30;

    /** 부품을 모두 놓는 데 드는 폭. */
    int getIdealWidth() const;

    /** [복제] · [백업]이 켜져 있는지 (검사용: 고른 문서가 없으면 꺼진다). 목록이 비었을 때의 글. */
    bool isCopyOn() const noexcept       { return duplicateButton.isEnabled(); }
    bool isBackupOn() const noexcept     { return restoreButton.isEnabled(); }
    juce::String getEmptyText() const    { return combo.getTextWhenNothingSelected(); }

    void resized() override;

private:
    void timerCallback() override    { checkFile(); }

    void duplicate();
    void rename();
    void showMenu();
    void updateUndoButtons();
    bool applyText (const juce::String& text);

    struct MenuItem
    {
        juce::String text;
        std::function<void()> action;
        bool separatorBefore = false;
        std::function<bool()> isTicked;                // 있으면 켜고 끄는 항목
        std::function<juce::PopupMenu()> submenu;      // 있으면 딸린 메뉴를 여는 항목
    };

    Source source;
    std::vector<MenuItem> menuItems;
    juce::StringArray entries;      // 목록 항목마다의 폴더·파일 이름
    juce::String info;              // setInfo로 받은 글
    bool updating = false;

    // 되돌리기: 지켜보는 파일과 그 내용, 되돌릴 내용들 (오래된 것부터)
    juce::File watchedFile;
    juce::Time watchedTime;
    juce::int64 watchedSize = -1;
    juce::String watchedText;
    std::vector<juce::String> undoTexts, redoTexts;

    juce::ComboBox combo;
    juce::TextButton duplicateButton, restoreButton;
    MoreButton moreButton;
    ui::IconButton undoButton { ui::Icon::undo, {} }, redoButton { ui::Icon::redo, {} };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (DocumentBar)
};

//==============================================================================
