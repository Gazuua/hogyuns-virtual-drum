#pragma once

#include <array>
#include <atomic>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace hvd
{

/** 쓰는 스레드 하나가 값을 차례로 남기고, 다른 스레드들이 잠금 없이 최근 값들을 읽는 고리.

    오디오 스레드가 조각마다 (엔진 시계, 반주 위치) 짝을 남기고, 화면 스레드가 타격이 난 조각의 짝을 찾는 데 쓴다.
    칸마다 순번 잠금(seqlock)을 둔다. 읽는 동안 덮어쓴 칸은 읽기에 실패하므로 찢어진 값을 돌려주지 않는다.
    값은 원자 변수에 나눠 담아, 읽기와 쓰기가 겹쳐도 C++ 규칙상 데이터 경쟁이 없다.
    Capacity는 2의 거듭제곱이고, 그만큼의 최근 값이 남는다.
*/
template <typename Value, std::size_t Capacity>
class SyncRing
{
    static_assert (std::is_trivially_copyable_v<Value>, "values are copied word by word");
    static_assert (Capacity >= 2 && (Capacity & (Capacity - 1)) == 0, "Capacity must be a power of two");

public:
    /** 쓰는 스레드 하나만 부른다. 할당과 잠금이 없다. */
    void push (const Value& value) noexcept
    {
        const auto index = written.load (std::memory_order_relaxed);
        auto& slot = slots[index & mask];

        // 홀수는 쓰는 중이다. 뒤따르는 값 쓰기가 이 표시보다 먼저 보이지 않게 울타리를 둔다.
        slot.sequence.store (2 * index + 1, std::memory_order_relaxed);
        std::atomic_thread_fence (std::memory_order_release);

        Words words {};
        std::memcpy (words.data(), &value, sizeof (Value));

        for (std::size_t i = 0; i < numWords; ++i)
            slot.words[i].store (words[i], std::memory_order_relaxed);

        slot.sequence.store (2 * index + 2, std::memory_order_release);
        written.store (index + 1, std::memory_order_release);
    }

    /** 지금까지 남긴 값의 수. */
    std::uint64_t size() const noexcept    { return written.load (std::memory_order_acquire); }

    /** 가장 최근 값. 아직 없으면 false이고 out은 그대로다. */
    bool latest (Value& out) const noexcept
    {
        for (int attempt = 0; attempt < 64; ++attempt)
        {
            const auto count = written.load (std::memory_order_acquire);

            if (count == 0)
                return false;

            if (read (count - 1, out))
                return true;
        }

        return false;
    }

    /** 최근 값부터 거꾸로 보며 accept가 true인 첫 값을 out에 주고 true.
        그런 값이 없으면 남아 있는 가장 오래된 값을 out에 주고 false. 하나도 없으면 out은 그대로다. */
    template <typename Accept>
    bool findNewest (Accept&& accept, Value& out) const noexcept
    {
        for (int attempt = 0; attempt < 64; ++attempt)
        {
            const auto count = written.load (std::memory_order_acquire);
            const auto oldest = count > Capacity ? count - Capacity : 0;
            Value value {};

            if (count == 0)
                return false;

            // 가장 최근 칸을 못 읽었으면 그새 한 바퀴를 돌았다. 처음부터 다시 본다.
            if (! read (count - 1, value))
                continue;

            for (auto index = count; ; --index)
            {
                out = value;

                if (accept (value))
                    return true;

                // 더 오래된 칸을 못 읽으면 덮어쓰는 중이다. 거기서 멈춘다.
                if (index - 1 == oldest || ! read (index - 2, value))
                    return false;
            }
        }

        return false;
    }

private:
    static constexpr std::size_t mask = Capacity - 1;
    static constexpr std::size_t numWords = (sizeof (Value) + 7) / 8;
    using Words = std::array<std::uint64_t, numWords>;

    struct Slot
    {
        std::atomic<std::uint64_t> sequence { 0 };    // 2n + 2: n번째 값을 다 썼다. 2n + 1: 쓰는 중
        std::array<std::atomic<std::uint64_t>, numWords> words {};
    };

    /** index번째 값을 읽는다. 그 칸이 그 값이 아니거나 읽는 동안 바뀌었으면 false. */
    bool read (std::uint64_t index, Value& out) const noexcept
    {
        const auto& slot = slots[index & mask];
        const auto expected = 2 * index + 2;

        if (slot.sequence.load (std::memory_order_acquire) != expected)
            return false;

        Words words {};

        for (std::size_t i = 0; i < numWords; ++i)
            words[i] = slot.words[i].load (std::memory_order_relaxed);

        // 값 읽기가 아래 순번 확인보다 뒤로 밀리지 않게 한다.
        std::atomic_thread_fence (std::memory_order_acquire);

        if (slot.sequence.load (std::memory_order_relaxed) != expected)
            return false;

        std::memcpy (&out, words.data(), sizeof (Value));
        return true;
    }

    std::array<Slot, Capacity> slots {};
    std::atomic<std::uint64_t> written { 0 };
};

} // namespace hvd
