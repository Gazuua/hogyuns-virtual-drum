#pragma once

#include <atomic>
#include <condition_variable>
#include <cstdint>
#include <deque>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "SceneRenderer.h"

/** 영상에 넣을 3D 드럼 그림을 제 스레드에서 차례로 그려 둔다. 만들면 바로 시작하고, 없애면 그만둔다.
    화면 스레드는 다 그린 것만 받아 가므로 그리는 동안에도 화면이 멈추지 않는다. */
class SceneFrames
{
public:
    struct Request
    {
        SceneRenderer::Settings settings;
        int numFrames = 0;
        std::vector<hvd::SceneHit> hits;        // 영상의 시각(초)
        std::vector<hvd::SceneHatMove> hatMoves;
        std::vector<hvd::SceneChoke> chokes;
        int rightKickKey = -1;
        hvd::TempoMap beats;                    // 영상의 시각에 맞춘 박 격자. 비어 있으면 120 BPM
        std::vector<hvd::StageShow::Cue> cues;  // 조명이 따를 타격
    };

    explicit SceneFrames (Request request);
    ~SceneFrames();

    /** 다음 프레임이 다 그려졌으면 받는다: 위에서 아래로, 화소마다 파랑·초록·빨강·(안 씀). */
    bool take (std::vector<std::uint8_t>& frame);

    /** 다 쓴 자리를 돌려준다 (다시 쓴다). */
    void giveBack (std::vector<std::uint8_t> frame);

    /** 그리지 못했으면 그 이유. */
    std::string getError() const;

    /** 첫 프레임 앞의 준비가 얼마나 됐는지 (0 ~ 1). */
    float getPreparation() const noexcept    { return preparation.load (std::memory_order_relaxed); }

    /** 그래픽 카드, 걸린 시간, 손발의 타격 수 (보고서용, 영문). */
    std::string describe() const;

private:
    void run();
    void fail (const std::string& reason);

    const Request request;
    std::atomic<bool> stopping { false };
    std::atomic<float> preparation { 0.0f };

    mutable std::mutex lock;
    std::condition_variable room;
    std::deque<std::vector<std::uint8_t>> ready, spare;
    std::string error, report;

    std::thread thread;    // 맨 뒤에 둔다. 위의 것들이 다 만들어진 뒤에 돌기 시작한다
};
