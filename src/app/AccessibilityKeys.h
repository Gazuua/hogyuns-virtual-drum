#pragma once

#include <array>

/** Windows 접근성 기능의 단축키(고정 키: Shift 다섯 번, 필터 키: 오른쪽 Shift 8초, 토글 키: Num Lock 5초)를
    드럼 창이 앞에 있는 동안만 끈다. Shift를 페달로 거듭 누르면 고정 키 창이 떠 드럼 창이 뒤로 가기 때문이다.
    이미 켜 둔 기능은 건드리지 않는다. 바꾼 값은 사용자 설정(레지스트리)에 적지 않으므로, 프로그램이 죽어도
    다시 로그인하면 원래대로 돌아온다. 화면 스레드에서 부른다. */
namespace accessibilitykeys
{

/** 창이 앞에 올 때 true, 뒤로 가거나 닫힐 때 false. 되돌릴 때는 끈 단축키만 다시 켠다. */
void suppressShortcuts (bool shouldSuppress);

/** 검사용: 세 기능(고정 키, 필터 키, 토글 키)의 지금 값과 사용자 설정에 적힌 값. 읽지 못하면 0. */
std::array<unsigned long, 3> currentFlags();
std::array<unsigned long, 3> savedFlags();

/** 검사용: 켜 두지 않은 기능의 단축키가 모두 꺼져 있는지. */
bool areShortcutsOff();

} // namespace accessibilitykeys
