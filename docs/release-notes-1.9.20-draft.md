<!-- DRAFT for the 1.90.20 GitHub release. Do not publish as-is. -->

# Ocarina Android 1.9.20

앱 내 업데이트 호환성을 위해 Android 버전과 GitHub 태그는 **1.90.20**, 런처 표시는 **1.9.20**입니다.

## 업데이트 방법

- **기존 0.1~1.9.19에서 업데이트**하려면 게임을 저장하고 종료한 뒤 APK를 기존 앱 위에 설치하세요. 앱을 삭제하면 저장 데이터도 사라질 수 있습니다.
- 0.2부터 런처 상단의 **업데이트**(좁은 화면은 ↑)로 확인할 수 있습니다. **다운로드 → 설치**를 누르고 Android에서 최종 확인하세요.
- 기존 해상도와 화질 설정, 게임 준비 데이터는 그대로 사용합니다.

## 달라진 점

- **mapped latch 체인 확장** — 1.9.19 실기 로그 두 세션(cap40, NPU 켬; FG 끔/켬)에서도 slice가 0이었습니다. head 7718/7625개를 평가했지만 최대 후보가 여전히 46 ops/1296 bytes였고 체인이 첫 구간에서 멈췄습니다(signal 2561/2539, 그 외 거부 op 2568/2539, job 끝 2589/2547). 이제 연속 이벤트 대기를 건너고, 같은 큐·같은 프레임에서 다음 job이 commands나 이벤트 대기 뒤 commands로 시작하며 건너는 job의 receipt를 아무도 기다리지 않을 때 job 경계도 건넙니다. 건넌 job의 publish와 해제는 최종 구간의 커밋 뒤로 미뤄집니다. present/fence/sync 경계에서는 건너지 않고 signal/update/copy 등 거부 op은 여전히 절대 미리 인코딩하거나 건너뛰지 않습니다. 안전 가드와 실험 옵션 기본 꺼짐은 그대로이고, `latch_spec` 로그에 체인 크기·job 경계·거부 op별 카운터와 다음 job 정보가 추가됐습니다.
- **FG HUD 표시 명확화** — HUD에 FG 전용 행이 생겼습니다: 생성 프레임 수/초, 균일 %, 늦은 생성 프레임 %, 홀드 상태를 표시합니다. 1.9.19 FG 로그에서는 odd grid(생성 3399 중 snapped 2215)와 rebase(914, present가 원본의 1.99배)가 발동했고 quality는 꺼져 있었습니다(cap40에서는 원래 판단하지 않으니 cap30에서 테스트하세요). 생성 프레임은 실제로 표시됐지만(mid_seen 99.8%) 늦은 비율이 높았고, cap40에서는 간격이 구조적으로 1/2 리프레시를 오갑니다. 가장 균일한 조합은 cap30+FG(FG 60 프리셋)이며 문구에 명시했습니다. 대조군이 없어 단독 효과는 주장하지 않습니다.
- **CPU 클럭 실험과 주파수 로그** — 동적 GPU 클럭은 두 세션 모두 열리고 적용됐지만(opens=1, closes=0, applied_opens=1) 부하가 지속돼 close와 열 가드는 미검증이고 실제 클럭은 측정되지 않았습니다. CPU 인코딩(cmd_cpu 14.5-15.1ms)이 단일 최대 구간이라 `DM_VK_UCLAMP_MIN`을 실험 옵션으로 노출했습니다(기본 꺼짐, 켜기 1024, 재시작 적용, 발열 serious 이상이면 해제). GPU 천장 때문에 이득이 없을 수 있습니다. CPU 주파수는 `[perf] cpu_clock` 로그로 기록됩니다.

이번 변경의 실기 효과는 아직 측정하지 않았습니다. 게임 전체를 끝까지 검증하지 않았고, 부하가 큰 지역이나 로딩 중에는 프레임이 떨어지거나 화면이 잠시 멈출 수 있습니다.

## 권장 설정

런처의 **성능 프리셋**에서 **부드러움(권장)**을 적용하세요: 720p 상한, 40 FPS 제한, 프레임 생성 끄기, 게임 기본 업스케일러+NPU 켜기, 가변 해상도 켜기, 그림자 낮음, 고성능 CPU 코어 켜기, 안티앨리어싱 기본. 프레임 생성을 쓰려면 **FG 60**(30 FPS 제한+생성 2배)이 120Hz에서 균일하게 나뉘는 조합입니다.

원본 게임은 포함되어 있지 않습니다. 본인이 보유한 게임 파일이 필요합니다.

---

# Ocarina Android 1.9.20 (English)

The launcher shows **1.9.20**. The Android version and GitHub tag are **1.90.20** for compatibility with the in-app updater.

- **Mapped-latch chain widened**: the 1.9.19 device logs (cap 40, NPU on; FG off, then on) again sliced none -- 7718/7625 heads judged, largest candidate 46 ops / 1296 bytes, every chain stopping at its first segment (signal, another refused op, or the job's end). The chain now crosses runs of consecutive event waits and, on the same queue and frame, a job boundary into commands or waits-then-commands when the job left behind has a private receipt, deferring its publish and retirement to the final commit. Present/fence/sync boundaries and refused ops are still never crossed or encoded early; guards and the off-by-default experiment are unchanged, and `latch_spec` gains chain sizes, job-cross counts, per-op refused counters and next-job shape.
- **FG HUD row**: generated frames a second, even share, late share and hold state. In the 1.9.19 FG log the odd grid fired (2215 of 3399 generated snapped) and rebase fired (914, presents 1.99x the source); quality was off and does not judge odd holds (test at cap 30). Generated frames were seen 99.8% of the time but often late, and cap-40 generation alternates 1/2-refresh gaps by construction -- cap 30 with generation (the FG 60 preset) is the even combination. No control run, so no single-experiment effect is claimed.
- **CPU clock experiment and frequency log**: the dynamic GPU clock gate opened and applied in both sessions (opens=1, closes=0, applied_opens=1) but load never eased, so its close and thermal guard are unverified and the actual clock was not measured. With cmd_cpu (14.5-15.1 ms) the largest single CPU stretch, `DM_VK_UCLAMP_MIN` is now an experiment row (off by default, on = 1024, restart to apply, cleared at serious thermal state); the GPU ceiling may eat any gain. CPU frequencies are logged as `[perf] cpu_clock`.

On-device effects have not been measured yet. The game itself is not included; you need your own game files.
