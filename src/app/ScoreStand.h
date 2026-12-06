#pragma once

#include <functional>

#include "ScoreView.h"
#include "Session.h"
#include "Ui.h"

/** 연주 화면 위쪽의 보면대: 떠 있는 판 하나에 머리줄(44, 좁은 창 40)과 악보 두 줄(지금 줄 · 다음 줄), 아래 턱(7).

    머리줄은 어느 때나 같은 자리에 있다: [악보] 스위치, 악보 이름 · 마디 n / 전체, 받아 적는 곳(테두리 없는 글),
    [자동연주 | 악기 ▾], [받아 적기 ▾]. 악보를 끄거나, 곡에 악보가 없거나, 곡이 없으면 머리줄만 남게 접힌다 (버튼은 그대로).
    악보 줄은 누를 수 없다 (연주하다 잘못 눌러 곡이 옮겨지지 않게). 지금 줄 왼쪽에 불빛 막대, 다음 줄 왼쪽에 회색 막대.

    자동연주 · 받아 적기 버튼은 지금 ScoreControls의 함수로 움직인다. 악보 화면과 함께 쓰는 나눔 버튼과 받아 적는 곳 글이
    ScoreControls에 생기면 그것으로 바꾼다 (targetText는 그때까지의 임시 글이다). */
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

    ScoreView& getRows() noexcept                       { return rows; }
    juce::Rectangle<int> getHeaderBounds() const        { return headerArea; }

    std::function<void()> onRowsChanged;

    /** 둥근 모서리 바깥을 칠한다 (보면대 뒤의 바탕과 떠 있음 그림자, 보면대의 좌표로). 없으면 창 바탕색.
        보면대는 불투명이라 (재생선이 움직일 때 뒤의 화면을 다시 그리지 않게) 뒤에 보일 것을 스스로 칠한다. */
    std::function<void (juce::Graphics&)> paintBehind;

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    void layoutHeader();
    void showRecordMenu();
    juce::String targetText (bool& replaceTag) const;

    Session& session;

    ui::SwitchChip scoreChip;
    ui::SplitButton autoplayButton, recordButton;
    ScoreView rows;

    bool rowsShown = false, folded = false, eligible = false;
    float rowSpace = wantedSpace;
    int recordFromBar = -1;    // 이 보면대에서 받아 적기를 시작한 마디 (1부터). 다른 화면에서 시작했으면 -1
    bool startedHere = false, recordingSeen = false;

    // 머리줄의 글 (paint가 그린다)
    juce::String title, barText, target, shownVoices;
    bool titleQuiet = false, targetActive = false, replaceTag = false;
    juce::Rectangle<int> headerArea, rowsArea, titleArea, barArea, targetArea;
    int dividerX = 0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreStand)
};
