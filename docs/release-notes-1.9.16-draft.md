<!-- DRAFT for the 1.90.16 GitHub release. Do not publish as-is. -->

# Ocarina Android 1.9.16

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.16**, 런처 표시는 **1.9.16**입니다.

## 업데이트 방법

- **기존 0.1~1.9.15에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다.

## 달라진 점

- **실험 옵션** — 리스크가 큰 시도를 런처 설정의 **실험 옵션** 섹션으로 정리했습니다. mapped latch 겹치기(투기 인코딩), NPU 출력 device-local 복사, 가변 해상도 하한 420/360, 동적 그림자, GPU 클럭 유지/터보, FG 실험 3종, 점진적 텍스처 로딩이 기본 꺼짐(기존 기본값 유지 항목은 문구에 명시)으로 들어갔고, 각 행에 기대효과와 리스크를 적었습니다.
- **mapped latch 투기 인코딩** — 실험 옵션으로 켜면 mapped 워드 대기 중에 다음 구간 일부를 미리 인코딩합니다. 제출과 이벤트 순서는 그대로이고, 가드에 걸리면 세션 동안 자동으로 꺼집니다.
- **GPU 클럭 열 가드** — 발열 단계 이상에서 클럭 유지/터보를 강제 해제하고 식으면 복귀합니다. 기본은 꺼져 있습니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 프레임이 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정

런처의 **성능 프리셋**에서 **부드러움(권장)**을 적용하세요: 720p 상한, 40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU 켜기, 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.16 (English)

The launcher shows **1.9.16**. The Android version and GitHub tag are **1.90.16** for compatibility with the in-app updater.

- **Experiments section**: risky attempts gathered into the launcher settings, off by default (rows keeping an existing default say so), each with its expected gain and risk: mapped-latch speculative encoding, NPU output device-local copy, 420/360 variable-resolution floors, dynamic shadows, GPU clock floor/turbo, three FG experiments and progressive texture loading.
- Mapped-latch speculative encoding encodes part of the next stretch during the mapped-word wait; submission and event order are unchanged and a guard trip disables it for the session.
- GPU clock thermal guard forces clock floor/turbo off above a thermal state and restores it when cool. Off by default.

On-device effects have not been measured yet. The game itself is not included; you need your own game files.
