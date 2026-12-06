// 악보 검사(checkScores)의 한 부분: 1. 파일, 1-1. MIDI.

#include "ScoreCheckSupport.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "ScoreFile.h"
#include "ScoreMidi.h"
#include "core/ScoreEdit.h"

void checkScoreFiles (ScoreCheckContext& context)
{
    auto& report = context.report;
    const auto expect = [&context] (bool condition, const juce::String& what) { context.expect (condition, what); };
    const auto& root = context.root;
    const auto& kitFolder = context.kitFolder;
    const auto& song = context.song;

    //==============================================================================
    // 1. 파일: 적고 읽으면 그대로다. 한글 이름과 경로, 표시, 뒤따르는 타격, 구간 이름표, 크레센도까지.
    auto& first = context.first;    // 2가 악보 폴더에 더한다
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
}
