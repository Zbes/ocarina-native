# Smoothness review (1.9.5)

What the exported logs of 2027-01-01/02 (Lenovo Legion Y700 Gen 4,
Snapdragon 8 Elite, 1.9.4) say about perceived smoothness, what 1.9.5
changes, and what is left. Nothing here is measured on a device yet
for 1.9.5; the numbers below are the 1.9.4 logs', read with
`scripts/analyze-log.py`. The goal is frame generation that feels
smooth when it is on, not turning it off.

## Recommended preset (Snapdragon 8 Elite, FG on)

| Setting | Choice | Why |
|---|---|---|
| Display refresh | 120 Hz | A 30 fps cap is four refreshes a source, the hold generation can split 2/2 evenly. At 90 Hz the same cap is three refreshes (1/2 gaps); at 60 Hz generation has no room. |
| Frame rate cap | 30 FPS | With generation, `gap_2` was about 75 % of display gaps. A 40 fps cap at 120 Hz is a three-refresh hold: half a source period is 1.5 refreshes, so no placement is even (see below). |
| Frame generation 2x | On | The point of the preset. SENT counts submissions; judge it by OUT and EVEN on the HUD, not by `present_fps`. |
| Prioritize 30 game FPS | On | Pauses generation under sustained GPU load only while the source rate improves enough; the existing quality fallback for the 30 fps hold. |
| 3D resolution | 630p (1120x630) | Heavy stretches ran with pacing slack near zero; the smaller scene is the cheapest headroom. 720p is the balance choice once a scene holds. |
| Upscaler | Snapdragon GSR, sharpness 2.0, GSR direct on | The game's network split to the NPU measured slower than GSR (below). |
| NPU upscaler | Off | At the balanced 18/5 row split the GPU rows alone took about 1.4 ms, already past GSR's whole cost, before the in/out parts (unmeasured until 1.9.5's `in_us`/`out_us`). No automatic fallback: the split is structurally slower here, and switching mid-session would churn graphs. It remains a quality choice. |
| Shadow quality | Low | Medium measured no GPU cost on an Odin 3, but with slack near zero the smaller maps are the safer default for smoothness; raise it if a scene holds. |
| Anti-aliasing | Original | Fastest; Light FXAA is the balance choice. |
| Console mode | Handheld | Docked raises load. |
| Driver | Qualcomm system driver | First choice; custom drivers are a comparison, not a default. |
| Fast CPU cores | On | Render threads on fast cores; already the profile default. |
| Keep GPU clock up | Off | Heat first; a warm phone limits harder than the governor does. |

The defaults now carry this preset (`android_defaults.txt`:
630p, GSR, generation and Prioritize 30 on, low shadows; the 30 fps
cap, fast cores and GPU floor off were already there). A saved choice
in the launcher or the in-game menu still wins, but a default also
reaches an existing player who never saved that setting — there is
no migration that tells the two apart, so this is not a new player's
preset only (corrected 2027-01-02; generation's default is held off
where the cap and refresh cannot split evenly since 1.9.6). The
preset as a whole has not been measured on a device yet.

## What the logs showed

- **40 fps cap with generation is structurally uneven.** Three
  refreshes a source at 120 Hz made the pair ineligible for the
  four-slot grid/phase controllers (`fg_grid_eligible`), so no snap
  or phase correction ran at all: the midpoint target (half a source
  period, 12.5 ms) lands on a vsync, the desired time was often
  already past, `mid_late` was 84 % and mean slack about -6.6 ms.
  `present_fps` counts accepted submissions, not scanouts, so it
  looked fine while the display gaps alternated.
- **30 fps cap with generation is the even hold.** Four refreshes,
  `gap_2` about 75 %, the grid/phase machinery engaged.
- **NPU split is balanced but slower than GSR.** 18 NPU rows / 5 GPU
  rows is the balance point (`proposed=18` every window); the GPU
  rows' 1.4 ms alone exceeds GSR, and the in/out parts were not
  timed. 1.9.5 times them (`npu_split in_us/out_us`); the split
  decision is unchanged.
- **Slow-frame classification hid the chain.** `neither` was 51.6 %
  of slow intervals: the stage budget is a fixed 33.3 ms whatever
  the cap, and only CPU time is counted, so a serial
  game/host/GPU chain under every budget explains nothing. Pacing
  slack in heavy stretches was near zero, so there is little to
  borrow.

## 1.9.5 changes

Diagnostics first, behaviour only behind switches, defaults never
worse:

1. **Scanout and evenness.** The compositor's reported scanouts are
   counted (`scanout=`), and each gap is scored even when it lands
   strictly within half a refresh of the interval the cap (with
   generation) promises (`even/even_n/even_pct` in `fg_cadence` and
   `swap_images`; OUT and EVEN rows on the HUD beside SENT). The
   strict bound is deliberate: at 40 fps with generation every real
   gap sits exactly half a refresh from the promised 12.5 ms, so
   EVEN reads near zero there and high at 30 fps. `analyze-log.py`
   summarises both.
2. **Odd-slot grid snap, opt-in.** `DM_VK_FG_ODD_GRID=1` snaps an
   odd hold's midpoint (3, 5 or 7 refreshes: 40 fps at 120 Hz,
   30 at 90, 30 at 144, 55 at 165) half a refresh earlier onto the
   grid phase and puts the original `(slots+1)/2` refreshes after
   it, on its nominal slot: gaps of 1/2 (or 2/3) by construction
   instead of by jitter. `DM_VK_FG_REBASE=1` also rebases a pair
   whose midpoint target is already past onto the next grid phase.
   Both default off; the phase/spacing controllers stay four-slot
   only. Not measured on a device.
3. **Quality fallback, opt-in.** `DM_VK_FG_QUALITY=1` pauses
   generation for 3 s when under 35 % of the last 240 scanout gaps
   were even, then retries and measures afresh. Off by default: at
   an odd hold without the snap it would mostly keep generation
   off, so the snap is the first thing to try. The 30 fps hold
   already has Prioritize 30.
4. **NPU in/out timing.** Five timestamps instead of three;
   `npu_split` gains `in_us`/`out_us`. No behaviour change. The
   launcher's NPU note now says GSR is usually faster for speed.
5. **Stage classification buckets.** `stage_pairs` keeps every
   existing field and adds, over all matched intervals against each
   interval's own hold: `cap_slow`, `cap_neither`, `chain_only`
   (no stage over the hold, their sum over the time shown: the
   serial-chain signature) and `borrow_shadow`/`borrow_ms` (every
   stage fits the hold yet the frame showed longer; a shadow count
   of what pacing-slack borrowing could cover, log only).
6. **Preset defaults** for anyone without a saved choice, above.

Deferred, with reasons:

- **Flow/warp resolution switch.** Generation runs at the output
  size (1920x1080 in the logs; flow about 0.7 ms, warp about
  2.1 ms). A cheaper flow grid is coupled to the vector layout the
  warp shader reads, so it needs a shader variant and a quality
  check on a device; not a switch to add blind. `DM_VK_FG_SHARED`
  and `DM_VK_FG_TILE` already select the existing variants.
- **Automatic NPU-to-GSR fallback.** Structurally slower is a
  setting choice, not a runtime surprise; the launcher now says so.
- **Pacing-slack borrowing.** The shadow counter comes first; heavy
  stretches have near-zero slack, so borrowing is bounded by what
  the counter shows.

## Priorities after 1.9.5

1. Measure the odd-grid snap and rebase on a device (protocol
   below). If EVEN and `mid_late` improve at 40 fps without the
   original slipping, consider the snap for odd holds by default.
2. Pacing slack: read `borrow_shadow`/`borrow_ms` and `chain_only`
   from new logs before touching the pacer; the ceiling is the
   slack heavy stretches actually have.
3. Mapped-buffer waits and encoding savings on the replay path,
   sized by the host/chain buckets rather than by guess.
4. Dynamic resolution as the load valve under generation (the
   levels exist; the rule needs generation-aware judging).
5. Input latency: generation's added latency against the evenness
   gain, measured, not asserted.

## Verification protocol

Same save, route, driver, power mode and cache state; cold and warm
runs separate; one variable at a time. Export the log and run
`scripts/analyze-log.py` on it.

- Preset A/B: 30 fps cap, generation on, 630p GSR vs the previous
  settings. Read `even_pct`, `gap_2` share, `display_over50`,
  source fps and `stage_pairs` cap buckets.
- Odd grid: 40 fps cap, generation on, `DM_VK_FG_ODD_GRID` 0 vs 1,
  then `DM_VK_FG_REBASE=1`. Read `odd_snapped/odd_rebased`,
  `mid_late`, `even_pct` (still near zero by construction: judge by
  gap pattern and late counts, not EVEN), slack in `fg_timing`.
- Quality fallback: `DM_VK_FG_QUALITY=1` in a heavy scene; count
  `quality_holds` and check generation returns.
- NPU: one run with the network on the NPU; read `in_us/out_us`
  beside `gpu_us/wait_us/htp_us` to close the cost account.
