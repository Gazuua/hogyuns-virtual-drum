// 프로그램의 시작: 하나만 뜨기, 옵션에 따라 창을 띄우거나 도구·검사 하나를 고르기, 끝내기.

#include "DrumApplication.h"

#include "BackingLibrary.h"
#include "CommandLine.h"
#include "Json.h"
#include "KitLoader.h"
#include "LoudnessTool.h"
#include "PracticeLog.h"
#include "ScoreTool.h"
#include "Text.h"
#include "Ui.h"

#include "../../tests/CoreTests.h"

bool DrumApplication::moreThanOneInstanceAllowed()
{
    const auto args = getCommandLineParameterArray();
    const auto name = juce::File::getSpecialLocation (juce::File::currentExecutableFile).getFileNameWithoutExtension();

    if (! name.equalsIgnoreCase ("HogyunsVirtualDrum") || hasToolOption (args) || findUnknownOption (args).isNotEmpty())
        return true;

    // 먼저 켜진 쪽이 창을 앞으로 가져올 수 있게 한다. 방금 사용자가 켠 이 프로세스에는 그럴 권한이 있다.
    allowOtherProgramsToComeForward();
    return false;
}

void DrumApplication::anotherInstanceStarted (const juce::String&)
{
    if (mainWindow != nullptr)
        mainWindow->toFront (true);    // 최소화돼 있으면 되살린다
}

void DrumApplication::initialise (const juce::String&)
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

    // 검사와 도구는 처음부터 끝까지 소리를 내지 않는다. 검사는 키를 실제로 누르므로, 막지 않으면 스피커에서 드럼 소리가 난다.
    if (hasToolOption (args))
        AudioHost::muteEveryOutput();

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

    // --scorevideo <보고서> --out <MP4> [--score <demo|악보 파일>] [--track <곡>] [--bars <첫 마디>-<끝 마디>] [--portrait] [--3d] [--no-score]:
    // 악보를 영상으로 만든다 (악보 화면의 [영상 만들기]와 같은 길: 드럼이 악보대로 치고 그림 위쪽에 악보가 지나간다).
    // --score를 주지 않으면 보기 악보이고 --track의 곡에 이어진다. 마디는 1부터, 주지 않으면 전체. 사용자의 악보 폴더는 읽지 않는다.
    // --no-score는 악보대로 치되 악보는 그리지 않는다 (▾ 메뉴의 [악보 보이기]를 끈 것).
    if (const auto index = args.indexOf ("--scorevideo"); index >= 0)
    {
        const auto valueOf = [&args] (const char* name) { const auto at = args.indexOf (name); return at >= 0 ? args[at + 1] : juce::String(); };
        const auto bars = juce::StringArray::fromTokens (valueOf ("--bars"), "-", {});
        const auto firstBar = juce::jmax (1, bars[0].getIntValue());
        const auto lastBar = bars.size() > 1 ? bars[1].getIntValue() : 0;

        makeScoreVideo (args[index + 1], resolvePath (valueOf ("--out")), valueOf ("--score"), resolvePath (valueOf ("--track")),
                        firstBar - 1, lastBar >= firstBar ? lastBar - firstBar + 1 : 0, args.contains ("--portrait"), args.contains ("--3d"), ! args.contains ("--no-score"));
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

    // --video <보고서> --out <MP4> [--log <연주 로그>] [--take <번호>] [--from <초>] [--to <초>] [--size <가로x세로>] [--fps <30|60>] [--3d]:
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

        request.view3d = args.contains ("--3d");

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

        // 인코더가 멈추면 창 없는 프로세스가 영영 남지 않게, 구간 길이에 맞춘 시간 제한을 둔다 (보통은 구간의 3분의 1쯤, 3D는 구간의 몇 배 걸린다).
        const auto limitSeconds = 120.0 + (request.view3d ? 15.0 : 3.0) * juce::jmax (0.0, request.endSeconds - request.startSeconds);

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
    // hover(악보를 고치는 중에 마우스를 빈 칸에 올린 모습), loop(--track의 곡에 구간 반복), toast(창 없는 알림 하나), lamp(윗줄 상태 등: 받아 적는 중과 하나 더), countin(상태 등: 한 마디 세는 중), making(상태 등: 영상 만드는 중),
    // metronome(메트로놈 켬), settings · shortcuts · updates(메인 화면 대신 설정 창의 소리 장치 칸 · 단축키 칸 · 업데이트 칸), update(상태 줄에 새 버전 알림),
    // effects(믹서의 이펙트 칸 펼침), pick(연습 기록의 흐름 그래프에서 구간 고름), samples(킷 화면 샘플 카드의 파일 목록 펼침),
    // pedal(풋스위치를 등록해 둔 모습. 설정은 남지 않는다),
    // 악보 화면의 bars(다섯째 · 여섯째 마디를 고름), uncertain(첫 애매한 음표를 짚음), tempofix([박자 고치기] 작은 창), record(받아 적는 중),
    // 연주 화면의 collapsed([악보] 끔: 보면대가 머리줄만), playing(반주 틀기), recording(받아 적기 시작).
    // video3d는 영상의 드럼 그림을 3D로 고른 모습이다 ([영상 만들기 | 가로 3D ▾]).
    // --page components는 무대 2 부품 모음이다 (세션 없이 그린다).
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

        // --page components: 무대 2 부품 모음 (ComponentGallery)
        if (pageName == "components")
        {
            saveGalleryScreenshot (args[index + 1]);
            return;
        }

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
        options.canUpdate = updates::isInstalledCopy (options.dataRoot);
    }

    // 킷(샘플 디코드)은 창을 만들고 오디오 장치를 여는 동안 다른 스레드에서 읽어 둔다.
    preloadKit (Session::findSavedKitFile (options.dataRoot));

    startuptrace::mark ("look");
    mainWindow = std::make_unique<MainWindow> (getApplicationName(), options);

    if (! foundDataRoot)
        ui::showMessage (ko ("데이터 폴더를 찾지 못했습니다"), ko ("킷 폴더(kits/default)를 찾지 못했습니다. 저장소 안의 실행 파일로 켜세요."), ui::NoticeKind::warning);
}

void DrumApplication::shutdown()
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

void DrumApplication::systemRequestedQuit()
{
    mainWindow = nullptr;
    quit();
}

juce::String DrumApplication::savedThemeId()
{
    juce::var parsed;
    const auto file = Session::getSettingsFile();

    if (file.existsAsFile() && juce::JSON::parse (file.loadFileAsString(), parsed).wasOk() && parsed.isObject())
        return parsed["theme"].toString();

    return {};
}

void DrumApplication::writeReport (const juce::String& path, const juce::String& text)
{
    if (path.isNotEmpty() && ! resolvePath (path).replaceWithText (text))
        reportWriteFailed = true;
}

MainComponent::Options DrumApplication::headlessOptions() const
{
    MainComponent::Options options;
    options.dataRoot = findDataRoot();
    options.keymapFile = keymapFile;
    options.rememberSettings = false;    // 검사는 사용자의 설정을 읽지도 바꾸지도 않는다
    options.startKeyboard = false;
    return options;
}

START_JUCE_APPLICATION (DrumApplication)
