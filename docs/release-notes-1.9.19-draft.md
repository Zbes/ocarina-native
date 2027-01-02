<!-- DRAFT for the 1.90.19 GitHub release. Do not publish as-is. -->

# Ocarina Android 1.9.19

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.19**, 런처 표시는 **1.9.19**입니다.

## 업데이트 방법

- **기존 0.1~1.9.18에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다.

## 달라진 점

- **mapped latch 겹치기 체인** — 1.9.18 실기 로그(cap40, FG 끔, NPU 켬)에서 head 11423개를 평가하고도 slice가 0이었습니다. latch 바로 뒤 구간은 최대 46 ops/1296 bytes로 tiny 임계값(64 ops/4KiB) 아래였고, 실제 인코딩 작업은 같은 job의 뒤쪽 구간에 있었습니다. 이제 후보는 이벤트 대기를 건너 이어지는 연속 구간 체인이며 tiny 판정은 체인 합계로 합니다. signal/update/copy 앞에서는 멈추고 절대 미리 인코딩하거나 건너뛰지 않으며, fence/sync 노드와 job 끝에서도 멈춥니다. 들고 있는 chunk는 건넌 대기가 모두 순서대로 지난 뒤에만 제출됩니다. 안전 가드와 실험 옵션 기본 꺼짐은 그대로이고, `latch_spec` 로그에 체인 수와 중단 사유별 카운터가 추가됐습니다.
- **동적 GPU 클럭 게이트 수정** — 1.9.18 로그에서는 클럭 유지/터보가 모두 꺼진 상태로 게이트만 열려 실제로 적용된 것이 없었고, 닫힘 조건이 주사율 양자화 때문에 가벼운 장면에서도 성립하지 않아 한 번도 닫히지 않았습니다. 이제 가벼운 구간에서는 닫히고, 해상도가 상한 아래라는 이유만으로 열리지 않으며, 실제로 적용 중인지(`applied`)를 분리해 로그에 남깁니다. 옵션 문구에도 클럭 유지나 터보를 함께 켜야 함을 명시했습니다.
- **실험 옵션 정리** — 효과 없는 항목 4개를 제거했습니다: NPU 출력 device-local 복사(측정 시 약 14% 느림), 동적 그림자 품질(실시간 효과 경로 없음), GPU 전력 제어 끄기/터보(클럭 유지와 중복), 가변 해상도 하한(이득 미측정). 저장된 선택이 있어도 깨지지 않고 기본값이 적용되며 env.txt로는 재측정할 수 있습니다.
- **프리셋 문구** — FG 60 요약에 원본 30 FPS 유지가 전제이며 무거운 장면에서는 밀릴 수 있음을 명시했습니다.
- **FG 실험 옵션 게이트/문구** — 이전 세션(cap30, FG 켬)에서 FG 실험 3종이 켜졌지만 전부 발동 0이었습니다(odd/rebase는 홀수 홀드 전용, quality는 임계값과 거리 멀음). 대조군이 없어 효과는 평가할 수 없습니다. 이제 quality는 홀수 홀드(cap40)에서는 판단하지 않아 3초 중단이 반복되지 않으며, 각 옵션 문구에 테스트할 cap을 명시했습니다(odd/rebase는 cap40+FG, quality는 cap30+FG).

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 프레임이 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정

런처의 **성능 프리셋**에서 **부드러움(권장)**을 적용하세요: 720p 상한, 40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU 켜기, 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.19 (English)

The launcher shows **1.9.19**. The Android version and GitHub tag are **1.90.19** for compatibility with the in-app updater.

- **Mapped-latch overlap chain**: the 1.9.18 device log (cap 40, FG off, NPU on) judged 11423 heads and sliced none, because the segment right behind a latch is at most 46 ops / 1296 bytes, under the tiny rule, while the real encoding sits in later segments of the same job. The candidate is now a chain of consecutive segments across event waits, judged by its total, stopping before a signal/update/copy (never encoded early, never jumped over), a fence or sync node, or the job's end; the held chunk submits only once every crossed wait has passed in order. Guards and the off-by-default experiment are unchanged, and `latch_spec` gains chain counts and stop reasons.
- **Dynamic GPU clock gate fix**: the 1.9.18 log opened the gate with the floor and turbo both off, applying nothing, and its close condition could never hold under refresh quantisation, so it never closed. It now closes in light scenes, no longer opens for below-ceiling resolution alone, and logs `applied` apart from gate opens; its row says to turn the floor or turbo on too.
- **FG experiment gate and notes**: in the previous session (cap 30, FG on) all three FG experiments were on and none fired (odd/rebase are odd-hold only; quality was far from its line), so with no control run no effect is claimed. Quality no longer judges odd holds (cap 40), where gaps are uneven by construction and it would pause generation repeatedly, and the rows name the cap to test each at (odd/rebase at cap 40 with FG, quality at cap 30 with FG).

On-device effects have not been measured yet. The game itself is not included; you need your own game files.
