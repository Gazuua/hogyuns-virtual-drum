#include "AccessibilityKeys.h"
#include "BackingLibrary.h"
#include "CommandLine.h"
#include "Documents.h"
#include "Json.h"
#include "KeymapLoader.h"
#include "KitLoader.h"
#include "LookAndFeel.h"
#include "LoudnessTool.h"
#include "MouseRouter.h"
#include "MainComponent.h"
#include "MusicFile.h"
#include "PlayPage.h"
#include "PracticePage.h"
#include "SampleCache.h"
#include "ScoreCheck.h"
#include "ScoreFile.h"
#include "ScorePage.h"
#include "ScoreSheet.h"
#include "SelfTestChecks.h"
#include "SfzImport.h"
#include "StartupTrace.h"
#include "Text.h"
#include "TrackControls.h"
#include "VideoExport.h"
#include "WindowIcon.h"

#include "core/ScoreEdit.h"

#include "../../tests/CoreTests.h"

#include <deque>

using namespace selftest;

class DrumApplication final : public juce::JUCEApplication
{
public:
    DrumApplication() = default;

    const juce::String getApplicationName() override       { return "Hogyun's Virtual Drum"; }
    const juce::String getApplicationVersion() override    { return JUCE_APPLICATION_VERSION_STRING; }

    /** 평소처럼 켠 본 프로그램(HogyunsVirtualDrum.exe)은 하나만 뜬다. 두 번째는 켜져 있는 창을 앞으로 불러오고 끝난다
        (두 창이 장치와 키, settings.json을 두고 다투지 않게). 도구·검사 실행과 이름이 다른 실행 파일(…Dev 빌드,
        previous)은 본 프로그램이 켜져 있어도 돈다. */
    bool moreThanOneInstanceAllowed() override
    {
        const auto args = getCommandLineParameterArray();
        const auto name = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFileNameWithoutExtension();

        if (! name.equalsIgnoreCase ("HogyunsVirtualDrum") || hasToolOption (args) || findUnknownOption (args).isNotEmpty())
            return true;

        // 먼저 켜진 쪽이 창을 앞으로 가져올 수 있게 한다. 방금 사용자가 켠 이 프로세스에는 그럴 권한이 있다.
        allowOtherProgramsToComeForward();
        return false;
    }

    void anotherInstanceStarted (const juce::String&) override
    {
        if (mainWindow != nullptr)
            mainWindow->toFront (true);    // 최소화돼 있으면 되살린다
    }

    void initialise (const juce::String&) override
    {
        startuptrace::mark ("main");    // 여기까지: 실행 파일과 DLL 읽기, JUCE 준비
        const auto args = getCommandLineParameterArray();

        // 옵션 이름을 잘못 쓰면 평소 창을 띄우지 않고 끝낸다 (기다리던 스크립트가 창이 닫힐 때까지 멈추지 않게).
        if (const auto unknown = findUnknownOption (args); unknown.isNotEmpty())
        {
            std::fprintf (stderr, "unknown option: %s\n", unknown.toRawUTF8());
            setApplicationReturnValue (1);
            quit();
            return;
        }

        // --theme <id>: 화면 테마(midnight, graphite, light). 주지 않으면 기본 테마이고,
        // 평소처럼 켤 때는 settings.json의 "theme"을 따른다. 글꼴(맑은 고딕)도 여기서 정해진다.
        const auto themeIndex = args.indexOf ("--theme");
        const auto themeArgument = themeIndex >= 0 ? args[themeIndex + 1] : juce::String();
        ui::setTheme (themeArgument.isNotEmpty() ? themeArgument : juce::String (ui::defaultThemeId));
        lookAndFeel = std::make_unique<ui::LookAndFeel>();
        juce::LookAndFeel::setDefaultLookAndFeel (lookAndFeel.get());

        // --keymap <파일>: 저장해 둔 키 배열 대신 이 키 배열을 쓴다.
        if (const auto index = args.indexOf ("--keymap"); index >= 0 && args[index + 1].isNotEmpty())
            keymapFile = resolvePath (args[index + 1]);

        // --loudness <보고서> [--kit <킷 폴더>] [--keymap <파일>] [--match <킷 폴더> | --targets] [--pads <id,id>] [--apply] [--layers] [--no-smooth]:
        // 패드마다 실제로 치는 세기로 쳐서 크기를 재고, 음량을 맞춘다 (LoudnessTool.h). 주지 않으면 지금 고른 킷과 키 배열.
        if (const auto index = args.indexOf ("--loudness"); index >= 0)
        {
            const auto root = findDataRoot();
            juce::var settings;
            juce::JSON::parse (Session::getSettingsFile().loadFileAsString(), settings);

            const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };
            const auto kitFileOf = [&root] (const juce::String& name)
            {
                const auto folder = juce::File::isAbsolutePath (name) ? juce::File (name) : root.getChildFile ("kits").getChildFile (name);
                return folder.getChildFile ("kit.json");
            };

            LoudnessOptions options;
            options.kitFile = kitFileOf (valueOf ("--kit").isNotEmpty() ? valueOf ("--kit") : settings.getProperty ("kit", "default").toString());
            options.keymapFile = keymapFile != juce::File() ? keymapFile
                                                            : root.getChildFile ("keymaps").getChildFile (settings.getProperty ("keymap", "default").toString() + ".json");
            options.referenceKitFile = valueOf ("--match").isNotEmpty() ? kitFileOf (valueOf ("--match")) : juce::File();
            options.useTargets = args.contains ("--targets");
            options.pads = juce::StringArray::fromTokens (valueOf ("--pads"), ",", {});
            options.pads.trim();
            options.pads.removeEmptyStrings();
            options.apply = args.contains ("--apply");
            options.showLayers = args.contains ("--layers");
            options.smoothLayers = ! args.contains ("--no-smooth");
            options.backupsRoot = root.getChildFile ("backups");
            options.dataRoot = root;

            auto ok = false;
            writeReport (args[index + 1], runLoudnessTool (options, ok));
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        // --makescore <보고서> [--log <연주 로그>] [--take <번호>] [--out <악보 파일>] [--all]:
        // 연주 로그의 연주 하나를 악보로 만들어 보고(화면의 [연주 가져오기]와 같은 길) 템포, 음표 수, 애매한 음표 수를 적는다.
        // --take는 그 로그에서 곡에 맞춰 친 연주의 번호(1부터, 주지 않으면 마지막), 로그를 주지 않으면 연주가 있는 가장 최근 것.
        // --out을 주면 악보 파일로 적는다. --all은 로그 폴더의 연주(300타 이상)를 모두 만들어 한 줄씩 적는다.
        if (const auto index = args.indexOf ("--makescore"); index >= 0)
        {
            const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };

            ScoreToolOptions options;
            options.dataRoot = findDataRoot();
            options.logFile = resolvePath (valueOf ("--log"));
            options.out = resolvePath (valueOf ("--out"));
            options.take = valueOf ("--take").getIntValue();
            options.all = args.contains ("--all");

            auto ok = false;
            writeReport (args[index + 1], runScoreTool (options, ok));
            setApplicationReturnValue (ok ? 0 : 1);
            quit();
            return;
        }

        // --scorevideo <보고서> --out <MP4> [--score <demo|악보 파일>] [--track <곡>] [--bars <첫 마디>-<끝 마디>] [--portrait]:
        // 악보를 영상으로 만든다 (악보 화면의 [영상 만들기]와 같은 길: 드럼이 악보대로 치고 그림 위쪽에 악보가 지나간다).
        // --score를 주지 않으면 보기 악보이고 --track의 곡에 이어진다. 마디는 1부터, 주지 않으면 전체. 사용자의 악보 폴더는 읽지 않는다.
        if (const auto index = args.indexOf ("--scorevideo"); index >= 0)
        {
            const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };
            const auto bars = juce::StringArray::fromTokens (valueOf ("--bars"), "-", {});
            const auto firstBar = juce::jmax (1, bars[0].getIntValue());
            const auto lastBar = bars.size() > 1 ? bars[1].getIntValue() : 0;

            makeScoreVideo (args[index + 1], resolvePath (valueOf ("--out")), valueOf ("--score"), resolvePath (valueOf ("--track")),
                            firstBar - 1, lastBar >= firstBar ? lastBar - firstBar + 1 : 0, args.contains ("--portrait"));
            return;
        }

        // --scoresheet <보고서> --out <PDF 또는 PNG 파일> [--score <demo|악보 파일>] [--per-row <한 줄 마디 수>] [--plain]:
        // 악보를 종이 악보로 내보낸다 (악보 화면 ⋯ 메뉴의 [내보내기]와 같은 길). 파일 이름이 .pdf면 PDF, 아니면 쪽마다 PNG 한 장.
        // --score를 주지 않으면 보기 악보. --plain은 음표 머리를 색 없이. 사용자의 악보 폴더와 설정은 읽지 않는다.
        if (const auto index = args.indexOf ("--scoresheet"); index >= 0)
        {
            const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };
            makeScoreSheet (args[index + 1], resolvePath (valueOf ("--out")), valueOf ("--score"), valueOf ("--per-row").getIntValue(), args.contains ("--plain"));
            return;
        }

        // --video <보고서> --out <MP4> [--log <연주 로그>] [--take <번호>] [--from <초>] [--to <초>] [--size <가로x세로>] [--fps <30|60>]:
        // 연주 로그의 한 구간을 영상으로 만든다 (VideoExport.h). --take는 그 로그에서 곡에 맞춰 친 연주의 번호(1부터, 오래된 것부터),
        // --from과 --to는 로그의 시각(t)이다. 로그를 주지 않으면 가장 최근 것.
        if (const auto index = args.indexOf ("--video"); index >= 0)
        {
            const auto root = findDataRoot();
            juce::var settings;
            juce::JSON::parse (Session::getSettingsFile().loadFileAsString(), settings);

            const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };
            const auto reportPath = args[index + 1];
            juce::String note;

            VideoExport::Request request;
            request.dataRoot = root;
            request.fallbackKit = settings.getProperty ("kit", "default").toString();
            request.fallbackKeymap = settings.getProperty ("keymap", "default").toString();
            request.masterGain = static_cast<float> (json::numberOr (settings.getProperty ("masterGain", {}), AudioHost::defaultMasterGain));
            request.trackGain = static_cast<float> (json::numberOr (settings.getProperty ("trackGain", {}), 0.7));
            request.smoothLayers = static_cast<bool> (settings.getProperty ("smoothLayers", true));
            request.showLabels = static_cast<bool> (settings.getProperty ("kitLabels", true));
            request.output = resolvePath (valueOf ("--out"));

            // 드럼 뺀 반주는 원곡의 이름으로 적고, 로그에 적힌 자리에 없으면 반주 폴더에서 찾는다.
            const auto backings = std::make_shared<BackingLibrary> (root);
            request.trackTitle = [backings] (const juce::File& file) { return backings->getOriginalFile (file).getFileNameWithoutExtension(); };
            request.locateTrack = [backings] (const juce::File& file) { return backings->locate (file); };

            if (valueOf ("--log").isNotEmpty())
            {
                request.logFile = resolvePath (valueOf ("--log"));
            }
            else
            {
                // 가장 최근 로그. --take를 주었으면 곡에 맞춰 친 연주가 있는 가장 최근 로그다
                // (마지막 로그는 프로그램을 켜고 몇 번 쳐 본 것뿐일 때가 많다).
                auto logs = root.getChildFile ("logs").findChildFiles (juce::File::findFiles, false, "play-*.jsonl");
                logs.sort();
                request.logFile = logs.isEmpty() ? juce::File() : logs.getLast();

                if (valueOf ("--take").isNotEmpty())
                    for (int i = logs.size(); --i >= 0;)
                        if (! readPracticeTakes (logs[i]).empty())
                        {
                            request.logFile = logs[i];
                            break;
                        }

                note << "log " << request.logFile.getFileName() << "\n";
            }

            if (const auto size = juce::StringArray::fromTokens (valueOf ("--size"), "x", {}); size.size() == 2)
            {
                request.width = size[0].getIntValue();
                request.height = size[1].getIntValue();
            }

            if (valueOf ("--fps").isNotEmpty())
                request.framesPerSecond = valueOf ("--fps").getIntValue();

            if (valueOf ("--take").isNotEmpty())
            {
                const auto takes = readPracticeTakes (request.logFile);
                const auto number = valueOf ("--take").getIntValue();

                if (juce::isPositiveAndBelow (number - 1, static_cast<int> (takes.size())))
                {
                    const auto& take = takes[static_cast<std::size_t> (number - 1)];
                    request.startSeconds = take.logStartSeconds - VideoExport::leadSeconds;
                    request.endSeconds = take.logEndSeconds + VideoExport::tailSeconds;

                    // --song-from <초> --song-to <초>: 그 연주에서 곡의 이 구간만 (연습 기록에서 구간을 골라 만드는 것과 같다)
                    if (valueOf ("--song-from").isNotEmpty() && valueOf ("--song-to").isNotEmpty())
                    {
                        if (logRangeOf (take, valueOf ("--song-from").getDoubleValue(), valueOf ("--song-to").getDoubleValue(), request.startSeconds, request.endSeconds))
                            request.endSeconds += VideoExport::sectionTailSeconds;
                        else
                            note << "nothing was played in that part of the song\n";
                    }
                    note << "take " << number << " of " << static_cast<int> (takes.size()) << ", " << take.numPlayed << " hits\n";
                }
                else
                {
                    // 없는 연주로 시작하면 0초 구간이 되어 엉뚱한 이유("구간이 너무 짧습니다")로 실패한다. 여기서 끝낸다.
                    writeReport (reportPath, note + "FAILED: no take " + juce::String (number) + " (" + juce::String (static_cast<int> (takes.size()))
                                                 + " in the log)\n");
                    setApplicationReturnValue (1);
                    quit();
                    return;
                }
            }
            else
            {
                request.startSeconds = valueOf ("--from").getDoubleValue();
                request.endSeconds = valueOf ("--to").getDoubleValue();
            }

            note << "log t " << juce::String (request.startSeconds, 2) << " .. " << juce::String (request.endSeconds, 2) << "\n";

            videoTool = std::make_unique<VideoExport>();
            videoTool->onFinished = [this, reportPath, note]
            {
                const auto failure = videoTool->getError();
                auto report = note + videoTool->getReport();

                if (failure.isEmpty())
                    report << "file " << juce::String (static_cast<double> (videoTool->getOutput().getSize()) / (1024.0 * 1024.0), 1) << " MB\nALL OK\n";
                else
                    report << "FAILED: " << failure << "\n";

                writeReport (reportPath, report);
                setApplicationReturnValue (failure.isEmpty() ? 0 : 1);
                quit();
            };

            if (request.output == juce::File() || request.output.isDirectory() || ! videoTool->start (request))
            {
                writeReport (reportPath, note + "FAILED: could not start (is --out given, and is it a file name?)\n");
                setApplicationReturnValue (1);
                quit();
                return;
            }

            // 인코더가 멈추면 창 없는 프로세스가 영영 남지 않게, 구간 길이에 맞춘 시간 제한을 둔다 (보통은 구간의 3분의 1쯤 걸린다).
            const auto limitSeconds = 120.0 + 3.0 * juce::jmax (0.0, request.endSeconds - request.startSeconds);

            juce::Timer::callAfterDelay (juce::roundToInt (limitSeconds * 1000.0), [this, reportPath, note, limitSeconds]
            {
                if (videoTool == nullptr || ! videoTool->isRunning())
                    return;

                videoTool->onFinished = nullptr;
                videoTool->cancel();
                writeReport (reportPath, note + "FAILED: TIMEOUT, the video was not made in " + juce::String (juce::roundToInt (limitSeconds)) + " s\n");
                setApplicationReturnValue (1);
                quit();
            });

            return;
        }

        // --coretests <보고서 파일>: 코어 자동 테스트만 돌리고 끝낸다.
        if (const auto index = args.indexOf ("--coretests"); index >= 0)
        {
            std::string log;
            const auto failures = hvd::runCoreTests (log);
            writeReport (args[index + 1], juce::String (log));
            setApplicationReturnValue (failures == 0 ? 0 : 1);
            quit();
            return;
        }

        // --mousecheck <보고서 파일>: 작은 창을 잠깐 띄워, 화면 쪽이 계산한 실제 화소 좌표(입력 스레드가 마우스 클릭을 받을 때 쓴다)가
        // Windows가 알려 주는 좌표와 맞는지 본다. 화면 스레드가 바쁠 때 입력 쪽 클릭 처리가 기다리지 않는지,
        // 팝업 메뉴나 대화 상자가 떠 있으면 입력 스레드에 클릭을 맡기지 않는지도 본다.
        if (const auto index = args.indexOf ("--mousecheck"); index >= 0)
        {
            runMouseCheck (args[index + 1]);
            return;
        }

        // --selftest <보고서 파일> [--pretend-no-device]: 창 없이 킷, 키 처리, 편집, 오디오 장치, 녹음, 반주, 리플레이를 검사하고 끝낸다.
        // 장치는 실제로 돌리지만 무음을 내보내므로 소리는 나지 않는다. 종료 코드: 0 통과, 1 실패,
        // 3 장치를 열지 못해(다른 프로그램이 독점 모드로 쓰는 중 등) 장치가 있어야 하는 검사를 건너뛰고 나머지는 통과.
        // --pretend-no-device는 장치를 연 뒤 바로 닫아 그 건너뛰는 길을 검사한다.
        if (const auto index = args.indexOf ("--selftest"); index >= 0)
        {
            runSelfTest (args[index + 1], args.contains ("--pretend-no-device"));
            return;
        }

        // --screenshot <PNG 파일> [--page play|kit|keys|mixer|track|practice] [--after <ms>] [--press <키,키>]: 화면을 그려 PNG로 저장하고 끝낸다.
        // --after로 찍을 때까지 기다릴 시간을 정한다.
        // --press는 찍기 전에 누를 키 이름이다(예: Pedal1). 주지 않으면 Space, J, D를 누른다.
        // --footswitch는 풋스위치가 꽂혀 있는 것으로 친다. --track <음악>은 그 곡을 반주로 열어 3분의 1쯤에 둔다.
        // --size <가로x세로>는 창 크기(기본 1120x760, 가장 작은 창은 1000x680).
        // --state <상태,상태>는 찍기 전에 만들 화면 상태다: tiles(연주 화면 타일 보기), edit(연주 화면의 배치 편집, 악보 화면의 편집), notice(문제 띠 한 줄), drumless(반주 화면의 [드럼 빼기]),
        // hover(악보를 고치는 중에 마우스를 빈 칸에 올린 모습), loop(--track의 곡에 구간 반복).
        // --score <demo|악보 파일>은 그 악보를 고른다. demo는 보기 악보이고 --track의 곡에 이어진다. 악보 파일은 사본을 쓰고,
        // --track을 주지 않으면 그 악보의 곡을 연다. 주지 않으면 악보가 없는 화면이다 (사용자의 악보 폴더는 읽지 않는다).
        if (const auto index = args.indexOf ("--screenshot"); index >= 0)
        {
            const auto pageIndex = args.indexOf ("--page");
            const auto afterIndex = args.indexOf ("--after");
            const auto pressIndex = args.indexOf ("--press");
            const auto trackIndex = args.indexOf ("--track");
            const auto sizeIndex = args.indexOf ("--size");
            const auto stateIndex = args.indexOf ("--state");
            const auto scoreIndex = args.indexOf ("--score");
            const auto pageName = pageIndex >= 0 ? args[pageIndex + 1] : juce::String ("play");

            screenshotSize = {};
            screenshotStates = stateIndex >= 0 ? juce::StringArray::fromTokens (args[stateIndex + 1], ",", {}) : juce::StringArray();
            screenshotStates.trim();
            screenshotStates.removeEmptyStrings();

            if (const auto size = juce::StringArray::fromTokens (sizeIndex >= 0 ? args[sizeIndex + 1] : juce::String(), "x", {}); size.size() == 2)
                screenshotSize = { size[0].getIntValue(), size[1].getIntValue() };

            std::vector<hvd::KeyCode> pressKeys;

            if (pressIndex >= 0)
                for (const auto& name : juce::StringArray::fromTokens (args[pressIndex + 1], ",", {}))
                    if (const auto key = hvd::keyFromName (name.trim().toStdString()))
                        pressKeys.push_back (*key);

            saveScreenshot (args[index + 1], MainComponent::pageIndexFromName (pageName), afterIndex >= 0 ? args[afterIndex + 1].getIntValue() : 360,
                            pressKeys, args.contains ("--footswitch"), trackIndex >= 0 ? resolvePath (args[trackIndex + 1]) : juce::File(),
                            scoreIndex >= 0 ? args[scoreIndex + 1] : juce::String());
            return;
        }

        if (themeArgument.isEmpty())
        {
            ui::setTheme (savedThemeId());
            lookAndFeel->applyTheme();
        }

        auto foundDataRoot = false;
        MainComponent::Options options;
        options.dataRoot = findDataRoot (&foundDataRoot);
        options.keymapFile = keymapFile;

        // 데이터 폴더를 못 찾았으면(실행 파일을 저장소 밖에 복사해 켬 등) 로그와 백업을 실행 파일 옆에 흩뜨리지 않는다.
        if (foundDataRoot)
        {
            options.playLogFolder = options.dataRoot.getChildFile ("logs");    // 연주 로그. 검사와 도구 실행에서는 남기지 않는다
            options.backupsFolder = options.dataRoot.getChildFile ("backups"); // 킷과 키 배열의 이전 내용. 마찬가지다
            options.startupLogFile = options.playLogFolder.getChildFile ("startup.jsonl");    // 켜지는 데 걸린 시간
        }

        // 킷(샘플 디코드)은 창을 만들고 오디오 장치를 여는 동안 다른 스레드에서 읽어 둔다.
        preloadKit (Session::findSavedKitFile (options.dataRoot));

        startuptrace::mark ("look");
        mainWindow = std::make_unique<MainWindow> (getApplicationName(), options);

        if (! foundDataRoot)
            ui::showMessage (ko ("데이터 폴더 없음"), ko ("킷 폴더(kits/default)를 찾지 못했습니다. 저장소 안의 실행 파일로 켜세요."));
    }

    void shutdown() override
    {
        if (reportWriteFailed)
            setApplicationReturnValue (2);

        mainWindow = nullptr;
        videoTool = nullptr;
        headless = nullptr;
        checkProbe = nullptr;
        checkWindow = nullptr;

        // 화면을 모두 없앤 뒤에 그리기 객체를 내려놓는다.
        juce::LookAndFeel::setDefaultLookAndFeel (nullptr);
        lookAndFeel = nullptr;
    }

    /** 닫기 단추, Alt+F4, 그리고 Windows가 끌 때(로그오프, 업데이트 재시작: WM_QUERYENDSESSION). Windows는 이 함수가
        돌아간 뒤 언제든 프로세스를 끝낼 수 있으므로, 메시지 루프를 기다리지 않고 여기서 창을 바로 닫는다.
        창을 닫으며 창 자리, 미뤄 둔 킷·설정 저장, 연주 로그의 끝, 녹음 중인 WAV가 마무리된다. */
    void systemRequestedQuit() override
    {
        mainWindow = nullptr;
        quit();
    }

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
    static juce::String savedThemeId()
    {
        juce::var parsed;
        const auto file = Session::getSettingsFile();

        if (file.existsAsFile() && juce::JSON::parse (file.loadFileAsString(), parsed).wasOk() && parsed.isObject())
            return parsed["theme"].toString();

        return {};
    }

    /** 보고서를 쓴다. 쓰지 못하면 끝날 때 종료 코드를 2로 한다 (shutdown). */
    static void writeReport (const juce::String& path, const juce::String& text)
    {
        if (path.isNotEmpty() && ! resolvePath (path).replaceWithText (text))
            reportWriteFailed = true;
    }

    static inline bool reportWriteFailed = false;

    MainComponent::Options headlessOptions() const
    {
        MainComponent::Options options;
        options.dataRoot = findDataRoot();
        options.keymapFile = keymapFile;
        options.rememberSettings = false;    // 검사는 사용자의 설정을 읽지도 바꾸지도 않는다
        options.startKeyboard = false;
        return options;
    }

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
    void schedule (const std::shared_ptr<SelfTest>& test, int delayMs, std::function<void (Session&)> action)
    {
        test->steps.push_back ({ delayMs, std::move (action) });

        if (! std::exchange (test->stepsRunning, true))
            runNextStep (test);
    }

    void runNextStep (const std::shared_ptr<SelfTest>& test)
    {
        if (test->steps.empty())
        {
            test->stepsRunning = false;
            return;
        }

        auto step = std::move (test->steps.front());
        test->steps.pop_front();

        juce::Timer::callAfterDelay (step.delayMs, [this, test, action = std::move (step.action)]
        {
            if (headless == nullptr)
                return;

            action (headless->getSession());

            // 단계마다 그때까지의 보고서를 써 둔다. 검사가 멈추거나 죽어도 어디까지 했는지 남는다.
            writeReport (test->reportPath, test->report + "\n(still running)\n");
            runNextStep (test);
        });
    }

    static int totalHits (Session& session)
    {
        auto hits = 0;

        if (const auto* kit = session.getKit())
            for (int pad = 0; pad < static_cast<int> (kit->pads.size()); ++pad)
                hits += static_cast<int> (session.getEngine().getHitCount (pad));

        return hits;
    }

    void runSelfTest (const juce::String& reportPath, bool pretendNoDevice)
    {
        auto test = std::make_shared<SelfTest>();
        test->reportPath = reportPath;
        test->temp = juce::File::getSpecialLocation (juce::File::tempDirectory)
                         .getChildFile ("hvd-selftest-" + juce::String (juce::Time::currentTimeMillis()));
        test->temp.createDirectory();

        // 평소 20초쯤 걸린다. 어느 단계가 끝나지 않으면(영상 인코더가 멈추는 등) 이 시간 뒤에 그때까지의 결과로 맺는다.
        juce::Timer::callAfterDelay (selfTestLimitMs, [this, test]
        {
            if (test->finished)
                return;

            test->report << "\n";
            test->expect (false, "TIMEOUT: the self test did not finish in " + juce::String (selfTestLimitMs / 1000) + " s");
            finishSelfTest (test);
        });

        // 1. 코어 자동 테스트
        std::string coreLog;
        test->ok = hvd::runCoreTests (coreLog) == 0 && test->ok;
        test->report << "[core tests]\n" << juce::String (coreLog) << "\n";

        // 2. 키보드 메시지 처리 규칙
        test->ok = checkKeyboardRules (test->report) && test->ok;
        test->ok = checkMp3Start (test->report) && test->ok;

        // 3. 킷을 장치 없이 재생, 편집용 문서로 고쳐 저장
        auto options = headlessOptions();

        // 사용자가 맞춘 배치가 든 기본 킷과 기본 키 배열은 검사가 읽기만 한다. 끝에서 그대로인지 본다.
        for (const auto& file : { options.dataRoot.getChildFile ("kits").getChildFile ("default").getChildFile ("kit.json"),
                                  options.dataRoot.getChildFile ("keymaps").getChildFile ("default.json") })
            test->untouched.emplace_back (file, file.loadFileAsString());

        // 키 배열은 사용자가 고쳐 쓰는 파일이다. 아래에서 누르는 키들이 무엇을 치는지가 검사와 어긋나지 않도록,
        // 검사는 자기 키 배열을 따로 만들어 쓴다. 실행할 때 --keymap을 주었으면 그 파일의 사본을 쓴다
        // (검사가 키 배열을 고쳐 저장하므로 사용자의 파일은 읽기만 한다).
        if (options.keymapFile != juce::File())
        {
            const auto copy = test->temp.getChildFile ("selftest-keymap.json");
            options.keymapFile.copyFileTo (copy);
            options.keymapFile = copy;
        }
        else
        {
            options.keymapFile = test->temp.getChildFile ("selftest-keymap.json");
            options.keymapFile.replaceWithText (R"({
              "name": "selftest",
              "tempo": 120,
              "beatsPerBar": 4,
              "bindings": [
                {"key": "Space", "pad": "kick", "velocity": 1.0},
                {"key": "KeyS", "pad": "snare", "velocity": 1.0},
                {"key": "KeyJ", "pad": "hihat_closed", "velocity": 0.9},
                {"key": "KeyQ", "pad": "crash1", "velocity": 1.0},
                {"key": "Digit2", "pad": "snare", "velocity": 0.9, "stroke": "repeat", "rate": "1/16", "accentEvery": 4, "softVelocity": 0.6}
              ]
            })");
        }

        options.backingsFolder = test->temp.getChildFile ("backings");    // 사용자의 반주 폴더는 건드리지 않는다
        options.scoresFolder = test->temp.getChildFile ("scores");        // 악보 폴더도
        options.playLogFolder = test->temp.getChildFile ("logs");    // 연주 로그도 임시 폴더에 남겨 끝에서 읽어 본다
        options.backupsFolder = test->temp.getChildFile ("backups"); // 백업도 마찬가지
        const auto kitFile = options.dataRoot.getChildFile ("kits").getChildFile ("default").getChildFile ("kit.json");
        test->ok = checkKitLoading (kitFile, test->temp, test->report) && test->ok;
        test->ok = checkKitOffline (kitFile, test->report) && test->ok;
        test->ok = checkQuietPads (test->temp, test->report) && test->ok;
        test->ok = checkDocuments (options.dataRoot, test->temp, test->report) && test->ok;
        test->ok = checkBackups (test->temp, test->report) && test->ok;
        test->ok = checkBackingLibrary (test->temp, test->report) && test->ok;
        test->ok = checkDrumless (test->temp, test->report) && test->ok;
        test->ok = checkTrackWaveform (test->temp, test->report) && test->ok;
        test->ok = checkScores (test->temp, test->report) && test->ok;

        // 4. 실제 화면 구성 요소로 킷, 키 배열, 오디오 장치를 연다
        headless = std::make_unique<MainComponent> (options);
        auto& session = headless->getSession();

        if (pretendNoDevice)
            session.getAudio().getDeviceManager().closeAudioDevice();

        // 켜지는 시간 기록: 세션이 구간을 순서대로 적었는지 (오디오 → 킷 → 화면)
        {
            juce::StringArray names;
            auto inOrder = true;
            auto last = 0.0;

            for (const auto& mark : startuptrace::marks())
            {
                names.add (juce::String (mark.name));
                inOrder = inOrder && mark.ms >= last;
                last = mark.ms;
            }

            test->report << "\n[startup]\n";

            for (const auto& mark : startuptrace::marks())
                test->report << juce::String (mark.name).paddedRight (' ', 8) << juce::String (mark.ms, 1).paddedLeft (' ', 8) << " ms\n";

            test->expect (inOrder && names.indexOf ("audio") >= 0 && names.indexOf ("audio") < names.indexOf ("kit") && names.indexOf ("kit") < names.indexOf ("pages"),
                          "startup phases are timed in order");
            test->expect (session.getStartupLogFile() == juce::File(), "a test run leaves no startup log");
        }

        test->report << "\n[kit and keymap]\ndata root: " << options.dataRoot.getFullPathName() << "\n";

        if (const auto* kit = session.getKit())
        {
            const auto& stats = session.getKitStats();
            test->report << "kit: " << fromUtf8 (kit->name) << "\n"
                         << "license: " << fromUtf8 (kit->license) << "\n"
                         << "pads: " << static_cast<int> (kit->pads.size()) << ", samples: " << stats.numSamples
                         << ", total " << juce::String (stats.totalSeconds, 1) << " s, "
                         << juce::String (static_cast<double> (stats.memoryBytes) / 1.0e6, 1) << " MB in memory\n"
                         << "leading silence trimmed: " << juce::String (stats.averageTrimMs, 2) << " ms on average\n";

            // 세기 레이어의 경계를 잇는 데 쓸 크기를 샘플을 읽을 때 재 둔다.
            auto layers = 0, measured = 0;

            for (const auto& pad : kit->pads)
                for (const auto& layer : pad.layers)
                    measured += (++layers, layer.measured ? 1 : 0);

            test->report << "layers with a loudness: " << measured << " of " << layers << "\n";

            if (measured != layers)
            {
                test->ok = false;
                test->report << "FAILED: some layers have no loudness\n";
            }
        }
        else
        {
            test->ok = false;
            test->report << "FAILED: no kit\n";
        }

        // 같은 킷을 다시 읽는 데 걸리는 시간. 그동안 화면이 멈춘다 (킷 파일을 밖에서 고쳤을 때, 킷 화면에서 소리를 바꿀 때).
        const auto reloadStart = juce::Time::getMillisecondCounterHiRes();
        session.reloadKit();
        test->report << "kit reload in the session: " << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - reloadStart) << " ms\n";

        for (const auto& message : session.getMessages())
            test->report << "message: " << message << "\n";

        test->ok = session.getMessages().isEmpty() && test->ok;

        // 모든 화면을 한 번씩 만들어 그려 본다 (그리다가 죽는 일이 없는지).
        for (int page = 0; page < MainComponent::numPages; ++page)
        {
            headless->showPage (page);
            const auto image = headless->createComponentSnapshot (headless->getLocalBounds(), true, 1.0f);
            test->ok = image.isValid() && test->ok;
        }

        headless->showPage (0);
        test->report << "pages drawn: " << MainComponent::numPages << "\n";

        // 키 지정을 기다리는 채로 키 배열 화면을 떠나면 그만둔다. 그대로 두면 다른 화면에서 누른 키가 키 배열에 더해진다.
        headless->showPage (MainComponent::pageIndexFromName ("keys"));
        session.armKeyCapture ([] (hvd::KeyCode) {});
        headless->showPage (0);
        test->expect (! session.isKeyCaptureArmed(), "leaving the keys page stops waiting for a key");
        session.cancelKeyCapture();
        test->ok = checkPageRebuilds (*headless, test->temp, test->report) && test->ok;

        // 5. Raw Input 등록이 되는지 (받은 키는 버린다)
        const auto registered = session.getKeyboard().start ([] (hvd::KeyCode, bool) {});
        session.getKeyboard().stop();
        test->ok = registered && test->ok;
        test->report << "\n[raw input]\nregistration: " << (registered ? "ok" : "FAILED") << "\n";
        test->ok = checkMouseListening (test->report) && test->ok;

        // Windows 접근성 단축키(고정 키 등)를 드럼 창이 앞에 있는 동안 끄고 되돌린다. 사용자 설정에는 적지 않는다.
        {
            const auto before = accessibilitykeys::currentFlags();
            const auto saved = accessibilitykeys::savedFlags();
            accessibilitykeys::suppressShortcuts (true);
            accessibilitykeys::suppressShortcuts (true);    // 두 번 불러도 끄기 전 값을 잃지 않는다
            const auto off = accessibilitykeys::areShortcutsOff();
            const auto savedWhileOff = accessibilitykeys::savedFlags();
            accessibilitykeys::suppressShortcuts (false);

            test->expect (off, "accessibility shortcuts are off while the drum window is in front");
            test->expect (savedWhileOff == saved, "turning them off is not written to the user's settings");
            test->expect (accessibilitykeys::currentFlags() == before, "they come back as they were");
        }

        // 장치를 열지 못했으면(다른 프로그램이 독점 모드로 쓰는 중 등) 소리가 나야 하는 6~13단계는 돌리지 않는다.
        // 코드의 실패와 섞이지 않게 건너뛴 것으로 따로 적고 종료 코드도 3으로 가른다.
        if (! session.getAudio().getStatus().open)
        {
            test->deviceSkipped = true;
            test->report << "\n[audio device]\nSKIPPED: the output device is not open"
                         << (session.getAudioError().isNotEmpty() ? " (" + session.getAudioError() + ")" : juce::String()) << "\n";
            finishSelfTest (test);
            return;
        }

        // 6. 실제 장치로 키 → 소리. 장치에는 무음을 내보내고, 그 앞 단계의 소리 크기를 잰다.
        //    동시에 WAV 녹음과 연주 기록도 돌린다.
        schedule (test, 300, [test] (Session& s)
        {
            s.getAudio().setOutputMuted (true);
            s.getAudio().resetCounters();
            s.startTake();
            test->expect (s.getAudio().startRecording (test->temp.getChildFile ("recording.wav"), true).isEmpty(), "recording started");
        });

        // 킥, 스네어, 하이햇, 크래시 키를 순서대로 눌러 본다.
        const hvd::KeyCode keys[] = { 0x39 /* Space */, 0x1f /* S */, 0x24 /* J */, 0x1f, 0x39, 0x1f, 0x24, 0x10 /* Q */ };

        for (const auto key : keys)
            schedule (test, 140, [key] (Session& s) { s.handleKey (key, true); s.handleKey (key, false); });

        // 이어서 반복 키(스네어 16분음표)를 0.5초 동안 누르고 있다가 뗀다. 템포 120에서 네댓 번 울려야 한다.
        constexpr hvd::KeyCode repeatKey = 0x03;    // Digit2
        schedule (test, 340, [] (Session& s) { s.handleKey (repeatKey, true); });
        schedule (test, 500, [] (Session& s) { s.handleKey (repeatKey, false); });

        schedule (test, 700, [test] (Session& s)
        {
            s.poll();
            s.stopTake();
            const auto readWhileOpen = measureAudioFile (test->temp.getChildFile ("recording.wav")).first;    // 녹음 중에도 머리의 길이를 고쳐 둔다
            s.getAudio().stopRecording();

            auto& audio = s.getAudio();
            const auto peak = audio.getMaxPeak();
            const auto hits = totalHits (s);
            const auto repeats = hits - 8;
            test->takeHits = s.getTakeHitCount();

            test->report << "\n[audio device]\n" << audio.describe() << "\n"
                         << "callbacks: " << audio.getCallbackCount()
                         << ", late callbacks: " << audio.getLateCallbackCount()
                         << ", single hits: 8, repeat hits while held 0.5 s: " << repeats
                         << ", output peak before muting: " << juce::String (juce::Decibels::gainToDecibels (peak), 1) << " dB"
                         << ", dropped commands: " << static_cast<int> (s.getEngine().getDroppedCommandCount())
                         << ", stolen voices: " << static_cast<int> (s.getEngine().getStolenVoiceCount()) << "\n";

            // 단타 8번에 반복 타격 3~6번. 반복은 키를 뗀 뒤에 멈춰 있어야 한다.
            test->expect (audio.getStatus().open && audio.getCallbackCount() > 0, "device is running");
            test->expect (peak > 0.01f, "drums reached the output stage");
            // 여기까지는 드럼만 냈다(반주와 메트로놈 없음). 리미터가 걸려 있으면 천장을 넘지 않는다.
            test->expect (peak <= hvd::PeakLimiter::ceiling + 0.001f, "drum limiter keeps the drums under the ceiling");
            test->expect (repeats >= 3 && repeats <= 6, "repeat key played 3 to 6 hits");
            test->expect (s.getEngine().getActiveRunnerCount() == 0, "repeat stopped after key up");

            test->report << "\n[recording and take]\n";
            const auto [seconds, recordedPeak] = measureAudioFile (test->temp.getChildFile ("recording.wav"));
            test->report << "recorded " << juce::String (seconds, 2) << " s, peak "
                         << juce::String (juce::Decibels::gainToDecibels (recordedPeak), 1) << " dB\n";
            test->expect (seconds > 1.5 && recordedPeak > 0.01f, "WAV recording contains the drums");
            test->report << "read while recording: " << juce::String (readWhileOpen, 2) << " s\n";
            test->expect (readWhileOpen >= 1.0 && readWhileOpen <= seconds, "a recording in progress reads back up to the last second");
            test->expect (s.getAudio().getDroppedSeconds() == 0.0, "nothing was dropped from the recording");
            test->expect (test->takeHits == hits, "take recorded every hit");

            // 7. 반주: 사인파 파일을 만들어 열고 재생한다.
            test->report << "\n[backing track]\n";
            const auto trackFile = test->temp.getChildFile ("track.wav");
            test->expect (writeSineWav (trackFile, 3.0, 44100.0) && s.loadTrack (trackFile).isEmpty(), "track loaded");
            audio.resetCounters();
            s.getTrack().setSpeed (0.5f);
            s.getTrack().setPlaying (true);
            test->trackStartMs = juce::Time::getMillisecondCounterHiRes();

            // 로그 파일이 생기기 전에 튼 반주는 처음 칠 때 튼 때의 시각으로 적혀야 한다. 검사의 로그는 이미 파일이 있어
            // 로그를 하나 따로 돌린다. 재생 요청을 오디오 스레드가 받은 뒤에 한 번 더 살핀다.
            test->earlyLog = std::make_unique<SessionLog> (s, s.getEngine(), s.getTrack(), s.getAudio());
            test->earlyLog->start (test->temp.getChildFile ("early log"));
            test->earlyLog->logSituation();

            juce::Timer::callAfterDelay (150, [test]
            {
                if (test->earlyLog != nullptr)
                    test->earlyLog->logSituation();
            });
        });

        schedule (test, 600, [test] (Session& s)
        {
            const auto position = s.getTrack().getPosition();
            const auto peak = s.getAudio().getMaxPeak();
            const auto elapsed = (juce::Time::getMillisecondCounterHiRes() - test->trackStartMs) / 1000.0;
            test->report << "after " << juce::String (elapsed, 2) << " s at half speed: position " << juce::String (position, 2) << " s, peak "
                         << juce::String (juce::Decibels::gainToDecibels (peak), 1) << " dB\n";
            test->expect (position > 0.5 * elapsed - 0.1 && position < 0.5 * elapsed + 0.05, "track advanced at half speed");
            test->expect (peak > 0.05f, "track reached the output stage");

            // 0.6초째에 처음 친다. 재생 줄에서 이어 간 곡 위치가 지금의 위치와 맞아야 한다
            // (로그는 0.03초 넘게 어긋나야 이동으로 적는다).
            if (auto& early = test->earlyLog; early != nullptr)
            {
                early->logSituation();
                const auto sync = s.getAudio().getTrackSync();
                const auto now = sync.positionAt (s.getEngine().getClock(), s.getEngine().getSampleRate());
                early->writePlay (early->beginLine ("hit").text ("pad", "kick").number ("v", 1.0, 3).text ("src", "key"));
                early->stop();
                early = nullptr;

                juce::StringArray lines;
                const auto files = test->temp.getChildFile ("early log").findChildFiles (juce::File::findFiles, false, "*.jsonl");

                if (files.size() == 1)
                    lines.addLines (files[0].loadFileAsString());

                juce::var start, opened, played;

                for (const auto& line : lines)
                {
                    const auto parsed = juce::JSON::parse (line);
                    const auto event = parsed["e"].toString();

                    if (event == "start" && start.isVoid())
                        start = parsed;
                    else if (event == "track" && opened.isVoid())
                        opened = parsed;
                    else if (event == "play" && played.isVoid() && ! opened.isVoid())
                        played = parsed;
                }

                const auto startT = static_cast<double> (start["t"]);
                const auto playT = static_cast<double> (played["t"]);
                const auto song = static_cast<double> (played["song"]) + static_cast<double> (played["speed"]) * (startT - playT);
                test->report << "first hit after the track played: play line " << juce::String (startT - playT, 3) << " s earlier, song "
                             << juce::String (song, 3) << " s at the first hit (track " << juce::String (now, 3) << " s)\n";
                test->expect (static_cast<int> (start["version"]) >= 2 && ! played.isVoid() && static_cast<double> (opened["t"]) <= playT
                                  && startT - playT > 0.3 && std::abs (song - now) < 0.03 && sync.active,
                              "a track played before the log file is written at the time it played");
            }

            // 반주 화면과 연주 화면의 반주 줄이 함께 쓰는 동작. 반복 구간은 재생기의 값 하나만 본다.
            test->expect (transport::hasTrack (s) && transport::playText (s) == ko ("멈춤"), "the track strip sees a playing track");
            s.getTrack().setLoop (1.0, 2.0, true);
            test->expect (s.getTrack().isLoopEnabled() && s.getTrack().getLoopStart() == 1.0 && s.getTrack().getLoopEnd() == 2.0,
                          "the player keeps the loop for every screen");

            // 속도 올리기: 정한 시작 속도에서 시작하고, 아직 친 것이 없어 박자를 잴 수 없다.
            // 켜 둔 동안 손으로 바꾼 속도는 이어 받고, 구간을 끄면 그만둔다.
            auto& trainer = s.getLoopTrainer();
            const auto savedSettings = trainer.getSettings();
            auto settings = savedSettings;
            settings.startPercent = 60;
            trainer.setSettings (settings);
            test->expect (trainer.start (s.getTrackFile()) && trainer.isOn() && std::abs (s.getTrack().getSpeed() - 0.6f) < 0.01f && ! trainer.hasTiming(),
                          "speed trainer starts at the chosen speed");
            s.getTrack().setSpeed (0.8f);
            trainer.update (s.getTrackFile());
            test->expect (std::abs (trainer.getRule().speed - 0.8f) < 0.01f, "speed trainer follows a speed changed by hand");
            checkTrainerLaps (*test, s);
            trainer.setSettings (savedSettings);
            s.getTrack().setLoop (1.0, 2.0, false);
            trainer.update (s.getTrackFile());
            test->expect (! trainer.isOn(), "speed trainer stops when the loop is turned off");

            transport::togglePlay (s);
            test->expect (! s.getTrack().isPlaying() && transport::playText (s) == ko ("재생"), "the strip stops the track");
            s.unloadTrack();
            test->expect (! transport::hasTrack (s), "the strip sees the track closed");

            // 8. 연주 기록을 MIDI로 내보내고 다시 읽은 뒤, 엔진으로 다시 친다.
            test->report << "\n[midi and replay]\n";
            const auto midiFile = test->temp.getChildFile ("take.mid");
            test->expect (s.exportTakeAsMidi (midiFile).isEmpty() && midiFile.getSize() > 0, "take exported as MIDI");
            test->expect (s.importTakeFromMidi (midiFile).isEmpty() && s.getTakeHitCount() == test->takeHits, "MIDI import gives the same hits");

            s.poll();
            test->hitsBeforeReplay = totalHits (s);
            s.playTake();
            test->expect (s.isTakePlaying(), "replay started");
        });

        // 기록은 2초 남짓이다. 넉넉히 기다린 뒤 다 쳤는지 본다.
        schedule (test, 3600, [test] (Session& s)
        {
            s.poll();
            const auto replayed = totalHits (s) - test->hitsBeforeReplay;
            test->report << "replayed hits: " << replayed << " of " << test->takeHits << "\n";
            test->expect (replayed == test->takeHits, "replay played every hit");
            test->expect (! s.isTakePlaying(), "replay finished");

            // 9. 곡에 타격 놓기: 곡을 틀어 두고, 프로그램이 대신 치는 타격을 곡의 정한 자리에 울리게 시각을 정해 넘긴다.
            //    연주 로그에 그 자리가 곡 위치로 적혀야 한다.
            test->report << "\n[hits on a song]\n";
            test->song = test->temp.getChildFile ("music").getChildFile ("test song.wav");
            test->song.getParentDirectory().createDirectory();
            test->expect (writeSineWav (test->song, 12.0, 44100.0) && s.loadTrack (test->song).isEmpty(), "song loaded");
            s.getTrack().setSpeed (1.0f);
            s.getTrack().setPlaying (true);
        });

        // 오디오 스레드가 재생을 받아들인 뒤에 넘긴다. 그 전의 곡 위치는 요청 전의 옛 자리다.
        schedule (test, 400, [test] (Session& s)
        {
            auto& engine = s.getEngine();
            const auto sync = s.getAudio().getTrackSync();
            const auto rate = engine.getSampleRate();
            const auto clock = engine.getClock();
            const auto now = sync.positionAt (clock, rate);
            const auto* kit = s.getKit();
            const auto pad = kit != nullptr ? kit->findPad ("snare") : -1;

            test->expect (sync.active && sync.reflects (s.getTrack().getRequestSerial()) && pad >= 0, "the song is playing");
            test->hitsBeforeSong = totalHits (s);

            // 0.3초 뒤부터 0.2초마다 여덟 번
            for (int i = 0; i < 8 && pad >= 0; ++i)
            {
                const auto place = now + 0.3 + 0.2 * i;

                hvd::EngineCommand command;
                command.type = hvd::EngineCommand::Type::hitAt;
                command.pad = static_cast<std::uint16_t> (pad);
                command.velocity = 0.8f;
                command.time = clock + static_cast<std::uint64_t> (std::llround ((place - now) * rate));
                command.origin.source = hvd::HitSource::autoplay;

                if (engine.postFromControl (command))
                    test->songHits.push_back (place);
            }
        });

        schedule (test, 2300, [this, test] (Session& session)
        {
            session.poll();
            const auto played = totalHits (session) - test->hitsBeforeSong;
            test->report << "hits placed on the song: " << played << " of " << static_cast<int> (test->songHits.size())
                         << ", song at " << juce::String (session.getTrack().getPosition(), 2) << " s\n";
            test->expect (test->songHits.size() == 8 && played == 8, "hits handed over with a time were played while the song ran");
            test->expect (session.getTrack().isPlaying() && session.getTrack().getPosition() > 2.0, "the song kept playing");
            session.getTrack().setPlaying (false);
            test->expect (session.getAudio().getLateCallbackCount() < 5, "almost no late audio callbacks");

            // 10. 연주 로그: 지금까지 한 것이 파일에 제대로 적혔는지 읽어 본다.
            session.poll();
            session.flushPlayLog();
            test->ok = checkPlayLog (test->temp.getChildFile ("logs"), test->takeHits, test->songHits, test->report) && test->ok;

            // 11. 백업과 되돌리기
            test->ok = checkBackupRoundTrip (session, test->report) && test->ok;

            // 고쳤다고 알려 두면 다음 poll()이 마우스를 놓은 뒤에 저장한다 (창이 없으니 단추는 떨어져 있다).
            session.getKeymapDocument().setBindingProperty (0, "note", "saved after release");
            session.markKeymapEdited();
            session.poll();
            test->expect (session.getKeymapFile().loadFileAsString().contains ("saved after release"), "a marked keymap edit is saved by poll");

            // 12. 연습 기록: 로그에서 연주를 읽어 박자를 재고, 화면이 그것을 보여 주는지.
            //     로그에는 템포 120, 첫 박이 1초인 곡에 맞춰 친 것을 적는다. 화면은 친 것에서 박 격자를 찾아 잰다.
            const hvd::TempoMap grid (120.0, 1.0);
            constexpr double songLength = 40.0;
            auto& practice = dynamic_cast<PracticePage&> (headless->getPage (MainComponent::pageIndexFromName ("practice")));
            test->ok = checkPracticeLog (test->temp.getChildFile ("logs"), test->song, grid, songLength, test->report) && test->ok;
            test->ok = checkPracticeLogGenerated (test->temp.getChildFile ("logs-v3"), test->song, grid, songLength, test->report) && test->ok;
            test->ok = checkProblemText (test->temp, test->report) && test->ok;
            test->ok = checkPracticeSeeks (test->temp.getChildFile ("seek logs"), test->report) && test->ok;
            test->ok = checkSettingsFile (test->temp.getChildFile ("settings"), test->report) && test->ok;
            test->ok = checkDialogKeys (test->report) && test->ok;
            headless->showPage (MainComponent::pageIndexFromName ("practice"));
            test->expect (practice.getNumTakes() == 2, "practice page lists the takes found in the log folder");
            test->expect (headless->createComponentSnapshot (headless->getLocalBounds(), true, 1.0f).isValid(), "practice page draws a take");

            // 흐름 그래프에서 구간을 고르면 버튼이 구간 영상으로 바뀌고, 그 구간의 로그 시각이 나온다. Esc로 푼다.
            double sectionStart = 0.0, sectionEnd = 0.0;
            test->expect (practice.selectSections (0, 1, sectionStart, sectionEnd) && sectionEnd > sectionStart, "sections picked in the flow chart map to the log");
            practice.tick();
            const auto pickedText = practice.getVideoButtonText();
            test->expect (headless->createComponentSnapshot (headless->getLocalBounds(), true, 1.0f).isValid(), "practice page draws the picked sections");
            test->expect (practice.escapePressed(), "escape clears the picked sections");
            practice.tick();
            test->expect (pickedText != practice.getVideoButtonText(), "the video button tells a section clip from the whole take");

            // 13. 영상 만들기: 로그의 첫 연주 3초를 영상으로 만들어 본다 (로그 읽기, 소리 다시 내기, 그림, MP4 쓰기).
            // 이 검사가 남긴 로그에서 첫 타격을 찾아 그 앞뒤를 쓴다.
            auto firstHit = -1.0;
            juce::StringArray logLines;
            logLines.addLines (session.getPlayLogFile().loadFileAsString());

            for (const auto& line : logLines)
            {
                juce::var parsed;

                if (line.contains ("\"e\":\"hit\"") && juce::JSON::parse (line, parsed).wasOk())
                {
                    firstHit = static_cast<double> (parsed["t"]);
                    break;
                }
            }

            if (firstHit < 0.0)
            {
                test->expect (false, "a hit in the log to make a video of");
                finishSelfTest (test);
                return;
            }

            const auto videoFile = test->temp.getChildFile ("take.mp4");
            test->videoStart = firstHit - 0.5;
            test->expect (session.startVideo (session.getPlayLogFile(), test->videoStart, test->videoStart + 3.0, "selftest", videoFile).isEmpty(),
                          "video export started");
            waitForVideo (test, videoFile, 0);
        });

        // 리플레이는 화면 타이머가 돌아야 진행된다 (Session::poll). 창이 없어도 MainComponent의 타이머는 돈다.
    }

    /** 속도 올리기는 반주기가 이음매를 낸 바퀴로 센다. 이음매 뒤의 타격은 다음 바퀴로 간다. 스무 번 친 것으로는 박 격자를
        찾지 못해, 여덟 번 이상 친 바퀴 둘마다 속도를 올린다. 반주가 재생 중이고 속도 올리기가 켜져 있을 때 부른다. */
    static void checkTrainerLaps (SelfTest& test, Session& s)
    {
        auto& trainer = s.getLoopTrainer();
        const auto* kit = s.getKit();
        const auto pad = kit != nullptr ? kit->findPad ("snare") : -1;
        const auto speedBefore = trainer.getRule().speed;
        const auto lap = s.getTrack().getLapCount();

        hvd::HitEvent event;
        event.pad = static_cast<std::uint16_t> (juce::jmax (0, pad));
        event.velocity = 0.8f;
        event.origin.source = hvd::HitSource::mouse;

        if (kit != nullptr && pad >= 0)
            for (int i = 0; i < 20; ++i)
                trainer.addHit (event, *kit, 1.0 + 0.05 * i, lap + (i < 10 ? 0u : 1u));    // 열한 번째부터 다음 바퀴

        const auto afterOneLap = trainer.getRule().speed;
        trainer.reachLap (lap + 2);
        test.expect (pad >= 0 && afterOneLap == speedBefore && trainer.getRule().speed > speedBefore + 0.01f,
                     "speed trainer counts the laps the player turned");

        s.getTrack().setSpeed (speedBefore);    // 뒤 검사가 보던 속도로 되돌린다
        trainer.update (s.getTrackFile());
    }

    /** 영상의 [세로]는 반주·녹음 화면과 연습 기록 화면에 하나씩 있다. 한쪽에서 바꾸면 다른 쪽도 그 화면을 볼 때 따라간다. */
    void checkPortraitToggles (SelfTest& test)
    {
        auto& session = headless->getSession();
        auto& trackPage = headless->getPage (MainComponent::pageIndexFromName ("track"));
        auto& practicePage = headless->getPage (MainComponent::pageIndexFromName ("practice"));
        test.report << "\n[portrait toggles]\n";

        const auto toggleOf = [] (juce::Component& page) -> juce::ToggleButton*
        {
            for (auto* child : page.getChildren())
                if (auto* toggle = dynamic_cast<juce::ToggleButton*> (child); toggle != nullptr && toggle->getButtonText() == ko ("세로"))
                    return toggle;

            return nullptr;
        };

        auto* onTrack = toggleOf (trackPage);
        auto* onPractice = toggleOf (practicePage);

        if (onTrack == nullptr || onPractice == nullptr)
        {
            test.expect (false, "both pages have a portrait toggle");
            return;
        }

        const auto before = static_cast<bool> (session.getSetting ("videoPortrait", false));

        // 사용자가 누른 것처럼: 체크를 바꾸고 누름 처리를 부른다.
        const auto click = [] (juce::ToggleButton& toggle)
        {
            toggle.setToggleState (! toggle.getToggleState(), juce::dontSendNotification);
            toggle.onClick();
        };

        headless->showPage (MainComponent::pageIndexFromName ("track"));
        click (*onTrack);
        headless->showPage (MainComponent::pageIndexFromName ("practice"));
        practicePage.tick();
        test.expect (onPractice->getToggleState() == ! before, "the practice page follows a portrait change made on the track page");

        click (*onPractice);
        headless->showPage (MainComponent::pageIndexFromName ("track"));
        trackPage.tick();
        test.expect (onTrack->getToggleState() == before, "the track page follows a portrait change made on the practice page");

        session.setSetting ("videoPortrait", before);    // 검사가 바꾼 설정을 되돌린다
    }

    /** 영상이 다 만들어지면 파일을 확인하고, 다음 영상을 만들거나 검사를 맺는다.
        stage 0: 첫 연주, 1: 같은 구간을 세로로, 2와 3: 곡을 틀어 둔 채 처음 친 옛 로그와 새 로그 */
    void waitForVideo (const std::shared_ptr<SelfTest>& test, const juce::File& videoFile, int stage)
    {
        juce::Timer::callAfterDelay (50, [this, test, videoFile, stage]
        {
            if (headless == nullptr)
                return;

            auto& session = headless->getSession();

            if (session.isMakingVideo() && ++test->videoWaits < maxVideoWaits)
            {
                waitForVideo (test, videoFile, stage);
                return;
            }

            if (std::exchange (test->videoWaits, 0) >= maxVideoWaits)
            {
                session.cancelVideo();
                test->expect (false, "TIMEOUT: a video was not made in " + juce::String (maxVideoWaits / 20) + " s");
                finishSelfTest (test);
                return;
            }

            char head[8] {};

            if (juce::FileInputStream stream (videoFile); stream.openedOk())
                stream.read (head, 8);

            const char* const names[] = { "video export finished", "portrait video export finished", "video of an old log finished",
                                          "video of a new log finished", "video of a score finished" };
            test->report << "video: " << (session.didVideoFail() ? session.getVideoMessage() : juce::String ("made")) << ", "
                         << videoFile.getSize() / 1024 << " KB\n";
            test->expect (! session.didVideoFail() && session.getVideoMessage().isNotEmpty(), names[juce::jlimit (0, 4, stage)]);
            test->expect (videoFile.getSize() > 20 * 1024 && juce::String (head + 4, 4) == "ftyp", "the video is an MP4 file");

            // 드럼 그림은 화면 배율처럼 키워 그린다 (이름표가 영상 크기에 맞게 커진다). 세로 영상은 드럼이 높이의 38% 넘게 찬다
            // (기본 킷에서 앞뒤를 벌리기 전 3분의 1쯤, 벌린 뒤 42%).
            if (stage <= 1)
            {
                const auto note = session.getVideoReport().fromFirstOccurrenceOf ("kit drawn at ", false, false);
                const auto filling = note.fromFirstOccurrenceOf ("filling ", false, false).getIntValue();
                test->report << "kit drawn at " << note.upToFirstOccurrenceOf ("\n", false, false) << "\n";

                if (stage == 0)
                    test->expect (note.startsWith ("1.50x"), "a 1080p video draws the kit one and a half times the screen size");
                else
                    test->expect (note.startsWith ("2.00x") && filling >= 38,"a portrait video draws the kit twice the screen size and fills more of the height");
            }

            if (stage == 0)
            {
                // 같은 구간을 세로 영상으로 한 번 더 (세로 배치로 그리는 길).
                const auto tall = test->temp.getChildFile ("take-portrait.mp4");
                test->portraitBefore = session.getSetting ("videoPortrait", false);
                session.setSetting ("videoPortrait", true);
                test->expect (session.startVideo (session.getPlayLogFile(), test->videoStart, test->videoStart + 2.0, "selftest", tall).isEmpty(),
                              "portrait video export started");
                waitForVideo (test, tall, 1);
                return;
            }

            if (stage == 1)
                session.setSetting ("videoPortrait", test->portraitBefore);    // 검사가 바꾼 설정을 되돌린다

            if (stage == 2 || stage == 3)
            {
                // 보고서의 "track sync within 0.01 ms", "backing played 2.11 s"를 읽는다.
                const auto videoReport = session.getVideoReport();
                const auto backing = videoReport.fromFirstOccurrenceOf ("backing played ", false, false).getDoubleValue();
                const auto syncMs = videoReport.fromFirstOccurrenceOf ("track sync within ", false, false).getDoubleValue();
                const auto expected = stage == 2 ? 2.11 : 1.10;
                test->report << (stage == 2 ? "old" : "new") << " log: backing played " << juce::String (backing, 2) << " s of "
                             << juce::String (expected, 2) << " s, track sync within " << juce::String (syncMs, 2) << " ms\n";

                if (stage == 2)
                    test->expect (backing > 2.0 && syncMs < 5.0, "the backing of an old log plays from the start of the clip");
                else
                    test->expect (std::abs (backing - expected) < 0.05 && syncMs < 5.0,
                                  "the backing of a new log starts when the track was played, read from the backings folder");
            }

            if (stage == 1 || stage == 2)
            {
                // 곡을 틀어 둔 채 처음 친 로그. 첫 타격(199.99초) 1.5초 앞부터 만든다.
                // stage 1: 2026-12-02 전의 로그(version 1). 곡을 연 줄이 재생 줄보다 몇 ms 늦고, 재생 줄은 첫 타격 때의 것이다.
                //          언제 틀었는지 몰라 그 전에도 곡이 흘렀다고 보고 구간 처음부터 깐다.
                // stage 2: version 2. 재생 줄이 튼 때(199.5초)의 것이라 거기서부터 깐다.
                //          곡은 드럼 뺀 반주다. 로그에는 옛 자리(charts 폴더)로 적혀 있고 파일은 반주 폴더에 있다.
                const auto old = stage == 1;
                const auto folder = test->temp.getChildFile (old ? "old log" : "new log");
                const auto song = folder.getChildFile ("log song.wav");
                const auto log = folder.getChildFile ("play.jsonl");
                const auto backing = session.getBackings().getFolder().getChildFile ("0123abcd.backing.ogg");
                const auto logged = old ? song : test->temp.getChildFile ("charts").getChildFile (backing.getFileName());
                folder.createDirectory();
                backing.getParentDirectory().createDirectory();

                juce::StringArray lines;
                lines.add (PlayLog::Line (200.0, "start").integer ("version", old ? 1 : 2).text ("time", "2026-12-01T21:00:00.000+09:00").toString());
                lines.add (PlayLog::Line (200.0, "kit").text ("folder", "default").toString());
                lines.add (PlayLog::Line (200.0, "tempo").number ("bpm", 120.0, 2).integer ("beatsPerBar", 4).flag ("metronome", false).toString());
                lines.add (PlayLog::Line (old ? 200.003 : 199.5, "track").text ("file", logged.getFullPathName()).number ("length", 12.0, 3).toString());
                lines.add (PlayLog::Line (old ? 199.997 : 199.5, "play").number ("song", old ? 5.0 : 4.5, 4).number ("speed", 1.0, 3).toString());

                for (int i = 0; i < 4; ++i)
                    lines.add (PlayLog::Line (199.99 + 0.5 * i, "hit").text ("pad", i % 2 == 0 ? "snare" : "kick").number ("v", 0.9, 3)
                                                                       .text ("src", "key").number ("song", 4.993 + 0.5 * i, 4).toString());

                const auto clip = test->temp.getChildFile (old ? "old-log.mp4" : "new-log.mp4");
                test->expect (writeSineWav (song, 12.0, 44100.0) && (old || writeAsOgg (song, backing))
                                  && log.replaceWithText (lines.joinIntoString ("\n") + "\n")
                                  && session.startVideo (log, 199.99 - VideoExport::leadSeconds, 200.6, "selftest", clip).isEmpty(),
                              old ? "video of an old log started" : "video of a new log started");
                waitForVideo (test, clip, stage + 1);
                return;
            }

            if (stage == 3)
            {
                // 악보 영상: 보기 악보의 첫 두 마디(곡의 2초 ~ 6초)를 곡과 함께. 앞에 1.5초, 뒤에 1초가 붙어 6.5초다.
                // 드럼은 악보의 음표대로 치고, 그림 위쪽에 악보 두 줄이 놓인다.
                const auto clip = test->temp.getChildFile ("score.mp4");

                test->expect (session.addScore (makeDemoScore (test->song), "video").isEmpty()
                                  && session.startScoreVideo (0, 2, clip).isEmpty() && session.isMakingVideo(),
                              "video of a score started");
                waitForVideo (test, clip, 4);
                return;
            }

            if (stage == 4)
            {
                const auto videoReport = session.getVideoReport();
                const auto hits = videoReport.fromFirstOccurrenceOf ("hits ", false, false).getIntValue();
                const auto length = videoReport.fromFirstOccurrenceOf ("length ", false, false).getDoubleValue();
                const auto backing = videoReport.fromFirstOccurrenceOf ("backing played ", false, false).getDoubleValue();
                const auto syncMs = videoReport.fromFirstOccurrenceOf ("track sync within ", false, false).getDoubleValue();
                const auto expectedHits = static_cast<int> (hvd::copyBars (*session.getScores().getCurrent(), 0, 2).notes.size());

                test->report << "score video: " << hits << " hits of " << expectedHits << " notes, " << juce::String (length, 2) << " s, backing "
                             << juce::String (backing, 2) << " s, track sync within " << juce::String (syncMs, 2) << " ms, "
                             << videoReport.fromFirstOccurrenceOf ("score drawn at ", true, false).upToFirstOccurrenceOf ("\n", false, false) << "\n";
                test->expect (hits == expectedHits && std::abs (length - 6.5) < 0.01, "the drums of the score video play the notes of the chosen bars");
                test->expect (std::abs (backing - 6.5) < 0.1 && syncMs < 5.0, "the song of the score runs under them in its place");
                test->expect (videoReport.contains ("score drawn at "), "the score is drawn above the kit");
                // 이 실행이 쓴 파일만 본다 (다른 실행이 같은 때에 영상을 만들고 있을 수 있다).
                test->expect (session.getScoreVideoLog() != juce::File() && ! session.getScoreVideoLog().existsAsFile(),
                              "the notes written out for the video are cleaned up");
            }

            finishSelfTest (test);
        });
    }

    void finishSelfTest (const std::shared_ptr<SelfTest>& test)
    {
        if (std::exchange (test->finished, true))
            return;

        if (headless != nullptr)
        {
        {
            checkDeviceRecovery (*test);
            checkNoticeBand (*test);
            checkPortraitToggles (*test);
        }
        }

        test->earlyLog = nullptr;    // 세션을 읽으므로 세션보다 먼저
        headless = nullptr;

        // 14. 읽지 못하는 킷과 키 배열, 큰 변경 앞의 백업. 세션을 따로 열므로 화면 세션을 닫은 뒤에 한다 (오디오 장치를 겹쳐 열지 않게).
        test->ok = checkSmallKitFiles (test->temp, test->report) && test->ok;
        test->ok = checkEditPages (test->temp, test->report) && test->ok;

        // 15. 검사가 사용자의 기본 킷과 기본 키 배열을 다시 쓰지 않았는지
        auto untouched = true;

        for (const auto& [file, text] : test->untouched)
            untouched = untouched && file.loadFileAsString() == text;

        test->report << "\n[user files]\n";
        test->expect (untouched, "kits/default/kit.json and keymaps/default.json are as they were");

        if (test->deviceSkipped)
            test->report = "DEVICE CHECKS SKIPPED: the output device could not be opened (another program may be using it in exclusive mode).\n"
                           "Sound, recording, backing track, replay, play log and video were not checked.\n\n"
                         + test->report;

        test->report << "\nresult: " << (! test->ok ? "FAILED" : (test->deviceSkipped ? "DEVICE CHECKS SKIPPED (the rest passed)" : "ALL OK")) << "\n";
        writeReport (test->reportPath, test->report);
        test->temp.deleteRecursively();

        setApplicationReturnValue (! test->ok ? 1 : (test->deviceSkipped ? 3 : 0));
        quit();
    }

    /** 소리 장치를 잃거나 다른 장치로 옮겨 간 뒤 되살아나는지. 장치를 닫았다 여니 검사 끝에 부른다. */
    void checkDeviceRecovery (SelfTest& test)
    {
        auto& session = headless->getSession();
        auto& audio = session.getAudio();
        auto& manager = audio.getDeviceManager();
        test.report << "\n[device recovery]\n";

        const auto flowing = [&audio]
        {
            const auto before = audio.getCallbackCount();

            for (int i = 0; i < 200 && audio.getCallbackCount() - before < 5; ++i)
                juce::Thread::sleep (5);

            return audio.getCallbackCount() - before >= 5;
        };

        // 장치가 열리지 않았으면(다른 프로그램이 독점 모드로 쓰는 중) 장치를 닫았다 여는 검사는 건너뛴다.
        if (! test.deviceSkipped)
        {
            // 1. 장치가 닫혔다 (빠짐, 세션 만료). 알리고, 살피면 고른 장치로 다시 연다. 같은 레이트로 열리면 녹음은 이어진다.
            //    장치가 멈춘 동안 지시 큐가 차서 넘기지 못한 킷은 장치가 돌아온 뒤에 넘긴다.
            const auto reopens = audio.getReopenCount();
            test.expect (audio.startRecording (test.temp.getChildFile ("across a reopen.wav"), false).isEmpty(), "recording before losing the device");
            manager.closeAudioDevice();
            const auto lost = session.getAudioError();

            for (int i = 0; i < 300; ++i)
                session.chokePads ({ 0 });

            session.reloadKit();
            const auto waiting = session.isKitWaitingForEngine();
            audio.watchDevice (true);
            const auto back = audio.getStatus().open && flowing();
            session.poll();

            test.report << "while lost: " << lost << "\n";
            test.expect (lost.isNotEmpty() && waiting, "a lost device is reported, and a kit changed meanwhile waits");
            test.expect (back && audio.getReopenCount() == reopens + 1 && session.getAudioError().isEmpty(), "the chosen device opens again and the report clears");
            test.expect (! session.isKitWaitingForEngine(), "the waiting kit reaches the engine");
            test.expect (! audio.takeRecordingCut() && audio.isRecording(), "a recording goes on when the device comes back at the same rate");
            audio.stopRecording();

            // 2. 고른 장치가 빠져 JUCE가 다른 장치로 옮겨 갔다 (고른 설정은 그대로). 고른 장치가 목록에 있으면 되돌아간다.
            const auto chosenType = manager.getCurrentAudioDeviceType();
            const juce::String otherType (chosenType == "Windows Audio" ? "Windows Audio (Low Latency Mode)" : "Windows Audio");
            manager.setCurrentAudioDeviceType (otherType, false);
            const auto moved = manager.getCurrentAudioDevice() != nullptr && manager.getCurrentAudioDeviceType() == otherType;
            const auto elsewhere = session.getAudioError();
            audio.watchDevice (true);

            test.report << "on another device: " << elsewhere << "\n";
            test.expect (moved && elsewhere.isNotEmpty(), "running on another device is reported");
            test.expect (manager.getCurrentAudioDeviceType() == chosenType && audio.getStatus().open && flowing() && session.getAudioError().isEmpty(),
                         "it moves back to the chosen device");
        }

        // 3. 대체 장치로 옮겨 간 동안 MIDI 장치를 열면 JUCE가 대체 장치를 고른 장치로 적는다. 파일에는 고른 장치를 남기고 MIDI만 받는다.
        juce::XmlElement chosen ("DEVICESETUP"), fallback ("DEVICESETUP");
        chosen.setAttribute ("deviceType", "Windows Audio (Exclusive Mode)");
        chosen.setAttribute ("audioOutputDeviceName", "Speakers");
        chosen.setAttribute ("audioDeviceBufferSize", 144);
        fallback.setAttribute ("deviceType", "Windows Audio (Exclusive Mode)");
        fallback.setAttribute ("audioOutputDeviceName", "Monitor");
        fallback.setAttribute ("audioDeviceBufferSize", 480);
        fallback.setAttribute ("defaultMidiOutput", "synth");
        fallback.createNewChildElement ("MIDIINPUT")->setAttribute ("name", "pads");

        const auto kept = AudioHost::settingsToKeep (&chosen, fallback, false);
        const auto picked = AudioHost::settingsToKeep (&chosen, fallback, true);
        test.expect (kept->getStringAttribute ("audioOutputDeviceName") == "Speakers" && kept->getIntAttribute ("audioDeviceBufferSize") == 144
                         && kept->getChildByName ("MIDIINPUT") != nullptr && kept->getStringAttribute ("defaultMidiOutput") == "synth",
                     "a fallback device is not saved as the chosen one, its MIDI settings are");
        test.expect (picked->getStringAttribute ("audioOutputDeviceName") == "Monitor", "a device picked in the settings window is saved");
    }

    /** 문제 띠는 화면 아래에 따로 자리를 차지해 아래 줄(반주 줄, 킷의 추가·삭제)을 가리지 않는다.
        마우스 맡기기를 그만두게 해 문제 한 줄을 만든다. 검사 끝에 부르므로 다른 검사에 닿지 않는다. */
    void checkNoticeBand (SelfTest& test)
    {
        // 맡기기를 그만둔 뒤 화면 배치(모니터, 창의 배율)가 바뀌면 다시 맡긴다. 같은 배치면 그대로 둔다.
        auto& session = headless->getSession();
        session.giveUpMouseTakeover (5);
        session.retryMouseTakeover (5);
        const auto stays = session.hasGivenUpMouseTakeover();
        session.retryMouseTakeover (6);
        test.expect (stays && ! session.hasGivenUpMouseTakeover(), "the input side takes clicks again after the screen layout changes");

        session.giveUpMouseTakeover();
        headless->refreshStatus();

        const NoticeBand* band = nullptr;

        for (const auto* child : headless->getChildren())
            if (const auto* found = dynamic_cast<const NoticeBand*> (child))
                band = found;

        auto covers = band == nullptr || ! band->isVisible();

        for (int page = 0; page < MainComponent::numPages; ++page)
            covers = covers || band->getBounds().intersects (headless->getPage (page).getBounds());

        test.report << "\n[notice band]\n";
        test.expect (! covers, "the notice band does not cover the pages");

        // 펼친 띠처럼 같은 창에서 위에 겹친 부품이 가린 자리는 입력 스레드에 넘기지 않는다 (클릭은 그 부품이 받는다).
        juce::Component window, drums, cover, below;
        window.setBounds (0, 0, 400, 300);
        window.addAndMakeVisible (drums);
        window.addAndMakeVisible (cover);
        window.addChildComponent (below, 0);    // 그림 아래에 깔린 것은 셈하지 않는다
        drums.setBounds (0, 40, 400, 200);
        below.setBounds (drums.getBounds());
        below.setVisible (true);

        const auto areaWith = [&] (juce::Rectangle<int> bounds)
        {
            cover.setBounds (bounds);
            return MouseRouter::visibleScreenArea (drums);
        };

        test.expect (areaWith ({ 0, 260, 400, 40 }) == drums.getScreenBounds(), "a part beside the drums does not cut them");
        test.expect (areaWith ({ 0, 180, 400, 120 }) == drums.getScreenBounds().withBottom (180), "a band over the bottom of the drums cuts it off");
        test.expect (areaWith ({ 100, 100, 50, 50 }).isEmpty(), "a part over the middle of the drums stops the input side");

        cover.setInterceptsMouseClicks (false, false);
        test.expect (areaWith ({ 0, 180, 400, 120 }) == drums.getScreenBounds(), "a part that ignores clicks does not cut the drums");
    }

    void runMouseCheck (const juce::String& path)
    {
        checkWindow = std::make_unique<juce::DocumentWindow> ("HVD mouse check", juce::Colours::black, 0, true);
        checkWindow->setUsingNativeTitleBar (true);
        checkProbe = std::make_unique<juce::Component>();

        auto* content = new juce::Component();
        content->setSize (480, 300);
        content->addAndMakeVisible (*checkProbe);
        checkProbe->setBounds (37, 53, 201, 103);
        checkWindow->setContentOwned (content, true);
        checkWindow->setTopLeftPosition (120, 120);
        checkWindow->setAlwaysOnTop (true);    // 다른 창이 가리면 WindowFromPoint가 그 창을 찾아 잴 수 없다
        checkWindow->setVisible (true);
        applyWindowIcons (checkWindow->getWindowHandle());

        auto check = std::make_shared<MouseCheck>();

        juce::Timer::callAfterDelay (600, [this, path, check]
        {
            auto& report = check->report;

            if (auto* peer = checkWindow->getPeer())
            {
                // 제목 줄과 작업 표시줄의 아이콘이 실행 파일에 든 것의 제 크기 그림인지
                check->expect (countWindowIcons (peer->getNativeHandle()) == 2, "the window carries the program icon in both sizes");

                const auto& displays = juce::Desktop::getInstance().getDisplays();
                const auto fromJuce = displays.logicalToPhysical (checkProbe->localAreaToGlobal (checkProbe->getLocalBounds().toFloat()));
                int x = 0, y = 0;
                double scale = 1.0;

                if (hvd::RawKeyboard::clientOriginOf (peer->getNativeHandle(), x, y, scale))
                {
                    // Windows 쪽: 창 클라이언트 영역의 왼쪽 위 + 창 안의 자리(논리 좌표) × 창의 배율
                    const auto inWindow = peer->getComponent().getLocalArea (checkProbe.get(), checkProbe->getLocalBounds()).toFloat();
                    const auto s = static_cast<float> (scale);
                    const juce::Rectangle<float> fromWindows (static_cast<float> (x) + inWindow.getX() * s, static_cast<float> (y) + inWindow.getY() * s,
                                                              inWindow.getWidth() * s, inWindow.getHeight() * s);

                    report << "scale " << scale << "\n"
                           << "juce    " << fromJuce.toString() << "\n"
                           << "windows " << fromWindows.toString() << "\n";

                    check->expect (std::abs (fromJuce.getX() - fromWindows.getX()) <= 1.5f && std::abs (fromJuce.getY() - fromWindows.getY()) <= 1.5f
                                     && std::abs (fromJuce.getRight() - fromWindows.getRight()) <= 1.5f
                                     && std::abs (fromJuce.getBottom() - fromWindows.getBottom()) <= 1.5f,
                                   "physical coordinates match Windows");

                    // 연주 자리는 창의 배율 하나로 바꾼다 (배율이 다른 모니터에 걸친 창에서도 맞게).
                    const auto target = MouseRouter::makeTarget (*checkProbe, checkProbe->getLocalBounds().toFloat(), hvd::MouseTarget::Shape::rectangle, 0, 0);
                    report << "target  " << target.left << " " << target.top << " " << target.right << " " << target.bottom << "\n";
                    check->expect (std::abs (target.left - fromWindows.getX()) <= 0.5f && std::abs (target.top - fromWindows.getY()) <= 0.5f
                                     && std::abs (target.right - fromWindows.getRight()) <= 0.5f && std::abs (target.bottom - fromWindows.getBottom()) <= 0.5f,
                                   "mouse targets use the window's own scale");

                    startBusyMouseCheck (check, fromWindows.getCentre().roundToInt(), peer->getNativeHandle());
                }
            }

            if (! check->worker.joinable())
                check->expect (false, "window found");

            // 화면 스레드가 바쁜 시간(300ms)이 지나 일꾼 스레드가 끝날 때를 넉넉히 기다린다.
            juce::Timer::callAfterDelay (500, [this, path, check]
            {
                finishBusyMouseCheck (*check);
                checkCoveringWindows (*check);

                // 팝업 메뉴를 닫은 뒤에는 다시 받는다.
                juce::Timer::callAfterDelay (100, [this, path, check]
                {
                    const auto area = MouseRouter::visibleScreenArea (*checkProbe);
                    check->expect (! MouseRouter::isCoveredByOtherWindow (*checkProbe, area), "takes clicks again after the menu closed");

                    writeReport (path, check->report + "result: " + (check->ok ? "ALL OK" : "FAILED") + "\n");
                    setApplicationReturnValue (check->ok ? 0 : 1);
                    checkWindow = nullptr;
                    checkProbe = nullptr;
                    quit();
                });
            });
        });
    }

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
    void startBusyMouseCheck (const std::shared_ptr<MouseCheck>& check, juce::Point<int> point, void* window)
    {
        check->worker = std::thread ([check, point, window]
        {
            std::this_thread::sleep_for (std::chrono::milliseconds (50));    // 화면 스레드가 바빠질 때까지

            hvd::RawKeyboard probe;    // 스레드는 띄우지 않는다. 창을 정해 두지 않았으므로 맨 앞 창 확인은 지나간다
            probe.setMouseHandlerForTesting ([check] (hvd::RawKeyboard::MouseButton, int, int) { ++check->handlerCalls; });

            constexpr unsigned leftButtonDown = 0x0001;    // RI_MOUSE_LEFT_BUTTON_DOWN
            const auto start = juce::Time::getMillisecondCounterHiRes();
            probe.processRawMouse (leftButtonDown, point.x, point.y);
            check->newPathMs = juce::Time::getMillisecondCounterHiRes() - start;

            check->oldPathMs = hvd::RawKeyboard::windowFromPointMs (point.x, point.y, window, check->oldPathFoundWindow);
            check->workerDone.store (true);
        });

        juce::Thread::sleep (busyMouseCheckMs);    // 화면 스레드가 그림을 그리거나 킷을 읽는 중인 것처럼
    }

    static void finishBusyMouseCheck (MouseCheck& check)
    {
        if (! check.worker.joinable())
            return;

        // 다른 프로그램의 창이 답하지 않아 아직 끝나지 않았으면 기다리지 않는다 (그 창 때문에 화면 스레드가 묶이지 않게).
        if (! check.workerDone.load())
        {
            check.worker.detach();
            check.expect (false, "timing thread finished");
            return;
        }

        check.worker.join();
        check.report << "while the UI thread was busy for " << busyMouseCheckMs << " ms:\n"
                     << "  click handling on the input side " << juce::String (check.newPathMs, 3) << " ms\n"
                     << "  WindowFromPoint (window check) " << juce::String (check.oldPathMs, 1) << " ms"
                     << (check.oldPathFoundWindow ? "" : " (another window was on top at that point)") << "\n";

        check.expect (check.handlerCalls == 1 && check.newPathMs >= 0.0 && check.newPathMs < 5.0,
                      "input side does not wait for the UI thread");
    }

    /** 다른 창이 연주 자리를 가리거나 입력을 붙잡고 있으면 입력 스레드에 클릭을 맡기지 않는다. */
    void checkCoveringWindows (MouseCheck& check)
    {
        const auto area = MouseRouter::visibleScreenArea (*checkProbe);
        const auto covered = [this, &area] { return MouseRouter::isCoveredByOtherWindow (*checkProbe, area); };

        check.expect (! area.isEmpty() && ! covered(), "takes clicks when nothing covers the window");

        // 클릭을 받지 않는 창(툴팁 같은 것)이 겹친 것은 괜찮다. 클릭을 받는 창이 겹치면 받지 않는다.
        juce::Component overlay;
        overlay.setBounds (area.reduced (20));
        overlay.addToDesktop (juce::ComponentPeer::windowIsTemporary | juce::ComponentPeer::windowIgnoresMouseClicks);
        overlay.setVisible (true);
        check.expect (! covered(), "a window that ignores clicks (tooltip) does not count");

        overlay.removeFromDesktop();
        overlay.addToDesktop (juce::ComponentPeer::windowIsTemporary);
        overlay.setVisible (true);
        check.expect (covered(), "a window over the drums blocks the input side");

        overlay.setTopLeftPosition (area.getRight() + 40, area.getY());
        check.expect (! covered(), "a window beside the drums does not");
        overlay.removeFromDesktop();

        // 대화 상자와 팝업 메뉴는 모달이다. 떠 있는 동안은 그 밖을 눌러도 화면이 클릭을 받지 않는다.
        juce::Component dialog;
        dialog.enterModalState (false);
        check.expect (covered(), "a modal dialog blocks the input side");
        dialog.exitModalState (0);
        check.expect (! covered(), "and stops blocking when it closes");

        juce::PopupMenu menu;
        menu.addItem (1, "mouse check");
        menu.showMenuAsync (juce::PopupMenu::Options().withTargetScreenArea (area.withSizeKeepingCentre (2, 2)));
        check.expect (covered(), "an open popup menu blocks the input side");
        juce::PopupMenu::dismissAllActiveMenus();
    }

    void saveScreenshot (const juce::String& path, int page, int afterMs, std::vector<hvd::KeyCode> pressKeys, bool footswitch,
                         juce::File trackFile, const juce::String& scoreArgument)
    {
        // 연습 기록 화면은 사용자의 연주 로그를 읽어서 그린다. 읽기만 하고, 이 실행에서는 로그를 남기지 않는다.
        auto options = headlessOptions();
        options.playLogFolder = options.dataRoot.getChildFile ("logs");
        options.writePlayLog = false;

        // 악보는 임시 폴더에 둔다 (사용자의 악보 폴더는 읽지도 쓰지도 않는다).
        screenshotScores = juce::File::getSpecialLocation (juce::File::tempDirectory)
                               .getChildFile ("hvd-screenshot-scores-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
        options.scoresFolder = screenshotScores;

        headless = std::make_unique<MainComponent> (options);
        headless->getSession().getAudio().setOutputMuted (true);

        if (scoreArgument.isNotEmpty())
        {
            hvd::Score score;
            auto name = juce::String ("demo");

            if (scoreArgument == "demo")
            {
                score = makeDemoScore (trackFile);
            }
            else
            {
                const auto file = resolvePath (scoreArgument);
                name = file.getFileNameWithoutExtension();

                if (! readScoreFile (file, score))
                {
                    std::fprintf (stderr, "score not read: %s\n", file.getFullPathName().toRawUTF8());
                    screenshotStatesApplied = false;
                }
                else if (trackFile == juce::File() && score.hasSong())
                {
                    trackFile = juce::File::createFileWithoutCheckingPath (fromUtf8 (score.songFile));
                }
            }

            if (const auto error = headless->getSession().addScore (std::move (score), name); error.isNotEmpty())
                screenshotStatesApplied = false;
        }

        if (screenshotSize.x > 0 && screenshotSize.y > 0)
            headless->setSize (juce::jlimit (400, 4000, screenshotSize.x), juce::jlimit (300, 3000, screenshotSize.y));

        headless->showPage (page);

        if (footswitch)
            headless->getSession().pretendFootswitchConnected();

        if (trackFile.existsAsFile())
            headless->getSession().loadTrack (trackFile);

        juce::Timer::callAfterDelay (250, [this, page, pressKeys = std::move (pressKeys)]
        {
            if (headless == nullptr)
                return;

            applyScreenshotStates (page);

            // 패드가 켜진 모습도 보이도록 키 몇 개를 누른 뒤에 찍는다. 기본은 Space, J, D.
            auto& session = headless->getSession();

            // 반주는 재생기가 곡을 받은 뒤에 옮긴다.
            if (session.getTrack().getLength() > 0.0)
                session.getTrack().seek (session.getTrack().getLength() / 3.0);

            for (const auto key : pressKeys.empty() ? std::vector<hvd::KeyCode> { 0x39, 0x24, 0x20 } : pressKeys)
                session.handleKey (key, true);
        });

        juce::Timer::callAfterDelay (juce::jmax (300, afterMs), [this, path]
        {
            auto file = resolvePath (path);
            file.deleteFile();

            if (headless != nullptr)
            {
                headless->refreshStatus();
                const auto image = headless->createComponentSnapshot (headless->getLocalBounds(), true, 2.0f);

                if (auto stream = file.createOutputStream())
                {
                    juce::PNGImageFormat png;
                    png.writeImageToStream (image, *stream);
                }
            }

            setApplicationReturnValue (file.existsAsFile() && screenshotStatesApplied ? 0 : 1);
            headless = nullptr;
            screenshotScores.deleteRecursively();
            quit();
        });
    }

    /** --scorevideo: 창 없이 세션을 열어 악보 하나를 영상으로 만들고 끝낸다. 악보는 임시 폴더에 둔다. */
    void makeScoreVideo (const juce::String& reportPath, const juce::File& output, const juce::String& scoreArgument, const juce::File& trackFile,
                         int firstBar, int numBars, bool portrait)
    {
        auto options = headlessOptions();
        screenshotScores = juce::File::getSpecialLocation (juce::File::tempDirectory)
                               .getChildFile ("hvd-score-video-scores-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
        options.scoresFolder = screenshotScores;

        headless = std::make_unique<MainComponent> (options);
        auto& session = headless->getSession();
        session.getAudio().setOutputMuted (true);
        session.setSetting ("videoPortrait", portrait);

        hvd::Score score;
        juce::String failure;

        if (scoreArgument.isEmpty() || scoreArgument == "demo")
            score = makeDemoScore (trackFile);
        else if (! readScoreFile (resolvePath (scoreArgument), score))
            failure = "score not read: " + scoreArgument;

        if (failure.isEmpty())
            failure = session.addScore (std::move (score), "video");

        if (failure.isEmpty())
            failure = session.startScoreVideo (firstBar, numBars, output);

        if (failure.isNotEmpty())
        {
            writeReport (reportPath, "FAILED: " + failure + "\n");
            finishScoreVideo (1);
            return;
        }

        waitForScoreVideo (reportPath, juce::Time::getMillisecondCounterHiRes());
    }

    void waitForScoreVideo (const juce::String& reportPath, double startedAt)
    {
        juce::Timer::callAfterDelay (100, [this, reportPath, startedAt]
        {
            if (headless == nullptr)
                return;

            auto& session = headless->getSession();
            const auto seconds = (juce::Time::getMillisecondCounterHiRes() - startedAt) / 1000.0;

            if (session.isMakingVideo() && seconds < 1800.0)
            {
                waitForScoreVideo (reportPath, startedAt);
                return;
            }

            const auto timedOut = session.isMakingVideo();

            if (timedOut)
                session.cancelVideo();

            const auto failed = timedOut || session.didVideoFail();
            writeReport (reportPath, (failed ? "FAILED: " + (timedOut ? juce::String ("TIMEOUT") : session.getVideoMessage()) + "\n" : juce::String())
                                         + session.getVideoReport() + "made in " + juce::String (seconds, 1) + " s\n");
            finishScoreVideo (failed ? 1 : 0);
        });
    }

    void finishScoreVideo (int exitCode)
    {
        headless = nullptr;
        screenshotScores.deleteRecursively();
        setApplicationReturnValue (exitCode);
        quit();
    }

    /** --scoresheet: 창 없이 세션을 열어 악보 하나를 종이 악보(PDF나 PNG)로 내보내고 끝낸다. 악보는 임시 폴더에 둔다. */
    void makeScoreSheet (const juce::String& reportPath, const juce::File& output, const juce::String& scoreArgument, int barsPerRow, bool plain)
    {
        auto options = headlessOptions();
        screenshotScores = juce::File::getSpecialLocation (juce::File::tempDirectory)
                               .getChildFile ("hvd-score-sheet-scores-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
        options.scoresFolder = screenshotScores;

        headless = std::make_unique<MainComponent> (options);
        auto& session = headless->getSession();
        session.getAudio().setOutputMuted (true);

        // 악보 화면에서 고르는 것들. 이 실행의 설정은 파일에 남지 않는다.
        if (barsPerRow > 0)
            session.setSetting ("scoreBarsPerRow", barsPerRow);

        session.setSetting ("scoreColours", ! plain);

        hvd::Score score;
        juce::String failure;

        if (scoreArgument.isEmpty() || scoreArgument == "demo")
            score = makeDemoScore ({});
        else if (! readScoreFile (resolvePath (scoreArgument), score))
            failure = "score not read: " + scoreArgument;

        const auto numBars = score.barCount();

        if (failure.isEmpty() && (output == juce::File() || output.isDirectory()))
            failure = "no file to write (is --out given, and is it a file name?)";

        if (failure.isEmpty())
            failure = session.addScore (std::move (score), "sheet");

        scoresheet::Result made;
        const auto began = juce::Time::getMillisecondCounterHiRes();

        if (failure.isEmpty())
            failure = output.hasFileExtension ("pdf") ? session.exportScoreAsPdf (output, &made) : session.exportScoreAsImages (output, &made);

        const auto seconds = (juce::Time::getMillisecondCounterHiRes() - began) / 1000.0;
        juce::String report;

        if (failure.isNotEmpty())
        {
            report << "FAILED: " << failure << "\n";
        }
        else
        {
            const auto layout = scoresheet::layoutFor (numBars, static_cast<int> (session.getSetting ("scoreBarsPerRow", 4)));
            juce::StringArray rowsOnPages;

            for (const auto& page : layout.pages)
                rowsOnPages.add (juce::String (page.numRows));

            report << numBars << " bars, " << layout.barsPerRow << " to a row, " << (plain ? "plain" : "coloured") << " heads\n"
                   << "pages " << made.numPages << ", rows " << made.numRows << " (" << rowsOnPages.joinIntoString (", ") << "), row height "
                   << juce::String (layout.rowHeight * 0.254f, 1) << " mm, drawn at " << juce::String (layout.scale, 3) << "x\n";

            for (const auto& file : made.files)
                report << "file " << file.getFileName() << " " << juce::String (static_cast<double> (file.getSize()) / 1024.0, 1) << " KB\n";

            report << "made in " << juce::String (seconds, 2) << " s\nALL OK\n";
        }

        writeReport (reportPath, report);
        finishScoreVideo (failure.isEmpty() ? 0 : 1);
    }

    /** --screenshot --state의 상태를 만든다. 화면의 단추를 누른 것과 같은 길이다. 못 만든 것이 있으면 종료 코드가 1이다. */
    void applyScreenshotStates (int pageIndex)
    {
        auto& page = headless->getPage (pageIndex);

        for (const auto& state : screenshotStates)
        {
            auto done = false;

            if (state == "tiles")
                done = pressButton (page, ko ("타일"));
            else if (state == "edit")
                done = pressButton (page, ko ("배치 편집")) || pressButton (page, ko ("편집"));    // 연주 화면의 배치 편집, 악보 화면의 편집
            else if (state == "notice")
                done = (headless->getSession().giveUpMouseTakeover(), true);    // 마우스 맡기기를 그만두면 문제 띠에 한 줄이 뜬다
            else if (state == "drumless")
                done = (headless->getSession().setDrumless (true), true);    // --track으로 준 곡의 드럼 뺀 반주로 바꾼다 (없으면 만들기 시작한다)
            else if (state == "hover")
                done = hoverOnScore (page);    // 악보를 고치는 중에 마우스를 빈 칸에 올린 모습 (놓일 음표와 악기 이름)
            else if (auto& track = headless->getSession().getTrack(); state == "loop" && track.getLength() > 0.0)
                done = (track.setLoop (track.getLength() * 0.25, track.getLength() * 0.45, true), true);    // 찍는 자리(3분의 1)를 걸친 구간을 반복한다

            if (! done)
            {
                std::fprintf (stderr, "screenshot state not made: %s\n", state.toRawUTF8());
                screenshotStatesApplied = false;
            }
        }
    }

    /** 악보 화면에서, 보이는 첫 줄의 둘째 마디에 있는 스네어 자리의 빈 칸에 마우스를 올린 것처럼 한다. 악보 화면이 아니면 false. */
    bool hoverOnScore (juce::Component& page)
    {
        auto* scorePage = dynamic_cast<ScorePage*> (&page);
        const auto* score = headless->getSession().getScores().getCurrent();

        if (scorePage == nullptr || score == nullptr)
            return false;

        auto& view = scorePage->getScoreView();
        const auto bar = view.getFirstRow() * view.getBarsPerRow() + 1;
        view.hoverAt (view.pointOf (static_cast<std::int64_t> (bar) * score->ticksPerBar() + 240, 1));
        return true;
    }

    /** parent 아래에서 글이 text인 단추를 찾아 누른다 (onClick). 못 찾으면 false. */
    static bool pressButton (juce::Component& parent, const juce::String& text)
    {
        for (auto* child : parent.getChildren())
        {
            if (auto* button = dynamic_cast<juce::Button*> (child); button != nullptr && button->getButtonText() == text && button->onClick != nullptr)
            {
                button->onClick();
                return true;
            }

            if (pressButton (*child, text))
                return true;
        }

        return false;
    }

    std::unique_ptr<ui::LookAndFeel> lookAndFeel;    // 맨 먼저 만들고 맨 나중에 없앤다
    std::unique_ptr<VideoExport> videoTool;    // --video
    juce::File keymapFile;
    std::unique_ptr<MainWindow> mainWindow;
    std::unique_ptr<MainComponent> headless;
    std::unique_ptr<juce::DocumentWindow> checkWindow;    // --mousecheck
    std::unique_ptr<juce::Component> checkProbe;
    juce::Point<int> screenshotSize;                      // --screenshot --size. 0이면 기본 크기
    juce::StringArray screenshotStates;                   // --screenshot --state
    juce::File screenshotScores;                          // --screenshot 동안 악보를 두는 임시 폴더
    bool screenshotStatesApplied = true;
};

START_JUCE_APPLICATION (DrumApplication)
