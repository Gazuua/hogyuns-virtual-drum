#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <memory>

#include "Effects.h"
#include "Kit.h"
#include "SpscQueue.h"
#include "Stroke.h"

namespace hvd
{

/** 타격이 어디서 비롯됐는지. */
enum class HitSource : std::uint8_t
{
    screen,      // 편집 화면에서 들어 보려고 누른 것. 따로 밝히지 않은 지시도 이것이다
    key,         // 키보드나 페달의 키
    midi,        // MIDI 입력
    replay,      // 기록해 둔 연주를 다시 재생
    autoplay,    // 프로그램이 대신 친 것 (연주 로그의 auto)
    mouse        // 연주 화면의 패드를 마우스로 눌러 친 것
};

/** 타격의 출처. 지시에 적어 보내면 엔진은 풀이하지 않고 HitEvent에 그대로 실어 돌려준다 (연주 로그가 쓴다). */
struct HitOrigin
{
    HitSource source = HitSource::screen;
    std::uint16_t key = 0;      // source가 key일 때 그 키의 번호(KeyCode). 아니면 0

    // 사람이 누른 때가 아니라 이어서 낸 타격: 반복·버즈 롤·패턴의 둘째 타부터(버즈 롤은 튀는 타격도),
    // 더블·플램·드래그의 뒤 타. 엔진과 연주 로직이 켠다. 박자를 잴 때 뺀다.
    bool generated = false;
};

/** 사람이 그 순간에 친 타격인지: 키, 마우스, MIDI로 쳤고 이어서 낸 것이 아니다. 박자를 잴 때 이것만 센다. */
constexpr bool isPlayedByHand (const HitOrigin& origin) noexcept
{
    return ! origin.generated
        && (origin.source == HitSource::key || origin.source == HitSource::mouse || origin.source == HitSource::midi);
}

/** 엔진이 실제로 낸 타격 하나. 화면, 녹화, MIDI 쪽에서 꺼내 쓴다. */
struct HitEvent
{
    std::uint64_t time = 0;     // 엔진이 시작한 뒤로 흐른 샘플 수
    std::uint16_t pad = 0;
    float velocity = 0.0f;
    HitOrigin origin;
    std::uint32_t kitSerial = 0;    // 이 타격을 낸 킷의 번호 (Kit::serial). pad는 그 킷의 번호다
};

/** 다른 스레드가 엔진에 보내는 지시 하나. */
struct EngineCommand
{
    enum class Type : std::uint8_t
    {
        hit,                     // pad를 velocity 세기로 친다. delaySamples 뒤에 울린다
        hitAt,                   // pad를 엔진 시계가 time이 될 때 친다 (리플레이). 이미 지났으면 바로 친다
        chokePad,                // pad에서 울리고 있는 소리를 멈춘다
        allSoundOff,             // 모든 소리와 이어 치기를 멈춘다
        cancelAutoplay,          // 예약해 둔 타격(hitAt) 가운데 프로그램이 대신 치는 것(autoplay)과 예약해 둔 박(clickAt)을 지운다. 울리던 소리는 둔다
        clickAt,                 // 엔진 시계가 time이 될 때 메트로놈 소리를 낸다 (곡의 박을 따르는 메트로놈). pad의 1 비트는 마디의 첫 박,
                                 // 2 비트는 메트로놈이 꺼져 있어도 내는 박이다 (받아 적기 앞의 카운트인)
        setKit,                  // 킷을 바꾼다. 이전 킷은 popRetiredKit()으로 돌려준다
        runnerStart,             // runner 설정대로 pad를 이어 치기 시작한다 (반복, 버즈 롤, 패턴)
        runnerStop,              // runnerId의 이어 치기를 멈춘다
        allRunnersStop,          // 모든 이어 치기를 멈춘다
        setLiveVelocityScale,    // 반복과 버즈 롤의 세기에 곱할 값을 바꾼다 (세기 보조 키)
        setPadParams             // pad의 음량, 팬, 피치, 뮤트를 padParams로 바꾼다
    };

    Type type = Type::hit;
    std::uint16_t pad = 0;
    float velocity = 1.0f;
    std::uint32_t delaySamples = 0;
    std::uint32_t skipSamples = 0;   // hit: 소리의 앞부분을 이만큼(엔진의 샘플 수) 건너뛰고 짧게 키우며 낸다. delaySamples가 0일 때만
    std::uint64_t time = 0;
    std::uint32_t runnerId = 0;
    const Kit* kit = nullptr;
    RunnerParams runner;
    PadParams padParams;
    HitOrigin origin;            // hit, hitAt, runnerStart가 내는 타격의 출처

    // hit, hitAt, runnerStart, chokePad: pad 번호를 정한 킷의 번호 (Kit::serial). 0이 아니고 지금 킷과 다르면 버린다.
    // 킷을 바꾸는 순간 큐에 남은 옛 킷의 번호가 새 킷의 다른 패드를 치지 않게 한다.
    std::uint32_t kitSerial = 0;
};

/** 샘플을 재생하는 사운드 엔진.

    스레드 규칙:
    - render()와 prepare()는 오디오 스레드(또는 오디오가 멈춰 있을 때)에서만 부른다.
    - postFromInput()은 입력 스레드 하나에서만, postFromControl()은 화면 스레드 하나에서만,
      postFromAux()는 그 밖의 스레드 하나(MIDI 입력)에서만 부른다.
    - popRetiredKit()은 화면 스레드에서 부른다.
    - 템포와 메트로놈 설정은 어느 스레드에서나 바꿀 수 있다.

    render() 안에서는 메모리 할당, 잠금, 시스템 호출을 하지 않는다.
*/
class Engine
{
public:
    // 동시에 울릴 수 있는 소리. 버즈 롤(초당 47타 × 스네어 3.4초)과 심벌 스웰을 함께 눌러도 남는다.
    // 쉬는 보이스는 훑지 않으므로(voiceSpan) 늘려도 오디오 스레드의 일은 울리는 만큼만 는다.
    static constexpr int maxVoices = 256;
    static constexpr int maxReleasingVoices = 32;    // 빼앗긴 보이스가 짧게 줄어들며 끝나는 자리
    static constexpr double stealFadeSeconds = 0.003;
    static constexpr double kitSwapFadeSeconds = 0.005;    // 킷을 바꿀 때 울리던 소리를 줄여 끝내는 시간
    static constexpr int maxPads = 128;
    static constexpr int maxRoundRobinLayers = 16;    // 레이어마다 따로 도는 샘플 차례. 이보다 많은 레이어는 차례를 나눠 쓴다
    static constexpr int maxScheduled = 512;
    static constexpr int maxRunners = 32;
    static constexpr int maxBlockFrames = 1024;    // 이보다 큰 블록은 나눠서 처리한다

    Engine() = default;

    /** 오디오가 멈춰 있을 때 부른다. 울리던 소리를 멈추고, 멈춘 동안 쌓인 지시 가운데 킷·패드 설정은 받고 타격은 버린다. */
    void prepare (double newSampleRate) noexcept;

    bool postFromInput (const EngineCommand& command) noexcept;
    bool postFromControl (const EngineCommand& command) noexcept;
    bool postFromAux (const EngineCommand& command) noexcept;

    /** 채널별로 나뉜 출력 버퍼에 소리를 더한다. 이미 들어 있던 소리는 건드리지 않는다.

        clickOutput을 주면 메트로놈 소리를 outputs에 섞지 않고 거기에(한 채널) 더한다.
        녹음에 메트로놈이 들어가지 않게 할 때 쓴다. */
    void render (float* const* outputs, int numChannels, int numFrames, float* clickOutput = nullptr) noexcept;

    /** 엔진이 내려놓은 킷을 하나 돌려준다. 없으면 nullptr. 받은 쪽이 지운다. */
    const Kit* popRetiredKit() noexcept;

    /** 오디오가 멈춘 뒤에만 부른다. 지금 쓰던 킷을 돌려주고 엔진을 비운다. */
    const Kit* detachKit() noexcept;

    //==============================================================================
    // 템포와 메트로놈. 어느 스레드에서나 부를 수 있다.
    void setTempo (float beatsPerMinute) noexcept;
    float getTempo() const noexcept                       { return tempo.load (std::memory_order_relaxed); }
    void setBeatsPerBar (int beats) noexcept;
    int getBeatsPerBar() const noexcept                   { return beatsPerBar.load (std::memory_order_relaxed); }
    void setMetronomeOn (bool shouldBeOn) noexcept        { metronomeOn.store (shouldBeOn, std::memory_order_relaxed); }
    bool isMetronomeOn() const noexcept                   { return metronomeOn.load (std::memory_order_relaxed); }
    void setMetronomeGain (float gain) noexcept           { metronomeGain.store (gain, std::memory_order_relaxed); }

    /** 메트로놈이 밖에서 넘겨 준 박(clickAt)을 따르게 한다: 곡의 박에 맞춘 메트로놈.
        켜 둔 동안에는 스스로 박을 세지 않고 받은 박만 낸다. 끄면 마지막으로 낸 박에 이어서 제 템포로 센다. */
    void setMetronomeFollowing (bool shouldFollow) noexcept   { metronomeFollowing.store (shouldFollow, std::memory_order_relaxed); }
    bool isMetronomeFollowing() const noexcept                { return metronomeFollowing.load (std::memory_order_relaxed); }

    /** 세기 레이어의 경계에서 크기가 튀지 않게 잇는다 (layerStepCorrectionDb). 기본은 켜 둠. */
    void setSmoothLayerSteps (bool shouldSmooth) noexcept { smoothLayerSteps.store (shouldSmooth, std::memory_order_relaxed); }

    /** 메트로놈이 지금까지 친 박의 수. 화면의 박 표시에 쓴다. */
    std::uint32_t getBeatCount() const noexcept           { return beatCount.load (std::memory_order_relaxed); }

    /** 메트로놈이 마지막 박을 친 시각(엔진 시계). 타격이 박에서 얼마나 벗어났는지 잴 때 쓴다. */
    std::uint64_t getLastBeatTime() const noexcept        { return lastBeatTime.load (std::memory_order_relaxed); }

    //==============================================================================
    // 드럼 전체에 거는 이펙트. 어느 스레드에서나 바꿀 수 있다.
    void setFxSettings (const FxSettings& settings) noexcept;
    FxSettings getFxSettings() const noexcept;
    float getGainReductionDb() const noexcept             { return gainReduction.load (std::memory_order_relaxed); }

    double getSampleRate() const noexcept                 { return sampleRateForOthers.load (std::memory_order_relaxed); }

    /** 엔진이 시작한 뒤로 흐른 샘플 수. HitEvent::time과 같은 시계다. */
    std::uint64_t getClock() const noexcept               { return clockForOthers.load (std::memory_order_relaxed); }

    /** 엔진 시계 clock을 초로 바꾼다. 장치를 다시 열어 샘플레이트가 바뀌어도 이어 센다 (바뀌기 전의 시계는
        그때의 샘플레이트로). 시계를 지금 샘플레이트로 나누면 바뀐 뒤에 튀므로, 떨어진 두 시각의 간격은 이것으로 잰다. */
    double secondsAt (std::uint64_t clockValue) const noexcept;

    /** 엔진이 낸 타격을 순서대로 하나 꺼낸다. 없으면 false. 한 스레드에서만 부른다. */
    bool popHitEvent (HitEvent& event) noexcept;

    /** 마지막으로 부른 뒤 pad가 낸 가장 큰 출력 크기를 돌려주고 0으로 되돌린다. */
    float takePadPeak (int pad) noexcept;

    //==============================================================================
    /** 울리는 보이스 수. 빼앗겨 줄어드는 중인 것도 센다. */
    int getActiveVoiceCount() const noexcept              { return activeVoices.load (std::memory_order_relaxed); }

    /** 보이스가 모자라 울리던 소리를 빼앗은 횟수. */
    std::uint32_t getStolenVoiceCount() const noexcept    { return stolenVoices.load (std::memory_order_relaxed); }
    int getActiveRunnerCount() const noexcept             { return activeRunners.load (std::memory_order_relaxed); }

    /** 엔진이 스스로 이어 치기를 멈추거나(소리 끄기, 킷 바꾸기, 장치를 다시 열기) 시작을 버린(칸 부족) 횟수.
        연주 로직이 켜 둔 패턴을 정리할 때 본다. 연주 로직이 보낸 멈춤(allRunnersStop, runnerStop)은 세지 않는다. */
    std::uint32_t getRunnerResetCount() const noexcept    { return runnerResets.load (std::memory_order_acquire); }
    std::uint32_t getHitCount (int pad) const noexcept;
    float getLastVelocity (int pad) const noexcept;

    /** pad를 멈추라는 지시(chokePad)를 처리한 횟수. 화면이 심벌의 흔들림을 멈출 때 쓴다. */
    std::uint32_t getChokeCount (int pad) const noexcept;
    std::uint32_t getDroppedCommandCount() const noexcept { return droppedCommands.load (std::memory_order_relaxed); }

private:
    struct Voice
    {
        const Sample* sample = nullptr;    // nullptr이면 쉬는 보이스
        double position = 0.0;
        double step = 1.0;
        float gainLeft = 0.0f;
        float gainRight = 0.0f;
        float send = 0.0f;                 // 리버브로 보내는 양
        float fade = 1.0f;                 // 초크되면 1에서 0으로 줄어든다
        float fadeStep = 0.0f;             // 0이면 초크되지 않은 상태. 음수이면 0에서 1로 키우는 중 (앞부분을 건너뛰고 낼 때)
        float chokeFadeStep = 0.0f;        // 초크될 때 쓸 fadeStep
        int startOffset = 0;               // 이번 블록에서 몇 프레임 뒤에 시작하는지
        int fadeDelay = 0;                 // 초크가 시작되기까지 남은 프레임
        int group = -1;
        std::uint16_t pad = 0;
        bool sounded = false;              // 한 프레임이라도 냈는지. 아직 안 냈으면 빼앗을 때 줄일 필요 없이 비운다
        bool retiring = false;             // 킷을 바꿀 때 울리던 소리 (옛 킷의 샘플). 다 끝나야 옛 킷을 내려놓는다
        float level = 0.0f;                // 최근에 낸 크기 (봉우리를 잡았다가 천천히 놓는다). 빼앗을 보이스를 고를 때 쓴다
        std::uint64_t serial = 0;          // 시작 순서. 가장 오래된 보이스를 찾는 데 쓴다
    };

    struct ScheduledHit
    {
        std::uint64_t time = 0;
        std::uint16_t pad = 0;
        float velocity = 1.0f;
        HitOrigin origin;
    };

    /** 엔진이 스스로 이어 치는 일 하나. */
    struct Runner
    {
        bool active = false;
        std::uint32_t id = 0;
        std::uint16_t pad = 0;
        float velocity = 1.0f;
        HitOrigin origin;
        RunnerParams params;
        double nextTime = 0.0;             // 다음 타격의 시각 (샘플 단위, 소수 가능)
        double startTime = 0.0;
        double gridTime = 0.0;             // 템포에 맞춘 것: 흔들지 않은 지금 타격의 시각. 다음 격자는 여기에 간격을 더한다
        std::uint32_t count = 0;           // 지금까지 낸 타격(또는 스텝) 수
    };

    /** 드럼 버스와 리버브 센드. 크기가 커서 힙에 둔다. */
    struct Buses
    {
        std::array<float, maxBlockFrames> left {}, right {}, sendLeft {}, sendRight {};
    };

    void handle (const EngineCommand& command) noexcept;
    void takeQueuedSettings() noexcept;
    void renderBlock (float* left, float* right, float* click, int numFrames) noexcept;
    void runRunners (int numFrames) noexcept;
    void emitRunnerHit (Runner& runner, int offset) noexcept;
    void scheduleHit (std::uint64_t time, std::uint16_t pad, float velocity, HitOrigin origin) noexcept;
    void fireScheduled (int numFrames) noexcept;
    void startVoice (std::uint16_t padIndex, float velocity, int offset, HitOrigin origin, std::uint32_t skipSamples = 0) noexcept;
    bool playPad (std::uint16_t padIndex, float velocity, int offset, float gainScale, std::uint32_t skipSamples) noexcept;
    void chokePad (std::uint16_t padIndex, int offset) noexcept;
    void stopAllVoices() noexcept;
    void stopAllRunners() noexcept;
    bool fadeOutForKitSwap() noexcept;
    void retire (const Kit* oldKit, const Kit* newKit) noexcept;
    Voice& allocateVoice (std::uint16_t padIndex, int offset) noexcept;
    void releaseStolenVoice (Voice& voice, int offset) noexcept;
    void mixVoice (Voice& voice, int numFrames, bool withSend) noexcept;    // withSend: 리버브 센드에도 더한다
    void renderMetronome (float* left, float* right, int numFrames) noexcept;
    double samplesPerBeat() const noexcept;
    float nextRandom() noexcept;           // -1 ~ 1

    static void beginFade (Voice& voice, int offset) noexcept;

    double sampleRate = 48000.0;
    const Kit* kit = nullptr;
    const Kit* retiringKit = nullptr;      // 바꾸기 전의 킷. 그 샘플로 울리던 소리가 줄어 끝나면 내려놓는다
    std::uint32_t kitSerial = 0;           // 지금 킷의 번호
    std::uint64_t clock = 0;
    std::uint64_t serialCounter = 0;
    std::uint32_t randomState = 0x2545f491u;
    float liveVelocityScale = 1.0f;

    std::array<Voice, maxVoices> voices {};
    int voiceSpan = 0;                     // voices에서 쓰는 앞쪽 범위. 이 뒤로는 모두 쉬는 보이스다
    std::array<Voice, maxReleasingVoices> releasing {};
    float levelDecay = 1.0f;               // 이번 블록에서 Voice::level을 놓는 배율
    std::array<ScheduledHit, maxScheduled> scheduled {};
    int numScheduled = 0;
    std::array<Runner, maxRunners> runners {};
    std::array<std::array<std::uint32_t, maxRoundRobinLayers>, maxPads> roundRobin {};    // [패드][레이어]
    std::array<PadParams, maxPads> padParams {};
    std::unique_ptr<Buses> buses = std::make_unique<Buses>();
    MasterFx fx;

    // 메트로놈 (오디오 스레드 쪽 상태)
    bool metronomeWasOn = false;
    bool metronomeWasCounting = false;    // 지난 조각에서 스스로 박을 셌다 (켜져 있고 밖의 박을 따르지 않았다)

    struct ScheduledClick
    {
        std::uint64_t time = 0;
        bool accent = false;
        bool always = false;    // 메트로놈이 꺼져 있거나 스스로 세는 중이어도 낸다 (카운트인)
    };

    static constexpr int maxScheduledClicks = 32;
    std::array<ScheduledClick, maxScheduledClicks> scheduledClicks {};    // 밖에서 넘겨 준 박 (clickAt)
    int numScheduledClicks = 0;
    double samplesToNextBeat = 0.0;
    int beatInBar = 0;
    int clickRemaining = 0;
    double clickPhase = 0.0;
    double clickPhaseStep = 0.0;
    float clickGain = 0.0f;
    float clickDecay = 0.0f;

    // 큐는 크기가 커서(지시 하나가 100바이트를 넘는다) 엔진 객체 밖, 힙에 둔다.
    // 엔진을 만들 때 한 번만 할당하므로 오디오 스레드에서는 할당이 일어나지 않는다.
    using InputQueue = SpscQueue<EngineCommand, 1024>;
    using ControlQueue = SpscQueue<EngineCommand, 256>;
    using AuxQueue = SpscQueue<EngineCommand, 256>;
    using RetiredKitQueue = SpscQueue<const Kit*, 16>;
    using HitEventQueue = SpscQueue<HitEvent, 4096>;

    std::unique_ptr<InputQueue> inputQueue = std::make_unique<InputQueue>();
    std::unique_ptr<ControlQueue> controlQueue = std::make_unique<ControlQueue>();
    std::unique_ptr<AuxQueue> auxQueue = std::make_unique<AuxQueue>();
    std::unique_ptr<RetiredKitQueue> retiredKits = std::make_unique<RetiredKitQueue>();
    std::unique_ptr<HitEventQueue> hitEvents = std::make_unique<HitEventQueue>();

    std::array<std::atomic<std::uint32_t>, maxPads> hitCounts {};
    std::array<std::atomic<std::uint32_t>, maxPads> chokeCounts {};
    std::array<std::atomic<float>, maxPads> lastVelocities {};
    std::array<std::atomic<float>, maxPads> padPeaks {};
    std::atomic<int> activeVoices { 0 };
    std::atomic<std::uint32_t> stolenVoices { 0 };
    std::atomic<int> activeRunners { 0 };
    std::atomic<std::uint32_t> runnerResets { 0 };
    std::atomic<std::uint32_t> droppedCommands { 0 };

    std::atomic<float> tempo { 120.0f };
    std::atomic<int> beatsPerBar { 4 };
    std::atomic<bool> metronomeOn { false };
    std::atomic<bool> metronomeFollowing { false };
    std::atomic<bool> smoothLayerSteps { true };
    std::atomic<float> metronomeGain { 0.35f };
    std::atomic<std::uint32_t> beatCount { 0 };
    std::atomic<std::uint64_t> lastBeatTime { 0 };
    std::atomic<float> gainReduction { 0.0f };

    // 이펙트 설정. FxSettings의 항목 순서대로 담는다. 아무도 정하지 않았으면 기본값을 쓴다.
    static constexpr std::size_t numFxValues = 7;
    std::array<std::atomic<float>, numFxValues> fxValues {};
    std::atomic<bool> fxCustom { false };
    std::atomic<double> sampleRateForOthers { 48000.0 };
    std::atomic<std::uint64_t> clockForOthers { 0 };

    // 시계를 초로 바꾸는 기준: timeBaseClock에서 timeBaseSeconds, 그 뒤는 sampleRateForOthers, 그 앞은 previousRate로 센다.
    // prepare()가 바꾸고, 바꾸는 동안에는 timeBaseSequence가 홀수다.
    std::atomic<std::uint32_t> timeBaseSequence { 0 };
    std::atomic<std::uint64_t> timeBaseClock { 0 };
    std::atomic<double> timeBaseSeconds { 0.0 };
    std::atomic<double> previousRate { 0.0 };
};

} // namespace hvd
