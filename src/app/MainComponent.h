#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include <array>
#include <functional>
#include <memory>
#include <optional>

#include "MasterGainSlider.h"
#include "NumberField.h"
#include "Session.h"
#include "StatusJobs.h"
#include "Ui.h"
#include "Widgets.h"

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

/** 오디오·MIDI 설정 창(JUCE의 장치 고르기)의 영어 문구를 한국어로 바꿔 둔다. 장치 이름은 Windows가 주는 그대로다.
    장치 종류("Windows Audio (Exclusive Mode)")와 버퍼 · 샘플레이트 목록은 설정 창이 따로 한국어로 보인다. */
void useKoreanDeviceSettingsText();

/** 설정 창 목록의 글을 한국어로: 장치 종류("독점 모드"), 버퍼("144샘플 · 3.0ms"), 샘플레이트("48000Hz"). 모르는 글은 그대로. */
juce::String koreanDeviceText (const juce::String& text);

/** 설정 창의 내용 [소리 장치 | 화면 | 단축키]. tab: 0 소리 장치, 1 화면, 2 단축키. 검사가 창 없이 만들어 본다. */
std::unique_ptr<juce::Component> makeSettingsPanel (Session& session, int tab);

/** 설정 창(makeSettingsPanel)의 단축키 목록을 그 키 배열로 다시 채우고, 한 줄에 다 들어가지 않는 줄의 키를 돌려준다 (검사용). */
juce::StringArray getClippedShortcutRows (juce::Component& settingsPanel, const hvd::Mapping* mapping);

/** 메인 화면. 위 띠(48)는 세 칸이다: 왼쪽에 앱 마크와 탭, 가운데에 상태 등(돌아가는 일), 오른쪽에 전체 음량 · 템포 · 탭 템포 ·
    메트로놈 · 설정. 가운데에 고른 화면(연주, 킷, 키 배열, 믹서, 반주·녹음, 악보, 연습 기록), 아래 띠(32)는 상태 줄이다:
    왼쪽 킷 · 키 배열(누르면 바꾸는 목록), 가운데 보이는 화면의 도구(ui::Page::getStatusTools), 오른쪽 솔로/뮤트 · 끊김 · 지연 · CPU.
    창 없는 알림(ui::notify)은 윗줄 바로 아래 가운데에 뜬다. 앱 전체의 단축키(Shortcuts.h)도 여기서 받는다. */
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

    /** 0 연주, 1 킷, 2 키 배열, 3 믹서, 4 반주·녹음, 5 악보, 6 연습 기록 */
    void showPage (int index);
    int getCurrentPage() const noexcept    { return currentPage; }

    /** "play", "kit", "keys", "mixer", "track", "score", "practice"를 화면 번호로 바꾼다. 모르는 이름이면 0. */
    static int pageIndexFromName (const juce::String& name);
    static juce::String pageNameOf (int index);

    /** 다른 스레드의 킷 복제가 끝났을 때 할 일.
        switchNow: 킷 화면에서 기다리고 있고 복사한 킷이 아직 골라져 있으면 바로 바꾼다 (전처럼 복제한 킷을 고치게).
        tellOnly: 연주 화면이면 [바꾸기] 없이 알리기만 한다. 알림이 보면대 머리줄 위에 떠, 그 자리를 누르려다 연주 중에 킷이 바뀌지 않게.
        offerSwitch: 다른 화면에서는 알림의 [바꾸기]로 바꾼다. */
    enum class CopiedKitStep { switchNow, offerSwitch, tellOnly };

    static CopiedKitStep copiedKitStepOf (const Session::KitCopyNotice& copied, int page, const juce::String& currentKit)
    {
        if (copied.ok && page == pageIndexFromName ("kit") && currentKit == copied.source)
            return CopiedKitStep::switchNow;

        return page == pageIndexFromName ("play") ? CopiedKitStep::tellOnly : CopiedKitStep::offerSwitch;
    }

    void refreshStatus();

    ui::Page& getPage (int index)     { return *pages[static_cast<std::size_t> (index)]; }

    /** 윗줄 가운데의 상태 등. 내용은 타이머가 세션에서 읽어 채운다 (statusjobs::choose). */
    ui::StatusLamp& getStatusLamp() noexcept    { return statusLamp; }

    /** 상태 등이 지금 띄운 일. 아무것도 돌지 않으면 비어 있다. */
    std::optional<statusjobs::Job> getLampJob() const noexcept    { return lampJob; }

    /** 상태 등을 지금 세션 상태로 맞춘다 (타이머도 부른다). */
    void updateStatusLamp();

    /** 상태 등의 [■]를 누른 것과 같다: 띄운 일을 멈춘다. */
    void stopLampJob();

    /** 화면 찍기용: 세션 대신 이 상태를 상태 등에 띄운다. 비우면 다시 세션을 읽는다. */
    void previewJobs (std::optional<statusjobs::Jobs> jobs);

    /** 윗줄 왼쪽 앱 마크 자리 (28px 정사각형). */
    juce::Rectangle<int> getAppMarkArea() const noexcept    { return appMarkArea; }

    /** 창 없는 알림을 담는 곳 (검사용). */
    const ui::ToastHost& getToastHost() const noexcept    { return toastHost; }

    /** 보이는 화면의 상태 줄 도구를 다시 놓는다 (도구가 바라는 배치가 바뀌었을 때). */
    void layoutStatusTools();

    /** 윗줄의 부품들 (검사용: 겹치지 않는지, 좁은 창에서 무엇을 줄였는지). */
    struct HeaderParts
    {
        juce::Rectangle<int> tabs, lamp, volume, slider, tempo, tap, metronome, settings;
        bool valueBox = true, tapShort = false;    // tapShort: [탭 템포]를 [탭]으로 줄였다
    };

    HeaderParts getHeaderParts() const;

    /** 윗줄의 메트로놈 칩 (검사용: 마우스로 누른 것처럼 켜고 꺼 본다). */
    ui::SwitchChip& getMetronomeChip() noexcept    { return metronomeChip; }

    /** 상태 줄의 부품들 (검사용). */
    struct StatusParts
    {
        juce::Rectangle<int> documents, tools, right;
        juce::String documentsText, rightText;
        bool documentsClickable = true;    // 킷 · 키 배열 글을 누르면 목록이 뜨는지 (연주 화면은 아니다)
    };

    StatusParts getStatusParts() const;

    /** 설정 창을 띄운다 (윗줄의 톱니 버튼). tab: 0 소리 장치, 1 화면, 2 단축키, 3 업데이트. */
    void showSettings (int tab = 0);

    /** 상태 줄의 킷 · 키 배열 글을 눌렀을 때 뜨는 목록 (검사용: 무엇이 들어 있는지). */
    juce::PopupMenu makeDocumentsMenu();

    /** 상태 줄의 새 버전 알림을 지금 상태로 맞춘다 (타이머도 부른다). */
    void updateUpdateChip();
    const ui::Chip& getUpdateChip() const noexcept    { return updateChip; }

private:
    void timerCallback() override;
    void changeListenerCallback (juce::ChangeBroadcaster*) override;

    void updateTempoControls();
    void updateMetronomeDots();
    void tapTempoFromButton();
    void layoutHeader();
    void layoutNotices();
    void writeStartupLog();
    void attachStatusTools();
    void noticeFinishedWork();
    void followUpdates();
    void fitLampState();
    statusjobs::Jobs readJobs();

    /** 상태 줄 왼쪽 글: 누르면 킷과 키 배열을 바꾸는 목록이 뜬다. 올리면 밝아진다.
        연주 화면에서는 누르기를 받지 않는다 (빗나가 눌러 목록이 뜨면 그동안 마우스 드럼이 막힌다). */
    class DocumentsLabel final : public juce::Label
    {
    public:
        DocumentsLabel();
        std::function<void()> onClick;
        void setClickable (bool shouldClick);
        bool isClickable() const noexcept    { return clickable; }

        /** 자리가 모자라 글이 줄었는지. 줄었으면 툴팁에 전부 적는다. */
        void setTruncated (bool isTruncated);
        void mouseEnter (const juce::MouseEvent&) override;
        void mouseExit (const juce::MouseEvent&) override;
        void mouseUp (const juce::MouseEvent&) override;

    private:
        void updateTooltip();

        bool clickable = true, truncated = false;
    };

    Session session;
    juce::TooltipWindow tooltips { this, 600 };

    std::array<std::unique_ptr<ui::Page>, numPages> pages;
    std::array<juce::TextButton, numPages> tabButtons;
    int currentPage = 0;

    juce::int64 lastButtonTapMs = 0;
    int tick = 0;
    juce::int64 keysQuietUntil = 0;     // 키 지정이 끝난 뒤 단축키를 쉬는 때 (currentTimeMillis)

    // 켜지는 시간 기록: 처음 그려진 다음 틱에 한 번 적는다.
    bool firstPaintSeen = false, startupLogged = false;

    // 끊김(늦은 콜백) 칩: 켜고 2초 동안 생긴 것은 장치가 자리 잡는 동안의 것이라 세지 않는다.
    int lateCallbackBaseline = -1;
    int dropouts = 0;

    // 상태 등
    ui::StatusLamp statusLamp;
    std::optional<statusjobs::Job> lampJob;
    ui::StatusLamp::State lampChosen;    // 고른 그대로의 상태 (자리가 모자라 꼬리를 뺀 것은 statusLamp에)
    bool lampJobStops = false;           // [■]를 붙였는지
    ui::StatusLamp::State fittedFrom;    // fitLampState가 마지막으로 맞춘 것 (같으면 다시 하지 않는다)
    int fittedRoom = -1;
    bool fittedStop = false;
    std::optional<statusjobs::Jobs> jobsPreview;
    int laidLampWidth = -1;    // 윗줄을 놓을 때 쓴 상태 등의 폭 (꺼져 있으면 0)
    int lampRegionWidth = 0;   // 상태 등이 쓸 수 있는 가운데 자리의 폭
    bool wasCountingIn = false;
    std::uint32_t countInBeatBase = 0;
    juce::String seenVideoMessage;

    // 메트로놈 박 점: 켠 뒤로 센 박 (곡의 악보를 따르는 동안은 악보의 박)
    bool metronomeWasOn = false;
    std::uint32_t metronomeBeatBase = 0;
    int metronomeBeat = -1;

    ui::ToastHost toastHost;

    // 윗줄 오른쪽
    MasterGainSlider masterSlider { session };    // 믹서 화면의 "전체 음량"과 같은 부품, 같은 값
    ui::IconButton tempoDownButton { ui::Icon::minus, {} }, tempoUpButton { ui::Icon::plus, {} };
    ui::NumberField tempoField { 30, 300, {} };   // 끌어서 바꾸기, 두 번 눌러 적기. "BPM"은 paint가 작게 적는다
    juce::TextButton tapButton;
    ui::SwitchChip metronomeChip;
    ui::IconButton settingsButton { ui::Icon::gear, {} };
    bool tapShort = false;    // [탭 템포]를 [탭]으로 줄였다

    // 상태 줄
    DocumentsLabel documentsLabel;
    juce::Label rightLabel;    // 솔로/뮤트 · 지연 · CPU (그 앞에 끊김 칩)
    juce::String soundText, latencyText, typingText;
    ui::Chip updateChip { ui::Chip::Kind::neutral };    // 새 버전이 있을 때만 보인다
    juce::String updateChipText;
    juce::int64 nextUpdateCheckMs = 0;
    bool versionNoted = false, leavingForUpdate = false;
    juce::Component::SafePointer<juce::Component> statusTools;    // 보이는 화면이 내놓은 상태 줄 도구 (그 화면 것)
    NoticeBand notices;

    juce::Component::SafePointer<juce::DialogWindow> settingsDialog;

    // paint가 그리는 것들: 윗줄 · 상태 줄 띠, 앱 마크, 음량 그림, 템포 칸과 "BPM", 끊김 칩.
    juce::Rectangle<int> headerBand, statusBand, appMarkArea, tabArea, speakerArea, tempoArea, bpmArea, dropoutChip, statusArea;
    juce::Rectangle<int> contentArea;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainComponent)
};
