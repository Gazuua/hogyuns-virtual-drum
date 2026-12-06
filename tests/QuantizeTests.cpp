// 코어 자동 테스트: 악보 모델과 정박 보정.

#include "CoreTestList.h"
#include "CoreTestSupport.h"

#include "core/ScoreLayout.h"
#include "core/ScoreQuantize.h"
#include "core/TempoMap.h"

namespace coretests
{

void testScoreModel()
{
    CHECK (hvd::ticksPerBeat == 960);

    // 빈 악보: 템포 120, 4/4, 마디 하나
    hvd::Score score;
    CHECK (score.tempo.isValid() && score.beatsPerBar() == 4 && score.ticksPerBar() == 3840);
    CHECK (! score.hasSong() && score.barCount() == 1);

    // 틱이 든 마디. 틱 0 앞은 음수 마디다.
    CHECK (score.barOfTick (0) == 0 && score.barOfTick (3839) == 0 && score.barOfTick (3840) == 1);
    CHECK (score.barOfTick (-1) == -1 && score.barOfTick (-3840) == -1 && score.barOfTick (-3841) == -2);

    // 마디 수: numBars와 음표가 놓인 마지막 마디 가운데 큰 쪽
    score.numBars = 5;
    CHECK (score.barCount() == 5);
    score.notes.push_back (makeNote (7 * 3840 + 240, "snare"));
    CHECK (score.barCount() == 8);
    score.numBars = 12;
    CHECK (score.barCount() == 12);

    // 첫 박 앞의 음표만 있으면 마디 하나
    hvd::Score pickup;
    pickup.notes.push_back (makeNote (-480, "kick"));
    CHECK (pickup.barCount() == 1 && pickup.barOfTick (pickup.notes[0].tick) == -1);

    // 3/4: 마디 하나가 세 박. 박 수가 0 이하면 1로 본다.
    hvd::Score waltz;
    waltz.tempo.beatsPerBar = 3;
    CHECK (waltz.ticksPerBar() == 2880 && waltz.barOfTick (2879) == 0 && waltz.barOfTick (2880) == 1);
    waltz.tempo.beatsPerBar = 0;
    CHECK (waltz.beatsPerBar() == 1 && waltz.ticksPerBar() == 960);

    // 틱과 곡 안의 시각: 120 BPM, 1초가 첫 박
    hvd::Score song;
    song.songFile = "song.mp3";
    song.tempo = hvd::TempoMap (120.0, 1.0);
    CHECK (song.hasSong());
    CHECK (isNear (static_cast<float> (song.secondsOfTick (0.0)), 1.0f) && isNear (static_cast<float> (song.secondsOfTick (960.0)), 1.5f));
    CHECK (isNear (static_cast<float> (song.secondsOfTick (-960.0)), 0.5f) && isNear (static_cast<float> (song.secondsOfTick (240.0)), 1.125f));
    CHECK (isNear (static_cast<float> (song.tickOfSeconds (2.0)), 1920.0f, 1.0e-3f) && isNear (static_cast<float> (song.tickOfSeconds (0.0)), -1920.0f, 1.0e-3f));

    for (const auto tick : { -3840.0, 0.0, 320.0, 12345.0 })
        CHECK (isNear (static_cast<float> (song.tickOfSeconds (song.secondsOfTick (tick))), static_cast<float> (tick), 1.0e-2f));

    // 줄 세우기: 틱 순, 같은 틱에서는 패드 순. 틱과 패드가 같은 것은 넣은 순서 그대로.
    hvd::Score mixed;
    mixed.notes.push_back (makeNote (480, "snare"));
    mixed.notes.push_back (makeNote (0, "kick"));
    mixed.notes.push_back (makeNote (480, "hihat_closed"));
    mixed.notes.push_back (makeNote (0, "hihat_closed", hvd::ScoreNote::accent));
    mixed.notes.push_back (makeNote (0, "hihat_closed", hvd::ScoreNote::ghost));
    mixed.notes.push_back (makeNote (-240, "tom_low"));
    mixed.sortNotes();

    CHECK (mixed.notes[0].tick == -240 && mixed.notes[0].pad == "tom_low");
    CHECK (mixed.notes[1].tick == 0 && mixed.notes[1].pad == "hihat_closed" && mixed.notes[1].flags == hvd::ScoreNote::accent);
    CHECK (mixed.notes[2].tick == 0 && mixed.notes[2].pad == "hihat_closed" && mixed.notes[2].flags == hvd::ScoreNote::ghost);
    CHECK (mixed.notes[3].tick == 0 && mixed.notes[3].pad == "kick");
    CHECK (mixed.notes[4].tick == 480 && mixed.notes[4].pad == "hihat_closed" && mixed.notes[5].pad == "snare");
}

namespace
{

/** 정박 보정 검사에 쓰는 연주: 박 격자의 칸에 친 것(흔들림과 늦음을 얹는다)과 그것이 놓여야 할 칸. */
struct PlayedPattern
{
    PlayedPattern (double bpm, double firstBeat, double jitter = 0.0, double late = 0.0)
        : tempo (bpm, firstBeat), jitterMs (jitter), lateMs (late)
    {
    }

    /** tick 자리에 pad를 친다. ±jitterMs 안에서 고르게 흔들고 lateMs만큼 늦춘다. */
    void add (std::int64_t tick, const char* pad, float velocity = 1.0f)
    {
        state = state * 1664525u + 1013904223u;
        const auto wobble = (static_cast<double> (state >> 8) / 8388608.0 - 1.0) * jitterMs;

        hits.push_back ({ tempo.secondsAt (static_cast<double> (tick) / hvd::ticksPerBeat) + (wobble + lateMs) * 0.001, pad, velocity, false });
        expected.push_back (makeNote (tick, pad));
    }

    /** 8비트 한 마디: 하이햇 8분음표, 킥 1·3박(홀수 마디는 3박 뒤 8분음표에도), 스네어 2·4박. */
    void addEightBeatBar (int bar)
    {
        const auto start = static_cast<std::int64_t> (bar) * 4 * hvd::ticksPerBeat;

        for (int i = 0; i < 8; ++i)
            add (start + i * 480, "hihat_closed", 0.9f);

        add (start, "kick");
        add (start + 1920, "kick");
        add (start + 960, "snare");
        add (start + 2880, "snare");

        if (bar % 2 == 1)
            add (start + 2400, "kick");
    }

    hvd::TempoMap tempo;
    double jitterMs, lateMs;
    std::uint32_t state = 0x2468ace1u;
    std::vector<hvd::PlayedHit> hits;
    std::vector<hvd::ScoreNote> expected;    // 틱과 패드만 쓴다
};

const hvd::ScoreNote* findNote (const std::vector<hvd::ScoreNote>& notes, std::int64_t tick, std::string_view pad)
{
    for (const auto& note : notes)
        if (note.tick == tick && note.pad == pad)
            return &note;

    return nullptr;
}

/** 놓여야 할 칸마다 음표가 있고 다른 음표는 없는지. */
bool allInPlace (const hvd::QuantizeResult& result, const PlayedPattern& pattern)
{
    if (result.notes.size() != pattern.expected.size())
        return false;

    for (const auto& note : pattern.expected)
        if (findNote (result.notes, note.tick, note.pad) == nullptr)
            return false;

    return true;
}

/** 모든 음표의 틱이 step의 배수인지. */
bool allOnGrid (const std::vector<hvd::ScoreNote>& notes, int step)
{
    return std::all_of (notes.begin(), notes.end(), [step] (const hvd::ScoreNote& note) { return note.tick % step == 0; });
}

} // namespace

void testQuantize()
{
    using hvd::ScoreNote;
    const auto has = [] (const ScoreNote* note, std::uint8_t flag) { return note != nullptr && (note->flags & flag) != 0; };

    // 120 BPM의 8비트를 ±15ms 흔들어 친 것 (곡은 1초에서 시작): 모두 제 칸에 놓이고 애매한 것이 없다.
    {
        PlayedPattern pattern (120.0, 1.0, 15.0);

        for (int bar = 0; bar < 4; ++bar)
            pattern.addEightBeatBar (bar);

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (result, pattern));
        CHECK (result.numUncertain == 0 && result.numMerged == 0 && std::abs (result.leanMs) < 5.0);

        // 틱 순, 같은 틱에서는 패드 순. 세게 한 번씩 친 것이라 표시도 뒤따르는 타격도 없다.
        const auto inOrder = std::is_sorted (result.notes.begin(), result.notes.end(), [] (const ScoreNote& a, const ScoreNote& b)
        {
            return a.tick != b.tick ? a.tick < b.tick : a.pad < b.pad;
        });
        const auto plain = std::all_of (result.notes.begin(), result.notes.end(), [] (const ScoreNote& note) { return note.flags == 0 && note.extras.empty(); });
        CHECK (inOrder && plain);

        // 순서를 섞어 주어도 같다. 시각이 수가 아닌 타격은 버린다.
        auto shuffled = pattern.hits;
        std::reverse (shuffled.begin(), shuffled.end());
        shuffled.push_back ({ std::numeric_limits<double>::quiet_NaN(), "snare", 1.0f, false });

        const auto again = hvd::quantizeHits (shuffled, pattern.tempo);
        CHECK (allInPlace (again, pattern) && isNear (static_cast<float> (again.leanMs), static_cast<float> (result.leanMs)));

        // 틱이 정수로 떨어지지 않는 칸 수(7)는 16분음표(4)로 본다
        hvd::QuantizeOptions options;
        options.division = 7;
        CHECK (allInPlace (hvd::quantizeHits (pattern.hits, pattern.tempo, options), pattern));
    }

    // 한결같이 12ms 늦게 친 것: 그만큼을 치우침으로 재서 뺀다. 빼지 않아도 놓이는 칸은 같다.
    {
        PlayedPattern pattern (120.0, 1.0, 0.0, 12.0);

        for (int bar = 0; bar < 4; ++bar)
            pattern.addEightBeatBar (bar);

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (result, pattern) && isNear (static_cast<float> (result.leanMs), 12.0f, 0.01f));

        hvd::QuantizeOptions options;
        options.removeLean = false;

        const auto kept = hvd::quantizeHits (pattern.hits, pattern.tempo, options);
        CHECK (allInPlace (kept, pattern) && kept.leanMs == 0.0 && kept.numUncertain == 0);
    }

    // 150 BPM(16분음표 한 칸 100ms)에서 40ms 일찍: 빼면 애매한 것이 없고, 빼지 않으면 모두 애매하다 (칸의 40%).
    {
        PlayedPattern pattern (150.0, 0.0, 0.0, -40.0);
        pattern.addEightBeatBar (0);
        pattern.addEightBeatBar (1);

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (result, pattern) && result.numUncertain == 0 && isNear (static_cast<float> (result.leanMs), -40.0f, 0.01f));

        hvd::QuantizeOptions options;
        options.removeLean = false;

        const auto kept = hvd::quantizeHits (pattern.hits, pattern.tempo, options);
        CHECK (allInPlace (kept, pattern) && kept.numUncertain == static_cast<int> (kept.notes.size()));
    }

    // 여덟 번보다 적게 친 것에서는 치우침을 재지 않는다
    {
        PlayedPattern pattern (120.0, 0.0, 0.0, 30.0);

        for (int i = 0; i < 7; ++i)
            pattern.add (i * 960, i % 2 == 0 ? "kick" : "snare");

        const auto few = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (few, pattern) && few.leanMs == 0.0);

        pattern.add (7 * 960, "snare");
        const auto enough = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (enough, pattern) && isNear (static_cast<float> (enough.leanMs), 30.0f, 0.01f));
    }

    // 칸(125ms)의 40% 늦은 타격은 제 칸에 놓이되 애매하다. 60% 늦은 타격은 다음 칸이다 (그 칸에서 40% 이르다).
    // 애매한 것은 칸의 35%를 넘게 벗어난 것이다.
    {
        PlayedPattern pattern (120.0, 0.0);
        pattern.addEightBeatBar (0);
        pattern.addEightBeatBar (1);

        const auto beat = [&pattern] (double beats) { return pattern.tempo.secondsAt (beats); };
        pattern.hits.push_back ({ beat (0.25) + 0.050, "tom_high", 1.0f, false });
        pattern.hits.push_back ({ beat (1.25) + 0.075, "tom_mid", 1.0f, false });
        pattern.hits.push_back ({ beat (2.25) + 0.0425, "tom_floor", 1.0f, false });    // 34%
        pattern.hits.push_back ({ beat (3.25) + 0.045, "tom_low", 1.0f, false });       // 36%

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (result.notes.size() == pattern.expected.size() + 4 && result.numUncertain == 3 && result.leanMs == 0.0);
        CHECK (has (findNote (result.notes, 240, "tom_high"), ScoreNote::uncertain));
        CHECK (has (findNote (result.notes, 1440, "tom_mid"), ScoreNote::uncertain));
        CHECK (findNote (result.notes, 2160, "tom_floor") != nullptr && ! has (findNote (result.notes, 2160, "tom_floor"), ScoreNote::uncertain));
        CHECK (has (findNote (result.notes, 3120, "tom_low"), ScoreNote::uncertain));
    }

    // 같은 칸에 같은 패드를 두 번 치면 센 쪽 하나만 남긴다 (세게-여리게는 플램이 아니다). 패드가 다르면 둘 다 남는다.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto result = hvd::quantizeHits ({ { 0.480, "snare", 0.6f, false }, { 0.530, "snare", 0.9f, false }, { 0.530, "kick", 1.0f, false },
                                                 { 1.490, "snare", 0.9f, false }, { 1.515, "snare", 0.6f, false } }, tempo);
        CHECK (result.notes.size() == 3 && result.numMerged == 2);

        const auto* first = findNote (result.notes, 960, "snare");
        const auto* second = findNote (result.notes, 2880, "snare");
        CHECK (first != nullptr && second != nullptr && findNote (result.notes, 960, "kick") != nullptr);

        if (first != nullptr && second != nullptr)
        {
            CHECK (isNear (first->velocity, 0.9f) && first->flags == 0);
            CHECK (isNear (second->velocity, 0.9f) && second->flags == 0);
        }
    }

    // 플램: 같은 칸에 여리게-세게로 40ms 안에 이어 친 것은 뒤의 것 하나에 표시를 단다. 합친 것으로 세지 않는다.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto result = hvd::quantizeHits ({ { 0.972, "snare", 0.35f, false }, { 1.002, "snare", 1.0f, false },
                                                 // 셋을 이어 친 것
                                                 { 1.985, "tom_high", 0.3f, false }, { 2.005, "tom_high", 0.5f, false }, { 2.025, "tom_high", 0.9f, false },
                                                 // 40ms보다 벌어진 것은 플램이 아니다: 센 쪽만 남기고 합친 것으로 센다
                                                 { 2.975, "kick", 0.4f, false }, { 3.020, "kick", 1.0f, false } }, tempo);
        CHECK (result.notes.size() == 3 && result.numMerged == 1);

        const auto* snare = findNote (result.notes, 1920, "snare");
        const auto* tom = findNote (result.notes, 3840, "tom_high");
        const auto* kick = findNote (result.notes, 5760, "kick");
        CHECK (snare != nullptr && snare->flags == ScoreNote::flam && isNear (snare->velocity, 1.0f));
        CHECK (tom != nullptr && tom->flags == ScoreNote::flam && isNear (tom->velocity, 0.9f));
        CHECK (kick != nullptr && kick->flags == 0 && isNear (kick->velocity, 1.0f));
    }

    // 다른 칸에 놓인 둘은 40ms 안이어도 따로 둔다 (200 BPM, 한 칸 75ms). 같은 칸이면 플램이다.
    {
        const hvd::TempoMap tempo (200.0, 0.0);
        const auto apart = hvd::quantizeHits ({ { 0.330, "snare", 0.4f, false }, { 0.365, "snare", 1.0f, false } }, tempo);
        CHECK (apart.notes.size() == 2 && apart.numUncertain == 1 && apart.numMerged == 0);

        if (apart.notes.size() == 2)
        {
            CHECK (apart.notes[0].tick == 960 && apart.notes[0].flags == (ScoreNote::uncertain | ScoreNote::ghost));
            CHECK (apart.notes[1].tick == 1200 && apart.notes[1].flags == 0);
        }

        const auto flam = hvd::quantizeHits ({ { 0.290, "snare", 0.4f, false }, { 0.320, "snare", 1.0f, false } }, tempo);
        CHECK (flam.notes.size() == 1 && flam.notes[0].tick == 960 && flam.notes[0].flags == ScoreNote::flam && flam.numMerged == 0);
    }

    // 키 하나로 치는 플램과 드래그: 누른 때 꾸밈음이 나고 본음은 이어서 나온다. 음표 하나에 표시를 달고 세기는 본음의 것.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto result = hvd::quantizeHits ({ { 1.0, "snare", 0.35f, false }, { 1.028, "snare", 1.0f, true },
                                                 { 2.0, "tom_high", 0.3f, false }, { 2.02475, "tom_high", 0.345f, true }, { 2.055, "tom_high", 1.0f, true } }, tempo);
        CHECK (result.notes.size() == 2);

        const auto* flam = findNote (result.notes, 1920, "snare");
        const auto* drag = findNote (result.notes, 3840, "tom_high");
        CHECK (flam != nullptr && flam->flags == ScoreNote::flam && isNear (flam->velocity, 1.0f) && flam->extras.empty());
        CHECK (drag != nullptr && drag->flags == ScoreNote::flam && isNear (drag->velocity, 1.0f) && drag->extras.empty());

        // 본음은 앞 타격의 50ms 안에 나야 한다: 45ms 뒤는 플램, 55ms 뒤는 뒤따르는 타격이다.
        const auto soon = hvd::quantizeHits ({ { 1.0, "snare", 0.4f, false }, { 1.045, "snare", 1.0f, true } }, tempo);
        const auto late = hvd::quantizeHits ({ { 1.0, "snare", 0.4f, false }, { 1.055, "snare", 1.0f, true } }, tempo);
        CHECK (soon.notes.size() == 1 && soon.notes[0].flags == ScoreNote::flam && soon.notes[0].extras.empty());
        CHECK (late.notes.size() == 1 && late.notes[0].flags == ScoreNote::ghost && late.notes[0].extras.size() == 1);
    }

    // 이어서 낸 타격은 칸에 놓지 않고 같은 패드의 바로 앞 음표에 붙인다.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        std::vector<hvd::PlayedHit> hits;

        // 더블: 85ms 뒤에 한 번 더
        hits.push_back ({ 1.0, "snare", 1.0f, false });
        hits.push_back ({ 1.085, "snare", 0.8f, true });

        // 버즈 롤: 손 스트로크마다 잘게 튄다. 둘째 스트로크(85ms 뒤)부터는 그것도 이어서 낸 것이다.
        const double buzzAfter[] = { 0.024, 0.044, 0.060, 0.085, 0.109, 0.129 };
        const float buzzVelocity[] = { 0.40f, 0.29f, 0.21f, 0.57f, 0.41f, 0.30f };
        hits.push_back ({ 2.0, "snare", 0.55f, false });

        for (std::size_t i = 0; i < std::size (buzzAfter); ++i)
            hits.push_back ({ 2.0 + buzzAfter[i], "snare", buzzVelocity[i], true });

        // 스웰: 60ms마다 점점 세게 1.5초 동안. 0.5초가 넘어도 줄줄이 이어진 것은 모두 붙는다.
        hits.push_back ({ 4.0, "crash1", 0.2f, false });

        for (int i = 1; i <= 25; ++i)
            hits.push_back ({ 4.0 + i * 0.060, "crash1", 0.2f + 0.03f * static_cast<float> (i), true });

        // 붙일 음표가 없는 것은 버린다: 사람이 친 적이 없는 패드, 0.5초 넘게 끊겼다가 나온 것과 거기에 이어진 것
        hits.push_back ({ 3.0, "tom_floor", 0.8f, true });
        hits.push_back ({ 6.5, "snare", 0.8f, true });
        hits.push_back ({ 6.56, "snare", 0.8f, true });

        // 0.45초 뒤는 이어지고(칸보다 넓게 떨어져 있어 따로 음표가 된다), 거기서 0.55초 뒤는 버린다
        hits.push_back ({ 8.0, "kick", 1.0f, false });
        hits.push_back ({ 8.45, "kick", 0.7f, true });
        hits.push_back ({ 9.0, "kick", 0.7f, true });

        const auto result = hvd::quantizeHits (hits, tempo);
        CHECK (result.notes.size() == 5 && result.numMerged == 0 && result.numUncertain == 0);

        // 8.45초는 8초의 음표에서 3.6칸 뒤다: 네 칸 뒤에 놓인다
        const auto* kick = findNote (result.notes, 15360, "kick");
        const auto* kickAfter = findNote (result.notes, 15360 + 4 * 240, "kick");
        CHECK (kick != nullptr && kick->extras.empty() && kickAfter != nullptr && isNear (kickAfter->velocity, 0.7f) && kickAfter->extras.empty());

        const auto* doubled = findNote (result.notes, 1920, "snare");
        CHECK (doubled != nullptr && doubled->flags == 0 && isNear (doubled->velocity, 1.0f) && doubled->extras.size() == 1);

        if (doubled != nullptr && doubled->extras.size() == 1)
            CHECK (isNear (doubled->extras[0].afterMs, 85.0f, 0.01f) && isNear (doubled->extras[0].velocity, 0.8f));

        const auto* buzz = findNote (result.notes, 3840, "snare");
        CHECK (buzz != nullptr && buzz->flags == 0 && isNear (buzz->velocity, 0.55f) && buzz->extras.size() == 6);

        if (buzz != nullptr && buzz->extras.size() == 6)
        {
            CHECK (isNear (buzz->extras[0].afterMs, 24.0f, 0.01f) && isNear (buzz->extras[5].afterMs, 129.0f, 0.01f));
            CHECK (isNear (buzz->extras[3].afterMs, 85.0f, 0.01f) && isNear (buzz->extras[3].velocity, 0.57f));
        }

        const auto* swell = findNote (result.notes, 7680, "crash1");
        CHECK (swell != nullptr && swell->flags == ScoreNote::ghost && isNear (swell->velocity, 0.2f) && swell->extras.size() == 25);

        if (swell != nullptr && swell->extras.size() == 25)
            CHECK (isNear (swell->extras[0].afterMs, 60.0f, 0.01f) && isNear (swell->extras[24].afterMs, 1500.0f, 0.01f));
    }

    // 50ms보다 촘촘하게 점점 세지며 길게 이어지는 것은 롤이다: 플램으로 보지 않는다.
    {
        std::vector<hvd::PlayedHit> hits;
        hits.push_back ({ 1.0, "ride", 0.2f, false });

        for (int i = 1; i <= 8; ++i)
            hits.push_back ({ 1.0 + i * 0.0375, "ride", 0.2f + 0.05f * static_cast<float> (i), true });

        const auto result = hvd::quantizeHits (hits, hvd::TempoMap (120.0, 0.0));
        CHECK (result.notes.size() == 1);

        if (result.notes.size() == 1)
            CHECK (result.notes[0].flags == ScoreNote::ghost && isNear (result.notes[0].velocity, 0.2f) && result.notes[0].extras.size() == 8);
    }

    // 같은 칸에서 합쳐져 사라진 타격에 이어진 것은 남은 음표에 붙는다. 남은 음표보다 먼저 난 것은 버린다.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto result = hvd::quantizeHits ({ { 0.990, "snare", 0.9f, false }, { 1.040, "snare", 0.6f, false }, { 1.125, "snare", 0.5f, true },
                                                 { 2.990, "kick", 0.6f, false }, { 3.020, "kick", 0.4f, true }, { 3.040, "kick", 0.9f, false } }, tempo);
        CHECK (result.notes.size() == 2 && result.numMerged == 2);

        const auto* snare = findNote (result.notes, 1920, "snare");
        const auto* kick = findNote (result.notes, 5760, "kick");
        CHECK (snare != nullptr && isNear (snare->velocity, 0.9f) && snare->extras.size() == 1);
        CHECK (kick != nullptr && isNear (kick->velocity, 0.9f) && kick->extras.empty() && kick->flags == 0);

        if (snare != nullptr && snare->extras.size() == 1)
            CHECK (isNear (snare->extras[0].afterMs, 135.0f, 0.01f) && isNear (snare->extras[0].velocity, 0.5f));

        // 세기가 같으면 먼저 친 것이 남는다
        const auto tie = hvd::quantizeHits ({ { 0.990, "snare", 0.9f, false }, { 1.010, "snare", 0.5f, true }, { 1.045, "snare", 0.9f, false } }, tempo);
        CHECK (tie.notes.size() == 1 && tie.numMerged == 1 && tie.notes[0].extras.size() == 1 && tie.notes[0].flags == 0);
    }

    // 셋잇단 필인이 든 박만 3칸으로 놓는다 (120 BPM, ±10ms). 곧은 박은 그대로다.
    {
        PlayedPattern pattern (120.0, 0.5, 10.0);

        for (int bar = 0; bar < 4; ++bar)
        {
            const auto start = static_cast<std::int64_t> (bar) * 3840;

            // 1 ~ 3박: 하이햇 8분음표, 킥과 스네어. 2박에는 스네어 고스트를 16분음표 엇박(e, a)에도 친다.
            for (int i = 0; i < 6; ++i)
                pattern.add (start + i * 480, "hihat_closed", 0.9f);

            pattern.add (start, "kick");
            pattern.add (start + 960, "snare");
            pattern.add (start + 1200, "snare", 0.4f);
            pattern.add (start + 1680, "snare", 0.4f);
            pattern.add (start + 1920, "kick");

            // 4박: 셋잇단 필인 (박, 1/3, 2/3)
            pattern.add (start + 2880, "snare");
            pattern.add (start + 3200, "tom_high");
            pattern.add (start + 3520, "tom_floor");
        }

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (result, pattern) && result.numMerged == 0);

        // 셋잇단을 받지 않으면 필인도 가까운 16분음표 자리로 간다
        hvd::QuantizeOptions options;
        options.allowTriplets = false;

        const auto straight = hvd::quantizeHits (pattern.hits, pattern.tempo, options);
        CHECK (straight.notes.size() == pattern.expected.size() && allOnGrid (straight.notes, 240));
        CHECK (findNote (straight.notes, 2880 + 240, "tom_high") != nullptr && findNote (straight.notes, 2880 + 720, "tom_floor") != nullptr);
    }

    // 셋잇단 판단의 기준
    {
        hvd::QuantizeOptions options;
        options.removeLean = false;

        // 박, 1/3 자리보다 early초 이르게, 2/3 자리보다 early초 늦게 (둘 다 16분음표 자리 쪽으로) 친 한 박이 3칸으로 놓이는지
        const auto goesTriplet = [&options] (double bpm, double early)
        {
            const auto beat = 60.0 / bpm;
            const auto result = hvd::quantizeHits ({ { 0.0, "snare", 1.0f, false }, { beat / 3.0 - early, "snare", 1.0f, false },
                                                     { beat * 2.0 / 3.0 + early, "snare", 1.0f, false } }, hvd::TempoMap (bpm, 0.0), options);
            return result.notes.size() == 3 && result.notes[1].tick == 320 && result.notes[2].tick == 640;
        };

        // 120 BPM (두 격자의 자리 사이 41.7ms): 셋잇단 쪽 벗어남이 16분음표 쪽의 60% 아래여야 한다. 15.6ms까지다.
        CHECK (goesTriplet (120.0, 0.0) && goesTriplet (120.0, 0.014) && ! goesTriplet (120.0, 0.017));

        // 190 BPM (26.3ms): 사이가 40ms보다 좁은 만큼 기준이 낮아진다 (39%). 7.4ms까지다 (60%였다면 9.8ms).
        CHECK (goesTriplet (190.0, 0.0) && goesTriplet (190.0, 0.006) && ! goesTriplet (190.0, 0.009));

        // 어느 격자로 놓아도 박 위인 타격은 견주는 데 넣지 않는다: 박을 15ms 늦게 쳐도 나머지 둘로만 정한다.
        const auto late = hvd::quantizeHits ({ { 0.015, "snare", 1.0f, false }, { 0.5 / 3.0 - 0.015, "snare", 1.0f, false }, { 1.0 / 3.0 + 0.015, "snare", 1.0f, false } },
                                             hvd::TempoMap (120.0, 0.0), options);
        CHECK (late.notes.size() == 3 && late.notes[0].tick == 0 && late.notes[1].tick == 320 && late.notes[2].tick == 640);

        // 셋잇단의 둘째 자리와 셋째 자리(박의 1/3, 2/3)에 모두 타격이 있어야 3칸으로 놓는다.
        // 한 자리뿐이면 둘이 함께 쳤어도 놓지 않는다 (셔플의 한 박, 킥과 크래시의 당김음).
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto one = hvd::quantizeHits ({ { 0.0, "ride", 1.0f, false }, { 1.0 / 3.0, "ride", 1.0f, false }, { 1.0 / 3.0, "kick", 1.0f, false } }, tempo, options);
        CHECK (one.notes.size() == 3 && findNote (one.notes, 720, "ride") != nullptr && findNote (one.notes, 720, "kick") != nullptr);

        const auto both = hvd::quantizeHits ({ { 1.0 / 6.0, "tom_high", 1.0f, false }, { 1.0 / 3.0, "tom_floor", 1.0f, false } }, tempo, options);
        CHECK (both.notes.size() == 2 && findNote (both.notes, 320, "tom_high") != nullptr && findNote (both.notes, 640, "tom_floor") != nullptr);

        // 32분음표 칸에서는 두 격자의 자리가 더 가깝다 (박의 1/24): 20ms보다 좁으면 가르지 않는다.
        options.division = 8;

        const auto secondTickAt = [&options] (double bpm)
        {
            const auto beat = 60.0 / bpm;
            const auto result = hvd::quantizeHits ({ { 0.0, "snare", 1.0f, false }, { beat / 3.0, "snare", 1.0f, false }, { beat * 2.0 / 3.0, "snare", 1.0f, false } },
                                                   hvd::TempoMap (bpm, 0.0), options);
            return result.notes.size() == 3 ? result.notes[1].tick : -1;
        };

        CHECK (secondTickAt (120.0) == 320);    // 20.8ms
        CHECK (secondTickAt (150.0) == 360);    // 16.7ms: 가까운 32분음표 자리로
    }

    // 빠른 곡의 곧은 16분음표는 ±15ms 흔들려도 셋잇단으로 가지 않는다.
    for (const auto bpm : { 190.0, 205.0 })
    {
        PlayedPattern pattern (bpm, 0.3, 15.0);

        for (int bar = 0; bar < 8; ++bar)
        {
            const auto start = static_cast<std::int64_t> (bar) * 3840;

            // 1박: 하이햇 16분음표 넷
            for (int i = 0; i < 4; ++i)
                pattern.add (start + i * 240, "hihat_closed", 0.9f);

            pattern.add (start, "kick");

            // 2 ~ 4박: 8분음표 엇박 없이 16분음표 엇박(e, a)만 치는 박. 셋잇단 자리와 가장 헷갈린다.
            pattern.add (start + 960, "snare");
            pattern.add (start + 1200, "kick");
            pattern.add (start + 1680, "kick");

            pattern.add (start + 1920, "kick");
            pattern.add (start + 2160, "snare", 0.4f);
            pattern.add (start + 2640, "snare", 0.4f);

            pattern.add (start + 3120, "tom_high");
            pattern.add (start + 3120, "kick");
            pattern.add (start + 3600, "tom_floor");
            pattern.add (start + 3600, "kick");
        }

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo);
        CHECK (allInPlace (result, pattern));
    }

    // 8분음표(2)로 놓으면 16분음표 자리에 친 것도 가까운 8분음표 칸으로 간다.
    {
        PlayedPattern pattern (120.0, 0.0, 15.0);

        for (int i = 0; i < 16; ++i)
            pattern.add (i * 480, i % 4 == 2 ? "snare" : "hihat_closed");

        pattern.hits.push_back ({ pattern.tempo.secondsAt (0.25) - 0.020, "tom_high", 1.0f, false });    // 16분음표 엇박보다 조금 이르게

        hvd::QuantizeOptions options;
        options.division = 2;

        const auto result = hvd::quantizeHits (pattern.hits, pattern.tempo, options);
        CHECK (result.notes.size() == pattern.expected.size() + 1 && allOnGrid (result.notes, 480));
        CHECK (has (findNote (result.notes, 0, "tom_high"), ScoreNote::uncertain) && result.numUncertain == 1);
    }

    // 32분음표(8): 100 BPM에서 한 칸 75ms. 16분음표로 놓으면 사이의 것이 옆 칸과 합쳐진다
    // (촘촘하게 이어 친 박을 8칸으로 놓는 규칙을 껐을 때. 켜면 8칸으로 놓는다: testQuantizeBeatCells).
    {
        PlayedPattern pattern (100.0, 0.0, 8.0);

        for (int i = 0; i < 16; ++i)
            pattern.add (i * 120, "snare", i % 2 == 0 ? 1.0f : 0.6f);

        pattern.add (1920, "kick");

        hvd::QuantizeOptions options;
        options.division = 8;
        CHECK (allInPlace (hvd::quantizeHits (pattern.hits, pattern.tempo, options), pattern));

        options.division = 4;
        CHECK (allInPlace (hvd::quantizeHits (pattern.hits, pattern.tempo, options), pattern));

        options.allowFinerCells = false;
        const auto coarse = hvd::quantizeHits (pattern.hits, pattern.tempo, options);
        CHECK (allOnGrid (coarse.notes, 240) && coarse.numMerged >= 7);
        CHECK (coarse.notes.size() + static_cast<std::size_t> (coarse.numMerged) == pattern.hits.size());
    }

    // 셋잇단 느낌의 곡은 3칸으로 놓을 수 있다 (셔플: 박과 박의 2/3 자리)
    {
        PlayedPattern pattern (100.0, 0.0, 10.0);

        for (int beat = 0; beat < 8; ++beat)
        {
            pattern.add (beat * 960, "ride");
            pattern.add (beat * 960 + 640, "ride");
        }

        hvd::QuantizeOptions options;
        options.division = 3;
        CHECK (allInPlace (hvd::quantizeHits (pattern.hits, pattern.tempo, options), pattern));
    }

    // 첫 박 앞에서 친 것은 음수 틱이다. 세기가 ghostBelow(0.5) 아래면 고스트 표시를 단다.
    {
        const hvd::TempoMap tempo (120.0, 2.0);
        const std::vector<hvd::PlayedHit> hits { { 1.5, "kick", 1.0f, false }, { 1.76, "hihat_closed", 0.4f, false }, { 2.0, "snare", 0.5f, false } };

        const auto result = hvd::quantizeHits (hits, tempo);
        CHECK (result.notes.size() == 3);

        if (result.notes.size() == 3)
        {
            CHECK (result.notes[0].tick == -960 && result.notes[0].pad == "kick" && result.notes[0].flags == 0);
            CHECK (result.notes[1].tick == -480 && result.notes[1].flags == ScoreNote::ghost && isNear (result.notes[1].velocity, 0.4f));
            CHECK (result.notes[2].tick == 0 && result.notes[2].pad == "snare" && result.notes[2].flags == 0);
        }

        hvd::QuantizeOptions options;
        options.ghostBelow = 0.3f;

        const auto louder = hvd::quantizeHits (hits, tempo, options);
        CHECK (louder.notes.size() == 3 && louder.notes[1].flags == 0);
    }

    // 템포가 바뀌는 격자: 4초(박 8)부터 60 BPM
    {
        hvd::TempoMap tempo;
        tempo.setAnchors ({ { 0.0, 0.0, 120.0 }, { 4.0, 8.0, 60.0 } });

        const auto result = hvd::quantizeHits ({ { 3.5, "kick", 1.0f, false }, { 4.26, "snare", 1.0f, false }, { 5.0, "kick", 1.0f, false } }, tempo);
        CHECK (result.notes.size() == 3);

        if (result.notes.size() == 3)
            CHECK (result.notes[0].tick == 7 * 960 && result.notes[1].tick == 8 * 960 + 240 && result.notes[2].tick == 9 * 960);
    }

    // 격자가 없으면 빈 결과
    {
        const auto result = hvd::quantizeHits ({ { 1.0, "snare", 1.0f, false } }, hvd::TempoMap());
        CHECK (result.notes.empty() && result.leanMs == 0.0 && result.numUncertain == 0 && result.numMerged == 0);
        CHECK (hvd::quantizeHits ({}, hvd::TempoMap (120.0, 0.0)).notes.empty());
    }

    // 아무렇게나 친 것에서도 지켜지는 것: 음표는 틱·패드 순으로 하나씩, 틱은 칸 위, 뒤따르는 타격은 음표 뒤로 시각 순.
    {
        const char* pads[] = { "kick", "snare", "hihat_closed", "tom_high", "crash1", "cowbell" };
        std::uint32_t state = 0x13579bdfu;
        const auto random = [&state] { state = state * 1664525u + 1013904223u; return static_cast<double> (state >> 8) / 16777216.0; };

        for (const auto division : { 2, 3, 4, 6, 8 })
        {
            std::vector<hvd::PlayedHit> hits;
            auto numPlayed = 0, numGenerated = 0;

            for (int i = 0; i < 600; ++i)
            {
                const auto generated = random() < 0.3;
                hits.push_back ({ -2.0 + random() * 30.0, pads[static_cast<std::size_t> (random() * 6.0)], static_cast<float> (0.05 + random() * 0.95), generated });
                (generated ? numGenerated : numPlayed) += 1;
            }

            hvd::QuantizeOptions options;
            options.division = division;
            options.allowTriplets = division != 2;

            const auto result = hvd::quantizeHits (hits, hvd::TempoMap (90.0 + division * 13.0, 0.4), options);
            const auto& notes = result.notes;
            auto ordered = true, onGrid = true, flagged = true, followed = true;
            auto numUncertain = 0, numExtras = 0;

            for (std::size_t i = 0; i < notes.size(); ++i)
            {
                const auto& note = notes[i];

                if (i > 0)
                    ordered = ordered && (notes[i - 1].tick < note.tick || (notes[i - 1].tick == note.tick && notes[i - 1].pad < note.pad));

                // 박마다 칸 수가 다를 수 있다. 어느 칸이든 120틱이나 160틱의 배수다 (16분음표 240, 셋잇단 320).
                onGrid = onGrid && (note.tick % 120 == 0 || note.tick % 160 == 0);
                flagged = flagged && ((note.flags & ScoreNote::ghost) != 0) == (note.velocity < 0.5f) && (note.flags & ScoreNote::accent) == 0;
                numUncertain += (note.flags & ScoreNote::uncertain) != 0 ? 1 : 0;
                numExtras += static_cast<int> (note.extras.size());

                for (std::size_t k = 0; k < note.extras.size(); ++k)
                    followed = followed && note.extras[k].afterMs > 0.0f && (k == 0 || note.extras[k - 1].afterMs <= note.extras[k].afterMs);
            }

            CHECK (! notes.empty() && ordered && onGrid && flagged && followed);
            CHECK (numUncertain == result.numUncertain && numExtras <= numGenerated);

            // 타격 하나는 음표가 되거나, 합쳐지거나, 앞 음표에 붙거나, 버려진다 (이어서 낸 타격도 띄엄띄엄 났으면 음표가 된다).
            CHECK (result.numMerged >= 0 && static_cast<int> (notes.size()) + result.numMerged + numExtras <= numPlayed + numGenerated);
        }
    }

    // 이어서 낸 타격 가운데 리듬으로 친 것: 앞 타격에서 칸 길이의 80% 넘게 떨어진 것은 따로 음표로 적는다.
    {
        // 빠른 곡의 더블: 170 BPM의 16분음표는 88ms, 더블의 간격은 85ms다. 첫 타를 25ms 늦게 쳐도 둘째 타는 바로 다음 칸이다
        // (제 시각으로 놓으면 22ms 늦은 것이라 드문 칸을 가려 볼 때 그다음 8분음표 자리로 갈 수 있다).
        const hvd::TempoMap fast (170.0, 0.0);
        const auto cell = 60.0 / 170.0 / 4.0;
        const auto doubled = hvd::quantizeHits ({ { 8.0 * cell + 0.025, "snare", 1.0f, false }, { 8.0 * cell + 0.110, "snare", 0.8f, true } }, fast);
        CHECK (doubled.notes.size() == 2 && doubled.notes[0].tick == 1920 && doubled.notes[1].tick == 2160
                   && doubled.notes[0].extras.empty() && isNear (doubled.notes[1].velocity, 0.8f) && doubled.notes[1].flags == 0);

        // 느린 곡의 더블은 칸보다 촘촘하다: 음표 하나에 붙는다 (120 BPM의 16분음표는 125ms)
        const auto slow = hvd::quantizeHits ({ { 1.0, "snare", 1.0f, false }, { 1.085, "snare", 0.8f, true } }, hvd::TempoMap (120.0, 0.0));
        CHECK (slow.notes.size() == 1 && slow.notes[0].extras.size() == 1);

        // 누르고 있어 이어진 1/16 반복: 첫 타만 사람이 쳤다. 여덟 칸에 하나씩 놓이고, 여린 타는 고스트 표시가 붙는다.
        // 끝에 촘촘하게 이어진 둘(30ms 간격)은 마지막 음표에 붙는다.
        std::vector<hvd::PlayedHit> run;
        run.push_back ({ 2.010, "hihat_closed", 0.9f, false });

        for (int i = 1; i < 8; ++i)
            run.push_back ({ 2.010 + i * 0.125, "hihat_closed", i % 2 == 0 ? 0.9f : 0.45f, true });

        run.push_back ({ 2.010 + 7 * 0.125 + 0.030, "hihat_closed", 0.3f, true });
        run.push_back ({ 2.010 + 7 * 0.125 + 0.060, "hihat_closed", 0.3f, true });

        const auto repeated = hvd::quantizeHits (run, hvd::TempoMap (120.0, 0.0));
        auto inARow = repeated.notes.size() == 8;

        for (std::size_t i = 0; i < repeated.notes.size() && inARow; ++i)
            inARow = repeated.notes[i].tick == 3840 + static_cast<std::int64_t> (i) * 240
                  && repeated.notes[i].extras.size() == (i == 7 ? 2u : 0u)
                  && ((repeated.notes[i].flags & ScoreNote::ghost) != 0) == (i % 2 == 1);

        CHECK (inARow && repeated.numMerged == 0 && repeated.numUncertain == 0);

        if (repeated.notes.size() == 8 && repeated.notes[7].extras.size() == 2)
            CHECK (isNear (repeated.notes[7].extras[0].afterMs, 30.0f, 0.01f) && isNear (repeated.notes[7].extras[1].afterMs, 60.0f, 0.01f));

        // 떼어 낸 음표가 놓인 칸을 사람이 또 쳤으면 센 쪽 하나만 남는다
        const auto again = hvd::quantizeHits ({ { 1.0, "snare", 0.8f, false }, { 1.125, "snare", 0.6f, true }, { 1.130, "snare", 1.0f, false } },
                                              hvd::TempoMap (120.0, 0.0));
        CHECK (again.notes.size() == 2 && again.notes[1].tick == 2160 && isNear (again.notes[1].velocity, 1.0f) && again.numMerged == 1);

        // 셋잇단 박에서는 셋잇단 칸으로 잰다: 박의 1/3마다 이어진 것
        const hvd::TempoMap tempo (120.0, 0.0);
        const auto third = 0.5 / 3.0;
        const auto triplets = hvd::quantizeHits ({ { 1.0, "tom_high", 0.9f, false }, { 1.0 + third, "tom_mid", 0.9f, false }, { 1.0 + 2.0 * third, "tom_floor", 0.9f, false },
                                                   { 1.0 + 2.0 * third + third, "tom_floor", 0.8f, true } }, tempo);
        CHECK (triplets.notes.size() == 4 && triplets.notes[1].tick == 1920 + 320 && triplets.notes[2].tick == 1920 + 640
                   && triplets.notes[3].tick == 1920 + 960 && triplets.notes[3].pad == "tom_floor");
    }

    // 같은 패드를 띄워 이어 친 둘이 같은 칸에 놓이면 뒤의 것을 다음 칸으로 옮긴다 (120 BPM, 한 칸 125ms).
    {
        const hvd::TempoMap tempo (120.0, 0.0);

        // 75ms 띄워 친 둘(칸의 60%)이 둘 다 여덟째 칸에 가깝다: 뒤의 것은 아홉째 칸으로 가고 애매한 음표가 된다.
        const auto apart = hvd::quantizeHits ({ { 0.975, "snare", 1.0f, false }, { 1.050, "snare", 0.8f, false } }, tempo);
        CHECK (apart.notes.size() == 2 && apart.notes[0].tick == 1920 && apart.notes[0].flags == 0
                   && apart.notes[1].tick == 2160 && apart.notes[1].flags == ScoreNote::uncertain && apart.numMerged == 0 && apart.numUncertain == 1);

        // 50ms 띄워 친 둘(칸의 40%)은 겹쳐 친 것이다: 센 쪽 하나만 남는다.
        const auto close = hvd::quantizeHits ({ { 0.990, "snare", 1.0f, false }, { 1.040, "snare", 0.8f, false } }, tempo);
        CHECK (close.notes.size() == 1 && close.numMerged == 1);

        // 다음 칸에 그 패드를 이미 쳤으면 옮기지 않는다.
        const auto taken = hvd::quantizeHits ({ { 0.975, "snare", 1.0f, false }, { 1.050, "snare", 0.8f, false }, { 1.125, "snare", 0.9f, false } }, tempo);
        CHECK (taken.notes.size() == 2 && taken.notes[0].tick == 1920 && taken.notes[1].tick == 2160 && isNear (taken.notes[1].velocity, 0.9f)
                   && taken.numMerged == 1);

        // 다른 패드는 상관없다.
        const auto others = hvd::quantizeHits ({ { 0.975, "snare", 1.0f, false }, { 1.050, "kick", 0.8f, false } }, tempo);
        CHECK (others.notes.size() == 2 && others.notes[0].tick == 1920 && others.notes[1].tick == 1920);
    }

    // 드문 칸 가려 보기
    {
        // 정규분포에 가까운 흔들림 (고른 난수 넷의 합). sigma초.
        std::uint32_t state = 0x2468ace1u;
        const auto random = [&state] { state = state * 1664525u + 1013904223u; return static_cast<double> (state >> 8) / 16777216.0; };
        const auto jitter = [&random] (double sigma) { return (random() + random() + random() + random() - 2.0) * sigma / std::sqrt (4.0 / 12.0); };

        // 빠른 곡(190 BPM, 16분음표 한 칸 79ms)에서 8분음표만 친 것: 흔들림 22ms. 여덟 마디에 한 번 16분음표 자리의 킥 (제자리에).
        const hvd::TempoMap fast (190.0, 0.0);
        const auto cell = 60.0 / 190.0 / 4.0;
        std::vector<hvd::PlayedHit> hits;
        auto numRare = 0;

        for (int bar = 0; bar < 48; ++bar)
        {
            for (int i = 0; i < 8; ++i)
            {
                const auto at = (bar * 16 + i * 2) * cell + jitter (0.022);
                hits.push_back ({ at, "hihat_closed", 0.9f, false });

                if (i % 4 == 0)
                    hits.push_back ({ at + 0.002, "kick", 1.0f, false });
                else if (i % 4 == 2)
                    hits.push_back ({ at - 0.002, "snare", 1.0f, false });
            }

            if (bar % 8 == 3)
            {
                hits.push_back ({ (bar * 16 + 7) * cell + jitter (0.004), "kick", 1.0f, false });
                ++numRare;
            }
        }

        const auto onRareCells = [] (const std::vector<ScoreNote>& notes)
        {
            auto count = 0;

            for (const auto& note : notes)
                count += note.tick % 480 != 0 ? 1 : 0;

            return count;
        };

        hvd::QuantizeOptions nearest;
        nearest.weighRareCells = false;
        nearest.allowTriplets = false;
        auto weighed = nearest;
        weighed.weighRareCells = true;

        const auto plain = hvd::quantizeHits (hits, fast, nearest);
        const auto result = hvd::quantizeHits (hits, fast, weighed);
        std::printf ("  rare cells at 190 BPM: %d of %d notes on sixteenth cells by the nearest cell, %d when weighed (played %d); share %.3f, spread %.2f cells, width %.2f\n",
                     onRareCells (plain.notes), static_cast<int> (plain.notes.size()), onRareCells (result.notes), numRare,
                     result.rareCellShare, result.spreadCells, result.rareCellWidth);

        // 가장 가까운 칸에 놓으면 8분음표로 친 것이 여럿 옆 칸으로 간다. 가려 보면 거의 가지 않고, 제자리에 친 16분음표 킥은 남는다.
        CHECK (onRareCells (plain.notes) > 20 + numRare && onRareCells (result.notes) <= numRare + 6);
        CHECK (result.rareCellShare < 0.1 && result.rareCellWidth < 0.4 && result.rareCellWidth >= 0.2 && result.spreadCells > 0.2 && result.spreadCells < 0.4);
        CHECK (plain.rareCellWidth == 0.5 && plain.spreadCells == 0.0);

        auto keptRare = 0;

        for (int bar = 3; bar < 48; bar += 8)
            keptRare += findNote (result.notes, (bar * 16 + 7) * 240, "kick") != nullptr ? 1 : 0;

        CHECK (keptRare == numRare);
        CHECK (result.numUncertain < plain.numUncertain);

        // 16분음표를 자주 치는 곡(120 BPM, 흔들림 15ms)은 가려 보아도 그대로다: 가장 가까운 칸에 놓은 것과 같다.
        const hvd::TempoMap moderate (120.0, 0.0);
        std::vector<hvd::PlayedHit> sixteenths;

        for (int i = 0; i < 16 * 16; ++i)
            if (i % 2 == 0 || i % 16 >= 8)
                sixteenths.push_back ({ i * 0.125 + jitter (0.015), i % 4 == 0 ? "kick" : "hihat_closed", 0.9f, false });

        const auto same = hvd::quantizeHits (sixteenths, moderate, weighed);
        const auto asPlain = hvd::quantizeHits (sixteenths, moderate, nearest);
        auto equal = same.notes.size() == asPlain.notes.size();

        for (std::size_t i = 0; i < same.notes.size() && equal; ++i)
            equal = same.notes[i].tick == asPlain.notes[i].tick && same.notes[i].pad == asPlain.notes[i].pad;

        CHECK (equal && same.notes.size() == sixteenths.size() && same.rareCellWidth > 0.45 && same.rareCellShare > 0.25);

        // 곧은 박에 친 것이 48타보다 적으면 가려 보지 않는다
        std::vector<hvd::PlayedHit> few (hits.begin(), hits.begin() + 40);
        const auto notWeighed = hvd::quantizeHits (few, fast, weighed);
        CHECK (notWeighed.rareCellWidth == 0.5 && notWeighed.spreadCells == 0.0);
    }
}

namespace
{

/** 흔들림이 정규분포에 가까운 연주 (고른 난수 넷의 합)와 그것이 놓여야 할 칸. 난수의 씨앗은 고정이다. */
struct JitteredPlaying
{
    JitteredPlaying (double bpm, double firstBeat, double sigmaSeconds, std::uint32_t seed)
        : tempo (bpm, firstBeat), sigma (sigmaSeconds), state (seed)
    {
    }

    double random()
    {
        state = state * 1664525u + 1013904223u;
        return static_cast<double> (state >> 8) / 16777216.0;
    }

    /** tick 자리에 pad를 친다. 표준편차 sigma초로 흔든다. */
    void add (std::int64_t tick, const char* pad, float velocity = 1.0f)
    {
        const auto wobble = (random() + random() + random() + random() - 2.0) * sigma / std::sqrt (4.0 / 12.0);

        hits.push_back ({ tempo.secondsAt (static_cast<double> (tick) / hvd::ticksPerBeat) + wobble, pad, velocity, false });
        expected.push_back (makeNote (tick, pad));
    }

    /** 8비트 한 마디의 앞 beats박: 8분음표 하이햇, 1·3박의 킥, 2·4박의 스네어. */
    void addGroove (int bar, int beats = 4)
    {
        const auto start = static_cast<std::int64_t> (bar) * 3840;

        for (int beat = 0; beat < beats; ++beat)
        {
            add (start + beat * 960, "hihat_closed", 0.9f);
            add (start + beat * 960 + 480, "hihat_closed", 0.9f);
            add (start + beat * 960, beat % 2 == 0 ? "kick" : "snare");
        }
    }

    /** 놓여야 할 칸 가운데 음표가 놓인 수. */
    int numInPlace (const hvd::QuantizeResult& result, std::size_t from = 0, std::size_t to = static_cast<std::size_t> (-1)) const
    {
        auto count = 0;

        for (auto i = from; i < std::min (to, expected.size()); ++i)
            count += findNote (result.notes, expected[i].tick, expected[i].pad) != nullptr ? 1 : 0;

        return count;
    }

    hvd::TempoMap tempo;
    double sigma;
    std::uint32_t state;
    std::vector<hvd::PlayedHit> hits;
    std::vector<hvd::ScoreNote> expected;    // 틱과 패드만 쓴다
};

} // namespace

/** 정박 보정: 박마다 다른 칸 수로 놓기 (셋잇단 느낌 곡의 곧은 박, 촘촘한 줄, 이어진 셋잇단 줄). */
void testQuantizeBeatCells()
{
    // 그 박을 조판이 몇 칸으로 그리는지
    const auto drawnCells = [] (const hvd::QuantizeResult& result, const hvd::TempoMap& tempo, int bar, int beat)
    {
        hvd::Score score;
        score.tempo = tempo;
        score.notes = result.notes;

        const auto bars = hvd::layoutBars (score, bar, 1);
        return bars[0].beats[static_cast<std::size_t> (beat)].division;
    };

    // 1. 셋잇단 느낌의 곡(division 3) 속의 16분음표 필인 (100 BPM, 흔들림 10ms): 셔플 박은 3칸 그대로, 필인의 박만 4칸으로 놓는다.
    {
        JitteredPlaying played (100.0, 0.5, 0.010, 8642u);
        auto numFills = 0;

        for (int bar = 0; bar < 12; ++bar)
        {
            const auto start = static_cast<std::int64_t> (bar) * 3840;

            for (int beat = 0; beat < 4; ++beat)
            {
                // 넷째 마디마다 3·4박이 스네어와 탐의 16분음표 필인이다.
                if (bar % 4 == 3 && beat >= 2)
                {
                    for (int i = 0; i < 4; ++i)
                        played.add (start + beat * 960 + i * 240, beat == 2 ? "snare" : i < 2 ? "tom_high" : "tom_floor");

                    ++numFills;
                    continue;
                }

                played.add (start + beat * 960, "ride", 0.9f);
                played.add (start + beat * 960 + 640, "ride", 0.9f);
                played.add (start + beat * 960, beat % 2 == 0 ? "kick" : "snare");

                if (beat == 1)
                    played.add (start + beat * 960 + 320, "snare", 0.4f);
            }
        }

        hvd::QuantizeOptions shuffle;
        shuffle.division = 3;

        auto noStraight = shuffle;
        noStraight.allowStraight = false;

        const auto result = hvd::quantizeHits (played.hits, played.tempo, shuffle);
        const auto old = hvd::quantizeHits (played.hits, played.tempo, noStraight);

        std::printf ("  sixteenth fills in a shuffle at 100 BPM: %d of %d notes in place, %d of %d fill beats in four cells (without the rule: %d in place)\n",
                     played.numInPlace (result), static_cast<int> (played.expected.size()), result.numStraightBeats, numFills, played.numInPlace (old));
        CHECK (result.notes.size() == played.expected.size() && played.numInPlace (result) == static_cast<int> (played.expected.size()));
        CHECK (result.numStraightBeats == numFills && result.numTripletBeats == 0);
        CHECK (drawnCells (result, played.tempo, 3, 2) == 4 && drawnCells (result, played.tempo, 3, 1) == 3);
        CHECK (old.numStraightBeats == 0 && allOnGrid (old.notes, 320) && played.numInPlace (old) < static_cast<int> (played.expected.size()));
    }

    // 곧은 박으로 보는 기준 (지금의 셋잇단 판단을 뒤집은 것): 16분음표의 둘째·넷째 자리에 모두 쳐야 하고,
    // 셋잇단 느낌 곡의 촘촘한 필인인 여섯잇단 자리(박의 1/6, 5/6)에 친 것은 곧은 박이 아니다.
    {
        hvd::QuantizeOptions shuffle;
        shuffle.division = 3;
        shuffle.removeLean = false;

        const hvd::TempoMap tempo (100.0, 0.0);
        const auto beat = 0.6;
        const auto playedAt = [&] (std::initializer_list<double> fractions)
        {
            std::vector<hvd::PlayedHit> hits;

            for (const auto fraction : fractions)
                hits.push_back ({ fraction * beat, "snare", 1.0f, false });

            return hvd::quantizeHits (hits, tempo, shuffle);
        };

        const auto ticksOf = [] (const hvd::QuantizeResult& result)
        {
            std::vector<std::int64_t> ticks;

            for (const auto& note : result.notes)
                ticks.push_back (note.tick);

            return ticks;
        };

        using Ticks = std::vector<std::int64_t>;
        CHECK (ticksOf (playedAt ({ 0.0, 0.25, 0.5, 0.75 })) == Ticks ({ 0, 240, 480, 720 }));
        CHECK (ticksOf (playedAt ({ 0.0, 0.26, 0.74 })) == Ticks ({ 0, 240, 720 }));      // 둘째·넷째 자리
        CHECK (ticksOf (playedAt ({ 0.0, 0.25, 0.5 })) == Ticks ({ 0, 320, 640 }));       // 넷째 자리가 없다: 3칸 그대로
        CHECK (ticksOf (playedAt ({ 0.0, 2.0 / 3.0 })) == Ticks ({ 0, 640 }));            // 셔플의 한 박
        CHECK (ticksOf (playedAt ({ 0.0, 0.29, 0.71 })) == Ticks ({ 0, 320, 640 }));      // 셋잇단 자리 쪽으로 치우친 것
        CHECK (playedAt ({ 0.0, 0.17, 0.5, 0.83 }).numStraightBeats == 0);                // 여섯잇단 자리
        CHECK (playedAt ({ 0.0, 0.25, 0.5, 0.75 }).numStraightBeats == 1);

        // 받지 않으면 3칸 그대로다
        shuffle.allowStraight = false;
        CHECK (playedAt ({ 0.0, 0.25, 0.5, 0.75 }).numStraightBeats == 0 && allOnGrid (playedAt ({ 0.0, 0.25, 0.5, 0.75 }).notes, 320));
    }

    // 새 규칙을 모두 끈 것: 박의 칸 수는 전처럼 곧은 곡의 셋잇단 박만 박마다 가린다.
    hvd::QuantizeOptions before;
    before.allowTripletRuns = false;
    before.allowStraight = false;
    before.allowFinerCells = false;

    const auto sameNotes = [] (const hvd::QuantizeResult& a, const hvd::QuantizeResult& b)
    {
        auto same = a.notes.size() == b.notes.size() && a.numMerged == b.numMerged && a.numUncertain == b.numUncertain;

        for (std::size_t i = 0; i < a.notes.size() && same; ++i)
            same = a.notes[i].tick == b.notes[i].tick && a.notes[i].pad == b.notes[i].pad && a.notes[i].flags == b.notes[i].flags
                && a.notes[i].extras.size() == b.notes[i].extras.size();

        return same;
    };

    // 새 규칙이 칸 수를 바꾼 박
    const auto numChanged = [] (const hvd::QuantizeResult& result)
    {
        return result.numRunBeats + result.numStraightBeats + result.numThirtySecondBeats + result.numSextupletBeats;
    };

    // 평범한 한 마디: 하이햇은 짝수 마디에 8분음표, 홀수 마디에 16분음표. 킥과 스네어, 스네어 고스트, 16분음표 엇박의 킥,
    // 넷째 마디마다 스네어와 탐의 16분음표 필인 (여덟).
    const auto addPlainBar = [] (JitteredPlaying& played, int bar)
    {
        const auto start = static_cast<std::int64_t> (bar) * 3840;

        for (int i = 0; i < 16; ++i)
            if (bar % 2 == 1 || i % 2 == 0)
                played.add (start + i * 240, "hihat_closed", 0.9f);

        played.add (start, "kick");
        played.add (start + 960, "snare");
        played.add (start + 1200, "snare", 0.4f);
        played.add (start + 1680, "kick");
        played.add (start + 1920, "kick");
        played.add (start + 2880, "snare");

        if (bar % 4 == 2)
        {
            played.add (start + 3120, "kick");
            played.add (start + 3600, "kick");
        }

        if (bar % 4 == 3)
            for (int i = 0; i < 8; ++i)
                played.add (start + 2160 + i * 240, i < 3 ? "snare" : i < 5 ? "tom_high" : "tom_floor");
    };

    // 2. 평범한 8분·16분음표 연주는 그대로다: 새 규칙이 걸리는 박이 없고, 새 규칙을 끈 것과 음표가 같다
    //    (흔들림 표준편차 10ms와 15ms. 느린 곡은 25ms까지). 20ms, 25ms로 흔들면 빠른 곡에서 드물게 걸린다 (수를 적는다).
    {
        auto wrongAt20 = 0, wrongAt25 = 0, beatsEach = 0;

        for (const auto bpm : { 90.0, 110.0, 130.0, 150.0, 170.0, 190.0 })
        {
            for (const auto sigma : { 0.010, 0.015, 0.020, 0.025 })
            {
                JitteredPlaying played (bpm, 0.5, sigma, 7919u);

                for (int bar = 0; bar < 32; ++bar)
                    addPlainBar (played, bar);

                const auto result = hvd::quantizeHits (played.hits, played.tempo);

                if (sigma < 0.018 || bpm < 100.0)
                {
                    CHECK (numChanged (result) == 0);
                    CHECK (sameNotes (result, hvd::quantizeHits (played.hits, played.tempo, before)));
                }

                (sigma > 0.022 ? wrongAt25 : sigma > 0.018 ? wrongAt20 : beatsEach) += numChanged (result);
            }

            beatsEach = 32 * 4;
        }

        std::printf ("  plain eighths and sixteenths at 90 to 190 BPM: beats the new rules changed, of %d: %d when shaken by 20 ms, %d by 25 ms\n",
                     6 * beatsEach, wrongAt20, wrongAt25);
    }

    // 3. 느린 곡의 32분음표 필인 (90 BPM: 32분음표 한 칸 83ms, 흔들림 10ms). 마디마다 넷째 박의 끝에 스네어 넷(반 박)이나 여덟(한 박).
    //    그 박만 8칸으로 놓고 음표가 모두 제 칸에 놓인다. 새 규칙이 없으면 16분음표 칸에서 겹쳐 합쳐진다.
    {
        JitteredPlaying played (90.0, 0.5, 0.010, 4242u);

        for (int bar = 0; bar < 8; ++bar)
        {
            const auto start = static_cast<std::int64_t> (bar) * 3840;
            const auto numNotes = bar % 2 == 0 ? 4 : 8;

            played.addGroove (bar, 3);
            played.add (start + 2880, "hihat_closed", 0.9f);
            played.add (start + 2880, "kick");

            for (int i = 0; i < numNotes; ++i)
                played.add (start + 3840 - (numNotes - i) * 120, "snare", i % 2 == 0 ? 0.9f : 1.0f);
        }

        played.addGroove (8);

        const auto result = hvd::quantizeHits (played.hits, played.tempo);
        const auto old = hvd::quantizeHits (played.hits, played.tempo, before);

        std::printf ("  thirty-second fills at 90 BPM: %d of %d notes in place, %d beats in eight cells, merged %d (without the rule: %d in place, merged %d)\n",
                     played.numInPlace (result), static_cast<int> (played.expected.size()), result.numThirtySecondBeats, result.numMerged,
                     played.numInPlace (old), old.numMerged);
        CHECK (result.notes.size() == played.expected.size() && played.numInPlace (result) == static_cast<int> (played.expected.size()));
        CHECK (result.numThirtySecondBeats == 8 && result.numSextupletBeats == 0 && result.numTripletBeats == 0 && result.numMerged == 0);
        CHECK (drawnCells (result, played.tempo, 0, 3) == 8 && drawnCells (result, played.tempo, 1, 3) == 8 && drawnCells (result, played.tempo, 1, 2) == 4);
        CHECK (allOnGrid (old.notes, 240) && old.numMerged >= 8 && old.notes.size() < played.expected.size());
    }

    // 4. 여섯잇단 필인 (100 BPM: 여섯잇단 한 칸 100ms, 흔들림 10ms). 짝수 마디는 넷째 박의 앞 절반이 8분음표(킥과 하이햇)이고
    //    뒤 절반이 여섯잇단 셋, 홀수 마디는 한 박을 스네어와 탐 여섯으로 채운다. 둘 다 6칸의 박이다.
    {
        JitteredPlaying played (100.0, 0.5, 0.010, 1357u);

        for (int bar = 0; bar < 8; ++bar)
        {
            const auto beat = static_cast<std::int64_t> (bar) * 3840 + 2880;
            played.addGroove (bar, 3);

            if (bar % 2 == 0)
            {
                played.add (beat, "hihat_closed", 0.9f);
                played.add (beat, "kick");
                played.add (beat + 480, "snare");
                played.add (beat + 640, "tom_high");
                played.add (beat + 800, "tom_floor");
            }
            else
            {
                for (int i = 0; i < 6; ++i)
                    played.add (beat + i * 160, i < 2 ? "snare" : i < 4 ? "tom_high" : "tom_floor", i % 2 == 0 ? 0.9f : 1.0f);
            }
        }

        played.addGroove (8);

        const auto result = hvd::quantizeHits (played.hits, played.tempo);
        const auto old = hvd::quantizeHits (played.hits, played.tempo, before);

        std::printf ("  sextuplet fills at 100 BPM: %d of %d notes in place, %d beats in six cells (without the rule: %d in place)\n",
                     played.numInPlace (result), static_cast<int> (played.expected.size()), result.numSextupletBeats, played.numInPlace (old));
        CHECK (result.notes.size() == played.expected.size() && played.numInPlace (result) == static_cast<int> (played.expected.size()));
        CHECK (result.numSextupletBeats == 8 && result.numThirtySecondBeats == 0 && result.numTripletBeats == 0);
        CHECK (drawnCells (result, played.tempo, 0, 3) == 6 && drawnCells (result, played.tempo, 1, 3) == 6 && drawnCells (result, played.tempo, 0, 2) == 4);
        CHECK (played.numInPlace (old) < static_cast<int> (played.expected.size()));
    }

    // 5. 칸이 60ms보다 짧으면 보지 않는다 (흔들림 10ms): 130 ~ 160 BPM의 32분음표(58 ~ 47ms)와 170 BPM의 여섯잇단(59ms)은 전과 같다.
    //    그 32분음표가 칸이 더 긴 여섯잇단(77 ~ 63ms)으로 읽히지도 않는다. 150 BPM의 여섯잇단(67ms)은 6칸으로 놓는다.
    {
        const auto fillAt = [] (double bpm, int cells)
        {
            JitteredPlaying played (bpm, 0.5, 0.010, 2468u);

            for (int bar = 0; bar < 6; ++bar)
            {
                played.addGroove (bar, 3);

                for (int i = 0; i < cells; ++i)
                    played.add (static_cast<std::int64_t> (bar) * 3840 + 2880 + i * (960 / cells), "snare", i % 2 == 0 ? 0.9f : 1.0f);
            }

            played.addGroove (6);
            return played;
        };

        for (const auto bpm : { 130.0, 140.0, 150.0, 160.0 })
        {
            const auto thirtySeconds = fillAt (bpm, 8);
            const auto tooShort = hvd::quantizeHits (thirtySeconds.hits, thirtySeconds.tempo);
            CHECK (numChanged (tooShort) == 0 && sameNotes (tooShort, hvd::quantizeHits (thirtySeconds.hits, thirtySeconds.tempo, before)));
        }

        const auto fastSextuplets = fillAt (170.0, 6), sextuplets = fillAt (150.0, 6);
        const auto alsoTooShort = hvd::quantizeHits (fastSextuplets.hits, fastSextuplets.tempo);
        const auto longEnough = hvd::quantizeHits (sextuplets.hits, sextuplets.tempo);

        CHECK (numChanged (alsoTooShort) == 0 && sameNotes (alsoTooShort, hvd::quantizeHits (fastSextuplets.hits, fastSextuplets.tempo, before)));
        CHECK (longEnough.numSextupletBeats == 6 && sextuplets.numInPlace (longEnough) >= static_cast<int> (sextuplets.expected.size()) - 2);
    }

    // 함께 친 것으로 묶는 기준. 한 패드를 두 키로 겹쳐 누른 것(12ms)은 타격 하나다: 줄이 끊기지 않는다 (135 BPM의 여섯잇단).
    // 손으로 치는 북 둘이 30ms 벌어진 것은 따로 친 타격이다: 빠른 32분음표(150 BPM, 50ms)의 이웃한 둘이 하나로 묶여
    // 여섯잇단 간격(67ms)처럼 보이지 않는다.
    {
        const hvd::TempoMap moderate (135.0, 0.0);
        const auto cell = 60.0 / 135.0 / 6.0;
        const auto pressedTwice = hvd::quantizeHits ({ { 0.0, "kick", 1.0f, false }, { 0.002, "hihat_closed", 0.9f, false },
                                                       { 3.0 * cell, "snare", 0.9f, false }, { 4.0 * cell, "snare", 0.9f, false },
                                                       { 4.0 * cell + 0.012, "snare", 0.9f, false }, { 5.0 * cell, "snare", 0.9f, false },
                                                       { 6.0 * cell, "snare", 1.0f, false } }, moderate);
        CHECK (pressedTwice.numSextupletBeats == 1 && pressedTwice.notes.size() == 6 && pressedTwice.numMerged == 1);
        CHECK (findNote (pressedTwice.notes, 480, "snare") != nullptr && findNote (pressedTwice.notes, 640, "snare") != nullptr
                   && findNote (pressedTwice.notes, 800, "snare") != nullptr && findNote (pressedTwice.notes, 960, "snare") != nullptr);

        const hvd::TempoMap fast (150.0, 0.0);
        const std::vector<hvd::PlayedHit> rushed { { 0.216, "snare", 0.9f, false }, { 0.260, "snare", 1.0f, false }, { 0.280, "tom_high", 0.9f, false },
                                                   { 0.336, "tom_high", 1.0f, false }, { 0.400, "kick", 1.0f, false }, { 0.404, "crash1", 0.9f, false } };
        const auto apart = hvd::quantizeHits (rushed, fast);
        CHECK (numChanged (apart) == 0 && sameNotes (apart, hvd::quantizeHits (rushed, fast, before)));
    }

    // 6. 받아 적기의 짧은 토막 (구간 반복의 한 바퀴, 수십 타). 평범한 토막에서는 걸리지 않고, 필인만 친 토막에서는 걸린다.
    {
        JitteredPlaying plain (120.0, 0.0, 0.015, 3141u);
        addPlainBar (plain, 0);
        addPlainBar (plain, 1);

        const auto plainResult = hvd::quantizeHits (plain.hits, plain.tempo);
        CHECK (numChanged (plainResult) == 0 && sameNotes (plainResult, hvd::quantizeHits (plain.hits, plain.tempo, before)));

        // 탐을 돌며 여섯잇단 여섯과 다음 박의 킥과 크래시 (100 BPM). 박의 격자는 악보의 것이다.
        const hvd::TempoMap tempo (100.0, 0.0);
        std::vector<hvd::PlayedHit> fill;
        const char* pads[] = { "snare", "tom_high", "tom_high", "tom_mid", "tom_floor", "tom_floor" };

        for (int i = 0; i < 6; ++i)
            fill.push_back ({ 1.8 + i * 0.1 + (i % 2 == 0 ? 0.006 : -0.004), pads[i], 0.9f, false });

        fill.push_back ({ 2.4 + 0.004, "kick", 1.0f, false });
        fill.push_back ({ 2.4 + 0.012, "crash1", 0.9f, false });

        const auto fillResult = hvd::quantizeHits (fill, tempo);
        auto inARow = fillResult.notes.size() == 8 && fillResult.numSextupletBeats == 1 && fillResult.numUncertain == 0;

        for (std::size_t i = 0; i < 6 && inARow; ++i)
            inARow = findNote (fillResult.notes, 2880 + static_cast<std::int64_t> (i) * 160, pads[i]) != nullptr;

        CHECK (inARow && findNote (fillResult.notes, 3840, "kick") != nullptr && findNote (fillResult.notes, 3840, "crash1") != nullptr);

        // 사건 셋까지의 짧은 꾸밈은 그대로 둔다: 여섯잇단 둘과 다음 박
        const auto ruff = hvd::quantizeHits ({ { 2.2, "snare", 0.8f, false }, { 2.3, "snare", 0.9f, false }, { 2.4, "snare", 1.0f, false } }, tempo);
        CHECK (numChanged (ruff) == 0 && allOnGrid (ruff.notes, 240));
    }

    // 7. 하이햇을 16분음표로 치는데 킥·스네어 쪽 손이 50ms 늦다 (120 BPM: 32분음표 한 칸 62.5ms). 32분음표처럼 번갈아 놓이지만
    //    심벌과 북이 한 칸에 놓인 것은 어긋난 화음일 수 있다: 8칸으로 놓지 않는다. 같은 패드나 손으로 치는 북끼리 겹쳐야 한다.
    {
        const hvd::TempoMap tempo (120.0, 0.0);
        std::vector<hvd::PlayedHit> lagging, drums;

        for (int i = 0; i < 16; ++i)
        {
            lagging.push_back ({ i * 0.125, "hihat_closed", 0.9f, false });
            lagging.push_back ({ i * 0.125 + 0.050, i % 4 == 2 ? "snare" : "kick", 1.0f, false });

            // 같은 간격으로 스네어와 탐을 번갈아 친 것은 32분음표다.
            drums.push_back ({ i * 0.125, "snare", 0.9f, false });
            drums.push_back ({ i * 0.125 + 0.0625, "tom_high", 1.0f, false });
        }

        const auto chords = hvd::quantizeHits (lagging, tempo);
        CHECK (numChanged (chords) == 0 && allOnGrid (chords.notes, 240) && chords.notes.size() == lagging.size());

        // (제자리에 친 것이라 치우침은 재지 않는다. 절반이 16분음표 두 칸의 한가운데여서 가운뎃값이 뜻이 없다.)
        hvd::QuantizeOptions asPlayed;
        asPlayed.removeLean = false;

        const auto rolled = hvd::quantizeHits (drums, tempo, asPlayed);
        CHECK (rolled.numThirtySecondBeats == 4 && rolled.notes.size() == drums.size() && findNote (rolled.notes, 120, "tom_high") != nullptr
                   && findNote (rolled.notes, 240, "snare") != nullptr);
    }

    // 8. 8칸이 된 박에서도 이어서 낸 타격이 리듬인지는 16분음표 칸으로 가른다 (90 BPM: 16분음표 167ms, 32분음표 83ms).
    //    85ms 뒤의 더블은 음표에 붙고, 32분음표 칸의 음표로 갈라지지 않는다.
    {
        const hvd::TempoMap tempo (90.0, 0.0);
        const auto cell = 60.0 / 90.0 / 8.0;
        std::vector<hvd::PlayedHit> hits { { 0.0, "tom_floor", 1.0f, false }, { 0.085, "tom_floor", 0.8f, true } };

        for (int i = 4; i <= 8; ++i)
            hits.push_back ({ i * cell, "snare", i % 2 == 0 ? 0.9f : 1.0f, false });

        const auto result = hvd::quantizeHits (hits, tempo);
        const auto* tom = findNote (result.notes, 0, "tom_floor");
        CHECK (result.numThirtySecondBeats == 1 && result.notes.size() == 6 && tom != nullptr && tom->extras.size() == 1);
        CHECK (findNote (result.notes, 600, "snare") != nullptr && findNote (result.notes, 960, "snare") != nullptr);
    }

    // 9. 다 같이 늦게 친 줄 (135 BPM: 여섯잇단 한 칸 74ms). 스네어 넷을 8분음표 자리부터 다음 박까지 고르게 치되 통째로 늦는다.
    {
        const hvd::TempoMap tempo (135.0, 0.0);
        const auto beat = 60.0 / 135.0;
        const auto rollAt = [&] (double lateCells)
        {
            std::vector<hvd::PlayedHit> hits { { 0.0, "kick", 1.0f, false }, { 0.0, "hihat_closed", 0.9f, false } };

            for (int i = 0; i < 4; ++i)
                hits.push_back ({ (3.0 + i + lateCells) * beat / 6.0, "snare", i % 2 == 0 ? 0.9f : 1.0f, false });

            return hvd::quantizeHits (hits, tempo);
        };

        const auto onTheCells = [] (const hvd::QuantizeResult& result)
        {
            return result.numSextupletBeats == 1 && findNote (result.notes, 480, "snare") != nullptr && findNote (result.notes, 640, "snare") != nullptr
                && findNote (result.notes, 800, "snare") != nullptr && findNote (result.notes, 960, "snare") != nullptr;
        };

        // 칸의 30% 늦은 것은 그 칸이다. 45% 늦은 것도 처음(8분음표 자리)과 끝(박)이 바탕 칸에 오는 쪽이라 애매하지 않다.
        CHECK (onTheCells (rollAt (0.3)) && rollAt (0.3).numUncertain == 0);
        CHECK (onTheCells (rollAt (0.45)) && rollAt (0.45).numUncertain == 0);

        // 55% 늦으면 가장 가까운 칸은 하나 뒤지만, 처음과 끝이 바탕 칸에 오는 쪽으로 놓고 애매한 음표로 표시한다.
        CHECK (onTheCells (rollAt (0.55)) && rollAt (0.55).numUncertain == 4);
    }
    // 10. 빠른 곡의 셋잇단 필인 (185 BPM: 박의 1/3 자리와 16분음표 자리가 27ms 사이, 흔들림 10ms). 두 박(음표 여섯)씩 이어진다.
    //    박마다 보면 3칸으로 못 가는 박이 남지만, 줄로 이어 보면 더 많이 3칸으로 간다.
    {
        JitteredPlaying played (185.0, 0.5, 0.010, 9001u);

        for (int bar = 0; bar < 16; ++bar)
        {
            played.addGroove (bar, 2);

            for (int i = 0; i < 6; ++i)
                played.add (static_cast<std::int64_t> (bar) * 3840 + 1920 + i * 320, i < 3 ? "snare" : i < 5 ? "tom_high" : "tom_floor");
        }

        played.addGroove (16);

        auto byBeat = hvd::QuantizeOptions();
        byBeat.allowTripletRuns = false;

        const auto result = hvd::quantizeHits (played.hits, played.tempo);
        const auto old = hvd::quantizeHits (played.hits, played.tempo, byBeat);

        std::printf ("  two-beat triplet fills at 185 BPM: %d of 32 beats in three cells looking at each beat, %d with runs (%d by runs); notes in place %d -> %d of %d\n",
                     old.numTripletBeats, result.numTripletBeats, result.numRunBeats, played.numInPlace (old), played.numInPlace (result),
                     static_cast<int> (played.expected.size()));
        CHECK (old.numRunBeats == 0 && old.numTripletBeats < 32 && result.numTripletBeats > old.numTripletBeats
                   && result.numRunBeats == result.numTripletBeats - old.numTripletBeats);
        CHECK (played.numInPlace (result) > played.numInPlace (old));
        CHECK (result.numThirtySecondBeats == 0 && result.numSextupletBeats == 0);
    }

    // 빠른 곡에서 16분음표 엇박(e, a)만 치는 박은 셋잇단 자리와 가장 헷갈린다: 흔들림 10ms에서는 줄로도 셋잇단으로 가지 않는다.
    for (const auto bpm : { 170.0, 190.0, 205.0 })
    {
        JitteredPlaying played (bpm, 0.3, 0.010, 104729u);

        for (int bar = 0; bar < 32; ++bar)
        {
            const auto start = static_cast<std::int64_t> (bar) * 3840;

            for (int i = 0; i < 4; ++i)
                played.add (start + i * 240, "hihat_closed", 0.9f);

            played.add (start, "kick");

            for (int beat = 1; beat < 4; ++beat)
            {
                played.add (start + beat * 960, beat == 2 ? "kick" : "snare");
                played.add (start + beat * 960 + 240, beat == 3 ? "tom_high" : "kick");
                played.add (start + beat * 960 + 720, beat == 3 ? "tom_floor" : "kick");
            }
        }

        const auto result = hvd::quantizeHits (played.hits, played.tempo);
        CHECK (result.numRunBeats == 0 && result.numThirtySecondBeats == 0 && result.numSextupletBeats == 0);
    }
}

} // namespace coretests
