# Scene transition lab for Ocarina Android 1.8.8

This branch builds Ocarina Lab in dev.ocarinanative.zbes.lab. It uses its own
test signing key and Android storage. Install beside the public app, prepare
your own game once, and use the same Lab save for all runs. The test key is
created on the build runner and only the signed APK and checksum are published
as workflow artifacts. Each rebuild has a new test key.

## Run a comparison

Choose a letter on the launcher before starting a fresh game process. Return
to the launcher between runs. Keep the driver, power mode, route, time on the
route and graphics settings fixed. The lab defaults to A with progressive
loading on as in the measured 1.8.8 run. Leave progressive loading on for all
five modes. Warm up once and then compare A, B, C, D, E and A again. Repeat
in the opposite order to detect cache or thermal bias. Do not mix initial
preparation with gameplay. The comparison view keeps the last measured run
per mode and flags different launch settings. Export before replacing a run.

| Mode | Behavior |
| --- | --- |
| A | Baseline rendering and the same diagnostic instrumentation |
| B | For large single-level arrays, keep read hints and decode from the current source instead of the prepared CPU copy |
| C | Stage eligible complete arrays into private Vulkan images in bounded slices before demand. Recheck bytes and writes before adoption |
| D | Predict a large unplaced pool range and prepare its Android hardware buffer and Vulkan import early |
| E | Enable C and D and use B for eligible live uploads that still reach demand. The worker may prepare a snapshot for C |

No mode skips a required draw or accepts an unverified texture. Failed
predictions can cost time. Check lab_gpu hits and lab_pool bound before
attributing a timing change to either path. E is an experiment, not a
selection of proven winners.

## Read the diagnostics

- lab_summary is cumulative for complete foreground game windows after a 3D
  input was detected. The first mixed interval and intervals crossing menu
  entry or pause are excluded. Compare over50 per minute, peak_ms and the
  separate displayed intervals if display_valid is set. Keep input and output
  unchanged while testing. The launcher profile does not measure OEM power mode.
- lab_array records the live path, major faults and thread switches.
  lab_cpu separates comparison and staging copy on successful CPU hits.
  The existing replay, pool and front hitch records time overlapping work.
- For scheduler attribution, capture an Android system trace with the Lab app
  selected for app tracing and the sched_switch and sched_waking events.
  In Perfetto correlate OCN array upload, OCN compare source, OCN copy
  snapshot and OCN pool placement with the replay thread state. The normal
  text export includes counters and does not capture system-wide traces.
- Host, emulated ARM64 and software Vulkan tests use synthetic inputs.
  The Android emulator checks installation and the launcher without game
  data. Gameplay, image correctness, heating and frame pacing on the target
  tablet are still unmeasured.
