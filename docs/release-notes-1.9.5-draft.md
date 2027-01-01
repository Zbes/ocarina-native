<!-- DRAFT for the 1.90.5 GitHub release. Do not publish as-is.
     Coordinator: fill the measured-results line from on-device A/B runs
     (or keep the unmeasured wording), then delete this comment and this
     file once the release is posted. -->

# Ocarina Android 1.9.5

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.5**, 런처 표시는 **1.9.5**입니다.

## 업데이트 방법

- **기존 0.1~1.9.4에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요. 설치 권한을 요청하면 이 앱에 한해 허용하고 돌아오세요.
- 설치 전 APK의 크기, SHA-256, 앱 ID, 버전과 서명을 확인합니다. 자동 다운로드나 설치는 하지 않습니다.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 캐시 삭제나 게임 재준비는 필요하지 않습니다.

## 달라진 점

- 프레임 생성 표시 진단: 컴포지터가 보고한 스캔아웃 수와 표시 간격이 균등한 비율(`even_pct`)을 로그와 HUD(`OUT`/`출력`, `EVEN`/`균일`, 기존 `SENT`/`제출` 옆)에 표시합니다. 제출 속도가 아니라 실제 표시를 봅니다.
- 홀수 슬롯 격자 스냅(선택, 기본 꺼짐): `DM_VK_FG_ODD_GRID=1`이면 40 FPS·120Hz처럼 중간 프레임을 균등하게 놓을 수 없는 조합에서 중간 프레임을 표시 격자에 맞춰 놓고 원본을 명목 슬롯에 둡니다. `DM_VK_FG_REBASE=1`이면 늦은 쌍도 다음 격자로 재배치합니다.
- 간격 품질 후퇴(선택, 기본 꺼짐): `DM_VK_FG_QUALITY=1`이면 표시 간격이 계속 불균등할 때 프레임 생성을 3초 쉬고 원본만 표시한 뒤 다시 시도합니다.
- 신규 설치 기본값이 아래 권장 조합으로 바뀝니다. 기존에 저장한 설정은 덮지 않습니다.
- `npu_split` 로그에 GPU 입력·출력 파트 시간(`in_us`/`out_us`)이 추가되고, `stage_pairs`가 상한 상대 버킷과 직렬 체인·pace 차용 shadow 카운터를 함께 셉니다. 기존 필드와 동작은 그대로입니다. 런처 NPU 안내에 속도 기준 문구를 추가했습니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 1.9.1까지 Lenovo Legion Y700 4세대(Snapdragon 8 Elite, 16GB)에서 플레이했고, 1.9.2~1.9.5의 실제 게임 성능과 다른 기기의 호환성은 아직 확인하지 못했습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 30 FPS 아래로 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정 (Y700 4세대, 프레임 생성 켜기)

120Hz, 퀄컴 시스템 드라이버, 휴대 모드, 630p, 그림자 낮음, Snapdragon GSR(선명도 2.0, GSR 직접 출력 켜기), 안티앨리어싱 기본, 30 FPS 제한, 2배 프레임 생성 켜기, 원본 30 FPS 우선 켜기, 고성능 CPU 코어 활용 켜기, GPU 클럭 유지 끄기입니다. 40 FPS 제한은 120Hz에서 프레임 간격을 균등하게 나눌 수 없어 프레임 생성과 함께 쓰지 않는 편이 부드럽습니다. NPU 업스케일러는 속도만 보면 Snapdragon GSR보다 대체로 느립니다. 이 조합 전체의 실기 효과는 아직 측정하지 않았습니다.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.5 (English)

The launcher shows **1.9.5**. The Android version and GitHub tag are **1.90.5** for compatibility with the in-app updater.

## Updating

- Install over versions 0.1 through 1.9.4 without uninstalling; save and quit the game first. Uninstalling can delete your save data.
- Starting with 0.2, use **Update** in the launcher, then confirm with Android. If Android asks for install permission, allow it for this app and come back.
- The app checks the APK hash, size, identity, version and signer before installing. Nothing downloads or installs automatically.
- Existing graphics settings and game preparation are kept; no cache clear or re-preparation is needed.

## What changed

- Frame-generation display diagnostics: compositor-reported scanouts and the share of display gaps that land evenly (`even_pct`) in the log and on the HUD (OUT and EVEN beside SENT), so generation is judged by what was shown, not by submissions.
- Odd-slot grid snap (opt-in, off by default): `DM_VK_FG_ODD_GRID=1` places an odd hold's midpoint (40 fps at 120 Hz) on the display grid with its original on the nominal slot; `DM_VK_FG_REBASE=1` also rebases late pairs.
- Gap-quality fallback (opt-in, off by default): `DM_VK_FG_QUALITY=1` pauses generation for 3 s while display gaps stay uneven, then retries.
- A new player's defaults are now the recommended preset below. Saved settings are not overwritten.
- `npu_split` gains GPU in/out part times (`in_us`/`out_us`); `stage_pairs` gains cap-relative, serial-chain and pace-borrow shadow buckets beside its existing fields. Behaviour is otherwise unchanged, and the launcher's NPU note now says GSR is usually faster for speed.

The on-device effect of these changes has not been measured yet. Builds through 1.9.1 were play-tested on a Lenovo Legion Y700 Gen 4 (Snapdragon 8 Elite, 16 GB); versions 1.9.2 through 1.9.5 still need on-device gameplay testing, and other devices remain unverified. Heavy scenes may drop below 30 FPS or briefly stall.

## Recommended settings (Y700 Gen 4, frame generation on)

120 Hz, system Qualcomm driver, handheld, 630p, low shadows, Snapdragon GSR (sharpness 2.0, GSR direct on), Original anti-aliasing, a 30 FPS cap, 2x frame generation on, Prioritize 30 game FPS on, fast CPU cores on, GPU clock floor off. A 40 FPS cap cannot split evenly at 120 Hz with generation; the NPU upscaler measured slower than GSR for speed. The preset as a whole has not been measured on a device yet.

The original game is not included; you need your own copy of the game files.
