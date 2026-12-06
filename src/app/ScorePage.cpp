#include "ScorePage.h"

#include <algorithm>
#include <cmath>

#include "Format.h"
#include "ScoreControls.h"
#include "ScoreImport.h"
#include "ScoreSheet.h"
#include "core/StandardPads.h"

namespace
{

constexpr int maxMenuTakes = 15;       // [연주 가져오기] 메뉴에 올릴 연주 수
constexpr double slowestBpm = 40.0;    // 템포를 절반·두 배로 볼 수 있는 범위
constexpr double fastestBpm = 320.0;

// 찍는 칸: 편집 막대의 버튼 순서대로 (8분, 16분, 셋잇단, 32분, 여섯잇단).
// 겹박자(박이 점4분음표)에서는 8분(박을 셋으로), 16분(여섯으로), 2잇단, 4잇단이다.
constexpr int grids[] = { 2, 4, 3, 8, 6 };
constexpr int compoundGrids[] = { 3, 6, 2, 4 };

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
    documents = std::make_unique<DocumentBar> (makeDocumentSource());
    documents->addMenuItem (ko ("새 악보"), [this] { promptNewScore(); });
    documents->addMenuItem (ko ("MIDI 가져오기"), [this] { importMidi(); });
    documents->addSubmenu (ko ("내보내기"), [this]
    {
        juce::PopupMenu menu;
        const auto has = session.getScores().getCurrent() != nullptr;
        menu.addItem ("MIDI", has, false, [this] { exportMidi(); });
        menu.addItem ("PDF", has, false, [this] { exportSheet (true); });
        menu.addItem (ko ("그림"), has, false, [this] { exportSheet (false); });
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
    });
    documents->addSubmenu (ko ("받아 적기"), [this]
    {
        // 켜고 끄는 것 둘: 한 마디 세고 시작하기, 친 악기의 옛 음표를 지우고 적기
        juce::PopupMenu menu;
        const auto countIn = static_cast<bool> (session.getSetting ("countIn", true));
        const auto replace = static_cast<bool> (session.getSetting ("recordReplace", false));
        menu.addItem (ko ("카운트인"), true, countIn, [this, countIn] { session.setSetting ("countIn", ! countIn); });
        menu.addItem (ko ("덮어쓰기"), true, replace, [this, replace] { session.setSetting ("recordReplace", ! replace); });
        return menu;
    });
    documents->addSubmenu (ko ("한 줄 마디 수"), [this]
    {
        juce::PopupMenu menu;

        for (const auto bars : { 2, 3, 4, 6, 8 })
            menu.addItem (juce::String (bars), true, scoreView.getBarsPerRow() == bars, [this, bars] { setBarsPerRow (bars); });

        return menu;
    });
    documents->addToggleItem (ko ("음표 색"), [this] { return static_cast<bool> (session.getSetting ("scoreColours", true)); }, [this]
    {
        session.setSetting ("scoreColours", ! static_cast<bool> (session.getSetting ("scoreColours", true)));
        scoreView.setColoured (static_cast<bool> (session.getSetting ("scoreColours", true)));
    });
    documents->addMenuItem (ko ("삭제"), [this] { confirmRemove(); }, true);
    addAndMakeVisible (*documents);

    ui::setupButton (*this, playButton, ko ("자동연주"), [this] { togglePlay(); });
    ui::setButtonKind (playButton, ui::ButtonKind::primary);
    playButton.setTooltip (ko ("드럼이 악보대로 칩니다 (Enter). 마디를 누르면 거기서부터 칩니다"));

    ui::setupButton (*this, voicesButton, {}, [this] { scorecontrols::showVoicesMenu (session, voicesButton); });
    voicesButton.setTooltip (ko ("자동연주가 대신 칠 악기. 킥만 고르면 킥은 드럼이 치고 나머지는 직접 칩니다"));

    ui::setupToggle (*this, loopToggle, ko ("구간 반복"), [this] { toggleLoop(); });
    loopToggle.setTooltip (ko ("고른 마디만 되풀이해 듣습니다. 자동연주와 받아 적기가 그 마디들을 돕니다. 마디는 줄 위쪽의 번호를 끌어 고릅니다"));

    scorecontrols::setupRecordButton (*this, recordButton, [this] { toggleRecording(); });

    ui::setupButton (*this, importButton, ko ("연주 가져오기"), [this] { showTakeMenu(); });
    importButton.setTooltip (ko ("곡을 틀고 친 연주를 박자에 맞춰 악보로 만듭니다"));

    ui::setupButton (*this, editButton, ko ("편집"), [this] { setEditing (true); });
    editButton.setTooltip (ko ("악보를 눌러 음표를 넣고 뺍니다"));

    ui::setupButton (*this, videoButton, ko ("영상 만들기"), [this] { toggleVideo(); });
    videoButton.setTooltip (ko ("드럼이 악보대로 치는 영상을 악보와 함께 녹음 폴더에 MP4로 저장. 줄 위쪽의 마디 번호를 끌어 고르면 그 마디만"));
    ui::setupToggle (*this, portraitToggle, ko ("세로"), [this] { session.setSetting ("videoPortrait", portraitToggle.getToggleState()); },
                     static_cast<bool> (session.getSetting ("videoPortrait", false)));
    portraitToggle.setTooltip (ko ("세로로 긴 영상(1080 x 1920)으로 만든다"));
    ui::setupLabel (*this, videoLabel, {}, ui::Text::caption);

    ui::setupLabel (*this, tempoCaption, ko ("템포"), ui::Text::caption);
    ui::setupButton (*this, halveButton, ko ("절반"), [this] { scaleTempo (0.5); });
    ui::setupButton (*this, doubleButton, ko ("두 배"), [this] { scaleTempo (2.0); });
    halveButton.setTooltip (ko ("음표가 너무 성기게 적혔으면 템포를 절반으로 봅니다"));
    doubleButton.setTooltip (ko ("음표가 너무 촘촘하게 적혔으면 템포를 두 배로 봅니다"));

    ui::setupLabel (*this, barCaption, ko ("마디줄"), ui::Text::caption);
    ui::setupButton (*this, earlierButton, ko ("◀"), [this] { shiftBarLines (-1); });
    ui::setupButton (*this, laterButton, ko ("▶"), [this] { shiftBarLines (1); });
    earlierButton.setTooltip (ko ("마디줄을 한 박 앞으로 옮깁니다"));
    laterButton.setTooltip (ko ("마디줄을 한 박 뒤로 옮깁니다"));

    // 편집 막대
    ui::setupLabel (*this, gridCaption, ko ("칸"), ui::Text::caption);
    ui::setupSegmented (*this, gridButtons, juce::StringArray (ko ("8분"), ko ("16분"), ko ("셋잇단"), ko ("32분"), ko ("6잇단")), 2,
                        [this] (int index)
                        {
                            gridIndex = index;
                            applyGrid();
                        });
    gridButtons[1].setToggleState (true, juce::dontSendNotification);

    ui::setupButton (*this, undoButton, ko ("되돌리기"), [this] { undo(); });
    ui::setupButton (*this, redoButton, ko ("다시"), [this] { redo(); });
    ui::setupButton (*this, copyButton, ko ("복사"), [this] { copyBars(); });
    ui::setupButton (*this, pasteButton, ko ("붙이기"), [this] { pasteBars(); });
    ui::setupButton (*this, repeatButton, ko ("되풀이"), [this] { repeatBars(); });
    ui::setupButton (*this, clearButton, ko ("비우기"), [this] { clearBars(); });
    ui::setupButton (*this, barsButton, ko ("마디"), [this] { showBarMenu (false); });
    ui::setupButton (*this, doneButton, ko ("완료"), [this] { setEditing (false); });
    ui::setButtonKind (undoButton, ui::ButtonKind::quiet);
    ui::setButtonKind (redoButton, ui::ButtonKind::quiet);
    undoButton.setTooltip (ko ("되돌리기 (Ctrl+Z)"));
    redoButton.setTooltip (ko ("다시 (Ctrl+Y)"));
    copyButton.setTooltip (ko ("고른 마디를 복사합니다 (Ctrl+C). 마디는 줄 위쪽의 번호를 누르거나 끌어 고릅니다"));
    pasteButton.setTooltip (ko ("복사한 마디를 고른 마디부터 넣습니다 (Ctrl+V)"));
    repeatButton.setTooltip (ko ("고른 마디를 바로 뒤에 한 번 더 넣습니다"));
    clearButton.setTooltip (ko ("고른 마디의 음표를 지웁니다 (Delete)"));
    barsButton.setTooltip (ko ("고른 마디에 할 일: 마디 넣기와 빼기, 구간 이름표, 템포 바꾸기. 번호 띠를 오른쪽 단추로 눌러도 열립니다"));

    ui::setupLabel (*this, infoLabel, {}, ui::Text::caption);
    infoLabel.setJustificationType (juce::Justification::centredRight);

    ui::setupButton (*this, uncertainButton, {}, [this] { goToNextUncertain(); });
    ui::setButtonKind (uncertainButton, ui::ButtonKind::quiet);
    uncertainButton.setTooltip (ko ("다음 애매한 음표로 갑니다. 칸의 경계 가까이에서 쳐서 옆 칸일 수 있는 음표입니다 (옅게 그립니다). "
                                    "옆 칸이 맞으면 끌어 옮기고, 이 칸이 맞으면 오른쪽 단추 메뉴에서 못박습니다"));

    ui::setupLabel (*this, emptyLabel, {}, ui::Text::hint);
    emptyLabel.setJustificationType (juce::Justification::centred);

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

    // 휠: 같은 자리의 다른 소리로. 바뀐 소리를 들려준다.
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

    // 오른쪽 단추: 음표 메뉴 (소리, 세기 표시, 꾸밈음, 나눠 치기, 삭제)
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

    addAndMakeVisible (trackStrip);

    session.addChangeListener (this);
    setEditing (false);
    refresh();
}

ScorePage::~ScorePage()
{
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
    session.setControlShortcuts (isEditing());
}

void ScorePage::pageHidden()
{
    // 다른 화면에서는 Ctrl을 누른 채 친 키도 평소처럼 연주된다.
    session.setControlShortcuts (false);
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

            if (score->beatsPerBar() != 4 || score->compound)
                info = juce::String (score->signatureTop()) + "/" + juce::String (score->signatureBottom()) + ui::separator();

            info << tempoText + ui::separator() + juce::String (score->barCount()) + ko ("마디")
                 + ui::separator() + ko ("음표 ") + ui::withCommas (static_cast<int> (score->notes.size()));

        }

        infoLabel.setText (info, juce::dontSendNotification);

        // 애매한 음표의 수는 버튼으로 보인다 (누르면 차례로 찾아간다).
        const auto uncertain = score == nullptr ? 0
                             : static_cast<int> (std::count_if (score->notes.begin(), score->notes.end(),
                                                                [] (const hvd::ScoreNote& note) { return (note.flags & hvd::ScoreNote::uncertain) != 0; }));

        if (uncertain != numUncertain)
        {
            numUncertain = uncertain;
            uncertainButton.setButtonText (ko ("애매한 음표 ") + ui::withCommas (uncertain));
            uncertainButton.setVisible (uncertain > 0);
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
    const auto bpm = has ? score->tempo.bpmAt (0.0) : 0.0;
    const auto editing = isEditing();

    auto first = -1, last = -1;
    const auto selected = scoreView.getSelectedBars (first, last);
    const auto making = session.isMakingVideo();
    const auto recording = session.isScoreRecording();

    // 열린 곡의 새 악보를 받아 적는 동안에는 고른 악보(다른 곡의 것)를 감춘다.
    const auto fresh = recording && session.getScoreRecordingKind() == Session::ScoreRecording::newForSong;
    scoreView.setVisible (has && ! fresh);
    emptyLabel.setVisible (! has || fresh);
    emptyLabel.setText (fresh ? ko ("받아 적는 중입니다. 마치면 이 곡의 새 악보가 됩니다.")
                              : ko ("악보가 없습니다. 곡을 열고 받아 적거나, 친 연주를 가져와 만듭니다."),
                        juce::dontSendNotification);

    playButton.setButtonText (session.isScoreAutoplaying() && ! recording ? ko ("멈춤") : ko ("자동연주"));
    playButton.setEnabled (has && ! recording);
    voicesButton.setButtonText (scorecontrols::voicesText (session.getAutoplayVoices()));

    // 구간 반복: 고른 마디가 있거나 이미 되풀이하는 중일 때. 곡이 이어진 악보는 그 곡이 열려 있어야 한다.
    auto loopFirst = -1, loopLast = -1;
    const auto looping = session.getScoreLoop (loopFirst, loopLast);
    loopToggle.setToggleState (looping, juce::dontSendNotification);
    loopToggle.setEnabled (has && (looping || selected) && (! score->hasSong() || session.isTrackOfScore()));
    scoreView.setLoopBars (looping ? loopFirst : -1, looping ? loopLast : -1);
    scorecontrols::updateRecordButton (recordButton, session);
    importButton.setEnabled (! recording);
    editButton.setEnabled (has && ! recording);
    videoButton.setButtonText (making ? ko ("취소") : selected ? ko ("구간 영상") : ko ("영상 만들기"));
    videoButton.setEnabled ((has && ! recording) || making);

    // 도구 줄의 남는 자리: 받아 적는 중인지, 영상의 진행과 결과
    videoLabel.setText (recording ? scorecontrols::recordingText (session)
                                  : making ? ko ("영상 만드는 중 ") + juce::String (juce::roundToInt (session.getVideoProgress() * 100.0f)) + "%"
                                           : session.getVideoMessage(),
                        juce::dontSendNotification);
    halveButton.setEnabled (has && ! recording && bpm * 0.5 >= slowestBpm);
    doubleButton.setEnabled (has && ! recording && bpm * 2.0 <= fastestBpm);
    earlierButton.setEnabled (has && ! recording);
    laterButton.setEnabled (has && ! recording);

    // 악보가 없을 때는 [연주 가져오기]가 이 화면의 주요 버튼이다.
    ui::setButtonKind (importButton, has ? ui::ButtonKind::secondary : ui::ButtonKind::primary);

    // 편집 막대와 평소의 도구 줄은 같은 자리를 나눠 쓴다.
    for (auto* component : std::initializer_list<juce::Component*> { &loopToggle, &recordButton, &importButton, &editButton, &videoLabel,
                                                                      &tempoCaption, &halveButton, &doubleButton, &barCaption, &earlierButton, &laterButton })
        component->setVisible (! editing);

    for (auto* component : std::initializer_list<juce::Component*> { &gridCaption, &gridButtons[0], &gridButtons[1], &gridButtons[2], &gridButtons[3],
                                                                      &gridButtons[4], &undoButton, &redoButton, &copyButton, &pasteButton, &repeatButton,
                                                                      &clearButton, &barsButton, &doneButton })
        component->setVisible (editing);

    gridButtons[4].setVisible (editing && ! gridCompound);    // 겹박자의 칸은 넷이다

    undoButton.setEnabled (scores.canUndo());
    redoButton.setEnabled (scores.canRedo());
    copyButton.setEnabled (selected);
    pasteButton.setEnabled (selected && ! clip.isEmpty());
    repeatButton.setEnabled (selected);
    clearButton.setEnabled (selected);
}

void ScorePage::tick()
{
    trackStrip.update();

    // 악보가 바뀌었으면 다시 그린다 (바뀌었다는 알림이 오기 전이어도, 알림 없이 골라졌어도).
    if (! hasShown || shownSerial != session.getScores().getSerial())
        refresh();

    // 받아 적은 타격 수, 영상의 진행률, 다른 화면에서 바꾼 [세로]와 구간 반복
    if (++tickCount % 12 == 0)
    {
        auto loopFirst = -1, loopLast = -1;

        if (session.isMakingVideo() || session.isScoreRecording() || session.getScoreLoop (loopFirst, loopLast) != loopToggle.getToggleState())
            updateButtons();

        portraitToggle.setToggleState (static_cast<bool> (session.getSetting ("videoPortrait", false)), juce::dontSendNotification);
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
    shownTick = tick;
}

//==============================================================================
void ScorePage::togglePlay()
{
    if (session.isScoreAutoplaying())
    {
        session.stopScore();
        return;
    }

    // 지금 재생선부터. 악보의 곡이 열려 있지 않으면 누른 마디부터.
    // 마디를 골라 두었으면 그 마디부터 (고친 것을 바로 들어 본다).
    auto from = session.isTrackOfScore() ? session.getScoreTick() : cursorTick;

    if (auto first = -1, last = -1; scoreView.getSelectedBars (first, last))
        if (const auto* score = session.getScores().getCurrent())
            from = static_cast<double> (first) * static_cast<double> (score->ticksPerBar());

    if (const auto error = session.playScore (from); error.isNotEmpty())
        ui::showMessage (ko ("자동연주를 시작하지 못했습니다"), error, ui::NoticeKind::warning);
}

void ScorePage::toggleRecording()
{
    // 자리는 [자동연주]와 같다: 고른 마디, 없으면 지금 재생선 (악보의 곡이 열려 있지 않으면 누른 마디).
    auto from = session.isTrackOfScore() ? session.getScoreTick() : cursorTick;

    if (auto first = -1, last = -1; scoreView.getSelectedBars (first, last))
        if (const auto* score = session.getScores().getCurrent())
            from = static_cast<double> (first) * static_cast<double> (score->ticksPerBar());

    if (! session.isScoreRecording())
        setEditing (false);

    scorecontrols::toggleRecording (session, from);
    updateButtons();
}

void ScorePage::toggleLoop()
{
    // 켜면 고른 마디들을 되풀이하고, 끄면 그만둔다.
    auto first = -1, last = -1;

    if (loopToggle.getToggleState() && scoreView.getSelectedBars (first, last))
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
    session.setControlShortcuts (shouldEdit && isShowing());
    updateButtons();
    resized();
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

    const auto note = hvd::nextUncertainNote (*score, scoreView.getFocusNote());

    if (note < 0)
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

void ScorePage::showNoteMenu (int note)
{
    const auto* score = session.getScores().getCurrent();

    if (score == nullptr || ! juce::isPositiveAndBelow (note, static_cast<int> (score->notes.size())))
        return;

    const auto& target = score->notes[static_cast<std::size_t> (note)];

    // 메뉴가 떠 있는 사이에 악보가 바뀌어도 같은 음표를 고치도록, 고를 때 자리(틱과 패드)로 다시 찾는다.
    const auto find = [this, tick = target.tick, pad = target.pad]
    {
        const auto* now = session.getScores().getCurrent();
        return now != nullptr ? hvd::findNote (*now, tick, pad) : -1;
    };

    juce::PopupMenu menu;

    // 같은 자리의 다른 소리 (휠로도 바꾼다). 그 칸에 이미 있는 소리는 고를 수 없다.
    if (const auto pads = hvd::padsAtStaffStep (hvd::staffPlaceOf (target.pad).step); pads.size() > 1)
    {
        for (const auto* other : pads)
        {
            const auto name = std::string (other);
            const auto isThis = target.pad == name;
            menu.addItem (padLabel (name), isThis || hvd::findNote (*score, target.tick, name) < 0, isThis,
                          [this, find, name] { setNotePad (find(), name); });
        }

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

    menu.addSeparator();
    const auto roll = hvd::rollOf (target);

    if (roll == hvd::NoteRoll::played)
        menu.addItem (ko ("받아 적은 롤"), true, true, [this, find] { setNoteRoll (find(), hvd::NoteRoll::none); });

    for (const auto& [text, value] : { std::pair { ko ("더블"), hvd::NoteRoll::diddle }, std::pair { ko ("롤"), hvd::NoteRoll::roll } })
        menu.addItem (text, true, roll == value,
                      [this, find, value = value, on = roll == value] { setNoteRoll (find(), on ? hvd::NoteRoll::none : value); });

    // 애매한 음표: 이 칸이 맞으면 못박는다 (옆 칸이 맞으면 끌어 옮긴다).
    if ((target.flags & hvd::ScoreNote::uncertain) != 0)
    {
        menu.addSeparator();
        menu.addItem (ko ("이 칸이 맞음"), [this, find] { confirmNote (find()); });
    }

    menu.addSeparator();
    menu.addItem (ko ("삭제"), [this, find] { removeNote (find()); });

    menu.showMenuAsync (juce::PopupMenu::Options().withMousePosition());
}

void ScorePage::showBarMenu (bool atMouse)
{
    auto first = -1, last = -1;
    const auto selected = scoreView.getSelectedBars (first, last);

    juce::PopupMenu menu;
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

    menu.showMenuAsync (atMouse ? juce::PopupMenu::Options().withMousePosition() : juce::PopupMenu::Options().withTargetComponent (&barsButton));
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
    const auto compound = score != nullptr && score->compound;
    const auto count = compound ? static_cast<int> (std::size (compoundGrids)) : static_cast<int> (std::size (grids));

    if (compound != gridCompound)
    {
        // 버튼의 글과 수를 바꾼다. 고른 칸은 같은 자리의 버튼으로 둔다 (8분은 8분, 16분은 16분).
        gridCompound = compound;
        const auto texts = compound ? juce::StringArray (ko ("8분"), ko ("16분"), ko ("2잇단"), ko ("4잇단"))
                                    : juce::StringArray (ko ("8분"), ko ("16분"), ko ("셋잇단"), ko ("32분"), ko ("6잇단"));

        for (int i = 0; i < static_cast<int> (gridButtons.size()); ++i)
            gridButtons[static_cast<std::size_t> (i)].setButtonText (i < texts.size() ? texts[i] : juce::String());

        gridButtons[3].setConnectedEdges (compound ? juce::Button::ConnectedOnLeft : juce::Button::ConnectedOnLeft | juce::Button::ConnectedOnRight);
        gridIndex = juce::jmin (gridIndex, count - 1);
        gridButtons[static_cast<std::size_t> (gridIndex)].setToggleState (true, juce::dontSendNotification);
        updateButtons();
    }

    gridIndex = juce::jlimit (0, count - 1, gridIndex);
    scoreView.setGrid (compound ? compoundGrids[gridIndex] : grids[gridIndex]);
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

    menu.showMenuAsync (juce::PopupMenu::Options().withTargetComponent (&importButton));
}

void ScorePage::promptNewScore()
{
    ui::promptForText (this, ko ("새 악보"), ko ("곡 없이 찍어서 만드는 빈 악보입니다. 템포는 지금 프로그램 템포로 정해집니다. 이름을 적으세요."),
                       ko ("새 악보"),
                       [this] (juce::String name)
                       {
                           if (name.trim().isEmpty())
                               return;

                           if (const auto error = session.newScore (name.trim()); error.isNotEmpty())
                               ui::showMessage (ko ("악보를 만들지 못했습니다"), error, ui::NoticeKind::warning);
                           else
                               setEditing (true);
                       },
                       ko ("만들기"));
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
    ui::chooseFile (chooser, ko ("악보로 들여올 드럼 MIDI 파일 고르기"), session.getRecordingsFolder(), "*.mid;*.midi",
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

//==============================================================================
void ScorePage::paint (juce::Graphics& g)
{
    // 악보를 놓은 칸: 보면대 면. 고치는 중에는 강조색 테두리.
    const auto& t = ui::theme();
    g.setColour (t.stand);
    g.fillRoundedRectangle (sheet.toFloat(), t.panelRadius);

    if (isEditing())
    {
        g.setColour (t.accent.withAlpha (0.7f));
        g.drawRoundedRectangle (sheet.toFloat().reduced (0.75f), t.panelRadius, 1.5f);
    }
}

void ScorePage::resized()
{
    auto area = getLocalBounds();

    // 윗줄: 악보 고르기, 영상 만들기, 오른쪽에 템포 · 마디 수
    auto top = area.removeFromTop (ui::space::control);
    documents->setBounds (top.removeFromLeft (juce::jmin (documents->getIdealWidth(), top.getWidth())));
    top.removeFromLeft (ui::space::large);
    videoButton.setBounds (top.removeFromLeft (104));
    top.removeFromLeft (ui::space::small);
    portraitToggle.setBounds (top.removeFromLeft (64));
    top.removeFromLeft (ui::space::large);

    if (uncertainButton.isVisible())
    {
        uncertainButton.setBounds (top.removeFromRight (uncertainButton.getBestWidthForHeight (top.getHeight())));
        top.removeFromRight (ui::space::tight);
    }

    infoLabel.setBounds (top);

    // 도구 줄. 평소의 부품과 편집 막대의 부품이 같은 줄을 나눠 쓰고, 한쪽만 보인다.
    area.removeFromTop (ui::space::small);
    auto row = area.removeFromTop (ui::space::control);
    playButton.setBounds (row.removeFromLeft (92));
    row.removeFromLeft (ui::space::tight);
    voicesButton.setBounds (row.removeFromLeft (68));
    row.removeFromLeft (ui::space::small);

    auto tools = row;
    loopToggle.setBounds (tools.removeFromLeft (100));
    tools.removeFromLeft (ui::space::small);
    recordButton.setBounds (tools.removeFromLeft (92));
    tools.removeFromLeft (ui::space::small);
    importButton.setBounds (tools.removeFromLeft (116));
    tools.removeFromLeft (ui::space::small);
    editButton.setBounds (tools.removeFromLeft (64));

    laterButton.setBounds (tools.removeFromRight (36));
    tools.removeFromRight (ui::space::tight);
    earlierButton.setBounds (tools.removeFromRight (36));
    barCaption.setBounds (tools.removeFromRight (ui::textWidth (barCaption) + ui::space::medium));
    tools.removeFromRight (ui::space::large);
    doubleButton.setBounds (tools.removeFromRight (60));
    tools.removeFromRight (ui::space::tight);
    halveButton.setBounds (tools.removeFromRight (60));
    tempoCaption.setBounds (tools.removeFromRight (ui::textWidth (tempoCaption) + ui::space::medium));
    tools.removeFromRight (ui::space::small);
    videoLabel.setBounds (tools.withTrimmedLeft (ui::space::medium));    // 남는 자리: 받아 적는 중, 영상의 진행과 결과

    auto editBar = row;
    doneButton.setBounds (editBar.removeFromRight (72));
    editBar.removeFromLeft (ui::space::small);
    gridCaption.setBounds (editBar.removeFromLeft (ui::textWidth (gridCaption) + ui::space::medium));

    for (std::size_t i = 0; i < gridButtons.size(); ++i)
        gridButtons[i].setBounds (editBar.removeFromLeft (i == 2 ? 64 : i == 4 ? 60 : 52));

    // 고치기 버튼 여섯: 글자를 다 넣을 자리가 없으면(좁은 창) 아이콘만 둔다. 무엇인지는 툴팁에 있다.
    struct EditTool { juce::TextButton& button; const char* label; ui::Icon icon; int width; };
    const EditTool editTools[] = { { undoButton, "되돌리기", ui::Icon::undo, 76 }, { redoButton, "다시", ui::Icon::redo, 52 },
                                   { copyButton, "복사", ui::Icon::copy, 64 }, { pasteButton, "붙이기", ui::Icon::paste, 64 },
                                   { repeatButton, "되풀이", ui::Icon::repeat, 64 }, { clearButton, "비우기", ui::Icon::clear, 64 } };
    constexpr auto barsWidth = 56;
    auto withText = 2 * ui::space::large + (ui::space::large - ui::space::tight) + barsWidth;

    for (int i = 0; i < 6; ++i)
        withText += editTools[i].width + (i >= 2 ? ui::space::tight : 0);

    const auto iconsOnly = editBar.getWidth() < withText;

    for (const auto& tool : editTools)
    {
        if (const auto text = iconsOnly ? juce::String() : ko (tool.label); tool.button.getButtonText() != text)
            tool.button.setButtonText (text);

        if (iconsOnly)
            ui::setButtonIcon (tool.button, tool.icon);
        else
            ui::clearButtonIcon (tool.button);
    }

    const auto widthOf = [iconsOnly] (const EditTool& tool) { return iconsOnly ? ui::size::control : tool.width; };

    editBar.removeFromLeft (ui::space::large);
    undoButton.setBounds (editBar.removeFromLeft (widthOf (editTools[0])));
    redoButton.setBounds (editBar.removeFromLeft (widthOf (editTools[1])));
    editBar.removeFromLeft (ui::space::large);

    for (int i = 2; i < 6; ++i)
    {
        editTools[i].button.setBounds (editBar.removeFromLeft (widthOf (editTools[i])));
        editBar.removeFromLeft (ui::space::tight);
    }

    editBar.removeFromLeft (ui::space::large - ui::space::tight);
    barsButton.setBounds (editBar.removeFromLeft (barsWidth));

    // 아래 줄: 반주 (연주 화면과 같은 자리)
    trackStrip.setBounds (area.removeFromBottom (48).removeFromTop (ui::space::control));

    area.removeFromTop (ui::space::small);
    area.removeFromBottom (ui::space::small);
    sheet = area;
    scoreView.setBounds (area.reduced (ui::space::small, ui::space::small));
    emptyLabel.setBounds (area);
}
