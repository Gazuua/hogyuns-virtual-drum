#include "TrackPlayer.h"

#include <algorithm>
#include <cmath>
#include <cstring>
#include <utility>

namespace hvd
{

namespace
{

constexpr double twoPi = 6.283185307179586;
constexpr float toFloat = 1.0f / 32768.0f;

} // namespace

void TrackPlayer::prepare (double deviceSampleRate)
{
    // 장치를 다시 열면 만들어 둔 조각은 버리고 들리던 자리에서 이어 간다. 옛 조각 표시로 위치를 셈하거나
    // 미리 만들어 둔 만큼 건너뛰지 않게 한다.
    const auto resumeAt = rewindPending ? rewindTarget() : audibleFrame();

    deviceRate = deviceSampleRate > 0.0 ? deviceSampleRate : 48000.0;

    windowTable.resize (maxWindow);

    for (int i = 0; i < maxWindow; ++i)
        windowTable[static_cast<std::size_t> (i)] = static_cast<float> (0.5 - 0.5 * std::cos (twoPi * i / maxWindow));

    for (auto& channel : stretched)
        channel.assign (capacity, 0.0f);

    for (auto& channel : tail)
        channel.assign (maxHop, 0.0f);

    templateMono.assign (maxHop, 0.0f);
    candidateMono.assign (maxHop * 2 + 8, 0.0f);

    jumpTo (resumeAt, true);
}

bool TrackPlayer::setTrack (const TrackData* newTrack) noexcept
{
    if (! incoming.push (newTrack))
        return false;

    requestSerial.fetch_add (1, std::memory_order_release);
    return true;
}

const TrackData* TrackPlayer::popRetiredTrack() noexcept
{
    const TrackData* old = nullptr;
    return retired.pop (old) ? old : nullptr;
}

const TrackData* TrackPlayer::detachTrack() noexcept
{
    hasPendingTrack = false;    // 받아 두기만 한 곡도 넘겨준 쪽이 지운다
    pendingTrack = nullptr;
    playing.store (false, std::memory_order_relaxed);
    length.store (0.0, std::memory_order_relaxed);
    position.store (0.0, std::memory_order_relaxed);
    return std::exchange (track, nullptr);
}

void TrackPlayer::setSpeed (float newSpeed) noexcept
{
    speed.store (std::clamp (newSpeed, 0.5f, 1.5f), std::memory_order_relaxed);
}

void TrackPlayer::setLoop (double startSeconds, double endSeconds, bool enabled) noexcept
{
    loopStart.store (std::max (0.0, startSeconds), std::memory_order_relaxed);
    loopEnd.store (std::max (0.0, endSeconds), std::memory_order_relaxed);
    loopEnabled.store (enabled && endSeconds > startSeconds, std::memory_order_relaxed);
}

void TrackPlayer::takeIncomingTracks() noexcept
{
    const TrackData* newTrack = nullptr;

    while (incoming.pop (newTrack))
    {
        // 받아 두고 바꾸지 못한 곡은 들린 적이 없으니 바로 돌려준다.
        if (hasPendingTrack && pendingTrack != nullptr && pendingTrack != track && pendingTrack != newTrack)
            retired.push (pendingTrack);

        pendingTrack = newTrack;
        hasPendingTrack = true;
    }

    // 지금 곡이 들리지 않을 때 바꾼다. 들리는 중이면 render()가 먼저 10ms에 걸쳐 줄인다 (한 번에 끊으면 딸깍 소리가 난다).
    if (hasPendingTrack && (track == nullptr || currentGain <= 1.0e-5f))
    {
        hasPendingTrack = false;
        applyTrack (std::exchange (pendingTrack, nullptr));
    }
}

bool TrackPlayer::isLoopReturn (double expected, double position, double loopStartSeconds, double loopEndSeconds) noexcept
{
    // 끝을 지나서 구간 안으로 되돌아왔다. 끝을 넘는 조각 하나(최대 0.05초)와 위치를 어림하는 오차만큼 넉넉히 본다.
    // 오래 못 살펴 그 사이에 여러 번 돌았어도 구간 안 어딘가에 있다.
    constexpr double slack = 0.1;

    return loopEndSeconds > loopStartSeconds
        && position < expected
        && expected >= loopEndSeconds - slack
        && position >= loopStartSeconds - slack
        && position <= loopEndSeconds + slack;
}

void TrackPlayer::applyTrack (const TrackData* newTrack) noexcept
{
    if (track != nullptr && track != newTrack)
        retired.push (track);

    track = newTrack;
    previousStart = 0;

    // 창 길이는 약 46ms. 샘플레이트에 맞춰 2의 거듭제곱으로 고른다.
    const auto rate = track != nullptr ? track->sampleRate : 44100.0;
    window = rate < 30000.0 ? 1024 : (rate < 70000.0 ? 2048 : 4096);
    hop = window / 2;

    jumpTo (0.0, true);

    length.store (track != nullptr ? track->seconds() : 0.0, std::memory_order_relaxed);
    position.store (0.0, std::memory_order_relaxed);
}

void TrackPlayer::jumpTo (double frame, bool flush) noexcept
{
    analysisPosition = frame;
    skipSearch = true;
    jumped = true;
    rewindPending = false;

    if (flush)
        resetStretch();
}

void TrackPlayer::resetStretch() noexcept
{
    // 만들어 둔 조각을 버린다. 앞의 한 프레임은 보간용 여유로 비워 두고, 새 조각은 창의 앞쪽 절반으로 부드럽게 시작한다.
    stretched[0][0] = 0.0f;
    stretched[1][0] = 0.0f;
    filled = 1;
    readPosition = 1.0;
    hasTail = false;
    numMarks = 0;
    seamAhead = -1;
    currentGain = 0.0f;
}

double TrackPlayer::rewindTarget() const noexcept
{
    // 끝까지 재생한 뒤에 돌아갈 자리: 처음, 반복 중이면 반복 시작 지점
    if (track == nullptr || ! loopEnabled.load (std::memory_order_relaxed))
        return 0.0;

    return std::floor (loopStart.load (std::memory_order_relaxed) * track->sampleRate);
}

int TrackPlayer::findBestOffset (std::int64_t templateStart, std::int64_t nominal) noexcept
{
    // 직전 조각에 자연스럽게 이어지는 부분(template)과 가장 닮은 곳을 nominal 주변에서 찾는다.
    const auto range = hop / 2;
    const auto numFrames = static_cast<std::int64_t> (track->frames());
    const auto* data = track->samples.data();

    const auto monoAt = [data, numFrames] (std::int64_t frame) noexcept
    {
        if (frame < 0 || frame >= numFrames)
            return 0.0f;

        const auto index = static_cast<std::size_t> (frame) * 2;
        return static_cast<float> (static_cast<int> (data[index]) + static_cast<int> (data[index + 1]));
    };

    for (int i = 0; i < hop; ++i)
        templateMono[static_cast<std::size_t> (i)] = monoAt (templateStart + i);

    const auto candidateLength = hop + 2 * range;

    for (int i = 0; i < candidateLength; ++i)
        candidateMono[static_cast<std::size_t> (i)] = monoAt (nominal - range + i);

    const auto* reference = templateMono.data();
    const auto* candidates = candidateMono.data();

    // 닮은 정도: 정규화한 상관. offset은 -range ~ range.
    const auto score = [reference, candidates, range, this] (int offset, int step) noexcept
    {
        const auto* candidate = candidates + (offset + range);
        auto correlation = 0.0f;
        auto energy = 1.0e-3f;

        for (int i = 0; i < hop; i += step)
        {
            correlation += reference[i] * candidate[i];
            energy += candidate[i] * candidate[i];
        }

        return correlation / std::sqrt (energy);
    };

    // 먼저 성기게 훑고, 가장 좋은 곳 주변만 촘촘하게 다시 본다.
    auto best = 0;
    auto bestScore = score (0, 4);

    for (int offset = -range; offset <= range; offset += 4)
    {
        if (const auto value = score (offset, 4); value > bestScore)
        {
            bestScore = value;
            best = offset;
        }
    }

    const auto coarse = best;
    bestScore = score (coarse, 1);

    for (int offset = std::max (-range, coarse - 3); offset <= std::min (range, coarse + 3); ++offset)
    {
        if (const auto value = score (offset, 1); value > bestScore)
        {
            bestScore = value;
            best = offset;
        }
    }

    return best;
}

void TrackPlayer::generateFrame (int frameInBlock) noexcept
{
    const auto numFrames = static_cast<std::int64_t> (track->frames());
    const auto* data = track->samples.data();
    const auto currentSpeed = static_cast<double> (speed.load (std::memory_order_relaxed));
    const auto unchanged = std::abs (currentSpeed - 1.0) < 1.0e-4;
    const auto slope = unchanged ? 1.0 : currentSpeed;

    // 옮긴 직후에는 새 소리의 첫 샘플이 analysisPosition이 되게 읽는다. 조각의 앞쪽 절반은 원본 빠르기로 나가고
    // 창 가운데부터 속도대로 가므로, 그만큼 앞에서 읽어야 위치가 처음부터 속도대로 곧게 간다.
    auto nominal = jumped ? analysisPosition - hop * (1.0 - slope) : analysisPosition;
    auto lap = false;

    // 구간 반복: 이번 조각이 끝 지점 너머를 읽게 되면 그 전에 구간 길이만큼 되돌아간다. 겹쳐 더하는 이음매가
    // 시작 지점 앞(예비 구간)에서 끝나 첫 박이 제 시각에 제 크기로 나고, 한 바퀴가 구간 길이와 꼭 같다.
    if (loopEnabled.load (std::memory_order_relaxed))
    {
        const auto start = loopStart.load (std::memory_order_relaxed) * track->sampleRate;
        const auto end = std::min (loopEnd.load (std::memory_order_relaxed) * track->sampleRate, static_cast<double> (numFrames));
        const auto loopLength = end - start;
        const auto over = nominal + window - end;

        if (loopLength > window && over > 0.0)
        {
            if (over <= 2.0 * hop)
            {
                nominal -= loopLength;
                lap = ! jumped;    // 옮겨 온 자리가 끝 가까이였으면 바퀴로 세지 않는다
            }
            else
            {
                nominal = start - hop;    // 구간 뒤에서 들어왔다 (구간을 앞으로 옮김 등): 시작 지점이 창 가운데에 오게
            }

            skipSearch = true;
        }
    }

    jumped = false;
    auto chosen = static_cast<std::int64_t> (std::llround (nominal));

    if (hasTail && ! skipSearch)
    {
        if (unchanged)
            chosen = previousStart + hop;    // 원래 속도에서는 그대로 이어 붙여 원본과 똑같이 낸다
        else
            chosen += findBestOffset (previousStart + hop, chosen);
    }

    skipSearch = false;

    const auto tableStep = static_cast<std::size_t> (maxWindow / window);
    const auto base = static_cast<std::size_t> (filled);

    for (std::size_t channel = 0; channel < 2; ++channel)
    {
        auto* output = stretched[channel].data() + base;
        auto* overlap = tail[channel].data();

        for (int i = 0; i < hop; ++i)
        {
            const auto first = chosen + i;
            const auto second = chosen + hop + i;

            const auto firstValue = (first >= 0 && first < numFrames)
                                        ? static_cast<float> (data[static_cast<std::size_t> (first) * 2 + channel]) * toFloat
                                        : 0.0f;
            const auto secondValue = (second >= 0 && second < numFrames)
                                        ? static_cast<float> (data[static_cast<std::size_t> (second) * 2 + channel]) * toFloat
                                        : 0.0f;

            const auto index = static_cast<std::size_t> (i);

            // 앞 조각의 뒤쪽 절반과 이번 조각의 앞쪽 절반을 겹쳐 더한다.
            output[i] = (hasTail ? overlap[i] : 0.0f) + firstValue * windowTable[index * tableStep];
            overlap[i] = secondValue * windowTable[(index + static_cast<std::size_t> (hop)) * tableStep];
        }
    }

    // 이 조각이 원본의 어디에 놓이는지 적어 둔다. 원래 속도에서는 실제로 읽은 자리를, 바꾼 속도에서는 맞춤 탐색 전의
    // 자리를 잇는다 (탐색 폭만큼 흔들리지 않고 속도대로 곧게 가게).
    if (numMarks == maxMarks)
    {
        std::copy (marks.begin() + 1, marks.end(), marks.begin());
        --numMarks;
    }

    const auto lineStart = unchanged ? static_cast<double> (chosen) : nominal;
    marks[static_cast<std::size_t> (numMarks++)] = { filled, lineStart + hop, slope };

    if (lap)
    {
        if (seamAhead >= 0)
            noteSeam (frameInBlock);    // 앞 이음매가 아직 안 나갔다 (아주 짧은 구간을 빠르게): 지금 센다

        seamAhead = filled + hop;       // 위치는 이 조각의 창 가운데에서 되돌아간다
    }

    hasTail = true;
    filled += hop;
    previousStart = chosen;
    analysisPosition = lineStart + hop * slope;

    // 마지막 조각의 뒤쪽 절반까지 다 내보낸 뒤에 끝난 것으로 본다. (끝을 넘은 부분은 무음으로 읽힌다)
    // 다른 곡으로 바꾸려고 줄이는 중이면 재생 표시는 새 곡의 것이므로 건드리지 않는다.
    if (analysisPosition >= static_cast<double> (numFrames + hop) && ! rewindPending && ! hasPendingTrack)
    {
        // 끝까지 재생했다. 남은 소리가 사라지면 render()가 처음으로 되돌린다.
        playing.store (false, std::memory_order_relaxed);
        rewindPending = true;
    }
}

void TrackPlayer::noteSeam (int frameInBlock) noexcept
{
    seamAhead = -1;
    lastLapFrame.store (frameInBlock, std::memory_order_relaxed);
    lapCount.store (lapCount.load (std::memory_order_relaxed) + 1, std::memory_order_relaxed);
}

void TrackPlayer::render (float* left, float* right, int numFrames) noexcept
{
    // 요청 쪽은 값을 바꾼 뒤 번호를 올린다. 번호를 먼저 읽으면 그 번호까지의 요청은 이번에 모두 보인다.
    const auto serial = requestSerial.load (std::memory_order_acquire);
    lastLapFrame.store (-1, std::memory_order_relaxed);
    takeIncomingTracks();

    const auto noTrack = [this, serial]() noexcept
    {
        // 곡이 없으면 진행 중이 아니다. 이 표시를 그대로 두면 곡을 닫은 뒤에도 "재생 중"으로 남는다.
        renderActive.store (false, std::memory_order_relaxed);
        renderSerial.store (serial, std::memory_order_relaxed);
    };

    if (track == nullptr || track->frames() < 4)
    {
        noTrack();
        return;
    }

    // 다른 곡으로 바꾸려고 지금 곡을 줄이는 중에는 이동을 받지 않는다. 바꾼 뒤의 곡에 쓴다.
    auto target = hasPendingTrack ? noSeek : seekRequest.exchange (noSeek, std::memory_order_acquire);

    if (target > noSeek * 0.5)
    {
        // 곡을 연 바로 뒤에 건 이동이면 그 곡이 방금 들어왔을 수 있다. 먼저 받아야 이동이 옛 곡에 쓰이고 사라지지 않는다.
        takeIncomingTracks();

        // 받은 곡을 지금 곡을 줄인 뒤에 바꾸게 됐으면 이동도 그때 쓴다. 그 사이에 새 이동이 걸렸으면 그것을 둔다.
        if (hasPendingTrack)
        {
            auto expected = noSeek;
            seekRequest.compare_exchange_strong (expected, target, std::memory_order_acq_rel);
            target = noSeek;
        }
    }

    if (target > noSeek * 0.5)
    {
        if (track == nullptr || track->frames() < 4)
        {
            noTrack();
            return;
        }

        // 소리가 꺼져 있으면(멈춤) 만들어 둔 조각도 버린다. 남겨 두면 틀 때 옛 자리 소리가 먼저 나고,
        // 멈춘 동안 알리는 위치도 옛 자리다. 재생 중이면 지금 소리에서 새 자리로 겹쳐 넘어간다.
        const auto flush = flushOnSeek.exchange (false, std::memory_order_relaxed) || currentGain <= 1.0e-5f;
        const auto last = static_cast<double> (track->frames() - 1);
        jumpTo (std::min (std::floor (target * track->sampleRate), last), flush);
    }

    // 다른 곡으로 바꾸려고 줄이는 중이면 지금 곡은 멈춘 것으로 친다. 받은 요청은 아직 쓰지 않았으므로 번호도 그대로 둔다.
    const auto wantPlay = ! hasPendingTrack && playing.load (std::memory_order_relaxed);
    const auto targetGain = wantPlay ? gain.load (std::memory_order_relaxed) : 0.0f;

    renderStart.store (audibleFrame() / track->sampleRate, std::memory_order_relaxed);
    renderActive.store (wantPlay || currentGain > 1.0e-5f, std::memory_order_relaxed);

    if (! hasPendingTrack)
        renderSerial.store (serial, std::memory_order_relaxed);

    if (! wantPlay && currentGain <= 1.0e-5f)
    {
        currentGain = 0.0f;

        // 끝까지 재생한 뒤에는 처음(반복 중이면 반복 시작 지점)으로 돌아가 기다린다.
        if (rewindPending)
            jumpTo (rewindTarget(), true);

        position.store (std::clamp (audibleFrame() / track->sampleRate, 0.0, track->seconds()), std::memory_order_relaxed);
        return;
    }

    const auto ratio = track->sampleRate / deviceRate;
    const auto slew = static_cast<float> (1.0 / (0.01 * deviceRate));    // 켜고 끌 때 10ms에 걸쳐 바뀐다

    for (int i = 0; i < numFrames; ++i)
    {
        auto index = static_cast<int> (readPosition);

        // 보간에 뒤쪽 두 프레임이 필요하다. 모자라면 조각을 더 만든다.
        while (index + 3 > filled)
        {
            if (filled + hop > capacity)
            {
                // 이미 읽은 앞부분을 버리고 당긴다.
                const auto drop = index - 1;
                const auto keep = static_cast<std::size_t> (filled - drop);

                for (auto& channel : stretched)
                    std::memmove (channel.data(), channel.data() + drop, keep * sizeof (float));

                filled -= drop;
                readPosition -= static_cast<double> (drop);
                index -= drop;

                if (seamAhead >= 0)
                    seamAhead -= drop;

                // 조각 표시도 함께 당긴다. 읽는 자리가 다음 조각의 창 가운데를 지났으면 앞 조각은 더 쓰지 않는다.
                for (int m = 0; m < numMarks; ++m)
                    marks[static_cast<std::size_t> (m)].base -= drop;

                auto unused = 0;

                while (unused + 1 < numMarks && static_cast<double> (marks[static_cast<std::size_t> (unused + 1)].base + hop) <= readPosition)
                    ++unused;

                if (unused > 0)
                {
                    std::copy (marks.begin() + unused, marks.begin() + numMarks, marks.begin());
                    numMarks -= unused;
                }
            }

            generateFrame (i);
        }

        if (seamAhead >= 0 && readPosition >= static_cast<double> (seamAhead))
            noteSeam (i);

        const auto t = static_cast<float> (readPosition - static_cast<double> (index));

        const auto interpolate = [t] (const float* y) noexcept
        {
            const auto c1 = 0.5f * (y[1] - y[-1]);
            const auto c2 = y[-1] - 2.5f * y[0] + 2.0f * y[1] - 0.5f * y[2];
            const auto c3 = 0.5f * (y[2] - y[-1]) + 1.5f * (y[0] - y[1]);
            return ((c3 * t + c2) * t + c1) * t + y[0];
        };

        currentGain += std::clamp (targetGain - currentGain, -slew, slew);

        if (left != nullptr)
            left[i] += interpolate (stretched[0].data() + index) * currentGain;

        if (right != nullptr)
            right[i] += interpolate (stretched[1].data() + index) * currentGain;

        readPosition += ratio;
    }

    position.store (std::clamp (audibleFrame() / track->sampleRate, 0.0, track->seconds()), std::memory_order_relaxed);
}

double TrackPlayer::audibleFrame() const noexcept
{
    // 아직 만든 조각이 없으면 옮겨 간 자리가 곧 나갈 자리다.
    if (numMarks == 0)
        return analysisPosition;

    // 읽는 자리가 창 가운데를 지난 마지막 조각의 직선을 따른다. 첫 조각의 가운데보다 앞이면 그 직선을 뒤로 늘인다.
    auto m = numMarks - 1;

    while (m > 0 && readPosition < static_cast<double> (marks[static_cast<std::size_t> (m)].base + hop))
        --m;

    const auto& mark = marks[static_cast<std::size_t> (m)];
    return mark.centre + (readPosition - static_cast<double> (mark.base + hop)) * mark.slope;
}

} // namespace hvd
