#pragma once

#include <juce_core/juce_core.h>

#include <vector>

#include "core/Chart.h"
#include "core/Engine.h"
#include "core/KeyCode.h"
#include "core/Kit.h"
#include "core/PracticeStats.h"
#include "core/SpeedTrainer.h"
#include "core/TempoFit.h"
#include "core/TrackPlayer.h"

class ChartLibrary;

/** 반주의 반복 구간을 돌며 속도를 올린다 (규칙은 hvd::SpeedTrainer). 바퀴마다 사람이 친 타격의 박자를
    켠 뒤로 친 것에서 찾은 박 격자로 잰다 (hvd::fitTempo, 연습 기록과 같은 analysePractice). Session이 갖고, 화면 스레드에서
    타격마다 addHit()를, 타격을 다 넘긴 뒤 reachLap()을, poll마다 update()를 부른다.
    바퀴는 반주기가 이음매를 낼 때 센다 (hvd::TrackPlayer::getLapCount). 켜 둔 동안 속도를 손으로 바꾸면 거기서 이어 간다. */
class LoopTrainer
{
public:
    /** 사용자가 정하는 값 (퍼센트). settings.json의 "speedTrainer"에 적는다. */
    struct Settings
    {
        int startPercent = 70;      // 켤 때의 속도
        int targetPercent = 100;    // 여기까지 올린다
        int stepPercent = 5;        // 한 번에 올리는 폭
        int passPercent = 80;       // 한 바퀴의 박에 맞음이 이 이상이면 올린다

        juce::var toVar() const;
        static Settings fromVar (const juce::var& value);
    };

    LoopTrainer (hvd::TrackPlayer& trackToDrive, const ChartLibrary& chartsToRead);

    /** 켜 둔 동안 바꿔도 된다. 시작 속도는 다음에 켤 때부터. */
    void setSettings (const Settings& newSettings);
    Settings getSettings() const;

    /** 켠다. 반복 구간이 없으면 false. songFile은 지금 열린 곡이다 (알고 있는 템포를 찾는다). */
    bool start (const juce::File& songFile);
    void stop();
    bool isOn() const noexcept                         { return on; }

    /** 엔진이 낸 타격 하나. songSeconds는 그 소리가 곡에 놓인 자리, hitLap은 그때의 바퀴 번호(AudioHost::TrackSync::lapAt).
        사람이 친 것만 센다 (hvd::isPlayedByHand). 다음 바퀴의 타격이면 앞 바퀴를 먼저 마친다. */
    void addHit (const hvd::HitEvent& event, const hvd::Kit& kit, double songSeconds, std::uint32_t hitLap);

    /** 반주가 지금까지 이어 돈 바퀴 수(TrackSync::laps). 늘었으면 바퀴를 마치고 박자를 재어 속도를 정한다.
        그 바퀴의 타격을 모두 addHit()로 넘긴 뒤에 부른다. */
    void reachLap (std::uint32_t laps);

    /** 구간이 꺼지거나 다른 곡이 열리면 그만둔다. 손으로 바꾼 속도를 이어 받는다. */
    void update (const juce::File& currentSong);

    /** 화면에 적을 말. 예: "75%  ·  지난 바퀴 82%  ·  80% 넘으면 올림" */
    juce::String getStatusText() const;

    const hvd::SpeedTrainer& getRule() const noexcept  { return rule; }
    bool hasTiming() const noexcept                    { return timing.found; }

private:
    void finishLap();

    hvd::TrackPlayer& track;
    const ChartLibrary& charts;
    hvd::SpeedTrainer rule;
    juce::File song;
    bool on = false;
    float tempoHint = 0.0f;                   // 그 곡의 알고 있는 템포 (없으면 0)
    hvd::TempoFit timing;                     // 켠 뒤로 친 것에서 찾은 박 격자. 바퀴를 마칠 때마다 다시 찾는다
    std::uint32_t lap = 0;                    // 지금 바퀴의 번호 (반주기가 이어 돈 횟수)

    std::vector<hvd::PracticeHit> lapHits;    // 이번 바퀴에 박자를 잴 타격
    std::vector<hvd::TempoFitHit> songHits;   // 켠 뒤로 사람이 친 타격 (곡 위치). 구간을 돌수록 쌓여 격자가 정확해진다
    int lapPlayed = 0;                        // 이번 바퀴에 사람이 친 타격 (누르고 있어 이어진 것은 뺀다)
};
