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
    movingParts,    // 프레임마다: 심벌, 페달
    overlay         // 스틱: 다 쌓은 그림에 얹는다 (제 색에서 그 자리에 있던 것을 뺀 값)
};

/** 메시의 꼭짓점: 통째로 움직이는 것, 뼈대를 따라 휘는 것(사람), 같은 모양을 여럿 놓는 것(관객). */
enum class Placing { rigid, skinned, instanced };

constexpr int maxBones = 18;

std::string meshVertex (Placing placing = Placing::rigid);
std::string depthOnly();                                    // 깊이만 (그림자, 가려진 곳 거르기)
std::string surface (Lighting lighting, int numCylinders, int numDiscs);
std::string relight();                                      // 미리 그린 것에 조명의 밝기·색과 움직이는 것의 그림자를 얹는다
std::string crowd();                                        // 관객, 응원봉, 객석 뒤의 조명, 꽃가루

std::string screenVertex();                                 // 화면을 덮는 삼각형
std::string addEight();                                     // 미리 그린 여덟 장을 쌓는다
std::string addOne();
std::string beams (int numBeams);                           // 연무 속의 빛줄기와 무대 앞 끝의 불기둥·연기. 드럼과 밴드 뒤에만 얹힌다
std::string mirror (int numBeams, int numCylinders, int numDiscs);     // 반들반들한 마루에 비친 빛줄기, 불기둥, 객석의 빛
std::string shrink();                                       // 번지는 빛: 흐리며 줄인다
std::string develop();                                      // 카메라의 흔들림을 넣고 밝기를 눌러 화면의 색으로 바꾼다. 줄은 위에서 아래로

} // namespace sceneshaders
