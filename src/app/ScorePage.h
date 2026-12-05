#pragma once

#include <memory>
#include <vector>

#include "DocumentBar.h"
#include "PracticeLog.h"
#include "ScoreView.h"
#include "Session.h"
#include "TrackControls.h"
#include "Ui.h"

/** 악보 화면. 위에서부터 악보 고르기(목록, 복제, 되돌리기), 도구 줄(자동연주, 연주 가져오기, 박자 고치기),
    오선 악보, 반주 줄이다.

    악보는 곡을 틀고 친 연주에서 만든다 ([연주 가져오기] → importTakeAsScore). [자동연주]를 누르면 드럼이 악보대로 치고
    (Session::playScore), 반주 줄의 [재생]은 곡만 틀어 재생선만 간다. 악보의 마디를 누르면 그 마디로 간다.
*/
class ScorePage final : public ui::Page,
                        private juce::ChangeListener
{
public:
    explicit ScorePage (Session& sessionToUse);
    ~ScorePage() override;

    void tick() override;
    void pageShown() override;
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

    /** 그 마디(0부터)로 간다: 자동연주 중이면 거기서부터 치고, 악보의 곡이 열려 있으면 곡을 그리로 옮긴다. */
    void goToBar (int bar);

    ScoreView& getScoreView() noexcept    { return scoreView; }

private:
    void changeListenerCallback (juce::ChangeBroadcaster*) override    { refresh(); }

    DocumentBar::Source makeDocumentSource();
    void refresh();
    void updateButtons();
    void showTakeMenu();
    void confirmRemove();

    Session& session;
    std::unique_ptr<DocumentBar> documents;

    // 도구 줄: [자동연주] [연주 가져오기] ... 템포 [절반] [두 배]  마디줄 [◀] [▶]
    juce::TextButton playButton, importButton, halveButton, doubleButton, earlierButton, laterButton;
    juce::Label tempoCaption, barCaption, infoLabel, emptyLabel;

    ScoreView scoreView;
    TrackStrip trackStrip { session };
    juce::Rectangle<int> sheet;             // 악보를 놓은 칸

    std::vector<PracticeTake> menuTakes;    // [연주 가져오기] 메뉴에 올린 연주들
    std::uint32_t shownSerial = 0;
    bool hasShown = false;
    double cursorTick = 0.0;                // 악보의 곡이 열려 있지 않을 때 [자동연주]가 시작할 자리 (누른 마디)
    double shownTick = -1.0e9;              // 지난 tick에 보인 재생선의 자리

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScorePage)
};
