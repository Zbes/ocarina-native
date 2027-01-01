# 1.9.3 A/B test plan

On-device comparison of 1.9.3 (Android/tag 1.90.3, versionCode 65) against
1.9.2 (1.90.2, code 64). This plan measures; it does not assume a gain. Host
and synthetic tests do not measure gameplay performance, and no performance
claim goes in the release notes until runs under this plan exist.

The confirmed 1.9.3 changes: the per-image cap for long-retained costly
GPU images rises from 48 MiB to 64 MiB (at most two images, 96 MiB
combined, same memory-pressure guards; off with
`DM_VK_IMAGE_RETAIN_BIG=0`), a `[perf] hitch_hist` counter for 40-100 ms
source frame intervals (diagnostics only; off with `DM_HITCH_HIST=0`),
and `scripts/analyze-log.py` for summarising exported logs. Prefer the
switch A/B below for the retention change; it removes install order and
cache-history differences.

## The two arms

- **Preferred, switch A/B:** one 1.9.3 APK, the change off (A) and on (B)
  through `files/env.txt`, restarted between arms. Alternate ABBA within
  each cell so warming and battery drift hit both arms.
- **Fallback, version A/B:** signed 1.90.2 (A), then the signed 1.90.3
  candidate (B) installed over it with the same certificate, keeping saves,
  settings and prepared data. Android will not install code 64 back over
  code 65, so all A runs finish before the upgrade and order effects cannot
  be cancelled on one install. Say so in the results, and lean on the
  cooldown and repetition rules below. Export the save to ZIP before the
  upgrade so the route can be restored if a reinstall is ever needed.

Record for every run: APK version and commit, device, GPU driver, Android
version, launcher settings, `env.txt` switches, and what was not run.

## Route

One fixed route from one save, used for every run:

- Same start point, camera direction, path and actions; 3–5 minutes.
- Include one scene transition (door, warp or area load), one heavy area,
  and a return to an area already visited on the route, so first entry and
  repeat entry are both in the log.
- Note the elapsed-time marks where the transition and the heavy area
  start, so those segments can be read separately from steady play.
- No menus, pause, backgrounding or screen-off during a measured run.
  A run with any of those is discarded and repeated, not trimmed silently.

## Cells

Vary one factor at a time from the recommended starting point (system
driver, 720p, low shadows, Snapdragon GSR, 30 FPS cap):

| Factor | Values | Notes |
|---|---|---|
| Cache state | cold, warm | Defined below; never averaged together |
| Frame generation | off, on (2x, 120 Hz) | Off is the primary comparison; on is secondary |
| Resolution | 720p, 630p | Same GSR and AA settings in both |

That is 8 cells per arm. The primary cells are warm, frame generation off,
at 720p and 630p. Run every cell, but judge the release on the primary
cells first; the rest check that a gain in one cell is not bought with a
loss in another.

- **Cold:** the first traversal of the route after the app process starts,
  including first entry into each area. For the version A/B, the first run
  after installing each version is its cold run; do not clear caches,
  preparation data or settings between arms, because a player upgrading
  does not either. Record that shader and pipeline caches may still be
  compiling during a cold run.
- **Warm:** the same route again in the same process, or after a restart
  once caches are populated. At least three warm runs per cell per arm.
- Cold and warm numbers are reported side by side, never pooled: a change
  that only helps repeat entry must not hide a worse first entry.

## Power and thermal controls

- Same device, same power mode, same refresh rate (120 Hz), fixed
  brightness, same driver for every run.
- Battery between 50% and 90% at the start of each run; either always on
  the charger or never, and say which. Record battery level before and
  after each run.
- Case off, same room, no other heavy app in the background, notifications
  silenced.
- Let the device cool to its starting temperature before each run (within
  about 2 °C of the first run's start, by the battery or skin sensor
  available) and record start and end temperature and any thermal-status
  change. A run that starts hot is discarded.
- Keep run order balanced where the switch A/B allows it (ABBA). For the
  version A/B, repeat the primary cell at the end of the A block to show
  how much the same build drifts over the session; B must beat that drift,
  not just A's first run.

## Metrics

From `files/log.txt` (export the log after each run; counters are
cumulative per process, so one process per run or note the offsets):

| Metric | Source | Read as |
|---|---|---|
| `source_fps` | `[perf]` windows | Original frames per second; the primary rate |
| Frame-interval histogram | Source intervals, binned ≤33.3 / 33.3–50 / 50–66.7 / >66.7 ms | Shape of pacing, not just the average |
| `frame_p95_ms`, `frame_p99_ms` | `[perf] stage_window` (~10 s windows) | Source-interval percentiles |
| `gpu_p95_ms` | `stage_window` | Completed GPU work; overlaps CPU fields, never add them |
| `game_p95_ms`, `host_cpu_p95_ms` | `stage_window` | Where time goes when `gpu_p95_ms` does not explain a hitch |
| Hitch count | Source intervals over 50 ms, per minute; over 66.7 ms counted separately | Stalls a player feels |
| Worst source interval | Log maximum, with its route segment | Transition cost, especially cold |
| `present_fps`, `[fg] generated`, `fallback` | `[perf]`, `[fg]` | Frame generation only; never mixed into `source_fps` |
| `display_gap_max_ms` | `[perf]`, when the driver reports display times | Presented pacing with frame generation on |
| Battery and temperature | Before/after each run | Cost of any gain |

New fields in 1.9.3: `[perf] hitch_hist` (40-100 ms interval buckets and
peak, every 900 samples) and, in the existing `tex_reuse`/`tex_retain`
lines, holds of 56 MiB-class allocations (`event=hold`, `long_now`,
`long_kib`). A 56 MiB-class hold followed by a `hit` on re-entry shows
the retention change engaged during the run. A counter moving is not
itself a frame-time gain. `scripts/analyze-log.py` joins these fields by
hitch frame for each run.

## Judging

- Compare medians of the warm runs in a cell, with the spread (min–max or
  IQR) beside them. Do not pool `stage_window` samples across runs as if
  they were independent runs.
- Call it an improvement in a primary cell only when the median
  `frame_p95_ms` improves by at least 5%, or the hitch rate (over 50 ms,
  per minute) falls by at least 20%, and the same direction shows in at
  least two of the three warm runs.
- Guardrails: no cell may get worse by more than 5% in median
  `frame_p95_ms` or `gpu_p95_ms`, the worst interval and the over-66.7 ms
  count may not grow in the primary cells, and battery drain and end
  temperature stay within the A arm's spread. A guardrail failure is a
  regression to fix or to put behind a setting, off by default, not a
  trade-off to average away.
- Cold runs are judged on the transition segment alone: hitch count and
  worst interval on first entry, reported apart from warm results.
- Frame generation on is judged on `display_gap_max_ms`, generated-frame
  fallback and `source_fps` together: smoother presents bought with a
  slower source rate are not a gain.
- Anything inside the A arm's own run-to-run spread is "no measured
  difference", and the release notes keep saying the on-device effect is
  unmeasured or unchanged, whichever the runs support.
- Visual check each cell once: no new artifacts, missing textures or
  wrong HUD after transitions. A faster run with a broken image fails.

## Run sheet

One row per run; attach the exported log for each row.

| Run | Arm | Cell (cold/warm, FG, res) | `source_fps` med | `frame_p95_ms` med | `gpu_p95_ms` med | Hitches >50 ms/min | Worst interval | Battery Δ | Temp start→end | Notes |
|---|---|---|---|---|---|---|---|---|---|---|
| | | | | | | | | | | |
