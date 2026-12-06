#include "DocumentBar.h"

#include "Shortcuts.h"

namespace
{

constexpr int comboWidth = 220;
constexpr int moreWidth = 32;
constexpr int iconWidth = 32;       // [↶] [↷]

/** "킷을", "키 배열을", "악보를": 마지막 글자에 받침이 있는지에 따라 조사를 고른다. */
juce::String asObject (const juce::String& noun)
{
    const auto last = noun.isNotEmpty() ? static_cast<int> (noun.getLastCharacter()) : 0;
    const auto hasFinal = last >= 0xac00 && last <= 0xd7a3 && (last - 0xac00) % 28 != 0;
    return noun + (hasFinal ? ko ("을") : ko ("를"));
}

} // namespace

//==============================================================================
MoreButton::MoreButton()
{
    setTooltip (ko ("더 보기"));
    ui::setButtonIcon (*this, ui::Icon::more);
}

//==============================================================================
DocumentBar::DocumentBar (Source sourceToUse)
    : source (std::move (sourceToUse))
{
    ui::setupCombo (*this, combo, [this]
    {
        if (updating || ! juce::isPositiveAndBelow (combo.getSelectedItemIndex(), entries.size()) || source.select == nullptr)
            return;

        if (const auto error = source.select (entries[combo.getSelectedItemIndex()]); error.isNotEmpty())
        {
            refresh();    // 목록을 지금 쓰는 것으로 되돌린다
            ui::showMessage (asObject (source.noun) + ko (" 읽지 못했습니다"), error, ui::NoticeKind::warning);
        }
    });

    ui::setupButton (*this, duplicateButton, ko ("복제"), [this] { duplicate(); });
    ui::setButtonIcon (duplicateButton, ui::Icon::copy);
    duplicateButton.setTooltip (ko ("사본 만들기"));

    // 파일이 바뀔 때마다 남겨 둔 이전 내용 가운데 하나를 되살린다.
    ui::setupButton (*this, restoreButton, ko ("백업"), [this]
    {
        if (source.backups == nullptr || source.file == nullptr)
            return;

        showBackupMenu (restoreButton, *source.backups, source.file(), [this] (juce::File backup)
        {
            if (source.restore == nullptr)
                return;

            if (const auto error = source.restore (backup); error.isNotEmpty())
                ui::showMessage (ko ("백업을 되살리지 못했습니다"), error, ui::NoticeKind::warning);
        });
    });
    ui::setButtonIcon (restoreButton, ui::Icon::clock);
    restoreButton.setTooltip (ko ("백업에서 되살리기"));

    ui::setupButton (*this, moreButton, {}, [this] { showMenu(); });

    // 드문 일(백업, 메뉴)은 조용한 버튼
    ui::setButtonKind (restoreButton, ui::ButtonKind::quiet);
    ui::setButtonKind (moreButton, ui::ButtonKind::quiet);

    // 화면 안 되돌리기 · 다시
    const auto undoable = source.replaceText != nullptr && source.file != nullptr;
    setShortcutsShown (true);
    undoButton.setComponentID ("documentUndo");
    redoButton.setComponentID ("documentRedo");
    undoButton.onClick = [this] { undo(); };
    redoButton.onClick = [this] { redo(); };

    if (undoable)
    {
        addAndMakeVisible (undoButton);
        addAndMakeVisible (redoButton);
        startTimer (400);
    }

    refresh();
}

DocumentBar::~DocumentBar()
{
    stopTimer();
}

void DocumentBar::addMenuItem (const juce::String& text, std::function<void()> action, bool separatorBefore)
{
    menuItems.push_back ({ text, std::move (action), separatorBefore, {}, {} });
}

void DocumentBar::addToggleItem (const juce::String& text, std::function<bool()> isTicked, std::function<void()> action, bool separatorBefore)
{
    menuItems.push_back ({ text, std::move (action), separatorBefore, std::move (isTicked), {} });
}

void DocumentBar::addSubmenu (const juce::String& text, std::function<juce::PopupMenu()> build, bool separatorBefore)
{
    menuItems.push_back ({ text, {}, separatorBefore, {}, std::move (build) });
}

void DocumentBar::setInfo (const juce::String& text)
{
    info = text;
    refresh();
}

void DocumentBar::refresh()
{
    const juce::ScopedValueSetter<bool> guard (updating, true);

    entries = source.names != nullptr ? source.names() : juce::StringArray();
    const auto current = source.current != nullptr ? source.current() : juce::String();

    // 보여 줄 이름: 파일 안의 이름. 지금 것은 아직 저장하지 않은 이름 바꾸기도 보이게 문서에서 읽는다.
    juce::StringArray fullNames, labels;

    for (const auto& entry : entries)
    {
        auto full = entry == current && source.displayName != nullptr ? source.displayName()
                  : source.label != nullptr ? source.label (entry) : juce::String();
        full = full.trim();

        // "Naked Drums (Wilkinson Audio, CC BY 4.0)"처럼 긴 이름은 괄호 앞만 목록에 보인다.
        auto label = full.upToFirstOccurrenceOf (" (", false, false).trim();
        fullNames.add (full.isNotEmpty() ? full : entry);
        labels.add (label.isNotEmpty() ? label : entry);
    }

    // 이름이 겹치면 어느 폴더·파일인지 덧붙인다.
    const auto plain = labels;

    for (int i = 0; i < labels.size(); ++i)
        if (plain.indexOf (plain[i]) != i || plain.indexOf (plain[i], false, i + 1) >= 0)
            labels.set (i, plain[i] + ui::separator() + entries[i]);

    combo.clear (juce::dontSendNotification);
    combo.addItemList (labels, 1);

    const auto index = entries.indexOf (current);
    combo.setSelectedItemIndex (index, juce::dontSendNotification);

    // 툴팁: 전체 이름과 받은 글 (킷이면 샘플 수 · 크기 · 라이선스)
    juce::StringArray tip;

    if (index >= 0 && fullNames[index] != labels[index])
        tip.add (fullNames[index]);

    if (info.isNotEmpty())
        tip.add (info);

    combo.setTooltip (tip.joinIntoString ("\n"));

    // 고른 문서가 없으면(악보가 하나도 없을 때) 빈 칸 대신 "악보 없음"을 적고, 사본 · 백업은 끈다 (눌러도 할 것이 없다).
    const auto hasCurrent = index >= 0;
    combo.setTextWhenNothingSelected (source.noun.isNotEmpty() ? source.noun + ko (" 없음") : ko ("없음"));
    combo.setTextWhenNoChoicesAvailable (source.noun.isNotEmpty() ? source.noun + ko (" 없음") : ko ("없음"));
    duplicateButton.setEnabled (hasCurrent);
    restoreButton.setEnabled (hasCurrent);

    if (source.replaceText != nullptr)
        checkFile();
}

//==============================================================================
void DocumentBar::checkFile()
{
    if (source.replaceText == nullptr || source.file == nullptr)
        return;

    const auto file = source.file();
    const auto time = file.getLastModificationTime();
    const auto size = file.getSize();

    if (file == watchedFile && time == watchedTime && size == watchedSize)
        return;

    const auto text = file.existsAsFile() ? file.loadFileAsString() : juce::String();

    // 다른 킷(키 배열)을 고르면 그 파일의 되돌리기를 새로 시작한다.
    if (file != watchedFile)
    {
        undoTexts.clear();
        redoTexts.clear();
    }
    else if (text != watchedText && watchedText.isNotEmpty() && text.isNotEmpty())
    {
        undoTexts.push_back (watchedText);
        redoTexts.clear();

        if (static_cast<int> (undoTexts.size()) > maxUndoSteps)
            undoTexts.erase (undoTexts.begin());
    }

    watchedFile = file;
    watchedTime = time;
    watchedSize = size;
    watchedText = text;
    updateUndoButtons();
}

bool DocumentBar::applyText (const juce::String& text)
{
    if (const auto error = source.replaceText (text); error.isNotEmpty())
    {
        ui::showMessage (ko ("되돌리지 못했습니다"), error, ui::NoticeKind::warning);
        return false;
    }

    // 방금 쓴 내용을 바뀐 것으로 세지 않는다.
    watchedFile = source.file();
    watchedTime = watchedFile.getLastModificationTime();
    watchedSize = watchedFile.getSize();
    watchedText = text;
    return true;
}

bool DocumentBar::undo()
{
    if (source.replaceText == nullptr)
        return false;

    // 마우스를 놓기 전에 고친 것까지 한 단계로 넣은 뒤 되돌린다.
    if (source.flush != nullptr)
        source.flush();

    checkFile();

    if (undoTexts.empty())
        return false;

    const auto previous = undoTexts.back();
    const auto now = watchedText;
    undoTexts.pop_back();

    if (applyText (previous))
        redoTexts.push_back (now);
    else
        undoTexts.push_back (previous);

    updateUndoButtons();
    return true;
}

bool DocumentBar::redo()
{
    if (source.replaceText == nullptr)
        return false;

    if (source.flush != nullptr)
        source.flush();

    checkFile();    // 그 사이 고친 것이 있으면 다시 하기는 사라진다

    if (redoTexts.empty())
        return false;

    const auto next = redoTexts.back();
    const auto now = watchedText;
    redoTexts.pop_back();

    if (applyText (next))
        undoTexts.push_back (now);
    else
        redoTexts.push_back (next);

    updateUndoButtons();
    return true;
}

void DocumentBar::setShortcutsShown (bool shown)
{
    undoButton.setTooltip (shortcuts::withKey (ko ("되돌리기"), shown ? juce::String ("Ctrl+Z") : juce::String()));
    redoButton.setTooltip (shortcuts::withKey (ko ("다시"), shown ? juce::String ("Ctrl+Y") : juce::String()));
}

void DocumentBar::updateUndoButtons()
{
    undoButton.setEnabled (canUndo());
    redoButton.setEnabled (canRedo());
}

//==============================================================================
int DocumentBar::getIdealWidth() const
{
    auto width = comboWidth + ui::space::small + ui::idealButtonWidth (duplicateButton) + ui::space::tight
               + ui::idealButtonWidth (restoreButton) + ui::space::tight + moreWidth;

    if (undoButton.isVisible())
        width += ui::space::medium + 2 * iconWidth + ui::space::tight;

    return width;
}

void DocumentBar::resized()
{
    auto area = getLocalBounds();

    // 좁으면 목록이 줄어든다. 버튼은 그대로 둔다.
    const auto duplicateWidth = ui::idealButtonWidth (duplicateButton);
    const auto restoreWidth = ui::idealButtonWidth (restoreButton);
    auto buttons = duplicateWidth + ui::space::tight + restoreWidth + ui::space::tight + moreWidth;

    if (undoButton.isVisible())
        buttons += ui::space::medium + 2 * iconWidth + ui::space::tight;

    combo.setBounds (area.removeFromLeft (juce::jlimit (120, comboWidth, area.getWidth() - ui::space::small - buttons)));
    area.removeFromLeft (ui::space::small);
    duplicateButton.setBounds (area.removeFromLeft (duplicateWidth));
    area.removeFromLeft (ui::space::tight);
    restoreButton.setBounds (area.removeFromLeft (restoreWidth));
    area.removeFromLeft (ui::space::tight);
    moreButton.setBounds (area.removeFromLeft (moreWidth));

    if (undoButton.isVisible())
    {
        area.removeFromLeft (ui::space::medium);
        undoButton.setBounds (area.removeFromLeft (iconWidth));
        area.removeFromLeft (ui::space::tight);
        redoButton.setBounds (area.removeFromLeft (iconWidth));
    }
}

//==============================================================================
void DocumentBar::duplicate()
{
    if (source.duplicate == nullptr)
        return;

    ui::promptForText (getParentComponent(), source.noun + ko (" 복제"),
                       ko ("지금 ") + asObject (source.noun) + ko (" 복사해 새로 만듭니다. 이름을 적으세요."),
                       source.copyName != nullptr ? source.copyName() : juce::String(),
                       [this] (juce::String name)
                       {
                           if (const auto error = source.duplicate (name); error.isNotEmpty())
                               ui::showMessage (asObject (source.noun) + ko (" 복제하지 못했습니다"), error, ui::NoticeKind::warning);
                       },
                       ko ("복제"));
}

void DocumentBar::rename()
{
    if (source.rename == nullptr)
        return;

    ui::promptForText (getParentComponent(), source.noun + ko (" 이름 바꾸기"), source.renameNote,
                       source.displayName != nullptr ? source.displayName() : juce::String(),
                       [this] (juce::String name)
                       {
                           if (name.trim().isNotEmpty())
                               source.rename (name.trim());
                       },
                       ko ("바꾸기"));
}

void DocumentBar::showMenu()
{
    juce::PopupMenu menu;
    menu.addItem (ko ("이름 바꾸기"), [this] { rename(); });

    for (const auto& item : menuItems)
    {
        if (item.separatorBefore)
            menu.addSeparator();

        if (item.submenu != nullptr)
            menu.addSubMenu (item.text, item.submenu());
        else if (item.isTicked != nullptr)
            menu.addItem (item.text, true, item.isTicked(), item.action);
        else
            menu.addItem (item.text, item.action);
    }

    menu.addSeparator();
    menu.addItem (ko ("폴더 열기"), source.file != nullptr, false, [this]
    {
        source.file().revealToUser();
    });

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&moreButton));
}
