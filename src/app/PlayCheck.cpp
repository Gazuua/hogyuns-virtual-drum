// 자체 검사 [play page]: 연주 화면(무대 2)의 자리, 키 캡, 상태 줄 도구, Esc, 반주 줄의 누르기 규칙.

#include "KeymapLoader.h"
#include "KitLayout.h"
#include "MainComponent.h"
#include "MouseRouter.h"
#include "PlayPage.h"
#include "StatusJobs.h"
#include "ScoreDemo.h"
#include "SelfTestChecks.h"
#include "TrackControls.h"
#include "core/Mapping.h"

namespace
{

/** 키 캡끼리 겹치지 않고, 보이는 이름은 어느 키 캡과도 겹치지 않는지. 키 캡이 있는 자리 수를 numCaps에 더한다. */
bool labelsClear (KitView& view, int& numCaps)
{
    const auto count = static_cast<int> (view.getItems().size());
    auto clear = true;

    for (int i = 0; i < count; ++i)
    {
        const auto caps = view.getKeyCapsBounds (i);

        if (caps.isEmpty())
            continue;

        ++numCaps;

        for (int j = 0; j < count; ++j)
        {
            if (j == i)
                continue;

            if (j > i)
                clear = clear && ! caps.intersects (view.getKeyCapsBounds (j));

            if (view.isNameShown (j))
                clear = clear && ! caps.intersects (view.getNameBounds (j));
        }
    }

    return clear;
}

/** 상태 줄 도구의 보이는 버튼이 저마다 제 폭을 다 받고, 도구 안에 있고, 서로 겹치지 않는지.
    글을 뺀 버튼은 툴팁에 이름이 있어야 한다. */
bool toolButtonsFit (juce::Component& tools, std::initializer_list<juce::Button*> buttons)
{
    auto fit = true;
    std::vector<juce::Rectangle<int>> placed;

    for (auto* button : buttons)
    {
        if (! button->isVisible())
            continue;

        const auto* chip = dynamic_cast<const ui::SwitchChip*> (button);
        const auto ideal = chip != nullptr ? chip->getIdealWidth() : ui::idealButtonWidth (*button);
        fit = fit && button->getWidth() > 0 && button->getWidth() >= ideal && tools.getLocalBounds().contains (button->getBounds())
           && (button->getButtonText().isNotEmpty() || button->getTooltip().contains (button->getName()));

        for (const auto& other : placed)
            fit = fit && ! other.intersects (button->getBounds());

        placed.push_back (button->getBounds());
    }

    return fit;
}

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

    // 키 캡을 볼 키 배열: 검사의 키 배열(키가 다섯)에 더해 저장소의 키 배열들 (읽기만 한다. 키가 많아 캡이 붐빈다).
    std::vector<std::vector<KitView::Item>> probeItems;

    if (const auto* drumKit = session.getKit())
    {
        auto files = session.getDataRoot().getChildFile ("keymaps").findChildFiles (juce::File::findFiles, false, "*.json");
        files.sort();

        for (const auto& file : files)
        {
            const auto loaded = loadKeymap (file);

            if (! loaded.ok)
                continue;

            std::vector<std::string> warnings;
            const auto mapping = hvd::resolveMapping (loaded.spec, *drumKit, warnings);
            probeItems.push_back (kitlayout::buildItems (*drumKit, mapping.get(), session.getKitDocument()).items);
        }
    }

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

        // 키 캡끼리 겹치지 않고 (겹치는 작은 악기의 캡은 비킨다), 보이는 이름은 어느 키 캡에도 덮이지 않는다.
        {
            auto numCaps = 0;
            auto clear = labelsClear (kit, numCaps);

            for (const auto& items : probeItems)
            {
                KitView probe;
                probe.setItems (items);
                probe.setShowingLabels (true);
                probe.setFitToItems (true, { 2, 8, 6, 8 });
                probe.setBounds (kitBounds);
                clear = labelsClear (probe, numCaps) && clear;
            }

            report << label << "key caps checked: " << numCaps << " (keymaps " << juce::String (1 + probeItems.size()) << ")\n";
            expect (clear && numCaps > 0, label + "key caps do not overlap each other and no shown name lies under a key cap");
        }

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

        // 타일 보기도 같다: 접힌 머리줄과 맨 윗줄 타일 사이가 48px 넘게 떨어진다.
        {
            play->setShowingSet (false);
            play->resized();
            auto& grid = play->getPadGrid();
            const auto firstTile = grid.getTileBounds (0).translated (grid.getX(), grid.getY());
            report << label << "collapsed tiles: first tile " << firstTile.toString() << "\n";
            expect (grid.isVisible() && firstTile.getY() - stand.getBottom() > 48 && page.contains (grid.getBounds()),
                    label + "with tiles too the header is more than 48px above the first row of tiles");
            play->setShowingSet (true);
            play->resized();
        }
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
            const auto playingBar = strip.getBar().getBounds();
            track.setPlaying (false);
            strip.update();
            const auto& speed = strip.getSpeedField();
            const auto stoppedControls = ! strip.isShowingValuesOnly() && strip.getLoopSwitch().isVisible() && speed.isVisible()
                                      && strip.getLoopSwitch().getToggleState() && speed.getWidth() >= 60 && strip.getLocalBounds().contains (speed.getBounds())
                                      && ! speed.getBounds().intersects (strip.getLoopSwitch().getBounds());
            expect (playingValues && stoppedControls, "loop and speed are values while playing and controls while stopped (speed box "
                                                          + speed.getBounds().toString() + ")");

            // 재생을 누르고 멈춰도 막대의 폭은 그대로다 (재생선 손잡이가 옆으로 뛰지 않는다).
            expect (strip.getBar().getBounds() == playingBar, "the strip's bar keeps its place when playing starts and stops ("
                                                                   + playingBar.toString() + " / " + strip.getBar().getBounds().toString() + ")");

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
        const auto toolsHidden = ! play->getLabelsChip().isVisible() && ! play->getEditButton().isVisible() && play->getSilenceButton().isVisible()
                              && play->getViewButton (0).isVisible() && play->getViewButton (0).getToggleState();
        play->setShowingSet (true);
        expect (tilesShown, "the tiles take the drums' place under the stand");
        expect (toolsHidden, "with the tiles the names-and-keys switch and layout editing are hidden, the rest stay");
    }

    // 상태 줄 도구: 폭이 모자라면 '보기' 글 → 보기 전환 아이콘만 → 배치 편집 · 소리 끄기 아이콘만 → 이름 · 키 스위치만으로 줄인다.
    // 어느 폭에서든 부품을 빼지 않고, 보이는 버튼은 제 폭을 다 받고 겹치지 않는다. 가장 작은 폭은 상태 줄에 알린다.
    {
        main.setSize (1000, 680);
        auto* tools = play->getStatusTools();
        const auto minimum = play->getStatusToolsMinimumWidth();
        const auto buttons = { &play->getViewButton (0), &play->getViewButton (1), &play->getLabelsChip(), &play->getEditButton(), &play->getSilenceButton() };
        auto fit = static_cast<int> (tools->getProperties().getWithDefault ("minWidth", -1)) == minimum;
        auto lastForm = -1;
        auto ordered = true;
        juce::String forms;

        for (const auto width : { 720, 520, 470, 400, 330, 280, minimum })
        {
            tools->setSize (width, ui::size::compact);
            const auto form = play->getStatusToolsForm();
            ordered = ordered && form >= lastForm;
            lastForm = form;
            forms << width << "px " << form << ", ";
            fit = toolButtonsFit (*tools, buttons) && fit;

            for (auto* button : buttons)
                fit = fit && button->isVisible();
        }

        report << "status tools forms: " << forms.dropLastCharacters (2) << " (smallest " << minimum << "px)\n";
        tools->setSize (720, ui::size::compact);
        expect (fit && ordered && play->getStatusToolsForm() == 0 && lastForm == 4,
                "the status tools shrink step by step and never drop a part, every shown button gets its whole width");
        main.resized();
    }

    // 키 배열을 고쳐 저장하면 백업이 남는다. 뒤의 백업 검사가 20초 규칙에 걸리지 않게, 여기서 남긴 것은 지운다.
    const auto keymapBackups = [&session]
    {
        juce::Array<juce::File> files;

        for (const auto& entry : session.getBackups().list (session.getKeymapFile()))
            files.add (entry.file);

        return files;
    };

    const auto dropNewBackups = [&keymapBackups] (const juce::Array<juce::File>& before)
    {
        for (const auto& file : keymapBackups())
            if (! before.contains (file))
                file.deleteFile();
    };

    // 상태 줄: 글(킷 · 키 배열)은 제 폭대로 다 보이고, 도구는 글과 지연 · CPU 글 사이에 겹치지 않게 놓인다.
    // 긴 키 배열 이름과 받아 적는 중이라는 글이 붙어도, 1000px 창에서 보기 도구가 하나도 빠지지 않는다.
    {
        const auto backupsBefore = keymapBackups();
        auto& keymap = session.getKeymapDocument();
        const auto oldName = keymap.getName();
        keymap.setName (juce::String::fromUTF8 ("노페달_왼손키보드_오른손마우스 (상태 줄 검사)"));
        session.saveKeymap();
        session.dispatchPendingMessages();
        main.setSize (1000, 680);
        const auto started = session.startScoreRecording (0.0).isEmpty();
        main.refreshStatus();
        play->tick();

        juce::Label* text = nullptr;
        juce::Label* latency = nullptr;

        for (auto* child : main.getChildren())
        {
            if (auto* labelChild = dynamic_cast<juce::Label*> (child))
            {
                if (labelChild->getText().contains (keymap.getName()))
                    text = labelChild;
                else if (labelChild->getText().contains ("CPU"))
                    latency = labelChild;
            }
        }

        auto* tools = play->getStatusTools();
        const auto textWidth = text != nullptr ? ui::textWidth (text->getFont(), text->getText()) : 0;
        const auto whole = text != nullptr && text->getWidth() >= textWidth;
        const auto apart = text != nullptr && latency != nullptr && ! tools->getBounds().intersects (text->getBounds())
                        && tools->getRight() <= latency->getRight() - ui::textWidth (latency->getFont(), latency->getText());
        const auto fit = toolButtonsFit (*tools, { &play->getViewButton (0), &play->getViewButton (1), &play->getLabelsChip(), &play->getEditButton(),
                                                   &play->getSilenceButton() })
                      && play->getLabelsChip().isVisible() && play->getEditButton().isVisible();

        if (text != nullptr)
            report << "status text " << text->getBounds().toString() << " (" << textWidth << "px wanted), tools " << tools->getBounds().toString()
                   << ", form " << play->getStatusToolsForm() << "\n";

        session.stopScoreRecording();
        keymap.setName (oldName);
        session.saveKeymap();
        dropNewBackups (backupsBefore);
        session.dispatchPendingMessages();
        main.refreshStatus();
        expect (started && whole && apart && fit,
                "1000px: the kit and keymap text shows whole while writing down, and the status tools sit between the texts with every part");
    }

    // Esc는 창이 받는다 (MainComponent::keyPressed): 화면이 먼저(배치 편집 중이면 마침), 남으면 소리를 끈다.
    // 키 배열이 Esc를 쓰면 그 키는 드럼이다: 화면에도 소리 끄기에도 넘기지 않는다.
    {
        const auto escape = hvd::keyFromName ("Escape");
        const juce::KeyPress escapeKey (juce::KeyPress::escapeKey);
        expect (escape.has_value(), "the Escape key is known by name");

        play->setShowingSet (true);
        play->setEditing (true);
        const auto editing = kit.isEditing();
        const auto pageTakes = play->escapePressed();
        expect (editing && pageTakes && ! kit.isEditing() && ! play->escapePressed(),
                "Esc ends layout editing; otherwise the play page leaves Esc to the window");

        // 소리 끄기는 엔진이 받아 처리하면 runnerResets가 는다 (패드를 치지 않으므로 뒤의 장치 검사의 타격 수에 섞이지 않는다).
        auto& engine = session.getEngine();
        const auto resetsAfter = [&engine] (std::uint32_t before, int waitMs)
        {
            for (int waited = 0; waited < waitMs && engine.getRunnerResetCount() == before; waited += 10)
                juce::Thread::sleep (10);

            return engine.getRunnerResetCount() != before;
        };

        if (session.getAudio().getStatus().open)
        {
            play->setEditing (true);
            main.keyPressed (escapeKey);
            const auto before = engine.getRunnerResetCount();
            const auto ended = ! kit.isEditing() && ! resetsAfter (before, 100);
            main.keyPressed (escapeKey);
            expect (ended && resetsAfter (before, 500), "the first Esc ends layout editing without stopping the sound, the next one stops every sound");

            // [소리 끄기]는 Esc와 같다. 툴팁에 키가 있다.
            const auto silenceBefore = engine.getRunnerResetCount();
            play->getSilenceButton().onClick();
            expect (resetsAfter (silenceBefore, 500) && play->getSilenceButton().getTooltip().contains ("(Esc)"),
                    "the sound-off button does what Esc does and shows Esc in its tooltip (" + play->getSilenceButton().getTooltip() + ")");
        }
        else
        {
            report << "skipped Esc stopping the sound (the output device is not open)\n";
        }

        // 키 배열에 Esc를 넣으면 그 키는 드럼이다: 배치 편집도 그대로, 소리도 그대로.
        const auto backupsBefore = keymapBackups();
        auto& keymap = session.getKeymapDocument();
        juce::DynamicObject::Ptr binding = new juce::DynamicObject();
        binding->setProperty ("key", "Escape");
        binding->setProperty ("pad", "kick");
        binding->setProperty ("velocity", 1.0);
        const auto at = keymap.addBinding (juce::var (binding.get()));
        session.saveKeymap();
        session.dispatchPendingMessages();
        const auto mapped = escape.has_value() && session.getMapping() != nullptr && ! session.getMapping()->onPress[*escape].empty();

        play->setEditing (true);
        const auto before = engine.getRunnerResetCount();
        main.keyPressed (escapeKey);
        const auto keptEditing = kit.isEditing();
        const auto keptSound = ! resetsAfter (before, session.getAudio().getStatus().open ? 100 : 0);
        play->setEditing (false);
        expect (mapped && keptEditing && keptSound && ! play->getSilenceButton().getTooltip().contains ("Esc"),
                "with Esc in the keymap, Esc is left to the keymap: editing goes on, the sound is not stopped, the tooltip drops the key");

        keymap.removeBinding (at);
        session.saveKeymap();
        dropNewBackups (backupsBefore);
        session.dispatchPendingMessages();
        expect (escape.has_value() && session.getMapping() != nullptr && session.getMapping()->onPress[*escape].empty(), "the keymap is put back");
    }

    // 보면대 머리줄: 악보 화면과 같은 [자동연주 | 악기 ▾], [받아 적기 ▾], 받아 적는 곳. Enter로 자동연주를 켜고 끈다.
    // 상태 등의 [■]는 그 일을 멈출 버튼이 지금 보이지 않을 때만 붙는다 (배치 편집 중에는 [자동연주]가 꺼진다).
    if (session.getAudio().getStatus().open && session.getTrack().getLength() > 0.0)
    {
        auto& autoplay = stand.getAutoplayButton();
        auto& record = stand.getRecordButton();
        session.getTrack().seek (session.getTrack().getLength() / 3.0);
        play->tick();

        const auto enabledBefore = autoplay.getMainButton().isEnabled() && ! autoplay.isMenuHidden() && record.getSplit().isEnabled();
        main.keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
        play->tick();
        const auto started = session.isScoreAutoplaying() && autoplay.getMainButton().getButtonText() == ko ("멈춤");
        main.updateStatusLamp();
        const auto noStopMark = main.getLampJob() == statusjobs::Job::autoplay && ! main.getStatusLamp().hasStop();
        expect (enabledBefore && started && noStopMark, "Enter starts autoplay from the stand; the stand has its stop, so the lamp has no stop mark");

        // 다른 화면에는 [멈춤]이 없으니 상태 등에 [■]가 붙는다 (화면에 묻는다: ui::Page::canStopJob).
        main.showPage (MainComponent::pageIndexFromName ("keys"));
        const auto stopMarkElsewhere = main.getStatusLamp().hasStop();
        main.showPage (playIndex);
        play->tick();
        main.keyPressed (juce::KeyPress (juce::KeyPress::returnKey));
        play->tick();
        main.updateStatusLamp();
        expect (stopMarkElsewhere && ! main.getStatusLamp().hasStop() && ! session.isScoreAutoplaying()
                    && autoplay.getMainButton().getButtonText() == ko ("자동연주"),
                "on a page without the stop button the lamp gets one; Enter again stops autoplay");

        // 받아 적기: [마치기]는 따로 있는 빨간 버튼이고, 받아 적는 동안 [자동연주]는 켜진 악기 목록이다.
        record.getSplit().getMainButton().onClick();
        play->tick();
        const auto recording = session.isScoreRecording() && record.isFinishShown() && ! record.getSplit().isVisible()
                            && autoplay.getListButton().isVisible() && stand.getRecordTarget().getText().isNotEmpty();
        const auto finishHere = play->canStopJob (statusjobs::Job::scoreRecording);
        main.keyPressed (juce::KeyPress (juce::KeyPress::returnKey));    // 받아 적는 동안 Enter는 아무것도 하지 않는다
        const auto stillRecording = session.isScoreRecording();
        record.getFinishButton().onClick();
        play->tick();
        expect (recording && finishHere && stillRecording && ! session.isScoreRecording() && record.getSplit().isVisible(),
                "writing down from the stand: a red finish button, the autoplay list and the target text; Enter does not stop it");
        session.getTrack().setPlaying (false);
    }
    else
    {
        report << "skipped the stand's autoplay and writing down (the output device is not open)\n";
    }

    session.setSetting ("playScore", scoreWasOn);
    session.unloadTrack();

    if (session.getScores().getCurrentName() == "play-check")
        session.removeScore();

    // 곡도 악보도 없으면 받아 적을 곳이 없다: [받아 적기]는 꺼지고 ▾(설정)도 감춘다. 폭은 그대로라 옆 부품이 움직이지 않는다.
    {
        auto& record = stand.getRecordButton();
        play->tick();

        if (session.getScoreRecordingTarget() == Session::ScoreRecording::none)
        {
            const auto& split = record.getSplit();
            expect (! split.isEnabled() && split.isMenuPartHidden() && split.getMainButton().getWidth() == split.getWidth(),
                    "with nowhere to write down, the record button and its menu are off");
        }
        else
        {
            report << "skipped the record button with nowhere to write down (another score is chosen)\n";
        }
    }

    session.selectScore (chosenBefore);
    main.setBounds (oldSize);
    return ok;
}

} // namespace selftest
