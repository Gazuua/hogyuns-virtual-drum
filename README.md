# Hogyun's Virtual Drum

PC 키보드(와 마우스, 풋스위치, MIDI 패드)로 연주하는 Windows용 가상 드럼입니다. 혼자 쓰려고 만든 취미 프로젝트이고, 화면은 한국어입니다.

## ⬇️ [설치 파일 받기](https://github.com/Gazuua/hogyuns-virtual-drum/releases/latest)

Windows 10 이상 64비트. 받아서 실행하면 관리자 권한 없이 설치됩니다. "Windows의 PC 보호" 창이 뜨면 **추가 정보 → 실행**을 누릅니다. 0.3.0부터는 앱 안에서 바로 업데이트합니다.

## 📖 [사용 설명서 보기](docs/manual.html)

화면마다 무엇을 누르면 무엇이 되는지 적은 한 장짜리 설명서입니다. 설치하면 시작 메뉴에도 생깁니다. 저장소에서는 `docs/manual.html`을 받아 브라우저로 엽니다.

## 🥁 시연 영상

앱에서 적은 악보를 3D 드럼이 치는 영상입니다. 앱의 [영상 만들기]로 만들었습니다. 소리는 꺼진 채로 시작하니 🔇를 눌러 켜세요.

https://github.com/user-attachments/assets/ecfb9b81-3429-4f50-917c-e3476290e5e5

![3D 영상의 한 장면](docs/screenshots/video-3d.jpg)

## 화면

![연주 화면](docs/screenshots/play.png)

## 할 수 있는 것

- **연주**: 키나 드럼 그림의 패드를 누르면 울립니다. Raw Input으로 키를 받고, 내장 사운드를 WASAPI로 드라이버가 허락하는 가장 작은 버퍼로 엽니다.
- **키 배열**: 키마다 패드와 세기를 정합니다. 누르고 있는 동안의 연타, 버즈 롤, 심벌 스웰(점점 커지는 연타), 더블, 플램, 패턴 반복, 세기 보조 키가 있습니다. 마우스 옆 단추도 키처럼 적을 수 있습니다.
- **풋스위치**: 키보드로 잡히는 USB 풋스위치를 페달로 등록해 키보드와 따로 씁니다. 하이햇 페달을 떼면 반열림, 밟았다 바로 떼면 풋 스플래시가 납니다.
- **실제 드럼처럼**: 킥이나 탐을 치면 스네어 줄이 함께 작게 떨고, 심벌을 오른쪽 단추로 누르면 손으로 잡은 것처럼 멈춥니다.
- **킷**: 패드마다 모아 둔 소리 가운데 하나를 고르고 음량, 피치, 세기 곡선을 다듬습니다. SFZ 킷도 가져옵니다.
- **믹서와 이펙트**: 패드마다 음량, 팬, 리버브. 드럼 전체에 EQ, 컴프레서, 리버브, 리미터.
- **반주와 녹음**: 음악 파일을 틀고 따라 칩니다. 연주 화면 아래 줄에서도 틀고 멈춥니다. 진행 막대에 곡의 파형과 악보의 마디선이 보입니다. 속도를 바꿔도 음높이는 그대로이고 구간 반복이 됩니다. 원곡의 드럼을 빼고 틀 수도 있습니다. 구간을 돌며 박자가 맞으면 속도를 올리는 연습도 됩니다(시작·끝 배율, 올리는 폭, 기준을 정함). WAV 녹음, MIDI 내보내기.
- **악보**: 곡을 틀고 친 것이 박자에 맞춰 오선 드럼 악보가 됩니다.
  - **받아 적기**: 켜고 치면 한 마디를 세어 준 뒤 치는 대로 적힙니다. 구간을 돌리면 겹쳐 쌓이고, 친 악기만 덮어쓸 수도 있습니다. 메트로놈을 켜고 곡 없이 치면 그 박이 곧 악보의 박입니다. 이미 친 연주도 가져옵니다.
  - **박자**: 템포와 첫 박, 세 박 마디(3/4)인지는 친 것에서 찾습니다. 템포가 중간에 바뀌거나 조금씩 흐르는 곡도 따라갑니다. 두 배·절반과 마디줄은 화면에서 고치고, 박자표는 2/4 ~ 7/4와 6/8·9/8·12/8을 고릅니다.
  - **찍기**: 악보를 눌러 음표를 넣고 뺍니다(마우스를 올린 자리가 어느 악기인지 이름이 뜹니다). 악센트·고스트, 플램·드래그, 더블·롤을 달고, 오선 아래를 끌어 크레센도·디크레센도를 놓습니다. 마디를 복사하고 넣고 뺍니다.
  - **듣기**: 드럼이 악보대로 대신 칩니다(킥만 맡기는 식으로 대신 칠 악기를 고르고, 고른 마디만 되풀이). 악센트와 크레센도, 롤이 소리에 반영됩니다. 메트로놈을 켜면 곡의 박에 맞춰 울립니다. 연주 화면에는 지금 치는 줄과 다음 줄이 보입니다.
  - **내보내기**: 인쇄할 수 있는 종이 악보(A4, PDF나 PNG), 악보와 드럼 그림이 함께 나오는 영상(MP4), 드럼 MIDI 파일(들여오기도 됨).
- **연주 로그와 연습 기록**: 친 것이 저절로 파일에 남고, 곡에 맞춰 친 연주의 박자를 악기별, 구간별로 보여 줍니다. 구간을 누르면 그 구간을 바로 반복해 연습합니다.
- **녹화**: 연주를 드럼 그림과 소리가 담긴 영상(MP4)으로 저장합니다. 연주 로그로 그림과 소리를 다시 만들기 때문에, 미리 녹화를 누르지 않은 연주도 연습 기록에서 영상으로 만들 수 있습니다. 흐름 그래프를 끌어 고른 구간만 만들거나, 세로 영상(1080 x 1920)으로도 만듭니다. 드럼 그림은 위에서 본 2D와 드러머 시점의 3D 가운데 고릅니다. 3D는 공연 무대입니다. 스틱과 트윈 페달이 친 대로 움직이고, 밴드와 관객이 박을 타고, 크래시에 조명이 번쩍이고 불기둥과 꽃가루가 터집니다.
- **자동 백업**: 킷과 키 배열을 고칠 때마다 이전 상태가 남아 [백업]에서 되살립니다. 방금 고친 것은 [↶]로 되돌립니다.
- **연주를 막지 않는 화면**: 드럼이 주인공인 어두운 무대이고, 누를 것은 드럼 그림 밖 위아래 띠에만 있습니다. 곡이 재생 중이면 반주 줄은 재생선 손잡이 끌기만 받아, 마우스로 치다 빗나가도 곡이 옮겨지지 않습니다. 받아 적기·녹음·영상 만들기처럼 돌아가는 일은 윗줄 가운데 한 곳에 뜨고, 알림은 창 없이 떠서 마우스 드럼을 막지 않습니다. 단축키는 F3 재생·멈춤, Home 처음으로, Esc 소리 끄기이고, 키 배열이 드럼에 쓰는 키는 드럼에 넘깁니다.

| 반주 · 녹음 | 키 배열 |
|---|---|
| ![반주 · 녹음](docs/screenshots/track.png) | ![키 배열](docs/screenshots/keys.png) |

| 킷 | 믹서 |
|---|---|
| ![킷](docs/screenshots/kit.png) | ![믹서](docs/screenshots/mixer.png) |

| 악보 | 악보 편집 |
|---|---|
| ![악보](docs/screenshots/score.png) | ![악보 편집](docs/screenshots/score-edit.png) |

| 연주 화면의 악보 줄 | 악보 영상 |
|---|---|
| ![연주 화면의 악보 줄](docs/screenshots/play-score.png) | ![악보 영상](docs/screenshots/score-video.png) |

## 기술 스택

| 영역 | 사용한 것 |
|---|---|
| 언어 | C++20 (MSVC) |
| 프레임워크 | JUCE 9.0.6 (화면, 오디오 장치, 파일 형식). 코어 로직은 JUCE 없는 순수 C++ |
| 오디오 출력 | WASAPI 저지연 공유 모드 또는 독점 모드. 버퍼는 드라이버가 허락하는 가장 작은 것(드라이버에 따라 2.7~10ms). ASIO 없이 내장 사운드로 |
| 입력 | Win32 Raw Input (키보드, 풋스위치), MIDI |
| 빌드 | CMake + Ninja. JUCE의 CMake 함수 없이 모듈 소스를 직접 컴파일 |
| 드럼 분리 | Demucs 4.1 (htdemucs) + PyTorch 2.8 (CUDA) |
| 도구 | Python 3.12, ffmpeg, PowerShell 7 |
| 데이터 | JSON (킷, 키 배열), JSON Lines (연주 로그) |

C++ 약 5만 6천 줄(코어 9천, 앱 4만 1천, 테스트 6천. 빈 줄과 주석 줄은 뺌).

## 구조

### 잠금 없는 오디오 경로

악기는 누른 순간 소리가 나야 합니다. 키 입력부터 소리까지의 길에는 잠금도 메모리 할당도 없습니다.

```mermaid
flowchart LR
    K["입력 스레드<br/>Raw Input → 키 배열 해석"]
    M["MIDI 장치 스레드"]
    U["화면 스레드"]
    A["오디오 스레드<br/>엔진 · 반주 재생기 · 이펙트"]
    D["WASAPI 장치<br/>가장 작은 버퍼"]

    K -- "SPSC 큐" --> A
    M -- "SPSC 큐" --> A
    U -- "SPSC 큐" --> A
    A --> D
    A -- "타격 알림 큐" --> U
```

- **키보드와 마우스 클릭은 화면과 다른 스레드에서 받습니다.** Raw Input 전용 스레드가 키와 클릭을 받아 곧바로 엔진에 지시를 보내므로, 화면이 바빠도 연주는 밀리지 않습니다. 클릭한 자리는 화면이 넘겨 둔 자리 목록(모니터의 실제 화소)에서 찾습니다.
- **보내는 스레드마다 큐를 따로 둡니다.** 입력, 화면, MIDI가 각자의 SPSC 큐를 써서 잠금도 CAS 재시도도 필요 없습니다.
- **오디오 콜백에서는 메모리 할당, 잠금, 파일 접근, 로그 출력을 하지 않습니다.** 킷을 바꿀 때도 포인터만 넘기고, 예전 킷은 큐로 돌려받아 화면 스레드에서 지웁니다.
- 엔진은 256보이스. 모자라면 사라지는 중인 소리, 같은 패드의 오래된 소리, 가장 작은 소리 순으로 3ms 동안 줄여 내줍니다. 세기 레이어, 라운드 로빈, 초크 그룹(하이햇을 닫으면 열린 소리가 끊김), 3밴드 EQ·컴프레서·리버브를 직접 구현했습니다.
- 세기 레이어가 바뀌는 자리에서 소리가 튀지 않습니다. 샘플을 읽을 때 BS.1770 K 가중 크기를 재 두고, 레이어마다 가운데 세기의 크기는 두고 그 사이를 곧게 잇습니다. 같은 측정으로 패드 음량을 맞추는 도구(`--loudness`)도 있습니다.

### 샘플 단위의 타이밍

- **연타는 오디오 스레드가 칩니다.** 롤, 버즈, 패턴, 스웰은 엔진 안에서 샘플 단위로 만들어져 스레드 스케줄링에 흔들리지 않습니다.
- **대신 쳐 주는 타격은 시각을 정해 미리 넘깁니다.** 다시 재생과 악보의 자동연주는 0.3초쯤 앞의 타격을 엔진 시계 기준으로 예약합니다. 자동연주는 곡의 자리를 따라가며 넘기고, 구간 반복의 이음매 너머도 미리 넘깁니다(자체 검사에서 곡의 자리와 0.00ms). 메트로놈의 박도 같은 길로 넘겨, 악보가 있는 곡을 틀면 클릭이 곡의 박에 놓입니다.
- **타격마다 곡의 어느 자리였는지 압니다.** 오디오 스레드가 블록마다 "엔진 시계와 반주 위치의 짝"을 seqlock으로 적어 두고, 다른 스레드가 잠금 없이 읽어 곡 안의 위치로 바꿉니다. 연주 로그와 연습 기록, 속도 올리기가 씁니다.
- **반주는 속도를 바꿔도 음높이가 그대로입니다.** WSOLA를 직접 구현했습니다.
- **리미터는 지연이 없습니다.** 미리 보기 없이 넘는 샘플에서 바로 게인을 내려, 음량을 키워도 소리가 늦어지지 않습니다.

### 코어와 앱의 분리, 그리고 검증

- `src/core/`는 JUCE를 쓰지 않는 순수 C++입니다(엔진, 이펙트, 키 배열 해석, 반주 재생기, 박자 통계, 박 격자 찾기, 악보의 정박 보정과 조판). 화면이나 장치 없이 테스트합니다.
- **자동 테스트**: 외부 프레임워크 없이 코어만 담은 콘솔 프로그램(`scripts/test.ps1`)과 본 프로그램(`--coretests`)에 들어 있습니다. 5,000개 넘는 검사가 엔진이 낸 소리의 샘플 위치와 크기를 직접 확인합니다.
- **자체 검사**(`--selftest`): 창 없이 1분쯤 프로그램 전체를 돌립니다. 실제 오디오 장치를 무음으로 열어 키 입력부터 출력까지, WAV 녹음, 반주, MIDI, 연주 로그, 백업, 악보의 자동연주와 받아 적기, 곡의 박을 따르는 메트로놈, 영상 만들기를 확인합니다.
- **화면**: `--screenshot`으로 PNG를 그려 확인합니다. 드럼 세트 그림은 이미지 없이 코드로 그리고, 움직이지 않는 부분은 미리 그려 두어 친 자리만 다시 그립니다. 색·글자·반경·그림자는 테마 하나(graphite, midnight, light)에서 나오고, 버튼·슬라이더·스위치와 아이콘도 이미지 없이 직접 그립니다(`ui::LookAndFeel`, `ui::icons`).

### 그 밖에

- **풋스위치 구분**: 키보드로 잡히는 풋스위치를 장치의 제조사·제품 번호로 알아보고, 거기서 온 키만 "페달" 키로 바꿉니다. USB 보고 간격도 어림합니다.
- **연주 로그**: 타격의 출처(키, 마우스, MIDI, 다시 재생)를 엔진을 지나 끝까지 실어 보내 한 줄에 JSON 하나로 남깁니다. 연습 기록은 이 로그의 타격에서 박 격자(템포와 첫 박)를 찾아 박자를 잽니다.
- **악보**: 곡의 소리를 분석해 채보하지 않고, 사용자가 친 것을 박자에 맞춰 옮깁니다. 타격만으로 템포와 첫 박, 마디의 박 수를 찾고 템포가 바뀌는 자리도 따라갑니다(`TempoFit`). 박마다 16분음표 칸이나 셋잇단 칸에 놓고, 그보다 촘촘하게 이어 친 필인은 32분음표나 여섯잇단 칸으로 놓습니다(`ScoreQuantize`). 빠른 곡에서는 거의 8분음표만 치는데 한 칸(195 BPM에서 77ms)에 견주어 손의 흔들림(20ms 남짓)이 커서, 가장 가까운 칸에 놓으면 열에 하나가 옆 칸으로 갑니다. 그래서 16분음표 자리에 치는 비율과 흔들림을 연주에서 어림해, 드물게 치는 자리는 더 가까이 쳐야 그 자리로 봅니다. 오선 악보는 글꼴이나 이미지 없이 코드로 그립니다(`ScoreLayout`이 음표 길이·쉼표·꼬리를 정하고 `ScoreView`가 그림). 받아 적는 동안에는 적혀 있던 음표를 드럼이 쳐 주고, 친 것을 1초쯤마다 칸에 놓아 악보에 얹습니다. 구간을 돌며 친 것은 바퀴마다 따로 놓아, 다른 바퀴에 친 같은 음표가 플램으로 읽히지 않게 합니다. 음표가 실제로 내는 타격(꾸밈음, 그려진 길이를 나눠 치는 더블과 롤, 악센트와 크레센도의 세기)은 한 곳(`ScorePerform`)에서 정해 자동연주, 악보 영상, MIDI가 같은 소리를 냅니다.
- **드럼 뺀 반주**: 반주 화면의 [드럼 빼기]를 켜면 원곡 대신 드럼을 뺀 반주로 틉니다. 처음 트는 곡은 Demucs로 드럼을 분리해 나머지를 OGG로 저장해 두고(`BackingLibrary`, 4분짜리 곡이 GPU에서 약 6초), 다 되면 치던 자리에서 바꿔 틉니다. 분리 도구는 `pwsh tools/setup-demucs.ps1`로 설치합니다(Python 3.12).
- **영상 만들기**: 화면을 캡처하지 않습니다. 로그의 타격을 엔진 하나를 따로 돌려 샘플 자리에 다시 내고, 반주를 로그에 적힌 자리에 깔고, 드럼 그림을 프레임마다 달라진 곳만 다시 그려 Windows의 인코더(Media Foundation, H.264 + AAC)로 씁니다. 연주하는 쪽에는 부담이 없고, 독점 모드에서도 소리가 담깁니다. 3분짜리 곡이 1분쯤 걸립니다. 악보 영상은 악보의 음표를 타격으로 적은 임시 로그를 같은 길로 넘기고, 그림 위쪽에 악보 줄과 재생선을 얹습니다.
- **3D 영상**: 모델이나 이미지 파일 없이 공연 무대를 코드로 만듭니다. 드럼 세트는 돌려 깎은 면과 막대로 짓고(`DrumScene`), 사람과 기타는 둥근 덩어리를 찰흙처럼 이어 붙인 거리장을 삼각형으로 바꿔 뼈대에 맞춰 휩니다(`BodySculpt`, `StagePeople`). 친 기록에서 두 손과 두 발의 움직임을 셈하고(`DrummerMotion`: 소리가 나는 순간에 스틱의 팁과 비터가 정확히 닿습니다), 찾은 박과 타격에서 조명·빛줄기·관객(`StageShow`)과 불기둥·꽃가루·카메라의 흔들림(`StageEffects`)을 정합니다. 그리기는 창 없는 OpenGL입니다(`SceneRenderer`). 카메라가 자리를 옮기지 않으므로 드럼과 무대는 조명마다 한 장씩 수백 번 겹쳐 곱게 그려 두고, 조명의 색과 밝기는 그 그림에 곱하기만 합니다. 프레임마다 움직이는 것과 그 그림자만 6번 겹쳐 그리고, 빠른 스틱은 24번으로 더 잘게 나눠 얹습니다. 불기둥의 빛도 한 겹 미리 그려 두고 솟을 때만 더합니다. 반들반들한 마루에는 불기둥과 빛줄기를 뒤집어 비춥니다. 킥과 크래시에 흔들리는 화면은 조금 넓게 그린 그림을 마지막에 옮기고 돌려서 냅니다. 1080p 한 프레임에 9ms쯤이라 3분짜리 곡이 2분쯤 걸립니다(RTX 5060).
- **켜는 시간**: 창이 뜨고 소리가 날 때까지 1.5초이던 것을 0.3초로 줄였습니다. JUCE는 WASAPI 장치를 열 때 채널 수를 64개까지 하나씩 물어보는데, 독점 모드에서는 질문마다 드라이버까지 내려가 그것만 1초가 걸립니다(상한을 두는 수정을 `scripts/juce-patches`에 두고 빌드할 때 붙임). 디코더가 8KB씩 읽던 샘플 파일은 통째로 읽어 메모리에서 디코드합니다. 디스크 캐시가 비어 있을 때 192개 84MB를 읽는 데 1.2초이던 것이 0.1초가 됩니다. 킷은 창을 만들고 장치를 여는 동안 다른 스레드에서 읽습니다. 부팅하고 처음 켤 때는 10초가 걸렸는데, Windows MIDI 서비스가 꺼져 있으면 MIDI 장치를 처음 묻는 호출이 서비스가 뜰 때까지 기다리기 때문입니다. 서비스를 다른 스레드에서 깨우고 장치 목록은 뜬 뒤에 읽게 했고(같은 폴더의 수정), 그동안 잠기는 옛 소리 API를 거치는 DirectSound는 빌드에서 뺐습니다. 구간별 시간은 켤 때마다 `logs/startup.jsonl`에 남깁니다.
- **킷과 키 배열**: 밖에서 고친 JSON을 바로 다시 읽고, 바뀔 때마다 백업하고 오래된 백업은 성기게 솎습니다.
- **샘플 만들기**: Python과 ffmpeg로 공개 라이브러리 열한 개의 마이크별 녹음을 섞고, 세기 레이어와 라운드 로빈을 골라 담고, 음량을 맞춥니다. 파일 이름에 세기가 드러나지 않는 라이브러리는 SFZ 프로그램(`#define`, `#include`, 키 스위치, CC 기본값과 곡선)을 직접 읽어 원래대로 섞습니다. 소리 253개 가운데 패드마다 하나를 고릅니다.

## 빌드

필요한 것: Windows 10/11 (64비트), Visual Studio Build Tools (C++), CMake 3.22 이상, Ninja, PowerShell 7, git.

```powershell
pwsh scripts/fetch-juce.ps1     # JUCE 9.0.6 받고 scripts/juce-patches의 수정 붙이기 (처음 한 번)
pwsh scripts/build.ps1 -Run     # 빌드하고 실행
pwsh scripts/test.ps1           # 코어 자동 테스트 (JUCE와 앱은 빌드하지 않음)
pwsh scripts/build.ps1 -Low     # 낮은 우선순위로 빌드 (드럼을 치는 중에)
pwsh scripts/make-installer.ps1  # 설치 마법사 만들기 (Inno Setup 6 필요, build/installer에 생김)
pwsh scripts/publish-release.ps1 # 만든 것을 GitHub 릴리스로 올리기 (gh 필요. 바뀐 점은 installer/notes.txt)
```

실행 파일은 `build/release/HogyunsVirtualDrum_artefacts/Release/HogyunsVirtualDrum.exe`입니다. 저장소의 `kits/`와 `keymaps/`를 읽으므로 그 자리에서 실행합니다.

- `--selftest <보고서.txt>`: 창 없이 주요 기능 검사(약 1분, 소리 없음). 오디오 장치를 못 열면 장치가 있어야 하는 검사를 건너뛰고 종료 코드 3으로 끝납니다. 환경 변수 `HVD_AUDIO_DEVICE`에 장치 이름의 일부를 주면 검사와 도구가 그 출력 장치를 엽니다(기본 장치를 다른 프로그램이 독점하고 있을 때).
- `--screenshot <파일.png> --page play|kit|keys|mixer|track|score|practice [--track <음악>] [--score <demo|악보 파일>] [--size <가로x세로>] [--state tiles,edit,hover,loop,notice,drumless,video3d]`: 화면을 PNG로 저장.
- `--makescore <보고서.txt> [--log <연주 로그>] [--take <번호>] [--out <악보 파일>] [--all]`: 연주 로그의 연주를 악보로 만들어 보고 템포, 음표 수, 칸 안에서 친 자리의 분포를 적습니다.
- `--scorevideo <보고서.txt> --out <파일.mp4> [--score <demo|악보 파일>] [--track <음악>] [--bars <첫 마디-끝 마디>] [--portrait] [--3d]`: 악보를 드럼이 치는 영상으로 만듭니다.
- `--scoresheet <보고서.txt> --out <파일.pdf 또는 파일.png> [--score <demo|악보 파일>] [--per-row <한 줄 마디 수>] [--plain]`: 악보를 종이 악보(A4)로 내보냅니다. PDF 파일 하나, 또는 쪽마다 PNG 한 장.
- `--loudness <보고서.txt> [--kit <킷>] [--match <킷> | --targets] [--pads <id,id>] [--apply] [--layers]`: 패드마다 실제로 치는 세기로 쳐서 크기를 재고 음량을 맞춥니다.
- `--video <보고서.txt> --out <파일.mp4> [--log <연주 로그>] [--take <번호> [--song-from <초> --song-to <초>] | --from <초> --to <초>] [--size <가로x세로>] [--fps <30|60>] [--3d]`: 연주 로그의 한 구간을 영상으로 만듭니다. 세로가 더 긴 크기를 주면 세로 영상의 배치로 그립니다. `--3d`는 드러머 시점의 3D 그림.

## 폴더

| 폴더 | 내용 |
|---|---|
| `src/core/` | 엔진, 키 배열 해석, 반주 재생기, 박자 통계. JUCE 없는 순수 C++ |
| `src/app/` | 화면, 오디오 장치, 키보드 입력 (JUCE) |
| `installer/` | 설치 마법사 (Inno Setup). 관리자 권한 없이 사용자 폴더에 설치하고, 소리는 킷들이 쓰는 것만 담음 |
| `tests/` | 코어 자동 테스트 (`scripts/test.ps1`, `--coretests`) |
| `kits/` | 드럼 킷. `kits/default/`가 기본 킷 |
| `keymaps/` | 키 배열 |
| `scripts/`, `tools/` | 빌드, 샘플 만드는 도구, 드럼 분리 도구 |
| `assets/` | 프로그램 아이콘(불타는 헤드). `python -I tools/icon_art.py`가 SVG(큰 그림, 32px, 크기 격자에 맞춘 24·20·16px, 윗줄 마크)를 그리고, `python -I tools/make_icon.py`가 그것으로 `.ico`를 만듦 (Edge나 Chrome, ffmpeg 필요) |

프로그램이 만드는 `scores/`, `backings/`, `logs/`, `backups/`, `recordings/`는 저장소에 넣지 않습니다. 설정은 `%APPDATA%\HogyunsVirtualDrum\`에 있습니다.

## 샘플

`kits/default/`의 소리는 아래 라이브러리에서 만들었습니다(마이크 섞기, 48kHz 변환, 음량 맞춤). 소리별 출처는 [`kits/default/CREDITS.txt`](kits/default/CREDITS.txt)에 있습니다.

| 라이브러리 | 만든 곳 | 라이선스 |
|---|---|---|
| [Big Rusty Drums](https://github.com/sfzinstruments/karoryfer.big-rusty-drums) | Karoryfer Samples | CC0 1.0 |
| [Frankensnare](https://github.com/sfzinstruments/karoryfer.frankensnare) | Karoryfer Samples | CC0 1.0 |
| [Swirly Drums](https://github.com/sfzinstruments/karoryfer.swirly-drums) | Karoryfer Samples | CC0 1.0 |
| [Gogodze Phu Vol II](https://github.com/sfzinstruments/karoryfer.gogodze-phu-vol-ii) | Karoryfer Samples | CC0 1.0 |
| [Virtuosity Drums](https://github.com/sfzinstruments/virtuosity_drums) | Versilian Studios, Karoryfer Samples | CC0 1.0 |
| [Naked Drums](https://github.com/sfzinstruments/WilkinsonAudio.NakedDrums) | Wilkinson Audio | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [DRSKit](https://github.com/sfzinstruments/DrumGizmo.DRSKit) | DrumGizmo (Lars Muldjord, Bent Bisballe Nyeng) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [MuldjordKit](https://github.com/sfzinstruments/DrumGizmo.MuldjordKit) | DrumGizmo (Lars Muldjord, Bent Bisballe Nyeng) | [CC BY 4.0](https://creativecommons.org/licenses/by/4.0/) |
| [Sam's Sonor](https://github.com/sfzinstruments/SamsSonor) | Sam Greene | [CC BY-SA 4.0](https://creativecommons.org/licenses/by-sa/4.0/) |
| [AVL Drumkits](https://www.bandshed.net/avldrumkits/) | Glen MacArthur | [CC BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/) |
| [Salamander Drumkit](https://archive.org/details/SalamanderDrumkit) | Alexander Holm | [CC BY-SA 3.0](https://creativecommons.org/licenses/by-sa/3.0/) |

CC BY-SA 라이브러리에서 만든 소리는 원본과 같은 라이선스로 공개합니다.

다시 만들려면 `pwsh scripts/fetch-samples.ps1`로 라이브러리를 받고 `python -I tools/build_sounds.py`를 돌립니다(ffmpeg 필요). 패드마다 처음 고른 원래 소리(Big Rusty)는 `python -I tools/build_default_kit.py --repo <작업 폴더> --out kits/default`가 필요한 파일만 받아 만듭니다(git, ffmpeg 필요).

## 라이선스

프로그램은 [GNU AGPLv3](LICENSE)로 공개합니다.

- [JUCE](https://juce.com)를 씁니다. JUCE는 AGPLv3/상용 이중 라이선스이고, 저장소에는 없습니다(`scripts/fetch-juce.ps1`로 받습니다).
- 샘플은 위 표의 라이선스를 따릅니다(출처: [`kits/default/CREDITS.txt`](kits/default/CREDITS.txt)).
- 음악 파일과 거기서 만든 반주는 들어 있지 않습니다.
