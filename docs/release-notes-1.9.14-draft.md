<!-- DRAFT for the 1.90.14 GitHub release. Do not publish as-is.
     Coordinator: fill the measured-results line from on-device A/B runs
     (or keep the unmeasured wording), then delete this comment and this
     file once the release is posted. -->

# Ocarina Android 1.9.14

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.14**, 런처 표시는 **1.9.14**입니다.

## 업데이트 방법

- **기존 0.1~1.9.13에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요. 설치 권한을 요청하면 이 앱에 한해 허용하고 돌아오세요.
- 설치 전 APK의 크기, SHA-256, 앱 ID, 버전과 서명을 확인합니다. 자동 다운로드나 설치는 하지 않습니다.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 캐시 삭제나 게임 재준비는 필요하지 않습니다.

## 달라진 점

- **40 FPS 제한에서 워커 코어 확장** — 게스트 워커 스레드에 빠른 코어를 추가로 허용하는 적응형 시험이 30 FPS 제한 전용이라, 40 제한에서 프레임의 3분의 1이 한 주사율 밀리는데도 발동하지 않았습니다. 이제 40 제한에서도 같은 시험(쌍 비교·쿨다운·열 게이트 유지)이 돌고, 느린 프레임 판정도 제한 기준(40 제한에서는 28.1ms)으로 셉니다. `env.txt`에 `DM_WORKER_EXTRA_40=0`을 넣으면 이전처럼 30 제한에서만 돕니다.
- **NPU 분할 밸런스** — GPU 2.0ms 대 NPU 1.5ms로 GPU가 병목인데도 분할이 상한에 막혀 고정돼 있었습니다. 상한을 한 행 넓히고 이동 투표 임계를 낮췄습니다. 투표 가드는 그대로입니다.
- **엔진 수정 정책 정정** — LOD·식생·파티클 감소는 금지 사항이 아닙니다. 기본값은 게임 원본 그대로이고, 게임플레이·세이브가 변하지 않으며 드로우/액터 거리를 건드리지 않는 범위에서 기본 꺼짐 opt-in으로만 허용됩니다. 이번 버전에서는 구현하지 않고 후보로 문서화했습니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 1.9.1까지 Lenovo Legion Y700 4세대(Snapdragon 8 Elite, 16GB)에서 플레이했고, 1.9.2~1.9.14의 실제 게임 성능과 다른 기기의 호환성은 아직 확인하지 못했습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 30 FPS 아래로 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정 (Y700 4세대)

120Hz, 퀄컴 시스템 드라이버, 휴대 모드에서 런처의 **성능 프리셋** 중 하나를 적용하세요. 부드러움이 40 FPS 제한+프레임 생성 끄기+GSR+720p 상한, FG 60이 30 FPS 제한+프레임 생성 2배+원본 30 FPS 우선+GSR+630p 상한, 화질이 40 FPS 제한+프레임 생성 끄기+게임 기본 업스케일러+NPU+720p 상한이며, 공통으로 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본이 적용됩니다. GSR 선명도 2.0·직접 출력 켜기와 GPU 클럭 유지 끄기는 프리셋이 건드리지 않으니 그대로 두세요. 이 조합들의 실기 효과는 아직 측정하지 않았습니다.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.14 (English)

The launcher shows **1.9.14**. The Android version and GitHub tag are **1.90.14** for compatibility with the in-app updater.

## Updating

- Install over versions 0.1 through 1.9.13 without uninstalling; save and quit the game first. Uninstalling can delete your save data.
- Starting with 0.2, use **Update** in the launcher, then confirm with Android. If Android asks for install permission, allow it for this app and come back.
- The app checks the APK hash, size, identity, version and signer before installing. Nothing downloads or installs automatically.
- Existing graphics settings and game preparation are kept; no cache clear or re-preparation is needed.

## What changed

- **Worker extra-core trial at the 40 fps cap**: the adaptive trial that lets one guest worker use the fast cores was locked to the 30 cap, while a third of frames at the 40 cap slipped one refresh. It now runs at 40 under the same pair comparison, cooldown and thermal gates, and slow frames are counted against the cap's hold (28.1 ms at 40). `DM_WORKER_EXTRA_40=0` in env.txt restores the 30-cap-only behaviour.
- **NPU row balance**: the split sat pinned at its bound with the GPU the bottleneck (2.0 ms against the HTP's 1.5 ms). The bound widens by one row and the vote threshold drops; the vote guard is unchanged.
- **Engine-modification policy correction**: LOD, vegetation and particle reductions are not banned. The game as made is the default, and they may exist only as off-by-default opt-ins that leave gameplay, saves and draw/actor distance untouched. Documented as a candidate, not implemented in this version.

On-device effects have not been measured yet. Builds through 1.9.1 were play-tested on a Lenovo Legion Y700 Gen 4 (Snapdragon 8 Elite, 16 GB); versions 1.9.2 through 1.9.14 still need on-device gameplay testing, and other devices remain unverified. Heavy scenes may drop below 30 FPS or briefly stall.

## Recommended settings (Y700 Gen 4)

120 Hz, system Qualcomm driver, handheld, then apply one of the launcher's **performance presets**: Smooth (40 fps cap, generation off, GSR, 720-row ceiling), FG 60 (30 fps cap, 2x generation with Prioritize 30, GSR, 630-row ceiling) or Quality (40 fps cap, generation off, the game's own upscaler on the NPU, 720-row ceiling), each with variable resolution on, low shadows, fast CPU cores on and Original anti-aliasing. GSR sharpness 2.0 with direct output on and the GPU clock floor off are not touched by the presets. These combinations have not been measured on a device yet.

The original game is not included; you need your own copy of the game files.
