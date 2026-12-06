// 코어 자동 테스트: 악기 묶음, 패드 종류, 표준 패드, 메트로놈 타이밍, 소리 크기, 레이어 경계, 속도 올리기, 연습 통계, 박 격자.

#include "CoreTestList.h"
#include "CoreTestSupport.h"

#include "core/DrumParts.h"
#include "core/Loudness.h"
#include "core/MetronomeTiming.h"
#include "core/PadKinds.h"
#include "core/PracticeStats.h"
#include "core/SpeedTrainer.h"
#include "core/StandardPads.h"
#include "core/TempoMap.h"

namespace coretests
{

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

} // namespace coretests
