// 자체 검사의 한 부분: 악보 (ScoreCheck.h). 화면을 찍을 때 쓰는 보기 악보도 여기서 만든다.

#include "ScoreCheck.h"

#include <juce_audio_formats/juce_audio_formats.h>

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "BackingLibrary.h"
#include "PlayLog.h"
#include "PlayPage.h"
#include "PracticeLog.h"
#include "ScoreControls.h"
#include "ScoreFile.h"
#include "ScoreImport.h"
#include "ScoreMidi.h"
#include "ScorePage.h"
#include "ScoreSheet.h"
#include "Session.h"
#include "Text.h"
#include "core/ScoreEdit.h"
#include "core/ScorePerform.h"
#include "core/ScoreLayout.h"

namespace
{

bool writeTone (const juce::File& file, double seconds, double frequency)
{
    constexpr double sampleRate = 44100.0;
    const auto frames = static_cast<int> (seconds * sampleRate);
    juce::AudioBuffer<float> buffer (2, frames);

    for (int i = 0; i < frames; ++i)
    {
        const auto value = 0.4f * static_cast<float> (std::sin (6.283185307179586 * frequency * i / sampleRate));
        buffer.setSample (0, i, value);
        buffer.setSample (1, i, value);
    }

    file.deleteFile();
    std::unique_ptr<juce::OutputStream> stream = file.createOutputStream();

    if (stream == nullptr)
        return false;

    juce::WavAudioFormat wav;
    const auto writer = wav.createWriterFor (stream, juce::AudioFormatWriterOptions().withSampleRate (sampleRate)
                                                                                     .withNumChannels (2)
                                                                                     .withBitsPerSample (16));

    return writer != nullptr && writer->writeFromAudioSampleBuffer (buffer, 0, frames);
}

bool sameScore (const hvd::Score& a, const hvd::Score& b)
{
    const auto& anchorsA = a.tempo.getAnchors();
    const auto& anchorsB = b.tempo.getAnchors();

    if (a.name != b.name || a.songFile != b.songFile || a.songSize != b.songSize || std::abs (a.songSeconds - b.songSeconds) > 1.0e-3
        || a.beatsPerBar() != b.beatsPerBar() || a.compound != b.compound || a.barCount() != b.barCount() || anchorsA.size() != anchorsB.size()
        || a.marks.size() != b.marks.size() || a.notes.size() != b.notes.size() || a.hairpins.size() != b.hairpins.size())
        return false;

    for (std::size_t i = 0; i < a.hairpins.size(); ++i)
        if (a.hairpins[i].from != b.hairpins[i].from || a.hairpins[i].to != b.hairpins[i].to || a.hairpins[i].louder != b.hairpins[i].louder)
            return false;

    for (std::size_t i = 0; i < anchorsA.size(); ++i)
        if (std::abs (anchorsA[i].seconds - anchorsB[i].seconds) > 1.0e-6 || std::abs (anchorsA[i].beat - anchorsB[i].beat) > 1.0e-6
            || std::abs (anchorsA[i].bpm - anchorsB[i].bpm) > 1.0e-6)
            return false;

    for (std::size_t i = 0; i < a.marks.size(); ++i)
        if (a.marks[i].bar != b.marks[i].bar || a.marks[i].text != b.marks[i].text)
            return false;

    for (std::size_t i = 0; i < a.notes.size(); ++i)
    {
        const auto& x = a.notes[i];
        const auto& y = b.notes[i];

        if (x.tick != y.tick || x.pad != y.pad || std::abs (x.velocity - y.velocity) > 1.0e-3f || x.flags != y.flags || x.extras.size() != y.extras.size())
            return false;

        for (std::size_t e = 0; e < x.extras.size(); ++e)
            if (std::abs (x.extras[e].afterMs - y.extras[e].afterMs) > 0.06f || std::abs (x.extras[e].velocity - y.extras[e].velocity) > 1.0e-3f)
                return false;
    }

    return true;
}

/** 검사에서 친 것으로 꾸밀 음표 하나. */
struct Planned
{
    std::int64_t tick = 0;
    std::string pad;
    float velocity = 1.0f;
    std::uint8_t flags = 0;
    int extras = 0;
};

/** 악보의 음표 하나하나가 곡의 어느 시각에 울리는지 (틱이 달라져도 이것은 그대로여야 한다). */
std::vector<double> timesOf (const hvd::Score& score)
{
    std::vector<double> times;

    for (const auto& note : score.notes)
        times.push_back (score.secondsOfTick (static_cast<double> (note.tick)));

    return times;
}

bool sameTimes (const std::vector<double>& a, const std::vector<double>& b)
{
    if (a.size() != b.size())
        return false;

    for (std::size_t i = 0; i < a.size(); ++i)
        if (std::abs (a[i] - b[i]) > 1.0e-4)
            return false;

    return true;
}

/** 종이 악보 PDF를 읽어 본 것. ScoreSheet가 적는 꼴만 안다 (PDF를 두루 읽지는 못한다). */
struct SheetPdf
{
    bool wellFormed = false;     // "%PDF-"로 시작해 "%%EOF"로 끝나고, 객체의 자리를 적은 표(xref)가 객체마다 제자리를 가리킨다
    int numObjects = 0;
    int numPages = 0;            // 쪽 묶음에 적힌 쪽 수
    int numImages = 0;
    int width = 0, height = 0;   // 첫 그림의 크기
    int channels = 0;            // 1(DeviceGray) 또는 3(DeviceRGB)
    juce::int64 unpacked = 0;    // 첫 그림의 화소를 풀었을 때의 바이트 수
};

SheetPdf readSheetPdf (const juce::File& file)
{
    SheetPdf pdf;
    juce::MemoryBlock block;

    if (! file.loadFileAsData (block))
        return pdf;

    const std::string data (static_cast<const char*> (block.getData()), block.getSize());

    const auto isAt = [&data] (long long at, const std::string& text)
    {
        return at >= 0 && static_cast<std::size_t> (at) + text.size() <= data.size() && data.compare (static_cast<std::size_t> (at), text.size(), text) == 0;
    };

    const auto numberAfter = [&data] (const std::string& key, std::size_t from) -> long long
    {
        const auto at = data.find (key, from);
        return at == std::string::npos ? -1 : std::atoll (data.c_str() + at + key.size());
    };

    // 꼬리말의 startxref가 표의 자리다. 표의 한 줄은 20바이트이고 맨 앞 열 자리가 그 객체의 자리다.
    const auto tableAt = data.rfind ("startxref\n") != std::string::npos ? numberAfter ("startxref\n", data.rfind ("startxref\n")) : -1;
    pdf.wellFormed = isAt (0, "%PDF-") && isAt (static_cast<long long> (data.size()) - 6, "%%EOF\n") && isAt (tableAt, "xref\n0 ");

    if (pdf.wellFormed)
    {
        const auto count = static_cast<int> (numberAfter ("xref\n0 ", static_cast<std::size_t> (tableAt)));
        const auto entries = static_cast<long long> (data.find ('\n', static_cast<std::size_t> (tableAt) + 5)) + 1;
        pdf.numObjects = count - 1;
        pdf.wellFormed = count > 1 && isAt (entries, "0000000000 65535 f \n") && isAt (entries + 20LL * count, "trailer\n");

        for (int object = 1; object < count && pdf.wellFormed; ++object)
        {
            const auto entry = entries + 20LL * object;
            pdf.wellFormed = isAt (entry + 10, " 00000 n \n") && isAt (std::atoll (data.c_str() + entry), std::to_string (object) + " 0 obj\n");
        }
    }

    pdf.numPages = static_cast<int> (numberAfter ("/Type /Pages /Count ", 0));

    for (auto at = data.find ("/Subtype /Image"); at != std::string::npos; at = data.find ("/Subtype /Image", at + 1))
        ++pdf.numImages;

    if (const auto image = data.find ("/Subtype /Image"); image != std::string::npos)
    {
        pdf.width = static_cast<int> (numberAfter ("/Width ", image));
        pdf.height = static_cast<int> (numberAfter ("/Height ", image));

        if (const auto space = data.find ("/ColorSpace ", image); space != std::string::npos)
            pdf.channels = isAt (static_cast<long long> (space) + 12, "/DeviceGray") ? 1 : isAt (static_cast<long long> (space) + 12, "/DeviceRGB") ? 3 : 0;

        const auto length = numberAfter ("/Length ", image);
        const auto streamAt = data.find ("stream\n", image);

        if (length > 0 && streamAt != std::string::npos && isAt (static_cast<long long> (streamAt) + 7 + length, "\nendstream"))
        {
            juce::MemoryInputStream packed (data.data() + streamAt + 7, static_cast<std::size_t> (length), false);
            juce::GZIPDecompressorInputStream unpacker (&packed, false, juce::GZIPDecompressorInputStream::zlibFormat);
            juce::MemoryOutputStream pixels;
            pixels.writeFromInputStream (unpacker, -1);
            pdf.unpacked = static_cast<juce::int64> (pixels.getDataSize());
        }
    }

    return pdf;
}

} // namespace

//==============================================================================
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

//==============================================================================
bool checkScores (const juce::File& temp, juce::String& report)
{
    report << "\n[scores]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto root = temp.getChildFile ("scores check");
    const auto kitFolder = root.getChildFile ("kits").getChildFile ("default");
    const auto keymapFile = root.getChildFile ("keymaps").getChildFile ("test.json");
    const auto song = root.getChildFile ("music").getChildFile ("score song.wav");
    const auto other = root.getChildFile ("music").getChildFile ("other song.wav");
    const auto scoresFolder = root.getChildFile ("scores");

    kitFolder.getChildFile ("samples").createDirectory();
    keymapFile.getParentDirectory().createDirectory();
    song.getParentDirectory().createDirectory();

    const auto written = writeTone (kitFolder.getChildFile ("samples").getChildFile ("tone.wav"), 0.1, 220.0)
                      && kitFolder.getChildFile ("kit.json").replaceWithText (R"({"name": "small", "pads": [
                             {"id": "kick", "name": "Kick", "samples": ["samples/tone.wav"]},
                             {"id": "snare", "name": "Snare", "samples": ["samples/tone.wav"]},
                             {"id": "hihat_closed", "name": "Hat", "samples": ["samples/tone.wav"]},
                             {"id": "crash1", "name": "Crash", "samples": ["samples/tone.wav"]}]})")
                      && keymapFile.replaceWithText (R"({"name": "test", "tempo": 120, "bindings": [{"key": "Space", "pad": "kick", "velocity": 1.0}]})")
                      && writeTone (song, 12.0, 440.0) && writeTone (other, 6.0, 330.0);
    expect (written, "a small kit and two songs are written");

    //==============================================================================
    // 1. 파일: 적고 읽으면 그대로다. 한글 이름과 경로, 표시, 뒤따르는 타격, 구간 이름표, 크레센도까지.
    hvd::Score first;
    first.name = "검사 악보";
    first.songFile = song.getFullPathName().toStdString();
    first.songSize = song.getSize();
    first.songSeconds = 12.0;
    first.tempo = hvd::TempoMap (123.5, 1.25);
    first.numBars = 8;
    first.notes.push_back ({ 0, "kick", 1.0f, hvd::ScoreNote::accent, {} });
    first.notes.push_back ({ 0, "hihat_closed", 0.9f, 0, {} });
    first.notes.push_back ({ 240, "hihat_closed", 0.4f, hvd::ScoreNote::ghost, {} });
    first.notes.push_back ({ 320, "snare", 0.9f, static_cast<std::uint8_t> (hvd::ScoreNote::flam | hvd::ScoreNote::uncertain), { { 35.5f, 0.6f }, { 70.0f, 0.5f } } });
    first.notes.push_back ({ 3840 * 3 + 960, "crash1", 0.85f, 0, {} });
    first.notes.push_back ({ 3840 * 2, "snare", 0.9f, static_cast<std::uint8_t> (hvd::ScoreNote::roll | hvd::ScoreNote::drag), {} });
    first.notes.push_back ({ 3840 * 2 + 960, "snare", 0.9f, hvd::ScoreNote::diddle, {} });
    first.marks.push_back ({ 0, "A" });
    first.marks.push_back ({ 4, "사비" });
    hvd::addHairpin (first, 3840, 3840 * 2, true);
    hvd::addHairpin (first, 3840 * 2, 3840 * 2 + 1920, false);
    first.sortNotes();

    {
        const auto file = root.getChildFile ("round trip.json");
        hvd::Score read;
        expect (writeScoreFile (file, first) && readScoreFile (file, read) && sameScore (first, read), "a score written to a file reads back the same");
        expect (file.loadFileAsString().contains (juce::String::fromUTF8 ("검사 악보")), "names are written as they are (UTF-8)");
        expect (read.hairpins.size() == 2 && read.hairpins[0].louder && ! read.hairpins[1].louder && read.hairpins[1].to == 3840 * 2 + 1920,
                "crescendos and decrescendos are written and read back");

        // 겹박자(6/8)도 적히고 읽힌다. 홑박자의 파일에는 그 항목이 없다.
        auto sixEight = first;
        hvd::setTimeSignature (sixEight, 2, true);
        hvd::Score sixEightRead;
        expect (writeScoreFile (file, sixEight) && readScoreFile (file, sixEightRead) && sixEightRead.compound && sixEightRead.beatsPerBar() == 2
                    && sameScore (sixEight, sixEightRead) && ! scoreToJson (first).contains ("compound"),
                "a compound time signature (6/8) is written and read back");

        // 쐐기가 없는 악보의 파일에는 그 항목이 없다 (전에 만든 파일과 같은 꼴이다).
        auto plain = first;
        plain.hairpins.clear();
        expect (! scoreToJson (plain).contains ("hairpins") && scoreToJson (first).contains ("\"hairpins\": [[3840, 7680, 1], [7680, 9600, -1]]"),
                "a score with no hairpins is written as before");

        hvd::Score untouched = first;
        const auto refusedText = ! scoreFromJson ("not json", untouched);
        const auto refusedList = ! scoreFromJson ("[1, 2]", untouched);
        report << "refused: text " << (refusedText ? "yes" : "no") << ", list " << (refusedList ? "yes" : "no")
               << ", same " << (sameScore (first, untouched) ? "yes" : "no") << "\n";
        expect (refusedText && refusedList && sameScore (first, untouched), "text that is not a score is refused and leaves the score alone");

        hvd::Score sparse;
        expect (scoreFromJson (R"({"notes": [[480, "snare"], [0, "kick", 0.5], ["x"], [10, ""]]})", sparse) && sparse.notes.size() == 2
                    && sparse.notes[0].pad == "kick" && sparse.notes[1].velocity == 1.0f && sparse.tempo.isValid() && sparse.beatsPerBar() == 4,
                "a sparse score file reads with defaults, notes in order, broken notes left out");
    }

    //==============================================================================
    // 1-1. MIDI: 내보낸 악보를 다시 들여오면 음표와 템포가 그대로다. 밖에서 만든 드럼 MIDI는 General MIDI 번호로 읽는다.
    {
        hvd::Score plain;
        plain.name = "midi out";
        plain.tempo = hvd::TempoMap (97.5, 1.25);    // 곡의 1.25초가 첫 박: MIDI에는 첫 마디부터 적는다
        plain.numBars = 2;
        plain.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
        plain.notes.push_back ({ 0, "hihat_closed", 0.9f, 0, {} });
        plain.notes.push_back ({ 960, "snare", 0.8f, 0, {} });
        plain.notes.push_back ({ 1440, "hihat_open", 0.9f, 0, {} });
        plain.notes.push_back ({ 2880, "tom_high", 0.7f, 0, {} });
        plain.notes.push_back ({ 3840, "crash1", 0.9f, 0, {} });
        plain.notes.push_back ({ 4320, "snare", 0.3f, hvd::ScoreNote::ghost, {} });
        plain.notes.push_back ({ 100, "cowbell", 0.9f, 0, {} });    // MIDI 번호를 모르는 패드: 뺀다
        plain.sortNotes();

        const auto file = root.getChildFile ("midi out.mid");
        auto skipped = -1, unknown = -1;
        hvd::Score back;
        const auto wrote = writeScoreMidi (plain, nullptr, file, &skipped).isEmpty();
        const auto read = wrote && readScoreMidi (file, nullptr, back, &unknown).isEmpty();
        auto same = read && back.notes.size() == plain.notes.size() - 1;

        for (const auto& note : back.notes)
        {
            const auto index = hvd::findNote (plain, note.tick, note.pad);
            same = same && index >= 0 && std::abs (plain.notes[static_cast<std::size_t> (index)].velocity - note.velocity) < 0.005f
                        && (note.flags & hvd::ScoreNote::ghost) == (plain.notes[static_cast<std::size_t> (index)].flags & hvd::ScoreNote::ghost);
        }

        report << "a score to MIDI and back: " << static_cast<int> (back.notes.size()) << " of " << static_cast<int> (plain.notes.size()) << " notes, "
               << juce::String (back.tempo.bpmAt (0.0), 3) << " BPM, " << back.barCount() << " bars, skipped " << skipped << "\n";
        expect (wrote && read && same && skipped == 1 && unknown == 0, "a score written as MIDI reads back with the same notes");
        expect (read && std::abs (back.tempo.bpmAt (0.0) - 97.5) < 0.001 && back.barCount() == 2 && back.beatsPerBar() == 4 && ! back.hasSong()
                    && back.name == "midi out" && std::abs (back.secondsOfTick (0.0)) < 1.0e-9,
                "with its tempo and bars; the MIDI score has no song and starts at its first bar");

        // 플램은 30ms 앞의 여린 음으로, 뒤따르는 타격은 친 간격대로 나간다 (템포 120: 30ms는 57.6틱, 50ms는 96틱).
        hvd::Score fancy;
        fancy.tempo = hvd::TempoMap (120.0, 0.0);
        fancy.notes.push_back ({ 960, "snare", 0.9f, hvd::ScoreNote::flam, { { 50.0f, 0.5f } } });
        hvd::Score fancyBack;
        expect (writeScoreMidi (fancy, nullptr, file).isEmpty() && readScoreMidi (file, nullptr, fancyBack).isEmpty() && fancyBack.notes.size() == 3
                    && hvd::findNote (fancyBack, 902, "snare") >= 0 && hvd::findNote (fancyBack, 960, "snare") >= 0 && hvd::findNote (fancyBack, 1056, "snare") >= 0,
                "a flam goes out as a soft note just before, a roll as the hits that were played");

        // 겹박자(6/8, 점4분음표 = 80): 박자표 6/8로 나가고, 박 하나가 4분음표 1.5개(1440틱)로 적힌다. 들여오면 그대로다.
        {
            hvd::Score six;
            six.tempo = hvd::TempoMap (80.0, 0.0);
            hvd::setTimeSignature (six, 2, true);
            six.numBars = 2;
            six.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
            six.notes.push_back ({ 320, "hihat_closed", 0.9f, 0, {} });
            six.notes.push_back ({ 640, "hihat_closed", 0.9f, 0, {} });
            six.notes.push_back ({ 960, "snare", 1.0f, 0, {} });
            six.notes.push_back ({ 1920 + 160, "kick", 1.0f, 0, {} });

            hvd::Score sixBack;
            const auto wroteSix = writeScoreMidi (six, nullptr, file).isEmpty();

            // 파일에는 4분음표 템포 120(= 80 × 1.5)과 박자표 6/8이 적혀 있다.
            juce::MidiFile raw;
            juce::FileInputStream rawStream (file);
            juce::MidiMessageSequence rawTempos, rawSignatures;
            auto rawTop = 0, rawBottom = 0;

            if (rawStream.openedOk() && raw.readFrom (rawStream))
            {
                raw.findAllTempoEvents (rawTempos);
                raw.findAllTimeSigEvents (rawSignatures);

                if (rawSignatures.getNumEvents() > 0)
                    rawSignatures.getEventPointer (0)->message.getTimeSignatureInfo (rawTop, rawBottom);
            }

            const auto rawBpm = rawTempos.getNumEvents() > 0 ? 60.0 / rawTempos.getEventPointer (0)->message.getTempoSecondsPerQuarterNote() : 0.0;
            const auto readSix = wroteSix && readScoreMidi (file, nullptr, sixBack).isEmpty();
            expect (wroteSix && rawTop == 6 && rawBottom == 8 && std::abs (rawBpm - 120.0) < 0.01,
                    "a 6/8 score goes out with the 6/8 signature and the tempo in quarter notes");
            expect (readSix && sixBack.compound && sixBack.beatsPerBar() == 2 && std::abs (sixBack.tempo.bpmAt (0.0) - 80.0) < 0.001
                        && sixBack.notes.size() == 5 && hvd::findNote (sixBack, 320, "hihat_closed") >= 0 && hvd::findNote (sixBack, 960, "snare") >= 0
                        && hvd::findNote (sixBack, 1920 + 160, "kick") >= 0 && sixBack.barCount() == 2,
                    "and reads back as 6/8 with the notes in their cells");
        }

        // 템포가 바뀌는 악보: 16박까지 120, 그 뒤 90. 20박의 시각(8초 + 4박 × 0.667초)이 그대로다.
        hvd::Score changing;
        changing.tempo.setAnchors ({ { 0.0, 0.0, 120.0 }, { 8.0, 16.0, 90.0 } });
        changing.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
        changing.notes.push_back ({ 20 * 960, "snare", 1.0f, 0, {} });
        hvd::Score changingBack;
        const auto changed = writeScoreMidi (changing, nullptr, file).isEmpty() && readScoreMidi (file, nullptr, changingBack).isEmpty();
        expect (changed && changingBack.tempo.getAnchors().size() == 2
                    && std::abs (changingBack.secondsOfTick (20.0 * 960.0) - changing.secondsOfTick (20.0 * 960.0)) < 0.001
                    && std::abs (changingBack.tempo.bpmAt (9.0) - 90.0) < 0.001,
                "a tempo change survives the trip");

        // 밖에서 만든 드럼 MIDI: 박 하나 480틱, 템포 140, 3/4. 채널 10의 음만 읽고 General MIDI 번호로 패드를 고른다.
        {
            juce::MidiMessageSequence sequence;
            sequence.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / 140.0)), 0.0);
            sequence.addEvent (juce::MidiMessage::timeSignatureMetaEvent (3, 4), 0.0);

            const auto add = [&sequence] (int channel, int note, int velocity, double tick)
            {
                sequence.addEvent (juce::MidiMessage::noteOn (channel, note, static_cast<juce::uint8> (velocity)), tick);
                sequence.addEvent (juce::MidiMessage::noteOff (channel, note), tick + 30.0);
            };

            add (10, 35, 127, 0.0);       // Acoustic Bass Drum → kick
            add (10, 42, 100, 0.0);       // Closed Hi-Hat
            add (10, 38, 110, 480.0);     // Acoustic Snare
            add (10, 46, 90, 720.0);      // Open Hi-Hat
            add (10, 56, 90, 960.0);      // Cowbell: 드럼 세트에 없다
            add (1, 60, 90, 0.0);         // 다른 채널의 음 (베이스나 건반)
            sequence.updateMatchedPairs();

            juce::MidiFile outside;
            outside.setTicksPerQuarterNote (480);
            outside.addTrack (sequence);
            const auto gmFile = root.getChildFile ("outside.mid");
            gmFile.deleteFile();
            auto gmWritten = false;

            {
                juce::FileOutputStream stream (gmFile);
                gmWritten = stream.openedOk() && outside.writeTo (stream);
            }

            hvd::Score gm;
            auto gmUnknown = 0;
            const auto gmRead = gmWritten && readScoreMidi (gmFile, nullptr, gm, &gmUnknown).isEmpty();
            report << "a drum MIDI from outside: " << static_cast<int> (gm.notes.size()) << " notes, unknown " << gmUnknown << ", "
                   << juce::String (gm.tempo.bpmAt (0.0), 2) << " BPM, " << gm.beatsPerBar() << " beats a bar\n";
            expect (gmRead && gm.notes.size() == 4 && gmUnknown == 1 && hvd::findNote (gm, 0, "kick") >= 0 && hvd::findNote (gm, 0, "hihat_closed") >= 0
                        && hvd::findNote (gm, 960, "snare") >= 0 && hvd::findNote (gm, 1440, "hihat_open") >= 0
                        && std::abs (gm.tempo.bpmAt (0.0) - 140.0) < 0.01 && gm.beatsPerBar() == 3 && gm.barCount() == 1,
                    "a drum MIDI file from outside becomes a score: General MIDI notes to pads, ticks to 960 a beat, other channels left out");
            expect (readScoreMidi (root.getChildFile ("no such.mid"), nullptr, gm).isNotEmpty() && readScoreMidi (kitFolder.getChildFile ("kit.json"), nullptr, gm).isNotEmpty(),
                    "a file that is not MIDI says so");
        }
    }

    //==============================================================================
    // 2. 악보 폴더: 더하고, 고르고, 고치고(백업), 되돌리고, 복제하고, 지운다. 곡을 열면 그 곡의 악보가 골라진다.
    Session::Options options;
    options.dataRoot = root;
    options.keymapFile = keymapFile;
    options.rememberSettings = false;
    options.startKeyboard = false;
    options.scoresFolder = scoresFolder;
    options.backupsFolder = root.getChildFile ("backups");
    options.playLogFolder = root.getChildFile ("logs");    // 아래 3에서 만드는 로그를 악보 화면이 읽는다. 이 세션은 남기지 않는다
    options.writePlayLog = false;

    Session session (options);
    const auto& scores = session.getScores();
    session.getAudio().setOutputMuted (true);

    expect (scores.getCurrent() == nullptr && scores.getNames().isEmpty() && ! session.isTrackOfScore() && session.getScoreTick() < 0.0,
            "no score to begin with");
    expect (session.playScore (0.0).isNotEmpty() && ! session.isScoreAutoplaying(), "autoplay with no score says why not");

    const auto firstName = juce::String::fromUTF8 ("검사 악보");
    expect (session.addScore (first, firstName).isEmpty() && scores.getCurrentName() == firstName
                && scoresFolder.getChildFile (firstName + ".json").existsAsFile() && scores.getCurrent() != nullptr && sameScore (*scores.getCurrent(), first),
            "a new score is saved under its name and chosen");
    expect (session.addScore (first, firstName).isEmpty() && scores.getCurrentName() == firstName + " 2" && scores.getNames().size() == 2,
            "a second score of the same name gets a number");
    expect (session.selectScore (firstName).isEmpty() && scores.getCurrentName() == firstName, "a score is chosen by its file name");
    expect (session.selectScore ("no such score").isNotEmpty() && scores.getCurrentName() == firstName, "a score that cannot be read leaves the chosen one");

    const auto firstFile = scores.getCurrentFile();
    const auto serialBefore = scores.getSerial();
    expect (session.changeScore ([] (hvd::Score& score) { score.notes.push_back ({ 1920, "kick", 0.8f, 0, {} }); }).isEmpty()
                && scores.getCurrent()->notes.size() == first.notes.size() + 1 && scores.getSerial() != serialBefore
                && firstFile.loadFileAsString().contains ("[1920, \"kick\", 0.8]"),
            "an edit is saved at once");

    const auto backups = session.getBackups().list (firstFile);
    expect (backups.size() == 1, "the score as it was before the edit is kept as a backup");

    if (! backups.empty())
        expect (session.restoreScoreBackup (backups.front().file).isEmpty() && sameScore (*scores.getCurrent(), first)
                    && session.getBackups().list (firstFile).size() == 2,
                "the backup restores the score, and the edited one is kept too");

    expect (scores.labelOf (firstName) == firstName && scores.findForSong (song).isNotEmpty() && scores.findForSong (other).isEmpty(),
            "scores are found by the song they belong to");

    {
        // 음악 폴더를 옮긴 곡: 이름과 크기가 같으면 같은 곡이다.
        const auto moved = root.getChildFile ("moved").getChildFile (song.getFileName());
        moved.getParentDirectory().createDirectory();
        expect (song.copyFileTo (moved) && scores.findForSong (moved).isNotEmpty(), "a song moved to another folder still finds its score");
    }

    {
        // MIDI로 내보내고 그 파일을 들여오면 곡 없는 새 악보가 골라진다 (꾸밈음, 더블·롤, 뒤따르는 타격은 저마다 음표가 된다).
        const auto midiFile = root.getChildFile ("from session.mid");
        const auto namesBefore = scores.getNames().size();
        const auto exported = session.exportScoreAsMidi (midiFile).isEmpty() && midiFile.existsAsFile();
        const auto imported = exported && session.importScoreFromMidi (midiFile).isEmpty();
        const auto* made = scores.getCurrent();

        expect (imported && scores.getNames().size() == namesBefore + 1 && scores.getCurrentName() == "from session" && made != nullptr
                    && ! made->hasSong() && made->notes.size() == hvd::strokesOf (first).size() && hvd::findNote (*made, 0, "kick") >= 0
                    && hvd::findNote (*made, 3840 * 3 + 960, "crash1") >= 0 && std::abs (made->tempo.bpmAt (0.0) - 123.5) < 0.001,
                "the chosen score goes out as a MIDI file, and a MIDI file comes in as a new score");
        session.removeScore();
        session.selectScore (firstName);
    }

    const auto copyName = juce::String::fromUTF8 ("검사 사본");
    expect (session.duplicateScore (copyName).isEmpty() && scores.getCurrentName() == copyName && scores.getCurrent()->name == copyName.toStdString()
                && scores.getNames().size() == 3,
            "a score is duplicated under a new name");
    expect (session.removeScore().isEmpty() && scores.getCurrent() == nullptr && scores.getNames().size() == 2
                && ! scoresFolder.getChildFile (copyName + ".json").exists(),
            "the chosen score is removed");

    // 곡을 열면 그 곡의 악보가 골라지고 템포가 맞춰진다. 다른 곡을 열어도 고른 악보는 그대로다.
    expect (session.loadTrack (song).isEmpty() && scores.getCurrent() != nullptr && session.isTrackOfScore()
                && std::abs (session.getEngine().getTempo() - 123.5f) < 0.01f,
            "opening a song chooses its score and sets the tempo");
    expect (session.loadTrack (other).isEmpty() && scores.getCurrent() != nullptr && ! session.isTrackOfScore() && session.getScoreTick() < 0.0,
            "opening another song keeps the score but does not follow it");

    //==============================================================================
    // 3. 연주를 악보로: 템포 96, 첫 박이 2초인 곡에 맞춰 16마디를 친 로그를 만든다. 조금씩 흔들리고 8ms쯤 늦게 친다.
    const hvd::TempoMap grid (96.0, 2.0);
    std::vector<Planned> plan;

    for (int b = 0; b < 16; ++b)
    {
        const auto base = static_cast<std::int64_t> (b) * 3840;
        const auto fillBar = b == 7, tripletBar = b == 11;

        for (int i = 0; i < 8; ++i)
            if (! (fillBar && i >= 4) && ! (tripletBar && i >= 6))
                plan.push_back ({ base + i * 480, "hihat_closed", 0.9f, 0, 0 });

        plan.push_back ({ base, "kick", 1.0f, 0, 0 });

        if (b % 4 == 0)
            plan.push_back ({ base, "crash1", 1.0f, 0, b == 12 ? 3 : 0 });    // 넷째 크래시는 누르고 있어 이어진다 (스웰)

        plan.push_back ({ base + 960, "snare", 1.0f, b == 9 ? hvd::ScoreNote::flam : std::uint8_t { 0 }, 0 });

        if (b == 5)
            plan.push_back ({ base + 1680, "snare", 0.3f, hvd::ScoreNote::ghost, 0 });

        if (fillBar)
        {
            for (int i = 0; i < 8; ++i)
                plan.push_back ({ base + 1920 + i * 240, "snare", 0.9f, 0, 0 });
        }
        else
        {
            plan.push_back ({ base + 1920, "kick", 1.0f, 0, 0 });
            plan.push_back ({ base + 2400, "kick", 1.0f, 0, 0 });

            if (tripletBar)
            {
                for (int i = 0; i < 3; ++i)
                    plan.push_back ({ base + 2880 + i * 320, "snare", 0.9f, 0, 0 });
            }
            else
            {
                plan.push_back ({ base + 2880, "snare", 1.0f, 0, 0 });
            }
        }
    }

    std::stable_sort (plan.begin(), plan.end(), [] (const Planned& a, const Planned& b) { return a.tick != b.tick ? a.tick < b.tick : a.pad < b.pad; });

    const auto logFolder = root.getChildFile ("logs");
    juce::File logFile;

    {
        struct Line
        {
            double song = 0.0;
            std::string pad;
            float velocity = 1.0f;
            bool generated = false;
        };

        std::vector<Line> lines;
        std::uint32_t seed = 12345;

        for (const auto& note : plan)
        {
            seed = seed * 1664525u + 1013904223u;
            const auto jitter = (static_cast<double> (seed >> 8) / static_cast<double> (1u << 24) - 0.5) * 0.024;    // ±12ms
            const auto at = grid.secondsAt (static_cast<double> (note.tick) / hvd::ticksPerBeat) + 0.008 + jitter;

            // 플램은 플램 키로 친 것처럼: 누른 때의 여린 타격과 28ms 뒤의 본타 (이어서 낸 타격)
            if ((note.flags & hvd::ScoreNote::flam) != 0)
            {
                lines.push_back ({ at - 0.028, note.pad, note.velocity * 0.35f, false });
                lines.push_back ({ at, note.pad, note.velocity, true });
                continue;
            }

            lines.push_back ({ at, note.pad, note.velocity, false });

            for (int i = 0; i < note.extras; ++i)
                lines.push_back ({ at + 0.06 * (i + 1), note.pad, note.velocity * 0.8f, true });
        }

        std::stable_sort (lines.begin(), lines.end(), [] (const Line& a, const Line& b) { return a.song < b.song; });

        PlayLog log;
        log.start (logFolder);
        expect (log.begin(), "a log file for the score check was made");
        logFile = log.getFile();

        log.write (PlayLog::Line (100.0, "start").integer ("version", 3).text ("time", "2026-12-05T21:00:00.000+09:00"));
        log.write (PlayLog::Line (100.0, "track").text ("file", song.getFullPathName()).number ("length", 60.0, 3));
        log.write (PlayLog::Line (100.0, "play").number ("song", 0.0, 4).number ("speed", 1.0, 3));

        for (const auto& line : lines)
        {
            PlayLog::Line hit (100.0 + line.song, "hit");
            hit.text ("pad", juce::String (line.pad)).number ("v", line.velocity, 3).text ("src", "key").text ("key", "KeyD").number ("song", line.song, 4);

            if (line.generated)
                hit.integer ("gen", 1);

            log.write (hit);
        }

        log.stop();
    }

    const auto takes = readPracticeTakes (logFile);
    expect (takes.size() == 1, "the log reads as one take");

    if (takes.size() == 1)
    {
        const auto hits = readTakeHits (takes[0]);
        const auto generated = static_cast<int> (std::count_if (hits.begin(), hits.end(), [] (const hvd::PlayedHit& hit) { return hit.generated; }));
        expect (generated == 4 && hits.size() == plan.size() + 4, "the hits of the take are read with pad, strength and the generated mark");

        const auto made = makeScoreFromTake (takes[0], song, 0.0, nullptr);
        const auto bpm = made.score.tempo.bpmAt (0.0);
        report << "score from a take: " << (made.error.isNotEmpty() ? made.error : juce::String ("made")) << ", " << juce::String (bpm, 2) << " BPM, first beat "
               << juce::String (made.score.tempo.secondsAt (0.0), 3) << " s, notes " << static_cast<int> (made.score.notes.size()) << " of "
               << static_cast<int> (plan.size()) << ", lean " << juce::String (made.leanMs, 1) << " ms, uncertain " << made.numUncertain
               << ", merged " << made.numMerged << "\n";

        expect (made.error.isEmpty() && std::abs (bpm - 96.0) < 0.1, "the tempo is found from the hits");
        expect (made.score.songFile == song.getFullPathName().toStdString() && made.score.songSize == song.getSize()
                    && made.score.name == song.getFileNameWithoutExtension().toStdString(),
                "the score is tied to the song and named after it");

        // 음표가 친 자리의 칸에 놓였는지: 박 격자가 마디째 밀려 있어도 되지만(첫 박의 자리는 짐작이다) 박 안의 자리는 같아야 한다.
        auto placed = made.score.notes.size() == plan.size();
        std::int64_t shift = 0;

        if (placed && ! plan.empty())
        {
            shift = made.score.notes.front().tick - plan.front().tick;

            for (std::size_t i = 0; i < plan.size() && placed; ++i)
            {
                const auto& note = made.score.notes[i];
                placed = note.tick - plan[i].tick == shift && note.pad == plan[i].pad && note.flags == plan[i].flags
                      && static_cast<int> (note.extras.size()) == plan[i].extras && std::abs (note.velocity - plan[i].velocity) < 0.01f;
            }
        }

        report << "bar lines moved by " << juce::String (static_cast<double> (shift) / 960.0, 2) << " beats\n";
        expect (placed, "every hit lands in the cell it was played in: triplets, a flam, a ghost note and a held swell included");
        expect (shift % 3840 == 0, "the first beat of the bar is found (kick and crash on one, snare on two and four)");
        expect (made.numUncertain == 0 && made.numMerged == 0, "no hit is close to a cell boundary, none is merged away");

        // 화면에서 하듯 가져온다: 저장되고 골라진다. 템포를 절반으로 고쳐 두면 같은 곡을 다시 가져올 때 그 박자를 이어 쓴다.
        ScoreImport imported;
        expect (importTakeAsScore (session, takes[0], &imported).isEmpty() && scores.getCurrent() != nullptr
                    && scores.getCurrentName() == song.getFileNameWithoutExtension() && ! imported.reusedGrid,
                "a take is brought in as a score and chosen");

        session.changeScore ([] (hvd::Score& score) { hvd::scaleTempo (score, 0.5); });
        expect (importTakeAsScore (session, takes[0], &imported).isEmpty() && imported.reusedGrid
                    && std::abs (scores.getCurrent()->tempo.bpmAt (0.0) - 48.0) < 0.05,
                "bringing in the same song again keeps the beat that was set by hand");
    }

    //==============================================================================
    // 4. 박자 고치기: 템포를 두 배·절반으로 보거나 마디줄을 밀어도 음표가 울리는 시각은 그대로다.
    {
        auto edited = makeDemoScore ({});
        const auto before = edited;
        const auto times = timesOf (edited);

        hvd::scaleTempo (edited, 2.0);
        expect (std::abs (edited.tempo.bpmAt (0.0) - 240.0) < 1.0e-6 && edited.notes[1].tick == before.notes[1].tick * 2
                    && edited.barCount() == before.barCount() * 2 && sameTimes (timesOf (edited), times),
                "double tempo: twice the ticks and bars, the same times");
        hvd::scaleTempo (edited, 0.5);
        expect (sameScore (edited, before), "halving it again gives the score back");

        hvd::shiftBarLines (edited, 1);
        auto lowest = edited.notes.front().tick;
        auto moved = true;

        for (std::size_t i = 0; i < edited.notes.size(); ++i)
        {
            lowest = std::min (lowest, edited.notes[i].tick);
            moved = moved && (edited.notes[i].tick - before.notes[i].tick + 960) % 3840 == 0;
        }

        expect (lowest >= 0 && moved && sameTimes (timesOf (edited), times) && edited.marks.front().bar == 1,
                "bar lines moved a beat later: a bar is added in front, every note a beat earlier in its bar, the same times");

        hvd::shiftBarLines (edited, -1);
        expect (sameTimes (timesOf (edited), times) && (edited.notes.front().tick - before.notes.front().tick) % 3840 == 0,
                "moved back a beat: the notes are where they were in their bars");
    }

    //==============================================================================
    // 5. 화면: 악보 화면이 악보를 그리고 박자 고치기 버튼이 악보를 고친다. 연주 화면은 그 곡을 틀면 악보 줄을 보인다.
    {
        session.addScore (makeDemoScore (song), "demo");
        expect (session.loadTrack (song).isEmpty() && scores.getCurrentName() == "demo" && session.isTrackOfScore(),
                "the newest score of a song is the one chosen when the song is opened");

        ScorePage page (session);
        page.setSize (1100, 640);
        page.tick();
        expect (page.findRecentTakes().size() == 1, "the score page finds the takes of the log folder to bring in");
        const auto drawn = page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f);
        expect (drawn.isValid() && page.getScoreView().isVisible(), "the score page draws a score");

        // 조판: 마디마다 박 넷, 음표가 있는 박에는 기둥이 있고 없는 박에는 쉼표가 있다.
        const auto bars = hvd::layoutBars (*scores.getCurrent(), 0, scores.getCurrent()->barCount());
        auto laidOut = bars.size() == 48;
        auto numHeads = 0;

        for (const auto& bar : bars)
        {
            laidOut = laidOut && bar.beats.size() == 4;

            for (const auto& beat : bar.beats)
            {
                laidOut = laidOut && (! beat.chords.empty() || ! beat.rests.empty());

                for (const auto& chord : beat.chords)
                    numHeads += static_cast<int> (chord.heads.size());
            }
        }

        expect (laidOut && numHeads == static_cast<int> (scores.getCurrent()->notes.size()), "every note of the score is laid out, every beat has notes or a rest");

        // 종이 악보 (⋯ 메뉴의 [내보내기]): 보기 악보를 A4 쪽들에 나눠 PDF와 그림으로 내보낸다.
        {
            // 쪽 나누기는 그리지 않고 셈한다. 48마디를 네 마디씩 놓으면 열두 줄이고, 첫 쪽에는 제목만큼 덜 들어가 두 쪽이 된다.
            const auto layout = scoresheet::layoutFor (48, 4);
            const auto paper = scoresheet::pageSize();
            auto onPaper = layout.pages.size() == 2;

            for (int p = 0; p < static_cast<int> (layout.pages.size()); ++p)
            {
                const auto tops = layout.rowTops (p);
                onPaper = onPaper && ! tops.empty() && static_cast<int> (tops.size()) == layout.pages[static_cast<std::size_t> (p)].numRows
                                  && tops.front() > 0.0f && tops.back() + layout.rowHeight < paper.y;

                for (std::size_t i = 1; i < tops.size(); ++i)
                    onPaper = onPaper && tops[i] - tops[i - 1] >= layout.rowHeight;
            }

            expect (layout.numRows == 12 && onPaper && layout.pages[0].numRows == layout.rowsOnFirstPage && layout.rowsOnFirstPage < layout.rowsOnOtherPages
                        && layout.pages[1].firstRow == layout.pages[0].numRows && layout.pages[0].numRows + layout.pages[1].numRows == 12
                        && layout.rowTops (0).front() > layout.rowTops (1).front(),
                    "48 bars at four to a row are twelve rows on two pages of paper: fewer on the first (under the title), no row off the page");

            const auto split = [] (int rows, int onFirst, int onOthers)
            {
                juce::StringArray pages;

                for (const auto& page : scoresheet::splitRows (rows, onFirst, onOthers))
                    pages.add (juce::String (page.firstRow) + "+" + juce::String (page.numRows));

                return pages.joinIntoString (" ");
            };

            expect (split (12, 10, 11) == "0+10 10+2" && split (32, 10, 11) == "0+10 10+11 21+11" && split (10, 10, 11) == "0+10" && split (1, 10, 11) == "0+1",
                    "rows fill the first page and then the others");
            expect (split (11, 10, 11) == "0+9 9+2" && split (22, 10, 11) == "0+10 10+10 20+2" && split (3, 2, 2) == "0+2 2+1",
                    "a last page of one row takes a row from the page before (when that page has three or more)");

            const auto many = scoresheet::layoutFor (48, 8), few = scoresheet::layoutFor (48, 2);
            expect (many.numRows == 6 && many.scale < 1.0f && many.rowHeight < layout.rowHeight && few.numRows == 24 && few.scale == 1.0f
                        && few.rowHeight > layout.rowHeight && few.rowHeight < 1.2f * layout.rowHeight && scoresheet::layoutFor (1, 4).pages.size() == 1,
                    "more bars to a row are drawn smaller; fewer bars get wider bars and notes only a little larger");

            // PDF: 쪽마다 그 쪽의 그림 하나 (A4, 200dpi). 객체의 자리를 적은 표가 맞아야 읽힌다.
            const auto pdfFile = root.getChildFile ("sheet.pdf");
            scoresheet::Result made;
            const auto began = juce::Time::getMillisecondCounterHiRes();
            const auto pdfError = session.exportScoreAsPdf (pdfFile, &made);
            const auto pdfMs = juce::Time::getMillisecondCounterHiRes() - began;
            const auto pdf = readSheetPdf (pdfFile);

            report << "a paper score as a PDF: " << (pdfError.isEmpty() ? juce::String ("written") : pdfError) << ", " << static_cast<int> (pdfFile.getSize() / 1024)
                   << " KB, " << pdf.numPages << " pages, " << pdf.numObjects << " objects, pictures of " << pdf.width << " x " << pdf.height << " x " << pdf.channels
                   << ", in " << juce::roundToInt (pdfMs) << " ms\n";
            expect (pdfError.isEmpty() && made.numPages == 2 && made.numRows == 12 && made.files.size() == 1 && made.files[0] == pdfFile
                        && pdf.wellFormed && pdf.numPages == 2 && pdf.numImages == 2,
                    "the chosen score goes out as a PDF of two pages, its table of objects pointing at every object");
            expect (pdf.width == 1654 && pdf.height == 2339 && pdf.channels == 3 && pdf.unpacked == 1654LL * 2339 * 3,
                    "a page is a picture of A4 at 200 dpi: its pixels unpack to width x height x 3 (coloured heads)");

            // 악보 화면에서 고른 것을 따른다: 한 줄의 마디 수, 음표 색 (색이 없으면 회색 한 채널로 적는다).
            session.setSetting ("scoreColours", false);
            session.setSetting ("scoreBarsPerRow", 2);
            const auto plainError = session.exportScoreAsPdf (pdfFile, &made);
            const auto plain = readSheetPdf (pdfFile);
            session.setSetting ("scoreColours", true);
            session.setSetting ("scoreBarsPerRow", 4);
            expect (plainError.isEmpty() && made.numRows == 24 && made.numPages == static_cast<int> (few.pages.size()) && made.numPages > 2
                        && plain.wellFormed && plain.numPages == made.numPages && plain.channels == 1 && plain.unpacked == 1654LL * 2339,
                    "it follows the score page: two bars to a row make more pages, and with no coloured heads the pictures are grey");

            // 그림: 쪽마다 PNG 한 장. 여러 쪽이면 이름에 쪽 번호가 붙고, 그 이름으로 전에 내보낸 한 장짜리는 치운다.
            const auto pngFile = root.getChildFile ("sheet.png");
            const auto firstPng = root.getChildFile ("sheet-1.png"), secondPng = root.getChildFile ("sheet-2.png");
            pngFile.replaceWithText ("an older picture");
            const auto pngError = session.exportScoreAsImages (pngFile, &made);
            const auto picture = juce::ImageFileFormat::loadFrom (firstPng);
            auto inked = 0;

            for (int y = 0; y < picture.getHeight(); ++y)
                inked += picture.getPixelAt (picture.getWidth() / 2, y).getBrightness() < 0.2f ? 1 : 0;

            report << "a paper score as pictures: " << (pngError.isEmpty() ? juce::String ("written") : pngError) << ", " << made.files.size() << " files, "
                   << picture.getWidth() << " x " << picture.getHeight() << ", " << inked << " dark pixels down the middle of the first page\n";
            expect (pngError.isEmpty() && made.files.size() == 2 && made.files[0] == firstPng && made.files[1] == secondPng && ! pngFile.exists()
                        && picture.isValid() && picture.getWidth() == 1240 && picture.getHeight() == 1754
                        && juce::ImageFileFormat::loadFrom (secondPng).getBounds() == picture.getBounds(),
                    "and as a PNG for each page (A4 at 150 dpi, 1240 x 1754), numbered when there are several");
            expect (picture.isValid() && picture.getPixelAt (4, 4) == juce::Colours::white && inked >= 5 * layout.pages[0].numRows,
                    "white paper, black ink: the five lines of every row cross the middle of the page");

            // 한 마디짜리 악보: 한 쪽. 그림은 고른 이름 그대로 한 장이다.
            hvd::Score oneBar;
            oneBar.tempo = hvd::TempoMap (100.0, 0.0);
            oneBar.numBars = 1;
            oneBar.notes.push_back ({ 0, "kick", 1.0f, 0, {} });

            scoresheet::Options sheetOptions;
            sheetOptions.title = "one bar";
            const auto onePdf = scoresheet::writePdf (oneBar, sheetOptions, root.getChildFile ("one bar.pdf"));
            const auto onePng = scoresheet::writeImages (oneBar, sheetOptions, root.getChildFile ("one bar.png"));
            const auto one = readSheetPdf (root.getChildFile ("one bar.pdf"));
            expect (onePdf.error.isEmpty() && onePdf.numPages == 1 && onePdf.numRows == 1 && one.wellFormed && one.numPages == 1 && one.numImages == 1
                        && onePng.error.isEmpty() && onePng.files.size() == 1 && juce::ImageFileFormat::loadFrom (root.getChildFile ("one bar.png")).getWidth() == 1240
                        && ! root.getChildFile ("one bar-1.png").exists(),
                    "a score of one bar is one page, and its picture keeps the name it was given");

            // 쓸 수 없는 자리 (파일 아래)
            const auto nowhere = pdfFile.getChildFile ("under a file.pdf");
            expect (scoresheet::writePdf (oneBar, sheetOptions, nowhere).error.isNotEmpty()
                        && scoresheet::writeImages (oneBar, sheetOptions, nowhere.withFileExtension ("png")).error.isNotEmpty() && pdfFile.existsAsFile(),
                    "a place that cannot be written says so");
        }

        page.scaleTempo (2.0);
        expect (std::abs (scores.getCurrent()->tempo.bpmAt (0.0) - 240.0) < 1.0e-6, "the double tempo button doubles the tempo of the score");
        page.scaleTempo (0.5);
        page.shiftBarLines (1);
        expect (scores.getCurrent()->barCount() == 49, "the bar line button moves the bar lines");
        page.shiftBarLines (-1);

        // 편집: 악보를 눌러 고친다. 마우스가 하는 일을 그대로 부른다 (어디를 눌렀는지는 그림이 찾고, 고치는 것은 화면이 한다).
        {
            session.addScore (makeDemoScore (song), "edit");
            page.tick();

            auto& view = page.getScoreView();
            const auto has = [&scores] (std::int64_t tick, const char* pad) { return hvd::findNote (*scores.getCurrent(), tick, pad) >= 0; };
            const auto notesBefore = scores.getCurrent()->notes.size();

            page.setEditing (true);
            expect (page.isEditing() && view.isEditing(), "the edit button turns editing on");

            // 그림의 자리: 음표가 그려진 곳은 그 음표, 빈 칸은 그 칸과 오선의 자리.
            std::int64_t tick = -1;
            auto step = 0;
            const auto kick = hvd::findNote (*scores.getCurrent(), 0, "kick");
            expect (kick >= 0 && view.noteAt (view.pointOf (0, -3)) == kick, "a point on a note finds that note");
            expect (view.noteAt (view.pointOf (240, -3)) == -1 && view.spotAt (view.pointOf (240, -3), tick, step) && tick == 240 && step == -3,
                    "a point on an empty cell finds the cell and the staff place");
            view.setGrid (3);
            expect (view.spotAt (view.pointOf (320, 1), tick, step) && tick == 320 && step == 1, "with the triplet grid the cells are thirds of a beat");
            view.setGrid (4);
            expect (view.spotAt (view.pointOf (3840 + 480, 0), tick, step) && tick == 3840 + 480 && std::abs (step) == 1,
                    "the middle line is not a place for a note: the nearest place is taken");

            // 마우스를 올린 자리 곁에 악기 이름이 뜬다: 빈 칸은 거기 놓일 악기, 음표 위는 그 음표의 악기. 세기 띠에서는 안 뜬다.
            view.hoverAt (view.pointOf (240, 1));
            const auto nameOnSpot = view.getHoverName();
            view.hoverAt (view.pointOf (0, -3));
            const auto nameOnNote = view.getHoverName();
            view.hoverAt (view.lanePoint (3840 + 480));
            expect (nameOnSpot == "Snare" && nameOnNote == "Kick" && view.getHoverName().isEmpty(),
                    "the name of the instrument shows next to the place under the mouse");

            // 넣기 → 되돌리기 → 다시 하기
            view.onSpotClicked (240, -3);
            expect (has (240, "kick") && scores.getCurrent()->notes.size() == notesBefore + 1 && scores.canUndo(), "clicking an empty cell puts a note there");
            page.undo();
            expect (! has (240, "kick") && scores.canRedo() && ! scores.canUndo(), "undo takes it out");
            page.shortcutPressed (juce::KeyPress ('y', juce::ModifierKeys::ctrlModifier, 0));
            expect (has (240, "kick") && ! scores.canRedo(), "Ctrl+Y puts it back");

            // 빼기
            view.onNoteClicked (hvd::findNote (*scores.getCurrent(), 240, "kick"));
            expect (! has (240, "kick") && scores.getCurrent()->notes.size() == notesBefore, "clicking a note takes it out");

            // 휠: 같은 자리의 다른 소리로. 오른쪽 단추: 세기 표시. 끌기: 옆 칸으로.
            view.onNoteWheeled (hvd::findNote (*scores.getCurrent(), 480, "hihat_closed"), 1);
            expect (has (480, "hihat_half") && ! has (480, "hihat_closed"), "the wheel over a note changes it to the next sound of its place");

            // 음표 메뉴가 하는 일: 세기 표시, 꾸밈음, 나눠 치기, 같은 자리의 다른 소리 (메뉴는 띄우지 않고 그 일을 부른다)
            const auto snare = hvd::findNote (*scores.getCurrent(), 960, "snare");
            const auto flagsOf = [&scores] (int note) { return static_cast<int> (scores.getCurrent()->notes[static_cast<std::size_t> (note)].flags); };
            constexpr auto marks = hvd::ScoreNote::accent | hvd::ScoreNote::flam | hvd::ScoreNote::roll;
            page.setNoteDynamics (snare, hvd::NoteDynamics::accent);
            expect (snare >= 0 && (flagsOf (snare) & hvd::ScoreNote::accent) != 0, "the note menu marks a note as an accent");
            page.setNoteGrace (snare, hvd::NoteGrace::flam);
            page.setNoteRoll (snare, hvd::NoteRoll::roll);
            expect ((flagsOf (snare) & marks) == marks, "the note menu puts a flam and a roll on a note");

            {
                // 그 음표가 내는 타격: 꾸밈음 하나, 다음 음표까지를 잘게 나눈 롤. 악센트라 1보다 세다.
                auto numStrokes = 0, numGrace = 0;
                auto loudest = 0.0f;

                for (const auto& stroke : hvd::strokesOf (*scores.getCurrent()))
                {
                    if (stroke.note == snare)
                    {
                        ++numStrokes;
                        numGrace += stroke.grace ? 1 : 0;
                        loudest = std::max (loudest, stroke.velocity);
                    }
                }

                report << "a marked note: " << numStrokes << " strokes, " << numGrace << " grace, loudest " << juce::String (loudest, 3) << "\n";
                expect (numStrokes >= 3 && numGrace == 1 && loudest > 1.0f, "a note with an accent, a flam and a roll plays a grace note and the roll, louder");
            }

            page.setNoteRoll (snare, hvd::NoteRoll::none);
            page.setNoteGrace (snare, hvd::NoteGrace::none);
            page.setNoteDynamics (snare, hvd::NoteDynamics::normal);
            expect ((flagsOf (snare) & marks) == 0, "the note menu takes the marks off again");

            page.setNotePad (hvd::findNote (*scores.getCurrent(), 480, "hihat_half"), "hihat_open");
            expect (has (480, "hihat_open") && ! has (480, "hihat_half"), "the note menu picks another sound of the same place");
            page.removeNote (hvd::findNote (*scores.getCurrent(), 480, "hihat_open"));
            expect (! has (480, "hihat_open"), "the note menu deletes a note");
            page.undo();

            // 크레센도: 오선 아래의 세기 띠를 끌면 놓이고, 오른쪽 단추는 뒤집고, 누르면 지운다.
            {
                const auto hairpins = [&scores] { return scores.getCurrent()->hairpins; };
                const auto before = hairpins().size();    // 보기 악보에 이미 놓인 것들 (뒤쪽 마디에 있다)
                expect (view.hairpinAt (view.lanePoint (3840 + 480)) == -1 && view.noteAt (view.lanePoint (3840 + 480)) == -1,
                        "the lane under the staff is not a place for notes");

                view.onHairpinDrawn (3840, 3840 + 1920, true);
                page.tick();
                expect (hairpins().size() == before + 1 && hairpins()[0].from == 3840 && hairpins()[0].to == 5760 && hairpins()[0].louder
                            && view.hairpinAt (view.lanePoint (3840 + 480)) == 0 && view.hairpinAt (view.lanePoint (5760 + 480)) == -1
                            && view.hairpinAt (view.pointOf (3840 + 480, 1)) == -1,
                        "dragging along the lane puts a crescendo there, and the view finds it under the mouse");

                // 그 구간의 타격은 여리게 시작한다
                auto softest = 2.0f;

                for (const auto& stroke : hvd::strokesOf (*scores.getCurrent()))
                    if (const auto at = scores.getCurrent()->notes[static_cast<std::size_t> (stroke.note)].tick; at >= 3840 && at < 5760)
                        softest = std::min (softest, stroke.velocity / std::max (0.01f, scores.getCurrent()->notes[static_cast<std::size_t> (stroke.note)].velocity));

                expect (softest < 0.5f, "notes under a crescendo start softer");

                view.onHairpinRightClicked (0);
                expect (hairpins().size() == before + 1 && ! hairpins()[0].louder, "the right button turns it into a decrescendo");
                page.tick();
                expect (page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid(), "the score page draws a hairpin");
                view.onHairpinClicked (0);
                expect (hairpins().size() == before, "clicking a hairpin takes it away");
            }

            // 여섯잇단 칸
            view.setGrid (6);
            expect (view.spotAt (view.pointOf (160, 1), tick, step) && tick == 160 && step == 1, "with the sextuplet grid the cells are sixths of a beat");
            view.setGrid (4);

            view.onNoteDragged (hvd::findNote (*scores.getCurrent(), 960, "snare"), 1200);
            expect (has (1200, "snare") && ! has (960, "snare"), "dragging a note sideways moves it to that cell");

            // 애매한 음표를 차례로 본다: 보기 악보에는 셋이 있다 (서른두째 마디). 짚은 음표가 차례로 바뀌고 끝에서 처음으로 돈다.
            {
                const auto isUncertain = [&scores] (int note)
                {
                    return note >= 0 && (scores.getCurrent()->notes[static_cast<std::size_t> (note)].flags & hvd::ScoreNote::uncertain) != 0;
                };

                page.tick();
                page.goToNextUncertain();
                const auto one = view.getFocusNote();
                page.goToNextUncertain();
                const auto two = view.getFocusNote();
                page.goToNextUncertain();
                const auto three = view.getFocusNote();
                page.goToNextUncertain();
                expect (isUncertain (one) && isUncertain (two) && isUncertain (three) && one < two && two < three
                            && view.getFocusNote() == one && view.getFirstRow() == 7,
                        "the uncertain notes are visited one after another, and the view goes to their bar");

                // 이 칸이 맞다고 못박으면 애매한 음표가 아니다
                page.confirmNote (one);
                page.tick();
                expect (! isUncertain (one) && view.getFocusNote() == -1, "an uncertain note can be confirmed where it is");
                page.undo();
                page.tick();
            }

            // 마디: 고르기 → 복사 → 붙이기 → 되풀이 → 비우기
            const auto sameBars = [&scores] (int a, int b, int count)
            {
                const auto one = hvd::copyBars (*scores.getCurrent(), a, count), other = hvd::copyBars (*scores.getCurrent(), b, count);
                auto same = one.notes.size() == other.notes.size() && ! one.notes.empty();

                for (std::size_t i = 0; i < one.notes.size() && same; ++i)
                    same = one.notes[i].tick == other.notes[i].tick && one.notes[i].pad == other.notes[i].pad && one.notes[i].flags == other.notes[i].flags;

                return same;
            };

            auto firstBar = -1, lastBar = -1;
            view.selectBars (0, 1);
            page.copyBars();
            view.selectBars (4, 4);
            page.pasteBars();
            expect (sameBars (0, 4, 2) && view.getSelectedBars (firstBar, lastBar) && firstBar == 4 && lastBar == 5,
                    "copied bars are pasted from the chosen bar on, and the pasted bars are chosen");
            page.repeatBars();
            expect (sameBars (4, 6, 2) && view.getSelectedBars (firstBar, lastBar) && firstBar == 6 && lastBar == 7, "repeat puts the chosen bars once more right after them");
            page.clearBars();
            expect (hvd::copyBars (*scores.getCurrent(), 6, 2).notes.empty() && scores.getCurrent()->barCount() == 48, "clear empties the chosen bars");
            page.shortcutPressed (juce::KeyPress ('z', juce::ModifierKeys::ctrlModifier, 0));
            expect (sameBars (4, 6, 2), "Ctrl+Z brings them back");

            // 마디 넣기: 고른 마디 앞에 그만큼의 빈 마디가 생기고 뒤의 것들이 밀린다. 고른 자리(새 빈 마디)는 그대로다.
            {
                const auto barsBefore = scores.getCurrent()->barCount();
                const auto moved = hvd::copyBars (*scores.getCurrent(), 2, 2);
                const auto sameAs = [&scores, &moved] (int bar)
                {
                    const auto now = hvd::copyBars (*scores.getCurrent(), bar, 2);
                    auto same = now.notes.size() == moved.notes.size() && ! now.notes.empty();

                    for (std::size_t i = 0; i < now.notes.size() && same; ++i)
                        same = now.notes[i].tick == moved.notes[i].tick && now.notes[i].pad == moved.notes[i].pad;

                    return same;
                };

                view.selectBars (2, 3);
                page.insertBars();
                expect (scores.getCurrent()->barCount() == barsBefore + 2 && hvd::copyBars (*scores.getCurrent(), 2, 2).notes.empty() && sameAs (4)
                            && view.getSelectedBars (firstBar, lastBar) && firstBar == 2 && lastBar == 3,
                        "insert puts empty bars before the chosen bars and keeps them chosen");

                page.removeBars();
                expect (scores.getCurrent()->barCount() == barsBefore && sameAs (2) && ! view.getSelectedBars (firstBar, lastBar),
                        "remove takes the chosen bars out and the later bars move up");
                view.selectBars (6, 7);
            }

            // 아무것도 바꾸지 않는 고치기는 저장하지 않는다
            const auto serial = scores.getSerial();
            session.changeScore ([] (hvd::Score&) {});
            view.onSpotClicked (240, 0);    // 찍을 수 없는 자리
            expect (scores.getSerial() == serial, "an edit that changes nothing is not saved");

            // 편집 중의 그림 (고른 마디의 바탕, 테두리)
            expect (page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid(), "the score page draws while editing");

            // Esc: 고른 마디를 풀고, 한 번 더 누르면 편집을 마친다
            expect (page.escapePressed() && ! view.getSelectedBars (firstBar, lastBar) && page.isEditing(), "Esc lets go of the chosen bars");
            expect (page.escapePressed() && ! page.isEditing() && ! page.escapePressed(), "Esc again ends editing");

            // 템포가 중간에 바뀌는 곡: 고른 마디부터의 템포를 정한다. 그 앞은 그대로다. 구간 이름표도 고른 마디에 단다.
            {
                const auto barSeconds = [&scores] (int bar) { return scores.getCurrent()->secondsOfTick (static_cast<double> (bar) * 3840.0); };
                const auto markAt = [&scores] (int bar)
                {
                    for (const auto& mark : scores.getCurrent()->marks)
                        if (mark.bar == bar)
                            return juce::String::fromUTF8 (mark.text.c_str());

                    return juce::String();
                };

                view.selectBars (10, 11);
                const auto eleventh = barSeconds (10);
                page.setTempoFromSelection (90.0);
                expect (scores.getCurrent()->tempo.getAnchors().size() == 2 && std::abs (barSeconds (10) - eleventh) < 1.0e-9
                            && std::abs (barSeconds (11) - (eleventh + 4.0 * 60.0 / 90.0)) < 1.0e-9,
                        "a tempo set from the chosen bar changes the tempo from there on and leaves the bars before it alone");

                const auto bridge = juce::String::fromUTF8 ("다리");
                page.setMarkOfSelection (bridge);
                page.tick();
                expect (markAt (10) == bridge && page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid(),
                        "a section name is put on the chosen bar, and the page draws it with the tempo change");

                page.setTempoFromSelection (0.0);
                page.setMarkOfSelection ({});
                expect (scores.getCurrent()->tempo.getAnchors().size() == 1 && markAt (10).isEmpty() && std::abs (barSeconds (11) - (eleventh + 2.0)) < 1.0e-9,
                        "an empty tempo or name takes it away again");

                // 박자표: 마디만 다시 센다 (48마디 × 4박 = 192박 → 3박씩 64마디).
                page.setBeatsPerBar (3);
                page.tick();
                auto a = -1, b = -1;
                const auto regrouped = scores.getCurrent()->beatsPerBar() == 3 && scores.getCurrent()->barCount() == 64 && ! view.getSelectedBars (a, b);
                page.setBeatsPerBar (4);
                page.tick();
                expect (regrouped && scores.getCurrent()->beatsPerBar() == 4 && scores.getCurrent()->barCount() == 48,
                        "the time signature regroups the bars, the notes stay where they sound");

                // 겹박자: 6/8로 바꾸면 한 마디가 두 박(점4분음표)이고, 찍는 칸의 8분은 박의 3분의 1, 16분은 6분의 1이 된다.
                page.setTimeSignature (2, true);
                page.tick();
                const auto sixEight = scores.getCurrent()->compound && scores.getCurrent()->beatsPerBar() == 2 && scores.getCurrent()->barCount() == 96
                                   && view.getGrid() == 6 && page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid();
                page.setTimeSignature (4, false);
                page.tick();
                expect (sixEight && ! scores.getCurrent()->compound && scores.getCurrent()->barCount() == 48 && view.getGrid() == 4,
                        "a compound time signature (6/8) regroups the bars and changes the cells to write in");

                // 한 줄의 마디 수: 줄이면 한 줄에 그만큼만 놓인다 (설정에 남는다). 한 줄 밖의 마디는 그 줄에서 찾아지지 않는다.
                page.setBarsPerRow (2);
                const auto twoBars = view.getBarsPerRow() == 2 && static_cast<int> (session.getSetting ("scoreBarsPerRow", 4)) == 2
                                  && view.pointOf (2 * 3840, 1).y > view.pointOf (3840, 1).y + 20.0f
                                  && page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid();
                page.setBarsPerRow (4);
                expect (twoBars && view.getBarsPerRow() == 4 && std::abs (view.pointOf (2 * 3840, 1).y - view.pointOf (3840, 1).y) < 0.5f,
                        "the number of bars in a row can be changed");
            }

            // 새 악보: 곡 없는 빈 악보, 프로그램 템포, 여덟 마디
            session.getEngine().setTempo (97.0f);
            expect (session.newScore ("blank").isEmpty() && scores.getCurrentName() == "blank" && ! scores.getCurrent()->hasSong()
                        && scores.getCurrent()->notes.empty() && scores.getCurrent()->barCount() == 8
                        && std::abs (scores.getCurrent()->tempo.bpmAt (0.0) - 97.0) < 0.01 && ! session.isTrackOfScore(),
                    "a new score is empty, has no song, and takes the program tempo");

            // 좌우 방향키: 악보의 곡이 열려 있지 않으면 [자동연주]가 시작할 자리만 옮겨 간다 (그 마디가 보이게 줄도 넘어간다)
            page.tick();
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::rightKey));
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::rightKey));
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::leftKey));
            page.tick();
            expect (view.getFirstRow() == 0 && session.stepScoreBar (1) == -1 && std::abs (page.getStartTick() - 3840.0) < 0.5,
                    "the arrow keys move a bar at a time (with no song: the place to play from)");

            // PageDown / PageUp: 구간 하나씩. 이름표가 없는 악보에서는 네 마디씩 간다.
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::pageDownKey));
            const auto fifthBar = std::abs (page.getStartTick() - 4.0 * 3840.0) < 0.5;
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::pageUpKey));
            expect (fifthBar && std::abs (page.getStartTick()) < 0.5 && session.stepScoreSection (1) == -1,
                    "Page Down and Page Up move a section at a time (four bars with no section names)");

            // Enter: 자동연주를 켜고 끈다 (스페이스는 드럼 키다).
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::returnKey));
            const auto startedByEnter = session.isScoreAutoplaying();
            page.shortcutPressed (juce::KeyPress (juce::KeyPress::returnKey));
            expect (startedByEnter && ! session.isScoreAutoplaying(), "Enter starts and stops autoplay");
        }

        session.selectScore ({});
        page.tick();
        expect (page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid() && ! page.getScoreView().isVisible(),
                "the score page draws with no score chosen");
        expect (session.exportScoreAsPdf (root.getChildFile ("none.pdf")).isNotEmpty() && session.exportScoreAsImages (root.getChildFile ("none.png")).isNotEmpty()
                    && ! root.getChildFile ("none.pdf").exists() && ! root.getChildFile ("none.png").exists(),
                "with no score chosen there is nothing to put on paper, and it says so");
        session.selectScore ("demo");

        PlayPage play (session);
        play.setSize (1100, 700);
        play.tick();
        expect (play.isScoreStripShown() && play.createComponentSnapshot (play.getLocalBounds(), true, 1.0f).isValid(),
                "the play page shows two lines of the score while its song is open");
        session.loadTrack (other);
        play.tick();
        expect (! play.isScoreStripShown(), "and hides them for another song");

        // 받아 적기 버튼: 두 화면에 있다. 열린 곡이 고른 악보의 곡이 아니면 그 곡의 새 악보를 받아 적고,
        // 그동안 악보 화면은 고른 악보(다른 곡의 것)를 감춘다. 어느 화면에서 눌러도 같은 받아 적기다.
        const auto findButton = [] (juce::Component& parent, const juce::String& text) -> juce::TextButton*
        {
            for (auto* child : parent.getChildren())
                if (auto* button = dynamic_cast<juce::TextButton*> (child); button != nullptr && button->isVisible() && button->getButtonText() == text)
                    return button;

            return nullptr;
        };

        const auto recordText = juce::String::fromUTF8 ("받아 적기"), finishText = juce::String::fromUTF8 ("마치기");
        auto* onPlay = findButton (play, recordText);
        expect (onPlay != nullptr && onPlay->isEnabled() && findButton (page, recordText) != nullptr, "the play page and the score page have the button to write down");

        if (onPlay != nullptr)
        {
            onPlay->onClick();
            play.tick();

            for (int i = 0; i < 12; ++i)
                page.tick();

            expect (session.getScoreRecordingKind() == Session::ScoreRecording::newForSong && session.getTrack().isPlaying()
                        && findButton (play, finishText) == onPlay && findButton (page, finishText) != nullptr && ! page.getScoreView().isVisible()
                        && page.createComponentSnapshot (page.getLocalBounds(), true, 1.0f).isValid(),
                    "pressed on the play page with another song open, it writes down a new score of that song; the score page hides the other score");

            page.toggleRecording();
            play.tick();
            expect (! session.isScoreRecording() && ! session.getTrack().isPlaying() && findButton (play, recordText) == onPlay
                        && page.getScoreView().isVisible() && scores.getCurrentName() == "demo",
                    "pressed again on the score page it finishes; with nothing played no score is made");
        }

        session.loadTrack (song);

        // 연주 화면의 [자동연주]: 악보의 곡이 열려 있으면 켜지고, 누르면 지금 자리부터 친다. 다른 곡이 열려 있으면 꺼진다.
        play.tick();
        const auto autoplayText = juce::String::fromUTF8 ("자동연주"), stopText = juce::String::fromUTF8 ("멈춤");
        auto* autoplay = findButton (play, autoplayText);
        expect (autoplay != nullptr && autoplay->isEnabled() && session.isTrackOfScore(),
                "the play page has the autoplay button, enabled while the song of the score is open");

        if (autoplay != nullptr)
        {
            autoplay->onClick();
            play.tick();
            const auto started = session.isScoreAutoplaying() && autoplay->getButtonText() == stopText;
            autoplay->onClick();
            play.tick();
            expect (started && ! session.isScoreAutoplaying() && autoplay->getButtonText() == autoplayText, "it starts and stops autoplay");

            session.loadTrack (other);
            play.tick();
            expect (! autoplay->isEnabled(), "and is disabled while another song is open");
            session.loadTrack (song);
        }

        // 대신 칠 악기: 처음에는 전부. 화면에는 짧은 이름으로 보인다.
        const auto kickAndSnare = hvd::voiceBit (hvd::ScoreVoice::kick) | hvd::voiceBit (hvd::ScoreVoice::snare);
        expect (session.getAutoplayVoices() == hvd::allVoices
                    && scorecontrols::voicesText (hvd::allVoices) == juce::String::fromUTF8 ("전부")
                    && scorecontrols::voicesText (hvd::feetVoices) == juce::String::fromUTF8 ("발만")
                    && scorecontrols::voicesText (hvd::handVoices) == juce::String::fromUTF8 ("손만")
                    && scorecontrols::voicesText (hvd::voiceBit (hvd::ScoreVoice::kick)) == juce::String::fromUTF8 ("킥")
                    && scorecontrols::voicesText (kickAndSnare) == juce::String::fromUTF8 ("악기 2")
                    && scorecontrols::voicesText (0) == juce::String::fromUTF8 ("없음"),
                "the instruments autoplay plays for you are all of them to begin with, and are named shortly");
    }

    //==============================================================================
    // 6. 받아 적기의 바탕: 친 것을 악보에 얹기, 곡 없이 친 것으로 악보 만들기, 무엇을 받아 적게 되는지.
    {
        // 템포 120, 곡의 1초가 첫 박: 16분음표 한 칸이 0.125초다.
        hvd::Score base;
        base.tempo = hvd::TempoMap (120.0, 1.0);
        base.notes.push_back ({ 0, "kick", 1.0f, 0, {} });
        base.notes.push_back ({ 1920, "crash1", 0.9f, 0, {} });

        // 첫 바퀴: 첫 마디 앞의 킥(버린다), 첫 박의 킥(적힌 것을 바꾼다), 하이햇, 둘째 박의 스네어.
        // 둘째 바퀴: 같은 스네어를 20ms 늦게, 조금 세게 한 번 더. 그리고 하이햇 하나 더.
        const std::vector<std::vector<hvd::PlayedHit>> passes { { { 0.500, "kick", 1.0f, false },
                                                                  { 1.008, "kick", 0.7f, false },
                                                                  { 1.240, "hihat_closed", 0.9f, false },
                                                                  { 1.512, "snare", 0.8f, false } },
                                                                { { 1.532, "snare", 1.0f, false },
                                                                  { 1.625, "hihat_closed", 0.9f, false } } };
        auto merged = base;
        const auto added = addHitsToScore (merged, passes);

        const auto at = [&merged] (std::int64_t tick, const char* pad) { return hvd::findNote (merged, tick, pad); };
        const auto kickNote = at (0, "kick"), snareNote = at (960, "snare");
        auto flams = 0;

        for (const auto& note : merged.notes)
            flams += (note.flags & hvd::ScoreNote::flam) != 0 ? 1 : 0;

        report << "hits onto a score: " << added << " added, " << static_cast<int> (merged.notes.size()) << " notes, flams " << flams << "\n";
        expect (added == 5 && merged.notes.size() == 5 && kickNote >= 0 && snareNote >= 0 && at (480, "hihat_closed") >= 0
                    && at (1200, "hihat_closed") >= 0 && at (1920, "crash1") >= 0 && merged.notes.front().tick == 0,
                "hits played onto a score land in its cells, and hits before the first bar are left out");
        expect (kickNote >= 0 && std::abs (merged.notes[static_cast<std::size_t> (kickNote)].velocity - 0.7f) < 0.001f,
                "a hit on a note that is already there replaces it");
        expect (snareNote >= 0 && flams == 0 && std::abs (merged.notes[static_cast<std::size_t> (snareNote)].velocity - 1.0f) < 0.001f,
                "the same note played again on a later lap is one note, not a flam");

        // 박을 셋으로 나눠 적은 악보(셔플)에는 셋으로 나눠 놓는다: 박의 2/3 자리(1.333초)는 틱 640이다 (넷으로 나누면 720).
        hvd::Score shuffle;
        shuffle.tempo = hvd::TempoMap (120.0, 1.0);

        for (int beat = 0; beat < 4; ++beat)
        {
            shuffle.notes.push_back ({ beat * 960, "hihat_closed", 0.9f, 0, {} });
            shuffle.notes.push_back ({ beat * 960 + 640, "hihat_closed", 0.9f, 0, {} });
        }

        addHitsToScore (shuffle, { { { 1.0 + 0.5 * 2.0 / 3.0, "snare", 0.9f, false } } });
        expect (hvd::findNote (shuffle, 640, "snare") >= 0, "onto a shuffle score hits land in thirds of a beat");

        // 덮어쓰기: 친 악기의 옛 음표는 처음 친 칸부터 마지막으로 친 칸까지 지워진다. 치지 않은 악기와 그 밖의 칸은 그대로다.
        // 8분음표 스네어 여덟(틱 0 ~ 3360)에 사이드스틱·킥·하이햇이 섞인 마디에서, 스네어를 둘째 박(1.5초)과 넷째 박(2.5초)에만 다시 친다.
        hvd::Score old;
        old.tempo = hvd::TempoMap (120.0, 1.0);

        for (int i = 0; i < 8; ++i)
            old.notes.push_back ({ i * 480, "snare", 0.9f, 0, {} });

        old.notes.push_back ({ 1920, "sidestick", 0.9f, 0, {} });
        old.notes.push_back ({ 1920, "kick", 1.0f, 0, {} });
        old.notes.push_back ({ 1440, "hihat_closed", 0.9f, 0, {} });
        old.sortNotes();

        const std::vector<std::vector<hvd::PlayedHit>> again { { { 1.5, "snare", 1.0f, false }, { 2.5, "snare", 1.0f, false } } };
        auto replaced = old, piled = old;
        addHitsToScore (replaced, again, true);
        addHitsToScore (piled, again, false);

        auto snares = 0;

        for (const auto& note : replaced.notes)
            snares += note.pad == "snare" ? 1 : 0;

        expect (replaced.notes.size() == 7 && snares == 5 && hvd::findNote (replaced, 0, "snare") >= 0 && hvd::findNote (replaced, 480, "snare") >= 0
                    && hvd::findNote (replaced, 960, "snare") >= 0 && hvd::findNote (replaced, 2880, "snare") >= 0 && hvd::findNote (replaced, 3360, "snare") >= 0
                    && hvd::findNote (replaced, 1440, "snare") == -1 && hvd::findNote (replaced, 1920, "sidestick") == -1
                    && hvd::findNote (replaced, 1920, "kick") >= 0 && hvd::findNote (replaced, 1440, "hihat_closed") >= 0,
                "writing over replaces the notes of the played instrument between its first and last hit, and leaves the rest");
        expect (piled.notes.size() == old.notes.size(), "without writing over the old notes stay");

        // 8분음표를 치는 곧은 악보에 여섯잇단 필인(6칸의 박: 틱 160마다)이 있어도 곧은 악보다. 셋잇단 자리의 음표(320, 640)가
        // 16분음표 자리의 음표(없다)보다 많지만 박의 가운데에 음표가 많다: 박의 3/4 자리(1.375초)는 틱 720이다 (셋으로 나누면 640).
        hvd::Score straight;
        straight.tempo = hvd::TempoMap (120.0, 1.0);

        for (int beat = 0; beat < 3; ++beat)
        {
            straight.notes.push_back ({ beat * 960, "hihat_closed", 0.9f, 0, {} });
            straight.notes.push_back ({ beat * 960 + 480, "hihat_closed", 0.9f, 0, {} });
        }

        for (int i = 0; i < 6; ++i)
            straight.notes.push_back ({ 2880 + i * 160, "snare", 0.9f, 0, {} });

        // 그 여섯잇단 필인을 한 번 더 받아 적어도 같은 칸에 놓인다 (100ms씩, 6칸의 박).
        std::vector<hvd::PlayedHit> fill;

        for (int i = 0; i < 6; ++i)
            fill.push_back ({ 2.5 + i * 0.5 / 6.0 + (i % 2 == 0 ? 0.004 : -0.003), "tom_high", 0.9f, false });

        fill.push_back ({ 3.0 + 0.002, "kick", 1.0f, false });

        const auto notesBefore = straight.notes.size();
        addHitsToScore (straight, { { { 1.0 + 0.5 * 0.75, "kick", 0.9f, false } }, fill });

        auto sextuplets = straight.notes.size() == notesBefore + 8;

        for (int i = 0; i < 6 && sextuplets; ++i)
            sextuplets = hvd::findNote (straight, 2880 + i * 160, "tom_high") >= 0;

        expect (hvd::findNote (straight, 720, "kick") >= 0, "a straight score with sextuplet fills still takes hits in quarters of a beat");

        // 겹박자(6/8)의 악보는 비어 있어도 박을 셋으로 나눠 받는다: 박의 2/3 자리(1.333초)는 틱 640이다.
        hvd::Score sixEight;
        sixEight.tempo = hvd::TempoMap (120.0, 1.0);
        hvd::setTimeSignature (sixEight, 2, true);
        addHitsToScore (sixEight, { { { 1.0 + 0.5 * 2.0 / 3.0, "hihat_closed", 0.9f, false } } });
        expect (hvd::findNote (sixEight, 640, "hihat_closed") >= 0, "onto an empty 6/8 score hits land in thirds of a beat");
        expect (sextuplets && hvd::findNote (straight, 3840, "kick") >= 0, "a sextuplet fill written down onto a score lands in sixths of the beat");
    }

    {
        // 곡 없이 친 것: 템포 100으로 네 마디. 받아 적기 시작하고 2.4초(한 마디) 뒤에 들어간다. 박마다 킥·스네어, 8분음표 하이햇.
        std::vector<hvd::PlayedHit> hits;
        const auto beat = 0.6;

        for (int i = 0; i < 16; ++i)
        {
            const auto t = 2.4 + i * beat + (i % 3 == 0 ? 0.006 : -0.004);
            hits.push_back ({ t, i % 2 == 0 ? "kick" : "snare", 1.0f, false });
            hits.push_back ({ t + 0.002, "hihat_closed", 0.9f, false });
            hits.push_back ({ t + beat * 0.5, "hihat_closed", 0.9f, false });

            if (i == 0)
                hits.push_back ({ t + 0.001, "crash1", 0.9f, false });
        }

        std::sort (hits.begin(), hits.end(), [] (const hvd::PlayedHit& a, const hvd::PlayedHit& b) { return a.seconds < b.seconds; });
        const auto made = makeFreeScoreFromHits (hits, 100.0);
        const auto& score = made.score;

        report << "a score from free playing: " << (made.error.isEmpty() ? juce::String ("made") : made.error) << ", "
               << juce::String (score.tempo.bpmAt (0.0), 2) << " BPM, " << static_cast<int> (score.notes.size()) << " notes in " << score.barCount()
               << " bars, first note at tick " << (score.notes.empty() ? -1 : static_cast<int> (score.notes.front().tick)) << "\n";
        expect (made.error.isEmpty() && std::abs (score.tempo.bpmAt (0.0) - 100.0) < 0.5 && score.notes.size() == hits.size() && score.barCount() == 4
                    && ! score.notes.empty() && score.notes.front().tick == 0 && hvd::findNote (score, 0, "crash1") >= 0
                    && hvd::findNote (score, 960, "snare") >= 0 && ! score.hasSong() && std::abs (score.secondsOfTick (0.0)) < 1.0e-9,
                "playing with no song becomes a score: tempo found, the count-in bar left out, beat 0 at zero");

        // 짧게 친 것은 박자를 찾지 못한다: 프로그램 템포(120)로, 처음 친 것을 첫 박에 놓는다.
        const std::vector<hvd::PlayedHit> few { { 0.30, "kick", 1.0f, false },         { 0.55, "hihat_closed", 0.9f, false },
                                                { 0.80, "snare", 1.0f, false },        { 1.05, "hihat_closed", 0.9f, false },
                                                { 1.30, "kick", 1.0f, false },         { 1.80, "snare", 1.0f, false } };
        const auto small = makeFreeScoreFromHits (few, 120.0);
        expect (small.error.isEmpty() && small.score.notes.size() == 6 && std::abs (small.score.tempo.bpmAt (0.0) - 120.0) < 1.0e-6
                    && hvd::findNote (small.score, 0, "kick") >= 0 && hvd::findNote (small.score, 480, "hihat_closed") >= 0
                    && hvd::findNote (small.score, 960, "snare") >= 0 && hvd::findNote (small.score, 1920, "kick") >= 0
                    && hvd::findNote (small.score, 2880, "snare") >= 0,
                "a few hits with no song are set at the program tempo, the first hit on the first beat");
        expect (makeFreeScoreFromHits ({}, 120.0).error.isNotEmpty(), "no hits make no score");
    }

    {
        // 무엇을 받아 적게 되는지: 고른 악보의 곡이 열려 있으면 거기에 더하고, 다른 곡이 열려 있으면 그 곡의 새 악보,
        // 곡 없는 악보는 음표가 있으면 거기에 더하고 비어 있으면(열린 곡도 없으면) 친 것으로 채운다.
        using Kind = Session::ScoreRecording;
        session.selectScore (firstName);
        session.loadTrack (song);
        const auto onItsSong = session.getScoreRecordingTarget();
        session.loadTrack (other);
        session.selectScore (firstName);
        const auto onAnotherSong = session.getScoreRecordingTarget();

        session.newScore ("blank");
        const auto blankWithSong = session.getScoreRecordingTarget();
        session.unloadTrack();
        const auto blankAlone = session.getScoreRecordingTarget();
        session.changeScore ([] (hvd::Score& score) { score.notes.push_back ({ 0, "kick", 1.0f, 0, {} }); });
        const auto freeWithNotes = session.getScoreRecordingTarget();
        session.loadTrack (other);
        const auto freeWithNotesAndSong = session.getScoreRecordingTarget();
        session.removeScore();
        const auto noScore = session.getScoreRecordingTarget();
        session.unloadTrack();
        const auto nothing = session.getScoreRecordingTarget();

        expect (onItsSong == Kind::overdub && onAnotherSong == Kind::newForSong && blankWithSong == Kind::newForSong && blankAlone == Kind::freehand
                    && freeWithNotes == Kind::overdub && freeWithNotesAndSong == Kind::overdub && noScore == Kind::newForSong && nothing == Kind::none,
                "what gets written down follows the song and the score that are open");
        expect (session.startScoreRecording (0.0).isNotEmpty() && ! session.isScoreRecording(), "with no song and no score, writing down says why not");

        session.selectScore (firstName);
        session.loadTrack (song);

        // 마디 되풀이: 곡이 이어진 악보는 반주의 구간 반복이 그 마디들로 정해진다 (곡을 열면 그 곡의 가장 새 악보가 골라진다).
        const auto* opened = scores.getCurrent();
        const auto perBar = opened != nullptr ? static_cast<double> (opened->ticksPerBar()) : 3840.0;
        const auto wantedStart = opened != nullptr ? opened->secondsOfTick (perBar) : 0.0;
        const auto wantedEnd = opened != nullptr ? opened->secondsOfTick (3.0 * perBar) : 0.0;
        auto loopFirst = -1, loopLast = -1;
        const auto noneYet = ! session.getScoreLoop (loopFirst, loopLast);
        session.setScoreLoop (1, 2);
        auto& track = session.getTrack();
        report << "a loop of bars 2 and 3: the song loops " << juce::String (track.getLoopStart(), 3) << " ~ " << juce::String (track.getLoopEnd(), 3)
               << " s (bars start at " << juce::String (wantedStart, 3) << " and " << juce::String (wantedEnd, 3) << " s)\n";
        expect (opened != nullptr && session.isTrackOfScore() && noneYet && track.isLoopEnabled()
                    && std::abs (track.getLoopStart() - wantedStart) < 1.0e-6 && std::abs (track.getLoopEnd() - wantedEnd) < 1.0e-6
                    && session.getScoreLoop (loopFirst, loopLast) && loopFirst == 1 && loopLast == 2,
                "a loop of bars of a score with a song is the loop of the song over those bars");
        session.setScoreLoop (0, 0);
        expect (! track.isLoopEnabled() && ! session.getScoreLoop (loopFirst, loopLast), "and turning it off turns the loop of the song off");
        track.setLoop (0.0, 0.0, false);
    }

    //==============================================================================
    // 7. 자동연주: 곡을 따라 악보의 자리에서 치는지, 멈추면 그만두는지, 곡 없는 악보는 제 템포로 치고 끝에서 멈추는지.
    //    소리 장치가 돌아야 한다. 장치에는 무음을 내보낸다.
    if (! session.getAudio().getStatus().open)
    {
        report << "autoplay timing not checked: the output device is not open\n";
        return ok;
    }

    struct Played
    {
        std::uint64_t time = 0;
        double song = 0.0;
        int pad = -1;
    };

    std::vector<Played> played;
    session.onHit = [&played, &session] (const hvd::HitEvent& event)
    {
        if (event.origin.source != hvd::HitSource::autoplay)
            return;

        const auto rate = session.getEngine().getSampleRate();
        played.push_back ({ event.time, session.getAudio().getTrackSyncAt (event.time).positionAt (event.time, rate), event.pad });
    };

    const auto run = [&session] (int milliseconds)
    {
        for (int i = 0; i < milliseconds / 10; ++i)
        {
            session.poll();
            juce::Thread::sleep (10);
        }

        session.poll();
    };

    // 곡의 1초가 첫 박, 템포 120: 박마다 킥, 그 사이에 스네어. 셋째 박의 스네어에는 40ms 뒤의 타격이 하나 붙는다.
    hvd::Score follow;
    follow.name = "follow";
    follow.songFile = song.getFullPathName().toStdString();
    follow.songSize = song.getSize();
    follow.tempo = hvd::TempoMap (120.0, 1.0);

    for (int i = 0; i < 8; ++i)
    {
        follow.notes.push_back ({ i * 960, "kick", 1.0f, 0, {} });
        follow.notes.push_back ({ i * 960 + 480, "snare", 0.8f, 0, {} });
    }

    follow.notes[5].extras.push_back ({ 40.0f, 0.5f });
    follow.sortNotes();
    session.addScore (follow, "follow");
    run (100);

    // 좌우 방향키: 곡을 한 마디씩 옮긴다 (곡의 1초가 첫 마디, 한 마디가 2초). 멈춰 있어도 옮겨진다.
    {
        const auto forward = session.stepScoreBar (1);
        run (150);
        const auto atFirst = session.getTrack().getPosition();
        const auto next = session.stepScoreBar (1);
        run (150);
        const auto atSecond = session.getTrack().getPosition();
        const auto back = session.stepScoreBar (-1);
        run (150);

        report << "a bar at a time: bar " << forward << " at " << juce::String (atFirst, 2) << " s, bar " << next << " at " << juce::String (atSecond, 2)
               << " s, back to bar " << back << " at " << juce::String (session.getTrack().getPosition(), 2) << " s\n";
        expect (forward == 0 && std::abs (atFirst - 1.0) < 0.05 && next == 1 && std::abs (atSecond - 3.0) < 0.05
                    && back == 0 && std::abs (session.getTrack().getPosition() - 1.0) < 0.05,
                "the arrow keys move the song a bar at a time");
        session.getTrack().seek (0.0);
        run (100);
    }

    const auto* kit = session.getKit();
    const auto kick = kit != nullptr ? kit->findPad ("kick") : -1;
    expect (session.playScore (0.0).isEmpty() && session.isScoreAutoplaying() && session.getTrack().isPlaying() && ! session.getScorePlayer().isFree(),
            "autoplay starts the song of the score");
    run (2300);    // 곡의 0.75초에서 시작해 3초 남짓까지: 첫 네 박(1.0 ~ 2.75초)의 음표 여덟과 붙은 타격 하나

    {
        auto inPlace = true;
        auto worst = 0.0;
        auto kicks = 0;
        std::vector<double> expected;

        for (int i = 0; i < 4; ++i)
        {
            expected.push_back (1.0 + 0.5 * i);
            expected.push_back (1.25 + 0.5 * i);
        }

        expected.push_back (1.0 + 0.5 * 2 + 0.25 + 0.040);    // notes[5]: 셋째 박 뒤의 스네어에 붙은 타격
        std::sort (expected.begin(), expected.end());

        std::vector<double> got;

        for (const auto& hit : played)
        {
            if (hit.song < 2.9)
                got.push_back (hit.song);

            kicks += hit.pad == kick ? 1 : 0;
        }

        std::sort (got.begin(), got.end());
        inPlace = got.size() == expected.size();

        for (std::size_t i = 0; i < got.size() && i < expected.size(); ++i)
            worst = std::max (worst, std::abs (got[i] - expected[i]));

        report << "autoplay on a song: " << static_cast<int> (got.size()) << " of " << static_cast<int> (expected.size())
               << " hits in the first four beats, worst " << juce::String (worst * 1000.0, 2) << " ms off, song at "
               << juce::String (session.getTrack().getPosition(), 2) << " s\n";
        expect (inPlace && worst < 0.002 && kicks >= 4, "the drums play the notes of the score at their places in the song");
        expect (session.getScoreTick() > 3.0 * 960.0, "the playhead follows the song");
    }

    // 멈추면 넘겨 둔 타격도 울리지 않는다.
    session.stopScore();
    run (60);
    const auto afterStop = played.size();
    run (500);
    expect (! session.isScoreAutoplaying() && ! session.getTrack().isPlaying() && played.size() == afterStop, "stopping autoplay stops the song and the drums at once");

    // 가운데부터: 그 앞의 음표는 치지 않는다.
    played.clear();
    expect (session.playScore (4.0 * 960.0).isEmpty(), "autoplay starts from a later bar");
    run (700);
    auto fromThere = ! played.empty();

    for (const auto& hit : played)
        fromThere = fromThere && hit.song > 3.0 - 0.002;

    expect (fromThere, "and plays from there on");

    // 구간 반복: 곡의 1초 ~ 2초(첫 두 박)를 돌린다. 바퀴마다 구간의 음표 넷(1.0, 1.25, 1.5, 1.75초)을 차례로 치고,
    // 구간 끝(2.0초)의 음표와 그 뒤의 음표는 치지 않는다. 이음매 너머의 첫 박은 미리 넘겨 두어야 제때 울린다.
    session.stopScore();
    run (100);
    played.clear();
    session.getTrack().setLoop (1.0, 2.0, true);
    expect (session.playScore (0.0).isEmpty(), "autoplay starts with a loop set");
    run (3600);    // 0.75초에서 시작해 세 바퀴 남짓
    session.stopScore();
    run (100);

    {
        auto inLoop = played.size() >= 12;
        auto worst = 0.0;
        auto previous = -1;

        for (const auto& hit : played)
        {
            // 이음매가 든 조각의 타격은 구간 끝을 조금 넘긴 자리로 읽힐 수 있다: 한 바퀴 앞으로 접는다.
            const auto place = hit.song >= 1.998 ? hit.song - 1.0 : hit.song;
            const auto step = juce::roundToInt ((place - 1.0) / 0.25);

            worst = std::max (worst, std::abs (place - (1.0 + 0.25 * step)));
            inLoop = inLoop && step >= 0 && step < 4 && (previous < 0 || step == (previous + 1) % 4);
            previous = step;
        }

        report << "autoplay in a loop: " << static_cast<int> (played.size()) << " hits, worst " << juce::String (worst * 1000.0, 2) << " ms off\n";
        expect (inLoop && worst < 0.003, "in a loop the drums play the notes of the loop, lap after lap, the first beat on time");
    }

    session.getTrack().setLoop (0.0, 0.0, false);

    // 곡을 멈추면(반주 줄의 [정지]) 자동연주도 그만둔다. 다시 그냥 틀면 드럼은 치지 않는다.
    expect (session.playScore (4.0 * 960.0).isEmpty(), "autoplay starts again");
    run (300);
    session.getTrack().setPlaying (false);
    run (100);
    played.clear();
    session.getTrack().setPlaying (true);
    run (500);
    expect (! session.isScoreAutoplaying() && played.empty() && session.getScoreTick() > 0.0, "pausing the song ends autoplay; playing the song again moves only the playhead");
    session.getTrack().setPlaying (false);

    // 대신 칠 악기: 킥만 고르면 킥만 친다 (스네어는 직접 칠 몫이다). 듣는 중에 전부로 바꾸면 바로 스네어도 친다.
    {
        played.clear();
        session.setAutoplayVoices (hvd::voiceBit (hvd::ScoreVoice::kick));
        expect (session.playScore (0.0).isEmpty(), "autoplay starts with only the kick chosen");
        run (1500);    // 곡의 0.75초에서 2.2초쯤까지: 킥 1.0, 1.5, 2.0초
        const auto numKicks = static_cast<int> (played.size());
        const auto kicksOnly = std::all_of (played.begin(), played.end(), [kick] (const Played& hit) { return hit.pad == kick; });

        session.setAutoplayVoices (hvd::allVoices);
        run (900);     // 3.1초쯤까지: 스네어 2.25, 2.75초가 들어온다
        session.stopScore();
        run (100);

        auto others = 0;
        auto closest = 1.0;    // 같은 패드를 잇달아 친 간격 가운데 가장 짧은 것: 악기를 바꿀 때 같은 음표를 두 번 치지 않는다

        for (std::size_t i = 0; i < played.size(); ++i)
        {
            others += played[i].pad != kick ? 1 : 0;

            for (std::size_t j = 0; j < i; ++j)
                if (played[j].pad == played[i].pad)
                    closest = std::min (closest, std::abs (played[i].song - played[j].song));
        }

        report << "autoplay of chosen instruments: " << numKicks << " kicks alone, then " << others << " other hits, closest repeat "
               << juce::String (closest * 1000.0, 1) << " ms\n";
        expect (kicksOnly && numKicks >= 3 && others >= 2 && closest > 0.2,
                "with the kick chosen the drums play only the kick; choosing all brings the rest in at once, nothing played twice");
    }

    // 곡의 박을 따르는 메트로놈: 메트로놈을 켜고 악보의 곡을 틀면(자동연주 없이도) 클릭이 곡의 박(1.0, 1.5, 2.0초 …)에 놓인다.
    // 곡을 멈추면 마지막 박에 이어서 제 템포로 센다.
    {
        auto& engine = session.getEngine();
        session.getTrack().seek (0.6);
        run (100);
        engine.setMetronomeOn (true);
        run (150);    // 곡이 멈춰 있는 동안에는 스스로 센다
        const auto aloneBefore = ! engine.isMetronomeFollowing() && engine.getBeatCount() > 0;
        const auto countBefore = engine.getBeatCount();

        session.getTrack().setPlaying (true);
        run (1700);    // 곡의 0.6초에서 2.3초쯤까지: 박 1.0, 1.5, 2.0초
        const auto following = engine.isMetronomeFollowing();
        const auto last = engine.getLastBeatTime();
        const auto at = session.getAudio().getTrackSyncAt (last).positionAt (last, engine.getSampleRate());
        const auto beats = (at - 1.0) / 0.5;
        const auto off = std::abs (beats - std::round (beats)) * 0.5;
        const auto countPlaying = static_cast<int> (engine.getBeatCount() - countBefore);

        session.getTrack().setPlaying (false);
        run (150);
        const auto released = ! engine.isMetronomeFollowing();
        const auto countPaused = engine.getBeatCount();
        run (1100);
        const auto goesOn = engine.getBeatCount() >= countPaused + 2;
        engine.setMetronomeOn (false);
        run (50);

        report << "metronome on the beats of the song: last click at " << juce::String (at, 4) << " s (" << juce::String (off * 1000.0, 2)
               << " ms off the beat), " << countPlaying << " clicks while playing\n";
        expect (aloneBefore && following && off < 0.002 && countPlaying >= 3 && countPlaying <= 5,
                "with the metronome on, playing the song of a score puts the clicks on the beats of the song");
        expect (released && goesOn, "pausing the song lets the metronome count on by itself");
    }

    // 곡 없는 악보: 템포 240으로 박마다 여덟 번. 엔진 시계로 0.25초 간격이고, 마지막 마디가 끝나면 스스로 멈춘다.
    hvd::Score free;
    free.name = "free";
    free.tempo = hvd::TempoMap (240.0, 0.0);

    for (int i = 0; i < 8; ++i)
        free.notes.push_back ({ i * 960, i % 2 == 0 ? "kick" : "snare", 1.0f, 0, {} });

    session.addScore (free, "free");
    run (50);
    played.clear();
    expect (session.playScore (0.0).isEmpty() && session.getScorePlayer().isFree() && session.isScoreAutoplaying()
                && std::abs (session.getEngine().getTempo() - 240.0f) < 0.01f,
            "a score with no song plays the drums alone at its tempo");
    run (1200);
    expect (session.getScoreTick() > 2.0 * 960.0, "the playhead of a score with no song moves by the engine clock");
    run (1500);

    {
        const auto rate = session.getEngine().getSampleRate();
        auto even = played.size() == 8;
        auto worst = 0.0;

        for (std::size_t i = 1; i < played.size(); ++i)
            worst = std::max (worst, std::abs (static_cast<double> (played[i].time - played[i - 1].time) / rate - 0.25));

        report << "autoplay with no song: " << static_cast<int> (played.size()) << " of 8 hits, intervals within " << juce::String (worst * 1000.0, 3) << " ms\n";
        expect (even && worst < 0.0005, "its notes are a quarter of a second apart to the sample");
        expect (! session.isScoreAutoplaying() && ! session.getScorePlayer().isFree(), "it stops by itself after the last bar");
    }

    // 곡 없는 악보의 마디 되풀이: 첫 마디(네 박, 1초)만 돈다. 킥과 스네어가 번갈아 0.25초 간격으로 이어지고(이음매에서도),
    // 악보(2초)가 끝날 때가 지나도 멈출 때까지 돈다.
    {
        played.clear();
        session.setScoreLoop (0, 1);
        auto loopFirst = -1, loopLast = -1;
        const auto set = session.getScoreLoop (loopFirst, loopLast) && loopFirst == 0 && loopLast == 0;
        expect (set && session.playScore (0.0).isEmpty() && session.getScorePlayer().isFree(), "a score with no song plays a loop of its bars");
        run (3300);
        const auto stillGoing = session.isScoreAutoplaying() && session.getScoreTick() < 3840.0 + 1.0;
        session.stopScore();
        run (100);

        const auto rate = session.getEngine().getSampleRate();
        auto worst = 0.0;
        auto inTurn = played.size() >= 10;

        for (std::size_t i = 1; i < played.size(); ++i)
        {
            worst = std::max (worst, std::abs (static_cast<double> (played[i].time - played[i - 1].time) / rate - 0.25));
            inTurn = inTurn && played[i].pad != played[i - 1].pad;
        }

        report << "a loop of bars with no song: " << static_cast<int> (played.size()) << " hits, intervals within " << juce::String (worst * 1000.0, 3) << " ms\n";
        expect (stillGoing && inTurn && worst < 0.0005, "the loop goes round until it is stopped, in time across the seam");
        session.setScoreLoop (0, 0);
        expect (! session.getScoreLoop (loopFirst, loopLast), "and the loop is let go");
    }

    //==============================================================================
    // 8. 받아 적기: 친 것이 악보에 놓이는지. 사람이 친 타격은 키로 쳤다고 적은 예약 타격으로 흉내 낸다.
    const auto snare = kit != nullptr ? kit->findPad ("snare") : -1;
    const auto hat = kit != nullptr ? kit->findPad ("hihat_closed") : -1;
    const auto crash = kit != nullptr ? kit->findPad ("crash1") : -1;

    if (kit == nullptr || kick < 0 || snare < 0 || hat < 0 || crash < 0)
    {
        expect (false, "the small kit has the pads to write down with");
        session.onHit = nullptr;
        return ok;
    }

    // 엔진 시계 clock에서 seconds 뒤에 사람이 친 것처럼 친다.
    const auto hitAfter = [&session, kit] (std::uint64_t clock, double seconds, int pad, float velocity)
    {
        hvd::EngineCommand command;
        command.type = hvd::EngineCommand::Type::hitAt;
        command.pad = static_cast<std::uint16_t> (pad);
        command.velocity = velocity;
        command.time = clock + static_cast<std::uint64_t> (std::llround (std::max (0.0, seconds) * session.getEngine().getSampleRate()));
        command.origin.source = hvd::HitSource::key;
        command.kitSerial = kit->serial;
        return session.getEngine().postFromControl (command);
    };

    // 지금 장치로 나가는 곡의 자리와 그때의 엔진 시계.
    const auto songNow = [&session] (std::uint64_t& clock)
    {
        clock = session.getEngine().getClock();
        return session.getAudio().getTrackSync().positionAt (clock, session.getEngine().getSampleRate());
    };

    using Recording = Session::ScoreRecording;
    session.setSetting ("countIn", false);    // 8-5까지는 카운트인 없이 본다 (8-6부터 켠다)

    // 8-1. 곡의 악보에 더하기: follow 악보(템포 120, 곡의 1초가 첫 박)를 자동연주와 함께 틀고 그 위에 친다.
    session.selectScore ("follow");
    run (50);
    played.clear();
    const auto followBefore = *scores.getCurrent();
    expect (session.isTrackOfScore() && session.getScoreRecordingTarget() == Recording::overdub && session.startScoreRecording (0.0).isEmpty()
                && session.isScoreRecording() && session.isScoreAutoplaying() && session.getTrack().isPlaying(),
            "writing down onto the score of the open song starts the song and the drums");
    run (200);

    {
        std::uint64_t clock = 0;
        const auto now = songNow (clock);    // 0.95초쯤
        auto posted = true;

        // 16분음표 엇박의 하이햇 넷(6ms 늦게), 킥이 적힌 자리의 스네어, 스네어가 적힌 자리의 킥, 적힌 킥과 같은 자리의 여린 킥.
        for (const auto place : { 1.625, 1.875, 2.125, 2.375 })
            posted = hitAfter (clock, place + 0.006 - now, hat, 0.9f) && posted;

        posted = hitAfter (clock, 2.0 + 0.005 - now, snare, 0.9f) && posted;
        posted = hitAfter (clock, 2.25 - 0.004 - now, kick, 1.0f) && posted;
        posted = hitAfter (clock, 2.5 + 0.003 - now, kick, 0.6f) && posted;
        expect (posted && now < 1.4, "hits are played along with the song");
    }

    run (1700);    // 곡이 2.85초쯤. 친 지 0.5초가 지난 것은 이미 악보에 있다
    const auto seenWhilePlaying = hvd::findNote (*scores.getCurrent(), 1200, "hihat_closed") >= 0;
    run (600);
    expect (session.stopScoreRecording().isEmpty() && ! session.isScoreRecording() && ! session.isScoreAutoplaying() && ! session.getTrack().isPlaying(),
            "finishing stops the song and the drums");
    run (100);

    {
        const auto& onScore = *scores.getCurrent();
        const auto has = [&onScore] (std::int64_t tick, const char* pad) { return hvd::findNote (onScore, tick, pad) >= 0; };
        const auto softKick = hvd::findNote (onScore, 2880, "kick");

        // 받아 적는 동안에도 적혀 있던 음표는 한 번씩 제자리에서 울린다 (악보가 바뀔 때마다 넘겨 둔 타격을 다시 넘긴다).
        std::vector<double> expected, got;

        for (int i = 0; i < 4; ++i)
        {
            expected.push_back (1.0 + 0.5 * i);
            expected.push_back (1.25 + 0.5 * i);
        }

        expected.push_back (2.25 + 0.040);
        std::sort (expected.begin(), expected.end());

        for (const auto& hit : played)
            if (hit.song < 2.9)
                got.push_back (hit.song);

        std::sort (got.begin(), got.end());
        auto worst = 0.0;

        for (std::size_t i = 0; i < got.size() && i < expected.size(); ++i)
            worst = std::max (worst, std::abs (got[i] - expected[i]));

        report << "written down on a song: " << session.getNumRecordedHits() << " hits, " << static_cast<int> (onScore.notes.size()) << " notes ("
               << static_cast<int> (followBefore.notes.size()) << " before), the drums played " << static_cast<int> (got.size()) << " of "
               << static_cast<int> (expected.size()) << " notes meanwhile, worst " << juce::String (worst * 1000.0, 2) << " ms off\n";
        expect (seenWhilePlaying, "notes appear on the score while the song goes on");
        expect (session.getNumRecordedHits() == 7 && onScore.notes.size() == followBefore.notes.size() + 6
                    && has (1200, "hihat_closed") && has (1680, "hihat_closed") && has (2160, "hihat_closed") && has (2640, "hihat_closed")
                    && has (1920, "snare") && has (2400, "kick")
                    && softKick >= 0 && std::abs (onScore.notes[static_cast<std::size_t> (softKick)].velocity - 0.6f) < 0.001f,
                "the hits are written into their cells, on top of the notes that were there");
        expect (got.size() == expected.size() && worst < 0.002, "meanwhile the drums play each note of the score once, in place");
        expect (session.undoScore().isEmpty() && sameScore (*scores.getCurrent(), followBefore), "all that was written down is one step to undo");
    }

    // 8-2. 구간을 돌며 겹쳐 적기: 곡의 1초 ~ 2초를 돌린다. 첫 바퀴에 1.375초의 하이햇, 둘째 바퀴에 같은 하이햇을 20ms 늦게
    // 조금 세게 한 번 더, 그리고 1.625초의 하이햇. 바퀴마다 따로 놓으므로 두 번 친 하이햇은 플램이 아니라 음표 하나다.
    played.clear();
    session.getTrack().setLoop (1.0, 2.0, true);
    expect (session.startScoreRecording (0.0).isEmpty() && session.isScoreRecording(), "writing down starts with a loop set");
    run (200);

    {
        std::uint64_t clock = 0;
        const auto now = songNow (clock);
        const auto secondLap = 2.0 - now;    // 둘째 바퀴가 시작할 때까지
        const auto posted = hitAfter (clock, 1.375 - now, hat, 0.8f) && hitAfter (clock, secondLap + 0.375 + 0.020, hat, 0.9f)
                         && hitAfter (clock, secondLap + 0.625, hat, 0.9f);
        expect (posted && now < 1.2, "hits are played on two laps");
    }

    run (4200);    // 네 바퀴 남짓
    session.stopScoreRecording();
    run (100);
    session.getTrack().setLoop (0.0, 0.0, false);

    {
        const auto& onScore = *scores.getCurrent();
        const auto twice = hvd::findNote (onScore, 720, "hihat_closed");
        auto laterLaps = 0;
        auto worst = 0.0;

        // 적힌 하이햇은 다음 바퀴부터 드럼이 쳐 준다 (원래 악보에는 하이햇이 없다).
        for (const auto& hit : played)
        {
            if (hit.pad != hat)
                continue;

            ++laterLaps;
            worst = std::max (worst, std::min (std::abs (hit.song - 1.375), std::abs (hit.song - 1.625)));
        }

        report << "written down in a loop: " << static_cast<int> (onScore.notes.size()) << " notes (" << static_cast<int> (followBefore.notes.size())
               << " before), the drums played the new notes " << laterLaps << " times on later laps, worst " << juce::String (worst * 1000.0, 2) << " ms off\n";
        expect (onScore.notes.size() == followBefore.notes.size() + 2 && twice >= 0 && hvd::findNote (onScore, 1200, "hihat_closed") >= 0
                    && (onScore.notes[static_cast<std::size_t> (std::max (0, twice))].flags & hvd::ScoreNote::flam) == 0
                    && std::abs (onScore.notes[static_cast<std::size_t> (std::max (0, twice))].velocity - 0.9f) < 0.001f,
                "in a loop the laps pile up, and a note played on two laps is one note");
        expect (laterLaps >= 2 && worst < 0.003, "the drums play what was written down from the next lap on");
        session.undoScore();
    }

    // 8-3. 열린 곡의 새 악보: 고른 악보의 곡이 아닌 곡(6초)을 틀고 친다. 템포 150, 곡의 0.6초가 첫 박인 세 마디.
    // 곡이 끝나면 저절로 마치고, 친 것에서 템포와 첫 박을 찾아 그 곡의 악보를 만들어 고른다.
    session.loadTrack (other);
    run (150);
    const auto namesBefore = scores.getNames().size();
    expect (! session.isTrackOfScore() && session.getScoreRecordingTarget() == Recording::newForSong && session.startScoreRecording (0.0).isEmpty()
                && session.getScoreRecordingKind() == Recording::newForSong && session.getTrack().isPlaying() && ! session.isScoreAutoplaying(),
            "with another song open, writing down plays that song and leaves the drums alone");
    run (200);
    auto numFree = 0;

    {
        std::uint64_t clock = 0;
        const auto now = songNow (clock);
        auto posted = now < 0.5;

        for (int i = 0; i < 12; ++i)
        {
            const auto t = 0.6 + 0.4 * i + (i % 3 == 0 ? 0.003 : -0.002) - now;
            posted = hitAfter (clock, t, i % 2 == 0 ? kick : snare, 1.0f) && posted;
            posted = hitAfter (clock, t + 0.001, hat, 0.9f) && posted;
            posted = hitAfter (clock, t + 0.2, hat, 0.9f) && posted;
            numFree += 3;
        }

        posted = hitAfter (clock, 0.6 + 0.004 - now, crash, 0.9f) && posted;
        ++numFree;
        expect (posted, "three bars are played along with it");
    }

    run (6300);    // 곡이 끝난다

    {
        const auto* made = scores.getCurrent();
        const auto firstTick = made != nullptr && ! made->notes.empty() ? made->notes.front().tick : -1;

        report << "a new score written down on a song: " << (made != nullptr ? juce::String (made->tempo.bpmAt (1.0), 2) : juce::String ("-")) << " BPM, "
               << (made != nullptr ? static_cast<int> (made->notes.size()) : 0) << " of " << numFree << " notes, first note at tick " << static_cast<int> (firstTick)
               << " (" << (made != nullptr ? juce::String (made->secondsOfTick (static_cast<double> (firstTick)), 3) : juce::String ("-")) << " s)\n";
        expect (! session.isScoreRecording() && ! session.getTrack().isPlaying() && session.takeRecordingMessage().isEmpty(),
                "when the song ends, writing down finishes by itself");
        expect (scores.getNames().size() == namesBefore + 1 && made != nullptr && session.isTrackOfScore()
                    && scores.getCurrentName() == other.getFileNameWithoutExtension() && std::abs (made->songSeconds - 6.0) < 0.05,
                "the hits become a new score of that song, and it is chosen");
        expect (made != nullptr && std::abs (made->tempo.bpmAt (1.0) - 150.0) < 0.5 && static_cast<int> (made->notes.size()) == numFree
                    && firstTick >= 0 && firstTick % 3840 == 0 && std::abs (made->secondsOfTick (static_cast<double> (firstTick)) - 0.6) < 0.015
                    && hvd::findNote (*made, firstTick, "crash1") >= 0 && hvd::findNote (*made, firstTick + 960, "snare") >= 0,
                "its tempo and first beat are found from the hits");
    }

    // 8-4. 곡 없는 빈 악보: 아무것도 틀지 않고 친 것에서 박자를 찾아 그 악보를 채운다. 마칠 때까지 받아 적는다.
    session.unloadTrack();
    session.getEngine().setTempo (150.0f);
    session.newScore ("freehand");
    run (100);
    expect (session.getScoreRecordingTarget() == Recording::freehand && session.startScoreRecording (0.0).isEmpty()
                && session.getScoreRecordingKind() == Recording::freehand && ! session.isScoreAutoplaying(),
            "an empty score with no song is written down by hand, nothing playing");

    {
        const auto clock = session.getEngine().getClock();
        auto posted = true;

        for (int i = 0; i < 12; ++i)
        {
            const auto t = 0.5 + 0.4 * i + (i % 3 == 0 ? 0.003 : -0.002);
            posted = hitAfter (clock, t, i % 2 == 0 ? kick : snare, 1.0f) && posted;
            posted = hitAfter (clock, t + 0.001, hat, 0.9f) && posted;
            posted = hitAfter (clock, t + 0.2, hat, 0.9f) && posted;
        }

        posted = hitAfter (clock, 0.5 + 0.004, crash, 0.9f) && posted;
        expect (posted, "three bars are played with no song");
    }

    run (5600);

    {
        const auto still = session.isScoreRecording();
        const auto error = session.stopScoreRecording();
        const auto* made = scores.getCurrent();
        const auto filled = made != nullptr ? static_cast<int> (made->notes.size()) : 0;

        report << "written down with no song: " << (error.isEmpty() ? juce::String ("made") : error) << ", "
               << (made != nullptr ? juce::String (made->tempo.bpmAt (0.0), 2) : juce::String ("-")) << " BPM, " << filled << " of " << numFree << " notes in "
               << (made != nullptr ? made->barCount() : 0) << " bars\n";
        expect (still && error.isEmpty() && made != nullptr && scores.getCurrentName() == "freehand" && ! made->hasSong() && filled == numFree
                    && std::abs (made->tempo.bpmAt (0.0) - 150.0) < 0.5 && made->barCount() == 3 && made->notes.front().tick == 0
                    && hvd::findNote (*made, 0, "crash1") >= 0 && hvd::findNote (*made, 960, "snare") >= 0
                    && std::abs (session.getEngine().getTempo() - 150.0f) < 0.5f,
                "the empty score is filled with what was played: tempo found, first hit on the first beat");
        expect (session.undoScore().isEmpty() && scores.getCurrent() != nullptr && scores.getCurrent()->notes.empty(), "and one undo empties it again");
    }

    // 8-5. 곡 없는 악보에서 마디를 돌며 겹쳐 적기: free 악보(템포 240)의 첫 마디(1초)를 돌린다.
    // 첫 바퀴의 0.125초(틱 480)와 둘째 바퀴의 같은 자리(12ms 늦게, 조금 세게)에 친 하이햇은 음표 하나다.
    session.selectScore ("free");
    run (50);
    session.setScoreLoop (0, 1);

    {
        const auto notesBefore = scores.getCurrent()->notes.size();
        expect (session.getScoreRecordingTarget() == Recording::overdub && session.startScoreRecording (0.0).isEmpty() && session.getScorePlayer().isFree(),
                "writing down onto a score with no song plays its loop of bars");
        run (60);

        {
            const auto clock = session.getEngine().getClock();
            auto at = 0.0;
            const auto started = session.getScorePlayer().freeSecondsAt (clock, at);
            expect (started && at < 0.1 && hitAfter (clock, 0.125 - at, hat, 0.8f) && hitAfter (clock, 1.0 + 0.125 + 0.012 - at, hat, 0.9f),
                    "hits are played on two laps of the loop");
        }

        run (3200);
        const auto stillWriting = session.isScoreRecording();
        session.stopScoreRecording();
        run (100);

        const auto& onScore = *scores.getCurrent();
        const auto twice = hvd::findNote (onScore, 480, "hihat_closed");
        expect (stillWriting && onScore.notes.size() == notesBefore + 1 && twice >= 0
                    && (onScore.notes[static_cast<std::size_t> (std::max (0, twice))].flags & hvd::ScoreNote::flam) == 0
                    && std::abs (onScore.notes[static_cast<std::size_t> (std::max (0, twice))].velocity - 0.9f) < 0.001f,
                "with no song too the laps pile up, and a note played on two laps is one note");
        session.undoScore();
        session.setScoreLoop (0, 0);
    }

    // 8-6. 카운트인: follow 악보의 둘째 마디(틱 3840, 곡의 3초)부터 받아 적으면 한 마디 앞(곡의 1초)에서 시작하고,
    // 메트로놈이 꺼져 있어도 그 마디의 박 넷이 울린다. 그 마디에서 친 것은 적지 않는다.
    session.setSetting ("countIn", true);
    session.getEngine().setMetronomeOn (false);
    session.loadTrack (song);
    run (150);
    session.selectScore ("follow");
    run (100);

    {
        const auto notesBefore = scores.getCurrent()->notes.size();
        const auto beatsBefore = session.getEngine().getBeatCount();
        expect (session.isTrackOfScore() && session.startScoreRecording (3840.0).isEmpty() && session.isScoreRecording() && session.getTrack().isPlaying(),
                "writing down with a count-in starts the song");
        run (200);

        const auto countingText = scorecontrols::recordingText (session);
        std::uint64_t clock = 0;
        const auto now = songNow (clock);    // 0.95초쯤: 한 마디 앞(1초)의 조금 앞
        const auto posted = hitAfter (clock, 2.0 - now, hat, 0.9f) && hitAfter (clock, 3.0 + 0.004 - now, crash, 0.9f)
                         && hitAfter (clock, 3.25 - now, hat, 0.9f);
        run (2900);    // 곡이 3.85초쯤
        const auto counted = static_cast<int> (session.getEngine().getBeatCount() - beatsBefore);
        const auto numWritten = session.getNumRecordedHits();
        session.stopScoreRecording();
        run (100);

        const auto& onScore = *scores.getCurrent();
        report << "count-in on a song: started at " << juce::String (now - 0.2, 3) << " s, " << counted << " beats counted, " << numWritten << " hits written\n";
        expect (posted && now > 0.6 && now < 1.3, "the song starts a bar before the place to write from");
        expect (counted == 4, "the bar before is counted in with the metronome off, and no beats sound after it");
        expect (countingText == ko ("한 마디 세는 중") && ! session.isCountingIn(), "while counting in the status says so");
        expect (numWritten == 2 && onScore.notes.size() == notesBefore + 2 && hvd::findNote (onScore, 3840, "crash1") >= 0
                    && hvd::findNote (onScore, 3840 + 480, "hihat_closed") >= 0 && hvd::findNote (onScore, 1920, "hihat_closed") == -1,
                "hits in the count-in bar are not written, hits from the starting place on are");
        session.undoScore();
    }

    // 8-7. 메트로놈을 켜고 곡 없는 빈 악보에 받아 적기: 악보가 프로그램 템포(240)를 받고, 한 마디(1초)를 센 뒤 그 박에 맞춰
    // 친 것이 바로 칸에 놓인다. 악보의 끝(한 마디)을 넘어도 멈추지 않고, 마치면 마디 수가 친 데까지로 맞춰진다.
    session.unloadTrack();
    session.getEngine().setTempo (150.0f);
    session.newScore ("metronome");
    run (100);
    session.changeScore ([] (hvd::Score& score) { score.numBars = 1; });
    session.getEngine().setTempo (240.0f);
    session.getEngine().setMetronomeOn (true);
    run (50);

    {
        expect (session.getScoreRecordingTarget() == Recording::freehand && session.startScoreRecording (0.0).isEmpty()
                    && session.getScoreRecordingKind() == Recording::overdub && session.getScorePlayer().isFree()
                    && std::abs (scores.getCurrent()->tempo.bpmAt (0.0) - 240.0) < 1.0e-6,
                "with the metronome on, an empty score takes the program tempo and is written onto beat by beat");
        run (60);

        const auto clock = session.getEngine().getClock();
        auto at = 0.0;
        const auto started = session.getScorePlayer().freeSecondsAt (clock, at);    // -1.04초쯤: 한 마디 앞
        const auto posted = hitAfter (clock, -0.5 - at, hat, 0.9f) && hitAfter (clock, 0.003 - at, kick, 1.0f)
                         && hitAfter (clock, 0.125 - at, hat, 0.9f) && hitAfter (clock, 1.0 + 0.004 - at, snare, 1.0f);
        run (2900);    // 악보의 1.85초쯤: 한 마디짜리 악보의 끝(1초)을 넘었다
        const auto still = session.isScoreRecording() && session.getScorePlayer().isFree();
        session.stopScoreRecording();
        run (100);

        const auto& made = *scores.getCurrent();
        report << "written down on the metronome: started at " << juce::String (at, 3) << " s, " << static_cast<int> (made.notes.size()) << " notes in "
               << made.barCount() << " bars\n";
        expect (started && posted && at < -0.6, "a bar is counted in before the first bar");
        expect (still, "writing down goes on past the end of the score");
        expect (made.notes.size() == 3 && hvd::findNote (made, 0, "kick") >= 0 && hvd::findNote (made, 480, "hihat_closed") >= 0
                    && hvd::findNote (made, 3840, "snare") >= 0 && made.barCount() == 2,
                "the hits land on the beats of the metronome, the hit in the count-in bar is left out");
        expect (session.undoScore().isEmpty() && scores.getCurrent()->notes.empty() && std::abs (scores.getCurrent()->tempo.bpmAt (0.0) - 150.0) < 1.0e-6,
                "one undo takes the notes and the tempo back");
        session.getEngine().setMetronomeOn (false);
    }

    session.onHit = nullptr;
    return ok;
}

//==============================================================================
juce::String runScoreTool (const ScoreToolOptions& options, bool& ok)
{
    juce::String report;
    BackingLibrary backings (options.dataRoot);
    ok = true;

    // 연주 하나를 악보로 만들고 한 줄로 적는다.
    const auto describe = [&backings] (const PracticeTake& take, const juce::File& out, bool& made)
    {
        const auto song = backings.getOriginalFile (take.song);
        const auto result = makeScoreFromTake (take, song, backings.getTempoHint (song), nullptr);
        juce::String line;
        made = result.error.isEmpty();

        if (! made)
            return "not made: " + result.error;

        const auto& score = result.score;
        auto beats = 0, tripletBeats = 0, flams = 0, ghosts = 0, withExtras = 0, extras = 0;

        for (const auto& bar : hvd::layoutBars (score, 0, score.barCount()))
        {
            for (const auto& beat : bar.beats)
            {
                beats += beat.chords.empty() ? 0 : 1;
                tripletBeats += ! beat.chords.empty() && beat.isTuplet() ? 1 : 0;
            }
        }

        for (const auto& note : score.notes)
        {
            flams += (note.flags & hvd::ScoreNote::flam) != 0 ? 1 : 0;
            ghosts += (note.flags & hvd::ScoreNote::ghost) != 0 ? 1 : 0;
            withExtras += note.extras.empty() ? 0 : 1;
            extras += static_cast<int> (note.extras.size());
        }

        // 박자표와 기준점 수. 템포가 바뀌는 곡으로 읽었으면(기준점이 여럿) 가장 느린 템포와 가장 빠른 템포도 적는다.
        const auto& anchors = score.tempo.getAnchors();
        const auto [slowest, fastest] = std::minmax_element (anchors.begin(), anchors.end(),
                                                             [] (const hvd::TempoAnchor& a, const hvd::TempoAnchor& b) { return a.bpm < b.bpm; });
        juce::String meter;
        meter << score.beatsPerBar() << "/4, " << static_cast<int> (anchors.size()) << (anchors.size() == 1 ? " anchor" : " anchors");

        if (anchors.size() > 1)
            meter << " " << juce::String (slowest->bpm, 2) << " ~ " << juce::String (fastest->bpm, 2) << " BPM";

        const auto notes = static_cast<int> (score.notes.size());
        line << juce::String (score.tempo.bpmAt (0.0), 2) << " BPM, first beat " << juce::String (score.tempo.secondsAt (0.0), 3) << " s, " << meter << ", "
             << score.barCount() << " bars, " << notes << " notes of " << take.numPlayed << " hits, uncertain " << result.numUncertain
             << " (" << juce::String (100.0 * result.numUncertain / juce::jmax (1, notes), 1) << "%), merged " << result.numMerged
             << ", replayed " << result.numReplayed << ", lean " << juce::String (result.leanMs, 1) << " ms, "
             << result.division << " cells a beat, triplet beats " << tripletBeats << " of " << beats
             << ", beats set in other cells: 3 x " << result.numTripletBeats << " (" << result.numRunBeats << " by runs), 4 x " << result.numStraightBeats
             << ", 8 x " << result.numThirtySecondBeats << ", 6 x " << result.numSextupletBeats
             << ", flams " << flams << ", ghosts " << ghosts << ", notes with followers " << withExtras << " (" << extras << " hits)"
             << ", rare cells " << juce::String (100.0 * result.rareCellShare, 1) << "% width " << juce::String (result.rareCellWidth, 2)
             << " spread " << juce::String (result.spreadMs, 1) << " ms";

        if (out != juce::File())
            line << (writeScoreFile (out, score) ? ", written" : ", NOT WRITTEN");

        // 사람이 친 타격이 8분음표 하나(16분음표 두 칸) 안의 어디에 놓였는지: 16분음표 칸의 10분의 1마다 센 것.
        // 0과 10 둘레가 8분음표 자리와 그 사이의 16분음표 자리다. 그 사이(5, 15 둘레)가 두꺼우면 칸을 잘못 고르기 쉽다.
        int phases[20] {};
        auto timed = 0;

        auto taken = readTakeHits (take);
        keepLastPasses (taken);

        for (const auto& hit : taken)
        {
            if (hit.generated)
                continue;

            const auto cells = score.tempo.beatAt (hit.seconds - result.leanMs / 1000.0) * 4.0;
            const auto inEighth = cells - 2.0 * std::floor (cells / 2.0);    // 0 ~ 2
            ++phases[juce::jlimit (0, 19, static_cast<int> (std::floor (inEighth * 10.0 + 0.5)) % 20)];
            ++timed;
        }

        line << "\n    place in the eighth, per mille:";

        for (const auto count : phases)
            line << " " << juce::roundToInt (1000.0 * count / juce::jmax (1, timed));

        return line;
    };

    auto logs = options.dataRoot.getChildFile ("logs").findChildFiles (juce::File::findFiles, false, "play-*.jsonl");
    logs.sort();

    if (options.all)
    {
        auto number = 0;

        for (const auto& log : logs)
        {
            for (const auto& take : readPracticeTakes (log, options.minimumHits))
            {
                // out을 주었으면 그 폴더에 take-<번호>.json으로 적는다.
                auto made = false;
                const auto file = options.out != juce::File() ? options.out.getChildFile ("take-" + juce::String (number + 1).paddedLeft ('0', 2) + ".json")
                                                              : juce::File();
                report << "take " << ++number << " (" << log.getFileName() << "): " << describe (take, file, made) << "\n";
            }
        }

        report << number << " takes\n";
        return report;
    }

    auto logFile = options.logFile;

    if (logFile == juce::File())
        for (int i = logs.size(); --i >= 0 && logFile == juce::File();)
            if (! readPracticeTakes (logs[i]).empty())
                logFile = logs[i];

    const auto takes = readPracticeTakes (logFile);
    const auto index = options.take > 0 ? options.take - 1 : static_cast<int> (takes.size()) - 1;

    if (! juce::isPositiveAndBelow (index, static_cast<int> (takes.size())))
    {
        ok = false;
        return "FAILED: no such take in " + logFile.getFileName() + " (" + juce::String (static_cast<int> (takes.size())) + " takes)\n";
    }

    report << "log " << logFile.getFileName() << ", take " << index + 1 << " of " << static_cast<int> (takes.size()) << "\n"
           << describe (takes[static_cast<std::size_t> (index)], options.out, ok) << "\n";
    return report;
}
