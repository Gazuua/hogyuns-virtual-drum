#pragma once

#include <juce_gui_basics/juce_gui_basics.h>

#include <memory>

/** 무대 2 부품 모음: 버튼 종류, 스위치 칩, 나뉜 버튼, 칩, 상태 등, 알림, 아이콘, 색, 글자를 한 화면에 늘어놓는다.
    --screenshot <PNG> --page components 로 찍어 지금 테마의 모양을 본다 (화면 에이전트가 부품을 확인할 때). */
std::unique_ptr<juce::Component> makeComponentGallery();
