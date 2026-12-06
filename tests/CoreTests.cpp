// 코어(엔진, 매핑, 키 코드, 큐) 자동 테스트.
//
// 외부 테스트 프레임워크를 쓰지 않는다. 코어만 담은 콘솔 프로그램 hvd_core_tests(scripts/test.ps1)로 돌리고,
// 본 프로그램에도 함께 넣어 `--coretests <보고서>`와 자체 검사로 돌린다.

#include "CoreTests.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <limits>
#include <memory>
#include <string_view>
#include <thread>
#include <vector>

#include "core/DrumParts.h"
#include "core/Engine.h"
#include "core/InputTiming.h"
#include "core/KeyCode.h"
#include "core/Loudness.h"
#include "core/Mapping.h"
#include "core/MetronomeTiming.h"
#include "core/MouseTargets.h"
#include "core/PadKinds.h"
#include "core/PeakLimiter.h"
#include "core/Performer.h"
#include "core/PracticeStats.h"
#include "core/Replay.h"
#include "core/Score.h"
#include "core/ScoreEdit.h"
#include "core/ScoreLayout.h"
#include "core/ScorePerform.h"
#include "core/ScoreQuantize.h"
#include "core/SpeedTrainer.h"
#include "core/SpscQueue.h"
#include "core/StandardPads.h"
#include "core/SyncRing.h"
#include "core/TempoFit.h"
#include "core/TempoMap.h"
#include "core/TrackPlayer.h"
#include "core/TrackWaveform.h"

namespace
{

int numChecks = 0;
int numFailures = 0;
std::string* testLog = nullptr;

/** CHECK 안의 isNear가 마지막으로 어긋난 값. 실패 줄에 실제 값을 함께 적는다. */
struct NearMiss
{
    bool set = false;
    float actual = 0.0f, expected = 0.0f, tolerance = 0.0f;
};

NearMiss lastNearMiss;

void check (bool ok, const char* expression, int line, std::string_view function)
{
    ++numChecks;

    if (! ok)
    {
        ++numFailures;

        if (testLog != nullptr)
        {
            // 람다 안의 검사는 함수 이름이 operator()라 줄 번호만 적는다.
            *testLog += "FAIL ";

            if (function.find ("operator") == std::string_view::npos)
                *testLog += std::string (function) + " ";

            *testLog += "line " + std::to_string (line) + ": " + expression;

            if (lastNearMiss.set)
                *testLog += "  (got " + std::to_string (lastNearMiss.actual) + ", expected " + std::to_string (lastNearMiss.expected)
                          + " +- " + std::to_string (lastNearMiss.tolerance) + ")";

            *testLog += "\n";
        }
    }
}

// 식을 셈하기 전에 지난 isNear 값을 지워, 실패 줄에는 그 식 안에서 어긋난 값만 붙는다.
#define CHECK(expression) (lastNearMiss.set = false, check ((expression), #expression, __LINE__, __func__))

bool isNear (float a, float b, float tolerance = 1.0e-5f)
{
    const auto near = std::fabs (a - b) <= tolerance;

    if (! near)
        lastNearMiss = { true, a, b, tolerance };

    return near;
}

std::shared_ptr<const hvd::Sample> makeConstantSample (float value, std::size_t frames, double sampleRate = 48000.0)
{
    auto sample = std::make_shared<hvd::Sample>();
    sample->left.assign (frames, value);
    sample->sampleRate = sampleRate;
    return sample;
}

/** 샘플 하나짜리 패드를 만든다. */
hvd::Pad makePad (const std::string& id, std::uint32_t sampleIndex)
{
    hvd::Pad pad;
    pad.id = id;
    pad.name = id;

    hvd::Layer layer;
    layer.samples.push_back (sampleIndex);
    pad.layers.push_back (layer);
    return pad;
}

struct Block
{
    std::vector<float> left, right;
};

Block render (hvd::Engine& engine, int numFrames)
{
    Block block;
    block.left.assign (static_cast<std::size_t> (numFrames), 0.0f);
    block.right.assign (static_cast<std::size_t> (numFrames), 0.0f);

    float* channels[] = { block.left.data(), block.right.data() };
    engine.render (channels, 2, numFrames);
    return block;
}

void setKit (hvd::Engine& engine, const hvd::Kit& kit)
{
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::setKit;
    command.kit = &kit;
    engine.postFromControl (command);
}

void hit (hvd::Engine& engine, int pad, float velocity = 1.0f, std::uint32_t delaySamples = 0)
{
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::hit;
    command.pad = static_cast<std::uint16_t> (pad);
    command.velocity = velocity;
    command.delaySamples = delaySamples;
    engine.postFromInput (command);
}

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

//==============================================================================
// M2: 스트로크 동작, 세기 보조, 페달, 템포

constexpr std::uint64_t msNs = 1'000'000;

constexpr hvd::KeyCode keyA = 0x1e, keyS = 0x1f, keyD = 0x20, keyTab = 0x0f, keyBackquote = 0x29, keyF1 = 0x3b;

/** 첫 프레임만 값이 있는 샘플. 타격이 시작된 프레임을 출력에서 바로 찾을 수 있다. */
std::shared_ptr<const hvd::Sample> makeImpulse (float value)
{
    auto sample = std::make_shared<hvd::Sample>();
    sample->left.assign (8, 0.0f);
    sample->left[0] = value;
    return sample;
}

/** 임펄스 패드 세 개(a: 1, b: 0.5, c: 0.25). 울린 크기로 어느 패드인지 알 수 있다. */
hvd::Kit makeImpulseKit()
{
    hvd::Kit kit;
    kit.samples.push_back (makeImpulse (1.0f));
    kit.samples.push_back (makeImpulse (0.5f));
    kit.samples.push_back (makeImpulse (0.25f));
    kit.pads.push_back (makePad ("a", 0));
    kit.pads.push_back (makePad ("b", 1));
    kit.pads.push_back (makePad ("c", 2));
    return kit;
}

struct Onset
{
    int frame;
    float value;
};

std::vector<Onset> findOnsets (const Block& block)
{
    std::vector<Onset> onsets;

    for (std::size_t i = 0; i < block.left.size(); ++i)
        if (block.left[i] > 1.0e-4f)
            onsets.push_back ({ static_cast<int> (i), block.left[i] });

    return onsets;
}

bool onsetIs (const std::vector<Onset>& onsets, std::size_t index, int frame, float value)
{
    return index < onsets.size() && onsets[index].frame == frame && isNear (onsets[index].value, value, 1.0e-3f);
}

hvd::BindingSpec bind (const char* key, const char* pad, float velocity = 1.0f, const char* stroke = "single")
{
    hvd::BindingSpec binding;
    binding.key = key;
    binding.pads = { pad };
    binding.velocity = velocity;
    binding.stroke = stroke;
    binding.jitter = 0.0f;            // 테스트에서는 흔들림을 끈다
    binding.velocityJitter = 0.0f;
    return binding;
}

hvd::BindingSpec bindAction (const char* key, const char* action)
{
    hvd::BindingSpec binding;
    binding.key = key;
    binding.action = action;
    return binding;
}

/** 엔진, 연주 로직, 임펄스 킷을 묶어 둔 것. */
struct Rig
{
    explicit Rig (const hvd::MappingSpec& spec)
    {
        engine.prepare (48000.0);
        setKit (engine, kit);
        render (engine, 16);
        performer.setMapping (hvd::resolveMapping (spec, kit, warnings));
    }

    std::vector<Onset> play (int numFrames)    { return findOnsets (render (engine, numFrames)); }

    hvd::Kit kit = makeImpulseKit();
    hvd::Engine engine;
    hvd::Performer performer { engine };
    std::vector<std::string> warnings;
};

void testParseBeats()
{
    CHECK (isNear (hvd::parseBeats ("1/4"), 1.0f));
    CHECK (isNear (hvd::parseBeats ("1/8"), 0.5f));
    CHECK (isNear (hvd::parseBeats ("1/16"), 0.25f));
    CHECK (isNear (hvd::parseBeats ("1/32"), 0.125f));
    CHECK (isNear (hvd::parseBeats ("1/8t"), 1.0f / 3.0f));
    CHECK (isNear (hvd::parseBeats ("1/8d"), 0.75f));
    CHECK (isNear (hvd::parseBeats ("3/16"), 0.75f));
    CHECK (hvd::parseBeats ("") == 0.0f);
    CHECK (hvd::parseBeats ("16") == 0.0f);
    CHECK (hvd::parseBeats ("1/") == 0.0f);
    CHECK (hvd::parseBeats ("/8") == 0.0f);
    CHECK (hvd::parseBeats ("1/8x") == 0.0f);
    CHECK (hvd::parseBeats ("a/b") == 0.0f);
}

void testStrokeResolve()
{
    const auto kit = makeImpulseKit();

    hvd::MappingSpec spec;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f, "double"));
    spec.bindings.push_back (bind ("KeyS", "a", 1.0f, "repeat"));
    spec.bindings.back().rate = "1/8t";
    spec.bindings.push_back (bind ("KeyD", "a", 1.0f, "pattern"));
    spec.bindings.back().steps = "X.x. | o...";
    spec.bindings.back().division = 2.0f;
    spec.bindings.push_back (bind ("KeyF", "a", 1.0f, "wobble"));     // 없는 타격 방식
    spec.bindings.push_back (bind ("KeyG", "a", 1.0f, "pattern"));    // 스텝이 없는 패턴
    spec.bindings.push_back (bind ("KeyH", "a", 1.0f, "repeat"));
    spec.bindings.back().rate = "fast";                               // 읽을 수 없는 간격

    std::vector<std::string> warnings;
    const auto mapping = hvd::resolveMapping (spec, kit, warnings);

    CHECK (warnings.size() == 3);

    const auto& doubleStroke = mapping->onPress[keyA][0].stroke;
    CHECK (doubleStroke.type == hvd::Stroke::Type::multi && doubleStroke.numExtra == 1);
    CHECK (isNear (doubleStroke.extra[0].delay.value, 85.0f) && isNear (doubleStroke.extra[0].velocityScale, 0.8f));

    const auto& repeatStroke = mapping->onPress[keyS][0].stroke;
    CHECK (repeatStroke.type == hvd::Stroke::Type::repeat);
    CHECK (repeatStroke.interval.kind == hvd::Interval::Kind::beats && isNear (repeatStroke.interval.value, 1.0f / 3.0f));

    const auto& patternStroke = mapping->onPress[keyD][0].stroke;
    CHECK (patternStroke.type == hvd::Stroke::Type::pattern && patternStroke.numSteps == 8);
    CHECK (patternStroke.steps[0] == 255 && patternStroke.steps[1] == 0 && patternStroke.steps[2] == 190 && patternStroke.steps[4] == 115);
    CHECK (isNear (patternStroke.stepBeats, 0.5f));

    CHECK (mapping->onPress[0x21].empty());    // KeyF: 없는 방식이라 버려진다
    CHECK (mapping->onPress[0x22].empty());    // KeyG: 스텝이 없어 버려진다

    // 읽을 수 없는 간격은 경고하고 기본 간격(16분음표)으로 둔다
    CHECK (mapping->onPress[0x23].size() == 1);
    CHECK (isNear (mapping->onPress[0x23][0].stroke.interval.value, 0.25f));
}

void testSingleAndDownUp()
{
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;
    spec.bindings.push_back (bind ("KeyA", "a", 0.5f));
    spec.bindings.push_back (bind ("KeyS", "a", 1.0f, "downUp"));

    Rig rig (spec);
    CHECK (rig.warnings.empty());

    rig.performer.keyDown (keyA, 1000 * msNs);
    auto onsets = rig.play (64);
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 0, 0.5f));

    rig.performer.keyUp (keyA, 1010 * msNs);
    CHECK (rig.play (64).empty());    // 단타는 뗄 때 아무 일도 없다

    rig.performer.keyDown (keyS, 1100 * msNs);
    onsets = rig.play (64);
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 0, 1.0f));

    rig.performer.keyUp (keyS, 1200 * msNs);
    onsets = rig.play (64);
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 0, 0.8f));    // 뗄 때 한 번 더
}

void testDoubleAndFlam()
{
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f, "double"));
    spec.bindings.back().gapMs = 10.0f;    // 48kHz에서 480프레임
    spec.bindings.push_back (bind ("KeyS", "a", 1.0f, "flam"));
    spec.bindings.push_back (bind ("KeyD", "a", 1.0f, "double"));
    spec.bindings.back().gap = "1/16";     // 템포 120에서 6000프레임
    spec.bindings.back().secondVelocity = 0.5f;

    Rig rig (spec);

    rig.performer.keyDown (keyA, 1000 * msNs);
    auto onsets = rig.play (1000);
    CHECK (onsets.size() == 2 && onsetIs (onsets, 0, 0, 1.0f) && onsetIs (onsets, 1, 480, 0.8f));

    rig.performer.keyDown (keyS, 2000 * msNs);
    onsets = rig.play (2000);
    CHECK (onsets.size() == 2 && onsetIs (onsets, 0, 0, 0.35f) && onsetIs (onsets, 1, 1344, 1.0f));    // 꾸밈음 뒤 28ms에 본음

    rig.performer.keyDown (keyD, 3000 * msNs);
    onsets = rig.play (7000);
    CHECK (onsets.size() == 2 && onsetIs (onsets, 0, 0, 1.0f) && onsetIs (onsets, 1, 6000, 0.5f));
}

void testRepeat()
{
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f, "repeat"));
    spec.bindings.back().intervalMs = 10.0f;
    spec.bindings.back().accentEvery = 2;
    spec.bindings.back().softVelocity = 0.5f;

    Rig rig (spec);

    rig.performer.keyDown (keyA, 1000 * msNs);
    auto onsets = rig.play (2000);
    CHECK (onsets.size() == 5);
    CHECK (onsetIs (onsets, 0, 0, 1.0f) && onsetIs (onsets, 1, 480, 0.5f) && onsetIs (onsets, 2, 960, 1.0f));
    CHECK (onsetIs (onsets, 3, 1440, 0.5f) && onsetIs (onsets, 4, 1920, 1.0f));
    CHECK (rig.engine.getActiveRunnerCount() == 1);

    rig.performer.keyUp (keyA, 1050 * msNs);
    CHECK (rig.play (2000).empty());    // 떼면 멈춘다
    CHECK (rig.engine.getActiveRunnerCount() == 0);

    // 악센트 주기를 적지 않으면 첫 타만 원래 세기다
    hvd::MappingSpec plain;
    plain.bindings.push_back (bind ("KeyA", "a", 1.0f, "repeat"));
    plain.bindings.back().intervalMs = 10.0f;

    Rig plainRig (plain);
    plainRig.performer.keyDown (keyA, 1000 * msNs);
    onsets = plainRig.play (1000);
    CHECK (onsets.size() == 3 && onsetIs (onsets, 0, 0, 1.0f) && onsetIs (onsets, 1, 480, 0.8f) && onsetIs (onsets, 2, 960, 0.8f));
}

void testRepeatSwell()
{
    // 반복에 "점점 커지기"를 붙인 것(심벌 스웰): 정한 시간에 걸쳐 작은 세기에서 원래 세기로 올라간 뒤 그 세기로 이어진다
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;
    spec.bindings.push_back (bind ("KeyA", "a", 0.8f, "repeat"));
    spec.bindings.back().intervalMs = 10.0f;      // 480프레임
    spec.bindings.back().softVelocity = 0.8f;     // 모든 타격을 같은 세기로
    spec.bindings.back().swellMs = 40.0f;         // 1920프레임
    spec.bindings.back().swellStart = 0.25f;

    Rig rig (spec);
    CHECK (rig.warnings.empty());

    rig.performer.keyDown (keyA, 1000 * msNs);
    auto onsets = rig.play (3000);

    // 0.25배에서 시작한다. dB로 곧게 올리므로 절반 지점에서는 0.5배(0.25의 제곱근)다. 다 커진 뒤로는 1배로 이어진다.
    CHECK (onsets.size() == 7);
    CHECK (onsetIs (onsets, 0, 0, 0.2f) && onsetIs (onsets, 1, 480, 0.2828f) && onsetIs (onsets, 2, 960, 0.4f));
    CHECK (onsetIs (onsets, 3, 1440, 0.5657f) && onsetIs (onsets, 4, 1920, 0.8f));
    CHECK (onsetIs (onsets, 5, 2400, 0.8f) && onsetIs (onsets, 6, 2880, 0.8f));

    // 떼면 멈추고, 다시 누르면 다시 작은 데서 시작한다
    rig.performer.keyUp (keyA, 1100 * msNs);
    CHECK (rig.play (2000).empty());

    rig.performer.keyDown (keyA, 2000 * msNs);
    onsets = rig.play (100);
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 0, 0.2f));

    // 시작 배율을 적지 않으면 0.4배에서 시작한다
    hvd::MappingSpec plain;
    plain.chordAccentMs = 0.0f;
    plain.bindings.push_back (bind ("KeyA", "a", 1.0f, "repeat"));
    plain.bindings.back().intervalMs = 10.0f;
    plain.bindings.back().softVelocity = 1.0f;
    plain.bindings.back().swellMs = 20.0f;        // 960프레임

    Rig plainRig (plain);
    plainRig.performer.keyDown (keyA, 1000 * msNs);
    onsets = plainRig.play (1500);
    CHECK (onsets.size() == 4);
    CHECK (onsetIs (onsets, 0, 0, 0.4f) && onsetIs (onsets, 1, 480, 0.6325f) && onsetIs (onsets, 2, 960, 1.0f) && onsetIs (onsets, 3, 1440, 1.0f));
}

void testRepeatFollowsTempo()
{
    hvd::MappingSpec spec;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f, "repeat"));
    spec.bindings.back().rate = "1/16";
    spec.bindings.back().softVelocity = 1.0f;

    Rig rig (spec);
    rig.engine.setTempo (120.0f);    // 16분음표 = 6000프레임

    rig.performer.keyDown (keyA, 1000 * msNs);
    auto onsets = rig.play (13000);
    CHECK (onsets.size() == 3 && onsets[1].frame == 6000 && onsets[2].frame == 12000);

    // 템포를 두 배로 올리면 다음 간격부터 절반이 된다
    rig.engine.setTempo (240.0f);
    onsets = rig.play (13000);
    CHECK (onsets.size() == 3 && onsets[0].frame == 5000 && onsets[1].frame == 8000 && onsets[2].frame == 11000);
}

/** 템포에 맞춘 반복은 타격마다 흔들어도 누른 때의 박 격자에서 멀어지지 않는다 (흔들림이 쌓이지 않는다). */
void testRepeatStaysOnGrid()
{
    hvd::MappingSpec spec;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f, "repeat"));
    spec.bindings.back().rate = "1/16";
    spec.bindings.back().softVelocity = 1.0f;
    spec.bindings.back().jitter = 0.05f;    // 한 타에 ±300프레임

    Rig rig (spec);
    rig.engine.setTempo (120.0f);    // 16분음표 = 6000프레임

    rig.performer.keyDown (keyA, 1000 * msNs);
    const auto onsets = rig.play (64 * 6000);

    auto worst = 0;

    for (std::size_t i = 0; i < onsets.size(); ++i)
        worst = std::max (worst, std::abs (onsets[i].frame - static_cast<int> (i) * 6000));

    CHECK (onsets.size() >= 62 && onsets.size() <= 65);
    CHECK (worst <= 301);
}

void testRepeatFollow()
{
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f));
    spec.bindings.push_back (bind ("KeyS", "a", 1.0f, "repeat"));
    spec.bindings.back().rate = "follow";
    spec.bindings.back().softVelocity = 1.0f;

    {
        // 직전에 친 간격(100ms = 4800프레임)을 그대로 이어 간다
        Rig rig (spec);
        rig.performer.keyDown (keyA, 1000 * msNs);
        rig.play (64);
        rig.performer.keyDown (keyS, 1100 * msNs);
        const auto onsets = rig.play (10000);
        CHECK (onsets.size() == 3 && onsets[0].frame == 0 && onsets[1].frame == 4800 && onsets[2].frame == 9600);
    }

    {
        // 직전에 친 적이 없으면 한 번만 친다
        Rig rig (spec);
        rig.performer.keyDown (keyS, 1000 * msNs);
        const auto onsets = rig.play (10000);
        CHECK (onsets.size() == 1 && rig.engine.getActiveRunnerCount() == 0);
    }

    {
        // 간격이 너무 벌어져도 한 번만 친다
        Rig rig (spec);
        rig.performer.keyDown (keyA, 1000 * msNs);
        rig.play (64);
        rig.performer.keyDown (keyS, 3000 * msNs);
        CHECK (rig.play (10000).size() == 1);
    }

    {
        // followDivisor 2: 잰 간격의 절반으로
        auto faster = spec;
        faster.bindings.back().followDivisor = 2.0f;

        Rig rig (faster);
        rig.performer.keyDown (keyA, 1000 * msNs);
        rig.play (64);
        rig.performer.keyDown (keyS, 1100 * msNs);
        const auto onsets = rig.play (5000);
        CHECK (onsets.size() == 3 && onsets[1].frame == 2400 && onsets[2].frame == 4800);
    }
}

void testBuzz()
{
    hvd::MappingSpec spec;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f, "buzz"));
    spec.bindings.back().intervalMs = 50.0f;    // 손 스트로크 간격 2400프레임

    Rig rig (spec);
    rig.performer.keyDown (keyA, 1000 * msNs);
    auto onsets = rig.play (3000);

    // 스트로크 하나가 네 번 튄다: 간격 24ms에서 0.82배씩 줄고, 세기는 0.72배씩 줄어든다.
    // 넷째 튐(2871)은 다음 스트로크(2400)보다 뒤에 와서 서로 겹친다.
    CHECK (onsets.size() == 5);
    CHECK (onsetIs (onsets, 0, 0, 1.0f) && onsetIs (onsets, 1, 1152, 0.72f) && onsetIs (onsets, 2, 2096, 0.5184f));
    CHECK (onsetIs (onsets, 3, 2400, 1.0f) && onsetIs (onsets, 4, 2871, 0.3732f));

    rig.performer.keyUp (keyA, 1100 * msNs);
    rig.play (20000);
    CHECK (rig.play (5000).empty());

    // 점점 커지는 롤: 100ms(4800프레임)에 걸쳐 0.4배에서 1배로
    auto swelling = spec;
    swelling.bindings.back().swellMs = 100.0f;

    Rig swellRig (swelling);
    swellRig.performer.keyDown (keyA, 1000 * msNs);
    onsets = swellRig.play (4900);
    CHECK (onsetIs (onsets, 0, 0, 0.4f));

    auto sawMiddle = false, sawFull = false;

    for (const auto& onset : onsets)
    {
        sawMiddle = sawMiddle || (onset.frame == 2400 && isNear (onset.value, 0.6325f, 1.0e-3f));    // dB로 곧게: 0.4의 제곱근
        sawFull = sawFull || (onset.frame == 4800 && isNear (onset.value, 1.0f, 1.0e-3f));
    }

    CHECK (sawMiddle && sawFull);
}

void testPattern()
{
    hvd::MappingSpec spec;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f, "pattern"));
    spec.bindings.back().steps = "X.x.";    // 16분음표 네 스텝, 템포 120에서 스텝 하나가 6000프레임

    Rig rig (spec);
    rig.engine.setTempo (120.0f);

    rig.performer.keyDown (keyA, 1000 * msNs);
    rig.performer.keyUp (keyA, 1050 * msNs);    // 떼도 계속 돈다
    auto onsets = rig.play (25000);
    CHECK (onsets.size() == 3);
    CHECK (onsetIs (onsets, 0, 0, 1.0f) && onsetIs (onsets, 1, 12000, 190.0f / 255.0f) && onsetIs (onsets, 2, 24000, 1.0f));
    CHECK (rig.engine.getActiveRunnerCount() == 1);

    rig.performer.keyDown (keyA, 2000 * msNs);    // 다시 누르면 꺼진다
    CHECK (rig.play (25000).empty());
    CHECK (rig.engine.getActiveRunnerCount() == 0);

    rig.performer.keyDown (keyA, 3000 * msNs);    // 또 누르면 처음부터 다시
    onsets = rig.play (100);
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 0, 1.0f));
}

void testModifiers()
{
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;
    spec.bindings.push_back (bindAction ("Tab", "accent"));
    spec.bindings.push_back (bindAction ("Backquote", "ghost"));
    spec.bindings.push_back (bind ("KeyA", "a", 0.5f));
    spec.bindings.push_back (bind ("KeyS", "a", 0.5f, "repeat"));
    spec.bindings.back().intervalMs = 10.0f;
    spec.bindings.back().softVelocity = 0.5f;    // 악센트가 아닌 타격도 같은 세기

    Rig rig (spec);

    const auto hitValue = [&rig] (std::uint64_t timeMs)
    {
        rig.performer.keyDown (keyA, timeMs * msNs);
        const auto onsets = rig.play (64);
        return onsets.size() == 1 ? onsets[0].value : -1.0f;
    };

    CHECK (isNear (hitValue (1000), 0.5f));

    rig.performer.keyDown (keyTab, 1100 * msNs);
    CHECK (isNear (hitValue (1200), 0.75f));     // 악센트: 1.5배

    rig.performer.keyDown (keyBackquote, 1300 * msNs);
    CHECK (isNear (hitValue (1400), 0.5f));      // 둘 다 누르면 상쇄

    rig.performer.keyUp (keyTab, 1500 * msNs);
    CHECK (isNear (hitValue (1600), 0.2f));      // 고스트: 0.4배

    rig.performer.keyUp (keyBackquote, 1700 * msNs);
    CHECK (isNear (hitValue (1800), 0.5f));

    // 반복 중에 보조 키를 누르면 그때부터 세기가 바뀐다
    rig.performer.keyDown (keyS, 2000 * msNs);
    auto onsets = rig.play (960);
    CHECK (onsets.size() == 2 && isNear (onsets[1].value, 0.5f));

    rig.performer.keyDown (keyTab, 2020 * msNs);
    onsets = rig.play (960);
    CHECK (onsets.size() == 2 && isNear (onsets[0].value, 0.75f) && isNear (onsets[1].value, 0.75f));

    rig.performer.keyUp (keyTab, 2040 * msNs);
    onsets = rig.play (960);
    CHECK (onsets.size() == 2 && isNear (onsets[0].value, 0.5f));
}

void testPedal()
{
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;
    spec.bindings.push_back (bind ("KeyA", "a"));

    auto pedal = bindAction ("Tab", "pedal");
    pedal.swap = { { "a", "b" } };
    pedal.releasePad = "c";
    spec.bindings.push_back (pedal);

    auto pedalWithSound = bindAction ("Backquote", "pedal");
    pedalWithSound.pads = { "c" };
    spec.bindings.push_back (pedalWithSound);

    Rig rig (spec);
    CHECK (rig.warnings.empty());

    const auto press = [&rig] (hvd::KeyCode key, std::uint64_t timeMs)
    {
        rig.performer.keyDown (key, timeMs * msNs);
        const auto onsets = rig.play (64);
        return onsets.size() == 1 ? onsets[0].value : -1.0f;
    };

    CHECK (isNear (press (keyA, 1000), 1.0f));       // 평소에는 a
    CHECK (press (keyTab, 1100) < 0.0f);             // 이 페달은 누를 때 소리가 없다
    CHECK (isNear (press (keyA, 1200), 0.5f));       // 페달을 누르는 동안에는 b

    rig.performer.keyUp (keyTab, 1300 * msNs);
    auto onsets = rig.play (64);
    CHECK (onsets.size() == 1 && isNear (onsets[0].value, 0.25f));    // 뗄 때 c
    CHECK (isNear (press (keyA, 1400), 1.0f));       // 다시 a

    CHECK (isNear (press (keyBackquote, 1500), 0.25f));    // 누를 때 소리가 나는 페달
}

void testPedalReleasedSwap()
{
    // 하이햇 페달처럼 둔다: 떼고 있으면 a를 b로(반열림), 밟고 있으면 a 그대로(닫힘), 밟을 때 c(칙).
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;
    spec.bindings.push_back (bind ("KeyA", "a"));

    auto foot = bindAction ("Pedal1", "pedal");
    foot.pads = { "c" };
    foot.releasedSwap = { { "a", "b" } };
    spec.bindings.push_back (foot);

    auto open = bindAction ("Tab", "pedal");
    open.swap = { { "a", "c" } };
    spec.bindings.push_back (open);

    // 키보드 키의 페달은 풋스위치와 상관없이 "떼고 있는 동안" 바꿈을 쓴다.
    auto keyboardPedal = bindAction ("KeyD", "pedal");
    keyboardPedal.releasedSwap = { { "b", "c" } };
    spec.bindings.push_back (keyboardPedal);

    Rig rig (spec);
    CHECK (rig.warnings.empty());

    const auto press = [&rig] (hvd::KeyCode key, std::uint64_t timeMs)
    {
        rig.performer.keyDown (key, timeMs * msNs);
        const auto onsets = rig.play (64);
        return onsets.size() == 1 ? onsets[0].value : -1.0f;
    };

    const auto pedal = hvd::pedalKey (0);
    const auto mapping = rig.performer.getMapping();
    CHECK (mapping != nullptr && mapping->keysForPad[2].size() == 1 && mapping->keysForPad[2][0] == pedal);    // 화면에 페달 키를 적는다

    // 풋스위치가 없으면 Pedal1의 "떼고 있는 동안" 바꿈은 쓰지 않는다. 페달 없이 칠 때는 전과 같다.
    CHECK (isNear (press (keyA, 900), 1.0f));
    CHECK (rig.performer.swappedForScreen (0) == 0);
    CHECK (rig.performer.swappedForScreen (1) == 2);
    rig.performer.setFootswitchConnected (true);

    CHECK (rig.performer.swappedForScreen (0) == 1);    // 마우스로 쳐도 떼고 있으면 b
    CHECK (isNear (press (keyA, 1000), 0.5f));          // 떼고 있으면 b
    CHECK (isNear (press (pedal, 1100), 0.25f));        // 밟을 때 c
    CHECK (isNear (press (keyA, 1200), 1.0f));          // 밟고 있는 동안 a
    CHECK (rig.performer.swappedForScreen (0) == 0);
    CHECK (rig.performer.swappedForScreen (2) == 2);    // 바꿈에 없는 패드는 그대로

    rig.performer.keyUp (pedal, 1300 * msNs);
    CHECK (rig.play (64).empty());                      // 뗄 때 칠 패드는 없다
    CHECK (isNear (press (keyA, 1400), 0.5f));
    CHECK (rig.performer.swappedForScreen (0) == 1);

    // 누르는 동안의 바꿈이 떼고 있는 동안의 바꿈보다 먼저다.
    CHECK (press (keyTab, 1500) < 0.0f);
    CHECK (isNear (press (keyA, 1600), 0.25f));
    CHECK (rig.performer.swappedForScreen (0) == 2);
}

void testFootSplash()
{
    // 밟을 때 c(칙). 150ms 안에 떼면 b(스플래시), 늦게 떼면 a(뗄 때 칠 패드).
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;

    auto foot = bindAction ("Pedal1", "pedal");
    foot.pads = { "c" };
    foot.splash = "b";
    foot.releasePad = "a";
    spec.bindings.push_back (foot);

    auto quickOnly = bindAction ("Tab", "pedal");
    quickOnly.splash = "b";
    quickOnly.splashMs = 5000.0f;    // 1초로 줄인다
    spec.bindings.push_back (quickOnly);

    Rig rig (spec);
    CHECK (rig.warnings.empty());

    const auto pedal = hvd::pedalKey (0);
    const auto mapping = rig.performer.getMapping();
    CHECK (mapping != nullptr && mapping->pedals.size() == 2);
    CHECK (mapping != nullptr && mapping->pedals[0].splashPad == 1 && isNear (mapping->pedals[0].splashMs, 150.0f));
    CHECK (mapping != nullptr && isNear (mapping->pedals[1].splashMs, 1000.0f));
    CHECK (mapping != nullptr && std::find (mapping->keysForPad[1].begin(), mapping->keysForPad[1].end(), pedal) != mapping->keysForPad[1].end());

    const auto counts = [&rig]
    {
        return std::array<std::uint32_t, 3> { rig.engine.getHitCount (0), rig.engine.getHitCount (1), rig.engine.getHitCount (2) };
    };

    rig.performer.keyDown (pedal, 1000 * msNs);
    rig.play (64);
    CHECK ((counts() == std::array<std::uint32_t, 3> { 0, 0, 1 }));

    rig.performer.keyUp (pedal, 1080 * msNs);    // 80ms 만에 뗐다
    rig.play (64);
    CHECK ((counts() == std::array<std::uint32_t, 3> { 0, 1, 1 }));

    rig.performer.keyDown (pedal, 2000 * msNs);
    rig.performer.keyUp (pedal, 2400 * msNs);    // 400ms 밟고 있었다
    rig.play (64);
    CHECK ((counts() == std::array<std::uint32_t, 3> { 1, 1, 2 }));

    rig.performer.keyDown (keyTab, 3000 * msNs);
    rig.performer.keyUp (keyTab, 3900 * msNs);
    rig.performer.keyDown (keyTab, 4000 * msNs);
    rig.performer.keyUp (keyTab, 5200 * msNs);   // 뗄 때 칠 패드가 없으면 늦게 뗐을 때는 아무것도 치지 않는다
    rig.play (64);
    CHECK ((counts() == std::array<std::uint32_t, 3> { 1, 2, 2 }));
}

void testMouseHit()
{
    // 입력 스레드가 받은 마우스 클릭: 키처럼 페달을 따르거나(보통 자리), 따르지 않는다(하이햇 닫힘 고정).
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;

    auto foot = bindAction ("Pedal1", "pedal");
    foot.releasedSwap = { { "a", "b" } };
    spec.bindings.push_back (foot);

    Rig rig (spec);
    rig.performer.setFootswitchConnected (true);

    const auto click = [&rig] (std::uint16_t pad, bool followPedals)
    {
        rig.performer.mouseHit (pad, 0.9f, followPedals);
        const auto onsets = rig.play (64);
        return onsets.size() == 1 ? onsets[0].value : -1.0f;
    };

    hvd::HitEvent event;

    while (rig.engine.popHitEvent (event)) {}

    CHECK (isNear (click (0, true), 0.45f));     // 페달을 떼고 있으면 b
    CHECK (rig.engine.popHitEvent (event) && event.origin.source == hvd::HitSource::mouse && event.pad == 1);
    CHECK (isNear (click (0, false), 0.9f));     // 고정 자리는 a 그대로

    rig.performer.keyDown (hvd::pedalKey (0), 1000 * msNs);
    rig.play (64);
    CHECK (isNear (click (0, true), 0.9f));      // 밟고 있으면 a
    CHECK (isNear (click (2, true), 0.225f));    // 바꿈에 없는 패드는 그대로

    const std::uint16_t chokes[] = { 0, 2 };
    rig.performer.choke (chokes);
    rig.play (64);
    CHECK (rig.engine.getChokeCount (0) == 1 && rig.engine.getChokeCount (1) == 0 && rig.engine.getChokeCount (2) == 1);
}

void testMouseTargets()
{
    hvd::MouseTargets targets;
    targets.left = 0.0f;
    targets.top = 0.0f;
    targets.right = 200.0f;
    targets.bottom = 100.0f;

    hvd::MouseTarget bell;    // 라이드 위에 얹힌 작은 자리가 먼저다
    bell.shape = hvd::MouseTarget::Shape::ellipse;
    bell.left = 90.0f;
    bell.top = 40.0f;
    bell.right = 110.0f;
    bell.bottom = 60.0f;
    bell.pad = 2;

    auto ride = bell;
    ride.left = 40.0f;
    ride.top = 10.0f;
    ride.right = 160.0f;
    ride.bottom = 90.0f;
    ride.pad = 1;

    hvd::MouseTarget tile;    // 그림 밖으로 삐져나간 자리
    tile.left = 150.0f;
    tile.top = 50.0f;
    tile.right = 260.0f;
    tile.bottom = 120.0f;
    tile.pad = 3;

    targets.targets = { bell, ride, tile };

    const auto padAt = [&targets] (float x, float y)
    {
        const auto* target = targets.find (x, y);
        return target != nullptr ? static_cast<int> (target->pad) : -1;
    };

    CHECK (padAt (100.0f, 50.0f) == 2);
    CHECK (padAt (60.0f, 50.0f) == 1);
    CHECK (padAt (45.0f, 15.0f) == -1);      // 타원의 테두리 사각형 구석은 밖이다
    CHECK (padAt (155.0f, 55.0f) == 1);      // 타원 안이 먼저 나온다
    CHECK (padAt (190.0f, 95.0f) == 3);      // 사각형
    CHECK (padAt (230.0f, 95.0f) == -1);     // 그림 밖은 다른 부품의 자리다
    CHECK (padAt (190.0f, 100.0f) == -1);

    auto copy = targets;
    CHECK (copy == targets);
    copy.targets[1].chokes.push_back (2);
    CHECK (! (copy == targets));

    // 입력 스레드의 기록과 화면 스레드가 받은 클릭 맞춰 보기 (ms)
    CHECK (hvd::isSameClick (1000.0, 1003.0, 1003.0));      // 보통: 기록이 조금 앞선다
    CHECK (hvd::isSameClick (1000.0, 1300.0, 1290.0));      // 화면이 조금 바빴다
    CHECK (hvd::isSameClick (1000.0, 2500.0, 990.0));       // 화면이 1.5초 바빴다: 누른 때로 맞춘다
    CHECK (hvd::isSameClick (1000.0, 2500.0, 1015.0));      // 누른 때는 16ms 단위라 조금 어긋난다
    CHECK (! hvd::isSameClick (1000.0, 2500.0, 1100.0));    // 바쁜 동안 따로 누른 클릭
    CHECK (! hvd::isSameClick (1200.0, 1003.0, 1003.0));    // 받은 뒤에 친 다른 클릭
    CHECK (! hvd::isSameClick (400.0, 1003.0, 1003.0));     // 오래전 기록
}

void testClickMatcher()
{
    // 화면 스레드로 온 클릭과 입력 스레드의 기록 짝짓기 (ms)
    hvd::ClickMatcher matcher;
    std::vector<hvd::UiClick> played;
    const auto play = [&played] (const hvd::UiClick& click) { played.push_back (click); };

    // 둘 다 받은 클릭. 화면 쪽은 3ms 늦게 받는다.
    const auto clickBoth = [&] (int spot, double timeMs)
    {
        matcher.addRaw ({ spot, false, timeMs });
        matcher.addUi ({ 0, spot, false, timeMs + 3.0, timeMs });
        return matcher.reconcile (timeMs + 3.0, play);
    };

    // 화면 쪽이 받지 못한 기록 하나(자리 가장자리, 오른쪽 단추를 누른 채 누른 왼쪽) 뒤에 자리를 바꿔 가며 친다.
    // 그 기록과 짝지으면 한 칸씩 밀려 모두 어긋나 보인다.
    matcher.addRaw ({ 5, false, 1000.0 });
    auto gaveUp = false;

    const std::pair<int, double> clicks[] = { { 1, 1200.0 }, { 2, 1400.0 }, { 3, 1600.0 }, { 1, 1800.0 } };

    for (const auto& [spot, time] : clicks)
        gaveUp = clickBoth (spot, time) || gaveUp;

    CHECK (! gaveUp);
    CHECK (played.empty());
    CHECK (matcher.getNumRaws() == 0 && matcher.getNumWaiting() == 0);    // 짝 없는 기록은 버렸다

    // 입력 스레드가 놓친 클릭: 40ms를 기다린 뒤 대신 친다.
    matcher.addUi ({ 1, 4, false, 2000.0, 2000.0 });
    CHECK (! matcher.reconcile (2020.0, play) && played.empty());
    CHECK (! matcher.reconcile (2041.0, play) && played.size() == 1 && played[0].view == 1 && played[0].spot == 4);
    played.clear();

    // 화면 스레드가 1.5초 바빴다: 둘 다 늦게 받았지만 누른 때로 제 기록을 찾는다.
    matcher.addRaw ({ 1, false, 3000.0 });
    matcher.addRaw ({ 2, false, 3200.0 });
    matcher.addUi ({ 0, 1, false, 4500.0, 2995.0 });
    matcher.addUi ({ 0, 2, false, 4501.0, 3205.0 });
    CHECK (! matcher.reconcile (4501.0, play) && played.empty() && matcher.getNumRaws() == 0);

    // 정말로 다른 자리를 친 일이 세 번 이어지면 맡기기를 그만둔다.
    const auto mismatch = [&] (double timeMs)
    {
        matcher.addRaw ({ 7, false, timeMs });
        matcher.addUi ({ 0, 8, false, timeMs + 3.0, timeMs });
        return matcher.reconcile (timeMs + 3.0, play);
    };

    CHECK (! mismatch (5000.0));
    CHECK (! mismatch (5300.0));
    CHECK (mismatch (5600.0));

    // 그만둘 때 입력 스레드가 이미 친 클릭은 다시 치지 않는다. 그 메시지가 늦게 와도 마찬가지다.
    matcher.addRaw ({ 2, false, 5900.0 });
    matcher.addRaw ({ 3, false, 6100.0 });
    matcher.addUi ({ 0, 2, false, 5903.0, 5900.0 });
    matcher.addUi ({ 0, 9, false, 5950.0, 5950.0 });    // 입력 스레드에는 기록이 없다
    const auto unplayed = matcher.flush();
    CHECK (unplayed.size() == 1 && unplayed[0].spot == 9);
    CHECK (! matcher.takePlayed ({ 0, 4, false, 6300.0, 6300.0 }));   // 0.2초 뒤 새로 누른 클릭은 6100의 기록과 짝짓지 않는다
    CHECK (matcher.takePlayed ({ 0, 3, false, 6400.0, 6100.0 }));     // 늦게 온 메시지
    CHECK (! matcher.takePlayed ({ 0, 3, false, 6500.0, 6500.0 }));   // 새로 누른 클릭

    // 오래된 기록은 버린다.
    matcher.addRaw ({ 1, false, 7000.0 });
    matcher.reconcile (7000.0 + hvd::ClickMatcher::keepMs + 1.0, play);
    CHECK (matcher.getNumRaws() == 0);
}

void testChordAccent()
{
    hvd::MappingSpec spec;
    spec.chordAccentMs = 30.0f;
    spec.bindings.push_back (bind ("KeyA", "a", 0.3f));
    spec.bindings.push_back (bind ("KeyS", "a", 0.3f));

    Rig rig (spec);

    const auto press = [&rig] (hvd::KeyCode key, std::uint64_t timeMs)
    {
        rig.performer.keyDown (key, timeMs * msNs);
        const auto onsets = rig.play (64);
        return onsets.size() == 1 ? onsets[0].value : -1.0f;
    };

    CHECK (isNear (press (keyA, 1000), 0.3f));
    CHECK (isNear (press (keyS, 1010), 1.0f));    // 10ms 뒤 다른 키: 악센트
    CHECK (isNear (press (keyA, 1200), 0.3f));    // 간격이 벌어지면 평소대로
    CHECK (isNear (press (keyA, 1210), 0.3f));    // 같은 키를 다시 누른 것은 악센트가 아니다
}

void testTapTempo()
{
    hvd::MappingSpec spec;
    spec.bindings.push_back (bindAction ("F1", "tapTempo"));
    spec.bindings.push_back (bindAction ("F2", "metronome"));

    Rig rig (spec);
    rig.engine.setTempo (90.0f);

    rig.performer.keyDown (keyF1, 1000 * msNs);
    CHECK (isNear (rig.engine.getTempo(), 90.0f));    // 한 번으로는 바뀌지 않는다

    rig.performer.keyDown (keyF1, 1500 * msNs);
    rig.performer.keyDown (keyF1, 2000 * msNs);
    CHECK (isNear (rig.engine.getTempo(), 120.0f, 0.01f));

    rig.performer.keyDown (keyF1, 9000 * msNs);       // 오랜만에 누르면 새로 센다
    CHECK (isNear (rig.engine.getTempo(), 120.0f, 0.01f));

    rig.performer.keyDown (keyF1, 9400 * msNs);
    CHECK (isNear (rig.engine.getTempo(), 150.0f, 0.01f));

    CHECK (! rig.engine.isMetronomeOn());
    rig.performer.keyDown (0x3c, 9500 * msNs);        // F2
    CHECK (rig.engine.isMetronomeOn());
    rig.performer.keyDown (0x3c, 9600 * msNs);
    CHECK (! rig.engine.isMetronomeOn());
}

void testMetronome()
{
    hvd::Engine engine;
    engine.prepare (48000.0);
    engine.setTempo (120.0f);    // 한 박이 24000프레임
    engine.setBeatsPerBar (4);

    CHECK (findOnsets (render (engine, 1000)).empty());

    engine.setMetronomeOn (true);
    const auto block = render (engine, 48000);

    CHECK (engine.getBeatCount() == 2);
    CHECK (std::fabs (block.left[5]) > 0.001f);        // 첫 박의 클릭
    CHECK (block.left[12000] == 0.0f);                 // 클릭 사이는 조용하다
    CHECK (std::fabs (block.left[24005]) > 0.001f);    // 둘째 박의 클릭
    CHECK (std::fabs (block.left[5]) > std::fabs (block.left[24005]));    // 첫 박이 더 크다

    engine.setMetronomeOn (false);
    render (engine, 4000);
    CHECK (findOnsets (render (engine, 48000)).empty());
    CHECK (engine.getBeatCount() == 2);
}

void testMetronomeFollowing()
{
    // 밖에서 넘겨 준 박을 따르는 메트로놈 (곡의 박에 맞춘 메트로놈)
    hvd::Engine engine;
    engine.prepare (48000.0);
    engine.setTempo (120.0f);    // 한 박이 24000프레임
    engine.setBeatsPerBar (4);
    engine.setMetronomeOn (true);
    engine.setMetronomeFollowing (true);

    // 따르는 동안에는 스스로 세지 않는다.
    CHECK (findOnsets (render (engine, 4800)).empty());
    CHECK (engine.getBeatCount() == 0);

    const auto clickAt = [&engine] (std::uint64_t time, bool accent)
    {
        hvd::EngineCommand command;
        command.type = hvd::EngineCommand::Type::clickAt;
        command.time = time;
        command.pad = accent ? 1 : 0;
        return engine.postFromControl (command);
    };

    // 넘겨 준 박은 그 시각에 울린다: 10000(마디의 첫 박, 센 소리)과 30000.
    CHECK (clickAt (10000, true) && clickAt (30000, false));
    const auto block = render (engine, 40000);    // 시계 4800 ~ 44800
    CHECK (engine.getBeatCount() == 2 && engine.getLastBeatTime() == 30000);
    CHECK (block.left[10000 - 4800 - 10] == 0.0f);
    CHECK (std::fabs (block.left[10000 - 4800 + 5]) > 0.001f);
    CHECK (std::fabs (block.left[30000 - 4800 + 5]) > 0.001f);
    CHECK (std::fabs (block.left[10000 - 4800 + 5]) > std::fabs (block.left[30000 - 4800 + 5]));    // 첫 박이 더 크다

    // 지운 박은 울리지 않는다 (곡을 옮기거나 멈췄다).
    CHECK (clickAt (50000, false));
    hvd::EngineCommand cancel;
    cancel.type = hvd::EngineCommand::Type::cancelAutoplay;
    CHECK (engine.postFromControl (cancel));
    CHECK (findOnsets (render (engine, 10000)).empty());    // 44800 ~ 54800
    CHECK (engine.getBeatCount() == 2);

    // 따르기를 끄면 마지막 박(30000)에 이어서 제 템포로 센다: 다음 박은 78000이다 (30000 + 두 박).
    engine.setMetronomeFollowing (false);
    render (engine, 30000);    // 54800 ~ 84800
    CHECK (engine.getBeatCount() == 3 && engine.getLastBeatTime() == 78000);

    // 메트로놈이 꺼져 있으면 넘겨 준 박도 울리지 않고 쌓이지도 않는다.
    engine.setMetronomeOn (false);
    engine.setMetronomeFollowing (true);
    render (engine, 4000);    // 클릭의 꼬리가 끝난다
    CHECK (clickAt (90000, false));
    CHECK (findOnsets (render (engine, 10000)).empty());    // 88800 ~ 98800
    engine.setMetronomeOn (true);
    CHECK (findOnsets (render (engine, 10000)).empty());
    CHECK (engine.getBeatCount() == 3);

    // 카운트인의 박(pad의 2 비트)은 메트로놈이 꺼져 있어도 울린다. 시계는 지금 108800이다.
    engine.setMetronomeOn (false);
    engine.setMetronomeFollowing (false);
    render (engine, 1200);    // 110000까지
    hvd::EngineCommand countIn;
    countIn.type = hvd::EngineCommand::Type::clickAt;
    countIn.time = 115000;
    countIn.pad = 2 | 1;
    CHECK (engine.postFromControl (countIn));
    const auto counted = render (engine, 10000);    // 110000 ~ 120000
    CHECK (engine.getBeatCount() == 4 && engine.getLastBeatTime() == 115000);
    CHECK (counted.left[5000 - 10] == 0.0f && std::fabs (counted.left[5000 + 5]) > 0.001f);
    CHECK (findOnsets (render (engine, 30000)).empty());    // 꺼져 있으니 이어서 세지는 않는다
}

void testHumanize()
{
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (1.0f, 16));
    kit.pads.push_back (makePad ("a", 0));
    kit.humanizeVolume = 0.2f;
    kit.humanizePitchCents = 10.0f;

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);

    auto lowest = 10.0f, highest = 0.0f;

    for (int i = 0; i < 40; ++i)
    {
        hit (engine, 0);
        const auto value = render (engine, 32).left[1];
        lowest = std::min (lowest, value);
        highest = std::max (highest, value);
    }

    CHECK (lowest >= 0.79f && highest <= 1.21f);    // 범위 안에서
    CHECK (highest - lowest > 0.05f);               // 매번 조금씩 다르다
}

void testMappingChangeStopsRunners()
{
    hvd::MappingSpec spec;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f, "pattern"));
    spec.bindings.back().steps = "X";

    Rig rig (spec);
    rig.performer.keyDown (keyA, 1000 * msNs);
    rig.play (64);
    CHECK (rig.engine.getActiveRunnerCount() == 1);

    // 키 배열을 바꾼 뒤 첫 키 입력에서 켜 둔 패턴이 정리된다
    std::vector<std::string> warnings;
    rig.performer.setMapping (hvd::resolveMapping (spec, rig.kit, warnings));
    rig.performer.keyUp (keyD, 2000 * msNs);
    rig.play (64);
    CHECK (rig.engine.getActiveRunnerCount() == 0);

    // 키 배열이 없으면 아무 일도 하지 않는다
    rig.performer.setMapping (nullptr);
    rig.performer.keyDown (keyA, 3000 * msNs);
    CHECK (rig.play (64).empty());
}

/** 키 배열이 바뀌어도(키 화면에서 고쳐 저장, 킷 다시 읽기) 밟고 있는 페달과 누르고 있는 보조 키는 그대로 이어진다. */
void testMappingChangeKeepsHeldKeys()
{
    hvd::MappingSpec spec;
    spec.chordAccentMs = 0.0f;
    spec.bindings.push_back (bind ("KeyA", "a", 0.5f));
    spec.bindings.push_back (bind ("KeyS", "a", 0.5f, "repeat"));
    spec.bindings.back().intervalMs = 10.0f;
    spec.bindings.back().softVelocity = 0.5f;
    spec.bindings.push_back (bindAction ("Tab", "accent"));
    spec.bindings.push_back (bindAction ("Backquote", "accent"));

    // 하이햇 페달처럼: 떼고 있으면 a를 b로, 뗄 때 c. 빨리 떼면 c 대신 b
    auto foot = bindAction ("Pedal1", "pedal");
    foot.releasedSwap = { { "a", "b" } };
    foot.releasePad = "c";
    foot.splash = "b";
    spec.bindings.push_back (foot);

    Rig rig (spec);
    CHECK (rig.warnings.empty());
    rig.performer.setFootswitchConnected (true);

    const auto reload = [&rig, &spec]
    {
        std::vector<std::string> warnings;
        rig.performer.setMapping (hvd::resolveMapping (spec, rig.kit, warnings));
    };

    const auto press = [&rig] (hvd::KeyCode key, std::uint64_t timeMs)
    {
        rig.performer.keyDown (key, timeMs * msNs);
        rig.performer.keyUp (key, (timeMs + 20) * msNs);
        const auto onsets = rig.play (64);
        return onsets.size() == 1 ? onsets[0].value : -1.0f;
    };

    const auto pedal1 = hvd::pedalKey (0);
    CHECK (isNear (press (keyA, 1000), 0.25f));    // 페달을 떼고 있으면 b

    rig.performer.keyDown (pedal1, 1100 * msNs);
    CHECK (isNear (press (keyA, 1200), 0.5f));     // 밟고 있으면 a

    reload();
    CHECK (isNear (press (keyA, 1300), 0.5f));     // 키 배열이 바뀌어도 발은 그대로다

    rig.performer.keyDown (keyTab, 1400 * msNs);
    reload();
    CHECK (isNear (press (keyA, 1500), 0.75f));    // 누르고 있는 악센트도 그대로

    // 이어 치기에도 악센트가 이어진다
    rig.performer.keyDown (keyS, 1600 * msNs);
    auto onsets = rig.play (960);
    CHECK (onsets.size() == 2 && isNear (onsets[0].value, 0.75f) && isNear (onsets[1].value, 0.75f));
    rig.performer.keyUp (keyS, 1620 * msNs);
    rig.play (64);

    // 악센트 키 둘을 누른 채 바뀐 뒤 하나만 떼도 악센트는 남는다
    rig.performer.keyDown (keyBackquote, 1700 * msNs);
    reload();
    rig.performer.keyUp (keyTab, 1800 * msNs);
    CHECK (isNear (press (keyA, 1900), 0.75f));
    rig.performer.keyUp (keyBackquote, 2000 * msNs);
    CHECK (isNear (press (keyA, 2100), 0.5f));

    // 밟은 채 바뀐 페달을 떼면 뗄 때의 소리가 난다. 언제 밟았는지 모르므로 빨리 뗀 것(스플래시)으로 치지 않는다
    rig.performer.keyUp (pedal1, 2200 * msNs);
    onsets = rig.play (64);
    CHECK (onsets.size() == 1 && isNear (onsets[0].value, 0.25f));
    CHECK (isNear (press (keyA, 2300), 0.25f));    // 다시 뗀 상태

    rig.performer.keyDown (pedal1, 3000 * msNs);
    reload();
    rig.performer.keyUp (pedal1, 3050 * msNs);
    onsets = rig.play (64);
    CHECK (onsets.size() == 1 && isNear (onsets[0].value, 0.25f));
}

/** 소리 끄기(연주 화면의 [소리 끄기], 연주 다시 재생)나 장치를 다시 열어 엔진이 패턴을 멈췄으면, 다음 누름은 패턴을 다시 켠다. */
void testPatternAfterEngineStop()
{
    hvd::MappingSpec spec;
    spec.bindings.push_back (bind ("KeyA", "a", 1.0f, "pattern"));
    spec.bindings.back().steps = "X";

    Rig rig (spec);
    rig.engine.setTempo (120.0f);

    const auto toggle = [&rig] (std::uint64_t timeMs)
    {
        rig.performer.keyDown (keyA, timeMs * msNs);
        rig.performer.keyUp (keyA, (timeMs + 20) * msNs);
        return rig.play (64);
    };

    CHECK (toggle (1000).size() == 1 && rig.engine.getActiveRunnerCount() == 1);

    hvd::EngineCommand off;
    off.type = hvd::EngineCommand::Type::allSoundOff;
    rig.engine.postFromControl (off);
    rig.play (64);
    CHECK (rig.engine.getActiveRunnerCount() == 0);

    auto onsets = toggle (2000);
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 0, 1.0f) && rig.engine.getActiveRunnerCount() == 1);

    rig.engine.prepare (48000.0);
    onsets = toggle (3000);
    CHECK (onsets.size() == 1 && rig.engine.getActiveRunnerCount() == 1);

    // 켜져 있는 패턴은 평소대로 다시 누르면 꺼진다
    CHECK (toggle (4000).empty() && rig.engine.getActiveRunnerCount() == 0);
}

void testRunnerLimit()
{
    auto kit = makeImpulseKit();

    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);
    render (engine, 16);

    for (std::uint32_t id = 0; id < 40; ++id)
    {
        hvd::EngineCommand command;
        command.type = hvd::EngineCommand::Type::runnerStart;
        command.runnerId = id;
        command.pad = 0;
        command.runner.intervalSamples = 100000.0;
        engine.postFromInput (command);
    }

    render (engine, 64);
    CHECK (engine.getActiveRunnerCount() == hvd::Engine::maxRunners);
    CHECK (engine.getDroppedCommandCount() == 8);

    // 간격이 0이어도 오디오 스레드가 묶이지 않는다
    hvd::EngineCommand stopAll;
    stopAll.type = hvd::EngineCommand::Type::allRunnersStop;
    engine.postFromInput (stopAll);

    hvd::EngineCommand broken;
    broken.type = hvd::EngineCommand::Type::runnerStart;
    broken.runnerId = 99;
    broken.runner.intervalSamples = 0.0;
    engine.postFromInput (broken);

    render (engine, 4096);
    CHECK (engine.getActiveRunnerCount() == 1);
}

//==============================================================================
// M3 ~ M5: 패드 설정, 타격 기록, 이펙트, 반주 재생, 리플레이

void setPadParams (hvd::Engine& engine, int pad, const hvd::PadParams& params)
{
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::setPadParams;
    command.pad = static_cast<std::uint16_t> (pad);
    command.padParams = params;
    engine.postFromControl (command);
}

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

//==============================================================================
hvd::TrackData makeSineTrack (double frequency, double seconds, double sampleRate)
{
    hvd::TrackData track;
    track.sampleRate = sampleRate;

    const auto frames = static_cast<std::size_t> (seconds * sampleRate);
    track.samples.resize (frames * 2);

    for (std::size_t i = 0; i < frames; ++i)
    {
        const auto value = 16000.0 * std::sin (6.283185307179586 * frequency * static_cast<double> (i) / sampleRate);
        track.samples[i * 2] = static_cast<std::int16_t> (value);
        track.samples[i * 2 + 1] = static_cast<std::int16_t> (value * 0.5);
    }

    return track;
}

Block renderTrack (hvd::TrackPlayer& player, int numFrames, int blockSize = 256)
{
    Block block;
    block.left.assign (static_cast<std::size_t> (numFrames), 0.0f);
    block.right.assign (static_cast<std::size_t> (numFrames), 0.0f);

    for (int done = 0; done < numFrames; done += blockSize)
        player.render (block.left.data() + done, block.right.data() + done, std::min (blockSize, numFrames - done));

    return block;
}

int countRisingCrossings (const std::vector<float>& signal, std::size_t begin, std::size_t end)
{
    auto count = 0;

    for (auto i = begin + 1; i < end; ++i)
        if (signal[i - 1] < 0.0f && signal[i] >= 0.0f)
            ++count;

    return count;
}

float peakBetween (const std::vector<float>& signal, std::size_t begin, std::size_t end)
{
    auto peak = 0.0f;

    for (auto i = begin; i < end; ++i)
        peak = std::max (peak, std::fabs (signal[i]));

    return peak;
}

void testTrackPlayback()
{
    const auto track = makeSineTrack (440.0, 1.0, 48000.0);

    hvd::TrackPlayer player;
    player.prepare (48000.0);
    player.setGain (1.0f);

    // 곡이 없으면 조용하다
    player.setPlaying (true);
    CHECK (peakBetween (renderTrack (player, 512).left, 0, 512) == 0.0f);

    player.setPlaying (false);
    CHECK (player.setTrack (&track));
    CHECK (peakBetween (renderTrack (player, 512).left, 0, 512) == 0.0f);    // 멈춰 있으면 조용하다
    CHECK (isNear (static_cast<float> (player.getLength()), 1.0f, 1.0e-3f));

    player.setPlaying (true);
    const auto block = renderTrack (player, 57600);

    // 원래 속도에서는 원본과 똑같은 소리가 난다 (처음 잠깐 커지는 구간 뒤)
    auto same = true;

    for (std::size_t i = 2000; i < 46000; i += 37)
    {
        const auto expected = static_cast<float> (track.samples[i * 2]) / 32768.0f;
        same = same && isNear (block.left[i], expected, 1.0e-4f)
                    && isNear (block.right[i], static_cast<float> (track.samples[i * 2 + 1]) / 32768.0f, 1.0e-4f);
    }

    CHECK (same);

    // 끝까지 재생하면 멈추고 처음으로 돌아간다
    CHECK (! player.isPlaying());
    CHECK (player.getPosition() == 0.0);
    CHECK (peakBetween (block.left, 50000, 57600) == 0.0f);

    // 곡을 바꾸면 이전 곡을 돌려준다
    const auto other = makeSineTrack (220.0, 0.5, 48000.0);
    CHECK (player.popRetiredTrack() == nullptr);
    player.setTrack (&other);
    renderTrack (player, 256);
    CHECK (player.popRetiredTrack() == &track);
    CHECK (isNear (static_cast<float> (player.getLength()), 0.5f, 1.0e-3f));

    // 재생하던 곡을 닫으면 "진행 중" 표시도 꺼진다 (켜진 채로 남으면 곡이 없는데도 재생 중으로 보인다)
    player.setPlaying (true);
    renderTrack (player, 256);
    CHECK (player.wasRenderActive());

    // 들리던 곡은 10ms에 걸쳐 줄인 뒤에 닫는다
    player.setPlaying (false);
    player.setTrack (nullptr);
    renderTrack (player, 1024);
    CHECK (player.popRetiredTrack() == &other);
    CHECK (player.getLength() == 0.0);
    CHECK (! player.wasRenderActive());
}

void testTrackSpeed()
{
    const auto track = makeSineTrack (440.0, 3.0, 48000.0);

    // 절반 속도: 진행은 절반, 음높이는 그대로
    {
        hvd::TrackPlayer player;
        player.prepare (48000.0);
        player.setGain (1.0f);
        player.setTrack (&track);
        player.setSpeed (0.5f);
        player.setPlaying (true);

        const auto block = renderTrack (player, 48000);
        CHECK (std::fabs (player.getPosition() - 0.5) < 0.06);

        const auto crossings = countRisingCrossings (block.left, 4800, 43200);    // 0.8초 → 352번
        CHECK (crossings >= 342 && crossings <= 362);

        const auto peak = peakBetween (block.left, 4800, 43200);
        CHECK (peak > 0.35f && peak < 0.62f);
    }

    // 1.5배 속도
    {
        hvd::TrackPlayer player;
        player.prepare (48000.0);
        player.setGain (1.0f);
        player.setTrack (&track);
        player.setSpeed (1.5f);
        player.setPlaying (true);

        const auto block = renderTrack (player, 24000);
        CHECK (std::fabs (player.getPosition() - 0.75) < 0.06);

        const auto crossings = countRisingCrossings (block.left, 2400, 21600);    // 0.4초 → 176번
        CHECK (crossings >= 169 && crossings <= 183);
    }

    // 속도는 0.5 ~ 1.5로 잘린다
    hvd::TrackPlayer limits;
    limits.setSpeed (9.0f);
    CHECK (isNear (limits.getSpeed(), 1.5f));
    limits.setSpeed (0.0f);
    CHECK (isNear (limits.getSpeed(), 0.5f));
}

void testTrackLoopAndSeek()
{
    const auto track = makeSineTrack (330.0, 4.0, 48000.0);

    hvd::TrackPlayer player;
    player.prepare (48000.0);
    player.setGain (1.0f);
    player.setTrack (&track);
    player.setLoop (1.0, 2.0, true);
    player.seek (1.5);
    player.setPlaying (true);

    // 3초 동안 재생해도 1 ~ 2초 구간 안에 머문다
    auto inside = true;
    auto wrapped = false;
    auto previous = 1.5;

    for (int i = 0; i < 30; ++i)
    {
        renderTrack (player, 4800);
        const auto now = player.getPosition();
        inside = inside && now > 0.95 && now < 2.06;
        wrapped = wrapped || now < previous;
        previous = now;
    }

    CHECK (inside);
    CHECK (wrapped);
    CHECK (player.isPlaying());

    // 반복을 끄고 다른 곳으로 옮긴다
    player.setLoop (0.0, 0.0, false);
    player.seek (3.0);
    renderTrack (player, 4800);
    CHECK (std::fabs (player.getPosition() - 3.1) < 0.06);

    // 멈추면 소리가 사라지고 위치가 그대로다
    player.setPlaying (false);
    renderTrack (player, 2000);
    const auto paused = player.getPosition();
    CHECK (peakBetween (renderTrack (player, 1000).left, 0, 1000) == 0.0f);
    CHECK (player.getPosition() == paused);
}

void testTrackLoopReturn()
{
    // 연주 로그는 화면 스레드에서 곡 위치를 살펴 예상보다 0.03초 넘게 벗어나면 이동으로 적고, 구간 반복이 돌아간 것인지
    // 표시한다 (연습 기록은 사람이 되감은 것만 새 연주로 나눈다). 실제 재생기의 위치로 그 판단을 본다.
    const auto track = makeSineTrack (330.0, 4.0, 48000.0);

    for (const auto speed : { 0.5f, 1.0f, 1.5f })
    {
        for (const auto pollFrames : { 800, 48000 * 3 })    // 1/60초마다, 화면이 3초 멈췄다가
        {
            hvd::TrackPlayer player;
            player.prepare (48000.0);
            player.setGain (1.0f);
            player.setTrack (&track);
            player.setSpeed (speed);
            player.setLoop (1.0, 2.0, true);
            player.seek (0.5);
            player.setPlaying (true);
            renderTrack (player, 256);

            auto last = player.getRenderStartPosition();
            auto jumps = 0, returns = 0;
            auto seeked = false, seekPending = false;

            for (int done = 0; done < 48000 * 12; done += pollFrames)
            {
                renderTrack (player, pollFrames);
                const auto now = player.getRenderStartPosition();
                const auto expected = last + static_cast<double> (pollFrames) / 48000.0 * static_cast<double> (speed);
                last = now;

                // 크게 뒤로 뛴 것만 본다. 조각을 이어 붙이며 생기는 몇십 ms의 흔들림은 되감기로 치지 않을 만큼 작다.
                if (expected - now < 0.3)
                    continue;

                const auto looped = hvd::TrackPlayer::isLoopReturn (expected, now, 1.0, 2.0);

                if (seekPending)
                {
                    CHECK (! looped);    // 사람이 구간 안에서 되감은 것
                    seekPending = false;
                    continue;
                }

                ++jumps;
                returns += looped ? 1 : 0;

                // 반복이 한 번 돈 뒤 구간 가운데쯤에서 구간 시작 가까이로 되감는다.
                if (! seeked && pollFrames == 800)
                {
                    for (int i = 0; i < 200 && (player.getRenderStartPosition() < 1.4 || player.getRenderStartPosition() > 1.7); ++i)
                        renderTrack (player, pollFrames);

                    last = player.getRenderStartPosition();
                    player.seek (1.02);
                    seeked = seekPending = true;
                }
            }

            CHECK (jumps >= 3 && returns == jumps);
            CHECK (seeked == (pollFrames == 800) && ! seekPending);
        }
    }

    // 사람이 옮긴 것: 구간 밖 [처음으로], 앞으로 옮김, 구간이 없음. 곡 길이로 자른 끝도 본다.
    CHECK (! hvd::TrackPlayer::isLoopReturn (1.95, 0.0, 1.0, 2.0));
    CHECK (! hvd::TrackPlayer::isLoopReturn (1.5, 1.9, 1.0, 2.0));
    CHECK (! hvd::TrackPlayer::isLoopReturn (2.5, 1.2, 1.0, 1.0));
    CHECK (hvd::TrackPlayer::isLoopReturn (4.02, 3.1, 3.0, std::min (10.0, 4.0)));
}

void testTrackResample()
{
    // 44.1 kHz 곡을 48 kHz 장치에서 재생해도 빠르기와 음높이가 같다
    const auto track = makeSineTrack (441.0, 2.0, 44100.0);

    hvd::TrackPlayer player;
    player.prepare (48000.0);
    player.setGain (1.0f);
    player.setTrack (&track);
    player.setPlaying (true);

    const auto block = renderTrack (player, 24000, 128);
    CHECK (std::fabs (player.getPosition() - 0.5) < 0.06);

    const auto crossings = countRisingCrossings (block.left, 4800, 19200);    // 0.3초 → 132번
    CHECK (crossings >= 130 && crossings <= 134);

    const auto peak = peakBetween (block.left, 4800, 19200);
    CHECK (peak > 0.47f && peak < 0.51f);
}

void testReplay()
{
    auto kit = makeImpulseKit();
    hvd::Engine engine;
    engine.prepare (48000.0);
    setKit (engine, kit);
    render (engine, 16);

    hvd::ReplayPlayer replay;
    CHECK (! replay.isActive());
    CHECK (! replay.pump (engine, engine.getClock(), 4800));

    // 순서가 뒤섞여 있어도 시간순으로 친다
    std::vector<hvd::ReplayEvent> events;
    events.push_back ({ 0.02, 1, 0.5f });
    events.push_back ({ 0.01, 0, 1.0f });
    events.push_back ({ 1.0, 2, 1.0f });

    replay.start (events, engine.getClock(), 48000.0);
    CHECK (isNear (static_cast<float> (replay.getLengthSeconds()), 1.0f));

    // 0.1초 앞까지만 미리 넘긴다
    CHECK (replay.pump (engine, engine.getClock(), 4800));
    auto onsets = findOnsets (render (engine, 4096));
    CHECK (onsets.size() == 2 && onsetIs (onsets, 0, 480, 1.0f) && onsetIs (onsets, 1, 960, 0.25f));

    // 나머지는 때가 가까워지면 넘긴다
    render (engine, 40000);
    CHECK (replay.pump (engine, engine.getClock(), 4800));    // 1초 지점의 타격이 0.1초 안에 들어왔다
    onsets = findOnsets (render (engine, 8192));
    CHECK (onsets.size() == 1 && onsetIs (onsets, 0, 48000 - 44096, 0.25f));

    CHECK (! replay.pump (engine, engine.getClock(), 4800));  // 다 쳤다
    CHECK (! replay.isActive());
}

void testTrackLeadIn()
{
    // 준비 시간: 곡의 0초보다 앞에서 시작하면 그동안 무음이 나오고, 위치는 음수에서 0을 지나 이어진다.
    const auto track = makeSineTrack (440.0, 2.0, 48000.0);

    hvd::TrackPlayer player;
    player.prepare (48000.0);
    player.setGain (1.0f);
    CHECK (player.setTrack (&track));

    player.seekWithLeadIn (-0.5);
    player.setPlaying (true);

    auto block = renderTrack (player, 12000);    // 0.25초
    CHECK (peakBetween (block.left, 0, 12000) == 0.0f);
    CHECK (player.wasRenderActive());
    CHECK (player.getRenderStartPosition() < -0.24 && player.getRenderStartPosition() > -0.27);
    CHECK (player.getPosition() >= 0.0);    // 화면에 보이는 위치는 음수가 되지 않는다

    block = renderTrack (player, 24000);         // 0.25 ~ 0.75초: 곡의 0초를 지난다
    CHECK (peakBetween (block.left, 0, 11000) == 0.0f);
    CHECK (peakBetween (block.left, 13000, 24000) > 0.4f);

    // 블록의 첫 샘플이 곡의 어디였는지 샘플 단위로 맞는다.
    renderTrack (player, 256);
    CHECK (std::abs (player.getRenderStartPosition() - 0.25) < 1.0e-4);

    // 절반 속도에서는 곡 안의 위치가 절반의 빠르기로 간다.
    player.setSpeed (0.5f);
    player.seekWithLeadIn (0.5);
    renderTrack (player, 256);
    const auto before = player.getRenderStartPosition();
    renderTrack (player, 48000 - 256);
    renderTrack (player, 256);
    const auto after = player.getRenderStartPosition();
    CHECK (std::abs (before - 0.5) < 0.01);
    CHECK (std::abs ((after - before) - 0.5) < 0.03);

    // 준비 시간이 있는 이동은 만들어 둔 소리를 버리고 바로 새 자리에서 시작한다.
    player.setSpeed (1.0f);
    player.seekWithLeadIn (-0.1);
    block = renderTrack (player, 2400);
    CHECK (peakBetween (block.left, 0, 2400) == 0.0f);

    player.detachTrack();
}

void testTrackRequests()
{
    // 곡 바꾸기, 재생·멈춤, 이동을 걸면 요청 번호가 오른다. render()가 받아들이기 전의 위치는 요청 전의 것이라
    // 쓰는 쪽(연주 로그)은 번호가 따라올 때까지 기다린다 (옛 위치를 지금 자리로 적지 않게).
    const auto track = makeSineTrack (440.0, 2.0, 48000.0);
    const auto other = makeSineTrack (220.0, 3.0, 48000.0);

    hvd::TrackPlayer player;
    player.prepare (48000.0);
    player.setGain (1.0f);
    CHECK (player.setTrack (&track));
    player.seek (1.0);
    player.setPlaying (true);
    renderTrack (player, 4800);
    CHECK (player.getRenderSerial() == player.getRequestSerial());
    CHECK (player.wasRenderActive() && player.getRenderStartPosition() > 1.0);

    // 멈추고 다른 곡의 준비 시간으로 옮겨 다시 튼다. 받아들이기 전에는 번호가 뒤처져 있고 위치도 옛것이다.
    player.setPlaying (false);
    renderTrack (player, 2400);
    const auto stale = player.getRenderStartPosition();
    CHECK (! player.wasRenderActive() && stale > 1.0);

    CHECK (player.setTrack (&other));
    player.seekWithLeadIn (-0.5);
    player.setPlaying (true);
    const auto request = player.getRequestSerial();
    CHECK (request - player.getRenderSerial() == 3u);
    CHECK (player.getRenderStartPosition() == stale);

    renderTrack (player, 256);
    CHECK (player.getRenderSerial() == request);
    CHECK (player.wasRenderActive() && std::abs (player.getRenderStartPosition() + 0.5) < 0.01);
    CHECK (isNear (static_cast<float> (player.getLength()), 3.0f, 1.0e-3f));

    // 곡이 없어도 번호는 따라온다 (곡을 닫은 뒤에 기다리기만 하지 않게). 들리던 곡은 10ms에 걸쳐 줄인 뒤에 닫는다.
    player.setPlaying (false);
    player.setTrack (nullptr);
    renderTrack (player, 1024);
    CHECK (player.getRenderSerial() == player.getRequestSerial() && ! player.wasRenderActive());

    player.detachTrack();
}

/** 잰 값을 보고서에 남긴다. */
void measure (const std::string& text)
{
    if (testLog != nullptr)
        *testLog += "  " + text + "\n";
}

std::string formatMs (double seconds)
{
    char text[32];
    std::snprintf (text, sizeof (text), "%.3f ms", seconds * 1000.0);
    return text;
}

/** interval마다 딸깍이 나는 곡(0초부터). 딸깍은 32프레임이고 첫 샘플이 꼭대기(0.6)다. */
hvd::TrackData makeClickTrack (double interval, double seconds, double sampleRate)
{
    hvd::TrackData track;
    track.sampleRate = sampleRate;

    const auto frames = static_cast<std::size_t> (seconds * sampleRate);
    track.samples.assign (frames * 2, 0);

    for (auto k = 0; k * interval < seconds; ++k)
    {
        const auto at = static_cast<std::size_t> (std::llround (k * interval * sampleRate));

        for (std::size_t i = 0; i < 32 && at + i < frames; ++i)
        {
            const auto value = 0.6 * 32767.0 * (1.0 - static_cast<double> (i) / 32.0) * (i % 2 == 0 ? 1.0 : -1.0);
            track.samples[(at + i) * 2] = track.samples[(at + i) * 2 + 1] = static_cast<std::int16_t> (std::lround (value));
        }
    }

    return track;
}

/** threshold를 넘는 자리. 하나를 찾으면 gap 프레임 동안은 더 찾지 않는다 (속도를 바꾸면 딸깍이 몇 번 겹쳐 난다). */
std::vector<std::size_t> findClicks (const std::vector<float>& signal, float threshold, std::size_t gap)
{
    std::vector<std::size_t> found;

    for (std::size_t i = 0; i < signal.size(); ++i)
    {
        if (std::fabs (signal[i]) > threshold && (found.empty() || i - found.back() >= gap))
            found.push_back (i);
    }

    return found;
}

void testTrackSpeedPosition()
{
    // 속도를 바꿔도 조각마다 적는 곡 위치가 톱니처럼 되돌아가지 않고 속도대로 곧게 간다. 연주 로그와
    // 속도 올리기가 타격의 곡 위치를 이 값에서 늘여 잡는다. 옮긴 자리에서 시작해 그 속도로 간다.
    const auto track = makeSineTrack (440.0, 8.0, 44100.0);

    for (const auto speed : { 0.5f, 0.7f, 1.0f, 1.3f, 1.5f })
    {
        hvd::TrackPlayer player;
        player.prepare (48000.0);
        player.setGain (1.0f);
        player.setTrack (&track);
        player.setSpeed (speed);
        player.seekWithLeadIn (1.0);
        player.setPlaying (true);

        auto worst = 0.0;

        for (int block = 0; block < 400; ++block)
        {
            renderTrack (player, 144, 144);
            const auto expected = 1.0 + static_cast<double> (speed) * block * 144.0 / 48000.0;
            worst = std::max (worst, std::abs (player.getRenderStartPosition() - expected));
        }

        measure ("track position at speed " + std::to_string (speed).substr (0, 4) + ": off the line by " + formatMs (worst));
        CHECK (worst < 1.0e-6);
    }

    // 들리는 소리도 그 위치에 있다: 0.25초마다 딸깍이 있는 곡을 0.7배로 틀어, 가장 크게 들린 자리를 위치로 바꿔 본다.
    // 속도를 바꾸는 창(약 46ms) 때문에 딸깍이 몇 번 겹쳐 나고, 맞춤 탐색 때문에 창 절반(약 11ms)까지 흔들린다.
    const auto clicks = makeClickTrack (0.25, 6.0, 48000.0);

    hvd::TrackPlayer player;
    player.prepare (48000.0);
    player.setGain (1.0f);
    player.setTrack (&clicks);
    player.setSpeed (0.7f);
    player.seekWithLeadIn (0.1);
    player.setPlaying (true);

    const auto out = renderTrack (player, 336000, 144);
    auto sum = 0.0, worst = 0.0;
    auto count = 0;

    for (auto k = 2; k * 0.25 < 4.5; ++k)
    {
        const auto predicted = static_cast<std::int64_t> (std::llround ((k * 0.25 - 0.1) / 0.7 * 48000.0));
        auto loudest = predicted;
        auto peak = 0.0f;

        for (auto i = predicted - 2400; i < predicted + 2400; ++i)
        {
            if (const auto value = std::fabs (out.left[static_cast<std::size_t> (i)]); value > peak)
            {
                peak = value;
                loudest = i;
            }
        }

        const auto error = static_cast<double> (loudest - predicted) / 48000.0;
        sum += error;
        worst = std::max (worst, std::abs (error));
        ++count;
    }

    measure ("clicks heard at 0.7x: mean " + formatMs (sum / count) + ", worst " + formatMs (worst) + " from the position");
    CHECK (std::abs (sum / count) < 0.002);
    CHECK (worst < 0.013);
}

void testTrackLoopSeam()
{
    // 구간 반복의 이음매: 한 바퀴가 구간 길이와 꼭 같고, 다시 시작하는 첫 박이 제 시각에 제 크기로 난다.
    const auto clicks = makeClickTrack (0.5, 4.0, 48000.0);

    {
        hvd::TrackPlayer player;
        player.prepare (48000.0);
        player.setGain (1.0f);
        player.setTrack (&clicks);
        player.setLoop (1.0, 2.0, true);
        player.seek (1.25);
        player.setPlaying (true);

        // 3.6초 동안: 1.5초의 딸깍(0.25초 뒤), 이음매 뒤 1.0초, 1.5초 ... 0.5초마다 일곱 번
        const auto out = renderTrack (player, 172800, 144);
        const auto found = findClicks (out.left, 0.3f, 4800);
        auto steady = found.size() == 7;
        auto loud = steady;

        for (std::size_t i = 0; i < found.size(); ++i)
        {
            const auto expected = 12000 + 24000 * static_cast<std::int64_t> (i);
            steady = steady && std::abs (static_cast<std::int64_t> (found[i]) - expected) <= 1;

            const auto peak = peakBetween (out.left, found[i], found[i] + 64);
            loud = loud && peak > 0.59f && peak < 0.61f;
        }

        std::string where;

        for (const auto at : found)
            where += std::to_string (at) + " ";

        measure ("loop clicks at 1x (frames): " + where);
        CHECK (steady);
        CHECK (loud);
        CHECK (player.getLapCount() == 3u);
    }

    {
        // 바퀴는 위치가 되돌아가는 바로 그 프레임에서 센다 (속도 올리기가 그 앞뒤의 타격을 바퀴에 나눈다).
        hvd::TrackPlayer player;
        player.prepare (48000.0);
        player.setGain (1.0f);
        player.setTrack (&clicks);
        player.setLoop (1.0, 2.0, true);
        player.seek (1.25);
        player.setPlaying (true);
        renderTrack (player, 33120, 144);
        CHECK (player.getLapCount() == 0u);

        auto before = player.getRenderStartPosition() + 143.0 / 48000.0;    // 마지막 조각의 마지막 프레임
        auto seamFound = false;

        for (int i = 0; i < 4800 && ! seamFound; ++i)
        {
            renderTrack (player, 1, 1);
            const auto now = player.getRenderStartPosition();

            if (player.getLastLapFrame() == 0)
            {
                seamFound = true;
                CHECK (std::abs (now - (before + 1.0 / 48000.0 - 1.0)) < 1.0e-9);
                CHECK (now < 1.0 && now > 0.95);    // 이음매는 시작 지점 조금 앞(예비 구간)에 있다
            }
            else
            {
                CHECK (std::abs (now - (before + 1.0 / 48000.0)) < 1.0e-9);
            }

            before = now;
        }

        CHECK (seamFound && player.getLapCount() == 1u);
        renderTrack (player, 144, 144);
        CHECK (player.getLastLapFrame() == -1);
    }

    {
        // 0.7배: 위치가 이음매에서 구간 길이만큼만 되돌아가고(한 바퀴 = 구간 길이 / 속도), 바퀴의 첫 딸깍도 들린다.
        hvd::TrackPlayer player;
        player.prepare (48000.0);
        player.setGain (1.0f);
        player.setTrack (&clicks);
        player.setSpeed (0.7f);
        player.setLoop (1.0, 2.0, true);
        player.seek (1.25);
        player.setPlaying (true);

        Block out;
        auto previous = 0.0;
        auto wraps = 0;
        auto straight = true;
        const auto step = 0.7 * 144.0 / 48000.0;

        for (int block = 0; block < 2000; ++block)
        {
            const auto part = renderTrack (player, 144, 144);
            out.left.insert (out.left.end(), part.left.begin(), part.left.end());
            const auto position = player.getRenderStartPosition();

            if (block > 0)
            {
                const auto moved = position - previous;

                if (std::abs (moved + 1.0 - step) < 1.0e-6)
                    ++wraps;
                else
                    straight = straight && std::abs (moved - step) < 1.0e-6;
            }

            previous = position;
        }

        const auto found = findClicks (out.left, 0.3f, 9600);
        measure ("loop at 0.7x: " + std::to_string (wraps) + " seams, " + std::to_string (found.size()) + " clicks heard");
        CHECK (straight && wraps == 4 && player.getLapCount() == 4u);
        CHECK (found.size() == 8);    // 1.5초, 그 뒤 세 바퀴의 1.0초와 1.5초, 마지막 바퀴의 1.0초
    }
}

void testTrackSeekWhilePaused()
{
    // 멈춘 채 옮기고 틀면 옛 자리의 소리가 새지 않고, 멈춘 동안 알리는 위치도 새 자리다.
    auto track = makeSineTrack (440.0, 4.0, 48000.0);
    std::fill (track.samples.begin() + 2 * 96000, track.samples.end(), std::int16_t {});    // 2초부터는 조용하다

    hvd::TrackPlayer player;
    player.prepare (48000.0);
    player.setGain (1.0f);
    player.setTrack (&track);
    player.seek (1.0);
    player.setPlaying (true);
    renderTrack (player, 9600, 144);

    player.setPlaying (false);
    renderTrack (player, 4800, 144);
    CHECK (! player.wasRenderActive());

    player.seek (3.0);
    renderTrack (player, 144, 144);
    CHECK (std::abs (player.getRenderStartPosition() - 3.0) < 1.0e-9);
    CHECK (std::abs (player.getPosition() - 3.0) < 1.0e-9);

    player.setPlaying (true);
    const auto block = renderTrack (player, 9600, 144);
    CHECK (peakBetween (block.left, 0, 9600) == 0.0f);
    CHECK (std::abs (player.getRenderStartPosition() - (3.0 + 9504.0 / 48000.0)) < 1.0e-9);
}

void testTrackPrepareAgain()
{
    // 장치를 다시 열어도(같은 샘플레이트) 위치가 튀지 않고 들리던 자리에서 이어 간다.
    const auto track = makeSineTrack (440.0, 3.0, 48000.0);

    hvd::TrackPlayer player;
    player.prepare (48000.0);
    player.setGain (1.0f);
    player.setTrack (&track);
    player.seek (1.0);
    player.setPlaying (true);
    renderTrack (player, 14336);

    const auto next = player.getRenderStartPosition() + 256.0 / 48000.0;
    player.prepare (48000.0);
    renderTrack (player, 256);
    measure ("track after the device reopened: off by " + formatMs (player.getRenderStartPosition() - next));
    CHECK (std::abs (player.getRenderStartPosition() - next) < 1.0e-9);

    const auto block = renderTrack (player, 4800);
    CHECK (peakBetween (block.left, 2400, 4800) > 0.4f);

    renderTrack (player, 256);
    CHECK (std::abs (player.getRenderStartPosition() - (next + 5056.0 / 48000.0)) < 1.0e-9);
}

/** 재생 중에 곡을 바꾸거나 닫으면 이전 곡을 짧게 줄인 뒤 바꾼다. 한 번에 끊으면 딸깍 소리가 난다. */
void testTrackSwapFades()
{
    const auto track = makeSineTrack (440.0, 2.0, 48000.0);
    const auto other = makeSineTrack (220.0, 3.0, 48000.0);

    hvd::TrackPlayer player;
    player.prepare (48000.0);
    player.setGain (1.0f);
    CHECK (player.setTrack (&track));
    player.setPlaying (true);
    renderTrack (player, 4800);

    player.setPlaying (false);
    CHECK (player.setTrack (&other));
    auto block = renderTrack (player, 256);
    CHECK (peakBetween (block.left, 0, 64) > 0.3f);                          // 바로 끊지 않는다
    CHECK (peakBetween (block.left, 192, 256) < peakBetween (block.left, 0, 64));
    CHECK (player.getRenderSerial() != player.getRequestSerial());          // 아직 바꾸지 않았다
    CHECK (player.popRetiredTrack() == nullptr);

    block = renderTrack (player, 1024);
    CHECK (peakBetween (block.left, 512, 1024) == 0.0f);
    CHECK (player.getRenderSerial() == player.getRequestSerial());
    CHECK (player.popRetiredTrack() == &track);
    CHECK (isNear (static_cast<float> (player.getLength()), 3.0f, 1.0e-3f));

    // 바꿀 곡에 건 이동과 재생은 바꾼 뒤의 곡에 쓰인다
    player.setPlaying (true);
    renderTrack (player, 4800);
    CHECK (player.setTrack (&track));
    player.seek (1.0);
    renderTrack (player, 1024);
    CHECK (player.popRetiredTrack() == &other);
    CHECK (player.getRenderSerial() == player.getRequestSerial() && player.getPosition() > 1.0 && player.getPosition() < 1.1);

    player.detachTrack();
}

/** 곡의 파형: 곡을 칸으로 나눠 칸마다 가장 큰 크기와 평균 크기(RMS)를 담는다. 진행 막대의 바탕에 그린다. */
void testTrackWaveform()
{
    // 왼쪽 꼭대기 16000, 오른쪽은 그 절반인 사인파. 앞 절반은 8분의 1로 줄인다.
    auto track = makeSineTrack (440.0, 2.0, 48000.0);

    for (std::size_t i = 0; i < track.samples.size() / 2; ++i)
        track.samples[i] = static_cast<std::int16_t> (track.samples[i] / 8);

    const auto wave = hvd::makeTrackWaveform (track, 100);
    constexpr auto loud = 16000.0f / 32768.0f;
    const auto loudLevel = std::sqrt ((loud * loud + loud * loud / 4.0f) / 4.0f);    // 두 채널의 제곱 평균 (사인파는 꼭대기 제곱의 절반)

    CHECK (wave.size() == 100 && wave.levels.size() == 100);
    CHECK (std::abs (wave.seconds - 2.0) < 1.0e-9);
    CHECK (isNear (wave.highestPeak, loud, 0.001f));
    CHECK (isNear (wave.peaks[90], loud, 0.001f) && isNear (wave.peaks[10], loud / 8.0f, 0.001f));          // 큰 구간과 조용한 구간
    CHECK (isNear (wave.levels[90], loudLevel, 0.003f) && isNear (wave.levels[10], loudLevel / 8.0f, 0.003f));
    CHECK (isNear (wave.peaks[49], loud / 8.0f, 0.001f) && isNear (wave.peaks[50], loud, 0.001f));          // 바뀌는 자리가 제 칸에

    // 좌우 가운데 큰 쪽이 꼭대기다. 음수 쪽 끝(-32768)은 1이다.
    {
        hvd::TrackData lopsided;
        lopsided.samples.assign (2000, 0);

        for (std::size_t i = 1; i < lopsided.samples.size(); i += 2)
            lopsided.samples[i] = 20000;

        auto made = hvd::makeTrackWaveform (lopsided, 10);
        CHECK (isNear (made.peaks[3], 20000.0f / 32768.0f, 1.0e-6f));
        CHECK (isNear (made.levels[3], 20000.0f / 32768.0f / std::sqrt (2.0f), 1.0e-5f));

        lopsided.samples[400] = -32768;
        made = hvd::makeTrackWaveform (lopsided, 10);
        CHECK (made.peaks[2] == 1.0f && made.highestPeak == 1.0f);
    }

    // 프레임마다 꼭 한 칸에 든다 (칸 수로 나누어떨어지지 않는 길이).
    {
        hvd::TrackData clicks;
        clicks.samples.assign (1003 * 2, 0);
        clicks.samples[99 * 2] = 1000;
        clicks.samples[100 * 2 + 1] = 2000;
        clicks.samples[1002 * 2] = 3000;

        const auto made = hvd::makeTrackWaveform (clicks, 10);
        CHECK (made.size() == 10);
        CHECK (isNear (made.peaks[0], 1000.0f / 32768.0f, 1.0e-6f) && isNear (made.peaks[1], 2000.0f / 32768.0f, 1.0e-6f));
        CHECK (isNear (made.peaks[9], 3000.0f / 32768.0f, 1.0e-6f) && made.peaks[5] == 0.0f && made.levels[5] == 0.0f);
    }

    // 칸 수보다 짧은 곡은 프레임마다 한 칸, 빈 곡은 빈 파형.
    {
        hvd::TrackData tiny;
        tiny.samples.assign (10 * 2, 0);
        tiny.samples[7 * 2] = 5000;

        const auto made = hvd::makeTrackWaveform (tiny);
        CHECK (made.size() == 10 && made.peaks[7] > 0.1f && made.peaks[6] == 0.0f && made.peaks[8] == 0.0f);

        const auto none = hvd::makeTrackWaveform (hvd::TrackData());
        CHECK (none.size() == 0 && none.highestPeak == 0.0f && none.seconds == 0.0);
    }

    // 화소 하나가 덮는 구간의 가장 큰 값
    {
        const std::vector<float> values { 0.1f, 0.5f, 0.2f, 0.9f };
        const auto highest = [&values] (double from, double to) { return hvd::TrackWaveform::highestBetween (values, from, to); };

        CHECK (highest (0.0, 0.25) == 0.1f && highest (0.0, 0.5) == 0.5f && highest (0.5, 1.0) == 0.9f);
        CHECK (highest (0.2, 0.6) == 0.5f);                                   // 걸친 칸은 모두 본다
        CHECK (highest (0.3, 0.3) == 0.5f && highest (0.6, 0.55) == 0.2f);    // 한 칸보다 좁으면 시작하는 칸
        CHECK (highest (-1.0, 0.1) == 0.1f && highest (0.99, 1.5) == 0.9f && highest (1.0, 1.0) == 0.9f);
        CHECK (hvd::TrackWaveform::highestBetween ({}, 0.0, 1.0) == 0.0f);
    }
}

void testSyncRing()
{
    // 오디오 스레드가 조각마다 남기는 (엔진 시계, 반주 위치) 짝. 화면 스레드는 타격이 난 조각의 짝을 찾는다.
    struct Entry
    {
        std::uint64_t clock = 0;
        double position = 0.0;
        std::uint64_t check = 0;
    };

    const auto atOrBefore = [] (std::uint64_t time) { return [time] (const Entry& e) { return e.clock <= time; }; };

    hvd::SyncRing<Entry, 8> ring;
    Entry found;
    CHECK (! ring.latest (found) && ! ring.findNewest (atOrBefore (100), found));

    // 조각 셋: 0, 100, 200. 구간이 돌아 200의 위치가 처음으로 돌아갔다.
    ring.push ({ 0, 30.0, 1 });
    ring.push ({ 100, 30.5, 2 });
    ring.push ({ 200, 10.0, 3 });
    CHECK (ring.latest (found) && found.check == 3);
    CHECK (ring.findNewest (atOrBefore (150), found) && found.check == 2 && found.position == 30.5);
    CHECK (ring.findNewest (atOrBefore (200), found) && found.check == 3);
    CHECK (ring.findNewest (atOrBefore (0), found) && found.check == 1);

    // 한 바퀴 넘게 쓰면 가장 오래된 8개만 남는다. 그보다 앞의 시각이면 남은 가장 오래된 것을 준다.
    for (std::uint64_t i = 3; i < 20; ++i)
        ring.push ({ i * 100, static_cast<double> (i), i + 1 });

    CHECK (ring.size() == 20 && ring.latest (found) && found.check == 20);
    CHECK (! ring.findNewest (atOrBefore (50), found) && found.check == 13);

    // 쓰는 스레드가 쉬지 않고 쓰는 동안 읽어도 짝이 섞인 값이 나오지 않는다.
    hvd::SyncRing<Entry, 16> busy;
    std::atomic<bool> done { false };
    std::thread writer ([&busy, &done]
    {
        for (std::uint64_t i = 1; i <= 200000; ++i)
            busy.push ({ i, static_cast<double> (i) * 0.5, ~i });

        done.store (true);
    });

    auto torn = 0, backwards = 0, reads = 0;
    std::uint64_t last = 0;

    while (! done.load() || reads == 0)
    {
        if (busy.latest (found))
        {
            ++reads;
            torn += (found.position != static_cast<double> (found.clock) * 0.5 || found.check != ~found.clock) ? 1 : 0;
            backwards += found.clock < last ? 1 : 0;
            last = found.clock;
        }

        if (busy.findNewest (atOrBefore (last > 20 ? last - 20 : 0), found))
            torn += (found.position != static_cast<double> (found.clock) * 0.5 || found.check != ~found.clock) ? 1 : 0;
    }

    writer.join();
    CHECK (reads > 0 && torn == 0 && backwards == 0);
}

//==============================================================================
// 악기 묶음과 패드 종류, 박자 재기(메트로놈, 연습 통계, 박 격자), 소리 크기, 속도 올리기

void testScoreVoices()
{
    // 자동연주가 대신 칠 악기: 탐 셋은 하나, 하이햇은 손과 발을 가른다.
    hvd::ScoreVoice voice;
    CHECK (hvd::scoreVoiceOfPad ("kick", voice) && voice == hvd::ScoreVoice::kick);
    CHECK (hvd::scoreVoiceOfPad ("snare_rim", voice) && voice == hvd::ScoreVoice::snare);
    CHECK (hvd::scoreVoiceOfPad ("sidestick", voice) && voice == hvd::ScoreVoice::snare);
    CHECK (hvd::scoreVoiceOfPad ("hihat_closed", voice) && voice == hvd::ScoreVoice::hihat);
    CHECK (hvd::scoreVoiceOfPad ("hihat_open", voice) && voice == hvd::ScoreVoice::hihat);
    CHECK (hvd::scoreVoiceOfPad ("hihat_pedal", voice) && voice == hvd::ScoreVoice::hihatPedal);
    CHECK (hvd::scoreVoiceOfPad ("hihat_splash", voice) && voice == hvd::ScoreVoice::hihatPedal);
    CHECK (hvd::scoreVoiceOfPad ("HiHat_Foot", voice) && voice == hvd::ScoreVoice::hihatPedal);
    CHECK (hvd::scoreVoiceOfPad ("tom_high", voice) && voice == hvd::ScoreVoice::tom);
    CHECK (hvd::scoreVoiceOfPad ("tom_floor", voice) && voice == hvd::ScoreVoice::tom);
    CHECK (hvd::scoreVoiceOfPad ("tom_low", voice) && voice == hvd::ScoreVoice::tom);
    CHECK (hvd::scoreVoiceOfPad ("crash2", voice) && voice == hvd::ScoreVoice::crash);
    CHECK (hvd::scoreVoiceOfPad ("china", voice) && voice == hvd::ScoreVoice::crash);
    CHECK (hvd::scoreVoiceOfPad ("ride_bell", voice) && voice == hvd::ScoreVoice::ride);
    CHECK (! hvd::scoreVoiceOfPad ("cowbell", voice));

    CHECK (hvd::allVoices == 0x7fu);
    CHECK ((hvd::feetVoices | hvd::handVoices) == hvd::allVoices && (hvd::feetVoices & hvd::handVoices) == 0u);
    CHECK ((hvd::feetVoices & hvd::voiceBit (hvd::ScoreVoice::kick)) != 0u && (hvd::feetVoices & hvd::voiceBit (hvd::ScoreVoice::hihatPedal)) != 0u);
    CHECK ((hvd::handVoices & hvd::voiceBit (hvd::ScoreVoice::snare)) != 0u && (hvd::handVoices & hvd::voiceBit (hvd::ScoreVoice::hihat)) != 0u);
}

void testDrumParts()
{
    hvd::DrumPart part = hvd::DrumPart::crash;

    CHECK (hvd::drumPartOfPad ("kick", part) && part == hvd::DrumPart::kick);
    CHECK (hvd::drumPartOfPad ("snare_rim", part) && part == hvd::DrumPart::snare);
    CHECK (hvd::drumPartOfPad ("sidestick", part) && part == hvd::DrumPart::snare);
    CHECK (hvd::drumPartOfPad ("hihat_open", part) && part == hvd::DrumPart::hihat);
    CHECK (hvd::drumPartOfPad ("tom_high", part) && part == hvd::DrumPart::tomHigh);
    CHECK (hvd::drumPartOfPad ("tom_mid", part) && part == hvd::DrumPart::tomMid);
    CHECK (hvd::drumPartOfPad ("tom_floor", part) && part == hvd::DrumPart::tomFloor);
    CHECK (hvd::drumPartOfPad ("tom_low", part) && part == hvd::DrumPart::tomFloor);
    CHECK (hvd::drumPartOfPad ("ride_bell", part) && part == hvd::DrumPart::ride);
    CHECK (hvd::drumPartOfPad ("china", part) && part == hvd::DrumPart::crash);
    CHECK (hvd::drumPartOfPad ("Crash_Trash", part) && part == hvd::DrumPart::crash);
    CHECK (! hvd::drumPartOfPad ("cowbell", part));

    for (int i = 0; i < hvd::numDrumParts; ++i)
    {
        hvd::DrumPart parsed = hvd::DrumPart::crash;
        CHECK (hvd::drumPartFromName (hvd::drumPartName (static_cast<hvd::DrumPart> (i)), parsed) && static_cast<int> (parsed) == i);
    }

    CHECK (! hvd::drumPartFromName ("nothing", part));
    CHECK (std::string_view (hvd::drumPartName (hvd::DrumPart::tomFloor)) == "tom_floor");

    using hvd::DrumPart;
    CHECK (hvd::isTomPart (DrumPart::tomHigh) && hvd::isTomPart (DrumPart::tomMid) && hvd::isTomPart (DrumPart::tomFloor));
    CHECK (! hvd::isTomPart (DrumPart::snare) && ! hvd::isTomPart (DrumPart::kick));
    CHECK (hvd::isCymbalPart (DrumPart::crash) && hvd::isCymbalPart (DrumPart::hihat) && hvd::isCymbalPart (DrumPart::ride));
    CHECK (! hvd::isCymbalPart (DrumPart::snare) && ! hvd::isCymbalPart (DrumPart::tomFloor));
}

void testPadKinds()
{
    using hvd::Instrument;
    using hvd::instrumentOfPad;

    CHECK (instrumentOfPad ("kick") == Instrument::kick);
    CHECK (instrumentOfPad ("Bass_Drum") == Instrument::kick);
    CHECK (instrumentOfPad ("bd2") == Instrument::kick);
    CHECK (instrumentOfPad ("snare_rim") == Instrument::snare);
    CHECK (instrumentOfPad ("snare_buzz") == Instrument::snare);
    CHECK (instrumentOfPad ("sidestick") == Instrument::snare);
    CHECK (instrumentOfPad ("rim") == Instrument::snare);
    CHECK (instrumentOfPad ("clap") == Instrument::snare);
    CHECK (instrumentOfPad ("sd") == Instrument::snare);
    CHECK (instrumentOfPad ("hihat_splash") == Instrument::hihat);
    CHECK (instrumentOfPad ("hat_open") == Instrument::hihat);
    CHECK (instrumentOfPad ("HH") == Instrument::hihat);
    CHECK (instrumentOfPad ("tom_floor") == Instrument::tom);
    CHECK (instrumentOfPad ("ride_bell") == Instrument::ride);
    CHECK (instrumentOfPad ("crash_trash") == Instrument::crash);
    CHECK (instrumentOfPad ("splash") == Instrument::crash);
    CHECK (instrumentOfPad ("cymbal_fx") == Instrument::crash);
    CHECK (instrumentOfPad ("China") == Instrument::china);
    CHECK (instrumentOfPad ("cowbell") == Instrument::other);
    CHECK (instrumentOfPad ("") == Instrument::other);
    CHECK (instrumentOfPad ("pad_1") == Instrument::other);

    CHECK (hvd::isCymbal (Instrument::hihat) && hvd::isCymbal (Instrument::ride) && hvd::isCymbal (Instrument::crash) && hvd::isCymbal (Instrument::china));
    CHECK (! hvd::isCymbal (Instrument::kick) && ! hvd::isCymbal (Instrument::snare) && ! hvd::isCymbal (Instrument::tom) && ! hvd::isCymbal (Instrument::other));

    CHECK (hvd::padFamily ("ride_bell") == "ride");
    CHECK (hvd::padFamily ("Ride_Edge") == "ride");
    CHECK (hvd::padFamily ("snare_rim") == "snare");
    CHECK (hvd::padFamily ("snare_buzz") == "snare");
    CHECK (hvd::padFamily ("sidestick") == "snare");
    CHECK (hvd::padFamily ("hihat_closed") == "hihat");
    CHECK (hvd::padFamily ("hihat_splash") == "hihat");
    CHECK (hvd::padFamily ("crash1") == "crash1");
    CHECK (hvd::padFamily ("tom_floor") == "tom_floor");
    CHECK (hvd::padFamily ("_bell") == "");

    CHECK (isNear (hvd::hihatOpenness ("hihat_closed"), 0.0f));
    CHECK (isNear (hvd::hihatOpenness ("hihat_half"), 0.45f));
    CHECK (isNear (hvd::hihatOpenness ("HiHat_Open"), 1.0f));
    CHECK (isNear (hvd::hihatOpenness ("hihat_pedal"), 0.0f));
    CHECK (isNear (hvd::hihatOpenness ("crash_open"), 0.0f));

    CHECK (hvd::startsWithIgnoringCase ("Crash1", "crash") && ! hvd::startsWithIgnoringCase ("cr", "crash"));
    CHECK (hvd::containsIgnoringCase ("Tom_Floor", "floor") && hvd::containsIgnoringCase ("x", "") && ! hvd::containsIgnoringCase ("tom", "low"));

    // 같은 악기와 같은 초크 그룹의 패드를 함께 멈춘다.
    hvd::Kit kit;

    for (const auto* id : { "ride", "ride_bell", "crash1", "hihat_closed", "hihat_open", "snare", "sidestick", "snare_rim", "kick", "tom_floor", "splash" })
        kit.pads.push_back (makePad (id, 0));

    kit.pads[3].group = kit.pads[4].group = 0;     // 하이햇 둘
    kit.pads[2].group = kit.pads[10].group = 1;    // 크래시와 스플래시

    const auto sets = hvd::chokeSetsOf (kit);
    using Set = std::vector<std::uint16_t>;

    CHECK (sets.size() == kit.pads.size());
    CHECK (sets[0] == Set ({ 0, 1 }) && sets[1] == Set ({ 0, 1 }));
    CHECK (sets[2] == Set ({ 2, 10 }) && sets[10] == Set ({ 2, 10 }));
    CHECK (sets[3] == Set ({ 3, 4 }) && sets[4] == Set ({ 3, 4 }));
    CHECK (sets[5] == Set ({ 5, 6, 7 }) && sets[6] == Set ({ 5, 6, 7 }) && sets[7] == Set ({ 5, 6, 7 }));
    CHECK (sets[8] == Set ({ 8 }) && sets[9] == Set ({ 9 }));
}

void testStandardPads()
{
    std::array<int, hvd::numDrumParts> preferred {};

    for (const auto& pad : hvd::standardPads)
    {
        hvd::DrumPart part = hvd::DrumPart::kick;
        CHECK (hvd::drumPartOfPad (pad.id, part) && part == pad.part);
        CHECK (pad.midiNote >= 0 && pad.midiNote < 128);
        CHECK (pad.x > 0.0f && pad.x < 1.0f && pad.y > 0.0f && pad.y < 1.0f && pad.size > 0.05f && pad.size < 0.6f);
        CHECK (hvd::findStandardPad (pad.id) == &pad);

        if (pad.preferred)
            ++preferred[static_cast<std::size_t> (pad.part)];
    }

    // 악기 묶음마다 대표 패드가 하나씩 있다.
    for (int i = 0; i < hvd::numDrumParts; ++i)
    {
        CHECK (preferred[static_cast<std::size_t> (i)] == 1);
        CHECK (std::string_view (hvd::preferredPadOf (static_cast<hvd::DrumPart> (i))).size() > 0);
    }

    CHECK (std::string_view (hvd::preferredPadOf (hvd::DrumPart::crash)) == "crash1");
    CHECK (std::string_view (hvd::preferredPadOf (hvd::DrumPart::hihat)) == "hihat_closed");
    CHECK (hvd::findStandardPad ("kick")->midiNote == 36 && hvd::findStandardPad ("hihat_half")->midiNote == 23);
    CHECK (hvd::findStandardPad ("hihat_splash") == nullptr && hvd::findStandardPad ("") == nullptr);
}

void testMetronomeTiming()
{
    // 템포 120의 16분음표 격자: 6000샘플 (48 kHz)
    constexpr double grid = 6000.0, rate = 48000.0;
    constexpr std::uint64_t beat = 480000;

    CHECK (isNear (static_cast<float> (hvd::gridOffsetMs (beat + 6100, beat, grid, rate)), 100.0f / 48.0f));
    CHECK (isNear (static_cast<float> (hvd::gridOffsetMs (beat + 5900, beat, grid, rate)), -100.0f / 48.0f));
    CHECK (isNear (static_cast<float> (hvd::gridOffsetMs (beat - 100, beat, grid, rate)), -100.0f / 48.0f));
    CHECK (isNear (static_cast<float> (hvd::gridOffsetMs (beat + 3000, beat, grid, rate)), 62.5f));
    CHECK (isNear (static_cast<float> (hvd::gridOffsetMs (beat, beat, grid, rate)), 0.0f));

    hvd::MetronomeTiming timing;
    CHECK (timing.count == 0 && timing.stored() == 0);

    for (const auto ms : { 4.0f, -2.0f, 6.0f })
        timing.add (ms);

    CHECK (timing.count == 3 && timing.stored() == 3 && isNear (timing.lastMs, 6.0f));
    CHECK (isNear (timing.averageAbsMs, 4.0f));
    CHECK (isNear (timing.recent (0), 6.0f) && isNear (timing.recent (2), 4.0f));

    // 고리 버퍼가 차면 오래된 것부터 밀려난다.
    for (int i = 0; i < hvd::MetronomeTiming::historySize; ++i)
        timing.add (static_cast<float> (i));

    CHECK (timing.count == 35 && timing.stored() == hvd::MetronomeTiming::historySize);
    CHECK (isNear (timing.recent (0), 31.0f) && isNear (timing.recent (31), 0.0f));
    CHECK (isNear (timing.averageAbsMs, 15.5f));

    timing.reset();
    CHECK (timing.count == 0 && timing.lastMs == 0.0f && timing.averageAbsMs == 0.0f && timing.offsetsMs[0] == 0.0f);
}

void testLoudness()
{
    // BS.1770: 양쪽에 같은 997Hz 사인(진폭 1)은 약 0 LUFS, 진폭이 절반이면 6dB 작다. 모노 샘플은 양쪽에 낸 것으로 본다.
    for (const auto rate : { 48000.0, 44100.0 })
    {
        std::vector<float> sine (static_cast<std::size_t> (rate)), half (sine.size());

        for (std::size_t i = 0; i < sine.size(); ++i)
        {
            sine[i] = static_cast<float> (std::sin (2.0 * 3.141592653589793 * 997.0 * static_cast<double> (i) / rate));
            half[i] = 0.5f * sine[i];
        }

        CHECK (isNear (hvd::momentaryMaxLoudness (sine.data(), sine.data(), sine.size(), rate), 0.0f, 0.15f));
        CHECK (isNear (hvd::momentaryMaxLoudness (sine.data(), nullptr, sine.size(), rate), 0.0f, 0.15f));
        CHECK (isNear (hvd::momentaryMaxLoudness (half.data(), half.data(), half.size(), rate), -6.02f, 0.15f));

        // 400ms보다 짧은 소리는 창의 나머지를 조용한 것으로 본다: 0.1초짜리는 0.4초짜리보다 6dB 작다
        const auto tenth = static_cast<std::size_t> (rate / 10.0);
        CHECK (isNear (hvd::momentaryMaxLoudness (sine.data(), sine.data(), tenth, rate), -6.02f, 0.2f));
    }

    const std::vector<float> silence (4800, 0.0f);
    CHECK (hvd::momentaryMaxLoudness (silence.data(), nullptr, silence.size(), 48000.0) <= -99.0f);
}

void testLayerSteps()
{
    // 세기 0.67에서 녹음 크기가 12dB 뛰는 두 레이어. 보정이 없으면 0.67을 넘을 때 8.5dB 뛴다.
    hvd::Pad pad;
    pad.layers.resize (2);
    pad.layers[0].upTo = 0.67f;
    pad.layers[0].nominal = 0.67f;
    pad.layers[0].loudness = -30.0f;
    pad.layers[1].upTo = 1.0f;
    pad.layers[1].nominal = 1.0f;
    pad.layers[1].loudness = -18.0f;
    pad.layers[0].measured = pad.layers[1].measured = true;

    const auto level = [&pad] (float velocity, bool corrected)
    {
        const std::size_t k = velocity <= 0.67f ? 0 : 1;
        const auto& layer = pad.layers[k];
        return layer.loudness + 20.0f * std::log10 (velocity / layer.nominal)
             + (corrected ? hvd::layerStepCorrectionDb (pad, k, velocity, 1.0f) : 0.0f);
    };

    CHECK (isNear (level (0.6701f, false) - level (0.67f, false), 8.52f, 0.05f));
    CHECK (std::abs (level (0.6701f, true) - level (0.67f, true)) < 0.05f);           // 이어진다
    CHECK (isNear (hvd::layerStepCorrectionDb (pad, 1, 1.0f, 1.0f), 0.0f));           // 키보드로 치는 1.0은 그대로
    CHECK (isNear (hvd::layerStepCorrectionDb (pad, 1, 0.9f, 1.0f), 0.0f));           // 마우스 0.9도 (맨 위 가운데 0.82보다 세다)
    CHECK (isNear (hvd::layerStepCorrectionDb (pad, 0, 0.3f, 1.0f), 0.0f));           // 맨 아래 가운데(0.335)보다 약하면 그대로
    CHECK (isNear (hvd::layerStepCorrectionDb (pad, 0, 0.335f, 1.0f), 0.0f, 1.0e-3f)); // 가운데는 그대로

    // 세질수록 커지기만 한다
    auto increasing = true;

    for (auto velocity = 0.3f; velocity < 1.0f; velocity += 0.01f)
        increasing = increasing && level (velocity + 0.01f, true) > level (velocity, true);

    CHECK (increasing);

    // 재지 않은 레이어가 끼거나 위 레이어가 오히려 작으면 손대지 않는다
    pad.layers[1].measured = false;
    CHECK (isNear (hvd::layerStepCorrectionDb (pad, 0, 0.6f, 1.0f), 0.0f));
    pad.layers[1].measured = true;
    pad.layers[1].loudness = -40.0f;
    CHECK (isNear (hvd::layerStepCorrectionDb (pad, 0, 0.6f, 1.0f), 0.0f));
    pad.layers[1].loudness = -18.0f;

    // 엔진: 0.1과 0.4로 녹음된 두 레이어. 켜 두면 0.67과 0.671의 크기가 같고, 끄면 2.7배 뛴다.
    hvd::Kit kit;
    kit.samples.push_back (makeConstantSample (0.1f, 1000));
    kit.samples.push_back (makeConstantSample (0.4f, 1000));
    kit.pads.push_back (pad);
    kit.pads[0].layers[0].samples = { 0 };
    kit.pads[0].layers[1].samples = { 1 };
    kit.pads[0].layers[0].loudness = 20.0f * std::log10 (0.1f);
    kit.pads[0].layers[1].loudness = 20.0f * std::log10 (0.4f);

    const auto outputAt = [&kit] (float velocity, bool smooth)
    {
        hvd::Engine engine;
        engine.prepare (48000.0);
        engine.setSmoothLayerSteps (smooth);
        setKit (engine, kit);
        hit (engine, 0, velocity);
        return render (engine, 16).left[8];
    };

    CHECK (isNear (outputAt (0.671f, false) / outputAt (0.67f, false), 0.4f * 0.671f / 0.1f, 0.01f));
    CHECK (isNear (outputAt (0.671f, true) / outputAt (0.67f, true), 1.0f, 0.02f));
    CHECK (isNear (outputAt (1.0f, true), outputAt (1.0f, false)));
}

void testSpeedTrainer()
{
    // 정한 시작 속도에서, 박에 맞음이 기준 이상인 바퀴마다 정한 폭만큼 끝 속도까지. 거의 치지 않은 바퀴는 셈하지 않는다
    hvd::SpeedTrainer trainer;
    trainer.startSpeed = 0.9f;
    trainer.targetSpeed = 1.1f;
    trainer.step = 0.1f;
    trainer.passPercent = 75.0f;
    trainer.start();
    CHECK (isNear (trainer.speed, 0.9f));
    CHECK (! trainer.finishLap (3, 100.0f) && trainer.lapsAtSpeed == 0);
    CHECK (! trainer.finishLap (20, 70.0f) && isNear (trainer.speed, 0.9f) && isNear (trainer.lastPercent, 70.0f));
    CHECK (trainer.finishLap (20, 75.0f) && isNear (trainer.speed, 1.0f) && trainer.lapsAtSpeed == 0);
    CHECK (trainer.finishLap (20, 90.0f) && isNear (trainer.speed, 1.1f) && trainer.atTarget());
    CHECK (! trainer.finishLap (20, 100.0f) && isNear (trainer.speed, 1.1f));

    // 끝을 넘지 않는다: 남은 폭이 작으면 끝에서 멈춘다
    trainer.startSpeed = 0.95f;
    trainer.start();
    CHECK (trainer.finishLap (20, 100.0f) && isNear (trainer.speed, 1.05f));
    CHECK (trainer.finishLap (20, 100.0f) && isNear (trainer.speed, 1.1f));

    // 켜 둔 동안 손으로 바꾸면 거기서 이어 간다
    trainer.start();
    trainer.noteSpeedChanged (0.6f);
    CHECK (isNear (trainer.speed, 0.6f) && trainer.lapsAtSpeed == 0);
    CHECK (trainer.finishLap (20, 100.0f) && isNear (trainer.speed, 0.7f));

    // 설정은 한도 안으로: 속도 0.5 ~ 1.5, 폭 0.01 ~ 0.25, 기준 50 ~ 100, 끝은 시작보다 작지 않게
    trainer.startSpeed = 0.2f;
    trainer.targetSpeed = 3.0f;
    trainer.step = 0.0f;
    trainer.passPercent = 120.0f;
    trainer.clampSettings();
    CHECK (isNear (trainer.startSpeed, 0.5f) && isNear (trainer.targetSpeed, 1.5f) && isNear (trainer.step, 0.01f) && isNear (trainer.passPercent, 100.0f));
    trainer.startSpeed = 1.2f;
    trainer.targetSpeed = 0.8f;
    trainer.clampSettings();
    CHECK (isNear (trainer.targetSpeed, 1.2f));

    // 박자를 잴 수 없으면 두 바퀴마다
    trainer.startSpeed = 0.7f;
    trainer.targetSpeed = 1.0f;
    trainer.step = 0.05f;
    trainer.start();
    CHECK (! trainer.finishLap (20, -1.0f));
    CHECK (trainer.finishLap (20, -1.0f) && isNear (trainer.speed, 0.75f));
}

void testPracticeStats()
{
    // 차이들의 통계: 가운뎃값, 10%째와 90%째 값, 20ms 안에 든 비율
    {
        const auto stats = hvd::timingStatsOf ({ 40.0f, -20.0f, 0.0f, 20.0f, -10.0f, 10.0f });
        CHECK (stats.count == 6);
        CHECK (isNear (stats.medianMs, 5.0f, 1.0e-4f));
        CHECK (isNear (stats.lowMs, -15.0f, 1.0e-4f) && isNear (stats.highMs, 30.0f, 1.0e-4f));
        CHECK (isNear (stats.spreadMs(), 22.5f, 1.0e-4f));
        CHECK (isNear (stats.withinPercent, 100.0f * 5.0f / 6.0f, 1.0e-3f));

        const auto none = hvd::timingStatsOf ({});
        CHECK (none.count == 0 && none.medianMs == 0.0f && none.withinPercent == 0.0f);
    }

    // 템포 120(박 하나 0.5초), 0초가 첫 마디의 첫 박인 격자
    const hvd::TempoMap map (120.0, 0.0);

    // 친 것: 박에 정확히 / 16분음표 자리보다 20ms 늦게 / 30ms 빠르게 / 절반 속도로 틀고 곡의 시간으로 40ms 늦게(실제로는 80ms)
    std::vector<hvd::PracticeHit> hits;
    hits.push_back ({ 2.0, hvd::DrumPart::kick, 1.0f });
    hits.push_back ({ 2.52, hvd::DrumPart::snare, 1.0f });
    hits.push_back ({ 3.095, hvd::DrumPart::hihat, 1.0f });
    hits.push_back ({ 4.04, hvd::DrumPart::kick, 0.5f });
    hits.push_back ({ 4.51, hvd::DrumPart::tomMid, 1.0f });
    hits.push_back ({ 4.99, hvd::DrumPart::tomFloor, 1.0f });

    const auto report = hvd::analysePractice (hits, map, 4, 1);
    CHECK (report.gridPerBeat == 4 && report.offsetsMs.size() == hits.size());

    if (report.offsetsMs.size() == hits.size())
    {
        CHECK (isNear (report.offsetsMs[0], 0.0f, 0.01f) && isNear (report.offsetsMs[1], 20.0f, 0.01f));
        CHECK (isNear (report.offsetsMs[2], -30.0f, 0.01f) && isNear (report.offsetsMs[3], 80.0f, 0.01f));
        CHECK (isNear (report.offsetsMs[4], 10.0f, 0.01f) && isNear (report.offsetsMs[5], -10.0f, 0.01f));
    }

    CHECK (report.all.count == 6);
    CHECK (report.groups[static_cast<std::size_t> (hvd::PracticeGroup::kick)].count == 2);
    CHECK (report.groups[static_cast<std::size_t> (hvd::PracticeGroup::snare)].count == 1);
    CHECK (report.groups[static_cast<std::size_t> (hvd::PracticeGroup::hihat)].count == 1);
    CHECK (report.groups[static_cast<std::size_t> (hvd::PracticeGroup::ride)].count == 0);

    // 탐 셋은 한 무리로 센다
    const auto& toms = report.groups[static_cast<std::size_t> (hvd::PracticeGroup::toms)];
    CHECK (toms.count == 2 && isNear (toms.medianMs, 0.0f, 0.01f));

    // 곡의 흐름: 한 마디(2초)씩. 2~4초에 셋, 4~6초에 셋. 4.99초의 타격은 5.0초 자리에 가장 가깝지만 구간은 친 시각으로 정한다.
    CHECK (report.sections.size() == 2);

    if (report.sections.size() == 2)
    {
        CHECK (isNear (static_cast<float> (report.sections[0].startSeconds), 2.0f) && isNear (static_cast<float> (report.sections[0].endSeconds), 4.0f));
        CHECK (report.sections[0].stats.count == 3 && isNear (report.sections[0].stats.medianMs, 0.0f, 0.01f));
        CHECK (isNear (static_cast<float> (report.sections[1].startSeconds), 4.0f) && report.sections[1].stats.count == 3);
        CHECK (isNear (report.sections[1].stats.medianMs, 10.0f, 0.01f));
    }

    // 첫 박이 0초가 아닌 격자: 구간은 첫 박부터 센다. 그 앞에서 친 것은 앞 구간(음수 박)에 든다.
    {
        const hvd::TempoMap late (120.0, 1.0);
        const auto shifted = hvd::analysePractice ({ { 0.5, hvd::DrumPart::kick, 1.0f }, { 1.0, hvd::DrumPart::kick, 1.0f }, { 3.02, hvd::DrumPart::snare, 1.0f } }, late, 4, 1);
        CHECK (shifted.sections.size() == 3);

        if (shifted.sections.size() == 3)
        {
            CHECK (isNear (static_cast<float> (shifted.sections[0].startSeconds), -1.0f) && isNear (static_cast<float> (shifted.sections[1].startSeconds), 1.0f));
            CHECK (isNear (static_cast<float> (shifted.sections[2].startSeconds), 3.0f) && isNear (shifted.sections[2].stats.medianMs, 20.0f, 0.01f));
        }
    }

    // 셋잇단 느낌의 곡은 박을 셋으로 나눠 본다: 박의 1/3 자리에 친 것은 벗어난 것이 아니다.
    const auto swung = hvd::analysePractice ({ { 3.0 + 0.5 / 3.0, hvd::DrumPart::hihat, 1.0f } }, map, 3);
    CHECK (swung.gridPerBeat == 3 && swung.offsetsMs.size() == 1 && isNear (swung.offsetsMs[0], 0.0f, 0.01f));

    // 격자가 없으면 잴 수 없다
    CHECK (hvd::analysePractice (hits, hvd::TempoMap()).offsetsMs.empty());
}

void testTempoMap()
{
    // 격자가 없는 것
    const hvd::TempoMap none;
    CHECK (! none.isValid() && none.beatAt (3.0) == 0.0 && none.secondsAt (2.0) == 0.0 && none.bpmAt (1.0) == 0.0);
    CHECK (! hvd::TempoMap (0.0, 1.0).isValid());

    // 템포가 일정한 격자: 150 BPM(박 하나 0.4초), 2초가 박 0
    const hvd::TempoMap steady (150.0, 2.0);
    CHECK (steady.isValid() && steady.beatsPerBar == 4);
    CHECK (isNear (static_cast<float> (steady.beatAt (2.0)), 0.0f) && isNear (static_cast<float> (steady.beatAt (4.0)), 5.0f));
    CHECK (isNear (static_cast<float> (steady.beatAt (0.0)), -5.0f));    // 첫 박 앞은 음수 박
    CHECK (isNear (static_cast<float> (steady.secondsAt (10.0)), 6.0f) && isNear (static_cast<float> (steady.secondsAt (-2.5)), 1.0f));
    CHECK (isNear (static_cast<float> (steady.beatSecondsAt (100.0)), 0.4f) && isNear (static_cast<float> (steady.bpmAt (-5.0)), 150.0f));

    // 템포가 바뀌는 격자: 1초부터 120 BPM, 5초(박 8)부터 60 BPM. 순서를 섞어 주어도 시각 순으로 쓴다. 템포가 0인 것은 버린다.
    hvd::TempoMap changing;
    changing.setAnchors ({ { 5.0, 8.0, 60.0 }, { 1.0, 0.0, 120.0 }, { 3.0, 4.0, 0.0 } });
    CHECK (changing.getAnchors().size() == 2 && changing.getAnchors().front().seconds == 1.0);
    CHECK (isNear (static_cast<float> (changing.beatAt (3.0)), 4.0f) && isNear (static_cast<float> (changing.beatAt (7.0)), 10.0f));
    CHECK (isNear (static_cast<float> (changing.secondsAt (4.0)), 3.0f) && isNear (static_cast<float> (changing.secondsAt (10.0)), 7.0f));
    CHECK (isNear (static_cast<float> (changing.beatSecondsAt (2.0)), 0.5f) && isNear (static_cast<float> (changing.beatSecondsAt (6.0)), 1.0f));

    // 시각과 박을 오가도 제자리
    for (const auto seconds : { -2.0, 0.3, 1.0, 4.999, 5.0, 12.25 })
        CHECK (isNear (static_cast<float> (changing.secondsAt (changing.beatAt (seconds))), static_cast<float> (seconds), 1.0e-4f));
}

/** 박자 찾기 검사에 쓰는 연주: 8비트(또는 16비트, 셔플) 패턴을 조금씩 어긋나게 친 것. */
std::vector<hvd::TempoFitHit> makePlayedGroove (double bpm, double firstBeat, int bars, double jitterMs, int style)
{
    using hvd::DrumPart;
    std::vector<hvd::TempoFitHit> hits;
    const auto beat = 60.0 / bpm;
    std::uint32_t state = 0x1234567u + static_cast<std::uint32_t> (bpm * 100.0) + static_cast<std::uint32_t> (style);

    // 어긋남: -1 ~ 1 사이 값 셋을 더해 종 모양에 가깝게
    const auto wobble = [&state, jitterMs]
    {
        auto sum = 0.0;

        for (int i = 0; i < 3; ++i)
        {
            state = state * 1664525u + 1013904223u;
            sum += static_cast<double> (state >> 8) / 8388608.0 - 1.0;
        }

        return sum / 3.0 * jitterMs * 0.001 * 1.7;
    };

    const auto add = [&] (int bar, double beats, DrumPart part) { hits.push_back ({ firstBeat + (bar * 4 + beats) * beat + wobble(), part }); };

    for (int bar = 0; bar < bars; ++bar)
    {
        if (style == 2)
        {
            // 셔플: 하이햇이 박과 박의 2/3 자리
            for (int i = 0; i < 4; ++i)
            {
                add (bar, i, DrumPart::hihat);
                add (bar, i + 2.0 / 3.0, DrumPart::hihat);
            }
        }
        else
        {
            // 하이햇: 8분음표(style 0) 또는 16분음표(style 1)
            const auto step = style == 1 ? 0.25 : 0.5;

            for (auto at = 0.0; at < 3.999; at += step)
                add (bar, at, bar % 4 == 0 && at == 0.0 ? DrumPart::crash : DrumPart::hihat);
        }

        add (bar, 0.0, DrumPart::kick);
        add (bar, 2.0, DrumPart::kick);
        add (bar, 1.0, DrumPart::snare);
        add (bar, 3.0, DrumPart::snare);

        if (style != 2 && bar % 2 == 1)
            add (bar, 2.5, DrumPart::kick);

        if (style != 2 && bar % 4 == 3)
        {
            add (bar, 3.25, DrumPart::snare);
            add (bar, 3.5, DrumPart::tomHigh);
            add (bar, 3.75, DrumPart::tomFloor);
        }
    }

    return hits;
}

void testTempoFit()
{
    // 마디의 첫 박이 expected와 같은 자리인지 (한 마디 = 네 박을 법으로)
    const auto sameBarPhase = [] (const hvd::TempoFit& fit, double expected, double toleranceSeconds)
    {
        const auto bar = fit.map.beatSecondsAt (0.0) * 4.0;
        const auto apart = std::remainder (fit.map.secondsAt (0.0) - expected, bar);
        return std::abs (apart) <= toleranceSeconds;
    };

    // 130 BPM 8비트를 15ms쯤 어긋나게 64마디. 곡은 5.2155초에서 시작한다.
    {
        const auto fit = hvd::fitTempo (makePlayedGroove (130.0, 5.2155, 64, 15.0, 0));
        CHECK (fit.found && fit.division == 4);
        CHECK (isNear (static_cast<float> (fit.map.bpmAt (0.0)), 130.0f, 0.02f));
        CHECK (sameBarPhase (fit, 5.2155, 0.006));
        CHECK (fit.map.secondsAt (0.0) >= 0.0 && fit.map.secondsAt (0.0) < 4.0 * 60.0 / 130.0);    // 0초 이후의 첫 마디
        CHECK (fit.strength > 0.5 && fit.medianAbsMs < 12.0);
    }

    // 빠른 16비트(195 BPM), 정수가 아닌 템포(128.4), 느린 곡(84)
    {
        const auto fast = hvd::fitTempo (makePlayedGroove (195.0, 1.0, 96, 12.0, 1));
        CHECK (fast.found && fast.division == 4 && isNear (static_cast<float> (fast.map.bpmAt (0.0)), 195.0f, 0.03f));
        CHECK (sameBarPhase (fast, 1.0, 0.006));

        const auto odd = hvd::fitTempo (makePlayedGroove (128.4, 0.3, 64, 15.0, 0));
        CHECK (odd.found && isNear (static_cast<float> (odd.map.bpmAt (0.0)), 128.4f, 0.03f));    // 정수로 당기지 않는다

        const auto slow = hvd::fitTempo (makePlayedGroove (84.0, 2.0, 48, 18.0, 1));
        CHECK (slow.found && isNear (static_cast<float> (slow.map.bpmAt (0.0)), 84.0f, 0.03f) && sameBarPhase (slow, 2.0, 0.008));
    }

    // 셔플: 박을 셋으로 나눈다
    {
        const auto fit = hvd::fitTempo (makePlayedGroove (100.0, 0.5, 48, 12.0, 2));
        CHECK (fit.found && fit.division == 3 && isNear (static_cast<float> (fit.map.bpmAt (0.0)), 100.0f, 0.03f));
        CHECK (sameBarPhase (fit, 0.5, 0.008));
    }

    // 알고 있는 템포가 격자와 맞으면 두 배·절반 가운데 그쪽을 고른다. 맞지 않는 값은 무시한다.
    {
        const auto hits = makePlayedGroove (100.0, 0.0, 48, 12.0, 0);
        hvd::TempoFitOptions options;

        options.hintBpm = 200.0;
        CHECK (isNear (static_cast<float> (hvd::fitTempo (hits, options).map.bpmAt (0.0)), 200.0f, 0.05f));

        options.hintBpm = 50.0;
        CHECK (isNear (static_cast<float> (hvd::fitTempo (hits, options).map.bpmAt (0.0)), 50.0f, 0.02f));

        options.hintBpm = 137.0;
        CHECK (isNear (static_cast<float> (hvd::fitTempo (hits, options).map.bpmAt (0.0)), 100.0f, 0.03f));
    }

    // 시각을 통째로 옮겨도(곡 없이 쳐서 엔진 시계로 잰 것) 템포는 같다
    {
        auto hits = makePlayedGroove (142.0, 0.0, 48, 15.0, 0);

        for (auto& hit : hits)
            hit.seconds += 7234.56;

        const auto fit = hvd::fitTempo (hits);
        CHECK (fit.found && isNear (static_cast<float> (fit.map.bpmAt (0.0)), 142.0f, 0.03f));
        CHECK (sameBarPhase (fit, 7234.56, 0.006));
    }

    // 찾지 못하는 것: 타격이 너무 적다, 너무 짧다, 아무렇게나 쳤다
    {
        CHECK (! hvd::fitTempo ({}).found);
        CHECK (! hvd::fitTempo (makePlayedGroove (120.0, 0.0, 1, 5.0, 0)).found);

        std::vector<hvd::TempoFitHit> scattered;
        std::uint32_t state = 99u;

        for (int i = 0; i < 400; ++i)
        {
            state = state * 1664525u + 1013904223u;
            scattered.push_back ({ static_cast<double> (state >> 8) / 16777216.0 * 120.0, hvd::DrumPart::snare });
        }

        CHECK (! hvd::fitTempo (scattered).found);
    }
}

/** 박자 찾기 검사에 쓰는 연주를 박 격자(truth) 위에 만든다: 박 번호로 적은 패턴을 그 격자의 시각에 놓고 흔든다. */
struct PlayedOnGrid
{
    PlayedOnGrid (hvd::TempoMap truthToUse, double jitterMs, std::uint32_t seed)
        : truth (std::move (truthToUse)), jitterSeconds (jitterMs * 0.001), state (seed)
    {
    }

    /** 평균 0, 표준편차 1인 값: 고른 난수 넷을 더해 종 모양에 가깝게. */
    double scatter()
    {
        auto sum = 0.0;

        for (int i = 0; i < 4; ++i)
        {
            state = state * 1664525u + 1013904223u;
            sum += static_cast<double> (state >> 8) / 16777216.0 - 0.5;
        }

        return sum * 1.7320508;    // 넷을 더한 것의 표준편차는 √(4/12)
    }

    void add (double beat, hvd::DrumPart part)
    {
        hits.push_back ({ truth.secondsAt (beat) + leanSeconds + jitterSeconds * scatter(), part });
    }

    hvd::TempoMap truth;
    double jitterSeconds;          // 치는 때의 흔들림 (표준편차)
    double leanSeconds = 0.0;      // 연주자가 그만큼 늦게 친다 (음수면 일찍)
    std::uint32_t state;
    std::vector<hvd::TempoFitHit> hits;
};

/** 네 박 마디 하나를 친다. firstBeat는 그 마디의 첫 박, bar는 몇째 마디인지 (네 마디마다 크래시로 시작하고 필인으로 끝난다).
    style: 0 8비트, 1 16비트, 2 킥이 박마다(하이햇은 엇박), 3 하프타임, 4 엇박 킥과 4분음표 라이드, 5 셔플. */
void playBarInFour (PlayedOnGrid& played, double firstBeat, int bar, int style)
{
    using hvd::DrumPart;
    const auto add = [&] (double beats, DrumPart part) { played.add (firstBeat + beats, part); };
    const auto opening = bar % 4 == 0, closing = bar % 4 == 3;
    const auto until = closing ? 2.999 : 3.999;    // 필인이 있는 마디는 넷째 박의 심벌을 뺀다

    if (opening)
        add (0.0, DrumPart::crash);

    switch (style)
    {
        case 0:
        case 3:
            for (auto at = opening ? 0.5 : 0.0; at < until; at += 0.5)
                add (at, DrumPart::hihat);
            break;

        case 1:
            for (auto at = opening ? 0.25 : 0.0; at < until; at += 0.25)
                add (at, DrumPart::hihat);
            break;

        case 2:
            for (auto at = 0.5; at < until; at += 1.0)
                add (at, DrumPart::hihat);
            break;

        case 4:
            for (auto at = opening ? 1.0 : 0.0; at < until; at += 1.0)
                add (at, DrumPart::ride);
            break;

        default:
            for (int beat = 0; beat < (closing ? 3 : 4); ++beat)
            {
                if (! (opening && beat == 0))
                    add (beat, DrumPart::hihat);

                add (beat + 2.0 / 3.0, DrumPart::hihat);
            }
            break;
    }

    switch (style)
    {
        case 0:
            add (0.0, DrumPart::kick);
            add (2.0, DrumPart::kick);
            add (1.0, DrumPart::snare);

            if (bar % 2 == 1)
                add (2.5, DrumPart::kick);
            break;

        case 1:
            add (0.0, DrumPart::kick);
            add (1.75, DrumPart::kick);
            add (2.0, DrumPart::kick);
            add (1.0, DrumPart::snare);
            break;

        case 2:
            for (int beat = 0; beat < 3; ++beat)
                add (beat, DrumPart::kick);

            add (1.0, DrumPart::snare);
            break;

        case 3:
            add (0.0, DrumPart::kick);
            add (2.0, DrumPart::snare);

            if (bar % 2 == 1)
                add (1.5, DrumPart::kick);
            break;

        case 4:
            add (0.0, DrumPart::kick);
            add (0.75, DrumPart::kick);
            add (2.5, DrumPart::kick);
            add (1.0, DrumPart::snare);
            break;

        default:
            add (0.0, DrumPart::kick);
            add (2.0, DrumPart::kick);
            add (1.0, DrumPart::snare);

            if (bar % 2 == 1)
                add (1.0 + 2.0 / 3.0, DrumPart::kick);
            break;
    }

    // 넷째 박: 스네어(하프타임이 아니면)와 킥(박마다 치는 패턴), 또는 필인
    if (closing && style == 5)
    {
        add (3.0, DrumPart::snare);
        add (3.0 + 1.0 / 3.0, DrumPart::tomHigh);
        add (3.0 + 2.0 / 3.0, DrumPart::tomFloor);
    }
    else if (closing)
    {
        add (3.0, DrumPart::snare);
        add (3.25, DrumPart::snare);
        add (3.5, DrumPart::tomHigh);
        add (3.75, DrumPart::tomFloor);
    }
    else
    {
        if (style != 3)
            add (3.0, DrumPart::snare);

        if (style == 2)
            add (3.0, DrumPart::kick);
    }
}

/** 세 박 마디 하나를 친다. style: 0 왈츠(킥 1, 스네어 2·3), 1 킥 1과 2의 엇박·스네어 3, 2 4분음표 라이드에 킥 1·스네어 3,
    3 16분음표 하이햇에 킥 1·스네어 2·킥 3. */
void playBarInThree (PlayedOnGrid& played, double firstBeat, int bar, int style)
{
    using hvd::DrumPart;
    const auto add = [&] (double beats, DrumPart part) { played.add (firstBeat + beats, part); };
    const auto opening = bar % 4 == 0, closing = bar % 4 == 3;
    const auto until = closing ? 1.999 : 2.999;
    const auto step = style == 2 ? 1.0 : style == 3 ? 0.25 : 0.5;

    if (opening)
        add (0.0, DrumPart::crash);

    for (auto at = opening ? step : 0.0; at < until; at += step)
        add (at, style == 2 ? DrumPart::ride : DrumPart::hihat);

    add (0.0, DrumPart::kick);

    if (style == 0 || style == 3)
        add (1.0, DrumPart::snare);

    if (style == 1)
        add (1.5, DrumPart::kick);

    if (closing)
    {
        // 필인: 셋째 박을 16분음표로
        add (2.0, DrumPart::snare);
        add (2.25, DrumPart::snare);
        add (2.5, DrumPart::tomHigh);
        add (2.75, DrumPart::tomFloor);
    }
    else
    {
        add (2.0, style == 3 ? DrumPart::kick : DrumPart::snare);
    }
}

/** 찾은 격자의 박이 참값에서 얼마나 벗어나는지. */
struct GridError
{
    double worstMs = 0.0, rmsMs = 0.0;
    bool sameBars = true;    // 참값의 마디줄이 찾은 격자에서도 마디줄이다
};

/** truth의 박마다(firstBeat ~ lastBeat) 그 시각을 찾은 격자의 박 번호로 바꿔, 가장 가까운 박까지의 거리를 잰다.
    찾은 격자의 박이 참값의 박과 같은 길이일 때 쓴다 (두 배·절반으로 찾았으면 엇박이 크게 벗어난 것으로 나온다). */
GridError measureGrid (const hvd::TempoMap& found, const hvd::TempoMap& truth, int firstBeat, int lastBeat)
{
    GridError error;
    auto squares = 0.0;

    for (int beat = firstBeat; beat <= lastBeat; ++beat)
    {
        const auto seconds = truth.secondsAt (beat);
        const auto place = found.beatAt (seconds);
        const auto apart = std::abs (place - std::round (place)) * found.beatSecondsAt (seconds) * 1000.0;

        error.worstMs = std::max (error.worstMs, apart);
        squares += apart * apart;

        if (beat % truth.beatsPerBar == 0)
        {
            const auto number = static_cast<long long> (std::llround (place));
            error.sameBars = error.sameBars && found.beatsPerBar == truth.beatsPerBar && ((number % found.beatsPerBar) + found.beatsPerBar) % found.beatsPerBar == 0;
        }
    }

    error.rmsMs = std::sqrt (squares / std::max (1, lastBeat - firstBeat + 1));
    return error;
}

std::string describeFit (const hvd::TempoFit& fit, const GridError& error)
{
    char text[200];
    const auto& anchors = fit.map.getAnchors();
    auto slowest = fit.map.bpmAt (0.0), fastest = slowest;

    for (const auto& anchor : anchors)
    {
        slowest = std::min (slowest, anchor.bpm);
        fastest = std::max (fastest, anchor.bpm);
    }

    std::snprintf (text, sizeof (text), "%d/4, %d cells a beat, %d anchors %.2f ~ %.2f BPM, beats off by %.1f ms at worst (rms %.1f), median %.1f ms",
                   fit.map.beatsPerBar, fit.division, static_cast<int> (anchors.size()), slowest, fastest, error.worstMs, error.rmsMs, fit.medianAbsMs);
    return text;
}

void testTempoFitMeter()
{
    // 세 박 마디: 패턴 넷을 템포 셋으로, 18ms쯤 흔들어 60마디. 마디의 박 수, 템포, 마디줄을 모두 찾아야 한다.
    for (int style = 0; style < 4; ++style)
    {
        for (const auto bpm : { 96.0, 132.0, 168.0 })
        {
            hvd::TempoMap truth (bpm, 0.8);
            truth.beatsPerBar = 3;
            PlayedOnGrid played (truth, 18.0, 500u + static_cast<std::uint32_t> (style * 10) + static_cast<std::uint32_t> (bpm));

            for (int bar = 0; bar < 60; ++bar)
                playBarInThree (played, bar * 3.0, bar, style);

            const auto fit = hvd::fitTempo (played.hits);
            const auto error = measureGrid (fit.map, truth, 0, 180);

            CHECK (fit.found && fit.map.beatsPerBar == 3 && fit.division == 4 && fit.map.getAnchors().size() == 1);
            CHECK (isNear (static_cast<float> (fit.map.bpmAt (0.0)), static_cast<float> (bpm), 0.05f));
            CHECK (error.sameBars && error.worstMs < 8.0);

            if (bpm == 132.0)
                measure ("tempo fit, 3/4 style " + std::to_string (style) + " at 132 BPM: " + describeFit (fit, error));
        }
    }

    // 네 박 마디는 세 박으로 읽히지 않는다: 패턴 여섯을 템포 셋으로.
    for (int style = 0; style < 6; ++style)
    {
        for (const auto bpm : { 92.0, 126.0, 174.0 })
        {
            hvd::TempoMap truth (bpm, 1.3);
            PlayedOnGrid played (truth, 20.0, 900u + static_cast<std::uint32_t> (style * 10) + static_cast<std::uint32_t> (bpm));

            for (int bar = 0; bar < 64; ++bar)
                playBarInFour (played, bar * 4.0, bar, style);

            const auto fit = hvd::fitTempo (played.hits);
            CHECK (fit.found && fit.map.beatsPerBar == 4);
            CHECK (fit.division == (style == 5 ? 3 : 4) || (style == 5 && bpm > 150.0));    // 빠른 셔플은 셋잇단 자리가 흔들림에 묻힌다 (전부터 그렇다)

            // 하프타임과 킥이 박마다 오는 패턴은 박이 두 배·절반으로 읽힐 수 있다 (전부터 그렇다). 나머지는 템포와 마디줄까지 본다.
            if (style != 2 && style != 3)
            {
                const auto error = measureGrid (fit.map, truth, 0, 256);
                CHECK (isNear (static_cast<float> (fit.map.bpmAt (0.0)), static_cast<float> (bpm), 0.05f));
                CHECK (error.sameBars && error.worstMs < 8.0);
            }
        }
    }

    // 알고 있는 템포가 엉뚱한 박을 가리킬 때: 170 BPM의 8비트(칸은 8분음표)에 113.33 BPM(칸 셋이 한 박)을 주면,
    // 그 박에는 아무것도 모이지 않고 칸 둘의 박에는 킥·스네어가 모이므로 따르지 않는다.
    {
        hvd::TempoMap truth (170.0, 1.3);
        PlayedOnGrid played (truth, 18.0, 4141u);

        for (int bar = 0; bar < 64; ++bar)
            playBarInFour (played, bar * 4.0, bar, 0);

        hvd::TempoFitOptions options;
        options.hintBpm = 170.0 * 2.0 / 3.0;
        const auto fit = hvd::fitTempo (played.hits, options);
        const auto error = measureGrid (fit.map, truth, 0, 256);
        CHECK (fit.found && fit.division == 4 && fit.map.beatsPerBar == 4 && isNear (static_cast<float> (fit.map.bpmAt (0.0)), 170.0f, 0.05f));
        CHECK (error.sameBars && error.worstMs < 8.0);

        // 셔플은 칸 셋이 한 박이 맞다: 그 템포를 주면 그대로 따른다.
        hvd::TempoMap swung (126.0, 0.7);
        PlayedOnGrid shuffled (swung, 18.0, 4142u);

        for (int bar = 0; bar < 64; ++bar)
            playBarInFour (shuffled, bar * 4.0, bar, 5);

        options.hintBpm = 126.0;
        const auto swing = hvd::fitTempo (shuffled.hits, options);
        CHECK (swing.found && swing.division == 3 && swing.map.beatsPerBar == 4 && isNear (static_cast<float> (swing.map.bpmAt (0.0)), 126.0f, 0.05f));
    }

    // 짧게 친 것 (100 BPM으로 16박: 킥과 스네어가 박마다 번갈아, 8분음표 하이햇. 받아 적기의 자체 검사와 같은 타격):
    // 알고 있는 템포 100을 주면 따른다. 킥과 스네어가 여덟 개씩뿐이어도 박마다 모여 있으므로 주지 않아도 100이다.
    {
        std::vector<hvd::TempoFitHit> hits;

        for (int i = 0; i < 16; ++i)
        {
            const auto t = 2.4 + i * 0.6 + (i % 3 == 0 ? 0.006 : -0.004);
            hits.push_back ({ t, i % 2 == 0 ? hvd::DrumPart::kick : hvd::DrumPart::snare });
            hits.push_back ({ t + 0.002, hvd::DrumPart::hihat });
            hits.push_back ({ t + 0.3, hvd::DrumPart::hihat });

            if (i == 0)
                hits.push_back ({ t + 0.001, hvd::DrumPart::crash });
        }

        hvd::TempoFitOptions options;
        options.hintBpm = 100.0;

        for (const auto& fit : { hvd::fitTempo (hits, options), hvd::fitTempo (hits) })
        {
            CHECK (fit.found && fit.map.beatsPerBar == 4 && fit.division == 4 && fit.map.getAnchors().size() == 1);
            CHECK (isNear (static_cast<float> (fit.map.bpmAt (0.0)), 100.0f, 0.05f));

            // 박 0은 0초 이후의 첫 마디줄이다: 킥(짝수 박)이 마디의 첫 박에 온다
            const auto firstKick = fit.map.beatAt (2.4);
            CHECK (std::abs (firstKick - std::round (firstKick)) < 0.05 && static_cast<int> (std::lround (firstKick)) % 2 == 0);
        }
    }

    // 흔한 록 패턴 (킥 1·3, 스네어 2·4, 8분음표 하이햇)은 알고 있는 템포 없이도 80 ~ 180 BPM에서 두 배·절반으로 읽히지 않는다.
    for (const auto bpm : { 80.0, 90.0, 100.0, 110.0, 120.0, 130.0, 140.0, 150.0, 160.0, 170.0, 180.0 })
    {
        hvd::TempoMap truth (bpm, 0.9);
        PlayedOnGrid played (truth, 20.0, 2600u + static_cast<std::uint32_t> (bpm));

        for (int bar = 0; bar < 48; ++bar)
            playBarInFour (played, bar * 4.0, bar, 0);

        const auto fit = hvd::fitTempo (played.hits);
        const auto error = measureGrid (fit.map, truth, 0, 192);
        CHECK (fit.found && fit.map.beatsPerBar == 4 && fit.division == 4 && isNear (static_cast<float> (fit.map.bpmAt (0.0)), static_cast<float> (bpm), 0.05f));
        CHECK (error.sameBars && error.worstMs < 8.0);

        // 크래시와 필인이 없는 맨 패턴으로 열두 마디만 쳐도 (킥 24, 스네어 24)
        PlayedOnGrid brief (truth, 20.0, 2700u + static_cast<std::uint32_t> (bpm));

        for (int bar = 0; bar < 12; ++bar)
        {
            for (int eighth = 0; eighth < 8; ++eighth)
                brief.add (bar * 4.0 + eighth * 0.5, hvd::DrumPart::hihat);

            for (int beat = 0; beat < 4; ++beat)
                brief.add (bar * 4.0 + beat, beat % 2 == 0 ? hvd::DrumPart::kick : hvd::DrumPart::snare);
        }

        // (짧아서 템포의 끝자리는 조금 다를 수 있다)
        const auto short12 = hvd::fitTempo (brief.hits);
        CHECK (short12.found && short12.map.beatsPerBar == 4 && isNear (static_cast<float> (short12.map.bpmAt (0.0)), static_cast<float> (bpm), 0.5f));
    }

    // 6/8 느낌 (점4분음표 박에 8분음표 셋, 킥이 첫 박·스네어가 둘째 박): 세 박이 아니라 점4분음표가 박인 네 박 마디,
    // 박을 셋으로 나눈 것으로 나온다 (6/8 두 마디가 한 마디).
    {
        hvd::TempoMap truth (88.0, 0.5);    // 박 = 점4분음표
        PlayedOnGrid played (truth, 18.0, 4242u);

        for (int bar = 0; bar < 96; ++bar)
        {
            const auto at = bar * 2.0;

            for (int eighth = 0; eighth < 6; ++eighth)
                played.add (at + eighth / 3.0, bar % 8 == 0 && eighth == 0 ? hvd::DrumPart::crash : hvd::DrumPart::hihat);

            played.add (at, hvd::DrumPart::kick);
            played.add (at + 1.0, hvd::DrumPart::snare);

            if (bar % 2 == 1)
                played.add (at + 2.0 / 3.0, hvd::DrumPart::kick);
        }

        const auto fit = hvd::fitTempo (played.hits);
        const auto error = measureGrid (fit.map, truth, 0, 190);
        CHECK (fit.found && fit.map.beatsPerBar == 4 && fit.division == 3);
        CHECK (isNear (static_cast<float> (fit.map.bpmAt (0.0)), 88.0f, 0.05f) && error.worstMs < 8.0);
        measure ("tempo fit, 6/8 at a dotted quarter of 88: " + describeFit (fit, error));
    }
}

/** 박마다 템포가 다른 박 격자를 만든다: bpmOfBeat(박 번호)가 그 박의 템포다. */
template <typename BpmOfBeat>
hvd::TempoMap makeTempoCurve (double firstBeatSeconds, int numBeats, BpmOfBeat&& bpmOfBeat)
{
    std::vector<hvd::TempoAnchor> anchors;
    auto seconds = firstBeatSeconds;

    for (int beat = 0; beat < numBeats; ++beat)
    {
        const double bpm = bpmOfBeat (beat);
        anchors.push_back ({ seconds, static_cast<double> (beat), bpm });
        seconds += 60.0 / bpm;
    }

    hvd::TempoMap map;
    map.setAnchors (std::move (anchors));
    return map;
}

void testTempoFitChanges()
{
    hvd::TempoFitOptions following;
    following.followTempoChanges = true;

    const auto playFour = [] (PlayedOnGrid& played, int numBars, int style)
    {
        for (int bar = 0; bar < numBars; ++bar)
            playBarInFour (played, bar * 4.0, bar, style);
    };

    // 1. 템포가 일정한 곡은 따라가기를 켜도 똑같다: 기준점 하나, 같은 템포와 첫 박.
    for (int style = 0; style < 6; ++style)
    {
        for (const auto bpm : { 92.0, 126.0, 174.0 })
        {
            PlayedOnGrid played (hvd::TempoMap (bpm, 1.3), 20.0, 300u + static_cast<std::uint32_t> (style * 10) + static_cast<std::uint32_t> (bpm));
            playFour (played, 64, style);

            const auto steady = hvd::fitTempo (played.hits), followed = hvd::fitTempo (played.hits, following);
            CHECK (followed.found && followed.map.getAnchors().size() == 1);
            CHECK (followed.map.bpmAt (0.0) == steady.map.bpmAt (0.0) && followed.map.secondsAt (0.0) == steady.map.secondsAt (0.0)
                       && followed.division == steady.division && followed.medianAbsMs == steady.medianAbsMs);
        }
    }

    // 세 박 마디도
    for (int style = 0; style < 4; ++style)
    {
        hvd::TempoMap truth (132.0, 0.8);
        truth.beatsPerBar = 3;
        PlayedOnGrid played (truth, 20.0, 700u + static_cast<std::uint32_t> (style));

        for (int bar = 0; bar < 60; ++bar)
            playBarInThree (played, bar * 3.0, bar, style);

        const auto steady = hvd::fitTempo (played.hits), followed = hvd::fitTempo (played.hits, following);
        CHECK (followed.map.getAnchors().size() == 1 && followed.map.beatsPerBar == 3);
        CHECK (followed.map.bpmAt (0.0) == steady.map.bpmAt (0.0) && followed.map.secondsAt (0.0) == steady.map.secondsAt (0.0));
    }

    // 2. 연주자가 잠깐 빨라지거나 늦어진 것은 템포가 바뀐 것이 아니다.
    {
        // 여덟 마디(24 ~ 31)를 30ms 늦게 쳤다
        PlayedOnGrid late (hvd::TempoMap (128.0, 2.0), 18.0, 77u);

        for (int bar = 0; bar < 64; ++bar)
        {
            late.leanSeconds = bar >= 24 && bar < 32 ? 0.030 : 0.0;
            playBarInFour (late, bar * 4.0, bar, 0);
        }

        // 치우침이 40마디를 주기로 ±15ms 출렁인다
        PlayedOnGrid swaying (hvd::TempoMap (140.0, 0.4), 18.0, 78u);

        for (int bar = 0; bar < 80; ++bar)
        {
            swaying.leanSeconds = 0.015 * std::sin (bar * 6.283185307 / 40.0);
            playBarInFour (swaying, bar * 4.0, bar, 1);
        }

        // 두 마디에 걸쳐 50ms까지 빨라졌다가 두 마디에 걸쳐 돌아왔다
        PlayedOnGrid rushing (hvd::TempoMap (110.0, 1.0), 18.0, 79u);

        for (int bar = 0; bar < 48; ++bar)
        {
            rushing.leanSeconds = bar >= 20 && bar < 24 ? -0.050 * (1.0 - std::abs (bar - 21.5) / 2.0) : 0.0;
            playBarInFour (rushing, bar * 4.0, bar, 0);
        }

        for (const auto* played : { &late, &swaying, &rushing })
        {
            const auto steady = hvd::fitTempo (played->hits), followed = hvd::fitTempo (played->hits, following);
            CHECK (followed.found && followed.map.getAnchors().size() == 1);
            CHECK (followed.map.bpmAt (0.0) == steady.map.bpmAt (0.0) && followed.map.secondsAt (0.0) == steady.map.secondsAt (0.0));
        }
    }

    // 3. 중간에 템포가 바뀌는 곡: 120 BPM 32마디, 그 마디줄에서 100 BPM으로 32마디.
    {
        hvd::TempoMap truth;
        truth.setAnchors ({ { 1.0, 0.0, 120.0 }, { 65.0, 128.0, 100.0 } });
        PlayedOnGrid played (truth, 20.0, 1201u);
        playFour (played, 64, 0);

        const auto fit = hvd::fitTempo (played.hits, following);
        const auto error = measureGrid (fit.map, truth, 0, 256);
        const auto& anchors = fit.map.getAnchors();
        measure ("tempo fit, 120 to 100 BPM at bar 33: " + describeFit (fit, error));

        CHECK (fit.found && anchors.size() == 2 && fit.map.beatsPerBar == 4);
        CHECK (isNear (static_cast<float> (fit.map.bpmAt (30.0)), 120.0f, 0.1f) && isNear (static_cast<float> (fit.map.bpmAt (100.0)), 100.0f, 0.1f));
        CHECK (anchors.size() == 2 && std::abs (anchors[1].seconds - 65.0) < 0.015 && std::fmod (anchors[1].beat, 4.0) == 0.0);    // 마디줄에서 바뀐다
        CHECK (error.sameBars && error.worstMs < 15.0);

        // 꺼 두면 템포 하나다 (긴 쪽의 것)
        const auto steady = hvd::fitTempo (played.hits);
        CHECK (steady.map.getAnchors().size() <= 1);
    }

    // 짧은 앞부분이 다른 템포: 150 BPM 20마디, 165 BPM 60마디. 그리고 가운데만 다른 곡: 126, 108, 126 BPM.
    {
        hvd::TempoMap truth;
        truth.setAnchors ({ { 0.7, 0.0, 150.0 }, { 0.7 + 80.0 * 0.4, 80.0, 165.0 } });
        PlayedOnGrid played (truth, 20.0, 1202u);
        playFour (played, 80, 1);

        const auto fit = hvd::fitTempo (played.hits, following);
        const auto error = measureGrid (fit.map, truth, 0, 320);
        measure ("tempo fit, 150 to 165 BPM at bar 21: " + describeFit (fit, error));
        CHECK (fit.found && fit.map.getAnchors().size() == 2 && error.sameBars && error.worstMs < 15.0);
        CHECK (isNear (static_cast<float> (fit.map.bpmAt (10.0)), 150.0f, 0.15f) && isNear (static_cast<float> (fit.map.bpmAt (100.0)), 165.0f, 0.1f));

        const auto bar126 = 240.0 / 126.0, bar108 = 240.0 / 108.0;
        hvd::TempoMap middle;
        middle.setAnchors ({ { 2.0, 0.0, 126.0 }, { 2.0 + 40.0 * bar126, 160.0, 108.0 }, { 2.0 + 40.0 * bar126 + 16.0 * bar108, 224.0, 126.0 } });
        PlayedOnGrid across (middle, 20.0, 1203u);
        playFour (across, 80, 0);

        const auto fitted = hvd::fitTempo (across.hits, following);
        const auto apart = measureGrid (fitted.map, middle, 0, 320);
        measure ("tempo fit, 126, 108 and 126 BPM: " + describeFit (fitted, apart));
        CHECK (fitted.found && fitted.map.getAnchors().size() == 3 && apart.sameBars && apart.worstMs < 15.0);
    }

    // 4. 끝에서 느려지는 곡: 124 BPM 36마디, 이어서 세 마디 동안 박마다 2.5%씩 길어진다 (마지막 박은 92 BPM쯤).
    {
        const auto truth = makeTempoCurve (1.5, 160, [] (int beat) { return beat < 144 ? 124.0 : 124.0 / std::pow (1.025, beat - 143); });
        PlayedOnGrid played (truth, 18.0, 1301u);
        playFour (played, 39, 0);
        played.add (156.0, hvd::DrumPart::crash);    // 끝맺는 한 타
        played.add (156.0, hvd::DrumPart::kick);

        const auto fit = hvd::fitTempo (played.hits, following), steady = hvd::fitTempo (played.hits);
        const auto error = measureGrid (fit.map, truth, 0, 156), before = measureGrid (steady.map, truth, 0, 156);
        const auto& anchors = fit.map.getAnchors();
        measure ("tempo fit, slowing down over the last three bars: " + describeFit (fit, error) + "; with one tempo "
                     + std::to_string (static_cast<int> (before.worstMs)) + " ms at worst");

        CHECK (fit.found && anchors.size() >= 3 && anchors.size() <= 6);
        CHECK (anchors.front().bpm == steady.map.bpmAt (0.0) && anchors.front().seconds == steady.map.secondsAt (0.0));    // 일정한 구간은 그대로
        CHECK (error.sameBars && error.worstMs < 45.0 && error.rmsMs < 8.0 && before.worstMs > 150.0);

        // 기준점은 느려지기 시작하는 마디부터, 마디줄마다, 점점 느린 템포로
        auto slowing = anchors.size() >= 3;

        for (std::size_t i = 1; i < anchors.size(); ++i)
            slowing = slowing && anchors[i].beat >= 140.0 && std::fmod (anchors[i].beat, 4.0) == 0.0 && anchors[i].bpm < anchors[i - 1].bpm;

        CHECK (slowing);
    }

    // 5. 조금씩 흐르는 곡: 118 BPM 둘레를 80초 주기로 ±2% 오르내린다 (메트로놈 없이 녹음한 곡).
    {
        const auto truth = makeTempoCurve (0.9, 400, [] (int beat) { return 118.0 * (1.0 + 0.02 * std::sin (beat * 6.283185307 / 157.0)); });
        PlayedOnGrid played (truth, 20.0, 1401u);
        playFour (played, 96, 0);

        const auto fit = hvd::fitTempo (played.hits, following);
        const auto error = measureGrid (fit.map, truth, 0, 384);
        measure ("tempo fit, drifting by 2% either way: " + describeFit (fit, error));

        CHECK (fit.found && fit.map.getAnchors().size() >= 6 && fit.map.beatsPerBar == 4 && fit.division == 4);
        CHECK (error.sameBars && error.worstMs < 40.0 && error.rmsMs < 10.0 && fit.medianAbsMs < 20.0);

        auto slowest = 1000.0, fastest = 0.0;
        auto onBars = true;

        for (const auto& anchor : fit.map.getAnchors())
        {
            slowest = std::min (slowest, anchor.bpm);
            fastest = std::max (fastest, anchor.bpm);
            onBars = onBars && std::abs (std::remainder (anchor.beat, 4.0)) < 1.0e-6;
        }

        CHECK (onBars && slowest > 118.0 * 0.975 && slowest < 118.0 * 0.99 && fastest > 118.0 * 1.01 && fastest < 118.0 * 1.025);

        // 박 번호와 시각이 이어진다: 기준점마다, 앞 기준점의 템포로 세어 온 시각이 그 기준점의 시각이다.
        const auto& anchors = fit.map.getAnchors();
        auto continuous = true;

        for (std::size_t i = 1; i < anchors.size(); ++i)
            continuous = continuous && anchors[i].beat > anchors[i - 1].beat
                      && std::abs (anchors[i - 1].seconds + (anchors[i].beat - anchors[i - 1].beat) * 60.0 / anchors[i - 1].bpm - anchors[i].seconds) < 1.0e-6;

        CHECK (continuous);
    }

    // 6. 끝의 다섯 마디만 빠른 곡 (118에서 132 BPM), 앞의 네 마디만 느린 곡 (100에서 125 BPM): 짧아도 한 템포로 뚜렷하면 따라간다.
    {
        hvd::TempoMap truth;
        truth.setAnchors ({ { 0.6, 0.0, 118.0 }, { 0.6 + 160.0 * 60.0 / 118.0, 160.0, 132.0 } });
        PlayedOnGrid played (truth, 18.0, 1501u);
        playFour (played, 45, 0);

        const auto fit = hvd::fitTempo (played.hits, following);
        const auto error = measureGrid (fit.map, truth, 0, 180);
        measure ("tempo fit, the last five bars faster: " + describeFit (fit, error));
        CHECK (fit.found && fit.map.getAnchors().size() == 2 && error.sameBars && error.worstMs < 15.0);
        CHECK (fit.map.getAnchors().size() == 2 && fit.map.getAnchors()[1].beat == 160.0 && isNear (static_cast<float> (fit.map.getAnchors()[1].bpm), 132.0f, 0.4f));

        hvd::TempoMap slowStart;
        slowStart.setAnchors ({ { 2.0, 0.0, 100.0 }, { 2.0 + 16.0 * 0.6, 16.0, 125.0 } });
        PlayedOnGrid opening (slowStart, 18.0, 1502u);
        playFour (opening, 48, 0);

        const auto fitted = hvd::fitTempo (opening.hits, following);
        const auto apart = measureGrid (fitted.map, slowStart, 0, 192);
        measure ("tempo fit, the first four bars slower: " + describeFit (fitted, apart));
        CHECK (fitted.found && fitted.map.getAnchors().size() == 2 && apart.sameBars && apart.worstMs < 20.0);
        CHECK (isNear (static_cast<float> (fitted.map.bpmAt (5.0)), 100.0f, 0.6f) && isNear (static_cast<float> (fitted.map.bpmAt (60.0)), 125.0f, 0.05f));
    }

    // 7. 마디 중간에서 바뀌는 곡: 126 BPM 40마디 뒤에 두 박짜리 마디가 하나 끼고 104 BPM으로 20마디.
    //    마디줄에서는 이어지지 않으므로 박에서 잇는다 (그 뒤의 마디줄은 두 박 어긋난 채다. 박자표가 바뀌는 곡은 적지 못한다).
    {
        hvd::TempoMap truth;
        truth.setAnchors ({ { 1.2, 0.0, 126.0 }, { 1.2 + 162.0 * 60.0 / 126.0, 162.0, 104.0 } });
        PlayedOnGrid played (truth, 18.0, 1601u);
        playFour (played, 40, 0);

        for (int eighth = 0; eighth < 4; ++eighth)
            played.add (160.0 + eighth * 0.5, hvd::DrumPart::hihat);

        played.add (160.0, hvd::DrumPart::kick);
        played.add (161.0, hvd::DrumPart::snare);

        for (int bar = 0; bar < 20; ++bar)
            playBarInFour (played, 162.0 + bar * 4.0, bar, 0);

        const auto fit = hvd::fitTempo (played.hits, following);
        const auto error = measureGrid (fit.map, truth, 0, 240);
        const auto& anchors = fit.map.getAnchors();
        measure ("tempo fit, changing in the middle of a bar: " + describeFit (fit, error));
        CHECK (fit.found && anchors.size() == 2 && error.worstMs < 15.0);
        CHECK (anchors.size() == 2 && anchors[1].beat == 162.0 && isNear (static_cast<float> (anchors[1].bpm), 104.0f, 0.1f));
    }

    // 8. 세 박 마디의 곡도: 138 BPM 40마디, 120 BPM 32마디.
    {
        hvd::TempoMap truth;
        truth.setAnchors ({ { 0.9, 0.0, 138.0 }, { 0.9 + 120.0 * 60.0 / 138.0, 120.0, 120.0 } });
        truth.beatsPerBar = 3;
        PlayedOnGrid played (truth, 18.0, 1701u);

        for (int bar = 0; bar < 72; ++bar)
            playBarInThree (played, bar * 3.0, bar, 0);

        const auto fit = hvd::fitTempo (played.hits, following);
        const auto error = measureGrid (fit.map, truth, 0, 216);
        measure ("tempo fit, 3/4 from 138 to 120 BPM: " + describeFit (fit, error));
        CHECK (fit.found && fit.map.beatsPerBar == 3 && fit.map.getAnchors().size() == 2 && error.sameBars && error.worstMs < 15.0);
    }

    // 9. 템포가 일정한 곡의 여러 모습: 여덟 마디를 쉬었다, 알고 있는 템포로 박을 두 배로 센다. 따라가기를 켜도 똑같다.
    {
        PlayedOnGrid resting (hvd::TempoMap (150.0, 0.5), 20.0, 1801u);

        for (int bar = 0; bar < 72; ++bar)
            if (bar < 30 || bar >= 38)
                playBarInFour (resting, bar * 4.0, bar, 1);

        const auto steady = hvd::fitTempo (resting.hits), followed = hvd::fitTempo (resting.hits, following);
        CHECK (followed.map.getAnchors().size() == 1 && followed.map.bpmAt (0.0) == steady.map.bpmAt (0.0) && followed.map.secondsAt (0.0) == steady.map.secondsAt (0.0));

        PlayedOnGrid hinted (hvd::TempoMap (100.0, 0.0), 15.0, 1802u);
        playFour (hinted, 48, 0);
        auto options = following;
        options.hintBpm = 200.0;
        const auto doubled = hvd::fitTempo (hinted.hits, options);
        CHECK (doubled.found && doubled.map.getAnchors().size() == 1 && isNear (static_cast<float> (doubled.map.bpmAt (0.0)), 200.0f, 0.05f));
    }

    // 10. 아무렇게나 친 것, 너무 짧은 것은 따라가기를 켜도 찾지 못한다.
    {
        std::vector<hvd::TempoFitHit> scattered;
        std::uint32_t state = 4321u;

        for (int i = 0; i < 600; ++i)
        {
            state = state * 1664525u + 1013904223u;
            scattered.push_back ({ static_cast<double> (state >> 8) / 16777216.0 * 150.0, i % 3 == 0 ? hvd::DrumPart::kick : hvd::DrumPart::hihat });
        }

        CHECK (! hvd::fitTempo (scattered, following).found);
        CHECK (! hvd::fitTempo ({}, following).found);

        PlayedOnGrid brief (hvd::TempoMap (120.0, 0.0), 10.0, 1901u);
        playFour (brief, 1, 0);
        CHECK (! hvd::fitTempo (brief.hits, following).found);
    }
}

hvd::ScoreNote makeNote (std::int64_t tick, const char* pad, std::uint8_t flags = 0, int numExtras = 0)
{
    hvd::ScoreNote note;
    note.tick = tick;
    note.pad = pad;
    note.flags = flags;
    note.extras.assign (static_cast<std::size_t> (numExtras), hvd::ScoreExtraHit { 30.0f, 0.5f });
    return note;
}

void testScoreModel()
{
    CHECK (hvd::ticksPerBeat == 960);

    // 빈 악보: 템포 120, 4/4, 마디 하나
    hvd::Score score;
    CHECK (score.tempo.isValid() && score.beatsPerBar() == 4 && score.ticksPerBar() == 3840);
    CHECK (! score.hasSong() && score.barCount() == 1);

    // 틱이 든 마디. 틱 0 앞은 음수 마디다.
    CHECK (score.barOfTick (0) == 0 && score.barOfTick (3839) == 0 && score.barOfTick (3840) == 1);
    CHECK (score.barOfTick (-1) == -1 && score.barOfTick (-3840) == -1 && score.barOfTick (-3841) == -2);

    // 마디 수: numBars와 음표가 놓인 마지막 마디 가운데 큰 쪽
    score.numBars = 5;
    CHECK (score.barCount() == 5);
    score.notes.push_back (makeNote (7 * 3840 + 240, "snare"));
    CHECK (score.barCount() == 8);
    score.numBars = 12;
    CHECK (score.barCount() == 12);

    // 첫 박 앞의 음표만 있으면 마디 하나
    hvd::Score pickup;
    pickup.notes.push_back (makeNote (-480, "kick"));
    CHECK (pickup.barCount() == 1 && pickup.barOfTick (pickup.notes[0].tick) == -1);

    // 3/4: 마디 하나가 세 박. 박 수가 0 이하면 1로 본다.
    hvd::Score waltz;
    waltz.tempo.beatsPerBar = 3;
    CHECK (waltz.ticksPerBar() == 2880 && waltz.barOfTick (2879) == 0 && waltz.barOfTick (2880) == 1);
    waltz.tempo.beatsPerBar = 0;
    CHECK (waltz.beatsPerBar() == 1 && waltz.ticksPerBar() == 960);

    // 틱과 곡 안의 시각: 120 BPM, 1초가 첫 박
    hvd::Score song;
    song.songFile = "song.mp3";
    song.tempo = hvd::TempoMap (120.0, 1.0);
    CHECK (song.hasSong());
    CHECK (isNear (static_cast<float> (song.secondsOfTick (0.0)), 1.0f) && isNear (static_cast<float> (song.secondsOfTick (960.0)), 1.5f));
    CHECK (isNear (static_cast<float> (song.secondsOfTick (-960.0)), 0.5f) && isNear (static_cast<float> (song.secondsOfTick (240.0)), 1.125f));
    CHECK (isNear (static_cast<float> (song.tickOfSeconds (2.0)), 1920.0f, 1.0e-3f) && isNear (static_cast<float> (song.tickOfSeconds (0.0)), -1920.0f, 1.0e-3f));

    for (const auto tick : { -3840.0, 0.0, 320.0, 12345.0 })
        CHECK (isNear (static_cast<float> (song.tickOfSeconds (song.secondsOfTick (tick))), static_cast<float> (tick), 1.0e-2f));

    // 줄 세우기: 틱 순, 같은 틱에서는 패드 순. 틱과 패드가 같은 것은 넣은 순서 그대로.
    hvd::Score mixed;
    mixed.notes.push_back (makeNote (480, "snare"));
    mixed.notes.push_back (makeNote (0, "kick"));
    mixed.notes.push_back (makeNote (480, "hihat_closed"));
    mixed.notes.push_back (makeNote (0, "hihat_closed", hvd::ScoreNote::accent));
    mixed.notes.push_back (makeNote (0, "hihat_closed", hvd::ScoreNote::ghost));
    mixed.notes.push_back (makeNote (-240, "tom_low"));
    mixed.sortNotes();

    CHECK (mixed.notes[0].tick == -240 && mixed.notes[0].pad == "tom_low");
    CHECK (mixed.notes[1].tick == 0 && mixed.notes[1].pad == "hihat_closed" && mixed.notes[1].flags == hvd::ScoreNote::accent);
    CHECK (mixed.notes[2].tick == 0 && mixed.notes[2].pad == "hihat_closed" && mixed.notes[2].flags == hvd::ScoreNote::ghost);
    CHECK (mixed.notes[3].tick == 0 && mixed.notes[3].pad == "kick");
    CHECK (mixed.notes[4].tick == 480 && mixed.notes[4].pad == "hihat_closed" && mixed.notes[5].pad == "snare");
}

/** 정박 보정 검사에 쓰는 연주: 박 격자의 칸에 친 것(흔들림과 늦음을 얹는다)과 그것이 놓여야 할 칸. */
struct PlayedPattern
{
    PlayedPattern (double bpm, double firstBeat, double jitter = 0.0, double late = 0.0)
        : tempo (bpm, firstBeat), jitterMs (jitter), lateMs (late)
    {
    }

    /** tick 자리에 pad를 친다. ±jitterMs 안에서 고르게 흔들고 lateMs만큼 늦춘다. */
    void add (std::int64_t tick, const char* pad, float velocity = 1.0f)
    {
        state = state * 1664525u + 1013904223u;
        const auto wobble = (static_cast<double> (state >> 8) / 8388608.0 - 1.0) * jitterMs;

        hits.push_back ({ tempo.secondsAt (static_cast<double> (tick) / hvd::ticksPerBeat) + (wobble + lateMs) * 0.001, pad, velocity, false });
        expected.push_back (makeNote (tick, pad));
    }

    /** 8비트 한 마디: 하이햇 8분음표, 킥 1·3박(홀수 마디는 3박 뒤 8분음표에도), 스네어 2·4박. */
    void addEightBeatBar (int bar)
    {
        const auto start = static_cast<std::int64_t> (bar) * 4 * hvd::ticksPerBeat;

        for (int i = 0; i < 8; ++i)
            add (start + i * 480, "hihat_closed", 0.9f);

        add (start, "kick");
        add (start + 1920, "kick");
        add (start + 960, "snare");
        add (start + 2880, "snare");

        if (bar % 2 == 1)
            add (start + 2400, "kick");
    }

    hvd::TempoMap tempo;
    double jitterMs, lateMs;
    std::uint32_t state = 0x2468ace1u;
    std::vector<hvd::PlayedHit> hits;
    std::vector<hvd::ScoreNote> expected;    // 틱과 패드만 쓴다
};

const hvd::ScoreNote* findNote (const std::vector<hvd::ScoreNote>& notes, std::int64_t tick, std::string_view pad)
{
    for (const auto& note : notes)
        if (note.tick == tick && note.pad == pad)
            return &note;

    return nullptr;
}

/** 놓여야 할 칸마다 음표가 있고 다른 음표는 없는지. */
bool allInPlace (const hvd::QuantizeResult& result, const PlayedPattern& pattern)
{
    if (result.notes.size() != pattern.expected.size())
        return false;

    for (const auto& note : pattern.expected)
        if (findNote (result.notes, note.tick, note.pad) == nullptr)
            return false;

    return true;
}

/** 모든 음표의 틱이 step의 배수인지. */
bool allOnGrid (const std::vector<hvd::ScoreNote>& notes, int step)
{
    return std::all_of (notes.begin(), notes.end(), [step] (const hvd::ScoreNote& note) { return note.tick % step == 0; });
}

void testQuantize()
{
    using hvd::ScoreNote;
    const auto has = [] (const ScoreNote* note, std::uint8_t flag) { return note != nullptr && (note->flags & flag) != 0; };

    // 120 BPM의 8비트를 ±15ms 흔들어 친 것 (곡은 1초에서 시작): 모두 제 칸에 놓이고 애매한 것이 없다.
    {
        PlayedPattern pattern (120.0, 1.0, 15.0);

        for (int bar = 0; bar < 4; ++bar)
            pattern.addEightBeatBar (bar);

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (result, pattern));
        CHECK (result.numUncertain == 0 && result.numMerged == 0 && std::abs (result.leanMs) < 5.0);

        // 틱 순, 같은 틱에서는 패드 순. 세게 한 번씩 친 것이라 표시도 뒤따르는 타격도 없다.
        const auto inOrder = std::is_sorted (result.notes.begin(), result.notes.end(), [] (const ScoreNote& a, const ScoreNote& b)
        {
            return a.tick != b.tick ? a.tick < b.tick : a.pad < b.pad;
        });
        const auto plain = std::all_of (result.notes.begin(), result.notes.end(), [] (const ScoreNote& note) { return note.flags == 0 && note.extras.empty(); });
        CHECK (inOrder && plain);

        // 순서를 섞어 주어도 같다. 시각이 수가 아닌 타격은 버린다.
        auto shuffled = pattern.hits;
        std::reverse (shuffled.begin(), shuffled.end());
        shuffled.push_back ({ std::numeric_limits<double>::quiet_NaN(), "snare", 1.0f, false });

        const auto again = hvd::quantizeHits (shuffled, pattern.tempo);
        CHECK (allInPlace (again, pattern) && isNear (static_cast<float> (again.leanMs), static_cast<float> (result.leanMs)));

        // 틱이 정수로 떨어지지 않는 칸 수(7)는 16분음표(4)로 본다
        hvd::QuantizeOptions options;
        options.division = 7;
        CHECK (allInPlace (hvd::quantizeHits (pattern.hits, pattern.tempo, options), pattern));
    }

    // 한결같이 12ms 늦게 친 것: 그만큼을 치우침으로 재서 뺀다. 빼지 않아도 놓이는 칸은 같다.
    {
        PlayedPattern pattern (120.0, 1.0, 0.0, 12.0);

        for (int bar = 0; bar < 4; ++bar)
            pattern.addEightBeatBar (bar);

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (result, pattern) && isNear (static_cast<float> (result.leanMs), 12.0f, 0.01f));

        hvd::QuantizeOptions options;
        options.removeLean = false;

        const auto kept = hvd::quantizeHits (pattern.hits, pattern.tempo, options);
        CHECK (allInPlace (kept, pattern) && kept.leanMs == 0.0 && kept.numUncertain == 0);
    }

    // 150 BPM(16분음표 한 칸 100ms)에서 40ms 일찍: 빼면 애매한 것이 없고, 빼지 않으면 모두 애매하다 (칸의 40%).
    {
        PlayedPattern pattern (150.0, 0.0, 0.0, -40.0);
        pattern.addEightBeatBar (0);
        pattern.addEightBeatBar (1);

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (result, pattern) && result.numUncertain == 0 && isNear (static_cast<float> (result.leanMs), -40.0f, 0.01f));

        hvd::QuantizeOptions options;
        options.removeLean = false;

        const auto kept = hvd::quantizeHits (pattern.hits, pattern.tempo, options);
        CHECK (allInPlace (kept, pattern) && kept.numUncertain == static_cast<int> (kept.notes.size()));
    }

    // 여덟 번보다 적게 친 것에서는 치우침을 재지 않는다
    {
        PlayedPattern pattern (120.0, 0.0, 0.0, 30.0);

        for (int i = 0; i < 7; ++i)
            pattern.add (i * 960, i % 2 == 0 ? "kick" : "snare");

        const auto few = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (few, pattern) && few.leanMs == 0.0);

        pattern.add (7 * 960, "snare");
        const auto enough = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (enough, pattern) && isNear (static_cast<float> (enough.leanMs), 30.0f, 0.01f));
    }

    // 칸(125ms)의 40% 늦은 타격은 제 칸에 놓이되 애매하다. 60% 늦은 타격은 다음 칸이다 (그 칸에서 40% 이르다).
    // 애매한 것은 칸의 35%를 넘게 벗어난 것이다.
    {
        PlayedPattern pattern (120.0, 0.0);
        pattern.addEightBeatBar (0);
        pattern.addEightBeatBar (1);

        const auto beat = [&pattern] (double beats) { return pattern.tempo.secondsAt (beats); };
        pattern.hits.push_back ({ beat (0.25) + 0.050, "tom_high", 1.0f, false });
        pattern.hits.push_back ({ beat (1.25) + 0.075, "tom_mid", 1.0f, false });
        pattern.hits.push_back ({ beat (2.25) + 0.0425, "tom_floor", 1.0f, false });    // 34%
        pattern.hits.push_back ({ beat (3.25) + 0.045, "tom_low", 1.0f, false });       // 36%

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (result.notes.size() == pattern.expected.size() + 4 && result.numUncertain == 3 && result.leanMs == 0.0);
        CHECK (has (findNote (result.notes, 240, "tom_high"), ScoreNote::uncertain));
        CHECK (has (findNote (result.notes, 1440, "tom_mid"), ScoreNote::uncertain));
        CHECK (findNote (result.notes, 2160, "tom_floor") != nullptr && ! has (findNote (result.notes, 2160, "tom_floor"), ScoreNote::uncertain));
        CHECK (has (findNote (result.notes, 3120, "tom_low"), ScoreNote::uncertain));
    }

    // 같은 칸에 같은 패드를 두 번 치면 센 쪽 하나만 남긴다 (세게-여리게는 플램이 아니다). 패드가 다르면 둘 다 남는다.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto result = hvd::quantizeHits ({ { 0.480, "snare", 0.6f, false }, { 0.530, "snare", 0.9f, false }, { 0.530, "kick", 1.0f, false },
                                                 { 1.490, "snare", 0.9f, false }, { 1.515, "snare", 0.6f, false } }, tempo);
        CHECK (result.notes.size() == 3 && result.numMerged == 2);

        const auto* first = findNote (result.notes, 960, "snare");
        const auto* second = findNote (result.notes, 2880, "snare");
        CHECK (first != nullptr && second != nullptr && findNote (result.notes, 960, "kick") != nullptr);

        if (first != nullptr && second != nullptr)
        {
            CHECK (isNear (first->velocity, 0.9f) && first->flags == 0);
            CHECK (isNear (second->velocity, 0.9f) && second->flags == 0);
        }
    }

    // 플램: 같은 칸에 여리게-세게로 40ms 안에 이어 친 것은 뒤의 것 하나에 표시를 단다. 합친 것으로 세지 않는다.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto result = hvd::quantizeHits ({ { 0.972, "snare", 0.35f, false }, { 1.002, "snare", 1.0f, false },
                                                 // 셋을 이어 친 것
                                                 { 1.985, "tom_high", 0.3f, false }, { 2.005, "tom_high", 0.5f, false }, { 2.025, "tom_high", 0.9f, false },
                                                 // 40ms보다 벌어진 것은 플램이 아니다: 센 쪽만 남기고 합친 것으로 센다
                                                 { 2.975, "kick", 0.4f, false }, { 3.020, "kick", 1.0f, false } }, tempo);
        CHECK (result.notes.size() == 3 && result.numMerged == 1);

        const auto* snare = findNote (result.notes, 1920, "snare");
        const auto* tom = findNote (result.notes, 3840, "tom_high");
        const auto* kick = findNote (result.notes, 5760, "kick");
        CHECK (snare != nullptr && snare->flags == ScoreNote::flam && isNear (snare->velocity, 1.0f));
        CHECK (tom != nullptr && tom->flags == ScoreNote::flam && isNear (tom->velocity, 0.9f));
        CHECK (kick != nullptr && kick->flags == 0 && isNear (kick->velocity, 1.0f));
    }

    // 다른 칸에 놓인 둘은 40ms 안이어도 따로 둔다 (200 BPM, 한 칸 75ms). 같은 칸이면 플램이다.
    {
        const hvd::TempoMap tempo (200.0, 0.0);
        const auto apart = hvd::quantizeHits ({ { 0.330, "snare", 0.4f, false }, { 0.365, "snare", 1.0f, false } }, tempo);
        CHECK (apart.notes.size() == 2 && apart.numUncertain == 1 && apart.numMerged == 0);

        if (apart.notes.size() == 2)
        {
            CHECK (apart.notes[0].tick == 960 && apart.notes[0].flags == (ScoreNote::uncertain | ScoreNote::ghost));
            CHECK (apart.notes[1].tick == 1200 && apart.notes[1].flags == 0);
        }

        const auto flam = hvd::quantizeHits ({ { 0.290, "snare", 0.4f, false }, { 0.320, "snare", 1.0f, false } }, tempo);
        CHECK (flam.notes.size() == 1 && flam.notes[0].tick == 960 && flam.notes[0].flags == ScoreNote::flam && flam.numMerged == 0);
    }

    // 키 하나로 치는 플램과 드래그: 누른 때 꾸밈음이 나고 본음은 이어서 나온다. 음표 하나에 표시를 달고 세기는 본음의 것.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto result = hvd::quantizeHits ({ { 1.0, "snare", 0.35f, false }, { 1.028, "snare", 1.0f, true },
                                                 { 2.0, "tom_high", 0.3f, false }, { 2.02475, "tom_high", 0.345f, true }, { 2.055, "tom_high", 1.0f, true } }, tempo);
        CHECK (result.notes.size() == 2);

        const auto* flam = findNote (result.notes, 1920, "snare");
        const auto* drag = findNote (result.notes, 3840, "tom_high");
        CHECK (flam != nullptr && flam->flags == ScoreNote::flam && isNear (flam->velocity, 1.0f) && flam->extras.empty());
        CHECK (drag != nullptr && drag->flags == ScoreNote::flam && isNear (drag->velocity, 1.0f) && drag->extras.empty());

        // 본음은 앞 타격의 50ms 안에 나야 한다: 45ms 뒤는 플램, 55ms 뒤는 뒤따르는 타격이다.
        const auto soon = hvd::quantizeHits ({ { 1.0, "snare", 0.4f, false }, { 1.045, "snare", 1.0f, true } }, tempo);
        const auto late = hvd::quantizeHits ({ { 1.0, "snare", 0.4f, false }, { 1.055, "snare", 1.0f, true } }, tempo);
        CHECK (soon.notes.size() == 1 && soon.notes[0].flags == ScoreNote::flam && soon.notes[0].extras.empty());
        CHECK (late.notes.size() == 1 && late.notes[0].flags == ScoreNote::ghost && late.notes[0].extras.size() == 1);
    }

    // 이어서 낸 타격은 칸에 놓지 않고 같은 패드의 바로 앞 음표에 붙인다.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        std::vector<hvd::PlayedHit> hits;

        // 더블: 85ms 뒤에 한 번 더
        hits.push_back ({ 1.0, "snare", 1.0f, false });
        hits.push_back ({ 1.085, "snare", 0.8f, true });

        // 버즈 롤: 손 스트로크마다 잘게 튄다. 둘째 스트로크(85ms 뒤)부터는 그것도 이어서 낸 것이다.
        const double buzzAfter[] = { 0.024, 0.044, 0.060, 0.085, 0.109, 0.129 };
        const float buzzVelocity[] = { 0.40f, 0.29f, 0.21f, 0.57f, 0.41f, 0.30f };
        hits.push_back ({ 2.0, "snare", 0.55f, false });

        for (std::size_t i = 0; i < std::size (buzzAfter); ++i)
            hits.push_back ({ 2.0 + buzzAfter[i], "snare", buzzVelocity[i], true });

        // 스웰: 60ms마다 점점 세게 1.5초 동안. 0.5초가 넘어도 줄줄이 이어진 것은 모두 붙는다.
        hits.push_back ({ 4.0, "crash1", 0.2f, false });

        for (int i = 1; i <= 25; ++i)
            hits.push_back ({ 4.0 + i * 0.060, "crash1", 0.2f + 0.03f * static_cast<float> (i), true });

        // 붙일 음표가 없는 것은 버린다: 사람이 친 적이 없는 패드, 0.5초 넘게 끊겼다가 나온 것과 거기에 이어진 것
        hits.push_back ({ 3.0, "tom_floor", 0.8f, true });
        hits.push_back ({ 6.5, "snare", 0.8f, true });
        hits.push_back ({ 6.56, "snare", 0.8f, true });

        // 0.45초 뒤는 이어지고(칸보다 넓게 떨어져 있어 따로 음표가 된다), 거기서 0.55초 뒤는 버린다
        hits.push_back ({ 8.0, "kick", 1.0f, false });
        hits.push_back ({ 8.45, "kick", 0.7f, true });
        hits.push_back ({ 9.0, "kick", 0.7f, true });

        const auto result = hvd::quantizeHits (hits, tempo);
        CHECK (result.notes.size() == 5 && result.numMerged == 0 && result.numUncertain == 0);

        // 8.45초는 8초의 음표에서 3.6칸 뒤다: 네 칸 뒤에 놓인다
        const auto* kick = findNote (result.notes, 15360, "kick");
        const auto* kickAfter = findNote (result.notes, 15360 + 4 * 240, "kick");
        CHECK (kick != nullptr && kick->extras.empty() && kickAfter != nullptr && isNear (kickAfter->velocity, 0.7f) && kickAfter->extras.empty());

        const auto* doubled = findNote (result.notes, 1920, "snare");
        CHECK (doubled != nullptr && doubled->flags == 0 && isNear (doubled->velocity, 1.0f) && doubled->extras.size() == 1);

        if (doubled != nullptr && doubled->extras.size() == 1)
            CHECK (isNear (doubled->extras[0].afterMs, 85.0f, 0.01f) && isNear (doubled->extras[0].velocity, 0.8f));

        const auto* buzz = findNote (result.notes, 3840, "snare");
        CHECK (buzz != nullptr && buzz->flags == 0 && isNear (buzz->velocity, 0.55f) && buzz->extras.size() == 6);

        if (buzz != nullptr && buzz->extras.size() == 6)
        {
            CHECK (isNear (buzz->extras[0].afterMs, 24.0f, 0.01f) && isNear (buzz->extras[5].afterMs, 129.0f, 0.01f));
            CHECK (isNear (buzz->extras[3].afterMs, 85.0f, 0.01f) && isNear (buzz->extras[3].velocity, 0.57f));
        }

        const auto* swell = findNote (result.notes, 7680, "crash1");
        CHECK (swell != nullptr && swell->flags == ScoreNote::ghost && isNear (swell->velocity, 0.2f) && swell->extras.size() == 25);

        if (swell != nullptr && swell->extras.size() == 25)
            CHECK (isNear (swell->extras[0].afterMs, 60.0f, 0.01f) && isNear (swell->extras[24].afterMs, 1500.0f, 0.01f));
    }

    // 50ms보다 촘촘하게 점점 세지며 길게 이어지는 것은 롤이다: 플램으로 보지 않는다.
    {
        std::vector<hvd::PlayedHit> hits;
        hits.push_back ({ 1.0, "ride", 0.2f, false });

        for (int i = 1; i <= 8; ++i)
            hits.push_back ({ 1.0 + i * 0.0375, "ride", 0.2f + 0.05f * static_cast<float> (i), true });

        const auto result = hvd::quantizeHits (hits, hvd::TempoMap (120.0, 0.0));
        CHECK (result.notes.size() == 1);

        if (result.notes.size() == 1)
            CHECK (result.notes[0].flags == ScoreNote::ghost && isNear (result.notes[0].velocity, 0.2f) && result.notes[0].extras.size() == 8);
    }

    // 같은 칸에서 합쳐져 사라진 타격에 이어진 것은 남은 음표에 붙는다. 남은 음표보다 먼저 난 것은 버린다.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto result = hvd::quantizeHits ({ { 0.990, "snare", 0.9f, false }, { 1.040, "snare", 0.6f, false }, { 1.125, "snare", 0.5f, true },
                                                 { 2.990, "kick", 0.6f, false }, { 3.020, "kick", 0.4f, true }, { 3.040, "kick", 0.9f, false } }, tempo);
        CHECK (result.notes.size() == 2 && result.numMerged == 2);

        const auto* snare = findNote (result.notes, 1920, "snare");
        const auto* kick = findNote (result.notes, 5760, "kick");
        CHECK (snare != nullptr && isNear (snare->velocity, 0.9f) && snare->extras.size() == 1);
        CHECK (kick != nullptr && isNear (kick->velocity, 0.9f) && kick->extras.empty() && kick->flags == 0);

        if (snare != nullptr && snare->extras.size() == 1)
            CHECK (isNear (snare->extras[0].afterMs, 135.0f, 0.01f) && isNear (snare->extras[0].velocity, 0.5f));

        // 세기가 같으면 먼저 친 것이 남는다
        const auto tie = hvd::quantizeHits ({ { 0.990, "snare", 0.9f, false }, { 1.010, "snare", 0.5f, true }, { 1.045, "snare", 0.9f, false } }, tempo);
        CHECK (tie.notes.size() == 1 && tie.numMerged == 1 && tie.notes[0].extras.size() == 1 && tie.notes[0].flags == 0);
    }

    // 셋잇단 필인이 든 박만 3칸으로 놓는다 (120 BPM, ±10ms). 곧은 박은 그대로다.
    {
        PlayedPattern pattern (120.0, 0.5, 10.0);

        for (int bar = 0; bar < 4; ++bar)
        {
            const auto start = static_cast<std::int64_t> (bar) * 3840;

            // 1 ~ 3박: 하이햇 8분음표, 킥과 스네어. 2박에는 스네어 고스트를 16분음표 엇박(e, a)에도 친다.
            for (int i = 0; i < 6; ++i)
                pattern.add (start + i * 480, "hihat_closed", 0.9f);

            pattern.add (start, "kick");
            pattern.add (start + 960, "snare");
            pattern.add (start + 1200, "snare", 0.4f);
            pattern.add (start + 1680, "snare", 0.4f);
            pattern.add (start + 1920, "kick");

            // 4박: 셋잇단 필인 (박, 1/3, 2/3)
            pattern.add (start + 2880, "snare");
            pattern.add (start + 3200, "tom_high");
            pattern.add (start + 3520, "tom_floor");
        }

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (result, pattern) && result.numMerged == 0);

        // 셋잇단을 받지 않으면 필인도 가까운 16분음표 자리로 간다
        hvd::QuantizeOptions options;
        options.allowTriplets = false;

        const auto straight = hvd::quantizeHits (pattern.hits, pattern.tempo, options);
        CHECK (straight.notes.size() == pattern.expected.size() && allOnGrid (straight.notes, 240));
        CHECK (findNote (straight.notes, 2880 + 240, "tom_high") != nullptr && findNote (straight.notes, 2880 + 720, "tom_floor") != nullptr);
    }

    // 셋잇단 판단의 기준
    {
        hvd::QuantizeOptions options;
        options.removeLean = false;

        // 박, 1/3 자리보다 early초 이르게, 2/3 자리보다 early초 늦게 (둘 다 16분음표 자리 쪽으로) 친 한 박이 3칸으로 놓이는지
        const auto goesTriplet = [&options] (double bpm, double early)
        {
            const auto beat = 60.0 / bpm;
            const auto result = hvd::quantizeHits ({ { 0.0, "snare", 1.0f, false }, { beat / 3.0 - early, "snare", 1.0f, false },
                                                     { beat * 2.0 / 3.0 + early, "snare", 1.0f, false } }, hvd::TempoMap (bpm, 0.0), options);
            return result.notes.size() == 3 && result.notes[1].tick == 320 && result.notes[2].tick == 640;
        };

        // 120 BPM (두 격자의 자리 사이 41.7ms): 셋잇단 쪽 벗어남이 16분음표 쪽의 60% 아래여야 한다. 15.6ms까지다.
        CHECK (goesTriplet (120.0, 0.0) && goesTriplet (120.0, 0.014) && ! goesTriplet (120.0, 0.017));

        // 190 BPM (26.3ms): 사이가 40ms보다 좁은 만큼 기준이 낮아진다 (39%). 7.4ms까지다 (60%였다면 9.8ms).
        CHECK (goesTriplet (190.0, 0.0) && goesTriplet (190.0, 0.006) && ! goesTriplet (190.0, 0.009));

        // 어느 격자로 놓아도 박 위인 타격은 견주는 데 넣지 않는다: 박을 15ms 늦게 쳐도 나머지 둘로만 정한다.
        const auto late = hvd::quantizeHits ({ { 0.015, "snare", 1.0f, false }, { 0.5 / 3.0 - 0.015, "snare", 1.0f, false }, { 1.0 / 3.0 + 0.015, "snare", 1.0f, false } },
                                             hvd::TempoMap (120.0, 0.0), options);
        CHECK (late.notes.size() == 3 && late.notes[0].tick == 0 && late.notes[1].tick == 320 && late.notes[2].tick == 640);

        // 셋잇단의 둘째 자리와 셋째 자리(박의 1/3, 2/3)에 모두 타격이 있어야 3칸으로 놓는다.
        // 한 자리뿐이면 둘이 함께 쳤어도 놓지 않는다 (셔플의 한 박, 킥과 크래시의 당김음).
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto one = hvd::quantizeHits ({ { 0.0, "ride", 1.0f, false }, { 1.0 / 3.0, "ride", 1.0f, false }, { 1.0 / 3.0, "kick", 1.0f, false } }, tempo, options);
        CHECK (one.notes.size() == 3 && findNote (one.notes, 720, "ride") != nullptr && findNote (one.notes, 720, "kick") != nullptr);

        const auto both = hvd::quantizeHits ({ { 1.0 / 6.0, "tom_high", 1.0f, false }, { 1.0 / 3.0, "tom_floor", 1.0f, false } }, tempo, options);
        CHECK (both.notes.size() == 2 && findNote (both.notes, 320, "tom_high") != nullptr && findNote (both.notes, 640, "tom_floor") != nullptr);

        // 32분음표 칸에서는 두 격자의 자리가 더 가깝다 (박의 1/24): 20ms보다 좁으면 가르지 않는다.
        options.division = 8;

        const auto secondTickAt = [&options] (double bpm)
        {
            const auto beat = 60.0 / bpm;
            const auto result = hvd::quantizeHits ({ { 0.0, "snare", 1.0f, false }, { beat / 3.0, "snare", 1.0f, false }, { beat * 2.0 / 3.0, "snare", 1.0f, false } },
                                                   hvd::TempoMap (bpm, 0.0), options);
            return result.notes.size() == 3 ? result.notes[1].tick : -1;
        };

        CHECK (secondTickAt (120.0) == 320);    // 20.8ms
        CHECK (secondTickAt (150.0) == 360);    // 16.7ms: 가까운 32분음표 자리로
    }

    // 빠른 곡의 곧은 16분음표는 ±15ms 흔들려도 셋잇단으로 가지 않는다.
    for (const auto bpm : { 190.0, 205.0 })
    {
        PlayedPattern pattern (bpm, 0.3, 15.0);

        for (int bar = 0; bar < 8; ++bar)
        {
            const auto start = static_cast<std::int64_t> (bar) * 3840;

            // 1박: 하이햇 16분음표 넷
            for (int i = 0; i < 4; ++i)
                pattern.add (start + i * 240, "hihat_closed", 0.9f);

            pattern.add (start, "kick");

            // 2 ~ 4박: 8분음표 엇박 없이 16분음표 엇박(e, a)만 치는 박. 셋잇단 자리와 가장 헷갈린다.
            pattern.add (start + 960, "snare");
            pattern.add (start + 1200, "kick");
            pattern.add (start + 1680, "kick");

            pattern.add (start + 1920, "kick");
            pattern.add (start + 2160, "snare", 0.4f);
            pattern.add (start + 2640, "snare", 0.4f);

            pattern.add (start + 3120, "tom_high");
            pattern.add (start + 3120, "kick");
            pattern.add (start + 3600, "tom_floor");
            pattern.add (start + 3600, "kick");
        }

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (result, pattern));
    }

    // 8분음표(2)로 놓으면 16분음표 자리에 친 것도 가까운 8분음표 칸으로 간다.
    {
        PlayedPattern pattern (120.0, 0.0, 15.0);

        for (int i = 0; i < 16; ++i)
            pattern.add (i * 480, i % 4 == 2 ? "snare" : "hihat_closed");

        pattern.hits.push_back ({ pattern.tempo.secondsAt (0.25) - 0.020, "tom_high", 1.0f, false });    // 16분음표 엇박보다 조금 이르게

        hvd::QuantizeOptions options;
        options.division = 2;

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo, options);
        CHECK (result.notes.size() == pattern.expected.size() + 1 && allOnGrid (result.notes, 480));
        CHECK (has (findNote (result.notes, 0, "tom_high"), ScoreNote::uncertain) && result.numUncertain == 1);
    }

    // 32분음표(8): 100 BPM에서 한 칸 75ms. 16분음표로 놓으면 사이의 것이 옆 칸과 합쳐진다
    // (촘촘하게 이어 친 박을 8칸으로 놓는 규칙을 껐을 때. 켜면 8칸으로 놓는다: testQuantizeBeatCells).
    {
        PlayedPattern pattern (100.0, 0.0, 8.0);

        for (int i = 0; i < 16; ++i)
            pattern.add (i * 120, "snare", i % 2 == 0 ? 1.0f : 0.6f);

        pattern.add (1920, "kick");

        hvd::QuantizeOptions options;
        options.division = 8;
        CHECK (allInPlace (hvd::quantizeHits (pattern.hits, pattern.tempo, options), pattern));

        options.division = 4;
        CHECK (allInPlace (hvd::quantizeHits (pattern.hits, pattern.tempo, options), pattern));

        options.allowFinerCells = false;
        const auto coarse = hvd::quantizeHits (pattern.hits, pattern.tempo, options);
        CHECK (allOnGrid (coarse.notes, 240) && coarse.numMerged >= 7);
        CHECK (coarse.notes.size() + static_cast<std::size_t> (coarse.numMerged) == pattern.hits.size());
    }

    // 셋잇단 느낌의 곡은 3칸으로 놓을 수 있다 (셔플: 박과 박의 2/3 자리)
    {
        PlayedPattern pattern (100.0, 0.0, 10.0);

        for (int beat = 0; beat < 8; ++beat)
        {
            pattern.add (beat * 960, "ride");
            pattern.add (beat * 960 + 640, "ride");
        }

        hvd::QuantizeOptions options;
        options.division = 3;
        CHECK (allInPlace (hvd::quantizeHits (pattern.hits, pattern.tempo, options), pattern));
    }

    // 첫 박 앞에서 친 것은 음수 틱이다. 세기가 ghostBelow(0.5) 아래면 고스트 표시를 단다.
    {
        const hvd::TempoMap tempo (120.0, 2.0);
        const std::vector<hvd::PlayedHit> hits { { 1.5, "kick", 1.0f, false }, { 1.76, "hihat_closed", 0.4f, false }, { 2.0, "snare", 0.5f, false } };

        const auto result = hvd::quantizeHits (hits, tempo);
        CHECK (result.notes.size() == 3);

        if (result.notes.size() == 3)
        {
            CHECK (result.notes[0].tick == -960 && result.notes[0].pad == "kick" && result.notes[0].flags == 0);
            CHECK (result.notes[1].tick == -480 && result.notes[1].flags == ScoreNote::ghost && isNear (result.notes[1].velocity, 0.4f));
            CHECK (result.notes[2].tick == 0 && result.notes[2].pad == "snare" && result.notes[2].flags == 0);
        }

        hvd::QuantizeOptions options;
        options.ghostBelow = 0.3f;

        const auto louder = hvd::quantizeHits (hits, tempo, options);
        CHECK (louder.notes.size() == 3 && louder.notes[1].flags == 0);
    }

    // 템포가 바뀌는 격자: 4초(박 8)부터 60 BPM
    {
        hvd::TempoMap tempo;
        tempo.setAnchors ({ { 0.0, 0.0, 120.0 }, { 4.0, 8.0, 60.0 } });

        const auto result = hvd::quantizeHits ({ { 3.5, "kick", 1.0f, false }, { 4.26, "snare", 1.0f, false }, { 5.0, "kick", 1.0f, false } }, tempo);
        CHECK (result.notes.size() == 3);

        if (result.notes.size() == 3)
            CHECK (result.notes[0].tick == 7 * 960 && result.notes[1].tick == 8 * 960 + 240 && result.notes[2].tick == 9 * 960);
    }

    // 격자가 없으면 빈 결과
    {
        const auto result = hvd::quantizeHits ({ { 1.0, "snare", 1.0f, false } }, hvd::TempoMap());
        CHECK (result.notes.empty() && result.leanMs == 0.0 && result.numUncertain == 0 && result.numMerged == 0);
        CHECK (hvd::quantizeHits ({}, hvd::TempoMap (120.0, 0.0)).notes.empty());
    }

    // 아무렇게나 친 것에서도 지켜지는 것: 음표는 틱·패드 순으로 하나씩, 틱은 칸 위, 뒤따르는 타격은 음표 뒤로 시각 순.
    {
        const char* pads[] = { "kick", "snare", "hihat_closed", "tom_high", "crash1", "cowbell" };
        std::uint32_t state = 0x13579bdfu;
        const auto random = [&state] { state = state * 1664525u + 1013904223u; return static_cast<double> (state >> 8) / 16777216.0; };

        for (const auto division : { 2, 3, 4, 6, 8 })
        {
            std::vector<hvd::PlayedHit> hits;
            auto numPlayed = 0, numGenerated = 0;

            for (int i = 0; i < 600; ++i)
            {
                const auto generated = random() < 0.3;
                hits.push_back ({ -2.0 + random() * 30.0, pads[static_cast<std::size_t> (random() * 6.0)], static_cast<float> (0.05 + random() * 0.95), generated });
                (generated ? numGenerated : numPlayed) += 1;
            }

            hvd::QuantizeOptions options;
            options.division = division;
            options.allowTriplets = division != 2;

            const auto result = hvd::quantizeHits (hits, hvd::TempoMap (90.0 + division * 13.0, 0.4), options);
            const auto& notes = result.notes;
            auto ordered = true, onGrid = true, flagged = true, followed = true;
            auto numUncertain = 0, numExtras = 0;

            for (std::size_t i = 0; i < notes.size(); ++i)
            {
                const auto& note = notes[i];

                if (i > 0)
                    ordered = ordered && (notes[i - 1].tick < note.tick || (notes[i - 1].tick == note.tick && notes[i - 1].pad < note.pad));

                // 박마다 칸 수가 다를 수 있다. 어느 칸이든 120틱이나 160틱의 배수다 (16분음표 240, 셋잇단 320).
                onGrid = onGrid && (note.tick % 120 == 0 || note.tick % 160 == 0);
                flagged = flagged && ((note.flags & ScoreNote::ghost) != 0) == (note.velocity < 0.5f) && (note.flags & ScoreNote::accent) == 0;
                numUncertain += (note.flags & ScoreNote::uncertain) != 0 ? 1 : 0;
                numExtras += static_cast<int> (note.extras.size());

                for (std::size_t k = 0; k < note.extras.size(); ++k)
                    followed = followed && note.extras[k].afterMs > 0.0f && (k == 0 || note.extras[k - 1].afterMs <= note.extras[k].afterMs);
            }

            CHECK (! notes.empty() && ordered && onGrid && flagged && followed);
            CHECK (numUncertain == result.numUncertain && numExtras <= numGenerated);

            // 타격 하나는 음표가 되거나, 합쳐지거나, 앞 음표에 붙거나, 버려진다 (이어서 낸 타격도 띄엄띄엄 났으면 음표가 된다).
            CHECK (result.numMerged >= 0 && static_cast<int> (notes.size()) + result.numMerged + numExtras <= numPlayed + numGenerated);
        }
    }

    // 이어서 낸 타격 가운데 리듬으로 친 것: 앞 타격에서 칸 길이의 80% 넘게 떨어진 것은 따로 음표로 적는다.
    {
        // 빠른 곡의 더블: 170 BPM의 16분음표는 88ms, 더블의 간격은 85ms다. 첫 타를 25ms 늦게 쳐도 둘째 타는 바로 다음 칸이다
        // (제 시각으로 놓으면 22ms 늦은 것이라 드문 칸을 가려 볼 때 그다음 8분음표 자리로 갈 수 있다).
        const hvd::TempoMap fast (170.0, 0.0);
        const auto cell = 60.0 / 170.0 / 4.0;
        const auto doubled = hvd::quantizeHits ({ { 8.0 * cell + 0.025, "snare", 1.0f, false }, { 8.0 * cell + 0.110, "snare", 0.8f, true } }, fast);
        CHECK (doubled.notes.size() == 2 && doubled.notes[0].tick == 1920 && doubled.notes[1].tick == 2160
                   && doubled.notes[0].extras.empty() && isNear (doubled.notes[1].velocity, 0.8f) && doubled.notes[1].flags == 0);

        // 느린 곡의 더블은 칸보다 촘촘하다: 음표 하나에 붙는다 (120 BPM의 16분음표는 125ms)
        const auto slow = hvd::quantizeHits ({ { 1.0, "snare", 1.0f, false }, { 1.085, "snare", 0.8f, true } }, hvd::TempoMap (120.0, 0.0));
        CHECK (slow.notes.size() == 1 && slow.notes[0].extras.size() == 1);

        // 누르고 있어 이어진 1/16 반복: 첫 타만 사람이 쳤다. 여덟 칸에 하나씩 놓이고, 여린 타는 고스트 표시가 붙는다.
        // 끝에 촘촘하게 이어진 둘(30ms 간격)은 마지막 음표에 붙는다.
        std::vector<hvd::PlayedHit> run;
        run.push_back ({ 2.010, "hihat_closed", 0.9f, false });

        for (int i = 1; i < 8; ++i)
            run.push_back ({ 2.010 + i * 0.125, "hihat_closed", i % 2 == 0 ? 0.9f : 0.45f, true });

        run.push_back ({ 2.010 + 7 * 0.125 + 0.030, "hihat_closed", 0.3f, true });
        run.push_back ({ 2.010 + 7 * 0.125 + 0.060, "hihat_closed", 0.3f, true });

        const auto repeated = hvd::quantizeHits (run, hvd::TempoMap (120.0, 0.0));
        auto inARow = repeated.notes.size() == 8;

        for (std::size_t i = 0; i < repeated.notes.size() && inARow; ++i)
            inARow = repeated.notes[i].tick == 3840 + static_cast<std::int64_t> (i) * 240
                  && repeated.notes[i].extras.size() == (i == 7 ? 2u : 0u)
                  && ((repeated.notes[i].flags & ScoreNote::ghost) != 0) == (i % 2 == 1);

        CHECK (inARow && repeated.numMerged == 0 && repeated.numUncertain == 0);

        if (repeated.notes.size() == 8 && repeated.notes[7].extras.size() == 2)
            CHECK (isNear (repeated.notes[7].extras[0].afterMs, 30.0f, 0.01f) && isNear (repeated.notes[7].extras[1].afterMs, 60.0f, 0.01f));

        // 떼어 낸 음표가 놓인 칸을 사람이 또 쳤으면 센 쪽 하나만 남는다
        const auto again = hvd::quantizeHits ({ { 1.0, "snare", 0.8f, false }, { 1.125, "snare", 0.6f, true }, { 1.130, "snare", 1.0f, false } },
                                              hvd::TempoMap (120.0, 0.0));
        CHECK (again.notes.size() == 2 && again.notes[1].tick == 2160 && isNear (again.notes[1].velocity, 1.0f) && again.numMerged == 1);

        // 셋잇단 박에서는 셋잇단 칸으로 잰다: 박의 1/3마다 이어진 것
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto third = 0.5 / 3.0;
        const auto triplets = hvd::quantizeHits ({ { 1.0, "tom_high", 0.9f, false }, { 1.0 + third, "tom_mid", 0.9f, false }, { 1.0 + 2.0 * third, "tom_floor", 0.9f, false },
                                                   { 1.0 + 2.0 * third + third, "tom_floor", 0.8f, true } }, tempo);
        CHECK (triplets.notes.size() == 4 && triplets.notes[1].tick == 1920 + 320 && triplets.notes[2].tick == 1920 + 640
                   && triplets.notes[3].tick == 1920 + 960 && triplets.notes[3].pad == "tom_floor");
    }

    // 같은 패드를 띄워 이어 친 둘이 같은 칸에 놓이면 뒤의 것을 다음 칸으로 옮긴다 (120 BPM, 한 칸 125ms).
    {
        const hvd::TempoMap tempo (120.0, 0.0);

        // 75ms 띄워 친 둘(칸의 60%)이 둘 다 여덟째 칸에 가깝다: 뒤의 것은 아홉째 칸으로 가고 애매한 음표가 된다.
        const auto apart = hvd::quantizeHits ({ { 0.975, "snare", 1.0f, false }, { 1.050, "snare", 0.8f, false } }, tempo);
        CHECK (apart.notes.size() == 2 && apart.notes[0].tick == 1920 && apart.notes[0].flags == 0
                   && apart.notes[1].tick == 2160 && apart.notes[1].flags == ScoreNote::uncertain && apart.numMerged == 0 && apart.numUncertain == 1);

        // 50ms 띄워 친 둘(칸의 40%)은 겹쳐 친 것이다: 센 쪽 하나만 남는다.
        const auto close = hvd::quantizeHits ({ { 0.990, "snare", 1.0f, false }, { 1.040, "snare", 0.8f, false } }, tempo);
        CHECK (close.notes.size() == 1 && close.numMerged == 1);

        // 다음 칸에 그 패드를 이미 쳤으면 옮기지 않는다.
        const auto taken = hvd::quantizeHits ({ { 0.975, "snare", 1.0f, false }, { 1.050, "snare", 0.8f, false }, { 1.125, "snare", 0.9f, false } }, tempo);
        CHECK (taken.notes.size() == 2 && taken.notes[0].tick == 1920 && taken.notes[1].tick == 2160 && isNear (taken.notes[1].velocity, 0.9f)
                   && taken.numMerged == 1);

        // 다른 패드는 상관없다.
        const auto others = hvd::quantizeHits ({ { 0.975, "snare", 1.0f, false }, { 1.050, "kick", 0.8f, false } }, tempo);
        CHECK (others.notes.size() == 2 && others.notes[0].tick == 1920 && others.notes[1].tick == 1920);
    }

    // 드문 칸 가려 보기
    {
        // 정규분포에 가까운 흔들림 (고른 난수 넷의 합). sigma초.
        std::uint32_t state = 0x2468ace1u;
        const auto random = [&state] { state = state * 1664525u + 1013904223u; return static_cast<double> (state >> 8) / 16777216.0; };
        const auto jitter = [&random] (double sigma) { return (random() + random() + random() + random() - 2.0) * sigma / std::sqrt (4.0 / 12.0); };

        // 빠른 곡(190 BPM, 16분음표 한 칸 79ms)에서 8분음표만 친 것: 흔들림 22ms. 여덟 마디에 한 번 16분음표 자리의 킥 (제자리에).
        const hvd::TempoMap fast (190.0, 0.0);
        const auto cell = 60.0 / 190.0 / 4.0;
        std::vector<hvd::PlayedHit> hits;
        auto numRare = 0;

        for (int bar = 0; bar < 48; ++bar)
        {
            for (int i = 0; i < 8; ++i)
            {
                const auto at = (bar * 16 + i * 2) * cell + jitter (0.022);
                hits.push_back ({ at, "hihat_closed", 0.9f, false });

                if (i % 4 == 0)
                    hits.push_back ({ at + 0.002, "kick", 1.0f, false });
                else if (i % 4 == 2)
                    hits.push_back ({ at - 0.002, "snare", 1.0f, false });
            }

            if (bar % 8 == 3)
            {
                hits.push_back ({ (bar * 16 + 7) * cell + jitter (0.004), "kick", 1.0f, false });
                ++numRare;
            }
        }

        const auto onRareCells = [] (const std::vector<ScoreNote>& notes)
        {
            auto count = 0;

            for (const auto& note : notes)
                count += note.tick % 480 != 0 ? 1 : 0;

            return count;
        };

        hvd::QuantizeOptions nearest;
        nearest.weighRareCells = false;
        nearest.allowTriplets = false;
        auto weighed = nearest;
        weighed.weighRareCells = true;

        const auto plain = hvd::quantizeHits (hits, fast, nearest);
        const auto result = hvd::quantizeHits (hits, fast, weighed);
        std::printf ("  rare cells at 190 BPM: %d of %d notes on sixteenth cells by the nearest cell, %d when weighed (played %d); share %.3f, spread %.2f cells, width %.2f\n",
                     onRareCells (plain.notes), static_cast<int> (plain.notes.size()), onRareCells (result.notes), numRare,
                     result.rareCellShare, result.spreadCells, result.rareCellWidth);

        // 가장 가까운 칸에 놓으면 8분음표로 친 것이 여럿 옆 칸으로 간다. 가려 보면 거의 가지 않고, 제자리에 친 16분음표 킥은 남는다.
        CHECK (onRareCells (plain.notes) > 20 + numRare && onRareCells (result.notes) <= numRare + 6);
        CHECK (result.rareCellShare < 0.1 && result.rareCellWidth < 0.4 && result.rareCellWidth >= 0.2 && result.spreadCells > 0.2 && result.spreadCells < 0.4);
        CHECK (plain.rareCellWidth == 0.5 && plain.spreadCells == 0.0);

        auto keptRare = 0;

        for (int bar = 3; bar < 48; bar += 8)
            keptRare += findNote (result.notes, (bar * 16 + 7) * 240, "kick") != nullptr ? 1 : 0;

        CHECK (keptRare == numRare);
        CHECK (result.numUncertain < plain.numUncertain);

        // 16분음표를 자주 치는 곡(120 BPM, 흔들림 15ms)은 가려 보아도 그대로다: 가장 가까운 칸에 놓은 것과 같다.
        const hvd::TempoMap moderate (120.0, 0.0);
        std::vector<hvd::PlayedHit> sixteenths;

        for (int i = 0; i < 16 * 16; ++i)
            if (i % 2 == 0 || i % 16 >= 8)
                sixteenths.push_back ({ i * 0.125 + jitter (0.015), i % 4 == 0 ? "kick" : "hihat_closed", 0.9f, false });

        const auto same = hvd::quantizeHits (sixteenths, moderate, weighed);
        const auto asPlain = hvd::quantizeHits (sixteenths, moderate, nearest);
        auto equal = same.notes.size() == asPlain.notes.size();

        for (std::size_t i = 0; i < same.notes.size() && equal; ++i)
            equal = same.notes[i].tick == asPlain.notes[i].tick && same.notes[i].pad == asPlain.notes[i].pad;

        CHECK (equal && same.notes.size() == sixteenths.size() && same.rareCellWidth > 0.45 && same.rareCellShare > 0.25);

        // 곧은 박에 친 것이 48타보다 적으면 가려 보지 않는다
        std::vector<hvd::PlayedHit> few (hits.begin(), hits.begin() + 40);
        const auto notWeighed = hvd::quantizeHits (few, fast, weighed);
        CHECK (notWeighed.rareCellWidth == 0.5 && notWeighed.spreadCells == 0.0);
    }
}

/** 흔들림이 정규분포에 가까운 연주 (고른 난수 넷의 합)와 그것이 놓여야 할 칸. 난수의 씨앗은 고정이다. */
struct JitteredPlaying
{
    JitteredPlaying (double bpm, double firstBeat, double sigmaSeconds, std::uint32_t seed)
        : tempo (bpm, firstBeat), sigma (sigmaSeconds), state (seed)
    {
    }

    double random()
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<double> (state >> 8) / 16777216.0;
    }

    /** tick 자리에 pad를 친다. 표준편차 sigma초로 흔든다. */
    void add (std::int64_t tick, const char* pad, float velocity = 1.0f)
    {
        const auto wobble = (random() + random() + random() + random() - 2.0) * sigma / std::sqrt (4.0 / 12.0);

        hits.push_back ({ tempo.secondsAt (static_cast<double> (tick) / hvd::ticksPerBeat) + wobble, pad, velocity, false });
        expected.push_back (makeNote (tick, pad));
    }

    /** 8비트 한 마디의 앞 beats박: 8분음표 하이햇, 1·3박의 킥, 2·4박의 스네어. */
    void addGroove (int bar, int beats = 4)
    {
        const auto start = static_cast<std::int64_t> (bar) * 3840;

        for (int beat = 0; beat < beats; ++beat)
        {
            add (start + beat * 960, "hihat_closed", 0.9f);
            add (start + beat * 960 + 480, "hihat_closed", 0.9f);
            add (start + beat * 960, beat % 2 == 0 ? "kick" : "snare");
        }
    }

    /** 놓여야 할 칸 가운데 음표가 놓인 수. */
    int numInPlace (const hvd::QuantizeResult& result, std::size_t from = 0, std::size_t to = static_cast<std::size_t> (-1)) const
    {
        auto count = 0;

        for (auto i = from; i < std::min (to, expected.size()); ++i)
            count += findNote (result.notes, expected[i].tick, expected[i].pad) != nullptr ? 1 : 0;

        return count;
    }

    hvd::TempoMap tempo;
    double sigma;
    std::uint32_t state;
    std::vector<hvd::PlayedHit> hits;
    std::vector<hvd::ScoreNote> expected;    // 틱과 패드만 쓴다
};

/** 정박 보정: 박마다 다른 칸 수로 놓기 (셋잇단 느낌 곡의 곧은 박, 촘촘한 줄, 이어진 셋잇단 줄). */
void testQuantizeBeatCells()
{
    // 그 박을 조판이 몇 칸으로 그리는지
    const auto drawnCells = [] (const hvd::QuantizeResult& result, const hvd::TempoMap& tempo, int bar, int beat)
    {
        hvd::Score score;
        score.tempo = tempo;
        score.notes = result.notes;

        const auto bars = hvd::layoutBars (score, bar, 1);
        return bars[0].beats[static_cast<std::size_t> (beat)].division;
    };

    // 1. 셋잇단 느낌의 곡(division 3) 속의 16분음표 필인 (100 BPM, 흔들림 10ms): 셔플 박은 3칸 그대로, 필인의 박만 4칸으로 놓는다.
    {
        JitteredPlaying played (100.0, 0.5, 0.010, 8642u);
        auto numFills = 0;

        for (int bar = 0; bar < 12; ++bar)
        {
            const auto start = static_cast<std::int64_t> (bar) * 3840;

            for (int beat = 0; beat < 4; ++beat)
            {
                // 넷째 마디마다 3·4박이 스네어와 탐의 16분음표 필인이다.
                if (bar % 4 == 3 && beat >= 2)
                {
                    for (int i = 0; i < 4; ++i)
                        played.add (start + beat * 960 + i * 240, beat == 2 ? "snare" : i < 2 ? "tom_high" : "tom_floor");

                    ++numFills;
                    continue;
                }

                played.add (start + beat * 960, "ride", 0.9f);
                played.add (start + beat * 960 + 640, "ride", 0.9f);
                played.add (start + beat * 960, beat % 2 == 0 ? "kick" : "snare");

                if (beat == 1)
                    played.add (start + beat * 960 + 320, "snare", 0.4f);
            }
        }

        hvd::QuantizeOptions shuffle;
        shuffle.division = 3;

        auto noStraight = shuffle;
        noStraight.allowStraight = false;

        const auto result = hvd::quantizeHits (played.hits, played.tempo, shuffle);
        const auto old = hvd::quantizeHits (played.hits, played.tempo, noStraight);

        std::printf ("  sixteenth fills in a shuffle at 100 BPM: %d of %d notes in place, %d of %d fill beats in four cells (without the rule: %d in place)\n",
                     played.numInPlace (result), static_cast<int> (played.expected.size()), result.numStraightBeats, numFills, played.numInPlace (old));
        CHECK (result.notes.size() == played.expected.size() && played.numInPlace (result) == static_cast<int> (played.expected.size()));
        CHECK (result.numStraightBeats == numFills && result.numTripletBeats == 0);
        CHECK (drawnCells (result, played.tempo, 3, 2) == 4 && drawnCells (result, played.tempo, 3, 1) == 3);
        CHECK (old.numStraightBeats == 0 && allOnGrid (old.notes, 320) && played.numInPlace (old) < static_cast<int> (played.expected.size()));
    }

    // 곧은 박으로 보는 기준 (지금의 셋잇단 판단을 뒤집은 것): 16분음표의 둘째·넷째 자리에 모두 쳐야 하고,
    // 셋잇단 느낌 곡의 촘촘한 필인인 여섯잇단 자리(박의 1/6, 5/6)에 친 것은 곧은 박이 아니다.
    {
        hvd::QuantizeOptions shuffle;
        shuffle.division = 3;
        shuffle.removeLean = false;

        const hvd::TempoMap tempo (100.0, 0.0);
        const auto beat = 0.6;
        const auto playedAt = [&] (std::initializer_list<double> fractions)
        {
            std::vector<hvd::PlayedHit> hits;

            for (const auto fraction : fractions)
                hits.push_back ({ fraction * beat, "snare", 1.0f, false });

            return hvd::quantizeHits (hits, tempo, shuffle);
        };

        const auto ticksOf = [] (const hvd::QuantizeResult& result)
        {
            std::vector<std::int64_t> ticks;

            for (const auto& note : result.notes)
                ticks.push_back (note.tick);

            return ticks;
        };

        using Ticks = std::vector<std::int64_t>;
        CHECK (ticksOf (playedAt ({ 0.0, 0.25, 0.5, 0.75 })) == Ticks ({ 0, 240, 480, 720 }));
        CHECK (ticksOf (playedAt ({ 0.0, 0.26, 0.74 })) == Ticks ({ 0, 240, 720 }));      // 둘째·넷째 자리
        CHECK (ticksOf (playedAt ({ 0.0, 0.25, 0.5 })) == Ticks ({ 0, 320, 640 }));       // 넷째 자리가 없다: 3칸 그대로
        CHECK (ticksOf (playedAt ({ 0.0, 2.0 / 3.0 })) == Ticks ({ 0, 640 }));            // 셔플의 한 박
        CHECK (ticksOf (playedAt ({ 0.0, 0.29, 0.71 })) == Ticks ({ 0, 320, 640 }));      // 셋잇단 자리 쪽으로 치우친 것
        CHECK (playedAt ({ 0.0, 0.17, 0.5, 0.83 }).numStraightBeats == 0);                // 여섯잇단 자리
        CHECK (playedAt ({ 0.0, 0.25, 0.5, 0.75 }).numStraightBeats == 1);

        // 받지 않으면 3칸 그대로다
        shuffle.allowStraight = false;
        CHECK (playedAt ({ 0.0, 0.25, 0.5, 0.75 }).numStraightBeats == 0 && allOnGrid (playedAt ({ 0.0, 0.25, 0.5, 0.75 }).notes, 320));
    }

    // 새 규칙을 모두 끈 것: 박의 칸 수는 전처럼 곧은 곡의 셋잇단 박만 박마다 가린다.
    hvd::QuantizeOptions before;
    before.allowTripletRuns = false;
    before.allowStraight = false;
    before.allowFinerCells = false;

    const auto sameNotes = [] (const hvd::QuantizeResult& a, const hvd::QuantizeResult& b)
    {
        auto same = a.notes.size() == b.notes.size() && a.numMerged == b.numMerged && a.numUncertain == b.numUncertain;

        for (std::size_t i = 0; i < a.notes.size() && same; ++i)
            same = a.notes[i].tick == b.notes[i].tick && a.notes[i].pad == b.notes[i].pad && a.notes[i].flags == b.notes[i].flags
                && a.notes[i].extras.size() == b.notes[i].extras.size();

        return same;
    };

    // 새 규칙이 칸 수를 바꾼 박
    const auto numChanged = [] (const hvd::QuantizeResult& result)
    {
        return result.numRunBeats + result.numStraightBeats + result.numThirtySecondBeats + result.numSextupletBeats;
    };

    // 평범한 한 마디: 하이햇은 짝수 마디에 8분음표, 홀수 마디에 16분음표. 킥과 스네어, 스네어 고스트, 16분음표 엇박의 킥,
    // 넷째 마디마다 스네어와 탐의 16분음표 필인 (여덟).
    const auto addPlainBar = [] (JitteredPlaying& played, int bar)
    {
        const auto start = static_cast<std::int64_t> (bar) * 3840;

        for (int i = 0; i < 16; ++i)
            if (bar % 2 == 1 || i % 2 == 0)
                played.add (start + i * 240, "hihat_closed", 0.9f);

        played.add (start, "kick");
        played.add (start + 960, "snare");
        played.add (start + 1200, "snare", 0.4f);
        played.add (start + 1680, "kick");
        played.add (start + 1920, "kick");
        played.add (start + 2880, "snare");

        if (bar % 4 == 2)
        {
            played.add (start + 3120, "kick");
            played.add (start + 3600, "kick");
        }

        if (bar % 4 == 3)
            for (int i = 0; i < 8; ++i)
                played.add (start + 2160 + i * 240, i < 3 ? "snare" : i < 5 ? "tom_high" : "tom_floor");
    };

    // 2. 평범한 8분·16분음표 연주는 그대로다: 새 규칙이 걸리는 박이 없고, 새 규칙을 끈 것과 음표가 같다
    //    (흔들림 표준편차 10ms와 15ms. 느린 곡은 25ms까지). 20ms, 25ms로 흔들면 빠른 곡에서 드물게 걸린다 (수를 적는다).
    {
        auto wrongAt20 = 0, wrongAt25 = 0, beatsEach = 0;

        for (const auto bpm : { 90.0, 110.0, 130.0, 150.0, 170.0, 190.0 })
        {
            for (const auto sigma : { 0.010, 0.015, 0.020, 0.025 })
            {
                JitteredPlaying played (bpm, 0.5, sigma, 7919u);

                for (int bar = 0; bar < 32; ++bar)
                    addPlainBar (played, bar);

                const auto result = hvd::quantizeHits (played.hits, played.tempo);

                if (sigma < 0.018 || bpm < 100.0)
                {
                    CHECK (numChanged (result) == 0);
                    CHECK (sameNotes (result, hvd::quantizeHits (played.hits, played.tempo, before)));
                }

                (sigma > 0.022 ? wrongAt25 : sigma > 0.018 ? wrongAt20 : beatsEach) += numChanged (result);
            }

            beatsEach = 32 * 4;
        }

        std::printf ("  plain eighths and sixteenths at 90 to 190 BPM: beats the new rules changed, of %d: %d when shaken by 20 ms, %d by 25 ms\n",
                     6 * beatsEach, wrongAt20, wrongAt25);
    }

    // 3. 느린 곡의 32분음표 필인 (90 BPM: 32분음표 한 칸 83ms, 흔들림 10ms). 마디마다 넷째 박의 끝에 스네어 넷(반 박)이나 여덟(한 박).
    //    그 박만 8칸으로 놓고 음표가 모두 제 칸에 놓인다. 새 규칙이 없으면 16분음표 칸에서 겹쳐 합쳐진다.
    {
        JitteredPlaying played (90.0, 0.5, 0.010, 4242u);

        for (int bar = 0; bar < 8; ++bar)
        {
            const auto start = static_cast<std::int64_t> (bar) * 3840;
            const auto numNotes = bar % 2 == 0 ? 4 : 8;

            played.addGroove (bar, 3);
            played.add (start + 2880, "hihat_closed", 0.9f);
            played.add (start + 2880, "kick");

            for (int i = 0; i < numNotes; ++i)
                played.add (start + 3840 - (numNotes - i) * 120, "snare", i % 2 == 0 ? 0.9f : 1.0f);
        }

        played.addGroove (8);

        const auto result = hvd::quantizeHits (played.hits, played.tempo);
        const auto old = hvd::quantizeHits (played.hits, played.tempo, before);

        std::printf ("  thirty-second fills at 90 BPM: %d of %d notes in place, %d beats in eight cells, merged %d (without the rule: %d in place, merged %d)\n",
                     played.numInPlace (result), static_cast<int> (played.expected.size()), result.numThirtySecondBeats, result.numMerged,
                     played.numInPlace (old), old.numMerged);
        CHECK (result.notes.size() == played.expected.size() && played.numInPlace (result) == static_cast<int> (played.expected.size()));
        CHECK (result.numThirtySecondBeats == 8 && result.numSextupletBeats == 0 && result.numTripletBeats == 0 && result.numMerged == 0);
        CHECK (drawnCells (result, played.tempo, 0, 3) == 8 && drawnCells (result, played.tempo, 1, 3) == 8 && drawnCells (result, played.tempo, 1, 2) == 4);
        CHECK (allOnGrid (old.notes, 240) && old.numMerged >= 8 && old.notes.size() < played.expected.size());
    }

    // 4. 여섯잇단 필인 (100 BPM: 여섯잇단 한 칸 100ms, 흔들림 10ms). 짝수 마디는 넷째 박의 앞 절반이 8분음표(킥과 하이햇)이고
    //    뒤 절반이 여섯잇단 셋, 홀수 마디는 한 박을 스네어와 탐 여섯으로 채운다. 둘 다 6칸의 박이다.
    {
        JitteredPlaying played (100.0, 0.5, 0.010, 1357u);

        for (int bar = 0; bar < 8; ++bar)
        {
            const auto beat = static_cast<std::int64_t> (bar) * 3840 + 2880;
            played.addGroove (bar, 3);

            if (bar % 2 == 0)
            {
                played.add (beat, "hihat_closed", 0.9f);
                played.add (beat, "kick");
                played.add (beat + 480, "snare");
                played.add (beat + 640, "tom_high");
                played.add (beat + 800, "tom_floor");
            }
            else
            {
                for (int i = 0; i < 6; ++i)
                    played.add (beat + i * 160, i < 2 ? "snare" : i < 4 ? "tom_high" : "tom_floor", i % 2 == 0 ? 0.9f : 1.0f);
            }
        }

        played.addGroove (8);

        const auto result = hvd::quantizeHits (played.hits, played.tempo);
        const auto old = hvd::quantizeHits (played.hits, played.tempo, before);

        std::printf ("  sextuplet fills at 100 BPM: %d of %d notes in place, %d beats in six cells (without the rule: %d in place)\n",
                     played.numInPlace (result), static_cast<int> (played.expected.size()), result.numSextupletBeats, played.numInPlace (old));
        CHECK (result.notes.size() == played.expected.size() && played.numInPlace (result) == static_cast<int> (played.expected.size()));
        CHECK (result.numSextupletBeats == 8 && result.numThirtySecondBeats == 0 && result.numTripletBeats == 0);
        CHECK (drawnCells (result, played.tempo, 0, 3) == 6 && drawnCells (result, played.tempo, 1, 3) == 6 && drawnCells (result, played.tempo, 0, 2) == 4);
        CHECK (played.numInPlace (old) < static_cast<int> (played.expected.size()));
    }

    // 5. 칸이 60ms보다 짧으면 보지 않는다 (흔들림 10ms): 130 ~ 160 BPM의 32분음표(58 ~ 47ms)와 170 BPM의 여섯잇단(59ms)은 전과 같다.
    //    그 32분음표가 칸이 더 긴 여섯잇단(77 ~ 63ms)으로 읽히지도 않는다. 150 BPM의 여섯잇단(67ms)은 6칸으로 놓는다.
    {
        const auto fillAt = [] (double bpm, int cells)
        {
            JitteredPlaying played (bpm, 0.5, 0.010, 2468u);

            for (int bar = 0; bar < 6; ++bar)
            {
                played.addGroove (bar, 3);

                for (int i = 0; i < cells; ++i)
                    played.add (static_cast<std::int64_t> (bar) * 3840 + 2880 + i * (960 / cells), "snare", i % 2 == 0 ? 0.9f : 1.0f);
            }

            played.addGroove (6);
            return played;
        };

        for (const auto bpm : { 130.0, 140.0, 150.0, 160.0 })
        {
            const auto thirtySeconds = fillAt (bpm, 8);
            const auto tooShort = hvd::quantizeHits (thirtySeconds.hits, thirtySeconds.tempo);
            CHECK (numChanged (tooShort) == 0 && sameNotes (tooShort, hvd::quantizeHits (thirtySeconds.hits, thirtySeconds.tempo, before)));
        }

        const auto fastSextuplets = fillAt (170.0, 6), sextuplets = fillAt (150.0, 6);
        const auto alsoTooShort = hvd::quantizeHits (fastSextuplets.hits, fastSextuplets.tempo);
        const auto longEnough = hvd::quantizeHits (sextuplets.hits, sextuplets.tempo);

        CHECK (numChanged (alsoTooShort) == 0 && sameNotes (alsoTooShort, hvd::quantizeHits (fastSextuplets.hits, fastSextuplets.tempo, before)));
        CHECK (longEnough.numSextupletBeats == 6 && sextuplets.numInPlace (longEnough) >= static_cast<int> (sextuplets.expected.size()) - 2);
    }

    // 함께 친 것으로 묶는 기준. 한 패드를 두 키로 겹쳐 누른 것(12ms)은 타격 하나다: 줄이 끊기지 않는다 (135 BPM의 여섯잇단).
    // 손으로 치는 북 둘이 30ms 벌어진 것은 따로 친 타격이다: 빠른 32분음표(150 BPM, 50ms)의 이웃한 둘이 하나로 묶여
    // 여섯잇단 간격(67ms)처럼 보이지 않는다.
    {
        const hvd::TempoMap moderate (135.0, 0.0);
        const auto cell = 60.0 / 135.0 / 6.0;
        const auto pressedTwice = hvd::quantizeHits ({ { 0.0, "kick", 1.0f, false }, { 0.002, "hihat_closed", 0.9f, false },
                                                       { 3.0 * cell, "snare", 0.9f, false }, { 4.0 * cell, "snare", 0.9f, false },
                                                       { 4.0 * cell + 0.012, "snare", 0.9f, false }, { 5.0 * cell, "snare", 0.9f, false },
                                                       { 6.0 * cell, "snare", 1.0f, false } }, moderate);
        CHECK (pressedTwice.numSextupletBeats == 1 && pressedTwice.notes.size() == 6 && pressedTwice.numMerged == 1);
        CHECK (findNote (pressedTwice.notes, 480, "snare") != nullptr && findNote (pressedTwice.notes, 640, "snare") != nullptr
                   && findNote (pressedTwice.notes, 800, "snare") != nullptr && findNote (pressedTwice.notes, 960, "snare") != nullptr);

        const hvd::TempoMap fast (150.0, 0.0);
        const std::vector<hvd::PlayedHit> rushed { { 0.216, "snare", 0.9f, false }, { 0.260, "snare", 1.0f, false }, { 0.280, "tom_high", 0.9f, false },
                                                   { 0.336, "tom_high", 1.0f, false }, { 0.400, "kick", 1.0f, false }, { 0.404, "crash1", 0.9f, false } };
        const auto apart = hvd::quantizeHits (rushed, fast);
        CHECK (numChanged (apart) == 0 && sameNotes (apart, hvd::quantizeHits (rushed, fast, before)));
    }

    // 6. 받아 적기의 짧은 토막 (구간 반복의 한 바퀴, 수십 타). 평범한 토막에서는 걸리지 않고, 필인만 친 토막에서는 걸린다.
    {
        JitteredPlaying plain (120.0, 0.0, 0.015, 3141u);
        addPlainBar (plain, 0);
        addPlainBar (plain, 1);

        const auto plainResult = hvd::quantizeHits (plain.hits, plain.tempo);
        CHECK (numChanged (plainResult) == 0 && sameNotes (plainResult, hvd::quantizeHits (plain.hits, plain.tempo, before)));

        // 탐을 돌며 여섯잇단 여섯과 다음 박의 킥과 크래시 (100 BPM). 박의 격자는 악보의 것이다.
        const hvd::TempoMap tempo (100.0, 0.0);
        std::vector<hvd::PlayedHit> fill;
        const char* pads[] = { "snare", "tom_high", "tom_high", "tom_mid", "tom_floor", "tom_floor" };

        for (int i = 0; i < 6; ++i)
            fill.push_back ({ 1.8 + i * 0.1 + (i % 2 == 0 ? 0.006 : -0.004), pads[i], 0.9f, false });

        fill.push_back ({ 2.4 + 0.004, "kick", 1.0f, false });
        fill.push_back ({ 2.4 + 0.012, "crash1", 0.9f, false });

        const auto fillResult = hvd::quantizeHits (fill, tempo);
        auto inARow = fillResult.notes.size() == 8 && fillResult.numSextupletBeats == 1 && fillResult.numUncertain == 0;

        for (std::size_t i = 0; i < 6 && inARow; ++i)
            inARow = findNote (fillResult.notes, 2880 + static_cast<std::int64_t> (i) * 160, pads[i]) != nullptr;

        CHECK (inARow && findNote (fillResult.notes, 3840, "kick") != nullptr && findNote (fillResult.notes, 3840, "crash1") != nullptr);

        // 사건 셋까지의 짧은 꾸밈은 그대로 둔다: 여섯잇단 둘과 다음 박
        const auto ruff = hvd::quantizeHits ({ { 2.2, "snare", 0.8f, false }, { 2.3, "snare", 0.9f, false }, { 2.4, "snare", 1.0f, false } }, tempo);
        CHECK (numChanged (ruff) == 0 && allOnGrid (ruff.notes, 240));
    }

    // 7. 하이햇을 16분음표로 치는데 킥·스네어 쪽 손이 50ms 늦다 (120 BPM: 32분음표 한 칸 62.5ms). 32분음표처럼 번갈아 놓이지만
    //    심벌과 북이 한 칸에 놓인 것은 어긋난 화음일 수 있다: 8칸으로 놓지 않는다. 같은 패드나 손으로 치는 북끼리 겹쳐야 한다.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        std::vector<hvd::PlayedHit> lagging, drums;

        for (int i = 0; i < 16; ++i)
        {
            lagging.push_back ({ i * 0.125, "hihat_closed", 0.9f, false });
            lagging.push_back ({ i * 0.125 + 0.050, i % 4 == 2 ? "snare" : "kick", 1.0f, false });

            // 같은 간격으로 스네어와 탐을 번갈아 친 것은 32분음표다.
            drums.push_back ({ i * 0.125, "snare", 0.9f, false });
            drums.push_back ({ i * 0.125 + 0.0625, "tom_high", 1.0f, false });
        }

        const auto chords = hvd::quantizeHits (lagging, tempo);
        CHECK (numChanged (chords) == 0 && allOnGrid (chords.notes, 240) && chords.notes.size() == lagging.size());

        // (제자리에 친 것이라 치우침은 재지 않는다. 절반이 16분음표 두 칸의 한가운데여서 가운뎃값이 뜻이 없다.)
        hvd::QuantizeOptions asPlayed;
        asPlayed.removeLean = false;

        const auto rolled = hvd::quantizeHits (drums, tempo, asPlayed);
        CHECK (rolled.numThirtySecondBeats == 4 && rolled.notes.size() == drums.size() && findNote (rolled.notes, 120, "tom_high") != nullptr
                   && findNote (rolled.notes, 240, "snare") != nullptr);
    }

    // 8. 8칸이 된 박에서도 이어서 낸 타격이 리듬인지는 16분음표 칸으로 가른다 (90 BPM: 16분음표 167ms, 32분음표 83ms).
    //    85ms 뒤의 더블은 음표에 붙고, 32분음표 칸의 음표로 갈라지지 않는다.
    {
        const hvd::TempoMap tempo (90.0, 0.0);
        const auto cell = 60.0 / 90.0 / 8.0;
        std::vector<hvd::PlayedHit> hits { { 0.0, "tom_floor", 1.0f, false }, { 0.085, "tom_floor", 0.8f, true } };

        for (int i = 4; i <= 8; ++i)
            hits.push_back ({ i * cell, "snare", i % 2 == 0 ? 0.9f : 1.0f, false });

        const auto result = hvd::quantizeHits (hits, tempo);
        const auto* tom = findNote (result.notes, 0, "tom_floor");
        CHECK (result.numThirtySecondBeats == 1 && result.notes.size() == 6 && tom != nullptr && tom->extras.size() == 1);
        CHECK (findNote (result.notes, 600, "snare") != nullptr && findNote (result.notes, 960, "snare") != nullptr);
    }

    // 9. 다 같이 늦게 친 줄 (135 BPM: 여섯잇단 한 칸 74ms). 스네어 넷을 8분음표 자리부터 다음 박까지 고르게 치되 통째로 늦는다.
    {
        const hvd::TempoMap tempo (135.0, 0.0);
        const auto beat = 60.0 / 135.0;
        const auto rollAt = [&] (double lateCells)
        {
            std::vector<hvd::PlayedHit> hits { { 0.0, "kick", 1.0f, false }, { 0.0, "hihat_closed", 0.9f, false } };

            for (int i = 0; i < 4; ++i)
                hits.push_back ({ (3.0 + i + lateCells) * beat / 6.0, "snare", i % 2 == 0 ? 0.9f : 1.0f, false });

            return hvd::quantizeHits (hits, tempo);
        };

        const auto onTheCells = [] (const hvd::QuantizeResult& result)
        {
            return result.numSextupletBeats == 1 && findNote (result.notes, 480, "snare") != nullptr && findNote (result.notes, 640, "snare") != nullptr
                && findNote (result.notes, 800, "snare") != nullptr && findNote (result.notes, 960, "snare") != nullptr;
        };

        // 칸의 30% 늦은 것은 그 칸이다. 45% 늦은 것도 처음(8분음표 자리)과 끝(박)이 바탕 칸에 오는 쪽이라 애매하지 않다.
        CHECK (onTheCells (rollAt (0.3)) && rollAt (0.3).numUncertain == 0);
        CHECK (onTheCells (rollAt (0.45)) && rollAt (0.45).numUncertain == 0);

        // 55% 늦으면 가장 가까운 칸은 하나 뒤지만, 처음과 끝이 바탕 칸에 오는 쪽으로 놓고 애매한 음표로 표시한다.
        CHECK (onTheCells (rollAt (0.55)) && rollAt (0.55).numUncertain == 4);
    }
    // 10. 빠른 곡의 셋잇단 필인 (185 BPM: 박의 1/3 자리와 16분음표 자리가 27ms 사이, 흔들림 10ms). 두 박(음표 여섯)씩 이어진다.
    //    박마다 보면 3칸으로 못 가는 박이 남지만, 줄로 이어 보면 더 많이 3칸으로 간다.
    {
        JitteredPlaying played (185.0, 0.5, 0.010, 9001u);

        for (int bar = 0; bar < 16; ++bar)
        {
            played.addGroove (bar, 2);

            for (int i = 0; i < 6; ++i)
                played.add (static_cast<std::int64_t> (bar) * 3840 + 1920 + i * 320, i < 3 ? "snare" : i < 5 ? "tom_high" : "tom_floor");
        }

        played.addGroove (16);

        auto byBeat = hvd::QuantizeOptions();
        byBeat.allowTripletRuns = false;

        const auto result = hvd::quantizeHits (played.hits, played.tempo);
        const auto old = hvd::quantizeHits (played.hits, played.tempo, byBeat);

        std::printf ("  two-beat triplet fills at 185 BPM: %d of 32 beats in three cells looking at each beat, %d with runs (%d by runs); notes in place %d -> %d of %d\n",
                     old.numTripletBeats, result.numTripletBeats, result.numRunBeats, played.numInPlace (old), played.numInPlace (result),
                     static_cast<int> (played.expected.size()));
        CHECK (old.numRunBeats == 0 && old.numTripletBeats < 32 && result.numTripletBeats > old.numTripletBeats
                   && result.numRunBeats == result.numTripletBeats - old.numTripletBeats);
        CHECK (played.numInPlace (result) > played.numInPlace (old));
        CHECK (result.numThirtySecondBeats == 0 && result.numSextupletBeats == 0);
    }

    // 빠른 곡에서 16분음표 엇박(e, a)만 치는 박은 셋잇단 자리와 가장 헷갈린다: 흔들림 10ms에서는 줄로도 셋잇단으로 가지 않는다.
    for (const auto bpm : { 170.0, 190.0, 205.0 })
    {
        JitteredPlaying played (bpm, 0.3, 0.010, 104729u);

        for (int bar = 0; bar < 32; ++bar)
        {
            const auto start = static_cast<std::int64_t> (bar) * 3840;

            for (int i = 0; i < 4; ++i)
                played.add (start + i * 240, "hihat_closed", 0.9f);

            played.add (start, "kick");

            for (int beat = 1; beat < 4; ++beat)
            {
                played.add (start + beat * 960, beat == 2 ? "kick" : "snare");
                played.add (start + beat * 960 + 240, beat == 3 ? "tom_high" : "kick");
                played.add (start + beat * 960 + 720, beat == 3 ? "tom_floor" : "kick");
            }
        }

        const auto result = hvd::quantizeHits (played.hits, played.tempo);
        CHECK (result.numRunBeats == 0 && result.numThirtySecondBeats == 0 && result.numSextupletBeats == 0);
    }
}

void testStaffPlaces()
{
    using hvd::DrumPart;
    using hvd::NoteHead;

    struct Expected
    {
        const char* pad;
        int step;
        NoteHead head;
        bool openMark;
        DrumPart part;
    };

    const Expected expected[] = {
        // 표준 패드와 킷에 더한 패드 둘 (스네어 울림, 하이햇 스플래시)
        { "kick",         -3, NoteHead::normal,       false, DrumPart::kick },
        { "snare",         1, NoteHead::normal,       false, DrumPart::snare },
        { "snare_rim",     1, NoteHead::normal,       false, DrumPart::snare },
        { "sidestick",     1, NoteHead::cross,        false, DrumPart::snare },
        { "snare_buzz",    1, NoteHead::normal,       false, DrumPart::snare },
        { "hihat_closed",  5, NoteHead::cross,        false, DrumPart::hihat },
        { "hihat_half",    5, NoteHead::circledCross, false, DrumPart::hihat },
        { "hihat_open",    5, NoteHead::cross,        true,  DrumPart::hihat },
        { "hihat_pedal",  -5, NoteHead::cross,        false, DrumPart::hihat },
        { "hihat_splash", -5, NoteHead::cross,        true,  DrumPart::hihat },
        { "tom_high",      3, NoteHead::normal,       false, DrumPart::tomHigh },
        { "tom_mid",       2, NoteHead::normal,       false, DrumPart::tomMid },
        { "tom_floor",    -1, NoteHead::normal,       false, DrumPart::tomFloor },
        { "tom_low",      -2, NoteHead::normal,       false, DrumPart::tomFloor },
        { "crash1",        6, NoteHead::cross,        false, DrumPart::crash },
        { "crash2",        7, NoteHead::cross,        false, DrumPart::crash },
        { "china",         8, NoteHead::cross,        false, DrumPart::crash },
        { "crash_bright",  6, NoteHead::cross,        false, DrumPart::crash },
        { "crash_trash",   6, NoteHead::cross,        false, DrumPart::crash },
        { "crash_stack",   6, NoteHead::cross,        false, DrumPart::crash },
        { "ride",          4, NoteHead::cross,        false, DrumPart::ride },
        { "ride_bell",     4, NoteHead::diamond,      false, DrumPart::ride },
        { "ride_edge",     4, NoteHead::cross,        false, DrumPart::ride },

        // 표준 패드가 아닌 것은 이름으로 짐작한 악기의 자리에
        { "Kick_2",       -3, NoteHead::normal,       false, DrumPart::kick },
        { "clap",          1, NoteHead::normal,       false, DrumPart::snare },
        { "Hat_Open",      5, NoteHead::cross,        true,  DrumPart::hihat },
        { "hh_pedal",     -5, NoteHead::cross,        false, DrumPart::hihat },
        { "tom3",         -1, NoteHead::normal,       false, DrumPart::tomFloor },
        { "tom4",         -2, NoteHead::normal,       false, DrumPart::tomFloor },
        { "splash",        6, NoteHead::cross,        false, DrumPart::crash },
        { "Ride_Bell_2",   4, NoteHead::diamond,      false, DrumPart::ride },
    };

    for (const auto& item : expected)
    {
        const auto place = hvd::staffPlaceOf (item.pad);
        CHECK (place.known && place.step == item.step && place.head == item.head && place.openMark == item.openMark && place.part == item.part);
    }

    // 표준 패드는 모두 오선 둘레(-5 ~ 8)에 자리가 있고, 악기 묶음은 표의 것과 같다.
    for (const auto& pad : hvd::standardPads)
    {
        const auto place = hvd::staffPlaceOf (pad.id);
        CHECK (place.known && place.part == pad.part && place.step >= -5 && place.step <= 8);
    }

    // 어느 악기인지 모르면 가운데 줄
    const auto unknown = hvd::staffPlaceOf ("cowbell");
    CHECK (! unknown.known && unknown.step == 0 && unknown.head == NoteHead::normal && ! unknown.openMark);
    CHECK (! hvd::staffPlaceOf ("").known);
}

/** 조판한 박 하나를 글로: 칸 수, 쉼표 "r칸:꼬리", 기둥 "c칸:길이:꼬리"(점음표는 끝에 "."). 없는 박이면 빈 글. */
std::string shapeOf (const std::vector<hvd::LaidBar>& bars, std::size_t bar, std::size_t beat)
{
    if (bar >= bars.size() || beat >= bars[bar].beats.size())
        return {};

    const auto& laid = bars[bar].beats[beat];
    auto text = std::to_string (laid.division);

    for (const auto& rest : laid.rests)
        text += " r" + std::to_string (rest.slot) + ":" + std::to_string (rest.beams) + (rest.dotted ? "." : "");

    for (const auto& chord : laid.chords)
        text += " c" + std::to_string (chord.slot) + ":" + std::to_string (chord.length) + ":" + std::to_string (chord.beams) + (chord.dotted ? "." : "");

    return text;
}

/** 조판한 박의 기둥 하나. 없으면 nullptr. */
const hvd::LaidChord* chordAt (const std::vector<hvd::LaidBar>& bars, std::size_t bar, std::size_t beat, std::size_t chord)
{
    if (bar >= bars.size() || beat >= bars[bar].beats.size() || chord >= bars[bar].beats[beat].chords.size())
        return nullptr;

    return &bars[bar].beats[beat].chords[chord];
}

void testLayoutBars()
{
    using hvd::ScoreNote;

    // 16칸 표기(한 칸이 16분음표)의 한 마디: 8비트에 스네어 고스트 하나
    {
        hvd::Score score;

        for (const auto cell : { 0, 2, 4, 6, 8, 10, 12, 14 })
            score.notes.push_back (makeNote (cell * 240, "hihat_closed"));

        for (const auto cell : { 0, 6, 8 })
            score.notes.push_back (makeNote (cell * 240, "kick"));

        for (const auto cell : { 4, 12 })
            score.notes.push_back (makeNote (cell * 240, "snare"));

        score.notes.push_back (makeNote (3 * 240, "snare", ScoreNote::ghost));
        score.sortNotes();

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (bars.size() == 1 && bars[0].beats.size() == 4 && ! bars[0].beats[0].isTuplet());

        // 1박: 8분음표 + 16분음표 둘, 쉼표 없음. 2 ~ 4박: 8분음표 둘.
        CHECK (shapeOf (bars, 0, 0) == "4 c0:2:1 c2:1:2 c3:1:2");
        CHECK (shapeOf (bars, 0, 1) == "4 c0:2:1 c2:2:1" && shapeOf (bars, 0, 2) == "4 c0:2:1 c2:2:1" && shapeOf (bars, 0, 3) == "4 c0:2:1 c2:2:1");

        // 1박 칸 0의 머리는 아래에서 위로: 킥(-3), 하이햇(5).
        // note는 Score::notes의 번호다 (같은 틱에서는 패드 순이라 하이햇이 0, 킥이 1).
        const auto* first = chordAt (bars, 0, 0, 0);
        CHECK (first != nullptr && first->heads.size() == 2 && ! first->accent && ! first->flam && first->slashes == 0);

        if (first != nullptr && first->heads.size() == 2)
        {
            CHECK (first->heads[0].place.step == -3 && first->heads[0].place.part == hvd::DrumPart::kick && first->heads[0].note == 1);
            CHECK (first->heads[1].place.step == 5 && first->heads[1].place.head == hvd::NoteHead::cross && first->heads[1].note == 0);
            CHECK (! first->heads[0].ghost && ! first->heads[0].uncertain);
        }

        // 1박 칸 3: 스네어 고스트 (하이햇 0·2, 킥 1 다음이라 3번)
        const auto* ghost = chordAt (bars, 0, 0, 2);
        CHECK (ghost != nullptr && ghost->heads.size() == 1 && ghost->heads[0].ghost && ghost->heads[0].place.step == 1 && ghost->heads[0].note == 3);

        // 2박: 칸 0에 하이햇과 스네어, 칸 2에 하이햇과 킥
        const auto* second = chordAt (bars, 0, 1, 1);
        CHECK (second != nullptr && second->heads.size() == 2 && score.notes[static_cast<std::size_t> (second->heads[0].note)].pad == "kick");
    }

    // 필인: 16분음표 넷씩. 앞의 두 박은 4분쉼표.
    {
        hvd::Score score;

        for (int cell = 8; cell < 12; ++cell)
            score.notes.push_back (makeNote (cell * 240, "snare"));

        score.notes.push_back (makeNote (12 * 240, "tom_high"));
        score.notes.push_back (makeNote (13 * 240, "tom_high"));
        score.notes.push_back (makeNote (14 * 240, "tom_mid"));
        score.notes.push_back (makeNote (15 * 240, "tom_floor"));

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "4 r0:0" && shapeOf (bars, 0, 1) == "4 r0:0");
        CHECK (shapeOf (bars, 0, 2) == "4 c0:1:2 c1:1:2 c2:1:2 c3:1:2" && shapeOf (bars, 0, 3) == "4 c0:1:2 c1:1:2 c2:1:2 c3:1:2");

        // 4박의 머리 자리: 탐 1(3), 탐 1, 탐 2(2), 플로어 탐(-1)
        const int steps[] = { 3, 3, 2, -1 };

        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto* chord = chordAt (bars, 0, 3, i);
            CHECK (chord != nullptr && chord->heads.size() == 1 && chord->heads[0].place.step == steps[i] && chord->heads[0].note == static_cast<int> (4 + i));
        }
    }

    // 점8분음표와 박 앞의 쉼표
    {
        hvd::Score score;
        score.notes.push_back (makeNote (0, "kick"));               // 1박: 칸 0과 3
        score.notes.push_back (makeNote (720, "snare"));
        score.notes.push_back (makeNote (960 + 480, "snare"));      // 2박: 칸 2만
        score.notes.push_back (makeNote (1920 + 720, "snare"));     // 3박: 칸 3만
        score.notes.push_back (makeNote (2880 + 240, "snare"));     // 4박: 칸 1만

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "4 c0:3:1. c3:1:2");         // 점8분 + 16분
        CHECK (shapeOf (bars, 0, 1) == "4 r0:1 c2:2:1");            // 8분쉼표 + 8분
        CHECK (shapeOf (bars, 0, 2) == "4 r0:1 r2:2 c3:1:2");       // 8분쉼표 + 16분쉼표 + 16분
        CHECK (shapeOf (bars, 0, 3) == "4 r0:2 c1:3:1.");           // 16분쉼표 + 점8분
    }

    // 박 위에만 있으면 4분음표. 8분음표 자리뿐이어도 4칸으로 그린다.
    {
        hvd::Score score;
        score.notes.push_back (makeNote (0, "kick"));
        score.notes.push_back (makeNote (960, "snare"));
        score.notes.push_back (makeNote (960 + 480, "snare"));

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "4 c0:4:0" && shapeOf (bars, 0, 1) == "4 c0:2:1 c2:2:1" && shapeOf (bars, 0, 2) == "4 r0:0");
    }

    // 셋잇단 박: 3칸. 빈 칸마다 셋잇단 8분쉼표.
    {
        hvd::Score score;

        for (const auto tick : { 0, 320, 640 })
            score.notes.push_back (makeNote (tick, "snare"));           // 1박: 셋 모두

        score.notes.push_back (makeNote (960 + 320, "tom_high"));       // 2박: 둘째만
        score.notes.push_back (makeNote (1920 + 640, "tom_mid"));       // 3박: 셋째만
        score.notes.push_back (makeNote (2880, "kick"));                // 4박: 첫째와 셋째
        score.notes.push_back (makeNote (2880 + 640, "kick"));

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "3 c0:1:1 c1:1:1 c2:1:1");
        CHECK (shapeOf (bars, 0, 1) == "3 r0:1 c1:2:0");
        CHECK (shapeOf (bars, 0, 2) == "3 r0:1 r1:1 c2:1:1");
        CHECK (shapeOf (bars, 0, 3) == "3 c0:2:0 c2:1:1");
        CHECK (bars.size() == 1 && bars[0].beats.size() == 4 && bars[0].beats[0].isTuplet());
    }

    // 32분음표가 든 박: 8칸
    {
        hvd::Score score;

        for (const auto tick : { 0, 120, 240, 480 })
            score.notes.push_back (makeNote (tick, "snare"));           // 1박: 칸 0, 1, 2, 4

        score.notes.push_back (makeNote (960 + 120, "snare"));          // 2박: 칸 1
        score.notes.push_back (makeNote (1920 + 360, "snare"));         // 3박: 칸 3, 6
        score.notes.push_back (makeNote (1920 + 720, "snare"));
        score.notes.push_back (makeNote (2880 + 600, "snare"));         // 4박: 칸 5

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "8 c0:1:3 c1:1:3 c2:2:2 c4:4:1");    // 32분 둘, 16분, 8분
        CHECK (shapeOf (bars, 0, 1) == "8 r0:3 c1:6:1.");                   // 32분쉼표 + 점8분 (7칸은 음표 하나로 못 적는다)
        CHECK (shapeOf (bars, 0, 2) == "8 r0:2 r2:3 c3:3:2. c6:2:2");       // 16분쉼표 + 32분쉼표 + 점16분 + 16분
        CHECK (shapeOf (bars, 0, 3) == "8 r0:1 r4:3 c5:3:2.");              // 8분쉼표 + 32분쉼표 + 점16분
    }

    // 여섯잇단: 6칸
    {
        hvd::Score score;

        for (const auto tick : { 0, 160, 320 })
            score.notes.push_back (makeNote (tick, "snare"));

        score.notes.push_back (makeNote (960 + 160, "snare"));
        score.notes.push_back (makeNote (960 + 480, "snare"));

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "6 c0:1:2 c1:1:2 c2:4:0");    // 여섯잇단 16분 둘 + 셋잇단 4분
        CHECK (shapeOf (bars, 0, 1) == "6 r0:2 c1:2:1 c3:2:1");      // 여섯잇단 16분쉼표 + 셋잇단 8분 둘 (3칸은 2칸으로 적는다)
        CHECK (bars.size() == 1 && bars[0].beats.size() == 4 && bars[0].beats[1].isTuplet());
    }

    // 어느 격자에도 안 놓이는 박은 가장 가까운 16분음표 자리로 옮겨 그린다. 박을 넘기지는 않는다.
    {
        hvd::Score score;

        for (const auto tick : { 0, 200, 500, 900 })
            score.notes.push_back (makeNote (tick, "snare"));

        score.notes.push_back (makeNote (960 + 240, "snare"));      // 16분음표 자리와 셋잇단 자리가 섞인 박
        score.notes.push_back (makeNote (960 + 320, "kick"));

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "4 c0:1:2 c1:1:2 c2:1:2 c3:1:2");
        CHECK (shapeOf (bars, 0, 1) == "4 r0:2 c1:3:1.");

        const auto* chord = chordAt (bars, 0, 1, 0);
        CHECK (chord != nullptr && chord->heads.size() == 2);
    }

    // 기둥의 표시: 악센트·플램은 하나라도 있으면 켠다. 사선은 뒤따르는 타격이 가장 많은 음표로 (하나면 1, 둘 이상이면 3).
    {
        hvd::Score score;
        score.notes.push_back (makeNote (0, "snare", ScoreNote::accent));
        score.notes.push_back (makeNote (0, "kick"));
        score.notes.push_back (makeNote (240, "snare", ScoreNote::flam, 1));
        score.notes.push_back (makeNote (480, "snare", 0, 3));
        score.notes.push_back (makeNote (480, "tom_high", ScoreNote::uncertain, 1));
        score.notes.push_back (makeNote (720, "hihat_closed", ScoreNote::ghost | ScoreNote::uncertain, 2));

        const auto bars = hvd::layoutBars (score, 0, 1);
        const auto* accented = chordAt (bars, 0, 0, 0);
        const auto* flammed = chordAt (bars, 0, 0, 1);
        const auto* rolled = chordAt (bars, 0, 0, 2);
        const auto* last = chordAt (bars, 0, 0, 3);

        CHECK (accented != nullptr && accented->accent && ! accented->flam && accented->slashes == 0);
        CHECK (flammed != nullptr && flammed->flam && ! flammed->accent && flammed->slashes == 1);
        CHECK (rolled != nullptr && rolled->slashes == 3 && rolled->heads.size() == 2);
        CHECK (last != nullptr && last->slashes == 3 && last->heads.size() == 1 && last->heads[0].ghost && last->heads[0].uncertain);

        if (rolled != nullptr && rolled->heads.size() == 2)
        {
            CHECK (rolled->heads[0].place.step == 1 && ! rolled->heads[0].uncertain && rolled->heads[0].note == 3);
            CHECK (rolled->heads[1].place.step == 3 && rolled->heads[1].uncertain && rolled->heads[1].note == 4);
        }
    }

    // 머리는 아래에서 위로. 같은 자리의 머리(스네어와 림샷)는 둘 다 넣는다. 모르는 패드는 가운데 줄.
    {
        hvd::Score score;

        for (const auto* pad : { "crash1", "hihat_closed", "snare", "snare_rim", "kick", "hihat_pedal", "cowbell" })
            score.notes.push_back (makeNote (0, pad));

        score.sortNotes();

        const auto bars = hvd::layoutBars (score, 0, 1);
        const auto* chord = chordAt (bars, 0, 0, 0);
        CHECK (shapeOf (bars, 0, 0) == "4 c0:4:0" && chord != nullptr && chord->heads.size() == 7);

        if (chord != nullptr && chord->heads.size() == 7)
        {
            const int steps[] = { -5, -3, 0, 1, 1, 5, 6 };
            const char* pads[] = { "hihat_pedal", "kick", "cowbell", "snare", "snare_rim", "hihat_closed", "crash1" };

            for (std::size_t i = 0; i < 7; ++i)
            {
                const auto& head = chord->heads[i];
                CHECK (head.place.step == steps[i] && head.note >= 0 && score.notes[static_cast<std::size_t> (head.note)].pad == pads[i]);
            }

            CHECK (! chord->heads[2].place.known && chord->heads[3].place.known);
        }
    }

    // 악보의 끝을 넘는 마디는 쉼표만 든 마디로 채운다. 마디 수가 0 이하면 빈 결과.
    {
        hvd::Score score;
        score.notes.push_back (makeNote (3840 + 960, "snare"));    // 둘째 마디의 2박

        const auto bars = hvd::layoutBars (score, 1, 3);
        CHECK (bars.size() == 3);
        CHECK (shapeOf (bars, 0, 0) == "4 r0:0" && shapeOf (bars, 0, 1) == "4 c0:4:0" && shapeOf (bars, 0, 2) == "4 r0:0" && shapeOf (bars, 0, 3) == "4 r0:0");

        for (std::size_t bar = 1; bar < 3; ++bar)
            for (std::size_t beat = 0; beat < 4; ++beat)
                CHECK (shapeOf (bars, bar, beat) == "4 r0:0");

        CHECK (hvd::layoutBars (score, 0, 0).empty() && hvd::layoutBars (score, 0, -2).empty());

        // 첫 박 앞(음수 틱)의 마디. 줄 세우지 않은 악보여도 note는 Score::notes의 번호다.
        score.notes.push_back (makeNote (-480, "kick"));

        const auto pickup = hvd::layoutBars (score, -1, 1);
        const auto* chord = chordAt (pickup, 0, 3, 0);
        CHECK (shapeOf (pickup, 0, 0) == "4 r0:0" && shapeOf (pickup, 0, 3) == "4 r0:1 c2:2:1");
        CHECK (chord != nullptr && chord->heads.size() == 1 && chord->heads[0].note == 1);
    }

    // 3/4: 마디마다 세 박
    {
        hvd::Score score;
        score.tempo.beatsPerBar = 3;
        score.notes.push_back (makeNote (2880, "kick"));    // 둘째 마디의 첫 박

        const auto bars = hvd::layoutBars (score, 0, 2);
        CHECK (bars.size() == 2 && bars[0].beats.size() == 3 && bars[1].beats.size() == 3);
        CHECK (shapeOf (bars, 0, 2) == "4 r0:0" && shapeOf (bars, 1, 0) == "4 c0:4:0" && shapeOf (bars, 1, 1) == "4 r0:0");
    }

    // 아무 악보에서나 지켜지는 것: 음표마다 머리가 하나씩 제 박의 제 칸에 있고, 기둥은 칸 순이며 길이가 다음 기둥을 넘지 않고,
    // 쉼표는 첫 기둥 앞을 빈틈없이 채운다.
    {
        const char* pads[] = { "kick", "snare", "hihat_closed", "tom_floor", "crash2", "cowbell" };
        const int grids[] = { 240, 320, 120, 160, 7 };    // 16분음표, 셋잇단, 32분음표, 여섯잇단, 격자 없음
        std::uint32_t state = 0x0badcafeu;
        const auto random = [&state] (int below)
        {
            state = state * 1664525u + 1013904223u;
            return static_cast<int> ((state >> 8) % static_cast<std::uint32_t> (below));
        };

        // 박마다 격자 하나를 골라 음표를 몇 개 놓는다 (빈 박도 있다). 3/4, 마디 -2부터 9까지.
        hvd::Score score;
        score.tempo.beatsPerBar = 3;

        for (int beat = -6; beat < 30; ++beat)
        {
            const auto grid = grids[random (5)];

            for (auto count = random (6); count > 0; --count)
            {
                const auto offset = random (960 / grid) * grid;
                const auto* pad = pads[random (6)];
                const auto flags = static_cast<std::uint8_t> (random (16));
                score.notes.push_back (makeNote (static_cast<std::int64_t> (beat) * 960 + offset, pad, flags, random (4)));
            }
        }

        // 앞뒤로 빈 마디가 하나씩 더 든다
        const auto firstBar = -3, numBars = 14;
        const auto bars = hvd::layoutBars (score, firstBar, numBars);
        std::vector<int> seen (score.notes.size(), 0);
        auto sound = bars.size() == static_cast<std::size_t> (numBars);

        for (std::size_t bar = 0; bar < bars.size(); ++bar)
        {
            sound = sound && bars[bar].beats.size() == 3;

            for (std::size_t beat = 0; beat < bars[bar].beats.size(); ++beat)
            {
                const auto& laid = bars[bar].beats[beat];
                const auto division = laid.division;
                const auto beatTick = ((firstBar + static_cast<std::int64_t> (bar)) * 3 + static_cast<std::int64_t> (beat)) * 960;

                sound = sound && (division == 4 || division == 3 || division == 8 || division == 6);

                // 쉼표: 빈 박에는 4분쉼표 하나, 아니면 첫 기둥 앞까지
                auto slot = 0;

                for (const auto& rest : laid.rests)
                {
                    sound = sound && rest.slot == slot && ! rest.dotted && (! laid.isTuplet() || rest.beams == (division == 3 ? 1 : 2));
                    slot += laid.isTuplet() ? 1 : division >> rest.beams;
                }

                sound = sound && slot == (laid.chords.empty() ? division : laid.chords.front().slot);

                for (std::size_t i = 0; i < laid.chords.size() && sound; ++i)
                {
                    const auto& chord = laid.chords[i];
                    const auto next = i + 1 < laid.chords.size() ? laid.chords[i + 1].slot : division;

                    sound = chord.slot >= 0 && chord.slot < next && chord.length >= 1 && chord.slot + chord.length <= next && ! chord.heads.empty();

                    for (std::size_t h = 0; h < chord.heads.size() && sound; ++h)
                    {
                        const auto& head = chord.heads[h];
                        sound = head.note >= 0 && head.note < static_cast<int> (score.notes.size()) && (h == 0 || chord.heads[h - 1].place.step <= head.place.step);

                        if (! sound)
                            break;

                        const auto& note = score.notes[static_cast<std::size_t> (head.note)];
                        const auto offset = note.tick - beatTick;
                        ++seen[static_cast<std::size_t> (head.note)];

                        sound = offset >= 0 && offset < 960 && head.place.step == hvd::staffPlaceOf (note.pad).step
                             && head.ghost == ((note.flags & ScoreNote::ghost) != 0) && head.uncertain == ((note.flags & ScoreNote::uncertain) != 0)
                             && (offset % (960 / division) != 0 || offset / (960 / division) == chord.slot);
                    }
                }
            }
        }

        CHECK (sound);
        CHECK (std::all_of (seen.begin(), seen.end(), [] (int count) { return count == 1; }));
    }
}

/** 박 격자 고치기: 박과 마디를 세는 법만 바뀌고 음표가 울리는 시각은 그대로다. */
void testScoreEdit()
{
    using hvd::ScoreNote;

    const auto makeScore = []
    {
        hvd::Score score;
        score.tempo = hvd::TempoMap (120.0, 2.0);    // 2초가 첫 박
        score.numBars = 4;
        score.marks = { { 0, "A" }, { 2, "B" } };

        for (const auto tick : { 0, 240, 320, 960, 3840, 3840 * 3 + 2880 })
            score.notes.push_back ({ tick, tick % 480 == 0 ? "kick" : "snare", 0.9f, 0, {} });

        return score;
    };

    const auto timesOf = [] (const hvd::Score& score)
    {
        std::vector<double> times;

        for (const auto& note : score.notes)
            times.push_back (score.secondsOfTick (static_cast<double> (note.tick)));

        return times;
    };

    const auto sameTimes = [] (const std::vector<double>& a, const std::vector<double>& b)
    {
        auto same = a.size() == b.size();

        for (std::size_t i = 0; i < a.size() && same; ++i)
            same = std::abs (a[i] - b[i]) < 1.0e-9;

        return same;
    };

    const auto original = makeScore();
    const auto times = timesOf (original);
    CHECK (isNear (static_cast<float> (times[0]), 2.0f) && isNear (static_cast<float> (times[3]), 2.5f));

    // 템포를 두 배로 보면 틱과 마디가 두 배가 된다. 절반으로 되돌리면 처음 그대로다.
    {
        auto score = makeScore();
        hvd::scaleTempo (score, 2.0);
        CHECK (isNear (static_cast<float> (score.tempo.bpmAt (0.0)), 240.0f) && score.notes[1].tick == 480 && score.notes[2].tick == 640
                   && score.numBars == 8 && score.marks[1].bar == 4 && score.tempo.beatsPerBar == 4);
        CHECK (sameTimes (timesOf (score), times));

        hvd::scaleTempo (score, 0.5);
        CHECK (isNear (static_cast<float> (score.tempo.bpmAt (0.0)), 120.0f) && score.notes[1].tick == 240 && score.notes[2].tick == 320
                   && score.numBars == 4 && score.marks[1].bar == 2);
        CHECK (sameTimes (timesOf (score), times));

        // 절반: 16분음표 자리는 32분음표 자리가 되고, 마디는 올림해 음표를 다 담는다
        hvd::scaleTempo (score, 0.5);
        CHECK (isNear (static_cast<float> (score.tempo.bpmAt (0.0)), 60.0f) && score.notes[1].tick == 120 && score.notes[2].tick == 160
                   && score.numBars == 2 && score.barCount() == 2 && sameTimes (timesOf (score), times));

        // 0이나 음수 배율은 아무것도 하지 않는다
        const auto before = score.notes[1].tick;
        hvd::scaleTempo (score, 0.0);
        hvd::scaleTempo (score, -2.0);
        CHECK (score.notes[1].tick == before && isNear (static_cast<float> (score.tempo.bpmAt (0.0)), 60.0f));
    }

    // 마디줄을 한 박 뒤로: 음표는 제 마디에서 한 박 앞이 된다. 첫 마디의 첫 박에 있던 음표는 앞 마디로 넘어가므로
    // 마디 하나가 앞에 생긴다 (틱은 음수가 되지 않는다).
    {
        auto score = makeScore();
        hvd::shiftBarLines (score, 1);
        CHECK (score.notes[0].tick == 3840 - 960 && score.notes[3].tick == 3840 && score.notes[4].tick == 3840 + 2880
                   && score.numBars == 5 && score.marks[0].bar == 1 && score.marks[1].bar == 3);
        CHECK (sameTimes (timesOf (score), times));
        CHECK (isNear (static_cast<float> (score.secondsOfTick (0.0)), 0.5f));    // 새 첫 마디는 0.5초에서 시작한다

        // 한 박 앞으로 되돌리면 음표는 처음의 자리에서 한 마디 뒤다 (앞에 생긴 마디는 남는다)
        hvd::shiftBarLines (score, -1);
        CHECK (score.notes[0].tick == 3840 && score.notes[3].tick == 3840 + 960 && score.numBars == 5 && sameTimes (timesOf (score), times));
    }

    // 음표가 첫 마디의 첫 박에 없으면 마디가 늘지 않는다
    {
        auto score = makeScore();
        score.notes.erase (score.notes.begin(), score.notes.begin() + 3);    // 960부터
        hvd::shiftBarLines (score, 1);
        CHECK (score.notes[0].tick == 0 && score.numBars == 4 && score.marks[0].bar == 0);
    }

    // 첫 마디 앞에서 친 것(음수 틱)은 마디째 앞당겨 악보 안에 넣는다
    {
        auto score = makeScore();
        score.notes.push_back ({ -4000, "crash1", 1.0f, 0, {} });
        const auto before = timesOf (score);

        CHECK (hvd::keepNotesInBars (score) == 2);
        CHECK (score.notes.back().tick == -4000 + 2 * 3840 && score.notes[0].tick == 2 * 3840 && score.numBars == 6 && score.marks[0].bar == 2);
        CHECK (sameTimes (timesOf (score), before));
        CHECK (hvd::keepNotesInBars (score) == 0);
    }

    // 박을 다시 세기: 3/4에서도 마디 단위로 당긴다
    {
        auto score = makeScore();
        score.tempo.beatsPerBar = 3;
        score.notes.push_back ({ -100, "crash1", 1.0f, 0, {} });
        CHECK (hvd::keepNotesInBars (score) == 1 && score.notes.back().tick == -100 + 2880 && score.tempo.beatsPerBar == 3);
    }
}

/** 음표 찍기와 마디 복사. */
void testScoreTempoAndBars()
{
    const auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-9; };

    // 템포가 중간에 바뀌는 악보: 곡의 2초가 첫 박, 템포 120 (한 마디가 2초).
    hvd::Score score;
    score.tempo = hvd::TempoMap (120.0, 2.0);
    score.numBars = 8;
    score.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
    score.notes.push_back ({ 4 * 3840, "kick", 1.0f, 0, {} });     // 다섯째 마디의 첫 박: 10초
    score.notes.push_back ({ 6 * 3840, "snare", 1.0f, 0, {} });    // 일곱째 마디의 첫 박: 14초

    // 다섯째 마디부터 90: 그 앞은 그대로고, 그 마디부터 새 템포로 놓인다.
    hvd::setTempoFromBar (score, 4, 90.0);
    CHECK (score.tempo.getAnchors().size() == 2);
    CHECK (near (score.secondsOfTick (0.0), 2.0) && near (score.secondsOfTick (4.0 * 3840), 10.0));
    CHECK (near (score.secondsOfTick (6.0 * 3840), 10.0 + 8.0 * 60.0 / 90.0));
    CHECK (near (score.tempo.bpmAt (9.9), 120.0) && near (score.tempo.bpmAt (10.1), 90.0));
    CHECK (std::abs (score.tickOfSeconds (10.0 + 4.0 * 60.0 / 90.0) - 5.0 * 3840) < 1.0e-6);

    // 그 뒤에 또 바뀌고, 앞의 것을 다시 고치면 뒤의 기준점은 박은 그대로, 시각이 밀린다.
    hvd::setTempoFromBar (score, 6, 150.0);
    CHECK (score.tempo.getAnchors().size() == 3);
    hvd::setTempoFromBar (score, 4, 60.0);
    CHECK (score.tempo.getAnchors().size() == 3);
    CHECK (near (score.secondsOfTick (6.0 * 3840), 10.0 + 8.0));
    CHECK (near (score.tempo.bpmAt (18.5), 150.0) && near (score.tempo.getAnchors()[2].beat, 24.0));

    // 앞과 같은 템포로 정하면 기준점이 없어진다. 0이면 지운다.
    hvd::setTempoFromBar (score, 4, 120.0);
    CHECK (score.tempo.getAnchors().size() == 2 && near (score.secondsOfTick (6.0 * 3840), 14.0));
    hvd::setTempoFromBar (score, 6, 0.0);
    CHECK (score.tempo.getAnchors().size() == 1 && near (score.secondsOfTick (7.0 * 3840), 16.0));

    // 첫 마디의 템포: 첫 박의 시각은 그대로다. 첫 마디의 것은 지우지 않는다.
    hvd::setTempoFromBar (score, 0, 100.0);
    CHECK (score.tempo.getAnchors().size() == 1 && near (score.secondsOfTick (0.0), 2.0) && near (score.tempo.bpmAt (0.0), 100.0));
    hvd::setTempoFromBar (score, 0, 0.0);
    CHECK (score.tempo.getAnchors().size() == 1 && near (score.tempo.bpmAt (0.0), 100.0));
    CHECK (score.beatsPerBar() == 4);

    // 터무니없는 템포는 범위 안으로.
    hvd::setTempoFromBar (score, 2, 5000.0);
    CHECK (near (score.tempo.getAnchors().back().bpm, 400.0));
    hvd::setTempoFromBar (score, 2, 0.0);

    // 박자표: 음표의 틱은 그대로, 마디만 다시 센다 (8마디 × 4박 = 32박 → 3박씩 11마디).
    score.marks.push_back ({ 4, "A" });
    hvd::setBeatsPerBar (score, 3);
    CHECK (score.beatsPerBar() == 3 && score.ticksPerBar() == 2880 && score.notes[1].tick == 4 * 3840);
    CHECK (score.numBars == 11);
    CHECK (score.marks[0].bar == 5);    // 열여섯째 박(0부터)이 든 마디
    CHECK (score.barOfTick (4 * 3840) == 5);
    hvd::setBeatsPerBar (score, 99);
    CHECK (score.beatsPerBar() == 16);

    // 구간 이름표: 넣고, 바꾸고, 지운다. 마디 순으로 줄 선다.
    hvd::Score marked;
    hvd::setMark (marked, 2, "인트로");
    hvd::setMark (marked, 0, "처음");
    hvd::setMark (marked, 6, "사비");
    CHECK (marked.marks.size() == 3 && marked.marks[0].bar == 0 && marked.marks[1].text == "인트로" && marked.marks[2].bar == 6);
    hvd::setMark (marked, 2, "A");
    CHECK (marked.marks.size() == 3 && marked.marks[1].text == "A");
    hvd::setMark (marked, 2, "");
    CHECK (marked.marks.size() == 2 && marked.marks[1].bar == 6);
    hvd::setMark (marked, -1, "x");
    CHECK (marked.marks.size() == 2);
}

void testScoreNoteEdit()
{
    using hvd::NoteToggle;
    using hvd::ScoreNote;

    // 찍을 수 있는 자리의 패드는 악보에서 그 자리에 그려진다. 표준 패드 스물하나는 모두 찍을 수 있다.
    {
        auto consistent = true;
        auto numPads = 0;

        for (int step = -6; step <= 9; ++step)
        {
            for (const auto* pad : hvd::padsAtStaffStep (step))
            {
                consistent = consistent && hvd::staffPlaceOf (pad).step == step && hvd::findStandardPad (pad) != nullptr;
                ++numPads;
            }
        }

        CHECK (consistent && numPads == static_cast<int> (std::size (hvd::standardPads)));
        CHECK (hvd::padsAtStaffStep (0).empty() && hvd::padsAtStaffStep (-4).empty() && hvd::padsAtStaffStep (9).empty());
        CHECK (std::string_view (hvd::padsAtStaffStep (5).front()) == "hihat_closed" && std::string_view (hvd::padsAtStaffStep (1).front()) == "snare");

        // 마우스의 높이는 가장 가까운 자리로: 가운데 줄(0)과 맨 아랫줄(-4)은 찍는 자리가 아니다
        CHECK (hvd::nearestStaffStep (0.4) == 1 && hvd::nearestStaffStep (-0.4) == -1 && hvd::nearestStaffStep (-3.8) == -3
                   && hvd::nearestStaffStep (-4.6) == -5 && hvd::nearestStaffStep (20.0) == 8 && hvd::nearestStaffStep (-20.0) == -5
                   && hvd::nearestStaffStep (5.2) == 5);
    }

    // 넣고 빼기
    {
        hvd::Score score;
        CHECK (hvd::toggleNoteAt (score, 480, 5) == NoteToggle::added && score.notes.size() == 1 && score.notes[0].pad == "hihat_closed"
                   && isNear (score.notes[0].velocity, 0.9f) && score.notes[0].flags == 0);
        CHECK (hvd::toggleNoteAt (score, 0, -3) == NoteToggle::added && score.notes[0].pad == "kick" && score.notes[1].tick == 480);    // 틱 순
        CHECK (hvd::toggleNoteAt (score, 480, 1, 0.3f) == NoteToggle::added && score.notes[2].pad == "snare" && score.notes[2].flags == ScoreNote::ghost);
        CHECK (hvd::toggleNoteAt (score, 480, 0) == NoteToggle::none && hvd::toggleNoteAt (score, -240, 5) == NoteToggle::none && score.notes.size() == 3);

        // 그 자리의 어느 소리든 다시 누르면 빠진다
        score.notes[1].pad = "hihat_open";
        CHECK (hvd::findNoteAtStep (score, 480, 5) == 1 && hvd::findNote (score, 480, "hihat_closed") == -1 && hvd::findNote (score, 480, "hihat_open") == 1);
        CHECK (hvd::toggleNoteAt (score, 480, 5) == NoteToggle::removed && score.notes.size() == 2 && hvd::findNoteAtStep (score, 480, 5) == -1);
    }

    // 같은 자리의 다른 소리로: 하이햇 닫힘 → 반열림 → 열림 → 닫힘, 거꾸로도. 소리가 하나뿐인 자리는 못 바꾼다.
    {
        hvd::Score score;
        hvd::toggleNoteAt (score, 0, 5);
        hvd::toggleNoteAt (score, 0, -3);

        auto hat = hvd::findNote (score, 0, "hihat_closed");
        hat = hvd::cycleNotePad (score, hat, 1);
        CHECK (hat >= 0 && score.notes[static_cast<std::size_t> (hat)].pad == "hihat_half");
        hat = hvd::cycleNotePad (score, hat, 1);
        CHECK (hat >= 0 && score.notes[static_cast<std::size_t> (hat)].pad == "hihat_open");
        hat = hvd::cycleNotePad (score, hat, 1);
        CHECK (hat >= 0 && score.notes[static_cast<std::size_t> (hat)].pad == "hihat_closed");
        hat = hvd::cycleNotePad (score, hat, -1);
        CHECK (hat >= 0 && score.notes[static_cast<std::size_t> (hat)].pad == "hihat_open");

        CHECK (hvd::cycleNotePad (score, hvd::findNote (score, 0, "kick"), 1) == -1 && hvd::cycleNotePad (score, 99, 1) == -1);

        // 그 칸에 이미 있는 소리는 건너뛴다: 스네어와 사이드스틱이 함께 있으면 스네어는 림샷으로만 간다
        hvd::toggleNoteAt (score, 0, 1);
        score.notes.push_back ({ 0, "sidestick", 0.9f, 0, {} });
        score.sortNotes();
        auto snare = hvd::cycleNotePad (score, hvd::findNote (score, 0, "snare"), 1);
        CHECK (snare >= 0 && score.notes[static_cast<std::size_t> (snare)].pad == "snare_rim");
        snare = hvd::cycleNotePad (score, snare, 1);
        CHECK (snare >= 0 && score.notes[static_cast<std::size_t> (snare)].pad == "snare" && hvd::findNote (score, 0, "sidestick") >= 0);

        // 목록에 없는 패드(킷에만 있는 것)는 그 자리의 첫 소리로 간다
        score.notes.push_back ({ 960, "hihat_sizzle", 0.9f, 0, {} });
        score.sortNotes();
        const auto other = hvd::cycleNotePad (score, hvd::findNote (score, 960, "hihat_sizzle"), 1);
        CHECK (other >= 0 && score.notes[static_cast<std::size_t> (other)].pad == "hihat_closed");
    }

    // 세기 표시: 보통 → 악센트 → 고스트 → 보통
    {
        hvd::Score score;
        score.notes.push_back ({ 0, "snare", 0.9f, ScoreNote::uncertain, {} });
        hvd::cycleNoteDynamics (score, 0);
        CHECK (score.notes[0].flags == (ScoreNote::uncertain | ScoreNote::accent) && isNear (score.notes[0].velocity, 1.0f));
        hvd::cycleNoteDynamics (score, 0);
        CHECK (score.notes[0].flags == (ScoreNote::uncertain | ScoreNote::ghost) && isNear (score.notes[0].velocity, 0.35f));
        hvd::cycleNoteDynamics (score, 0);
        CHECK (score.notes[0].flags == ScoreNote::uncertain && isNear (score.notes[0].velocity, 0.9f));
        hvd::cycleNoteDynamics (score, 5);    // 없는 번호는 아무 일도 없다
        CHECK (score.notes.size() == 1);
    }

    // 옮기기: 옆 칸으로. 옮기면 애매한 음표가 아니다. 같은 패드가 있는 칸과 첫 마디 앞으로는 못 옮긴다.
    {
        hvd::Score score;
        score.notes.push_back ({ 240, "snare", 0.9f, ScoreNote::uncertain, {} });
        score.notes.push_back ({ 480, "snare", 0.9f, 0, {} });
        score.notes.push_back ({ 480, "kick", 1.0f, 0, {} });
        score.sortNotes();

        CHECK (hvd::moveNote (score, hvd::findNote (score, 240, "snare"), 480) == -1);
        const auto moved = hvd::moveNote (score, hvd::findNote (score, 240, "snare"), 0);
        CHECK (moved == 0 && score.notes[0].tick == 0 && score.notes[0].flags == 0);
        CHECK (hvd::moveNote (score, 0, -240) == -1 && hvd::moveNote (score, 0, 0) == -1 && hvd::moveNote (score, 9, 0) == -1);

        // 킥은 스네어가 있는 칸으로 갈 수 있다 (패드가 다르다)
        CHECK (hvd::moveNote (score, hvd::findNote (score, 480, "kick"), 0) >= 0 && hvd::findNote (score, 0, "kick") >= 0);
    }

    // 마디: 복사, 비우기, 붙이기, 되풀이
    {
        hvd::Score score;
        score.numBars = 4;

        for (const auto tick : { 0, 960, 1920, 2880 })
            score.notes.push_back ({ tick, "kick", 1.0f, 0, {} });                    // 마디 0

        score.notes.push_back ({ 3840 + 480, "snare", 0.9f, ScoreNote::accent, { { 30.0f, 0.5f } } });    // 마디 1
        score.notes.push_back ({ 3840 * 2, "crash1", 1.0f, 0, {} });                  // 마디 2
        score.sortNotes();

        const auto clip = hvd::copyBars (score, 0, 2);
        CHECK (clip.numBars == 2 && clip.notes.size() == 5 && clip.notes[4].tick == 3840 + 480 && clip.notes[4].extras.size() == 1 && ! clip.isEmpty());
        CHECK (hvd::copyBars (score, 1, 1).notes.size() == 1 && hvd::copyBars (score, 1, 1).notes[0].tick == 480);
        CHECK (hvd::copyBars (score, 7, 2).notes.empty() && hvd::copyBars (score, 0, 0).isEmpty());

        // 붙이기: 그 자리의 마디들을 비우고 넣는다. 악보가 그만큼 길어진다.
        auto pasted = score;
        hvd::pasteBars (pasted, 2, clip);
        CHECK (pasted.notes.size() == 10 && hvd::findNote (pasted, 3840 * 2, "crash1") == -1 && hvd::findNote (pasted, 3840 * 2, "kick") >= 0
                   && hvd::findNote (pasted, 3840 * 3 + 480, "snare") >= 0 && pasted.numBars == 4);

        hvd::pasteBars (pasted, 4, clip, 2);
        CHECK (pasted.notes.size() == 20 && pasted.numBars == 8 && pasted.barCount() == 8 && hvd::findNote (pasted, 3840 * 7 + 480, "snare") >= 0);

        // 빈 묶음, 0번, 음수 마디는 아무 일도 없다
        auto same = pasted;
        hvd::pasteBars (same, 0, hvd::ScoreClip());
        hvd::pasteBars (same, 0, clip, 0);
        hvd::pasteBars (same, -1, clip);
        CHECK (same.notes.size() == pasted.notes.size());

        // 비우기: 마디는 남는다
        CHECK (hvd::clearBars (pasted, 0, 1) == 4 && pasted.notes.size() == 16 && pasted.numBars == 8 && hvd::clearBars (pasted, 0, 1) == 0);

        // 되풀이: 첫 마디를 뒤로 세 번. 뒤에 있던 스네어와 크래시는 덮인다.
        auto repeated = score;
        hvd::repeatBars (repeated, 0, 1, 3);
        CHECK (repeated.notes.size() == 16 && hvd::findNote (repeated, 3840 + 480, "snare") == -1 && hvd::findNote (repeated, 3840 * 3 + 2880, "kick") >= 0
                   && repeated.numBars == 4);

        // 줄 세워져 있다
        auto sorted = true;

        for (std::size_t i = 1; i < repeated.notes.size(); ++i)
            sorted = sorted && repeated.notes[i - 1].tick <= repeated.notes[i].tick;

        CHECK (sorted);
    }
}

void testScoreMarks()
{
    using hvd::NoteDynamics;
    using hvd::NoteGrace;
    using hvd::NoteRoll;
    using hvd::ScoreNote;

    // 소리를 바로 고르고, 세기 표시·꾸밈·나눠 치기를 바로 정한다
    {
        hvd::Score score;
        score.notes.push_back ({ 0, "snare", 0.9f, 0, {} });
        score.notes.push_back ({ 0, "sidestick", 0.9f, 0, {} });
        score.notes.push_back ({ 480, "snare", 1.0f, 0, { { 60.0f, 0.5f }, { 120.0f, 0.5f } } });
        score.sortNotes();

        // 그 칸에 이미 있는 소리로는 못 바꾼다
        CHECK (hvd::setNotePad (score, hvd::findNote (score, 0, "snare"), "sidestick") == -1);
        const auto rim = hvd::setNotePad (score, hvd::findNote (score, 0, "snare"), "snare_rim");
        CHECK (rim >= 0 && score.notes[static_cast<std::size_t> (rim)].pad == "snare_rim" && hvd::findNote (score, 0, "snare") == -1);
        CHECK (hvd::setNotePad (score, rim, "snare_rim") == -1 && hvd::setNotePad (score, 99, "snare") == -1 && hvd::setNotePad (score, rim, "") == -1);

        const auto index = hvd::findNote (score, 480, "snare");
        const auto& note = score.notes[static_cast<std::size_t> (index)];

        hvd::setNoteDynamics (score, index, NoteDynamics::ghost);
        CHECK (hvd::dynamicsOf (note) == NoteDynamics::ghost && isNear (note.velocity, 0.35f) && note.flags == ScoreNote::ghost);
        hvd::setNoteDynamics (score, index, NoteDynamics::accent);
        CHECK (hvd::dynamicsOf (note) == NoteDynamics::accent && isNear (note.velocity, 1.0f) && note.flags == ScoreNote::accent);
        hvd::setNoteDynamics (score, index, NoteDynamics::normal);
        CHECK (hvd::dynamicsOf (note) == NoteDynamics::normal && isNear (note.velocity, 0.9f) && note.flags == 0);

        // 꾸밈: 플램과 드래그는 하나만
        hvd::setNoteGrace (score, index, NoteGrace::flam);
        CHECK (note.flags == ScoreNote::flam && hvd::graceOf (note) == NoteGrace::flam);
        hvd::setNoteGrace (score, index, NoteGrace::drag);
        CHECK (note.flags == ScoreNote::drag && hvd::graceOf (note) == NoteGrace::drag);
        hvd::setNoteGrace (score, index, NoteGrace::none);
        CHECK (note.flags == 0 && hvd::graceOf (note) == NoteGrace::none);

        // 나눠 치기: 받아 적은 뒤따르는 타격이 있으면 "친 그대로"다. 표시를 고르면 그 타격은 지워진다.
        CHECK (hvd::rollOf (note) == NoteRoll::played);
        hvd::setNoteRoll (score, index, NoteRoll::played);
        CHECK (note.extras.size() == 2);
        hvd::setNoteRoll (score, index, NoteRoll::roll);
        CHECK (note.extras.empty() && note.flags == ScoreNote::roll && hvd::rollOf (note) == NoteRoll::roll);
        hvd::setNoteRoll (score, index, NoteRoll::diddle);
        CHECK (note.flags == ScoreNote::diddle && hvd::rollOf (note) == NoteRoll::diddle);
        hvd::setNoteRoll (score, index, NoteRoll::none);
        CHECK (note.flags == 0 && hvd::rollOf (note) == NoteRoll::none);

        // 표시끼리는 서로 건드리지 않는다
        hvd::setNoteDynamics (score, index, NoteDynamics::accent);
        hvd::setNoteGrace (score, index, NoteGrace::flam);
        hvd::setNoteRoll (score, index, NoteRoll::roll);
        CHECK (note.flags == (ScoreNote::accent | ScoreNote::flam | ScoreNote::roll));

        hvd::setNoteDynamics (score, 99, NoteDynamics::accent);    // 없는 번호는 아무 일도 없다
        hvd::setNoteGrace (score, -1, NoteGrace::flam);
        hvd::setNoteRoll (score, 99, NoteRoll::roll);
        CHECK (score.notes.size() == 3);
    }

    // 음표가 내는 타격: 플램, 드래그, 더블, 롤, 악센트
    {
        hvd::Score score;
        score.tempo = hvd::TempoMap (120.0, 2.0);    // 박 0.5초. 곡의 2초가 첫 박
        score.notes.push_back ({ 0, "snare", 0.8f, ScoreNote::flam, {} });
        score.notes.push_back ({ 960, "snare", 0.8f, ScoreNote::drag, {} });
        score.notes.push_back ({ 1920, "snare", 0.8f, ScoreNote::diddle, {} });
        score.notes.push_back ({ 2880, "snare", 0.8f, static_cast<std::uint8_t> (ScoreNote::roll | ScoreNote::accent), {} });

        const auto strokes = hvd::strokesOf (score);
        CHECK (strokes.size() == 15);

        // 플램: 30ms 앞에 0.4배의 꾸밈음
        CHECK (std::abs (strokes[0].seconds - 1.97) < 1.0e-9 && isNear (strokes[0].velocity, 0.32f) && strokes[0].grace && strokes[0].note == 0);
        CHECK (std::abs (strokes[1].seconds - 2.0) < 1.0e-9 && isNear (strokes[1].velocity, 0.8f) && ! strokes[1].grace);

        // 드래그: 70ms와 35ms 앞에 0.35배의 꾸밈음 둘
        CHECK (std::abs (strokes[2].seconds - 2.43) < 1.0e-9 && std::abs (strokes[3].seconds - 2.465) < 1.0e-9 && isNear (strokes[2].velocity, 0.28f)
                   && strokes[2].grace && strokes[3].grace && std::abs (strokes[4].seconds - 2.5) < 1.0e-9 && strokes[4].note == 1);

        // 더블: 4분음표면 반 박 뒤에 한 번 더 (0.9배)
        CHECK (std::abs (strokes[5].seconds - 3.0) < 1.0e-9 && std::abs (strokes[6].seconds - 3.25) < 1.0e-9 && isNear (strokes[6].velocity, 0.72f));

        // 롤: 4분음표(0.5초)를 여덟 번으로 (62.5ms). 악센트는 1.3배라 1을 넘는다.
        auto even = true;

        for (std::size_t i = 7; i < 15; ++i)
            even = even && std::abs (strokes[i].seconds - (3.5 + 0.0625 * static_cast<double> (i - 7))) < 1.0e-9 && strokes[i].note == 3;

        CHECK (even && isNear (strokes[7].velocity, 1.04f) && isNear (strokes[8].velocity, 0.8f * 0.85f * 1.3f) && isNear (strokes[14].velocity, 0.884f));

        // 롤의 길이는 다음 음표까지다: 반 박 뒤에 하이햇이 있으면 반 박(0.25초)을 넷으로
        score.notes.push_back ({ 3360, "hihat_closed", 0.9f, 0, {} });
        score.sortNotes();
        const auto shorter = hvd::strokesOf (score);
        CHECK (shorter.size() == 12 && std::abs (shorter[10].seconds - 3.6875) < 1.0e-9 && shorter[11].note == hvd::findNote (score, 3360, "hihat_closed"));

        // 받아 적은 뒤따르는 타격이 있으면 표시 대신 그것을 친 그대로 낸다
        hvd::Score played;
        played.notes.push_back ({ 0, "snare", 1.0f, ScoreNote::roll, { { 40.0f, 0.5f } } });
        const auto kept = hvd::strokesOf (played);
        CHECK (kept.size() == 2 && std::abs (kept[1].seconds - 0.04) < 1.0e-9 && isNear (kept[1].velocity, 0.5f));

        // 빠른 곡의 짧은 음표에 단 롤도 적어도 두 번 친다. 길이는 박의 끝을 넘지 않는다.
        hvd::Score fast;
        fast.tempo = hvd::TempoMap (170.0, 0.0);
        fast.notes.push_back ({ 720, "snare", 1.0f, ScoreNote::roll, {} });
        fast.notes.push_back ({ 1920, "kick", 1.0f, 0, {} });
        const auto two = hvd::strokesOf (fast);
        const auto cell = 60.0 / 170.0 / 4.0;
        CHECK (two.size() == 3 && std::abs (two[1].seconds - two[0].seconds - cell / 2.0) < 1.0e-9);
        CHECK (hvd::rollStrokesFor (0.5) == 8 && hvd::rollStrokesFor (0.01) == 2 && hvd::rollStrokesFor (100.0) == 48);
        CHECK (hvd::drawnLengthOf (720, { 720, 1920 }) == 240 && hvd::drawnLengthOf (0, { 0, 480, 480 }) == 480 && hvd::drawnLengthOf (-240, { -240 }) == 240);
    }

    // 크레센도와 디크레센도: 세기에 곱하는 배율
    {
        hvd::Score score;
        CHECK (isNear (hvd::hairpinGainAt (score, 0.0), 1.0f));
        CHECK (hvd::addHairpin (score, 0, 3840, true) && hvd::addHairpin (score, 3840, 7680, false) && score.hairpins.size() == 2);

        // 크레센도는 0.35배에서 시작해 끝에서 제 세기가 된다 (dB로 곧게: 가운데가 √0.35)
        CHECK (isNear (hvd::hairpinGainAt (score, 0.0), 0.35f) && isNear (hvd::hairpinGainAt (score, 1920.0), std::sqrt (0.35f), 1.0e-4f)
                   && isNear (hvd::hairpinGainAt (score, -1.0), 1.0f));

        // 디크레센도는 제 세기에서 시작해 0.35배로 간다. 끝난 뒤는 다시 제 세기다.
        CHECK (isNear (hvd::hairpinGainAt (score, 3840.0), 1.0f) && isNear (hvd::hairpinGainAt (score, 5760.0), std::sqrt (0.35f), 1.0e-4f)
                   && hvd::hairpinGainAt (score, 7679.0) < 0.36f && isNear (hvd::hairpinGainAt (score, 7680.0), 1.0f));

        // 타격마다 그 자리의 배율이 곱해진다. 롤은 한 타씩 커진다.
        score.notes.push_back ({ 1920, "snare", 1.0f, 0, {} });
        score.notes.push_back ({ 2880, "snare", 1.0f, ScoreNote::roll, {} });
        const auto strokes = hvd::strokesOf (score);
        auto rising = strokes.size() == 9 && isNear (strokes[0].velocity, std::sqrt (0.35f), 1.0e-4f);

        for (std::size_t i = 3; i < strokes.size(); ++i)
            rising = rising && strokes[i].velocity > strokes[i - 1].velocity;

        CHECK (rising);
    }

    // 쐐기 놓기: 겹치면 걸친 쪽이 잘리고, 너무 짧은 것은 두지 않는다
    {
        hvd::Score score;
        hvd::addHairpin (score, 0, 3840, true);
        hvd::addHairpin (score, 1920, 5760, false);
        CHECK (score.hairpins.size() == 2 && score.hairpins[0].from == 0 && score.hairpins[0].to == 1920 && score.hairpins[0].louder
                   && score.hairpins[1].from == 1920 && score.hairpins[1].to == 5760 && ! score.hairpins[1].louder);

        // 가운데에 놓으면 양쪽 조각이 남는다
        hvd::addHairpin (score, 960, 1200, false);
        CHECK (score.hairpins.size() == 4 && score.hairpins[0].to == 960 && score.hairpins[1].from == 960 && score.hairpins[1].to == 1200
                   && score.hairpins[2].from == 1200 && score.hairpins[2].to == 1920 && score.hairpins[2].louder);

        CHECK (! hvd::addHairpin (score, 0, 120, true) && ! hvd::addHairpin (score, -960, 960, true) && ! hvd::addHairpin (score, 960, 960, true)
                   && score.hairpins.size() == 4);
        CHECK (hvd::findHairpinAt (score, 1000) == 1 && hvd::findHairpinAt (score, 1200) == 2 && hvd::findHairpinAt (score, 5760) == -1
                   && hvd::findHairpinAt (score, -5) == -1);

        hvd::removeHairpin (score, 1);
        hvd::removeHairpin (score, 9);
        CHECK (score.hairpins.size() == 3 && hvd::findHairpinAt (score, 1000) == -1);

        // 잘라 내고 남은 조각이 16분음표 하나보다 짧으면 없앤다
        hvd::Score other;
        hvd::addHairpin (other, 0, 1000, true);
        hvd::cutHairpins (other, 120, 1000);
        CHECK (other.hairpins.empty());
    }

    // 마디를 복사하고 비우면 쐐기도 따라간다. 박 격자를 고쳐도 음표와 같은 자리에 남는다.
    {
        hvd::Score score;
        score.numBars = 4;
        score.notes.push_back ({ 3840, "snare", 0.9f, 0, {} });
        hvd::addHairpin (score, 1920, 5760, true);    // 첫 마디의 뒤 절반부터 둘째 마디의 앞 절반까지

        const auto clip = hvd::copyBars (score, 1, 1);
        CHECK (clip.hairpins.size() == 1 && clip.hairpins[0].from == 0 && clip.hairpins[0].to == 1920 && clip.hairpins[0].louder);

        auto pasted = score;
        hvd::pasteBars (pasted, 2, clip);
        CHECK (pasted.hairpins.size() == 2 && pasted.hairpins[1].from == 7680 && pasted.hairpins[1].to == 9600);

        auto cleared = score;
        hvd::clearBars (cleared, 0, 1);
        CHECK (cleared.hairpins.size() == 1 && cleared.hairpins[0].from == 3840 && cleared.hairpins[0].to == 5760 && cleared.notes.size() == 1);

        auto doubled = score;
        hvd::scaleTempo (doubled, 2.0);
        CHECK (doubled.hairpins[0].from == 3840 && doubled.hairpins[0].to == 11520);

        auto shifted = score;
        hvd::shiftBarLines (shifted, 1);    // 지금의 둘째 박이 첫 박이 된다: 모두 한 박 앞으로
        CHECK (shifted.hairpins[0].from == 960 && shifted.hairpins[0].to == 4800 && shifted.notes[0].tick == 2880);
    }

    // 마디 넣기와 빼기: 뒤의 음표·쐐기·이름표·템포 바뀜이 함께 옮겨 간다
    {
        hvd::Score score;
        score.tempo = hvd::TempoMap (120.0, 1.0);
        score.numBars = 4;
        score.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
        score.notes.push_back ({ 3840, "snare", 1.0f, 0, {} });
        score.notes.push_back ({ 7680, "crash1", 1.0f, 0, {} });
        score.marks = { { 1, "A" }, { 2, "B" } };
        hvd::setTempoFromBar (score, 2, 60.0);    // 셋째 마디부터 60 BPM (박 8, 5초)
        hvd::addHairpin (score, 3840, 7680, true);
        const auto original = score;

        hvd::insertBars (score, 1, 2);
        CHECK (score.barCount() == 6 && score.numBars == 6 && hvd::findNote (score, 0, "kick") >= 0 && hvd::findNote (score, 11520, "snare") >= 0
                   && hvd::findNote (score, 15360, "crash1") >= 0);
        CHECK (score.marks.size() == 2 && score.marks[0].bar == 3 && score.marks[1].bar == 4);
        CHECK (score.hairpins.size() == 1 && score.hairpins[0].from == 11520 && score.hairpins[0].to == 15360);

        // 템포 바뀜은 그 마디를 따라간다: 다섯째 마디(박 16)가 9초에서 60 BPM으로
        const auto& anchors = score.tempo.getAnchors();
        CHECK (anchors.size() == 2 && std::abs (anchors[1].beat - 16.0) < 1.0e-9 && std::abs (anchors[1].seconds - 9.0) < 1.0e-9
                   && std::abs (anchors[1].bpm - 60.0) < 1.0e-9 && std::abs (score.secondsOfTick (15360.0) - 9.0) < 1.0e-9);

        // 넣은 마디를 다시 빼면 처음과 같다
        hvd::removeBars (score, 1, 2);
        const auto& back = score.tempo.getAnchors();
        CHECK (score.numBars == 4 && score.notes.size() == 3 && hvd::findNote (score, 3840, "snare") >= 0 && hvd::findNote (score, 7680, "crash1") >= 0
                   && score.marks[0].bar == 1 && score.marks[1].bar == 2 && score.hairpins[0].from == 3840 && score.hairpins[0].to == 7680);
        CHECK (back.size() == 2 && std::abs (back[1].beat - 8.0) < 1.0e-9 && std::abs (back[1].seconds - original.tempo.getAnchors()[1].seconds) < 1.0e-9);

        // 빼는 마디 안의 것은 없어지고, 그 안에서 바뀐 템포는 그 자리부터 이어진다
        hvd::removeBars (score, 1, 2);
        const auto& joined = score.tempo.getAnchors();
        CHECK (score.numBars == 2 && score.notes.size() == 1 && score.marks.empty() && score.hairpins.empty());
        CHECK (joined.size() == 2 && std::abs (joined[1].beat - 4.0) < 1.0e-9 && std::abs (joined[1].seconds - 3.0) < 1.0e-9
                   && std::abs (joined[1].bpm - 60.0) < 1.0e-9);

        // 넣는 자리를 걸친 쐐기는 그만큼 길어진다
        auto across = original;
        across.hairpins.clear();
        hvd::addHairpin (across, 1920, 5760, false);
        hvd::insertBars (across, 1, 1);
        CHECK (across.hairpins[0].from == 1920 && across.hairpins[0].to == 9600 && ! across.hairpins[0].louder);

        // 맨 앞에 넣어도 악보의 처음(첫 기준점)은 제자리다: 음표가 한 마디 뒤에서 울린다
        auto front = original;
        hvd::insertBars (front, 0, 1);
        CHECK (hvd::findNote (front, 3840, "kick") >= 0 && std::abs (front.secondsOfTick (0.0) - 1.0) < 1.0e-9
                   && std::abs (front.secondsOfTick (3840.0) - 3.0) < 1.0e-9 && front.numBars == 5);

        // 마디가 하나는 남는다. 없는 마디나 0개는 아무 일도 없다.
        auto none = original;
        hvd::removeBars (none, 9, 1);
        hvd::removeBars (none, 0, 0);
        hvd::insertBars (none, -1, 1);
        hvd::insertBars (none, 0, 0);
        CHECK (none.numBars == 4 && none.notes.size() == 3);
        hvd::removeBars (none, 0, 99);
        CHECK (none.barCount() == 1 && none.notes.empty() && none.tempo.getAnchors().size() == 1
                   && std::abs (none.tempo.getAnchors()[0].bpm - 60.0) < 1.0e-9);
    }

    // 애매한 음표를 차례로 찾고, 이 칸이 맞다고 못박는다
    {
        hvd::Score score;
        score.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
        score.notes.push_back ({ 240, "snare", 0.9f, ScoreNote::uncertain, {} });
        score.notes.push_back ({ 480, "snare", 0.9f, static_cast<std::uint8_t> (ScoreNote::uncertain | ScoreNote::ghost), {} });
        score.notes.push_back ({ 960, "kick", 1.0f, 0, {} });
        CHECK (hvd::nextUncertainNote (score, -1) == 1 && hvd::nextUncertainNote (score, 1) == 2 && hvd::nextUncertainNote (score, 2) == 1
                   && hvd::nextUncertainNote (score, 99) == 1);

        hvd::confirmNote (score, 2);
        hvd::confirmNote (score, 99);
        CHECK (score.notes[2].flags == ScoreNote::ghost && hvd::nextUncertainNote (score, 1) == 1);
        hvd::confirmNote (score, 1);
        CHECK (hvd::nextUncertainNote (score, -1) == -1 && hvd::nextUncertainNote (hvd::Score(), -1) == -1);
    }

    // 구간 건너뛰기: 이름표가 달린 마디로. 가운데에 있으면 그 구간의 처음으로, 처음이면 앞 구간으로. 이름표가 없으면 네 마디씩.
    {
        hvd::Score score;
        score.numBars = 24;
        score.marks = { { 4, "A" }, { 12, "B" }, { 20, "C" } };
        CHECK (hvd::sectionBarFrom (score, 0, 1) == 4 && hvd::sectionBarFrom (score, 4, 1) == 12 && hvd::sectionBarFrom (score, 13, 1) == 20
                   && hvd::sectionBarFrom (score, 20, 1) == 20 && hvd::sectionBarFrom (score, 23, 1) == 23);
        CHECK (hvd::sectionBarFrom (score, 14, -1) == 12 && hvd::sectionBarFrom (score, 12, -1) == 4 && hvd::sectionBarFrom (score, 4, -1) == 0
                   && hvd::sectionBarFrom (score, 2, -1) == 0 && hvd::sectionBarFrom (score, 7, 0) == 7 && hvd::sectionBarFrom (score, 99, -1) == 20);

        score.marks.clear();
        CHECK (hvd::sectionBarFrom (score, 0, 1) == 4 && hvd::sectionBarFrom (score, 5, 1) == 8 && hvd::sectionBarFrom (score, 21, 1) == 21
                   && hvd::sectionBarFrom (score, 5, -1) == 4 && hvd::sectionBarFrom (score, 4, -1) == 0 && hvd::sectionBarFrom (score, 0, -1) == 0);
    }

    // 조판: 드래그는 꾸밈음 둘, 사선은 더블이 하나·롤이 셋. 받아 적은 뒤따르는 타격이 있으면 그 수로 정한다.
    {
        hvd::Score score;
        score.notes.push_back ({ 0, "snare", 0.9f, ScoreNote::drag, {} });
        score.notes.push_back ({ 960, "snare", 0.9f, ScoreNote::roll, {} });
        score.notes.push_back ({ 1920, "snare", 0.9f, ScoreNote::diddle, {} });
        score.notes.push_back ({ 2880, "snare", 0.9f, static_cast<std::uint8_t> (ScoreNote::flam | ScoreNote::roll), { { 40.0f, 0.5f } } });

        const auto bars = hvd::layoutBars (score, 0, 1);
        const auto& beats = bars[0].beats;
        CHECK (beats[0].chords[0].drag && ! beats[0].chords[0].flam && beats[0].chords[0].slashes == 0);
        CHECK (beats[1].chords[0].slashes == 3 && beats[2].chords[0].slashes == 1 && ! beats[1].chords[0].drag);
        CHECK (beats[3].chords[0].flam && beats[3].chords[0].slashes == 1);
    }
}

void testCompoundMeter()
{
    // 겹박자 (6/8): 박이 점4분음표다. 박을 셋으로 나눈 칸은 8분음표, 여섯으로 나눈 칸은 16분음표이고 잇단음표가 아니다.
    hvd::Score score;
    hvd::setTimeSignature (score, 2, true);
    CHECK (score.compound && score.beatsPerBar() == 2 && score.signatureTop() == 6 && score.signatureBottom() == 8 && score.ticksPerBar() == 1920);

    // 첫 박에 8분음표 셋, 둘째 박에 점4분음표 하나. 둘째 마디는 비어 있다.
    score.notes.push_back ({ 0, "hihat_closed", 0.9f, 0, {} });
    score.notes.push_back ({ 320, "hihat_closed", 0.9f, 0, {} });
    score.notes.push_back ({ 640, "hihat_closed", 0.9f, 0, {} });
    score.notes.push_back ({ 960, "snare", 0.9f, 0, {} });

    {
        const auto bars = hvd::layoutBars (score, 0, 2);
        const auto& first = bars[0].beats[0];
        const auto& second = bars[0].beats[1];
        CHECK (bars[0].beats.size() == 2 && first.division == 3 && first.tuplet == 0 && ! first.isTuplet() && first.chords.size() == 3);
        CHECK (first.chords[0].beams == 1 && ! first.chords[0].dotted && first.chords[2].beams == 1 && first.rests.empty());
        CHECK (second.division == 3 && second.chords.size() == 1 && second.chords[0].beams == 0 && second.chords[0].dotted && second.chords[0].length == 3);

        // 빈 박은 점4분쉼표 하나
        CHECK (bars[1].beats.size() == 2 && bars[1].beats[0].rests.size() == 1 && bars[1].beats[0].rests[0].beams == 0
                   && bars[1].beats[0].rests[0].dotted && bars[1].beats[0].chords.empty());
    }

    const auto beatOf = [] (std::initializer_list<int> ticks, bool compound)
    {
        hvd::Score one;
        one.compound = compound;

        for (const auto tick : ticks)
            one.notes.push_back ({ tick, "snare", 0.9f, 0, {} });

        return hvd::layoutBars (one, 0, 1)[0].beats[0];
    };

    // 16분음표 둘과 그 뒤: 여섯 칸. 16분(꼬리 둘) 둘에 4분음표 하나.
    {
        const auto beat = beatOf ({ 0, 160, 320 }, true);
        CHECK (beat.division == 6 && beat.tuplet == 0 && beat.chords.size() == 3 && beat.chords[0].beams == 2 && beat.chords[1].beams == 2
                   && beat.chords[2].beams == 0 && ! beat.chords[2].dotted && beat.chords[2].length == 4);
    }

    // 박을 둘로 나눈 자리(0, 480)는 점8분음표 둘이다 (잇단음표로 적지 않는다).
    {
        const auto beat = beatOf ({ 0, 480 }, true);
        CHECK (beat.division == 6 && beat.tuplet == 0 && beat.chords.size() == 2 && beat.chords[0].beams == 1 && beat.chords[0].dotted
                   && beat.chords[1].beams == 1 && beat.chords[1].dotted && beat.chords[1].slot == 3);
    }

    // 박을 넷으로 나눈 자리(240)는 넷잇단이다.
    {
        const auto beat = beatOf ({ 0, 240 }, true);
        CHECK (beat.division == 4 && beat.tuplet == 4 && beat.isTuplet());
    }

    // 쉼표: 셋째 칸에서 시작하면 4분쉼표 하나, 둘째 칸에서 시작하면 8분쉼표 하나.
    {
        const auto late = beatOf ({ 640 }, true);
        CHECK (late.division == 3 && late.rests.size() == 1 && late.rests[0].beams == 0 && ! late.rests[0].dotted && late.chords[0].beams == 1);
        const auto middle = beatOf ({ 320 }, true);
        CHECK (middle.rests.size() == 1 && middle.rests[0].beams == 1 && middle.chords[0].beams == 0 && middle.chords[0].length == 2);
    }

    // 어느 칸에도 안 놓이는 자리는 가장 가까운 16분음표 칸(여섯 칸)으로 옮겨 그린다.
    {
        const auto beat = beatOf ({ 0, 500 }, true);
        CHECK (beat.division == 6 && beat.chords.size() == 2 && beat.chords[1].slot == 3);
    }

    // 홑박자는 그대로다: 셋·여섯으로 나눈 박이 잇단음표고, 빈 박은 4분쉼표.
    {
        CHECK (beatOf ({ 0, 320, 640 }, false).tuplet == 3 && beatOf ({ 0, 160 }, false).tuplet == 6 && beatOf ({ 0, 240 }, false).tuplet == 0
                   && beatOf ({ 0, 120 }, false).tuplet == 0 && beatOf ({ 0, 120 }, false).division == 8);
        hvd::Score empty;
        const auto rest = hvd::layoutBars (empty, 0, 1)[0].beats[0];
        CHECK (rest.division == 4 && rest.rests.size() == 1 && ! rest.rests[0].dotted);
    }

    // 박자표를 홑박자로 되돌리면 그리는 법만 돌아온다 (틱은 그대로다).
    hvd::setTimeSignature (score, 4, false);
    CHECK (! score.compound && score.signatureTop() == 4 && score.signatureBottom() == 4 && score.notes[1].tick == 320);
}

} // namespace

int hvd::runCoreTests (std::string& log)
{
    numChecks = 0;
    numFailures = 0;
    testLog = &log;

    // 테스트를 함수 포인터 표로 하나씩 부른다. volatile로 두어 컴파일러가 전부 한 함수 안에 펼치지 못하게 한다.
    // (펼치면 테스트마다 만드는 엔진들이 한 스택 프레임에 몰려 스택이 넘칠 수 있다.)
    using TestFunction = void (*)();
    static TestFunction volatile allTests[] = {
        testQueue,
        testKeyCodes,
        testReportInterval,
        testMapping,
        testHitAndVelocity,
        testOverlap,
        testDelay,
        testChokeGroup,
        testChokePad,
        testSympathetic,
        testSkipAndChokeCount,
        testRoundRobin,
        testLayers,
        testResampledPlayback,
        testPan,
        testVoiceStealing,
        testStealOrder,
        testRollKeepsCymbals,
        testKitSwap,
        testQueueOverflow,
        testParseBeats,
        testStrokeResolve,
        testSingleAndDownUp,
        testDoubleAndFlam,
        testRepeat,
        testRepeatSwell,
        testRepeatFollowsTempo,
        testRepeatStaysOnGrid,
        testRepeatFollow,
        testBuzz,
        testPattern,
        testModifiers,
        testPedal,
        testPedalReleasedSwap,
        testFootSplash,
        testMouseHit,
        testMouseTargets,
        testClickMatcher,
        testChordAccent,
        testTapTempo,
        testMetronome,
        testMetronomeFollowing,
        testHumanize,
        testMappingChangeStopsRunners,
        testMappingChangeKeepsHeldKeys,
        testPatternAfterEngineStop,
        testRunnerLimit,
        testPadParams,
        testFieldTables,
        testHitEventsAndPeaks,
        testHitAtAndAux,
        testHitOrigin,
        testEngineSecondsAcrossRates,
        testPrepareDropsQueuedHits,
        testStaleKitCommands,
        testNonFiniteVelocity,
        testEffects,
        testPeakLimiter,
        testTrackPlayback,
        testTrackSpeed,
        testTrackLoopAndSeek,
        testTrackLoopReturn,
        testTrackResample,
        testReplay,
        testTrackLeadIn,
        testTrackRequests,
        testTrackSpeedPosition,
        testTrackLoopSeam,
        testTrackSeekWhilePaused,
        testTrackPrepareAgain,
        testTrackSwapFades,
        testTrackWaveform,
        testSyncRing,
        testDrumParts,
        testScoreVoices,
        testPadKinds,
        testStandardPads,
        testMetronomeTiming,
        testPracticeStats,
        testTempoMap,
        testTempoFit,
        testTempoFitMeter,
        testTempoFitChanges,
        testScoreModel,
        testQuantize,
        testQuantizeBeatCells,
        testStaffPlaces,
        testLayoutBars,
        testScoreEdit,
        testScoreNoteEdit,
        testScoreMarks,
        testCompoundMeter,
        testScoreTempoAndBars,
        testSpeedTrainer,
        testLoudness,
        testLayerSteps,
    };

    for (auto& entry : allTests)
    {
        const TestFunction test = entry;
        test();
    }

    log += std::to_string (numChecks) + " checks, " + std::to_string (numFailures) + " failures\n";
    testLog = nullptr;
    return numFailures;
}
