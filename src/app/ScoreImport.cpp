#include "ScoreImport.h"

#include <algorithm>
#include <cmath>

#include "Session.h"
#include "Text.h"
#include "core/ScoreEdit.h"
#include "core/ScoreQuantize.h"
#include "core/TempoFit.h"

namespace
{

// 곡의 자리가 이보다 더 뒤로 가면 같은 곳을 다시 치기 시작한 것이다 (구간 반복, 되감기).
constexpr double replaySeconds = 1.0;

/** 악보가 박을 셋으로 나눠 적은 것인지 (셔플): 셋잇단 자리(박의 1/3, 2/3)의 음표가 곧은 자리(8분음표·16분음표·32분음표 자리:
    박의 1/8마다)의 음표보다 많다.

    곧은 곡에도 셋잇단 필인(3칸의 박)과 여섯잇단 필인(6칸의 박)이 있어 셋잇단 자리의 음표가 생긴다. 16분음표를 거의 치지 않는 곡은
    그것만으로 16분음표 자리(1/4, 3/4)의 음표보다 많아지므로 박의 가운데(8분음표 자리)도 함께 센다: 곧은 곡에는 거기에 음표가 많고,
    셔플에는 여섯잇단 필인에만 있다.

    겹박자(6/8, 9/8, 12/8)의 악보는 음표가 없어도 셋으로 나눈다: 박이 점4분음표이고 그 3분의 1이 8분음표다. */
int divisionOf (const hvd::Score& score)
{
    if (score.compound)
        return 3;

    auto triplets = 0, straight = 0;

    for (const auto& note : score.notes)
    {
        const auto inBeat = ((note.tick % hvd::ticksPerBeat) + hvd::ticksPerBeat) % hvd::ticksPerBeat;
        triplets += inBeat == hvd::ticksPerBeat / 3 || inBeat == 2 * hvd::ticksPerBeat / 3 ? 1 : 0;
        straight += inBeat != 0 && inBeat % (hvd::ticksPerBeat / 8) == 0 ? 1 : 0;
    }

    return triplets > straight ? 3 : 4;
}

/** 두 박 격자의 템포가 친 구간(from ~ to, 곡의 자리)에서 같은지: 같거나 두 배·절반이면(1% 안) 같은 곡의 같은 격자를
    달리 센 것으로 본다. 템포가 바뀌는 격자도 견줄 수 있게, 구간을 넷으로 나눠 토막마다 두 격자가 센 박의 수를 견준다
    (어느 토막에서나 같은 배수여야 한다). 기준점이 하나씩인 격자는 템포의 비를 보는 것과 같다. */
bool sameTempo (const hvd::TempoMap& a, const hvd::TempoMap& b, double from, double to)
{
    if (! a.isValid() || ! b.isValid() || ! (to > from))
        return false;

    constexpr int numPieces = 4;

    for (const auto multiple : { 0.5, 1.0, 2.0 })
    {
        auto same = true;

        for (int piece = 0; piece < numPieces && same; ++piece)
        {
            const auto start = from + (to - from) * piece / numPieces, end = from + (to - from) * (piece + 1) / numPieces;
            const auto ratio = (a.beatAt (end) - a.beatAt (start)) / (b.beatAt (end) - b.beatAt (start));
            same = std::abs (ratio / multiple - 1.0) < 0.01;
        }

        if (same)
            return true;
    }

    return false;
}

} // namespace

int keepLastPasses (std::vector<hvd::PlayedHit>& hits)
{
    // 친 순서대로 훑어, 곡의 자리가 뒤로 갈 때마다 끊는다.
    struct Pass
    {
        std::size_t begin = 0, end = 0;
        double from = 0.0, to = 0.0;    // 그동안 친 곳의 가장 앞과 가장 뒤 (곡의 자리)
    };

    std::vector<Pass> passes;

    for (std::size_t i = 0; i < hits.size(); ++i)
    {
        const auto seconds = hits[i].seconds;

        if (passes.empty() || seconds < hits[i - 1].seconds - replaySeconds)
            passes.push_back ({ i, i, seconds, seconds });

        auto& pass = passes.back();
        pass.end = i + 1;
        pass.from = std::min (pass.from, seconds);
        pass.to = std::max (pass.to, seconds);
    }

    if (passes.size() < 2)
        return 0;

    // 뒤에서부터: 나중에 친 구간에 든 앞의 타격은 지운다.
    std::vector<bool> dropped (hits.size(), false);
    std::vector<Pass> later;
    auto numDropped = 0;

    for (auto pass = passes.rbegin(); pass != passes.rend(); ++pass)
    {
        for (auto i = pass->begin; i < pass->end; ++i)
        {
            const auto seconds = hits[i].seconds;

            if (std::any_of (later.begin(), later.end(), [seconds] (const Pass& other) { return seconds >= other.from && seconds <= other.to; }))
            {
                dropped[i] = true;
                ++numDropped;
            }
        }

        later.push_back (*pass);
    }

    std::size_t kept = 0;

    for (std::size_t i = 0; i < hits.size(); ++i)
        if (! dropped[i])
            hits[kept++] = std::move (hits[i]);

    hits.resize (kept);
    return numDropped;
}

ScoreImport makeScoreFromTake (const PracticeTake& take, const juce::File& song, double hintBpm, const hvd::Score* sameSong)
{
    return makeScoreFromHits (readTakeHits (take), song, hintBpm, sameSong);
}

ScoreImport makeScoreFromHits (std::vector<hvd::PlayedHit> hits, const juce::File& song, double hintBpm, const hvd::Score* sameSong)
{
    ScoreImport result;

    // 박 격자: 사람이 친 타격에서 찾는다 (같은 곳을 여러 번 친 것도 모두 쓴다). 어느 악기인지 모르는 패드는 뺀다.
    std::vector<hvd::TempoFitHit> played;
    played.reserve (hits.size());

    for (const auto& hit : hits)
        if (hvd::DrumPart part; ! hit.generated && hvd::drumPartOfPad (hit.pad, part))
            played.push_back ({ hit.seconds, part });

    // 곡에 맞춰 친 것이면 템포가 바뀌거나 흐르는 곡도 따라간다 (기준점이 여럿인 격자). 곡 없이 친 것은 템포 하나로 찾는다:
    // 따라갈 곡이 없으니 템포가 달라진 것은 연주자가 흔들린 것이다.
    hvd::TempoFitOptions fitOptions;
    fitOptions.hintBpm = hintBpm;
    fitOptions.followTempoChanges = song != juce::File();
    const auto fit = hvd::fitTempo (played, fitOptions);

    const auto hasOther = sameSong != nullptr && sameSong->tempo.isValid();
    const auto [firstPlayed, lastPlayed] = std::minmax_element (played.begin(), played.end(),
                                                                [] (const hvd::TempoFitHit& a, const hvd::TempoFitHit& b) { return a.seconds < b.seconds; });
    hvd::TempoMap grid;

    if (hasOther && (! fit.found || sameTempo (fit.map, sameSong->tempo, firstPlayed->seconds, lastPlayed->seconds)))
    {
        grid = sameSong->tempo;
        result.reusedGrid = true;
    }
    else if (fit.found)
    {
        grid = fit.map;
    }
    else
    {
        result.error = ko ("박자를 찾지 못했습니다. 더 길게 친 연주여야 합니다.");
        return result;
    }

    result.numReplayed = keepLastPasses (hits);

    // 셋잇단 느낌의 곡(셔플)은 박을 셋으로 나눠 놓는다. 넷으로 놓으면 박의 2/3 자리에 친 것이 점8분음표 뒤의 16분음표가 된다.
    hvd::QuantizeOptions options;
    options.division = fit.found && fit.division == 3 ? 3 : 4;

    const auto quantized = hvd::quantizeHits (hits, grid, options);

    if (quantized.notes.empty())
    {
        result.error = ko ("악보로 옮길 타격이 없습니다.");
        return result;
    }

    auto& score = result.score;
    score.name = song.getFileNameWithoutExtension().toStdString();
    score.songFile = song.getFullPathName().toStdString();
    score.songSize = song.getSize();
    score.tempo = grid;
    score.notes = quantized.notes;
    hvd::keepNotesInBars (score);
    score.sortNotes();

    result.numUncertain = quantized.numUncertain;
    result.numMerged = quantized.numMerged;
    result.leanMs = quantized.leanMs;
    result.division = options.division;
    result.rareCellShare = quantized.rareCellShare;
    result.rareCellWidth = quantized.rareCellWidth;
    result.spreadMs = quantized.spreadCells * grid.beatSecondsAt (hits.empty() ? 0.0 : hits.front().seconds) / options.division * 1000.0;
    result.numTripletBeats = quantized.numTripletBeats;
    result.numRunBeats = quantized.numRunBeats;
    result.numStraightBeats = quantized.numStraightBeats;
    result.numThirtySecondBeats = quantized.numThirtySecondBeats;
    result.numSextupletBeats = quantized.numSextupletBeats;
    return result;
}

ScoreImport makeFreeScoreFromHits (const std::vector<hvd::PlayedHit>& hits, double programBpm)
{
    auto result = makeScoreFromHits (hits, juce::File(), programBpm, nullptr);

    if (result.error.isNotEmpty())
    {
        // 박자를 찾지 못했다 (짧게 쳤다): 프로그램 템포로, 사람이 처음 친 것을 첫 박에 놓는다.
        const auto first = std::find_if (hits.begin(), hits.end(), [] (const hvd::PlayedHit& hit) { return ! hit.generated; });

        if (first == hits.end())
            return result;

        const hvd::TempoMap grid (juce::jlimit (30.0, 300.0, programBpm), first->seconds);
        const auto quantized = hvd::quantizeHits (hits, grid);

        if (quantized.notes.empty())
            return result;

        result = {};
        result.score.tempo = grid;
        result.score.notes = quantized.notes;
        hvd::keepNotesInBars (result.score);
        result.score.sortNotes();
        result.numUncertain = quantized.numUncertain;
        result.numMerged = quantized.numMerged;
        result.leanMs = quantized.leanMs;
        result.numTripletBeats = quantized.numTripletBeats;
        result.numRunBeats = quantized.numRunBeats;
        result.numStraightBeats = quantized.numStraightBeats;
        result.numThirtySecondBeats = quantized.numThirtySecondBeats;
        result.numSextupletBeats = quantized.numSextupletBeats;
    }

    // 곡이 없는 악보는 박 0이 0초다. 앞의 빈 마디는 뺀다 (하나 둘 셋 넷을 세고 들어간 마디).
    auto& score = result.score;
    const auto bpm = score.tempo.bpmAt (hits.empty() ? 0.0 : hits.front().seconds);
    const auto beatsPerBar = score.tempo.beatsPerBar;

    if (! score.notes.empty())
    {
        const auto lead = static_cast<std::int64_t> (score.barOfTick (score.notes.front().tick)) * score.ticksPerBar();

        for (auto& note : score.notes)
            note.tick -= lead;
    }

    score.tempo = hvd::TempoMap (bpm, 0.0);
    score.tempo.beatsPerBar = beatsPerBar;
    score.name.clear();
    score.songFile.clear();
    score.songSize = 0;
    score.songSeconds = 0.0;
    score.numBars = 0;
    return result;
}

int addHitsToScore (hvd::Score& base, const std::vector<std::vector<hvd::PlayedHit>>& passes, bool replace)
{
    hvd::QuantizeOptions options;
    options.division = divisionOf (base);
    auto added = 0;

    for (const auto& pass : passes)
    {
        const auto quantized = hvd::quantizeHits (pass, base.tempo, options);

        if (replace)
        {
            // 덮어쓰기: 이 토막에서 친 악기마다, 처음 친 칸부터 마지막으로 친 칸까지에 있던 그 악기의 음표를 지운다
            // (스네어를 다시 치면 그 사이의 옛 스네어·림샷·사이드스틱이 지워진다). 어느 악기인지 모르는 패드는 패드마다 본다.
            struct Span
            {
                std::string pad;                    // 악기를 모르는 패드면 그 id, 아니면 빈 글
                hvd::ScoreVoice voice {};
                std::int64_t from = 0, to = 0;
            };

            std::vector<Span> spans;

            const auto spanOf = [&spans] (const std::string& pad) -> Span*
            {
                hvd::ScoreVoice voice {};
                const auto known = hvd::scoreVoiceOfPad (pad, voice);

                for (auto& span : spans)
                    if (known ? (span.pad.empty() && span.voice == voice) : span.pad == pad)
                        return &span;

                return nullptr;
            };

            for (const auto& note : quantized.notes)
            {
                if (note.tick < 0)
                    continue;

                if (auto* span = spanOf (note.pad))
                {
                    span->from = std::min (span->from, note.tick);
                    span->to = std::max (span->to, note.tick);
                }
                else
                {
                    hvd::ScoreVoice voice {};
                    const auto known = hvd::scoreVoiceOfPad (note.pad, voice);
                    spans.push_back ({ known ? std::string() : note.pad, voice, note.tick, note.tick });
                }
            }

            std::erase_if (base.notes, [&spanOf] (const hvd::ScoreNote& old)
            {
                const auto* span = spanOf (old.pad);
                return span != nullptr && old.tick >= span->from && old.tick <= span->to;
            });
        }

        for (const auto& note : quantized.notes)
        {
            if (note.tick < 0)
                continue;    // 첫 마디 앞에서 친 것은 버린다 (받아 적는 동안에는 마디를 앞당기지 않는다)

            if (const auto existing = hvd::findNote (base, note.tick, note.pad); existing >= 0)
                base.notes[static_cast<std::size_t> (existing)] = note;
            else
                base.notes.push_back (note);

            ++added;
        }
    }

    base.sortNotes();
    return added;
}

juce::String importTakeAsScore (Session& session, const PracticeTake& take, ScoreImport* made)
{
    return importHitsAsScore (session, readTakeHits (take), session.getBackings().getOriginalFile (take.song), made);
}

juce::String importHitsAsScore (Session& session, std::vector<hvd::PlayedHit> hits, const juce::File& song, ScoreImport* made)
{
    hvd::Score other;
    const auto hasOther = session.getScores().read (session.getScores().findForSong (song), other);

    auto result = makeScoreFromHits (std::move (hits), song, session.getBackings().getTempoHint (song), hasOther ? &other : nullptr);

    if (result.error.isNotEmpty())
        return result.error;

    // 지금 그 곡이 열려 있으면 길이도 적어 둔다.
    if (session.getSongFile() == song)
        result.score.songSeconds = session.getTrack().getLength();

    const auto name = song.getFileNameWithoutExtension();
    auto score = result.score;

    if (made != nullptr)
        *made = std::move (result);

    return session.addScore (std::move (score), name);
}
