#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <atomic>
#include <condition_variable>
#include <deque>
#include <functional>
#include <memory>
#include <mutex>
#include <vector>

#include "core/Score.h"

/** 연주 로그의 한 구간을 영상(MP4)으로 만든다.

    로그에는 친 것(패드, 세기, 시각)과 반주의 진행, 누른 키가 다 남아 있다. 그것으로
    - 소리: 엔진을 따로 하나 돌려 드럼을 다시 내고, 반주를 같은 자리에 깔아 섞는다 (연주할 때와 같은 음량, 리미터).
    - 그림: 드럼 세트 그림(KitView)을 프레임마다 다시 그린다. 친 자리가 번쩍이고 하이햇이 페달을 따른다.
      Request::view3d면 그 대신 드러머의 눈높이에서 본 3D 드럼을 그래픽 카드로 그린다 (SceneFrames).
    그래서 미리 녹화를 누르지 않은 연주도 만들 수 있고, 만드는 동안 연주 쪽(입력, 오디오)에는 부담이 없다.

    악보 영상(Request::score): 그림 위쪽에 악보를 재생선과 함께 그린다. 드럼이 악보대로 치는 것은 부르는 쪽이
    악보의 음표를 타격으로 적은 로그를 만들어 넘긴다 (Session::startScoreVideo).

    준비(로그·킷·반주 읽기, 소리 만들기)와 인코딩은 따로 둔 스레드가, 그림은 화면 스레드가 조금씩 그린다.
    3D 그림은 또 다른 스레드가 그리고 화면 스레드는 받아서 악보와 아래 줄만 얹는다.
    start(), cancel(), 조회, onFinished는 모두 화면 스레드에서. */
class VideoExport final : private juce::Thread,
                          private juce::Timer
{
public:
    struct Request
    {
        juce::File logFile;
        double startSeconds = 0.0;          // 로그의 t (초)
        double endSeconds = 0.0;
        juce::File output;                  // 만들 .mp4
        juce::File dataRoot;                // kits/와 keymaps/가 있는 폴더
        juce::String fallbackKit;           // 로그에 적힌 킷·키 배열이 없을 때 쓸 이름
        juce::String fallbackKeymap;
        float masterGain = 1.6f;            // 연주할 때의 전체 음량
        float trackGain = 0.7f;             // 반주 음량
        bool smoothLayers = true;
        bool showLabels = true;             // 그림에 이름과 키를 적을지
        int width = 1920, height = 1080;    // 짝수. 세로가 더 길면 세로 영상의 배치로 그린다 (1080 x 1920)
        int framesPerSecond = 60;           // 60 또는 30
        bool view3d = false;                // 드러머의 눈높이에서 본 3D 그림으로 (훨씬 오래 걸린다)

        /** 반주 파일 → 영상 아래 줄에 적을 곡 이름. 화면 스레드에서 부른다. 없으면 파일 이름(확장자 없이). */
        std::function<juce::String (const juce::File&)> trackTitle;

        /** 로그에 적힌 반주 파일 → 지금 읽을 파일 (옮긴 드럼 뺀 반주). 준비하는 스레드에서 부른다. 없으면 그대로 읽는다. */
        std::function<juce::File (const juce::File&)> locateTrack;

        /** 악보 영상: 그림 위쪽에 이 악보를 재생선과 함께 그린다 (가로 영상은 네 마디씩 두 줄, 세로 영상은 두 마디씩 세 줄.
            지금 줄이 맨 위).
            영상의 0초가 악보의 scoreSecondsAtStart초이고(곡이 이어진 악보는 곡 안의 위치) 그 뒤로 제 속도로 간다. */
        std::shared_ptr<const hvd::Score> score;
        double scoreSecondsAtStart = 0.0;
        bool showScore = true;              // false이면 악보대로 치되 악보는 그리지 않는다 (드럼 그림이 그 자리까지 쓴다)
    };

    /** 연주 하나를 영상으로 만들 때 첫 타격 앞과 마지막 타격 뒤에 두는 시간(초). 뒤는 심벌이 사라질 만큼. */
    static constexpr double leadSeconds = 1.5, tailSeconds = 3.0;

    /** 곡의 한 구간만 만들 때 구간 끝 뒤에 두는 시간(초). 마지막 타격이 조금 울리고 줄어든다. */
    static constexpr double sectionTailSeconds = 1.0;

    VideoExport();
    ~VideoExport() override;

    /** 만들기 시작한다. 이미 만드는 중이면 false. */
    bool start (const Request& request);

    /** 그만둔다. 만들던 파일은 지운다. onFinished는 불리지 않는다. */
    void cancel();

    bool isRunning() const noexcept             { return running.load (std::memory_order_relaxed); }
    float getProgress() const noexcept          { return progress.load (std::memory_order_relaxed); }

    /** 끝난 뒤: 실패했으면 이유, 잘 됐으면 빈 글. */
    juce::String getError() const               { return error; }
    juce::File getOutput() const                { return request.output; }

    /** 무엇을 얼마나 걸려 만들었는지 (도구와 검사용, 영문). */
    juce::String getReport() const              { return report; }

    /** 끝났을 때 (성공이든 실패든). */
    std::function<void()> onFinished;

private:
    struct Prepared;
    struct Drawing;

    void run() override;
    void timerCallback() override;

    juce::String prepare (Prepared& target);
    juce::String encode();
    void beginDrawing();
    void beginScene (int width, int height);
    bool takeSceneFrame();
    void drawKit (double seconds);
    void drawFrame (int frame);
    void finish();

    Request request;
    std::unique_ptr<Prepared> prepared;     // 스레드가 만들어 넘긴다. stage가 frames가 된 뒤에는 화면 스레드가 읽기만 한다
    std::unique_ptr<Drawing> drawing;       // 화면 스레드의 것

    enum Stage { idle = 0, preparing, frames, done };
    std::atomic<int> stage { idle };
    std::atomic<bool> running { false };
    std::atomic<bool> cancelled { false };
    std::atomic<float> progress { 0.0f };

    // 그린 프레임을 인코딩 스레드로 넘기는 줄
    std::mutex queueLock;
    std::condition_variable queueSignal;
    std::deque<std::vector<std::uint8_t>> queue;
    std::vector<std::vector<std::uint8_t>> spare;
    bool allFramesQueued = false;

    int totalFrames = 0;
    int nextFrame = 0;

    juce::String drawingError;                  // 그리다가 실패한 이유 (화면 스레드)
    juce::String error, report;
    juce::String threadError, threadReport;     // 스레드가 적고, 끝난 뒤 화면 스레드가 옮긴다
    juce::String drawingNote;                   // 드럼 그림을 얼마나 키워 얼마나 채웠는지 (보고서용, 화면 스레드)
    double drawMilliseconds = 0.0;

    JUCE_DECLARE_NON_COPYABLE_WITH_LEAK_DETECTOR (VideoExport)
};
