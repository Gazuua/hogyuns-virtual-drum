#pragma once

#include <string>

/** 3D 드럼 그림(SceneRenderer)의 셰이더 (GLSL 4.30). 재질 번호는 hvd::SceneMaterial과 같다. */
namespace sceneshaders
{

/** 빛을 어디까지 셈할지. */
enum class Lighting
{
    fixedParts,     // 안 움직이는 것을 미리 그린다: 조명마다 한 장, 나머지 빛 한 장
    restingCymbals, // 가만히 있는 심벌이 되비치는 빛만 미리 그린다
    movingParts     // 프레임마다: 스틱, 심벌, 페달
};

std::string meshVertex();                                   // 메시의 꼭짓점
std::string depthOnly();                                    // 깊이만 (그림자, 가려진 곳 거르기)
std::string surface (Lighting lighting, int numCylinders, int numDiscs);
std::string relight();                                      // 미리 그린 것에 움직이는 것의 그림자를 얹는다

std::string screenVertex();                                 // 화면을 덮는 삼각형
std::string addSeven();                                     // 미리 그린 일곱 장을 쌓는다
std::string addOne();
std::string shrink();                                       // 번지는 빛: 흐리며 줄인다
std::string develop();                                      // 밝기를 눌러 화면의 색으로 바꾼다. 줄은 위에서 아래로

} // namespace sceneshaders
