// --mousecheck: 작은 창을 잠깐 띄워 마우스 좌표와 클릭 맡기기를 본다 (DrumApplication의 멤버).

#include "DrumApplication.h"

#include "CommandLine.h"
#include "MouseRouter.h"
#include "RawKeyboard.h"

void DrumApplication::runMouseCheck (const juce::String& path)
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

void DrumApplication::startBusyMouseCheck (const std::shared_ptr<MouseCheck>& check, juce::Point<int> point, void* window)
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

void DrumApplication::finishBusyMouseCheck (MouseCheck& check)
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

void DrumApplication::checkCoveringWindows (MouseCheck& check)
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
