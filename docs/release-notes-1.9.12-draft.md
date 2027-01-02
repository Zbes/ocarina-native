<!-- DRAFT for the 1.90.12 GitHub release. Do not publish as-is.
     Coordinator: fill the measured-results line from on-device A/B runs
     (or keep the unmeasured wording), then delete this comment and this
     file once the release is posted. -->

# Ocarina Android 1.9.12

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.12**, 런처 표시는 **1.9.12**입니다.

## 업데이트 방법

- **기존 0.1~1.9.11에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요. 설치 권한을 요청하면 이 앱에 한해 허용하고 돌아오세요.
- 설치 전 APK의 크기, SHA-256, 앱 ID, 버전과 서명을 확인합니다. 자동 다운로드나 설치는 하지 않습니다.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 캐시 삭제나 게임 재준비는 필요하지 않습니다.

## 달라진 점

- **전환 히치 분할** — 메모리 풀 배치를 8청크 단위로 나눠 틱 예산 안에서 배치합니다. 한 풀의 큰 배치가 76~99ms 한 번에 몰리던 것을 다음 틱들로 분산하고, 첫 풀 배치도 같은 규칙이라 첫 부하가 나뉩니다. `DM_VK_POOL_TICK_BUDGET=0`으로 이전처럼 한 번에 배치합니다.
- **페이스 슬랙 차용 유지** — 나쁜 증거 없이 만료된 차용 시험은 2초 중단 대신 갱신되어, 무거운 구간을 지나 수면이 돌아오면 바로 차용할 수 있습니다. 표시 시각과 입력 지연은 그대로입니다. `DM_VK_PACE_BORROW_BACKOFF=1`로 이전 판정으로 돌릴 수 있습니다.
- **해상도 회복 진동 댐핑** — 실패했던 단계로 다시 오를 때 더 강한 증거를 요구해 540p↔576p 왕복을 줄입니다. 재시도와 회복 경로는 그대로입니다. `DM_RENDER_DAMP=0`으로 이전 판정으로 돌릴 수 있습니다.
- **프레젠트 스윕 예산** — 만료된 스페어 해제와 덮어써진 이미지 정리를 프레젠트당 상한 안에서 나눠 처리합니다. 메모리 압박 시에는 즉시 해제합니다. `DM_VK_PRESENT_SWEEP_BUDGET=0`으로 이전처럼 한 번에 처리합니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 1.9.1까지 Lenovo Legion Y700 4세대(Snapdragon 8 Elite, 16GB)에서 플레이했고, 1.9.2~1.9.12의 실제 게임 성능과 다른 기기의 호환성은 아직 확인하지 못했습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 30 FPS 아래로 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정 (Y700 4세대, 프레임 생성 켜기)

120Hz, 퀄컴 시스템 드라이버, 휴대 모드, 630p, 가변 해상도 켜기, 그림자 낮음, Snapdragon GSR(선명도 2.0, GSR 직접 출력 켜기), 안티앨리어싱 기본, 30 FPS 제한, 2배 프레임 생성 켜기, 원본 30 FPS 우선 켜기, 고성능 CPU 코어 활용 켜기, GPU 클럭 유지 끄기입니다. 40 FPS 제한은 120Hz에서 프레임 간격을 균등하게 나눌 수 없어 프레임 생성과 함께 쓰지 않는 편이 부드럽습니다. NPU 업스케일러는 속도만 보면 Snapdragon GSR보다 대체로 느립니다. 이 조합 전체의 실기 효과는 아직 측정하지 않았습니다.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.12 (English)

The launcher shows **1.9.12**. The Android version and GitHub tag are **1.90.12** for compatibility with the in-app updater.

## Updating

- Install over versions 0.1 through 1.9.11 without uninstalling; save and quit the game first. Uninstalling can delete your save data.
- Starting with 0.2, use **Update** in the launcher, then confirm with Android. If Android asks for install permission, allow it for this app and come back.
- The app checks the APK hash, size, identity, version and signer before installing. Nothing downloads or installs automatically.
- Existing graphics settings and game preparation are kept; no cache clear or re-preparation is needed.

## What changed

- **Transition hitch split**: a wanted pool run places in 8-chunk slices inside the tick budget instead of one 76-99 ms placement, and the first pool's placement splits the same way, spreading the first load. `DM_VK_POOL_TICK_BUDGET=0` restores whole runs.
- **Pace-borrow renewal**: a borrow trial that expires with no bad evidence renews instead of backing off, so the borrow is there when the pace sleep returns after a heavy stretch. Show times and input latency are unchanged; `DM_VK_PACE_BORROW_BACKOFF=1` restores the old expiry.
- **Resolution damping**: climbing back to a level that failed needs stronger evidence, so 540 and 576 rows stop trading places; the retry and recovery paths still try it. `DM_RENDER_DAMP=0` restores the undamped climb.
- **Present sweep budget**: expired-spare frees and overwritten-image marks are capped a present, pressure excepted. `DM_VK_PRESENT_SWEEP_BUDGET=0` restores the unbounded sweep.

The on-device effect of these changes has not been measured yet. Builds through 1.9.1 were play-tested on a Lenovo Legion Y700 Gen 4 (Snapdragon 8 Elite, 16 GB); versions 1.9.2 through 1.9.12 still need on-device gameplay testing, and other devices remain unverified. Heavy scenes may drop below 30 FPS or briefly stall.

## Recommended settings (Y700 Gen 4, frame generation on)

120 Hz, system Qualcomm driver, handheld, 630p, variable resolution on, low shadows, Snapdragon GSR (sharpness 2.0, GSR direct on), Original anti-aliasing, a 30 FPS cap, 2x frame generation on, Prioritize 30 game FPS on, fast CPU cores on, GPU clock floor off. A 40 FPS cap cannot split evenly at 120 Hz with generation; the NPU upscaler measured slower than GSR for speed. The preset as a whole has not been measured on a device yet.

The original game is not included; you need your own copy of the game files.
