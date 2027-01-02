<!-- DRAFT for the 1.90.15 GitHub release. Do not publish as-is. -->

# Ocarina Android 1.9.15

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.15**, 런처 표시는 **1.9.15**입니다.

## 업데이트 방법

- **기존 0.1~1.9.14에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다.

## 달라진 점

- **권장 설정 프리셋** — 부드러움(권장)이 720p 상한, 40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU 켜기, 가변 해상도 켜기, 그림자 낮음으로 바뀌었습니다. 화질은 같은 조합에서 상한만 810p입니다. 게임 기본 업스케일링은 NPU를 켰을 때와 껐을 때가 확실히 다릅니다.
- **replay 세트 재사용** — 해당 기기에서 descriptor 세트 재사용이 기본으로 켜집니다. `env.txt`의 `DM_VK_SET_REUSE=0`으로 끌 수 있고 첫 실행에서는 파이프라인 캐시가 한 번 다시 만들어집니다.
- **NPU 출력 복사 실험** — `DM_VK_NPU_OUT_DL=1`로 켜는 실험 경로입니다. 기본은 꺼져 있습니다.
- **계측** — 정상 구간 `draw_phases` 요약과 NPU 버퍼 메모리 타입 로그가 추가됐습니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 프레임이 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정

런처의 **성능 프리셋**에서 **부드러움(권장)**을 적용하세요: 720p 상한, 40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU 켜기, 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.15 (English)

The launcher shows **1.9.15**. The Android version and GitHub tag are **1.90.15** for compatibility with the in-app updater.

- **Smooth (recommended) preset**: 720p ceiling, 40 fps cap, frame generation off, the game's own upscaler with the NPU on, variable resolution on, low shadows. Quality is the same with an 810p ceiling. The game's own upscaling differs clearly with the NPU on versus off.
- Descriptor set reuse defaults on for the Adreno 830 with the Qualcomm driver (`DM_VK_SET_REUSE=0` turns it off; the pipeline cache rebuilds once).
- Opt-in NPU output copy experiment (`DM_VK_NPU_OUT_DL=1`, off by default) and log-only instrumentation.

On-device effects have not been measured yet. The game itself is not included; you need your own game files.
