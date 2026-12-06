#pragma once

// 악보 검사(checkScores, ScoreCheck.cpp)의 부분들이 함께 쓰는 것. 부분마다 파일 하나이고 checkScores가 차례로 부른다.

#include "Session.h"

#include <memory>

/** 부분들이 넘겨 쓰는 것. 앞 부분이 만든 것(first, 세션과 그 악보 폴더의 악보들)을 뒤 부분이 쓴다. */
struct ScoreCheckContext
{
    juce::String& report;
    bool ok = true;

    juce::File root, kitFolder, keymapFile, song, other, scoresFolder;    // 임시 폴더의 작은 킷, 키 배열, 곡 둘, 악보 폴더
    hvd::Score first;                      // 1에서 만든 악보. 2가 악보 폴더에 더한다
    juce::String firstName;                // 2에서 더한 그 악보의 이름. 6이 쓴다
    std::unique_ptr<Session> session;      // 2에서 연다 (1은 세션 없이 돈다)

    void expect (bool condition, const juce::String& what)
    {
        ok = ok && condition;
        report << (condition ? "ok      " : "FAILED  ") << what << "\n";
    }
};

inline bool sameScore (const hvd::Score& a, const hvd::Score& b)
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

void checkScoreFiles (ScoreCheckContext& context);        // 1. 파일, 1-1. MIDI (ScoreCheckFiles.cpp)
void checkScoreStore (ScoreCheckContext& context);        // 2. 악보 폴더, 3. 연주를 악보로, 4. 박자 고치기 (ScoreCheckStore.cpp)
void checkScorePages (ScoreCheckContext& context);        // 5. 화면 (ScoreCheckPages.cpp)
void checkRecordingBasis (ScoreCheckContext& context);    // 6. 받아 적기의 바탕 (ScoreCheckRecording.cpp)

/** 7. 자동연주, 8. 받아 적기 (ScoreCheckLive.cpp). 소리 장치가 열리지 않았으면 건너뛴다. context.ok를 돌려준다. */
bool checkScoreLive (ScoreCheckContext& context);
