<!-- DRAFT for the 1.90.4 GitHub release. Do not publish as-is.
     Coordinator: fill the measured-results line from on-device A/B runs
     (or keep the unmeasured wording), then delete this comment and this
     file once the release is posted. -->

# Ocarina Android 1.9.4

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.4**, 런처 표시는 **1.9.4**입니다.

## 업데이트 방법

- **기존 0.1~1.9.3에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요. 설치 권한을 요청하면 이 앱에 한해 허용하고 돌아오세요.
- 설치 전 APK의 크기, SHA-256, 앱 ID, 버전과 서명을 확인합니다. 자동 다운로드나 설치는 하지 않습니다.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 캐시 삭제나 게임 재준비는 필요하지 않습니다.

## 달라진 점

- 대형 GPU 텍스처 장기 보관 후보가 가용 메모리 기준(진입 2,304MiB·유지 2,176MiB)만으로 탈락하면, 가용 메모리가 2,048MiB 이상이고 치명적 압박이 아닌 동안 축출을 최대 300프레임 연기하고 다시 평가합니다. 유예는 보관 한 번당 한 번만 적용되고, 유예 중인 바이트도 최대 2개·합계 96MiB 한도에 포함됩니다. 가용 메모리가 2,048MiB 미만이거나 치명적 압박이면 즉시 축출합니다. `DM_VK_IMAGE_RETAIN_GRACE=0`으로 끌 수 있습니다.
- 느린 프레임 분류 로그(`stage_pairs`)가 호스트(재생·기록) CPU 기준으로도 프레임을 나눠 셉니다. 기존 필드는 그대로입니다.
- `scripts/analyze-log.py`가 업스케일러·NPU 활동 델타, `npu_split`, 프레임 생성 케이던스·위상, 화면 표시 지표를 함께 요약합니다.
- HUD에서 성공한 제출 속도를 표시하던 `OUT`/`출력` 라벨을 `SENT`/`제출`로 바꿨습니다. 패널 스캔아웃 속도가 아닙니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 1.9.1까지 Lenovo Legion Y700 4세대(Snapdragon 8 Elite, 16GB)에서 플레이했고, 1.9.2~1.9.4의 실제 게임 성능과 다른 기기의 호환성은 아직 확인하지 못했습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 30 FPS 아래로 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정

Y700 4세대 권장 시작 설정은 퀄컴 시스템 드라이버, 720p, 그림자 낮음, Snapdragon GSR, 30 FPS 제한입니다. 먼저 프레임 생성을 끈 상태로 확인하세요. 120Hz에서는 실험 기능인 2배 프레임 생성과 원본 30 FPS 우선 모드를 함께 시도할 수 있습니다.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.4 (English)

The launcher shows **1.9.4**. The Android version and GitHub tag are **1.90.4** for compatibility with the in-app updater.

## Updating

- Install over versions 0.1 through 1.9.3 without uninstalling; save and quit the game first. Uninstalling can delete your save data.
- Starting with 0.2, use **Update** in the launcher, then confirm with Android. If Android asks for install permission, allow it for this app and come back.
- The app checks the APK hash, size, identity, version and signer before installing. Nothing downloads or installs automatically.
- Existing graphics settings and game preparation are kept; no cache clear or re-preparation is needed.

## What changed

- A long-retention candidate that fails only the available-memory entry/keep test (2,304/2,176 MiB) defers eviction for up to 300 presents, once per hold, while available memory stays at or above 2,048 MiB and pressure is not critical. Deferred bytes still count toward the two-image, 96 MiB total, and below the floor eviction is immediate. Set `DM_VK_IMAGE_RETAIN_GRACE=0` to restore the old thresholds.
- The slow-frame classification log (`stage_pairs`) also partitions frames by the host (replay/recorder) CPU stage. The existing fields are unchanged.
- `scripts/analyze-log.py` summarises upscaler/NPU activity deltas, `npu_split`, frame-generation cadence/phase and display metrics.
- The HUD's accepted-submission rate is labelled SENT instead of OUT. It is not a panel scanout rate.

The on-device effect of these changes has not been measured yet. Builds through 1.9.1 were play-tested on a Lenovo Legion Y700 Gen 4 (Snapdragon 8 Elite, 16 GB); versions 1.9.2 through 1.9.4 still need on-device gameplay testing, and other devices remain unverified. Heavy scenes may drop below 30 FPS or briefly stall.

## Recommended settings

On the Y700 Gen 4, start with the system driver, 720p, low shadows, Snapdragon GSR and a 30 FPS cap. Compare 30 FPS with frame generation off first; on a 120 Hz display, the experimental 2x frame generation and original-30-FPS priority mode can be tried together.

The original game is not included; you need your own copy of the game files.
