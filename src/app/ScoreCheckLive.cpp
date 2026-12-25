// 악보 검사(checkScores)의 한 부분: 7. 자동연주, 8. 받아 적기. 소리 장치가 있어야 한다.

#include "ScoreCheckSupport.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <string>

#include "ScoreControls.h"
#include "Text.h"
#include "core/ScoreEdit.h"

bool checkScoreLive (ScoreCheckContext& context)
{
    auto& report = context.report;
    auto& ok = context.ok;
    const auto expect = [&context] (bool condition, const juce::String& what) { context.expect (condition, what); };
    const auto& song = context.song;
    const auto& other = context.other;
    auto& session = *context.session;
    const auto& scores = session.getScores();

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

    // 방향키를 꾹 누르고 있기: 키가 0.03초마다 되풀이되어도 누를 때마다 한 마디씩 간다.
    // 곡의 위치는 들리는 소리를 따라 조금 늦고 자동연주는 마디의 0.25초 앞에서 시작하므로, 옮긴 직후에는 아직 앞 마디로 읽힌다.
    {
        hvd::Score held;
        held.name = "held";
        held.songFile = song.getFullPathName().toStdString();
        held.songSize = song.getSize();
        held.tempo = hvd::TempoMap (300.0, 0.0);    // 한 마디가 0.8초

        for (int beat = 0; beat < 7 * 4; ++beat)
            held.notes.push_back ({ beat * 960, "kick", 1.0f, 0, {} });

        session.addScore (held, "held");
        run (100);

        const auto hold = [&session, &run] (int direction, int times)
        {
            juce::StringArray bars;

            for (int i = 0; i < times; ++i)
            {
                bars.add (juce::String (session.stepScoreBar (direction)));
                run (30);
            }

            return bars.joinIntoString (" ");
        };

        const auto forwardAndBack = [&hold]
        {
            const auto forward = hold (1, 4);
            const auto back = hold (-1, 4);
            return forward + " | " + back;
        };

        const auto& track = session.getTrack();
        session.getTrack().seek (0.0);
        run (100);
        const auto stopped = forwardAndBack();

        session.getTrack().setPlaying (true);
        run (200);
        const auto playing = forwardAndBack();
        session.getTrack().setPlaying (false);
        session.getTrack().seek (0.0);
        run (100);

        session.playScore (0.0);

        for (int i = 0; i < 100 && session.getScoreTick() < 200.0; ++i)
            run (10);

        const auto autoplay = forwardAndBack();
        const auto stillPlaying = session.isScoreAutoplaying() && track.isPlaying();

        // 옮긴 뒤 곡이 흘러가면 다시 지금 자리에서 센다.
        session.stepScoreBar (1);
        run (1500);
        const auto later = session.stepScoreBar (1);

        // 옮긴 직후에 다른 자리로 갔으면 거기서 센다.
        session.stopScore();
        session.getTrack().seek (held.secondsOfTick (4.0 * 3840.0));
        run (30);
        session.stepScoreBar (-1);
        session.getTrack().seek (held.secondsOfTick (1.5 * 3840.0));
        run (150);
        const auto elsewhere = session.stepScoreBar (1);

        // 느리게 튼 자동연주(앞에서 시작하는 시간이 두 배)와 곡 없이 치는 악보, PageDown도 같다.
        session.getTrack().setSpeed (0.5f);
        session.playScore (0.0);
        run (100);
        session.stepScoreBar (1);
        run (450);    // 키를 누르고 되풀이가 시작될 때까지
        const auto slow = hold (1, 3);
        session.stopScore();
        session.getTrack().setSpeed (1.0f);

        session.playScore (0.0);
        run (100);
        juce::StringArray sections;

        for (int i = 0; i < 2; ++i)
        {
            sections.add (juce::String (session.stepScoreSection (i == 0 ? 1 : -1)));
            run (30);
        }

        session.stopScore();
        auto free = held;
        free.songFile.clear();
        free.songSize = 0;
        session.addScore (free, "held free");
        session.playScore (0.0);

        // 첫 마디에 들어설 때까지: 그 앞에서 누르면 첫 마디로 간다 (바쁜 PC에서는 시작이 늦다).
        for (int i = 0; i < 100 && session.getScoreTick() < 200.0; ++i)
            run (10);

        const auto alone = forwardAndBack();
        session.stopScore();
        report << "slow " << slow << ", sections " << sections.joinIntoString (" ") << ", without a song " << alone << "\n";
        expect (slow == "2 3 4" && sections.joinIntoString (" ") == "4 0" && alone == "1 2 3 4 | 3 2 1 0", "also when slowed down, section by section, and without a song");

        report << "arrow keys held: stopped " << stopped << ", playing " << playing << ", autoplay " << autoplay << "; later " << later << ", elsewhere " << elsewhere << "\n";
        const juce::String wanted ("1 2 3 4 | 3 2 1 0");
        expect (stopped == wanted && playing == wanted && autoplay == wanted && stillPlaying, "holding an arrow key keeps moving a bar at a time, both ways");
        expect (later == 3 && elsewhere == 2, "after a while, or after moving elsewhere, the bars are counted from there");

        session.getTrack().seek (0.0);
        run (100);
        played.clear();
    }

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
        run (1360);    // 곡의 0.75초에서 2.2초 조금 못 미치는 데까지: 킥 1.0, 1.5, 2.0초. 다음 스네어(2.25초)까지 넉넉히 남긴다
        const auto numKicks = static_cast<int> (played.size());
        const auto kicksOnly = std::all_of (played.begin(), played.end(), [kick] (const Played& hit) { return hit.pad == kick; });
        const auto switchedAt = session.getTrack().getPosition();

        session.setAutoplayVoices (hvd::allVoices);
        run (900);     // 3.1초쯤까지: 스네어 2.25(0.04초 뒤따르는 타격이 하나 붙어 있다), 2.75초가 들어온다
        session.stopScore();
        run (100);

        auto others = 0;
        auto closest = 1.0;    // 같은 패드를 잇달아 친 간격 가운데 가장 짧은 것(뒤따르는 타격의 0.04초): 악기를 바꿀 때 같은 음표를 두 번 치지 않는다

        for (std::size_t i = 0; i < played.size(); ++i)
        {
            others += played[i].pad != kick ? 1 : 0;

            for (std::size_t j = 0; j < i; ++j)
                if (played[j].pad == played[i].pad)
                    closest = std::min (closest, std::abs (played[i].song - played[j].song));
        }

        report << "autoplay of chosen instruments: " << numKicks << " kicks alone until " << juce::String (switchedAt, 3) << " s, then " << others << " other hits, closest repeat "
               << juce::String (closest * 1000.0, 1) << " ms\n";

        for (const auto& hit : played)
            report << (hit.pad == kick ? " kick " : " other ") << juce::String (hit.song, 3);

        report << "\n";
        expect (kicksOnly && numKicks >= 3 && others >= 3 && closest > 0.035,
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
