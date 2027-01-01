# Ocarina Android 1.8.8 Lab 2

This trial targets **the stable Android app**, dev.ocarinanative.zbes,
version code 61. It leaves the previous standalone Lab package alone.
Install over 1.8.8 without uninstalling. The same version code also lets
the user reinstall the signed public 1.8.8 APK. Do not clear app storage.
Use the normal save backup feature before trying experimental code.

Select a mode before launching a fresh game process. Return to the launcher
between trials. Keep progressive loading on and match driver, resolution,
route, frame generation and device power mode. Warm up once. Try A, E, A
over the same route for at least 40 seconds each. Export after each run.
The comparison shows the first six complete five-second windows as well as
session totals. It drops the mixed startup interval. Check nvn_hitch for
entry pauses not counted there. A later run replaces the same letter.

| Mode | What changes |
| --- | --- |
| A | Baseline plus measurements |
| B | Start an already planned pipeline restore earlier, prioritize the last valid local draw order, batch history flushes and allow up to 4096 retained recent keys under memory headroom |
| C | Group compatible adjacent attachment clears and adapt polling to observed event publishers |
| D | Test fully mapped eight-layer surfaces without requiring a prior high-cost score, protect a bounded CPU prefix of deep mip chains and avoid low-value disk probes |
| E | B, C and D together |

B does not synthesize unknown pipeline keys on a fresh install. Check
lab_prewarm and prewarm_cache. For C check lab_render folded and lab_sync.
The change cannot remove a producer dependency. For D check lab_gpu_plan,
lab_gpu_status hits (not just ready), lab_array prepared and disk_skipped.
The 90-layer family stays on the verified CPU prefix path. A mismatched
or incomplete GPU copy cannot replace live data. Bypassing live caches
and speculative pool import from Lab 1 are disabled.

Only a test artifact is produced. No GitHub release or main update.
Synthetic and emulator checks do not measure game performance on a tablet.
