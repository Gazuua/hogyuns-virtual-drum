#include "ScoreDemo.h"

#include "core/ScoreEdit.h"

hvd::Score makeDemoScore (const juce::File& song)
{
    using Note = hvd::ScoreNote;
    constexpr int bar = 4 * hvd::ticksPerBeat, beat = hvd::ticksPerBeat, eighth = beat / 2, sixteenth = beat / 4;

    hvd::Score score;
    score.name = "데모 악보";
    score.tempo = hvd::TempoMap (120.0, 2.0);

    if (song.existsAsFile())
    {
        score.songFile = song.getFullPathName().toStdString();
        score.songSize = song.getSize();
    }

    const auto add = [&score] (int barIndex, int tick, const char* pad, float velocity = 0.9f, std::uint8_t flags = 0, int extras = 0)
    {
        Note note;
        note.tick = static_cast<std::int64_t> (barIndex) * bar + tick;
        note.pad = pad;
        note.velocity = velocity;
        note.flags = flags;

        for (int i = 0; i < extras; ++i)
            note.extras.push_back ({ 40.0f * static_cast<float> (i + 1), velocity * 0.7f });

        score.notes.push_back (std::move (note));
    };

    for (int b = 0; b < 48; ++b)
    {
        const auto section = b / 8;
        const auto fill = b % 8 == 7;
        const auto beats = fill ? 2 : 4;    // 필인 마디는 뒤의 두 박을 필인에 쓴다

        if (b % 8 == 0)
            add (b, 0, b % 16 == 0 ? "crash1" : "crash2", 1.0f, Note::accent);

        // 구간마다 다른 탈것
        for (int i = 0; i < beats * 4; ++i)
        {
            const auto tick = i * sixteenth;
            const auto onEighth = i % 2 == 0;
            const auto onBeat = i % 4 == 0;

            switch (section)
            {
                case 0: case 4:    // 닫힌 하이햇 8분음표, 박마다 악센트
                    if (onEighth && ! (b % 8 == 0 && i == 0))
                        add (b, tick, "hihat_closed", onBeat ? 0.95f : 0.7f, onBeat ? Note::accent : std::uint8_t { 0 });
                    break;

                case 1:            // 닫힌 하이햇 16분음표, 넷째 박의 "앤"에 열림
                    if (! (b % 8 == 0 && i == 0))
                        add (b, tick, i == 14 ? "hihat_open" : "hihat_closed", onEighth ? 0.9f : 0.6f);
                    break;

                case 2: case 5:    // 라이드: 박에 벨, 사이에 보
                    if (onEighth && ! (b % 8 == 0 && i == 0))
                        add (b, tick, onBeat ? "ride_bell" : "ride", 0.85f);

                    if (i == 4 || i == 12)
                        add (b, tick, "hihat_pedal", 0.7f);
                    break;

                default:           // 반열림 하이햇 8분음표
                    if (onEighth && ! (b % 8 == 0 && i == 0))
                        add (b, tick, "hihat_half", 0.85f);
                    break;
            }
        }

        // 킥과 스네어
        add (b, 0, "kick", 1.0f);

        if (section == 1 || section == 4)
            add (b, 3 * sixteenth, "kick", 0.9f);

        if (! fill)
        {
            add (b, 2 * beat, "kick", 1.0f);
            add (b, 2 * beat + eighth, "kick", 0.9f);
            add (b, 3 * beat, section == 3 ? "sidestick" : (section == 4 ? "snare_rim" : "snare"), 1.0f,
                 section == 4 ? Note::accent : b == 12 ? Note::diddle : std::uint8_t { 0 });
        }

        // 열셋째 마디의 스네어에는 드래그와 더블, 열넷째 마디의 스네어에는 롤
        add (b, beat, section == 3 ? "sidestick" : "snare", 1.0f, b == 12 ? Note::drag : b == 13 ? Note::roll : std::uint8_t { 0 });

        if (section == 0 || section == 4)
            add (b, beat + 3 * sixteenth, "snare", 0.3f, Note::ghost);

        if (! fill)
            continue;

        // 필인: 구간마다 다르게
        const auto at = 2 * beat;

        switch (section)
        {
            case 0: case 4:    // 16분음표로 스네어에서 탐으로
            {
                const char* const pads[] = { "snare", "snare", "tom_high", "tom_high", "tom_mid", "tom_mid", "tom_floor", "tom_low" };

                for (int i = 0; i < 8; ++i)
                    add (b, at + i * sixteenth, pads[i], i % 4 == 0 ? 1.0f : 0.8f, i % 4 == 0 ? Note::accent : std::uint8_t { 0 });

                break;
            }

            case 1:            // 셋잇단: 플램으로 시작해 탐으로
                add (b, at, "snare", 1.0f, Note::flam);
                add (b, at + 320, "snare", 0.8f);
                add (b, at + 640, "snare", 0.8f);
                add (b, at + beat, "tom_high", 0.9f);
                add (b, at + beat + 320, "tom_mid", 0.9f);
                add (b, at + beat + 640, "tom_floor", 0.9f);
                break;

            case 2: case 5:    // 롤과 더블, 끝에 차이나
                add (b, at, "snare", 0.8f, 0, 4);
                add (b, at + eighth, "snare", 0.9f, 0, 1);
                add (b, at + beat, "snare", 1.0f, Note::accent);
                add (b, at + beat, "tom_floor", 1.0f);
                add (b, at + beat + eighth, "china", 1.0f, Note::accent);
                add (b, at + beat + eighth, "kick", 1.0f);
                break;

            default:           // 32분음표, 몇 개는 애매한 음표
                for (int i = 0; i < 8; ++i)
                    add (b, at + beat + i * (sixteenth / 2), i < 4 ? "snare" : "tom_high", 0.8f, i == 3 || i == 6 ? Note::uncertain : std::uint8_t { 0 });

                add (b, at, "snare", 1.0f);
                add (b, at + eighth, "tom_floor", 0.9f);
                add (b, at + eighth + sixteenth, "tom_floor", 0.9f, Note::uncertain);
                break;
        }
    }

    const char* const names[] = { "인트로", "A", "사비", "B", "A", "사비" };

    for (int i = 0; i < 6; ++i)
        score.marks.push_back ({ i * 8, names[i] });

    // 열넷째 마디는 디크레센도, 열다섯째 마디부터 필인의 앞 절반까지는 크레센도
    hvd::addHairpin (score, 13 * bar, 14 * bar, false);
    hvd::addHairpin (score, 14 * bar, 15 * bar + 2 * beat, true);

    score.numBars = 48;
    score.sortNotes();
    return score;
}
