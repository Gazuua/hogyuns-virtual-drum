// 자체 검사: 3D 드럼 그림 (SceneFrames, SceneRenderer). 작은 그림을 몇 장 그려 화소를 본다.

#include "SelfTestChecks.h"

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

    // 크래시와 스네어를 치는 순간(첫 프레임)과 그 뒤(마지막 프레임)
    SceneFrames::Request request;
    request.settings = { 480, 270, 30, 12, 8, 4 };
    request.numFrames = 6;
    request.hits = { { 0.5 / 30.0, "snare", 1.0, -1 }, { 0.5 / 30.0, "crash2", 1.0, -1 }, { 0.5 / 30.0, "kick", 1.0, -1 } };
    request.beats = hvd::TempoMap (120.0, 0.0);
    request.cues = { { hvd::StageShow::Cue::Kind::crash, 0.5 / 30.0, 1.0 }, { hvd::StageShow::Cue::Kind::kick, 0.5 / 30.0, 1.0 } };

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

    // 너무 어둡거나 하얗지 않고, 붉은 쉘은 아래쪽에 더 많이 보인다 (위아래가 뒤집히지 않았다).
    const auto width = request.settings.width, height = request.settings.height;
    auto redAbove = 0, redBelow = 0;

    const auto brightnessOf = [&] (const std::vector<std::uint8_t>& frame, int fromRow, int toRow)
    {
        auto sum = 0.0;

        for (auto i = static_cast<std::size_t> (fromRow * width) * 4; i < static_cast<std::size_t> (toRow * width) * 4; i += 4)
            sum += (frame[i] + frame[i + 1] + frame[i + 2]) / 3.0;

        return sum / ((toRow - fromRow) * width);
    };

    for (int y = 0; y < height; ++y)
        for (int x = 0; x < width; ++x)
        {
            const auto* p = frames.back().data() + static_cast<std::size_t> (y * width + x) * 4;

            if (p[2] > 60 && p[2] > 3 * p[1] && p[2] > 2 * p[0])
                (y < height / 3 ? redAbove : redBelow)++;
        }

    const auto drums = brightnessOf (frames.back(), height / 3, height);
    report << "drums " << juce::String (drums, 1) << ", red pixels " << redAbove << " above, " << redBelow << " below\n";
    expect (drums > 20.0 && drums < 150.0, "the drums are lit, neither black nor white");
    expect (redBelow > width * height / 250 && redBelow > redAbove, "the red shells stand in the lower part");

    // 크래시에 무대가 번쩍이고 불기둥이 솟는다. 크래시가 없는 그림과 견준다.
    const auto crashing = request;
    std::erase_if (request.cues, [] (const auto& cue) { return cue.kind == hvd::StageShow::Cue::Kind::crash; });
    std::vector<std::vector<std::uint8_t>> calm;

    if (! draw (calm))
        return ok;

    request = crashing;
    const auto flash = brightnessOf (frames.front(), 0, height / 3), dark = brightnessOf (calm.front(), 0, height / 3);
    const auto fire = brightnessOf (frames.back(), 0, height / 3), after = brightnessOf (calm.back(), 0, height / 3);
    report << "stage " << juce::String (flash, 1) << " at the crash and " << juce::String (fire, 1) << " with the flames, "
           << juce::String (dark, 1) << " and " << juce::String (after, 1) << " without a crash\n";
    expect (flash > dark * 1.10 && dark > 8.0, "the stage flashes with the crash cymbal");
    expect (fire > after * 1.10, "flames rise after the crash");

    // 스틱과 사람들이 움직인다.
    auto changed = 0;

    for (std::size_t i = 0; i < frames.front().size(); i += 4)
        changed += std::abs (frames.front()[i + 1] - frames.back()[i + 1]) > 24 ? 1 : 0;

    report << "changed pixels " << changed << "\n";
    expect (changed > 400, "the players and the crowd move between the frames");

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
