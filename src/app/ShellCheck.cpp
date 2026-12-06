// 자체 검사의 한 부분: 화면 틀(윗줄, 상태 등, 상태 줄, 단축키, 설정 창)을 본다.

#include "MainComponent.h"
#include "SelfTestChecks.h"
#include "Shortcuts.h"
#include "StatusJobs.h"

namespace
{

using statusjobs::Job;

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
        const auto onKit = statusjobs::choose (busyJobs(), "kit");
        const auto onPlay = statusjobs::choose (busyJobs(), "play");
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
        const auto counting = statusjobs::choose (countIn, "play");
        expect (counting.state.kind == ui::StatusLamp::Kind::normal && counting.state.beats == 3 && counting.state.beat == 1
                    && counting.state.text == ko ("한 마디 세는 중"),
                "counting in shows its beats in the lamp, not in red");

        statusjobs::Jobs video;
        video.set (Job::makingVideo);
        video.videoProgress = 0.42f;
        const auto making = statusjobs::choose (video, "practice");
        expect (! making.stop && statusjobs::choose (video, "keys").stop && making.state.progress > 0.41f && making.state.tail == "42%",
                "making a video shows its progress and is cancelled on pages without a cancel button");

        expect (! statusjobs::choose ({}, "kit").job.has_value(), "nothing running shows no lamp");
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

            expect (overlaps.isEmpty(), label + ": the header parts do not overlap" + (overlaps.isEmpty() ? juce::String() : " (" + overlaps + ")"));
            expect (parts.lamp.getWidth() >= 125, label + ": the lamp keeps its words, " + juce::String (parts.lamp.getWidth()) + "px"
                                                      + (parts.valueBox ? juce::String() : ", no volume value") + (parts.tapIcon ? ", tap tempo as an icon" : ""));

            if (size.x == 1440)
                expect (std::abs (parts.lamp.getCentreX() - size.x / 2) <= 1 && parts.valueBox && ! parts.tapIcon,
                        label + ": the lamp sits in the middle and nothing is shortened");
        }

        // 메트로놈을 꺼도 고른 줄임은 그대로다 (상태 등이 뜨고 져도 같다).
        const auto before = main.getHeaderParts();
        session.getEngine().setMetronomeOn (false);
        main.previewJobs ({});
        main.resized();
        const auto after = main.getHeaderParts();
        expect (after.valueBox == before.valueBox && after.tapIcon == before.tapIcon && after.tempo.getWidth() == before.tempo.getWidth()
                    && after.slider.getWidth() == before.slider.getWidth() && after.lamp.isEmpty(),
                "turning the metronome or the lamp off does not change how the header is shortened");

        main.setSize (1120, 760);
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
        expect (status.documentsText.isNotEmpty() && status.rightText.contains ("CPU") && status.documents.getRight() <= status.right.getX(),
                "the status line has the kit and keymap on the left and latency and CPU on the right");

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
    // 5. 단축키: 드럼 키는 넘기고, 남은 키로 재생 · 멈춤, 처음으로
    {
        const auto mapping = session.getMapping();
        const auto ctrlSpace = juce::KeyPress (juce::KeyPress::spaceKey, juce::ModifierKeys::ctrlModifier, 0);
        const auto f3 = juce::KeyPress (juce::KeyPress::F3Key), f4 = juce::KeyPress (juce::KeyPress::F4Key);

        expect (shortcuts::actionOf (ctrlSpace, nullptr) == shortcuts::Action::playPause && shortcuts::actionOf (f3, nullptr) == shortcuts::Action::playPause
                    && shortcuts::actionOf (juce::KeyPress (juce::KeyPress::homeKey), nullptr) == shortcuts::Action::toStart
                    && shortcuts::actionOf (juce::KeyPress (juce::KeyPress::escapeKey), nullptr) == shortcuts::Action::soundOff,
                "shortcuts: F3 and Ctrl+Space play, Home and F4 go to the start, Esc turns the sound off");

        const auto spaceIsDrum = mapping != nullptr && ! mapping->onPress[0x39].empty();
        expect (! spaceIsDrum || (! shortcuts::actionOf (ctrlSpace, mapping.get()).has_value() && shortcuts::actionOf (f3, mapping.get()).has_value()),
                "Ctrl+Space is passed to the drums when Space is a drum key, F3 still plays ("
                    + shortcuts::keysOf (shortcuts::Action::playPause, mapping.get()).joinIntoString (", ") + ")");
        // 방향키를 드럼에 붙인 키 배열: 화면에 넘기지 않는다 (악보가 옮겨지지 않는다). Ctrl을 누른 키는 그대로 넘긴다.
        auto arrows = std::make_unique<hvd::Mapping>();
        arrows->onPress[0x14d].push_back ({});    // 오른쪽 방향키
        arrows->onPress[0x47].push_back ({});     // 숫자판 7 (NumLock을 끄면 Home)
        const auto right = juce::KeyPress (juce::KeyPress::rightKey);
        expect (shortcuts::isDrumKey (right, arrows.get()) && ! shortcuts::isDrumKey (juce::KeyPress (juce::KeyPress::leftKey), arrows.get())
                    && ! shortcuts::isDrumKey (juce::KeyPress (juce::KeyPress::rightKey, juce::ModifierKeys::ctrlModifier, 0), arrows.get())
                    && ! shortcuts::actionOf (juce::KeyPress (juce::KeyPress::homeKey), arrows.get()).has_value()
                    && shortcuts::actionOf (f4, arrows.get()) == shortcuts::Action::toStart,
                "arrow keys bound to drums do not move the score; Home on the number pad is passed to the drums, F4 still works");

        expect (shortcuts::tooltip (ko ("재생"), shortcuts::Action::playPause, mapping.get()) == ko ("재생 (F3)")
                    && shortcuts::withKey (ko ("탭 템포"), {}) == ko ("탭 템포"),
                "tooltips write a shortcut one way: name (key)");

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
            const auto rewound = track.getRequestSerial() != serial;

            expect (loaded && playing && paused && rewound, "F3 plays and pauses the song, F4 goes back to its start");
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
        expect (english.isEmpty() && panel->getHeight() > 300, "the settings window shows no English device lists" + (english.isEmpty() ? juce::String() : " (" + english.joinIntoString (", ") + ")"));
        expect (! shortcuts::rows (session.getMapping().get()).empty(), "the settings window lists the shortcuts");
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
