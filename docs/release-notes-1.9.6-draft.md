<!-- DRAFT for the 1.90.6 GitHub release. Do not publish as-is.
     Coordinator: fill the measured-results line from on-device A/B runs
     (or keep the unmeasured wording), then delete this comment and this
     file once the release is posted. -->

# Ocarina Android 1.9.6

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.6**, 런처 표시는 **1.9.6**입니다.

## 업데이트 방법

- **기존 0.1~1.9.5에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요. 설치 권한을 요청하면 이 앱에 한해 허용하고 돌아오세요.
- 설치 전 APK의 크기, SHA-256, 앱 ID, 버전과 서명을 확인합니다. 자동 다운로드나 설치는 하지 않습니다.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 캐시 삭제나 게임 재준비는 필요하지 않습니다.

## 달라진 점

- 독 모드 해상도 기본값 수정: 저장한 선택이 없을 때 휴대 모드 프리셋의 630p가 독 기본값 864p를 덮던 문제를 고쳤습니다.
- 프레임 생성 기본값 가드: 저장한 선택이 없을 때 30 FPS 제한이면서 주사율이 30으로 짝수 번 나눠떨어지는 화면(60·120·240Hz)에서만 프리셋의 프레임 생성이 기본으로 켜집니다. 직접 저장한 선택은 그대로 유지됩니다. 기본값은 해당 설정을 한 번도 저장하지 않은 기존 사용자에게도 적용됩니다.
- 동적 해상도 폴백(선택, 기본 꺼짐): `env.txt`에 `DM_RENDER_FALLBACK=1`을 넣으면 고정 해상도가 상한이 되어 GPU 부하가 계속 높을 때 480p까지 단계적으로 낮추고 여유가 생기면 다시 올립니다.
- 계측 보강: `fps_cap` 로그에 그림자 티어, 원본 30 FPS 우선, 고성능 코어, GPU 클럭 유지, 현재 3D 해상도가 함께 남고, `gpu_mhz`는 읽을 수 있는 다른 클럭 노드에서 읽습니다.
- 표시 진단 수정: 홀수 슬롯 쌍 뒤 짝수 쌍의 원본 위치, 긴 세션에서 `EVEN` 비율이 넘치거나 상한 변경 전 간격과 섞이던 문제, NPU 샘플 거부 구간을 고쳤습니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 1.9.1까지 Lenovo Legion Y700 4세대(Snapdragon 8 Elite, 16GB)에서 플레이했고, 1.9.2~1.9.6의 실제 게임 성능과 다른 기기의 호환성은 아직 확인하지 못했습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 30 FPS 아래로 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정 (Y700 4세대, 프레임 생성 켜기)

120Hz, 퀄컴 시스템 드라이버, 휴대 모드, 630p, 그림자 낮음, Snapdragon GSR(선명도 2.0, GSR 직접 출력 켜기), 안티앨리어싱 기본, 30 FPS 제한, 2배 프레임 생성 켜기, 원본 30 FPS 우선 켜기, 고성능 CPU 코어 활용 켜기, GPU 클럭 유지 끄기입니다. 40 FPS 제한은 120Hz에서 프레임 간격을 균등하게 나눌 수 없어 프레임 생성과 함께 쓰지 않는 편이 부드럽습니다. NPU 업스케일러는 속도만 보면 Snapdragon GSR보다 대체로 느립니다. 이 조합 전체의 실기 효과는 아직 측정하지 않았습니다.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.6 (English)

The launcher shows **1.9.6**. The Android version and GitHub tag are **1.90.6** for compatibility with the in-app updater.

## Updating

- Install over versions 0.1 through 1.9.5 without uninstalling; save and quit the game first. Uninstalling can delete your save data.
- Starting with 0.2, use **Update** in the launcher, then confirm with Android. If Android asks for install permission, allow it for this app and come back.
- The app checks the APK hash, size, identity, version and signer before installing. Nothing downloads or installs automatically.
- Existing graphics settings and game preparation are kept; no cache clear or re-preparation is needed.

## What changed

- Docked resolution default fixed: the handheld preset's 630p no longer overwrites docked mode's own 864p default.
- Frame-generation default guard: with no saved choice, the preset's generation defaults on only at a 30 fps cap on a refresh 30 divides an even number of times (60/120/240 Hz). Saved choices still win; a default also reaches an existing player who never saved that setting.
- Dynamic-resolution fallback (opt-in, off by default): `DM_RENDER_FALLBACK=1` in `env.txt` makes a fixed size a ceiling, stepping down to a 480p floor under sustained GPU load and back up when it fits.
- Better readings: the `fps_cap` log line names the shadow tier, Prioritize 30, fast cores, the GPU clock floor and the render rows in effect, and `gpu_mhz` falls back to other clock nodes where `clock_mhz` is refused.
- Display-diagnostic fixes: an even pair after an odd one, the EVEN share overflowing or mixing promises across a cap change, and the NPU sample rejection span.

The on-device effect of these changes has not been measured yet. Builds through 1.9.1 were play-tested on a Lenovo Legion Y700 Gen 4 (Snapdragon 8 Elite, 16 GB); versions 1.9.2 through 1.9.6 still need on-device gameplay testing, and other devices remain unverified. Heavy scenes may drop below 30 FPS or briefly stall.

## Recommended settings (Y700 Gen 4, frame generation on)

120 Hz, system Qualcomm driver, handheld, 630p, low shadows, Snapdragon GSR (sharpness 2.0, GSR direct on), Original anti-aliasing, a 30 FPS cap, 2x frame generation on, Prioritize 30 game FPS on, fast CPU cores on, GPU clock floor off. A 40 FPS cap cannot split evenly at 120 Hz with generation; the NPU upscaler measured slower than GSR for speed. The preset as a whole has not been measured on a device yet.

The original game is not included; you need your own copy of the game files.
