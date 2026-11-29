#pragma once

#include <cstdint>
#include <memory>
#include <string>

/** H.264 영상과 AAC 소리를 MP4 파일 하나로 쓴다. Windows에 들어 있는 인코더(Media Foundation)를 쓰므로
    따로 설치할 것이 없다. 화면 스레드가 아닌 스레드 하나에서 open부터 close까지 부른다.

    영상 프레임과 소리는 시간 순서가 비슷하게 번갈아 넣는다 (프레임 하나, 그 프레임 동안의 소리). */
class Mp4Writer
{
public:
    struct Settings
    {
        int width = 1920, height = 1080;         // 둘 다 짝수
        int framesPerSecond = 60;
        int videoBitsPerSecond = 8'000'000;
        int audioSampleRate = 48000;             // 44100 또는 48000. 스테레오
        int audioBitsPerSecond = 192'000;        // 96000, 128000, 160000, 192000 가운데 하나
    };

    Mp4Writer();
    ~Mp4Writer();

    /** 파일을 만든다. 실패하면 이유를 돌려주고, 성공하면 빈 글을 돌려준다 (아래 함수들도 같다). */
    std::string open (const std::wstring& path, const Settings& settings);

    /** 다음 프레임. 위에서 아래로, 화소마다 파랑·초록·빨강·(안 씀) 4바이트. stride는 한 줄의 바이트 수. */
    std::string writeFrame (const std::uint8_t* pixels, int stride);

    /** 이어지는 소리. 왼쪽, 오른쪽 순서의 16비트. */
    std::string writeAudio (const std::int16_t* interleaved, int numFrames);

    /** 파일을 마무리한다. */
    std::string close();

    /** 그래픽 카드의 인코더로 열렸는지 (아니면 Windows의 소프트웨어 인코더). */
    bool isUsingHardware() const noexcept;

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
