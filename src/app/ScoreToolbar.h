#pragma once

#include <functional>

#include "ScoreControls.h"
#include "Session.h"
#include "Ui.h"

/** 악보 화면의 도구 줄 (편집 중이 아닐 때): [구간 반복] [● 받아 적기 ▾] | [연주 가져오기]  받아 적는 곳 ... [박자 고치기 ▾] [편집].
    누른 것을 알리기만 하고 일은 화면(ScorePage)이 한다. 편집 중에는 이 자리에 편집 막대(ScoreEditBar)가 보인다.
    [자동연주 | 악기 ▾]는 두 줄이 함께 쓰므로 화면이 왼쪽에 따로 둔다. */
class ScoreToolbar final : public juce::Component
{
public:
    explicit ScoreToolbar (Session& sessionToUse);

    std::function<void()> onLoop, onRecord, onImport, onEdit, onTempoFix;

    struct State
    {
        bool hasScore = false;
        bool recording = false;
        bool looping = false, canLoop = false;    // [구간 반복]이 켜져 있는지, 누를 수 있는지
        bool tempoFixOpen = false;                // [박자 고치기] 작은 창이 열려 있는지 (켜진 모양)
        double recordFromTick = 0.0;              // [받아 적기]를 누르면 악보에 더하기 시작할 자리
    };

    /** 버튼들을 지금 상태로 맞춘다. [받아 적기]와 받아 적는 곳은 Session에서 읽는다. */
    void update (const State& state);

    /** [구간 반복]이 켜져 있는지 (누른 뒤). */
    bool isLoopOn() const noexcept                  { return loopChip.getToggleState(); }

    /** [연주 가져오기]: 연주 메뉴를 그 아래에 띄운다. [박자 고치기]: 작은 창이 이것을 가리킨다. */
    juce::Component& getImportButton() noexcept     { return importButton; }
    juce::Component& getTempoFixButton() noexcept   { return tempoButton; }

    /** 받아 적는 곳 글 (검사용). */
    const scorecontrols::RecordTarget& getRecordTarget() const noexcept    { return target; }

    void resized() override;
    void paint (juce::Graphics&) override;

private:
    Session& session;

    ui::SwitchChip loopChip { ko ("구간 반복") };      // 고른 마디만 되풀이해 듣기
    scorecontrols::RecordButton recordButton { session };
    juce::TextButton importButton, editButton;
    scorecontrols::RecordTarget target { session };
    scorecontrols::DropButton tempoButton;
    int dividerX = -1;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreToolbar)
};

//==============================================================================
/** [박자 고치기] 작은 창 (CallOutBox 안): 가져온 악보의 박이 어긋났을 때 고친다. 여러 번 눌러도 닫히지 않는다 (바깥을 누르거나 Esc로 닫힌다).

        박자 고치기  120 BPM · 첫 박 0.60초          [되돌리기]
        템포    [절반 60]     [두 배 240]
        마디줄  [한 박 일찍]  [한 박 늦게]

    "한 박 일찍 · 늦게"는 첫 박이 곡에서 더 이른 · 늦은 자리로 간다는 뜻이다. 일은 받는 쪽(ScorePage)이 한다. */
class TempoFixPanel final : public juce::Component,
                            private juce::Timer
{
public:
    explicit TempoFixPanel (Session& sessionToUse);
    ~TempoFixPanel() override;

    std::function<void (double factor)> onScaleTempo;
    std::function<void (int beats)> onShiftBarLines;    // -1: 한 박 일찍, +1: 한 박 늦게
    std::function<void()> onUndo;

    /** 이 창을 띄운 화면. 화면이 없어지면(프로그램을 끌 때) 더는 Session을 읽지 않는다. */
    juce::Component::SafePointer<juce::Component> owner;

    /** 머리 글과 버튼을 지금 악보로 맞춘다 (누를 때마다, 그리고 0.25초마다). */
    void refresh();

    /** 머리 줄의 글 (검사용): "120 BPM · 첫 박 0.60초". */
    juce::String getSummary() const              { return summary; }

    void paint (juce::Graphics&) override;
    void resized() override;

private:
    /** 이름과 옅은 값: [절반 60] */
    class ValueButton final : public juce::TextButton
    {
    public:
        void paintButton (juce::Graphics&, bool highlighted, bool down) override;
        juce::String value;
    };

    void timerCallback() override    { refresh(); }

    Session& session;
    juce::TextButton undoButton;
    ValueButton halveButton, doubleButton, earlierButton, laterButton;
    juce::String summary;
    bool ownerGiven = false;    // owner를 받은 적이 있는지

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoFixPanel)
};
