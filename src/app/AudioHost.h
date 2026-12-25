#pragma once

#include <juce_audio_utils/juce_audio_utils.h>

#include <atomic>
#include <vector>

#include "core/Engine.h"
#include "core/PeakLimiter.h"
#include "core/SyncRing.h"
#include "core/TrackPlayer.h"

/** 오디오 출력 장치를 열고, 장치가 부를 때마다 엔진(드럼)과 반주 재생기가 만든 소리를 내보낸다.
    내보내는 소리를 WAV 파일로 녹음할 수도 있다.

    드럼에는 전체 음량을 곱한 뒤 리미터(hvd::PeakLimiter)를 걸어, 센 타격이 겹쳐도 꼭대기가 0.9를
    넘지 않게 한다. 반주는 그 뒤에 더하므로 전체 음량과 리미터의 영향을 받지 않는다. */
class AudioHost final : private juce::AudioIODeviceCallback,
                        private juce::ChangeListener
{
public:
    AudioHost (hvd::Engine& engineToUse, hvd::TrackPlayer& trackToUse);
    ~AudioHost() override;

    /** 출력 장치를 연다. 실패하면 이유를 돌려주고, 성공하면 빈 문자열을 돌려준다.

        rememberSettings가 true이면 지난번에 쓰던 장치 설정을 불러오고, 설정을 바꿀 때마다 저장한다.
        저장된 설정이 없으면 저지연 공유 모드를 가장 작은 버퍼로 연다. */
    juce::String start (bool rememberSettings);
    void stop();

    juce::AudioDeviceManager& getDeviceManager() noexcept    { return manager; }

    //==============================================================================
    // 장치를 잃었을 때. 사용자가 고른 장치 설정(chosen)을 따로 들고 있다가 되돌아간다.

    /** 화면 스레드가 poll마다 부른다. 1초에 한 번 장치를 살펴, 장치가 없거나 소리가 멈췄으면(잠자기 뒤, 드라이버 재시작 등)
        고른 장치로 다시 열고, 고른 장치가 빠져 다른 장치로 내던 중에 그 장치가 돌아오면 그리로 옮긴다.
        다시 열어도 안 되면 3초, 6초… 1분까지 간격을 늘려 가며 다시 한다. now가 true면 기다리지 않고 바로 본다 (검사용). */
    void watchDevice (bool now = false);

    /** 장치의 문제를 한 줄로. 없으면 빈 글. 장치가 다시 열리면 지워진다. */
    juce::String getProblem() const;

    /** 설정 창이 열려 있는 동안 true로 둔다. 그동안 바뀐 장치는 사용자가 고른 것으로 삼고, 장치 살피기는 쉰다. */
    void setChoosingDevice (bool isChoosing);

    /** 사용자가 고른 출력 장치의 이름. 없으면 빈 글. */
    juce::String getChosenDeviceName() const;

    /** 장치를 다시 연 횟수 (검사용). */
    int getReopenCount() const noexcept                       { return reopenCount; }

    /** 고른 설정(chosen)과 JUCE가 지금 적어 둔 설정(current)에서 고른 설정으로 남길 것.
        사용자가 고르는 중이 아닌데 장치가 다르면, JUCE가 대체 장치를 열며 MIDI 장치를 다시 연 것이다 (그때 지금 장치를
        고른 장치로 적는다). 장치는 고른 것을 그대로 두고 MIDI 항목만 받는다. 검사에서도 부른다. */
    static std::unique_ptr<juce::XmlElement> settingsToKeep (const juce::XmlElement* chosen, const juce::XmlElement& current,
                                                             bool userIsChoosing);

    struct Status
    {
        bool open = false;    // 장치가 열려 소리를 내고 있다
        juce::String typeName, deviceName;
        double sampleRate = 0.0;
        int bufferSize = 0;
        int outputLatency = 0;
    };

    Status getStatus() const;

    /** 장치 방식, 버퍼 크기, 지연을 한 줄로 적는다. */
    juce::String describe() const;

    int getCallbackCount() const noexcept        { return callbackCount.load (std::memory_order_relaxed); }
    int getLateCallbackCount() const noexcept    { return lateCallbacks.load (std::memory_order_relaxed); }
    void resetCounters() noexcept;

    /** 마지막으로 부른 뒤의 최대 출력 크기(0 ~ 1)를 돌려주고 0으로 되돌린다. */
    float takePeak() noexcept                    { return peak.exchange (0.0f, std::memory_order_relaxed); }

    /** resetCounters()를 부른 뒤의 최대 출력 크기. takePeak()와 달리 읽어도 지워지지 않는다. */
    float getMaxPeak() const noexcept            { return maxPeak.load (std::memory_order_relaxed); }

    /** true이면 모든 처리는 그대로 하되 장치로는 무음을 내보낸다. 소리 없이 검사할 때 쓴다.
        출력 크기 측정과 녹음에는 영향을 주지 않는다. */
    void setOutputMuted (bool shouldMute) noexcept  { outputMuted.store (shouldMute, std::memory_order_relaxed); }

    /** 이 프로그램이 여는 모든 장치로 무음만 내보낸다. 검사와 도구를 돌릴 때 맨 먼저 부른다: 검사가 따로 만드는 세션도 소리를 내지 않는다. */
    static void muteEveryOutput() noexcept          { everyOutputMuted.store (true, std::memory_order_relaxed); }

    double getCpuUsage() const                   { return manager.getCpuUsage(); }

    /** 전체 음량(드럼과 메트로놈에 곱하는 값)의 기본값과 한도. Session과 믹서 화면도 이 값을 쓴다.
        기본값은 2026-11-25에 0.8에서 두 배로 올렸다(사용자 요청: 전체적으로 소리가 작다). */
    static constexpr float defaultMasterGain = 1.6f;
    static constexpr float maxMasterGain = 3.0f;

    void setMasterGain (float newGain) noexcept  { masterGain.store (newGain, std::memory_order_relaxed); }

    /** 엔진 시계와 반주 위치를 한 순간에 짝지은 값. 타격의 시각(엔진 시계)을 곡 안의 위치로 바꿀 때 쓴다. */
    struct TrackSync
    {
        std::uint64_t clock = 0;      // 엔진 시계
        double position = 0.0;        // 그때 장치로 나간 반주의 위치(초). 준비 시간 동안에는 음수
        float speed = 1.0f;           // 재생 속도 배율
        bool active = false;          // 반주가 진행 중인지
        std::uint32_t serial = 0;     // 이 값을 만든 render()가 받아들인 반주 요청 번호 (TrackPlayer::getRenderSerial)
        std::uint32_t laps = 0;       // 구간 반복이 이어 돈 횟수 (TrackPlayer::getLapCount)
        std::uint64_t lapClock = 0;   // 마지막 이음매가 장치로 나간 엔진 시계

        /** 반주에 건 요청(hvd::TrackPlayer::getRequestSerial)을 받아들인 뒤의 값인지. 아니면 요청 전의 옛 위치다. */
        bool reflects (std::uint32_t request) const noexcept   { return static_cast<std::int32_t> (serial - request) >= 0; }

        /** 엔진 시계가 time일 때 몇 번째 바퀴였는지. 마지막 이음매보다 앞이면 그 앞 바퀴다. */
        std::uint32_t lapAt (std::uint64_t time) const noexcept  { return laps > 0 && time < lapClock ? laps - 1 : laps; }

        /** 엔진 시계가 time일 때의 반주 위치. */
        double positionAt (std::uint64_t time, double sampleRate) const noexcept
        {
            if (! active || sampleRate <= 0.0)
                return position;

            const auto elapsed = static_cast<double> (static_cast<std::int64_t> (time - clock)) / sampleRate;
            return position + elapsed * static_cast<double> (speed);
        }
    };

    /** 가장 최근 조각의 짝. */
    TrackSync getTrackSync() const noexcept;

    /** 엔진 시계가 time인 샘플을 낸 조각의 짝. 그 뒤에 구간이 돌거나 자리를 옮겼어도 그 앞의 타격은 그때의 위치로 바꾼다.
        남아 있는 조각(독점 모드에서 3초쯤)보다 오래됐으면 가장 오래된 조각의 짝이다. */
    TrackSync getTrackSyncAt (std::uint64_t time) const noexcept;

    float getMasterGain() const noexcept         { return masterGain.load (std::memory_order_relaxed); }

    //==============================================================================
    /** 내보내는 소리를 WAV(24비트)로 녹음하기 시작한다. 메트로놈 소리는 녹음하지 않는다.
        includeTrack이 false이면 반주를 빼고 드럼만 녹음한다. 실패하면 이유를 돌려준다.
        녹음하는 동안 1초마다 파일 머리의 길이를 고쳐 둔다. 프로그램이 죽어도 그때까지의 소리는 읽힌다. */
    juce::String startRecording (const juce::File& file, bool includeTrack);
    void stopRecording();

    bool isRecording() const noexcept            { return recorder != nullptr; }
    double getRecordedSeconds() const noexcept;
    juce::File getRecordingFile() const          { return recordingFile; }

    /** 디스크가 밀려 녹음에서 빠진 길이(초). 녹음을 시작하면 0이 된다. */
    double getDroppedSeconds() const noexcept;

    /** 녹음 중에 장치가 다른 샘플레이트로 다시 열려 녹음을 끊었으면 true를 한 번 돌려준다. 파일은 stopRecording()으로 닫는다.
        그대로 이어 쓰면 그 뒤가 빠르거나 느리게 들리는 파일이 된다. */
    bool takeRecordingCut() noexcept             { return recordingCut.exchange (false, std::memory_order_relaxed); }

private:
    void audioDeviceIOCallbackWithContext (const float* const* inputChannelData,
                                           int numInputChannels,
                                           float* const* outputChannelData,
                                           int numOutputChannels,
                                           int numSamples,
                                           const juce::AudioIODeviceCallbackContext& context) override;
    void audioDeviceAboutToStart (juce::AudioIODevice* device) override;
    void audioDeviceStopped() override;
    void changeListenerCallback (juce::ChangeBroadcaster* source) override;

    void processChunk (float* const* outputs, int numOutputChannels, int offset, int numSamples) noexcept;

    std::unique_ptr<juce::XmlElement> createLowLatencyState();
    void useSmallestBuffer();
    void rememberChoice();    // JUCE가 적어 둔 설정에서 고른 설정을 고치고, 기억하는 설정이면 파일에 적는다
    void saveSettings();
    static juce::File getSettingsFile();

    bool isOnChosenDevice() const;
    bool isChosenDeviceListed();
    bool wantsOutput() const;
    bool isStalled() const noexcept               { return stalledChecks >= 2; }
    void reopen();

    hvd::Engine& engine;
    hvd::TrackPlayer& track;
    juce::AudioDeviceManager manager;
    bool started = false;
    bool remember = false;

    // 장치 살피기 (화면 스레드)
    std::unique_ptr<juce::XmlElement> chosen;    // 사용자가 고른 장치 설정. 파일에 적고, 장치를 잃었을 때 되돌아갈 곳
    bool choosing = false;                       // 설정 창이 열려 있다
    juce::String openError;                      // 마지막으로 장치를 열 때 난 오류
    juce::uint32 lastWatchMs = 0, nextReopenMs = 0;
    std::uint32_t lastWatchCallbacks = 0;
    int stalledChecks = 0;                       // 콜백이 기대의 절반도 오지 않은 1초가 이어진 수
    int failedReopens = 0, reopenCount = 0;

    std::atomic<float> masterGain { defaultMasterGain };
    std::atomic<float> peak { 0.0f };
    std::atomic<float> maxPeak { 0.0f };
    std::atomic<bool> outputMuted { false };
    static inline std::atomic<bool> everyOutputMuted { false };
    std::atomic<int> callbackCount { 0 };
    std::atomic<int> lateCallbacks { 0 };
    std::atomic<std::uint32_t> callbackSerial { 0 };    // 되돌리지 않는 콜백 수. 녹음을 멈출 때와 장치 살피기가 쓴다

    // 조각마다의 엔진 시계와 반주 위치의 짝. 오디오 스레드가 쓰고 화면 스레드가 읽는다.
    hvd::SyncRing<TrackSync, 1024> syncs;
    std::uint64_t lastLapClock = 0;    // 마지막 이음매의 엔진 시계 (오디오 스레드만)

    // 녹음. recorder는 writerThread보다 먼저 사라져야 하므로 뒤에 둔다.
    class Recorder;
    juce::TimeSliceThread writerThread { "HVD recording" };
    std::unique_ptr<Recorder> recorder;
    std::atomic<Recorder*> activeRecorder { nullptr };    // 오디오 스레드가 쓰는 것. 멈출 때 먼저 비운다
    std::atomic<bool> recordIncludesTrack { true };
    std::atomic<juce::int64> recordedFrames { 0 };
    std::atomic<juce::int64> droppedFrames { 0 };
    std::atomic<bool> recordingCut { false };
    double recordingSampleRate = 48000.0;
    juce::File recordingFile;

    // 오디오 스레드에서만 쓴다.
    juce::int64 lastCallbackTicks = 0;
    double expectedPeriodSeconds = 0.0;
    std::vector<float> mixLeft, mixRight, clickBuffer, recordLeft, recordRight;
    hvd::PeakLimiter drumLimiter;    // 전체 음량을 곱한 드럼에 건다. 반주를 더하기 전이다

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (AudioHost)
};
