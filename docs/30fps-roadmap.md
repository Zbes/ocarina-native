# Holding 30 fps: where the time goes and what could buy it back

Written 2027-01-02 from the 1.9.5 on-device logs (Y700 Gen 4, 120 Hz)
and the measurements already recorded in the profile and the
[smoothness review](smoothness-review.md). Nothing here is a measured
gain until a device run says so; expected effects are estimates with
their evidence named, so a run can prove them wrong.

## The arithmetic

A 30 fps cap gives each source frame 33.3 ms. The stages are
pipelined, so the binding number is the slowest stage, not the sum —
but a serial game → host → GPU chain can still show frames late with
every stage under budget (`stage_pairs` `chain_only` counts that
shape).

- At a **26 ms GPU average** (the earlier logs at a similar draw/pass
  count) the GPU fits the cap with 7.3 ms to spare. 30 fps holds if
  the CPU stages and pacing do not waste the headroom.
- At the **42 ms GPU average** of the heavy 1.9.5 scene the GPU alone
  is 8.7 ms over budget: a **21 % cut** just to reach 33.3 ms, and
  about **24 %** to reach ~32 ms, leaving a small margin for jitter.
  The source rate there was 17.4 fps, so presentation was not the
  limit; turning frame generation off and switching the upscaler to
  the NPU changed nothing, which rules out generation and GSR as the
  cause of that scene's cost.
- Two explanations remain, and they need different fixes: the scene
  genuinely costs 42 ms of GPU work at the clock it ran at, or the
  effective GPU clock fell (DVFS; the clock floor was off) and the
  same work took longer. `gpu_mhz` read -1 in those logs, so the
  clock was not measured. 1.9.6 reads it from `gpuclk` or
  `devfreq/cur_freq` where `clock_mhz` is refused and logs the
  source once; the next heavy-scene log should separate the two.
- The render size never moved in that scene: the preset's fixed 630p
  is not Dynamic, and a fixed size has no way down. That is a
  configuration fact, not a tuning miss.

## Levers, in priority order

| # | Lever | Expected effect | Evidence | Risk | Difficulty |
|---|---|---|---|---|---|
| 1 | Measure the clock first (`gpu_mhz`, `fps_cap` settings line) | Decides whether this is a clock problem or a work problem; every lever below is priced differently under each | 42 ms vs 26 ms at similar draw/pass counts | None | Done in 1.9.6; needs one heavy-scene log |
| 2 | Dynamic resolution, or the opt-in fallback under a fixed ceiling (`DM_RENDER_FALLBACK=1`: 630 → 576/540 → 480 floor, back up when it fits) | Pixel-bound work scales with area: 630 → 540 rows is 26 % fewer pixels, 630 → 480 is 42 % fewer. If half the 42 ms is pixel work, that is 5–9 ms — enough alone at the floor, not at 540 | But size freed only ~1 ms of a 33 ms p90 at Zora's Fountain (810 → 576, Odin 3): mesh and compute dominate in places. The rule undoes a step that frees under 3 % of the hold, so a useless step costs one window of softer picture | Softer picture in heavy scenes; size changes can hitch while render targets are remade (settle frames cover the judgement, not the hitch) | Done in 1.9.6 as the preset's fallback; 1.9.7 makes it the Variable resolution toggle (on by default) and fixes the rule's dead band, mesh-bound guard, hitch and reaction time; device evidence still needed |
| 3 | GPU clock floor (`DM_VK_GPU_FLOOR`, off in the preset) | If DVFS is the cause, potentially the whole 42 → 26 ms gap; if the clock was already high, nothing | Odin 3 Portal: held clock took a scene from 37.5 to 34.8 ms GPU time; the governor sizes the clock to a busy share the replay never shows | Heat and battery; a warm phone then limits harder and can end slower. The preset turned it off for that reason | Already a setting; A/B it in the heavy scene with `gpu_mhz` reading |
| 4 | Frame-generation retreat (Prioritize 30 adaptive hold; `DM_VK_FG_QUALITY=1`) | Generation's own GPU work and the midpoint's contention leave the source frame more room; display smoothness falls back to even 30 | Adaptive already pauses generation under sustained load at a 30 cap; the 1.9.5 logs showed generation off changed nothing in the heavy scene, so this is not where that scene's 42 ms lives | Judder while paused; quality gate is opt-in and unmeasured | Exists; verify `adaptive_hold` lines fire in the heavy scene before tuning |
| 5 | Shadow tier (low in the preset; medium/high above it) | Small: 1600 px maps cost the same GPU time as 1000 px in Hyrule Field and Kokiri Forest on the Odin 3, 3072 px about 0.5 ms more at the castle | Profile measurements, 2026-12-08/09. The preset is already at low, so there is nothing left to buy here unless a scene's shadow pass is measured large | Lower than low is not offered; the game's own maps are the floor | None left; log the tier beside the cap (1.9.6) so a log proves which tier ran |
| 6 | Pass and overdraw work (occlusion, draw batching, scene prep) | The largest structural lever if the 42 ms is work, not clock: every culled or merged pass is GPU time at any size and clock | Occlusion queries cost 5.25 ms to buy 3.5 ms of culling in Kokiri Forest, so they stay off; recorder and descriptor batching already took replay CPU from 34 to 14 ms on a Pad 3 | Picture differences if culling is wrong; each change needs its own A/B | High; profile the heavy scene's passes first (`draw_phases`, slow-places journal) |
| 7 | Pace borrowing (present earlier into slack the next frame owns) | Covers serial-chain lateness (`chain_only`, `borrow_shadow` buckets), not a GPU over budget: at 42 ms there is no slack to borrow | `stage_pairs` shadow buckets quantify the shape before anything paces by it | Debt that makes the following frame later; judder if misjudged | Medium; only worth it where `borrow_ms` is large while GPU p95 fits |
| 8 | CPU cores (fast cores on in the preset; adaptive worker at 30) | Helps where host/game CPU is the slowest stage; nothing where the GPU is | Replay/recorder placement and the adaptive worker already exist; check `host_cpu_p95_ms` against `gpu_p95_ms` in the same window | Power and heat on the fast cluster | Exists; tune only with a window that shows CPU binding |
| 9 | Textures (progressive mip streaming, retention) | Fewer upload stalls and rebuilds at scene transitions; steady-state GPU time mostly unchanged | Retention already keeps 56 MiB-class images across transitions; hitches are counted separately from the frame budget | Briefly soft surfaces; memory pressure interplay | Exists as opt-in/test; measure hitch counts, not fps |
| 10 | Driver choice (system vs Turnip) | Scene-dependent, sometimes large: the upscaler network took 7.0 ms on Qualcomm's driver and 11.2 ms on Turnip on the Odin 3 | Profile notes; the preset recommends the system driver on the Y700 | Compatibility varies by device and driver build; no driver ships in the app | A/B only; never a default change without per-device evidence |

## What to run next

One heavy-scene route, same save and camera path, cold and warm runs
kept apart, reading `stage_window` (GPU p95, `gpu_mhz`), the
`fps_cap` settings line and `fg_cadence` from each:

1. Preset as-is. This is the baseline and the first log with a real
   `gpu_mhz` and the shadow tier named.
2. The Variable resolution toggle on (the preset's default). Watch
   the fallback log lines: how far down it steps, the shown p90
   beside the GPU's, guard-held windows, and whether source fps
   holds 30 at the floor.
3. GPU clock floor on, fallback off. If `gpu_mhz` was low in run 1
   and this run holds 30, the problem was DVFS and the preset's
   floor-off default needs re-pricing against heat.
4. Generation off. Already known to change nothing in that scene;
   repeat only if runs 1–3 disagree with the 1.9.5 logs.

A lever graduates from this page when a run shows the gain on the
device; until then its row stays an estimate.
