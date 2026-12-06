#include "Engine.h"

#include <algorithm>
#include <cmath>
#include <utility>

#if defined (_M_X64) || defined (__x86_64__) || defined (__SSE2__)
 #include <xmmintrin.h>
 #define HVD_HAS_MXCSR 1
#endif

#include "Loudness.h"

namespace hvd
{

namespace
{

constexpr double twoPi = 6.283185307179586;
constexpr double clickSeconds = 0.04;
constexpr double clickFrequency = 1320.0;
constexpr double accentClickFrequency = 1760.0;

/** 아주 작은 수(denormal)를 0으로 다룬다. 조용한 구간이 길면 컴프레서·EQ·리버브의 상태가 denormal로 내려가
    계산이 수십 배 느려진다. 오디오 콜백은 JUCE가 이미 켜 두지만, 영상 만들기처럼 다른 스레드에서 render()를
    부르는 곳도 있어 여기서 켜고 끝나면 되돌린다. */
class ScopedFlushDenormals
{
public:
#ifdef HVD_HAS_MXCSR
    ScopedFlushDenormals() noexcept    : saved (_mm_getcsr())    { _mm_setcsr (saved | flushToZero | denormalsAreZero); }
    ~ScopedFlushDenormals()                                      { _mm_setcsr (saved); }

private:
    static constexpr unsigned int flushToZero = 0x8000;         // _MM_FLUSH_ZERO_ON
    static constexpr unsigned int denormalsAreZero = 0x0040;    // _MM_DENORMALS_ZERO_ON
    unsigned int saved;
#endif
};

} // namespace

void Engine::prepare (double newSampleRate) noexcept
{
    sampleRate = newSampleRate > 0.0 ? newSampleRate : 48000.0;

    // 시계는 이어 간다. 지금까지 흐른 시간을 기준으로 잡고, 그 뒤부터 새 샘플레이트로 센다.
    const auto baseSeconds = secondsAt (clock);
    const auto sequence = timeBaseSequence.load (std::memory_order_relaxed);
    timeBaseSequence.store (sequence + 1, std::memory_order_relaxed);
    std::atomic_thread_fence (std::memory_order_release);
    previousRate.store (sampleRateForOthers.load (std::memory_order_relaxed), std::memory_order_relaxed);
    timeBaseClock.store (clock, std::memory_order_relaxed);
    timeBaseSeconds.store (baseSeconds, std::memory_order_relaxed);
    sampleRateForOthers.store (sampleRate, std::memory_order_relaxed);
    timeBaseSequence.store (sequence + 2, std::memory_order_release);

    stopAllVoices();
    stopAllRunners();
    runnerResets.fetch_add (1, std::memory_order_release);
    numScheduled = 0;
    takeQueuedSettings();

    metronomeWasOn = false;
    samplesToNextBeat = 0.0;
    clickRemaining = 0;

    fx.prepare (sampleRate);
}

double Engine::secondsAt (std::uint64_t clockValue) const noexcept
{
    std::uint64_t baseClock = 0;
    auto baseSeconds = 0.0, rate = 48000.0, earlierRate = 0.0;

    // prepare()가 바꾸는 도중이면(홀수이거나 그새 바뀜) 다시 읽는다.
    for (int attempt = 0; attempt < 64; ++attempt)
    {
        const auto before = timeBaseSequence.load (std::memory_order_acquire);
        baseClock = timeBaseClock.load (std::memory_order_relaxed);
        baseSeconds = timeBaseSeconds.load (std::memory_order_relaxed);
        rate = sampleRateForOthers.load (std::memory_order_relaxed);
        earlierRate = previousRate.load (std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_acquire);

        if ((before & 1u) == 0 && timeBaseSequence.load (std::memory_order_relaxed) == before)
            break;
    }

    const auto samples = static_cast<double> (static_cast<std::int64_t> (clockValue - baseClock));
    const auto rateToUse = samples < 0.0 && earlierRate > 0.0 ? earlierRate : rate;
    return baseSeconds + samples / (rateToUse > 0.0 ? rateToUse : 48000.0);
}

void Engine::takeQueuedSettings() noexcept
{
    // 장치가 멈춘 동안에도 키와 화면은 지시를 보낸다. 그대로 두면 다시 열린 첫 블록에서 쌓인 타격이 한꺼번에 울리고,
    // 큐가 차서 뒤에 온 킷 바꾸기가 버려질 수 있다. 상태를 바꾸는 지시만 받고 타격과 이어 치기는 버린다.
    // prepare()는 오디오 콜백이 돌지 않을 때 불리므로 여기서 큐를 꺼내도 render()와 겹치지 않는다.
    EngineCommand command;

    const auto takeSetting = [this, &command]() noexcept
    {
        if (command.type == EngineCommand::Type::setKit || command.type == EngineCommand::Type::setPadParams
            || command.type == EngineCommand::Type::setLiveVelocityScale)
            handle (command);
    };

    while (controlQueue->pop (command))
        takeSetting();

    while (inputQueue->pop (command))
        takeSetting();

    while (auxQueue->pop (command))
        takeSetting();
}

void Engine::setFxSettings (const FxSettings& settings) noexcept
{
    const float values[numFxValues] = { settings.eqLowDb, settings.eqMidDb, settings.eqHighDb, settings.compAmount,
                                        settings.reverbLevel, settings.reverbSize, settings.reverbDamp };

    for (std::size_t i = 0; i < numFxValues; ++i)
        fxValues[i].store (values[i], std::memory_order_relaxed);

    fxCustom.store (true, std::memory_order_relaxed);
}

FxSettings Engine::getFxSettings() const noexcept
{
    FxSettings settings;

    if (! fxCustom.load (std::memory_order_relaxed))
        return settings;    // 아직 아무도 정하지 않았으면 기본값

    settings.eqLowDb = fxValues[0].load (std::memory_order_relaxed);
    settings.eqMidDb = fxValues[1].load (std::memory_order_relaxed);
    settings.eqHighDb = fxValues[2].load (std::memory_order_relaxed);
    settings.compAmount = fxValues[3].load (std::memory_order_relaxed);
    settings.reverbLevel = fxValues[4].load (std::memory_order_relaxed);
    settings.reverbSize = fxValues[5].load (std::memory_order_relaxed);
    settings.reverbDamp = fxValues[6].load (std::memory_order_relaxed);
    return settings;
}

bool Engine::postFromInput (const EngineCommand& command) noexcept
{
    if (inputQueue->push (command))
        return true;

    droppedCommands.fetch_add (1, std::memory_order_relaxed);
    return false;
}

bool Engine::postFromControl (const EngineCommand& command) noexcept
{
    if (controlQueue->push (command))
        return true;

    droppedCommands.fetch_add (1, std::memory_order_relaxed);
    return false;
}

bool Engine::postFromAux (const EngineCommand& command) noexcept
{
    if (auxQueue->push (command))
        return true;

    droppedCommands.fetch_add (1, std::memory_order_relaxed);
    return false;
}

const Kit* Engine::popRetiredKit() noexcept
{
    const Kit* retired = nullptr;
    return retiredKits->pop (retired) ? retired : nullptr;
}

const Kit* Engine::detachKit() noexcept
{
    stopAllVoices();
    stopAllRunners();
    runnerResets.fetch_add (1, std::memory_order_release);
    numScheduled = 0;
    kitSerial = 0;
    retiringKit = nullptr;    // 가리키는 보이스가 없다. 지우는 것은 넘겨준 쪽이 한다
    return std::exchange (kit, nullptr);
}

void Engine::setTempo (float beatsPerMinute) noexcept
{
    tempo.store (std::clamp (beatsPerMinute, 30.0f, 300.0f), std::memory_order_relaxed);
}

void Engine::setBeatsPerBar (int beats) noexcept
{
    beatsPerBar.store (std::clamp (beats, 1, 16), std::memory_order_relaxed);
}

std::uint32_t Engine::getHitCount (int pad) const noexcept
{
    if (pad < 0 || pad >= maxPads)
        return 0;

    return hitCounts[static_cast<std::size_t> (pad)].load (std::memory_order_relaxed);
}

std::uint32_t Engine::getChokeCount (int pad) const noexcept
{
    if (pad < 0 || pad >= maxPads)
        return 0;

    return chokeCounts[static_cast<std::size_t> (pad)].load (std::memory_order_relaxed);
}

bool Engine::popHitEvent (HitEvent& event) noexcept
{
    return hitEvents->pop (event);
}

float Engine::takePadPeak (int pad) noexcept
{
    if (pad < 0 || pad >= maxPads)
        return 0.0f;

    return padPeaks[static_cast<std::size_t> (pad)].exchange (0.0f, std::memory_order_relaxed);
}

float Engine::getLastVelocity (int pad) const noexcept
{
    if (pad < 0 || pad >= maxPads)
        return 0.0f;

    return lastVelocities[static_cast<std::size_t> (pad)].load (std::memory_order_relaxed);
}

double Engine::samplesPerBeat() const noexcept
{
    return sampleRate * 60.0 / static_cast<double> (tempo.load (std::memory_order_relaxed));
}

float Engine::nextRandom() noexcept
{
    // xorshift32. 오디오 스레드에서만 쓴다.
    randomState ^= randomState << 13;
    randomState ^= randomState >> 17;
    randomState ^= randomState << 5;
    return static_cast<float> (static_cast<std::int32_t> (randomState)) / 2147483648.0f;
}

void Engine::render (float* const* outputs, int numChannels, int numFrames, float* clickOutput) noexcept
{
    const ScopedFlushDenormals flushDenormals;
    EngineCommand command;

    while (controlQueue->pop (command))
        handle (command);

    while (inputQueue->pop (command))
        handle (command);

    while (auxQueue->pop (command))
        handle (command);

    auto* left = numChannels > 0 ? outputs[0] : nullptr;
    auto* right = numChannels > 1 ? outputs[1] : nullptr;

    // 내부 버스의 크기에 맞춰 나눠서 처리한다. 보통의 장치 버퍼(128 ~ 1024)는 한 번에 끝난다.
    for (int done = 0; done < numFrames;)
    {
        const auto count = std::min (numFrames - done, maxBlockFrames);

        renderBlock (left != nullptr ? left + done : nullptr,
                     right != nullptr ? right + done : nullptr,
                     clickOutput != nullptr ? clickOutput + done : nullptr,
                     count);
        done += count;
    }

    clockForOthers.store (clock, std::memory_order_relaxed);
}

void Engine::renderBlock (float* left, float* right, float* click, int numFrames) noexcept
{
    runRunners (numFrames);
    fireScheduled (numFrames);

    // 이펙트 설정은 블록마다 한 번 읽어 센드와 이펙트에 같은 값을 쓴다 (따로 읽으면 그 사이에 리버브가 켜졌을 때
    // 채우지 않은 센드를 읽는다). 리버브가 꺼져 있으면 보이스마다 센드에 더하는 일을 하지 않는다.
    const auto fxSettings = getFxSettings();
    const auto withSend = fxSettings.reverbLevel > 0.0f;

    const auto count = static_cast<std::size_t> (numFrames);
    std::fill_n (buses->left.begin(), count, 0.0f);
    std::fill_n (buses->right.begin(), count, 0.0f);

    if (withSend)
    {
        std::fill_n (buses->sendLeft.begin(), count, 0.0f);
        std::fill_n (buses->sendRight.begin(), count, 0.0f);
    }

    // 보이스의 최근 크기는 50ms에 걸쳐 1/e로 놓는다 (낮은 소리의 한 주기보다 길게 잡는다).
    levelDecay = static_cast<float> (std::exp (-static_cast<double> (numFrames) / (0.05 * sampleRate)));

    auto active = 0;
    auto span = 0;
    auto retiringLeft = 0;

    for (int i = 0; i < voiceSpan; ++i)
    {
        auto& voice = voices[static_cast<std::size_t> (i)];

        if (voice.sample == nullptr)
            continue;

        mixVoice (voice, numFrames, withSend);

        if (voice.sample != nullptr)
        {
            ++active;
            span = i + 1;
            retiringLeft += voice.retiring ? 1 : 0;
        }
    }

    voiceSpan = span;    // 끝에서 쉬게 된 보이스는 다음 블록부터 훑지 않는다

    for (auto& voice : releasing)
    {
        if (voice.sample == nullptr)
            continue;

        mixVoice (voice, numFrames, withSend);

        if (voice.sample != nullptr)
        {
            ++active;
            retiringLeft += voice.retiring ? 1 : 0;
        }
    }

    activeVoices.store (active, std::memory_order_relaxed);

    // 바꾸기 전 킷의 샘플로 울리던 소리가 다 끝났으면 그 킷을 내려놓는다.
    if (retiringKit != nullptr && retiringLeft == 0)
        retire (std::exchange (retiringKit, nullptr), kit);

    // 이펙트는 드럼 소리에만 건다. 메트로놈은 그 뒤에 더한다.
    fx.process (buses->left.data(), buses->right.data(), withSend ? buses->sendLeft.data() : nullptr,
                withSend ? buses->sendRight.data() : nullptr, numFrames, fxSettings);
    gainReduction.store (fx.getGainReductionDb(), std::memory_order_relaxed);

    if (left != nullptr && right != nullptr)
    {
        for (std::size_t i = 0; i < count; ++i)
        {
            left[i] += buses->left[i];
            right[i] += buses->right[i];
        }
    }
    else if (auto* mono = left != nullptr ? left : right)
    {
        // 출력이 한 채널뿐이면 양쪽을 반씩 섞어 낸다.
        for (std::size_t i = 0; i < count; ++i)
            mono[i] += 0.5f * (buses->left[i] + buses->right[i]);
    }

    if (click != nullptr)
        renderMetronome (click, nullptr, numFrames);
    else
        renderMetronome (left, right, numFrames);

    clock += static_cast<std::uint64_t> (numFrames);
}

void Engine::handle (const EngineCommand& command) noexcept
{
    // 옛 킷의 패드 번호로 보낸 타격은 새 킷의 다른 패드를 치므로 버린다.
    if (command.kitSerial != 0 && command.kitSerial != kitSerial
        && (command.type == EngineCommand::Type::hit || command.type == EngineCommand::Type::hitAt
            || command.type == EngineCommand::Type::runnerStart || command.type == EngineCommand::Type::chokePad))
    {
        droppedCommands.fetch_add (1, std::memory_order_relaxed);
        return;
    }

    switch (command.type)
    {
        case EngineCommand::Type::hit:
        {
            if (command.delaySamples == 0)
                startVoice (command.pad, command.velocity, 0, command.origin, command.skipSamples);
            else
                scheduleHit (clock + command.delaySamples, command.pad, command.velocity, command.origin);

            break;
        }

        case EngineCommand::Type::hitAt:
        {
            if (command.time <= clock)
                startVoice (command.pad, command.velocity, 0, command.origin);
            else
                scheduleHit (command.time, command.pad, command.velocity, command.origin);

            break;
        }

        case EngineCommand::Type::chokePad:
            chokePad (command.pad, 0);

            if (command.pad < maxPads)
                chokeCounts[command.pad].fetch_add (1, std::memory_order_relaxed);

            break;

        case EngineCommand::Type::allSoundOff:
            // 빼앗겨 줄어드는 중인 보이스(releasing)는 곧 끝난다.
            for (int i = 0; i < voiceSpan; ++i)
                if (auto& voice = voices[static_cast<std::size_t> (i)]; voice.sample != nullptr)
                    beginFade (voice, 0);

            stopAllRunners();
            runnerResets.fetch_add (1, std::memory_order_release);
            numScheduled = 0;
            break;

        case EngineCommand::Type::cancelAutoplay:
            // 악보의 자동연주가 미리 넘겨 둔 타격: 곡을 옮기거나 멈추면 옛 자리의 것이 울리지 않게 지운다.
            for (int i = 0; i < numScheduled;)
            {
                if (scheduled[static_cast<std::size_t> (i)].origin.source == HitSource::autoplay)
                    scheduled[static_cast<std::size_t> (i)] = scheduled[static_cast<std::size_t> (--numScheduled)];
                else
                    ++i;
            }

            numScheduledClicks = 0;
            break;

        case EngineCommand::Type::clickAt:
            // 자리가 없으면 버린다 (박은 0.3초 앞까지만 넘어오므로 서넛을 넘지 않는다).
            if (numScheduledClicks < maxScheduledClicks)
                scheduledClicks[static_cast<std::size_t> (numScheduledClicks++)] = { command.time, (command.pad & 1) != 0, (command.pad & 2) != 0 };

            break;

        case EngineCommand::Type::setKit:
        {
            // 울리던 소리는 짧게 줄여 끝낸다 (한 번에 끊으면 딸깍 소리가 난다). 옛 킷은 그 소리가 다 끝난 뒤에 내려놓는다.
            // 줄어드는 중에 또 바꾸면 어느 보이스가 어느 킷의 것인지 따로 적지 않았으므로 남은 소리를 바로 멈추고 내려놓는다.
            if (retiringKit != nullptr)
            {
                stopAllVoices();
                retire (std::exchange (retiringKit, nullptr), command.kit);
            }

            stopAllRunners();
            runnerResets.fetch_add (1, std::memory_order_release);
            numScheduled = 0;
            for (auto& turns : roundRobin)
                turns.fill (0);

            if (fadeOutForKitSwap() && kit != command.kit)
                retiringKit = kit;
            else
                retire (kit, command.kit);

            kit = command.kit;
            kitSerial = kit != nullptr ? kit->serial : 0;

            // 패드 설정은 킷 파일의 값에서 시작한다.
            padParams.fill (PadParams());

            if (kit != nullptr)
            {
                const auto numPads = std::min (kit->pads.size(), static_cast<std::size_t> (maxPads));

                for (std::size_t i = 0; i < numPads; ++i)
                {
                    padParams[i].volume = kit->pads[i].volume;
                    padParams[i].pan = kit->pads[i].pan;
                    padParams[i].pitchRatio = kit->pads[i].pitchRatio;
                    padParams[i].reverbSend = kit->pads[i].reverbSend;
                    padParams[i].startSeconds = kit->pads[i].startSeconds;
                    padParams[i].velocityCurve = kit->pads[i].velocityCurve;
                }
            }

            break;
        }

        case EngineCommand::Type::setPadParams:
            if (command.pad < maxPads)
                padParams[command.pad] = command.padParams;

            break;

        case EngineCommand::Type::runnerStart:
        {
            Runner* slot = nullptr;

            // 같은 번호가 이미 돌고 있으면 그 자리를 다시 쓴다.
            for (auto& runner : runners)
                if (runner.active && runner.id == command.runnerId)
                    slot = &runner;

            if (slot == nullptr)
                for (auto& runner : runners)
                    if (! runner.active && slot == nullptr)
                        slot = &runner;

            if (slot == nullptr)
            {
                droppedCommands.fetch_add (1, std::memory_order_relaxed);
                runnerResets.fetch_add (1, std::memory_order_release);    // 켰다고 알고 있는 패턴이 실제로는 돌지 않는다
                break;
            }

            slot->active = true;
            slot->id = command.runnerId;
            slot->pad = command.pad;
            slot->velocity = command.velocity;
            slot->origin = command.origin;
            slot->params = command.runner;
            slot->nextTime = static_cast<double> (clock);
            slot->startTime = slot->nextTime;
            slot->gridTime = slot->nextTime;
            slot->count = 0;
            break;
        }

        case EngineCommand::Type::runnerStop:
            for (auto& runner : runners)
                if (runner.id == command.runnerId)
                    runner.active = false;

            break;

        case EngineCommand::Type::allRunnersStop:
            stopAllRunners();
            break;

        case EngineCommand::Type::setLiveVelocityScale:
            liveVelocityScale = std::clamp (command.velocity, 0.0f, 4.0f);
            break;
    }
}

void Engine::runRunners (int numFrames) noexcept
{
    const auto blockStart = static_cast<double> (clock);
    const auto blockEnd = blockStart + static_cast<double> (numFrames);
    auto active = 0;

    for (auto& runner : runners)
    {
        if (! runner.active)
            continue;

        // 한 블록에서 낼 수 있는 타격 수에 한도를 둬서, 설정이 잘못돼도 오디오 스레드가 묶이지 않게 한다.
        for (int guard = 0; runner.active && runner.nextTime < blockEnd && guard < 64; ++guard)
        {
            const auto offset = std::max (0, static_cast<int> (runner.nextTime - blockStart));
            emitRunnerHit (runner, offset);

            if (runner.params.tempoSynced)
            {
                // 템포에 맞춘 것은 흔들지 않은 격자를 따라가고, 타격만 그 둘레에서 흔든다.
                // 흔든 간격을 이어 더하면 오차가 쌓여 길게 누를수록 박에서 멀어진다.
                const auto interval = std::max (static_cast<double> (runner.params.intervalBeats) * samplesPerBeat(), 32.0);
                runner.gridTime += interval;
                auto next = runner.gridTime;

                if (runner.params.timingJitter > 0.0f)
                    next += interval * static_cast<double> (runner.params.timingJitter * nextRandom());

                runner.nextTime = std::max (next, runner.nextTime + 32.0);
            }
            else
            {
                auto interval = runner.params.intervalSamples;

                if (runner.params.timingJitter > 0.0f)
                    interval *= 1.0 + static_cast<double> (runner.params.timingJitter * nextRandom());

                runner.nextTime += std::max (interval, 32.0);
            }

            ++runner.count;
        }

        if (runner.active)
            ++active;
    }

    activeRunners.store (active, std::memory_order_relaxed);
}

/** 점점 커지기(스웰)의 배율: 시작한 뒤 swellSamples에 걸쳐 swellStart배에서 1배로 올리고, 그 뒤로는 1배다.
    들리는 크기가 고르게 커지도록 dB로 곧게 올린다 (세기를 곧게 올리면 앞에서 확 커지고 뒤에서는 거의 그대로다). */
static float swellScale (const RunnerParams& params, double elapsedSamples) noexcept
{
    if (params.swellSamples <= 0.0f)
        return 1.0f;

    const auto progress = std::clamp (elapsedSamples / static_cast<double> (params.swellSamples), 0.0, 1.0);
    const auto start = std::clamp (params.swellStart, 0.001f, 1.0f);
    return std::pow (start, static_cast<float> (1.0 - progress));
}

void Engine::emitRunnerHit (Runner& runner, int offset) noexcept
{
    const auto& params = runner.params;

    switch (params.kind)
    {
        case RunnerParams::Kind::repeat:
        {
            auto origin = runner.origin;
            origin.generated = runner.count > 0;    // 첫 타는 키를 누른 때다

            const auto accented = params.accentEvery > 0 ? (runner.count % params.accentEvery) == 0
                                                         : runner.count == 0;

            auto velocity = runner.velocity * (accented ? 1.0f : params.softScale) * liveVelocityScale;
            velocity *= swellScale (params, runner.nextTime - runner.startTime);

            // 오래 누르면 거듭제곱이 무한대가 된다. 약한 타격이 0배면 0 × 무한대 = NaN이므로 묶는다 (세기는 어차피 1에서 잘린다).
            if (params.rampPerHit != 1.0f)
                velocity *= std::min (std::pow (params.rampPerHit, static_cast<float> (runner.count)), 1.0e4f);

            if (params.velocityJitter > 0.0f)
                velocity *= 1.0f + params.velocityJitter * nextRandom();

            startVoice (runner.pad, velocity, offset, origin);
            break;
        }

        case RunnerParams::Kind::buzz:
        {
            // 손 스트로크 하나가 여러 번 튀면서 점점 약해지고 촘촘해진다.
            auto velocity = runner.velocity * swellScale (params, runner.nextTime - runner.startTime) * liveVelocityScale;
            auto gap = static_cast<double> (params.bounceGapSamples);
            auto time = runner.nextTime;
            auto origin = runner.origin;
            origin.generated = runner.count > 0;    // 첫 스트로크의 첫 타만 키를 누른 때다

            for (int bounce = 0; bounce < params.bounces; ++bounce)
            {
                auto bounceVelocity = velocity;

                if (params.velocityJitter > 0.0f)
                    bounceVelocity *= 1.0f + params.velocityJitter * nextRandom();

                if (bounce == 0)
                    startVoice (runner.pad, bounceVelocity, offset, origin);
                else
                    scheduleHit (static_cast<std::uint64_t> (time), runner.pad, bounceVelocity, origin);

                origin.generated = true;
                time += gap;
                gap *= static_cast<double> (params.bounceGapShrink);
                velocity *= params.bounceDecay;
            }

            break;
        }

        case RunnerParams::Kind::pattern:
        {
            if (params.numSteps == 0)
            {
                runner.active = false;
                break;
            }

            const auto level = params.steps[runner.count % params.numSteps];
            auto origin = runner.origin;
            origin.generated = runner.count > 0;    // 첫 스텝은 키를 누른 때다

            if (level > 0)
                startVoice (runner.pad, runner.velocity * static_cast<float> (level) / 255.0f, offset, origin);

            break;
        }
    }
}

void Engine::scheduleHit (std::uint64_t time, std::uint16_t pad, float velocity, HitOrigin origin) noexcept
{
    if (numScheduled >= maxScheduled)
    {
        droppedCommands.fetch_add (1, std::memory_order_relaxed);
        return;
    }

    auto& slot = scheduled[static_cast<std::size_t> (numScheduled++)];
    slot.time = time;
    slot.pad = pad;
    slot.velocity = velocity;
    slot.origin = origin;
}

void Engine::fireScheduled (int numFrames) noexcept
{
    const auto blockEnd = clock + static_cast<std::uint64_t> (numFrames);
    auto i = 0;

    while (i < numScheduled)
    {
        const auto hit = scheduled[static_cast<std::size_t> (i)];

        if (hit.time < blockEnd)
        {
            const auto offset = hit.time > clock ? static_cast<int> (hit.time - clock) : 0;
            startVoice (hit.pad, hit.velocity, offset, hit.origin);

            // 마지막 항목을 이 자리로 옮기고 같은 자리를 다시 본다.
            scheduled[static_cast<std::size_t> (i)] = scheduled[static_cast<std::size_t> (--numScheduled)];
        }
        else
        {
            ++i;
        }
    }
}

void Engine::beginFade (Voice& voice, int offset) noexcept
{
    if (voice.fadeStep > 0.0f)
        return;    // 이미 사라지는 중

    voice.fadeStep = voice.chokeFadeStep;
    voice.fadeDelay = offset;
}

void Engine::chokePad (std::uint16_t padIndex, int offset) noexcept
{
    for (int i = 0; i < voiceSpan; ++i)
        if (auto& voice = voices[static_cast<std::size_t> (i)]; voice.sample != nullptr && voice.pad == padIndex)
            beginFade (voice, offset);
}

void Engine::stopAllVoices() noexcept
{
    for (auto& voice : voices)
        voice.sample = nullptr;

    for (auto& voice : releasing)
        voice.sample = nullptr;

    voiceSpan = 0;
    activeVoices.store (0, std::memory_order_relaxed);
}

bool Engine::fadeOutForKitSwap() noexcept
{
    const auto fadeStep = static_cast<float> (1.0 / std::max (1.0, kitSwapFadeSeconds * sampleRate));
    auto fading = false;

    const auto fadeOut = [&fading, fadeStep] (Voice& voice) noexcept
    {
        if (voice.sample == nullptr)
            return;

        // 아직 한 프레임도 내지 않은 소리는 줄일 필요 없이 비운다.
        if (! voice.sounded || voice.startOffset > 0)
        {
            voice.sample = nullptr;
            return;
        }

        if (voice.fadeStep < fadeStep)
        {
            voice.fadeStep = fadeStep;
            voice.fadeDelay = 0;
        }

        voice.retiring = true;
        fading = true;
    };

    for (int i = 0; i < voiceSpan; ++i)
        fadeOut (voices[static_cast<std::size_t> (i)]);

    for (auto& voice : releasing)
        fadeOut (voice);

    return fading;
}

void Engine::retire (const Kit* oldKit, const Kit* newKit) noexcept
{
    if (oldKit != nullptr && oldKit != newKit)
        retiredKits->push (oldKit);
}

void Engine::stopAllRunners() noexcept
{
    for (auto& runner : runners)
        runner.active = false;

    liveVelocityScale = 1.0f;
    activeRunners.store (0, std::memory_order_relaxed);
}

Engine::Voice& Engine::allocateVoice (std::uint16_t padIndex, int offset) noexcept
{
    // 쓰는 범위 안의 빈자리부터 채워 범위를 좁게 둔다.
    for (int i = 0; i < voiceSpan; ++i)
        if (auto& voice = voices[static_cast<std::size_t> (i)]; voice.sample == nullptr)
            return voice;

    if (voiceSpan < maxVoices)
        return voices[static_cast<std::size_t> (voiceSpan++)];

    // 다 찼으면 하나를 빼앗는다: 사라지는 중인 것 → 같은 패드의 가장 오래된 것 → 가장 작게 울리는 것.
    // 롤을 오래 누르면 그 패드의 오래된(이미 작아진) 소리부터 내주고, 그 전에 친 심벌은 끝까지 울린다.
    const auto loudness = [] (const Voice& voice) noexcept
    {
        // 아직 소리를 내지 않은 보이스는 크기를 모르므로 샘플이 꽉 찬 것으로 친다.
        return voice.sounded ? voice.level : std::max (voice.gainLeft, voice.gainRight) * voice.fade;
    };

    Voice* fading = nullptr;
    Voice* samePad = nullptr;
    Voice* quietest = nullptr;

    for (auto& voice : voices)
    {
        if (voice.fadeStep > 0.0f && (fading == nullptr || voice.fade < fading->fade))
            fading = &voice;

        if (voice.pad == padIndex && (samePad == nullptr || voice.serial < samePad->serial))
            samePad = &voice;

        if (quietest == nullptr || loudness (voice) < loudness (*quietest)
            || (loudness (voice) == loudness (*quietest) && voice.serial < quietest->serial))
            quietest = &voice;
    }

    auto& victim = fading != nullptr ? *fading : (samePad != nullptr ? *samePad : *quietest);
    releaseStolenVoice (victim, offset);
    stolenVoices.fetch_add (1, std::memory_order_relaxed);
    return victim;
}

void Engine::releaseStolenVoice (Voice& voice, int offset) noexcept
{
    // 한 번에 끊으면 딸깍 소리가 나므로, 따로 둔 자리로 옮겨 짧게 줄이며 끝낸다. 새 소리는 원래 자리에서 시작한다.
    // 아직 소리를 내지 않은 보이스는 그냥 비운다.
    if (voice.sounded)
    {
        Voice* slot = nullptr;

        for (auto& candidate : releasing)
        {
            if (candidate.sample == nullptr)
            {
                slot = &candidate;
                break;
            }

            // 자리가 모자라면 가장 많이 줄어든 것을 내준다 (3ms 안에 32번 넘게 빼앗아야 생긴다).
            if (slot == nullptr || candidate.fade < slot->fade)
                slot = &candidate;
        }

        const auto fadeStep = static_cast<float> (1.0 / std::max (1.0, stealFadeSeconds * sampleRate));

        *slot = voice;

        // 새 소리가 시작하는 때부터 줄인다. 이미 그보다 빨리 줄어드는 중이면 그대로 둔다.
        if (slot->fadeStep < fadeStep)
        {
            slot->fadeDelay = slot->fadeStep > 0.0f ? std::min (slot->fadeDelay, std::max (0, offset)) : std::max (0, offset);
            slot->fadeStep = fadeStep;
        }
    }

    voice.sample = nullptr;
}

void Engine::startVoice (std::uint16_t padIndex, float velocity, int offset, HitOrigin origin, std::uint32_t skipSamples) noexcept
{
    if (kit == nullptr || padIndex >= kit->pads.size() || padIndex >= maxPads)
        return;

    const auto& pad = kit->pads[padIndex];
    velocity = velocity > 0.0f ? std::min (velocity, 1.0f) : 0.0f;    // NaN도 0으로 (std::clamp는 NaN을 그대로 둔다)

    hitCounts[padIndex].fetch_add (1, std::memory_order_relaxed);
    lastVelocities[padIndex].store (velocity, std::memory_order_relaxed);

    if (velocity > 0.0f)
    {
        HitEvent event;
        event.time = clock + static_cast<std::uint64_t> (std::max (0, offset));
        event.pad = padIndex;
        event.velocity = velocity;
        event.origin = origin;
        event.kitSerial = kitSerial;
        hitEvents->push (event);    // 아무도 꺼내 가지 않아 꽉 차면 버려진다
    }

    // 이 패드가 끊는 그룹에 속한 소리를 먼저 줄인다. (예: 하이햇을 닫으면 열린 소리가 끊긴다)
    if (pad.cutsMask != 0)
        for (int i = 0; i < voiceSpan; ++i)
            if (auto& voice = voices[static_cast<std::size_t> (i)];
                voice.sample != nullptr && voice.group >= 0 && ((pad.cutsMask >> voice.group) & 1u) != 0)
                beginFade (voice, offset);

    if (! playPad (padIndex, velocity, offset, 1.0f, skipSamples))
        return;

    // 함께 울리는 패드 (킥을 치면 스네어 줄이 떤다). 그 패드의 타격으로 세지 않고, 그 패드가 끊는 그룹도 건드리지 않는다.
    if (pad.sympatheticPad >= 0 && pad.sympatheticPad != padIndex && pad.sympatheticAmount > 0.0f)
        playPad (static_cast<std::uint16_t> (pad.sympatheticPad), velocity, offset, pad.sympatheticAmount, 0);
}

bool Engine::playPad (std::uint16_t padIndex, float velocity, int offset, float gainScale, std::uint32_t skipSamples) noexcept
{
    if (kit == nullptr || padIndex >= kit->pads.size() || padIndex >= maxPads)
        return false;

    const auto& pad = kit->pads[padIndex];
    const auto& params = padParams[padIndex];

    if (pad.layers.empty() || velocity <= 0.0f || params.mute)
        return false;

    // 세기에 맞는 레이어를 고른다.
    const Layer* layer = &pad.layers.back();

    for (const auto& candidate : pad.layers)
    {
        if (velocity <= candidate.upTo)
        {
            layer = &candidate;
            break;
        }
    }

    if (layer->samples.empty())
        return false;

    // 같은 레이어 안에서는 칠 때마다 다음 샘플로 넘어간다. 차례는 레이어마다 따로 센다.
    // 패드에 하나면 레이어를 늘 같은 순서로 오가는 연타(악센트, 버즈)에서 레이어마다 같은 샘플만 나온다.
    const auto layerIndex = static_cast<std::size_t> (layer - pad.layers.data());
    const auto turn = roundRobin[padIndex][layerIndex % static_cast<std::size_t> (maxRoundRobinLayers)]++;
    const auto sampleIndex = layer->samples[turn % layer->samples.size()];

    if (sampleIndex >= kit->samples.size() || kit->samples[sampleIndex] == nullptr)
        return false;

    // 샘플은 킷이 들고 있다. 엔진은 킷을 바꿀 때 모든 보이스를 멈추므로, 지금 킷의 샘플만 가리킨다.
    const auto& sample = *kit->samples[sampleIndex];

    if (sample.frames() < 4)
        return false;

    const auto nominal = std::max (layer->nominal, 0.01f);
    auto gain = params.volume * gainScale * std::pow (velocity / nominal, params.velocityCurve);

    // 레이어를 바꾸는 세기에서 녹음된 크기 차이만큼 소리가 뛰지 않게 잇는다.
    if (pad.layers.size() > 1 && smoothLayerSteps.load (std::memory_order_relaxed))
        gain *= std::pow (10.0f, layerStepCorrectionDb (pad, layerIndex, velocity, params.velocityCurve) / 20.0f);
    auto step = sample.sampleRate / sampleRate * static_cast<double> (params.pitchRatio);

    // 휴머나이즈: 칠 때마다 음량과 음높이를 조금씩 다르게 한다.
    if (kit->humanizeVolume > 0.0f)
        gain *= 1.0f + kit->humanizeVolume * nextRandom();

    if (kit->humanizePitchCents > 0.0f)
        step *= std::pow (2.0, static_cast<double> (kit->humanizePitchCents * nextRandom()) / 1200.0);

    const auto pan = std::clamp (params.pan, -1.0f, 1.0f);
    const auto chokeFrames = std::max (1.0, static_cast<double> (pad.chokeFadeMs) * 0.001 * sampleRate);

    // 앞부분을 건너뛰는 설정이 샘플보다 길면 낼 소리가 없다. 지시가 건너뛰라고 한 만큼은 재생 속도대로 더 건너뛴다.
    const auto startFrame = std::max (0.0, static_cast<double> (params.startSeconds) * sample.sampleRate)
                          + static_cast<double> (skipSamples) * step;

    if (startFrame + 4.0 >= static_cast<double> (sample.frames()))
        return false;

    // 소리 중간부터 내면 첫 샘플에서 딸깍 소리가 나므로 3ms 동안 키운다.
    constexpr double rampSeconds = 0.003;

    auto& voice = allocateVoice (padIndex, offset);
    voice.sample = &sample;
    voice.position = startFrame;
    voice.step = step;
    voice.gainLeft = gain * (pan > 0.0f ? 1.0f - pan : 1.0f);
    voice.gainRight = gain * (pan < 0.0f ? 1.0f + pan : 1.0f);
    voice.send = std::clamp (params.reverbSend, 0.0f, 1.0f);
    voice.fade = skipSamples > 0 ? 0.0f : 1.0f;
    voice.fadeStep = skipSamples > 0 ? static_cast<float> (-1.0 / std::max (1.0, rampSeconds * sampleRate)) : 0.0f;
    voice.chokeFadeStep = static_cast<float> (1.0 / chokeFrames);
    voice.startOffset = std::max (0, offset);
    voice.fadeDelay = 0;
    voice.group = pad.group;
    voice.pad = padIndex;
    voice.sounded = false;
    voice.retiring = false;
    voice.level = 0.0f;
    voice.serial = ++serialCounter;
    return true;
}

void Engine::mixVoice (Voice& voice, int numFrames, bool withSend) noexcept
{
    auto* const left = buses->left.data();
    auto* const right = buses->right.data();
    auto* const sendLeft = buses->sendLeft.data();
    auto* const sendRight = buses->sendRight.data();
    auto i = voice.startOffset;

    if (i >= numFrames)
    {
        voice.startOffset -= numFrames;
        return;
    }

    voice.startOffset = 0;
    voice.sounded = true;

    const auto& sample = *voice.sample;
    const auto* sourceLeft = sample.left.data();
    const auto* sourceRight = sample.right.empty() ? sourceLeft : sample.right.data();
    const auto numSourceFrames = sample.frames();
    const auto plainCopy = voice.step == 1.0;
    auto peak = 0.0f;

    // 이 보이스가 이번 블록에서 낸 가장 큰 크기를 패드의 레벨 미터와 보이스의 최근 크기에 반영한다.
    const auto reportPeak = [this, &voice, &peak]() noexcept
    {
        voice.level = std::max (peak, voice.level * levelDecay);

        auto& padPeak = padPeaks[voice.pad];

        if (peak > padPeak.load (std::memory_order_relaxed))
            padPeak.store (peak, std::memory_order_relaxed);
    };

    for (; i < numFrames; ++i)
    {
        if (voice.fadeStep > 0.0f)
        {
            if (voice.fadeDelay > 0)
            {
                --voice.fadeDelay;
            }
            else
            {
                voice.fade -= voice.fadeStep;

                if (voice.fade <= 0.0f)
                {
                    voice.sample = nullptr;
                    reportPeak();
                    return;
                }
            }
        }
        else if (voice.fadeStep < 0.0f)
        {
            voice.fade -= voice.fadeStep;

            if (voice.fade >= 1.0f)
            {
                voice.fade = 1.0f;
                voice.fadeStep = 0.0f;
            }
        }

        const auto index = static_cast<std::size_t> (voice.position);

        // 보간에 뒤쪽 두 샘플이 필요하므로 끝에서 두 프레임 앞에서 마친다.
        if (index + 2 >= numSourceFrames)
        {
            voice.sample = nullptr;
            reportPeak();
            return;
        }

        float valueLeft, valueRight;

        if (plainCopy)
        {
            valueLeft = sourceLeft[index];
            valueRight = sourceRight[index];
        }
        else
        {
            // 4점 에르미트 보간 (샘플레이트가 다르거나 피치를 바꿀 때)
            const auto t = static_cast<float> (voice.position - static_cast<double> (index));
            const auto before = index > 0 ? index - 1 : 0;

            const auto interpolate = [t] (float y0, float y1, float y2, float y3) noexcept
            {
                const auto c1 = 0.5f * (y2 - y0);
                const auto c2 = y0 - 2.5f * y1 + 2.0f * y2 - 0.5f * y3;
                const auto c3 = 0.5f * (y3 - y0) + 1.5f * (y1 - y2);
                return ((c3 * t + c2) * t + c1) * t + y1;
            };

            valueLeft = interpolate (sourceLeft[before], sourceLeft[index], sourceLeft[index + 1], sourceLeft[index + 2]);
            valueRight = interpolate (sourceRight[before], sourceRight[index], sourceRight[index + 1], sourceRight[index + 2]);
        }

        const auto outLeft = valueLeft * voice.gainLeft * voice.fade;
        const auto outRight = valueRight * voice.gainRight * voice.fade;

        left[i] += outLeft;
        right[i] += outRight;

        if (withSend)
        {
            sendLeft[i] += outLeft * voice.send;
            sendRight[i] += outRight * voice.send;
        }

        peak = std::max ({ peak, std::abs (outLeft), std::abs (outRight) });
        voice.position += voice.step;
    }

    reportPeak();
}

void Engine::renderMetronome (float* left, float* right, int numFrames) noexcept
{
    const auto on = metronomeOn.load (std::memory_order_relaxed);
    const auto following = metronomeFollowing.load (std::memory_order_relaxed);
    const auto counting = on && ! following;    // 스스로 박을 센다
    const auto perBar = std::max (1, beatsPerBar.load (std::memory_order_relaxed));

    // 밖에서 넘겨 준 박 가운데 이 조각에 울릴 것을 꺼낸다 (가장 이른 것 하나: 박은 조각보다 훨씬 길다).
    // 메트로놈이 꺼져 있거나 스스로 세는 중이면 버린다. 카운트인의 박(always)은 그때도 낸다.
    auto dueFrame = -1;
    auto dueAccent = false;

    for (int i = 0; i < numScheduledClicks;)
    {
        const auto click = scheduledClicks[static_cast<std::size_t> (i)];

        if (click.time < clock + static_cast<std::uint64_t> (numFrames))
        {
            const auto frame = click.time > clock ? static_cast<int> (click.time - clock) : 0;

            if (((on && following) || click.always) && (dueFrame < 0 || frame < dueFrame))
            {
                dueFrame = frame;
                dueAccent = click.accent;
            }

            scheduledClicks[static_cast<std::size_t> (i)] = scheduledClicks[static_cast<std::size_t> (--numScheduledClicks)];
        }
        else
        {
            ++i;
        }
    }

    if (counting && ! metronomeWasCounting)
    {
        if (metronomeWasOn)
        {
            // 밖의 박을 따르다 돌아왔다 (곡이 멈췄다): 마지막으로 낸 박에 이어서, 그 박자 그대로 센다.
            const auto perBeat = samplesPerBeat();
            const auto since = static_cast<double> (clock - lastBeatTime.load (std::memory_order_relaxed));
            const auto passed = std::floor (since / perBeat);

            samplesToNextBeat = perBeat - (since - passed * perBeat);
            beatInBar = static_cast<int> ((static_cast<std::int64_t> (beatInBar) + static_cast<std::int64_t> (std::min (passed, 1.0e9))) % perBar);
        }
        else
        {
            // 켜는 순간 첫 박부터 시작한다.
            samplesToNextBeat = 0.0;
            beatInBar = 0;
        }
    }

    metronomeWasOn = on;
    metronomeWasCounting = counting;

    if (! on && clickRemaining <= 0 && dueFrame < 0)
        return;

    const auto startClick = [this] (bool accent, int frame)
    {
        clickRemaining = static_cast<int> (clickSeconds * sampleRate);
        clickPhase = 0.0;
        clickPhaseStep = twoPi * (accent ? accentClickFrequency : clickFrequency) / sampleRate;
        clickGain = metronomeGain.load (std::memory_order_relaxed) * (accent ? 1.0f : 0.7f);
        clickDecay = static_cast<float> (std::exp (-1.0 / (0.008 * sampleRate)));

        beatCount.fetch_add (1, std::memory_order_relaxed);
        lastBeatTime.store (clock + static_cast<std::uint64_t> (frame), std::memory_order_relaxed);
    };

    for (int i = 0; i < numFrames; ++i)
    {
        if (i == dueFrame)
        {
            // 넘겨받은 박. 다음에 스스로 세게 되면 이 박에서 이어 간다.
            startClick (dueAccent, i);
            beatInBar = dueAccent ? 1 % perBar : (beatInBar + 1) % perBar;
        }

        if (counting)
        {
            if (samplesToNextBeat <= 0.0)
            {
                startClick (beatInBar == 0, i);
                beatInBar = (beatInBar + 1) % perBar;
                samplesToNextBeat += samplesPerBeat();
            }

            samplesToNextBeat -= 1.0;
        }

        if (clickRemaining > 0)
        {
            const auto value = static_cast<float> (std::sin (clickPhase)) * clickGain;
            clickPhase += clickPhaseStep;
            clickGain *= clickDecay;
            --clickRemaining;

            if (left != nullptr)
                left[i] += value;

            if (right != nullptr)
                right[i] += value;
        }
    }
}

} // namespace hvd
