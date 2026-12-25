#pragma once

#include "Session.h"
#include "Ui.h"
#include "Widgets.h"

/** 설정 창의 [업데이트] 칸: 지금 버전, 새 버전과 바뀐 점, [업데이트]와 받는 진행, 켤 때 확인할지. */
class UpdatePanel final : public juce::Component,
                          private juce::Timer
{
public:
    explicit UpdatePanel (Session& session);

    static constexpr int wantedHeight = 236;

    void paint (juce::Graphics&) override;
    void resized() override;

    /** 상태를 읽어 글과 버튼을 맞춘다 (타이머도 부른다). */
    void refresh();

    juce::TextButton& getMainButton() noexcept    { return mainButton; }    // 검사용
    juce::String getStateText() const             { return stateLabel.getText(); }

private:
    void timerCallback() override    { refresh(); }
    void press();

    Session& session;
    juce::Label versionLabel, stateLabel, notesLabel;
    juce::TextButton mainButton;
    juce::ToggleButton checkToggle;
    juce::Rectangle<int> barArea;
    float progress = -1.0f;    // 0 ~ 1이면 받는 중

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (UpdatePanel)
};
