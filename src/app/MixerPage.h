#pragma once

#include <memory>
#include <vector>

#include "MasterGainSlider.h"
#include "Session.h"
#include "Ui.h"

/** 소리 크기를 가는 막대로 보여 준다. 소리가 없으면 슬라이더의 홈과 같은 색이다. */
class LevelMeter final : public juce::Component
{
public:
    /** 새로 잰 최대 크기(0 ~ 1)를 넣는다. 막대는 올라갈 때는 바로, 내려갈 때는 천천히 움직인다. */
    void push (float peak);

    void paint (juce::Graphics&) override;

private:
    float level = 0.0f;
};

/** 믹서 화면. 패드마다 음량, 팬, 리버브 양, 뮤트, 솔로를 조절하고, 드럼 전체에 EQ, 컴프레서, 리버브를 건다.
    패드 줄은 악기별(킥, 스네어, 하이햇, 탐, 심벌)로 묶어 놓고, 왼쪽에 범례(음량, 팬, 리버브)를 한 번 둔다.
    오른쪽 이펙트 칸은 접을 수 있다 (접으면 패드 줄이 더 들어간다. settings.json의 "mixerEffects"). */
class MixerPage final : public ui::Page,
                        private juce::ChangeListener
{
public:
    explicit MixerPage (Session& sessionToUse);
    ~MixerPage() override;

    void tick() override;
    void pageShown() override    { rebuild(); }    // 킷 화면에서 바꾼 음량 등을 다시 읽는다
    void pageHidden() override;
    void resized() override;
    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

    /** 이펙트 칸을 펼치거나 접는다 (설정에 남긴다). */
    void setEffectsShown (bool shouldShow);
    bool areEffectsShown() const noexcept    { return effectsShown; }

    /** 지금 창에서 보이는 패드 줄 수 (자체 검사). */
    int getNumVisibleStrips() const;

private:
    class Strip;
    class StripHolder;

    /** 킷이 바뀌었을 때만 다시 읽는다. 반주·녹음·영상 알림은 이 화면과 상관없다. */
    void changeListenerCallback (juce::ChangeBroadcaster*) override
    {
        if (session.getDocumentsSerial() != shownDocuments)
            rebuild();
    }

    void rebuild();
    void layoutStrips();
    void showFx();
    void fxChanged();
    void setFxBypassed (bool shouldBypass);
    void resetFx();

    Session& session;
    std::uint32_t shownDocuments = 0;    // 마지막으로 다시 읽은 때의 Session::getDocumentsSerial()
    juce::StringArray stripIds;
    std::vector<std::unique_ptr<Strip>> strips;    // 악기별로 묶은 순서
    juce::Viewport viewport;
    std::unique_ptr<StripHolder> holder;
    bool updating = false;
    bool fxBypassed = false;    // 이펙트를 잠깐 끈 동안. 값은 그대로 두고 엔진에만 끈 값을 넘긴다 (저장하지 않는다)
    bool effectsShown = false;  // 이펙트 칸을 펼쳤는지
    int stripWidth = 64;        // 지금 패드 줄 폭
    int tickCount = 0;

    juce::Rectangle<int> stripsPanel, fxPanel, legendArea;

    juce::Label masterCaption, kitTitle, eqTitle, compTitle, reverbTitle, reductionLabel;
    std::array<juce::Label, 7> captions;
    MasterGainSlider masterSlider { session };
    juce::Slider eqLow, eqMid, eqHigh, comp, reverbLevel, reverbSize, reverbDamp;
    LevelMeter masterMeter;
    juce::ToggleButton fxToggle;
    juce::TextButton resetFxButton;
    ui::IconButton foldButton { ui::Icon::chevronRight, {} };

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MixerPage)
};
