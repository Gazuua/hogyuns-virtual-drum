#pragma once

#include <functional>

#include "ScoreControls.h"
#include "ScoreView.h"
#include "Session.h"
#include "Ui.h"

/** 연주 화면 위쪽의 보면대: 떠 있는 판 하나에 머리줄(44, 좁은 창 40)과 악보 두 줄(지금 줄 · 다음 줄), 아래 턱(7).

    머리줄은 어느 때나 같은 자리에 있다: [악보] 스위치, 악보 이름 · 마디 n / 전체, 받아 적는 곳(테두리 없는 글),
    [자동연주 | 악기 ▾], [받아 적기 ▾]. 악보를 끄거나, 곡에 악보가 없거나, 곡이 없으면 머리줄만 남게 접힌다 (버튼은 그대로).
    악보 줄은 누를 수 없다 (연주하다 잘못 눌러 곡이 옮겨지지 않게). 지금 줄 왼쪽에 불빛 막대, 다음 줄 왼쪽에 회색 막대.

    버튼과 받아 적는 곳 글은 악보 화면과 같은 부품이다 (scorecontrols::AutoplayButton, RecordButton, RecordTarget).
    받아 적는 동안 [자동연주]는 켜진 악기 목록, [받아 적기]는 빨간 [마치기]다. 보면대 테두리는 바꾸지 않는다 (상태는 윗줄 상태 등). */
class ScoreStand final : public juce::Component
{
public:
    explicit ScoreStand (Session& sessionToUse);

    /** 화면의 tick에서 부른다: 머리줄과 버튼, 악보 줄을 지금 상태로 맞춘다. 악보 줄이 나타나거나 사라지면 onRowsChanged. */
    void update();

    /** 악보 두 줄을 보이는지: 지금 반주가 고른 악보의 곡이거나 곡 없는 악보이고, [악보]가 켜져 있고, 접어 두지 않았다. */
    bool areRowsShown() const noexcept                 { return rowsShown; }

    /** 배치 편집 중에는 악보 줄을 접는다 (머리줄은 남는다). */
    void setFolded (bool shouldFold);

    /** 악보 줄의 줄 사이(px). 연주 화면이 정한다 (wantedSpace, 좁으면 minSpace까지). */
    void setRowSpace (float space);

    /** 악보 두 줄을 놓을 때의 줄 사이: 넓은 창에서도 키우지 않는다. */
    static constexpr float wantedSpace = 8.0f, minSpace = 6.0f;

    /** 보면대 폭의 한도: 악보 네 마디를 줄 사이 8px로 보일 만한 폭 (1440 창에서 1104). */
    static constexpr int maxWidth = 1104;

    /** 화면 폭에 따른 머리줄 높이 (좁은 창에서 40). */
    static int headerHeightFor (int pageWidth);

    /** 보면대의 높이: space가 0보다 크면 악보 두 줄까지, 아니면 머리줄과 턱만. */
    static int heightFor (int pageWidth, float space);

    /** 악보 두 줄의 높이 (줄 사이 space). */
    static int rowsHeightFor (float space);

    /** 악보 줄이 앞뒤로 차지하는 폭 (막대와 여백). 악보 그림은 보면대 폭에서 이만큼 뺀 폭이다. */
    static constexpr int rowsInset = 21;

    /** Enter · [자동연주]: 지금 곡의 자리부터 (곡 없는 악보는 처음부터) 드럼이 악보대로 친다. 치는 중이면 멈춘다.
        받아 적는 중이거나, 들을 악보가 없거나, 배치 편집 중이면 하지 않는다 (false). */
    bool togglePlay();

    /** [받아 적기] / [마치기]: 악보에 더할 때는 지금 곡의 자리부터 (곡 없는 악보는 처음부터). */
    void toggleRecording();

    /** 상태 등의 [■]를 붙일지: 자동연주를 멈출 버튼, 받아 적기를 마칠 버튼이 지금 보이고 눌리는지. */
    bool canStopAutoplay() const;
    bool canFinishRecording() const;

    ScoreView& getRows() noexcept                       { return rows; }
    scorecontrols::AutoplayButton& getAutoplayButton() noexcept    { return autoplayButton; }
    scorecontrols::RecordButton& getRecordButton() noexcept        { return recordButton; }
    scorecontrols::RecordTarget& getRecordTarget() noexcept        { return recordTarget; }
    juce::Rectangle<int> getHeaderBounds() const        { return headerArea; }

    std::function<void()> onRowsChanged;

    /** 둥근 모서리 바깥을 칠한다 (보면대 뒤의 바탕과 떠 있음 그림자, 보면대의 좌표로). 없으면 창 바탕색.
        보면대는 불투명이라 (재생선이 움직일 때 뒤의 화면을 다시 그리지 않게) 뒤에 보일 것을 스스로 칠한다. */
    std::function<void (juce::Graphics&)> paintBehind;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void layoutHeader();
    bool canPlayNow() const;
    double startTick() const;

    Session& session;

    ui::SwitchChip scoreChip;
    scorecontrols::AutoplayButton autoplayButton { session };
    scorecontrols::RecordButton recordButton { session };
    scorecontrols::RecordTarget recordTarget { session };
    ScoreView rows;

    bool rowsShown = false, folded = false, eligible = false;
    float rowSpace = wantedSpace;

    // 머리줄의 글 (paint가 그린다)
    juce::String title, barText;
    bool titleQuiet = false;
    juce::Rectangle<int> headerArea, rowsArea, titleArea, barArea;
    int dividerX = 0;
    int laidRecordWidth = -1, laidAutoplayWidth = -1;    // 머리줄을 놓을 때 버튼의 폭 (바뀌면 다시 놓는다)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreStand)
};
