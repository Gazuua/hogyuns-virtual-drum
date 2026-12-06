#pragma once

#include <array>
#include <vector>

#include "AudioHost.h"
#include "core/DrumParts.h"
#include "core/Engine.h"
#include "core/Score.h"
#include "core/TrackPlayer.h"

/** 악보를 드럼으로 대신 친다 (자동연주).

    화면 스레드가 poll마다 pump()를 부르면, 곧(0.3초 안에) 울릴 음표를 엔진 시계의 정확한 시각으로 미리 넘긴다 (hitAt).
    그래서 화면이 잠깐 늦어져도 타이밍은 샘플 단위로 맞는다. 타격의 출처는 autoplay다 (연주 로그의 "auto").

    메트로놈도 악보의 박을 따르게 한다 (setClicks): 곡이 진행되는 동안 박마다의 클릭을 같은 길로 넘긴다 (clickAt).
    자동연주를 켜지 않고 곡만 틀어도 넘긴다. 엔진에는 Session이 그동안 스스로 박을 세지 말라고 알린다.

    두 가지로 돈다.
    - 곡을 따라가기: 악보에 이어진 곡이 반주로 진행되는 동안 곡의 자리를 따라 친다. 재생·멈춤·옮기기·속도·구간 반복은
      반주가 하고, 여기서는 그 자리를 보고 따라간다. 구간이 끝에서 처음으로 도는 이음매는 미리 넘겨 둔다.
    - 곡 없이: 악보의 템포로 엔진 시계에 맞춰 친다 (startFree / stopFree). 끝까지 치면 멈춘다.
      마디 구간을 되풀이하게 할 수 있다 (setFreeLoop). 그때는 멈출 때까지 돈다.
*/
class ScorePlayer
{
public:
    ScorePlayer (hvd::Engine& engineToUse, hvd::TrackPlayer& trackToFollow, AudioHost& audioToUse);

    /** 자동연주를 켜거나 끈다. 끄면 다음 pump가 넘겨 둔 타격(0.3초 안쪽)을 지운다. */
    void setEnabled (bool shouldPlay) noexcept        { enabled = shouldPlay; }
    bool isEnabled() const noexcept                   { return enabled; }

    /** 메트로놈의 박도 넘길지 (메트로놈이 켜져 있는 동안 Session이 켠다). */
    void setClicks (bool shouldClick) noexcept        { clicks = shouldClick; }

    /** 지금 메트로놈의 박을 넘기고 있는지: 박을 넘기기로 했고, 곡을 따라가고 있거나 곡 없이 치고 있다. */
    bool isFeedingClicks() const noexcept             { return clicks && (following || (freeRunning && freeStartSeconds > -1.0e8)); }

    /** 대신 칠 악기 (hvd::ScoreVoice의 비트들). 기본은 전부. 어느 악기인지 모르는 패드는 늘 친다. */
    void setVoices (hvd::ScoreVoices voicesToPlay);
    hvd::ScoreVoices getVoices() const noexcept       { return voices; }

    /** 곡 없이 fromTick부터 친다. speed는 템포에 곱하는 배율이다. 자동연주가 꺼져 있어도 재생선은 흐른다. */
    void startFree (double fromTick, double speed = 1.0);
    void stopFree();
    bool isFree() const noexcept                      { return freeRunning; }

    /** 곡 없이 칠 때 되풀이할 구간 (악보의 시각, 초). 끝이 처음보다 뒤가 아니면 끈다.
        구간의 끝에 놓인 음표는 치지 않고 구간의 처음으로 간다 (곡의 구간 반복과 같다). 치는 중에 바꾸면 지금 자리에서 이어 간다. */
    void setFreeLoop (double startSeconds, double endSeconds);

    /** 곡 없이 치는 동안 엔진 시계가 clock일 때가 몇 번째로 이어 친 토막인지: 다시 시작할 때마다(startFree),
        구간이 한 바퀴 돌 때마다 달라진다. 받아 적기가 토막을 가르는 데 쓴다. */
    std::uint64_t freePassAt (std::uint64_t clock) const;

    /** 곡 없이 치는 동안의 재생선(틱). */
    double getFreeTick (const hvd::Score& score) const;

    /** 카운트인: 악보의 시각 fromSeconds부터 untilSeconds 앞까지의 박은 메트로놈이 꺼져 있어도 낸다 (받아 적기 앞의 한 마디).
        끝이 처음보다 뒤가 아니면 끈다. 그 구간을 다시 지나면 또 울린다 (다시 시작하면 Session이 새로 정하거나 끈다). */
    void setCountIn (double fromSeconds, double untilSeconds) noexcept
    {
        countInFrom = fromSeconds;
        countInUntil = untilSeconds;
    }

    /** 곡 없이 칠 때 악보의 끝에서 멈추지 않고 이어 간다 (받아 적는 동안: 끝을 넘어 계속 적는다). 박도 끝 너머까지 넘긴다. */
    void setFreeEndless (bool shouldGoOn);

    /** 곡 없이 치는 동안, 엔진 시계가 clock일 때의 악보의 시각(초). 받아 적기가 친 때를 악보의 자리로 바꿀 때 쓴다.
        아직 시작하지 않았으면(startFree 뒤 첫 pump 전) false. */
    bool freeSecondsAt (std::uint64_t clock, double& seconds) const;

    struct Context
    {
        const hvd::Score* score = nullptr;    // 지금 악보. 없으면 아무것도 하지 않는다
        std::uint32_t scoreSerial = 0;        // 악보가 바뀔 때마다 달라지는 번호
        bool followsTrack = false;            // 지금 반주가 이 악보의 곡인지
        const hvd::Kit* kit = nullptr;
        double trackSeconds = 0.0;            // 그 곡의 길이 (메트로놈의 박을 곡 끝까지 놓는다). 모르면 0
    };

    /** poll마다 부른다. */
    void pump (const Context& context);

    /** 지금까지 넘긴 타격 수 (검사용). */
    int getNumPosted() const noexcept                 { return numPosted; }

    /** 칠 타격 하나: 악보의 시각(곡이 이어진 악보는 곡 안의 위치, 아니면 틱 0부터 흐른 초)과 킷의 패드. */
    struct Event
    {
        double seconds = 0.0;
        std::uint16_t pad = 0;
        float velocity = 1.0f;

        // 메트로놈의 박이면 음표가 아니다 (accentClick은 마디의 첫 박). eventsOf는 음표만 돌려준다.
        enum class Kind : std::uint8_t { note, click, accentClick };
        Kind kind = Kind::note;
    };

    /** 악보를 그 킷으로 칠 때의 타격들 (시각 순). 음표가 내는 타격은 hvd::strokesOf가 정한다: 음표마다 하나에
        꾸밈음(플램·드래그), 더블·롤, 받아 적은 뒤따르는 타격이 더해지고, 악센트와 크레센도가 세기에 곱해진다.
        킷에 없는 패드는 그 악기 묶음을 대표하는 패드로 치고, 그것도 없으면 뺀다. voices에 없는 악기는 뺀다.
        자동연주와 악보 영상이 함께 쓴다. */
    static std::vector<Event> eventsOf (const hvd::Score& score, const hvd::Kit& kit, hvd::ScoreVoices voices = hvd::allVoices);

private:
    void rebuildEvents (const Context& context);
    void follow (const Context& context);
    void runFree (const Context& context);

    /** 곡 없이 칠 때 엔진 시계 clock에서의 자리를 구간 반복 없이 곧게 센 값 (초). 구간을 돌수록 계속 커진다. */
    double freeLinearAt (std::uint64_t clock) const;

    /** 곧게 센 자리를 악보의 시각으로: 구간 반복이 켜져 있고 구간의 끝을 지났으면 구간 안으로 접는다. */
    double freePosition (double linear) const;

    /** 악보 시각 from 초과 to 이하의 타격을 넘긴다. from은 지금(엔진 시계 clock)에서 aheadSeconds 뒤에 울릴 자리다.
        speed는 악보의 1초가 실제 1 / speed초라는 뜻이다. 큐가 차서 다 못 넘겼으면 넘긴 데까지의 시각을 돌려준다. */
    double post (double from, double to, double aheadSeconds, double speed, std::uint64_t clock, double sampleRate);
    void dropPosted();
    void stopFollowing();    // 따라가기를 그만두고 넘겨 둔 타격을 지운다

    hvd::Engine& engine;
    hvd::TrackPlayer& track;
    AudioHost& audio;

    bool enabled = false;
    bool clicks = false;
    int postedFlags = 0;                    // 지난 pump 때의 enabled와 clicks. 달라지면 넘겨 둔 것을 지우고 다시 넘긴다
    hvd::ScoreVoices voices = hvd::allVoices;

    std::vector<Event> events;              // seconds 순
    std::uint32_t eventsScoreSerial = 0, eventsKitSerial = 0;
    double eventsTrackSeconds = 0.0;
    bool eventsBuilt = false, eventsStale = false;

    // 곡을 따라가기
    bool following = false;
    double postedUntil = 0.0;               // 이 곡 위치까지의 타격은 넘겼다
    bool wrapPosted = false;                // 구간의 이음매를 넘어 처음 쪽까지 넘겨 뒀다 (postedUntil이 이음매 뒤의 자리다)

    // 곡 없이
    bool freeRunning = false;
    std::uint64_t freeStartClock = 0;
    double freeStartSeconds = 0.0, freeSpeed = 1.0;    // postedUntil과 함께 곧게 센 자리다 (구간을 돌아도 접지 않는다)
    int freeRun = 0;
    bool freeLooping = false, freeEndless = false;
    double freeLoopStart = 0.0, freeLoopEnd = 0.0;

    double countInFrom = 0.0, countInUntil = 0.0;    // 이 사이의 박은 메트로놈이 꺼져 있어도 낸다

    int numPosted = 0;
};
