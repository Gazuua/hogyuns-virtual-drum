#pragma once

#include <cmath>
#include <cstdint>
#include <vector>

namespace hvd
{

/** 화면에서 마우스로 칠 수 있는 자리 하나. 좌표는 모니터의 실제 화소(물리 좌표)다. */
struct MouseTarget
{
    enum class Shape : std::uint8_t { ellipse, rectangle };

    Shape shape = Shape::rectangle;
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;    // 테두리 사각형. 타원은 이 안에 꽉 차게 그린다
    std::uint16_t pad = 0;
    float velocity = 0.9f;
    bool followPedals = true;                 // 키로 친 것처럼 페달을 따른다
    int spot = -1;                            // 화면이 이 자리를 알아보는 번호 (번쩍일 자리를 고를 때 쓴다)
    std::vector<std::uint16_t> chokes;        // 오른쪽 단추로 잡으면 함께 멈출 패드들

    bool contains (float x, float y) const noexcept
    {
        if (x < left || x > right || y < top || y > bottom)
            return false;

        if (shape == Shape::rectangle)
            return true;

        const auto halfWidth = 0.5f * (right - left), halfHeight = 0.5f * (bottom - top);

        if (halfWidth <= 0.0f || halfHeight <= 0.0f)
            return false;

        const auto dx = (x - (left + halfWidth)) / halfWidth;
        const auto dy = (y - (top + halfHeight)) / halfHeight;
        return dx * dx + dy * dy <= 1.0f;
    }

    bool operator== (const MouseTarget&) const = default;
};

/** 화면 스레드가 만들어 입력 스레드에 넘기는, 지금 보이는 자리들. 한 번 넘긴 뒤에는 바꾸지 않는다. */
struct MouseTargets
{
    float left = 0.0f, top = 0.0f, right = 0.0f, bottom = 0.0f;    // 자리들을 그린 부품. 이 밖은 다른 부품의 자리다
    std::vector<MouseTarget> targets;         // 앞에 있는 것이 먼저다 (겹치면 앞의 것을 친다)

    const MouseTarget* find (float x, float y) const noexcept
    {
        if (x < left || x >= right || y < top || y >= bottom)
            return nullptr;

        for (const auto& target : targets)
            if (target.contains (x, y))
                return &target;

        return nullptr;
    }

    bool operator== (const MouseTargets&) const = default;
};

/** 입력 스레드가 rawMs에 친 기록이 pressedMs(클릭이 생긴 시각의 어림, 메시지 시각, 약 16ms 단위)에 누른 것인지. */
inline bool isNearPress (double rawMs, double pressedMs) noexcept
{
    return rawMs <= pressedMs + 40.0 && rawMs >= pressedMs - 40.0;
}

/** 입력 스레드가 rawMs에 친 클릭이 화면 스레드가 받은 클릭과 같은 클릭인지 (시각은 모두 ms).
    receivedMs는 화면 스레드가 받은 시각, pressedMs는 그 클릭이 생긴 시각의 어림이다.
    입력 스레드가 먼저 받으므로 보통은 받은 시각 바로 앞에 기록이 있다. 화면 스레드가 바빴으면 한참 늦게 받으므로
    생긴 시각으로도 맞춰 본다. */
inline bool isSameClick (double rawMs, double receivedMs, double pressedMs) noexcept
{
    if (rawMs <= receivedMs + 5.0 && rawMs >= receivedMs - 500.0)
        return true;

    return isNearPress (rawMs, pressedMs);
}

/** 입력 스레드가 친 클릭 하나 (시각은 ms). */
struct RawClick
{
    int spot = -1;          // MouseTarget::spot
    bool right = false;     // 오른쪽 단추 (멈춤)
    double timeMs = 0.0;    // 입력 스레드가 받은 때
};

/** 화면 스레드로 온 클릭 하나 (시각은 ms). */
struct UiClick
{
    int view = 0;               // 화면이 정하는 구분 (그림과 타일 등)
    int spot = -1;              // MouseTarget::spot
    bool right = false;
    double timeMs = 0.0;        // 화면 스레드가 받은 때
    double pressedMs = 0.0;     // 누른 때의 어림. 화면 스레드가 바빴으면 timeMs보다 한참 이르다
};

/** 화면 스레드로 온 클릭을 입력 스레드가 친 기록과 짝짓는다. 화면 스레드에서만 쓴다.
    짝은 누른 때가 가장 가까운 기록이다. 그보다 앞선 짝 없는 기록은 화면 쪽이 받지 못한 클릭
    (자리 가장자리, 다른 단추를 누른 채 누른 단추)이라 버린다. 오래된 기록과 짝지으면 뒤 클릭이 줄줄이 밀린다. */
class ClickMatcher
{
public:
    static constexpr double waitMs = 40.0;       // 화면 클릭이 기록을 기다리는 시간. 지나면 입력 스레드가 놓친 것
    static constexpr double keepMs = 10000.0;    // 짝 없는 기록을 두는 시간. 화면 스레드가 오래 바빴을 때를 위해 넉넉히
    static constexpr int maxFailures = 3;        // 놓치거나 다른 자리를 친 일이 이만큼 이어지면 맡기기를 그만둔다

    void addRaw (const RawClick& raw)            { raws.push_back (raw); }
    void addUi (const UiClick& click)            { waiting.push_back (click); }

    /** 기다리는 화면 클릭마다 짝을 찾는다. 짝 없이 waitMs가 지난 클릭은 play로 넘긴다 (입력 스레드가 놓쳤으니 대신 친다).
        놓치거나 다른 자리를 친 일이 maxFailures번 이어졌으면 true. */
    template <typename Play>
    bool reconcile (double nowMs, Play&& play)
    {
        for (auto click = waiting.begin(); click != waiting.end();)
        {
            if (const auto match = findMatch (*click, false); match != raws.end())
            {
                failures = match->spot == click->spot ? 0 : failures + 1;
                raws.erase (raws.begin(), match + 1);
                click = waiting.erase (click);
            }
            else if (nowMs - click->timeMs >= waitMs)
            {
                play (*click);
                ++failures;
                click = waiting.erase (click);
            }
            else
            {
                ++click;
            }
        }

        std::erase_if (raws, [nowMs] (const RawClick& old) { return old.timeMs < nowMs - keepMs; });
        return failures >= maxFailures;
    }

    /** 입력 스레드가 맡지 않을 때 온 화면 클릭. 그래도 입력 스레드가 이미 친 기록이 있으면(맡기기를 막 그만둔 때
        늦게 온 메시지) 그 기록을 지우고 true. 누른 때 가까이의 기록만 본다. 받은 때로 넓게 보면
        그만둘 때 남은 짝 없는 기록(자리 가장자리 등)이 0.5초 안에 새로 누른 클릭을 삼킨다. */
    bool takePlayed (const UiClick& click)
    {
        return take (findMatch (click, true));
    }

    /** 기다리는 화면 클릭을 모두 거둔다. 입력 스레드가 이미 친 것은 빼고, 아직 아무도 치지 않은 것을 돌려준다. */
    std::vector<UiClick> flush()
    {
        std::vector<UiClick> unplayed;

        for (const auto& click : waiting)
            if (! take (findMatch (click, false)))
                unplayed.push_back (click);

        waiting.clear();
        failures = 0;
        return unplayed;
    }

    void clear() noexcept
    {
        raws.clear();
        waiting.clear();
        failures = 0;
    }

    std::size_t getNumRaws() const noexcept      { return raws.size(); }
    std::size_t getNumWaiting() const noexcept   { return waiting.size(); }

private:
    std::vector<RawClick> raws;       // 입력 스레드가 친 클릭 가운데 아직 짝을 찾지 못한 것. 시간순
    std::vector<UiClick> waiting;     // 화면 스레드로 왔으나 아직 기록을 찾지 못한 것
    int failures = 0;

    /** 같은 단추로 친 기록 가운데 누른 때가 가장 가까운 것. 없으면 raws.end().
        nearPressOnly면 누른 때 가까이의 기록만, 아니면 받은 때 바로 앞의 기록도 본다 (isSameClick). */
    std::vector<RawClick>::iterator findMatch (const UiClick& click, bool nearPressOnly)
    {
        auto best = raws.end();
        auto bestDistance = 0.0;

        for (auto candidate = raws.begin(); candidate != raws.end(); ++candidate)
        {
            const auto same = nearPressOnly ? isNearPress (candidate->timeMs, click.pressedMs)
                                            : isSameClick (candidate->timeMs, click.timeMs, click.pressedMs);

            if (candidate->right != click.right || ! same)
                continue;

            const auto distance = std::abs (candidate->timeMs - click.pressedMs);

            if (best == raws.end() || distance < bestDistance)
            {
                best = candidate;
                bestDistance = distance;
            }
        }

        return best;
    }

    /** 짝을 찾았으면 그 기록과 그보다 앞선 기록을 지우고 true. */
    bool take (std::vector<RawClick>::iterator match)
    {
        if (match == raws.end())
            return false;

        raws.erase (raws.begin(), match + 1);
        return true;
    }
};

} // namespace hvd
