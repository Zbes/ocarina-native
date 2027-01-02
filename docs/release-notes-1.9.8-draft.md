<!-- DRAFT for the 1.90.8 GitHub release. Do not publish as-is.
     Coordinator: fill the measured-results line from on-device A/B runs
     (or keep the unmeasured wording), then delete this comment and this
     file once the release is posted. -->

# Ocarina Android 1.9.8

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.8**, 런처 표시는 **1.9.8**입니다.

## 업데이트 방법

- **기존 0.1~1.9.7에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요. 설치 권한을 요청하면 이 앱에 한해 허용하고 돌아오세요.
- 설치 전 APK의 크기, SHA-256, 앱 ID, 버전과 서명을 확인합니다. 자동 다운로드나 설치는 하지 않습니다.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 캐시 삭제나 게임 재준비는 필요하지 않습니다.

## 달라진 점

- **유휴 윈도우 상승 억제** — 로딩·유휴 구간의 판정이 가변 해상도를 끌어올리지 않습니다. 그런 윈도우가 여섯 번 이어져야 한 단계 오르므로, 로딩 중에 해상도가 올랐다가 무거운 장면 재진입에서 다시 내려오던 구간이 줄어듭니다.
- **비례 하강** — 심각하게 밀리는 윈도우에서는 초과 비율에 맞는 단계까지 한 번에 내립니다(목표의 1.5배면 630p에서 480p로 바로).
- **프레임 생성 홀드 복귀 완화** — 원본 프레임이 회복되면 두 윈도우 뒤 프레임 생성을 재개하고, 오래 걸리는 홀드는 상한에서 끝납니다. 사유와 카운터가 로그에 남습니다.
- **HUD 한 줄 요약** — 프레임 생성 시 제출·출력·균일 세 줄 대신 `30→60 · 균일 92%`처럼 한 줄로 표시합니다. 생성이 멈춘 구간은 `30→30`으로 보입니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 1.9.1까지 Lenovo Legion Y700 4세대(Snapdragon 8 Elite, 16GB)에서 플레이했고, 1.9.2~1.9.8의 실제 게임 성능과 다른 기기의 호환성은 아직 확인하지 못했습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 30 FPS 아래로 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정 (Y700 4세대, 프레임 생성 켜기)

120Hz, 퀄컴 시스템 드라이버, 휴대 모드, 630p, 가변 해상도 켜기, 그림자 낮음, Snapdragon GSR(선명도 2.0, GSR 직접 출력 켜기), 안티앨리어싱 기본, 30 FPS 제한, 2배 프레임 생성 켜기, 원본 30 FPS 우선 켜기, 고성능 CPU 코어 활용 켜기, GPU 클럭 유지 끄기입니다. 40 FPS 제한은 120Hz에서 프레임 간격을 균등하게 나눌 수 없어 프레임 생성과 함께 쓰지 않는 편이 부드럽습니다. NPU 업스케일러는 속도만 보면 Snapdragon GSR보다 대체로 느립니다. 이 조합 전체의 실기 효과는 아직 측정하지 않았습니다.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.8 (English)

The launcher shows **1.9.8**. The Android version and GitHub tag are **1.90.8** for compatibility with the in-app updater.

## Updating

- Install over versions 0.1 through 1.9.7 without uninstalling; save and quit the game first. Uninstalling can delete your save data.
- Starting with 0.2, use **Update** in the launcher, then confirm with Android. If Android asks for install permission, allow it for this app and come back.
- The app checks the APK hash, size, identity, version and signer before installing. Nothing downloads or installs automatically.
- Existing graphics settings and game preparation are kept; no cache clear or re-preparation is needed.

## What changed

- **Idle-climb guard**: load and idle windows no longer lift the variable resolution; six in a row step up one level, so a loading screen does not raise the size just before a heavy scene re-enters.
- **Proportional step down**: a severe window steps to the level its excess asks for in one window (at 1.5 of the hold, 630p straight to 480p).
- **Frame-generation hold recovery**: generation resumes after two windows once the source recovers, no hold runs past its cap, and reasons and counters are logged.
- **HUD summary**: generation shows as one line, "30→60 · EVEN 92%", instead of SENT, OUT and EVEN rows; a held generation reads "30→30".

The on-device effect of these changes has not been measured yet. Builds through 1.9.1 were play-tested on a Lenovo Legion Y700 Gen 4 (Snapdragon 8 Elite, 16 GB); versions 1.9.2 through 1.9.8 still need on-device gameplay testing, and other devices remain unverified. Heavy scenes may drop below 30 FPS or briefly stall.

## Recommended settings (Y700 Gen 4, frame generation on)

120 Hz, system Qualcomm driver, handheld, 630p, variable resolution on, low shadows, Snapdragon GSR (sharpness 2.0, GSR direct on), Original anti-aliasing, a 30 FPS cap, 2x frame generation on, Prioritize 30 game FPS on, fast CPU cores on, GPU clock floor off. A 40 FPS cap cannot split evenly at 120 Hz with generation; the NPU upscaler measured slower than GSR for speed. The preset as a whole has not been measured on a device yet.

The original game is not included; you need your own copy of the game files.
