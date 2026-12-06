// 코어 자동 테스트: 조판, 악보 편집, 템포와 마디, 음표 고치기, 표시, 겹박자.

#include "CoreTestList.h"
#include "CoreTestSupport.h"

#include "core/DrumParts.h"
#include "core/ScoreEdit.h"
#include "core/ScoreLayout.h"
#include "core/ScorePerform.h"
#include "core/StandardPads.h"
#include "core/TempoMap.h"

namespace coretests
{

void testStaffPlaces()
{
    using hvd::DrumPart;
    using hvd::NoteHead;

    struct Expected
    {
        const char* pad;
        int step;
        NoteHead head;
        bool openMark;
        DrumPart part;
    };

    const Expected expected[] = {
        // 표준 패드와 킷에 더한 패드 둘 (스네어 울림, 하이햇 스플래시)
        { "kick",         -3, NoteHead::normal,       false, DrumPart::kick },
        { "snare",         1, NoteHead::normal,       false, DrumPart::snare },
        { "snare_rim",     1, NoteHead::normal,       false, DrumPart::snare },
        { "sidestick",     1, NoteHead::cross,        false, DrumPart::snare },
        { "snare_buzz",    1, NoteHead::normal,       false, DrumPart::snare },
        { "hihat_closed",  5, NoteHead::cross,        false, DrumPart::hihat },
        { "hihat_half",    5, NoteHead::circledCross, false, DrumPart::hihat },
        { "hihat_open",    5, NoteHead::cross,        true,  DrumPart::hihat },
        { "hihat_pedal",  -5, NoteHead::cross,        false, DrumPart::hihat },
        { "hihat_splash", -5, NoteHead::cross,        true,  DrumPart::hihat },
        { "tom_high",      3, NoteHead::normal,       false, DrumPart::tomHigh },
        { "tom_mid",       2, NoteHead::normal,       false, DrumPart::tomMid },
        { "tom_floor",    -1, NoteHead::normal,       false, DrumPart::tomFloor },
        { "tom_low",      -2, NoteHead::normal,       false, DrumPart::tomFloor },
        { "crash1",        6, NoteHead::cross,        false, DrumPart::crash },
        { "crash2",        7, NoteHead::cross,        false, DrumPart::crash },
        { "china",         8, NoteHead::cross,        false, DrumPart::crash },
        { "crash_bright",  6, NoteHead::cross,        false, DrumPart::crash },
        { "crash_trash",   6, NoteHead::cross,        false, DrumPart::crash },
        { "crash_stack",   6, NoteHead::cross,        false, DrumPart::crash },
        { "ride",          4, NoteHead::cross,        false, DrumPart::ride },
        { "ride_bell",     4, NoteHead::diamond,      false, DrumPart::ride },
        { "ride_edge",     4, NoteHead::cross,        false, DrumPart::ride },

        // 표준 패드가 아닌 것은 이름으로 짐작한 악기의 자리에
        { "Kick_2",       -3, NoteHead::normal,       false, DrumPart::kick },
        { "clap",          1, NoteHead::normal,       false, DrumPart::snare },
        { "Hat_Open",      5, NoteHead::cross,        true,  DrumPart::hihat },
        { "hh_pedal",     -5, NoteHead::cross,        false, DrumPart::hihat },
        { "tom3",         -1, NoteHead::normal,       false, DrumPart::tomFloor },
        { "tom4",         -2, NoteHead::normal,       false, DrumPart::tomFloor },
        { "splash",        6, NoteHead::cross,        false, DrumPart::crash },
        { "Ride_Bell_2",   4, NoteHead::diamond,      false, DrumPart::ride },
    };

    for (const auto& item : expected)
    {
        const auto place = hvd::staffPlaceOf (item.pad);
        CHECK (place.known && place.step == item.step && place.head == item.head && place.openMark == item.openMark && place.part == item.part);
    }

    // 표준 패드는 모두 오선 둘레(-5 ~ 8)에 자리가 있고, 악기 묶음은 표의 것과 같다.
    for (const auto& pad : hvd::standardPads)
    {
        const auto place = hvd::staffPlaceOf (pad.id);
        CHECK (place.known && place.part == pad.part && place.step >= -5 && place.step <= 8);
    }

    // 어느 악기인지 모르면 가운데 줄
    const auto unknown = hvd::staffPlaceOf ("cowbell");
    CHECK (! unknown.known && unknown.step == 0 && unknown.head == NoteHead::normal && ! unknown.openMark);
    CHECK (! hvd::staffPlaceOf ("").known);
}

namespace
{

/** 조판한 박 하나를 글로: 칸 수, 쉼표 "r칸:꼬리", 기둥 "c칸:길이:꼬리"(점음표는 끝에 "."). 없는 박이면 빈 글. */
std::string shapeOf (const std::vector<hvd::LaidBar>& bars, std::size_t bar, std::size_t beat)
{
    if (bar >= bars.size() || beat >= bars[bar].beats.size())
        return {};

    const auto& laid = bars[bar].beats[beat];
    auto text = std::to_string (laid.division);

    for (const auto& rest : laid.rests)
        text += " r" + std::to_string (rest.slot) + ":" + std::to_string (rest.beams) + (rest.dotted ? "." : "");

    for (const auto& chord : laid.chords)
        text += " c" + std::to_string (chord.slot) + ":" + std::to_string (chord.length) + ":" + std::to_string (chord.beams) + (chord.dotted ? "." : "");

    return text;
}

/** 조판한 박의 기둥 하나. 없으면 nullptr. */
const hvd::LaidChord* chordAt (const std::vector<hvd::LaidBar>& bars, std::size_t bar, std::size_t beat, std::size_t chord)
{
    if (bar >= bars.size() || beat >= bars[bar].beats.size() || chord >= bars[bar].beats[beat].chords.size())
        return nullptr;

    return &bars[bar].beats[beat].chords[chord];
}

} // namespace

void testLayoutBars()
{
    using hvd::ScoreNote;

    // 16칸 표기(한 칸이 16분음표)의 한 마디: 8비트에 스네어 고스트 하나
    {
        hvd::Score score;

        for (const auto cell : { 0, 2, 4, 6, 8, 10, 12, 14 })
            score.notes.push_back (makeNote (cell * 240, "hihat_closed"));

        for (const auto cell : { 0, 6, 8 })
            score.notes.push_back (makeNote (cell * 240, "kick"));

        for (const auto cell : { 4, 12 })
            score.notes.push_back (makeNote (cell * 240, "snare"));

        score.notes.push_back (makeNote (3 * 240, "snare", ScoreNote::ghost));
        score.sortNotes();

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (bars.size() == 1 && bars[0].beats.size() == 4 && ! bars[0].beats[0].isTuplet());

        // 1박: 8분음표 + 16분음표 둘, 쉼표 없음. 2 ~ 4박: 8분음표 둘.
        CHECK (shapeOf (bars, 0, 0) == "4 c0:2:1 c2:1:2 c3:1:2");
        CHECK (shapeOf (bars, 0, 1) == "4 c0:2:1 c2:2:1" && shapeOf (bars, 0, 2) == "4 c0:2:1 c2:2:1" && shapeOf (bars, 0, 3) == "4 c0:2:1 c2:2:1");

        // 1박 칸 0의 머리는 아래에서 위로: 킥(-3), 하이햇(5).
        // note는 Score::notes의 번호다 (같은 틱에서는 패드 순이라 하이햇이 0, 킥이 1).
        const auto* first = chordAt (bars, 0, 0, 0);
        CHECK (first != nullptr && first->heads.size() == 2 && ! first->accent && ! first->flam && first->slashes == 0);

        if (first != nullptr && first->heads.size() == 2)
        {
            CHECK (first->heads[0].place.step == -3 && first->heads[0].place.part == hvd::DrumPart::kick && first->heads[0].note == 1);
            CHECK (first->heads[1].place.step == 5 && first->heads[1].place.head == hvd::NoteHead::cross && first->heads[1].note == 0);
            CHECK (! first->heads[0].ghost && ! first->heads[0].uncertain);
        }

        // 1박 칸 3: 스네어 고스트 (하이햇 0·2, 킥 1 다음이라 3번)
        const auto* ghost = chordAt (bars, 0, 0, 2);
        CHECK (ghost != nullptr && ghost->heads.size() == 1 && ghost->heads[0].ghost && ghost->heads[0].place.step == 1 && ghost->heads[0].note == 3);

        // 2박: 칸 0에 하이햇과 스네어, 칸 2에 하이햇과 킥
        const auto* second = chordAt (bars, 0, 1, 1);
        CHECK (second != nullptr && second->heads.size() == 2 && score.notes[static_cast<std::size_t> (second->heads[0].note)].pad == "kick");
    }

    // 필인: 16분음표 넷씩. 앞의 두 박은 4분쉼표.
    {
        hvd::Score score;

        for (int cell = 8; cell < 12; ++cell)
            score.notes.push_back (makeNote (cell * 240, "snare"));

        score.notes.push_back (makeNote (12 * 240, "tom_high"));
        score.notes.push_back (makeNote (13 * 240, "tom_high"));
        score.notes.push_back (makeNote (14 * 240, "tom_mid"));
        score.notes.push_back (makeNote (15 * 240, "tom_floor"));

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "4 r0:0" && shapeOf (bars, 0, 1) == "4 r0:0");
        CHECK (shapeOf (bars, 0, 2) == "4 c0:1:2 c1:1:2 c2:1:2 c3:1:2" && shapeOf (bars, 0, 3) == "4 c0:1:2 c1:1:2 c2:1:2 c3:1:2");

        // 4박의 머리 자리: 탐 1(3), 탐 1, 탐 2(2), 플로어 탐(-1)
        const int steps[] = { 3, 3, 2, -1 };

        for (std::size_t i = 0; i < 4; ++i)
        {
            const auto* chord = chordAt (bars, 0, 3, i);
            CHECK (chord != nullptr && chord->heads.size() == 1 && chord->heads[0].place.step == steps[i] && chord->heads[0].note == static_cast<int> (4 + i));
        }
    }

    // 점8분음표와 박 앞의 쉼표
    {
        hvd::Score score;
        score.notes.push_back (makeNote (0, "kick"));               // 1박: 칸 0과 3
        score.notes.push_back (makeNote (720, "snare"));
        score.notes.push_back (makeNote (960 + 480, "snare"));      // 2박: 칸 2만
        score.notes.push_back (makeNote (1920 + 720, "snare"));     // 3박: 칸 3만
        score.notes.push_back (makeNote (2880 + 240, "snare"));     // 4박: 칸 1만

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "4 c0:3:1. c3:1:2");         // 점8분 + 16분
        CHECK (shapeOf (bars, 0, 1) == "4 r0:1 c2:2:1");            // 8분쉼표 + 8분
        CHECK (shapeOf (bars, 0, 2) == "4 r0:1 r2:2 c3:1:2");       // 8분쉼표 + 16분쉼표 + 16분
        CHECK (shapeOf (bars, 0, 3) == "4 r0:2 c1:3:1.");           // 16분쉼표 + 점8분
    }

    // 박 위에만 있으면 4분음표. 8분음표 자리뿐이어도 4칸으로 그린다.
    {
        hvd::Score score;
        score.notes.push_back (makeNote (0, "kick"));
        score.notes.push_back (makeNote (960, "snare"));
        score.notes.push_back (makeNote (960 + 480, "snare"));

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "4 c0:4:0" && shapeOf (bars, 0, 1) == "4 c0:2:1 c2:2:1" && shapeOf (bars, 0, 2) == "4 r0:0");
    }

    // 셋잇단 박: 3칸. 빈 칸마다 셋잇단 8분쉼표.
    {
        hvd::Score score;

        for (const auto tick : { 0, 320, 640 })
            score.notes.push_back (makeNote (tick, "snare"));           // 1박: 셋 모두

        score.notes.push_back (makeNote (960 + 320, "tom_high"));       // 2박: 둘째만
        score.notes.push_back (makeNote (1920 + 640, "tom_mid"));       // 3박: 셋째만
        score.notes.push_back (makeNote (2880, "kick"));                // 4박: 첫째와 셋째
        score.notes.push_back (makeNote (2880 + 640, "kick"));

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "3 c0:1:1 c1:1:1 c2:1:1");
        CHECK (shapeOf (bars, 0, 1) == "3 r0:1 c1:2:0");
        CHECK (shapeOf (bars, 0, 2) == "3 r0:1 r1:1 c2:1:1");
        CHECK (shapeOf (bars, 0, 3) == "3 c0:2:0 c2:1:1");
        CHECK (bars.size() == 1 && bars[0].beats.size() == 4 && bars[0].beats[0].isTuplet());
    }

    // 32분음표가 든 박: 8칸
    {
        hvd::Score score;

        for (const auto tick : { 0, 120, 240, 480 })
            score.notes.push_back (makeNote (tick, "snare"));           // 1박: 칸 0, 1, 2, 4

        score.notes.push_back (makeNote (960 + 120, "snare"));          // 2박: 칸 1
        score.notes.push_back (makeNote (1920 + 360, "snare"));         // 3박: 칸 3, 6
        score.notes.push_back (makeNote (1920 + 720, "snare"));
        score.notes.push_back (makeNote (2880 + 600, "snare"));         // 4박: 칸 5

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "8 c0:1:3 c1:1:3 c2:2:2 c4:4:1");    // 32분 둘, 16분, 8분
        CHECK (shapeOf (bars, 0, 1) == "8 r0:3 c1:6:1.");                   // 32분쉼표 + 점8분 (7칸은 음표 하나로 못 적는다)
        CHECK (shapeOf (bars, 0, 2) == "8 r0:2 r2:3 c3:3:2. c6:2:2");       // 16분쉼표 + 32분쉼표 + 점16분 + 16분
        CHECK (shapeOf (bars, 0, 3) == "8 r0:1 r4:3 c5:3:2.");              // 8분쉼표 + 32분쉼표 + 점16분
    }

    // 여섯잇단: 6칸
    {
        hvd::Score score;

        for (const auto tick : { 0, 160, 320 })
            score.notes.push_back (makeNote (tick, "snare"));

        score.notes.push_back (makeNote (960 + 160, "snare"));
        score.notes.push_back (makeNote (960 + 480, "snare"));

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "6 c0:1:2 c1:1:2 c2:4:0");    // 여섯잇단 16분 둘 + 셋잇단 4분
        CHECK (shapeOf (bars, 0, 1) == "6 r0:2 c1:2:1 c3:2:1");      // 여섯잇단 16분쉼표 + 셋잇단 8분 둘 (3칸은 2칸으로 적는다)
        CHECK (bars.size() == 1 && bars[0].beats.size() == 4 && bars[0].beats[1].isTuplet());
    }

    // 어느 격자에도 안 놓이는 박은 가장 가까운 16분음표 자리로 옮겨 그린다. 박을 넘기지는 않는다.
    {
        hvd::Score score;

        for (const auto tick : { 0, 200, 500, 900 })
            score.notes.push_back (makeNote (tick, "snare"));

        score.notes.push_back (makeNote (960 + 240, "snare"));      // 16분음표 자리와 셋잇단 자리가 섞인 박
        score.notes.push_back (makeNote (960 + 320, "kick"));

        const auto bars = hvd::layoutBars (score, 0, 1);
        CHECK (shapeOf (bars, 0, 0) == "4 c0:1:2 c1:1:2 c2:1:2 c3:1:2");
        CHECK (shapeOf (bars, 0, 1) == "4 r0:2 c1:3:1.");

        const auto* chord = chordAt (bars, 0, 1, 0);
        CHECK (chord != nullptr && chord->heads.size() == 2);
    }

    // 기둥의 표시: 악센트·플램은 하나라도 있으면 켠다. 사선은 뒤따르는 타격이 가장 많은 음표로 (하나면 1, 둘 이상이면 3).
    {
        hvd::Score score;
        score.notes.push_back (makeNote (0, "snare", ScoreNote::accent));
        score.notes.push_back (makeNote (0, "kick"));
        score.notes.push_back (makeNote (240, "snare", ScoreNote::flam, 1));
        score.notes.push_back (makeNote (480, "snare", 0, 3));
        score.notes.push_back (makeNote (480, "tom_high", ScoreNote::uncertain, 1));
        score.notes.push_back (makeNote (720, "hihat_closed", ScoreNote::ghost | ScoreNote::uncertain, 2));

        const auto bars = hvd::layoutBars (score, 0, 1);
        const auto* accented = chordAt (bars, 0, 0, 0);
        const auto* flammed = chordAt (bars, 0, 0, 1);
        const auto* rolled = chordAt (bars, 0, 0, 2);
        const auto* last = chordAt (bars, 0, 0, 3);

        CHECK (accented != nullptr && accented->accent && ! accented->flam && accented->slashes == 0);
        CHECK (flammed != nullptr && flammed->flam && ! flammed->accent && flammed->slashes == 1);
        CHECK (rolled != nullptr && rolled->slashes == 3 && rolled->heads.size() == 2);
        CHECK (last != nullptr && last->slashes == 3 && last->heads.size() == 1 && last->heads[0].ghost && last->heads[0].uncertain);

        if (rolled != nullptr && rolled->heads.size() == 2)
        {
            CHECK (rolled->heads[0].place.step == 1 && ! rolled->heads[0].uncertain && rolled->heads[0].note == 3);
            CHECK (rolled->heads[1].place.step == 3 && rolled->heads[1].uncertain && rolled->heads[1].note == 4);
        }
    }

    // 머리는 아래에서 위로. 같은 자리의 머리(스네어와 림샷)는 둘 다 넣는다. 모르는 패드는 가운데 줄.
    {
        hvd::Score score;

        for (const auto* pad : { "crash1", "hihat_closed", "snare", "snare_rim", "kick", "hihat_pedal", "cowbell" })
            score.notes.push_back (makeNote (0, pad));

        score.sortNotes();

        const auto bars = hvd::layoutBars (score, 0, 1);
        const auto* chord = chordAt (bars, 0, 0, 0);
        CHECK (shapeOf (bars, 0, 0) == "4 c0:4:0" && chord != nullptr && chord->heads.size() == 7);

        if (chord != nullptr && chord->heads.size() == 7)
        {
            const int steps[] = { -5, -3, 0, 1, 1, 5, 6 };
            const char* pads[] = { "hihat_pedal", "kick", "cowbell", "snare", "snare_rim", "hihat_closed", "crash1" };

            for (std::size_t i = 0; i < 7; ++i)
            {
                const auto& head = chord->heads[i];
                CHECK (head.place.step == steps[i] && head.note >= 0 && score.notes[static_cast<std::size_t> (head.note)].pad == pads[i]);
            }

            CHECK (! chord->heads[2].place.known && chord->heads[3].place.known);
        }
    }

    // 악보의 끝을 넘는 마디는 쉼표만 든 마디로 채운다. 마디 수가 0 이하면 빈 결과.
    {
        hvd::Score score;
        score.notes.push_back (makeNote (3840 + 960, "snare"));    // 둘째 마디의 2박

        const auto bars = hvd::layoutBars (score, 1, 3);
        CHECK (bars.size() == 3);
        CHECK (shapeOf (bars, 0, 0) == "4 r0:0" && shapeOf (bars, 0, 1) == "4 c0:4:0" && shapeOf (bars, 0, 2) == "4 r0:0" && shapeOf (bars, 0, 3) == "4 r0:0");

        for (std::size_t bar = 1; bar < 3; ++bar)
            for (std::size_t beat = 0; beat < 4; ++beat)
                CHECK (shapeOf (bars, bar, beat) == "4 r0:0");

        CHECK (hvd::layoutBars (score, 0, 0).empty() && hvd::layoutBars (score, 0, -2).empty());

        // 첫 박 앞(음수 틱)의 마디. 줄 세우지 않은 악보여도 note는 Score::notes의 번호다.
        score.notes.push_back (makeNote (-480, "kick"));

        const auto pickup = hvd::layoutBars (score, -1, 1);
        const auto* chord = chordAt (pickup, 0, 3, 0);
        CHECK (shapeOf (pickup, 0, 0) == "4 r0:0" && shapeOf (pickup, 0, 3) == "4 r0:1 c2:2:1");
        CHECK (chord != nullptr && chord->heads.size() == 1 && chord->heads[0].note == 1);
    }

    // 3/4: 마디마다 세 박
    {
        hvd::Score score;
        score.tempo.beatsPerBar = 3;
        score.notes.push_back (makeNote (2880, "kick"));    // 둘째 마디의 첫 박

        const auto bars = hvd::layoutBars (score, 0, 2);
        CHECK (bars.size() == 2 && bars[0].beats.size() == 3 && bars[1].beats.size() == 3);
        CHECK (shapeOf (bars, 0, 2) == "4 r0:0" && shapeOf (bars, 1, 0) == "4 c0:4:0" && shapeOf (bars, 1, 1) == "4 r0:0");
    }

    // 아무 악보에서나 지켜지는 것: 음표마다 머리가 하나씩 제 박의 제 칸에 있고, 기둥은 칸 순이며 길이가 다음 기둥을 넘지 않고,
    // 쉼표는 첫 기둥 앞을 빈틈없이 채운다.
    {
        const char* pads[] = { "kick", "snare", "hihat_closed", "tom_floor", "crash2", "cowbell" };
        const int grids[] = { 240, 320, 120, 160, 7 };    // 16분음표, 셋잇단, 32분음표, 여섯잇단, 격자 없음
        std::uint32_t state = 0x0badcafeu;
        const auto random = [&state] (int below)
        {
            state = state * 1664525u + 1013904223u;
            return static_cast<int> ((state >> 8) % static_cast<std::uint32_t> (below));
        };

        // 박마다 격자 하나를 골라 음표를 몇 개 놓는다 (빈 박도 있다). 3/4, 마디 -2부터 9까지.
        hvd::Score score;
        score.tempo.beatsPerBar = 3;

        for (int beat = -6; beat < 30; ++beat)
        {
            const auto grid = grids[random (5)];

            for (auto count = random (6); count > 0; --count)
            {
                const auto offset = random (960 / grid) * grid;
                const auto* pad = pads[random (6)];
                const auto flags = static_cast<std::uint8_t> (random (16));
                score.notes.push_back (makeNote (static_cast<std::int64_t> (beat) * 960 + offset, pad, flags, random (4)));
            }
        }

        // 앞뒤로 빈 마디가 하나씩 더 든다
        const auto firstBar = -3, numBars = 14;
        const auto bars = hvd::layoutBars (score, firstBar, numBars);
        std::vector<int> seen (score.notes.size(), 0);
        auto sound = bars.size() == static_cast<std::size_t> (numBars);

        for (std::size_t bar = 0; bar < bars.size(); ++bar)
        {
            sound = sound && bars[bar].beats.size() == 3;

            for (std::size_t beat = 0; beat < bars[bar].beats.size(); ++beat)
            {
                const auto& laid = bars[bar].beats[beat];
                const auto division = laid.division;
                const auto beatTick = ((firstBar + static_cast<std::int64_t> (bar)) * 3 + static_cast<std::int64_t> (beat)) * 960;

                sound = sound && (division == 4 || division == 3 || division == 8 || division == 6);

                // 쉼표: 빈 박에는 4분쉼표 하나, 아니면 첫 기둥 앞까지
                auto slot = 0;

                for (const auto& rest : laid.rests)
                {
                    sound = sound && rest.slot == slot && ! rest.dotted && (! laid.isTuplet() || rest.beams == (division == 3 ? 1 : 2));
                    slot += laid.isTuplet() ? 1 : division >> rest.beams;
                }

                sound = sound && slot == (laid.chords.empty() ? division : laid.chords.front().slot);

                for (std::size_t i = 0; i < laid.chords.size() && sound; ++i)
                {
                    const auto& chord = laid.chords[i];
                    const auto next = i + 1 < laid.chords.size() ? laid.chords[i + 1].slot : division;

                    sound = chord.slot >= 0 && chord.slot < next && chord.length >= 1 && chord.slot + chord.length <= next && ! chord.heads.empty();

                    for (std::size_t h = 0; h < chord.heads.size() && sound; ++h)
                    {
                        const auto& head = chord.heads[h];
                        sound = head.note >= 0 && head.note < static_cast<int> (score.notes.size()) && (h == 0 || chord.heads[h - 1].place.step <= head.place.step);

                        if (! sound)
                            break;

                        const auto& note = score.notes[static_cast<std::size_t> (head.note)];
                        const auto offset = note.tick - beatTick;
                        ++seen[static_cast<std::size_t> (head.note)];

                        sound = offset >= 0 && offset < 960 && head.place.step == hvd::staffPlaceOf (note.pad).step
                             && head.ghost == ((note.flags & ScoreNote::ghost) != 0) && head.uncertain == ((note.flags & ScoreNote::uncertain) != 0)
                             && (offset % (960 / division) != 0 || offset / (960 / division) == chord.slot);
                    }
                }
            }
        }

        CHECK (sound);
        CHECK (std::all_of (seen.begin(), seen.end(), [] (int count) { return count == 1; }));
    }
}

/** 박 격자 고치기: 박과 마디를 세는 법만 바뀌고 음표가 울리는 시각은 그대로다. */
void testScoreEdit()
{
    using hvd::ScoreNote;

    const auto makeScore = []
    {
        hvd::Score score;
        score.tempo = hvd::TempoMap (120.0, 2.0);    // 2초가 첫 박
        score.numBars = 4;
        score.marks = { { 0, "A" }, { 2, "B" } };

        for (const auto tick : { 0, 240, 320, 960, 3840, 3840 * 3 + 2880 })
            score.notes.push_back ({ tick, tick % 480 == 0 ? "kick" : "snare", 0.9f, 0, {} });

        return score;
    };

    const auto timesOf = [] (const hvd::Score& score)
    {
        std::vector<double> times;

        for (const auto& note : score.notes)
            times.push_back (score.secondsOfTick (static_cast<double> (note.tick)));

        return times;
    };

    const auto sameTimes = [] (const std::vector<double>& a, const std::vector<double>& b)
    {
        auto same = a.size() == b.size();

        for (std::size_t i = 0; i < a.size() && same; ++i)
            same = std::abs (a[i] - b[i]) < 1.0e-9;

        return same;
    };

    const auto original = makeScore();
    const auto times = timesOf (original);
    CHECK (isNear (static_cast<float> (times[0]), 2.0f) && isNear (static_cast<float> (times[3]), 2.5f));

    // 템포를 두 배로 보면 틱과 마디가 두 배가 된다. 절반으로 되돌리면 처음 그대로다.
    {
        auto score = makeScore();
        hvd::scaleTempo (score, 2.0);
        CHECK (isNear (static_cast<float> (score.tempo.bpmAt (0.0)), 240.0f) && score.notes[1].tick == 480 && score.notes[2].tick == 640
                   && score.numBars == 8 && score.marks[1].bar == 4 && score.tempo.beatsPerBar == 4);
        CHECK (sameTimes (timesOf (score), times));

        hvd::scaleTempo (score, 0.5);
        CHECK (isNear (static_cast<float> (score.tempo.bpmAt (0.0)), 120.0f) && score.notes[1].tick == 240 && score.notes[2].tick == 320
                   && score.numBars == 4 && score.marks[1].bar == 2);
        CHECK (sameTimes (timesOf (score), times));

        // 절반: 16분음표 자리는 32분음표 자리가 되고, 마디는 올림해 음표를 다 담는다
        hvd::scaleTempo (score, 0.5);
        CHECK (isNear (static_cast<float> (score.tempo.bpmAt (0.0)), 60.0f) && score.notes[1].tick == 120 && score.notes[2].tick == 160
                   && score.numBars == 2 && score.barCount() == 2 && sameTimes (timesOf (score), times));

        // 0이나 음수 배율은 아무것도 하지 않는다
        const auto before = score.notes[1].tick;
        hvd::scaleTempo (score, 0.0);
        hvd::scaleTempo (score, -2.0);
        CHECK (score.notes[1].tick == before && isNear (static_cast<float> (score.tempo.bpmAt (0.0)), 60.0f));
    }

    // 마디줄을 한 박 뒤로: 음표는 제 마디에서 한 박 앞이 된다. 첫 마디의 첫 박에 있던 음표는 앞 마디로 넘어가므로
    // 마디 하나가 앞에 생긴다 (틱은 음수가 되지 않는다).
    {
        auto score = makeScore();
        hvd::shiftBarLines (score, 1);
        CHECK (score.notes[0].tick == 3840 - 960 && score.notes[3].tick == 3840 && score.notes[4].tick == 3840 + 2880
                   && score.numBars == 5 && score.marks[0].bar == 1 && score.marks[1].bar == 3);
        CHECK (sameTimes (timesOf (score), times));
        CHECK (isNear (static_cast<float> (score.secondsOfTick (0.0)), 0.5f));    // 새 첫 마디는 0.5초에서 시작한다

        // 한 박 앞으로 되돌리면 음표는 처음의 자리에서 한 마디 뒤다 (앞에 생긴 마디는 남는다)
        hvd::shiftBarLines (score, -1);
        CHECK (score.notes[0].tick == 3840 && score.notes[3].tick == 3840 + 960 && score.numBars == 5 && sameTimes (timesOf (score), times));
    }

    // 음표가 첫 마디의 첫 박에 없으면 마디가 늘지 않는다
    {
        auto score = makeScore();
        score.notes.erase (score.notes.begin(), score.notes.begin() + 3);    // 960부터
        hvd::shiftBarLines (score, 1);
        CHECK (score.notes[0].tick == 0 && score.numBars == 4 && score.marks[0].bar == 0);
    }

    // 첫 마디 앞에서 친 것(음수 틱)은 마디째 앞당겨 악보 안에 넣는다
    {
        auto score = makeScore();
        score.notes.push_back ({ -4000, "crash1", 1.0f, 0, {} });
        const auto before = timesOf (score);

        CHECK (hvd::keepNotesInBars (score) == 2);
        CHECK (score.notes.back().tick == -4000 + 2 * 3840 && score.notes[0].tick == 2 * 3840 && score.numBars == 6 && score.marks[0].bar == 2);
        CHECK (sameTimes (timesOf (score), before));
        CHECK (hvd::keepNotesInBars (score) == 0);
    }

    // 박을 다시 세기: 3/4에서도 마디 단위로 당긴다
    {
        auto score = makeScore();
        score.tempo.beatsPerBar = 3;
        score.notes.push_back ({ -100, "crash1", 1.0f, 0, {} });
        CHECK (hvd::keepNotesInBars (score) == 1 && score.notes.back().tick == -100 + 2880 && score.tempo.beatsPerBar == 3);
    }
}

/** 음표 찍기와 마디 복사. */
void testScoreTempoAndBars()
{
    const auto near = [] (double a, double b) { return std::abs (a - b) < 1.0e-9; };

    // 템포가 중간에 바뀌는 악보: 곡의 2초가 첫 박, 템포 120 (한 마디가 2초).
    hvd::Score score;
    score.tempo = hvd::TempoMap (120.0, 2.0);
    score.numBars = 8;
    score.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
    score.notes.push_back ({ 4 * 3840, "kick", 1.0f, 0, {} });     // 다섯째 마디의 첫 박: 10초
    score.notes.push_back ({ 6 * 3840, "snare", 1.0f, 0, {} });    // 일곱째 마디의 첫 박: 14초

    // 다섯째 마디부터 90: 그 앞은 그대로고, 그 마디부터 새 템포로 놓인다.
    hvd::setTempoFromBar (score, 4, 90.0);
    CHECK (score.tempo.getAnchors().size() == 2);
    CHECK (near (score.secondsOfTick (0.0), 2.0) && near (score.secondsOfTick (4.0 * 3840), 10.0));
    CHECK (near (score.secondsOfTick (6.0 * 3840), 10.0 + 8.0 * 60.0 / 90.0));
    CHECK (near (score.tempo.bpmAt (9.9), 120.0) && near (score.tempo.bpmAt (10.1), 90.0));
    CHECK (std::abs (score.tickOfSeconds (10.0 + 4.0 * 60.0 / 90.0) - 5.0 * 3840) < 1.0e-6);

    // 그 뒤에 또 바뀌고, 앞의 것을 다시 고치면 뒤의 기준점은 박은 그대로, 시각이 밀린다.
    hvd::setTempoFromBar (score, 6, 150.0);
    CHECK (score.tempo.getAnchors().size() == 3);
    hvd::setTempoFromBar (score, 4, 60.0);
    CHECK (score.tempo.getAnchors().size() == 3);
    CHECK (near (score.secondsOfTick (6.0 * 3840), 10.0 + 8.0));
    CHECK (near (score.tempo.bpmAt (18.5), 150.0) && near (score.tempo.getAnchors()[2].beat, 24.0));

    // 앞과 같은 템포로 정하면 기준점이 없어진다. 0이면 지운다.
    hvd::setTempoFromBar (score, 4, 120.0);
    CHECK (score.tempo.getAnchors().size() == 2 && near (score.secondsOfTick (6.0 * 3840), 14.0));
    hvd::setTempoFromBar (score, 6, 0.0);
    CHECK (score.tempo.getAnchors().size() == 1 && near (score.secondsOfTick (7.0 * 3840), 16.0));

    // 첫 마디의 템포: 첫 박의 시각은 그대로다. 첫 마디의 것은 지우지 않는다.
    hvd::setTempoFromBar (score, 0, 100.0);
    CHECK (score.tempo.getAnchors().size() == 1 && near (score.secondsOfTick (0.0), 2.0) && near (score.tempo.bpmAt (0.0), 100.0));
    hvd::setTempoFromBar (score, 0, 0.0);
    CHECK (score.tempo.getAnchors().size() == 1 && near (score.tempo.bpmAt (0.0), 100.0));
    CHECK (score.beatsPerBar() == 4);

    // 터무니없는 템포는 범위 안으로.
    hvd::setTempoFromBar (score, 2, 5000.0);
    CHECK (near (score.tempo.getAnchors().back().bpm, 400.0));
    hvd::setTempoFromBar (score, 2, 0.0);

    // 박자표: 음표의 틱은 그대로, 마디만 다시 센다 (8마디 × 4박 = 32박 → 3박씩 11마디).
    score.marks.push_back ({ 4, "A" });
    hvd::setBeatsPerBar (score, 3);
    CHECK (score.beatsPerBar() == 3 && score.ticksPerBar() == 2880 && score.notes[1].tick == 4 * 3840);
    CHECK (score.numBars == 11);
    CHECK (score.marks[0].bar == 5);    // 열여섯째 박(0부터)이 든 마디
    CHECK (score.barOfTick (4 * 3840) == 5);
    hvd::setBeatsPerBar (score, 99);
    CHECK (score.beatsPerBar() == 16);

    // 구간 이름표: 넣고, 바꾸고, 지운다. 마디 순으로 줄 선다.
    hvd::Score marked;
    hvd::setMark (marked, 2, "인트로");
    hvd::setMark (marked, 0, "처음");
    hvd::setMark (marked, 6, "사비");
    CHECK (marked.marks.size() == 3 && marked.marks[0].bar == 0 && marked.marks[1].text == "인트로" && marked.marks[2].bar == 6);
    hvd::setMark (marked, 2, "A");
    CHECK (marked.marks.size() == 3 && marked.marks[1].text == "A");
    hvd::setMark (marked, 2, "");
    CHECK (marked.marks.size() == 2 && marked.marks[1].bar == 6);
    hvd::setMark (marked, -1, "x");
    CHECK (marked.marks.size() == 2);
}

void testScoreNoteEdit()
{
    using hvd::NoteToggle;
    using hvd::ScoreNote;

    // 찍을 수 있는 자리의 패드는 악보에서 그 자리에 그려진다. 표준 패드 스물하나는 모두 찍을 수 있다.
    {
        auto consistent = true;
        auto numPads = 0;

        for (int step = -6; step <= 9; ++step)
        {
            for (const auto* pad : hvd::padsAtStaffStep (step))
            {
                consistent = consistent && hvd::staffPlaceOf (pad).step == step && hvd::findStandardPad (pad) != nullptr;
                ++numPads;
            }
        }

        CHECK (consistent && numPads == static_cast<int> (std::size (hvd::standardPads)));
        CHECK (hvd::padsAtStaffStep (0).empty() && hvd::padsAtStaffStep (-4).empty() && hvd::padsAtStaffStep (9).empty());
        CHECK (std::string_view (hvd::padsAtStaffStep (5).front()) == "hihat_closed" && std::string_view (hvd::padsAtStaffStep (1).front()) == "snare");

        // 마우스의 높이는 가장 가까운 자리로: 가운데 줄(0)과 맨 아랫줄(-4)은 찍는 자리가 아니다
        CHECK (hvd::nearestStaffStep (0.4) == 1 && hvd::nearestStaffStep (-0.4) == -1 && hvd::nearestStaffStep (-3.8) == -3
                   && hvd::nearestStaffStep (-4.6) == -5 && hvd::nearestStaffStep (20.0) == 8 && hvd::nearestStaffStep (-20.0) == -5
                   && hvd::nearestStaffStep (5.2) == 5);
    }

    // 넣고 빼기
    {
        hvd::Score score;
        CHECK (hvd::toggleNoteAt (score, 480, 5) == NoteToggle::added && score.notes.size() == 1 && score.notes[0].pad == "hihat_closed"
                   && isNear (score.notes[0].velocity, 0.9f) && score.notes[0].flags == 0);
        CHECK (hvd::toggleNoteAt (score, 0, -3) == NoteToggle::added && score.notes[0].pad == "kick" && score.notes[1].tick == 480);    // 틱 순
        CHECK (hvd::toggleNoteAt (score, 480, 1, 0.3f) == NoteToggle::added && score.notes[2].pad == "snare" && score.notes[2].flags == ScoreNote::ghost);
        CHECK (hvd::toggleNoteAt (score, 480, 0) == NoteToggle::none && hvd::toggleNoteAt (score, -240, 5) == NoteToggle::none && score.notes.size() == 3);

        // 그 자리의 어느 소리든 다시 누르면 빠진다
        score.notes[1].pad = "hihat_open";
        CHECK (hvd::findNoteAtStep (score, 480, 5) == 1 && hvd::findNote (score, 480, "hihat_closed") == -1 && hvd::findNote (score, 480, "hihat_open") == 1);
        CHECK (hvd::toggleNoteAt (score, 480, 5) == NoteToggle::removed && score.notes.size() == 2 && hvd::findNoteAtStep (score, 480, 5) == -1);
    }

    // 같은 자리의 다른 소리로: 하이햇 닫힘 → 반열림 → 열림 → 닫힘, 거꾸로도. 소리가 하나뿐인 자리는 못 바꾼다.
    {
        hvd::Score score;
        hvd::toggleNoteAt (score, 0, 5);
        hvd::toggleNoteAt (score, 0, -3);

        auto hat = hvd::findNote (score, 0, "hihat_closed");
        hat = hvd::cycleNotePad (score, hat, 1);
        CHECK (hat >= 0 && score.notes[static_cast<std::size_t> (hat)].pad == "hihat_half");
        hat = hvd::cycleNotePad (score, hat, 1);
        CHECK (hat >= 0 && score.notes[static_cast<std::size_t> (hat)].pad == "hihat_open");
        hat = hvd::cycleNotePad (score, hat, 1);
        CHECK (hat >= 0 && score.notes[static_cast<std::size_t> (hat)].pad == "hihat_closed");
        hat = hvd::cycleNotePad (score, hat, -1);
        CHECK (hat >= 0 && score.notes[static_cast<std::size_t> (hat)].pad == "hihat_open");

        CHECK (hvd::cycleNotePad (score, hvd::findNote (score, 0, "kick"), 1) == -1 && hvd::cycleNotePad (score, 99, 1) == -1);

        // 그 칸에 이미 있는 소리는 건너뛴다: 스네어와 사이드스틱이 함께 있으면 스네어는 림샷으로만 간다
        hvd::toggleNoteAt (score, 0, 1);
        score.notes.push_back ({ 0, "sidestick", 0.9f, 0, {} });
        score.sortNotes();
        auto snare = hvd::cycleNotePad (score, hvd::findNote (score, 0, "snare"), 1);
        CHECK (snare >= 0 && score.notes[static_cast<std::size_t> (snare)].pad == "snare_rim");
        snare = hvd::cycleNotePad (score, snare, 1);
        CHECK (snare >= 0 && score.notes[static_cast<std::size_t> (snare)].pad == "snare" && hvd::findNote (score, 0, "sidestick") >= 0);

        // 목록에 없는 패드(킷에만 있는 것)는 그 자리의 첫 소리로 간다
        score.notes.push_back ({ 960, "hihat_sizzle", 0.9f, 0, {} });
        score.sortNotes();
        const auto other = hvd::cycleNotePad (score, hvd::findNote (score, 960, "hihat_sizzle"), 1);
        CHECK (other >= 0 && score.notes[static_cast<std::size_t> (other)].pad == "hihat_closed");
    }

    // 세기 표시: 보통 → 악센트 → 고스트 → 보통
    {
        hvd::Score score;
        score.notes.push_back ({ 0, "snare", 0.9f, ScoreNote::uncertain, {} });
        hvd::cycleNoteDynamics (score, 0);
        CHECK (score.notes[0].flags == (ScoreNote::uncertain | ScoreNote::accent) && isNear (score.notes[0].velocity, 1.0f));
        hvd::cycleNoteDynamics (score, 0);
        CHECK (score.notes[0].flags == (ScoreNote::uncertain | ScoreNote::ghost) && isNear (score.notes[0].velocity, 0.35f));
        hvd::cycleNoteDynamics (score, 0);
        CHECK (score.notes[0].flags == ScoreNote::uncertain && isNear (score.notes[0].velocity, 0.9f));
        hvd::cycleNoteDynamics (score, 5);    // 없는 번호는 아무 일도 없다
        CHECK (score.notes.size() == 1);
    }

    // 옮기기: 옆 칸으로. 옮기면 애매한 음표가 아니다. 같은 패드가 있는 칸과 첫 마디 앞으로는 못 옮긴다.
    {
        hvd::Score score;
        score.notes.push_back ({ 240, "snare", 0.9f, ScoreNote::uncertain, {} });
        score.notes.push_back ({ 480, "snare", 0.9f, 0, {} });
        score.notes.push_back ({ 480, "kick", 1.0f, 0, {} });
        score.sortNotes();

        CHECK (hvd::moveNote (score, hvd::findNote (score, 240, "snare"), 480) == -1);
        const auto moved = hvd::moveNote (score, hvd::findNote (score, 240, "snare"), 0);
        CHECK (moved == 0 && score.notes[0].tick == 0 && score.notes[0].flags == 0);
        CHECK (hvd::moveNote (score, 0, -240) == -1 && hvd::moveNote (score, 0, 0) == -1 && hvd::moveNote (score, 9, 0) == -1);

        // 킥은 스네어가 있는 칸으로 갈 수 있다 (패드가 다르다)
        CHECK (hvd::moveNote (score, hvd::findNote (score, 480, "kick"), 0) >= 0 && hvd::findNote (score, 0, "kick") >= 0);
    }

    // 마디: 복사, 비우기, 붙이기, 되풀이
    {
        hvd::Score score;
        score.numBars = 4;

        for (const auto tick : { 0, 960, 1920, 2880 })
            score.notes.push_back ({ tick, "kick", 1.0f, 0, {} });                    // 마디 0

        score.notes.push_back ({ 3840 + 480, "snare", 0.9f, ScoreNote::accent, { { 30.0f, 0.5f } } });    // 마디 1
        score.notes.push_back ({ 3840 * 2, "crash1", 1.0f, 0, {} });                  // 마디 2
        score.sortNotes();

        const auto clip = hvd::copyBars (score, 0, 2);
        CHECK (clip.numBars == 2 && clip.notes.size() == 5 && clip.notes[4].tick == 3840 + 480 && clip.notes[4].extras.size() == 1 && ! clip.isEmpty());
        CHECK (hvd::copyBars (score, 1, 1).notes.size() == 1 && hvd::copyBars (score, 1, 1).notes[0].tick == 480);
        CHECK (hvd::copyBars (score, 7, 2).notes.empty() && hvd::copyBars (score, 0, 0).isEmpty());

        // 붙이기: 그 자리의 마디들을 비우고 넣는다. 악보가 그만큼 길어진다.
        auto pasted = score;
        hvd::pasteBars (pasted, 2, clip);
        CHECK (pasted.notes.size() == 10 && hvd::findNote (pasted, 3840 * 2, "crash1") == -1 && hvd::findNote (pasted, 3840 * 2, "kick") >= 0
                   && hvd::findNote (pasted, 3840 * 3 + 480, "snare") >= 0 && pasted.numBars == 4);

        hvd::pasteBars (pasted, 4, clip, 2);
        CHECK (pasted.notes.size() == 20 && pasted.numBars == 8 && pasted.barCount() == 8 && hvd::findNote (pasted, 3840 * 7 + 480, "snare") >= 0);

        // 빈 묶음, 0번, 음수 마디는 아무 일도 없다
        auto same = pasted;
        hvd::pasteBars (same, 0, hvd::ScoreClip());
        hvd::pasteBars (same, 0, clip, 0);
        hvd::pasteBars (same, -1, clip);
        CHECK (same.notes.size() == pasted.notes.size());

        // 비우기: 마디는 남는다
        CHECK (hvd::clearBars (pasted, 0, 1) == 4 && pasted.notes.size() == 16 && pasted.numBars == 8 && hvd::clearBars (pasted, 0, 1) == 0);

        // 되풀이: 첫 마디를 뒤로 세 번. 뒤에 있던 스네어와 크래시는 덮인다.
        auto repeated = score;
        hvd::repeatBars (repeated, 0, 1, 3);
        CHECK (repeated.notes.size() == 16 && hvd::findNote (repeated, 3840 + 480, "snare") == -1 && hvd::findNote (repeated, 3840 * 3 + 2880, "kick") >= 0
                   && repeated.numBars == 4);

        // 줄 세워져 있다
        auto sorted = true;

        for (std::size_t i = 1; i < repeated.notes.size(); ++i)
            sorted = sorted && repeated.notes[i - 1].tick <= repeated.notes[i].tick;

        CHECK (sorted);
    }
}

void testScoreMarks()
{
    using hvd::NoteDynamics;
    using hvd::NoteGrace;
    using hvd::NoteRoll;
    using hvd::ScoreNote;

    // 소리를 바로 고르고, 세기 표시·꾸밈·나눠 치기를 바로 정한다
    {
        hvd::Score score;
        score.notes.push_back ({ 0, "snare", 0.9f, 0, {} });
        score.notes.push_back ({ 0, "sidestick", 0.9f, 0, {} });
        score.notes.push_back ({ 480, "snare", 1.0f, 0, { { 60.0f, 0.5f }, { 120.0f, 0.5f } } });
        score.sortNotes();

        // 그 칸에 이미 있는 소리로는 못 바꾼다
        CHECK (hvd::setNotePad (score, hvd::findNote (score, 0, "snare"), "sidestick") == -1);
        const auto rim = hvd::setNotePad (score, hvd::findNote (score, 0, "snare"), "snare_rim");
        CHECK (rim >= 0 && score.notes[static_cast<std::size_t> (rim)].pad == "snare_rim" && hvd::findNote (score, 0, "snare") == -1);
        CHECK (hvd::setNotePad (score, rim, "snare_rim") == -1 && hvd::setNotePad (score, 99, "snare") == -1 && hvd::setNotePad (score, rim, "") == -1);

        const auto index = hvd::findNote (score, 480, "snare");
        const auto& note = score.notes[static_cast<std::size_t> (index)];

        hvd::setNoteDynamics (score, index, NoteDynamics::ghost);
        CHECK (hvd::dynamicsOf (note) == NoteDynamics::ghost && isNear (note.velocity, 0.35f) && note.flags == ScoreNote::ghost);
        hvd::setNoteDynamics (score, index, NoteDynamics::accent);
        CHECK (hvd::dynamicsOf (note) == NoteDynamics::accent && isNear (note.velocity, 1.0f) && note.flags == ScoreNote::accent);
        hvd::setNoteDynamics (score, index, NoteDynamics::normal);
        CHECK (hvd::dynamicsOf (note) == NoteDynamics::normal && isNear (note.velocity, 0.9f) && note.flags == 0);

        // 꾸밈: 플램과 드래그는 하나만
        hvd::setNoteGrace (score, index, NoteGrace::flam);
        CHECK (note.flags == ScoreNote::flam && hvd::graceOf (note) == NoteGrace::flam);
        hvd::setNoteGrace (score, index, NoteGrace::drag);
        CHECK (note.flags == ScoreNote::drag && hvd::graceOf (note) == NoteGrace::drag);
        hvd::setNoteGrace (score, index, NoteGrace::none);
        CHECK (note.flags == 0 && hvd::graceOf (note) == NoteGrace::none);

        // 나눠 치기: 받아 적은 뒤따르는 타격이 있으면 "친 그대로"다. 표시를 고르면 그 타격은 지워진다.
        CHECK (hvd::rollOf (note) == NoteRoll::played);
        hvd::setNoteRoll (score, index, NoteRoll::played);
        CHECK (note.extras.size() == 2);
        hvd::setNoteRoll (score, index, NoteRoll::roll);
        CHECK (note.extras.empty() && note.flags == ScoreNote::roll && hvd::rollOf (note) == NoteRoll::roll);
        hvd::setNoteRoll (score, index, NoteRoll::diddle);
        CHECK (note.flags == ScoreNote::diddle && hvd::rollOf (note) == NoteRoll::diddle);
        hvd::setNoteRoll (score, index, NoteRoll::none);
        CHECK (note.flags == 0 && hvd::rollOf (note) == NoteRoll::none);

        // 표시끼리는 서로 건드리지 않는다
        hvd::setNoteDynamics (score, index, NoteDynamics::accent);
        hvd::setNoteGrace (score, index, NoteGrace::flam);
        hvd::setNoteRoll (score, index, NoteRoll::roll);
        CHECK (note.flags == (ScoreNote::accent | ScoreNote::flam | ScoreNote::roll));

        hvd::setNoteDynamics (score, 99, NoteDynamics::accent);    // 없는 번호는 아무 일도 없다
        hvd::setNoteGrace (score, -1, NoteGrace::flam);
        hvd::setNoteRoll (score, 99, NoteRoll::roll);
        CHECK (score.notes.size() == 3);
    }

    // 음표가 내는 타격: 플램, 드래그, 더블, 롤, 악센트
    {
        hvd::Score score;
        score.tempo = hvd::TempoMap (120.0, 2.0);    // 박 0.5초. 곡의 2초가 첫 박
        score.notes.push_back ({ 0, "snare", 0.8f, ScoreNote::flam, {} });
        score.notes.push_back ({ 960, "snare", 0.8f, ScoreNote::drag, {} });
        score.notes.push_back ({ 1920, "snare", 0.8f, ScoreNote::diddle, {} });
        score.notes.push_back ({ 2880, "snare", 0.8f, static_cast<std::uint8_t> (ScoreNote::roll | ScoreNote::accent), {} });

        const auto strokes = hvd::strokesOf (score);
        CHECK (strokes.size() == 15);

        // 플램: 30ms 앞에 0.4배의 꾸밈음
        CHECK (std::abs (strokes[0].seconds - 1.97) < 1.0e-9 && isNear (strokes[0].velocity, 0.32f) && strokes[0].grace && strokes[0].note == 0);
        CHECK (std::abs (strokes[1].seconds - 2.0) < 1.0e-9 && isNear (strokes[1].velocity, 0.8f) && ! strokes[1].grace);

        // 드래그: 70ms와 35ms 앞에 0.35배의 꾸밈음 둘
        CHECK (std::abs (strokes[2].seconds - 2.43) < 1.0e-9 && std::abs (strokes[3].seconds - 2.465) < 1.0e-9 && isNear (strokes[2].velocity, 0.28f)
                   && strokes[2].grace && strokes[3].grace && std::abs (strokes[4].seconds - 2.5) < 1.0e-9 && strokes[4].note == 1);

        // 더블: 4분음표면 반 박 뒤에 한 번 더 (0.9배)
        CHECK (std::abs (strokes[5].seconds - 3.0) < 1.0e-9 && std::abs (strokes[6].seconds - 3.25) < 1.0e-9 && isNear (strokes[6].velocity, 0.72f));

        // 롤: 4분음표(0.5초)를 여덟 번으로 (62.5ms). 악센트는 1.3배라 1을 넘는다.
        auto even = true;

        for (std::size_t i = 7; i < 15; ++i)
            even = even && std::abs (strokes[i].seconds - (3.5 + 0.0625 * static_cast<double> (i - 7))) < 1.0e-9 && strokes[i].note == 3;

        CHECK (even && isNear (strokes[7].velocity, 1.04f) && isNear (strokes[8].velocity, 0.8f * 0.85f * 1.3f) && isNear (strokes[14].velocity, 0.884f));

        // 롤의 길이는 다음 음표까지다: 반 박 뒤에 하이햇이 있으면 반 박(0.25초)을 넷으로
        score.notes.push_back ({ 3360, "hihat_closed", 0.9f, 0, {} });
        score.sortNotes();
        const auto shorter = hvd::strokesOf (score);
        CHECK (shorter.size() == 12 && std::abs (shorter[10].seconds - 3.6875) < 1.0e-9 && shorter[11].note == hvd::findNote (score, 3360, "hihat_closed"));

        // 받아 적은 뒤따르는 타격이 있으면 표시 대신 그것을 친 그대로 낸다
        hvd::Score played;
        played.notes.push_back ({ 0, "snare", 1.0f, ScoreNote::roll, { { 40.0f, 0.5f } } });
        const auto kept = hvd::strokesOf (played);
        CHECK (kept.size() == 2 && std::abs (kept[1].seconds - 0.04) < 1.0e-9 && isNear (kept[1].velocity, 0.5f));

        // 빠른 곡의 짧은 음표에 단 롤도 적어도 두 번 친다. 길이는 박의 끝을 넘지 않는다.
        hvd::Score fast;
        fast.tempo = hvd::TempoMap (170.0, 0.0);
        fast.notes.push_back ({ 720, "snare", 1.0f, ScoreNote::roll, {} });
        fast.notes.push_back ({ 1920, "kick", 1.0f, 0, {} });
        const auto two = hvd::strokesOf (fast);
        const auto cell = 60.0 / 170.0 / 4.0;
        CHECK (two.size() == 3 && std::abs (two[1].seconds - two[0].seconds - cell / 2.0) < 1.0e-9);
        CHECK (hvd::rollStrokesFor (0.5) == 8 && hvd::rollStrokesFor (0.01) == 2 && hvd::rollStrokesFor (100.0) == 48);
        CHECK (hvd::drawnLengthOf (720, { 720, 1920 }) == 240 && hvd::drawnLengthOf (0, { 0, 480, 480 }) == 480 && hvd::drawnLengthOf (-240, { -240 }) == 240);
    }

    // 크레센도와 디크레센도: 세기에 곱하는 배율
    {
        hvd::Score score;
        CHECK (isNear (hvd::hairpinGainAt (score, 0.0), 1.0f));
        CHECK (hvd::addHairpin (score, 0, 3840, true) && hvd::addHairpin (score, 3840, 7680, false) && score.hairpins.size() == 2);

        // 크레센도는 0.35배에서 시작해 끝에서 제 세기가 된다 (dB로 곧게: 가운데가 √0.35)
        CHECK (isNear (hvd::hairpinGainAt (score, 0.0), 0.35f) && isNear (hvd::hairpinGainAt (score, 1920.0), std::sqrt (0.35f), 1.0e-4f)
                   && isNear (hvd::hairpinGainAt (score, -1.0), 1.0f));

        // 디크레센도는 제 세기에서 시작해 0.35배로 간다. 끝난 뒤는 다시 제 세기다.
        CHECK (isNear (hvd::hairpinGainAt (score, 3840.0), 1.0f) && isNear (hvd::hairpinGainAt (score, 5760.0), std::sqrt (0.35f), 1.0e-4f)
                   && hvd::hairpinGainAt (score, 7679.0) < 0.36f && isNear (hvd::hairpinGainAt (score, 7680.0), 1.0f));

        // 타격마다 그 자리의 배율이 곱해진다. 롤은 한 타씩 커진다.
        score.notes.push_back ({ 1920, "snare", 1.0f, 0, {} });
        score.notes.push_back ({ 2880, "snare", 1.0f, ScoreNote::roll, {} });
        const auto strokes = hvd::strokesOf (score);
        auto rising = strokes.size() == 9 && isNear (strokes[0].velocity, std::sqrt (0.35f), 1.0e-4f);

        for (std::size_t i = 3; i < strokes.size(); ++i)
            rising = rising && strokes[i].velocity > strokes[i - 1].velocity;

        CHECK (rising);
    }

    // 쐐기 놓기: 겹치면 걸친 쪽이 잘리고, 너무 짧은 것은 두지 않는다
    {
        hvd::Score score;
        hvd::addHairpin (score, 0, 3840, true);
        hvd::addHairpin (score, 1920, 5760, false);
        CHECK (score.hairpins.size() == 2 && score.hairpins[0].from == 0 && score.hairpins[0].to == 1920 && score.hairpins[0].louder
                   && score.hairpins[1].from == 1920 && score.hairpins[1].to == 5760 && ! score.hairpins[1].louder);

        // 가운데에 놓으면 양쪽 조각이 남는다
        hvd::addHairpin (score, 960, 1200, false);
        CHECK (score.hairpins.size() == 4 && score.hairpins[0].to == 960 && score.hairpins[1].from == 960 && score.hairpins[1].to == 1200
                   && score.hairpins[2].from == 1200 && score.hairpins[2].to == 1920 && score.hairpins[2].louder);

        CHECK (! hvd::addHairpin (score, 0, 120, true) && ! hvd::addHairpin (score, -960, 960, true) && ! hvd::addHairpin (score, 960, 960, true)
                   && score.hairpins.size() == 4);
        CHECK (hvd::findHairpinAt (score, 1000) == 1 && hvd::findHairpinAt (score, 1200) == 2 && hvd::findHairpinAt (score, 5760) == -1
                   && hvd::findHairpinAt (score, -5) == -1);

        hvd::removeHairpin (score, 1);
        hvd::removeHairpin (score, 9);
        CHECK (score.hairpins.size() == 3 && hvd::findHairpinAt (score, 1000) == -1);

        // 잘라 내고 남은 조각이 16분음표 하나보다 짧으면 없앤다
        hvd::Score other;
        hvd::addHairpin (other, 0, 1000, true);
        hvd::cutHairpins (other, 120, 1000);
        CHECK (other.hairpins.empty());
    }

    // 마디를 복사하고 비우면 쐐기도 따라간다. 박 격자를 고쳐도 음표와 같은 자리에 남는다.
    {
        hvd::Score score;
        score.numBars = 4;
        score.notes.push_back ({ 3840, "snare", 0.9f, 0, {} });
        hvd::addHairpin (score, 1920, 5760, true);    // 첫 마디의 뒤 절반부터 둘째 마디의 앞 절반까지

        const auto clip = hvd::copyBars (score, 1, 1);
        CHECK (clip.hairpins.size() == 1 && clip.hairpins[0].from == 0 && clip.hairpins[0].to == 1920 && clip.hairpins[0].louder);

        auto pasted = score;
        hvd::pasteBars (pasted, 2, clip);
        CHECK (pasted.hairpins.size() == 2 && pasted.hairpins[1].from == 7680 && pasted.hairpins[1].to == 9600);

        auto cleared = score;
        hvd::clearBars (cleared, 0, 1);
        CHECK (cleared.hairpins.size() == 1 && cleared.hairpins[0].from == 3840 && cleared.hairpins[0].to == 5760 && cleared.notes.size() == 1);

        auto doubled = score;
        hvd::scaleTempo (doubled, 2.0);
        CHECK (doubled.hairpins[0].from == 3840 && doubled.hairpins[0].to == 11520);

        auto shifted = score;
        hvd::shiftBarLines (shifted, 1);    // 지금의 둘째 박이 첫 박이 된다: 모두 한 박 앞으로
        CHECK (shifted.hairpins[0].from == 960 && shifted.hairpins[0].to == 4800 && shifted.notes[0].tick == 2880);
    }

    // 마디 넣기와 빼기: 뒤의 음표·쐐기·이름표·템포 바뀜이 함께 옮겨 간다
    {
        hvd::Score score;
        score.tempo = hvd::TempoMap (120.0, 1.0);
        score.numBars = 4;
        score.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
        score.notes.push_back ({ 3840, "snare", 1.0f, 0, {} });
        score.notes.push_back ({ 7680, "crash1", 1.0f, 0, {} });
        score.marks = { { 1, "A" }, { 2, "B" } };
        hvd::setTempoFromBar (score, 2, 60.0);    // 셋째 마디부터 60 BPM (박 8, 5초)
        hvd::addHairpin (score, 3840, 7680, true);
        const auto original = score;

        hvd::insertBars (score, 1, 2);
        CHECK (score.barCount() == 6 && score.numBars == 6 && hvd::findNote (score, 0, "kick") >= 0 && hvd::findNote (score, 11520, "snare") >= 0
                   && hvd::findNote (score, 15360, "crash1") >= 0);
        CHECK (score.marks.size() == 2 && score.marks[0].bar == 3 && score.marks[1].bar == 4);
        CHECK (score.hairpins.size() == 1 && score.hairpins[0].from == 11520 && score.hairpins[0].to == 15360);

        // 템포 바뀜은 그 마디를 따라간다: 다섯째 마디(박 16)가 9초에서 60 BPM으로
        const auto& anchors = score.tempo.getAnchors();
        CHECK (anchors.size() == 2 && std::abs (anchors[1].beat - 16.0) < 1.0e-9 && std::abs (anchors[1].seconds - 9.0) < 1.0e-9
                   && std::abs (anchors[1].bpm - 60.0) < 1.0e-9 && std::abs (score.secondsOfTick (15360.0) - 9.0) < 1.0e-9);

        // 넣은 마디를 다시 빼면 처음과 같다
        hvd::removeBars (score, 1, 2);
        const auto& back = score.tempo.getAnchors();
        CHECK (score.numBars == 4 && score.notes.size() == 3 && hvd::findNote (score, 3840, "snare") >= 0 && hvd::findNote (score, 7680, "crash1") >= 0
                   && score.marks[0].bar == 1 && score.marks[1].bar == 2 && score.hairpins[0].from == 3840 && score.hairpins[0].to == 7680);
        CHECK (back.size() == 2 && std::abs (back[1].beat - 8.0) < 1.0e-9 && std::abs (back[1].seconds - original.tempo.getAnchors()[1].seconds) < 1.0e-9);

        // 빼는 마디 안의 것은 없어지고, 그 안에서 바뀐 템포는 그 자리부터 이어진다
        hvd::removeBars (score, 1, 2);
        const auto& joined = score.tempo.getAnchors();
        CHECK (score.numBars == 2 && score.notes.size() == 1 && score.marks.empty() && score.hairpins.empty());
        CHECK (joined.size() == 2 && std::abs (joined[1].beat - 4.0) < 1.0e-9 && std::abs (joined[1].seconds - 3.0) < 1.0e-9
                   && std::abs (joined[1].bpm - 60.0) < 1.0e-9);

        // 넣는 자리를 걸친 쐐기는 그만큼 길어진다
        auto across = original;
        across.hairpins.clear();
        hvd::addHairpin (across, 1920, 5760, false);
        hvd::insertBars (across, 1, 1);
        CHECK (across.hairpins[0].from == 1920 && across.hairpins[0].to == 9600 && ! across.hairpins[0].louder);

        // 맨 앞에 넣어도 악보의 처음(첫 기준점)은 제자리다: 음표가 한 마디 뒤에서 울린다
        auto front = original;
        hvd::insertBars (front, 0, 1);
        CHECK (hvd::findNote (front, 3840, "kick") >= 0 && std::abs (front.secondsOfTick (0.0) - 1.0) < 1.0e-9
                   && std::abs (front.secondsOfTick (3840.0) - 3.0) < 1.0e-9 && front.numBars == 5);

        // 마디가 하나는 남는다. 없는 마디나 0개는 아무 일도 없다.
        auto none = original;
        hvd::removeBars (none, 9, 1);
        hvd::removeBars (none, 0, 0);
        hvd::insertBars (none, -1, 1);
        hvd::insertBars (none, 0, 0);
        CHECK (none.numBars == 4 && none.notes.size() == 3);
        hvd::removeBars (none, 0, 99);
        CHECK (none.barCount() == 1 && none.notes.empty() && none.tempo.getAnchors().size() == 1
                   && std::abs (none.tempo.getAnchors()[0].bpm - 60.0) < 1.0e-9);
    }

    // 애매한 음표를 차례로 찾고, 이 칸이 맞다고 못박는다
    {
        hvd::Score score;
        score.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
        score.notes.push_back ({ 240, "snare", 0.9f, ScoreNote::uncertain, {} });
        score.notes.push_back ({ 480, "snare", 0.9f, static_cast<std::uint8_t> (ScoreNote::uncertain | ScoreNote::ghost), {} });
        score.notes.push_back ({ 960, "kick", 1.0f, 0, {} });
        CHECK (hvd::nextUncertainNote (score, -1) == 1 && hvd::nextUncertainNote (score, 1) == 2 && hvd::nextUncertainNote (score, 2) == 1
                   && hvd::nextUncertainNote (score, 99) == 1);

        hvd::confirmNote (score, 2);
        hvd::confirmNote (score, 99);
        CHECK (score.notes[2].flags == ScoreNote::ghost && hvd::nextUncertainNote (score, 1) == 1);
        hvd::confirmNote (score, 1);
        CHECK (hvd::nextUncertainNote (score, -1) == -1 && hvd::nextUncertainNote (hvd::Score(), -1) == -1);
    }

    // 구간 건너뛰기: 이름표가 달린 마디로. 가운데에 있으면 그 구간의 처음으로, 처음이면 앞 구간으로. 이름표가 없으면 네 마디씩.
    {
        hvd::Score score;
        score.numBars = 24;
        score.marks = { { 4, "A" }, { 12, "B" }, { 20, "C" } };
        CHECK (hvd::sectionBarFrom (score, 0, 1) == 4 && hvd::sectionBarFrom (score, 4, 1) == 12 && hvd::sectionBarFrom (score, 13, 1) == 20
                   && hvd::sectionBarFrom (score, 20, 1) == 20 && hvd::sectionBarFrom (score, 23, 1) == 23);
        CHECK (hvd::sectionBarFrom (score, 14, -1) == 12 && hvd::sectionBarFrom (score, 12, -1) == 4 && hvd::sectionBarFrom (score, 4, -1) == 0
                   && hvd::sectionBarFrom (score, 2, -1) == 0 && hvd::sectionBarFrom (score, 7, 0) == 7 && hvd::sectionBarFrom (score, 99, -1) == 20);

        score.marks.clear();
        CHECK (hvd::sectionBarFrom (score, 0, 1) == 4 && hvd::sectionBarFrom (score, 5, 1) == 8 && hvd::sectionBarFrom (score, 21, 1) == 21
                   && hvd::sectionBarFrom (score, 5, -1) == 4 && hvd::sectionBarFrom (score, 4, -1) == 0 && hvd::sectionBarFrom (score, 0, -1) == 0);
    }

    // 조판: 드래그는 꾸밈음 둘, 사선은 더블이 하나·롤이 셋. 받아 적은 뒤따르는 타격이 있으면 그 수로 정한다.
    {
        hvd::Score score;
        score.notes.push_back ({ 0, "snare", 0.9f, ScoreNote::drag, {} });
        score.notes.push_back ({ 960, "snare", 0.9f, ScoreNote::roll, {} });
        score.notes.push_back ({ 1920, "snare", 0.9f, ScoreNote::diddle, {} });
        score.notes.push_back ({ 2880, "snare", 0.9f, static_cast<std::uint8_t> (ScoreNote::flam | ScoreNote::roll), { { 40.0f, 0.5f } } });

        const auto bars = hvd::layoutBars (score, 0, 1);
        const auto& beats = bars[0].beats;
        CHECK (beats[0].chords[0].drag && ! beats[0].chords[0].flam && beats[0].chords[0].slashes == 0);
        CHECK (beats[1].chords[0].slashes == 3 && beats[2].chords[0].slashes == 1 && ! beats[1].chords[0].drag);
        CHECK (beats[3].chords[0].flam && beats[3].chords[0].slashes == 1);
    }
}

void testCompoundMeter()
{
    // 겹박자 (6/8): 박이 점4분음표다. 박을 셋으로 나눈 칸은 8분음표, 여섯으로 나눈 칸은 16분음표이고 잇단음표가 아니다.
    hvd::Score score;
    hvd::setTimeSignature (score, 2, true);
    CHECK (score.compound && score.beatsPerBar() == 2 && score.signatureTop() == 6 && score.signatureBottom() == 8 && score.ticksPerBar() == 1920);

    // 첫 박에 8분음표 셋, 둘째 박에 점4분음표 하나. 둘째 마디는 비어 있다.
    score.notes.push_back ({ 0, "hihat_closed", 0.9f, 0, {} });
    score.notes.push_back ({ 320, "hihat_closed", 0.9f, 0, {} });
    score.notes.push_back ({ 640, "hihat_closed", 0.9f, 0, {} });
    score.notes.push_back ({ 960, "snare", 0.9f, 0, {} });

    {
        const auto bars = hvd::layoutBars (score, 0, 2);
        const auto& first = bars[0].beats[0];
        const auto& second = bars[0].beats[1];
        CHECK (bars[0].beats.size() == 2 && first.division == 3 && first.tuplet == 0 && ! first.isTuplet() && first.chords.size() == 3);
        CHECK (first.chords[0].beams == 1 && ! first.chords[0].dotted && first.chords[2].beams == 1 && first.rests.empty());
        CHECK (second.division == 3 && second.chords.size() == 1 && second.chords[0].beams == 0 && second.chords[0].dotted && second.chords[0].length == 3);

        // 빈 박은 점4분쉼표 하나
        CHECK (bars[1].beats.size() == 2 && bars[1].beats[0].rests.size() == 1 && bars[1].beats[0].rests[0].beams == 0
                   && bars[1].beats[0].rests[0].dotted && bars[1].beats[0].chords.empty());
    }

    const auto beatOf = [] (std::initializer_list<int> ticks, bool compound)
    {
        hvd::Score one;
        one.compound = compound;

        for (const auto tick : ticks)
            one.notes.push_back ({ tick, "snare", 0.9f, 0, {} });

        return hvd::layoutBars (one, 0, 1)[0].beats[0];
    };

    // 16분음표 둘과 그 뒤: 여섯 칸. 16분(꼬리 둘) 둘에 4분음표 하나.
    {
        const auto beat = beatOf ({ 0, 160, 320 }, true);
        CHECK (beat.division == 6 && beat.tuplet == 0 && beat.chords.size() == 3 && beat.chords[0].beams == 2 && beat.chords[1].beams == 2
                   && beat.chords[2].beams == 0 && ! beat.chords[2].dotted && beat.chords[2].length == 4);
    }

    // 박을 둘로 나눈 자리(0, 480)는 점8분음표 둘이다 (잇단음표로 적지 않는다).
    {
        const auto beat = beatOf ({ 0, 480 }, true);
        CHECK (beat.division == 6 && beat.tuplet == 0 && beat.chords.size() == 2 && beat.chords[0].beams == 1 && beat.chords[0].dotted
                   && beat.chords[1].beams == 1 && beat.chords[1].dotted && beat.chords[1].slot == 3);
    }

    // 박을 넷으로 나눈 자리(240)는 넷잇단이다.
    {
        const auto beat = beatOf ({ 0, 240 }, true);
        CHECK (beat.division == 4 && beat.tuplet == 4 && beat.isTuplet());
    }

    // 쉼표: 셋째 칸에서 시작하면 4분쉼표 하나, 둘째 칸에서 시작하면 8분쉼표 하나.
    {
        const auto late = beatOf ({ 640 }, true);
        CHECK (late.division == 3 && late.rests.size() == 1 && late.rests[0].beams == 0 && ! late.rests[0].dotted && late.chords[0].beams == 1);
        const auto middle = beatOf ({ 320 }, true);
        CHECK (middle.rests.size() == 1 && middle.rests[0].beams == 1 && middle.chords[0].beams == 0 && middle.chords[0].length == 2);
    }

    // 어느 칸에도 안 놓이는 자리는 가장 가까운 16분음표 칸(여섯 칸)으로 옮겨 그린다.
    {
        const auto beat = beatOf ({ 0, 500 }, true);
        CHECK (beat.division == 6 && beat.chords.size() == 2 && beat.chords[1].slot == 3);
    }

    // 홑박자는 그대로다: 셋·여섯으로 나눈 박이 잇단음표고, 빈 박은 4분쉼표.
    {
        CHECK (beatOf ({ 0, 320, 640 }, false).tuplet == 3 && beatOf ({ 0, 160 }, false).tuplet == 6 && beatOf ({ 0, 240 }, false).tuplet == 0
                   && beatOf ({ 0, 120 }, false).tuplet == 0 && beatOf ({ 0, 120 }, false).division == 8);
        hvd::Score empty;
        const auto rest = hvd::layoutBars (empty, 0, 1)[0].beats[0];
        CHECK (rest.division == 4 && rest.rests.size() == 1 && ! rest.rests[0].dotted);
    }

    // 박자표를 홑박자로 되돌리면 그리는 법만 돌아온다 (틱은 그대로다).
    hvd::setTimeSignature (score, 4, false);
    CHECK (! score.compound && score.signatureTop() == 4 && score.signatureBottom() == 4 && score.notes[1].tick == 320);
}

} // namespace coretests
