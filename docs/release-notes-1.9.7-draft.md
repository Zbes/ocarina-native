<!-- DRAFT for the 1.90.7 GitHub release. Do not publish as-is.
     Coordinator: fill the measured-results line from on-device A/B runs
     (or keep the unmeasured wording), then delete this comment and this
     file once the release is posted. -->

# Ocarina Android 1.9.7

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.7**, 런처 표시는 **1.9.7**입니다.

## 업데이트 방법

- **기존 0.1~1.9.6에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요. 설치 권한을 요청하면 이 앱에 한해 허용하고 돌아오세요.
- 설치 전 APK의 크기, SHA-256, 앱 ID, 버전과 서명을 확인합니다. 자동 다운로드나 설치는 하지 않습니다.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 캐시 삭제나 게임 재준비는 필요하지 않습니다.

## 달라진 점

- **가변 해상도 토글** — 해상도 선택에 있던 가변(Dynamic)을 없애고 런처와 사이드 메뉴에 별도 토글(기본 켜짐, 휴대 모드에서만)을 뒀습니다. 고른 해상도가 상한이 되어 부하가 계속 높으면 최소 480p까지 낮추고 여유가 생기면 다시 올립니다. 기존에 가변을 골랐던 설정은 810p 상한+켜짐으로 자동 전환되고, 독 모드에서는 토글이 숨겨지며 무시됩니다.
- **판정 수정** — GPU 시간만 보던 판정에 실제 표시 시간을 함께 봅니다. GPU가 목표의 90~100% 구간이라 프레임이 밀려도 안 내려가던 경우 한 단계 내리고, CPU가 원인인 밀림에서는 내리지 않습니다.
- **메시 바운드 가드 완화** — 해상도를 내려도 거의 풀리지 않는 장면에서 원래 해상도로 되돌리고 오래 하강을 막던 가드를 고쳤습니다. 심각하게 밀리는 구간에서는 더 내리고, 하강 금지는 5~20초로 줄며, 가드에 막힌 판정은 로그에 남습니다.
- **반응 속도** — 히치 한 번에 판정 윈도우 전체를 버리지 않고 그 샘플만 제외하며, 시간 기준으로 일찍 판정합니다(15fps에서 약 2.8초 → 약 1.3초).

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 1.9.1까지 Lenovo Legion Y700 4세대(Snapdragon 8 Elite, 16GB)에서 플레이했고, 1.9.2~1.9.7의 실제 게임 성능과 다른 기기의 호환성은 아직 확인하지 못했습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 30 FPS 아래로 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정 (Y700 4세대, 프레임 생성 켜기)

120Hz, 퀄컴 시스템 드라이버, 휴대 모드, 630p, 가변 해상도 켜기, 그림자 낮음, Snapdragon GSR(선명도 2.0, GSR 직접 출력 켜기), 안티앨리어싱 기본, 30 FPS 제한, 2배 프레임 생성 켜기, 원본 30 FPS 우선 켜기, 고성능 CPU 코어 활용 켜기, GPU 클럭 유지 끄기입니다. 40 FPS 제한은 120Hz에서 프레임 간격을 균등하게 나눌 수 없어 프레임 생성과 함께 쓰지 않는 편이 부드럽습니다. NPU 업스케일러는 속도만 보면 Snapdragon GSR보다 대체로 느립니다. 이 조합 전체의 실기 효과는 아직 측정하지 않았습니다.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.7 (English)

The launcher shows **1.9.7**. The Android version and GitHub tag are **1.90.7** for compatibility with the in-app updater.

## Updating

- Install over versions 0.1 through 1.9.6 without uninstalling; save and quit the game first. Uninstalling can delete your save data.
- Starting with 0.2, use **Update** in the launcher, then confirm with Android. If Android asks for install permission, allow it for this app and come back.
- The app checks the APK hash, size, identity, version and signer before installing. Nothing downloads or installs automatically.
- Existing graphics settings and game preparation are kept; no cache clear or re-preparation is needed.

## What changed

- **Variable resolution toggle**: Dynamic left the resolution choices; the launcher and side menu have their own toggle (on by default, handheld only). The chosen size is a ceiling the scene steps below, to a 480p floor, under sustained load and back up to when it fits. A saved Dynamic choice migrates to an 810p ceiling with the toggle on; docked mode hides and ignores it.
- **Judgement fix**: the rule judges the shown time beside the GPU's, so frames slipping a refresh in the GPU's 90-100 % dead band step down, while a CPU-bound slip does not.
- **Mesh-bound guard relaxed**: a step that frees almost nothing no longer returns to a worse size while severe; the down-ban is 5 s doubling to 20 s (was 20 to 160), and guard-blocked windows are logged.
- **Reaction speed**: a hitch loses only its sample, and windows judge early by time (about 1.3 s at 15 fps, was 2.8 s).

The on-device effect of these changes has not been measured yet. Builds through 1.9.1 were play-tested on a Lenovo Legion Y700 Gen 4 (Snapdragon 8 Elite, 16 GB); versions 1.9.2 through 1.9.7 still need on-device gameplay testing, and other devices remain unverified. Heavy scenes may drop below 30 FPS or briefly stall.

## Recommended settings (Y700 Gen 4, frame generation on)

120 Hz, system Qualcomm driver, handheld, 630p, variable resolution on, low shadows, Snapdragon GSR (sharpness 2.0, GSR direct on), Original anti-aliasing, a 30 FPS cap, 2x frame generation on, Prioritize 30 game FPS on, fast CPU cores on, GPU clock floor off. A 40 FPS cap cannot split evenly at 120 Hz with generation; the NPU upscaler measured slower than GSR for speed. The preset as a whole has not been measured on a device yet.

The original game is not included; you need your own copy of the game files.
