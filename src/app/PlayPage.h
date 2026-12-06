#pragma once

#include <array>
#include <vector>

#include "KitView.h"
#include "MouseRouter.h"
#include "PadGrid.h"
#include "ScoreStand.h"
#include "Session.h"
#include "TrackControls.h"
#include "Ui.h"

/** 연주 화면 (무대 2). 위에서부터: 보면대(머리줄과 악보 두 줄), 드럼 그림(또는 타일), 반주 줄.
    누를 것은 드럼 밖의 위아래 띠에만 둔다: 위 보면대 머리줄은 악보 일, 아래 반주 줄과 상태 줄은 반주와 무대 보기다.
    보기 도구 [타일 | 드럼 세트] [이름 · 키] [배치 편집]과 [소리 끄기]는 맨 아래 상태 줄에 놓는다 (getStatusTools).

    드럼 그림은 악기 묶음에 맞춰 남는 자리를 채운다 (KitView::setFitToItems). 보면대가 접히면(악보를 끄거나 악보가 없는 곡)
    머리줄과 가장 높은 악기 사이를 48px 넘게 띄운다. 받아 적기 · 자동연주를 켜고 꺼도 드럼의 자리는 그대로다. */
class PlayPage final : public ui::Page,
                       private juce::ChangeListener
{
public:
    explicit PlayPage (Session& sessionToUse);
    ~PlayPage() override;

    void tick() override;
    void pageShown() override;
    void pageHidden() override;
    bool escapePressed() override;
    void shortcutPressed (const juce::KeyPress&) override;
    void resized() override;
    void paint (juce::Graphics&) override;
    juce::Component* getStatusTools() override    { return &statusTools; }

    /** 악보 줄이 보이는지 (지금 곡에 악보가 있고 [악보]가 켜져 있다). */
    bool isScoreStripShown() const noexcept       { return stand.areRowsShown(); }

    /** 보면대 머리줄 아래 끝과 가장 높은 악기(이름표까지) 사이 (접혔을 때 48px 넘게 둔다). */
    static constexpr int collapsedGap = 52;

    // 검사용
    KitView& getKitView() noexcept                { return kitView; }
    PadGrid& getPadGrid() noexcept                { return padGrid; }
    ScoreStand& getStand() noexcept               { return stand; }
    TrackStrip& getTrackStrip() noexcept          { return trackStrip; }
    bool isShowingSet() const noexcept            { return showingSet; }
    void setShowingSet (bool shouldShowSet);
    void setEditing (bool shouldEdit);

private:
    /** 상태 줄에 놓는 보기 도구. 왼쪽에 '보기' [타일 | 드럼 세트] [이름 · 키] [배치 편집], 오른쪽 끝에 [소리 끄기].
        배치 편집 중에는 같은 자리가 편집 막대가 된다: 배치 편집 · 끌기 이동 · 휠 크기 ... [기본 배치로] [완료]. */
    class StatusTools final : public juce::Component
    {
    public:
        explicit StatusTools (PlayPage& owner);

        void update();
        int getIdealWidth() const;

        void paint (juce::Graphics&) override;
        void resized() override;

    private:
        friend class PlayPage;

        PlayPage& page;
        std::array<juce::TextButton, 2> viewButtons;    // 타일, 드럼 세트
        ui::SwitchChip labelsChip;
        juce::TextButton editButton, silenceButton, resetButton, doneButton;
        juce::Rectangle<int> captionArea, editTitleArea;
        bool editing = false;
    };

    /** 킷이나 키 배열이 바뀌었을 때만 다시 만든다. 반주 열기, 녹음, 영상 알림에 그림을 새로 만들면 흔들리던 심벌이 멈춘다.
        반주 줄은 tick이 따라간다. */
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (session.getDocumentsSerial() != shownDocuments)
            rebuild();
    }

    void rebuild();
    void confirmResetLayout();
    void resetLayout();
    void publishMouseTargets();
    void updateShadow();

    /** 클릭으로 친다. view가 setView이면 spot은 그림의 자리 번호, 아니면 타일(패드) 번호다. */
    static constexpr int tilesView = 0, setView = 1;
    void playClick (const MouseRouter::Click& click);

    Session& session;
    std::uint32_t shownDocuments = 0;    // 마지막으로 다시 만든 때의 Session::getDocumentsSerial()

    PadGrid padGrid;
    KitView kitView;
    bool showingSet = true;

    // 위: 보면대 (머리줄과 악보 두 줄). 아래: 반주 줄. 둘 다 드럼 그림과 겹치지 않는다 (마우스 자리에서 빠진다).
    ScoreStand stand { session };
    TrackStrip trackStrip { session };
    juce::Image standShadow;             // 보면대의 떠 있음 그림자 (보면대 크기가 바뀔 때만 다시 그린다)
    juce::Rectangle<int> standShadowArea;

    StatusTools statusTools { *this };

    std::vector<std::uint32_t> seenHitCounts, seenChokeCounts;
    std::vector<int> actingPads;    // 그림의 자리마다 지금 치면 울리는 패드 (tick마다 다시 채운다)
    std::vector<int> shownAs;       // 패드마다 그림에서 대신 번쩍일 패드 (킷 파일의 "showAs"). 그대로면 자기 번호
    std::vector<std::vector<std::uint16_t>> chokeSets;    // 패드마다 오른쪽 단추로 잡으면 함께 멈출 패드들

    // 클릭은 보통 입력 스레드가 받아 이미 쳤다. 화면 쪽은 그것과 맞춰 보기만 한다.
    MouseRouter mouse { session, [this] (const MouseRouter::Click& click) { playClick (click); } };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (PlayPage)
};
