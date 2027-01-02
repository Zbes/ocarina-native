<!-- DRAFT for the 1.90.17 GitHub release. Do not publish as-is. -->

# Ocarina Android 1.9.17

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.17**, 런처 표시는 **1.9.17**입니다.

## 업데이트 방법

- **기존 0.1~1.9.16에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다.

## 달라진 점

- **mapped latch 겹치기 가드 수정** — 1.9.16 로그에서는 가벼운 장면의 작은 구간에서 한 번 시도한 뒤 가드가 세션 내내 꺼져, 정작 무거운 장면은 측정되지 않았습니다. 이제 새 작업 없이 대기가 이어지고 다음 구간이 너무 작지 않을 때만 시도하고, 다른 작업·present가 먼저 가야 하면 잠시 쉬었다가 다시 시도합니다. 들고 있는 작업을 실제로 제출하거나 외부에서 읽을 때만 세션 동안 꺼지며, 종료 사유는 로그에 분리해 남습니다. 실험 옵션 기본 꺼짐은 그대로입니다.
- **NPU 출력 device-local 복사** — Y700에서 오히려 느려진 것으로 측정돼(out-part 1207→1382µs, 약 14% 악화) 옵션 문구에 명시했습니다. 기본은 꺼짐 그대로입니다.
- **GPU 클럭 유지/터보** — 한 세션에서 소폭 개선이 보였지만 세션 간 편차 안쪽이고 발열·전력은 측정되지 않아, 기본값 승격 없이 실험 옵션으로 유지하고 문구에 적었습니다.
- **계측** — `header_writes`가 실제로 다시 쓴 헤더 수만 세도록 고쳤습니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 프레임이 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정

런처의 **성능 프리셋**에서 **부드러움(권장)**을 적용하세요: 720p 상한, 40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU 켜기, 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.17 (English)

The launcher shows **1.9.17**. The Android version and GitHub tag are **1.90.17** for compatibility with the in-app updater.

- **Mapped-latch overlap guard rework**: in the 1.9.16 log its only slice ran on a trivial continuation in a light scene, was forced out, and the guard disabled it for the session before the heavy scene was measured. A slice now starts only after the park holds with no new work queued and the continuation is not tiny; other work or a present going first only pauses it for a cooldown and it retries, and only a commit or external read over the held work disables it for the session, with the end reason logged apart. Still off by default.
- **NPU output device-local copy** measured slower on the Y700 (out-part 1207 to 1382 us, about 14% worse); its row now says so. Still off by default.
- **GPU clock floor/turbo** suggested a small gain in one session, inside session variance with heat and power unmeasured; both stay experiments, defaults unchanged.
- `header_writes` now counts headers actually rewritten instead of every header considered.

On-device effects have not been measured yet. The game itself is not included; you need your own game files.
