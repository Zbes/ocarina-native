<!-- DRAFT for the 1.90.13 GitHub release. Do not publish as-is.
     Coordinator: fill the measured-results line from on-device A/B runs
     (or keep the unmeasured wording), then delete this comment and this
     file once the release is posted. -->

# Ocarina Android 1.9.13

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.13**, 런처 표시는 **1.9.13**입니다.

## 업데이트 방법

- **기존 0.1~1.9.12에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요. 설치 권한을 요청하면 이 앱에 한해 허용하고 돌아오세요.
- 설치 전 APK의 크기, SHA-256, 앱 ID, 버전과 서명을 확인합니다. 자동 다운로드나 설치는 하지 않습니다.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 캐시 삭제나 게임 재준비는 필요하지 않습니다.

## 달라진 점

- **성능 프리셋** — 런처 설정 맨 위에서 **부드러움**(40 FPS 제한, 프레임 생성 끄기, Snapdragon GSR, 720p 상한), **FG 60**(30 FPS 제한, 프레임 생성 2배+원본 30 FPS 우선, Snapdragon GSR, 630p 상한), **화질**(40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU, 720p 상한) 중 하나를 한 번에 적용합니다. 공통으로 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본이 함께 설정됩니다. 무거운 장면 로그에서 FG60은 표시 간격 상대 지터 CV 0.34에 원본 26.6 FPS, 40 FPS 제한+프레임 생성 끄기는 CV 0.15에 원본 33.3 FPS였습니다.
- **확인·백업·복원** — 적용 전에 바뀌는 설정과 바꿀 수 없는 설정(`env.txt` 지정, NPU 런타임 없음 등)을 먼저 보여 주고, 기존 설정을 백업해 **이전 설정으로 복원**할 수 있습니다. 프리셋은 휴대 모드용이라 독 모드에서는 비활성화되고 독 해상도는 바뀌지 않습니다.
- **엔진 수정 가능성 문서** — 게스트 패치 구조와 LOD·식생·파티클 감소가 정책상 금지되는 이유를 정리했습니다.

프리셋 조합의 실기 효과는 아직 측정하지 않았습니다. 1.9.1까지 Lenovo Legion Y700 4세대(Snapdragon 8 Elite, 16GB)에서 플레이했고, 1.9.2~1.9.13의 실제 게임 성능과 다른 기기의 호환성은 아직 확인하지 못했습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 30 FPS 아래로 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정 (Y700 4세대)

120Hz, 퀄컴 시스템 드라이버, 휴대 모드에서 런처의 **성능 프리셋** 중 하나를 적용하세요. 부드러움이 40 FPS 제한+프레임 생성 끄기+GSR+720p 상한, FG 60이 30 FPS 제한+프레임 생성 2배+원본 30 FPS 우선+GSR+630p 상한, 화질이 40 FPS 제한+프레임 생성 끄기+게임 기본 업스케일러+NPU+720p 상한이며, 공통으로 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본이 적용됩니다. GSR 선명도 2.0·직접 출력 켜기와 GPU 클럭 유지 끄기는 프리셋이 건드리지 않으니 그대로 두세요. 이 조합들의 실기 효과는 아직 측정하지 않았습니다.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.13 (English)

The launcher shows **1.9.13**. The Android version and GitHub tag are **1.90.13** for compatibility with the in-app updater.

## Updating

- Install over versions 0.1 through 1.9.12 without uninstalling; save and quit the game first. Uninstalling can delete your save data.
- Starting with 0.2, use **Update** in the launcher, then confirm with Android. If Android asks for install permission, allow it for this app and come back.
- The app checks the APK hash, size, identity, version and signer before installing. Nothing downloads or installs automatically.
- Existing graphics settings and game preparation are kept; no cache clear or re-preparation is needed.

## What changed

- **Performance presets**: one tap at the top of the launcher settings applies **Smooth** (40 fps cap, frame generation off, Snapdragon GSR, 720-row ceiling), **FG 60** (30 fps cap, 2x generation with Prioritize 30, GSR, 630-row ceiling) or **Quality** (40 fps cap, generation off, the game's own upscaler on the NPU, 720-row ceiling), each with variable resolution on, low shadows, fast CPU cores on and Original anti-aliasing. In the heavy-scene logs FG60 showed a relative shown-gap jitter of CV 0.34 at a 26.6 fps source, against CV 0.15 at 33.3 fps for the 40 cap without generation.
- **Confirm, back up, restore**: applying lists every change and every key it cannot change (fixed in `env.txt`, or no NPU runtime downloaded) before it writes anything, and backs up the settings it overwrites for **Restore previous settings**. The presets are handheld only, disabled in docked mode, and never write docked mode's own resolution.
- **Engine-modification policy doc**: the guest patch structure, and why LOD, vegetation or particle reductions are out of policy.

The presets as combinations have not been measured on a device yet. Builds through 1.9.1 were play-tested on a Lenovo Legion Y700 Gen 4 (Snapdragon 8 Elite, 16 GB); versions 1.9.2 through 1.9.13 still need on-device gameplay testing, and other devices remain unverified. Heavy scenes may drop below 30 FPS or briefly stall.

## Recommended settings (Y700 Gen 4)

120 Hz, system Qualcomm driver, handheld, then apply one of the launcher's **performance presets**: Smooth (40 fps cap, generation off, GSR, 720-row ceiling), FG 60 (30 fps cap, 2x generation with Prioritize 30, GSR, 630-row ceiling) or Quality (40 fps cap, generation off, the game's own upscaler on the NPU, 720-row ceiling), each with variable resolution on, low shadows, fast CPU cores on and Original anti-aliasing. GSR sharpness 2.0 with direct output on and the GPU clock floor off are not touched by the presets. These combinations have not been measured on a device yet.

The original game is not included; you need your own copy of the game files.
