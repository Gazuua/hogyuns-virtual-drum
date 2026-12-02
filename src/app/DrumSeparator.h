#pragma once

#include <juce_core/juce_core.h>

#include <atomic>

/** 드럼 분리 도구(tools/demucs-env의 파이썬으로 도는 tools/separate_drums.py)를 띄우고 일을 맡긴다.

    도구는 하나만 띄워 여러 스레드가 함께 쓴다. 일은 큐 폴더에 파일로 넣고, 도구는 이름 순서대로 하나씩 처리한다.
    도구는 이 프로그램이 끝나거나 5분 동안 일이 없으면 스스로 끝난다. 그 뒤에 맡기는 일은 도구를 다시 띄운다.
    공개 함수는 어느 스레드에서 불러도 된다.
*/
class DrumSeparator final
{
public:
    /** 일을 맡긴 쪽. 기다리는 동안 멈출지 묻고 진행을 알린다. */
    struct Caller
    {
        virtual ~Caller() = default;
        virtual bool shouldStop() const = 0;
        virtual void pause (int milliseconds) = 0;              // 기다린다. 누가 깨우면 일찍 돌아온다
        virtual void setStage (const juce::String& stage) = 0;
        virtual void setFraction (float fraction) = 0;          // 지금 단계의 진행 정도 (0 ~ 1)
    };

    /** dataRoot 아래 tools/ 의 도구를 쓴다. */
    explicit DrumSeparator (const juce::File& dataRoot);
    ~DrumSeparator();

    bool isInstalled() const;

    /** 도구가 계산에 쓰는 장치: "cuda"(그래픽 카드) 또는 "cpu". 아직 띄운 적이 없으면 비어 있다. */
    juce::String getDevice() const;

    /** 도구를 띄우고 준비될 때까지 기다린다. 이미 떠 있으면 바로 돌아온다. 실패하면 이유를 돌려준다.
        다른 스레드가 띄우는 중이면 그것을 기다린다. 기다리는 동안 다른 스레드를 막지 않는다. */
    juce::String start (Caller& caller);

    /** input(16비트 WAV)을 드럼(drums)과 나머지(backing)로 나눠 쓴다. 도구가 없으면 띄운다.
        도구가 이 일을 받기 전에 끝났으면 한 번 다시 띄워 맡긴다.
        실패하면 이유를, caller가 멈추라고 하면 "cancelled"를 돌려준다. 멈추면 맡긴 일을 거둬들인다. */
    juce::String separate (const juce::File& input, const juce::File& drums, const juce::File& backing, Caller& caller);

    /** 도구를 끝낸다. 맡긴 일은 "도구가 중간에 끝났습니다"로 끝난다. */
    void stop();

private:
    void stopUnlocked();
    static juce::String lastLogLine (const juce::File& folder);

    const juce::File python, script;

    // 도구 하나를 모든 스레드가 함께 쓴다 (lock으로 지킨다). 준비를 기다리는 동안에는 lock을 쥐지 않고 starting만 둔다.
    juce::CriticalSection lock;
    juce::ChildProcess process;
    juce::File queue;
    juce::String device;
    bool ready = false;       // 도구가 모델을 읽고 일을 받을 수 있다
    bool starting = false;    // 한 스레드가 도구를 띄우고 준비를 기다리는 중
    std::atomic<int> jobCount { 0 };

    JUCE_DECLARE_NON_COPYABLE (DrumSeparator)
};
