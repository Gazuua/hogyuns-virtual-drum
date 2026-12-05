#include "DocumentBar.h"

namespace
{

constexpr int comboWidth = 200;
constexpr int duplicateWidth = 64;
constexpr int restoreWidth = 84;
constexpr int moreWidth = 36;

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
}

void MoreButton::paintButton (juce::Graphics& g, bool highlighted, bool down)
{
    juce::TextButton::paintButton (g, highlighted, down);

    const auto& t = ui::theme();
    const auto centre = getLocalBounds().toFloat().getCentre();
    constexpr float radius = 1.8f, gap = 6.0f;

    g.setColour (t.text.withMultipliedAlpha (isEnabled() ? 1.0f : 0.45f));

    for (const auto offset : { -gap, 0.0f, gap })
        g.fillEllipse (centre.x + offset - radius, centre.y - radius, radius * 2.0f, radius * 2.0f);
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
            ui::showMessage (asObject (source.noun) + ko (" 읽지 못했습니다"), error);
        }
    });

    ui::setupButton (*this, duplicateButton, ko ("복제"), [this] { duplicate(); });
    duplicateButton.setTooltip (ko ("지금 것을 복사해 새로 만듭니다"));

    // 파일이 바뀔 때마다 남겨 둔 이전 내용 가운데 하나로 되돌린다.
    ui::setupButton (*this, restoreButton, ko ("되돌리기"), [this]
    {
        if (source.backups == nullptr || source.file == nullptr)
            return;

        showBackupMenu (restoreButton, *source.backups, source.file(), [this] (juce::File backup)
        {
            if (source.restore == nullptr)
                return;

            if (const auto error = source.restore (backup); error.isNotEmpty())
                ui::showMessage (ko ("되돌리지 못했습니다"), error);
        });
    });
    restoreButton.setTooltip (ko ("고치기 전 상태로 되돌립니다"));

    ui::setupButton (*this, moreButton, {}, [this] { showMenu(); });

    // 버튼 종류: 드문 일(되돌리기, 메뉴)은 조용하게
    ui::setButtonKind (restoreButton, ui::ButtonKind::quiet);
    ui::setButtonKind (moreButton, ui::ButtonKind::quiet);

    refresh();
}

void DocumentBar::addMenuItem (const juce::String& text, std::function<void()> action, bool separatorBefore)
{
    menuItems.push_back ({ text, std::move (action), separatorBefore, {}, {} });
}

void DocumentBar::addToggleItem (const juce::String& text, std::function<bool()> isTicked, std::function<void()> action)
{
    menuItems.push_back ({ text, std::move (action), false, std::move (isTicked), {} });
}

void DocumentBar::addSubmenu (const juce::String& text, std::function<juce::PopupMenu()> build)
{
    menuItems.push_back ({ text, {}, false, {}, std::move (build) });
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
}

int DocumentBar::getIdealWidth() const noexcept
{
    return comboWidth + ui::space::small + duplicateWidth + ui::space::tight + restoreWidth + ui::space::tight + moreWidth;
}

void DocumentBar::resized()
{
    auto area = getLocalBounds();

    // 좁으면 목록이 줄어든다. 버튼은 그대로 둔다.
    const auto buttons = duplicateWidth + ui::space::tight + restoreWidth + ui::space::tight + moreWidth;
    combo.setBounds (area.removeFromLeft (juce::jlimit (120, comboWidth, area.getWidth() - ui::space::small - buttons)));
    area.removeFromLeft (ui::space::small);
    duplicateButton.setBounds (area.removeFromLeft (duplicateWidth));
    area.removeFromLeft (ui::space::tight);
    restoreButton.setBounds (area.removeFromLeft (restoreWidth));
    area.removeFromLeft (ui::space::tight);
    moreButton.setBounds (area.removeFromLeft (moreWidth));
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
                               ui::showMessage (asObject (source.noun) + ko (" 복제하지 못했습니다"), error);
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

