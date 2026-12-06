// 자체 검사의 한 부분 (장치 없이): 연습 기록과 연주 로그.

#include "SelfTestChecks.h"

#include "MainComponent.h"
#include "PracticeLog.h"
#include "PracticePage.h"
#include "Text.h"

namespace selftest
{

/** 연습 기록: 아는 내용의 로그를 로그 기록기로 직접 써 놓고, 연주로 제대로 읽히는지와 박자가 맞게 재지는지 본다.
    타격은 grid(그 곡의 박 격자)의 박에 놓는다. songLength는 로그에 적을 곡 길이(초)다.
    로그는 folder에 남긴다 (연습 기록 화면이 이어서 읽는다). */
bool checkPracticeLog (const juce::File& folder, const juce::File& song, const hvd::TempoMap& grid, double songLength, juce::String& report)
{
    report << "\n[practice log]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto beat = [&grid] (int number) { return grid.secondsAt (static_cast<double> (number)); };

    const auto before = folder.findChildFiles (juce::File::findFiles, false, "play-*.jsonl");

    PlayLog log;
    log.start (folder);
    expect (log.begin(), "a log file for the practice check was made");
    const auto file = log.getFile();

    auto clock = 100.0;    // 로그의 시각(초). 곡의 위치와는 따로 흐른다
    const auto hit = [&log, &clock] (const char* pad, const char* source, const char* key, double songSeconds)
    {
        PlayLog::Line line (clock, "hit");
        line.text ("pad", pad).number ("v", 0.9, 3).text ("src", source);

        if (key != nullptr)
            line.text ("key", key);

        if (songSeconds > -1000.0)
            line.number ("song", songSeconds, 4);

        log.write (line);
    };

    log.write (PlayLog::Line (clock, "start").integer ("version", 1).text ("time", "2026-11-25T21:00:00.000+09:00"));
    hit ("snare", "key", "KeyD", -2000.0);    // 곡 없이 친 것: 연주에 들지 않는다
    log.write (PlayLog::Line (clock, "track").text ("file", song.getFullPathName()).number ("length", songLength, 3));
    log.write (PlayLog::Line (clock, "play").number ("song", 0.0, 4).number ("speed", 1.0, 3));

    // 첫 연주: 박마다 10ms 늦게 서른 번 (키보드와 마우스를 번갈아), 프로그램이 대신 친 것 셋, 키를 누르고 있어 이어진 연타 다섯
    const char* const pads[] = { "kick", "snare", "hihat_closed" };

    for (int i = 0; i < 30; ++i)
    {
        clock += 0.5;
        hit (pads[i % 3], i % 2 == 0 ? "key" : "mouse", i % 2 == 0 ? "KeyX" : nullptr, beat (i + 4) + 0.010);
    }

    for (int i = 0; i < 3; ++i)
        hit ("kick", "auto", nullptr, beat (i + 4));

    for (int i = 0; i < 5; ++i)
    {
        clock += 0.06;
        hit ("crash1", "key", "KeyE", beat (35) + 0.06 * i);
    }

    // 곡을 처음으로 되감아 다시 틀면 새 연주다. 이번에는 절반 속도로, 박마다 곡의 시간으로 10ms 빠르게(실제로는 20ms) 스물다섯 번.
    clock += 1.0;
    log.write (PlayLog::Line (clock, "pause").number ("song", beat (36), 4).number ("speed", 1.0, 3));
    log.write (PlayLog::Line (clock, "play").number ("song", 0.0, 4).number ("speed", 0.5, 3));

    for (int i = 0; i < 25; ++i)
    {
        clock += 1.0;
        hit ("snare", "key", "KeyD", beat (i + 4) - 0.010);
    }

    log.stop();

    const auto takes = readPracticeTakes (file);
    expect (takes.size() == 2, "the log reads as two takes (the song was restarted)");

    if (takes.size() != 2)
        return false;

    const auto& first = takes[0];
    const auto& second = takes[1];

    expect (first.song == song && first.track == song && ! first.fromGame, "the take knows its song");
    expect (first.numPlayed == 35 && first.numByKey == 20 && first.numByMouse == 15, "hits are counted by how they were played");
    expect (first.numRolled == 4 && first.hits.size() == 31, "hits of a held key are left out of the timing, hits by the program are not counted");
    expect (std::abs (first.time.toMilliseconds() - juce::Time::fromISO8601 ("2026-11-25T21:00:00.000+09:00").toMilliseconds() - 500) < 5,
            "the take knows when it was played");

    const auto firstReport = hvd::analysePractice (first.hits, grid);
    const auto secondReport = hvd::analysePractice (second.hits, grid);
    report << "first take: median " << juce::String (firstReport.all.medianMs, 1) << " ms, within " << juce::String (hvd::PracticeReport::tightMs, 0) << " ms " << juce::String (firstReport.all.withinPercent, 0)
           << "%, sections " << static_cast<int> (firstReport.sections.size()) << "; second take: median " << juce::String (secondReport.all.medianMs, 1)
           << " ms at speed " << juce::String (second.slowestSpeed, 2) << "\n";

    expect (std::abs (firstReport.all.medianMs - 10.0f) < 1.0f && firstReport.all.withinPercent > 90.0f, "ten milliseconds late reads as ten milliseconds late");
    expect (second.numPlayed == 25 && std::abs (second.slowestSpeed - 0.5f) < 0.01f, "the second take was played at half speed");
    expect (std::abs (secondReport.all.medianMs + 20.0f) < 1.0f, "at half speed, ten milliseconds of the song early is twenty milliseconds early");
    expect (firstReport.sections.size() >= 2, "the take is split into sections of the song");

    // 곡의 구간을 로그의 시각으로 바꾸기 (구간만 영상으로 만들 때)
    double wholeStart = 0.0, wholeEnd = 0.0, partStart = 0.0, partEnd = 0.0;
    expect (logRangeOf (first, first.firstSeconds, first.lastSeconds, wholeStart, wholeEnd)
            && std::abs (wholeStart - first.logStartSeconds) < 0.001 && std::abs (wholeEnd - first.logEndSeconds) < 0.001,
            "the whole song range of a take maps to its whole time in the log");

    if (firstReport.sections.size() >= 2)
    {
        const auto& section = firstReport.sections[1];
        expect (logRangeOf (first, section.startSeconds, section.endSeconds, partStart, partEnd)
                && partStart > wholeStart && partEnd <= wholeEnd + 0.5 && partEnd > partStart,
                "a section of the song maps to a part of the take in the log");
    }

    expect (! logRangeOf (first, first.lastSeconds + 100.0, first.lastSeconds + 110.0, partStart, partEnd), "a range nobody played in has no place in the log");

    const auto after = folder.findChildFiles (juce::File::findFiles, false, "play-*.jsonl");
    expect (after.size() == before.size() + 1, "the check left one more log in the folder");
    return ok;
}

/** 연습 기록 (version 3부터의 로그): 이어서 낸 타격(gen)만 박자에서 빼고, 사람이 같은 키로 빠르게 두 번 친 것은 센다.
    그 전 로그는 같은 키·패드가 0.09초 안에 잇따르면 이어진 타격으로 짐작한다 (checkPracticeLog). 로그는 folder에 남긴다. */
bool checkPracticeLogGenerated (const juce::File& folder, const juce::File& song, const hvd::TempoMap& grid, double songLength, juce::String& report)
{
    report << "\n[practice log with generated hits]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const char* what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    PlayLog log;
    log.start (folder);
    expect (log.begin(), "a log file for the check was made");
    const auto file = log.getFile();

    auto clock = 100.0;
    const auto hit = [&log, &clock] (double songSeconds, bool generated)
    {
        PlayLog::Line line (clock, "hit");
        line.text ("pad", "snare").number ("v", 0.9, 3).text ("src", "key").text ("key", "KeyD").number ("song", songSeconds, 4);

        if (generated)
            line.integer ("gen", 1);

        log.write (line);
    };

    log.write (PlayLog::Line (clock, "start").integer ("version", 3).text ("time", "2026-12-02T21:00:00.000+09:00"));
    log.write (PlayLog::Line (clock, "track").text ("file", song.getFullPathName()).number ("length", songLength, 3));
    log.write (PlayLog::Line (clock, "play").number ("song", 0.0, 4).number ("speed", 1.0, 3));

    // 박마다 스물네 번, 그 가운데 네 번은 같은 키를 60ms 뒤에 한 번 더 (사람이 빨리 두 번 친 것).
    // 그리고 키를 누르고 있어 이어진 타격 여섯 번 (gen).
    for (int i = 0; i < 24; ++i)
    {
        clock += 0.5;
        const auto beat = grid.secondsAt (static_cast<double> (i + 4));
        hit (beat, false);

        if (i % 6 == 0)
        {
            clock += 0.06;
            hit (beat + 0.06, false);
        }
    }

    for (int i = 0; i < 6; ++i)
    {
        clock += 0.07;
        hit (grid.secondsAt (30.0) + 0.07 * i, i > 0);
    }

    log.stop();

    const auto takes = readPracticeTakes (file);
    expect (takes.size() == 1, "the log reads as one take");

    if (takes.size() != 1)
        return false;

    report << "played " << takes[0].numPlayed << ", generated " << takes[0].numRolled << ", timed " << static_cast<int> (takes[0].hits.size()) << "\n";
    expect (takes[0].numPlayed == 34 && takes[0].numRolled == 5 && takes[0].hits.size() == 29,
            "only hits marked as generated are left out of the timing, quick presses by hand stay");
    return ok;
}

/** 연습 기록: 곡을 옮긴 줄(seek)로 연주를 나누는지 본다. 구간 반복이 돌아간 것은 같은 연주이고, 사람이 5초 넘게
    되감은 것은 새 연주다. "loop"가 없는 옛 로그는 전처럼 멈췄다 다시 틀 때만 나뉜다. 로그는 folder에 둔다. */
bool checkPracticeSeeks (const juce::File& folder, juce::String& report)
{
    report << "\n[practice log seeks]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    // marked가 false이면 2026-12-02 전의 로그처럼 이동 줄에 "loop"를 적지 않는다.
    const auto writeLog = [&folder] (bool marked)
    {
        PlayLog log;
        log.start (folder.getChildFile (marked ? "marked" : "old"));

        if (! log.begin())
            return juce::File();

        auto clock = 100.0;
        const auto hits = [&log, &clock] (double fromSong, int count)
        {
            for (int i = 0; i < count; ++i)
            {
                clock += 1.0;
                log.write (PlayLog::Line (clock, "hit").text ("pad", "snare").number ("v", 0.9, 3).text ("src", "key")
                                                       .text ("key", "KeyD").number ("song", fromSong + i, 4));
            }
        };
        const auto seek = [&log, &clock, marked] (double from, double to, bool looped)
        {
            PlayLog::Line line (clock + 0.5, "seek");
            line.number ("song", to, 4).number ("from", from, 4);

            if (marked)
                line.flag ("loop", looped);

            log.write (line);
        };

        log.write (PlayLog::Line (clock, "start").integer ("version", 2).text ("time", "2026-12-02T21:00:00.000+09:00"));
        log.write (PlayLog::Line (clock, "track").text ("file", folder.getChildFile ("song.wav").getFullPathName()).number ("length", 240.0, 3));
        log.write (PlayLog::Line (clock, "play").number ("song", 0.0, 4).number ("speed", 1.0, 3));
        hits (10.0, 25);                   // 10 ~ 34초
        seek (35.0, 20.0, true);           // 반복 구간이 돌아감: 같은 연주
        hits (20.0, 25);                   // 20 ~ 44초
        seek (45.0, 0.0, false);           // [처음으로]: 새 연주
        hits (0.0, 25);                    // 0 ~ 24초
        seek (25.0, 21.0, false);          // 4초만 되감음: 같은 연주
        hits (21.0, 5);
        seek (26.0, 60.0, false);          // 앞으로 옮김: 같은 연주
        hits (60.0, 20);                   // 60 ~ 79초
        seek (80.0, 10.0, false);          // 끌어서 뒤로 갔다가 2초 앞으로 돌아옴: 같은 연주
        seek (10.0, 78.0, false);
        hits (78.0, 5);
        log.write (PlayLog::Line (clock + 0.5, "pause").number ("song", 83.0, 4).number ("speed", 1.0, 3));
        log.write (PlayLog::Line (clock + 1.0, "play").number ("song", 0.0, 4).number ("speed", 1.0, 3));
        hits (0.0, 20);                    // 멈췄다 처음부터 다시 틈: 새 연주
        log.stop();
        return log.getFile();
    };

    const auto counts = [] (const std::vector<PracticeTake>& takes)
    {
        juce::StringArray played;

        for (const auto& take : takes)
            played.add (juce::String (take.numPlayed));

        return played.joinIntoString (", ");
    };

    const auto now = readPracticeTakes (writeLog (true));
    report << "takes in the marked log: " << counts (now) << "\n";
    expect (now.size() == 3 && now[0].numPlayed == 50 && now[1].numPlayed == 55 && now[2].numPlayed == 20,
            "a rewind while playing starts a new take, a loop return or a short or forward move does not");
    expect (now.size() == 3 && now[1].logStartSeconds > now[0].logEndSeconds && now[1].firstSeconds == 0.0,
            "the take after the rewind starts where it was rewound");

    const auto before = readPracticeTakes (writeLog (false));
    report << "takes in the old log: " << counts (before) << "\n";
    expect (before.size() == 2 && before[0].numPlayed == 105 && before[1].numPlayed == 20, "an old log without loop marks reads as before");
    return ok;
}

/** 자체 검사가 남긴 연주 로그를 읽어, 친 것과 그때의 상황이 제대로 적혔는지 본다.
    takeHits는 키로 친 타격의 수(단타 8번 + 반복 키), songHits는 곡을 틀어 두고 시각을 정해 넘긴 타격들의 곡 위치다. */
bool checkPlayLog (const juce::File& folder, int takeHits, const std::vector<double>& songHits, juce::String& report)
{
    report << "\n[play log]\n";
    auto ok = true;

    const auto expect = [&ok, &report] (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    };

    const auto files = folder.findChildFiles (juce::File::findFiles, false, "*.jsonl");
    expect (files.size() == 1, "one log file was made");

    if (files.isEmpty())
        return false;

    juce::StringArray lines;
    lines.addLines (files[0].loadFileAsString());
    lines.removeEmptyStrings();

    juce::Array<juce::var> entries;
    auto allParsed = true;

    for (const auto& line : lines)
    {
        juce::var parsed;

        if (juce::JSON::parse (line, parsed).wasOk() && parsed.isObject() && parsed.hasProperty ("t") && parsed["e"].isString())
            entries.add (parsed);
        else
            allParsed = false;
    }

    report << "file: " << files[0].getFileName() << ", " << lines.size() << " lines, " << files[0].getSize() << " bytes\n";
    expect (allParsed && ! entries.isEmpty(), "every line is a JSON object with t and e");

    if (entries.isEmpty())
        return false;

    // event인 줄 가운데 name의 값이 value인 것의 수. name을 주지 않으면 event인 줄 모두.
    const auto count = [&entries] (const char* event, const char* name = nullptr, const juce::String& value = {})
    {
        auto total = 0;

        for (const auto& entry : entries)
            if (entry["e"].toString() == event && (name == nullptr || entry[name].toString() == value))
                ++total;

        return total;
    };

    expect (entries.getFirst()["e"].toString() == "start", "the file begins when the first hit is played");
    expect (count ("audio", "open", "1") >= 1 || count ("audio", "open", "true") >= 1, "audio device is written down");
    expect (count ("kit", "folder", "default") >= 1 && count ("keymap") >= 1 && count ("tempo") >= 1, "kit, keymap and tempo are written down");

    // 키로 친 것: 단타 8번(스페이스 두 번 포함)과 반복 키
    const auto repeats = count ("hit", "key", "Digit2");
    report << "hits by key " << count ("hit", "src", "key") << " (Space " << count ("hit", "key", "Space") << ", repeat key " << repeats
           << "), replayed " << count ("hit", "src", "replay") << ", by the program " << count ("hit", "src", "auto")
           << ", key downs " << count ("down") << ", ups " << count ("up") << "\n";

    expect (count ("hit", "src", "key") == takeHits && count ("hit", "key", "Space") == 2, "hits carry the key that played them");
    expect (repeats == takeHits - 8 && repeats >= 3, "hits of a held repeat key carry that key");
    expect (count ("start", "version", "3") == 1 && count ("hit", "gen", "1") == repeats - 1,
            "hits after the first of a held repeat key are marked as generated");
    expect (count ("down") == 9 && count ("up") == 9, "key presses and releases are logged");
    expect (count ("hit", "src", "replay") == takeHits, "replayed hits are marked as replay");
    expect (! songHits.empty() && count ("hit", "src", "auto") == static_cast<int> (songHits.size()), "hits made by the program are marked as auto");

    // 누른 키는 그 키가 낸 타격보다 앞에, 바로 가까이에 있다.
    auto downAt = -1.0, hitAt = -1.0;

    for (const auto& entry : entries)
    {
        if (entry["key"].toString() != "Space")
            continue;

        if (entry["e"].toString() == "down" && downAt < 0.0)
            downAt = static_cast<double> (entry["t"]);
        else if (entry["e"].toString() == "hit" && hitAt < 0.0)
            hitAt = static_cast<double> (entry["t"]);
    }

    report << "first Space: down at " << juce::String (downAt, 4) << " s, hit at " << juce::String (hitAt, 4) << " s\n";
    expect (downAt >= 0.0 && hitAt >= downAt && hitAt - downAt < 0.05, "a key press is followed at once by its hit");

    // 곡과 함께 친 타격에는 곡 안의 위치가 붙는다. 시각을 정해 넘긴 타격은 곡의 그 자리에 놓여야 한다.
    auto withSong = 0, inPlace = 0;
    auto worstMs = 0.0;

    for (const auto& entry : entries)
    {
        if (entry["e"].toString() != "hit" || ! entry.hasProperty ("song"))
            continue;

        ++withSong;
        const auto position = static_cast<double> (entry["song"]);
        auto nearest = 1.0e9;

        for (const auto wanted : songHits)
            nearest = std::min (nearest, std::abs (wanted - position));

        worstMs = std::max (worstMs, nearest * 1000.0);
        inPlace += nearest < 0.005 ? 1 : 0;
    }

    report << "hits with a song position: " << withSong << ", where they were placed: " << inPlace
           << ", farthest from its place: " << juce::String (worstMs, 2) << " ms\n";
    expect (withSong >= 5 && withSong == static_cast<int> (songHits.size()) && inPlace == withSong,
            "hits made while a song plays carry the position in the song");

    // 반주의 진행
    auto sawTrack = false, sawSong = false, sawHalfSpeed = false;

    for (const auto& entry : entries)
    {
        const auto event = entry["e"].toString();

        if (event == "track")
        {
            sawTrack = sawTrack || entry["file"].toString().endsWith ("track.wav");
            sawSong = sawSong || entry["file"].toString().endsWith ("test song.wav");
        }
        else if (event == "play")
        {
            sawHalfSpeed = sawHalfSpeed || std::abs (static_cast<double> (entry["speed"]) - 0.5) < 0.001;
        }
    }

    report << "track lines " << count ("track") << ", play " << count ("play") << ", pause " << count ("pause")
           << ", seek " << count ("seek") << "\n";

    expect (sawTrack && sawSong, "opened tracks are written down");

    // 곡을 연 줄은 그 뒤의 반주 줄보다 늦은 시각이면 안 된다. 영상은 t로 줄 세우므로 곡을 연 것이 재생 뒤로 가면 반주가 빠진다.
    auto trackLinesInOrder = true;

    for (int i = 0; i < entries.size(); ++i)
    {
        if (entries[i]["e"].toString() != "track")
            continue;

        for (auto j = i + 1; j < entries.size(); ++j)
        {
            const auto next = entries[j]["e"].toString();

            if (next == "track" || next == "play" || next == "pause" || next == "seek" || next == "speed")
            {
                trackLinesInOrder = trackLinesInOrder && static_cast<double> (entries[j]["t"]) >= static_cast<double> (entries[i]["t"]);
                break;
            }
        }
    }

    expect (trackLinesInOrder, "an opened track is not written later than the playing that follows it");
    expect (sawHalfSpeed && count ("pause") >= 1, "playing and stopping a track is written down with its speed");

    return ok;
}

} // namespace selftest
