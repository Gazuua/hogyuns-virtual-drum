// 코어 자동 테스트: 패드 설정, 필드 표, 타격 기록과 출처, 샘플레이트, 낡은 킷 지시, 이펙트, 리미터.

#include "CoreTestList.h"
#include "CoreTestSupport.h"

#include "core/Effects.h"
#include "core/PeakLimiter.h"
#include "core/Replay.h"

namespace coretests
{

//==============================================================================
// M3 ~ M5: 패드 설정, 타격 기록, 이펙트, 반주 재생, 리플레이

namespace
{

void setPadParams (hvd::Engine& engine, int pad, const hvd::PadParams& params)
{
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::setPadParams;
    command.pad = static_cast<std::uint16_t> (pad);
    command.padParams = params;
    engine.postFromControl (command);
}

} // namespace

void testPadParams()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (0.5f, 100));

    hvd::Sample ramp;
    ramp.left.resize (1000);

    for (std::size_t i = 0; i < ramp.left.size(); ++i)
        ramp.left[i] = static_cast<float> (i) * 0.001f;

    kit.samples.push_back (std::make_shared<const hvd::Sample> (ramp));
    kit.pads.push_back (makePad ("a", 0));
    kit.pads.push_back (makePad ("ramp", 1));
    kit.pads[0].volume = 0.5f;

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    hit (engine, 0);
    CHECK (isNear (render (engine, 64).left[0], 0.25f));    // 킷에 적힌 음량에서 시작한다
    render (engine, 200);

    // 연주 중에 음량과 팬을 바꾼다
    hvd::PadParams params;
    params.volume = 2.0f;
    params.pan = 1.0f;
    setPadParams (engine, 0, params);
    hit (engine, 0);
    auto block = render (engine, 64);
    CHECK (block.left[0] == 0.0f);
    CHECK (isNear (block.right[0], 1.0f));
    render (engine, 200);

    // 뮤트한 패드는 소리가 나지 않지만 친 것으로는 센다
    params.mute = true;
    setPadParams (engine, 0, params);
    hit (engine, 0);
    block = render (engine, 64);
    CHECK (block.left[0] == 0.0f && block.right[0] == 0.0f);
    CHECK (engine.getHitCount (0) == 3);

    // 시작 지점: 샘플의 앞 100프레임을 건너뛴다
    hvd::PadParams skip;
    skip.startSeconds = 100.0f / 48000.0f;
    setPadParams (engine, 1, skip);
    hit (engine, 1);
    block = render (engine, 64);
    CHECK (isNear (block.left[0], 0.1f, 1.0e-3f));
    CHECK (isNear (block.left[10], 0.11f, 1.0e-3f));
    render (engine, 2000);

    // 시작 지점이 샘플보다 길면 소리가 없다
    skip.startSeconds = 1.0f;
    setPadParams (engine, 1, skip);
    hit (engine, 1);
    CHECK (render (engine, 64).left[0] == 0.0f);
    CHECK (engine.getActiveVoiceCount() == 0);

    // 킷을 다시 넘기면 킷에 적힌 값으로 돌아간다
    setKit (engine, kit);
    hit (engine, 0);
    CHECK (isNear (render (engine, 64).left[0], 0.25f));
}

void testFieldTables()
{
    // 패드 값: 이름으로 찾고, 한도와 기본값이 엔진의 기본값과 맞는다.
    for (const auto& field : hvd::padFields)
    {
        CHECK (hvd::findPadField (field.name) == &field);
        CHECK (field.minimum <= field.fallback && field.fallback <= field.maximum);
    }

    CHECK (hvd::findPadField ("nothing") == nullptr);
    CHECK (hvd::findPadField ("volume")->maximum == hvd::maxPadVolume);

    const hvd::Pad pad;
    CHECK (isNear (hvd::padField::volume.fallback, pad.volume) && isNear (hvd::padField::pan.fallback, pad.pan));
    CHECK (isNear (hvd::padField::reverbSend.fallback, pad.reverbSend) && isNear (hvd::padField::chokeFadeMs.fallback, pad.chokeFadeMs));
    CHECK (isNear (hvd::padField::velocityCurve.fallback, pad.velocityCurve));

    const auto big = hvd::makePadParams (20.0, -3.0, 30.0, 2.0, 6000.0, 5.0);
    CHECK (isNear (big.volume, hvd::maxPadVolume) && isNear (big.pan, -1.0f) && isNear (big.pitchRatio, 4.0f));
    CHECK (isNear (big.reverbSend, 1.0f) && isNear (big.startSeconds, 5.0f) && isNear (big.velocityCurve, 4.0f) && ! big.mute);

    const auto normal = hvd::makePadParams (0.5, 0.25, -12.0, 0.3, 80.0, 1.5);
    CHECK (isNear (normal.volume, 0.5f) && isNear (normal.pan, 0.25f) && isNear (normal.pitchRatio, 0.5f));
    CHECK (isNear (normal.reverbSend, 0.3f) && isNear (normal.startSeconds, 0.08f) && isNear (normal.velocityCurve, 1.5f));
    CHECK (isNear (hvd::makePadParams (1.0, 0.0, 0.0, 1.0, -5.0, -1.0).startSeconds, 0.0f));

    // 이펙트 값: 기본값이 FxSettings의 기본값과 같고, 값마다 다른 칸을 가리킨다.
    const hvd::FxSettings defaults;
    hvd::FxSettings marked;
    auto index = 1.0f;

    for (const auto& field : hvd::fxFields)
    {
        CHECK (isNear (defaults.*field.member, field.fallback));
        CHECK (field.minimum <= field.fallback && field.fallback <= field.maximum);
        marked.*field.member = index;
        index += 1.0f;
    }

    CHECK (marked.eqLowDb == 1.0f && marked.eqMidDb == 2.0f && marked.eqHighDb == 3.0f && marked.compAmount == 4.0f);
    CHECK (marked.reverbLevel == 5.0f && marked.reverbSize == 6.0f && marked.reverbDamp == 7.0f);

    CHECK (isNear (hvd::defaultGapMs ("double"), 85.0f) && isNear (hvd::defaultGapMs ("flam"), 28.0f) && isNear (hvd::defaultGapMs ("drag"), 55.0f));
    CHECK (hvd::defaultGapMs ("single") == 0.0f && hvd::defaultGapMs ("") == 0.0f);
}

void testHitEventsAndPeaks()
{
    auto kit = makeImpulseKit();
    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);
    render (engine, 16);
    CHECK (engine.getClock() == 16);

    hvd::HitEvent event;
    CHECK (! engine.popHitEvent (event));

    hit (engine, 1, 1.0f, 10);
    hit (engine, 0, 0.0f);    // 세기 0은 기록하지 않는다
    render (engine, 64);

    CHECK (engine.popHitEvent (event));
    CHECK (event.time == 26 && event.pad == 1 && isNear (event.velocity, 1.0f));
    CHECK (! engine.popHitEvent (event));

    CHECK (isNear (engine.takePadPeak (1), 0.5f));
    CHECK (engine.takePadPeak (1) == 0.0f);    // 읽으면 지워진다
    CHECK (engine.takePadPeak (0) == 0.0f);
    CHECK (engine.takePadPeak (-1) == 0.0f);
    CHECK (engine.getClock() == 80);
}

void testHitAtAndAux()
{
    auto kit = makeImpulseKit();
    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);
    render (engine, 16);

    // 엔진 시계 기준의 시각에 맞춰 친다
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::hitAt;
    command.pad = 0;
    command.time = engine.getClock() + 100;
    engine.postFromControl (command);

    auto onsets = findOnsets (render (engine, 256));
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 100, 1.0f));

    // 이미 지난 시각이면 바로 친다
    command.pad = 1;
    command.time = 5;
    engine.postFromControl (command);
    onsets = findOnsets (render (engine, 256));
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 0, 0.5f));

    // 세 번째 스레드(MIDI)용 큐
    hvd::EngineCommand fromMidi;
    fromMidi.pad = 2;
    CHECK (engine.postFromAux (fromMidi));
    onsets = findOnsets (render (engine, 256));
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 0, 0.25f));

    // 큰 블록은 안에서 나눠 처리해도 타이밍이 그대로다
    hit (engine, 0, 1.0f, 2500);
    hit (engine, 1, 1.0f, 1024);
    onsets = findOnsets (render (engine, 4096));
    CHECK (onsets.size() == 2 && onsetIs (onsets, 0, 1024, 0.5f) && onsetIs (onsets, 1, 2500, 1.0f));

    // 출력이 한 채널뿐이어도 소리가 난다
    hit (engine, 0);
    std::vector<float> mono (64, 0.0f);
    float* channels[] = { mono.data() };
    engine.render (channels, 1, 64);
    CHECK (isNear (mono[0], 1.0f));

    // 예약해 둔 타격 가운데 프로그램이 대신 치는 것(자동연주)만 지운다. 다른 예약(다시 치기 등)은 그대로 울린다.
    render (engine, 256);
    hvd::EngineCommand planned;
    planned.type = hvd::EngineCommand::Type::hitAt;
    planned.pad = 0;
    planned.time = engine.getClock() + 300;
    planned.origin.source = hvd::HitSource::autoplay;
    engine.postFromControl (planned);
    planned.time = engine.getClock() + 500;
    engine.postFromControl (planned);
    planned.pad = 1;
    planned.time = engine.getClock() + 400;
    planned.origin.source = hvd::HitSource::replay;
    engine.postFromControl (planned);
    render (engine, 64);    // 셋 다 예약됐다

    hvd::EngineCommand cancel;
    cancel.type = hvd::EngineCommand::Type::cancelAutoplay;
    engine.postFromControl (cancel);
    onsets = findOnsets (render (engine, 1024));
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 400 - 64, 0.5f));
}

void testHitOrigin()
{
    // 엔진이 알려 온 타격을 모두 꺼낸다. 한 블록 안에서는 시간순이 아닐 수 있다.
    const auto drain = [] (hvd::Engine& engine)
    {
        std::vector<hvd::HitEvent> events;
        hvd::HitEvent event;

        while (engine.popHitEvent (event))
            events.push_back (event);

        return events;
    };

    const auto countFrom = [] (const std::vector<hvd::HitEvent>& events, int pad, hvd::HitSource source, hvd::KeyCode key)
    {
        return std::count_if (events.begin(), events.end(), [=] (const hvd::HitEvent& event)
        {
            return event.pad == pad && event.origin.source == source && event.origin.key == key;
        });
    };

    // 이어서 낸 타격(누르고 있는 동안의 둘째 타부터, 더블·플램의 뒤 타)으로 표시된 것의 수
    const auto countGenerated = [] (const std::vector<hvd::HitEvent>& events, int pad)
    {
        return std::count_if (events.begin(), events.end(), [=] (const hvd::HitEvent& event)
        {
            return event.pad == pad && event.origin.generated;
        });
    };

    // 지시에 적은 출처가 타격 알림까지 그대로 온다: 바로 치는 것, 늦춰 치는 것, 시각을 정해 치는 것
    {
        auto kit = makeImpulseKit();
        hvd::Engine engine;
        engine.prepare (48000.0);
        setKit (engine, kit);
        render (engine, 16);

        hvd::EngineCommand command;
        command.pad = 0;
        engine.postFromControl (command);    // 출처를 밝히지 않으면 화면에서 누른 것으로 본다

        command.pad = 1;
        command.delaySamples = 20;
        command.origin = { hvd::HitSource::midi, 0 };
        engine.postFromAux (command);

        command.type = hvd::EngineCommand::Type::hitAt;
        command.pad = 2;
        command.delaySamples = 0;
        command.time = engine.getClock() + 40;
        command.origin = { hvd::HitSource::autoplay, 0 };
        engine.postFromControl (command);
        render (engine, 64);

        const auto events = drain (engine);
        CHECK (events.size() == 3);
        CHECK (countFrom (events, 0, hvd::HitSource::screen, 0) == 1);
        CHECK (countFrom (events, 1, hvd::HitSource::midi, 0) == 1);
        CHECK (countFrom (events, 2, hvd::HitSource::autoplay, 0) == 1);
    }

    // 키로 친 것은 어느 키였는지가 함께 온다. 이어 치기와 뒤따라 치는 타격도 마찬가지다.
    {
        hvd::MappingSpec spec;
        spec.chordAccentMs = 0.0f;
        spec.bindings.push_back (bind ("KeyA", "a", 1.0f));
        spec.bindings.push_back (bind ("KeyS", "b", 1.0f, "repeat"));
        spec.bindings.back().intervalMs = 10.0f;
        spec.bindings.push_back (bind ("KeyD", "c", 1.0f, "double"));
        spec.bindings.back().gapMs = 10.0f;

        Rig rig (spec);
        rig.performer.keyDown (keyA, 1000 * msNs);
        rig.performer.keyDown (keyS, 1000 * msNs);
        rig.performer.keyDown (keyD, 1000 * msNs);
        rig.play (1000);

        auto events = drain (rig.engine);
        CHECK (events.size() == 6);
        CHECK (countFrom (events, 0, hvd::HitSource::key, keyA) == 1);
        CHECK (countFrom (events, 1, hvd::HitSource::key, keyS) == 3);    // 0, 480, 960프레임
        CHECK (countFrom (events, 2, hvd::HitSource::key, keyD) == 2);    // 첫 타와 10ms 뒤의 둘째 타

        // 사람이 누른 때는 키마다 첫 타뿐이다. 나머지는 이어서 낸 타격으로 표시돼 박자를 잴 때 빠진다.
        CHECK (countGenerated (events, 0) == 0 && countGenerated (events, 1) == 2 && countGenerated (events, 2) == 1);
        CHECK (std::count_if (events.begin(), events.end(), [] (const hvd::HitEvent& event) { return hvd::isPlayedByHand (event.origin); }) == 3);

        rig.performer.keyUp (keyS, 1050 * msNs);
        rig.play (64);
        drain (rig.engine);

        // 버즈 롤이 뒤에 튀는 타격(엔진이 예약해 두는 것)도 누른 키를 달고 온다.
        hvd::MappingSpec buzz;
        buzz.bindings.push_back (bind ("KeyA", "a", 1.0f, "buzz"));
        buzz.bindings.back().intervalMs = 50.0f;

        Rig buzzRig (buzz);
        buzzRig.performer.keyDown (keyA, 1000 * msNs);
        buzzRig.play (2300);
        events = drain (buzzRig.engine);
        CHECK (events.size() == 3);
        CHECK (countFrom (events, 0, hvd::HitSource::key, keyA) == 3);
        CHECK (countGenerated (events, 0) == 2);    // 첫 스트로크의 첫 타만 누른 때다

        // 패턴도 첫 스텝만 누른 때다
        hvd::MappingSpec pattern;
        pattern.bindings.push_back (bind ("KeyA", "a", 1.0f, "pattern"));
        pattern.bindings.back().steps = "XX";

        Rig patternRig (pattern);
        patternRig.engine.setTempo (120.0f);    // 스텝 하나가 6000프레임
        patternRig.performer.keyDown (keyA, 1000 * msNs);
        patternRig.play (13000);
        events = drain (patternRig.engine);
        CHECK (events.size() == 3 && countGenerated (events, 0) == 2);

        // 마우스, MIDI는 사람이 친 것이고 화면 미리 듣기, 다시 재생, 프로그램이 대신 친 것은 아니다
        CHECK (hvd::isPlayedByHand ({ hvd::HitSource::mouse, 0 }) && hvd::isPlayedByHand ({ hvd::HitSource::midi, 0 }));
        CHECK (! hvd::isPlayedByHand ({ hvd::HitSource::screen, 0 }) && ! hvd::isPlayedByHand ({ hvd::HitSource::replay, 0 })
               && ! hvd::isPlayedByHand ({ hvd::HitSource::autoplay, 0 }));
    }

    // 다시 재생하는 타격은 리플레이로 표시된다.
    {
        auto kit = makeImpulseKit();
        hvd::Engine engine;
        engine.prepare (48000.0);
        setKit (engine, kit);
        render (engine, 16);

        hvd::ReplayPlayer replay;
        replay.start ({ { 0.001, 1, 0.5f } }, engine.getClock(), 48000.0);
        replay.pump (engine, engine.getClock(), 4800);
        render (engine, 256);

        const auto events = drain (engine);
        CHECK (events.size() == 1);
        CHECK (countFrom (events, 1, hvd::HitSource::replay, 0) == 1);
    }
}

void testEngineSecondsAcrossRates()
{
    // 장치를 다시 열어 샘플레이트가 바뀌어도 엔진 시계를 초로 바꾼 값이 이어진다 (연주 기록이 쓴다).
    hvd::Engine engine;
    engine.prepare (48000.0);
    render (engine, 48000);
    const auto oneSecond = engine.getClock();
    CHECK (std::abs (engine.secondsAt (oneSecond) - 1.0) < 1.0e-9);

    engine.prepare (44100.0);
    render (engine, 22050);
    CHECK (std::abs (engine.secondsAt (engine.getClock()) - 1.5) < 1.0e-9);
    CHECK (std::abs (engine.secondsAt (oneSecond) - 1.0) < 1.0e-9);
    CHECK (std::abs (engine.secondsAt (oneSecond / 2) - 0.5) < 1.0e-9);    // 바뀌기 전의 시각은 그때의 샘플레이트로
}

/** 장치가 멈춘 동안 쌓인 지시: 다시 열 때(prepare) 킷과 패드 설정은 받고, 타격과 이어 치기는 버린다.
    그대로 두면 다시 열리는 첫 블록에서 쌓인 타격이 한꺼번에 울린다. */
void testPrepareDropsQueuedHits()
{
    auto kit = makeImpulseKit();

    hvd::Engine engine;
    engine.prepare (48000.0);

    setKit (engine, kit);

    hvd::PadParams half;
    half.volume = 0.5f;
    setPadParams (engine, 0, half);

    for (int i = 0; i < 100; ++i)
        hit (engine, i % 3);

    hvd::EngineCommand start;
    start.type = hvd::EngineCommand::Type::runnerStart;
    start.runnerId = 7;
    start.pad = 1;
    start.runner.intervalSamples = 1000.0;
    engine.postFromInput (start);

    hvd::EngineCommand fromMidi;
    fromMidi.pad = 2;
    engine.postFromAux (fromMidi);

    engine.prepare (48000.0);    // 장치를 다시 연다
    CHECK (findOnsets (render (engine, 4096)).empty());
    CHECK (engine.getActiveRunnerCount() == 0);

    hit (engine, 0);
    const auto onsets = findOnsets (render (engine, 64));
    CHECK (onsets.size() == 1 && isNear (onsets[0].value, 0.5f));    // 킷과 패드 설정은 받았다
    engine.detachKit();
}

/** 킷을 바꾸는 순간 큐에 남은, 옛 킷의 패드 번호로 보낸 지시는 새 킷의 다른 패드를 치지 않고 버려진다. */
void testStaleKitCommands()
{
    auto first = makeImpulseKit();    // a 1, b 0.5, c 0.25
    first.serial = 1;

    hvd::Kit second;                  // 패드 순서가 다르다: c 0.25, a 1
    second.serial = 2;
    second.samples.push_back (makeImpulse (0.25f));
    second.samples.push_back (makeImpulse (1.0f));
    second.pads.push_back (makePad ("c", 0));
    second.pads.push_back (makePad ("a", 1));

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, first);
    render (engine, 16);

    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;
    spec.bindings.push_back (bind ("KeyA", "a"));

    std::vector<std::string> warnings;
    hvd::Performer performer (engine);
    const auto firstMapping = hvd::resolveMapping (spec, first, warnings);
    CHECK (firstMapping->kitSerial == 1);
    performer.setMapping (firstMapping);

    // 입력 스레드가 옛 배열로 친 것이 큐에 있는 동안 화면 스레드가 킷을 바꾼다. 같은 블록에서 킷 바꾸기가 먼저 처리된다.
    performer.keyDown (keyA, 1000 * msNs);
    setKit (engine, second);
    CHECK (findOnsets (render (engine, 64)).empty());    // 새 킷의 0번(c)을 치지 않는다

    // 새 킷으로 푼 배열로는 친다. 타격 알림에는 낸 킷의 번호가 붙는다
    hvd::HitEvent event;

    while (engine.popHitEvent (event)) {}

    performer.setMapping (hvd::resolveMapping (spec, second, warnings));
    performer.keyUp (keyA, 1100 * msNs);
    performer.keyDown (keyA, 1200 * msNs);
    const auto onsets = findOnsets (render (engine, 64));
    CHECK (onsets.size() == 1 && isNear (onsets[0].value, 1.0f));
    CHECK (engine.popHitEvent (event) && event.pad == 1 && event.kitSerial == 2);

    // 번호를 달지 않은 지시(화면의 미리 듣기, 도구)는 가리지 않는다
    hit (engine, 0);
    const auto preview = findOnsets (render (engine, 64));
    CHECK (preview.size() == 1 && isNear (preview[0].value, 0.25f));
    engine.detachKit();
}

/** 세기가 NaN이 되어도 소리와 이펙트가 NaN으로 물들지 않는다. */
void testNonFiniteVelocity()
{
    const auto allFinite = [] (const Block& block)
    {
        for (std::size_t i = 0; i < block.left.size(); ++i)
            if (! std::isfinite (block.left[i]) || ! std::isfinite (block.right[i]))
                return false;

        return true;
    };

    auto kit = makeImpulseKit();

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    hvd::FxSettings settings;
    settings.eqLowDb = 3.0f;
    settings.reverbLevel = 0.5f;
    engine.setFxSettings (settings);
    render (engine, 16);

    hit (engine, 0, std::numeric_limits<float>::quiet_NaN());
    CHECK (allFinite (render (engine, 256)));

    // 약한 타격 0배 × 점점 세게(타격마다 1000배)를 오래 누르면 세기가 0 × 무한대가 된다
    hvd::EngineCommand start;
    start.type = hvd::EngineCommand::Type::runnerStart;
    start.runnerId = 1;
    start.pad = 0;
    start.runner.intervalSamples = 64.0;
    start.runner.softScale = 0.0f;
    start.runner.rampPerHit = 1000.0f;
    engine.postFromInput (start);

    CHECK (allFinite (render (engine, 64 * 40)));
    hit (engine, 0);
    const auto after = render (engine, 64);
    CHECK (allFinite (after) && after.left[0] > 0.5f);
    engine.detachKit();

    // 키 배열에 적은 점점 세게는 1/4 ~ 4배로 묶는다
    hvd::MappingSpec spec;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f, "repeat"));
    spec.bindings.back().ramp = 1000.0f;
    std::vector<std::string> warnings;
    const auto mapping = hvd::resolveMapping (spec, kit, warnings);
    CHECK (mapping != nullptr && ! mapping->onPress[0x1e].empty() && isNear (mapping->onPress[0x1e][0].stroke.rampPerHit, 4.0f));
}

void testEffects()
{
    // 저음 셸프 +6dB: 변하지 않는 신호(0 Hz)가 약 2배가 된다
    {
        hvd::Kit kit;
        kit.samples.push_back (makeConstantSample (0.25f, 48000));
        kit.pads.push_back (makePad ("a", 0));

        hvd::Engine engine;
        engine.prepare (48000.0);
        setKit (engine, kit);

        hvd::FxSettings settings;
        settings.eqLowDb = 6.0f;
        engine.setFxSettings (settings);
        CHECK (isNear (engine.getFxSettings().eqLowDb, 6.0f));

        hit (engine, 0);
        const auto block = render (engine, 24000);
        CHECK (isNear (block.left[20000], 0.25f * 1.9953f, 0.005f));

        // 중음과 고음을 올려도 0 Hz 신호는 그대로다
        settings.eqLowDb = 0.0f;
        settings.eqMidDb = 9.0f;
        settings.eqHighDb = 9.0f;
        engine.setFxSettings (settings);
        const auto next = render (engine, 20000);
        CHECK (isNear (next.left[19000], 0.25f, 0.005f));
    }

    // EQ 값을 크게 바꿔도 계수를 한 번에 바꾸지 않고 짧게 옮겨 간다 (블록마다 계단처럼 바뀌면 지퍼 소리가 난다)
    {
        hvd::Kit kit;
        kit.samples.push_back (makeConstantSample (0.25f, 48000));
        kit.pads.push_back (makePad ("a", 0));

        hvd::Engine engine;
        engine.prepare (48000.0);
        setKit (engine, kit);
        hit (engine, 0);
        render (engine, 4800);

        hvd::FxSettings settings;
        settings.eqLowDb = 18.0f;    // 0 Hz에서 약 7.9배
        engine.setFxSettings (settings);
        const auto block = render (engine, 9600);
        CHECK (block.left[480] < 0.25f * 2.0f);                         // 10ms 뒤에는 아직 다 오르지 않았다
        CHECK (isNear (block.left[9000], 0.25f * 7.943f, 0.02f));      // 0.2초 안에 다 오른다
    }

    // 컴프레서: 큰 신호를 줄이고, 줄인 양을 알려 준다
    {
        hvd::Kit kit;
        kit.samples.push_back (makeConstantSample (1.0f, 48000));
        kit.pads.push_back (makePad ("a", 0));

        hvd::Engine engine;
        engine.prepare (48000.0);
        setKit (engine, kit);

        hvd::FxSettings settings;
        settings.compAmount = 1.0f;    // 문턱 -24dB, 비율 4:1 → 18dB 줄이고 9dB 보상
        engine.setFxSettings (settings);

        hit (engine, 0);
        const auto block = render (engine, 24000);
        CHECK (isNear (block.left[20000], 0.3548f, 0.01f));
        CHECK (isNear (block.right[20000], 0.3548f, 0.01f));
        CHECK (isNear (engine.getGainReductionDb(), 18.0f, 0.5f));
    }

    // 리버브: 소리가 끝난 뒤에도 잔향이 남고, 보내는 양이 0인 패드에는 걸리지 않는다
    {
        auto kit = makeImpulseKit();
        hvd::Engine engine;
        engine.prepare (48000.0);
        setKit (engine, kit);

        const auto tailEnergy = [&engine]
        {
            const auto block = render (engine, 24000);
            auto sum = 0.0;

            for (std::size_t i = 4000; i < block.left.size(); ++i)
                sum += std::fabs (block.left[i]) + std::fabs (block.right[i]);

            return sum;
        };

        hit (engine, 0);
        CHECK (tailEnergy() == 0.0);    // 리버브가 꺼져 있으면 임펄스뿐이다

        hvd::FxSettings settings;
        settings.reverbLevel = 1.0f;
        engine.setFxSettings (settings);

        hvd::PadParams dry;
        dry.reverbSend = 0.0f;
        setPadParams (engine, 1, dry);

        hit (engine, 1);
        CHECK (tailEnergy() == 0.0);    // 보내는 양이 0인 패드

        hit (engine, 0);
        CHECK (tailEnergy() > 0.01);

        // 끄면 울리던 잔향을 한 샘플에 끊지 않고 20ms에 걸쳐 줄인 뒤 조용해진다
        settings.reverbLevel = 0.0f;
        engine.setFxSettings (settings);
        const auto fading = render (engine, 2400);
        const auto peak = [&fading] (std::size_t begin, std::size_t end)
        {
            auto most = 0.0f;

            for (auto i = begin; i < end; ++i)
                most = std::max ({ most, std::fabs (fading.left[i]), std::fabs (fading.right[i]) });

            return most;
        };

        CHECK (peak (0, 16) > 0.0f);
        CHECK (peak (1000, 2400) == 0.0f);
        CHECK (tailEnergy() == 0.0);

        // 꺼져 있는 동안은 센드를 모으지 않는다. 다시 켜도 그동안의 소리나 오래된 센드가 잔향으로 나오지 않는다
        hit (engine, 0);
        render (engine, 4800);
        settings.reverbLevel = 1.0f;
        engine.setFxSettings (settings);
        CHECK (tailEnergy() == 0.0);
    }
}

void testPeakLimiter()
{
    constexpr auto ceiling = hvd::PeakLimiter::ceiling;
    constexpr auto sampleRate = 48000.0;
    const auto holdFrames = static_cast<std::size_t> (hvd::PeakLimiter::holdSeconds * sampleRate + 0.5);
    const auto releaseFrames = static_cast<std::size_t> (hvd::PeakLimiter::releaseSeconds * sampleRate + 0.5);

    // 천장 아래의 신호는 손대지 않는다
    {
        hvd::PeakLimiter limiter;
        limiter.prepare (sampleRate);

        std::vector<float> left (2000), right (2000);

        for (std::size_t i = 0; i < left.size(); ++i)
        {
            left[i] = 0.8f * static_cast<float> (std::sin (0.05 * static_cast<double> (i)));
            right[i] = -0.4f * static_cast<float> (std::sin (0.031 * static_cast<double> (i)));
        }

        const auto originalLeft = left;
        const auto originalRight = right;
        limiter.process (left.data(), right.data(), static_cast<int> (left.size()));

        CHECK (left == originalLeft && right == originalRight);
        CHECK (limiter.getGain() == 1.0f);
    }

    // 넘는 샘플은 바로 그 샘플에서 천장에 맞춘다(지연이 없다). 좌우를 같은 비율로 줄이고,
    // 잠깐 붙잡아 둔 뒤 되돌린다
    {
        hvd::PeakLimiter limiter;
        limiter.prepare (sampleRate);

        const std::size_t spike = 100;
        const auto total = spike + holdFrames + 12 * releaseFrames;
        std::vector<float> left (total, 0.3f), right (total, -0.15f);
        left[spike] = 1.8f;    // 천장의 두 배
        right[spike] = -0.9f;

        limiter.process (left.data(), right.data(), static_cast<int> (left.size()));

        CHECK (left[spike - 1] == 0.3f && right[spike - 1] == -0.15f);    // 앞의 샘플은 그대로
        CHECK (isNear (left[spike], ceiling));                            // 넘은 샘플이 바로 천장에 맞는다
        CHECK (isNear (right[spike], -0.5f * ceiling));                   // 오른쪽도 똑같이 절반으로
        CHECK (isNear (left[spike + 1], 0.15f) && isNear (right[spike + 1], -0.075f));

        // 붙잡아 두는 동안에는 절반 그대로이고, 그 뒤부터 되돌아온다
        CHECK (isNear (left[spike + holdFrames], 0.15f));
        CHECK (left[spike + holdFrames + 1] > left[spike + holdFrames]);

        // 되돌리는 시간 상수만큼 지나면 줄인 양이 1/e로 준다 (게인 0.5 → 1 - 0.5/e)
        const auto expected = 0.3f * (1.0f - 0.5f * std::exp (-1.0f));
        CHECK (isNear (left[spike + holdFrames + releaseFrames], expected, 0.001f));

        // 한참 뒤에는 완전히 돌아와, 다시 손대지 않은 그대로 나간다
        CHECK (left.back() == 0.3f && right.back() == -0.15f);
        CHECK (limiter.getGain() == 1.0f);
    }

    // 계속 큰 신호(저음에 고음이 실린 것)도 천장을 넘지 않고 좌우의 비율이 그대로다.
    // 장치 버퍼처럼 조각내 처리해도 한 번에 처리한 것과 같다
    {
        std::vector<float> left (9600), right (9600);

        for (std::size_t i = 0; i < left.size(); ++i)
        {
            const auto seconds = static_cast<double> (i) / sampleRate;
            const auto value = 2.0 * std::sin (6.283185307179586 * 60.0 * seconds)
                             + 0.4 * std::sin (6.283185307179586 * 7000.0 * seconds);
            left[i] = static_cast<float> (value);
            right[i] = static_cast<float> (0.5 * value);
        }

        auto wholeLeft = left;
        auto wholeRight = right;

        hvd::PeakLimiter whole;
        whole.prepare (sampleRate);
        whole.process (wholeLeft.data(), wholeRight.data(), static_cast<int> (wholeLeft.size()));

        hvd::PeakLimiter chunked;
        chunked.prepare (sampleRate);

        for (std::size_t done = 0; done < left.size(); done += 128)
            chunked.process (left.data() + done, right.data() + done,
                             static_cast<int> (std::min<std::size_t> (128, left.size() - done)));

        auto peak = 0.0f;
        auto sameAsWhole = true;
        auto ratioKept = true;

        for (std::size_t i = 0; i < left.size(); ++i)
        {
            peak = std::max ({ peak, std::fabs (left[i]), std::fabs (right[i]) });
            sameAsWhole = sameAsWhole && isNear (left[i], wholeLeft[i], 1.0e-6f) && isNear (right[i], wholeRight[i], 1.0e-6f);
            ratioKept = ratioKept && isNear (right[i], 0.5f * left[i]);
        }

        CHECK (peak <= ceiling + 1.0e-5f);
        CHECK (peak > ceiling - 1.0e-3f);    // 필요한 만큼만 줄인다
        CHECK (sameAsWhole);
        CHECK (ratioKept);
        CHECK (chunked.getGain() < 1.0f);    // 아직 줄이는 중이다
    }

    // 샘플레이트가 바뀌면 시간도 따라간다
    {
        const auto holdFramesAt96k = static_cast<std::size_t> (hvd::PeakLimiter::holdSeconds * 96000.0 + 0.5);

        hvd::PeakLimiter limiter;
        limiter.prepare (96000.0);

        std::vector<float> left (holdFramesAt96k + 100, 0.3f), right (holdFramesAt96k + 100, 0.3f);
        left[0] = 1.8f;
        limiter.process (left.data(), right.data(), static_cast<int> (left.size()));

        CHECK (isNear (left[holdFramesAt96k], 0.15f));
        CHECK (left[holdFramesAt96k + 1] > left[holdFramesAt96k]);
    }

    // reset()은 줄이던 것을 바로 푼다
    {
        hvd::PeakLimiter limiter;
        limiter.prepare (sampleRate);

        float left[] = { 3.0f, 0.3f };
        float right[] = { 3.0f, 0.3f };
        limiter.process (left, right, 2);
        CHECK (isNear (left[0], ceiling) && isNear (left[1], 0.1f * ceiling));
        CHECK (isNear (limiter.getGain(), ceiling / 3.0f));

        limiter.reset();
        CHECK (limiter.getGain() == 1.0f);

        float nextLeft[] = { 0.3f };
        float nextRight[] = { -0.3f };
        limiter.process (nextLeft, nextRight, 1);
        CHECK (nextLeft[0] == 0.3f && nextRight[0] == -0.3f);
    }
}

} // namespace coretests
