#pragma once

#include <array>
#include <memory>
#include <vector>

#include "DocumentBar.h"
#include "PracticeLog.h"
#include "ScoreEditBar.h"
#include "ScoreToolbar.h"
#include "ScoreView.h"
#include "Session.h"
#include "TrackControls.h"
#include "Ui.h"
#include "core/ScoreEdit.h"

/** 악보 화면. 위에서부터 문서 줄(악보 목록 · 복제 · 백업 · ⋯, 템포 · 박자표 · 마디 · 음표, [애매한 음표 n ‹ ›], [영상 만들기 | 가로 ▾]),
    보면대(위에 도구 줄이나 편집 막대, 아래에 오선 악보와 오른쪽의 위치 막대), 반주 줄이다.

    악보는 곡을 틀고 친 연주에서 만든다 ([연주 가져오기] → importTakeAsScore). [자동연주]를 누르면 드럼이 악보대로 치고
    (Session::playScore), 반주 줄의 [재생]은 곡만 틀어 재생선만 간다. 악보의 마디를 누르면 그 마디로 간다.

    [받아 적기]를 누르면 곡이 나오고 치는 대로 악보에 더해진다 (이미 적힌 음표는 드럼이 쳐 준다. 구간을 돌리면 겹쳐 쌓인다).
    열린 곡이 고른 악보의 곡이 아니면 그 곡의 새 악보를, 곡 없는 빈 악보면 친 것에서 박자를 찾아 그 악보를 만든다
    (Session::getScoreRecordingTarget). 연주 화면에도 같은 버튼이 있다 (ScoreControls).

    [박자 고치기]는 작은 창이다: 템포 절반 · 두 배, 마디줄 한 박 일찍 · 늦게, 되돌리기 (가져온 악보의 박이 어긋났을 때).

    [편집]을 켜면 도구 줄이 편집 막대로 바뀌고 악보를 눌러 고친다: 빈 자리를 누르면 음표가 들어가고(소리가 난다),
    음표를 누르면 빠진다. 음표 위에서 Alt+휠을 돌리면 같은 자리의 다른 소리로(휠만 돌리면 넘긴다), 오른쪽 단추는 음표 메뉴를 연다
    ([이 칸이 맞음], 소리, 보통·악센트·고스트, 플램·드래그, 더블·롤, 삭제). 음표를 옆으로 끌면 옆 칸으로 옮겨진다.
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
    bool canStopJob (statusjobs::Job) const override;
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
    void togglePlayFromSelection();    // 고른 마디부터 자동연주 (보기 중 마디 메뉴의 [여기부터 자동연주])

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
    void goToPreviousUncertain();    // 앞의 애매한 음표로 (처음에서는 끝으로)

    /** 곡 없는 빈 악보를 이름을 묻지 않고 만들고 편집을 켠다 ("새 악보", 겹치면 "새 악보 2"). */
    void createNewScore();

    /** [박자 고치기] 작은 창을 연다 / 열려 있는지. */
    void openTempoFix();
    bool isTempoFixOpen() const;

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

    /** 음표 메뉴 (편집 중 음표의 오른쪽 단추): [이 칸이 맞음](애매한 음표만, 맨 위), 소리 ▸, 보통 · 악센트 · 고스트, 플램 · 드래그 · 더블 · 롤, 삭제.
        마디 메뉴 (번호 띠의 오른쪽 단추, [마디 ▾]): 편집 중이면 고치기, 아니면 여기부터 자동연주 · 구간 반복 · 구간 영상 · 복사. 검사가 항목을 본다. */
    juce::PopupMenu makeNoteMenu (int note);
    juce::PopupMenu makeBarMenu();
    juce::PopupMenu makeVideoMenu();    // [영상 만들기 | ▾]의 ▾: 가로 · 세로

    /** 위치 막대 (검사용): 보이는지, 그 자리를 누른 것처럼 넘기기. y는 막대 안의 자리 (0 ~ 높이). */
    bool isRowScrollerShown() const       { return rowScroller.isVisible(); }
    void pressRowScroller (float y)       { rowScroller.scrollToForCheck (y); }

    /** 빈 화면의 [새 악보] · [연주 가져오기]가 보이는지, 보면대 위의 도구 줄 띠 높이 (검사용). */
    bool isEmptyShown() const             { return newScoreButton.isVisible() && emptyImportButton.isVisible(); }
    int getStandHeadHeight() const        { return standHead.getHeight(); }

    ScoreView& getScoreView() noexcept    { return scoreView; }
    void updateButtonsForCheck()          { updateButtons(); }    // 검사: tick을 기다리지 않고 버튼을 지금 상태로
    ScoreToolbar& getToolbar() noexcept   { return toolbar; }
    ScoreEditBar& getEditBar() noexcept   { return editBar; }
    scorecontrols::AutoplayButton& getAutoplayButton() noexcept    { return playButton; }

    /** 악보의 곡이 열려 있지 않을 때 [자동연주]가 시작할 자리(틱): 누른 마디, 방향키로 옮긴 마디. */
    double getStartTick() const noexcept  { return cursorTick; }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override    { refresh(); }

    /** 편집 중에만 Ctrl+Z · Y · C · V를 받는다 (Ctrl이 연주 키인 키 배열에서도). */
    bool usesControlShortcuts() const;

    /** 위치 막대: 악보 칸 오른쪽의 얇은 세로 막대. 악보 전체에서 보이는 줄, 구간 이름표, 재생선의 자리를 보이고 끌어서 넘긴다. */
    class RowScroller final : public juce::Component,
                              public juce::SettableTooltipClient
    {
    public:
        explicit RowScroller (ScoreView& viewToFollow);

        void setMarks (std::vector<int> rowsWithNames);    // 구간 이름표가 있는 줄
        void setPlayheadRow (double row);                  // 재생선이 있는 줄 (음수면 없음)
        bool isNeeded() const;                             // 한 번에 다 보이지 않을 때만

        void paint (juce::Graphics&) override;
        void mouseDown (const juce::MouseEvent&) override;
        void mouseDrag (const juce::MouseEvent&) override;
        void mouseWheelMove (const juce::MouseEvent&, const juce::MouseWheelDetails&) override;
        void scrollToForCheck (float y)                    { scrollTo (y); }

    private:
        void scrollTo (float y);

        ScoreView& view;
        std::vector<int> marks;
        double playheadRow = -1.0;
    };

    DocumentBar::Source makeDocumentSource();
    void refresh();
    void updateButtons();
    void showTakeMenu();
    void toggleLoop();
    void promptTempo();
    void promptMark();
    void showNoteMenu (int note);
    void applyGrid();    // 고른 칸 버튼을 악보의 박자(홑박자·겹박자)에 맞는 칸 수로 그림에 알린다
    void showBarMenu (bool atMouse);
    void showVideoMenu();
    void focusUncertain (int note);     // 그 애매한 음표의 마디로 가서 짚는다
    void updateRowMarks();
    void layoutDocumentRow (juce::Rectangle<int> row);
    void layoutStand();
    int startBarForTools() const;    // 자동연주 · 받아 적기가 시작할 마디: 고른 마디, 없으면 재생선 (악보의 곡이 열려 있지 않으면 누른 마디)
    double startTickForTools() const;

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

    // 문서 줄: 악보 목록 · 복제 · 백업 · ⋯ | 템포 · 박자표 · 마디 · 음표  [⚠ 애매한 음표 n | ‹ ›] ... [영상 만들기 | 가로 ▾]
    juce::Label infoLabel;
    juce::String infoFull, infoShort;    // 정보 글: 다 적은 것, 음표 수를 뺀 것 (좁을 때)
    juce::Rectangle<int> documentRow;
    ui::Chip uncertainChip { ui::Chip::Kind::warning };    // 누르면 다음 애매한 음표로, ‹ ›로 앞뒤
    int numUncertain = -1;
    ui::SplitButton videoButton;
    int infoDivider = -1;           // 문서 줄의 나눔선 x (paint)

    // 보면대: 위에 [자동연주 | 악기 ▾]와 도구 줄(편집 중이면 편집 막대), 아래에 악보와 위치 막대
    scorecontrols::AutoplayButton playButton { session };
    ScoreToolbar toolbar { session };
    ScoreEditBar editBar;
    juce::Component::SafePointer<juce::CallOutBox> tempoFixBox;    // [박자 고치기] 작은 창 (열려 있는 동안)
    std::shared_ptr<FirstBeatMemory> firstBeatMemory = std::make_shared<FirstBeatMemory>();    // 그 창이 보인 첫 박

    // 악보가 없을 때: 보면대 가운데에 할 일과 [새 악보] · [연주 가져오기]
    juce::Label emptyTitle, emptyLabel;
    juce::TextButton newScoreButton, emptyImportButton;

    ScoreView scoreView;
    RowScroller rowScroller { scoreView };
    TrackStrip trackStrip { session };
    juce::Rectangle<int> stand, standHead, sheet;    // 보면대, 그 위의 도구 줄 띠, 악보를 놓은 칸

    std::vector<PracticeTake> menuTakes;    // [연주 가져오기] 메뉴에 올린 연주들
    hvd::ScoreClip clip;                    // 복사해 둔 마디들
    std::uint32_t shownSerial = 0;
    juce::String shownName, shownLabel;     // 마지막으로 그린 악보의 파일 이름과 보이는 이름
    bool hasShown = false;
    std::unique_ptr<juce::FileChooser> chooser;    // MIDI 파일 고르기 창 (떠 있는 동안 살아 있어야 한다)
    double cursorTick = 0.0;                // 악보의 곡이 열려 있지 않을 때 [자동연주]가 시작할 자리 (누른 마디)
    double shownTick = -1.0e9;              // 지난 tick에 보인 재생선의 자리
    int tickCount = 0;
    bool videoStartedHere = false;          // 이 화면에서 시작한 영상 (다 되면 버튼을 되돌린다)
    int videoPortraitShown = -1;            // [영상 만들기 | ▾]에 보인 방향 (1 세로, 0 가로, -1 아직)
    bool tempoFixShown = false;             // 지난 tick에 [박자 고치기] 창이 열려 있었는지
    int layoutKey = -1;                     // 지난번 배치 때 보이던 부품들 (바뀌면 다시 놓는다)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScorePage)
};
