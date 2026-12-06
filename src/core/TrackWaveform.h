#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <vector>

#include "TrackPlayer.h"

namespace hvd
{

/** 곡의 파형을 화면에 그릴 만큼 줄인 것: 곡을 같은 길이의 칸으로 나눠, 칸마다 가장 큰 크기와 평균 크기를 담는다.
    값은 0 ~ 1(16비트의 꼭대기가 1)이고 좌우를 함께 본다. 만든 뒤에는 바꾸지 않는다. */
struct TrackWaveform
{
    std::vector<float> peaks;     // 칸마다 가장 큰 절댓값
    std::vector<float> levels;    // 칸마다 제곱 평균의 제곱근(RMS). 꼭대기가 눌린 곡도 큰 구간과 작은 구간이 갈린다
    float highestPeak = 0.0f;     // 곡 전체에서 가장 큰 값
    double seconds = 0.0;         // 곡의 길이

    std::size_t size() const noexcept    { return peaks.size(); }

    /** values(peaks나 levels)에서 곡의 from ~ to(곡 전체가 0 ~ 1)에 걸친 칸들 가운데 가장 큰 값.
        화소 하나가 여러 칸을 덮을 때 쓴다. 한 칸보다 좁은 구간은 그 구간이 시작하는 칸의 값이다. */
    static float highestBetween (const std::vector<float>& values, double from, double to) noexcept
    {
        if (values.empty())
            return 0.0f;

        const auto count = static_cast<double> (values.size());
        const auto first = std::min (values.size() - 1, static_cast<std::size_t> (std::max (0.0, from) * count));
        const auto end = std::clamp (static_cast<std::size_t> (std::ceil (std::max (0.0, to) * count)), first + 1, values.size());

        return *std::max_element (values.begin() + static_cast<std::ptrdiff_t> (first), values.begin() + static_cast<std::ptrdiff_t> (end));
    }
};

/** 곡을 numBins칸으로 줄인다 (곡이 그보다 짧으면 프레임마다 한 칸, 빈 곡은 빈 파형).
    곡 전체를 한 번 훑는다 (4분짜리 곡에 12ms쯤). 오디오 스레드에서는 부르지 않는다. */
inline TrackWaveform makeTrackWaveform (const TrackData& track, std::size_t numBins = 4000)
{
    TrackWaveform wave;
    const auto frames = track.frames();
    const auto bins = std::min (numBins, frames);

    if (bins == 0)
        return wave;

    wave.seconds = track.seconds();
    wave.peaks.resize (bins);
    wave.levels.resize (bins);

    const auto* samples = track.samples.data();

    for (std::size_t bin = 0; bin < bins; ++bin)
    {
        // 칸의 경계는 정수 프레임이다. 프레임마다 꼭 한 칸에 든다.
        const auto begin = bin * frames / bins * 2, end = (bin + 1) * frames / bins * 2;
        int lowest = 0, highest = 0;
        std::int64_t squares = 0;

        for (auto i = begin; i < end; ++i)
        {
            const int value = samples[i];
            lowest = std::min (lowest, value);
            highest = std::max (highest, value);
            squares += value * value;
        }

        const auto peak = static_cast<float> (std::max (highest, -lowest)) / 32768.0f;
        wave.peaks[bin] = peak;
        wave.levels[bin] = static_cast<float> (std::sqrt (static_cast<double> (squares) / static_cast<double> (end - begin)) / 32768.0);
        wave.highestPeak = std::max (wave.highestPeak, peak);
    }

    return wave;
}

} // namespace hvd
