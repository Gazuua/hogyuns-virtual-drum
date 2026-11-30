#pragma once

/** 창의 제목 줄과 작업 표시줄 아이콘을, 실행 파일에 든 아이콘(assets/app.rc)에서 제 크기의 그림으로 골라 붙인다.
    그대로 두면 JUCE가 32px 그림 하나를 꺼내 쓰고 Windows가 그것을 줄여 그려 작은 아이콘이 거칠다.
    hwnd는 Windows 창 핸들(HWND). 아이콘이 없는 빌드에서는 아무것도 하지 않는다. */
void applyWindowIcons (void* hwnd);

/** 창에 붙은 아이콘 가운데 Windows가 바라는 크기 그대로인 것의 수 (큰 것, 작은 것 해서 0 ~ 2). 검사용. */
int countWindowIcons (void* hwnd);
