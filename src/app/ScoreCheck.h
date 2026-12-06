#pragma once

#include <juce_core/juce_core.h>

/** 자체 검사의 한 부분 (ScoreCheck.cpp): 악보를 파일로 적고 읽기, 악보 폴더 다루기, 연주 로그의 연주를 악보로 만들기,
    박자 고치기, 곡과 잇기, 자동연주, 악보 화면과 연주 화면의 악보 줄, 종이 악보(PDF와 그림). 임시 폴더에 작은 킷과 곡을 만들어 세션을 따로 연다.
    소리 장치가 열리지 않으면 자동연주의 타이밍 검사는 건너뛴다 (실패로 세지 않는다). */
bool checkScores (const juce::File& temp, juce::String& report);
