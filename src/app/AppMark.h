#pragma once

#include <juce_graphics/juce_graphics.h>

namespace ui
{

/** 앱 윗줄 마크의 색. 화면 코드는 색을 직접 적지 않으므로 부르는 쪽이 테마 토큰을 넘긴다
    (무대 2의 flame, ember, spark). head는 기본이 투명이라 헤드를 비워 바탕이 보인다.
    밝은 바탕에서는 번개가 묻히므로 어두운 색을 준다. */
struct AppMarkColours
{
    juce::Colour flame;     // 불꽃
    juce::Colour ember;     // 테
    juce::Colour spark;     // 번개
    juce::Colour head;      // 헤드 (테 안쪽)
};

/** 마크의 조각. */
enum class AppMarkPart
{
    flame,
    ring,
    bolt,
    head
};

/** 마크 path 좌표의 한 변. 24 격자에 맞춰 그렸다. */
constexpr float appMarkSize = 24.0f;

/** 앱 아이콘(불타는 헤드)을 덜어 낸 마크를 area 가운데에 정사각형으로 그린다. 24~26px에 맞춘 모양이다.
    정수 좌표의 24px 상자에 그리면 테의 끝이 화소에 맞는다. */
void drawAppMark (juce::Graphics&, juce::Rectangle<float> area, const AppMarkColours&);

/** 조각의 path (0 ~ appMarkSize 좌표). 불꽃·테·번개는 assets/icon-mark.svg와 같다. */
const juce::Path& getAppMarkPath (AppMarkPart);

/** 자체 검사: path가 비지 않고 24 상자 안에 있는지, 그린 색이 제자리에 나오는지,
    markSvg(assets/icon-mark.svg)가 있으면 그 path와 같은지. 문제가 없으면 true. */
bool checkAppMark (const juce::File& markSvg, juce::String& report);

} // namespace ui
