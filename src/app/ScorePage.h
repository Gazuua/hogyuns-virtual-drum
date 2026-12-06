#pragma once

#include <array>
#include <memory>
#include <vector>

#include "DocumentBar.h"
#include "PracticeLog.h"
#include "ScoreView.h"
#include "Session.h"
#include "TrackControls.h"
#include "Ui.h"
#include "core/ScoreEdit.h"

/** 악보 화면. 위에서부터 악보 고르기(목록, 복제, 되돌리기), 도구 줄, 오선 악보, 반주 줄이다.

    악보는 곡을 틀고 친 연주에서 만든다 ([연주 가져오기] → importTakeAsScore). [자동연주]를 누르면 드럼이 악보대로 치고
    (Session::playScore), 반주 줄의 [재생]은 곡만 틀어 재생선만 간다. 악보의 마디를 누르면 그 마디로 간다.

    [받아 적기]를 누르면 곡이 나오고 치는 대로 악보에 더해진다 (이미 적힌 음표는 드럼이 쳐 준다. 구간을 돌리면 겹쳐 쌓인다).
    열린 곡이 고른 악보의 곡이 아니면 그 곡의 새 악보를, 곡 없는 빈 악보면 친 것에서 박자를 찾아 그 악보를 만든다
    (Session::getScoreRecordingTarget). 연주 화면에도 같은 버튼이 있다 (ScoreControls).

    [편집]을 켜면 도구 줄이 편집 막대로 바뀌고 악보를 눌러 고친다: 빈 자리를 누르면 음표가 들어가고(소리가 난다),
    음표를 누르면 빠진다. 음표 위에서 휠을 돌리면 같은 자리의 다른 소리로, 오른쪽 단추는 음표 메뉴를 연다
    (소리, 보통·악센트·고스트, 플램·드래그, 더블·롤, 삭제). 음표를 옆으로 끌면 옆 칸으로 옮겨진다.
    오선 아래의 세기 띠를 옆으로 끌면 크레센도·디크레센도가 놓인다. 줄 위쪽의 마디 번호 띠를 누르거나 끌어 마디를 고르고
    복사·붙이기·되풀이·비우기, 마디 넣기·빼기를 한다 (오른쪽 단추나 [마디]의 메뉴). Ctrl+Z / Ctrl+Y로 되돌리고 다시 한다.
*/
class ScorePage final : public ui::Page,
                        private juce::ChangeListener
{
public:
    explicit ScorePage (Session& sessionToUse);
    ~ScorePage() override;

    void tick() override;
    void pageShown() override;
    void pageHidden() override;
    bool escapePressed() override;
    void shortcutPressed (const juce::KeyPress&) override;
    void resized() override;
    void paint (juce::Graphics&) override;

    /** 연주 하나를 악보로 만들어 고른다 ([연주 가져오기]가 하는 일). 실패하면 알린다. */
    void importTake (const PracticeTake& take);

    /** [연주 가져오기] 메뉴에 올릴 연주들: 연주 로그 폴더에서 최근 것부터 열다섯까지. */
    const std::vector<PracticeTake>& findRecentTakes();

    /** 박자 고치기: 템포를 두 배·절반으로 보거나(factor 2, 0.5), 마디줄을 beats박 뒤로(음수면 앞으로) 민다. */
    void scaleTempo (double factor);
    void shiftBarLines (int beats);

    /** [자동연주] / [멈춤]. */
    void togglePlay();

    /** [받아 적기] / [마치기]. 악보에 더할 때는 고른 마디(없으면 재생선)부터 튼다. */
    void toggleRecording();

    /** 그 마디(0부터)로 간다: 자동연주 중이면 거기서부터 치고, 악보의 곡이 열려 있으면 곡을 그리로 옮긴다. */
    void goToBar (int bar);

    /** 한 마디 앞뒤로 간다 (좌우 방향키). 간 마디가 보이게 줄도 넘긴다. */
    void stepBar (int direction);

    /** 구간 하나를 앞뒤로 건너뛴다 (PageUp / PageDown): 구간 이름표가 달린 마디로, 이름표가 없으면 네 마디씩. */
    void stepSection (int direction);

    /** [영상 만들기]: 드럼이 악보대로 치는 영상을 만든다. 마디를 골라 두었으면 그 마디만. 만드는 중이면 그만둔다. */
    void toggleVideo();

    //==============================================================================
    // 편집
    void setEditing (bool shouldEdit);
    bool isEditing() const noexcept       { return scoreView.isEditing(); }

    /** 고른 마디들을 복사해 두고 / 고른 마디부터 붙이고 / 바로 뒤에 한 번 되풀이하고(고른 자리도 뒤로 옮겨 간다) / 비운다. */
    void copyBars();
    void pasteBars();
    void repeatBars();
    void clearBars();

    /** 고른 마디 앞에 그만큼의 빈 마디를 넣는다 / 고른 마디를 들어낸다 (뒤의 마디들이 옮겨 온다). */
    void insertBars();
    void removeBars();

    /** 음표(Score::notes의 번호) 하나를 고친다: 같은 자리의 다른 소리, 세기 표시, 꾸밈음, 나눠 치기, 지우기.
        음표 메뉴가 하는 일이다. 고친 음표를 들려준다. */
    void setNotePad (int note, const std::string& pad);
    void setNoteDynamics (int note, hvd::NoteDynamics dynamics);
    void setNoteGrace (int note, hvd::NoteGrace grace);
    void setNoteRoll (int note, hvd::NoteRoll roll);
    void removeNote (int note);

    /** 다음 애매한 음표로 간다: 그 마디가 보이게 넘기고 음표를 고리로 짚는다 (끝까지 갔으면 처음부터).
        애매한 음표는 칸의 경계 가까이에서 쳐서 옆 칸일 수 있는 것이다. 옆 칸으로 끌거나 confirmNote로 못박는다. */
    void goToNextUncertain();

    /** 애매한 음표를 이 칸이 맞다고 못박는다 (음표 메뉴의 [이 칸이 맞음]). */
    void confirmNote (int note);

    /** 크레센도·디크레센도를 놓고, 지우고, 뒤집는다 (세기 띠가 하는 일). hairpin은 Score::hairpins의 번호. */
    void addHairpin (std::int64_t fromTick, std::int64_t toTick, bool louder);
    void removeHairpin (int hairpin);
    void flipHairpin (int hairpin);

    /** 고른 첫 마디부터의 템포를 정한다 (템포가 중간에 바뀌는 곡). 0 이하이면 그 마디의 템포 바뀜을 지운다. */
    void setTempoFromSelection (double bpm);

    /** 고른 첫 마디의 구간 이름표를 정한다. 빈 글이면 지운다. */
    void setMarkOfSelection (const juce::String& text);

    /** 박자표: 한 마디의 박 수 (4분음표 박). 겹박자였으면 홑박자로 돌아간다. */
    void setBeatsPerBar (int beats);

    /** 박자표: 한 마디의 박 수와 겹박자인지 (6/8은 두 박·겹박자, 12/8은 네 박·겹박자). 겹박자에서는 찍는 칸이 8분·16분·2잇단·4잇단이 된다. */
    void setTimeSignature (int beats, bool compound);

    /** 한 줄에 놓을 마디 수 (2 ~ 8, 설정의 "scoreBarsPerRow"). 촘촘한 악보는 줄이고, 성긴 악보는 늘려 본다. */
    void setBarsPerRow (int bars);
    void undo();
    void redo();

    ScoreView& getScoreView() noexcept    { return scoreView; }

    /** 악보의 곡이 열려 있지 않을 때 [자동연주]가 시작할 자리(틱): 누른 마디, 방향키로 옮긴 마디. */
    double getStartTick() const noexcept  { return cursorTick; }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override    { refresh(); }

    DocumentBar::Source makeDocumentSource();
    void refresh();
    void updateButtons();
    void showTakeMenu();
    void promptNewScore();
    void toggleLoop();
    void promptTempo();
    void promptMark();
    void showNoteMenu (int note);
    void applyGrid();    // 고른 칸 버튼을 악보의 박자(홑박자·겹박자)에 맞는 칸 수로 그림에 알린다
    void showBarMenu (bool atMouse);

    /** 패드가 메뉴에 보일 이름: 지금 킷의 이름, 킷에 없으면 id. */
    juce::String padLabel (const std::string& pad) const;

    /** 음표 하나를 고치고 그 음표를 들려준다. change가 고친 음표의 번호를 돌려준다 (못 고쳤으면 -1). */
    void editNote (const std::function<int (hvd::Score&)>& change);
    void exportMidi();
    void exportSheet (bool asPdf);    // 종이 악보로: PDF 파일 하나, 또는 쪽마다 그림 한 장
    void importMidi();
    void confirmRemove();

    /** 악보를 고친다. 실패하면 알린다. */
    void edit (const std::function<void (hvd::Score&)>& change);

    /** 패드를 들어 본다 (찍거나 소리를 바꿨을 때). 킷에 없는 패드면 그 악기를 대신 치는 패드로. */
    void audition (const std::string& pad, float velocity);

    Session& session;
    std::unique_ptr<DocumentBar> documents;

    // 도구 줄: [자동연주] [대신 칠 악기] [받아 적기] [연주 가져오기] [편집] [영상 만들기] [세로] 진행 ... 템포 [절반] [두 배]  마디줄 [◀] [▶]
    juce::TextButton playButton, voicesButton, recordButton, importButton, editButton, videoButton, halveButton, doubleButton, earlierButton, laterButton;
    juce::ToggleButton loopToggle;      // 고른 마디만 되풀이해 듣기
    juce::ToggleButton portraitToggle;
    juce::Label tempoCaption, barCaption, infoLabel, emptyLabel, videoLabel;
    juce::TextButton uncertainButton;   // "애매한 음표 3": 누르면 다음 애매한 음표로 간다
    int numUncertain = 0;

    // 편집 막대: [자동연주]  칸 [8분 | 16분 | 셋잇단 | 32분 | 6잇단]  [되돌리기] [다시]  [복사] [붙이기] [되풀이] [비우기] [마디] ... [완료]
    juce::Label gridCaption;
    std::array<juce::TextButton, 5> gridButtons;
    int gridIndex = 1;                      // 고른 칸 버튼 (처음에는 16분)
    bool gridCompound = false;              // 칸 버튼이 겹박자의 것으로 적혀 있는지
    juce::TextButton undoButton, redoButton, copyButton, pasteButton, repeatButton, clearButton, barsButton, doneButton;

    ScoreView scoreView;
    TrackStrip trackStrip { session };
    juce::Rectangle<int> sheet;             // 악보를 놓은 칸

    std::vector<PracticeTake> menuTakes;    // [연주 가져오기] 메뉴에 올린 연주들
    hvd::ScoreClip clip;                    // 복사해 둔 마디들
    std::uint32_t shownSerial = 0;
    juce::String shownName, shownLabel;     // 마지막으로 그린 악보의 파일 이름과 보이는 이름
    bool hasShown = false;
    std::unique_ptr<juce::FileChooser> chooser;    // MIDI 파일 고르기 창 (떠 있는 동안 살아 있어야 한다)
    double cursorTick = 0.0;                // 악보의 곡이 열려 있지 않을 때 [자동연주]가 시작할 자리 (누른 마디)
    double shownTick = -1.0e9;              // 지난 tick에 보인 재생선의 자리
    int tickCount = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScorePage)
};
