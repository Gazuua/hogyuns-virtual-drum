// Session의 입력: 마우스 맡기기, MIDI, 키, 키 지정, 페달, 보고 간격 (Session.h).

#include "Session.h"

#include <algorithm>
#include <limits>
#include <utility>

#include "RawKeyboard.h"
#include "Text.h"

void Session::setMouseTargets (std::shared_ptr<const hvd::MouseTargets> targets)
{
    mouseTargets.store (std::move (targets));
}

bool Session::isMouseTakenByInput() const
{
    // 뒤에 있던 창을 눌러 앞으로 가져온 클릭은 입력 스레드가 마우스를 받기 전에 생겼다. 화면 쪽이 치고, 놓친 것으로 세지 않는다.
    return keyboard.isReadingMouse() && keyboard.wasListeningAtCurrentMessage() && mouseTakeover.load (std::memory_order_relaxed)
        && mouseTargets.load() != nullptr;
}

void Session::giveUpMouseTakeover (std::int64_t layout)
{
    mouseTakeover.store (false, std::memory_order_relaxed);
    mouseTargets.store (nullptr);
    mouseGiveUpLayout = layout;
}

void Session::retryMouseTakeover (std::int64_t layout)
{
    if (! hasGivenUpMouseTakeover() || mouseGiveUpLayout == 0 || layout == mouseGiveUpLayout)
        return;

    mouseGiveUpLayout = 0;
    mouseTakeover.store (true, std::memory_order_relaxed);
}

int Session::takeMouseSpot (int pad)
{
    if (! juce::isPositiveAndBelow (pad, hvd::Engine::maxPads))
        return -1;

    return mouseSpots[static_cast<std::size_t> (pad)].exchange (0, std::memory_order_acquire) - 1;
}

void Session::noteMouseSpot (int pad, int spot)
{
    if (juce::isPositiveAndBelow (pad, hvd::Engine::maxPads))
        mouseSpots[static_cast<std::size_t> (pad)].store (spot + 1, std::memory_order_release);
}

void Session::handleMouse (hvd::RawKeyboard::MouseButton button, int x, int y)
{
    // 입력 스레드에서 불린다. 화면이 넘겨 둔 자리에서 누른 자리를 찾아 바로 친다.
    const auto targets = mouseTargets.load();

    if (targets == nullptr || ! mouseTakeover.load (std::memory_order_relaxed))
        return;

    // 화소의 가운데를 누른 것으로 본다.
    const auto* target = targets->find (static_cast<float> (x) + 0.5f, static_cast<float> (y) + 0.5f);

    if (target == nullptr)
        return;

    const auto right = button == hvd::RawKeyboard::MouseButton::right;

    if (right)
    {
        performer.choke (target->chokes);
    }
    else
    {
        // 페달을 따르지 않는 자리는 화면이 그 자리를 번쩍이도록 적어 둔다. 타격보다 먼저 적는다.
        if (! target->followPedals)
            noteMouseSpot (target->pad, target->spot);

        performer.mouseHit (target->pad, target->velocity, target->followPedals);
    }

    rawClicks.push ({ target->spot, right, juce::Time::getMillisecondCounterHiRes() });    // 꽉 차면 버린다 (화면이 가려진 동안)
}

void Session::rebuildMidiTable()
{
    // 다시 만드는 동안 들어온 노트는 어느 킷의 번호인지 모르므로, 엔진이 버리게 맞지 않는 번호를 달아 둔다.
    midiKitSerial.store (std::numeric_limits<std::uint32_t>::max(), std::memory_order_release);

    for (auto& pad : midiPads)
        pad.store (-1, std::memory_order_relaxed);

    if (shownKit == nullptr)
        return;

    for (std::size_t i = 0; i < shownKit->pads.size(); ++i)
    {
        const auto note = shownKit->pads[i].midiNote;

        if (juce::isPositiveAndBelow (note, 128) && midiPads[static_cast<std::size_t> (note)].load (std::memory_order_relaxed) < 0)
            midiPads[static_cast<std::size_t> (note)].store (static_cast<int> (i), std::memory_order_relaxed);
    }

    midiKitSerial.store (shownKit->serial, std::memory_order_release);
}

void Session::handleIncomingMidiMessage (juce::MidiInput*, const juce::MidiMessage& message)
{
    // MIDI 장치의 스레드에서 불린다. 전자 드럼 패드나 건반으로 패드를 친다.
    if (! message.isNoteOn())
        return;

    const auto kitSerial = midiKitSerial.load (std::memory_order_acquire);
    const auto pad = midiPads[static_cast<std::size_t> (message.getNoteNumber() & 127)].load (std::memory_order_relaxed);

    if (pad < 0)
        return;

    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::hit;
    command.pad = static_cast<std::uint16_t> (pad);
    command.velocity = message.getFloatVelocity();
    command.origin.source = hvd::HitSource::midi;
    command.kitSerial = kitSerial;

    // 장치가 여럿이어도 JUCE가 모든 MIDI 콜백을 midiCallbackLock 안에서 하나씩 부르므로 넣는 쪽은 한 번에 하나다.
    engine.postFromAux (command);
}

//==============================================================================
void Session::handleKey (hvd::KeyCode key, bool down)
{
    // 입력 스레드에서 불린다. 화면에 손대지 않고 연주 로직에 넘기기만 한다.
    if (key >= hvd::numKeyCodes)
        return;

    const auto time = hvd::Performer::now();

    if (held[key].exchange (down, std::memory_order_relaxed) != down)
    {
        const auto count = heldCount.fetch_add (down ? 1 : -1, std::memory_order_relaxed) + (down ? 1 : -1);

        if (count > maxHeldCount.load (std::memory_order_relaxed))
            maxHeldCount.store (count, std::memory_order_relaxed);
    }

    if (down)
    {
        // 키 지정을 기다리는 중이면 이 키는 연주하지 않고 화면 쪽에 넘긴다.
        if (captureArmed.exchange (false, std::memory_order_relaxed))
        {
            capturedKey.store (key, std::memory_order_relaxed);
            return;
        }

        if (playingSuspended.load (std::memory_order_relaxed))
            return;

        // 악보를 고치는 동안 Ctrl을 누른 채 친 키는 단축키다 (Ctrl+Z 등).
        constexpr hvd::KeyCode leftControl = 0x1d, rightControl = 0x11d;

        if (controlShortcuts.load (std::memory_order_relaxed) && key != leftControl && key != rightControl
            && (held[leftControl].load (std::memory_order_relaxed) || held[rightControl].load (std::memory_order_relaxed)))
            return;

        // 키 화면의 "누른 키 따라가기"는 연주한 키만 센다. 글자 칸에 적는 키나 키 지정으로 잡힌 키까지 세면
        // 적던 칸이 다른 키로 넘어가 버린다.
        lastKey.store (key, std::memory_order_relaxed);
        keyPressCount.fetch_add (1, std::memory_order_relaxed);

        forwarded[key] = true;
        sessionLog.noteKey (key, true);

        performer.keyDown (key, time);
    }
    else if (forwarded[key])
    {
        // 누름을 넘긴 키만 뗌도 넘긴다. 그래야 뗄 때 치는 방식의 키가 엉뚱하게 울리지 않는다.
        forwarded[key] = false;
        sessionLog.noteKey (key, false);

        performer.keyUp (key, time);
    }
}

bool Session::isKeyHeld (hvd::KeyCode key) const noexcept
{
    return key < hvd::numKeyCodes && held[key].load (std::memory_order_relaxed);
}

bool Session::playsControlKeys() const
{
    const auto mapping = getMapping();

    if (mapping == nullptr)
        return false;

    constexpr hvd::KeyCode leftControl = 0x1d, rightControl = 0x11d;

    for (const auto key : { leftControl, rightControl })
        if (! mapping->onPress[key].empty())
            return true;

    return std::any_of (mapping->pedals.begin(), mapping->pedals.end(),
                        [] (const hvd::Pedal& pedal) { return pedal.key == leftControl || pedal.key == rightControl; });
}

void Session::armKeyCapture (std::function<void (hvd::KeyCode)> callback)
{
    captureCallback = std::move (callback);
    capturedKey.store (-1, std::memory_order_relaxed);
    captureArmed.store (true, std::memory_order_relaxed);
}

void Session::cancelKeyCapture()
{
    captureArmed.store (false, std::memory_order_relaxed);
    capturedKey.store (-1, std::memory_order_relaxed);
    captureCallback = nullptr;
}

//==============================================================================
void Session::applyPedal()
{
    if (pedal.keys.size() > static_cast<std::size_t> (hvd::maxPedalKeys))
        pedal.keys.resize (static_cast<std::size_t> (hvd::maxPedalKeys));

    if (pedal.device.isEmpty() || pedal.keys.empty())
        pedal = {};

    keyboard.setPedal (hvd::RawKeyboard::deviceIdOf (pedal.device.toStdString()), pedal.keys);
    updatePedalConnection();
}

void Session::updatePedalConnection()
{
    seenDeviceChanges = keyboard.getDeviceChangeCount();
    performer.setFootswitchConnected (isPedalConnected());
}

void Session::setPedal (const PedalSetup& newPedal)
{
    pedal = newPedal;
    applyPedal();

    auto* saved = new juce::DynamicObject();
    juce::Array<juce::var> names;

    for (const auto key : pedal.keys)
        names.add (fromUtf8 (hvd::keyName (key)));

    saved->setProperty ("device", pedal.device);
    saved->setProperty ("keys", names);
    setSetting ("pedal", juce::var (saved));
}

bool Session::isPedalConnected() const
{
    const auto id = keyboard.getPedalDevice();

    if (id == 0)
        return false;

    const auto devices = hvd::RawKeyboard::listDevices();
    return std::any_of (devices.begin(), devices.end(), [id] (const auto& device) { return device.id == id; });
}

Session::PedalSetup Session::getPedalLearning (bool& cancelled) const
{
    const auto learned = keyboard.getPedalLearning();
    cancelled = learned.cancelled;

    PedalSetup setup;
    setup.keys = learned.keys;

    // 입력 스레드는 장치를 값으로만 알려 준다. 이름은 꽂혀 있는 장치들에서 찾는다.
    if (learned.device != 0)
        for (const auto& device : hvd::RawKeyboard::listDevices())
            if (device.id == learned.device)
                setup.device = juce::String (device.identity);

    return setup;
}

bool Session::endPedalLearning (bool keep)
{
    if (! keyboard.isPedalLearning())
        return false;

    auto cancelled = false;
    const auto learned = getPedalLearning (cancelled);
    keyboard.endPedalLearning();

    if (! keep || cancelled || learned.device.isEmpty() || learned.keys.empty())
        return false;

    setPedal (learned);
    return true;
}

hvd::ReportInterval Session::getReportInterval (bool ofPedal) const
{
    const auto times = keyboard.getReportTimes (ofPedal);
    return hvd::estimateReportInterval (times);
}
