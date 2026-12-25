#include "SceneFrames.h"

#include <algorithm>
#include <array>
#include <chrono>
#include <cstdio>
#include <utility>

namespace
{

constexpr std::size_t maxReady = 4;    // 그려 놓고 기다리는 프레임 (1080p 한 장이 8MB)

/** 손발이 친 수, 터진 것들의 시각, 프레임마다 걸린 시간. */
std::string summary (const hvd::DrummerMotion& motion, const hvd::StageEffects& effects, double secondsPerFrame)
{
    using Motion = hvd::DrummerMotion;

    const auto strokes = [&motion] (Motion::Side side)
    {
        const auto& contacts = motion.getContacts (side);
        return static_cast<int> (std::count_if (contacts.begin(), contacts.end(), [] (const auto& c) { return ! c.resting; }));
    };

    std::array<char, 200> text {};
    std::snprintf (text.data(), text.size(), "strokes left hand %d, right hand %d, left foot %d, right foot %d\n3d frames %.1f ms each\n",
                   strokes (Motion::left), strokes (Motion::right), static_cast<int> (motion.getSteps (Motion::left).size()),
                   static_cast<int> (motion.getSteps (Motion::right).size()), 1000.0 * secondsPerFrame);
    std::string lines = text.data();
    lines += "blasts";

    for (const auto& blast : effects.getBlasts())
    {
        std::snprintf (text.data(), text.size(), " %s %.1f", blast.kind == hvd::StageEffects::Blast::Kind::flame ? "flame" : "smoke", blast.seconds);
        lines += text.data();
    }

    lines += ", confetti";

    for (const auto time : effects.getConfettiTimes())
    {
        std::snprintf (text.data(), text.size(), " %.1f", time);
        lines += text.data();
    }

    return lines + "\n";
}

} // namespace

SceneFrames::SceneFrames (Request newRequest)
    : request (std::move (newRequest)), thread ([this] { run(); })
{
}

SceneFrames::~SceneFrames()
{
    stopping.store (true);
    room.notify_all();
    thread.join();
}

bool SceneFrames::take (std::vector<std::uint8_t>& frame)
{
    {
        const std::scoped_lock guard (lock);

        if (ready.empty())
            return false;

        frame = std::move (ready.front());
        ready.pop_front();
    }

    room.notify_all();
    return true;
}

void SceneFrames::giveBack (std::vector<std::uint8_t> frame)
{
    const std::scoped_lock guard (lock);
    spare.push_back (std::move (frame));
}

std::string SceneFrames::getError() const
{
    const std::scoped_lock guard (lock);
    return error;
}

std::string SceneFrames::describe() const
{
    const std::scoped_lock guard (lock);
    return report;
}

void SceneFrames::fail (const std::string& reason)
{
    const std::scoped_lock guard (lock);
    error = reason;
}

void SceneFrames::run()
{
    const hvd::DrumScene scene;
    const hvd::DrummerMotion motion (scene, request.hits, request.rightKickKey, request.hatMoves, request.chokes, request.beats);

    const hvd::StageShow show (request.beats, request.cues);
    const hvd::Confetti confetti (scene, show.getEffects().getConfettiTimes());
    const StageCast cast;
    SceneRenderer renderer (scene, cast);
    const auto stopped = [this] { return stopping.load (std::memory_order_relaxed); };

    if (const auto failure = renderer.open (request.settings, stopped, [this] (float done) { preparation.store (done, std::memory_order_relaxed); });
        ! failure.empty())
    {
        fail (failure);
        return;
    }

    const auto size = static_cast<std::size_t> (request.settings.width) * static_cast<std::size_t> (request.settings.height) * 4;
    const auto began = std::chrono::steady_clock::now();

    // 그래픽 카드에 몇 프레임을 앞서 맡겨 두고 다 된 것부터 받는다.
    for (int frame = 0; frame < request.numFrames + SceneRenderer::framesBehind && ! stopped(); ++frame)
    {
        if (frame < request.numFrames)
            renderer.begin (motion, show, confetti, (frame + 0.5) / request.settings.framesPerSecond);

        if (frame < SceneRenderer::framesBehind)
            continue;

        std::vector<std::uint8_t> pixels;

        {
            std::unique_lock guard (lock);
            room.wait (guard, [&] { return ready.size() < maxReady || stopped(); });

            if (! spare.empty())
            {
                pixels = std::move (spare.front());
                spare.pop_front();
            }
        }

        if (stopped())
            return;

        pixels.resize (size);

        if (const auto failure = renderer.finish (pixels.data()); ! failure.empty())
        {
            fail (failure);
            return;
        }

        const std::scoped_lock guard (lock);

        // 마지막 프레임을 받은 쪽은 바로 보고서를 읽을 수 있다. 그래서 먼저 적는다.
        if (frame + 1 == request.numFrames + SceneRenderer::framesBehind)
            report = renderer.describe() + summary (motion, show.getEffects(), std::chrono::duration<double> (std::chrono::steady_clock::now() - began).count() / request.numFrames);

        ready.push_back (std::move (pixels));
    }
}
