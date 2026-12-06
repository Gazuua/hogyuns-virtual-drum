#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <functional>
#include <memory>

#include "MasterGainSlider.h"
#include "NumberField.h"
#include "Session.h"
#include "Ui.h"

/** 문제 목록 띠. 화면 내용 아래에 한 줄(headerHeight)로 뜨고, 누르면 펼쳐 내용 위로 자라고 다시 누르면 접는다. */
class NoticeBand final : public juce::Component,
                         public juce::SettableTooltipClient
{
public:
    static constexpr int headerHeight = 32;    // 접었을 때의 높이

    NoticeBand();

    /** 보일 줄들. 비어 있으면 숨긴다. 바뀌었으면 true. 줄이 길어 잘려도 툴팁으로 전부 볼 수 있다. */
    bool setLines (const juce::StringArray& newLines);

    /** 지금(접힘/펼침) 필요한 높이. */
    int getWantedHeight() const;

    /** 펼치거나 접었을 때 불린다 (놓을 자리를 다시 정하도록). */
    std::function<void()> onToggle;

    void paint (juce::Graphics&) override;
    void mouseUp (const juce::MouseEvent&) override;

private:
    juce::StringArray lines;
    bool expanded = false;

    static constexpr int lineHeight = 18;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (NoticeBand)
};

/** 오디오·MIDI 설정 창(JUCE의 장치 고르기)의 영어 문구를 한국어로 바꿔 둔다. 장치 종류와 장치 이름은 Windows가 주는 그대로다. */
void useKoreanDeviceSettingsText();

/** 메인 화면. 위 띠(48)에 앱 마크 자리, 탭, 가운데 상태 등, 트랜스포트(전체 음량, 템포, 메트로놈)와 설정,
    가운데에 고른 화면(연주, 킷, 키 배열, 믹서, 반주·녹음, 악보, 연습 기록), 아래 띠(32)에 상태 줄을 둔다.
    상태 줄 왼쪽에는 킷 · 키 배열 글 뒤에 보이는 화면의 도구(ui::Page::getStatusTools)가 붙는다.
    창 없는 알림(ui::notify)은 윗줄 바로 아래 가운데에 뜬다. */
class MainComponent final : public juce::Component,
                            private juce::Timer,
                            private juce::ChangeListener
{
public:
    using Options = Session::Options;

    static constexpr int numPages = 7;

    explicit MainComponent (const Options& options);
    ~MainComponent() override;

    void paint (juce::Graphics&) override;
    void resized() override;
    bool keyPressed (const juce::KeyPress&) override;
    void parentHierarchyChanged() override;

    Session& getSession() noexcept    { return session; }

    /** 창의 크기와 자리를 settings.json에서 되살린다 / 적는다. 평소에 켠 창만 부른다 (검사와 화면 찍기는 창이 없다). */
    void restoreWindowState (juce::ResizableWindow& window);
    void saveWindowState (juce::ResizableWindow& window);

    /** 0 연주, 1 킷, 2 키 배열, 3 믹서, 4 반주·녹음, 5 연습 기록 */
    void showPage (int index);

    /** "play", "kit", "keys", "mixer", "track", "practice"를 화면 번호로 바꾼다. 모르는 이름이면 0. */
    static int pageIndexFromName (const juce::String& name);

    void refreshStatus();

    ui::Page& getPage (int index)     { return *pages[static_cast<std::size_t> (index)]; }

    /** 윗줄 가운데의 상태 등. 내용(받아 적기 · 카운트인 · 자동연주 · 녹음 · 녹화 · 영상)은 다음 단계가 tick에서 채운다.
        내용이 바뀌어 폭이 달라지면 resized()를 부른다. */
    ui::StatusLamp& getStatusLamp() noexcept    { return statusLamp; }

    /** 윗줄 왼쪽 앱 마크 자리 (28px 정사각형). paint가 그 자리를 비워 둔다. */
    juce::Rectangle<int> getAppMarkArea() const noexcept    { return appMarkArea; }

    /** 창 없는 알림을 담는 곳 (검사용). */
    const ui::ToastHost& getToastHost() const noexcept    { return toastHost; }

    /** 보이는 화면의 상태 줄 도구를 다시 놓는다 (도구의 폭이 바뀌었을 때). */
    void layoutStatusTools();

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void updateTempoControls();
    void tapTempoFromButton();
    void showAudioSettings();
    void layoutNotices();
    void writeStartupLog();
    void attachStatusTools();

    Session session;
    juce::TooltipWindow tooltips { this, 600 };

    std::array<std::unique_ptr<ui::Page>, numPages> pages;
    std::array<juce::TextButton, numPages> tabButtons;
    int currentPage = 0;

    std::uint32_t seenBeatCount = 0;
    int beatFlashTicks = 0;
    juce::int64 lastButtonTapMs = 0;
    int tick = 0;

    // 켜지는 시간 기록: 처음 그려진 다음 틱에 한 번 적는다.
    bool firstPaintSeen = false, startupLogged = false;

    // 끊김(늦은 콜백) 칩: 켜고 2초 동안 생긴 것은 장치가 자리 잡는 동안의 것이라 세지 않는다.
    int lateCallbackBaseline = -1;
    int dropouts = 0;

    juce::Label statusLabel, latencyLabel;
    ui::StatusLamp statusLamp;
    ui::ToastHost toastHost;
    juce::Component::SafePointer<juce::Component> statusTools;    // 보이는 화면이 내놓은 상태 줄 도구 (그 화면 것)
    ui::NumberField tempoField { 30, 300, " BPM" };    // 끌어서 바꾸기, 두 번 눌러 적기
    juce::TextButton settingsButton, tempoDownButton, tempoUpButton, tapButton, metronomeButton;
    NoticeBand notices;

    // 전체 음량. 어느 화면에서든 보이게 윗줄에 둔다 (믹서 화면의 "전체 음량"과 같은 부품, 같은 값).
    MasterGainSlider masterSlider { session };
    juce::Component::SafePointer<juce::DialogWindow> settingsDialog;

    // paint가 그리는 것들: 윗줄 띠, 탭 묶음, 트랜스포트 칸과 그 안의 나눔 선, 음량 그림, 상태 줄 띠, 끊김 칩. 앱 마크 자리는 비워 둔다.
    juce::Rectangle<int> headerBand, statusBand, appMarkArea, tabArea, transportArea, speakerArea, dropoutChip, statusArea;
    std::array<int, 2> transportDividers {};    // 0이면 그리지 않는다
    juce::Rectangle<int> contentArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
