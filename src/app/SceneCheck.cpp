// 자체 검사: 3D 드럼 그림 (SceneFrames, SceneRenderer). 작은 그림을 몇 장 그려 화소를 본다.

#include "SelfTestChecks.h"

#include <array>
#include <vector>

#include "SceneFrames.h"
#include "Text.h"

namespace selftest
{

bool checkSceneFrames (juce::String& report)
{
    report << "\n[3D drums]\n";
    auto ok = true;

    const auto expect = [&] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    // 스네어를 치는 순간(첫 프레임)과 손을 든 뒤(마지막 프레임)
    SceneFrames::Request request;
    request.settings = { 480, 270, 30, 12, 8, 4 };
    request.numFrames = 6;
    request.hits = { { 0.5 / 30.0, "snare", 1.0, -1 }, { 0.5 / 30.0, "kick", 1.0, -1 } };

    const auto draw = [&request, &expect, &report] (std::vector<std::vector<std::uint8_t>>& frames)
    {
        SceneFrames scene (request);
        const auto began = juce::Time::getMillisecondCounterHiRes();

        while (static_cast<int> (frames.size()) < request.numFrames && scene.getError().empty() && juce::Time::getMillisecondCounterHiRes() - began < 30000.0)
        {
            if (std::vector<std::uint8_t> frame; scene.take (frame))
                frames.push_back (std::move (frame));
            else
                juce::Thread::sleep (2);
        }

        report << "drew " << static_cast<int> (frames.size()) << " frames in " << juce::roundToInt (juce::Time::getMillisecondCounterHiRes() - began) << " ms\n";

        if (const auto error = scene.getError(); juce::String (error).contains ("OpenGL 4.3"))
        {
            report << "skipped: " << fromUtf8 (error) << "\n";
            return false;
        }

        expect (static_cast<int> (frames.size()) == request.numFrames && scene.getError().empty(), "every frame of the 3D drums is drawn " + fromUtf8 (scene.getError()));
        return static_cast<int> (frames.size()) == request.numFrames;
    };

    std::vector<std::vector<std::uint8_t>> frames;

    if (! draw (frames))
        return ok;

    // 너무 어둡거나 하얗지 않고, 위쪽(무대)보다 가운데(드럼)가 밝고, 붉은 쉘이 보인다.
    const auto width = request.settings.width, height = request.settings.height;
    std::array<double, 3> bands {};
    auto red = 0;

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const auto* p = frames.front().data() + static_cast<std::size_t> (y * width + x) * 4;
            bands[static_cast<std::size_t> (y * 3 / height)] += (p[0] + p[1] + p[2]) / 3.0 / (width * height / 3);
            red += p[2] > 70 && p[2] > 3 * p[1] ? 1 : 0;
        }

    report << "brightness " << juce::String (bands[0], 1) << ", " << juce::String (bands[1], 1) << ", " << juce::String (bands[2], 1)
           << ", red pixels " << red << "\n";
    expect (bands[1] > 25.0 && bands[1] < 140.0 && bands[1] > bands[0], "the drums stand lit on a dark stage, the right way up");
    expect (red > width * height / 200, "the shells are red");

    // 스틱과 비터가 움직인다.
    auto changed = 0;

    for (std::size_t i = 0; i < frames.front().size(); i += 4)
        changed += std::abs (frames.front()[i + 1] - frames.back()[i + 1]) > 24 ? 1 : 0;

    report << "changed pixels " << changed << "\n";
    expect (changed > 200 && changed < width * height / 4, "only the sticks and the pedal move between the frames");

    // 그리다가 그만둬도 멈추지 않는다.
    const auto stopping = juce::Time::getMillisecondCounterHiRes();
    {
        auto big = request;
        big.settings.fixedPasses = 100000;
        SceneFrames cancelled (big);
        juce::Thread::sleep (300);
    }
    expect (juce::Time::getMillisecondCounterHiRes() - stopping < 5000.0, "drawing stops when it is no longer wanted");
    return ok;
}

} // namespace selftest
