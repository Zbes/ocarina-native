# Ocarina Native Z · 0.1

**[Android APK 다운로드](https://github.com/Zbes/ocarina-native/releases/download/0.1/ocarina-native-z-0.1.apk)** · [릴리즈 노트](https://github.com/Zbes/ocarina-native/releases/tag/0.1) · [English](#english) · [원본 프로젝트](https://github.com/steinpdh/ocarina-native)

**기존 앱은 삭제하지 마세요.** 이 버전은 별도 앱 `dev.ocarinanative.zbes`로 설치됩니다. 기존 앱의 저장 데이터와 설정을 자동으로 읽지 않습니다. 원본에서 게임을 종료하고 **Export save**로 ZIP을 보관하세요. 새 앱에서 게임을 준비한 뒤 **저장 데이터 가져오기**로 복원하고 진행 상황을 확인하세요.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일과 원본 프로젝트의 실행 조건이 필요합니다. 이 포크는 [Zbes의 언어 선택 수정본](https://github.com/Zbes/ocarina-native/commit/eb47b09fba27f715c1fdad0a25371ee70d91de08)을 바탕으로 합니다.

## 플레이 방법

1. 처음 실행하면 **게임 파일 선택**으로 보유한 파일을 열고 준비가 끝날 때까지 기다리세요. 원본 파일은 이후에도 같은 위치에 있어야 합니다.
2. 상단의 언어 버튼에서 **한국어** 또는 **English**를 선택하세요. 런처 언어와 게임 언어는 각각 저장됩니다.
3. **바로 실행**을 켜면 다음에 앱 아이콘을 누를 때 준비된 게임으로 바로 들어갑니다. 첫 실행 확인이나 게임 파일 준비가 필요하면 해당 절차를 먼저 표시합니다. 자동 실행 직후 앱이 종료된 경우 설정 화면으로 돌아갈 수 있도록 90초 안에 다시 실행하면 한 번 자동 시작을 건너뜁니다.
4. 게임에서 뒤로 버튼을 누른 뒤 **런처로 돌아가기**를 선택하세요. 게임 프로세스가 살아 있으면 **게임 재개**로 돌아갈 수 있습니다. 장시간 절전이나 메모리 부족으로 프로세스가 종료될 수 있으므로 먼저 저장하세요.

## 30 FPS와 프레임 생성

**프레임 생성 2배 (실험)**는 기본으로 꺼져 있습니다. 게임을 30 FPS로 제한하고 60Hz 이상 화면에서 켜고 게임을 다시 시작하세요. 화면 두 장의 움직임을 추정해 중간 프레임을 만드는 Vulkan 구현입니다. 별도 DLL은 필요 없습니다. 게임 로직과 입력 주기는 원래 속도를 유지합니다. 실제 화면에 매초 60장이 표시된다는 보장은 없습니다. 빠른 회전이나 글자 주변에 잔상이 생기거나 입력 지연·전력 소모가 늘 수 있습니다.

| 설정 | 처리 방식 |
| --- | --- |
| 게임 기본 | 게임 자체 NDSR 네트워크. 지원 기기에서 일부 연산을 NPU로 처리할 수 있습니다. |
| 바이큐빅 | 단순한 크기 변환 |
| Snapdragon GSR | GSR 1 공간 확대 |
| AMD FSR 1 | EASU와 RCAS 공간 처리 |

이 버전은 FSR 4.1을 제공하지 않습니다. 프레임 생성은 업스케일러와 별도로 동작합니다. 시작할 때는 기본 화질과 30 FPS로 두고 프레임 생성만 바꿔 같은 장소에서 비교하세요. 원본 프레임이 불안정하면 GSR 1 또는 낮은 3D 해상도도 시험해 보세요.

## 로그와 확인 범위

런처 상단 또는 게임의 사이드 메뉴에서 **로그 내보내기**를 누르고 저장 위치를 선택하세요. 현재와 직전 게임 로그의 일부를 필터링해 저장합니다. 전체 시스템 로그나 세이브 파일은 첨부하지 않습니다. 공유 전에 내용을 확인하세요.

- `source_fps`는 원본 프레임 속도이고 `present_fps`는 성공한 화면 제출 속도입니다. 패널에서 실제로 표시한 횟수와 다를 수 있습니다.
- `[fg]`의 `generated`는 보간한 프레임 수입니다. `fallback=original`은 원본 화면으로 돌아간 상태입니다.
- 화면 전체를 덮는 경우 불필요한 지우기 작업을 생략합니다. 게임이 백그라운드로 가면 센서와 HUD 조회를 멈추고, 돌아올 때 FPS 집계를 새로 시작합니다.

안드로이드 가상 기기와 소프트웨어 Vulkan으로 검사한 버전입니다. Y700 4세대에서 실제 게임의 장시간 안정성, NPU 동작, 체감 지연 및 배터리 소모는 아직 확인하지 못했습니다.

## English

[Download Ocarina Native Z 0.1](https://github.com/Zbes/ocarina-native/releases/download/0.1/ocarina-native-z-0.1.apk). This fork installs alongside upstream. Export the original save to ZIP, prepare your own game in the new app, then import the ZIP. Keep the old app until you have checked your progress.

Choose a launcher language independently of the game language. **Quick play** opens the prepared game from the app icon. Use Back → **Back to launcher** for settings. **Export logs** saves filtered diagnostics from the current and previous sessions. The optional 2× Vulkan interpolator targets a 30 FPS source on a 60 Hz or faster display. Restart the game to apply it. It uses its own motion estimation. Real device power, frame pacing, image quality and compatibility require testing.

The Android host and launcher are built from this fork. The packaging libraries, notices and self-test come from the matching [upstream 0.1.1 release](https://github.com/steinpdh/ocarina-native/releases/tag/v0.1.1). The app icon is supplied separately at packaging time. [Upstream documentation and credits](docs/UPSTREAM.md) · [Source license](LICENSE) · [0.1 build notes](docs/BUILD-Z.md) · [Upstream Android guide](docs/android.md).
