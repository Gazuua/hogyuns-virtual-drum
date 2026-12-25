#pragma once

#include "AccessibilityKeys.h"
#include "LookAndFeel.h"
#include "MainComponent.h"
#include "StartupTrace.h"
#include "VideoExport.h"
#include "WindowIcon.h"

#include <atomic>
#include <deque>
#include <memory>
#include <thread>
#include <vector>

/** 프로그램 본체. 평소에는 창 하나를 띄우고, 도구·검사 옵션을 주면 그 일만 하고 끝난다.
    멤버 함수의 정의는 주제별 파일에 있다: Main.cpp(켜기·끄기, 도구 고르기), SelfTest.cpp(--selftest),
    MouseCheck.cpp(--mousecheck), ToolRuns.cpp(--screenshot, --scorevideo, --scoresheet). */
class DrumApplication final : public juce::JUCEApplication
{
public:
    DrumApplication() = default;

    const juce::String getApplicationName() override       { return "Hogyun's Virtual Drum"; }
    const juce::String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }

    /** 평소처럼 켠 본 프로그램(HogyunsVirtualDrum.exe)은 하나만 뜬다. 두 번째는 켜져 있는 창을 앞으로 불러오고 끝난다
        (두 창이 장치와 키, settings.json을 두고 다투지 않게). 도구·검사 실행과 이름이 다른 실행 파일(…Dev 빌드,
        previous)은 본 프로그램이 켜져 있어도 돈다. */
    bool moreThanOneInstanceAllowed() override;

    void anotherInstanceStarted (const juce::String&) override;

    void initialise (const juce::String&) override;

    void shutdown() override;

    /** 닫기 단추, Alt+F4, 그리고 Windows가 끌 때(로그오프, 업데이트 재시작: WM_QUERYENDSESSION). Windows는 이 함수가
        돌아간 뒤 언제든 프로세스를 끝낼 수 있으므로, 메시지 루프를 기다리지 않고 여기서 창을 바로 닫는다.
        창을 닫으며 창 자리, 미뤄 둔 킷·설정 저장, 연주 로그의 끝, 녹음 중인 WAV가 마무리된다. */
    void systemRequestedQuit() override;

    class MainWindow final : public juce::DocumentWindow
    {
    public:
        MainWindow (const juce::String& name, const MainComponent::Options& options)
            : DocumentWindow (name,
                              juce::Desktop::getInstance().getDefaultLookAndFeel()
                                                          .findColour (juce::ResizableWindow::backgroundColourId),
                              allButtons)
        {
            startuptrace::mark ("frame");    // 여기까지: 창 틀 만들기
            setUsingNativeTitleBar (true);
            setContentOwned (new MainComponent (options), true);
            setResizable (true, true);
            setResizeLimits (1000, 680, 4000, 3000);
            centreWithSize (getWidth(), getHeight());

            // 지난번에 닫을 때의 크기와 자리로 연다.
            if (auto* main = dynamic_cast<MainComponent*> (getContentComponent()))
                main->restoreWindowState (*this);

            setVisible (true);
            applyWindowIcons (getWindowHandle());
            startuptrace::mark ("shown");

            if (auto* content = getContentComponent())
                content->grabKeyboardFocus();
        }

        ~MainWindow() override
        {
            accessibilitykeys::suppressShortcuts (false);

            if (auto* main = dynamic_cast<MainComponent*> (getContentComponent()))
                main->saveWindowState (*this);
        }

        void closeButtonPressed() override
        {
            juce::JUCEApplication::getInstance()->systemRequestedQuit();
        }

        void activeWindowStatusChanged() override
        {
            DocumentWindow::activeWindowStatusChanged();

            // Shift를 페달로 거듭 누르면 Windows가 고정 키 창을 띄워 이 창이 뒤로 간다. 앞에 있는 동안만 그 단축키를 끈다.
            accessibilitykeys::suppressShortcuts (isActiveWindow());
        }

    private:
        JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (MainWindow)
    };

private:
    /** settings.json에 적어 둔 화면 테마. 없으면 빈 문자열. */
    static juce::String savedThemeId();

    /** 보고서를 쓴다. 쓰지 못하면 끝날 때 종료 코드를 2로 한다 (shutdown). */
    static void writeReport (const juce::String& path, const juce::String& text);

    static inline bool reportWriteFailed = false;

    MainComponent::Options headlessOptions() const;

    static constexpr int selfTestLimitMs = 240000;    // 자체 검사 전체의 시간 제한
    static constexpr int maxVideoWaits = 2400;        // 영상 하나를 기다리는 한도 (50ms마다, 2분)

    /** 자체 검사가 단계 사이에 들고 다니는 것들. */
    struct SelfTest
    {
        juce::String report;
        juce::String reportPath;
        juce::File temp;
        bool ok = true;
        int takeHits = 0;
        int hitsBeforeReplay = 0;
        juce::File song;                       // 틀어 두고 타격을 놓아 본 곡
        std::vector<double> songHits;          // 시각을 정해 넘긴 타격들의 곡 위치
        int hitsBeforeSong = 0;
        double videoStart = 0.0;               // 영상으로 만들어 보는 구간의 시작 (로그의 시각)
        juce::var portraitBefore;              // 세로 영상 설정의 원래 값
        juce::var view3dBefore;                // 3D 영상 설정의 원래 값
        std::unique_ptr<SessionLog> earlyLog;  // 파일이 생기기 전에 튼 반주를 보는 따로 된 로그
        std::vector<std::pair<juce::File, juce::String>> untouched;    // 검사가 바꾸면 안 되는 사용자 파일과 처음 내용
        double trackStartMs = 0.0;             // 반주를 튼 때 (반 속도 검사가 실제로 흐른 시간으로 잰다)

        struct Step
        {
            int delayMs;
            std::function<void (Session&)> action;
        };

        std::deque<Step> steps;                // 아직 돌지 않은 단계
        bool stepsRunning = false;
        bool finished = false;                 // finishSelfTest를 불렀는지 (시간 제한과 겹치지 않게)
        bool deviceSkipped = false;            // 장치를 열지 못해 장치가 있어야 하는 검사를 건너뛰었는지
        int videoWaits = 0;                    // 지금 만드는 영상을 기다린 횟수 (50ms마다)

        void expect (bool condition, const juce::String& what)
        {
            ok = ok && condition;
            report << (condition ? "ok      " : "FAILED  ") << what << "\n";
        }
    };

    /** 앞 단계가 끝나고 delayMs 뒤에 action을 실행하도록 줄 세운다. 앞 단계가 늦어져도 단계 사이의 간격은 그대로다. */
    void schedule (const std::shared_ptr<SelfTest>& test, int delayMs, std::function<void (Session&)> action);

    void runNextStep (const std::shared_ptr<SelfTest>& test);

    static int totalHits (Session& session);

    void runSelfTest (const juce::String& reportPath, bool pretendNoDevice);

    /** 속도 올리기는 반주기가 이음매를 낸 바퀴로 센다. 이음매 뒤의 타격은 다음 바퀴로 간다. 스무 번 친 것으로는 박 격자를
        찾지 못해, 여덟 번 이상 친 바퀴 둘마다 속도를 올린다. 반주가 재생 중이고 속도 올리기가 켜져 있을 때 부른다. */
    static void checkTrainerLaps (SelfTest& test, Session& s);

    /** 영상의 [세로]는 반주·녹음 화면과 연습 기록 화면에 하나씩 있다. 한쪽에서 바꾸면 다른 쪽도 그 화면을 볼 때 따라간다. */
    void checkPortraitToggles (SelfTest& test);

    /** 영상이 다 만들어지면 파일을 확인하고, 다음 영상을 만들거나 검사를 맺는다.
        stage 0: 첫 연주, 1: 같은 구간을 세로로, 2와 3: 곡을 틀어 둔 채 처음 친 옛 로그와 새 로그,
        4: 악보, 5: 첫 연주를 3D로 */
    void waitForVideo (const std::shared_ptr<SelfTest>& test, const juce::File& videoFile, int stage);

    void finishSelfTest (const std::shared_ptr<SelfTest>& test);

    /** 소리 장치를 잃거나 다른 장치로 옮겨 간 뒤 되살아나는지. 장치를 닫았다 여니 검사 끝에 부른다. */
    void checkDeviceRecovery (SelfTest& test);

    /** 문제 띠는 화면 아래에 따로 자리를 차지해 아래 줄(반주 줄, 킷의 추가·삭제)을 가리지 않는다.
        마우스 맡기기를 그만두게 해 문제 한 줄을 만든다. 검사 끝에 부르므로 다른 검사에 닿지 않는다. */
    void checkNoticeBand (SelfTest& test);

    void runMouseCheck (const juce::String& path);

    /** --mousecheck가 단계 사이에 들고 다니는 것들. */
    struct MouseCheck
    {
        juce::String report;
        bool ok = true;

        std::thread worker;
        std::atomic<bool> workerDone { false };
        double newPathMs = -1.0, oldPathMs = -1.0;
        int handlerCalls = 0;
        bool oldPathFoundWindow = false;

        void expect (bool condition, const juce::String& what)
        {
            ok = ok && condition;
            report << (condition ? "ok      " : "FAILED  ") << what << "\n";
        }
    };

    static constexpr int busyMouseCheckMs = 300;

    /** 화면 스레드를 잠깐 붙잡아 둔 동안 다른 스레드에서 입력 스레드의 클릭 처리(processRawMouse)와
        WindowFromPoint만 따로 부를 때 걸리는 시간을 잰다. point는 검사 창 안의 한 점(모니터의 실제 화소). */
    void startBusyMouseCheck (const std::shared_ptr<MouseCheck>& check, juce::Point<int> point, void* window);

    static void finishBusyMouseCheck (MouseCheck& check);

    /** 다른 창이 연주 자리를 가리거나 입력을 붙잡고 있으면 입력 스레드에 클릭을 맡기지 않는다. */
    void checkCoveringWindows (MouseCheck& check);

    void saveScreenshot (const juce::String& path, int page, int afterMs, std::vector<hvd::KeyCode> pressKeys, bool footswitch,
                         juce::File trackFile, const juce::String& scoreArgument);

    /** --screenshot --page components: 부품 모음을 그려 PNG로 저장하고 끝낸다. 세션은 열지 않는다. */
    void saveGalleryScreenshot (const juce::String& path);

    /** --scorevideo: 창 없이 세션을 열어 악보 하나를 영상으로 만들고 끝낸다. 악보는 임시 폴더에 둔다. */
    void makeScoreVideo (const juce::String& reportPath, const juce::File& output, const juce::String& scoreArgument, const juce::File& trackFile,
                         int firstBar, int numBars, bool portrait, bool view3d, bool showScore);

    void waitForScoreVideo (const juce::String& reportPath, double startedAt);

    void finishScoreVideo (int exitCode);

    /** --scoresheet: 창 없이 세션을 열어 악보 하나를 종이 악보(PDF나 PNG)로 내보내고 끝낸다. 악보는 임시 폴더에 둔다. */
    void makeScoreSheet (const juce::String& reportPath, const juce::File& output, const juce::String& scoreArgument, int barsPerRow, bool plain);

    /** --screenshot --state의 상태를 만든다. 화면의 단추를 누른 것과 같은 길이다. 못 만든 것이 있으면 종료 코드가 1이다. */
    void applyScreenshotStates (int pageIndex);

    /** 윗줄 상태 등에 보기 상태를 띄운다 (--state lamp, countin, making). 세션은 그대로다. */
    bool previewLamp (const juce::String& state);

    /** 악보 화면에서, 보이는 첫 줄의 둘째 마디에 있는 스네어 자리의 빈 칸에 마우스를 올린 것처럼 한다. 악보 화면이 아니면 false. */
    bool hoverOnScore (juce::Component& page);

    /** parent 아래에서 글이 text인 단추를 찾아 누른다 (onClick). 못 찾으면 false. */
    static bool pressButton (juce::Component& parent, const juce::String& text);

    std::unique_ptr<ui::LookAndFeel> lookAndFeel;    // 맨 먼저 만들고 맨 나중에 없앤다
    std::unique_ptr<VideoExport> videoTool;    // --video
    juce::File keymapFile;
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<MainComponent> headless;
    std::unique_ptr<juce::DocumentWindow> checkWindow;    // --mousecheck
    std::unique_ptr<juce::Component> checkProbe;
    juce::Point<int> screenshotSize;                      // --screenshot --size. 0이면 기본 크기
    juce::StringArray screenshotStates;                   // --screenshot --state
    int screenshotSettingsTab = -1;                       // --state settings / shortcuts: 메인 화면 대신 설정 창의 그 칸을 찍는다
    juce::File screenshotScores;                          // --screenshot 동안 악보를 두는 임시 폴더
    bool screenshotStatesApplied = true;
};
