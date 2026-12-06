// 코어 자동 테스트: 반주 재생: 속도, 구간과 이음매, 리샘플, 리플레이, 요청 번호, 파형, SyncRing.

#include "CoreTestList.h"
#include "CoreTestSupport.h"

#include "core/Replay.h"
#include "core/SyncRing.h"
#include "core/TrackPlayer.h"
#include "core/TrackWaveform.h"

namespace coretests
{

namespace
{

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

} // namespace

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

namespace
{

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

} // namespace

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

} // namespace coretests
