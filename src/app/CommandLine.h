#pragma once

#include <juce_core/juce_core.h>

// 명령줄 도우미 (Main.cpp와 도구·검사 실행이 함께 쓴다).

/** kits/default/kit.json 이 들어 있는 폴더(데이터 폴더)를 실행 파일 위치에서 위로 올라가며 찾는다.
    못 찾으면 실행 파일의 폴더를 돌려주고 found를 false로 한다. 현재 폴더는 켜는 방법마다 달라 쓰지 않는다. */
juce::File findDataRoot (bool* found = nullptr);

bool hasToolOption (const juce::StringArray& args);

/** 도구 옵션 없이 준 '--' 옵션 가운데 평소 실행이 모르는 것. 없으면 빈 문자열. */
juce::String findUnknownOption (const juce::StringArray& args);

/** 명령줄의 경로를 현재 폴더 기준으로 푼다. 빈 경로는 빈 File()이다 (현재 폴더가 되지 않게). */
juce::File resolvePath (const juce::String& path);
