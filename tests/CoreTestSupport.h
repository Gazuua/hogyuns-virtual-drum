#pragma once

// 코어 자동 테스트의 검사 틀(CHECK, isNear, 보고서에 남기기)과 여러 검사 파일이 함께 쓰는 도우미.
// 검사 함수는 namespace coretests에 있고, CoreTests.cpp의 표(runCoreTests)가 차례로 부른다.

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdio>
#include <limits>
#include <memory>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include "core/Engine.h"
#include "core/KeyCode.h"
#include "core/Kit.h"
#include "core/Mapping.h"
#include "core/Performer.h"
#include "core/Score.h"

namespace coretests
{

inline int numChecks = 0;
inline int numFailures = 0;
inline std::string* testLog = nullptr;

/** CHECK 안의 isNear가 마지막으로 어긋난 값. 실패 줄에 실제 값을 함께 적는다. */
struct NearMiss
{
    bool set = false;
    float actual = 0.0f, expected = 0.0f, tolerance = 0.0f;
};

inline NearMiss lastNearMiss;

inline void check (bool ok, const char* expression, int line, std::string_view function)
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
#define CHECK(expression) (::coretests::lastNearMiss.set = false, ::coretests::check ((expression), #expression, __LINE__, __func__))

inline bool isNear (float a, float b, float tolerance = 1.0e-5f)
{
    const auto near = std::fabs (a - b) <= tolerance;

    if (! near)
        lastNearMiss = { true, a, b, tolerance };

    return near;
}

// 엔진 도우미

inline std::shared_ptr<const hvd::Sample> makeConstantSample (float value, std::size_t frames, double sampleRate = 48000.0)
{
    auto sample = std::make_shared<hvd::Sample>();
    sample->left.assign (frames, value);
    sample->sampleRate = sampleRate;
    return sample;
}

/** 샘플 하나짜리 패드를 만든다. */
inline hvd::Pad makePad (const std::string& id, std::uint32_t sampleIndex)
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

inline Block render (hvd::Engine& engine, int numFrames)
{
    Block block;
    block.left.assign (static_cast<std::size_t> (numFrames), 0.0f);
    block.right.assign (static_cast<std::size_t> (numFrames), 0.0f);

    float* channels[] = { block.left.data(), block.right.data() };
    engine.render (channels, 2, numFrames);
    return block;
}

inline void setKit (hvd::Engine& engine, const hvd::Kit& kit)
{
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::setKit;
    command.kit = &kit;
    engine.postFromControl (command);
}

inline void hit (hvd::Engine& engine, int pad, float velocity = 1.0f, std::uint32_t delaySamples = 0)
{
    hvd::EngineCommand command;
    command.type = hvd::EngineCommand::Type::hit;
    command.pad = static_cast<std::uint16_t> (pad);
    command.velocity = velocity;
    command.delaySamples = delaySamples;
    engine.postFromInput (command);
}

// 연주 로직(M2) 검사들이 함께 쓰는 키, 임펄스 킷, 출력에서 타격 찾기, 키 배열과 엔진을 묶은 Rig

inline constexpr std::uint64_t msNs = 1'000'000;

inline constexpr hvd::KeyCode keyA = 0x1e, keyS = 0x1f, keyD = 0x20, keyTab = 0x0f, keyBackquote = 0x29, keyF1 = 0x3b;

/** 첫 프레임만 값이 있는 샘플. 타격이 시작된 프레임을 출력에서 바로 찾을 수 있다. */
inline std::shared_ptr<const hvd::Sample> makeImpulse (float value)
{
    auto sample = std::make_shared<hvd::Sample>();
    sample->left.assign (8, 0.0f);
    sample->left[0] = value;
    return sample;
}

/** 임펄스 패드 세 개(a: 1, b: 0.5, c: 0.25). 울린 크기로 어느 패드인지 알 수 있다. */
inline hvd::Kit makeImpulseKit()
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

inline std::vector<Onset> findOnsets (const Block& block)
{
    std::vector<Onset> onsets;

    for (std::size_t i = 0; i < block.left.size(); ++i)
        if (block.left[i] > 1.0e-4f)
            onsets.push_back ({ static_cast<int> (i), block.left[i] });

    return onsets;
}

inline bool onsetIs (const std::vector<Onset>& onsets, std::size_t index, int frame, float value)
{
    return index < onsets.size() && onsets[index].frame == frame && isNear (onsets[index].value, value, 1.0e-3f);
}

inline hvd::BindingSpec bind (const char* key, const char* pad, float velocity = 1.0f, const char* stroke = "single")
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

inline hvd::BindingSpec bindAction (const char* key, const char* action)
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

// 잰 값을 보고서에 남기기 (반주와 박자 찾기 검사)

/** 잰 값을 보고서에 남긴다. */
inline void measure (const std::string& text)
{
    if (testLog != nullptr)
        *testLog += "  " + text + "\n";
}

inline std::string formatMs (double seconds)
{
    char text[32];
    std::snprintf (text, sizeof (text), "%.3f ms", seconds * 1000.0);
    return text;
}

// 악보 검사들이 쓰는 음표

inline hvd::ScoreNote makeNote (std::int64_t tick, const char* pad, std::uint8_t flags = 0, int numExtras = 0)
{
    hvd::ScoreNote note;
    note.tick = tick;
    note.pad = pad;
    note.flags = flags;
    note.extras.assign (static_cast<std::size_t> (numExtras), hvd::ScoreExtraHit { 30.0f, 0.5f });
    return note;
}

} // namespace coretests
