#pragma once

#include <juce_core/juce_core.h>

#include <atomic>
#include <optional>
#include <thread>

/** 킷 폴더를 다른 스레드에서 통째로 복사한다. 샘플은 새로 쓰지 않고 같은 파일에 이름을 하나 더 단다(하드 링크).
    기본 킷도 1초가 안 걸리고 자리를 차지하지 않으며, 어느 한쪽 킷을 지워도 다른 쪽은 그대로다. 앱은 샘플 파일의 속을
    고치지 않으므로 함께 써도 된다. 링크를 못 만드는 디스크(NTFS가 아닌 것)에서는 전처럼 복사한다.
    화면 스레드는 멈추지 않고, 진행은 상태 등이 보인다. 다 되면 화면 스레드(Session::poll)가 결과를 받아 마무리한다 (이름 적기, 폴더 옮기기, 킷 바꾸기).
    파일 하나를 다 쓸 때마다 진행을 세고, 그만두라고 하면 다음 파일 앞에서 멈춘다. */
class KitCopier
{
public:
    KitCopier() = default;
    ~KitCopier();

    /** from 폴더 안의 파일을 to 폴더로 복사하기 시작한다. 이미 돌고 있으면 false. */
    bool start (const juce::File& from, const juce::File& to);

    /** 시작해서 아직 결과를 받아 가지 않았는지 (복사가 끝나도 takeResult 전까지는 true). */
    bool isBusy() const noexcept                { return busy.load(); }

    /** 0 ~ 1 (파일 크기로 센다). */
    float getProgress() const noexcept          { return progress.load(); }

    /** 다음 파일 앞에서 멈춘다. */
    void cancel() noexcept                      { cancelled.store (true); }

    struct Result
    {
        juce::String error;      // 비면 다 복사했다
        bool cancelled = false;
    };

    /** 복사가 끝났으면 결과를 한 번 돌려준다 (스레드를 거둔다). 아직이면 비어 있다. */
    std::optional<Result> takeResult();

private:
    void run (juce::File from, juce::File to);

    std::thread thread;
    std::atomic<bool> busy { false }, finished { false }, cancelled { false };
    std::atomic<float> progress { 0.0f };
    Result result;    // 스레드가 finished를 켜기 전에 적는다

    JUCE_DECLARE_NON_COPYABLE (KitCopier)
};
