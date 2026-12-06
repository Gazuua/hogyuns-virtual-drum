#pragma once

/** 창의 제목 줄과 작업 표시줄 아이콘을, 실행 파일에 든 아이콘(assets/app.rc)에서 제 크기의 그림으로 골라 붙인다.
    그대로 두면 JUCE가 32px 그림 하나를 꺼내 쓰고 Windows가 그것을 줄여 그려 작은 아이콘이 거칠다.
    hwnd는 Windows 창 핸들(HWND). 아이콘이 없는 빌드에서는 아무것도 하지 않는다. */
void applyWindowIcons (void* hwnd);

/** 창에 붙은 아이콘 가운데 Windows가 바라는 크기 그대로인 것의 수 (큰 것, 작은 것 해서 0 ~ 2). 검사용. */
int countWindowIcons (void* hwnd);

/** 이 프로세스가 창을 맨 앞으로 가져올 권한을 다른 프로그램에 넘긴다. 이미 켜진 드럼이 있을 때,
    방금 켠 두 번째 실행이 그 창을 앞으로 부를 수 있게 한다 (Windows는 뒤에 있는 프로그램이 스스로 앞에 오는 것을 막는다). */
void allowOtherProgramsToComeForward();

/** 떠 있는 작은 창(확인 창)의 모서리를 Windows 11이 둥글게 그리게 하고, 창 테두리를 그 색(0xRRGGBB)으로 둔다.
    Windows 10처럼 지원하지 않으면 false (그때는 그리는 쪽이 네모 테두리를 그린다). */
bool applyRoundedCorners (void* hwnd, unsigned int borderRgb);
