// 코어 자동 테스트: 연주 로직: 스트로크, 반복·스웰·버즈·패턴, 페달, 마우스, 클릭 짝, 메트로놈, 휴머나이즈, 러너.

#include "CoreTestList.h"
#include "CoreTestSupport.h"

#include "core/MouseTargets.h"
#include "core/Stroke.h"

namespace coretests
{

//==============================================================================
// M2: 스트로크 동작, 세기 보조, 페달, 템포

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

} // namespace coretests
