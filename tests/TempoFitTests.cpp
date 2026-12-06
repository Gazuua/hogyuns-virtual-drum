// 코어 자동 테스트: 박자 찾기: 일정한 템포, 박자표, 템포 바뀜.

#include "CoreTestList.h"
#include "CoreTestSupport.h"

#include "core/DrumParts.h"
#include "core/TempoFit.h"
#include "core/TempoMap.h"

namespace coretests
{

namespace
{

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

} // namespace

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

namespace
{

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

} // namespace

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

namespace
{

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

} // namespace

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

} // namespace coretests
