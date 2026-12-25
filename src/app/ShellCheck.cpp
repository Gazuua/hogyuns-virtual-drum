// 자체 검사의 한 부분: 화면 틀(윗줄, 상태 등, 상태 줄, 단축키, 설정 창)을 본다.

#include "KeysPage.h"
#include "MainComponent.h"
#include "ScoreDemo.h"
#include "ScorePage.h"
#include "SelfTestChecks.h"
#include "Shortcuts.h"
#include "StatusJobs.h"

namespace
{

using statusjobs::Job;

/** 상태 등에 띄울 만한 것 전부: 일 하나씩(숫자를 가장 길게), 둘씩(+1), 카운트인(박 3 · 4 · 7). */
std::vector<std::pair<juce::String, statusjobs::Jobs>> everyLamp()
{
    std::vector<std::pair<juce::String, statusjobs::Jobs>> list;

    const auto filled = []
    {
        statusjobs::Jobs jobs;
        jobs.recordedHits = 12345;
        jobs.wavSeconds = 3599.0;
        jobs.takeHits = 12345;
        jobs.markSeconds = 3599.0;
        jobs.videoProgress = 1.0f;
        jobs.backingProgress = 0.99f;
        jobs.autoplayVoices = ko ("악기 3");
        return jobs;
    };

    for (int i = 0; i < statusjobs::numJobs; ++i)
    {
        auto one = filled();
        one.set (static_cast<Job> (i));
        list.push_back ({ "job " + juce::String (i), one });

        auto two = one;
        two.set (static_cast<Job> ((i + 1) % statusjobs::numJobs));
        list.push_back ({ "job " + juce::String (i) + " +1", two });
    }

    for (const auto beats : { 3, 4, 7 })
    {
        auto countIn = filled();
        countIn.set (Job::scoreRecording);
        countIn.set (Job::makingVideo);
        countIn.countingIn = true;
        countIn.countInBeats = beats;
        countIn.countInBeat = 1;
        list.push_back ({ "count-in " + juce::String (beats), countIn });
    }

    return list;
}

/** 윗줄 부품끼리 겹치지 않고 창 안에 있는지. 겹치면 그 이름들을 돌려준다. */
juce::String headerOverlaps (const MainComponent::HeaderParts& parts, int width)
{
    const std::pair<const char*, juce::Rectangle<int>> boxes[] = {
        { "tabs", parts.tabs }, { "lamp", parts.lamp }, { "volume", parts.volume }, { "slider", parts.slider },
        { "tempo", parts.tempo }, { "tap", parts.tap }, { "metronome", parts.metronome }, { "settings", parts.settings },
    };

    juce::StringArray problems;

    for (std::size_t i = 0; i < std::size (boxes); ++i)
    {
        const auto& [name, box] = boxes[i];

        if (box.isEmpty())
            continue;

        if (box.getX() < 0 || box.getRight() > width)
            problems.add (juce::String (name) + " outside");

        for (std::size_t j = i + 1; j < std::size (boxes); ++j)
            if (! boxes[j].second.isEmpty() && box.intersects (boxes[j].second))
                problems.add (juce::String (name) + "/" + boxes[j].first);
    }

    return problems.joinIntoString (", ");
}

statusjobs::Jobs busyJobs()
{
    // 가장 긴 상태 등: 받아 적는 중 · 1,234타 +1 [■]
    statusjobs::Jobs jobs;
    jobs.set (Job::scoreRecording);
    jobs.recordedHits = 1234;
    jobs.set (Job::makingVideo);
    jobs.videoProgress = 0.5f;
    return jobs;
}

} // namespace

bool checkShell (MainComponent& main, const juce::File& temp, juce::String& report)
{
    report << "\n[shell]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    auto& session = main.getSession();
    const auto playIndex = MainComponent::pageIndexFromName ("play");
    const auto kitIndex = MainComponent::pageIndexFromName ("kit");
    main.showPage (playIndex);

    //==============================================================================
    // 1. 상태 등이 띄울 것: 앞선 하나와 +n, 멈출 버튼이 없는 화면에서만 [■]
    {
        // 화면이 멈출 버튼을 가졌는지는 화면에 묻는다 (ui::Page::canStopJob). 여기서는 두 화면을 흉내 낸다.
        const auto noButtons = [] (Job) { return false; };
        const auto withFinish = [] (Job job) { return job == Job::scoreRecording || job == Job::autoplay; };
        const auto onKit = statusjobs::choose (busyJobs(), noButtons);
        const auto onPlay = statusjobs::choose (busyJobs(), withFinish);
        expect (onKit.job == Job::scoreRecording && onKit.state.more == 1 && onKit.state.kind == ui::StatusLamp::Kind::record
                    && onKit.tooltip.contains ("\n") && onKit.state.tail == ko ("1,234타"),
                "the lamp shows the first running job and +1 (" + onKit.tooltip.replace ("\n", " / ") + ")");
        expect (onKit.stop && onKit.stopTooltip == ko ("받아 적기 마치기") && ! onPlay.stop,
                "the lamp's stop button shows only where the page has no stop of its own");

        statusjobs::Jobs countIn;
        countIn.set (Job::scoreRecording);
        countIn.countingIn = true;
        countIn.countInBeats = 3;
        countIn.countInBeat = 1;
        const auto counting = statusjobs::choose (countIn, withFinish);
        expect (counting.state.kind == ui::StatusLamp::Kind::normal && counting.state.beats == 3 && counting.state.beat == 1
                    && counting.state.text == ko ("한 마디 세는 중"),
                "counting in shows its beats in the lamp, not in red");

        statusjobs::Jobs video;
        video.set (Job::makingVideo);
        video.videoProgress = 0.42f;
        const auto making = statusjobs::choose (video, [] (Job job) { return job == Job::makingVideo; });
        expect (! making.stop && statusjobs::choose (video, noButtons).stop && making.state.progress > 0.41f && making.state.tail == "42%",
                "making a video shows its progress and is cancelled on pages without a cancel button");

        expect (! statusjobs::choose ({}, noButtons).job.has_value(), "nothing running shows no lamp");
    }

    //==============================================================================
    // 2. 윗줄: 세 폭에서 부품이 겹치지 않고, 상태 등은 창 가운데 (넓은 창), 좁으면 줄인다.
    {
        main.previewJobs (busyJobs());
        session.getEngine().setMetronomeOn (true);    // 칩이 박 점만큼 넓다
        main.resized();

        for (const auto& size : { juce::Point<int> (1440, 900), juce::Point<int> (1120, 760), juce::Point<int> (1000, 680) })
        {
            main.setSize (size.x, size.y);
            const auto parts = main.getHeaderParts();
            const auto overlaps = headerOverlaps (parts, size.x);
            const auto label = juce::String (size.x) + "x" + juce::String (size.y);

            const auto sliderLength = parts.slider.getWidth() - (parts.valueBox ? MasterGainSlider::valueBoxWidth : 0);
            expect (overlaps.isEmpty(), label + ": the header parts do not overlap" + (overlaps.isEmpty() ? juce::String() : " (" + overlaps + ")"));
            expect (parts.lamp.getWidth() >= 125 && sliderLength >= 64,
                    label + ": the lamp keeps its words, " + juce::String (parts.lamp.getWidth()) + "px, volume slider " + juce::String (sliderLength) + "px"
                        + (parts.valueBox ? juce::String() : ", no volume value") + (parts.tapShort ? ", tap tempo shortened" : ""));

            // 가운데에 두되, [■]가 붙어 넓으면 오른쪽 묶음에 groupGap(16)만큼 떨어져 멈춘다 ([■]는 화면이 정한다: ui::Page::canStopJob).
            // 그렇게 밀려도 가운데에서 상태 등 폭의 절반보다 멀어지지 않는다.
            if (size.x == 1440)
            {
                const auto shift = std::abs (parts.lamp.getCentreX() - size.x / 2);
                expect ((shift <= 1 || (parts.lamp.getRight() >= parts.volume.getX() - 17 && shift <= parts.lamp.getWidth() / 2))
                            && parts.valueBox && ! parts.tapShort,
                        label + ": the lamp sits in the middle (or as near as the right group lets it, " + juce::String (shift) + "px off) and nothing is shortened");
            }
        }

        // 전체 음량 값 상자: 적은 글의 앞쪽 숫자만 읽고 쉼표는 소수점이다 ("1,6"을 16으로 읽어 한도까지 키우지 않는다).
        {
            MasterGainSlider gain (session);
            expect (std::abs (gain.getValueFromText (ko ("×1.60")) - 1.6) < 1.0e-9 && std::abs (gain.getValueFromText ("x2") - 2.0) < 1.0e-9
                        && std::abs (gain.getValueFromText ("1,6") - 1.6) < 1.0e-9 && std::abs (gain.getValueFromText (" 1.25 ") - 1.25) < 1.0e-9,
                    "the volume box reads the leading number of what is typed, a comma as the decimal point (1,6 is 1.6, not 16)");
        }

        // 메트로놈을 꺼도 고른 줄임은 그대로다 (상태 등이 뜨고 져도 같다).
        const auto before = main.getHeaderParts();
        session.getEngine().setMetronomeOn (false);
        main.previewJobs ({});
        main.resized();
        const auto after = main.getHeaderParts();
        expect (after.valueBox == before.valueBox && after.tapShort == before.tapShort && after.tempo.getWidth() == before.tempo.getWidth()
                    && after.slider.getWidth() == before.slider.getWidth() && after.lamp.isEmpty(),
                "turning the metronome or the lamp off does not change how the header is shortened");

        // 상태 등은 어느 일이든, [■]가 있든 없든, 세 폭 모두에서 글이 잘리지 않는다 (줄인 모양으로라도 다 들어간다).
        juce::StringArray clipped;
        auto shown = 0;

        for (const auto& size : { juce::Point<int> (1440, 900), juce::Point<int> (1120, 760), juce::Point<int> (1000, 680) })
        {
            main.setSize (size.x, size.y);

            for (int page = 0; page < MainComponent::numPages; ++page)
            {
                main.showPage (page);

                for (const auto& [name, jobs] : everyLamp())
                {
                    main.previewJobs (jobs);
                    const auto& lamp = main.getStatusLamp();
                    const auto overlaps = headerOverlaps (main.getHeaderParts(), size.x);
                    shown += lamp.isVisible() && ! lamp.getBounds().isEmpty() ? 1 : 0;

                    if (! lamp.isVisible() || lamp.getBounds().isEmpty() || lamp.getIdealWidth() > lamp.getWidth() || overlaps.isNotEmpty())
                        clipped.addIfNotAlreadyThere (juce::String (size.x) + " " + MainComponent::pageNameOf (page) + " " + name + " ("
                                                      + juce::String (lamp.getIdealWidth()) + " > " + juce::String (lamp.getWidth()) + "px" + (overlaps.isEmpty() ? "" : ", " + overlaps) + ")");
                }
            }
        }

        // 카운트인은 좁은 창에서 [■]가 붙어도 박을 보인다 (박 점이나 "2/7").
        main.setSize (1000, 680);
        main.showPage (kitIndex);
        main.previewJobs (everyLamp().back().second);
        const auto narrowCountIn = main.getStatusLamp().getState();
        const auto countInStopRed = main.getStatusLamp().hasStop() && main.getStatusLamp().isStopRecordColoured();
        statusjobs::Jobs videoOnly;
        videoOnly.set (Job::makingVideo);
        main.previewJobs (videoOnly);
        const auto videoStopPlain = main.getStatusLamp().hasStop() && ! main.getStatusLamp().isStopRecordColoured();
        main.previewJobs (everyLamp().back().second);
        expect (countInStopRed && videoStopPlain, "the count-in's stop button is red like writing down's, a video's stays neutral");
        expect (clipped.isEmpty(), "the lamp fits every job with and without its stop button at 1000, 1120 and 1440 (" + juce::String (shown) + " shown"
                                       + (clipped.isEmpty() ? juce::String() : ", clipped: " + clipped.joinIntoString ("; ")) + ")");
        expect (narrowCountIn.beats > 0 || narrowCountIn.tail.contains ("/"),
                "a narrow count-in still shows its beat (" + narrowCountIn.text + " " + narrowCountIn.tail + ")");

        main.previewJobs ({});
        main.showPage (playIndex);
        main.setSize (1120, 760);
    }

    //==============================================================================
    // 2b. 메트로놈 칩을 마우스로 누르면 엔진이 켜지고 박 점이 밝아진다. 켜고 꺼도 윗줄은 움직이지 않는다.
    {
        session.getEngine().setMetronomeOn (false);
        main.resized();
        const auto before = main.getHeaderParts();
        auto* chip = &main.getMetronomeChip();
        // 박 점이 있는 줄만 (칩 오른쪽 안쪽 여백 앞, 가운데 6px)
        const auto tailOf = [&main] (juce::Rectangle<int> box)
        {
            return main.createComponentSnapshot (box.withTrimmedRight (11).removeFromRight (32).withSizeKeepingCentre (32, 6), true, 1.0f);
        };

        if (chip->getBounds() != before.metronome)
        {
            expect (false, "the metronome chip is at its place in the header");
        }
        else
        {
            const auto offImage = tailOf (before.metronome);
            chip->setToggleState (true, juce::sendNotificationSync);    // 마우스로 누른 것과 같은 길: 켜짐이 먼저 바뀌고 onClick
            const auto onParts = main.getHeaderParts();
            const auto onImage = tailOf (onParts.metronome);

            auto differing = 0;

            for (int y = 0; y < offImage.getHeight(); ++y)
                for (int x = 0; x < offImage.getWidth(); ++x)
                    differing += offImage.getPixelAt (x, y) != onImage.getPixelAt (x, y) ? 1 : 0;

            const auto onEngine = session.getEngine().isMetronomeOn();
            chip->setToggleState (false, juce::sendNotificationSync);
            const auto offParts = main.getHeaderParts();

            expect (onEngine && chip->getTailWidth() > 0 && differing > 0 && ! session.getEngine().isMetronomeOn(),
                    "clicking the metronome chip turns the metronome on and lights its dots, clicking again turns it off ("
                        + juce::String (differing) + " pixels changed)");
            expect (onParts.metronome == before.metronome && offParts.metronome == before.metronome && onParts.tempo == before.tempo
                        && onParts.slider == before.slider && onParts.tap == before.tap,
                    "turning the metronome on and off does not move the header");
        }
    }

    //==============================================================================
    // 3. 상태 등은 세션의 일을 띄우고 [■]로 멈춘다. 상태 줄에는 그런 글이 없다.
    {
        main.showPage (kitIndex);
        session.startTake();
        main.updateStatusLamp();
        main.refreshStatus();

        const auto status = main.getStatusParts();
        expect (main.getLampJob() == Job::takeRecording && main.getStatusLamp().isVisible()
                    && main.getStatusLamp().getState().text == ko ("MIDI 기록 중"),
                "a MIDI take shows in the lamp");
        expect (! status.documentsText.contains (ko ("기록")) && ! status.rightText.contains (ko ("기록")) && ! status.rightText.contains (ko ("녹음")),
                "the status line does not repeat it");

        main.stopLampJob();
        expect (! session.isTakeRecording() && ! main.getStatusLamp().isVisible(), "the lamp's stop button stops it");
        main.showPage (playIndex);
    }

    //==============================================================================
    // 4. 상태 줄: 킷 · 키 배열은 왼쪽, 지연 · CPU는 오른쪽, 누르면 킷과 키 배열을 바꾸는 목록
    {
        main.refreshStatus();
        const auto status = main.getStatusParts();
        const auto latencyShown = status.rightText.contains (ko ("지연 ")) || status.rightText.contains (ko ("장치 없음"));
        expect (status.documentsText.isNotEmpty() && status.rightText.contains ("CPU") && latencyShown && status.documents.getRight() <= status.right.getX(),
                "the status line has the kit and keymap on the left and latency and CPU on the right (" + status.rightText + ")");

        // 연주 화면에서는 킷 · 키 배열 글이 누르기를 받지 않는다 (목록이 뜨는 동안 마우스 드럼이 막힌다). 다른 화면에서는 받는다.
        main.showPage (kitIndex);
        const auto onKit = main.getStatusParts().documentsClickable;
        main.showPage (playIndex);
        expect (onKit && ! main.getStatusParts().documentsClickable, "the kit and keymap list opens from the status line except on the play page");

        auto items = 0, ticked = 0, headers = 0;

        const auto menu = main.makeDocumentsMenu();

        for (juce::PopupMenu::MenuItemIterator it (menu); it.next();)
        {
            const auto& item = it.getItem();
            headers += item.isSectionHeader ? 1 : 0;
            items += item.isSectionHeader ? 0 : 1;
            ticked += item.isTicked ? 1 : 0;
        }

        // 검사는 키 배열을 임시 폴더에서 읽으므로 키 배열 쪽은 고른 것이 목록에 없을 수 있다.
        const auto keymapListed = session.getKeymapNames().contains (session.getKeymapName());
        expect (headers == 2 && items >= 2 && ticked == (keymapListed ? 2 : 1),
                "clicking the kit and keymap opens a list of both with the current ones ticked (" + juce::String (items) + " items, "
                    + juce::String (ticked) + " ticked)");
    }

    //==============================================================================
    // 4b. Esc는 화면이 먼저 쓴다: 악보 화면에서 고른 마디를 풀고, 다시 누르면 편집을 마친다. 소리 끄기는 그다음이다.
    {
        const auto scoreIndex = MainComponent::pageIndexFromName ("score");
        auto* scorePage = dynamic_cast<ScorePage*> (&main.getPage (scoreIndex));
        const auto before = session.getScores().getCurrentName();

        if (scorePage == nullptr || session.addScore (makeDemoScore ({}), "shell-esc").isNotEmpty())
        {
            expect (false, "a score for the Esc check");
        }
        else
        {
            main.showPage (scoreIndex);
            scorePage->setEditing (true);
            scorePage->getScoreView().selectBars (1, 2);

            const auto escape = juce::KeyPress (juce::KeyPress::escapeKey);
            auto first = -1, last = -1;
            main.keyPressed (escape);
            const auto barsLetGo = ! scorePage->getScoreView().getSelectedBars (first, last) && scorePage->isEditing();
            main.keyPressed (escape);
            const auto editingDone = ! scorePage->isEditing();

            expect (barsLetGo && editingDone, "Esc goes to the page first: it lets go of the chosen bars, then ends editing");

            session.removeScore();
            session.selectScore (before);
            main.showPage (playIndex);
        }
    }

    //==============================================================================
    // 5. 단축키: 드럼 키는 넘기고, 남은 키로 재생 · 멈춤, 처음으로
    {
        const auto mapping = session.getMapping();
        const auto ctrlSpace = juce::KeyPress (juce::KeyPress::spaceKey, juce::ModifierKeys::ctrlModifier, 0);
        const auto f3 = juce::KeyPress (juce::KeyPress::F3Key), f4 = juce::KeyPress (juce::KeyPress::F4Key);
        const auto home = juce::KeyPress (juce::KeyPress::homeKey), escape = juce::KeyPress (juce::KeyPress::escapeKey);
        const auto mediaPlay = juce::KeyPress (juce::KeyPress::playKey);

        expect (shortcuts::actionOf (ctrlSpace, nullptr) == shortcuts::Action::playPause && shortcuts::actionOf (f3, nullptr) == shortcuts::Action::playPause
                    && shortcuts::actionOf (mediaPlay, nullptr) == shortcuts::Action::playPause
                    && shortcuts::actionOf (home, nullptr) == shortcuts::Action::toStart && ! shortcuts::actionOf (f4, nullptr).has_value()
                    && shortcuts::actionOf (escape, nullptr) == shortcuts::Action::soundOff,
                "shortcuts: F3, Ctrl+Space and the media play key play, Home goes to the start (F4 is not used), Esc turns the sound off");

        const auto spaceIsDrum = mapping != nullptr && ! mapping->onPress[0x39].empty();
        expect (! spaceIsDrum || (! shortcuts::actionOf (ctrlSpace, mapping.get()).has_value() && shortcuts::actionOf (f3, mapping.get()).has_value()),
                "Ctrl+Space is passed to the drums when Space is a drum key, F3 still plays ("
                    + shortcuts::keysOf (shortcuts::Action::playPause, mapping.get()).joinIntoString (", ") + ")");

        // F3은 곁의 F키(F1 · F2 · F4)에 드럼이 있으면 꺼진다 (빗나가 누르면 곡이 멈춘다). 탭 템포 · 메트로놈 키는 드럼이 아니다.
        auto fKeys = std::make_unique<hvd::Mapping>();
        fKeys->onPress[0x3b].push_back ({ hvd::KeyAction::Type::tapTempo });
        fKeys->onPress[0x3c].push_back ({ hvd::KeyAction::Type::metronome });
        fKeys->onPress[0x3f].push_back ({});    // F5 크래시
        const auto f3WithControls = shortcuts::actionOf (f3, fKeys.get()).has_value();
        fKeys->onPress[0x3e].push_back ({});    // F4 드럼
        expect (f3WithControls && ! shortcuts::actionOf (f3, fKeys.get()).has_value(),
                "F3 stays on beside the tap tempo and metronome keys but turns off when F4 is a drum");

        // 키 배열에 적은 미디어 재생 키는 넘긴다. Esc를 드럼 키로 쓰면 Esc도 넘긴다 (화면에도 주지 않는다).
        auto media = std::make_unique<hvd::Mapping>();
        media->onPress[0x122].push_back ({});
        media->onPress[0x01].push_back ({});
        expect (! shortcuts::actionOf (mediaPlay, media.get()).has_value() && ! shortcuts::actionOf (escape, media.get()).has_value()
                    && shortcuts::isDrumKey (escape, media.get()),
                "the media play key and Esc are passed to the drums when the keymap uses them");

        // 방향키를 드럼에 붙인 키 배열: 화면에 넘기지 않는다 (악보가 옮겨지지 않는다). Ctrl을 누른 키는 그대로 넘긴다.
        auto arrows = std::make_unique<hvd::Mapping>();
        arrows->onPress[0x14d].push_back ({});    // 오른쪽 방향키
        arrows->onPress[0x47].push_back ({});     // 숫자판 7 (NumLock을 끄면 Home)
        const auto right = juce::KeyPress (juce::KeyPress::rightKey);
        expect (shortcuts::isDrumKey (right, arrows.get()) && ! shortcuts::isDrumKey (juce::KeyPress (juce::KeyPress::leftKey), arrows.get())
                    && ! shortcuts::isDrumKey (juce::KeyPress (juce::KeyPress::rightKey, juce::ModifierKeys::ctrlModifier, 0), arrows.get())
                    && ! shortcuts::actionOf (home, arrows.get()).has_value(),
                "arrow keys bound to drums do not move the score; Home on the number pad is passed to the drums");

        expect (shortcuts::tooltip (ko ("재생"), shortcuts::Action::playPause, mapping.get()) == ko ("재생 (F3)")
                    && shortcuts::withKey (ko ("탭 템포"), {}) == ko ("탭 템포"),
                "tooltips write a shortcut one way: name (key)");

        // 설정 창 목록: 키마다 한 줄, 꺼진 키도 까닭과 함께 (Space가 드럼 키면 Ctrl+Space가 "드럼 키"로 꺼짐).
        const auto list = shortcuts::rows (mapping.get());
        const auto rowOf = [&list] (const juce::String& keys) -> const shortcuts::Row*
        {
            for (const auto& row : list)
                if (row.keys == keys)
                    return &row;

            return nullptr;
        };

        const auto* ctrlSpaceRow = rowOf ("Ctrl+Space");
        const auto* f4Row = rowOf ("F4");
        const auto* arrowRow = rowOf (ko ("← →"));
        const auto arrowRows = shortcuts::rows (arrows.get());
        const auto arrowsOff = std::any_of (arrowRows.begin(), arrowRows.end(), [] (const shortcuts::Row& row) { return row.keys == ko ("← →") && row.off; });
        const auto arrowsAreDrums = shortcuts::isDrumKey (right, mapping.get()) || shortcuts::isDrumKey (juce::KeyPress (juce::KeyPress::leftKey), mapping.get());
        expect (ctrlSpaceRow != nullptr && ctrlSpaceRow->off == spaceIsDrum && (! spaceIsDrum || ctrlSpaceRow->why.isNotEmpty())
                    && f4Row == nullptr && arrowRow != nullptr && arrowRow->off == arrowsAreDrums && arrowsOff,
                "the shortcut list shows keys that are off and why, and arrow keys bound to drums as off");
        expect (ctrlSpaceRow != nullptr && ctrlSpaceRow->sectionNote.contains (ko ("따라가는 동안은 꺼짐")),
                "the shortcut list notes that the keys anywhere rest while the keys page follows pressed keys");

        // 곡의 길이는 오디오 스레드가 곡을 받은 뒤에 알려진다. 장치가 열리지 않았으면 이 검사는 건너뛴다.
        const auto song = temp.getChildFile ("shell-song.wav");
        selftest::writeSineWav (song, 3.0, 48000.0);
        const auto loaded = session.loadTrack (song).isEmpty();
        auto& track = session.getTrack();

        for (int i = 0; i < 200 && track.getLength() <= 0.0; ++i)
            juce::Thread::sleep (10);

        if (! session.getAudio().getStatus().open || track.getLength() <= 0.0)
        {
            report << "SKIPPED playing by keys: the output device is not open\n";
        }
        else
        {
            main.keyPressed (f3);
            const auto playing = track.isPlaying();
            main.keyPressed (f3);
            const auto paused = ! track.isPlaying();
            const auto serial = track.getRequestSerial();
            main.keyPressed (f4);
            const auto f4Ignored = track.getRequestSerial() == serial && ! track.isPlaying();
            main.keyPressed (home);
            const auto rewound = track.getRequestSerial() != serial;

            expect (loaded && playing && paused && f4Ignored && rewound, "F3 plays and pauses the song, Home goes back to its start, F4 does nothing");

            // 키 배열 화면의 [키 지정]이 키를 기다리는 동안 누른 키는 지정될 키다: 단축키로 쓰지 않는다.
            session.armKeyCapture ([] (hvd::KeyCode) {});
            main.keyPressed (f3);
            const auto ignoredWhileCapturing = ! track.isPlaying();
            session.cancelKeyCapture();
            expect (ignoredWhileCapturing, "a key pressed while the keys page waits for a key is not used as a shortcut");

            // 키 배열 화면에서 [누른 키 따라가기]로 키를 살펴보는 동안에도 F3 · Home · Esc는 단축키가 아니다. 끄면 다시 단축키다.
            if (auto* keysPage = dynamic_cast<KeysPage*> (&main.getPage (MainComponent::pageIndexFromName ("keys"))))
            {
                const auto wasFollowing = keysPage->getFollowButton().getToggleState();
                main.showPage (MainComponent::pageIndexFromName ("keys"));
                keysPage->getFollowButton().setToggleState (true, juce::dontSendNotification);
                const auto before = track.getRequestSerial();
                main.keyPressed (f3);
                main.keyPressed (home);
                const auto ignoredWhileWatching = ! track.isPlaying() && track.getRequestSerial() == before;
                keysPage->getFollowButton().setToggleState (false, juce::dontSendNotification);
                main.keyPressed (f3);
                const auto usedAfter = track.isPlaying();
                main.keyPressed (f3);
                keysPage->getFollowButton().setToggleState (wasFollowing, juce::dontSendNotification);
                main.showPage (playIndex);
                expect (ignoredWhileWatching && usedAfter, "while the keys page follows pressed keys F3 and Home are only looked at, not used");
            }
            else
            {
                expect (false, "the keys page exists");
            }
        }

        session.unloadTrack();
    }

    //==============================================================================
    // 6. 설정 창: 장치 종류 · 버퍼 · 샘플레이트 목록이 한국어, 단축키 목록이 있다.
    {
        expect (koreanDeviceText ("Windows Audio (Exclusive Mode)") == ko ("독점 모드") && koreanDeviceText ("Windows Audio") == ko ("공유 모드")
                    && koreanDeviceText ("144 samples (3.0 ms)") == ko ("144샘플 · 3.0ms") && koreanDeviceText ("48000 Hz") == "48000Hz"
                    && koreanDeviceText ("Speakers (Realtek)") == "Speakers (Realtek)",
                "device lists read in Korean");

        auto panel = makeSettingsPanel (session, 0);
        juce::StringArray english;

        std::function<void (juce::Component&)> visit = [&] (juce::Component& parent)
        {
            for (auto* child : parent.getChildren())
            {
                if (auto* combo = dynamic_cast<juce::ComboBox*> (child); combo != nullptr && combo->isVisible())
                    for (int i = 0; i < combo->getNumItems(); ++i)
                        if (const auto text = combo->getItemText (i); text.contains ("samples") || text.startsWith ("Windows Audio") || text.endsWith (" Hz"))
                            english.add (text);

                visit (*child);
            }
        };

        visit (*panel);
        expect (english.isEmpty() && panel->getHeight() > 200, "the settings window shows no English device lists" + (english.isEmpty() ? juce::String() : " (" + english.joinIntoString (", ") + ")"));
        expect (! shortcuts::rows (session.getMapping().get()).empty(), "the settings window lists the shortcuts");

        // 업데이트 칸: 탭으로 갈 수 있고, 설치한 앱이 아니면(검사 실행) 버튼이 꺼져 있다.
        const auto updatePanel = makeSettingsPanel (session, 3);
        auto hasUpdateTab = false, buttonOff = false;

        std::function<void (juce::Component&)> look = [&] (juce::Component& parent)
        {
            for (auto* child : parent.getChildren())
            {
                if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->isVisible() && ! button->getBounds().isEmpty())
                {
                    hasUpdateTab = hasUpdateTab || (button->getButtonText() == ko ("업데이트") && button->getToggleState());
                    buttonOff = buttonOff || (button->getButtonText() == ko ("새 버전 확인") && ! button->isEnabled());
                }

                look (*child);
            }
        };

        look (*updatePanel);
        expect (hasUpdateTab && buttonOff, "the settings window has an update tab, and an app that was not installed cannot update itself there");

        // 칸마다 그 내용의 높이다 (소리 장치 칸 아래가 단축키 목록 높이만큼 비지 않게).
        const auto screenPanel = makeSettingsPanel (session, 1);
        const auto keysPanel = makeSettingsPanel (session, 2);
        expect (screenPanel->getHeight() < panel->getHeight() && screenPanel->getHeight() < keysPanel->getHeight(),
                "each settings tab is as tall as its contents (" + juce::String (panel->getHeight()) + ", " + juce::String (screenPanel->getHeight())
                    + ", " + juce::String (keysPanel->getHeight()) + "px)");

        // 단축키 목록은 줄마다 한 줄에 다 들어간다: 지금 키 배열, 모든 키가 드럼 키인 키 배열("꺼짐 (드럼 키)"가 붙음),
        // F2만 드럼 키인 키 배열(F3이 "꺼짐 (드럼 키와 한 묶음)").
        auto allDrums = std::make_unique<hvd::Mapping>();

        for (std::size_t code = 1; code < hvd::numKeyCodes; ++code)
            allDrums->onPress[code].push_back ({});

        auto besideF3 = std::make_unique<hvd::Mapping>();
        besideF3->onPress[0x3c].push_back ({});

        juce::StringArray clipped;
        const auto current = session.getMapping();
        const std::array<const hvd::Mapping*, 3> probes { current.get(), allDrums.get(), besideF3.get() };

        for (const auto* probe : probes)
            clipped.addArray (getClippedShortcutRows (*keysPanel, probe));

        clipped.removeDuplicates (false);
        expect (clipped.isEmpty(), "every shortcut row fits on one line, also when its key is off" + (clipped.isEmpty() ? juce::String() : " (" + clipped.joinIntoString (", ") + ")"));
    }

    //==============================================================================
    // 7. 앱 마크가 윗줄 왼쪽에 그려진다.
    {
        const auto area = main.getAppMarkArea();
        const auto image = main.createComponentSnapshot (area, true, 1.0f);
        auto painted = 0;

        for (int y = 0; y < image.getHeight(); ++y)
            for (int x = 0; x < image.getWidth(); ++x)
                painted += image.getPixelAt (x, y).getPerceivedBrightness() > 0.3f ? 1 : 0;

        expect (painted > area.getWidth() * area.getHeight() / 6, "the app mark is drawn at the left of the header (" + juce::String (painted) + " bright pixels)");
    }

    return ok;
}
