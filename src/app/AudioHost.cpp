#include "AudioHost.h"

#include <algorithm>
#include <cmath>

#include "Text.h"

namespace
{

const juce::String lowLatencyTypeName ("Windows Audio (Low Latency Mode)");
constexpr int scratchFrames = 4096;    // 이보다 큰 장치 버퍼는 나눠서 처리한다

using hvd::softClip;

constexpr int recordFifoFrames = 131072;    // 48kHz에서 2.7초. 디스크가 그보다 오래 밀리면 그 조각은 빠진다

} // namespace

/** 녹음 파일 쓰기. 오디오 스레드는 잠금 없는 버퍼(AbstractFifo)에 넣기만 하고, 기록 스레드가 5ms마다 꺼내 디스크에 쓴다.
    JUCE의 ThreadedWriter는 넣을 때마다 기록 스레드를 깨우느라 뮤텍스를 잡아서 쓰지 않는다. */
class AudioHost::Recorder final : private juce::TimeSliceClient
{
public:
    Recorder (std::unique_ptr<juce::AudioFormatWriter> fileWriter, juce::TimeSliceThread& threadToUse, int flushEveryFrames)
        : fifo (recordFifoFrames),
          buffer (2, recordFifoFrames),
          writer (std::move (fileWriter)),
          thread (threadToUse),
          flushInterval (flushEveryFrames)
    {
        thread.addTimeSliceClient (this);
    }

    ~Recorder() override
    {
        thread.removeTimeSliceClient (this);    // 하던 쓰기가 끝날 때까지 기다린다

        while (drain() > 0)
        {
        }

        writer.reset();    // 머리에 길이를 적고 파일을 닫는다
    }

    /** 오디오 스레드. 자리가 모자라면 넣지 않고 false. */
    bool write (const float* left, const float* right, int numFrames) noexcept
    {
        if (fifo.getFreeSpace() < numFrames)
            return false;

        const auto scope = fifo.write (numFrames);
        const auto copy = [this, left, right] (int start, int size, int from)
        {
            if (size > 0)
            {
                buffer.copyFrom (0, start, left + from, size);
                buffer.copyFrom (1, start, right + from, size);
            }
        };

        copy (scope.startIndex1, scope.blockSize1, 0);
        copy (scope.startIndex2, scope.blockSize2, scope.blockSize1);
        return true;
    }

private:
    int useTimeSlice() override
    {
        drain();
        return 5;    // 깨우지 않아도 5ms 뒤에 다시 부른다
    }

    /** 버퍼에 든 것을 파일에 쓴다. 쓴 프레임 수. 기록 스레드(멈춘 뒤에는 화면 스레드)만 부른다. */
    int drain()
    {
        const auto ready = fifo.getNumReady();

        if (ready <= 0)
            return 0;

        {
            const auto scope = fifo.read (ready);

            if (scope.blockSize1 > 0)
                writer->writeFromAudioSampleBuffer (buffer, scope.startIndex1, scope.blockSize1);

            if (scope.blockSize2 > 0)
                writer->writeFromAudioSampleBuffer (buffer, scope.startIndex2, scope.blockSize2);
        }

        // 머리의 길이를 고쳐 둔다. 녹음 중에 프로그램이 죽어도 그때까지의 소리가 빈 파일로 보이지 않게.
        if ((sinceFlush += ready) >= flushInterval)
        {
            writer->flush();
            sinceFlush = 0;
        }

        return ready;
    }

    juce::AbstractFifo fifo;
    juce::AudioBuffer<float> buffer;
    std::unique_ptr<juce::AudioFormatWriter> writer;
    juce::TimeSliceThread& thread;
    const int flushInterval;
    int sinceFlush = 0;
};

AudioHost::AudioHost (hvd::Engine& engineToUse, hvd::TrackPlayer& trackToUse)
    : engine (engineToUse),
      track (trackToUse)
{
    for (auto* buffer : { &mixLeft, &mixRight, &clickBuffer, &recordLeft, &recordRight })
        buffer->assign (scratchFrames, 0.0f);
}

AudioHost::~AudioHost()
{
    stop();
}

juce::File AudioHost::getSettingsFile()
{
    return juce::File::getSpecialLocation (juce::File::userApplicationDataDirectory)
               .getChildFile ("HogyunsVirtualDrum")
               .getChildFile ("audio-device.xml");
}

juce::String AudioHost::start (bool rememberSettings)
{
    stop();
    remember = rememberSettings;

    std::unique_ptr<juce::XmlElement> state;

    if (remember && getSettingsFile().existsAsFile())
        state = juce::parseXML (getSettingsFile());

    const auto firstRun = state == nullptr;

    // 저장된 설정이 없으면 저지연 공유 모드로 바로 연다. 일반 공유 모드로 열었다가 바꾸면
    // JUCE가 장치를 닫고 1.5초를 기다리므로, 처음부터 원하는 방식을 지정한다.
    if (firstRun)
        state = createLowLatencyState();

    // 고른 장치는 열려고 한 설정이다. 그 장치가 없어 다른 장치로 열리더라도 파일에는 이것을 남기고, 돌아오면 그리로 옮긴다.
    chosen.reset (state != nullptr && state->hasTagName ("DEVICESETUP") ? new juce::XmlElement (*state) : nullptr);

    auto error = manager.initialise (0, 2, state.get(), true);

    // 지정한 설정으로 열지 못했으면(장치가 바뀌었거나 설정 파일이 잘못됨) 기본 장치로 다시 연다.
    if (manager.getCurrentAudioDevice() == nullptr)
        error = manager.initialise (0, 2, nullptr, true);

    if (firstRun)
        useSmallestBuffer();

    manager.addAudioCallback (this);
    manager.addChangeListener (this);
    rememberChoice();

    openError = error;
    lastWatchMs = juce::Time::getMillisecondCounter();
    lastWatchCallbacks = callbackSerial.load (std::memory_order_relaxed);
    stalledChecks = failedReopens = 0;
    nextReopenMs = lastWatchMs;
    started = true;
    return error;
}

void AudioHost::stop()
{
    stopRecording();

    if (! started)
        return;

    rememberChoice();
    manager.removeChangeListener (this);
    manager.removeAudioCallback (this);
    manager.closeAudioDevice();
    started = false;
}

std::unique_ptr<juce::XmlElement> AudioHost::createLowLatencyState()
{
    for (auto* type : manager.getAvailableDeviceTypes())
    {
        if (type->getTypeName() != lowLatencyTypeName)
            continue;

        type->scanForDevices();
        const auto names = type->getDeviceNames (false);

        if (names.isEmpty())
            return {};

        // 장치 이름을 비워 두면 아무 장치도 열리지 않으므로 기본 출력 장치의 이름을 적는다.
        auto index = juce::jlimit (0, names.size() - 1, type->getDefaultDeviceIndex (false));

        // 검사·도구 실행은 환경 변수 HVD_AUDIO_DEVICE에 적힌 글이 이름에 든 출력 장치를 먼저 연다
        // (본 프로그램이 기본 장치를 독점 모드로 쓰는 동안 다른 장치로 검사를 돌릴 때).
        if (const auto wanted = juce::SystemStats::getEnvironmentVariable ("HVD_AUDIO_DEVICE", {}).trim(); ! remember && wanted.isNotEmpty())
            for (int i = 0; i < names.size(); ++i)
                if (names[i].containsIgnoreCase (wanted))
                {
                    index = i;
                    break;
                }

        auto state = std::make_unique<juce::XmlElement> ("DEVICESETUP");
        state->setAttribute ("deviceType", lowLatencyTypeName);
        state->setAttribute ("audioOutputDeviceName", names[index]);
        state->setAttribute ("audioDeviceBufferSize", 128);
        return state;
    }

    return {};
}

void AudioHost::useSmallestBuffer()
{
    auto* device = manager.getCurrentAudioDevice();

    // 저지연 모드로 열리지 않았으면(지원하지 않는 장치) 기본 버퍼를 그대로 둔다.
    if (device == nullptr || device->getTypeName() != lowLatencyTypeName)
        return;

    auto smallest = 0;

    for (const auto size : device->getAvailableBufferSizes())
        if (smallest == 0 || size < smallest)
            smallest = size;

    if (smallest > 0 && smallest != device->getCurrentBufferSizeSamples())
    {
        auto setup = manager.getAudioDeviceSetup();
        setup.bufferSize = smallest;
        manager.setAudioDeviceSetup (setup, true);
    }
}

std::unique_ptr<juce::XmlElement> AudioHost::settingsToKeep (const juce::XmlElement* chosenSettings, const juce::XmlElement& current,
                                                             bool userIsChoosing)
{
    const auto sameOutput = [] (const juce::XmlElement& a, const juce::XmlElement& b)
    {
        return a.getStringAttribute ("deviceType") == b.getStringAttribute ("deviceType")
            && a.getStringAttribute ("audioOutputDeviceName") == b.getStringAttribute ("audioOutputDeviceName");
    };

    if (userIsChoosing || chosenSettings == nullptr || sameOutput (*chosenSettings, current))
        return std::make_unique<juce::XmlElement> (current);

    auto kept = std::make_unique<juce::XmlElement> (*chosenSettings);
    kept->deleteAllChildElementsWithTagName ("MIDIINPUT");

    for (const auto* input : current.getChildWithTagNameIterator ("MIDIINPUT"))
        kept->addChildElement (new juce::XmlElement (*input));

    for (const auto* name : { "defaultMidiOutput", "defaultMidiOutputDevice" })
    {
        if (current.hasAttribute (name))
            kept->setAttribute (name, current.getStringAttribute (name));
        else
            kept->removeAttribute (name);
    }

    return kept;
}

void AudioHost::rememberChoice()
{
    if (const auto current = manager.createStateXml())
        chosen = settingsToKeep (chosen.get(), *current, choosing);

    if (remember)
        saveSettings();
}

void AudioHost::saveSettings()
{
    if (chosen != nullptr)
    {
        const auto file = getSettingsFile();
        file.getParentDirectory().createDirectory();
        chosen->writeTo (file);
    }
}

void AudioHost::changeListenerCallback (juce::ChangeBroadcaster*)
{
    rememberChoice();
}

void AudioHost::setChoosingDevice (bool isChoosing)
{
    // 창을 닫기 전에 바뀐 것을 고른 것으로 받는다. 바뀌었다는 알림은 창을 닫은 뒤에 올 수 있다.
    if (choosing && ! isChoosing)
        rememberChoice();

    choosing = isChoosing;
    failedReopens = 0;
    nextReopenMs = juce::Time::getMillisecondCounter();
}

juce::String AudioHost::getChosenDeviceName() const
{
    return chosen != nullptr ? chosen->getStringAttribute ("audioOutputDeviceName") : juce::String();
}

bool AudioHost::wantsOutput() const
{
    // 설정 창에서 출력 장치를 "없음"으로 골랐으면 되살리지 않는다.
    return chosen == nullptr || getChosenDeviceName().isNotEmpty();
}

bool AudioHost::isOnChosenDevice() const
{
    if (chosen == nullptr)
        return true;

    const auto* device = manager.getCurrentAudioDevice();
    const auto type = chosen->getStringAttribute ("deviceType");
    return device != nullptr && device->getName() == getChosenDeviceName() && (type.isEmpty() || device->getTypeName() == type);
}

bool AudioHost::isChosenDeviceListed()
{
    const auto name = getChosenDeviceName();

    if (name.isEmpty())
        return false;

    const auto type = chosen->getStringAttribute ("deviceType");

    for (auto* deviceType : manager.getAvailableDeviceTypes())
        if ((type.isEmpty() || deviceType->getTypeName() == type) && deviceType->getDeviceNames (false).contains (name))
            return true;

    return false;
}

void AudioHost::watchDevice (bool now)
{
    if (! started || choosing)
        return;

    const auto nowMs = juce::Time::getMillisecondCounter();
    const auto elapsedMs = nowMs - lastWatchMs;

    if (! now && elapsedMs < 1000)
        return;

    lastWatchMs = nowMs;
    const auto callbacks = callbackSerial.load (std::memory_order_relaxed);    // resetCounters()가 되돌리지 않는 수
    const auto done = callbacks - lastWatchCallbacks;
    lastWatchCallbacks = callbacks;

    auto* device = manager.getCurrentAudioDevice();
    const auto playing = device != nullptr && device->isPlaying();

    // 장치가 열려 있는데 콜백이 기대의 절반도 오지 않는 1초가 이어지면 멈춘 것이다. 독점 모드에서 스트림이 무효가 되면
    // (잠자기 뒤, 드라이버 재시작) 장치는 열린 채 1초에 한 번만 돈다.
    if (! playing)
    {
        stalledChecks = 0;
    }
    else if (elapsedMs >= 500)
    {
        const auto perSecond = device->getCurrentSampleRate() / juce::jmax (1, device->getCurrentBufferSizeSamples());
        stalledChecks = done < perSecond * elapsedMs / 1000.0 * 0.5 ? stalledChecks + 1 : 0;
    }

    const auto healthy = playing && ! isStalled();

    // 고른 장치가 빠져 다른 장치로 내던 중에 그 장치가 돌아왔으면 그리로 옮긴다. 녹음 중에는 옮기지 않는다.
    const auto backToChosen = healthy && ! isOnChosenDevice() && recorder == nullptr && isChosenDeviceListed();

    if (healthy && ! backToChosen)
    {
        failedReopens = 0;
        nextReopenMs = nowMs;    // 다음에 문제가 생기면 바로 다시 연다
        return;
    }

    if (! wantsOutput() || (! now && static_cast<juce::int32> (nowMs - nextReopenMs) < 0))
        return;

    reopen();
    nextReopenMs = nowMs + juce::jmin (60000u, 3000u << failedReopens);
    failedReopens = juce::jmin (failedReopens + 1, 5);
}

void AudioHost::reopen()
{
    // JUCE가 장치를 닫아 두었거나(장치가 빠짐, 세션 만료) 장치가 열린 채 멈췄다. 닫고 고른 설정으로 다시 연다.
    // 그 장치를 못 열면 JUCE가 기본 장치로 연다. 그때도 고른 설정은 그대로 두고 다음에 다시 해 본다.
    std::unique_ptr<juce::XmlElement> wanted;

    if (chosen != nullptr)
        wanted = std::make_unique<juce::XmlElement> (*chosen);

    manager.closeAudioDevice();
    openError = manager.initialise (0, 2, wanted.get(), true);
    stalledChecks = 0;
    lastWatchCallbacks = callbackSerial.load (std::memory_order_relaxed);
    ++reopenCount;
}

juce::String AudioHost::getProblem() const
{
    if (! started)
        return {};

    auto* device = manager.getCurrentAudioDevice();

    if (device == nullptr || ! device->isPlaying() || isStalled())
    {
        if (! wantsOutput())
            return {};

        juce::String text (ko ("소리가 나가지 않아 다시 여는 중"));

        if (const auto reason = openError.upToFirstOccurrenceOf ("\n", false, false).trim(); reason.isNotEmpty())
            text << " (" << reason << ")";

        return text;
    }

    if (! isOnChosenDevice())
    {
        // 같은 장치를 다른 방식으로 연 것이면 방식도 적는다.
        auto current = device->getName();

        if (current == getChosenDeviceName())
            current << " (" << device->getTypeName() << ")";

        return ko ("고른 장치(") + getChosenDeviceName() + ko (") 대신 ") + current + ko ("로 내는 중");
    }

    return {};
}

AudioHost::Status AudioHost::getStatus() const
{
    Status status;

    if (auto* device = manager.getCurrentAudioDevice())
    {
        status.open = device->isPlaying();
        status.typeName = device->getTypeName();
        status.deviceName = device->getName();
        status.sampleRate = device->getCurrentSampleRate();
        status.bufferSize = device->getCurrentBufferSizeSamples();
        status.outputLatency = device->getOutputLatencyInSamples();
    }

    return status;
}

juce::String AudioHost::describe() const
{
    const auto status = getStatus();

    if (! status.open)
        return ko ("열린 오디오 장치가 없습니다");

    const auto bufferMs = status.sampleRate > 0.0 ? 1000.0 * status.bufferSize / status.sampleRate : 0.0;

    juce::String text;
    text << status.typeName << " · " << status.deviceName << " · "
         << juce::String (status.sampleRate, 0) << "Hz · "
         << ko ("버퍼 ") << status.bufferSize << ko ("샘플 (") << juce::String (bufferMs, 2) << "ms)";
    return text;
}

void AudioHost::resetCounters() noexcept
{
    callbackCount.store (0, std::memory_order_relaxed);
    lateCallbacks.store (0, std::memory_order_relaxed);
    peak.store (0.0f, std::memory_order_relaxed);
    maxPeak.store (0.0f, std::memory_order_relaxed);
}

juce::String AudioHost::startRecording (const juce::File& file, bool includeTrack)
{
    stopRecording();

    const auto status = getStatus();

    if (! status.open)
        return ko ("열린 오디오 장치가 없습니다");

    file.getParentDirectory().createDirectory();
    file.deleteFile();

    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

    if (stream == nullptr)
        return ko ("파일을 만들 수 없습니다: ") + file.getFullPathName();

    juce::WavAudioFormat wav;
    auto fileWriter = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (status.sampleRate)
                                                                                   .withNumChannels (2)
                                                                                   .withBitsPerSample (24));

    if (fileWriter == nullptr)
        return ko ("WAV 파일을 쓸 수 없습니다");

    if (! writerThread.isThreadRunning())
        writerThread.startThread();

    // 디스크에는 따로 둔 스레드가 쓴다. 오디오 스레드는 잠금 없는 버퍼에 넣기만 한다.
    recorder = std::make_unique<Recorder> (std::move (fileWriter), writerThread, juce::roundToInt (status.sampleRate));
    recordingFile = file;
    recordingSampleRate = status.sampleRate;
    recordedFrames.store (0, std::memory_order_relaxed);
    droppedFrames.store (0, std::memory_order_relaxed);
    recordingCut.store (false, std::memory_order_relaxed);
    recordIncludesTrack.store (includeTrack, std::memory_order_relaxed);
    activeRecorder.store (recorder.get(), std::memory_order_release);
    return {};
}

void AudioHost::stopRecording()
{
    if (recorder == nullptr)
        return;

    activeRecorder.store (nullptr, std::memory_order_release);

    // 오디오 콜백이 이 기록기를 쓰고 있을 수 있으므로, 콜백이 두 번 지나갈 때까지 기다린 뒤에 닫는다.
    if (manager.getCurrentAudioDevice() != nullptr)
    {
        const auto seen = callbackSerial.load (std::memory_order_relaxed);

        for (int i = 0; i < 100 && callbackSerial.load (std::memory_order_relaxed) - seen < 2; ++i)
            juce::Thread::sleep (2);
    }

    recorder.reset();    // 남은 내용을 디스크에 쓰고 파일을 닫는다
}

double AudioHost::getDroppedSeconds() const noexcept
{
    return static_cast<double> (droppedFrames.load (std::memory_order_relaxed)) / recordingSampleRate;
}

AudioHost::TrackSync AudioHost::getTrackSync() const noexcept
{
    TrackSync sync;
    syncs.latest (sync);
    return sync;
}

AudioHost::TrackSync AudioHost::getTrackSyncAt (std::uint64_t time) const noexcept
{
    TrackSync sync;
    syncs.findNewest ([time] (const TrackSync& s) { return static_cast<std::int64_t> (time - s.clock) >= 0; }, sync);
    return sync;
}

double AudioHost::getRecordedSeconds() const noexcept
{
    return static_cast<double> (recordedFrames.load (std::memory_order_relaxed)) / recordingSampleRate;
}

void AudioHost::audioDeviceAboutToStart (juce::AudioIODevice* device)
{
    const auto sampleRate = device != nullptr ? device->getCurrentSampleRate() : 48000.0;
    const auto bufferSize = device != nullptr ? device->getCurrentBufferSizeSamples() : 0;

    // 녹음 중에 장치가 다른 샘플레이트로 다시 열리면 녹음을 끊는다. 파일 머리의 샘플레이트는 바꿀 수 없다.
    // 콜백이 다시 돌기 전이라 새 레이트의 소리는 한 조각도 들어가지 않는다. 파일은 Session이 닫고 알린다.
    if (activeRecorder.load (std::memory_order_relaxed) != nullptr && sampleRate != recordingSampleRate)
    {
        activeRecorder.store (nullptr, std::memory_order_release);
        recordingCut.store (true, std::memory_order_relaxed);
    }

    engine.prepare (sampleRate);
    track.prepare (sampleRate);
    drumLimiter.prepare (sampleRate);
    expectedPeriodSeconds = sampleRate > 0.0 ? bufferSize / sampleRate : 0.0;
    lastCallbackTicks = 0;
}

void AudioHost::audioDeviceStopped()
{
}

void AudioHost::audioDeviceIOCallbackWithContext (const float* const* /*inputChannelData*/,
                                                  int /*numInputChannels*/,
                                                  float* const* outputChannelData,
                                                  int numOutputChannels,
                                                  int numSamples,
                                                  const juce::AudioIODeviceCallbackContext& /*context*/)
{
    // 오디오 스레드: 여기서는 메모리 할당, 잠금, 파일 접근을 하지 않는다.
    juce::ScopedNoDenormals noDenormals;

    // 콜백이 제때 오지 않으면 소리가 끊겼을 가능성이 높다. 간격이 두 배를 넘으면 센다.
    const auto now = juce::Time::getHighResolutionTicks();

    if (lastCallbackTicks != 0 && expectedPeriodSeconds > 0.0)
    {
        const auto interval = juce::Time::highResolutionTicksToSeconds (now - lastCallbackTicks);

        if (interval > expectedPeriodSeconds * 2.0 + 0.001)
            lateCallbacks.fetch_add (1, std::memory_order_relaxed);
    }

    lastCallbackTicks = now;

    for (int done = 0; done < numSamples; done += scratchFrames)
        processChunk (outputChannelData, numOutputChannels, done, std::min (scratchFrames, numSamples - done));

    callbackCount.fetch_add (1, std::memory_order_relaxed);
    callbackSerial.fetch_add (1, std::memory_order_relaxed);
}

void AudioHost::processChunk (float* const* outputs, int numOutputChannels, int offset, int numSamples) noexcept
{
    const auto count = static_cast<std::size_t> (numSamples);
    auto* left = mixLeft.data();
    auto* right = mixRight.data();
    auto* click = clickBuffer.data();

    std::fill_n (left, count, 0.0f);
    std::fill_n (right, count, 0.0f);
    std::fill_n (click, count, 0.0f);

    // 1. 드럼. 메트로놈은 녹음에 들어가지 않게 따로 받는다.
    const auto clockAtStart = engine.getClock();
    float* const drums[] = { left, right };
    engine.render (drums, 2, numSamples, click);

    const auto gain = masterGain.load (std::memory_order_relaxed);

    for (std::size_t i = 0; i < count; ++i)
    {
        left[i] *= gain;
        right[i] *= gain;
    }

    // 센 타격이 겹쳐 넘치는 꼭대기는 여기서 붙잡는다. 반주까지 더한 뒤에 걸면 킥을 칠 때마다
    // 곡의 음량이 출렁이므로 드럼에만 건다. 미리 보기가 없어서 지연은 늘지 않는다.
    drumLimiter.process (left, right, numSamples);

    auto* writing = activeRecorder.load (std::memory_order_acquire);
    const auto withTrack = recordIncludesTrack.load (std::memory_order_relaxed);

    const auto record = [this, writing, left, right, count, numSamples]() noexcept
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            recordLeft[i] = softClip (left[i]);
            recordRight[i] = softClip (right[i]);
        }

        // 버퍼가 차서 넣지 못한 조각은 녹음 시간에 세지 않고 따로 센다.
        if (writing->write (recordLeft.data(), recordRight.data(), numSamples))
            recordedFrames.fetch_add (numSamples, std::memory_order_relaxed);
        else
            droppedFrames.fetch_add (numSamples, std::memory_order_relaxed);
    };

    if (writing != nullptr && ! withTrack)
        record();

    // 2. 반주
    track.render (left, right, numSamples);

    // 이 조각의 첫 샘플에서 엔진 시계와 반주 위치가 각각 얼마였는지 적어 둔다.
    TrackSync sync;
    sync.clock = clockAtStart;
    sync.position = track.getRenderStartPosition();
    sync.speed = track.getSpeed();
    sync.active = track.wasRenderActive();
    sync.serial = track.getRenderSerial();
    sync.laps = track.getLapCount();

    if (const auto lapFrame = track.getLastLapFrame(); lapFrame >= 0)
        lastLapClock = clockAtStart + static_cast<std::uint64_t> (lapFrame);

    sync.lapClock = lastLapClock;
    syncs.push (sync);

    if (writing != nullptr && withTrack)
        record();

    // 3. 메트로놈을 더하고, 넘치는 부분을 부드럽게 누른다.
    auto blockPeak = 0.0f;

    for (std::size_t i = 0; i < count; ++i)
    {
        const auto clickValue = click[i] * gain;
        left[i] = softClip (left[i] + clickValue);
        right[i] = softClip (right[i] + clickValue);
        blockPeak = std::max ({ blockPeak, std::abs (left[i]), std::abs (right[i]) });
    }

    // 4. 장치 버퍼로 옮긴다. 출력이 한 채널뿐이면 양쪽을 반씩 섞는다.
    const auto muted = outputMuted.load (std::memory_order_relaxed) || everyOutputMuted.load (std::memory_order_relaxed);

    for (int channel = 0; channel < numOutputChannels; ++channel)
    {
        auto* output = outputs[channel];

        if (output == nullptr)
            continue;

        output += offset;

        if (muted)
        {
            std::fill_n (output, count, 0.0f);
        }
        else if (numOutputChannels == 1)
        {
            for (std::size_t i = 0; i < count; ++i)
                output[i] = 0.5f * (left[i] + right[i]);
        }
        else if (channel < 2)
        {
            std::copy_n (channel == 0 ? left : right, count, output);
        }
        else
        {
            std::fill_n (output, count, 0.0f);
        }
    }

    if (blockPeak > peak.load (std::memory_order_relaxed))
        peak.store (blockPeak, std::memory_order_relaxed);

    if (blockPeak > maxPeak.load (std::memory_order_relaxed))
        maxPeak.store (blockPeak, std::memory_order_relaxed);
}
