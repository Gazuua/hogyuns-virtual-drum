// --screenshot, --scorevideo, --scoresheet: 창 없는 세션으로 화면·악보 영상·종이 악보를 만든다 (DrumApplication의 멤버).

#include "DrumApplication.h"

#include "CommandLine.h"
#include "ComponentGallery.h"
#include "KitPage.h"
#include "MixerPage.h"
#include "PracticePage.h"
#include "ScoreDemo.h"
#include "ScoreFile.h"
#include "ScorePage.h"
#include "ScoreSheet.h"
#include "Text.h"

void DrumApplication::saveScreenshot (const juce::String& path, int page, int afterMs, std::vector<hvd::KeyCode> pressKeys, bool footswitch,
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

        auto& session = headless->getSession();

        // 반주는 재생기가 곡을 받은 뒤에 옮긴다. 화면 상태(받아 적기, 애매한 음표 짚기 등)는 옮긴 자리에서 만든다.
        if (session.getTrack().getLength() > 0.0)
        {
            const auto target = session.getTrack().getLength() / 3.0;
            session.getTrack().seek (target);

            // 오디오 스레드가 옮긴 자리를 받을 때까지 조금 기다린다 (소리 장치가 열려 있으면 한두 블록, 길어야 0.1초).
            for (int i = 0; i < 20 && std::abs (session.getTrack().getPosition() - target) > 0.05; ++i)
                juce::Thread::sleep (5);
        }

        applyScreenshotStates (page);

        // 패드가 켜진 모습도 보이도록 키 몇 개를 누른 뒤에 찍는다. 기본은 Space, J, D.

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
            auto image = headless->createComponentSnapshot (headless->getLocalBounds(), true, 2.0f);

            // 설정 창: 창 없이 내용만 만들어 창 바탕 위에 찍는다.
            if (screenshotSettingsTab >= 0)
            {
                auto panel = makeSettingsPanel (headless->getSession(), screenshotSettingsTab);
                image = juce::Image (juce::Image::ARGB, panel->getWidth() * 2, panel->getHeight() * 2, true);
                juce::Graphics g (image);
                g.fillAll (ui::theme().panel);
                g.drawImageAt (panel->createComponentSnapshot (panel->getLocalBounds(), true, 2.0f), 0, 0);
            }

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

void DrumApplication::saveGalleryScreenshot (const juce::String& path)
{
    auto gallery = makeComponentGallery();

    if (screenshotSize.x > 0 && screenshotSize.y > 0)
        gallery->setSize (juce::jlimit (400, 4000, screenshotSize.x), juce::jlimit (300, 3000, screenshotSize.y));

    auto file = resolvePath (path);
    file.deleteFile();
    const auto image = gallery->createComponentSnapshot (gallery->getLocalBounds(), true, 2.0f);

    if (auto stream = file.createOutputStream())
    {
        juce::PNGImageFormat png;
        png.writeImageToStream (image, *stream);
    }

    setApplicationReturnValue (file.existsAsFile() ? 0 : 1);
    quit();
}

void DrumApplication::makeScoreVideo (const juce::String& reportPath, const juce::File& output, const juce::String& scoreArgument, const juce::File& trackFile,
                                      int firstBar, int numBars, bool portrait, bool view3d, bool showScore)
{
    auto options = headlessOptions();
    screenshotScores = juce::File::getSpecialLocation (juce::File::tempDirectory)
                           .getChildFile ("hvd-score-video-scores-" + juce::String::toHexString (juce::Random::getSystemRandom().nextInt()));
    options.scoresFolder = screenshotScores;

    headless = std::make_unique<MainComponent> (options);
    auto& session = headless->getSession();
    session.getAudio().setOutputMuted (true);
    session.setSetting ("videoPortrait", portrait);
    session.setSetting ("video3d", view3d);
    session.setSetting ("videoScore", showScore);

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

void DrumApplication::waitForScoreVideo (const juce::String& reportPath, double startedAt)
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

void DrumApplication::finishScoreVideo (int exitCode)
{
    headless = nullptr;
    screenshotScores.deleteRecursively();
    setApplicationReturnValue (exitCode);
    quit();
}

void DrumApplication::makeScoreSheet (const juce::String& reportPath, const juce::File& output, const juce::String& scoreArgument, int barsPerRow, bool plain)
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

/** 그 화면이 Page 종류이면 일을 시키고 true. */
template <typename PageType, typename Action>
static bool pageAs (juce::Component& page, Action&& action)
{
    if (auto* typed = dynamic_cast<PageType*> (&page))
    {
        action (*typed);
        return true;
    }

    return false;
}

void DrumApplication::applyScreenshotStates (int pageIndex)
{
    auto& page = headless->getPage (pageIndex);

    for (const auto& state : screenshotStates)
    {
        auto done = false;
        auto& session = headless->getSession();

        // 화면의 버튼은 화면 안이나, 화면이 상태 줄에 내놓은 도구(getStatusTools) 안에 있다.
        const auto press = [&page] (const juce::String& text)
        {
            auto* tools = page.getStatusTools();
            return pressButton (page, text) || (tools != nullptr && pressButton (*tools, text));
        };

        if (state == "tiles")
            done = press (ko ("타일"));
        else if (state == "edit")
            done = press (ko ("배치 편집")) || press (ko ("편집"));    // 연주 화면의 배치 편집, 악보 화면의 편집
        else if (state == "collapsed")
            done = (session.setSetting ("playScore", false), true);    // 연주 화면의 [악보]를 끈다 (보면대가 머리줄만 남게 접힌다)
        else if (state == "video3d")
            done = (session.setSetting ("video3d", true), true);    // 영상의 드럼 그림을 3D로 고른 모습 ([영상 만들기 | 가로 3D ▾])
        else if (state == "playing")
            done = session.getTrack().getLength() > 0.0 && (session.getTrack().setPlaying (true), true);    // 반주를 튼다 (반주 줄의 재생 중 모양)
        else if (state == "recording")
            done = session.startScoreRecording (session.isTrackOfScore() ? juce::jmax (0.0, session.getScoreTick()) : 0.0).isEmpty();    // 받아 적기를 시작한다 (카운트인부터)
        else if (state == "notice")
            done = (headless->getSession().giveUpMouseTakeover(), true);    // 마우스 맡기기를 그만두면 문제 띠에 한 줄이 뜬다
        else if (state == "drumless")
            done = (headless->getSession().setDrumless (true), true);    // --track으로 준 곡의 드럼 뺀 반주로 바꾼다 (없으면 만들기 시작한다)
        else if (state == "toast")
            done = (ui::notify (ko ("킷을 읽지 못해 지금 킷으로 계속합니다"), ui::NoticeKind::warning, ko ("자세히"), [] {}), true);    // 창 없는 알림 하나
        else if (state == "metronome")
            done = (headless->getSession().getEngine().setMetronomeOn (true), true);    // 윗줄 메트로놈 칩이 켜진 모습 (박 점)
        else if (state == "settings" || state == "shortcuts")
            done = (screenshotSettingsTab = state == "settings" ? 0 : 2, true);    // 설정 창의 소리 장치 칸 / 단축키 칸
        else if (state == "update" || state == "updates")
        {
            // 새 버전이 있는 모습 (보기): 상태 줄의 알림 / 설정 창의 업데이트 칸
            Updater::Status found;
            found.step = Updater::Step::available;
            found.version = "9.9.9";
            found.notes = { ko ("스틱을 더 절도 있게 휘두름"), ko ("새 킷 두 개"), ko ("악보 영상이 더 빨리 만들어짐") };
            found.size = 12'400'000;
            session.getUpdater().preview (found);
            headless->updateUpdateChip();
            done = true;

            if (state == "updates")
                screenshotSettingsTab = 3;
        }
        else if (state == "lamp" || state == "countin" || state == "making")
            done = previewLamp (state);    // 윗줄 가운데 상태 등 (보기): 받아 적는 중 + 하나 더, 한 마디 세는 중, 영상 만드는 중
        else if (state == "hover")
            done = hoverOnScore (page);    // 악보를 고치는 중에 마우스를 빈 칸에 올린 모습 (놓일 음표와 악기 이름)
        else if (state == "effects")
            done = pageAs<MixerPage> (page, [] (MixerPage& mixer) { mixer.setEffectsShown (true); });    // 믹서의 이펙트 칸을 펼친다
        else if (state == "samples")
            done = pageAs<KitPage> (page, [] (KitPage& kit) { kit.showSampleFiles (true); });    // 킷 화면 샘플 카드의 파일 목록을 펼친다
        else if (state == "pedal")
            done = (headless->getSession().setPedal ({ "VID_0000&PID_0000", { 0x64, 0x65, 0x66 } }), true);    // 풋스위치를 등록해 둔 모습 (키 화면의 페달 칩. 설정은 남지 않는다)
        else if (state == "pick")
            done = pageAs<PracticePage> (page, [] (PracticePage& practice)    // 연습 기록의 흐름 그래프에서 구간 둘을 고른 모습
            {
                double from = 0.0, to = 0.0;
                practice.selectSections (1, 2, from, to);
                practice.tick();
            });
        else if (auto* scorePage = dynamic_cast<ScorePage*> (&page); scorePage != nullptr && state == "bars")
            done = (scorePage->getScoreView().selectBars (4, 5), true);    // 악보 화면: 다섯째 · 여섯째 마디를 고른 모습
        else if (scorePage != nullptr && state == "uncertain")
            done = (scorePage->goToNextUncertain(), scorePage->getScoreView().getFocusNote() >= 0);    // 첫 애매한 음표를 짚은 모습
        else if (scorePage != nullptr && state == "tempofix")
            done = (scorePage->openTempoFix(), scorePage->isTempoFixOpen());    // [박자 고치기] 작은 창을 연 모습
        else if (scorePage != nullptr && state == "record")
            done = (scorePage->toggleRecording(), headless->getSession().isScoreRecording());    // 악보 화면에서 받아 적는 중
        else if (auto& track = headless->getSession().getTrack(); state == "loop" && track.getLength() > 0.0)
            done = (track.setLoop (track.getLength() * 0.25, track.getLength() * 0.45, true), true);    // 찍는 자리(3분의 1)를 걸친 구간을 반복한다

        if (! done)
        {
            std::fprintf (stderr, "screenshot state not made: %s\n", state.toRawUTF8());
            screenshotStatesApplied = false;
        }
    }
}

bool DrumApplication::previewLamp (const juce::String& state)
{
    // 세션을 돌리지 않고 상태 등에 띄울 상태만 준다 (모양을 보려는 것). 받아 적기는 다른 일 하나와 겹친 모습이다.
    using statusjobs::Job;
    statusjobs::Jobs jobs;

    if (state == "lamp")
    {
        jobs.set (Job::scoreRecording);
        jobs.recordedHits = 37;
        jobs.set (Job::makingVideo);
        jobs.videoProgress = 0.42f;
    }
    else if (state == "countin")
    {
        jobs.set (Job::scoreRecording);
        jobs.countingIn = true;
        jobs.countInBeats = 4;
        jobs.countInBeat = 2;
    }
    else
    {
        jobs.set (Job::makingVideo);
        jobs.videoProgress = 0.42f;
    }

    headless->previewJobs (jobs);
    return headless->getStatusLamp().isVisible();
}

bool DrumApplication::hoverOnScore (juce::Component& page)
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

bool DrumApplication::pressButton (juce::Component& parent, const juce::String& text)
{
    for (auto* child : parent.getChildren())
    {
        // 아이콘만 남은 버튼(좁은 상태 줄)은 이름으로 찾는다.
        if (auto* button = dynamic_cast<juce::Button*> (child);
            button != nullptr && (button->getButtonText() == text || (button->getButtonText().isEmpty() && button->getName() == text)) && button->onClick != nullptr)
        {
            button->onClick();
            return true;
        }

        if (pressButton (*child, text))
            return true;
    }

    return false;
}
