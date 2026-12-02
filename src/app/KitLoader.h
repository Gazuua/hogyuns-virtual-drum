#pragma once

#include <juce_audio_formats/juce_audio_formats.h>

#include <future>
#include <memory>

#include "core/Kit.h"

/** 킷 파일을 읽은 결과. */
struct KitLoadResult
{
    std::unique_ptr<hvd::Kit> kit;      // 킷을 전혀 못 읽었으면 비어 있다
    juce::String error;                 // 못 읽은 이유
    juce::Time fileTime;                // 읽기 직전의 kit.json 수정 시각. 읽는 사이에 바뀌면 파일의 시각과 달라진다
    juce::StringArray warnings;         // 건너뛴 항목들
    double totalSeconds = 0.0;          // 샘플 길이의 합
    double averageTrimMs = 0.0;         // 샘플 앞에서 잘라 낸 무음의 평균 길이
    juce::int64 memoryBytes = 0;        // 샘플이 차지하는 메모리 (다른 킷과 함께 쓰는 것도 센다)
    int decodedFiles = 0;               // 이번에 디코드한 샘플 파일 수
    int reusedFiles = 0;                // 전에 읽어 둔 것을 그대로 쓴 파일 수
};

/** kit.json과 거기 적힌 샘플 파일들을 읽어 엔진이 쓸 수 있는 킷을 만든다.
    샘플 경로는 kit.json이 있는 폴더를 기준으로 한다. 전에 읽은 샘플 파일이 그대로면 다시 디코드하지 않는다 (SampleCache.h). */
KitLoadResult loadKit (const juce::File& kitFile);

/** 킷을 다른 스레드에서 읽기 시작한다. 프로그램을 켤 때 창을 만들고 오디오 장치를 여는 동안 함께 읽어 두려는 것이다.
    화면 스레드에서 부른다. */
void preloadKit (const juce::File& kitFile);

/** preloadKit으로 읽기 시작한 것이 이 파일이면 그 일을 넘겨받는다 (get()이 다 읽을 때까지 기다린다).
    아니면 valid()가 false인 값. 한 번만 받을 수 있다. */
std::future<KitLoadResult> takePreloadedKit (const juce::File& kitFile);
