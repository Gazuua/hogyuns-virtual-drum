// 악보 화면의 메뉴와 파일 일: 음표 메뉴, 마디 메뉴, 템포·이름표 묻기, 연주 가져오기, 새 악보, MIDI·종이 악보 내보내기, MIDI 가져오기, 삭제.
// ScorePage의 멤버 함수다 (ScorePage.h).

#include "ScorePage.h"

#include <cmath>
#include <memory>

#include "Format.h"
#include "ScoreImport.h"
#include "ScoreSheet.h"

namespace
{

constexpr int maxMenuTakes = 15;       // [연주 가져오기] 메뉴에 올릴 연주 수

} // namespace

//==============================================================================
void ScorePage::showNoteMenu (int note)
{
    if (auto menu = makeNoteMenu (note); menu.getNumItems() > 0)
        menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

juce::PopupMenu ScorePage::makeNoteMenu (int note)
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr || ! juce::isPositiveAndBelow (note, static_cast<int> (score->notes.size())))
        return {};

    const auto& target = score->notes[static_cast<std::size_t> (note)];
    const auto& t = ui::theme();

    // 메뉴가 떠 있는 사이에 악보가 바뀌어도 같은 음표를 고치도록, 고를 때 자리(틱과 패드)로 다시 찾는다.
    const auto find = [this, tick = target.tick, pad = target.pad]
    {
        const auto* now = session.getScores().getCurrent();
        return now != nullptr ? hvd::findNote (*now, tick, pad) : -1;
    };

    // 메뉴 항목 앞의 작은 그림 (이 칸이 맞음, 삭제)
    const auto iconOf = [] (ui::Icon icon, juce::Colour colour)
    {
        auto drawable = std::make_unique<juce::DrawablePath>();
        drawable->setPath (ui::icons::outline (icon, 14.0f));
        drawable->setFill (colour);
        return drawable;
    };

    juce::PopupMenu menu;

    // 머리 줄: 이 음표가 무엇인지 ("스네어 · 8마디 2박")
    const auto bar = static_cast<int> (target.tick / score->ticksPerBar());
    const auto beat = static_cast<int> ((target.tick - static_cast<std::int64_t> (bar) * score->ticksPerBar()) / hvd::ticksPerBeat);
    menu.addSectionHeader (padLabel (target.pad) + ko (" · ") + juce::String (bar + 1) + ko ("마디 ") + juce::String (beat + 1) + ko ("박"));

    // 애매한 음표: 맨 위에서 이 칸이 맞다고 못박는다 (옆 칸이 맞으면 끌어 옮긴다).
    if ((target.flags & hvd::ScoreNote::uncertain) != 0)
    {
        juce::PopupMenu::Item confirm (ko ("이 칸이 맞음"));
        confirm.setColour (t.warning).setImage (iconOf (ui::Icon::check, t.warning)).setAction ([this, find] { confirmNote (find()); });
        confirm.shortcutKeyDescription = ko ("애매함 지우기");
        menu.addItem (std::move (confirm));
        menu.addSeparator();
    }

    // 같은 자리의 다른 소리 (Alt+휠로도 바꾼다). 그 칸에 이미 있는 소리는 고를 수 없다.
    if (const auto pads = hvd::padsAtStaffStep (hvd::staffPlaceOf (target.pad).step); pads.size() > 1)
    {
        juce::PopupMenu sounds;

        for (const auto* other : pads)
        {
            const auto name = std::string (other);
            const auto isThis = target.pad == name;
            sounds.addItem (padLabel (name), isThis || hvd::findNote (*score, target.tick, name) < 0, isThis,
                            [this, find, name] { setNotePad (find(), name); });
        }

        juce::PopupMenu::Item item (ko ("소리"));
        item.subMenu = std::make_unique<juce::PopupMenu> (std::move (sounds));
        item.shortcutKeyDescription = padLabel (target.pad);
        menu.addItem (std::move (item));
        menu.addSeparator();
    }

    const auto dynamics = hvd::dynamicsOf (target);

    for (const auto& [text, value] : { std::pair { ko ("보통"), hvd::NoteDynamics::normal }, std::pair { ko ("악센트"), hvd::NoteDynamics::accent },
                                       std::pair { ko ("고스트"), hvd::NoteDynamics::ghost } })
        menu.addItem (text, true, dynamics == value, [this, find, value = value] { setNoteDynamics (find(), value); });

    menu.addSeparator();

    // 꾸밈음과 나눠 치기는 켜고 끈다 (켜져 있는 것을 다시 고르면 꺼진다).
    const auto grace = hvd::graceOf (target);

    for (const auto& [text, value] : { std::pair { ko ("플램"), hvd::NoteGrace::flam }, std::pair { ko ("드래그"), hvd::NoteGrace::drag } })
        menu.addItem (text, true, grace == value,
                      [this, find, value = value, on = grace == value] { setNoteGrace (find(), on ? hvd::NoteGrace::none : value); });

    const auto roll = hvd::rollOf (target);

    if (roll == hvd::NoteRoll::played)
        menu.addItem (ko ("받아 적은 롤"), true, true, [this, find] { setNoteRoll (find(), hvd::NoteRoll::none); });

    for (const auto& [text, value] : { std::pair { ko ("더블"), hvd::NoteRoll::diddle }, std::pair { ko ("롤"), hvd::NoteRoll::roll } })
        menu.addItem (text, true, roll == value,
                      [this, find, value = value, on = roll == value] { setNoteRoll (find(), on ? hvd::NoteRoll::none : value); });

    menu.addSeparator();
    juce::PopupMenu::Item remove (ko ("삭제"));
    remove.setColour (t.emberInk).setImage (iconOf (ui::Icon::trash, t.emberInk)).setAction ([this, find] { removeNote (find()); });
    menu.addItem (std::move (remove));
    return menu;
}

void ScorePage::showBarMenu (bool atMouse)
{
    makeBarMenu().showMenuAsync (atMouse ? juce::PopupMenu::Options().withMousePosition()
                                         : juce::PopupMenu::Options().withTargetComponent (&editBar.getBarsButton()));
}

juce::PopupMenu ScorePage::makeBarMenu()
{
    auto first = -1, last = -1;
    const auto selected = scoreView.getSelectedBars (first, last);
    const auto* score = session.getScores().getCurrent();
    juce::PopupMenu menu;

    if (selected)
        menu.addSectionHeader (ko ("마디 ") + juce::String (first + 1) + (last > first ? juce::String::fromUTF8 ("\xe2\x80\x93") + juce::String (last + 1) : juce::String()));

    if (! isEditing())
    {
        // 보기 중: 고른 마디로 듣기 · 되풀이 · 영상 · 복사. 고치는 일은 [편집]에서.
        const auto recording = session.isScoreRecording();
        auto loopFirst = -1, loopLast = -1;
        const auto looping = session.getScoreLoop (loopFirst, loopLast) && loopFirst == first && loopLast == last;
        const auto canLoop = selected && score != nullptr && (! score->hasSong() || session.isTrackOfScore());

        menu.addItem (ko ("여기부터 자동연주"), selected && ! recording, false, [this] { togglePlayFromSelection(); });
        menu.addItem (ko ("구간 반복"), canLoop || looping, looping, [this, looping, first, last]
        {
            session.setScoreLoop (looping ? 0 : first, looping ? 0 : last - first + 1);
            updateButtons();
        });
        menu.addItem (ko ("구간 영상"), selected && ! recording && ! session.isMakingVideo(), false, [this] { toggleVideo(); });
        menu.addSeparator();
        menu.addItem (ko ("복사"), selected, false, [this] { copyBars(); });
        menu.addItem (ko ("편집"), score != nullptr && ! recording, false, [this] { setEditing (true); });
    }
    else
    {
        menu.addItem (ko ("복사"), selected, false, [this] { copyBars(); });
        menu.addItem (ko ("붙이기"), selected && ! clip.isEmpty(), false, [this] { pasteBars(); });
        menu.addItem (ko ("되풀이"), selected, false, [this] { repeatBars(); });
        menu.addItem (ko ("비우기"), selected, false, [this] { clearBars(); });
        menu.addSeparator();
        menu.addItem (ko ("앞에 마디 넣기"), selected, false, [this] { insertBars(); });
        menu.addItem (ko ("마디 빼기"), selected, false, [this] { removeBars(); });
        menu.addSeparator();
        menu.addItem (ko ("이름표"), selected, false, [this] { promptMark(); });
        menu.addItem (ko ("템포"), selected, false, [this] { promptTempo(); });
    }

    return menu;
}

void ScorePage::openTempoFix()
{
    if (isTempoFixOpen())
    {
        tempoFixBox->dismiss();
        return;
    }

    // 메뉴가 아니라 작은 창: 여러 번 눌러도 열려 있다 (바깥을 누르거나 Esc로 닫힌다).
    auto panel = std::make_unique<TempoFixPanel> (session, firstBeatMemory);
    panel->owner = this;
    const juce::Component::SafePointer<ScorePage> page (this);
    panel->onScaleTempo = [page] (double factor) { if (page != nullptr) page->scaleTempo (factor); };
    panel->onShiftBarLines = [page] (int beats) { if (page != nullptr) page->shiftBarLines (beats); };
    panel->onUndo = [page] { if (page != nullptr) page->undo(); };

    auto* parent = getTopLevelComponent();
    auto& target = toolbar.getTempoFixButton();
    tempoFixBox = &juce::CallOutBox::launchAsynchronously (std::move (panel), parent->getLocalArea (&target, target.getLocalBounds()), parent);
    updateButtons();
}

bool ScorePage::isTempoFixOpen() const
{
    return tempoFixBox != nullptr && tempoFixBox->isVisible();
}

void ScorePage::promptTempo()
{
    const auto* score = session.getScores().getCurrent();
    auto first = -1, last = -1;

    if (score == nullptr || ! scoreView.getSelectedBars (first, last))
        return;

    const auto now = score->tempo.bpmAt (score->secondsOfTick (static_cast<double> (first) * score->ticksPerBar()) + 1.0e-6);
    const auto rounded = std::round (now);

    ui::promptForText (this, juce::String (first + 1) + ko ("마디부터의 템포"),
                       ko ("이 마디부터 템포가 바뀌는 곡이면 새 템포(BPM)를 적으세요. 비워 두면 앞의 템포가 이어집니다."),
                       std::abs (now - rounded) < 0.005 ? juce::String (static_cast<int> (rounded)) : juce::String (now, 2),
                       [this] (juce::String text)
                       {
                           const auto value = text.trim().replaceCharacter (',', '.').getDoubleValue();
                           setTempoFromSelection (text.trim().isEmpty() ? 0.0 : value);
                       },
                       ko ("정하기"));
}

void ScorePage::promptMark()
{
    const auto* score = session.getScores().getCurrent();
    auto first = -1, last = -1;

    if (score == nullptr || ! scoreView.getSelectedBars (first, last))
        return;

    juce::String current;

    for (const auto& mark : score->marks)
        if (mark.bar == first)
            current = fromUtf8 (mark.text);

    ui::promptForText (this, juce::String (first + 1) + ko ("마디의 이름표"), ko ("구간의 이름을 적으세요 (인트로, A, 사비). 비워 두면 지웁니다."), current,
                       [this] (juce::String text) { setMarkOfSelection (text); }, ko ("달기"));
}

//==============================================================================
void ScorePage::importTake (const PracticeTake& take)
{
    const ui::WaitCursor wait;

    if (const auto error = importTakeAsScore (session, take); error.isNotEmpty())
        ui::showMessage (ko ("악보를 만들지 못했습니다"), error, ui::NoticeKind::warning);
}

const std::vector<PracticeTake>& ScorePage::findRecentTakes()
{
    // 최근 로그부터 읽어 연주를 모은다 (파일 이름이 날짜·시각이라 이름 순이 곧 시간 순이다).
    session.flushPlayLog();
    juce::StringArray logs;
    const auto folder = session.getPlayLogFolder();

    if (folder.isDirectory())
        for (const auto& entry : juce::RangedDirectoryIterator (folder, false, "play-*.jsonl", juce::File::findFiles))
            logs.add (entry.getFile().getFileName());

    logs.sort (true);
    menuTakes.clear();

    const ui::WaitCursor wait;

    for (int i = logs.size(); --i >= 0 && static_cast<int> (menuTakes.size()) < maxMenuTakes;)
    {
        auto takes = readPracticeTakes (folder.getChildFile (logs[i]));

        for (auto take = takes.rbegin(); take != takes.rend() && static_cast<int> (menuTakes.size()) < maxMenuTakes; ++take)
            menuTakes.push_back (std::move (*take));
    }

    return menuTakes;
}

void ScorePage::showTakeMenu()
{
    findRecentTakes();
    juce::PopupMenu menu;

    if (menuTakes.empty())
        menu.addItem (ko ("곡을 틀고 친 연주가 없습니다"), false, false, [] {});

    const auto now = juce::Time::getCurrentTime();

    for (std::size_t i = 0; i < menuTakes.size(); ++i)
    {
        const auto& take = menuTakes[i];
        const auto title = session.getBackings().getOriginalFile (take.song).getFileNameWithoutExtension();
        menu.addItem (title + ui::separator() + ui::formatWhen (take.time, now) + ui::separator() + ui::withCommas (take.numPlayed) + ko ("타"),
                      [this, i]
                      {
                          if (i < menuTakes.size())
                              importTake (menuTakes[i]);
                      });
    }

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&toolbar.getImportButton()));
}

void ScorePage::exportMidi()
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr)
    {
        ui::notify (ko ("고른 악보가 없습니다"), ui::NoticeKind::warning);
        return;
    }

    // 파일 이름은 악보의 이름으로. 파일 이름에 쓸 수 없는 글자는 뺀다.
    const auto label = score->name.empty() ? session.getScores().getCurrentName() : fromUtf8 (score->name);
    const auto folder = session.getRecordingsFolder();
    folder.createDirectory();

    ui::chooseFile (chooser, ko ("악보를 MIDI 파일로 내보내기"), folder.getChildFile (juce::File::createLegalFileName (label) + ".mid"), "*.mid",
                    juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                        | juce::FileBrowserComponent::warnAboutOverwriting,
                    [this] (const juce::File& file)
                    {
                        juce::String note;

                        if (const auto error = session.exportScoreAsMidi (file.withFileExtension ("mid"), &note); error.isNotEmpty())
                            ui::showMessage (ko ("MIDI로 내보내지 못했습니다"), error, ui::NoticeKind::warning);
                        else if (note.isNotEmpty())
                            ui::showMessage (ko ("MIDI로 내보냈습니다"), note, ui::NoticeKind::done);
                    });
}

void ScorePage::exportSheet (bool asPdf)
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr)
    {
        ui::notify (ko ("고른 악보가 없습니다"), ui::NoticeKind::warning);
        return;
    }

    // MIDI 내보내기와 같다: 녹음 폴더에, 악보의 이름으로.
    const auto label = score->name.empty() ? session.getScores().getCurrentName() : fromUtf8 (score->name);
    const auto extension = juce::String (asPdf ? "pdf" : "png");
    const auto folder = session.getRecordingsFolder();
    folder.createDirectory();

    ui::chooseFile (chooser, asPdf ? ko ("악보를 PDF로 내보내기") : ko ("악보를 그림으로 내보내기"),
                    folder.getChildFile (juce::File::createLegalFileName (label) + "." + extension), "*." + extension,
                    juce::FileBrowserComponent::saveMode | juce::FileBrowserComponent::canSelectFiles
                        | juce::FileBrowserComponent::warnAboutOverwriting,
                    [this, asPdf, extension] (const juce::File& file)
                    {
                        const ui::WaitCursor wait;
                        scoresheet::Result made;
                        const auto target = file.withFileExtension (extension);
                        const auto error = asPdf ? session.exportScoreAsPdf (target, &made) : session.exportScoreAsImages (target, &made);

                        // 여러 쪽인 그림은 고른 이름에 쪽 번호가 붙은 파일들로 나뉜다.
                        if (error.isNotEmpty())
                            ui::showMessage (asPdf ? ko ("PDF로 내보내지 못했습니다") : ko ("그림으로 내보내지 못했습니다"), error, ui::NoticeKind::warning);
                        else if (made.files.size() > 1)
                            ui::showMessage (juce::String (made.files.size()) + ko ("장으로 저장했습니다"),
                                             made.files.getFirst().getFileName() + " ~ " + made.files.getLast().getFileName(), ui::NoticeKind::done);
                    });
}

void ScorePage::importMidi()
{
    ui::chooseFile (chooser, ko ("악보로 가져올 드럼 MIDI 파일 고르기"), session.getRecordingsFolder(), "*.mid;*.midi",
                    juce::FileBrowserComponent::openMode | juce::FileBrowserComponent::canSelectFiles,
                    [this] (const juce::File& file)
                    {
                        juce::String note;

                        if (const auto error = session.importScoreFromMidi (file, &note); error.isNotEmpty())
                            ui::showMessage (ko ("MIDI를 가져오지 못했습니다"), error, ui::NoticeKind::warning);
                        else if (note.isNotEmpty())
                            ui::showMessage (ko ("MIDI를 가져왔습니다"), note, ui::NoticeKind::done);
                    });
}

void ScorePage::confirmRemove()
{
    if (session.getScores().getCurrent() == nullptr)
        return;

    ui::confirm (this, ko ("악보 삭제"), ko ("지금 악보를 지웁니다. 되돌리기용 백업은 남습니다."), ko ("삭제"),
                 [this]
                 {
                     if (const auto error = session.removeScore(); error.isNotEmpty())
                         ui::showMessage (ko ("악보를 지우지 못했습니다"), error, ui::NoticeKind::warning);
                 },
                 true);
}
