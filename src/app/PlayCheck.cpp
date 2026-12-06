// 자체 검사 [play page]: 연주 화면(무대 2)의 자리와 반주 줄의 누르기 규칙.

#include "MainComponent.h"
#include "MouseRouter.h"
#include "PlayPage.h"
#include "ScoreDemo.h"
#include "SelfTestChecks.h"
#include "TrackControls.h"

namespace
{

juce::MouseEvent mouseAt (juce::Component& component, juce::Point<float> position, juce::Point<float> downAt, int clicks, bool dragged)
{
    auto source = juce::Desktop::getInstance().getMainMouseSource();
    const auto now = juce::Time::getCurrentTime();
    return { source, position, juce::ModifierKeys (juce::ModifierKeys::leftButtonModifier), juce::MouseInputSource::defaultPressure,
             juce::MouseInputSource::defaultOrientation, juce::MouseInputSource::defaultRotation,
             juce::MouseInputSource::defaultTiltX, juce::MouseInputSource::defaultTiltY,
             &component, &component, now, downAt, now, clicks, dragged };
}

} // namespace

namespace selftest
{

bool checkPlayPage (MainComponent& main, const juce::File& temp, juce::String& report)
{
    report << "\n[play page]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    auto& session = main.getSession();
    const auto playIndex = MainComponent::pageIndexFromName ("play");
    auto* play = dynamic_cast<PlayPage*> (&main.getPage (playIndex));

    if (play == nullptr)
    {
        expect (false, "the play page exists");
        return false;
    }

    const auto oldSize = main.getBounds();
    const auto scoreWasOn = static_cast<bool> (session.getSetting ("playScore", true));
    main.showPage (playIndex);
    play->setShowingSet (true);

    // 곡과 그 곡의 악보 (보기 악보)
    const auto song = temp.getChildFile ("play-page-check.wav");
    expect (writeSineWav (song, 20.0, 48000.0) && session.loadTrack (song).isEmpty(), "a song opens");
    const auto chosenBefore = session.getScores().getCurrentName();
    expect (session.addScore (makeDemoScore (song), "play-check").isEmpty(), "a score of that song is added");

    // 반주의 길이는 오디오 스레드가 정한다. 장치가 열려 있으면 곧 정해진다.
    for (int i = 0; i < 100 && session.getTrack().getLength() <= 0.0; ++i)
        juce::Thread::sleep (10);

    auto& kit = play->getKitView();
    auto& stand = play->getStand();
    auto& strip = play->getTrackStrip();

    const auto overlaps = [] (juce::Rectangle<int> a, juce::Rectangle<int> b) { return a.intersects (b); };

    for (const auto size : { juce::Point<int> (1440, 900), juce::Point<int> (1120, 760), juce::Point<int> (1000, 680) })
    {
        main.setSize (size.x, size.y);
        session.setSetting ("playScore", true);
        play->tick();
        main.resized();

        const auto label = juce::String (size.x) + "x" + juce::String (size.y) + ": ";
        const auto page = play->getLocalBounds();
        const auto kitBounds = kit.getBounds();
        const auto drawn = kit.getDrawnBounds().translated (static_cast<float> (kitBounds.getX()), static_cast<float> (kitBounds.getY()));

        report << label << "stand " << stand.getBounds().toString() << ", drums " << kitBounds.toString() << ", drawn "
               << drawn.toNearestInt().toString() << ", strip " << strip.getBounds().toString() << "\n";

        expect (stand.areRowsShown() && play->isScoreStripShown(), label + "the score rows show for the song of the score");
        expect (page.contains (stand.getBounds()) && page.contains (kitBounds) && page.contains (strip.getBounds()),
                label + "the stand, the drums and the track strip are inside the page");
        expect (! overlaps (stand.getBounds(), kitBounds) && ! overlaps (strip.getBounds(), kitBounds) && stand.getBottom() < kitBounds.getY()
                    && strip.getY() > kitBounds.getBottom(),
                label + "nothing to press lies over the drums: the stand is above them, the track strip below");
        expect (MouseRouter::visibleScreenArea (kit) == kit.getScreenBounds(), label + "the mouse drum takes the whole drum picture");
        expect (kitBounds.toFloat().contains (drawn), label + "every drum, name and key cap is inside the picture");
        expect (kitBounds.getHeight() * 2 >= page.getHeight() - strip.getHeight() - 8 - 1, label + "the drums keep at least half the height with the score on");

        // 모든 마우스 자리의 가운데가 그림 안에 있다 (어느 패드든 칠 수 있다).
        auto inside = true;

        for (const auto& area : kit.getHitAreas())
            inside = inside && kit.getLocalBounds().toFloat().contains (area.bounds.getCentre());

        expect (inside && ! kit.getHitAreas().empty(), label + "every pad's mouse spot is on the picture");

        // 상태 줄의 보기 도구는 그림 밖 (상태 줄)에 있고 포커스를 갖지 않는다.
        auto* tools = play->getStatusTools();
        auto toolsOk = tools != nullptr && tools->getParentComponent() == &main && ! tools->getScreenBounds().intersects (kit.getScreenBounds());

        if (tools != nullptr)
            for (auto* child : tools->getChildren())
                toolsOk = toolsOk && ! child->getWantsKeyboardFocus() && (! child->isVisible() || tools->getLocalBounds().contains (child->getBounds()));

        expect (toolsOk, label + "the view tools sit in the status bar, inside it, and take no keyboard focus");

        // 보면대 머리줄의 부품은 서로 겹치지 않는다.
        auto headerOk = true;
        const auto& children = stand.getChildren();

        for (int i = 0; i < children.size(); ++i)
            for (int j = i + 1; j < children.size(); ++j)
                if (children[i]->isVisible() && children[j]->isVisible() && children[i] != &stand.getRows() && children[j] != &stand.getRows())
                    headerOk = headerOk && ! children[i]->getBounds().intersects (children[j]->getBounds());

        for (auto* child : children)
            headerOk = headerOk && (! child->isVisible() || stand.getLocalBounds().contains (child->getBounds()));

        expect (headerOk, label + "the stand's header parts do not overlap");

        // 악보를 끄면 머리줄만 남고, 드럼은 커지고, 머리줄과 가장 높은 악기 사이가 48px 넘게 떨어진다.
        const auto withRows = kitBounds.getHeight();
        session.setSetting ("playScore", false);
        play->tick();
        const auto collapsedDrawn = kit.getDrawnBounds().translated (static_cast<float> (kit.getX()), static_cast<float> (kit.getY()));
        report << label << "collapsed: stand " << stand.getBounds().toString() << ", drawn " << collapsedDrawn.toNearestInt().toString() << "\n";
        expect (! stand.areRowsShown() && stand.getHeight() == ScoreStand::heightFor (play->getWidth(), 0.0f) && kit.getHeight() > withRows,
                label + "with the score off only the header stays and the drums grow");
        expect (collapsedDrawn.getY() - static_cast<float> (stand.getBottom()) > 48.0f, label + "the header is more than 48px above the highest instrument");
        expect (MouseRouter::visibleScreenArea (kit) == kit.getScreenBounds(), label + "and the mouse drum still takes the whole picture");
        session.setSetting ("playScore", true);
        play->tick();
    }

    // 받아 적기를 켜도 드럼의 자리는 그대로다.
    {
        main.setSize (1120, 760);
        play->tick();
        const auto before = kit.getBounds();
        const auto beforeDrawn = kit.getDrawnBounds();
        const auto started = session.startScoreRecording (0.0).isEmpty();
        play->tick();
        const auto same = kit.getBounds() == before && kit.getDrawnBounds() == beforeDrawn;
        session.stopScoreRecording();
        play->tick();
        expect (started && same, "starting to write down keeps the drums where they are");
    }

    // 배치 편집: 그림 전체가 자리의 0 ~ 1이고 (맞추지 않는다), 마치면 다시 맞춘다.
    {
        const auto fitted = kit.getDrawnBounds();
        play->setEditing (true);
        const auto editingRows = stand.areRowsShown();
        play->setEditing (false);
        play->tick();
        expect (! editingRows && kit.getDrawnBounds() == fitted, "layout editing folds the score rows and gives the fitted drums back after");
    }

    // 반주 줄: 재생 중에는 손잡이 끌기만, 멈춘 동안은 한 번 눌러 옮긴다. 속도 칸은 끌기로만 바꾼다.
    {
        auto& bar = strip.getBar();
        auto& track = session.getTrack();
        const auto length = track.getLength();

        expect (bar.isSeekByHandleWhilePlaying() && ! strip.getSpeedField().isEditableOnDoubleClick() && ! strip.getSpeedField().getWantsKeyboardFocus(),
                "the strip's bar moves by its handle while playing and its speed takes no typing");

        if (length > 0.0 && bar.getWidth() > 100)
        {
            auto seeks = 0;
            auto lastSeek = -1.0;
            const auto previous = bar.onSeek;
            bar.onSeek = [&seeks, &lastSeek] (double seconds) { ++seeks; lastSeek = seconds; };

            bar.setState (length * 0.5, length, 0.0, 0.0, false);
            const auto handleX = static_cast<float> (bar.getWidth()) * 0.5f;
            const auto farX = static_cast<float> (bar.getWidth()) * 0.1f;
            const auto y = static_cast<float> (bar.getHeight()) * 0.5f;

            // 재생 중: 손잡이에서 먼 곳을 누르거나 두 번 눌러도 옮기지 않는다.
            bar.setPlaying (true);
            const juce::Point<float> far (farX, y);
            bar.mouseDown (mouseAt (bar, far, far, 1, false));
            bar.mouseUp (mouseAt (bar, far, far, 1, false));
            bar.mouseDown (mouseAt (bar, far, far, 2, false));
            bar.mouseDrag (mouseAt (bar, far + juce::Point<float> (20.0f, 0.0f), far, 2, true));
            bar.mouseUp (mouseAt (bar, far, far, 2, false));
            const auto missed = seeks == 0;

            // 손잡이를 눌렀다 떼기만 해도 옮기지 않는다. 끌면 옮긴다.
            const juce::Point<float> handle (handleX, 4.0f);
            bar.mouseDown (mouseAt (bar, handle, handle, 1, false));
            bar.mouseUp (mouseAt (bar, handle, handle, 1, false));
            const auto tapped = seeks == 0;
            bar.mouseDown (mouseAt (bar, handle, handle, 1, false));
            bar.mouseDrag (mouseAt (bar, { handleX + 40.0f, 4.0f }, handle, 1, true));
            bar.mouseUp (mouseAt (bar, { handleX + 40.0f, 4.0f }, handle, 1, true));
            const auto dragged = seeks > 0 && lastSeek > length * 0.5;
            expect (missed && tapped && dragged, "while playing, a click or a double click on the bar does not seek; dragging the handle does");

            // 멈춘 동안: 한 번 눌러 옮긴다.
            bar.setPlaying (false);
            seeks = 0;
            bar.mouseDown (mouseAt (bar, far, far, 1, false));
            bar.mouseUp (mouseAt (bar, far, far, 1, false));
            expect (seeks == 1 && std::abs (lastSeek - length * 0.1) < length * 0.02, "while stopped one click seeks");

            bar.onSeek = previous;
        }
        else
        {
            report << "skipped the bar's mouse rules (no song length yet)\n";
        }

        // 재생 중에는 구간 · 속도를 값으로만 보이고, 멈춘 동안 스위치와 끌기 칸이 된다.
        if (length > 0.0)
        {
            track.setLoop (length * 0.25, length * 0.45, true);
            track.setPlaying (true);
            strip.update();
            const auto playingValues = strip.isShowingValuesOnly() && ! strip.getLoopSwitch().isVisible() && ! strip.getSpeedField().isVisible();
            track.setPlaying (false);
            strip.update();
            const auto stoppedControls = ! strip.isShowingValuesOnly() && strip.getLoopSwitch().isVisible() && strip.getSpeedField().isVisible()
                                      && strip.getLoopSwitch().getToggleState();
            expect (playingValues && stoppedControls, "loop and speed are values while playing and controls while stopped");

            // 구간 스위치를 끄면 반복이 꺼진다.
            strip.getLoopSwitch().setToggleState (false, juce::dontSendNotification);
            strip.getLoopSwitch().onClick();
            expect (! track.isLoopEnabled() && track.getLoopEnd() > track.getLoopStart(), "the loop switch turns looping off and keeps the range");
            track.setLoop (0.0, 0.0, false);
        }
    }

    // 최근 곡: 새것부터, 같은 곡은 하나, 여덟까지, 있는 파일만.
    {
        const auto saved = session.getSetting ("recentTracks", {});
        session.setSetting ("recentTracks", juce::var());
        juce::Array<juce::File> files;

        for (int i = 0; i < 10; ++i)
        {
            const auto file = temp.getChildFile ("recent-" + juce::String (i) + ".wav");
            file.replaceWithText ("x");
            files.add (file);
            transport::rememberTrack (session, file);
        }

        transport::rememberTrack (session, files[5]);
        files[9].deleteFile();
        const auto recent = transport::recentTracks (session);
        expect (recent.size() == transport::maxRecentTracks - 1 && recent[0] == files[5] && recent[1] == files[8] && ! recent.contains (files[9])
                    && ! recent.contains (files[0]),
                "recent songs are newest first, once each, at most eight, and only files that exist");
        session.setSetting ("recentTracks", saved);
    }

    // 타일 보기: 상태 줄에서 바꾸고, 이름 · 키와 배치 편집은 숨는다.
    {
        play->setShowingSet (false);
        play->tick();
        const auto tilesShown = play->getPadGrid().isVisible() && ! kit.isVisible() && ! play->getPadGrid().getBounds().intersects (stand.getBounds());
        play->setShowingSet (true);
        expect (tilesShown, "the tiles take the drums' place under the stand");
    }

    session.setSetting ("playScore", scoreWasOn);
    session.unloadTrack();

    if (session.getScores().getCurrentName() == "play-check")
        session.removeScore();

    session.selectScore (chosenBefore);
    main.setBounds (oldSize);
    return ok;
}

} // namespace selftest
