# Ocarina Android · 1.9.20

**[Android APK 다운로드](https://github.com/Zbes/ocarina-native/releases/download/1.90.20/ocarina-native-z-1.90.20.apk)** · [릴리즈 노트](https://github.com/Zbes/ocarina-native/releases/tag/1.90.20) · [English](#english) · [원본 프로젝트](https://github.com/steinpdh/ocarina-native)

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.20**, 런처 표시는 **1.9.20**입니다.

**기존 0.1~1.9.19에서 업데이트**하려면 게임을 저장하고 종료한 뒤 위 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다. 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 다음 정식 버전을 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요. 설치 권한을 요청하면 이 앱에 한해 허용하고 돌아오세요. 1.3.1부터 런처를 열면 GitHub에서 최신 정식 버전을 확인하고 새 버전이 있을 때만 **업데이트 있음**(좁은 화면은 **NEW**)을 표시합니다. 확인 결과는 10분간 재사용하며 오프라인에서는 최대 24시간 유지합니다. 버튼을 누르면 즉시 다시 확인합니다. 자동 다운로드나 설치는 하지 않습니다. 설치 전 APK의 크기, SHA-256, 앱 ID, 버전과 서명을 확인합니다.

**원본 앱에서 옮기는 경우** 이 버전은 별도 앱 `dev.ocarinanative.zbes`로 설치됩니다. 기존 앱의 저장 데이터와 설정을 자동으로 읽지 않습니다. 원본에서 게임을 종료하고 **Export save**로 ZIP을 보관하세요. 새 앱에서 게임을 준비한 뒤 **저장 데이터 가져오기**로 복원하고 진행 상황을 확인하세요.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일과 원본 프로젝트의 실행 조건이 필요합니다. 이 포크는 [Zbes의 언어 선택 수정본](https://github.com/Zbes/ocarina-native/commit/eb47b09fba27f715c1fdad0a25371ee70d91de08)을 바탕으로 합니다.

한국어·영어 런처에서 게임 언어, 해상도와 컨트롤러를 설정할 수 있습니다. 바로 실행, 게임 중 사이드 메뉴, 성능 HUD, 로그 내보내기와 앱 내 업데이트를 지원합니다.

**권장 설정**은 런처의 **성능 프리셋**으로 한 번에 적용할 수 있습니다. **부드러움(권장)**은 720p 상한, 40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU 켜기, 가변 해상도 켜기, 그림자 낮음입니다. 게임 기본 업스케일링은 NPU를 켰을 때와 껐을 때가 확실히 다르므로, 게임 기본 업스케일러를 고를 때는 NPU 켜기를 함께 적용하세요(NPU 런타임이 없으면 설치 전까지 GPU에서 동작합니다). **화질**은 같은 조합에서 상한만 810p(게임 기본 해상도)로 높인 것이고, **FG 60**은 30 FPS 제한, 프레임 생성 2배+원본 30 FPS 우선, Snapdragon GSR, 630p 상한입니다. 공통으로 고성능 CPU 코어 켜기, 안티앨리어싱 기본이 적용됩니다. 적용 전에 변경 내용을 확인하고 기존 설정이 백업되어 **이전 설정으로 복원**할 수 있으며, 독 모드의 해상도는 바뀌지 않습니다. 무거운 장면 로그에서 프레임 생성(FG60)은 표시 간격 상대 지터 CV 0.34에 원본 26.6 FPS였고, 40 FPS 제한+프레임 생성 끄기는 CV 0.15에 원본 33.3 FPS였습니다. FG 60은 원본 30 FPS 유지가 전제이며, 무거운 장면에서는 원본이 밀려 생성 간격도 불균일해질 수 있습니다. 기본값은 FG 60 조합(120Hz, 퀄컴 시스템 드라이버, 휴대 모드, 630p, GSR 선명도 2.0·직접 출력 켜기, GPU 클럭 유지 끄기)이며 직접 저장한 설정은 그대로 유지됩니다. 프리셋 조합 전체의 실기 효과는 아직 측정하지 않았습니다.

1.9.1까지 Lenovo Legion Y700 4세대(Snapdragon 8 Elite, 16GB)에서 플레이했습니다. 1.9.2~1.9.20의 실제 게임 성능과 다른 기기의 호환성은 아직 확인하지 못했습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 30 FPS 아래로 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 플레이 방법

1. 처음 실행하면 **게임 파일 선택**으로 보유한 파일을 열고 준비가 끝날 때까지 기다리세요. 원본 파일은 이후에도 같은 위치에 있어야 합니다.
2. 상단의 언어 버튼에서 **한국어** 또는 **English**를 선택하세요. 런처 언어와 게임 언어는 각각 저장됩니다.
3. **바로 실행**을 켜면 다음에 앱 아이콘을 누를 때 준비된 게임으로 바로 들어갑니다. 첫 실행 확인이나 게임 파일 준비가 필요하면 해당 절차를 먼저 표시합니다. 자동 실행 직후 앱이 종료된 경우 설정 화면으로 돌아갈 수 있도록 90초 안에 다시 실행하면 한 번 자동 시작을 건너뜁니다.
4. 뒤로 버튼으로 사이드 메뉴를 열고 바깥을 누르거나 뒤로 버튼을 다시 누르면 조작을 계속할 수 있습니다. **런처**는 게임을 끝내고 설정으로 돌아가며 **종료**는 게임과 런처를 모두 닫습니다. 두 동작 모두 확인 후 진행합니다. 먼저 게임을 저장하세요.
5. 홈으로 나가거나 전원 버튼으로 화면을 끄면 게임 시간과 소리, 진동이 일시 정지됩니다. 사이드 메뉴만 열면 게임은 계속됩니다. 장시간 절전이나 메모리 부족으로 Android가 앱을 종료하면 진행 중인 게임은 복구되지 않습니다.

## 1.9.20 변경 사항

- **mapped latch 체인 확장** — 1.9.19 실기 로그 두 세션(cap40, NPU 켬; FG 끔/켬)에서도 slice가 0이었습니다. head 7718/7625개를 평가했지만 최대 후보가 여전히 46 ops/1296 bytes였고, 체인이 첫 구간에서 멈췄습니다(signal 2561/2539, 그 외 거부 op 2568/2539, job 끝 2589/2547). 캡처가 대기와 signal마다 구간을 자르기 때문에 signal이나 다른 거부 op(report/reset counter, render condition, DLSS 중 하나)이 첫 구간 안에 있고, 기존 확장은 정확히 EVENT→COMMANDS 한 단계만 건넜습니다. 이제 연속 이벤트 대기(EVENT→EVENT→COMMANDS 포함)를 건너고, 같은 큐·같은 프레임에서 다음 job이 commands나 이벤트 대기 뒤 commands로 시작하며 건너는 job의 receipt를 아무도 기다리지 않을 때(refs=1) job 경계도 건넙니다. 건넌 job의 publish와 해제는 최종 구간의 커밋 뒤로 미뤄 스냅샷이 고정된 채 유지됩니다. present/fence/sync 경계에서는 건너지 않고, signal/update/copy 등 거부 op은 여전히 절대 미리 인코딩하거나 건너뛰지 않습니다. 안전 가드(park 1ms, 예산 4ms, 프레임당 1회, held chunk 미제출, soft/hard 가드, 기본 꺼짐)는 그대로입니다. `latch_spec` 로그에 평가된 체인의 최대 구간/대기 수, job 경계를 건넌 횟수, job 끝 중단의 세부 사유, 거부 op별 카운터와 그 뒤 작업량, 다음 job의 종류와 크기가 추가됐고 `scripts/analyze-log.py`가 동기화됐습니다.
- **FG HUD 표시 명확화** — HUD에 FG 전용 행이 생겼습니다: 생성 프레임 수/초, 균일 %, 늦은 생성 프레임 %, 그리고 홀드 상태(원본 우선/불균일)를 표시합니다. 1.9.19 FG 로그(cap40, FG 켬, 게임 네트워크+NPU)에서는 odd grid가 발동했고(생성 3399 중 snapped 2215, 경부하 전 쌍 스냅, 1/2 리프레시 교대), rebase도 발동했으며(914, 고부하 생성의 40.1%, 간격 86.7%가 2리프레시 이내, present가 원본의 1.99배), quality는 꺼져 있어 발동하지 않았습니다(cap40 홀수 홀드에서는 원래 판단하지 않으니 cap30에서 테스트해야 합니다). 생성 프레임은 실제로 표시됐지만(mid_seen 99.8%) 늦게 표시된 비율이 높아 체감이 죽을 수 있고, cap40×2=80을 120Hz에 얹으면 간격이 구조적으로 1/2 리프레시를 오갑니다. 대조군이 없어 odd/rebase 단독 효과는 분리할 수 없고, 균일 %는 FG 켜짐/꺼짐 직접 비교 지표가 아닙니다. 가장 균일한 조합은 cap30+FG(FG 60 프리셋)이며 프리셋과 실험 옵션 문구에 명시했습니다. 분석기에는 quality 스위치 값과 present_ids 요약(mid seen/late)이 추가됐습니다.
- **동적 GPU 클럭 확인과 CPU 클럭 실험** — 두 세션 모두 동적 게이트가 열리고 적용됐지만(opens=1, closes=0, applied_opens=1) 부하가 지속돼 닫힐 조건이 오지 않아 close와 열 가드는 미검증이고, 실제 GPU 클럭은 측정되지 않았습니다(p_clock 전 구간 0). 중부하에서도 GPU 평균 24.8-25.8ms로 최고 클럭에서 cap40 예산 25ms를 넘는 구간이 있습니다. CPU 쪽은 cmd_cpu 14.5-15.1ms가 단일 최대 구간이고 replay는 이미 prime 코어+ADPF를 쓰며, CPU 클럭 +10%면 이론상 약 +1.5fps지만 GPU 천장에 막힐 수 있습니다. 무루트 Y700에서 cpufreq를 직접 올리는 경로는 없어, 기존 `DM_VK_UCLAMP_MIN`을 실험 옵션으로 노출했습니다(기본 꺼짐, 켜기 1024, 재시작 적용; replay·completion·recorder 적용; 발열 serious 이상이면 해제하고 식은 뒤 복원). CPU 주파수는 `[perf] cpu_clock` 로그로 300 present마다 기록됩니다.

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 기본값과 독 모드 프로필, 해상도·그림자 회복은 바뀌지 않습니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.20** widens the mapped-latch chain and makes frame generation visible. The 1.9.19 device logs (cap 40, NPU on; FG off, then on) again sliced none: 7718/7625 heads judged, the largest candidate still 46 ops / 1296 bytes, every chain stopping at its first segment (signal 2561/2539, another refused op 2568/2539, job end 2589/2547), because capture cuts at every wait and signal and the walk crossed only one exact EVENT -> COMMANDS step. The chain now crosses any run of consecutive event waits and, on the same queue and frame, a job boundary into commands or waits-then-commands when the job left behind has a private receipt (refs == 1), deferring that job's publish and retirement to the final segment's commit; present/fence/sync boundaries and refused ops (signal/update/copy and the rest) are still never crossed or encoded early, and the guards are unchanged. `latch_spec` gains judged chain sizes, job-cross counts, split job-end reasons, per-op refused counters with the work behind them, and the next job's shape and size. The HUD gains an FG row (generated frames a second, even share, late share, hold state): in the 1.9.19 FG log the odd grid fired (2215 of 3399 generated snapped, 1/2-refresh alternation), rebase fired (914, 40.1% of heavy-load generation, presents 1.99x the source), quality was off and does not judge odd holds anyway (test it at cap 30), generated frames were seen 99.8% of the time but often late, and cap 40 generation alternates 1/2-refresh gaps by construction -- cap 30 with generation (the FG 60 preset) is the even combination, now said in the preset and experiment notes; with no control run, no single-experiment effect is claimed. The dynamic GPU clock gate opened and applied in both sessions (opens=1, closes=0, applied_opens=1) but load never eased, so its close and thermal guard stay unverified and the actual clock was not measured (p_clock 0 throughout), with GPU averaging 24.8-25.8 ms against the 25 ms cap-40 budget even at the top clock. On the CPU side cmd_cpu (14.5-15.1 ms) is the largest single stretch and the replay already runs on the prime cores under ADPF; a 10% CPU clock gain is worth about 1.5 fps in theory but the GPU ceiling may eat it, and there is no direct cpufreq path unrooted, so `DM_VK_UCLAMP_MIN` is now an experiment row (off by default, on = 1024, restart to apply, covering replay/completion/recorder, cleared at serious thermal state until cooled), with CPU frequencies logged every 300 presents as `[perf] cpu_clock`. Defaults, saved settings, the docked profile and resolution/shadow recovery are unchanged. On-device effects have not been measured yet.

## 1.9.19 변경 사항

- **mapped latch 겹치기 체인** — 1.9.18 실기 로그(cap40, FG 끔, NPU 켬)에서 head 11423개를 평가하고도 slice가 0이었습니다. latch 바로 뒤 구간은 동기화 지점 사이의 작업만 담아 최대 46 ops/1296 bytes로 tiny 임계값(64 ops/4KiB) 아래였고, 실제 인코딩 작업은 같은 job의 뒤쪽 구간에 있었습니다. 이제 후보는 이벤트 대기를 건너 이어지는 같은 job의 연속 구간 체인이며, tiny 판정은 체인 합계로 합니다. signal/update/copy 앞에서는 멈추고 절대 미리 인코딩하거나 건너뛰지 않으며, fence/sync 노드와 job 끝에서도 멈춥니다. 들고 있는 chunk는 체인이 건넌 대기가 모두 순서대로 지난 뒤에만 제출됩니다. 안전 가드와 기본 꺼짐은 그대로이고, `latch_spec` 로그에 체인 수·구간 수와 중단 사유별 카운터가 추가됐습니다.
- **동적 GPU 클럭 게이트 수정** — 1.9.18 로그에서는 클럭 유지/터보가 모두 꺼진 상태로 게이트만 열려 실제로 적용된 것이 없었고, 닫힘 조건(표시 간격 p90 ≤1.00)이 주사율 양자화 때문에 가벼운 장면에서도 성립하지 않아 한 번도 닫히지 않았습니다. 이제 가벼운 구간에서는 닫히고, 해상도가 상한 아래라는 이유만으로 열리지 않으며, 실제로 적용 중인지(`applied`)를 게이트 열림과 분리해 로그에 남깁니다. 옵션 문구에도 클럭 유지나 터보를 함께 켜야 함을 명시했습니다.
- **실험 옵션 정리** — 효과 없는 항목 4개를 제거했습니다: NPU 출력 device-local 복사(측정 시 약 14% 느림), 동적 그림자 품질(실시간 효과 경로 없음·이득 미측정), GPU 전력 제어 끄기/터보(클럭 유지와 중복·기기 전체 설정), 가변 해상도 하한(이득 미측정). 저장된 선택이 있어도 깨지지 않고 기본값이 적용되며, env.txt로는 여전히 켜서 재측정할 수 있습니다. 남은 항목은 측정 이득이 있거나 기본 켜짐이거나 테스트가 진행 중인 것들입니다.
- **프리셋 문구** — FG 60 요약에 원본 30 FPS 유지가 전제이며 무거운 장면에서는 밀릴 수 있음을 명시했습니다. 로그에는 SGSR 구간이 없어 업스케일러 간 우위는 표기하지 않았습니다.
- **FG 실험 옵션 게이트/문구** — 이전 세션(cap30, FG 켬)에서 FG 실험 3종이 켜졌지만 전부 발동 0이었습니다. odd-grid/rebase는 홀수 홀드(cap40) 전용이라 cap30에서는 구조적으로 발동할 수 없고, quality는 균일도가 임계값과 멀어 발동하지 않았습니다. 대조군이 없어 효과는 평가할 수 없습니다. 이제 quality는 홀수 홀드(cap40)에서는 판단하지 않아 구조적으로 낮은 균일도 때문에 3초 중단이 반복되지 않으며, 각 옵션 문구에 테스트할 cap을 명시했습니다(odd/rebase는 cap40+FG, quality는 cap30+FG).

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 기본값과 독 모드 프로필, 해상도·그림자 회복은 바뀌지 않습니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.19** chains the mapped-latch overlap candidate: the 1.9.18 device log (cap 40, FG off, NPU on) judged 11423 heads and sliced none, because the segment right behind a latch holds only the work between two synchronisation points -- at most 46 ops / 1296 bytes, under the tiny rule every time -- while the frame's real encoding sits in later segments of the same job. The candidate is now a chain of consecutive segments across event waits, judged by its total, stopping before a signal/update/copy (never encoded early, never jumped over), a fence or sync node, or the job's end, and the held chunk submits only once every crossed wait has passed in order. Guards and the off-by-default experiment are unchanged; `latch_spec` gains chain counts and stop reasons. The dynamic GPU clock gate now closes in light scenes (its shown condition could never hold under refresh quantisation), no longer opens for below-ceiling resolution alone, and logs `applied` apart from gate opens, since the 1.9.18 log opened it with the floor and turbo both off and applied nothing; its row now says to turn the floor or turbo on too. The FG quality gate no longer judges odd holds (40 fps at 120 Hz), where gaps are uneven by construction and it would pause generation repeatedly; the FG experiment rows name the cap to test each at (odd/rebase at cap 40 with FG, quality at cap 30 with FG), after a session where all three were on at cap 30 and none fired. Defaults, saved settings, the docked profile and resolution/shadow recovery are unchanged. On-device effects have not been measured yet.

## 1.9.18 변경 사항

- **mapped latch 겹치기 후보 선정 수정** — tiny 임계값(64 ops/4KiB)은 정확했지만, 첫 번째 mapped head 뒤 구간만 평가해 그 사소한 구간(<0.05ms)만 보고 큰 인코딩 작업은 평가조차 하지 않았습니다. 이제 park 에피소드 단위로 타이머를 재고 모든 head를 평가해 worth한 것 중 가장 큰 구간을 고르며, 실제로 runnable해지는 job만 quiet 타이머를 리셋합니다. 거부 op(signal/update/copy) 앞부분이 임계값을 넘으면 그 앞부분만 미리 인코딩하고 거부 op 직전에서 resume합니다. 거부 op 자체는 절대 미리 인코딩하지 않습니다. 안전 가드(park 1ms quiet, 4ms 예산, 프레임당 1 slice, held chunk 미제출, soft 3연속 시 1초 cooldown, hard 시 세션 off, 기본 꺼짐)는 그대로이고, `latch_spec` 로그에 후보 최대 ops/bytes, 평가 head 수, prefix 건수가 추가됐습니다.
- **동적 GPU 클럭 실험 옵션** — 새 `DM_VK_GPU_CLOCK_DYN=1`(기본 꺼짐, 재시작 적용). 이미 켜 둔 GPU 클럭 유지/터보를 부하일 때만 적용하는 게이트로, 30프레임 윈도우 p90으로 판단해 지속 부하에서 켜지고 부하가 풀리면 꺼지며, 발열 단계 serious 이상에서는 강제 해제됩니다. AutoTDP와 함께 쓰면 무시됩니다. 게이트가 열려 있는 동안 발열·전력 리스크는 그대로 적용됩니다.

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 기본값과 독 모드 프로필, 해상도·그림자 회복은 바뀌지 않습니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.18** fixes which continuation the mapped-latch overlap judges: the tiny threshold (64 ops / 4 KiB) was right, but only the first mapped head's segment was ever evaluated, and that segment is trivial (under 0.05 ms), so the large encoding work behind another head was never even judged. The park is now timed as an episode, every head is evaluated and the largest worth continuation is sliced, only work that actually becomes runnable restarts the quiet timer, and a clean prefix before a refused op (signal/update/copy, never encoded early) is sliced up to that op and resumed exactly there. The safety guards (1 ms quiet park, 4 ms budget, one slice a frame, the held chunk unsubmitted, a 1 s cooldown after three soft ends, a hard end off for the session, off by default) are unchanged, and the `latch_spec` log gains the largest candidate's ops/bytes, heads judged and prefix slices. A new dynamic GPU clock experiment (`DM_VK_GPU_CLOCK_DYN=1`, off by default, restart to apply) gates the already-enabled clock floor/turbo to sustained GPU load judged on a 30-frame p90 window, clearing when it eases and forced off at serious thermal state; AutoTDP ignores it, and the heat/power risk applies in full while the gate is open. Defaults, saved settings, the docked profile and resolution/shadow recovery are unchanged. On-device effects have not been measured yet.

## 1.9.17 변경 사항

- **mapped latch 겹치기 가드 수정** — 1.9.16 로그에서는 가벼운 장면의 작은 구간에서 한 번 시도한 뒤 가드가 세션 내내 꺼져, 정작 무거운 장면은 측정되지 않았습니다. 이제 새 작업 없이 대기가 이어지고 다음 구간이 너무 작지 않을 때만 시도하고, 다른 작업·present가 먼저 가야 하면 잠시 쉬었다가 다시 시도합니다. 들고 있는 작업을 실제로 제출하거나 외부에서 읽을 때만 세션 동안 꺼집니다. 종료 사유는 로그에 분리해 남습니다.
- **NPU 출력 device-local 복사** — Y700에서 오히려 느려진 것으로 측정돼(out-part 1207→1382µs, 약 14% 악화) 옵션 문구에 명시했습니다. 기본은 꺼짐 그대로입니다.
- **GPU 클럭 유지/터보** — 한 세션에서 소폭 개선이 보였지만 세션 간 편차 안쪽이고 발열·전력은 측정되지 않아, 기본값 승격 없이 실험 옵션으로 유지하고 문구에 적었습니다.
- **계측** — `header_writes`가 실제로 다시 쓴 헤더 수만 세도록 고쳤습니다. 이전에는 검토한 헤더 전체를 세어 descriptor 쓰기처럼 보였습니다.

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 기본값과 독 모드 프로필, 해상도·그림자 회복은 바뀌지 않습니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.17** reworks the mapped-latch speculative encoding guard: in the 1.9.16 log its only slice ran on a trivial continuation in a light scene, was forced out, and the guard disabled it for the session before the heavy scene was measured. A slice now starts only after the park holds with no new work queued and the continuation is not tiny; other work or a present going first only pauses it for a cooldown and it retries, and only a commit or external read over the held work disables it for the session, with the end reason logged apart. The NPU output device-local copy measured slower on the Y700 (out-part 1207 to 1382 us) and its row now says so; GPU clock floor and turbo suggested a small gain in one session, inside session variance with heat and power unmeasured, so both stay experiments with defaults unchanged. `header_writes` now counts headers actually rewritten instead of every header considered. Defaults, saved settings, the docked profile and resolution/shadow recovery are unchanged. On-device effects have not been measured yet.

## 1.9.16 변경 사항

- **실험 옵션** — 리스크가 큰 시도를 런처 설정의 **실험 옵션** 섹션으로 정리했습니다. mapped latch 겹치기(투기 인코딩), NPU 출력 device-local 복사, 가변 해상도 하한 420/360, 동적 그림자, GPU 클럭 유지/터보, FG 실험 3종, 점진적 텍스처 로딩이 기본 꺼짐(기존 기본값 유지 항목은 문구에 명시)으로 들어갔고, 각 행에 기대효과와 리스크를 적었습니다.
- **mapped latch 투기 인코딩** — 실험 옵션으로 켜면 mapped 워드 대기 중에 다음 구간 일부를 미리 인코딩합니다. 제출과 이벤트 순서는 그대로이고, 가드에 걸리면 세션 동안 자동으로 꺼집니다. 게스트 메모리를 미리 읽는 리스크가 있어 기본은 꺼져 있습니다.
- **GPU 클럭 열 가드** — `DM_VK_GPU_FLOOR_THERMAL`로 발열 단계 이상에서 클럭 유지/터보를 강제 해제하고 식으면 복귀합니다. 기본은 꺼져 있습니다.

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 기본값과 독 모드 프로필은 바뀌지 않습니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.16** gathers the risky attempts into a launcher **Experiments** section, off by default (rows that keep an existing default say so), each with its expected gain and risk in the description: mapped-latch speculative encoding (new, guarded, auto-disables for the session if a guard trips), NPU output device-local copy, 420/360 variable-resolution floors, dynamic shadows, GPU clock floor/turbo, three FG experiments and progressive texture loading. A GPU clock thermal guard (`DM_VK_GPU_FLOOR_THERMAL`) is included, off by default. Defaults, saved settings and the docked profile are unchanged. On-device effects have not been measured yet.

## 1.9.15 변경 사항

- **권장 설정 프리셋** — 부드러움(권장)이 720p 상한, 40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU 켜기, 가변 해상도 켜기, 그림자 낮음으로 바뀌었습니다. 화질은 같은 조합에서 상한만 810p입니다. 게임 기본 업스케일링은 NPU를 켰을 때와 껐을 때가 확실히 다릅니다.
- **replay 세트 재사용** — 해당 기기(Adreno 830 + 퀄컴 드라이버)에서 descriptor 세트 재사용 경로가 기본으로 켜집니다. `env.txt`의 `DM_VK_SET_REUSE=0`으로 끌 수 있고, 첫 실행에서는 파이프라인 캐시가 한 번 다시 만들어집니다.
- **NPU 출력 복사 실험** — `DM_VK_NPU_OUT_DL=1`로 켜는 실험 경로입니다. 기본은 꺼져 있습니다.
- **계측** — 정상 구간 `draw_phases` 윈도우 요약과 NPU 버퍼 메모리 타입 로그가 추가됐습니다. 동작 변경은 없습니다.

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 기본값과 독 모드 프로필은 바뀌지 않습니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.15** makes the Smooth (recommended) preset the 720p ceiling, 40 fps cap, frame generation off, the game's own upscaler with the NPU on, variable resolution on and low shadows; Quality is the same with an 810p ceiling. The game's own upscaling differs clearly with the NPU on versus off. Descriptor set reuse now defaults on for the Adreno 830 with the Qualcomm driver (`DM_VK_SET_REUSE=0` in env.txt turns it off; the pipeline cache rebuilds once). An opt-in NPU output copy experiment (`DM_VK_NPU_OUT_DL=1`, off by default) and log-only instrumentation (steady-window `draw_phases` summaries, NPU buffer memory types) are included. Defaults, saved settings and the docked profile are unchanged. On-device effects have not been measured yet.

## 1.9.14 변경 사항

- **40 FPS 제한에서 워커 코어 확장** — 게스트 워커 스레드에 빠른 코어를 추가로 허용하는 적응형 시험이 30 FPS 제한 전용이라, 40 FPS 제한에서 프레임의 3분의 1이 한 주사율(33.3ms) 밀리는데도 발동하지 않았습니다. 이제 40 제한에서도 같은 시험(쌍 비교·쿨다운·열 게이트 유지)이 돌고, 느린 프레임 판정도 제한 기준(홀드의 9/8, 40 제한에서는 28.1ms)으로 셉니다. 고성능 CPU 코어 스위치가 마스터 게이트인 점은 그대로이고, `env.txt`에 `DM_WORKER_EXTRA_40=0`을 넣으면 이전처럼 30 제한에서만 돕니다.
- **NPU 분할 밸런스** — GPU 2.0ms 대 NPU 1.5ms로 GPU가 병목인데도 분할(20/4행)이 상한에 막혀 고정돼 있었습니다. 상한을 한 행 넓히고(GPU 행 기준 base+3) 이동 투표 임계를 500µs에서 200µs로 낮췄습니다. 윈도우 4분의 3 투표 가드는 그대로입니다.
- **엔진 수정 정책 정정** — LOD·식생·파티클 감소는 금지 사항이 아닙니다. 기본값은 게임 원본 그대로이고, 게임플레이·세이브가 변하지 않으며 드로우/액터 거리를 건드리지 않는 범위에서 기본 꺼짐 opt-in 설정으로만 허용됩니다. LOD 사이트 주소가 저장소에 없어 이번 버전에서는 구현하지 않고 후보로 문서화했습니다.

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 기본값과 독 모드 프로필은 바뀌지 않습니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.14** lets the adaptive guest-worker extra-core trial run at the 40 fps cap, where it was locked to the 30 cap while a third of frames slipped one refresh (33.3 ms against a 25 ms hold): the same trial, pair comparison, cooldown and thermal gates apply, slow frames are now counted against the cap's hold (9/8 of it, 28.1 ms at 40), the fast-cores switch stays the master gate, and `DM_WORKER_EXTRA_40=0` in env.txt restores the 30-cap-only behaviour. The NPU row balance can move one row further (base+3) and votes at 200 us of GPU excess instead of 500, so the measured 20/4 split (GPU 2.0 ms, HTP 1.5 ms) is no longer pinned at the bound; the 3/4-of-window vote guard is unchanged. The engine-modification policy is corrected: LOD, vegetation and particle reductions are not banned -- the game as made is the default, and they may exist only as off-by-default opt-ins that leave gameplay, saves and draw/actor distance untouched; no LOD site address is in the repository, so that opt-in is documented as a candidate, not implemented. Defaults, saved settings and the docked profile are unchanged. On-device effects have not been measured yet.

## 1.9.13 변경 사항

- **성능 프리셋** — 런처 설정 맨 위에서 **부드러움**(40 FPS 제한, 프레임 생성 끄기, Snapdragon GSR, 720p 상한), **FG 60**(30 FPS 제한, 프레임 생성 2배+원본 30 FPS 우선, Snapdragon GSR, 630p 상한), **화질**(40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU, 720p 상한) 중 하나를 한 번에 적용합니다. 공통으로 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본이 함께 설정됩니다. 무거운 장면 로그에서 FG60은 표시 간격 상대 지터 CV 0.34에 원본 26.6 FPS, 40 FPS 제한+프레임 생성 끄기는 CV 0.15에 원본 33.3 FPS였습니다.
- **확인·백업·복원** — 적용 전에 바뀌는 설정과 바꿀 수 없는 설정(`env.txt` 지정, NPU 런타임 없음 등)을 먼저 보여 주고, 기존 설정을 백업해 **이전 설정으로 복원**할 수 있습니다. 프리셋은 휴대 모드용이라 독 모드에서는 비활성화되고 독 해상도는 바뀌지 않습니다. 기본값과 기존 저장 설정은 그대로입니다.
- **엔진 수정 가능성 문서** — 게스트 패치 구조와 가능한 레버를 [docs/engine-modifications.md](docs/engine-modifications.md)에 정리했습니다. LOD·식생·파티클 감소를 금지로 적은 부분은 1.9.14에서 정정했습니다(기본값은 원본 그대로, 기본 꺼짐 opt-in만 허용).

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 프리셋 조합의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.13** adds one-tap performance presets at the top of the launcher settings: **Smooth** (40 fps cap, frame generation off, Snapdragon GSR, 720-row ceiling), **FG 60** (30 fps cap, 2x generation with Prioritize 30, GSR, 630-row ceiling) and **Quality** (40 fps cap, generation off, the game's own upscaler on the NPU, 720-row ceiling), all with variable resolution on, low shadows, fast CPU cores on and Original anti-aliasing. In the heavy-scene logs FG60 showed a relative shown-gap jitter of CV 0.34 at a 26.6 fps source, against CV 0.15 at 33.3 fps for the 40 cap without generation. Applying asks first, listing every change and every key it cannot change (fixed in `env.txt`, or no NPU runtime downloaded), and backs up the settings it overwrites for **Restore previous settings**; the presets are handheld only, disabled in docked mode, and never write docked mode's own resolution. Defaults and saved settings are kept. [docs/engine-modifications.md](docs/engine-modifications.md) records the guest patch structure; its reading of LOD, vegetation or particle reductions as out of policy was corrected in 1.9.14 (the game as made is the default, off-by-default opt-ins only). The presets as combinations have not been measured on a device yet.

## 1.9.12 변경 사항

- **전환 히치 분할** — 메모리 풀 배치를 틱 예산 안에서 8청크(16MB) 단위로 나눠 배치합니다. 1.9.11 로그에서 한 풀의 100청크 이상 배치가 76~99ms 한 번에 몰려 전환 히치 최대치가 그대로였기 때문입니다. 남은 청크는 다음 틱에서 이어 배치하고, 오래 미뤄진 나머지는 두 배 단위로 배치해 약 200ms 안에 끝나며, 미리 준비된 버퍼와 정확히 맞는 배치는 쪼개지 않습니다. 첫 풀 배치도 같은 규칙이라 첫 부하가 분산됩니다. `DM_VK_POOL_TICK_BUDGET=0`으로 이전처럼 한 번에 배치합니다.
- **페이스 슬랙 차용 유지** — 차용한 프레임이 오지 않아 시험이 만료돼도 나쁜 증거가 없으면 2초 중단으로 빠지지 않고 시험을 갱신합니다. 무거운 구간에서는 페이싱 수면이 2ms 이하라 차용이 발동하지 못하고, 그 만료 중단 때문에 수면이 돌아온 뒤에도 막히던 역상관을 끊기 위해서입니다(한 세션에서는 시험 50회가 전부 중단으로 끝났습니다). 균일도가 나빠지는 채점 중단은 그대로이고, 표시 시각과 입력 지연은 변하지 않습니다. `DM_VK_PACE_BORROW_BACKOFF=1`로 이전 판정으로 돌릴 수 있습니다.
- **해상도 회복 진동 댐핑** — 한 번 실패한 단계(예: 576p)로 다시 오를 때는 적합 윈도우 세 번과 더 엄격한 투영(적합선의 95%)을 요구해 540p↔576p 왕복을 줄입니다. 재시도 경로는 그대로라 회복이 막히지는 않고 늦춰질 뿐이며, 가벼워진 장면에서는 상한까지 다시 오릅니다. `DM_RENDER_DAMP=0`으로 이전 판정으로 돌릴 수 있습니다.
- **프레젠트 스윕 예산** — 만료된 스페어 메모리 해제와 덮어써진 이미지 정리를 프레젠트당 상한 안에서 나눠 처리해 장면 전환 때 한 프레젠트에 몰리지 않게 했습니다. 메모리 압박 시에는 상한 없이 즉시 해제합니다. `DM_VK_PRESENT_SWEEP_BUDGET=0`으로 이전처럼 한 번에 처리합니다.

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.12** spreads the transition work the 1.9.11 logs still stacked into single frames: a wanted pool run now places in 8-chunk slices inside the 6 ms tick budget (one run of 100+ chunks placed in 76-99 ms before; a remainder deferred 64 ms gets a double slice so it still lands in about 200 ms, a run a prepared buffer matches exactly places whole, and the first pool's placement splits the same way, spreading the first load; `DM_VK_POOL_TICK_BUDGET=0` restores whole runs). A pace-borrow trial that expires with no bad evidence renews instead of backing off for 2 s, and guarded states lend nothing without killing the trial: in the heavy stretch the pace sleep stayed at or under 2 ms so no borrowed original arrived, the expiry backoff then blocked the borrow when the sleep returned (one session: 50 trials, all backoff), while borrowed gaps scored 97-100 % good; crowding still backs off, show times and input latency are unchanged, and `DM_VK_PACE_BORROW_BACKOFF=1` restores the old expiry. Climbing back to a level that failed is damped (three fit windows and a projection inside 95 % of the fit line, so 540 and 576 rows stop trading places; the retry path still tries the level and a lighter scene still climbs to the ceiling; `DM_RENDER_DAMP=0` restores the undamped climb). The present sweep caps expired-spare frees and overwritten-image marks a present, pressure excepted (`DM_VK_PRESENT_SWEEP_BUDGET=0` restores the unbounded sweep). Existing settings are kept. On-device effects have not been measured yet.

## 1.9.11 변경 사항

- **가변 해상도 회복 수정(긴급)** — 1.9.10에서 해상도가 360p까지 내려간 뒤 GPU 여유가 있어도 다시 올라오지 않던 문제를 고쳤습니다. 원인은 표시 시간(shown) 판정이 상승을 막은 것으로, GPU가 목표 안에 들어와도 표시 간격이 한 주사율 밀리는 판정이 이어지면 상승 카운터가 계속 초기화됐습니다. 이제 상승은 GPU 판정으로 결정하고, 해상도를 내려도 풀리지 않는 밀림은 원래 해상도로 되돌리며, 목표 안쪽 구간에 오래 머물면 한 단계 상승을 다시 시도합니다. 기본 하한은 480p로 돌아왔고, 420p·360p는 `env.txt`에 `DM_RENDER_FLOOR=420` 또는 `360`을 넣을 때만 씁니다.
- **페이스 슬랙 차용 발동 완화** — 원본 프레임이 한 번만 늦어도 차용을 시작합니다(이전: 최근 네 프레임 중 두 번). 표시 시각과 입력 지연은 그대로이고, 균일도가 나빠지면 중단하는 채점과 3ms 상한은 유지됩니다. `DM_VK_PACE_BORROW_LEASE=4`로 이전 판정, `DM_VK_PACE_BORROW=0`으로 끄기가 됩니다.
- **전환 히치 완화** — 메모리 풀 작업이 한 틱에 몰리지 않도록 틱당 6ms 예산을 두고 나머지는 다음 틱으로 넘깁니다(최대 16ms까지만 미룸). `DM_VK_POOL_TICK_BUDGET=0`으로 끌 수 있습니다.
- **동적 그림자(선택)** — `env.txt`에 `DM_SHADOW_DYNAMIC=1`을 넣으면 고른 그림자 단계가 상한이 되어, 가변 해상도가 상한 아래로 내려간 동안 그림자 단계를 낮추고 돌아오면 복원합니다. 기본값은 꺼짐입니다(기본 그림자 낮음에서는 변화가 없고, 게임이 그림자 단계를 시작 시점에 읽어 실시간 효과는 아직 확인하지 못했습니다).

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.11** fixes variable resolution never climbing back: in the 1.9.10 logs it sat at 360 rows for about 170 s with the GPU at 21-26 ms of a 33.3 ms hold, because shown-time slips kept resetting the climb count. The climb is now judged on the GPU window, a step down that frees nothing is undone even where shown time is severe, and a level held inside the hold is retried upwards after about 30 s. The default floor is 480p again; 420/360 rows are opt-in with `DM_RENDER_FLOOR=420` or `360` in env.txt. One late original now earns a pace-borrow trial (was two in four; `DM_VK_PACE_BORROW_LEASE=4` restores it, show times and input latency unchanged), pool scan/place work is budgeted to 6 ms a tick so a transition does not stack into one long tick (`DM_VK_POOL_TICK_BUDGET=0` turns it off), and `DM_SHADOW_DYNAMIC=1` optionally drops the chosen shadow tier while the resolution is below its ceiling and restores it at the ceiling (off by default; the preset's low tier is already the floor and the game reads the tier at its start, so the live effect is unproven). Existing settings are kept. On-device effects have not been measured yet.

## 1.9.10 변경 사항

- **480p 아래 가변 해상도** — 가변 해상도가 게임 자체의 최소 단계인 480p에서 멈추지 않고 420p·360p까지 내려갈 수 있습니다. 심각하게 밀리는 윈도우에서는 바로, 480p에서 목표를 넘는 윈도우가 세 번 이어져도 420p로 내려가고, 360p는 심각하게 밀릴 때만 갑니다. 여유가 생기면 다시 올라옵니다. 런처의 가변 해상도 설명도 최소 360p로 표시됩니다. `env.txt`에 `DM_RENDER_FLOOR=480`을 넣으면 이전처럼 480p에서 멈춥니다. 독 모드는 영향이 없습니다.
- **페이스 슬랙 차용 발동 완화** — 원본 프레임이 한 주사율 늦는 패턴이 최근 네 프레임 중 두 번이면(이전: 세 프레임 중 두 번) 차용을 시작합니다. 1.9.9 로그에서 발동한 경우의 균일도는 좋았지만 밀리는 구간에서 발동하지 못한 비율이 가장 컸기 때문입니다. 균일도가 나빠지면 중단하는 채점과 3ms 상한, 수면 2ms 이하는 빌리지 않는 규칙은 그대로이고, `DM_VK_PACE_BORROW_LEASE=3`으로 이전 판정으로 돌릴 수 있습니다.

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 가변 해상도를 켠 사용자에게는 새 하한이 닿습니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.10** lets the variable resolution step below the game's own 480-row floor, to 420 and 360 rows: a severe window goes there at once, three over windows in a row at 480 cross to 420, and 360 takes a severe window; it climbs back when the frame fits. The launcher's variable-resolution note now names the 360p floor, `DM_RENDER_FLOOR=480` in env.txt stops at the game's floor again, and docked mode is untouched. A pace-borrow lease now needs two late originals in the last four (was three): where it fired in the 1.9.9 logs its borrowed gaps were 92-99 % good, but no_lease was still the first reason a slipping stretch borrowed nothing. The evenness scoring and backoff, the 3 ms cap and the 2 ms sleep floor are unchanged, and `DM_VK_PACE_BORROW_LEASE=3` restores the narrower pattern. Existing settings are kept. On-device effects have not been measured yet.

## 1.9.9 변경 사항

- **페이스 슬랙 차용 일반화** — 원본 프레임이 한 주사율 늦게 표시되는 패턴이 반복되면(프레임 생성 켜짐·꺼짐, 홀수 홀드 포함), 리플레이의 페이싱 수면에서 최대 3ms를 빌려 다음 프레임 작업을 일찍 시작합니다. 표시 시각(show_at)과 명목 그리드는 그대로라 입력 지연은 변하지 않고, 수면이 2ms 이하면 빌리지 않습니다. 균일도가 나빠지면 채점에서 걸러 2초간 중단합니다. `DM_VK_PACE_BORROW=0`으로 끄고, `DM_VK_PACE_BORROW_MS`로 상한을 낮출 수 있습니다.
- **체인 계측** — 300프레임마다 `chain_window` 로그에 페이스 수면 분포, 기상 시 큐 깊이, 기상→퍼블리시 소요, 표시 여유(ready margin), 차용 미발동 사유, mapped park 위치가 남습니다. `scripts/analyze-log.py`가 요약합니다.

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 기본값 변경은 없습니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.9** generalises pace-slack borrowing: when originals repeatedly land a refresh late -- generation on or off, odd holds included -- the replay starts the next frame's work up to 3 ms earlier inside its existing pacing sleep. The nominal grid and show_at are untouched, so input latency does not change; a sleep of 2 ms or less lends nothing, and a trial whose borrowed gaps crowd their predecessors backs off for 2 s (`DM_VK_PACE_BORROW=0` turns it off, `DM_VK_PACE_BORROW_MS` only lowers the cap). A `chain_window` log line every 300 presents records the sleep distribution, queue depth at wake, wake-to-publish time, ready margin, borrow/no-borrow reasons and the mapped parks' position in the frame; `scripts/analyze-log.py` summarises it. Existing settings are kept and no defaults change. On-device effects have not been measured yet.

## 1.9.8 변경 사항

- **유휴 윈도우 상승 억제** — 로딩·유휴 구간(GPU 시간이 목표의 25% 미만)의 판정이 가변 해상도를 끌어올리지 않습니다. 그런 윈도우가 여섯 번 이어져야 한 단계 오르므로, 로딩 중에 480p에서 630p까지 올라갔다가 무거운 장면 재진입에서 다시 내려오던 구간이 줄어듭니다. `DM_RENDER_IDLE_GUARD=0`으로 이전 동작으로 돌릴 수 있습니다.
- **비례 하강** — 심각하게 밀리는 윈도우에서는 초과 비율에 맞는 단계까지 한 번에 내립니다(예: 목표의 1.5배면 630p에서 480p로 바로). 건너뛴 단계는 대기 시간이 두 배로 늘지 않습니다. `DM_RENDER_PROP_DOWN=0`으로 이전 한·두 단계 하강으로 돌릴 수 있습니다.
- **프레임 생성 홀드 복귀 완화** — 원본 프레임이 회복되고 GPU가 31ms 아래면 두 윈도우 뒤 프레임 생성을 재개합니다. 오래 걸리는 홀드는 상한(20 윈도우)에서 끝나고, 홀드·복귀 사유와 카운터가 로그에 남습니다. `DM_VK_FG_HOLD_RELAX=0`으로 이전 판정으로 돌릴 수 있습니다.
- **HUD 한 줄 요약** — 프레임 생성 시 `제출`·`출력`·`균일` 세 줄 대신 `30→60 · 균일 92%`처럼 원본→표시 속도와 균일도를 한 줄로 표시합니다. 생성이 멈춘 구간은 `30→30`으로 보입니다.

기존 설정과 게임 준비 데이터는 그대로 사용합니다. 가변 해상도나 프레임 생성을 끈 사용자에게는 위 판정 변경이 닿지 않습니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.8** stops load and idle windows (GPU p90 under 25 % of the hold) from climbing the variable resolution back up: six such windows in a row step up one level, so a loading screen no longer lifts 480p to the 630p ceiling just before a heavy scene re-enters (`DM_RENDER_IDLE_GUARD=0` restores the old climb). A severe window now steps down to the level its excess asks for in one window (at 1.5 of the hold, 630p straight to the 480p floor), and levels a jump skips do not double their wait (`DM_RENDER_PROP_DOWN=0` restores one-or-two steps). Frame generation resumes after two windows once the source has recovered with the GPU under 31 ms, no adaptive hold runs past 20 windows, and hold/resume reasons and counters are logged (`DM_VK_FG_HOLD_RELAX=0` restores the old test). The HUD shows generation as one line, "30→60 · EVEN 92%", instead of SENT, OUT and EVEN rows; a held generation reads "30→30". Existing settings are kept, and the rule changes reach only players with variable resolution or generation on. On-device effects have not been measured yet.

## 1.9.7 변경 사항

- **가변 해상도 토글** — 해상도 선택에 있던 **가변(Dynamic)** 을 없애고, 런처와 사이드 메뉴에 별도 **가변 해상도** 토글(기본 켜짐, 휴대 모드에서만)을 뒀습니다. 고른 해상도가 상한이 되어 부하가 계속 높으면 최소 480p까지 낮추고 여유가 생기면 다시 올립니다. 기존에 가변을 골랐던 설정은 810p 상한+켜짐으로 자동 전환됩니다. 독 모드에서는 토글이 숨겨지고 무시됩니다.
- **판정 수정** — GPU 시간만 보던 판정에 실제 표시 시간(shown)을 함께 봅니다. GPU가 목표의 90~100% 구간이라 프레임이 밀려도 안 내려가던 경우, 표시 시간이 목표를 넘고 GPU가 그 대부분이면 한 단계 내립니다. 반대로 CPU가 원인인 밀림에서는 내리지 않습니다.
- **메시 바운드 가드 완화** — 해상도를 내려도 1ms 미만이 풀리는 장면에서 원래 해상도로 되돌리고 20~160초간 하강을 막던 가드를 고쳤습니다. 심각하게 밀리는 구간에서는 되돌리지 않고 더 내리며, 하강 금지는 5초에서 최대 20초로 줄고, 가드에 막힌 판정은 로그에 남습니다.
- **반응 속도** — 100ms 히치 한 번에 판정 윈도우 전체를 버리던 것을 그 샘플만 제외하게 했고, 윈도우는 시간 기준으로 일찍 판정합니다(15fps에서 판정까지 약 2.8초 → 약 1.3초). 두 단계 점프 시 건너뛴 단계도 대기 시간이 걸립니다.

기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.7** turns the dynamic resolution into its own **Variable resolution** toggle (launcher and side menu, on by default, handheld only): the chosen size is a ceiling the rule steps below, to a 480p floor, under sustained load and back up to when it fits; a saved Dynamic choice migrates to an 810p ceiling with the toggle on, and docked mode hides and ignores the toggle. The rule now judges the shown time beside the GPU's, so frames slipping a refresh in the GPU's 90-100 % dead band step down (a CPU-bound slip does not); a step that frees under 1 ms no longer returns to a worse size while severe, its down-ban is 5 s doubling to 20 s (was 20 to 160), and guard-blocked windows are logged. A hitch loses only its sample, windows judge early by time (about 1.3 s at 15 fps, was 2.8 s), and a two-level jump leaves the skipped level waiting too. On-device effects have not been measured yet.

## 1.9.6 변경 사항

- **독 모드 해상도 기본값 수정** — 독 모드에서 저장한 선택이 없으면 휴대 모드 프리셋의 630p가 독 기본값 864p를 덮던 문제를 고쳤습니다.
- **프레임 생성 기본값 가드** — 저장한 선택이 없을 때, 30 FPS 제한이면서 주사율이 30으로 짝수 번 나눠떨어지는 화면(60·120·240Hz)에서만 프리셋의 프레임 생성이 기본으로 켜집니다. 90·144·165Hz나 다른 상한에서는 꺼진 채 시작합니다. 직접 저장한 선택은 그대로 유지됩니다.
- **동적 해상도 폴백(선택)** — `env.txt`에 `DM_RENDER_FALLBACK=1`을 넣으면 고정 해상도가 상한이 되어, GPU 시간이 상한을 계속 넘을 때 630p에서 576·540p, 최소 480p까지 단계적으로 낮추고 여유가 생기면 다시 올립니다. 기본값은 꺼짐이고 실기 효과는 아직 측정하지 않았습니다.
- **계측 보강** — `fps_cap` 로그에 그림자 티어, 원본 30 FPS 우선, 고성능 코어, GPU 클럭 유지, 현재 3D 해상도가 함께 남습니다. `gpu_mhz`는 `clock_mhz`를 읽을 수 없을 때 `gpuclk`나 `devfreq/cur_freq`에서 읽고 출처를 한 번 로그에 남깁니다.
- **표시 진단 수정** — 홀수 슬롯 쌍 뒤에 오는 짝수 쌍에서 원본 위치가 밀릴 수 있던 문제, `EVEN` 비율이 긴 세션에서 넘치거나 상한 변경 전 간격과 섞이던 문제를 고쳤습니다. NPU 샘플 거부 판정은 입력·출력 파트 계측 이전 구간으로 되돌렸습니다.

기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다. 30 FPS 고정을 위한 수치 근거와 우선순위는 [30fps 로드맵](docs/30fps-roadmap.md)에 있습니다.

Version **1.9.6** fixes the docked 3D resolution default (the handheld preset's 630p no longer overwrites docked mode's own 864p), keeps the preset's frame-generation default off unless the cap is 30 fps on a refresh 30 divides an even number of times, and adds an opt-in dynamic-resolution fallback (`DM_RENDER_FALLBACK=1` in `env.txt`, off by default): a fixed size becomes a ceiling the Dynamic rule steps below (630 → 576/540, floor 480) under sustained GPU load and back up to when it fits. The `fps_cap` log line now names the shadow tier, Prioritize 30, fast cores, the GPU clock floor and the render rows in effect, and `gpu_mhz` falls back to `gpuclk`/`devfreq/cur_freq` where `clock_mhz` is refused. An even pair after an odd one no longer inherits the odd slot count, the EVEN share is capped to recent gaps and restarts on a cap change, and NPU sample rejection is back to the decision's own span. On-device effects have not been measured yet; see the [30 fps roadmap](docs/30fps-roadmap.md).

## 1.9.5 변경 사항

- **프레임 생성 표시 진단** — 컴포지터가 보고한 스캔아웃 수와, 표시 간격이 상한(프레임 생성 포함)이 약속한 간격의 반 리프레시 안에 든 비율(`even_pct`)을 로그와 HUD(`OUT`/`출력`, `EVEN`/`균일`, 기존 `SENT`/`제출` 옆)에 표시합니다. 제출 속도가 아니라 실제 표시를 봅니다.
- **홀수 슬롯 격자 스냅(선택)** — 40 FPS·120Hz처럼 한 원본이 홀수 리프레시를 차지하면 중간 프레임을 균등하게 놓을 수 없습니다. `DM_VK_FG_ODD_GRID=1`이면 중간 프레임을 표시 격자에 맞춰 놓고 원본을 명목 슬롯에 두며, `DM_VK_FG_REBASE=1`이면 늦은 쌍도 다음 격자로 재배치합니다. 기본값은 꺼짐이고 실기 효과는 아직 측정하지 않았습니다.
- **간격 품질 후퇴(선택)** — `DM_VK_FG_QUALITY=1`이면 표시 간격이 계속 불균등할 때 프레임 생성을 3초 쉬고 원본만 표시한 뒤 다시 시도합니다. 기본값은 꺼짐입니다.
- **신규 설치 기본값** — 위 권장 조합(630p, Snapdragon GSR, 프레임 생성·원본 30 FPS 우선 켜기, 그림자 낮음)이 새 플레이어 기본값입니다. 기존 저장 설정은 덮지 않습니다.
- **NPU·느린 프레임 계측** — `npu_split` 로그에 GPU 입력·출력 파트 시간(`in_us`/`out_us`)이 추가되고, `stage_pairs`가 상한 상대 버킷과 직렬 체인·pace 차용 shadow 카운터를 함께 셉니다. 기존 필드와 동작은 그대로입니다. 런처 NPU 안내에 속도 기준 문구를 추가했습니다.

기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다. 자세한 근거와 검증 방법은 [부드러움 리뷰](docs/smoothness-review.md)에 있습니다.

Version **1.9.5** counts compositor-reported scanouts and how many display gaps land within half a refresh of the interval the cap (with frame generation) promises (`even_pct` in the log; OUT and EVEN beside SENT on the HUD), so generation is judged by what was shown, not by submissions. `DM_VK_FG_ODD_GRID=1` snaps an odd hold's midpoint (40 fps at 120 Hz) onto the display grid with its original on the nominal slot, and `DM_VK_FG_REBASE=1` also rebases late pairs; `DM_VK_FG_QUALITY=1` pauses generation while gaps stay uneven. All three default off. A new player's defaults are now the smoothness preset above (630p, Snapdragon GSR, generation and Prioritize 30 on, low shadows); saved choices are kept. `npu_split` gains `in_us`/`out_us`, `stage_pairs` gains cap-relative, serial-chain and pace-borrow shadow buckets beside its existing fields, and the launcher's NPU note says GSR is usually faster for speed. On-device effects have not been measured yet; see the [smoothness review](docs/smoothness-review.md).

## 1.9.4 변경 사항

- **대형 텍스처 보관 유예** — 장기 보관 후보가 가용 메모리 기준(진입 2,304MiB·유지 2,176MiB)만으로 탈락하고 가용 메모리가 2,048MiB 이상이며 치명적 압박이 아니면, 축출을 최대 300프레임 연기하고 다시 평가합니다. 유예는 보관 한 번당 한 번만, 갱신 없이 적용되고 유예 중인 바이트도 최대 2개·합계 96MiB 한도에 포함됩니다. 가용 메모리가 2,048MiB 미만이거나 치명적 압박이면 즉시 축출합니다. 낮은 압박이 히스테리시스 구간에만 걸려 있고 가용 메모리가 2,304MiB 이상이면 가용 메모리 쪽을 우선합니다. `DM_VK_IMAGE_RETAIN_GRACE=0`으로 끌 수 있고, 축출 로그에 탈락 사유(`drop=`)가 남습니다.
- **느린 프레임 분류** — `stage_pairs` 로그가 게임·GPU뿐 아니라 호스트(재생·기록) CPU 기준으로도 느린 프레임을 나눠 셉니다. 기존 필드는 그대로이고, 호스트가 원인인 프레임이 더 이상 `neither`에 섞이지 않습니다.
- **로그 분석 도구** — `scripts/analyze-log.py`가 업스케일러·NPU 활동 델타, `npu_split`, 프레임 생성 케이던스·위상, 화면 표시(`display_fps`) 지표를 함께 요약합니다.
- **HUD 라벨** — 성공한 제출 속도를 표시하던 `OUT`/`출력` 라벨을 `SENT`/`제출`로 바꿨습니다. 패널 스캔아웃 속도가 아닙니다.

기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.4** defers eviction of a long-retention candidate that fails only the available-memory entry/keep test (2,304/2,176 MiB), for up to 300 presents and once per hold, while available memory stays at or above 2,048 MiB and pressure is not critical; deferred bytes still count toward the two-image, 96 MiB total, and below the floor eviction is immediate. Low pressure held only by its hysteresis band no longer blocks a hold when available memory is back at the entry line. `DM_VK_IMAGE_RETAIN_GRACE=0` restores the old thresholds, and eviction events now name the drop reason. `stage_pairs` also partitions slow frames by the host (replay/recorder) CPU stage, `scripts/analyze-log.py` summarises upscaler/NPU activity deltas, `npu_split`, frame-generation cadence/phase and display metrics, and the HUD's accepted-submission rate is labelled SENT instead of OUT. Existing settings and game preparation are kept. On-device effects have not been measured yet.

## 1.9.3 변경 사항

- **대형 GPU 텍스처 보관** — 메모리에 여유가 있는 16GB급 기기에서 장기 보관하는 텍스처 한 개의 상한을 48MiB에서 64MiB로 올렸습니다. 장면 전환 때마다 다시 만들어지던 56MiB급 배열 텍스처가 보관 후보가 될 수 있습니다. 최대 2개·합계 96MiB 한도와 메모리 압박 시 중단하는 조건은 그대로입니다.
- **히치 구간 기록** — 원본 프레임 간격이 40~100ms인 구간을 네 단계로 세어 약 30초마다 로그에 남깁니다. 30 FPS 고정에서 체감되는 작은 끊김이 얼마나 자주 오는지 확인할 수 있습니다.
- **로그 분석 도구** — 저장소의 `scripts/analyze-log.py`로 내보낸 로그의 히치 프레임, 텍스처·풀 작업, 대기 시간을 한 번에 요약할 수 있습니다.

기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.3** raises the per-image cap for long-retained costly GPU images from 48 MiB to 64 MiB on eligible devices (still at most two images, 96 MiB combined, and still stopped under memory pressure), so a 56 MiB-class array texture rebuilt at scene transitions can be retained. Logs now count source frame intervals in the 40-100 ms range, and `scripts/analyze-log.py` summarises exported logs by hitch frame. The update keeps existing game preparation and graphics settings. On-device effects have not been measured yet.

## 1.9.2 변경 사항

- **GPU 텍스처 재사용** — 메모리에 여유가 있는 16GB급 기기에서 업로드 비용이 큰 텍스처를 최대 2개, 합계 96MiB까지 더 오래 유지합니다. 같은 장소로 돌아왔을 때 원본이 그대로면 다시 올리는 작업을 줄일 수 있습니다. 메모리 압박이 생기면 추가 보관을 중단합니다.
- **Vulkan 디스크립터** — 버텍스·픽셀 셰이더에서 같은 형식의 연속된 바인딩을 묶어 갱신합니다. 상수 버퍼를 일부만 쓰는 경우에는 그 구간에 해당하는 저장 버퍼 정보만 비교합니다.
- **로그** — 대형 텍스처를 재사용했는지, 원본이 바뀌었는지, 해제 후 다시 만들었는지 구분합니다. 디스크립터 처리 시간은 버퍼·이미지 준비와 기록 단계로 나누고, 줄인 쓰기 항목 수도 표시합니다.

기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다. 이번 변경의 실기 효과는 아직 측정하지 않았습니다.

Version **1.9.2** keeps up to two costly GPU images (96 MiB combined) longer on eligible devices with enough free memory. It groups compatible consecutive Vulkan descriptor writes and limits storage row comparisons to the visible constant buffer range. Logs separate image reuse from reuploads and report write records saved. The update keeps existing game preparation and graphics settings.

## 1.9.1 변경 사항

- 큰 GPU 메모리 풀이 처음 사용될 때 인접한 영역을 확인합니다. 여유가 있으면 작업 스레드가 필요한 크기의 Android 하드웨어 버퍼를 먼저 할당합니다. 준비가 늦거나 예상과 다르면 기존 방식으로 처리합니다.
- 첫 화면이 뜨기 전에 가용 메모리를 확인합니다. 점진적 텍스처 로딩을 사용하면 여러 해상도가 들어 있는 대형 텍스처 두 개의 앞부분을 기존 메모리 한도 안에서 함께 준비합니다. 원본과 일치하는 데이터만 재사용합니다.
- 최근에 거의 쓰이지 않은 소형 텍스처 예측 읽기를 줄입니다. 실제로 요청한 데이터와 읽기 지연이 확인된 항목은 우선 처리합니다. 로그에서 준비에 걸린 시간과 재사용 여부를 확인할 수 있습니다.

**장면 전환 최적화**는 기본으로 켜집니다. 기존 **점진적 텍스처 로딩** 설정은 유지합니다. 두 옵션은 게임을 다시 시작하면 반영됩니다. 정식 1.9 위에 설치할 수 있으며 캐시 삭제나 게임 재준비가 필요하지 않습니다.

Version **1.9.1** tries to allocate large Android hardware buffers on the background worker before use. The reader checks memory before the first present and shares its existing budget across deep texture arrays. Low-yield speculative reads back off until demand returns. Live validation and the ordinary upload path remain in place. Install over the regular 1.9 app without uninstalling.

## 1.9 변경 사항

게임 설정에 **장면 전환 최적화**를 추가했습니다. 기본으로 켜지며, 화면 이상이나 끊김이 심해지면 끄고 게임을 다시 시작하세요. 해상도, 프레임 제한, 점진적 텍스처 로딩은 기존 설정을 유지합니다.

- 이전 플레이에서 사용한 파이프라인을 사용 순서에 맞춰 더 일찍 준비합니다. 처음 보는 장면에서는 새로 컴파일할 수 있습니다.
- 한꺼번에 초기화할 수 있는 색상·깊이 버퍼를 묶어 Vulkan 명령 수를 줄입니다.
- 완료 신호가 반복해서 도착하는 작업은 불필요한 대기 확인을 줄입니다.
- 점진적 텍스처 로딩을 켜면 메모리에 여유가 있을 때 대형 텍스처를 미리 준비하고, 원본과 일치한 부분만 재사용합니다.
- 로딩 중 재사용 가능성이 낮은 작은 텍스처는 디스크 캐시 조회를 줄입니다.

정식 1.8.8에서 업데이트할 때 게임 준비 도구는 바뀌지 않습니다. 기존 정식 앱 위에 설치하세요. 별도 테스트 앱인 Ocarina Lab의 데이터는 합쳐지지 않습니다.

## 1.8.8 변경 사항

- **첫 장면의 GPU 메모리**를 나눠 준비합니다. 첫 블록 이후에도 가용 RAM과 할당 한도를 확인해 자주 쓰는 두 크기를 먼저 확보합니다.
- **대형 텍스처 재사용** 때 RAM에 남은 부분을 확인합니다. 준비된 레이어는 원본을 대조한 뒤 사용하고 나머지는 기존 방식으로 처리합니다.
- **한산한 구간**에 작업 스레드가 보관한 텍스처의 메모리 페이지에 조금씩 접근합니다. 메모리 압박이나 새 업로드가 감지되면 양보합니다.
- **장면 전환** 때 작은 텍스처도 일부 저해상도부터 보여 주고, 미룰 수 있는 고해상도 복원과 추가 요청을 제한합니다.
- **원본 30 FPS 우선**에서 게임과 GPU 부하가 함께 지속되면 프레임 생성을 더 일찍 쉬어 봅니다. 처리 시간 개선 여부를 보고 재개 시점을 조절합니다.

## 1.8.7 변경 사항

- **대형 텍스처 두 개를 따로 보관합니다.** 비용이 높은 배열을 다른 작업이 밀어내는 일을 줄였습니다. 다시 사용할 때도 원본과 대조합니다.
- **여유가 있을 때 2개에서 4개, 최대 8개 레이어까지 준비합니다.** 파일 범위와 메모리를 확인하고 업로드 버퍼가 여러 조각으로 나뉘어도 준비한 부분을 사용합니다. 준비가 늦으면 나머지는 기존 경로로 처리합니다.
- **다음에 읽을 파일 구간을 미리 요청합니다.** 해당 레이어 안에서만 동작하며 메모리 부족 시 중단합니다.
- **긴 CPU 대기 중 연산이 몰린 작업 스레드를 추적합니다.** 자동 코어 설정과 온도·GPU 조건이 허용하면 해당 작업에 성능 코어를 잠시 허용하고 배정을 되돌립니다.
- **장면 전환 중 고해상도 텍스처 복원을 분산합니다.** 필수 데이터는 바로 처리하고, 부하가 낮아지면 밀려 있던 작은 텍스처부터 복원량을 늘립니다.

저장장치 텍스처 캐시의 기본 한도는 **4GB**입니다. 이미 직접 선택한 끄기·4GB·8GB 설정은 유지됩니다. 점진적 로딩은 게임을 다시 시작한 뒤 적용되며 기존 캐시를 지울 필요가 없습니다.

## 1.8.6 변경 사항

- **대형 텍스처 전용 공간**을 마련했습니다. RAM 여유가 있는 기기에서 직전 실행의 처리 비용이 높았던 배열을 최대 두 레이어까지 미리 준비합니다.
- **이미 준비한 첫 레이어를 유지**하면서 두 번째 레이어를 이어서 읽습니다. 실제 데이터가 다르면 기존 방식으로 처리합니다.
- **예약과 실제 사용을 구분**해 기록합니다. 파일 범위가 아직 짧거나 읽기가 진행 중이면 제한된 횟수만 다시 확인합니다.
- **불필요한 읽기 감소**를 위해 적중률이 낮을 때 작은 텍스처의 예측 읽기를 줄이고 대형 텍스처의 앞부분을 먼저 읽습니다.
- **긴 대기 진단**을 보강했습니다. 게임 스레드가 신호를 기다리는 동안 불필요한 코어 배정도 줄입니다.

점진적 텍스처 로딩을 켜고 게임을 다시 시작하세요. 기존 캐시는 그대로 두면 됩니다. 실기에서 장면 전환 시 멈춤이 얼마나 줄었는지는 아직 확인하지 못했습니다.

## 1.8.5 변경 사항

- **업데이트 전 학습 기록 유지**. 1.8.4 정식 빌드가 저장한 텍스처 처리 비용 기록을 검증하고 호환되는 규격별 우선순위를 이어 씁니다. 저장 요청이 몰리면 모아서 기록합니다.
- **느렸던 대형 배열 먼저 준비**. 작은 밉이 없는 대형 텍스처 중 처리 비용이 높았던 규격은 메모리와 원본 범위가 충분할 때 두 레이어까지 먼저 준비합니다. 첫 레이어부터 확인한 만큼 쓸 수 있습니다.
- 작은 밉을 먼저 표시할 때 일부 2D 텍스처의 원본 화질 복원도 미리 준비합니다. 사용 직전에 원본과 대조합니다.
- 공간이 부족해 접수하지 못한 요청은 짧게 유지하고, 쓰지 않은 변환 결과가 오래된 경우 해당 공간을 재사용합니다.
- 읽기 지연이 컸던 작은 텍스처는 등록 시점에 우선순위를 높여 일부를 미리 읽습니다. 학습 기록 이전, 레이어 재사용, 원본 복원과 읽기 결과를 로그로 확인할 수 있습니다.

## 1.8.4 변경 사항

- **점진적 텍스처 로딩(실험)**을 켜면 미리 읽고 변환한 데이터를 작은 밉 표시와 원본 화질 복원에 나눠 씁니다. 원본 데이터와 일치하는 부분만 사용합니다.
- 큰 배열의 준비 작업이 늦거나 취소됐을 때 이를 미사용으로 집계해 다음 사전 로딩까지 제한하던 경우를 줄였습니다.
- 여러 단계가 있는 텍스처는 기존 64KiB 읽기 한도에서 작은 밉의 시작 부분을 먼저 읽고, 적중이 적은 추측성 읽기는 줄입니다.
- 작은 밉이 없는 단일 레벨 텍스처도 지원 형식과 메모리 여유에 따라 원본 해상도로 미리 변환합니다.
- 장면 전환 중 작업 공간이 부족하면 일부 등록 요청을 짧게 보관하고, 빈 공간이 생길 때 프레임당 최대 2건을 다시 시도합니다. 화면에 당장 필요한 데이터는 기다리지 않고 기존 경로로 처리합니다.

## 1.8.3 변경 사항

- **점진적 텍스처 로딩(실험)**에서 호환되는 색상 포맷, 배열의 일부 레이어와 밉 범위를 인식합니다. 특정 픽셀을 직접 읽는 작업은 원본을 사용합니다.
- 텍스처 ID가 재사용될 때 이전 텍스처의 조회 이력 때문에 새 텍스처 전체를 미리 올리는 경우를 줄였습니다.
- 같은 프레임에 업로드가 몰리면 원본 화질로 복원하는 추가 작업을 잠시 미룹니다. 큰 배열은 첫 사용 때도 다음 묶음을 준비할 수 있습니다.
- 저장장치에서 인접한 작은 읽기를 묶고, 중간 크기 텍스처의 일부를 먼저 읽습니다. 실제 표시를 위한 요청을 우선합니다.
- 드라이버와 셰이더 설정 등 호환 조건을 확인해 파이프라인 준비 결과를 재사용합니다. 이전 버전에서 처음 업데이트한 경우에는 한 번 더 준비할 수 있습니다.

## 1.8.2 변경 사항

- **점진적 텍스처 로딩**을 켜면 셰이더가 ID로 읽는 압축 2D 텍스처와 배열에도 작은 밉을 먼저 사용할 수 있습니다. 크기 조회, 픽셀 직접 읽기와 일부 범위만 쓰는 뷰에는 원본을 사용합니다.
- 배열의 가장 큰 밉을 레이어 단위로 나눠 올립니다. 모든 레이어가 준비되면 원본으로 전환하고, 도중에 내용이 바뀌면 전체를 다시 읽습니다.
- 큰 배열은 다음 프레임에도 남은 데이터를 미리 준비합니다. 작은 텍스처는 등록 시점에 한정된 양만 먼저 읽습니다.
- CPU 코어 최적화를 켜고 30 FPS를 사용할 때, 프레임을 보내는 스레드가 실제 연산으로 지연되면 잠시 고성능 코어 사용을 허용합니다.
- 점진적 로딩이 적용됐는지 확인하려면 [진단 로그 안내](docs/BUILD-Z.md)를 참고하세요. 한 단계만 있는 텍스처는 원본을 바로 사용합니다.

## 1.8.1 변경 사항

- 점진적 텍스처 로딩을 켜면 전체 범위를 명시한 뷰와 일부 혼합 셰이더에서도 안전하게 구분할 수 있는 압축 2D 텍스처를 작은 밉부터 준비합니다. 쓰기가 감지되면 전체를 다시 읽습니다.
- 대형 배열의 첫 레이어를 준비할 공간을 재배치했습니다. 작은 배열은 일부만 미리 읽고, 지연이 반복된 배열은 여유 메모리에 따라 선행 준비 범위를 넓힙니다.
- Android 창 해상도를 900p 등으로 낮춰도 성능 HUD가 화면에서 차지하는 비율을 유지합니다.
- 키시 등 유선 Xbox 모드용 **USB Xbox 진동 (실험)**을 추가했습니다. 런처에서 옵션을 켜고 USB 접근을 허용한 뒤 **진동 테스트**를 눌러 주세요. HID와 블루투스에서는 꺼 두세요.

## 1.8 변경 사항

- **구동 모드**에서 휴대(기본)와 독(실험)을 선택하고 3D 해상도를 모드별로 저장합니다. 게임 프로필의 원본 3D 크기는 휴대 1440×810, 독 1536×864입니다. 게임이 지원하는 단계에 따라 실제 크기는 달라질 수 있습니다.
- **Android 창 해상도**는 기기 기본 또는 720p·900p·1080p·1440p 중에서 선택합니다. 화면 비율을 유지하며 최종 16:9 영상의 높이만 제한합니다. 게임의 내부 3D와 업스케일링 비용은 그대로일 수 있습니다.
- **점진적 텍스처 로딩 (실험)**은 기본으로 꺼져 있습니다. 일부 압축 2D 텍스처의 작은 밉을 먼저 쓰고 다시 필요할 때 원본을 복원합니다. 잠시 흐리게 보일 수 있으며 조건에 맞지 않는 텍스처와 배열은 기존 화질로 읽습니다. 이 세 설정은 게임을 다시 시작한 후 적용됩니다.
- 여유 메모리가 있는 기기에서 큰 텍스처 배열의 첫 레이어를 미리 준비하고, 실제 내용과 일치했던 파일 구간도 분할 캐시 대상으로 삼습니다. 로딩 중 작고 재사용 가능성이 낮은 항목의 캐시 쓰기를 줄입니다.
- 큰 GPU 메모리 블록 준비와 작업 스레드 대기, 반복 버퍼 설정, 전체 화면 지우기 처리를 개선했습니다. 프레임 생성은 움직임 신뢰도가 없는 구간에서 불필요한 이전 화면 읽기를 생략합니다.

## 1.7 변경 사항

새 지역에 들어갈 때 텍스처 준비와 메모리 할당이 한 프레임에 몰리는 현상을 줄이는 데 초점을 맞췄습니다. 해상도, 그림자, 업스케일러 설정은 그대로 유지합니다.

- 대형 텍스처는 가용 메모리에 맞춰 일부 레이어부터 준비합니다. 저장장치에서 읽느라 오래 걸린 작은 텍스처와 같은 형태가 다시 나타나면 첫 부분을 먼저 읽습니다.
- 8MiB를 넘는 배열 텍스처도 레이어 단위로 나눠 저장할 수 있습니다. 원본과 일치하는 구간만 재사용합니다. 디스크 캐시는 끄기, 4GB(기본), 8GB 중 선택합니다.
- 여유 메모리가 충분한 고사양 기기에서는 GPU가 사용을 끝낸 버퍼 하나를 같은 크기의 요청에 재사용합니다. 메모리가 부족해지면 반환합니다.
- 큰 텍스처의 여러 해상도 단계를 한 번에 나눠 처리해 단계마다 작업 완료를 기다리는 횟수를 줄였습니다.
- 게임 스레드가 다른 작업자를 오래 기다릴 때 해당 작업자의 CPU 시간과 다음 대기 대상을 기록합니다. CPU 부하가 반복해서 확인된 작업자에 한해 코어 배치를 조절합니다.

## 1.6.2 변경 사항

- 메모리에 여유가 있는 지원 기기에서 64.25MiB와 64.5MiB 이미지용 GPU 메모리를 미리 준비합니다. RAM 절약 모드와 메모리 압박 상태에서는 추가 준비를 중단합니다.
- 연속된 텍스처·버퍼 연결 명령을 묶어서 처리합니다. CPU가 명령을 처리하는 도중 GPU에 작업을 넘길 때 걸린 시간도 기록합니다.
- 반복 지연과 실제 CPU 활동을 함께 확인해 작업 스레드 한 개에 고성능 코어를 추가로 허용합니다. 발열이나 부하가 커지면 원래 배치로 복귀합니다.
- GPU가 명령을 기다린 시간과 전송 횟수에 맞춰 한 프레임에 최대 두 번, 각 8개까지 그리기 명령을 더 모읍니다. 대기가 길어지면 바로 중단합니다.
- 대형 텍스처의 일부 레이어를 빈 소형 슬롯에서 준비하고, 검증을 마친 레이어는 디스크 저장용 복사가 끝나기 전에도 사용합니다.
- **텍스처 캐시 한도**는 끄기·**4GB(기본)**·8GB 중에서 선택합니다. 기존 2GB는 4GB로, 16GB와 32GB는 8GB로 바뀝니다. 끄기는 유지됩니다. 한도만큼 공간을 미리 차지하지 않습니다.

## 1.6.1 변경 사항

- 고성능 CPU 코어 활용을 켜면 30프레임마다 작업자의 실제 CPU 사용을 확인합니다. 반복해서 늦은 작업자 한 명만 추가 코어를 쓸 수 있고, 발열이나 성능 회귀가 감지되면 원래 설정으로 돌아갑니다.
- 메모리가 충분하면 오래 쓰지 않은 이미지와 파이프라인 정리를 분산합니다. 대형 텍스처를 미리 읽는 중에도 현재 화면에서 요청한 데이터를 우선하고, 다시 그릴 때 필요한 파이프라인을 먼저 준비합니다.
- Vulkan에서 일부 중복 동기화와 전체 색상 초기화 비용을 줄입니다. GPU가 작업을 기다리지 않는 구간에서만 그리기 명령을 조금 더 모아 보냅니다.
- 프레임 생성 부하를 판단할 때 설정이 같았던 구간의 완료된 GPU 기록만 사용합니다. 로그에서 렌더링 종료 단계별 대기와 프레임 생성 비용을 확인할 수 있습니다. 해상도와 화질 기본값은 유지했습니다.

## 1.6 변경 사항

- 런처에서 **텍스처 캐시 한도**를 끄기, **4GB(기본)**, 8GB 중 선택합니다. 다음 게임 시작부터 적용되며 공간을 미리 차지하지 않습니다. 기기 여유 공간이 1GB 미만으로 줄어들면 저장을 건너뜁니다.
- 변환이 끝난 일부 정적 텍스처를 앱 내부에 저장합니다. 다음 실행에서도 원본과 변환 규격이 맞을 때만 사용합니다. 반복 구간을 줄여 5% 넘게 절약되는 경우에만 추가로 압축합니다. 저장이 밀리면 새 쓰기를 생략합니다.
- **압축 후 사용량**에서 저장량을 확인하고 게임을 종료한 뒤 **캐시 삭제**를 누르면 저장된 텍스처와 로딩 순서 기록을 지웁니다. 게임 파일, 세이브, 셰이더는 유지됩니다. 한도를 끄면 기존 파일은 남습니다.
- 반복해서 불러오는 순서를 학습하고, 큰 배열은 먼저 준비한 레이어부터 사용합니다. 빗나간 예측은 제한하고, 메모리가 충분한 일부 Adreno 830 기기에서 대형 이미지용 공간을 미리 준비합니다.
- 로그의 `tex_disk hit_pct`는 유효한 저장본을 찾은 비율입니다. `delivered`는 게임이 실제 사용한 횟수입니다. `tex_disk_est`는 이번 실행의 요청 순서로 추정한 값입니다. 첫 방문이나 GPU 업로드 때의 대기는 남을 수 있습니다.

## 1.5.5 변경 사항

- **NPU 동작 확인**  런처에서는 이전 실행 결과를, 게임 사이드 메뉴에서는 현재 상태를 볼 수 있습니다. NPU가 연산을 완료한 뒤에만 작동 중으로 표시합니다. 성공 횟수는 연산 횟수이며 표시된 프레임 수와 다를 수 있습니다.
- **첫 화면 준비**  NPU와 GPU가 함께 쓰는 셰이더를 미리 준비할 때 우선 처리합니다. 첫 분할 시 GPU 파이프라인을 한 번 더 만들던 과정을 없앴습니다. 분할을 지원하지 않으면 GPU가 전체 화면을 처리합니다.
- **텍스처 로딩**  대용량 배열을 등록할 때 파일의 다음 영역을 미리 요청합니다. 이미 화면에 필요한 읽기와 복사가 대기 중이면 예측 작업이 양보합니다. 기존 메모리 제한과 RAM 절약 설정을 따릅니다.
- **NPU와 GPU 작업 분담**  지원 기기에서는 GPU 처리 시간과 NPU 결과 대기 구간을 표본 측정합니다. 두 구간에서 같은 경향이 이어지면 다음 실행에서 한 번에 한 행씩 조정합니다. 기기, 드라이버, 네트워크나 작업 크기가 달라지면 기본 비율을 사용합니다.

## 1.5.4 변경 사항

- 런처와 게임 메뉴에서 NPU를 켜면 **게임 기본**이 선택되고 알림이 표시됩니다. 다른 업스케일러를 선택하면 NPU가 꺼집니다. NPU만 끄면 게임 기본이 유지됩니다. 해상도, 프레임 제한과 그래픽 설정에 선택 가이드를 추가했습니다.
- 게임 기본의 반복 처리를 줄이고, FXAA 또는 약한 FXAA 사용 시 지원 GPU에서 중간 이미지 하나와 전체 화면 복사 한 번을 줄입니다. 기본 안티앨리어싱에서는 기존 게임의 연산을 유지합니다.
- NPU 사용 시 기기 파일의 사전 검사 결과만으로 중단하지 않고 퀄컴 QNN 런타임에서 HTP 사용 가능 여부를 확인합니다. 지원되는 경우 업스케일링의 일부 행을 GPU와 NPU가 병렬로 처리합니다. 준비 중이거나 초기화에 실패하면 게임 기본 GPU 경로를 사용합니다.
- 여러 층으로 된 대용량 텍스처를 업로드하는 동안 다음에 읽을 파일 영역을 백그라운드에서 미리 요청합니다. RAM 절약 모드이거나 메모리가 부족하면 추가 요청을 생략합니다.

로그에서 `npu_requested`는 설정 상태입니다. `npu_runtime`과 `npu_success` 증가 여부로 실제 처리 결과를 확인하세요. Y700 4세대의 1.5.4 로그에서 실제 NPU 처리를 확인했습니다.

## 1.5.3 변경 사항

- 장면 전환 중 GPU 메모리 할당이 몰리지 않도록 미리 버퍼를 준비합니다. 쓰기가 끝나지 않은 구간은 같은 제출 안에서 다른 작업을 먼저 처리한 뒤 다시 확인합니다.
- 메모리에 여유가 있는 고용량 기기에서는 1,365×1,365 같은 중간 크기 텍스처의 파일 페이지도 미리 읽습니다. RAM 절약 모드에서는 추가 사전 읽기를 하지 않습니다.
- 파일 위치가 늦게 정해지는 텍스처는 제한된 횟수만 다시 확인합니다. 같은 매핑에서 겹치거나 4 KiB 이내로 떨어진 읽기 요청은 한 번에 처리할 수 있습니다.
- 관련 없는 동기화 신호로 스레드를 깨우는 횟수를 줄였습니다. 긴 대기 중 작업 완료 신호를 보내는 스레드의 CPU 사용과 대기를 기록합니다.
- GSR 1 직접 출력은 실제 출력 형식의 지원 여부를 확인합니다. 설정에서 끈 경우와 지원하지 않는 기기에서는 기존 경로를 유지합니다. 로그의 `sgsr_route`에 사용 경로와 선택 이유가 표시됩니다.

## 1.5.2 변경 사항

- 작은 텍스처도 처음 사용할 때 파일에서 미리 읽도록 범위를 넓혔습니다. 메모리가 부족하거나 RAM 절약 모드이면 추가 읽기를 중단합니다.
- 같은 파일 매핑에서 바로 이어진 읽기 요청을 최대 8개씩 묶습니다. 한 번에 읽는 크기는 최대 128 KiB입니다.
- 게임 스레드가 신호를 기다릴 때 관련된 대기열만 검색합니다. 긴 멈춤이 발생하면 신호를 보낸 시점과 실제로 스레드가 깨어난 시점을 구분해 기록합니다.
- 630p와 720p를 1080p로 키우는 GSR 1 공유 메모리 경로에서 8×8 블록당 녹색 채널을 읽는 명령을 36회에서 25회로 줄였습니다. 내부 해상도와 필터는 유지합니다.
- 프레임 생성 시 중간 프레임의 표시 시점을 이미 넘겼다면 조건에 따라 원본 프레임을 먼저 표시합니다.

**NPU 확인 방법**  업스케일러에서 **게임 기본**을 선택한 뒤 NPU를 켜세요. Snapdragon GSR 1을 쓰는 동안에는 게임의 신경망 연산을 건너뜁니다. 내보낸 로그의 `upscale_activity`에서 `npu_success`가 늘어야 NPU 연산이 성공한 것입니다. 이 수치는 화면에 표시된 프레임 수와 다릅니다.

## 1.5.1 변경 사항

새 지역에서 큰 이미지와 텍스처가 한꺼번에 필요할 때 생기는 멈춤을 줄이기 위한 변경입니다. 기존 해상도, GSR 선명도, 그림자와 프레임 제한 설정은 유지됩니다.

- 처음 보는 2D 이미지도 텍스처 초기화 때부터 준비할 수 있습니다. 준비가 늦거나 조건이 다르면 게임이 기다리지 않고 기존 경로로 처리합니다.
- 메모리 여유가 있는 고용량 기기에서 GPU가 사용을 끝낸 대형 이미지 메모리 한 개를 보관해 크기와 종류가 맞을 때 재사용합니다. RAM 절약 모드나 메모리 압박 시에는 이 보관 기능을 끕니다.
- 큰 텍스처의 복사를 기존 작업 스레드에 나누고, 파일에 연결된 배열 텍스처의 다음 구간을 미리 읽습니다. 화면에 필요한 데이터는 그리기 전에 모두 준비합니다.

**업데이트** 1.5(1.50)에서 앱을 삭제하지 않고 업데이트하세요. 1.5.1부터 런처, Android 앱 정보와 GitHub 태그가 같은 버전을 표시합니다.

## 1.5 변경 사항

새 지역에 들어갈 때 한꺼번에 처리하는 작업을 줄이도록 이미지와 정점 데이터 준비 방식을 바꿨습니다. 해상도와 텍스처 품질 설정은 그대로입니다.

- 여유 RAM에 맞춰 Vulkan 이미지를 백그라운드에서 미리 준비합니다. 메모리가 부족해지면 예약량을 줄이거나 준비 작업을 멈춥니다.
- GPU가 사용을 끝낸 이미지 메모리 중 크기와 유형이 맞는 것이 있으면 중복 할당을 피합니다. 실제로 그릴 때 다시 확인한 뒤 재사용합니다.
- 큰 정점 버퍼에서 일부만 필요하면 해당 범위 위주로 복사합니다. 범위가 비슷한 그리기 작업은 데이터가 바뀌지 않은 경우 복사본을 공유합니다.
- 큰 텍스처 배열은 처음에 일부 레이어만 미리 읽습니다. 준비한 데이터를 얼마나 자주 쓰는지와 여유 RAM에 따라 다음에 읽을 양을 조절합니다.

1.5의 Android 버전과 GitHub 태그는 1.50입니다.

## 1.4 변경 사항

새 지역에 들어갈 때 화면이 오래 멈추는 구간을 줄이는 데 집중했습니다. 해상도, 텍스처 품질, 프레임 제한과 RAM 절약 설정은 유지합니다.

- 대형 텍스처 배열의 저장용 이미지도 파일에 연결된 레이어 단위로 미리 변환합니다. 실제로 사용할 때 원본과 비교해 한 바이트라도 다르면 다시 변환합니다.
- 최근 사용한 정점 입력 설정을 최대 8개까지 기억합니다. 같은 파이프라인에서 주소나 데이터가 바뀐 셰이더 단계만 다시 연결할 수 있습니다.
- 큰 메모리 풀을 합칠 때 전체 영역에 맞는 버퍼를 바로 사용합니다. 준비 중 잠금이 겹치면 작업 스레드에서 제한적으로 다시 시도합니다.
- 반복해서 쓰이지 않은 사전 로딩 후보의 우선순위를 낮추고 큰 배열이 들어갈 공간을 확보합니다. 실제로 재사용되면 우선순위를 복구합니다.
- 명령 처리가 끝나면 CPU가 GPU 완료 여부를 일찍 확인할 수 있습니다. GPU 작업 순서와 실제 완료 대기는 유지합니다.

**버전 안내** 기존 런처에서 업데이트를 찾을 수 있도록 Android 앱 정보, GitHub 태그와 APK 파일명에는 **1.40**을 사용합니다. 1.3.9에서 업데이트할 때 **1.40**이 보이면 정상입니다. 설치 후 새 런처에는 **1.4**가 표시됩니다.

## 1.3.9 변경 사항

- 대형 텍스처를 초기화할 때 파일 범위가 아직 준비되지 않았다면 짧게 재확인합니다. 일부만 읽을 수 있는 경우 완전한 레이어 단위로 준비하고, 조건이 맞으면 방금 복사한 원본에서 첫 레이어를 확보합니다. 그리기 전에 원본과 대조합니다.
- 텍스처를 실제로 사용한 순서를 학습해 다음에 필요할 가능성이 높은 작업을 먼저 처리합니다. 최근 준비를 마친 결과는 바로 교체되지 않도록 보호합니다.
- 텍스처 생성과 업로드가 몰리는 구간을 감지합니다. 16GB급 기기에서 메모리가 충분하고 RAM 절약이 꺼져 있으면 사전 변환 버퍼 상한을 잠시 31MiB에서 55MiB로 늘립니다.
- 새 Vulkan 전송 버퍼의 일부 메모리 페이지를 백그라운드에서 미리 준비합니다. 지오메트리와 인덱스 버퍼용 빈 공간을 찾을 때 중복 탐색을 줄였습니다.
- 16GB급 기기에서는 재사용 기록과 남은 RAM에 따라 텍스처를 조금 더 보관합니다. 메모리가 부족해지면 추가 보관을 중단합니다. 해상도와 텍스처 품질은 유지합니다.

런처, Android 앱 정보, GitHub 태그와 APK 파일명에 모두 **1.3.9**를 사용합니다. 1.3.8(1.30.8)에서 기존 앱을 삭제하지 않고 업데이트할 수 있습니다.

## 1.3.8 변경 사항

- 첫 방문부터 큰 텍스처 배열의 앞쪽 레이어를 미리 읽고 변환합니다. 실제로 올릴 때 해당 레이어의 모든 원본 바이트가 일치하면 준비한 결과를 사용하고 나머지 레이어만 변환합니다.
- 그리기에 등록한 텍스처를 우선 처리합니다. 더 이상 쓰지 않는 작업은 취소하고 준비된 결과는 시간이 지나도 원본과 일치하면 재사용합니다.
- 대형 메모리 풀을 합칠 때 조건이 맞으면 기존 작업 스레드와 512KiB씩 나눠 복사합니다. 메모리가 부족하거나 작업이 지연되면 단일 스레드로 돌아갑니다.
- GPU 작업과 쓰기 반영이 끝난 후 임시 버퍼 일부를 정리하는 동안 다음 작업이 진행될 수 있게 했습니다. GPU 동기화 조건은 유지합니다.
- 게임 설정에 **RAM 절약 모드**를 추가했습니다. 자동은 12GB 초과에서 끄기, 8GB 초과~12GB에서 절약, 8GB 이하에서 강력 절약으로 동작합니다. 수동 선택도 가능하며 다음 게임 시작부터 적용됩니다. 해상도와 텍스처 품질은 유지합니다. 캐시가 작아지면 재방문 시 다시 불러오는 일이 늘 수 있습니다. 8GB 지원은 실험 단계입니다.

1.3.8의 GitHub 태그와 Android 버전은 `1.30.8`입니다.

## 1.3.7 변경 사항

- 첫 실행부터 텍스처 초기화와 첫 등록 시점에 긴 밉맵, 대형 표면과 일부 배열의 사전 읽기를 시도합니다. 저장된 기록이 없어도 작동합니다.
- 읽기가 느렸던 텍스처의 규격과 우선순위를 최대 128개까지 앱 내부에 기록합니다. 다음 실행에서는 이 정보를 바탕으로 먼저 준비할 대상을 고릅니다.
- 작업 스레드 하나가 파일에서 데이터를 읽고 GPU에 보낼 행 순서로 미리 정렬합니다. 실제 업로드 시 원본 전체가 일치할 때만 사용합니다. 준비가 늦거나 데이터가 바뀌면 기존 경로로 바로 처리합니다.
- 최근에 다시 불러온 텍스처는 메모리 여유에 따라 최대 8개, 32 MiB까지 더 오래 유지합니다. 메모리가 부족하면 사전 준비와 추가 보관을 중단합니다.
- 반복되는 GPU 명령의 버퍼를 재사용하고 다음 명령과 이벤트를 기다리는 시간을 구분해 기록합니다.


## 1.3.6 변경 사항

- 게임 스레드가 반복해서 기다리는 작업에 성능 코어를 우선 배정합니다. 긴 일시정지 한 번으로 우선순위가 바뀌지 않도록 하고, 일정 시간이 지나면 다시 측정합니다.
- GPU 작업 대기 중 이벤트가 도착하면 기존 대기 순서를 재사용합니다. 새 작업이 들어오거나 처리 순서가 바뀌면 전체 대기열을 다시 확인합니다.
- 장면 전환 때 늦게 읽히던 대형 텍스처의 앞부분을 유휴 작업 스레드에서 미리 읽습니다. 메모리가 부족할 때는 건너뜁니다.
- 120Hz에서 원본 30 FPS를 2배로 표시할 때처럼 한 프레임이 화면 갱신 네 번을 차지하는 경우, 중간 프레임이 한 번씩 번갈아 늦어지면 남은 대기 시간 안에서 다음 작업을 앞당깁니다. 표시 간격이 계속 불규칙하면 보정을 중단합니다.
- 로그에 같은 프레임 번호의 게임 처리 시간과 GPU 시간을 함께 집계합니다. 느린 프레임 중 어느 쪽이 30 FPS 시간 예산을 넘겼는지 확인할 수 있습니다.


기기 설정과 화질은 그대로 유지됩니다. Y700 밸런스 모드에서 720p로 화면이 밀린다면 630p와 게임 기본 안티앨리어싱을 함께 시험해 보세요.

## 1.3.5 변경 사항

- 게임 중 주사율이 바뀌면 새 화면의 표시 주기를 확인하고 이전 화면의 프레임 기록을 초기화합니다. 안드로이드와 Vulkan이 서로 다른 주기를 보고하면 안드로이드의 값을 우선 사용합니다.
- 런처와 게임 메뉴에서 현재 주사율에 맞는 FPS를 제안합니다. 저장된 요청은 유지하며 적용 한도가 다르면 **30 → 28.8 FPS**처럼 표시합니다. 실제 게임 속도는 부하에 따라 달라집니다.
- 프레임 생성은 원본 한 장이 차지하는 화면 갱신 횟수에 맞춰 중간 프레임을 배치합니다. 90Hz에서 30 FPS처럼 갱신 횟수가 홀수면 두 장의 표시 간격이 달라질 수 있습니다.
- 제한 해제 시 장면 전환 뒤 부하가 줄면 더 짧은 표시 간격을 시험합니다. 부하가 계속되면 원래 간격으로 돌아가고 재시도를 늦춥니다.
- 짧은 지연이 다음 프레임에 이어지지 않도록 원래 예정 시각을 유지합니다. 144·165Hz는 안드로이드와 Vulkan의 주기가 일치할 때 화면 갱신에 맞춰 표시합니다.

업데이트 호환성을 위해 GitHub 태그와 Android 패키지는 **1.30.5**, 런처는 **1.3.5**로 표시합니다.

## 1.3.4 변경 사항

- 120Hz에서 30 FPS와 프레임 생성을 함께 쓸 때 중간 화면이 늦어도 원본을 한 주기 더 미루지 않습니다. 같은 지연이 반복되면 남은 대기 시간 안에서 다음 작업을 최대 3ms 앞당기고 효과가 없으면 중단합니다.
- 원본 30 FPS 우선 모드가 프레임 생성을 잠시 멈춘 뒤 원본 속도와 GPU 시간이 함께 개선되면 최대 세 구간까지 확인합니다. 효과 없는 전환의 반복을 줄였습니다.
- 텍스처를 풀 때 큰 작업과 작은 후속 작업을 나누고 미리 읽기로 바쁜 스레드를 다른 스레드가 도울 수 있게 했습니다.
- 읽기 지연이 감지되면 바로 처리하지 못한 미리 읽기 요청을 최대 두 건까지 50ms 동안 보관합니다.
- 대용량 그래픽 메모리 병합은 여유 공간이 있을 때 첫 256MiB와 남은 부분을 나눠 준비합니다.
- 120Hz에서 제한을 해제하면 같은 GPU 측정값을 여러 번 연속 지연으로 세지 않습니다. 가벼운 장면에서 돌아온 뒤 GPU 클럭을 읽지 못하면 조건에 따라 30 FPS 간격을 잠깐 시험합니다. 직접 선택한 30·60 FPS 제한은 유지합니다.

업데이트 호환성을 위해 GitHub 태그와 Android 패키지는 **1.30.4**, 런처는 **1.3.4**로 표시합니다.

## 1.3.3 변경 사항

업데이트 호환성을 위해 GitHub 태그와 Android 패키지는 **1.30.3**, 런처는 **1.3.3**으로 표시합니다.

- **120Hz에서 프레임 생성**을 쓸 때 원본과 중간 프레임의 표시 간격이 25ms와 8.3ms로 반복해서 벌어지는 상황을 감지합니다. 이때 원본 표시를 최대 한 번의 화면 갱신만큼 늦춰 간격을 고르게 맞춥니다. 입력 반응이 최대 약 8.3ms 늦어질 수 있으며, 보정이 맞지 않으면 잠시 중단합니다.
- 텍스처가 한꺼번에 들어오면 이미 실행 중인 보조 스레드에 변환 작업을 나눕니다. 대기가 길면 추가 분배를 쉽니다.
- 게임이 여러 작업을 동시에 깨울 때 대기 목록을 중복해서 훑는 작업을 줄입니다.
- Vulkan에서 큰 메모리 영역을 합칠 때 버퍼 준비를 앞당깁니다. 오래 걸린 경우 GPU 대기, 메모리 복원과 복사 시간을 구분해 기록합니다.
- **고성능 CPU 코어 활용**이 켜져 있고 비슷한 부하의 작업 두 개가 번갈아 지연될 때 코어 배정이 자주 바뀌는 현상을 줄입니다. 추가 배정은 한 번에 작업 하나로 제한합니다.

## 1.3.2 변경 사항

업데이트 호환성을 위해 GitHub 태그와 Android 패키지는 **1.30.2**, 런처는 **1.3.2**로 표시합니다.

- 런처와 사이드 메뉴에서 **고성능 CPU 코어 활용** 하나로 제어합니다. 이전 렌더링 설정을 이어받으며 처음 설치하면 지원 기기에서 켜져 있습니다. 발열이나 전력이 부담되면 끄세요.
- 두 렌더링 스레드에 빠른 코어를 사용합니다. 30 FPS에서 같은 작업이 계속 늦어지고 GPU와 발열에 여유가 있을 때 게임 작업 하나에도 빠른 코어를 허용합니다. 발열이 높거나 지연 개선이 부족하면 추가 배정을 해제합니다.
- GPU 메모리의 변경을 기다릴 때 불필요한 재검사를 줄이고, 복사 범위를 정확히 알 수 있을 때 필요한 작업까지만 기다립니다.
- 큰 다층 텍스처를 준비할 때 기존 보조 스레드에 작업을 나눕니다. 여유가 있는 경우에만 준비된 버퍼를 재사용합니다.
- 업데이트 버튼의 높이를 바로잡았습니다. 이전 버전 비교 스위치는 제거했습니다. 로그에 게임 프레임 간격, 스레드별 지연, 메모리 대기와 텍스처 처리량을 계속 기록합니다.

## 1.3.1 변경 사항

- 3D 해상도 **1120 × 630**을 런처와 사이드 메뉴에서 선택할 수 있습니다. 이전 648p와 고정 540p 설정은 630p로 옮깁니다. 720p와 가변 해상도도 유지합니다.
- 게임 스레드가 잠금을 넘길 때 중복 탐색을 줄이고, 작업별 CPU 사용 시간과 지연을 기록합니다.

## 1.3 변경 사항

기존 앱에서 업데이트할 수 있도록 GitHub 태그와 Android 버전에는 **1.30**을 사용합니다. 런처에 표시되는 **1.3**과 같은 빌드입니다.

- 1.3의 648p는 요청값입니다. 휴대 모드의 게임은 가장 가까운 단계인 **1120 × 630**을 선택했습니다.
- 필수 파이프라인을 작업 대기열에서 우선 처리합니다. 이전 실행에서 생성이 오래 걸린 항목을 기록해 다음 실행의 준비 순서를 조정합니다. 처음 방문한 장소에서는 여전히 끊길 수 있습니다.
- ARM64에서 짧은 명령 복사와 메모리 대기 알림을 줄이고, Vulkan에서 동일한 스텐실과 디스크립터 바인딩을 묶습니다. 페이지 읽기 지연이 생기면 작은 텍스처를 먼저 준비합니다.

## 1.2.1 변경 사항

- **텍스처 읽기** · 페이지 폴트가 발생한 뒤에만 일부 작은 텍스처와 중간 크기 텍스처의 미리 읽기 범위를 넓힙니다. 렌더링 스레드에서 파일 읽기가 끝날 때까지 기다리지 않습니다.
- **Vulkan 업로드** · 메모리가 충분할 때 대형 텍스처 배열을 올리는 데 사용 가능한 임시 버퍼를 재사용합니다. 작은 전송에 쓸 여유분과 기존 메모리 한도를 유지합니다.
- **대기 원인 분석** · 2ms를 넘긴 신호 대기에서 지연이 많이 누적된 게임 스레드 번호와 시간을 로그에 남깁니다. 동기화 순서는 유지합니다.
- **프레임 생성** · 30 FPS 제한과 120Hz 적응형 모드에서 표시 간격이 간헐적으로 불균일해지면 GPU 여유를 확인해 중간 프레임만 약 0.52ms 앞당겨 봅니다. 보정 시도와 결과를 따로 기록합니다.

## 1.2 첫 정식 배포

- **ARM 스레드 동기화** · 신호를 기다리는 스레드를 주소별로 분류해 탐색 범위를 줄였습니다. 신호가 오기 전과 스레드가 다시 실행되기까지 걸린 시간을 따로 기록합니다.
- **Vulkan 업로드** · 여유 메모리가 5GiB 이상일 때 기존 128MiB 한도에서 임시 버퍼를 최대 4개 더 준비합니다. 메모리가 부족하거나 할당이 오래 걸리면 추가 준비를 멈춥니다.
- **텍스처 미리 읽기** · 중간 크기 텍스처가 실제로 업로드되는지 추적합니다. 사용률이 낮으면 미리 읽기 시도를 일시적으로 절반으로 줄입니다.
- **프레임 생성** · 30 FPS 제한과 120Hz 적응형 모드에서 긴 간격과 짧은 간격이 반복되면 GPU 처리 여유를 확인해 중간 프레임 표시 시각을 조정합니다. 원본 프레임의 목표 시각은 유지합니다.

<details>
<summary>이전 테스트 빌드 변경 이력</summary>

## 1.194 변경 사항

- **그리기** · 연속으로 바뀐 정점 버퍼를 묶어 Vulkan 호출을 줄였습니다. 그리기 명령에 걸린 시간을 상태 설정, 인덱스, 정점, 명령 기록으로 나눠 로그에 남깁니다.
- **텍스처 미리 읽기** · 중간 크기 텍스처와 일부 다층 텍스처도 미리 읽도록 요청합니다. 메모리가 부족하거나 작업 스레드가 바쁘면 건너뜁니다.
- **대용량 텍스처** · 큰 배열의 가장 높은 해상도 부분을 약 128KiB 단위로 나눠 여러 스레드가 함께 처리합니다. 작은 밉맵은 층마다 따로 묶어 처리합니다.
- **프레임 생성** · 30 FPS 제한과 120Hz 적응형 모드에서 한 번 늦어진 뒤 정상 간격이 돌아오면 보간을 한 프레임 빨리 재개할 수 있습니다. 지연 구간은 원본만 표시합니다.

해상도, 그림자, 업스케일러 설정은 유지됩니다. Y700 4세대에서 최저 프레임과 끊김이 얼마나 개선됐는지는 추가 확인이 필요합니다.

## 1.193 변경 사항

- **스레드 동기화**에서 대기자 수와 우선순위를 한 번에 확인합니다. 주소 신호를 받은 뒤 대기 함수가 반환되기까지의 시간도 기록합니다.
- **작은 텍스처**는 첫 지연이 발생하기 전에도 프레임당 최대 한 번 미리 읽기를 요청할 수 있습니다. 메모리가 부족하면 추가 요청을 멈춥니다.
- **Vulkan 이벤트**는 주소별로 찾고 GPU가 완료한 순서대로 정리합니다. 기록을 최대 64개 재사용하고, 즉시 확인하는 요청은 불필요한 시계 조회를 줄입니다.
- **프레임 생성 2배**는 30 FPS와 120Hz 조합에서 보정 전후를 짧게 번갈아 비교합니다. 중간 화면이 늦게 준비될 때는 보정 폭을 줄이거나 건너뜁니다.

기존 해상도와 화질, 드라이버 설정은 그대로 유지합니다. Y700 4세대에서 하위 프레임과 끊김이 개선됐는지는 같은 구간에서 추가 확인이 필요합니다.

## 1.192 변경 사항

- **게임 스레드 측정**에 메인 스레드의 CPU 사용 시간과 CPU에서 실행되지 않은 시간, 잠금과 이벤트 대기를 따로 기록합니다.
- **ARM64 명령 처리**에서 텍스처와 셰이더 정보를 16KiB 단위로 모아 저장하고, 동기화 잠금 안에서 확인하는 명령 수를 줄였습니다.
- **텍스처 일괄 업로드**에서 크기와 형식이 같은 밉맵의 복사 계획을 재사용합니다. 작은 밉맵의 작업량이 크면 먼저 배정해 다른 작업과 병행합니다.
- **프레임 생성 2배**에서 보정 전후의 표시 간격을 비교합니다. 균일한 간격이 충분히 늘지 않거나 오히려 줄면 중간 프레임을 앞당기는 보정을 8초간 쉽니다. 프레임 생성은 계속 작동합니다.

기존 해상도와 화질, 드라이버 설정을 유지합니다. Y700 4세대의 실제 성능은 같은 장면에서 비교해 확인해야 합니다.

## 1.191 변경 사항

- **게임 명령 처리** 시 한 번에 찾을 수 있는 텍스처와 셰이더 정보를 16개에서 최대 2,048개로 늘렸습니다. 같은 칸에 항목이 몰릴 때는 기존 방식으로 확인합니다.
- **텍스처 준비** 중 이미 확인한 이미지 정보를 재사용합니다. 서로 다른 종류의 이미지 메모리가 동시에 부족하면 두 번째 요청도 보관합니다.
- **Vulkan 디스크립터**는 최근 네 개의 기록에서 모든 값이 일치하는 세트를 찾아 재사용합니다. 다른 명령 버퍼로 넘어가면 이전 기록을 사용하지 않습니다.
- **프레임 생성 2배**를 30 FPS·120Hz에서 쓸 때 표시 간격이 길고 짧게 반복되면 중간 프레임의 표시 요청을 약 2ms 앞당길 수 있습니다. 원본 프레임의 표시 목표 시각은 유지합니다.

해상도, 계단 현상 완화와 드라이버 설정은 그대로 유지합니다. 실제 성능 변화는 같은 기기에서 같은 장면을 플레이해 확인해야 합니다.

## 1.19 변경 사항

- **그리기 처리**에서 같은 정점 구성과 셰이더 입력 형식이 반복될 때 형식 검사 결과를 재사용합니다. 긴 프레임은 그리기 과정을 일곱 단계로 나눠 시간을 기록합니다.
- **텍스처 업로드**에 쓸 버퍼를 가용 메모리가 3GiB 이상일 때 백그라운드에서 최대 48MiB까지 미리 준비합니다. 기존 풀 상한은 128MiB로 유지합니다.
- **게임 명령 처리**에서 같은 작업 안의 텍스처와 셰이더 정보를 빠르게 찾고, 크기를 늘리는 과정에서 복사를 마친 버퍼를 기존 풀에 돌려줍니다.
- **프레임 생성 2배**를 30 FPS·120Hz에서 사용할 때 짧은 표시 간격과 긴 표시 간격이 반복되면 중간 프레임 표시 시점이나 원본 프레임의 준비 시점을 앞당깁니다. 원본의 표시 목표 시각은 유지합니다.

기존 해상도, 계단 현상 완화, 업스케일러와 드라이버 설정을 유지합니다. 실제 FPS와 로딩 중 끊김이 얼마나 개선되는지는 Y700 4세대에서 같은 구간을 다시 플레이해 확인해야 합니다.

## 1.18 변경 사항

- **표시 지연 기록**에 원본 프레임의 최초 목표 시각과 보정한 목표 시각을 구분해 기록합니다. GPU 제출 후 표시까지 걸린 시간과 화면 갱신 간격도 확인할 수 있습니다.
- **프레임 생성 2배**를 30 FPS·120Hz에서 사용할 때, 원본 프레임을 제출할 여유가 부족해 표시가 반복해서 늦어지면 추가 대기를 최대 1ms 줄입니다. 중간 프레임 표시 기록이 누락되면 추가 보정을 해제합니다.
- **소형 텍스처**를 읽다가 저장장치 대기가 감지되면 32~256KiB 크기의 밉맵 텍스처를 미리 읽도록 요청합니다. 한 화면에 한 번까지만 추가로 요청하며 메모리가 부족하면 중단합니다.
- **로딩 중 끊김**을 분석할 수 있도록 작업 큐 처리 대기와 GPU 완료 대기를 나눠 기록합니다. GPU 작업이 끝나도 기다리는 스레드가 없거나 아직 어느 스레드도 진행할 수 없으면 불필요한 알림을 생략합니다.

기존 해상도, 업스케일러, 계단 현상 완화 설정을 유지합니다. Y700 4세대의 실제 FPS와 로딩 지연 개선 폭은 같은 구간에서 추가 확인이 필요합니다.

## 1.17 변경 사항

- **프레임 생성**은 30 FPS·120Hz에서 원본 프레임을 준비할 시간을 1.25~2.5ms 확보하도록 중간 프레임 뒤의 대기를 조절합니다. 실제로 스레드가 깨어나고 화면을 준비하는 데 걸린 시간을 반영합니다.
- **대형 텍스처 재로딩**은 32MiB 이상인 배열에 별도 사전 읽기 기회를 줍니다. 최근 저장장치 읽기 지연이 감지되면 요청 범위를 256KiB에서 최대 1MiB까지 늘립니다. 메모리가 부족하면 기존 방식으로 돌아갑니다.
- **Vulkan 업로드**는 16MiB를 넘는 배열의 레이어를 유휴 버퍼에 나눠 담습니다. 같은 크기의 연속된 레이어는 한 번에 복사하도록 묶습니다. 버퍼 풀 한도는 128MiB로 유지합니다.
- **ARM64 명령 처리**는 자주 사용하는 작은 버퍼를 더 많이 재사용하고, 큐에서 기다리는 스레드가 없으면 불필요한 알림을 생략합니다. 로그에서 큐 응답과 GPU 완료 대기 시간을 구분할 수 있습니다.

기존 해상도와 업스케일러, 계단 현상 완화 설정을 유지합니다. Y700 4세대에서 실제 프레임 유지율과 로딩 중 끊김이 얼마나 개선되는지는 추가 확인이 필요합니다.

## 1.16 변경 사항

- **프레임 생성**에서 30 FPS·120Hz로 구동할 때 중간 화면이 짧게 보이거나 표시 기록이 반복해서 누락되면, GPU 작업이 끝난 시각과 실제 화면 갱신 주기에 맞춰 다음 원본 프레임을 준비합니다. 원본의 목표 표시 시각은 유지합니다.
- **대형 텍스처**는 처음 불러올 때 기존 작업 스레드에 여유가 있으면 앞부분 128~256KiB를 미리 읽도록 요청합니다. 프레임당 요청 한도는 그대로입니다.
- **그래픽 명령 버퍼**는 처리가 끝난 메모리를 총 2MiB 미만으로 보관해 다시 씁니다. 새 명령은 매번 기록하고 할당 시간과 큐 대기 시간을 따로 측정합니다.
- **텍스처 전송 버퍼**는 할당이 몰리거나 오래 걸리면 유휴 버퍼를 최대 두 개까지 더 오래 보관합니다. 전체 한도는 128MiB이고 메모리 압력이 감지되면 다음 정리 때 추가 보관을 해제합니다.

해상도, 업스케일러, 계단 현상 완화 설정은 유지됩니다. Y700 4세대의 실제 프레임 유지율과 로딩 중 끊김 개선 폭은 실기 확인이 필요합니다.

## 1.15 변경 사항

- **30 FPS · 120Hz 프레임 생성**에서 원본의 표시 시각만 반복해서 확인되면, 다음 원본 화면의 제출 준비를 최대 한 주사 주기(약 8.3ms) 늦춥니다. 목표 표시 시각은 그대로 유지합니다.
- **백그라운드 복귀** 시 이전 화면의 표시 기록을 걸러내고 주사 주기에 맞춰 다시 동기화합니다. 동기화를 기다리는 동안에도 원본 화면을 내보냅니다.
- **그래픽 명령 처리**에서 반복되는 설정과 정점 데이터 갱신 비용을 줄입니다. 그리기, 렌더 대상 변경, 이미지 생성, 업로드와 대기 시간을 구분해 기록합니다.
- **텍스처 사전 읽기**는 페이지 폴트가 반복될 때 필요한 범위를 일시적으로 넓힙니다. 프레임당 사전 읽기 총량은 유지합니다.

해상도, 업스케일러, 계단 현상 완화 설정은 그대로입니다. Y700 4세대의 부하가 높은 장면과 복귀 직후에 화면이 얼마나 부드러워지는지는 실기 확인이 필요합니다.

## 1.14 변경 사항

- 같은 그리기 설정이 연속해서 들어오면 현재 상태와 비교해 중복 적용을 줄입니다. 느린 프레임에서는 그리기, 복사, 계산, 준비에 걸린 시간을 구분해 기록합니다.
- Vulkan 이미지에 필요한 메모리 조건과 전용 할당 여부를 가능한 경우 한 번에 확인합니다. 크기가 정확히 맞는 빈 공간을 찾으면 검색을 마칩니다.
- 텍스처를 전송할 때 같은 작업이 쓰는 버퍼의 남은 공간을 다시 활용합니다. 새 버퍼 할당이 느렸다면 기존 용량 한도 안에서 유휴 블록 하나를 한 주기 더 유지합니다.
- **원본 30 FPS 우선**을 켰을 때 GPU에 여유가 있으면 프레임 생성을 계속합니다. 잠시 중단했을 때 원본 프레임 개선 폭이 작고 부하가 안정되면 더 빨리 재개합니다.

기존 해상도, 업스케일러, 계단 현상 완화 설정은 유지합니다. Y700 4세대에서 끊김이 얼마나 줄어드는지는 실기 확인이 필요합니다.

## 1.13 변경 사항

- 짧은 NVN 명령을 담을 때 기존 메모리를 재사용합니다. 긴 프레임은 명령 처리 단계별 시간과 화면 출력 대기 시간을 나눠 기록합니다.
- 한 프레임 안에서 GPU가 작업을 여러 번 기다리면, 렌더링 대상이 바뀌는 시점에 다음 작업을 조금 일찍 보냅니다. 프레임당 추가 제출은 최대 두 번입니다.
- 여러 큐가 이벤트를 기다릴 때 상태가 바뀌지 않은 큐를 깨우는 횟수와 같은 정보를 반복 조회하는 횟수를 줄입니다.
- 느린 텍스처 업로드의 상세 기록이 80건에 도달해도 큰 텍스처의 읽기 지연을 계속 확인합니다. 장시간 플레이 중에도 필요할 때 미리 읽기를 다시 요청할 수 있습니다.

해상도, 업스케일러, FXAA와 프레임 생성 설정은 유지합니다. Y700 4세대에서의 성능 변화와 30 FPS 유지 여부는 실기 확인이 필요합니다.

## 1.12 변경 사항

- 큰 텍스처 배열과 단일 텍스처의 작은 밉맵을 조건에 따라 보조 스레드와 나눠 처리합니다.
- 텍스처를 읽다가 저장장치 접근으로 지연이 발생하면, 이후 일부 텍스처는 초기화 시점부터 앞부분을 미리 읽도록 요청합니다. 같은 범위의 중복 요청을 줄였습니다.
- 여러 NVN 큐가 동시에 대기할 때, 각 큐에서 완료 알림이 꾸준히 확인된 경우에만 반복 확인 간격을 늘립니다.
- 연속으로 멈췄을 때 첫 지연 뒤에 오는 250ms 이상, 500ms 이상 지연을 추가로 기록합니다. 기록 횟수 제한으로 생략된 구간은 가장 긴 지연과 프레임 번호를 남깁니다.

해상도, 업스케일러, FXAA와 프레임 생성 설정은 유지합니다. Y700 4세대에서의 실제 성능 변화는 아직 측정하지 않았습니다.

## 1.11 변경 사항

- NVN 이벤트 처리에서 외부 대기가 없는 임시 펜스의 할당과 불필요한 알림을 줄였습니다. 여러 큐 사이의 실행 순서와 게임이 요청한 동기화는 유지합니다.
- 레이어가 많은 2D 텍스처는 한 레이어의 여러 해상도 단계를 함께 복사합니다. 조건에 맞는 큰 배열에만 보조 스레드를 하나 더 사용합니다.
- ARM64에서 자주 쓰는 Vulkan 디스크립터 갱신 명령의 복사 비용을 줄였습니다.
- 내보내는 로그에 이벤트 대기 시간, 텍스처 작업 분담량, 명령 복사 경로 사용량을 추가했습니다.

해상도, 업스케일링, FXAA, 프레임 생성과 기존 설정은 유지됩니다. Y700 4세대에서의 프레임 변화는 아직 측정하지 않았습니다.

## 1.10 변경 사항

- 메모리에 직접 쓰는 이벤트와 알림이 오는 이벤트의 대기 간격을 따로 조절합니다.
- 느린 텍스처 업로드 중 저장장치 읽기가 관측되면, 쉬고 있는 작업 스레드가 다음 텍스처 일부를 미리 읽도록 요청합니다.
- GPU에 남은 제출 작업이 적을 때 Vulkan 명령 기록을 더 일찍 시작할 수 있습니다.
- 적응형 프레임 생성에서 잠시 꺼도 효과가 없었던 부하가 반복되면 불필요한 전환을 줄입니다. GPU 부담이 커지면 다시 평가합니다.

해상도, 업스케일러, 계단 현상 보정과 기존 설정을 유지합니다. 실제 프레임은 기기와 장면에 따라 달라집니다.

## 1.09 변경 사항

720p 렌더링, 1080p 출력, 업스케일러와 계단 현상 보정 설정을 그대로 유지합니다. 이번 버전에서는 사람이 많은 구간의 프레임 저하와 간헐적인 끊김을 줄이기 위해 네 곳을 변경했습니다.

- 그래픽 명령을 처리하는 스레드와 완료를 기다리는 스레드를 따로 깨웁니다. 메모리에 직접 기록되는 이벤트는 대기 초기에 더 자주 확인합니다.
- ARM64에서 연속된 그리기 명령의 화면 영역, 블렌드 색상 등 10개 상태가 모두 같으면 한 번에 비교를 끝냅니다.
- 작은 2D 텍스처의 밉맵별 위치와 크기를 재사용합니다. 텍스처 데이터는 매번 새로 읽으며 지연 시 CPU 실행 시간과 대기 시간을 나눠 기록합니다.
- 프레임 생성 시 GPU가 중간 화면을 처리하는 동안 별도 스레드가 완료를 기다립니다. 1.08의 120Hz 표시 간격을 유지합니다.

Y700 4세대에서의 체감과 실제 프레임 변화는 같은 장소에서 비교해야 합니다. 프레임 생성 전의 게임 FPS와 화면에 표시된 FPS를 구분해 주세요.

## 1.08 변경 사항

- **프레임 간격** — 120Hz에서 원본 30 FPS와 프레임 생성 2배를 함께 쓸 때 중간 화면과 원본의 표시 목표를 화면 갱신 두 번 간격으로 맞춥니다. 늦게 도착한 화면은 표시 시각을 다시 계산합니다.
- **Vulkan 출력 대기** — 원본을 바로 제출할 수 있으면 첫 대기 시간을 생략합니다. 화면 버퍼가 부족할 때는 그래픽 처리가 오래 막히지 않도록 잠금을 풀고 다시 시도합니다. GPU 작업 완료 확인은 유지합니다.
- **성능 로그** — 중간 화면과 원본의 제출 수, 표시 시각이 확인된 수와 지연을 구분합니다. 그래픽 명령 처리에 쓴 CPU 시간, 대기열이 빈 시간, 동기화 대기와 프레임 간격 조정 시간도 기록합니다.

해상도, GSR, 안티앨리어싱과 프레임 생성 설정은 유지합니다. 이번 버전의 Y700 실기 성능은 아직 측정하지 않았습니다. 비교할 때는 한 번 재시작한 후 같은 장소와 전력 모드에서 확인하세요.

## 1.07 변경 사항

- **그래픽 명령 처리**. Android에서 다음 명령을 복사하는 작업과 이전 명령을 Vulkan으로 실행하는 작업이 서로 다른 잠금을 사용합니다. 제출 순서와 동기화 지점은 유지합니다. 셰이더 정보는 완성된 뒤 한 번에 반영하고, 텍스처를 해제하기 전에 다른 작업이 다시 사용하는지 확인합니다.
- **텍스처 전송**. 크기와 형식이 같은 텍스처의 배치 계산을 재사용합니다. CPU가 큰 BC 텍스처의 압축을 풀어야 할 때는 기존 보조 스레드와 나눠 처리합니다. GPU가 직접 읽는 BC 텍스처는 압축을 유지합니다.
- **느린 프레임 분석**. 화면을 제출하는 스레드의 CPU 시간과 그래픽 명령 제출, 화면 버퍼 확보, 동기화 대기를 구분합니다. 로그를 내보내면 이 기록도 포함됩니다.

해상도, 안티앨리어싱, GSR과 프레임 생성 설정은 유지합니다. Y700에서의 개선 폭은 아직 측정하지 않았습니다. 첫 실행에서는 캐시가 갱신될 수 있습니다.

## 1.06 변경 사항

- **게임 명령 처리**. 연속된 그리기와 상태 변경 명령을 최대 16 KiB씩 복사합니다. 객체의 상태를 보관하거나 동기화해야 하는 지점은 따로 처리합니다. 안드로이드에서 값이 항상 0인 성능 카운터를 반복 조회하던 부분도 줄였습니다.
- **텍스처 전송**. 한 장씩 처리하던 배열과 큐브 텍스처 중 같은 크기의 레이어를 연속으로 읽을 수 있는 경우, 같은 밉 레벨의 총 크기가 512 KiB 이상이면 기존 보조 스레드와 작업을 나눕니다. 보조 스레드를 쓸 수 없을 때는 순차 처리합니다.
- **셰이더 준비**. 캐시 갱신 도중 프레임이 계속 늦어지면 계산과 그래픽 파이프라인을 준비하는 추가 작업자들이 잠시 양보합니다. 기기에서 직접 사용한 목록을 먼저 처리하고, 첫 두 작업자는 계속 진행합니다. 상황에 따라 전체 준비 시간은 길어질 수 있습니다.
- **로그**. `submit_frames`에서 명령을 복사하는 시간과 잠금 대기를 구분합니다. `tex_slow`에 레이어 수와 보조 작업 대기 시간을 추가했고 `prewarm_complete`에 준비 결과가 남습니다.

해상도, GSR 1, 안티앨리어싱, 그림자와 프레임 생성 설정은 유지합니다. 첫 실행에는 캐시 갱신이 진행될 수 있습니다. 게임을 한 번 더 실행해 같은 장소와 전력 모드에서 비교하세요. Y700 실기에서 30 FPS 유지 여부는 아직 확인하지 못했습니다.

## 1.05 변경 사항

1. **캐시 저장과 복구**. 플레이 중 새로 만든 그래픽·계산 파이프라인을 기기에 기록합니다. 쓰기 실패 시 제한된 수의 항목을 보관해 재시도하고, 끝이 잘린 목록은 다음 기록 전에 복구합니다. 작은 변경도 플레이 중 약 2분 뒤 백그라운드에서 확인해 커진 드라이버 캐시 파일을 갱신합니다. 앱 종료나 저장 공간 부족으로 일부 기록이 빠질 수 있습니다.
2. **시작 준비 순서**. 최근 두 번의 플레이에서 공통으로 사용한 그래픽 파이프라인부터 준비합니다. 유효한 항목이 64개 미만인 기록과 불완전한 기록은 순위를 정할 때 제외합니다.
3. **성능 로그**. 약 300프레임마다 `draw_window`에 그리기 횟수와 대기, 파이프라인 생성 시간을 기록합니다. 병렬로 처리한 생성 시간의 합은 한 프레임에서 기다린 시간과 다를 수 있습니다.
4. **도시 구간의 반복 작업**. 셰이더의 텍스처 개수를 미리 계산하고, 조회할 대상이 없는 경우 잠금을 생략합니다. 정점 입력과 셰이더가 그대로인 연속 그리기에서 같은 계산을 줄입니다.
5. **GSR2 NEXT 입력 확인**. `temporal_probe`는 3D 장면과 크기가 맞는 깊이 및 2채널 버퍼 사용 횟수를 기록합니다. 화면을 복사하지 않습니다. 모션 벡터와 지터는 아직 확인되지 않아 GSR2 NEXT 선택 항목은 없습니다.

1.0의 해상도, GSR 선명도, 약한 FXAA, 프레임 생성 설정을 유지합니다. Y700 4세대 밸런스 모드의 720p·30 FPS는 목표치입니다. 비교할 때는 같은 길을 같은 설정으로 이동하고, 첫 비교는 프레임 생성을 끈 상태에서 진행하세요.

## 1.0 변경 사항

0.9의 해상도, GSR 선명도, 약한 FXAA와 프레임 생성 설정을 유지합니다. 이번 변경은 [Elden Native의 Vulkan 작업](https://github.com/0xm3trix/elden-native/blob/e615918ee4ebc62fe2eb3da34baa729ef2c81896/TESTING.md)을 참고해 오카리나의 명령 기록 방식에 맞췄습니다.

1. **텍스처와 샘플러**는 필요한 값만 직접 읽습니다. 셰이더에 C2 표 전체가 필요할 때는 각 행의 값과 빈 칸을 한 번에 써서 중복 초기화를 줄입니다.
2. **GPU 동기화**는 같은 명령 버퍼에서 동일한 전역 메모리 장벽이 바로 이어질 때만 하나로 합칩니다. 이미지 레이아웃 전환, 버퍼별 동기화와 이벤트는 유지합니다.
3. **작은 Vulkan 명령**은 이미 대기열에 있는 것만 최대 8개씩 순서대로 처리하고 읽은 위치를 한 번에 갱신합니다. 묶음이 채워지기를 기다리지 않습니다.
4. **병목 분석 로그**에 원본 프레임 간격과 게임 스레드, 렌더링 CPU, GPU의 소요 시간을 기록합니다. 같은 장소와 전력 모드에서 비교하세요. 실기 30 FPS 유지와 발열 개선 폭은 아직 측정하지 않았습니다.

## 0.9 변경 사항

해상도, GSR 선명도, 약한 FXAA의 보정 강도와 저장된 설정을 그대로 유지합니다.

- **원본 30 FPS 우선**을 켜면 고부하에서 잠깐 프레임 생성을 멈춰 효과를 확인합니다. 원본 프레임 시간이 2ms 이상 줄고 평균 35ms 이내일 때만 중단을 유지합니다. 효과가 없으면 곧바로 생성을 재개하고, 부하가 가라앉기 전에는 같은 시도를 반복하지 않습니다. 기본값은 꺼짐입니다.
- 큰 2D 텍스처를 불러올 때 보조 스레드 하나가 메모리 복사를 나눠 맡습니다. 작은 텍스처는 기존 방식으로 처리합니다.
- **GSR과 FXAA**에서 인접 픽셀이 같은 값을 다시 읽는 횟수를 줄였습니다. GSR에서 FXAA로 바로 이어지는 경우 두 단계 사이의 GPU 동기화 범위도 줄였습니다.

기기별 효과는 달라질 수 있습니다. 같은 장면과 전력 모드에서 원본 프레임(`source_fps`)과 생성 프레임을 포함한 표시 속도(`present_fps`)를 구분해 비교하세요.

## 0.8 변경 사항

기존 안티앨리어싱과 프레임 생성 설정은 유지됩니다. 720p에서 계단이 눈에 띈다면 **Snapdragon GSR → GSR 선명도 1.6 → 안티앨리어싱 ‘약한 FXAA’**를 먼저 권합니다. 선명도와 안티앨리어싱은 게임 중 **사이드 메뉴 → 화면**에서 바로 비교할 수 있습니다.

- **약한 FXAA**는 HUD를 그리기 전에 FXAA 보정 결과를 65% 섞습니다. 움직이는 얇은 선의 반짝임은 남을 수 있습니다. 기존 ‘기본 + FXAA’는 그대로입니다.
- **GSR 직접 출력**이 켜져 있고 GPU가 지원하면 GSR과 약한 FXAA 사이의 중간 버퍼에 픽셀당 32비트를 사용합니다. 색이 이상하면 직접 출력을 끄고 게임을 다시 시작하세요. 기존 64비트 방식으로 비교할 수 있습니다.
- **원본 30 FPS 우선**은 런처에서 켜고 게임을 시작하세요. 30 FPS 제한과 프레임 생성 2배를 함께 쓰는 경우 GPU 부하가 계속 높아지면 중간 프레임 생성을 잠시 멈추고 회복 시 다시 켭니다. 기본값은 꺼짐입니다.
- 텍스처 변환과 업로드에서 메모리 할당과 복사 명령을 줄입니다. 지원되는 렌더링 경로에서는 캐시에서 제거됐던 일부 그래픽 파이프라인을 병렬로 복구하고 바인딩할 때 완료를 확인합니다.

해상도와 클럭 정책은 바꾸지 않았습니다. 실제 Y700의 프레임, 화질과 소비 전력은 장면과 기기 상태에 따라 달라집니다. 같은 장면에서 한 옵션씩 바꿔 로그의 `source_fps`를 비교하세요. `present_fps`에는 생성한 프레임도 포함됩니다.

## 0.7 변경 사항

목표는 혼잡한 장면에서 CPU가 반복하는 작업을 줄이는 것입니다. 기존 해상도, 그래픽 설정, 프레임 제한과 클럭 정책을 유지합니다.

- Vulkan에 연속해서 전달할 수 있는 셰이더 데이터 갱신 요청을 모아서 보냅니다.
- ARM64에서 256바이트 이상인 16·32비트 인덱스의 복사와 범위 계산을 NEON으로 한 번에 처리합니다.
- 같은 명령 버퍼 안에서 버퍼 위치와 텍스처 등 모든 연결 정보가 일치하면 기존 디스크립터 세트를 다시 사용합니다.
- 플레이 중 프레임이 계속 밀릴 때 기존 캐시의 컴퓨트 파이프라인을 준비하는 작업자 수를 일시적으로 줄입니다. 첫 컴파일과 우선 준비 목록은 유지합니다.
- ARM64 빌드의 텍스처 배치 계산 및 변환 코드에 컴파일러 최적화 수준 `-O2`를 적용합니다.

로그에는 Android 게임 모드와 발열 상태 단계, 절전 여부를 추가했습니다. 제조사 성능 모드와 Android의 보고값은 다를 수 있습니다. Y700 4세대의 지속 성능과 전력 차이는 같은 장소와 동일 설정에서 별도로 비교해야 합니다.

## 0.6 변경 사항

런처 왼쪽 위와 게임 설정의 양피지 위에 파란 오카리나만 표시합니다. 별도의 게임 표지가 있으면 유지합니다. 안드로이드 앱 아이콘에도 투명한 원본 그림을 사용합니다.

**홈 화면에 배경 없이 놓으려면** 홈 화면의 빈 곳을 길게 누른 뒤 **위젯 → Ocarina Android → 1×1**을 선택하세요. 일부 홈 앱은 일반 아이콘에 자체 배경을 추가합니다. 위젯은 그림을 직접 표시하며 탭하면 앱 아이콘과 같이 실행됩니다. 주기적인 백그라운드 갱신은 없습니다.

- **프레임 생성 2배**에서 중간 화면을 만들 때 8×8 픽셀이 주변 움직임 정보 네 개를 공유합니다. 해상도와 기존 설정은 유지합니다.
- **Vulkan**에서 화면을 그릴 대상이 바뀔 때 기록과 제출 대기열이 모두 비어 있으면 일부 명령을 더 일찍 보냅니다.
- **FXAA 또는 FSR 1 선명화**가 마지막 단계이고 기기가 지원하면 결과를 최종 이미지에 직접 씁니다. GSR 단독 직접 출력은 0.5와 같습니다.
- **로그 내보내기**에서 100ms를 넘는 지연의 화면 출력 대기와 게임 쪽 작업 시간을 구분해 볼 수 있습니다. 실제 성능 차이는 기기와 장면에 따라 달라집니다.

## 0.5 변경 사항

720p 렌더링과 GSR 출력 해상도를 그대로 유지합니다. 기존 설정도 그대로 사용합니다.

- 프레임 생성에서 먼저 정지 여부를 검사합니다. 움직임이 있는 블록은 인접 후보가 같은 위치에서 읽는 색상을 공유합니다. 탐색 범위와 정밀 탐색은 유지합니다.
- Vulkan에서 조건이 맞는 정점·픽셀 셰이더 설정을 한 번에 바인딩합니다. 반복되는 컴퓨트 셰이더 조회도 캐시하고 GSR 대체에 성공하면 사용하지 않는 원본 파이프라인 생성을 건너뜁니다.
- 프레임 생성 중 원본 복사가 끝나면 게임이 다음 화면을 준비할 수 있게 했습니다. HUD가 켜진 RGBA8 경로에서는 화면 확대, 검은 여백, HUD를 한 번에 그립니다.
- GPU에 남은 작업이 적으면 Vulkan 명령을 기록하는 스레드를 더 일찍 깨웁니다. 지원 기기에서는 Android 성능 힌트에 새 작업 스레드를 더 빨리 포함합니다.
- 앱 아이콘을 파란 오카리나로 교체했습니다.

**성능을 비교할 때** 같은 장소에서 같은 카메라 방향과 프레임 제한을 사용하세요. 30 FPS에 필요한 시간은 프레임당 33.33ms입니다. 로그의 `source_fps`는 게임 원본, `present_fps`는 생성한 화면까지 합친 수치입니다. 혼잡한 장면에서 30 FPS 유지나 4~5ms 단축은 실기에서 아직 확인되지 않았습니다.

## 0.4 변경 사항

- 런처는 기기의 회전 설정에 따라 세로와 가로를 지원합니다. 세로에서는 표지와 시작 버튼 아래에 설정을 배치했습니다. 게임은 가로로 실행합니다. 게임 준비 화면과 사이드 메뉴에도 양피지 질감과 같은 색의 선택 표시를 적용했습니다.
- **조작 → 진동 테스트**는 게임패드에만 0.3초 신호를 보냅니다. 진동을 켜고 강도를 0보다 높여 주세요. 신호 전송만으로 실제 모터 작동을 확인할 수는 없습니다. 플레이 중에는 `rumble_request=1`의 `route=controller`가 패드, `body`가 본체, `none`이 장치 없음, `error`가 요청 실패를 뜻합니다.
- **GSR 선명도**를 런처와 게임 메뉴에서 조절할 수 있습니다. 기본값은 2.0입니다. 720p에서 윤곽을 더 또렷하게 보려면 2.2를 시험하고 움직임에 따라 반짝이면 2.0 또는 1.6으로 낮추세요. GSR을 사용할 때만 적용됩니다.
- **GSR 직접 출력**은 지원 GPU에서 기본 안티앨리어싱을 쓸 때 중간 화면 복사를 한 번 줄입니다. 실제 선택은 로그의 `[vk] upscaler: SGSR direct=1`에서 확인하세요. 0이면 기존 처리를 시도합니다. 화면 이상이 있다면 끄고 게임을 다시 시작하세요.
- ARM64에서 그래픽 명령 기록과 화면 출력을 담당하는 코드를 추가 최적화했습니다. 반복되는 Vulkan 포맷 조회를 GPU별로 캐시합니다. 프레임 생성은 화면 일부만 사용되는 경우 그 영역만 원래 크기로 복사합니다.

### 720p 성능 비교

같은 마을에서 카메라를 같은 방향으로 두고 **시스템 드라이버 · 720p 고정 · 30 FPS · Snapdragon GSR · 기본 안티앨리어싱**으로 비교하세요. 먼저 프레임 생성을 끄고 캐시 준비가 끝나면 1분간 이동하세요. 다음에는 같은 경로에서 직접 출력만 바꿔 보세요. 프레임 생성은 별도 비교하세요. 30 FPS를 유지하려면 원본 한 장을 약 33.3ms마다 완성해야 합니다. 표시 프레임 수가 높아도 원본이 느려질 수 있습니다.

### 셰이더와 캐시

게임 준비 시 만든 셰이더는 앱 외부 파일 영역의 `games/0400486024DEC000/spv.pack` 또는 `spv/`에 있습니다. Vulkan 파이프라인 캐시는 앱 전용 내부 영역의 `files/cache/0400486024DEC000/`에 있습니다. 두 캐시를 지우지 마세요. 업데이트나 드라이버 변경 후에는 다시 준비할 수 있습니다. 이번 버전은 백그라운드 준비 시 해당 기기에서 사용한 그래픽 파이프라인을 제공된 계산 목록보다 먼저 처리합니다. `warm_done`과 `warm_total`은 조회와 생성이 모두 포함된 진행 수치입니다.

## 0.3 변경 사항

- [원본 v0.2.0의 풀 파편 수정](https://github.com/steinpdh/ocarina-native/commit/5475f484d9b61de742edc493aa261d5187090b87)을 반영했습니다. 셰이더에서 누락된 입력의 기본 알파를 바로잡습니다.
- **성능 HUD → 가로형**을 런처와 사이드 메뉴에서 선택할 수 있습니다. 표시 폭에 맞춰 한 줄에 들어가는 항목만 보여 줍니다.
- 1회 처리로 끝나는 GSR 경로는 보조 버퍼를 따로 할당하지 않습니다. RGBA8 UNORM 화면에서는 생성 프레임도 같은 형식으로 저장하고, 지원하지 않으면 기존 부동소수점 경로를 사용합니다. 실제 FPS와 소비 전력은 기기에서 확인해야 합니다.

</details>

## 30 FPS와 프레임 생성

Y700 4세대에서는 시스템 기본 드라이버, **30 FPS**, 프레임 생성 끔으로 먼저 확인하세요. 0.1에서 24 FPS를 저장했다면 직접 30 FPS를 선택하세요. 런처와 게임의 주사율이 다르면 프레임 제한 선택지도 달라집니다. 주사율을 알 수 없으면 60·40·30·24·20 FPS와 제한 해제가 표시됩니다. 제한 해제는 실제 부하에 맞춰 표시 간격을 조절합니다. 120Hz에서 30 FPS는 화면 갱신 4번당 1장입니다.

기본 드라이버에서 화면을 옮길 때 원본 앱의 필터링 경로를 사용합니다. 프레임 생성 중에는 변화가 작은 영역의 계산을 줄이고, 표시 시각이 지난 뒤 더 새 원본이 준비돼 있으면 밀린 화면 대기를 줄입니다. 실제 개선 폭과 화면 오류 여부는 기기별로 확인이 필요합니다.

**프레임 생성 2배 (실험)**는 기본으로 꺼져 있습니다. 게임을 30 FPS로 제한하고 60Hz 이상 화면에서 사용해 보세요. 사이드 메뉴에서도 재시작 없이 켜고 끌 수 있습니다. 화면 두 장의 움직임을 추정해 중간 프레임을 만드는 Vulkan 구현입니다. 별도 DLL은 필요 없습니다. 게임 로직과 입력 주기는 원래 속도를 유지합니다. 실제 화면에 매초 60장이 표시된다는 보장은 없습니다. 빠른 회전이나 글자 주변에 잔상이 생기거나 입력 지연·전력 소모가 늘 수 있습니다.

| 설정 | 처리 방식 |
| --- | --- |
| 게임 기본 | 게임 자체 NDSR 네트워크. 지원 기기에서 일부 연산을 NPU로 처리할 수 있습니다. |
| 바이큐빅 | 단순한 크기 변환 |
| Snapdragon GSR | GSR 1 공간 확대 |
| AMD FSR 1 | EASU와 RCAS 공간 처리 |

이 버전은 FSR 4.1을 제공하지 않습니다. 프레임 생성은 업스케일러와 별도로 동작합니다. 시작할 때는 기본 화질과 30 FPS로 두고 프레임 생성만 바꿔 같은 장소에서 비교하세요. 프레임 생성은 원본 게임의 처리 속도를 높여 주지 않습니다.

## 로그와 확인 범위

런처 상단과 게임 사이드 메뉴에서 **로그 내보내기**를 선택하세요. 현재와 직전 실행에서 필터링한 성능·오류 기록과 앱 버전, Android SDK 버전, 기기 모델을 TXT로 내보냅니다. 게임 파일과 세이브, 전체 시스템 로그는 포함하지 않습니다.

- **Google Drive로 공유**를 누르면 Drive 앱에서 계정과 폴더를 골라 저장할 수 있습니다. Drive가 없으면 Android 파일 저장 화면이 열립니다.
- **갱신할 로그 파일 연결…**을 선택해 Drive에 `Ocarina-Android-latest.txt`를 한 번 저장하세요. 해당 위치가 권한 유지를 지원하면 다음부터 **연결한 로그 파일 갱신**을 누를 때만 같은 파일을 덮어씁니다. 별도 기록을 남기려면 **텍스트 파일로 저장…**을 이용하세요. **파일 연결 해제**는 저장한 파일을 삭제하지 않습니다.
- 기록이 없으면 기존 파일을 덮어쓰지 않습니다. 자동 전송은 없으며, 동기화 완료 여부는 Drive 앱에서 확인하세요.

- `[perf] stage_window`는 기본 프레임 제어 경로에서 약 10초마다 기록합니다. `frame_p95_ms`와 `frame_p99_ms`는 원본 프레임 간격의 95·99백분위수입니다. `game_p95_ms`는 대기를 뺀 게임 스레드 추정치, `host_cpu_p95_ms`는 프레임마다 재생·기록 스레드 중 긴 CPU 시간의 95백분위수, `gpu_p95_ms`는 완료된 GPU 작업 표본의 95백분위수입니다. 세 구간은 겹치므로 더하지 마세요.
- `pressure30`은 설정한 상한과 관계없이 33.33ms를 넘긴 표본이 5%보다 많은 구간을 표시합니다. `game`, `host`, `gpu`, `multiple`, `none` 중 하나이며, 한 구간이라도 유효 표본이 90% 미만이면 `unknown`입니다. `-1`은 결측값입니다. 병목을 찾기 위한 참고값입니다.
- `c2_full_fills`는 C2 전체 생성 횟수, `barriers_folded`는 합친 장벽 수, `read_updates_saved`는 절약한 대기열 읽기 위치 갱신 횟수입니다. 비교용으로 `DM_VK_REC_FOLD=0` 또는 `DM_VK_REC_SMALL=0`을 사용하면 해당 최적화를 따로 끌 수 있습니다.
- `source_fps`는 원본 프레임 속도이고 `present_fps`는 성공한 화면 제출 속도입니다. 패널에서 실제로 표시한 횟수와 다를 수 있습니다.
- `[perf]`에서 `driver`와 `acquire_ms`, `present_ms`, `finish_ms`를 비교하세요. 드라이버가 실제 표시 시각을 보고할 때만 `display_fps`와 `display_gap_max_ms`를 해석할 수 있습니다. `display_gaps=0`이면 측정값이 없습니다.
- `[fg]`의 `generated`는 보간한 프레임 수입니다. `fallback=original`은 원본 화면으로 돌아간 상태입니다.
- 화면 전체를 덮는 경우 불필요한 지우기 작업을 생략합니다. 게임이 백그라운드로 가면 센서와 HUD 조회를 멈추고, 돌아올 때 FPS 집계를 새로 시작합니다.

안드로이드 가상 기기와 소프트웨어 Vulkan으로 검사한 버전입니다. Y700 4세대에서 실제 게임의 장시간 안정성, NPU 동작, 체감 지연 및 배터리 소모는 아직 확인하지 못했습니다.

## English

For a frameless home screen shortcut, long-press an empty space and add the **Ocarina Android 1×1 widget**. Some launchers apply their own background to regular app icons.

[Download Ocarina Android 1.9.20](https://github.com/Zbes/ocarina-native/releases/download/1.90.20/ocarina-native-z-1.90.20.apk). Install over versions 0.1 through 1.9.19 without uninstalling. Starting with 0.2, use **Update** in the launcher for future stable releases, then confirm with Android. From 1.3.1, opening the launcher checks GitHub for a newer stable release. A gold **Update available** button (**NEW** on narrow screens) appears when one is available. Checks reuse results for ten minutes and retain an offline notice for up to a day. Manual checks always refresh. Downloads and installation require confirmation. The app checks the APK hash, size, identity, version and signer. The system driver uses the upstream filtered blit. The recommended settings are the launcher's **performance presets**: **Smooth** (recommended) is a 720p ceiling, a 40 FPS cap, frame generation off, the game's own upscaler with **NPU on**, variable resolution on and low shadows. The game's own upscaling differs clearly with the NPU on versus off, so turn the NPU on with it (without the NPU runtime installed it runs on the GPU until then). **Quality** is the same combination with the ceiling raised to 810p, the game's own size, and **FG 60** is a 30 FPS cap, 2x frame generation with Prioritize 30, Snapdragon GSR and a 630p ceiling. FG 60 needs the source to hold 30 fps; in heavy scenes the source slips and the generated cadence with it. All three also set fast CPU cores on and Original anti-aliasing; applying asks first, backs up your current settings for **Restore previous settings**, and never changes docked mode's resolution. The defaults still carry the FG 60 combination and saved choices are kept, though a default also reaches an existing player who never saved that setting. This fork installs alongside upstream. Export the original save to ZIP, prepare your own game in the new app, then import the ZIP. Keep the old app until you have checked your progress.

The launcher shows **1.9.20**. The Android version and GitHub tag are **1.90.20** for compatibility with the in-app updater.

Builds through 1.9.1 were play-tested on a Lenovo Legion Y700 Gen 4 (Snapdragon 8 Elite, 16 GB). Versions 1.9.2 through 1.9.20 still need on-device gameplay testing. A full playthrough and other devices remain unverified. For the recommended combination, apply **Smooth** above in handheld mode; **Quality** raises only the ceiling to 810p, and **FG 60** keeps 2x generation at a 30 FPS cap for 120 Hz displays (a 40 FPS cap cannot split evenly at 120 Hz with generation). The presets as combinations have not been measured on a device yet. Heavy scenes may drop below 30 FPS or briefly stall.

Version **1.9** adds **Scene transition optimization** to the launcher. It starts restoring known pipelines earlier in the order used on the last route, combines compatible attachment clears, and reduces repeated checks while waiting for event publishers. With progressive textures on, eligible large arrays can be staged before use, and small low-value disk lookups are reduced. The renderer checks the original data before reuse. Turn off scene optimization and restart the game to restore the prior behavior. The separate progressive texture option keeps its existing value. No change to game preparation tools is required.

Version **1.8.8** stages medium GPU allocations within the existing memory budget, checks retained layer residency before reusing large textures and revisits private pages in small steps during quiet periods. It spreads optional work during upload bursts and adapts frame generation earlier under sustained pressure at the 30 FPS target.

Version **1.8.7** keeps two dedicated array slots and extends eligible two-layer reads to four or eight layers across presents. The renderer checks source bytes before reusing prepared data across staging buffers. The reader hints the next file range. Optional texture restores back off during upload bursts. Core assistance can temporarily widen the allowed CPU mask of one busy worker while the game waits. The disk cache defaults to 4 GB and respects explicit choices. Enable progressive texture loading and restart the game to test.

Version **1.8.6** reserves space for costly two-layer reads when memory permits. A live file mapping can extend a single-layer job while keeping the first layer available. Diagnostics separate full and partial reuse and identify deferred attempts. Low-yield small reads yield to large textures. Long guest waits record a separate CPU sample for the signalling worker when available. Enable progressive texture loading, restart the game and retain existing caches.

Version **1.8.5**. The first launch can import validated texture cost history from the official 1.8.4 build. Compatible builds share this history. Expensive single-level arrays can stage two complete layers when memory and mapping limits allow. Selected previews start background work for full detail. Deferred registrations can reclaim idle slots, and small reads use learned costs. The renderer still checks the live source before copying prepared data.

Version **1.8.4**. Progressive loading can reuse verified parts of a prepared texture for both the preview and later full-resolution slices. Late demand and cancelled array reads no longer count as unused work. A split read prioritizes the first preview mip within the existing budget. Eligible single-level textures can be decoded ahead at their original resolution. During busy scene changes, a bounded queue retries up to two registrations per present in free slots.

Version **1.8.3** accepts compatible views and layer subsets for opt-in progressive streaming. A recycled pool ID no longer carries the prior texture’s access classification. Upload bursts temporarily defer optional detail restoration. Large array reads can continue from their first use, and small adjacent reads can share a request. Compatible builds can reuse verified pipeline preparation markers. An upgrade from an older marker may still need a background refresh.

Version **1.8.2** extends opt-in progressive loading to eligible pool IDs. Compressed arrays can show the lower mips while base layers upload over multiple presents. Exact reads still require full resolution. Background preparation now continues large arrays and prioritizes a bounded set of small reads at registration. The existing CPU option permits brief access to faster cores for measured CPU-bound frame producers at 30 FPS.

Version **1.8.1** broadens progressive loading for eligible compressed 2D textures and changes how the worker stages array layers under memory pressure. It scales the HUD with the Android window. For a wired Xbox-mode pad, enable **USB Xbox rumble (experimental)**, grant USB access and tap **Test rumble**. Leave this option off for HID and Bluetooth. Both experiments default to off. Device-specific rumble and latency improvements remain unverified.

Version **1.8** separates handheld and experimental docked 3D settings from an optional final Android window cap. Progressive textures are opt-in and may briefly soften eligible compressed surfaces. Other changes target large array prefetch, validated segment reuse, loading-time disk writes, memory preparation, queue wakeups, Vulkan attachment loads, buffer metadata and frame interpolation. Actual gains require device testing.

Version **1.7** prepares large arrays in layers, prioritizes slow source reads and reuses validated disk segments. On eligible devices one retired buffer may be recycled for a matching allocation. Mip levels share one parallel upload batch. Worker diagnostics track nested waits and CPU time. Resolution, scaling and the Off / 4 GB / 8 GB cache options are unchanged.

Version **1.6.2** stages two more image sizes when memory allows, groups inline resource bindings and adapts worker placement and draw batching to measured load. Large textures can reuse ready layers while the cache writer is still copying. Choose Off, 4 GB (default) or 8 GB. Existing 2 GB limits move to 4 GB, 16 and 32 GB to 8 GB. Off stays off.

Version **1.6.1** schedules CPU-active workers, spreads age-based resource retirement when memory allows, prioritizes demand over speculative texture reads and reduces redundant Vulkan work. Frame generation evaluates completed GPU measurements from the same mode. Resolution and quality defaults are unchanged.

Version **1.6** keeps validated static texture conversions and repeated load sequences in private storage across restarts. Check the stored size or clear only this cache after quitting. The background writer skips redundant compression and drops writes under load. First visits and GPU uploads can still stall. Delivery counts in the log are separate from disk hits and cold-cache estimates.

Version **1.5.5** shows the previous NPU result in the launcher and the current run in the side menu. A successful inference is required for active status. The GPU reuses a prewarmed compute pipeline for split and ordinary dispatches. Large texture arrays get earlier file hints and demand copies take priority. Where GPU timestamps are available, sustained imbalance can change the split by one workgroup row on the next launch.

Version **1.5.4** pairs NPU with Game's own in both menus. It checks HTP availability through QNN, overlaps GPU rows with NPU work when supported and keeps GPU rendering available during preparation. Optional FXAA can write the packed output directly on compatible devices. Large array uploads request upcoming file pages from the background reader when memory allows. The NPU switch records a request. Check the runtime state and increasing `npu_success` counts to confirm execution.

Version **1.5.3** prepares a spare buffer ahead of GPU pool placement, warms file pages for medium textures and retries late mappings. Nearby and overlapping reads can share a request. Queue notifications skip unrelated waits. GSR 1 checks the actual output format before choosing direct storage. See `sgsr_route` in exported logs. Gameplay on physical devices still needs verification.

Version **1.5.2** adds bounded read-ahead for small textures, merges adjacent file reads, shortens the search for waiting game threads and prioritizes the real frame when a generated midpoint is overdue. The tiled GSR 1 shader loads a smaller green-channel patch at 630p and 720p with 1080p output. To test NPU inference, select the game's own upscaler and enable NPU. Check for an increasing `npu_success` count in `upscale_activity`.

Version **1.5.1** prepares eligible 2D images at first use without waiting for a previous encounter. When there is enough free RAM, the renderer can retain one compatible large allocation after the GPU finishes with it. RAM saver disables this reserve. The renderer spreads large uploads across its existing workers and can read file-backed data ahead of demand. These changes preserve image quality and resolution. No game files are included.

Version **1.4** uses **1.40** for the Android package, tag and APK filename so that 1.3.9 can detect and install the update. The updated launcher displays 1.4. The renderer can predecode file-backed layers of large storage images with a live byte check, reserve space for large arrays and back off after unused predictions. It reuses up to eight vertex input plans, avoids redundant descriptor binds and can import a full replacement buffer directly during pool merges. CPU clients can check completed submissions earlier while GPU fence waits and queue ordering remain in place. Resolution, texture quality and RAM saver choices remain unchanged.

Version 1.3.9 uses the same label for the launcher, Android and GitHub. The renderer retries late file mappings and can prepare complete array layers from a partial file range or a freshly copied packaged texture. It checks the live bytes on use. Recent demand order guides prefetch priority. On 16 GB devices with sufficient memory and RAM saver off, short upload bursts can raise the preparation limit from 31 to 55 MiB. A separate retention budget adapts to recent reuse. Fresh staging pages can be touched in the background and the geometry allocator skips repeated range scans. There is no change to resolution or texture quality.

Version 1.3.8 uses tag and package version 1.30.8. On first entry, the renderer can prepare complete layers from the start of a large texture array and validate the original bytes before reusing them. Registered textures get priority. Eligible pool merges share copying with an existing worker. Private staging cleanup can run after GPU completion is announced. RAM saver defaults to Off above 12 GB, Saver above 8 through 12 GB, and Strong up to 8 GB. You can override Auto in Game settings. It takes effect on the next game start and keeps resolution and texture detail unchanged. Smaller caches may reload more often. Support for 8 GB is experimental.

Frame limits reflect the current display. A saved request stays available after a mode switch. The arrow gives the timing limit, not a measured frame rate. A 120 Hz display can space a 30 FPS source and its intermediate frames evenly. Odd refresh counts such as three at 90 Hz can yield uneven spacing.
Version 1.3 prioritizes required pipeline jobs, remembers slow builds, reduces short command copy and wake overhead, batches compatible Vulkan state and retargets texture read-ahead.



Version 1.2.1 targets texture stalls with limited read-ahead after a page fault and reuses idle Vulkan staging buffers for large arrays. It records which guest thread signalled long waits. Adaptive frame generation at 30 FPS / 120 Hz can advance an intermediate frame by about 0.52 ms when spacing is uneven and GPU readiness allows. Original frame targets, resolution and image quality settings are unchanged.

Version 1.2 narrows address wait searches, prepares extra Vulkan upload buffers within the existing 128 MiB pool when at least 5 GiB is available, and reduces speculative texture reads when few are used. Adaptive 30 FPS / 120 Hz interpolation can make smaller midpoint adjustments when GPU timing allows. Original frame targets are unchanged.

<details>
<summary>Test build history</summary>

Version 1.194 batches consecutive vertex buffer changes and splits draw timing into four parts. It adds bounded read-ahead for medium mip chains and small arrays, and divides large texture array uploads into smaller jobs. Adaptive 30 FPS / 120 Hz frame generation can recover one source frame sooner after an isolated late frame. It never interpolates across that gap. Resolution, shadows and upscaling stay unchanged. Performance on the Y700 Gen 4 still needs device testing.

Version 1.193 reduces repeated scheduler scans, measures time from address signals to wait return, prefetches selected small mip chains and reuses Vulkan event records. The 30 FPS / 120 Hz interpolation trial now alternates shorter comparison groups and considers recent GPU readiness. No resolution or driver changes. Minimum frame rates and stutter still need testing on the Y700 Gen 4.

Version 1.192 records guest main-thread CPU and wait times, batches command snapshots, reuses mip copy plans and checks whether earlier midpoint timing improves frame spacing. When the adjustment underperforms, the app pauses it for eight seconds while keeping adaptive frame generation available. Resolution and driver settings are unchanged. On-device performance still needs testing.

Version 1.191 expands command lookup, reuses validated texture references and recent matching Vulkan descriptor sets, and adjusts the timing of generated frames at 30 FPS on 120 Hz displays. Rendering and driver settings are unchanged. In-game performance still needs testing on a physical device.

Version 1.19 reuses vertex format decisions, prepares up to 48 MiB of staging buffers inside the existing 128 MiB pool when memory permits and reduces descriptor lookup and command allocation work. Adaptive 2x generation can correct repeated short and long gaps on a 120 Hz display at 30 FPS. Rendering and driver settings are unchanged. Performance on the Y700 Gen 4 still needs a matched gameplay test.

Version 1.18 compares original and adjusted presentation targets and tracks queue submission and display intervals. At 30 FPS on 120 Hz it can trim up to 1 ms of optional spacing after repeated late originals. It also adds bounded small texture read-ahead, avoids redundant fence notifications and reports queue and GPU waits separately during hitches. Rendering settings are unchanged. Performance on the Y700 Gen 4 still needs a matched gameplay test.

Version 1.17 reserves 1.25–2.5 ms for preparing the paired original when spacing frames at 30 FPS on a 120 Hz display. Large texture arrays get separate read-ahead opportunities. Compatible uploads reuse idle staging blocks and combine packed layers by mip. The ARM64 command queue recycles more small allocations and skips notifications when no client is waiting. Resolution, upscaler and anti-aliasing settings are unchanged. Performance on the Y700 Gen 4 still needs device measurements.

In 1.16, the 30 FPS / 120 Hz frame generator uses GPU completion and recent display timing to space paired frames when midpoint reports are missing or closely spaced. Large texture arrays can request a short initial read from the idle worker. The renderer recycles retired command storage and temporarily retains up to two idle upload buffers within the existing pool limit. Resolution, upscaling and anti-aliasing settings are unchanged. Frame pacing and loading stalls still need measurement on the Y700 Gen 4.

In 1.15, repeated missing midpoint reports at 30 FPS on a 120 Hz display can delay acquisition of the paired original by up to one refresh while preserving its presentation target. The renderer resynchronizes display timing after resume, shortens repeated graphics state updates and expands texture read-ahead during bursts of major page faults within the existing budget. Resolution, upscaling and anti-aliasing settings are unchanged. Frame pacing under load and after resume still needs testing on the Y700 Gen 4.

In 1.14, the renderer skips identical state updates and reports time spent in each replay phase. Vulkan image allocation combines compatible queries and ends the search on an exact fit. Texture uploads use space left in the same recording chunk and can keep one idle block for an extra trim cycle after a costly allocation. With adaptive 30 FPS priority enabled, interpolation can continue when the GPU has time to spare and resume sooner after a small improvement in source cadence. Resolution, upscaling and anti-aliasing settings are unchanged. Performance on the Y700 Gen 4 still needs device testing.

In 1.13, short NVN command packets reuse existing storage. Slow replay intervals include phase timings and presentation queue age. Repeated GPU gaps can trigger up to two extra submissions per frame at render target changes. Event waits filter redundant notifications and repeated lookups. Large textures remain eligible for read-ahead checks after the detailed log limit. Graphics settings are unchanged. Performance on the Y700 Gen 4 still needs device testing.

In 1.12, eligible large array uploads and single-texture mip chains share CPU work. After slow uploads with major faults, the app can request file read-ahead at texture initialization. Multi-queue waits poll less often after consistent notifications. Logs capture consecutive hitches and the largest suppressed delay. Graphics settings are unchanged. Performance on the Y700 Gen 4 still needs device testing.

In 1.11 NVN signals avoid private fence allocations while retaining queue order. Eligible large 2D texture arrays share CPU work across layers and process the mip chain together. ARM64 uses a shorter packing path for common Vulkan descriptor writes. Diagnostic logs report wait times and work distribution. Graphics and frame generation settings are unchanged. Performance on the Y700 Gen 4 still needs device testing.

In 1.10 the replay worker adapts its wait interval to how mapped events complete. Slow uploads with major faults can trigger limited background file read-ahead. A lightly queued GPU can prompt an earlier Vulkan recorder wake. Adaptive frame generation remembers recent unsuccessful trials under similar load. Resolution, filtering and saved preferences are unchanged. Frame rates depend on the device and scene.

In 1.09 the queue separates worker and client notifications, ARM64 compares identical draw states in one pass, and small tiled textures reuse mip geometry. Timed interpolation can wake the Android loop on GPU completion. Logs break down waits and slow uploads. Resolution, filtering and the 1.08 display schedule are unchanged. Y700 gameplay performance still needs a matched test.

In 1.08, at a 30 FPS cap on 120 Hz displays with presentation timing, 2× frame generation targets two refreshes between the intermediate image and its original. Late pairs are rescheduled. Buffer acquisition releases the replay lock between short attempts. Logs track presentation IDs and separate replay CPU time, queue waits and pacing. Graphics settings are unchanged. Performance on the Y700 still needs an on-device comparison.

1.07 lets Android capture work while the Vulkan worker replays an earlier submission. It also reuses texture layouts, shares large software BC conversions with the existing worker and separates CPU time from selected graphics calls in the diagnostics. Resolution and graphics preferences are unchanged. On-device performance remains unmeasured.

1.06 batches adjacent NVN commands and shares eligible array and cube texture uploads with the existing worker. During a cache refresh, the extra workers can now yield during graphics preparation too. Your graphics settings and shader translation version stay unchanged. Compare matched scenes after a restart, especially in crowded areas. On-device gains have not been measured yet.

1.05 retries failed cache writes, checkpoints small changes, prioritizes pipelines reused across two sessions and avoids repeated vertex and texture work. Export logs can send filtered text to Google Drive or update a single linked document on demand. The temporal probe counts potential inputs. Motion and jitter are unverified, so GSR2 NEXT remains disabled. Resolution and graphics preferences are unchanged.

1.0 fills C2 texture tables in a single pass when a full table is needed. It folds adjacent identical global memory barriers and groups up to eight available short commands on the recorder. The exported log includes CPU and GPU timing distributions and a 30 FPS budget indicator. Device gains remain unmeasured. Resolution, sharpening, Light FXAA and interpolation settings stay unchanged.

0.9 keeps your resolution, sharpness and Light FXAA settings. The optional 30 FPS guard now checks whether pausing interpolation actually helps. Large 2D texture copies can use one helper thread. GSR and FXAA share nearby samples within each workgroup and use a narrower dependency between consecutive compute passes. Performance depends on your device and scene.

0.8 adds **Light FXAA** in the launcher and in-game picture menu. It mixes in 65% of the filtered result and can use a packed 32-bit GSR intermediate. Turn off GSR direct output and restart to compare with FP16. **Prioritize 30 game FPS** is optional. With 2× and the 30 FPS cap, it pauses interpolation during sustained GPU pressure and probes for recovery. Texture uploads and graphics pipeline restoration also have new fast paths.

</details>

The launcher follows device rotation while the game stays in landscape. Under Controls, **Test rumble** targets only the gamepad for 300 ms. Adjust **GSR sharpness** in either menu. With original AA, compatible GPUs can write directly to the scene output. Check for `SGSR direct=1` in the exported log. Switch it off and restart the game if you see artifacts. The Android build caches Vulkan format capabilities and prioritizes retained graphics pipelines during background preparation. No resolution reduction or sustained 30 FPS is assumed.

Choose a launcher language independently of the game language. **Quick play** opens the prepared game from the app icon. Save first. Back → **Launcher** ends the game and opens settings. **Quit** also closes the launcher. Back or tap outside the panel to keep playing. **Export logs** saves filtered diagnostics from the current and previous sessions. The optional 2× Vulkan interpolator targets a 30 FPS source on a 60 Hz or faster display. Toggle it in the side menu and try the horizontal HUD. It uses its own motion estimation. Real device power, frame pacing, image quality and compatibility require testing.

The Android host and launcher are built from this fork. The packaging libraries, notices and self-test come from the matching [upstream 0.1.1 release](https://github.com/steinpdh/ocarina-native/releases/tag/v0.1.1). The app icon is supplied separately at packaging time. [Upstream documentation and credits](docs/UPSTREAM.md) · [Source license](LICENSE) · [0.4 build notes](docs/BUILD-Z.md) · [Upstream Android guide](docs/android.md).
