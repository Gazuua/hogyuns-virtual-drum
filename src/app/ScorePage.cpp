#include "ScorePage.h"

#include <algorithm>
#include <cmath>

#include "Format.h"
#include "ScoreControls.h"
#include "StatusJobs.h"
#include "VideoOrientation.h"
#include "core/StandardPads.h"

namespace
{

constexpr double slowestBpm = 40.0;    // 템포를 절반·두 배로 볼 수 있는 범위
constexpr double fastestBpm = 320.0;

juce::String formatBpm (double bpm)
{
    const auto rounded = std::round (bpm);
    return (std::abs (bpm - rounded) < 0.05 ? juce::String (static_cast<int> (rounded)) : juce::String (bpm, 1)) + " BPM";
}

} // namespace

//==============================================================================
ScorePage::ScorePage (Session& sessionToUse)
    : session (sessionToUse)
{
    // ⋯ 메뉴: 문서(새 악보, MIDI 가져오기, 내보내기 한 곳), 악보(박자표), 보기, 받아 적기 설정, 삭제.
    // DocumentBar가 앞에 이름 바꾸기, 뒤에 폴더 열기를 둔다.
    documents = std::make_unique<DocumentBar> (makeDocumentSource());
    documents->addMenuItem (ko ("새 악보"), [this] { createNewScore(); }, true);
    documents->addMenuItem (ko ("MIDI 가져오기"), [this] { importMidi(); });
    documents->addSubmenu (ko ("내보내기"), [this]
    {
        // 내보내기는 모두 여기에: 영상(방향을 골라), 종이 악보(PDF, 그림), MIDI
        juce::PopupMenu menu;
        const auto has = session.getScores().getCurrent() != nullptr && ! session.isScoreRecording();
        const auto making = session.isMakingVideo();
        menu.addSectionHeader (ko ("영상"));
        const auto view = videoorientation::is3d (session) ? juce::String (" 3D  ") : juce::String ("  ");
        menu.addItem (ko ("가로") + view + videoorientation::sizeText (false), has && ! making, false, [this] { videoorientation::setPortrait (session, false); toggleVideo(); });
        menu.addItem (ko ("세로") + view + videoorientation::sizeText (true), has && ! making, false, [this] { videoorientation::setPortrait (session, true); toggleVideo(); });
        menu.addSectionHeader (ko ("파일"));
        menu.addItem ("PDF", has, false, [this] { exportSheet (true); });
        menu.addItem (ko ("그림 (PNG)"), has, false, [this] { exportSheet (false); });
        menu.addItem ("MIDI", has, false, [this] { exportMidi(); });
        return menu;
    });
    documents->addSubmenu (ko ("박자표"), [this]
    {
        juce::PopupMenu menu;
        const auto* score = session.getScores().getCurrent();

        for (int beats = 2; beats <= 7; ++beats)
            menu.addItem (juce::String (beats) + "/4", score != nullptr, score != nullptr && ! score->compound && score->beatsPerBar() == beats,
                          [this, beats] { setTimeSignature (beats, false); });

        // 겹박자: 박이 점4분음표다 (6/8은 두 박).
        menu.addSeparator();

        for (int beats = 2; beats <= 4; ++beats)
            menu.addItem (juce::String (beats * 3) + "/8", score != nullptr, score != nullptr && score->compound && score->beatsPerBar() == beats,
                          [this, beats] { setTimeSignature (beats, true); });

        return menu;
    }, true);
    documents->addSubmenu (ko ("보기"), [this]
    {
        // 악보를 어떻게 보이는지: 한 줄의 마디 수, 머리를 악기 색으로
        juce::PopupMenu menu;
        menu.addSectionHeader (ko ("한 줄 마디 수"));

        for (const auto bars : { 2, 3, 4, 6, 8 })
            menu.addItem (juce::String (bars) + ko ("마디"), true, scoreView.getBarsPerRow() == bars, [this, bars] { setBarsPerRow (bars); });

        menu.addSeparator();
        const auto coloured = static_cast<bool> (session.getSetting ("scoreColours", true));
        menu.addItem (ko ("음표 색"), true, coloured, [this, coloured]
        {
            session.setSetting ("scoreColours", ! coloured);
            scoreView.setColoured (! coloured);
        });
        return menu;
    });
    documents->addSubmenu (ko ("받아 적기"), [this]
    {
        // [받아 적기 ▾]의 메뉴와 같은 설정: 한 마디 세고 시작하기, 친 악기의 옛 음표를 지우고 적기
        juce::PopupMenu menu;
        const auto countIn = static_cast<bool> (session.getSetting ("countIn", true));
        const auto replace = static_cast<bool> (session.getSetting ("recordReplace", false));
        menu.addItem (ko ("카운트인"), true, countIn, [this, countIn] { session.setSetting ("countIn", ! countIn); });
        menu.addItem (ko ("덮어쓰기"), true, replace, [this, replace] { session.setSetting ("recordReplace", ! replace); });
        return menu;
    });
    documents->addMenuItem (ko ("삭제"), [this] { confirmRemove(); }, true);
    addAndMakeVisible (*documents);

    ui::setupLabel (*this, infoLabel, {}, ui::Text::caption);
    infoLabel.setTooltip (ko ("템포 · 박자표 · 마디 수 · 음표 수"));

    uncertainChip.setIcon (ui::Icon::warning);
    uncertainChip.setNavigation (true);
    uncertainChip.onClick = [this] { goToNextUncertain(); };
    uncertainChip.onNext = [this] { goToNextUncertain(); };
    uncertainChip.onPrevious = [this] { goToPreviousUncertain(); };
    uncertainChip.setTooltip (ko ("옆 칸일 수 있는 음표 · 누르면 다음 것 (‹ › 앞뒤)\n옆 칸이 맞으면 끌어 옮기고, 이 칸이 맞으면 음표 메뉴 맨 위 [이 칸이 맞음]"));
    addChildComponent (uncertainChip);

    // [영상 만들기 | 가로 ▾]: 드럼이 악보대로 치는 영상. ▾는 방향 (가로 · 세로)
    videoButton.setIcon (ui::Icon::video);
    videoButton.setText (ko ("영상 만들기"));
    videoButton.onClick = [this] { toggleVideo(); };
    videoButton.onMenu = [this] { showVideoMenu(); };
    addAndMakeVisible (videoButton);

    // 보면대의 도구 줄: [자동연주 | 악기 ▾]는 편집 막대에서도 그대로다.
    playButton.onPlay = [this] { togglePlay(); };
    addAndMakeVisible (playButton);

    addAndMakeVisible (toolbar);
    toolbar.onLoop = [this] { toggleLoop(); };
    toolbar.onRecord = [this] { toggleRecording(); };
    toolbar.onImport = [this] { showTakeMenu(); };
    toolbar.onEdit = [this] { setEditing (true); };
    toolbar.onTempoFix = [this] { openTempoFix(); };

    addChildComponent (editBar);
    editBar.onGridChanged = [this] { applyGrid(); };
    editBar.onUndo = [this] { undo(); };
    editBar.onRedo = [this] { redo(); };
    editBar.onCopy = [this] { copyBars(); };
    editBar.onPaste = [this] { pasteBars(); };
    editBar.onRepeat = [this] { repeatBars(); };
    editBar.onClear = [this] { clearBars(); };
    editBar.onBars = [this] { showBarMenu (false); };
    editBar.onDone = [this] { setEditing (false); };
    editBar.onUnselect = [this] { scoreView.selectBars (-1, -1); };
    editBar.onPickBars = [this]
    {
        if (const auto bar = startBarForTools(); bar >= 0)
            scoreView.selectBars (bar, bar);
    };

    // 악보가 없을 때의 빈 화면
    ui::setupLabel (*this, emptyTitle, {}, ui::Text::section);
    emptyTitle.setJustificationType (juce::Justification::centred);
    ui::setupLabel (*this, emptyLabel, {}, ui::Text::hint);
    emptyLabel.setJustificationType (juce::Justification::centredTop);
    ui::setupButton (*this, newScoreButton, ko ("새 악보"), [this] { createNewScore(); });
    ui::setButtonIcon (newScoreButton, ui::Icon::plus);
    newScoreButton.setTooltip (ko ("곡 없는 빈 악보 · 템포는 지금 템포"));
    ui::setupButton (*this, emptyImportButton, ko ("연주 가져오기"), [this] { showTakeMenu(); });
    ui::setButtonIcon (emptyImportButton, ui::Icon::importIn);
    ui::setButtonKind (emptyImportButton, ui::ButtonKind::primary);
    emptyImportButton.setTooltip (ko ("곡을 틀고 친 연주를 악보로 · 박자에 맞춤"));

    addAndMakeVisible (scoreView);
    scoreView.setColoured (static_cast<bool> (session.getSetting ("scoreColours", true)));
    scoreView.setBarsPerRow (static_cast<int> (session.getSetting ("scoreBarsPerRow", 4)));
    scoreView.onBarClicked = [this] (int bar) { goToBar (bar); };
    scoreView.onPadName = [this] (const std::string& pad) { return padLabel (pad); };
    scoreView.onSelectionChanged = [this] { updateButtons(); };

    // 빈 자리를 누르면 그 자리의 첫 소리로 넣고 들려준다.
    scoreView.onSpotClicked = [this] (std::int64_t tick, int step)
    {
        auto added = false;
        edit ([tick, step, &added] (hvd::Score& score) { added = hvd::toggleNoteAt (score, tick, step) == hvd::NoteToggle::added; });

        if (const auto pads = hvd::padsAtStaffStep (step); added && ! pads.empty())
            audition (pads.front(), hvd::placedVelocity);
    };

    scoreView.onNoteClicked = [this] (int note)
    {
        edit ([note] (hvd::Score& score)
        {
            if (juce::isPositiveAndBelow (note, static_cast<int> (score.notes.size())))
                score.notes.erase (score.notes.begin() + note);
        });
    };

    // Alt+휠: 같은 자리의 다른 소리로. 바뀐 소리를 들려준다.
    scoreView.onNoteWheeled = [this] (int note, int direction)
    {
        std::string pad;
        auto velocity = hvd::placedVelocity;

        edit ([note, direction, &pad, &velocity] (hvd::Score& score)
        {
            if (const auto changed = hvd::cycleNotePad (score, note, direction); changed >= 0)
            {
                pad = score.notes[static_cast<std::size_t> (changed)].pad;
                velocity = score.notes[static_cast<std::size_t> (changed)].velocity;
            }
        });

        if (! pad.empty())
            audition (pad, velocity);
    };

    // 오른쪽 단추: 음표 메뉴 ([이 칸이 맞음], 소리, 세기 표시, 꾸밈음, 나눠 치기, 삭제)
    scoreView.onNoteRightClicked = [this] (int note) { showNoteMenu (note); };

    // 세기 띠: 끌어서 크레센도·디크레센도를 놓고, 눌러서 지우고, 오른쪽 단추로 뒤집는다
    scoreView.onHairpinDrawn = [this] (std::int64_t from, std::int64_t to, bool louder) { addHairpin (from, to, louder); };
    scoreView.onHairpinClicked = [this] (int hairpin) { removeHairpin (hairpin); };
    scoreView.onHairpinRightClicked = [this] (int hairpin) { flipHairpin (hairpin); };
    scoreView.onBarsRightClicked = [this] (int) { showBarMenu (true); };

    scoreView.onNoteDragged = [this] (int note, std::int64_t toTick)
    {
        edit ([note, toTick] (hvd::Score& score) { hvd::moveNote (score, note, toTick); });
    };

    addAndMakeVisible (rowScroller);
    scoreView.onRowsScrolled = [this] { rowScroller.repaint(); };
    addAndMakeVisible (trackStrip);

    session.addChangeListener (this);
    setEditing (false);
    refresh();
}

ScorePage::~ScorePage()
{
    if (isTempoFixOpen())
        tempoFixBox->setVisible (false);

    session.setControlShortcuts (false);
    session.removeChangeListener (this);
}

DocumentBar::Source ScorePage::makeDocumentSource()
{
    const auto currentLabel = [this]
    {
        const auto* score = session.getScores().getCurrent();
        return score != nullptr && ! score->name.empty() ? fromUtf8 (score->name) : session.getScores().getCurrentName();
    };

    DocumentBar::Source source;
    source.noun = ko ("악보");
    source.names = [this] { return session.getScores().getNames(); };
    source.current = [this] { return session.getScores().getCurrentName(); };
    source.select = [this] (const juce::String& name) { return session.selectScore (name); };
    source.label = [this] (const juce::String& file) { return session.getScores().labelOf (file); };
    source.copyName = [currentLabel] { return currentLabel() + ko (" 사본"); };
    source.duplicate = [this] (const juce::String& name) { return session.duplicateScore (name); };
    source.displayName = currentLabel;
    source.renameNote = ko ("목록에 보일 이름을 적으세요. 파일 이름은 그대로입니다.");
    source.rename = [this] (const juce::String& name)
    {
        edit ([&name] (hvd::Score& score) { score.name = name.toStdString(); });
    };

    // 고른 악보가 없으면 폴더 열기가 악보 폴더를 연다.
    source.file = [this]
    {
        const auto file = session.getScores().getCurrentFile();
        return file != juce::File() ? file : session.getScores().getFolder();
    };
    source.restore = [this] (const juce::File& backup) { return session.restoreScoreBackup (backup); };
    source.backups = &session.getBackups();
    return source;
}

//==============================================================================
void ScorePage::pageShown()
{
    // 밖에서 넣거나 지운 악보 파일이 목록에 보이게 한다.
    hasShown = false;
    refresh();
    session.setControlShortcuts (usesControlShortcuts());
}

bool ScorePage::usesControlShortcuts() const
{
    // 편집 중에는 Ctrl+Z 등을 누르는 동안 Z가 드럼을 치지 않게 한다. 키 배열이 Ctrl을 연주 키로 써도(심벌 멈춤 등) 받는다:
    // 킷 · 키 배열 화면은 늘 연주하며 고치므로 그때 단축키를 끄지만, 악보 편집은 [편집]을 켠 동안만이라 치는 중이 아니다.
    return isEditing();
}

void ScorePage::pageHidden()
{
    // 다른 화면에서는 Ctrl을 누른 채 친 키도 평소처럼 연주된다.
    session.setControlShortcuts (false);

    // 박자 고치기 작은 창은 이 화면의 것이다.
    if (isTempoFixOpen())
        tempoFixBox->dismiss();
}

void ScorePage::refresh()
{
    const auto& scores = session.getScores();
    const auto* score = scores.getCurrent();

    if (! hasShown || shownSerial != scores.getSerial())
    {
        // 다른 악보를 골랐을 때만 처음으로 돌아간다. 고치는 동안에는 보던 줄에 그대로 둔다.
        if (! hasShown || shownName != scores.getCurrentName())
        {
            cursorTick = 0.0;
            shownTick = -1.0e9;    // 다음 tick에 재생선이 있는 줄로 넘긴다
            documents->refresh();
        }
        else if (score != nullptr && fromUtf8 (score->name) != shownLabel)
        {
            documents->refresh();    // 이름을 바꿨다
        }

        hasShown = true;
        shownSerial = scores.getSerial();
        shownName = scores.getCurrentName();
        shownLabel = score != nullptr ? fromUtf8 (score->name) : juce::String();

        scoreView.setScore (score, shownSerial);
        applyGrid();    // 박자표가 겹박자로(홑박자로) 바뀌었으면 칸 버튼도 바꾼다
        updateRowMarks();
        layoutStand();  // 줄 수가 바뀌면 위치 막대가 생기거나 없어진다

        // 문서 줄의 정보: 템포 · 박자표 · 마디 수 · 음표 수
        juce::String info;

        if (score != nullptr)
        {
            // 템포가 바뀌는 악보는 가장 느린 템포와 가장 빠른 템포를 적는다.
            auto slowest = score->tempo.bpmAt (0.0), fastest = slowest;

            for (const auto& anchor : score->tempo.getAnchors())
            {
                slowest = std::min (slowest, anchor.bpm);
                fastest = std::max (fastest, anchor.bpm);
            }

            const auto tempoText = fastest - slowest < 0.05 ? formatBpm (slowest)
                                                             : formatBpm (slowest).upToLastOccurrenceOf (" BPM", false, false) + " ~ " + formatBpm (fastest);

            info << tempoText << ui::separator() << juce::String (score->signatureTop()) + "/" + juce::String (score->signatureBottom())
                 << ui::separator() << juce::String (score->barCount()) + ko ("마디");
            infoShort = info;
            info << ui::separator() << ko ("음표 ") + ui::withCommas (static_cast<int> (score->notes.size()));
        }
        else
        {
            infoShort = {};
        }

        infoFull = info;
        infoLabel.setText (info, juce::dontSendNotification);
        layoutDocumentRow (documentRow);

        // 애매한 음표: 노란 칩 [⚠ 애매한 음표 n | ‹ ›] (누르면 차례로 찾아간다)
        const auto uncertain = score == nullptr ? 0
                             : static_cast<int> (std::count_if (score->notes.begin(), score->notes.end(),
                                                                [] (const hvd::ScoreNote& note) { return (note.flags & hvd::ScoreNote::uncertain) != 0; }));

        if (uncertain != numUncertain)
        {
            numUncertain = uncertain;
            uncertainChip.setText (ko ("애매한 음표 ") + ui::withCommas (uncertain));
            uncertainChip.setVisible (uncertain > 0);
            resized();
        }

        if (score == nullptr)
            setEditing (false);
    }

    updateButtons();
}

void ScorePage::updateButtons()
{
    const auto& scores = session.getScores();
    const auto* score = scores.getCurrent();
    const auto has = score != nullptr;
    const auto editing = isEditing();

    auto first = -1, last = -1;
    const auto selected = scoreView.getSelectedBars (first, last);
    const auto making = session.isMakingVideo();
    const auto recording = session.isScoreRecording();

    // 열린 곡의 새 악보를 받아 적는 동안에는 고른 악보(다른 곡의 것)를 감춘다.
    const auto fresh = recording && session.getScoreRecordingKind() == Session::ScoreRecording::newForSong;
    const auto empty = ! has || fresh;
    scoreView.setVisible (! empty);
    emptyTitle.setVisible (empty);
    emptyLabel.setVisible (empty);
    emptyTitle.setText (fresh ? ko ("받아 적는 중") : ko ("악보가 없습니다"), juce::dontSendNotification);
    emptyLabel.setText (fresh ? ko ("마치면 이 곡의 새 악보가 됩니다.")
                              : ko ("친 연주를 가져오거나 빈 악보에 찍어 만듭니다."),
                        juce::dontSendNotification);
    newScoreButton.setVisible (! has && ! recording);
    emptyImportButton.setVisible (! has && ! recording);

    // [자동연주 | 악기 ▾]: 악보가 있으면 (곡이 열려 있지 않으면 드럼만 친다). 악보에 더하며 받아 적는 동안에는 악기 목록.
    // 곡의 새 악보를 받아 적는 동안에는 드럼이 칠 음표가 없으니 숨긴다.
    playButton.update (has && ! recording, ko ("악보가 없습니다"));
    playButton.setVisible ((has || recording) && ! fresh);

    // 구간 반복: 고른 마디가 있거나 이미 되풀이하는 중일 때. 곡이 이어진 악보는 그 곡이 열려 있어야 한다.
    auto loopFirst = -1, loopLast = -1;
    const auto looping = session.getScoreLoop (loopFirst, loopLast);
    scoreView.setLoopBars (looping ? loopFirst : -1, looping ? loopLast : -1);

    ScoreToolbar::State tools;
    tools.hasScore = has;
    tools.recording = recording;
    tools.looping = looping;
    tools.canLoop = has && (looping || selected) && (! score->hasSong() || session.isTrackOfScore());
    tools.tempoFixOpen = isTempoFixOpen();
    tools.recordFromTick = startTickForTools();
    toolbar.update (tools);

    // [영상 만들기 | 가로 ▾]: 마디를 골라 두었으면 그 마디만, 만드는 중이면 [취소]
    const auto videoText = making ? ko ("취소") : selected ? ko ("구간 영상") : ko ("영상 만들기");

    if (videoButton.getMainButton().getButtonText() != videoText)
    {
        videoButton.setText (videoText);
        videoButton.setIcon (making ? ui::Icon::stop : ui::Icon::video);
        layoutKey = -1;    // 폭이 바뀐다
    }

    if (const auto choice = videoorientation::menuText (session); choice != videoButton.getMenuValue())
    {
        videoButton.setMenuText ({}, choice);
        layoutKey = -1;
    }

    videoButton.setEnabled ((has && ! recording) || making);
    videoButton.setTooltips (making ? ko ("영상 만들기 취소")
                                    : videoorientation::showsScore (session) ? ko ("드럼이 악보대로 치는 MP4 · 마디를 고르면 그 마디만")
                                                                               : ko ("드럼이 악보대로 치는 MP4 (악보 없이) · 마디를 고르면 그 마디만"),
                             videoorientation::menuTooltip() + ko (" · 악보 보이기"));

    // 편집 막대와 평소의 도구 줄은 같은 자리를 나눠 쓴다.
    toolbar.setVisible (! editing);
    editBar.setVisible (editing);
    editBar.setState (selected ? first : -1, selected ? last : -1, ! clip.isEmpty(), scores.canUndo(), scores.canRedo());

    // 보이는 부품이 바뀌면 다시 놓는다.
    if (const auto key = (has ? 1 : 0) | (empty ? 2 : 0) | (editing ? 4 : 0) | (recording ? 8 : 0) | (toolbar.hasContent() ? 16 : 0)
                         | (playButton.isVisible() ? 32 : 0);
        key != layoutKey)
    {
        layoutKey = key;
        resized();
        repaint();
    }
}

void ScorePage::tick()
{
    trackStrip.update();

    // 악보가 바뀌었으면 다시 그린다 (바뀌었다는 알림이 오기 전이어도, 알림 없이 골라졌어도).
    if (! hasShown || shownSerial != session.getScores().getSerial())
        refresh();

    // 받아 적는 곳(재생선의 마디), 다른 화면에서 바꾼 설정과 구간 반복, 박자 고치기 창
    if (++tickCount % 12 == 0 || isTempoFixOpen() != tempoFixShown)
    {
        tempoFixShown = isTempoFixOpen();
        updateButtons();
    }

    // 이 화면에서 시작한 영상이 다 되면 [취소]를 되돌린다. 진행은 윗줄의 상태 등이, 다 된 알림은 MainComponent가 한 번 띄운다.
    if (videoStartedHere && ! session.isMakingVideo())
    {
        videoStartedHere = false;
        updateButtons();
    }

    const auto* score = session.getScores().getCurrent();

    if (score == nullptr)
        return;

    // 재생선: 자동연주가 드럼만 치는 중이거나 악보의 곡이 열려 있으면 그 자리, 아니면 누른 마디.
    // 재생선이 옮겨 가면(재생, 곡을 옮김) 그 줄로 넘긴다. 멈춰 있는 동안에는 휠로 넘겨 볼 수 있다.
    // 고치는 중에는 넘기지 않는다 (들으면서 고치던 자리가 달아나지 않게).
    const auto live = session.getScorePlayer().isFree() || session.isTrackOfScore();
    const auto tick = live ? session.getScoreTick() : cursorTick;
    scoreView.setPlayhead (tick, tick != shownTick && ! isEditing());

    if (tick != shownTick)
        rowScroller.setPlayheadRow (tick >= 0.0 ? tick / static_cast<double> (score->ticksPerBar()) / scoreView.getBarsPerRow() : -1.0);

    shownTick = tick;
}

double ScorePage::startTickForTools() const
{
    // 지금 재생선부터. 악보의 곡이 열려 있지 않으면 누른 마디부터. 마디를 골라 두었으면 그 마디부터 (고친 것을 바로 들어 본다).
    auto from = session.isTrackOfScore() ? session.getScoreTick() : cursorTick;

    if (auto first = -1, last = -1; scoreView.getSelectedBars (first, last))
        if (const auto* score = session.getScores().getCurrent())
            from = static_cast<double> (first) * static_cast<double> (score->ticksPerBar());

    return from;
}

int ScorePage::startBarForTools() const
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr || score->barCount() <= 0)
        return -1;

    return juce::jlimit (0, score->barCount() - 1, static_cast<int> (std::floor (juce::jmax (0.0, startTickForTools()) / score->ticksPerBar() + 1.0e-6)));
}

//==============================================================================
void ScorePage::togglePlay()
{
    if (session.isScoreAutoplaying())
    {
        session.stopScore();
        return;
    }

    if (const auto error = session.playScore (startTickForTools()); error.isNotEmpty())
        ui::showMessage (ko ("자동연주를 시작하지 못했습니다"), error, ui::NoticeKind::warning);
}

void ScorePage::togglePlayFromSelection()
{
    // 듣던 것이 있으면 멈추고 고른 마디부터 다시 (startTickForTools가 고른 마디를 따른다).
    session.stopScore();
    togglePlay();
}

void ScorePage::toggleRecording()
{
    // 자리는 [자동연주]와 같다: 고른 마디, 없으면 지금 재생선 (악보의 곡이 열려 있지 않으면 누른 마디).
    const auto from = startTickForTools();

    if (! session.isScoreRecording())
    {
        setEditing (false);
        updateButtons();    // 받아 적는 곳 글이 시작하는 마디를 지금 자리로 잡아 둔다 (받아 적는 동안은 그대로 적는다)
    }

    scorecontrols::toggleRecording (session, from);
    updateButtons();
}

void ScorePage::toggleLoop()
{
    // 켜면 고른 마디들을 되풀이하고, 끄면 그만둔다.
    auto first = -1, last = -1;

    if (toolbar.isLoopOn() && scoreView.getSelectedBars (first, last))
        session.setScoreLoop (first, last - first + 1);
    else
        session.setScoreLoop (0, 0);

    updateButtons();
}

void ScorePage::goToBar (int bar)
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr)
        return;

    const auto tick = static_cast<double> (bar) * static_cast<double> (score->ticksPerBar());
    cursorTick = tick;

    if (session.isScoreAutoplaying())
        session.playScore (tick);
    else if (session.isTrackOfScore())
        session.getTrack().seek (score->secondsOfTick (tick));
}

void ScorePage::stepBar (int direction)
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr || direction == 0)
        return;

    auto bar = session.stepScoreBar (direction);

    if (bar < 0)
    {
        // 악보의 곡이 열려 있지 않다: [자동연주]가 시작할 자리만 옮긴다.
        const auto perBar = static_cast<double> (score->ticksPerBar());
        bar = juce::jlimit (0, score->barCount() - 1, static_cast<int> (std::floor (cursorTick / perBar)) + (direction > 0 ? 1 : -1));
        cursorTick = static_cast<double> (bar) * perBar;
    }

    scoreView.showBar (bar);
}

void ScorePage::stepSection (int direction)
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr || direction == 0)
        return;

    auto bar = session.stepScoreSection (direction);

    if (bar < 0)
    {
        // 악보의 곡이 열려 있지 않다: [자동연주]가 시작할 자리만 옮긴다.
        const auto perBar = static_cast<double> (score->ticksPerBar());
        bar = hvd::sectionBarFrom (*score, static_cast<int> (std::floor (cursorTick / perBar)), direction);
        cursorTick = static_cast<double> (bar) * perBar;
    }

    scoreView.showBar (bar);
}

void ScorePage::toggleVideo()
{
    if (session.isMakingVideo())
    {
        session.cancelVideo();
        updateButtons();
        return;
    }

    // 마디를 골라 두었으면 그 마디만, 아니면 악보 전체.
    auto first = 0, count = 0;

    if (auto last = -1; scoreView.getSelectedBars (first, last))
        count = last - first + 1;
    else
        first = 0;

    if (const auto error = session.startScoreVideo (first, count); error.isNotEmpty())
        ui::showMessage (ko ("영상을 만들지 못했습니다"), error, ui::NoticeKind::warning);
    else
        videoStartedHere = true;

    updateButtons();
}

void ScorePage::scaleTempo (double factor)
{
    session.stopScore();    // 박 격자가 바뀌면 재생선의 자리도 달라진다. 멈추고 다시 듣게 한다
    edit ([factor] (hvd::Score& score) { hvd::scaleTempo (score, factor); });
}

void ScorePage::shiftBarLines (int beats)
{
    session.stopScore();
    edit ([beats] (hvd::Score& score) { hvd::shiftBarLines (score, beats); });
}

void ScorePage::edit (const std::function<void (hvd::Score&)>& change)
{
    if (const auto error = session.changeScore (change); error.isNotEmpty())
        ui::showMessage (ko ("악보를 고치지 못했습니다"), error, ui::NoticeKind::warning);
}

void ScorePage::audition (const std::string& pad, float velocity)
{
    const auto* kit = session.getKit();

    if (kit == nullptr)
        return;

    auto index = kit->findPad (pad);

    if (hvd::DrumPart part; index < 0 && hvd::drumPartOfPad (pad, part))
        index = kit->findPad (hvd::preferredPadOf (part));

    if (index >= 0)
        session.previewPad (index, velocity, hvd::HitSource::screen, false);
}

//==============================================================================
void ScorePage::setEditing (bool shouldEdit)
{
    shouldEdit = shouldEdit && session.getScores().getCurrent() != nullptr;
    scoreView.setEditing (shouldEdit);
    // 숨어 있을 때(바뀜 알림으로 편집을 마칠 때)는 건드리지 않는다: 지금 보이는 킷 · 키 배열 화면이 켠 값을 지우지 않게.
    if (isVisible())
        session.setControlShortcuts (usesControlShortcuts());
    updateButtons();
    resized();
    repaint();    // 보면대 테두리
}

bool ScorePage::canStopJob (statusjobs::Job job) const
{
    // 도구 줄의 [마치기], [자동연주 | 악기 ▾]의 [멈춤], 윗줄의 [취소]가 보이고 눌릴 때만 (편집 막대일 때는 [마치기]가 없다)
    const auto shown = [] (const juce::Component& component) { return component.isVisible() && component.isEnabled(); };

    switch (job)
    {
        case statusjobs::Job::scoreRecording:   return toolbar.canFinishRecording();
        case statusjobs::Job::autoplay:         return session.isScoreAutoplaying() && shown (playButton) && shown (playButton.getMainButton());
        case statusjobs::Job::makingVideo:      return session.isMakingVideo() && shown (videoButton);
        default:                                return false;
    }
}

bool ScorePage::escapePressed()
{
    // 고른 마디를 풀고, 고른 것이 없으면 편집을 마친다.
    if (auto first = -1, last = -1; scoreView.getSelectedBars (first, last))
    {
        scoreView.selectBars (-1, -1);
        return true;
    }

    if (isEditing())
    {
        setEditing (false);
        return true;
    }

    return false;
}

void ScorePage::shortcutPressed (const juce::KeyPress& key)
{
    // 좌우 방향키: 한 마디씩
    if (key == juce::KeyPress::leftKey || key == juce::KeyPress::rightKey)
    {
        stepBar (key == juce::KeyPress::rightKey ? 1 : -1);
        return;
    }

    // PageUp / PageDown: 구간 하나씩 (구간 이름표가 달린 마디로)
    if (key == juce::KeyPress::pageUpKey || key == juce::KeyPress::pageDownKey)
    {
        stepSection (key == juce::KeyPress::pageDownKey ? 1 : -1);
        return;
    }

    // Enter: 자동연주를 시작하고 멈춘다 (스페이스는 드럼 키다). Enter를 드럼 키로 쓰는 키 배열에서는 하지 않는다.
    if (key == juce::KeyPress::returnKey)
    {
        const auto mapping = session.getMapping();
        const auto enterKeys = { hvd::makeKeyCode (0x1c, false), hvd::makeKeyCode (0x1c, true) };
        const auto isDrumKey = mapping != nullptr
                            && std::any_of (enterKeys.begin(), enterKeys.end(), [&mapping] (hvd::KeyCode code) { return ! mapping->onPress[code].empty(); });

        if (! isDrumKey && ! session.isScoreRecording() && session.getScores().getCurrent() != nullptr)
            togglePlay();

        return;
    }

    if (! isEditing())
        return;

    const auto control = key.getModifiers().isCtrlDown();
    const auto code = key.getKeyCode();

    if (control && (code == 'Z' || code == 'z'))
        key.getModifiers().isShiftDown() ? redo() : undo();
    else if (control && (code == 'Y' || code == 'y'))
        redo();
    else if (control && (code == 'C' || code == 'c'))
        copyBars();
    else if (control && (code == 'V' || code == 'v'))
        pasteBars();
    else if (key == juce::KeyPress::deleteKey)
        clearBars();
}

void ScorePage::undo()
{
    if (const auto error = session.undoScore(); error.isNotEmpty())
        ui::showMessage (ko ("되돌리지 못했습니다"), error, ui::NoticeKind::warning);
}

void ScorePage::redo()
{
    if (const auto error = session.redoScore(); error.isNotEmpty())
        ui::showMessage (ko ("다시 하지 못했습니다"), error, ui::NoticeKind::warning);
}

void ScorePage::copyBars()
{
    const auto* score = session.getScores().getCurrent();

    if (auto first = -1, last = -1; score != nullptr && scoreView.getSelectedBars (first, last))
    {
        clip = hvd::copyBars (*score, first, last - first + 1);
        updateButtons();
    }
}

void ScorePage::pasteBars()
{
    if (auto first = -1, last = -1; ! clip.isEmpty() && scoreView.getSelectedBars (first, last))
    {
        edit ([this, first] (hvd::Score& score) { hvd::pasteBars (score, first, clip); });
        refresh();    // 악보가 길어졌으면 마디를 고르기 전에 그림부터 맞춘다
        scoreView.selectBars (first, first + clip.numBars - 1);
    }
}

void ScorePage::repeatBars()
{
    if (auto first = -1, last = -1; scoreView.getSelectedBars (first, last))
    {
        const auto count = last - first + 1;
        edit ([first, count] (hvd::Score& score) { hvd::repeatBars (score, first, count, 1); });

        // 고른 자리를 방금 넣은 마디로 옮긴다. 잇달아 누르면 뒤로 이어 간다.
        refresh();
        scoreView.selectBars (first + count, last + count);
    }
}

void ScorePage::clearBars()
{
    if (auto first = -1, last = -1; scoreView.getSelectedBars (first, last))
        edit ([first, last] (hvd::Score& score) { hvd::clearBars (score, first, last - first + 1); });
}

void ScorePage::insertBars()
{
    if (auto first = -1, last = -1; scoreView.getSelectedBars (first, last))
    {
        session.stopScore();    // 뒤의 마디들이 옮겨 간다
        const auto count = last - first + 1;
        edit ([first, count] (hvd::Score& score) { hvd::insertBars (score, first, count); });

        // 고른 자리는 그대로 둔다: 방금 넣은 빈 마디들이다.
        refresh();
        scoreView.selectBars (first, last);
    }
}

void ScorePage::removeBars()
{
    if (auto first = -1, last = -1; scoreView.getSelectedBars (first, last))
    {
        session.stopScore();
        const auto count = last - first + 1;
        scoreView.selectBars (-1, -1);
        edit ([first, count] (hvd::Score& score) { hvd::removeBars (score, first, count); });
    }
}

//==============================================================================
void ScorePage::editNote (const std::function<int (hvd::Score&)>& change)
{
    auto changed = -1;
    edit ([&change, &changed] (hvd::Score& score) { changed = change (score); });

    if (changed >= 0)
        session.auditionScoreNote (changed);
}

void ScorePage::setNotePad (int note, const std::string& pad)
{
    editNote ([note, &pad] (hvd::Score& score) { return hvd::setNotePad (score, note, pad); });
}

void ScorePage::setNoteDynamics (int note, hvd::NoteDynamics dynamics)
{
    editNote ([note, dynamics] (hvd::Score& score)
    {
        hvd::setNoteDynamics (score, note, dynamics);
        return juce::isPositiveAndBelow (note, static_cast<int> (score.notes.size())) ? note : -1;
    });
}

void ScorePage::setNoteGrace (int note, hvd::NoteGrace grace)
{
    editNote ([note, grace] (hvd::Score& score)
    {
        hvd::setNoteGrace (score, note, grace);
        return juce::isPositiveAndBelow (note, static_cast<int> (score.notes.size())) ? note : -1;
    });
}

void ScorePage::setNoteRoll (int note, hvd::NoteRoll roll)
{
    editNote ([note, roll] (hvd::Score& score)
    {
        hvd::setNoteRoll (score, note, roll);
        return juce::isPositiveAndBelow (note, static_cast<int> (score.notes.size())) ? note : -1;
    });
}

void ScorePage::removeNote (int note)
{
    edit ([note] (hvd::Score& score)
    {
        if (juce::isPositiveAndBelow (note, static_cast<int> (score.notes.size())))
            score.notes.erase (score.notes.begin() + note);
    });
}

void ScorePage::goToNextUncertain()
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr)
        return;

    focusUncertain (hvd::nextUncertainNote (*score, scoreView.getFocusNote()));
}

void ScorePage::goToPreviousUncertain()
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr || score->notes.empty())
        return;

    // 짚은 음표 앞에서부터 거꾸로 (처음에서는 끝으로 돈다).
    const auto count = static_cast<int> (score->notes.size());
    const auto from = scoreView.getFocusNote() >= 0 ? scoreView.getFocusNote() : count;

    for (int step = 1; step <= count; ++step)
    {
        const auto index = ((from - step) % count + count) % count;

        if ((score->notes[static_cast<std::size_t> (index)].flags & hvd::ScoreNote::uncertain) != 0)
        {
            focusUncertain (index);
            return;
        }
    }
}

void ScorePage::focusUncertain (int note)
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr || ! juce::isPositiveAndBelow (note, static_cast<int> (score->notes.size())))
        return;

    // 그 마디로 가서(곡도 그리로, Enter를 누르면 거기서부터 들린다) 음표를 짚는다.
    const auto bar = juce::jmax (0, score->barOfTick (score->notes[static_cast<std::size_t> (note)].tick));
    goToBar (bar);
    scoreView.showBar (bar);
    scoreView.setFocusNote (note);
}

void ScorePage::confirmNote (int note)
{
    edit ([note] (hvd::Score& score) { hvd::confirmNote (score, note); });
}

void ScorePage::addHairpin (std::int64_t fromTick, std::int64_t toTick, bool louder)
{
    edit ([fromTick, toTick, louder] (hvd::Score& score)
    {
        // 악보의 끝을 넘지 않게 한다.
        const auto end = static_cast<std::int64_t> (score.barCount()) * score.ticksPerBar();
        hvd::addHairpin (score, fromTick, std::min (toTick, end), louder);
    });
}

void ScorePage::removeHairpin (int hairpin)
{
    edit ([hairpin] (hvd::Score& score) { hvd::removeHairpin (score, hairpin); });
}

void ScorePage::flipHairpin (int hairpin)
{
    edit ([hairpin] (hvd::Score& score)
    {
        if (juce::isPositiveAndBelow (hairpin, static_cast<int> (score.hairpins.size())))
            score.hairpins[static_cast<std::size_t> (hairpin)].louder = ! score.hairpins[static_cast<std::size_t> (hairpin)].louder;
    });
}

juce::String ScorePage::padLabel (const std::string& pad) const
{
    if (const auto* kit = session.getKit())
        if (const auto index = kit->findPad (pad); index >= 0 && ! kit->pads[static_cast<std::size_t> (index)].name.empty())
            return fromUtf8 (kit->pads[static_cast<std::size_t> (index)].name);

    return fromUtf8 (pad);
}

void ScorePage::setTempoFromSelection (double bpm)
{
    if (auto first = -1, last = -1; scoreView.getSelectedBars (first, last))
    {
        session.stopScore();    // 박 격자가 바뀌면 재생선의 자리도 달라진다
        edit ([first, bpm] (hvd::Score& score) { hvd::setTempoFromBar (score, first, bpm); });
    }
}

void ScorePage::setMarkOfSelection (const juce::String& text)
{
    if (auto first = -1, last = -1; scoreView.getSelectedBars (first, last))
        edit ([first, &text] (hvd::Score& score) { hvd::setMark (score, first, text.trim().toStdString()); });
}

void ScorePage::setBarsPerRow (int bars)
{
    scoreView.setBarsPerRow (bars);
    session.setSetting ("scoreBarsPerRow", scoreView.getBarsPerRow());
    updateRowMarks();
    layoutStand();
}

void ScorePage::updateRowMarks()
{
    // 위치 막대의 눈금: 구간 이름표가 달린 마디의 줄
    std::vector<int> rows;

    if (const auto* score = session.getScores().getCurrent())
        for (const auto& mark : score->marks)
            rows.push_back (mark.bar / scoreView.getBarsPerRow());

    rowScroller.setMarks (std::move (rows));
}

void ScorePage::setBeatsPerBar (int beats)
{
    setTimeSignature (beats, false);
}

void ScorePage::setTimeSignature (int beats, bool compound)
{
    session.stopScore();
    scoreView.selectBars (-1, -1);    // 마디가 다시 세어진다
    edit ([beats, compound] (hvd::Score& score) { hvd::setTimeSignature (score, beats, compound); });
    refresh();    // 칸 버튼이 바로 바뀌게
}

void ScorePage::applyGrid()
{
    const auto* score = session.getScores().getCurrent();
    editBar.setCompound (score != nullptr && score->compound);
    scoreView.setGrid (editBar.getCellsPerBeat());
}

//==============================================================================
void ScorePage::createNewScore()
{
    // 이름을 묻지 않는다 (이름은 ⋯의 이름 바꾸기로). 목록에 같은 이름이 있으면 번호를 붙인다.
    const auto& scores = session.getScores();
    juce::StringArray labels;

    for (const auto& name : scores.getNames())
        labels.add (scores.labelOf (name));

    auto name = ko ("새 악보");

    for (int number = 2; labels.contains (name); ++number)
        name = ko ("새 악보 ") + juce::String (number);

    if (const auto error = session.newScore (name); error.isNotEmpty())
        ui::showMessage (ko ("악보를 만들지 못했습니다"), error, ui::NoticeKind::warning);
    else
        setEditing (true);
}

void ScorePage::showVideoMenu()
{
    makeVideoMenu().showMenuAsync (juce::PopupMenu::Options().withTargetComponent (videoButton.getMenuTarget()));
}

juce::PopupMenu ScorePage::makeVideoMenu()
{
    // 반주 · 녹음, 연습 기록과 같은 메뉴와 설정 (VideoOrientation.h). 악보를 보일지는 여기에만 있다.
    const auto refresh = [safe = juce::Component::SafePointer<ScorePage> (this)]
    {
        if (safe != nullptr)
            safe->updateButtons();
    };

    auto menu = videoorientation::makeMenu (session, refresh);
    const auto shown = videoorientation::showsScore (session);
    menu.addSectionHeader (ko ("악보"));
    menu.addItem (juce::PopupMenu::Item (ko ("악보 보이기")).setTicked (shown).setAction ([this, shown, refresh]
    {
        session.setSetting ("videoScore", ! shown);
        refresh();
    }));
    return menu;
}

//==============================================================================
ScorePage::RowScroller::RowScroller (ScoreView& viewToFollow)
    : view (viewToFollow)
{
    setWantsKeyboardFocus (false);
    setMouseClickGrabsKeyboardFocus (false);
    setMouseCursor (juce::MouseCursor::PointingHandCursor);
    setRepaintsOnMouseActivity (true);
    setTooltip (ko ("보고 있는 자리 · 누르거나 끌어 넘김 (눈금은 구간 이름표)"));
}

void ScorePage::RowScroller::setMarks (std::vector<int> rowsWithNames)
{
    if (rowsWithNames != marks)
    {
        marks = std::move (rowsWithNames);
        repaint();
    }
}

void ScorePage::RowScroller::setPlayheadRow (double row)
{
    if (std::abs (row - playheadRow) * static_cast<double> (getHeight()) / juce::jmax (1, view.getNumRows()) >= 0.5)
    {
        playheadRow = row;
        repaint();
    }
}

bool ScorePage::RowScroller::isNeeded() const
{
    return view.getNumRows() > view.getNumVisibleRows();
}

void ScorePage::RowScroller::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();
    const auto rows = juce::jmax (1, view.getNumRows());
    const auto height = static_cast<float> (getHeight());
    const auto yOf = [rows, height] (double row) { return static_cast<float> (row / rows) * height; };
    const auto centre = static_cast<float> (getWidth()) * 0.5f;

    // 홈과 보이는 줄(손잡이)
    g.setColour (t.line);
    g.fillRoundedRectangle (juce::Rectangle<float> (centre - 2.0f, 0.0f, 4.0f, height), 2.0f);

    const auto top = yOf (view.getFirstRow());
    const auto bottom = juce::jmin (height, yOf (view.getFirstRow() + view.getNumVisibleRows()));
    g.setColour (isMouseOverOrDragging() ? t.onLine : t.lineStrong);
    g.fillRoundedRectangle (juce::Rectangle<float> (centre - 3.0f, top, 6.0f, juce::jmax (8.0f, bottom - top)), 3.0f);

    // 구간 이름표가 있는 줄: 옅은 눈금
    g.setColour (t.muted);

    for (const auto row : marks)
        g.fillRect (juce::Rectangle<float> (0.0f, yOf (row) - 0.5f, static_cast<float> (getWidth()), 1.0f));

    // 재생선이 있는 줄
    if (playheadRow >= 0.0)
    {
        g.setColour (t.flame);
        g.fillRect (juce::Rectangle<float> (0.0f, yOf (playheadRow) - 1.0f, static_cast<float> (getWidth()), 2.0f));
    }
}

void ScorePage::RowScroller::scrollTo (float y)
{
    // 누른 자리가 보이는 줄들의 가운데에 오게
    const auto rows = juce::jmax (1, view.getNumRows());
    const auto row = y / static_cast<float> (juce::jmax (1, getHeight())) * static_cast<float> (rows) - static_cast<float> (view.getNumVisibleRows()) * 0.5f;
    view.setFirstRow (juce::jlimit (0, juce::jmax (0, rows - view.getNumVisibleRows()), juce::roundToInt (row)));
    repaint();
}

void ScorePage::RowScroller::mouseDown (const juce::MouseEvent& event)
{
    scrollTo (event.position.y);
}

void ScorePage::RowScroller::mouseDrag (const juce::MouseEvent& event)
{
    scrollTo (event.position.y);
}

void ScorePage::RowScroller::mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails& wheel)
{
    // 휠은 악보 위에서처럼 한 줄씩 넘긴다.
    if (wheel.deltaY != 0.0f)
    {
        view.setFirstRow (juce::jlimit (0, juce::jmax (0, view.getNumRows() - view.getNumVisibleRows()), view.getFirstRow() + (wheel.deltaY < 0.0f ? 1 : -1)));
        repaint();
    }
}

//==============================================================================
void ScorePage::paint (juce::Graphics& g)
{
    const auto& t = ui::theme();

    // 문서 줄의 나눔선
    if (infoDivider >= 0)
    {
        g.setColour (t.line);
        g.fillRect (infoDivider, ui::size::control / 2 - 10 + 3, 1, 20);
    }

    if (stand.isEmpty())
        return;

    // 보면대: 떠 있는 판 (그림자), 위에 도구 줄 띠, 아래에 턱. 고치는 중에는 테두리를 밝힌다.
    const auto box = stand.toFloat();
    juce::Path shape;
    shape.addRoundedRectangle (box, t.radius.panel);
    t.elevation.floating.drawForPath (g, shape);

    g.setColour (t.stand);
    g.fillPath (shape);

    {
        juce::Graphics::ScopedSaveState saved (g);
        g.reduceClipRegion (shape);
        g.setColour (t.line);

        if (! standHead.isEmpty())
            g.fillRect (stand.getX(), standHead.getBottom(), stand.getWidth(), 1);

        g.setColour (t.lip);
        g.fillRect (stand.withTop (stand.getBottom() - ui::size::lip));
        g.setColour (t.line);
        g.fillRect (stand.getX(), stand.getBottom() - ui::size::lip, stand.getWidth(), 1);
    }

    g.setColour (isEditing() ? t.onLine : t.line);
    g.drawRoundedRectangle (box.reduced (0.5f), t.radius.panel, 1.0f);
}

void ScorePage::resized()
{
    auto area = getLocalBounds();

    // 문서 줄
    layoutDocumentRow (area.removeFromTop (36));
    area.removeFromTop (ui::space::small + 2);

    // 아래 줄: 반주 (연주 화면과 같은 띠: 높이 size::transport, 위로 8px)
    trackStrip.setBounds (area.removeFromBottom (juce::jmin (ui::size::transport, area.getHeight() / 5)));
    area.removeFromBottom (8);

    stand = area;
    layoutStand();
}

void ScorePage::layoutDocumentRow (juce::Rectangle<int> row)
{
    // 왼쪽: 목록 · 복제 · 백업 · ⋯ | 정보 [애매한 음표]   오른쪽: [영상 만들기 | 가로 ▾]
    documentRow = row;
    const auto centred = [&row] (int width, int height) { return juce::Rectangle<int> (width, height).withCentre ({ 0, row.getCentreY() }); };

    const auto videoWidth = videoButton.getIdealWidth();
    videoButton.setBounds (centred (videoWidth, ui::size::control).withRightX (row.getRight()));
    row.removeFromRight (videoWidth + ui::space::large);

    documents->setBounds (centred (juce::jmin (documents->getIdealWidth(), row.getWidth()), ui::size::control).withX (row.getX()));
    row.removeFromLeft (documents->getWidth());

    infoDivider = infoFull.isNotEmpty() ? row.getX() + 12 : -1;
    row.removeFromLeft (25);

    // 자리가 모자라면 음표 수를 뺀다 (템포 · 박자표 · 마디는 남긴다).
    {
        const auto chipWidth = uncertainChip.isVisible() ? uncertainChip.getIdealWidth() + ui::space::medium : 0;
        infoLabel.setText (infoFull, juce::dontSendNotification);

        if (ui::textWidth (infoLabel) + chipWidth > row.getWidth())
            infoLabel.setText (infoShort, juce::dontSendNotification);
    }

    if (uncertainChip.isVisible())
    {
        const auto chipWidth = uncertainChip.getIdealWidth();
        const auto infoWidth = juce::jmin (ui::textWidth (infoLabel), juce::jmax (0, row.getWidth() - chipWidth - ui::space::medium));
        infoLabel.setBounds (centred (infoWidth, ui::size::control).withX (row.getX()));
        row.removeFromLeft (infoWidth + (infoWidth > 0 ? ui::space::medium : 0));
        uncertainChip.setBounds (centred (juce::jmin (chipWidth, row.getWidth()), ui::size::control).withX (row.getX()));
    }
    else
    {
        infoLabel.setBounds (centred (juce::jmin (ui::textWidth (infoLabel), row.getWidth()), ui::size::control).withX (row.getX()));
    }
}

void ScorePage::layoutStand()
{
    // 보면대 위의 도구 줄 띠: 1200px보다 좁은 창에서는 44, 아니면 48
    // 악보도 곡도 없으면 띠에 놓을 것이 없다: 접는다 (빈 화면의 [새 악보] · [연주 가져오기]만).
    const auto narrow = getWidth() + 2 * ui::space::large < 1200;
    const auto headShown = isEditing() || playButton.isVisible() || toolbar.hasContent();
    auto inside = stand.reduced (1);
    standHead = inside.removeFromTop (headShown ? (narrow ? 44 : 48) : 0);

    auto head = standHead.reduced (10, 0);
    const auto centred = [&head] (int width) { return juce::Rectangle<int> (width, ui::size::control).withCentre ({ 0, head.getCentreY() }); };

    if (playButton.isVisible())
    {
        const auto width = playButton.getIdealWidth();
        playButton.setBounds (centred (width).withX (head.getX()));
        head.removeFromLeft (width + ui::space::small);
    }

    toolbar.setBounds (head);
    editBar.setBounds (head);

    // 악보: 턱 위까지. 오른쪽에 위치 막대 (넘길 줄이 있을 때만)
    if (headShown)
        inside.removeFromTop (1);
    inside.removeFromBottom (ui::size::lip);
    sheet = inside;

    auto score = inside.reduced (ui::space::small, ui::space::small);
    scoreView.setBounds (score);

    auto scrolls = scoreView.isVisible() && rowScroller.isNeeded();

    if (scrolls)
    {
        rowScroller.setBounds (score.removeFromRight (10).reduced (0, ui::space::small));
        score.removeFromRight (ui::space::tight);
        scoreView.setBounds (score);

        // 좁히면 줄 사이가 작아져 줄이 다 들어갈 수 있다: 그때는 막대를 빼고 좁힌 그대로 둔다
        // (넓히면 다시 넘쳐 막대가 생겼다 없어졌다 하지 않게).
        scrolls = rowScroller.isNeeded();
    }

    rowScroller.setVisible (scrolls);

    // 빈 화면: 가운데에 제목, 설명, [새 악보] [연주 가져오기]
    auto middle = sheet.withSizeKeepingCentre (sheet.getWidth() - 32, 24 + 8 + 40 + 16 + ui::size::control);
    emptyTitle.setBounds (middle.removeFromTop (24));
    middle.removeFromTop (8);
    emptyLabel.setBounds (middle.removeFromTop (40).withSizeKeepingCentre (juce::jmin (sheet.getWidth() - 32, ui::textWidth (emptyLabel)), 40));
    middle.removeFromTop (16);

    const auto newWidth = ui::idealButtonWidth (newScoreButton), importWidth = ui::idealButtonWidth (emptyImportButton);
    auto buttons = middle.removeFromTop (ui::size::control).withSizeKeepingCentre (newWidth + ui::space::small + importWidth, ui::size::control);
    newScoreButton.setBounds (buttons.removeFromLeft (newWidth));
    buttons.removeFromLeft (ui::space::small);
    emptyImportButton.setBounds (buttons);
}
