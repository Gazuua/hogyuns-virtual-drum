#pragma once

#include <functional>

#include "Session.h"
#include "Ui.h"

/** 악보 화면의 도구 줄 (편집 중이 아닐 때): [구간 반복], [받아 적기], [연주 가져오기], [편집], 박자 고치기.
    누른 것을 알리기만 하고 일은 화면(ScorePage)이 한다. 편집 중에는 이 자리에 편집 막대(ScoreEditBar)가 보인다.
    [자동연주]는 두 줄이 함께 쓰므로 화면이 따로 둔다. */
class ScoreToolbar final : public juce::Component
{
public:
    explicit ScoreToolbar (Session& sessionToUse);

    std::function<void()> onLoop, onRecord, onImport, onEdit;
    std::function<void (double factor)> onScaleTempo;     // 템포를 두 배 · 절반으로 본다
    std::function<void (int beats)> onShiftBarLines;      // 마디줄을 그만큼 박 뒤로(음수면 앞으로) 민다

    struct State
    {
        bool hasScore = false;
        bool recording = false;
        bool looping = false, canLoop = false;    // [구간 반복]이 켜져 있는지, 누를 수 있는지
        bool canHalve = false, canDouble = false;
        juce::String status;                      // 남는 자리에 적을 글 (받아 적는 중, 영상의 진행과 결과)
    };

    /** 버튼들을 지금 상태로 맞춘다. [받아 적기]는 Session에서 읽는다. */
    void update (const State& state);

    /** [구간 반복]이 켜져 있는지 (누른 뒤). */
    bool isLoopOn() const noexcept                  { return loopToggle.getToggleState(); }

    /** [연주 가져오기]: 연주 메뉴를 그 아래에 띄운다. */
    juce::Component& getImportButton() noexcept     { return importButton; }

    void resized() override;

private:
    Session& session;

    juce::ToggleButton loopToggle;      // 고른 마디만 되풀이해 듣기
    juce::TextButton recordButton, importButton, editButton, halveButton, doubleButton, earlierButton, laterButton;
    juce::Label tempoCaption, barCaption, statusLabel;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (ScoreToolbar)
};
