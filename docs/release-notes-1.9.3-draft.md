<!-- DRAFT for the 1.90.3 GitHub release. Do not publish as-is.
     Coordinator: replace every [코드 변경 반영 필요] placeholder with the
     confirmed code changes, fill the measured-results line from the A/B
     runs in docs/ab-testing-1.9.3.md (or keep the unmeasured wording),
     then delete this comment and this file once the release is posted. -->

# Ocarina Android 1.9.3

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.3**, 런처 표시는 **1.9.3**입니다.

## 업데이트 방법

- **기존 0.1~1.9.2에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요. 설치 권한을 요청하면 이 앱에 한해 허용하고 돌아오세요.
- 설치 전 APK의 크기, SHA-256, 앱 ID, 버전과 서명을 확인합니다. 자동 다운로드나 설치는 하지 않습니다.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 캐시 삭제나 게임 재준비는 필요하지 않습니다.

## 달라진 점

- 메모리에 여유가 있는 16GB급 기기에서 오래 보관하는 대형 GPU 텍스처 한 개의 상한을 48MiB에서 64MiB로 올렸습니다. 장면 전환 때마다 다시 만들어지던 56MiB급 배열 텍스처를 보관할 수 있게 됩니다. 최대 2개·합계 96MiB 한도와 메모리 압박 시 중단하는 조건은 그대로입니다.
- 원본 프레임 간격이 40~100ms인 구간을 네 단계로 세어 로그에 남깁니다. 기존 100ms 초과 히치 기록은 그대로입니다.
- 내보낸 로그를 요약하는 `scripts/analyze-log.py`를 저장소에 추가했습니다. 히치 프레임 기준으로 텍스처·풀 작업과 대기 시간을 모아 볼 수 있습니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 1.9.1까지 Lenovo Legion Y700 4세대(Snapdragon 8 Elite, 16GB)에서 플레이했고, 1.9.2와 1.9.3의 실제 게임 성능과 다른 기기의 호환성은 아직 확인하지 못했습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 30 FPS 아래로 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정

Y700 4세대 권장 시작 설정은 퀄컴 시스템 드라이버, 720p, 그림자 낮음, Snapdragon GSR, 30 FPS 제한입니다. 먼저 프레임 생성을 끈 상태로 확인하세요. 120Hz에서는 실험 기능인 2배 프레임 생성과 원본 30 FPS 우선 모드를 함께 시도할 수 있습니다.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.3 (English)

The launcher shows **1.9.3**. The Android version and GitHub tag are **1.90.3** for compatibility with the in-app updater.

## Updating

- Install over versions 0.1 through 1.9.2 without uninstalling; save and quit the game first. Uninstalling can delete your save data.
- Starting with 0.2, use **Update** in the launcher, then confirm with Android. If Android asks for install permission, allow it for this app and come back.
- The app checks the APK hash, size, identity, version and signer before installing. Nothing downloads or installs automatically.
- Existing graphics settings and game preparation are kept; no cache clear or re-preparation is needed.

## What changed

- On eligible devices with enough free memory, one long-retained costly GPU image may now allocate up to 64 MiB (was 48 MiB), so a 56 MiB-class array texture rebuilt at scene transitions can be kept. The limits of two images and 96 MiB combined, and the memory-pressure cutoff, are unchanged.
- Logs count source frame intervals in the 40-100 ms range in four buckets. The existing over-100 ms hitch records are unchanged.
- The repository gains `scripts/analyze-log.py`, which summarises exported logs by hitch frame, joining texture and pool work with wait times.

The on-device effect of these changes has not been measured yet. Builds through 1.9.1 were play-tested on a Lenovo Legion Y700 Gen 4 (Snapdragon 8 Elite, 16 GB); versions 1.9.2 and 1.9.3 still need on-device gameplay testing, and other devices remain unverified. Heavy scenes may drop below 30 FPS or briefly stall.

## Recommended settings

On the Y700 Gen 4, start with the system driver, 720p, low shadows, Snapdragon GSR and a 30 FPS cap. Compare 30 FPS with frame generation off first; on a 120 Hz display, the experimental 2x frame generation and original-30-FPS priority mode can be tried together.

The original game is not included; you need your own copy of the game files.
