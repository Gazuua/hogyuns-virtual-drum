#pragma once

#include <functional>

#include "Session.h"
#include "Ui.h"

/** 악보의 자동연주와 받아 적기를 다루는 공통 동작과 부품. 악보 화면과 연주 화면이 함께 쓴다.
    무엇을 받아 적는지는 Session이 그때의 곡과 악보로 정한다 (Session::getScoreRecordingTarget). */
namespace scorecontrols
{

/** 자동연주가 대신 칠 악기를 짧게: "전부", "발만", "손만", 하나면 그 이름("킥"), 여럿이면 "악기 3", 없으면 "없음". */
juce::String voicesText (hvd::ScoreVoices voices);

/** 대신 칠 악기를 고르는 메뉴를 target 아래에 띄운다: 전부 · 발만 · 손만, 그리고 악기 하나씩 켜고 끄기. */
void showVoicesMenu (Session& session, juce::Component& target);

/** 받아 적기 설정 메뉴를 target 아래에 띄운다: 카운트인, 덮어쓰기. 머리 줄에 받아 적는 곳을 적는다. */
void showRecordMenu (Session& session, juce::Component& target);
juce::PopupMenu makeRecordMenu (Session& session);    // 그 메뉴 (검사가 항목을 본다)

/** 받아 적기를 시작하거나 마친다. 못 하면 알림으로 알린다. fromTick은 고른 악보에 더할 때 시작할 자리다. */
void toggleRecording (Session& session, double fromTick);

/** 받아 적는 중에 보일 글: "받아 적는 중 · 12타" (새 악보를 만드는 중이면 "새 악보 받아 적는 중 · 12타",
    카운트인 동안에는 "한 마디 세는 중"). 아니면 빈 글. */
juce::String recordingText (Session& session);

/** 받아 적기의 설명 (툴팁): 무엇을 하게 되는지. */
juce::String recordTooltip (Session::ScoreRecording kind);

/** 자동연주를 켜고 끄는 키 ("Enter"). 지금 키 배열이 Enter를 드럼 키로 쓰면 빈 글 (shortcuts::isDrumKey). */
juce::String autoplayKey (Session& session);

//==============================================================================
/** 아래 화살표가 붙은 버튼: [⏲ 박자 고치기 ▾], [칸 16분 ▾], [Ⅱ 마디 ▾]. 누르면 메뉴나 작은 창을 연다 (onClick에서).
    앞말(옅게)과 값을 함께 적을 수 있다. 아이콘은 ui::setButtonIcon. 종류(보조 · 조용한)는 ui::setButtonKind. */
class DropButton final : public juce::TextButton
{
public:
    DropButton();

    /** 옅은 앞말 ("칸"). 비면 없다. */
    void setPrefix (const juce::String& prefix);

    int getIdealWidth() const;
    void paintButton (juce::Graphics&, bool highlighted, bool down) override;

private:
    juce::String prefix;
};

//==============================================================================
/** [▶ 자동연주 | 악기 전부 ▾]: 왼쪽은 드럼이 악보대로 치기 / 멈춤, 오른쪽은 대신 칠 악기 메뉴.
    받아 적는 동안에는 자동연주가 함께 돌므로 멈춤 버튼이 아니라 켜진 목록 버튼 하나 [▶ 자동연주 악기 전부 ▾]다 (누르면 메뉴). */
class AutoplayButton final : public ui::SplitButton
{
public:
    explicit AutoplayButton (Session& sessionToUse);

    /** 왼쪽을 눌렀을 때 (받아 적는 중이 아닐 때): 자동연주를 시작하거나 멈춘다. */
    std::function<void()> onPlay;

    /** 지금 상태로 맞춘다. canPlay는 지금 악보를 들을 수 있는지 (화면이 정한다). 꺼진 까닭은 disabledReason으로 툴팁에. */
    void update (bool canPlay, const juce::String& disabledReason = {});

    /** 두 칸 모양과 목록 버튼 모양 가운데 넓은 쪽 (받아 적기를 시작해도 폭이 같다). */
    int getIdealWidth() const;

    /** 받아 적는 동안 보이는 목록 버튼 (검사용). */
    const juce::TextButton& getListButton() const noexcept    { return listButton; }

    /** 자동연주를 쓸 수 없어 ▾ 칸을 감추었는지 (본 버튼이 폭 전부를 쓴다). */
    bool isMenuHidden() const noexcept    { return menuHidden; }

    void resized() override;
    void paintOverChildren (juce::Graphics&) override;

private:
    Session& session;
    DropButton listButton;
    bool recording = false;
    bool menuHidden = false;     // 쓸 수 없어 ▾ 칸을 감춤 (고를 악기가 없다)
    juce::String shownVoices;    // 오른쪽 칸에 보인 악기 ("전부")
};

//==============================================================================
/** [● 받아 적기 | ▾]: 받아 적기 시작과 설정 메뉴(카운트인, 덮어쓰기). 받아 적는 동안에는 빨간 [■ 마치기] 하나. */
class RecordButton final : public juce::Component
{
public:
    explicit RecordButton (Session& sessionToUse);

    /** [받아 적기] / [마치기]를 눌렀을 때. */
    std::function<void()> onClick;

    /** 지금 상태로 맞춘다. tick에서 불러도 된다. */
    void update();

    int getIdealWidth() const;
    void resized() override;

    /** 받아 적는 동안의 [마치기]가 보이는지. */
    bool isFinishShown() const noexcept             { return stopButton.isVisible(); }
    juce::TextButton& getFinishButton() noexcept    { return stopButton; }
    ui::SplitButton& getSplit() noexcept            { return split; }

private:
    Session& session;
    ui::SplitButton split;
    juce::TextButton stopButton;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RecordButton)
};

//==============================================================================
/** 받아 적는 곳: 테두리 없는 글 "⚑ 이 악보에 더하기 · 5마디부터 · 덮어쓰기 끔". 누를 수 없다.
    대기 중에는 흐리게(곧 적을 곳), 받아 적는 동안에는 밝게. 덮어쓰기가 켜졌을 때만 노란 꼬리표 [덮어쓰기 켬]. */
class RecordTarget final : public juce::Component,
                           public juce::SettableTooltipClient
{
public:
    explicit RecordTarget (Session& sessionToUse);

    /** 지금 상태로 맞춘다. fromTick은 받아 적기를 누르면 시작할 자리 (고른 악보에 더할 때 "n마디부터"). 글이 바뀌었으면 true. */
    bool update (double fromTick);

    /** 보일 글 (꼬리표 빼고, 짧게 줄이기 전). 적을 곳이 없으면 빈 글. */
    juce::String getText() const;
    bool isOverwriting() const noexcept    { return overwrite; }

    /** 자리가 모자랄 때: 받아 적는 동안의 "덮어쓰기 끔"을 뺀다 (켜짐 꼬리표는 남긴다). */
    void setCompact (bool shouldBeCompact);

    int getIdealWidth() const;
    void paint (juce::Graphics&) override;

private:
    juce::String shownText() const;

    Session& session;
    juce::StringArray parts;
    bool active = false, overwrite = false, offNote = false, compact = false;
    int startBar = 0;           // 받아 적는 동안: 시작한 마디 (0부터)

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (RecordTarget)
};

} // namespace scorecontrols
