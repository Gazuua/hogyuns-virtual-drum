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

/** 두 박 격자의 템포가 같은지: 같거나 두 배·절반이면(1% 안) 같은 곡의 같은 격자를 달리 센 것으로 본다. */
bool sameTempo (const hvd::TempoMap& a, const hvd::TempoMap& b)
{
    if (! a.isValid() || ! b.isValid())
        return false;

    const auto ratio = a.bpmAt (0.0) / b.bpmAt (0.0);

    for (const auto multiple : { 0.5, 1.0, 2.0 })
        if (std::abs (ratio / multiple - 1.0) < 0.01)
            return true;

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
    ScoreImport result;

    // 박 격자: 사람이 친 타격에서 찾는다 (같은 곳을 여러 번 친 것도 모두 쓴다).
    std::vector<hvd::TempoFitHit> played;
    played.reserve (take.hits.size());

    for (const auto& hit : take.hits)
        played.push_back ({ hit.seconds, hit.part });

    hvd::TempoFitOptions fitOptions;
    fitOptions.hintBpm = hintBpm;
    const auto fit = hvd::fitTempo (played, fitOptions);

    const auto hasOther = sameSong != nullptr && sameSong->tempo.isValid();
    hvd::TempoMap grid;

    if (hasOther && (! fit.found || sameTempo (fit.map, sameSong->tempo)))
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
        result.error = ko ("박자를 찾지 못했습니다. 더 길게 친 연주를 고르세요.");
        return result;
    }

    auto hits = readTakeHits (take);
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
    return result;
}

juce::String importTakeAsScore (Session& session, const PracticeTake& take, ScoreImport* made)
{
    // 드럼 뺀 반주에 맞춰 친 연주도 원곡의 악보로 만든다.
    const auto song = session.getBackings().getOriginalFile (take.song);

    hvd::Score other;
    const auto hasOther = session.getScores().read (session.getScores().findForSong (song), other);

    auto result = makeScoreFromTake (take, song, session.getBackings().getTempoHint (song), hasOther ? &other : nullptr);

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
