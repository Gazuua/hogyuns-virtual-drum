// 코어 자동 테스트: 엔진 기본: 큐, 키 코드, 보고 간격, 매핑, 타격과 세기, 초크, 울림, 라운드 로빈, 레이어, 보이스 빼앗기, 킷 바꾸기.

#include "CoreTestList.h"
#include "CoreTestSupport.h"

#include "core/InputTiming.h"
#include "core/SpscQueue.h"
#include "core/Stroke.h"

namespace coretests
{

//==============================================================================
void testQueue()
{
    hvd::SpscQueue<int, 8> queue;
    int value = 0;

    CHECK (! queue.pop (value));

    for (int i = 0; i < 7; ++i)
        CHECK (queue.push (i));

    CHECK (! queue.push (99));    // 용량 8이면 7개까지 담긴다

    for (int i = 0; i < 7; ++i)
    {
        CHECK (queue.pop (value));
        CHECK (value == i);
    }

    CHECK (! queue.pop (value));

    // 끝을 넘어 처음으로 돌아가도 순서가 유지되는지
    for (int round = 0; round < 20; ++round)
    {
        CHECK (queue.push (round));
        CHECK (queue.push (round + 100));
        CHECK (queue.pop (value) && value == round);
        CHECK (queue.pop (value) && value == round + 100);
    }
}

void testKeyCodes()
{
    CHECK (hvd::keyFromName ("KeyJ") == hvd::KeyCode { 0x24 });
    CHECK (hvd::keyFromName ("keyj") == hvd::KeyCode { 0x24 });
    CHECK (hvd::keyFromName ("Space") == hvd::KeyCode { 0x39 });
    CHECK (hvd::keyFromName ("ShiftLeft") == hvd::KeyCode { 0x2a });
    CHECK (hvd::keyFromName ("ShiftRight") == hvd::KeyCode { 0x36 });
    CHECK (hvd::keyFromName ("ControlRight") == hvd::makeKeyCode (0x1d, true));
    CHECK (hvd::keyFromName ("Numpad1") == hvd::KeyCode { 0x4f });
    CHECK (hvd::keyFromName ("NumpadEnter") == hvd::makeKeyCode (0x1c, true));
    CHECK (hvd::keyFromName ("Enter") == hvd::KeyCode { 0x1c });
    CHECK (! hvd::keyFromName ("NoSuchKey").has_value());
    CHECK (! hvd::keyFromName ("").has_value());

    CHECK (hvd::keyName (0x24) == "KeyJ");
    CHECK (hvd::keyLabel (0x24) == "J");
    CHECK (hvd::keyLabel (0x4f) == "Num 1");

    // 표에 없는 키는 스캔코드 이름으로 오가야 한다
    CHECK (hvd::keyName (0x5e) == "Scan_5E");
    CHECK (hvd::keyName (hvd::makeKeyCode (0x5e, true)) == "Scan_E0_5E");
    CHECK (hvd::keyFromName ("Scan_5E") == hvd::KeyCode { 0x5e });
    CHECK (hvd::keyFromName ("Scan_E0_5E") == hvd::makeKeyCode (0x5e, true));
    CHECK (! hvd::keyFromName ("Scan_00").has_value());
    CHECK (! hvd::keyFromName ("Scan_ZZ").has_value());

    // F13~F24 (풋스위치를 F13 등으로 바꿔 쓴다). 예전에 "Scan_64"로 저장한 설정도 그대로 읽힌다
    CHECK (hvd::keyName (0x64) == "F13" && hvd::keyLabel (0x64) == "F13");
    CHECK (hvd::keyName (0x6e) == "F23" && hvd::keyName (0x76) == "F24");
    CHECK (hvd::keyFromName ("F24") == hvd::KeyCode { 0x76 });
    CHECK (hvd::keyFromName ("Scan_64") == hvd::KeyCode { 0x64 } && hvd::keyFromName ("Scan_67") == hvd::KeyCode { 0x67 });

    // 화면 이름은 한국어 자판에 맞춘다
    CHECK (hvd::keyLabel (0x72) == "한/영" && hvd::keyLabel (0x71) == "한자");

    // 모든 키 번호가 이름으로 갔다가 같은 번호로 돌아오는지
    for (unsigned code = 1; code < hvd::numKeyCodes; ++code)
    {
        if ((code & 0xff) == 0)
            continue;

        const auto key = static_cast<hvd::KeyCode> (code);
        CHECK (hvd::keyFromName (hvd::keyName (key)) == key);
    }

    // 풋스위치의 스위치: 키보드가 쓰지 않는 번호에 이름이 붙어 있다
    CHECK (hvd::keyFromName ("Pedal1") == hvd::pedalKey (0));
    CHECK (hvd::keyFromName ("pedal3") == hvd::pedalKey (2));
    CHECK (hvd::keyName (hvd::pedalKey (1)) == "Pedal2");
    CHECK (hvd::keyLabel (hvd::pedalKey (hvd::maxPedalKeys - 1)) == "페달 " + std::to_string (hvd::maxPedalKeys));
    CHECK (hvd::isPedalKey (hvd::pedalKey (0)) && hvd::isPedalKey (hvd::pedalKey (hvd::maxPedalKeys - 1)));
    CHECK (! hvd::isPedalKey (hvd::pedalKey (hvd::maxPedalKeys)) && ! hvd::isPedalKey (0x39));
    CHECK ((hvd::firstPedalKey & 0x7f) != hvd::firstPedalKey);    // 스캔코드는 0x7f까지만 쓴다

    // 마우스 옆 단추도 이름이 붙은 키다. 페달 키와 겹치지 않는다
    CHECK (hvd::keyFromName ("MouseBack") == hvd::mouseKey (0) && hvd::keyFromName ("mouseforward") == hvd::mouseKey (1));
    CHECK (hvd::keyName (hvd::mouseKey (1)) == "MouseForward");
    CHECK (hvd::isMouseKey (hvd::mouseKey (0)) && ! hvd::isPedalKey (hvd::mouseKey (0)) && ! hvd::isMouseKey (hvd::pedalKey (hvd::maxPedalKeys - 1)));
    CHECK ((hvd::mouseKey (hvd::numMouseKeys - 1) & 0x7f) != hvd::mouseKey (hvd::numMouseKeys - 1));
}

/** 보고 간격 어림: 정해진 간격의 격자 위에 놓인 시각들을 만들어 넣어 본다. */
void testReportInterval()
{
    // 사람이 밟는 것처럼 들쭉날쭉한 시각을 만들고, 장치가 gridMs마다만 알려 준다고 보고 격자에 맞춘다.
    const auto makeTimes = [] (double gridMs, double jitterMs, int count)
    {
        std::vector<double> times;
        std::uint32_t state = 12345;

        const auto random = [&state]
        {
            state = state * 1664525u + 1013904223u;
            return static_cast<double> (state >> 8) / static_cast<double> (1u << 24);    // 0 ~ 1
        };

        auto time = 1000.0;

        for (int i = 0; i < count; ++i)
        {
            time += 40.0 + 180.0 * random();    // 누르고 떼는 사이, 떼고 다시 누르는 사이
            const auto reported = gridMs > 0.0 ? std::ceil (time / gridMs) * gridMs : time;
            times.push_back (reported + jitterMs * (random() - 0.5));
        }

        return times;
    };

    for (const auto grid : { 1.0, 2.0, 4.0, 8.0, 10.0, 16.0 })
    {
        const auto times = makeTimes (grid, 0.1, 80);
        const auto found = hvd::estimateReportInterval (times);

        CHECK (found.enough);
        CHECK (found.intervalMs == grid);
        CHECK (found.shortestGapMs >= 20.0 && found.shortestGapMs <= 240.0);
    }

    // 격자가 없으면(1ms보다 훨씬 촘촘하면) 간격을 찾지 못한다
    {
        const auto found = hvd::estimateReportInterval (makeTimes (0.0, 0.0, 80));
        CHECK (found.enough);
        CHECK (found.intervalMs == 0.0);
    }

    // 조금만 모였으면 판단하지 않는다
    {
        const auto found = hvd::estimateReportInterval (makeTimes (8.0, 0.1, 10));
        CHECK (! found.enough);
        CHECK (found.numSamples == 9);
        CHECK (found.intervalMs == 0.0);
    }

    // 같은 보고에 실려 온 키(차이가 거의 0)와 한참 쉰 뒤의 키는 세지 않는다
    {
        auto times = makeTimes (8.0, 0.1, 60);
        const auto last = times.back();
        times.push_back (last + 0.03);
        times.push_back (last + 5000.0);

        const auto found = hvd::estimateReportInterval (times);
        CHECK (found.numSamples == 59);
        CHECK (found.intervalMs == 8.0);
    }

    // 킥과 크래시처럼 몇 ms 차이로 함께 누른 것이 많아도, 후보 간격보다 가까운 두 보고는 그 후보를 부정하는 증거다.
    // 1ms 장치를 32ms로 읽으면 안 된다.
    {
        std::vector<double> times;
        auto time = 1000.0;

        for (int i = 0; i < 60; ++i)
        {
            time += i % 10 < 3 ? 47.0 + 11.0 * (i % 7) : 2.0 + static_cast<double> (i % 5);    // 셋은 따로, 일곱은 2~6ms 차이로 함께
            times.push_back (time);
        }

        const auto found = hvd::estimateReportInterval (times);
        CHECK (found.enough);
        CHECK (found.intervalMs == 1.0);
    }

    CHECK (hvd::estimateReportInterval ({}).numSamples == 0);
}

void testMapping()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (1.0f, 100));
    kit.pads.push_back (makePad ("kick", 0));
    kit.pads.push_back (makePad ("snare", 0));
    kit.pads.push_back (makePad ("crash", 0));

    hvd::MappingSpec spec;
    spec.name = "test";
    spec.bindings.push_back ({ "KeyF", "hit", { "snare" }, 1.0f });
    spec.bindings.push_back ({ "KeyJ", "hit", { "snare" }, 0.3f });            // 한 패드에 키 여러 개
    spec.bindings.push_back ({ "Space", "hit", { "kick", "crash" }, 0.9f });   // 한 키에 패드 여러 개
    spec.bindings.push_back ({ "KeyM", "choke", { "crash" }, 1.0f });
    spec.bindings.push_back ({ "KeyQ", "hit", { "nothing" }, 1.0f });          // 없는 패드
    spec.bindings.push_back ({ "Bogus", "hit", { "kick" }, 1.0f });            // 없는 키
    spec.bindings.push_back ({ "KeyZ", "explode", { "kick" }, 1.0f });         // 없는 동작
    spec.bindings.push_back ({ "KeyX", "hit", { "kick" }, 7.0f });             // 범위를 넘는 세기

    std::vector<std::string> warnings;
    const auto mapping = hvd::resolveMapping (spec, kit, warnings);

    CHECK (mapping != nullptr);
    CHECK (warnings.size() == 3);

    // 경고는 화면의 키 이름(Q)으로 알린다. 파일 속 이름(KeyQ)은 쓰지 않는다
    CHECK (warnings.size() == 3 && warnings[0].find ("Q 키") != std::string::npos && warnings[0].find ("KeyQ") == std::string::npos
           && warnings[0].find ("nothing") != std::string::npos);
    CHECK (warnings.size() == 3 && warnings[1].find ("Bogus") != std::string::npos);
    CHECK (warnings.size() == 3 && warnings[2].find ("Z 키") != std::string::npos && warnings[2].find ("explode") != std::string::npos);

    const auto& onF = mapping->onPress[0x21];
    CHECK (onF.size() == 1 && onF[0].pad == 1 && onF[0].type == hvd::KeyAction::Type::hit);

    const auto& onJ = mapping->onPress[0x24];
    CHECK (onJ.size() == 1 && isNear (onJ[0].velocity, 0.3f));

    const auto& onSpace = mapping->onPress[0x39];
    CHECK (onSpace.size() == 2 && onSpace[0].pad == 0 && onSpace[1].pad == 2);

    const auto& onM = mapping->onPress[0x32];
    CHECK (onM.size() == 1 && onM[0].type == hvd::KeyAction::Type::choke && onM[0].pad == 2);

    CHECK (mapping->onPress[0x10].empty());                        // KeyQ: 없는 패드라 비어 있다
    CHECK (isNear (mapping->onPress[0x2d][0].velocity, 1.0f));      // KeyX: 1로 잘린다

    CHECK (mapping->keysForPad.size() == 3);
    CHECK (mapping->keysForPad[1].size() == 2);    // snare: F, J
    CHECK (mapping->keysForPad[2].size() == 1);    // crash: Space (choke 키는 세지 않는다)
}

void testHitAndVelocity()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (1.0f, 1000));
    kit.pads.push_back (makePad ("a", 0));
    kit.pads[0].velocityCurve = 2.0f;

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    CHECK (render (engine, 64).left[0] == 0.0f);    // 치기 전에는 조용하다

    hit (engine, 0, 0.5f);
    const auto block = render (engine, 64);

    CHECK (isNear (block.left[0], 0.25f));    // 0.5의 제곱
    CHECK (isNear (block.left[63], 0.25f));
    CHECK (isNear (block.right[0], 0.25f));   // 모노 샘플은 양쪽에 똑같이
    CHECK (engine.getActiveVoiceCount() == 1);
    CHECK (engine.getHitCount (0) == 1);
    CHECK (isNear (engine.getLastVelocity (0), 0.5f));

    // 샘플이 끝나면 보이스가 비워진다
    render (engine, 2000);
    CHECK (engine.getActiveVoiceCount() == 0);

    // 없는 패드를 쳐도 아무 일 없다
    hit (engine, 50);
    CHECK (render (engine, 64).left[0] == 0.0f);
}

void testOverlap()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (0.5f, 1000));
    kit.pads.push_back (makePad ("a", 0));

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    hit (engine, 0);
    render (engine, 64);
    hit (engine, 0);
    const auto block = render (engine, 64);

    CHECK (isNear (block.left[0], 1.0f));    // 앞 소리의 꼬리와 새 소리가 겹친다
    CHECK (engine.getActiveVoiceCount() == 2);
}

void testDelay()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (1.0f, 1000));
    kit.pads.push_back (makePad ("a", 0));

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);
    render (engine, 64);

    hit (engine, 0, 1.0f, 10);
    auto block = render (engine, 64);
    CHECK (block.left[9] == 0.0f);
    CHECK (isNear (block.left[10], 1.0f));

    // 한 블록보다 긴 지연
    render (engine, 2000);
    hit (engine, 0, 1.0f, 100);
    block = render (engine, 64);
    CHECK (block.left[63] == 0.0f);
    block = render (engine, 64);
    CHECK (block.left[35] == 0.0f);
    CHECK (isNear (block.left[36], 1.0f));
}

void testChokeGroup()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (1.0f, 10000));    // 열린 하이햇 역할
    kit.samples.push_back (makeConstantSample (0.0f, 10000));    // 닫힌 하이햇 역할 (소리 없음)
    kit.groupNames.push_back ("hihat");

    auto open = makePad ("open", 0);
    open.group = 0;
    open.cutsMask = 1;
    open.chokeFadeMs = 1.0f;    // 48kHz에서 48프레임
    kit.pads.push_back (open);

    auto closed = makePad ("closed", 1);
    closed.group = 0;
    closed.cutsMask = 1;
    kit.pads.push_back (closed);

    kit.pads.push_back (makePad ("snare", 0));    // 그룹 없음

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    hit (engine, 0);
    hit (engine, 2);
    auto block = render (engine, 64);
    CHECK (isNear (block.left[0], 2.0f));    // open + snare

    hit (engine, 1);
    block = render (engine, 64);
    CHECK (block.left[0] < 2.0f);             // open이 줄어들기 시작
    CHECK (block.left[10] < block.left[0]);
    CHECK (isNear (block.left[60], 1.0f));    // open은 사라지고 snare만 남는다
    CHECK (engine.getActiveVoiceCount() == 2);    // snare + closed
}

void testChokePad()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (1.0f, 10000));
    auto crash = makePad ("crash", 0);
    crash.chokeFadeMs = 1.0f;
    kit.pads.push_back (crash);
    kit.pads.push_back (makePad ("ride", 0));

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    hit (engine, 0);
    hit (engine, 1);
    render (engine, 64);

    hvd::EngineCommand choke;
    choke.type = hvd::EngineCommand::Type::chokePad;
    choke.pad = 0;
    engine.postFromInput (choke);

    const auto block = render (engine, 64);
    CHECK (isNear (block.left[60], 1.0f));    // crash만 멈추고 ride는 계속 울린다
    CHECK (engine.getActiveVoiceCount() == 1);

    hvd::EngineCommand allOff;
    allOff.type = hvd::EngineCommand::Type::allSoundOff;
    engine.postFromControl (allOff);
    render (engine, 4096);
    CHECK (engine.getActiveVoiceCount() == 0);
}

void testSympathetic()
{
    // 킥을 치면 스네어 울림 패드가 함께 작게 울린다. 그 패드의 타격으로는 세지 않는다.
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (1.0f, 1000));
    kit.samples.push_back (makeConstantSample (0.25f, 1000));
    auto kick = makePad ("kick", 0);
    kick.sympatheticPad = 2;
    kick.sympatheticAmount = 0.5f;
    kit.pads.push_back (kick);
    kit.pads.push_back (makePad ("snare", 0));
    kit.pads.push_back (makePad ("snare_buzz", 1));

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);
    render (engine, 16);

    hvd::HitEvent event;

    while (engine.popHitEvent (event)) {}

    hit (engine, 0);
    auto block = render (engine, 64);
    CHECK (isNear (block.left[0], 1.0f + 0.25f * 0.5f));
    CHECK (engine.getActiveVoiceCount() == 2);
    CHECK (engine.getHitCount (0) == 1 && engine.getHitCount (2) == 0);

    auto events = 0;

    while (engine.popHitEvent (event))
        ++events;

    CHECK (events == 1);

    // 스네어를 쳐도 울림 패드는 따라 울지 않는다.
    hvd::EngineCommand off;
    off.type = hvd::EngineCommand::Type::allSoundOff;
    engine.postFromControl (off);
    render (engine, 4096);
    hit (engine, 1);
    block = render (engine, 64);
    CHECK (isNear (block.left[0], 1.0f));
    CHECK (engine.getActiveVoiceCount() == 1);

    // 울림 패드를 뮤트하면 킥만, 킥을 뮤트하면 둘 다 나지 않는다.
    const auto setMute = [&engine] (int pad, bool mute)
    {
        hvd::EngineCommand command;
        command.type = hvd::EngineCommand::Type::setPadParams;
        command.pad = static_cast<std::uint16_t> (pad);
        command.padParams.mute = mute;
        engine.postFromControl (command);
    };

    engine.postFromControl (off);
    render (engine, 4096);
    setMute (2, true);
    hit (engine, 0);
    block = render (engine, 64);
    CHECK (isNear (block.left[0], 1.0f));

    engine.postFromControl (off);
    render (engine, 4096);
    setMute (2, false);
    setMute (0, true);
    hit (engine, 0);
    block = render (engine, 64);
    CHECK (isNear (block.left[0], 0.0f));
    CHECK (engine.getActiveVoiceCount() == 0);
}

void testSkipAndChokeCount()
{
    // 앞부분을 건너뛰고 낼 때는 그 자리부터 3ms 동안 키운다 (풋 스플래시).
    hvd::Kit kit;
    hvd::Sample ramp;

    for (int i = 0; i < 4000; ++i)
        ramp.left.push_back (static_cast<float> (i) / 4000.0f);

    kit.samples.push_back (std::make_shared<const hvd::Sample> (ramp));
    kit.pads.push_back (makePad ("splash", 0));

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);
    render (engine, 16);

    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::hit;
    command.pad = 0;
    command.skipSamples = 1000;
    engine.postFromInput (command);

    const auto block = render (engine, 300);
    CHECK (block.left[0] > 0.0f && block.left[0] < 0.25f * 0.02f);    // 작게 시작한다
    CHECK (block.left[50] < 1050.0f / 4000.0f);
    CHECK (isNear (block.left[200], 1200.0f / 4000.0f, 1.0e-4f));     // 3ms(144프레임) 뒤에는 그대로

    // 너무 많이 건너뛰면 낼 소리가 없다.
    command.skipSamples = 5000;
    engine.postFromInput (command);
    render (engine, 64);
    CHECK (engine.getActiveVoiceCount() == 1);
    CHECK (engine.getHitCount (0) == 2);

    // 멈춤 지시는 패드마다 센다.
    CHECK (engine.getChokeCount (0) == 0);
    hvd::EngineCommand choke;
    choke.type = hvd::EngineCommand::Type::chokePad;
    choke.pad = 0;
    engine.postFromInput (choke);
    render (engine, 64);
    CHECK (engine.getChokeCount (0) == 1);
    CHECK (engine.getChokeCount (-1) == 0 && engine.getChokeCount (hvd::Engine::maxPads) == 0);
}

void testRoundRobin()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (0.25f, 16));
    kit.samples.push_back (makeConstantSample (0.5f, 16));

    auto pad = makePad ("a", 0);
    pad.layers[0].samples.push_back (1);
    kit.pads.push_back (pad);

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    const float expected[] = { 0.25f, 0.5f, 0.25f, 0.5f };

    for (const auto value : expected)
    {
        hit (engine, 0);
        CHECK (isNear (render (engine, 32).left[0], value));
    }

    // 두 레이어를 번갈아 쳐도 레이어마다 따로 돈다 (카운터가 패드에 하나면 레이어마다 한 샘플만 나온다).
    hvd::Kit layered;
    layered.samples.push_back (makeConstantSample (0.1f, 16));     // 약한 레이어
    layered.samples.push_back (makeConstantSample (0.2f, 16));
    layered.samples.push_back (makeConstantSample (0.6f, 16));     // 센 레이어
    layered.samples.push_back (makeConstantSample (0.8f, 16));

    hvd::Pad snare;
    snare.id = "snare";
    hvd::Layer soft;
    soft.upTo = 0.5f;
    soft.nominal = 0.5f;
    soft.samples = { 0, 1 };
    hvd::Layer hard;
    hard.samples = { 2, 3 };
    snare.layers = { soft, hard };
    layered.pads.push_back (snare);

    setKit (engine, layered);

    const std::pair<float, float> alternating[] = { { 0.5f, 0.1f }, { 1.0f, 0.6f }, { 0.5f, 0.2f }, { 1.0f, 0.8f },
                                                    { 0.5f, 0.1f }, { 1.0f, 0.6f } };

    for (const auto& [velocity, value] : alternating)
    {
        hit (engine, 0, velocity);
        CHECK (isNear (render (engine, 32).left[0], value));
    }
}

void testLayers()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (0.1f, 16));    // 약한 타격 샘플
    kit.samples.push_back (makeConstantSample (0.8f, 16));    // 센 타격 샘플

    hvd::Pad pad;
    pad.id = "snare";

    hvd::Layer soft;
    soft.upTo = 0.5f;
    soft.nominal = 0.5f;
    soft.samples.push_back (0);

    hvd::Layer hard;
    hard.upTo = 1.0f;
    hard.nominal = 1.0f;
    hard.samples.push_back (1);

    pad.layers = { soft, hard };
    kit.pads.push_back (pad);

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    const auto play = [&engine] (float velocity)
    {
        hit (engine, 0, velocity);
        return render (engine, 32).left[0];
    };

    CHECK (isNear (play (0.5f), 0.1f));      // 약한 레이어를 원래 크기로
    CHECK (isNear (play (0.25f), 0.05f));    // 약한 레이어를 절반 크기로
    CHECK (isNear (play (1.0f), 0.8f));      // 센 레이어를 원래 크기로
    CHECK (isNear (play (0.75f), 0.6f));     // 센 레이어를 0.75배로
    CHECK (play (0.0f) == 0.0f);             // 세기 0은 소리를 내지 않는다
}

void testResampledPlayback()
{
    hvd::Kit kit;

    hvd::Sample ramp;
    ramp.sampleRate = 24000.0;    // 엔진 샘플레이트의 절반: 한 프레임에 0.5씩 나아간다

    for (int i = 0; i < 200; ++i)
        ramp.left.push_back (static_cast<float> (i));

    kit.samples.push_back (std::make_shared<const hvd::Sample> (ramp));
    kit.pads.push_back (makePad ("ramp", 0));

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    hit (engine, 0);
    auto block = render (engine, 64);
    CHECK (isNear (block.left[10], 5.0f, 1.0e-3f));
    CHECK (isNear (block.left[11], 5.5f, 1.0e-3f));

    // 재생 속도 배율 2: 한 프레임에 한 샘플씩. 엔진은 킷을 넘겨받을 때 패드 설정을 읽으므로 다시 넘긴다.
    render (engine, 2000);
    kit.pads[0].pitchRatio = 2.0f;
    setKit (engine, kit);
    hit (engine, 0);
    block = render (engine, 64);
    CHECK (isNear (block.left[10], 10.0f, 1.0e-3f));
}

void testPan()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (1.0f, 100));
    kit.pads.push_back (makePad ("right", 0));
    kit.pads.push_back (makePad ("leftish", 0));
    kit.pads[0].pan = 1.0f;
    kit.pads[1].pan = -0.5f;

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    hit (engine, 0);
    auto block = render (engine, 200);
    CHECK (block.left[0] == 0.0f);
    CHECK (isNear (block.right[0], 1.0f));

    hit (engine, 1);
    block = render (engine, 64);
    CHECK (isNear (block.left[0], 1.0f));
    CHECK (isNear (block.right[0], 0.5f));
}

void testVoiceStealing()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (0.001f, 100000));
    kit.pads.push_back (makePad ("a", 0));

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    for (int i = 0; i < 300; ++i)
    {
        hit (engine, 0);
        render (engine, 16);
    }

    render (engine, 512);    // 빼앗긴 소리가 줄어들며 끝날 때까지
    CHECK (engine.getActiveVoiceCount() == hvd::Engine::maxVoices);
    CHECK (engine.getHitCount (0) == 300);
    CHECK (engine.getStolenVoiceCount() == 300 - hvd::Engine::maxVoices);
}

void testStealOrder()
{
    // 보이스가 다 찼을 때 내주는 차례: 사라지는 중인 것 → 같은 패드의 가장 오래된 것 → 가장 작게 울리는 것.
    // 내준 소리는 3ms 동안 줄어들며 끝나서 출력이 한 프레임에 튀지 않는다.
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (0.001f, 100000));     // 보통 소리
    kit.samples.push_back (makeConstantSample (0.0f, 100000));       // 소리 없음
    kit.samples.push_back (makeConstantSample (0.0005f, 100000));    // 작은 소리
    kit.samples.push_back (makeConstantSample (0.01f, 100000));      // 큰 소리
    kit.pads.push_back (makePad ("a", 0));
    kit.pads.push_back (makePad ("silent", 1));
    kit.pads.push_back (makePad ("quiet", 2));
    auto loud = makePad ("loud", 3);
    loud.chokeFadeMs = 2000.0f;
    kit.pads.push_back (loud);

    constexpr auto others = static_cast<float> (hvd::Engine::maxVoices - 1) * 0.001f;

    // 패드 first를 먼저, second를 다음에 치고 나머지 보이스를 a로 채운다.
    const auto fill = [] (hvd::Engine& engine, int first, int second)
    {
        hit (engine, first);
        render (engine, 16);

        if (second >= 0)
        {
            hit (engine, second);
            render (engine, 16);
        }

        for (int i = second >= 0 ? 2 : 1; i < hvd::Engine::maxVoices; ++i)
        {
            hit (engine, 0);
            render (engine, 16);
        }
    };

    const auto largestStep = [] (const Block& block, float previous)
    {
        auto step = std::abs (block.left[0] - previous);

        for (std::size_t i = 1; i < block.left.size(); ++i)
            step = std::max (step, std::abs (block.left[i] - block.left[i - 1]));

        return step;
    };

    // 1. 가장 작게 울리는 것 (가장 오래된 것이 아니다). 소리 없는 패드를 쳐서 하나를 빼앗게 한다.
    {
        hvd::Engine engine;
        engine.prepare (48000.0);
        setKit (engine, kit);
        fill (engine, 0, 2);

        const auto before = render (engine, 64);
        CHECK (isNear (before.left[63], others + 0.0005f, 1.0e-4f));

        hit (engine, 1);
        const auto block = render (engine, 512);
        CHECK (engine.getStolenVoiceCount() == 1);
        CHECK (largestStep (block, before.left[63]) < 1.0e-5f);    // 0.0005를 144프레임에 나눠 줄인다
        CHECK (block.left[100] > others + 0.0001f);                // 3ms가 지나기 전에는 아직 남아 있다
        CHECK (isNear (block.left[511], others, 1.0e-4f));         // 작은 소리만 빠졌다

        // 줄어드는 중인 소리도 킷을 바꾸면 5ms 안에 끝난다 (바꾸기 전 킷은 그 뒤에 내려놓는다).
        hit (engine, 1);
        render (engine, 16);
        setKit (engine, kit);
        render (engine, 512);
        CHECK (render (engine, 64).left[0] == 0.0f && engine.getActiveVoiceCount() == 0);
    }

    // 2. 사라지는 중인 것 (작지도 오래되지도 않았다)
    {
        hvd::Engine engine;
        engine.prepare (48000.0);
        setKit (engine, kit);
        fill (engine, 0, 3);

        hvd::EngineCommand choke;
        choke.type = hvd::EngineCommand::Type::chokePad;
        choke.pad = 3;
        engine.postFromInput (choke);
        render (engine, 64);

        hit (engine, 1);
        render (engine, 512);
        CHECK (isNear (render (engine, 64).left[0], others, 1.0e-4f));    // 큰 소리만 빠졌다
    }

    // 3. 같은 패드의 가장 오래된 것. 그 전에 친 소리는 작고 오래됐어도 남는다 (롤을 누르는 동안의 심벌).
    {
        hvd::Engine engine;
        engine.prepare (48000.0);
        setKit (engine, kit);
        fill (engine, 2, -1);

        const auto before = render (engine, 64);
        hit (engine, 0);
        render (engine, 512);
        CHECK (isNear (render (engine, 64).left[0], before.left[63], 1.0e-4f));    // a 하나가 나가고 a 하나가 들어왔다
        engine.takePadPeak (2);
        render (engine, 64);
        CHECK (isNear (engine.takePadPeak (2), 0.0005f));
    }
}

void testRollKeepsCymbals()
{
    // 버즈 롤(85ms마다 네 번 튐, 초당 47타)과 크래시 스웰(60ms 반복)을 7초 동안 함께 누르면 보이스가 모자란다.
    // 그래도 그 전에 친 라이드는 끊기지 않는다. 롤과 스웰은 자기 패드의 오래된 소리를 내준다.
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (0.001f, 48000 * 10));    // 라이드 10초
    kit.samples.push_back (makeConstantSample (0.001f, 163680));        // 스네어 3.41초
    kit.samples.push_back (makeConstantSample (0.001f, 48000 * 7));     // 크래시 7초
    kit.pads.push_back (makePad ("ride", 0));
    kit.pads.push_back (makePad ("snare", 1));
    kit.pads.push_back (makePad ("crash", 2));

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);
    hit (engine, 0);
    render (engine, 128);

    const auto start = [&engine] (std::uint32_t id, int pad, hvd::RunnerParams::Kind kind, double intervalSamples)
    {
        hvd::EngineCommand command;
        command.type = hvd::EngineCommand::Type::runnerStart;
        command.pad = static_cast<std::uint16_t> (pad);
        command.runnerId = id;
        command.runner.kind = kind;
        command.runner.intervalSamples = intervalSamples;
        engine.postFromInput (command);
    };

    start (1, 1, hvd::RunnerParams::Kind::buzz, 4080.0);
    start (2, 2, hvd::RunnerParams::Kind::repeat, 2880.0);

    auto mostVoices = 0;
    auto rideKept = true;

    for (int block = 0; block < 48000 * 7 / 128; ++block)
    {
        render (engine, 128);
        mostVoices = std::max (mostVoices, engine.getActiveVoiceCount());
        rideKept = rideKept && isNear (engine.takePadPeak (0), 0.001f);
    }

    CHECK (engine.getStolenVoiceCount() > 0);    // 보이스가 모자랐다
    CHECK (mostVoices >= hvd::Engine::maxVoices && mostVoices <= hvd::Engine::maxVoices + hvd::Engine::maxReleasingVoices);
    CHECK (rideKept);
}

void testKitSwap()
{
    hvd::Kit first, second;
    first.samples.push_back (makeConstantSample (1.0f, 10000));
    first.pads.push_back (makePad ("a", 0));
    second.samples.push_back (makeConstantSample (0.5f, 10000));
    second.pads.push_back (makePad ("a", 0));

    hvd::Engine engine;
    engine.prepare (48000.0);

    setKit (engine, first);
    hit (engine, 0);
    CHECK (isNear (render (engine, 64).left[0], 1.0f));
    CHECK (engine.popRetiredKit() == nullptr);

    // 킷을 바꾸면 울리던 소리는 5ms(240프레임)에 걸쳐 줄어 끝난다 (한 번에 끊으면 딸깍 소리가 난다).
    // 옛 킷은 그 소리가 다 끝난 뒤에 돌려준다.
    setKit (engine, second);
    auto block = render (engine, 64);
    CHECK (block.left[0] > 0.9f && block.left[63] < block.left[0] && block.left[63] > 0.5f);
    CHECK (engine.popRetiredKit() == nullptr);

    block = render (engine, 512);
    CHECK (block.left[200] == 0.0f);
    CHECK (engine.popRetiredKit() == &first);
    CHECK (engine.popRetiredKit() == nullptr);

    hit (engine, 0);
    CHECK (isNear (render (engine, 64).left[0], 0.5f));

    CHECK (engine.detachKit() == &second);
    hit (engine, 0);
    CHECK (render (engine, 64).left[0] == 0.0f);

    // 줄어드는 중에 또 바꾸면 남은 소리를 바로 멈추고, 새 킷이 아닌 두 킷을 모두 돌려준다
    {
        hvd::Kit third;
        third.samples.push_back (makeConstantSample (0.25f, 10000));
        third.pads.push_back (makePad ("a", 0));

        hvd::Engine other;
        other.prepare (48000.0);
        setKit (other, first);
        hit (other, 0);
        render (other, 64);
        setKit (other, second);
        render (other, 64);    // first의 소리가 줄어드는 중
        setKit (other, third);
        hit (other, 0);
        CHECK (isNear (render (other, 64).left[0], 0.25f));

        const auto* retiredA = other.popRetiredKit();
        const auto* retiredB = other.popRetiredKit();
        CHECK ((retiredA == &first && retiredB == &second) || (retiredA == &second && retiredB == &first));
        CHECK (other.popRetiredKit() == nullptr);
        CHECK (other.detachKit() == &third);
    }
}

void testQueueOverflow()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (1.0f, 100));
    kit.pads.push_back (makePad ("a", 0));

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);
    render (engine, 64);

    // 오디오가 돌지 않는 동안 지시가 넘치면 버리고 센다. 죽지 않아야 한다.
    for (int i = 0; i < 3000; ++i)
        hit (engine, 0);

    CHECK (engine.getDroppedCommandCount() > 0);
    render (engine, 64);
    CHECK (engine.getActiveVoiceCount() == hvd::Engine::maxVoices);
}

} // namespace coretests
