<!-- DRAFT for the 1.90.18 GitHub release. Do not publish as-is. -->

# Ocarina Android 1.9.18

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.18**, 런처 표시는 **1.9.18**입니다.

## 업데이트 방법

- **기존 0.1~1.9.17에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다.

## 달라진 점

- **mapped latch 겹치기 후보 선정 수정** — tiny 임계값(64 ops/4KiB)은 정확했지만, 첫 번째 mapped head 뒤의 사소한 구간(<0.05ms)만 평가해 큰 인코딩 작업은 평가조차 하지 않았습니다. 이제 park 에피소드 단위로 타이머를 재고 모든 head를 평가해 worth한 것 중 가장 큰 구간을 고르며, 실제로 runnable해지는 job만 quiet 타이머를 리셋합니다. 거부 op(signal/update/copy) 앞부분이 임계값을 넘으면 그 앞부분만 미리 인코딩하고 거부 op 직전에서 resume합니다. 거부 op 자체는 절대 미리 인코딩하지 않습니다. 안전 가드와 실험 옵션 기본 꺼짐은 그대로이고, `latch_spec` 로그에 후보 최대 ops/bytes, 평가 head 수, prefix 건수가 추가됐습니다.
- **동적 GPU 클럭 실험 옵션** — 새 `DM_VK_GPU_CLOCK_DYN=1`(기본 꺼짐, 재시작 적용). 이미 켜 둔 GPU 클럭 유지/터보를 부하일 때만 적용하는 게이트로, 30프레임 윈도우 p90으로 판단해 지속 부하에서 켜지고 부하가 풀리면 꺼지며, 발열 단계 serious 이상에서는 강제 해제됩니다. AutoTDP와 함께 쓰면 무시됩니다. 게이트가 열려 있는 동안 발열·전력 리스크는 그대로 적용됩니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 프레임이 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정

런처의 **성능 프리셋**에서 **부드러움(권장)**을 적용하세요: 720p 상한, 40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU 켜기, 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.18 (English)

The launcher shows **1.9.18**. The Android version and GitHub tag are **1.90.18** for compatibility with the in-app updater.

- **Mapped-latch overlap candidate selection**: the tiny threshold (64 ops / 4 KiB) was right, but only the first mapped head's trivial segment (under 0.05 ms) was ever evaluated, so the large encoding work behind another head was never judged. The park is now timed as an episode, every head is evaluated and the largest worth continuation is sliced, only work that actually becomes runnable restarts the quiet timer, and a clean prefix before a refused op (signal/update/copy, never encoded early) is sliced up to that op and resumed exactly there. The safety guards and the off-by-default experiment are unchanged, and the `latch_spec` log gains the largest candidate's ops/bytes, heads judged and prefix slices.
- **Dynamic GPU clock experiment** (`DM_VK_GPU_CLOCK_DYN=1`, off by default, restart to apply): a gate on the already-enabled clock floor/turbo, applying them only under sustained GPU load judged on a 30-frame p90 window, clearing when it eases and forced off at serious thermal state. AutoTDP ignores it, and the heat/power risk applies in full while the gate is open.

On-device effects have not been measured yet. The game itself is not included; you need your own game files.
