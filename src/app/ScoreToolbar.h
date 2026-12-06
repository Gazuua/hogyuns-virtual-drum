#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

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

    /** 보이는 버튼이 하나라도 있는지 (악보도 곡도 없으면 없다: 화면이 도구 줄 띠를 접는다). */
    bool hasContent() const
    {
        return loopChip.isVisible() || recordButton.isVisible() || importButton.isVisible() || editButton.isVisible() || tempoButton.isVisible();
    }

    /** [구간 반복]이 켜져 있는지 (누른 뒤). */
    bool isLoopOn() const noexcept                  { return loopChip.getToggleState(); }

    /** [연주 가져오기]: 연주 메뉴를 그 아래에 띄운다. [박자 고치기]: 작은 창이 이것을 가리킨다. */
    juce::Component& getImportButton() noexcept     { return importButton; }
    juce::Component& getTempoFixButton() noexcept   { return tempoButton; }

    /** 받아 적기를 마칠 [마치기]가 보이는지 (상태 등의 [■]를 붙일지). */
    bool canFinishRecording() const    { return isVisible() && recordButton.isVisible() && recordButton.isFinishShown(); }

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
/** [박자 고치기] 창이 "첫 박"으로 보인 마디줄 (악보 화면이 가진다. 창을 다시 열어도, 되돌려도 같은 마디줄을 보인다).

    마디줄은 한 마디마다 되풀이되므로 어느 것이 첫 박인지는 고쳐 온 길로만 안다. 마디줄을 한 박 늦추면 첫 박의 음표가
    첫 마디 앞으로 나가 앞에 마디가 하나 생기므로 (hvd::shiftBarLines), "곡의 0초 뒤 첫 마디줄"로 세면 방향이 거꾸로 보인다. */
struct FirstBeatMemory
{
    std::vector<std::pair<juce::String, double>> shown;    // 박 격자(악보 파일 · 박자표 · 기준점) → 보인 첫 박(초). 최근 것이 뒤
    juce::String lastFile, lastGrid;                         // 마지막으로 보인 악보와 박 격자
    double lastSeconds = 0.0;
};

/** [박자 고치기] 작은 창 (CallOutBox 안): 가져온 악보의 박이 어긋났을 때 고친다. 여러 번 눌러도 닫히지 않는다 (바깥을 누르거나 Esc로 닫힌다).

        박자 고치기  120 BPM · 첫 박 0.60초          [되돌리기]
        템포    [절반 60]     [두 배 240]
        마디줄  [한 박 일찍]  [한 박 늦게]

    "한 박 일찍 · 늦게"는 첫 박이 곡에서 더 이른 · 늦은 자리로 간다는 뜻이다. 일은 받는 쪽(ScorePage)이 한다.
    첫 박은 처음에는 곡의 0초 뒤 첫 마디줄이고, 마디줄을 옮기면 그 마디줄을 따라간다 (곡의 처음보다 앞이면 음수). */
class TempoFixPanel final : public juce::Component,
                            private juce::Timer
{
public:
    /** memory: 보인 첫 박을 기억해 둘 곳 (화면이 가진다). 없으면 이 창만의 것을 쓴다. */
    explicit TempoFixPanel (Session& sessionToUse, std::shared_ptr<FirstBeatMemory> memory = nullptr);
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

    /** 머리 줄의 첫 박(초). 곡이 이어지지 않은 악보면 없다 (검사용). */
    std::optional<double> getFirstBeat() const   { return firstBeat; }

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

    /** 마디줄을 beats박 옮긴다: 지금 첫 박에서 beats박 간 자리가 새 첫 박이다 (옮기기 전 격자로 센다. 박의 시각은 옮겨도 그대로다). */
    void shiftBarLines (int beats);

    /** 지금 악보의 첫 박(초)을 정하고 기억한다. */
    double firstBeatOf (const hvd::Score& score);

    Session& session;
    std::shared_ptr<FirstBeatMemory> memory;
    juce::TextButton undoButton;
    ValueButton halveButton, doubleButton, earlierButton, laterButton;
    juce::String summary;
    std::optional<double> firstBeat;
    std::optional<double> expectedFirstBeat;    // 마디줄을 옮긴 뒤 첫 박이 갈 자리 (다음 refresh가 쓴다)
    bool ownerGiven = false;    // owner를 받은 적이 있는지

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (TempoFixPanel)
};
