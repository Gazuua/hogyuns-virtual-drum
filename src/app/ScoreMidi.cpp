#include "ScoreMidi.h"

#include <juce_audio_basics/juce_audio_basics.h>

#include <algorithm>
#include <cmath>
#include <map>

#include "Text.h"
#include "core/ScoreEdit.h"
#include "core/ScorePerform.h"
#include "core/StandardPads.h"

namespace
{

constexpr int drumChannel = 10;             // 드럼은 10번 채널에 적는 것이 관례다
constexpr double noteTicks = 60.0;          // 드럼 음표의 길이 (끝은 뜻이 없다)

/** 패드의 MIDI 번호: 킷의 번호가 먼저, 다음은 표준 패드 표. 모르면 -1. */
int noteOfPad (const std::string& pad, const hvd::Kit* kit)
{
    if (kit != nullptr)
        if (const auto index = kit->findPad (pad); index >= 0 && kit->pads[static_cast<std::size_t> (index)].midiNote >= 0)
            return kit->pads[static_cast<std::size_t> (index)].midiNote;

    if (const auto* standard = hvd::findStandardPad (pad))
        return standard->midiNote;

    return -1;
}

/** MIDI 번호의 패드: 킷의 패드, 표준 패드 표, General MIDI 드럼 맵의 가까운 악기 순. 모르면 빈 글. */
std::string padOfNote (int note, const hvd::Kit* kit)
{
    if (kit != nullptr)
        for (const auto& pad : kit->pads)
            if (pad.midiNote == note)
                return pad.id;

    for (const auto& pad : hvd::standardPads)
        if (pad.midiNote == note)
            return pad.id;

    switch (note)
    {
        case 35:    return "kick";            // Acoustic Bass Drum
        case 39:    return "snare";           // Hand Clap
        case 47:    return "tom_mid";         // Low-Mid Tom
        case 50:    return "tom_high";        // High Tom
        case 22:    return "hihat_closed";    // 닫힌 하이햇의 가장자리 (전자 드럼)
        case 26:    return "hihat_open";      // 열린 하이햇의 가장자리 (전자 드럼)
        default:    return {};
    }
}

} // namespace

juce::String writeScoreMidi (const hvd::Score& score, const hvd::Kit* kit, const juce::File& file, int* skipped)
{
    if (! score.tempo.isValid())
        return ko ("악보에 템포가 없습니다");

    juce::MidiMessageSequence sequence;
    const auto ticksPerBeat = static_cast<double> (hvd::ticksPerBeat);

    if (! score.name.empty())
        sequence.addEvent (juce::MidiMessage::textMetaEvent (3, fromUtf8 (score.name)), 0.0);    // 3: 트랙 이름

    // 겹박자(6/8 …)의 박은 점4분음표다: MIDI의 4분음표로는 1.5개. 틱과 템포를 그만큼 바꿔 적는다.
    const auto unit = score.compound ? 1.5 : 1.0;
    sequence.addEvent (juce::MidiMessage::timeSignatureMetaEvent (score.signatureTop(), score.signatureBottom()), 0.0);

    // 템포: 기준점마다 (첫 기준점은 틱 0에). 박 0보다 앞의 기준점은 틱 0으로 모은다.
    for (const auto& anchor : score.tempo.getAnchors())
        sequence.addEvent (juce::MidiMessage::tempoMetaEvent (juce::roundToInt (60000000.0 / (anchor.bpm * unit))),
                           std::max (0.0, anchor.beat) * ticksPerBeat * unit);

    auto numSkipped = 0;

    const auto add = [&sequence, unit] (int note, float velocity, double tick)
    {
        const auto value = static_cast<juce::uint8> (juce::jlimit (1, 127, juce::roundToInt (velocity * 127.0f)));
        const auto at = std::max (0.0, tick) * unit;
        sequence.addEvent (juce::MidiMessage::noteOn (drumChannel, note, value), at);
        sequence.addEvent (juce::MidiMessage::noteOff (drumChannel, note), at + noteTicks);
    };

    // 음표마다의 MIDI 번호. 번호를 모르는 패드와 첫 마디 앞의 음표는 뺀다.
    std::vector<int> numberOfNote (score.notes.size(), -1);

    for (std::size_t i = 0; i < score.notes.size(); ++i)
    {
        const auto& note = score.notes[i];
        numberOfNote[i] = note.tick < 0 ? -1 : noteOfPad (note.pad, kit);
        numSkipped += numberOfNote[i] < 0 ? 1 : 0;
    }

    // 자동연주와 같은 타격을 적는다 (hvd::strokesOf): 꾸밈음은 조금 앞에, 더블·롤과 뒤따르는 타격은 제 간격대로,
    // 악센트와 크레센도는 세기에 (127을 넘는 만큼은 잘린다).
    for (const auto& stroke : hvd::strokesOf (score))
    {
        const auto index = static_cast<std::size_t> (stroke.note);

        if (numberOfNote[index] >= 0)
            add (numberOfNote[index], stroke.velocity,
                 stroke.first ? static_cast<double> (score.notes[index].tick) : score.tickOfSeconds (stroke.seconds));
    }

    sequence.sort();
    sequence.updateMatchedPairs();

    // 마지막 마디의 끝에서 트랙이 끝나게 한다 (들여오는 쪽이 마디 수를 안다).
    const auto end = static_cast<double> (score.barCount()) * score.ticksPerBar() * unit;
    sequence.addEvent (juce::MidiMessage::endOfTrack(), std::max (end, sequence.getEndTime()));

    juce::MidiFile midi;
    midi.setTicksPerQuarterNote (hvd::ticksPerBeat);
    midi.addTrack (sequence);

    if (skipped != nullptr)
        *skipped = numSkipped;

    file.deleteFile();
    juce::FileOutputStream stream (file);

    if (! stream.openedOk() || ! midi.writeTo (stream))
        return ko ("파일을 쓰지 못했습니다: ") + file.getFileName();

    return {};
}

juce::String readScoreMidi (const juce::File& file, const hvd::Kit* kit, hvd::Score& score, int* unknown)
{
    juce::FileInputStream stream (file);
    juce::MidiFile midi;

    if (! stream.openedOk() || ! midi.readFrom (stream))
        return ko ("MIDI 파일을 읽지 못했습니다: ") + file.getFileName();

    const auto perQuarter = static_cast<double> (midi.getTimeFormat());

    if (perQuarter <= 0.0)
        return ko ("박 단위로 적힌 MIDI 파일이 아닙니다: ") + file.getFileName();    // SMPTE 시간으로 적힌 파일

    // 박자표: n/8이고 n이 6 이상의 3의 배수면 겹박자다 (6/8, 9/8, 12/8). 박 하나가 점4분음표(4분음표 1.5개)이므로 그만큼 줄여 센다.
    juce::MidiMessageSequence signatures;
    midi.findAllTimeSigEvents (signatures);
    auto numerator = 4, denominator = 4;

    if (signatures.getNumEvents() > 0)
        signatures.getEventPointer (0)->message.getTimeSignatureInfo (numerator, denominator);

    const auto compound = denominator == 8 && numerator >= 6 && numerator % 3 == 0;
    const auto unit = compound ? 1.5 : 1.0;
    const auto scale = static_cast<double> (hvd::ticksPerBeat) / perQuarter / unit;

    // 채널 10에 음이 하나라도 있으면 그 채널만 읽는다. 없으면(채널을 안 가린 드럼 파일) 모두 읽는다.
    auto hasDrumChannel = false;

    for (int track = 0; track < midi.getNumTracks() && ! hasDrumChannel; ++track)
        for (const auto* event : *midi.getTrack (track))
            if (event->message.isNoteOn() && event->message.getChannel() == drumChannel)
            {
                hasDrumChannel = true;
                break;
            }

    hvd::Score made;
    made.name = file.getFileNameWithoutExtension().toStdString();

    // 같은 칸의 같은 패드는 센 쪽 하나만.
    std::map<std::pair<std::int64_t, std::string>, float> notes;
    auto numUnknown = 0;
    auto lastTick = 0.0;

    for (int track = 0; track < midi.getNumTracks(); ++track)
    {
        for (const auto* event : *midi.getTrack (track))
        {
            const auto& message = event->message;
            lastTick = std::max (lastTick, message.getTimeStamp() * scale);

            if (! message.isNoteOn() || (hasDrumChannel && message.getChannel() != drumChannel))
                continue;

            const auto pad = padOfNote (message.getNoteNumber(), kit);

            if (pad.empty())
            {
                ++numUnknown;
                continue;
            }

            const auto tick = static_cast<std::int64_t> (std::llround (message.getTimeStamp() * scale));
            auto& velocity = notes[{ tick, pad }];
            velocity = std::max (velocity, message.getFloatVelocity());
        }
    }

    if (unknown != nullptr)
        *unknown = numUnknown;

    if (notes.empty())
        return numUnknown > 0 ? ko ("아는 드럼 음이 없는 MIDI 파일입니다: ") + file.getFileName()
                              : ko ("음표가 없는 MIDI 파일입니다: ") + file.getFileName();

    for (const auto& [place, velocity] : notes)
    {
        hvd::ScoreNote note;
        note.tick = place.first;
        note.pad = place.second;
        note.velocity = velocity;
        note.flags = velocity < 0.5f ? hvd::ScoreNote::ghost : std::uint8_t { 0 };    // 정박 보정과 같은 기준
        made.notes.push_back (std::move (note));
    }

    // 템포: 틱 순으로 기준점을 놓는다. 곡이 없으므로 박 0이 0초다. 템포가 없는 파일은 120.
    juce::MidiMessageSequence tempos;
    midi.findAllTempoEvents (tempos);

    std::vector<hvd::TempoAnchor> anchors;
    auto seconds = 0.0, beat = 0.0, bpm = 120.0;

    for (const auto* event : tempos)
    {
        const auto perBeat = event->message.getTempoSecondsPerQuarterNote();

        if (! (perBeat > 0.0))
            continue;

        const auto at = event->message.getTimeStamp() / perQuarter / unit;    // 박 (겹박자는 점4분음표)

        if (at <= 1.0e-9)
        {
            bpm = 60.0 / perBeat / unit;    // 처음의 템포
            continue;
        }

        if (anchors.empty())
            anchors.push_back ({ 0.0, 0.0, bpm });

        seconds += (at - beat) * 60.0 / bpm;
        beat = at;
        bpm = 60.0 / perBeat / unit;
        anchors.push_back ({ seconds, beat, bpm });
    }

    if (anchors.empty())
        anchors.push_back ({ 0.0, 0.0, bpm });

    made.tempo.setAnchors (std::move (anchors));

    // 박자표: 겹박자는 박 수가 n / 3이다 (6/8은 두 박). 그 밖에는 한 마디의 길이를 4분음표 수로 (4/4는 4, 3/4는 3, 5/8은 3).
    made.compound = compound;

    if (compound)
        made.tempo.beatsPerBar = juce::jlimit (1, 16, numerator / 3);
    else if (numerator > 0 && denominator > 0)
        made.tempo.beatsPerBar = juce::jlimit (1, 16, juce::roundToInt (static_cast<double> (numerator) * 4.0 / denominator));

    made.sortNotes();
    made.numBars = std::max (1, static_cast<int> (std::ceil ((lastTick - 1.0) / static_cast<double> (made.ticksPerBar()))));
    score = std::move (made);
    return {};
}
