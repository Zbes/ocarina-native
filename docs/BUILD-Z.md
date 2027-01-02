# Building Ocarina Android

The Android package name is `dev.ocarinanative.zbes`. It keeps saves separate from the upstream app. Set `NXNATIVE_ANDROID_PACKAGE=dev.ocarinanative.zbes` when invoking the existing APK builder for this fork.

### 1.9.20 Latch chain wait runs and job boundaries, FG HUD row, CPU uclamp experiment

- Pair Android 1.90.20 (code 82) with launcher 1.9.20. Verify an upgrade from signed 1.90.19 and compare the preparation stamp, tools and pack library.
- Mapped-latch chain (`nvn_latch_spec.h`, `nvn_queue.inc`): the 1.9.19 device logs (cap 40, NPU on; FG off, then on) judged 7718/7625 heads and sliced none, largest candidate still 46 ops / 1296 bytes, stopping at the first segment -- signal 2561/2539, another refused op 2568/2539, job end 2589/2547. The walk now crosses any run of consecutive event waits (EVENT -> EVENT -> COMMANDS included, at most 32 waits) and, same queue and frame, a job boundary into commands or waits-then-commands when every job left behind has a private receipt (refs == 1, so suppressing its publish cannot stall a client) and the boundary is not present/fence/sync. A crossed job's publish and retirement are deferred to the final segment's commit (`spec_deferred`), keeping its snapshots pinned while the held chunk is unsubmitted; an empty deferred job detaches from its queue without publishing. Refused ops are still never encoded early or jumped over; guards (1 ms quiet park, 4 ms budget, one slice a frame, held chunk unsubmitted, waits consumed in order, soft/hard guard, off by default) are unchanged. `latch_spec` gains `judged_segs_max`, `judged_waits_max`, `judged_multi`, `judged_job_cross`, `job_chains`, `chain_jobs(_max)`, split `end_*` job-end reasons, per-op `refused_*` counters with `refused_rest_*_max`, and `next_*` next-job shape/size; `scripts/analyze-log.py` summarises them. Host tests cover the refused classification and rest scan (`t_latch_spec`) and consecutive waits, a job-boundary crossing committing once, and the refs > 1 refusal (`t_nvn_overlap`, on and off).
- FG HUD row (`front_android.c` `nativeFgStatus`, `Hud.java`, `FrameStats.fgStatus`): generated frames a second, even share, late share and hold state (adaptive/quality), over a ~5 s baseline, in the full, FPS and horizontal layouts. The 1.9.19 FG log (cap 40, FG on, game network + NPU): odd grid fired (2215 of 3399 generated snapped, every pair in light load, 1/2-refresh alternation), rebase fired (914, 40.1% of heavy-load generation, 86.7% of gaps within 2 refreshes, presents 1.99x the source), quality off throughout and not judging odd holds (test at cap 30); generated frames were seen 99.8% (mid_seen) but 58.3% of seen mids were late, and cap-40 generation alternates 1/2-refresh gaps by construction, which is why it can feel little smoother than 40. No control run, so no single-experiment effect is claimed, and even_pct is not an FG on/off comparison. The FG 60 preset summary and the odd-grid note now name cap 30 + generation as the even combination. The analyser prints the quality switch and a present_ids summary. ZeroFG (Apache-2.0, Android-native) is a candidate for a later cycle; LSFG is commercial and not redistributable. Neither is integrated here.
- Dynamic GPU clock: both sessions opens=1, closes=0, applied_opens=1, p_top 0.89-1.21, GPU averaging 24.8-25.8 ms against the 25 ms cap-40 budget at the top clock; load never eased, so close and the thermal guard are unverified, and p_clock stayed 0 (actual clock unmeasured). CPU: cmd_cpu 14.5-15.1 ms is the largest single CPU stretch, replay already on prime cores under ADPF; +10% CPU clock is about +1.5 fps in theory, likely eaten by the GPU ceiling, and there is no direct cpufreq path unrooted. `DM_VK_UCLAMP_MIN` is now an Experiments row (off by default, on = 1024, env 0..1024, restart to apply) covering replay, completion and the recorder, with a thermal guard (cleared at thermal state >= 2, restored after 600 presents below it, held off if already hot at start). `[perf] cpu_clock` logs prime/main cluster MHz and the uclamp state every 300 presents; the analyser summarises it.
- Defaults, saved settings, docked profile, resolution and shadow recovery are unchanged. On-device effects are unmeasured.

### 1.9.19 Latch chain candidate, dynamic GPU clock close, FG quality odd-hold gate

- Pair Android 1.90.19 (code 81) with launcher 1.9.19. Verify an upgrade from signed 1.90.18 and compare the preparation stamp, tools and pack library.
- Mapped-latch chain (`nvn_latch_spec.h`, `nvn_queue.inc`): the 1.9.18 device log (cap 40, FG off, NPU on) judged 11423 heads, tiny=3836, refused=7587, prefix=0, slices=0, largest candidate 46 ops / 1296 bytes. The segment behind a mapped head is structurally under the tiny rule (capture cuts at every wait and signal), so the candidate is now a chain of the job's consecutive commands segments across event-wait nodes only (`nq_spec_chain_walk`, at most 8 segments, 8192 ops), stopping before a refused op (signal/update/copy and the rest: never encoded early, never jumped over), a fence node (its receipt must not publish over held work), a sync wait, or the job's end. The tiny rule judges the chain total (`nq_spec_chain_worth`); the budget is the chain's whole. Earlier segments and crossed waits are consumed in order with no commit of their own (`spec_state` 3); the held chunk releases clean only at the final segment or once every crossed wait has been consumed, never merely because the first latch released. Other work or a present forcing it out is the same soft end; guards (1 ms quiet park, budget, one slice a frame, held chunk unsubmitted, 1 s cooldown after three soft ends, hard end off for the session, off by default) are unchanged. `latch_spec` gains `seg_ops_max`/`seg_bytes_max`, `chains`, `chain_segs`, `chain_segs_max`, `chain_waits` and `stop_*` by reason; `scripts/analyze-log.py` summarises them. Host tests cover the segment scan, stop classification and chain worth (`t_latch_spec`) and a chain crossing a second wait that commits behind both latches (`t_nvn_overlap`, on and off).
- Dynamic GPU clock gate (`gpu_floor.h` `gf_dyn`, `gfx_vk_floor.inc`): the 1.9.18 log opened once and never closed, with the floor and turbo both off, so nothing applied. The close asked shown p90 at most 1.00, which refresh quantisation makes unreachable in a light scene (p_top 0.06, p_shown 1.08 at a three-refresh hold), and below-ceiling resolution both blocked the close and opened the gate with no GPU load. Now below-ceiling opening needs top-clock share at least 0.70 beside it, the close is top-clock at most 0.55 at the ceiling or at most 0.35 regardless, and `gpu_clock_dyn` logs `applied`/`actuator`/`applied_opens` apart from the gate's opens. The row says to turn the floor or turbo on too. `test_gpu_floor.py` covers the light-scene close, deep-ease close below the ceiling, and no opening below the ceiling without load.
- FG quality gate (`fg_present.h` `fg_quality_eligible`, `front_android.c`): the previous session (1.9.17, cap 30, FG on) had all three FG experiments on and none fired -- odd-grid/rebase are odd-hold only and cap 30 is four slots, quality's even share (85.2% cumulative) was far from its 35% line; with no control run, no effect is claimed. Quality now judges even holds only: at an odd hold (40 fps at 120 Hz) gaps are uneven by construction and it would pause generation for 3 s every 240 gaps or so. The experiment rows name the cap to test each at (odd/rebase cap 40 with FG, quality cap 30 with FG). `t_fg_present` covers the eligibility.
- Experiment cleanup: four rows removed from `ExperimentSettings` after a full review -- NPU output device-local copy (measured slower, 1207 to 1382 us), dynamic shadow (tier read at graphics setup, Low/Medium same GPU time, presets already Low), turbo (device-wide duplicate of the floor, no measured gain), render floor (no measured gain). Host paths stay for env.txt retests; Play writes only defined rows, so a saved choice for a removed row is not written and the host default applies (off / game floor); docked profile untouched (no row is mode-specific now, `define(kgsl, gpuFloorDefault)`). Kept: latch (chain test pending), set reuse (measured stage cost, Auto), pace borrow (default on), GPU floor + dynamic gate, FG odd/rebase/quality (never fired yet, test caps now named), progressive textures (in use in the log, previews=794).
- The FG 60 preset summary states its premise only (the source must hold 30, heavy scenes can push it under): the log has no SGSR stretch (upscaler_id=0 and sgsr_dispatches=0 throughout both sessions; the FG session's source averaged 27.59 fps, present 52.22, even 81%, mid_late 20.1%), so no upscaler-superiority claim is made. Preset values are unchanged.
- Defaults, saved settings, docked profile, resolution and shadow recovery are unchanged. On-device effects are unmeasured.

### 1.9.18 Latch candidate selection, dynamic GPU clock gate

- Pair Android 1.90.18 (code 80) with launcher 1.9.18. Verify an upgrade from signed 1.90.17 and compare the preparation stamp, tools and pack library.
- Mapped-latch candidate selection (`nvn_latch_spec.h`, `nvn_queue.inc`): the tiny threshold (64 ops / 4 KiB) was right, but only the first mapped head's segment was judged, and that segment is trivial (<0.05 ms), so the large encoding work behind another head was never evaluated. The park is timed as an episode (`nq_spec_park`), every mapped head is judged at a matured park and the largest worth continuation is sliced (`nq_spec_bigger`), and only a job that actually becomes runnable (head of an empty queue, runnable first node) restarts the quiet timer in `nq_enqueue` -- a job queued behind a parked head no longer does. A clean prefix before a refused op (signal/update/copy, never encoded early) that itself clears the tiny rule is sliced with `max_ops` capped at the prefix and resumed exactly at the refused op (`nq_spec_scan_prefix_ex`); a trivial prefix still refuses the whole continuation. The multi-head recheck shortcut re-scans when a park matures instead of reparking past it. Guards are unchanged: 1 ms quiet park, the 1-8 ms budget (toggle 4 ms), one slice a frame, the held chunk unsubmitted, soft ends cooling down 1 s after three in a row, a hard end off for the session, off by default. `latch_spec` gains `heads`, `prefix`, `cand_ops_max` and `cand_bytes_max`; `scripts/analyze-log.py` summarises them. Host tests cover the prefix scan, the park timer and the largest-candidate rule (`t_latch_spec`), and the queue judging every head and resuming at a signal (`t_nvn_overlap`, on and off).
- Dynamic GPU clock gate (`DM_VK_GPU_CLOCK_DYN=1`, off by default, restart to apply; `gpu_floor.h` `gf_dyn`, `gfx_vk_floor.inc`, `hle_nvn.c` `dm_gpu_clock_dyn_frame`, an Experiments row): a gate on the already-enabled clock floor/turbo, applying them only under sustained GPU load. A rolling 30-frame window's p90 shares of the frame budget judge: open after three windows with top-clock GPU at least 0.90, or shown at least 1.05 with raw GPU at least 0.75 while the clock is at or under 0.92 of its top, or variable resolution below its ceiling; close after three windows with top-clock GPU at most 0.55, shown at most 1.00 and resolution at its ceiling. An open gate holds at least 5 s, a closed one 1 s. The thermal guard forces it closed at serious, or the player's explicit `DM_VK_GPU_FLOOR_THERMAL` line where set; AutoTDP ignores the gate; with the floor and turbo both off it does nothing. Heat and power risk apply in full while the gate is open and the row says so. `test_gpu_floor.py` covers the window, both openings, the close, the minima and the thermal force.
- Defaults, saved settings, docked profile, resolution and shadow recovery are unchanged. On-device effects are unmeasured.

### 1.9.17 Latch guard rework, measured experiment notes

- Pair Android 1.90.17 (code 79) with launcher 1.9.17. Verify an upgrade from signed 1.90.16 and compare the preparation stamp, tools and pack library.
- The 1.9.16 experiment logs: the latch slice ran once, on a trivial continuation in a light scene (slice_ms=0.000, held 1.148 ms), was forced out, and the guard disabled it for the session, so the heavy scene was never measured. `nvn_latch_spec.h` now names how a held slice ends (other-work / present / submit-wait soft; commit / external-read hard), soft ends pause slices for a 1 s cooldown after a run of three and retry, and only a hard end disables the session. A slice starts only after the park holds 1 ms with no new work queued (`nq_spec_enqueues`) and the continuation is not tiny (under 64 ops and 4 KiB whole). The budget overrun is noted once at the slice's finish; before, it was noted and then cleared by that same finish, so it never accumulated. `latch_spec` log lines carry the split counters; `scripts/analyze-log.py` summarises them.
- NPU output device-local copy measured slower on the Y700 (out_us 1207 -> 1382 us, +14.5%): the launcher row and `npu_out_dl.h` say so, default stays off, the option stays for a retest elsewhere. GPU clock floor and turbo each suggested a small gain in one session, inside session variance (fps +-1, gap3 +-8%p) with heat and power unmeasured: both stay experiments, defaults unchanged, and the thermal guard (`DM_VK_GPU_FLOOR_THERMAL`) is unchanged. FG odd/rebase were not actually measured (the session had generation off), so their notes still say unmeasured.
- `header_writes` now counts buffer headers actually rewritten (considered minus hits); it previously counted every header considered, so it rose with the stage count and was not descriptor writes. Log only.
- Defaults, saved settings, docked profile, resolution and shadow recovery are unchanged. On-device effects are unmeasured.

### 1.9.16 Experiments section, mapped-latch speculative encoding, GPU clock thermal guard

- Pair Android 1.90.16 (code 78) with launcher 1.9.16. Verify an upgrade from signed 1.90.15 and compare the preparation stamp, tools and pack library.
- Launcher Experiments section (`ExperimentSettings.java`): risky attempts as off-by-default rows with gain/risk in the description. Set reuse is auto/on/off (auto writes nothing); pace borrow keeps its on default and says so; docked profile, defaults and saved settings untouched.
- `DM_NVN_LATCH_SPEC=<1..8>` (off by default): while every queue head is parked on a mapped word, encode a budgeted slice of the continuation and hold its submission until the latch releases; receipt/fence/event order unchanged. Guards auto-disable for the session. Guest memory is read early, so this stays an experiment.
- `DM_VK_GPU_FLOOR_THERMAL=<1..3>` (off by default): thermal state at/above the value forces GPU floor/turbo off, restoring after 600 presents below it.
- On-device effects are unmeasured.

### 1.9.15 Recommended preset, set reuse default, NPU output copy experiment, instrumentation

- Pair Android 1.90.15 (code 77) with launcher 1.9.15. Verify an upgrade from signed 1.90.14 and compare the preparation stamp, tools and pack library.
- Presets: Smooth (recommended) is now 720 ceiling, 40 cap, generation off, game's own upscaler with the NPU on, variable resolution on, shadow tier 0; Quality is the same with an 810 ceiling (the game's Original size, top of DM_RENDER_LEVELS); FG 60 unchanged. The recommended-settings wording is generic (no chipset-specific label); the game's own upscaling differs clearly with the NPU on versus off, so the preset writes NPU on explicitly. OptionHints follow the same combination. Docked profile, defaults and saved settings untouched; resolution/shadow recovery unchanged.
- `set_reuse_rule.h`: descriptor set reuse (dynamic UBO path) defaults on only for Adreno 830 (vendor 0x5143, device 0x44050001) with the Qualcomm driver and dynamic UBO limit >= 4; `DM_VK_SET_REUSE=0` kills it, `=1` forces it, `DM_VK_SAFE` vetoes both. First run on that device misses the pipeline cache once. A/B via `replay_window cmd_cpu_ms` and `draw_phases sets_ms`.
- `npu_out_dl.h`: opt-in `DM_VK_NPU_OUT_DL=1` copies the mapped NPU result to a device-local buffer inside the out-part timing span, so `npu_split out_us` stays the A/B metric. Allocation failure latches off for the session and falls back to the mapped path; partial copies are forbidden.
- Instrumentation only: `draw_phases` gains a 300-frame steady-window summary (`window_frames=300`; hitch lines keep their fields with `window_frames=1`), and `npu_buf` lines log each NPU buffer's memory type/heap. `scripts/analyze-log.py` summarises both. Sampled phase ms must not be extrapolated to whole-frame cost.
- On-device effects are unmeasured.

### 1.9.14 Worker extra-core trial at the 40 cap, NPU balance bound, policy correction

- Pair Android 1.90.14 (code 76) with launcher 1.9.14. Verify an upgrade from signed 1.90.13 and compare the preparation stamp, tools and pack library.
- The 40-cap slip: replay cmd_cpu ~13 ms plus the mapped latch ~7 ms plus the GPU tail form a serial chain 3-5 ms over the 25 ms hold, so a third of frames show one refresh late (33.3 ms). The pace-borrow cap is not raised. The hole was that the adaptive worker extra-core trial was locked to the 30 cap: `worker_watch.inc` probed only at `cap == 30`, `gw_pick` reset at any other cap, and `gc_tick` counted slow frames past a fixed 37.5 ms, so a 33.3 ms slip at 40 never counted as slow and the trial saw no pressure.
- `worker_policy.h`: `gw_cap_allowed` admits 30 and 40; the trial pair comparison, cooldown and thermal gates are unchanged, and switching caps mid-trial still resets. `game_clock.h`: `gc_slow_ns(cap)` is 9/8 of the hold (37.5 ms at 30, 28.125 ms at 40, 37.5 ms unlocked); `gc_tick` takes the cap from `gc_at_present`, whose window already resets on a cap change. `worker_watch.inc`: the probe follows `gw_cap_allowed`; `DM_WORKER_EXTRA_40=0` restores the 30-cap-only trial, and the fast-cores switch remains the master gate. Host tests cover the 40-cap trial sequence, refusal at other caps, and the 33.3 ms slip counting slow only at 40. Read `game_workers cap=40` skip reasons and `slow_n` in the heavy scene.
- `npu_balance.h`: the row bound widens to base+3 (downward bound unchanged) and the to-NPU vote threshold drops from gpu > htp + 500 to + 200 us. At the measured 20/4 split (GPU 2.0 ms, HTP 1.5 ms) the balance sat on the old bound with the GPU the bottleneck; the 3/4-of-window vote guard is unchanged. `t_npu_rows` replays that split moving one row and a near-balanced split staying.
- Policy correction: `docs/engine-modifications.md` "The policy line" no longer bans LOD/vegetation/particle reductions; the game as made is the default, and they may exist only as off-by-default opt-ins with gameplay and saves identical and draw/actor distance excluded. README, `docs/android.md`, this file and CONTRIBUTING.md summaries corrected to match. No LOD site address is in the repository, so no LOD stub is implemented; the candidate (profile-stub path in `dm/games/0400486024DEC000/patches.py`, expected saving bounded by the GPU tail, pop-in and state-read risks) is documented in engine-modifications.md.
- Defaults, saved settings and the docked profile are untouched; resolution and shadow recovery paths are unchanged. On-device effects are unmeasured.

### 1.9.13 Performance presets, engine-modification policy doc

- Pair Android 1.90.13 (code 75) with launcher 1.9.13. Verify an upgrade from signed 1.90.12 and compare the preparation stamp, tools and pack library.
- `PerfPreset.java` (pure logic) + the launcher's preset row: Smooth (40 cap, generation off, adaptive off, SGSR, 720 ceiling), FG 60 (30 cap, generation and Prioritize 30 on, SGSR, 630 ceiling), Quality (40 cap, generation off, game's own upscaler with the NPU on, 720 ceiling); all three variable resolution on, shadow tier 0, fast cores on, Original AA. Nothing else is written: GSR sharpness/direct, GPU clock floor, overlay and controls keep the player's choices, and docked mode's profile (`dock_render_rows`, 864p default) is never touched -- the row is disabled docked, where the shadow and variable-resolution rows do not exist either.
- Applying confirms first: every changed key (old -> new), every skipped key with its reason (`env.txt` fixes it, including the DM_RENDER_SCALE alias and the upscaler/NPU cross-locks; or the setting is unavailable here, e.g. the NPU toggle before its runtime is downloaded -- Quality then still picks the game's own upscaler, which runs on the GPU, and says to apply again after installing). The first preset applied backs up the saved choices it overwrites (absences included) in `perf_preset_backup`; later presets keep that backup, and Restore previous settings writes it back exactly and clears it. A preset whose values already match is highlighted and applying it says there is nothing to change. FG 60 warns where the screen's refresh does not split 30 evenly (`fgPresetFits`).
- The heavy-scene numbers behind the split: FG60 relative shown-gap jitter CV 0.34 at a 26.6 fps source, the 40 cap without generation CV 0.15 at 33.3 fps. `docs/engine-modifications.md` records the guest patch structure (rewriter, fingerprint-gated profile stubs, state page, capabilities) and the policy line (corrected in 1.9.14: the game as made is the default; LOD, vegetation and particle reductions may exist only as off-by-default opt-ins that leave gameplay, saves and draw/actor distance untouched). `dm/android/tests/PerfPresetTest.java` covers the three value sets, env/alias/cross-lock skips, unavailable rows, matching and the backup round-trip. Defaults and saved settings are kept; on-device effects are unmeasured.

### 1.9.12 Pool place split, pace-borrow renewal, resolution damping, present sweep budget

- Pair Android 1.90.12 (code 74) with launcher 1.9.12. Verify an upgrade from signed 1.90.11 and compare the preparation stamp, tools and pack library.
- The 1.9.11 Y700 logs: heavy windows were level with earlier versions (over37.5 11.8-20.0 %, even 85.9-92.8 %); the resolution fell fast and recovered, but 540 and 576 rows traded places, idle climbs were undone on re-entry, pace-borrow scoring was 97-100 % good yet blocked in the heavy stretch by short sleeps, expiry backoff and guarded states (one session's 50 trials all ended in backoff), and pool transition peaks stayed 80-104 ms with single placements of 76-99 ms over 100+ chunks. The first heavy entry still ran 12-14 fps for 7-10 s at the 480 floor with the GPU saturated (cold draw/pass counts, 200-400 MB uploads), which no resolution step can fix.
- `pool_budget.h`/`gfx_vk_gmem_lazy.inc`: a wanted run places in 8-chunk slices inside the 6 ms tick budget (`pool_place_slice`); the first slice of a call always runs, a remainder deferred 64 ms gets one 16-chunk slice, a run a prepared buffer matches exactly places whole, and the tick's first wanted pool always runs. The split reaches the first pool's placement and pointer-hit pools too, spreading the first load. `DM_VK_POOL_TICK_BUDGET=0` (or `DM_VK_POOL_BUDGET=0`) places whole runs as before 1.9.12. `place_slices` joins the pool_budget line; read `pool_tick total_ms`/`peak_pool_ms` on a transition.
- `pace_borrow.h`: a trial expiring with no bad evidence renews (`renewals` logged) instead of backing off 2 s, and guarded states lend nothing without stopping the trial; scored crowding still backs off, cap and sleep floor unchanged, show_at and the grid never move. `DM_VK_PACE_BORROW_BACKOFF=1` restores the expiry backoff and guarded stop. Read `pace_borrow` backoff/renewals and `why_no_lease` in the heavy stretch.
- `dyn_rows.h`: a level left downwards is damped; climbing back needs 3 fit windows and a projection inside 0.95 of the fit line (3 extra idle windows on idle evidence), the retry path still tries it under its wait (the projection retry now checks the wait), and a fit window in play at the level clears the damping. `DM_RENDER_DAMP=0` restores the undamped climb. Host tests replay the 540/576 trade and the lighter-scene climb to the ceiling; the dynamic-shadow restore at the ceiling is unchanged (t_render_rows).
- Present sweep (`render_budget.h`, `gfx_vk_spare.inc`, `gfx_vk_evict.inc`): expired-spare frees and the over-cap trim share a 16-a-present budget and overwritten-image marks share the eviction scan's 64, so a transition does not stack them into one present; pressure, little available memory, a reduced RAM mode, the byte budget and heap drains free everything at once, and a deferred backlog drains by the retry pass. `DM_VK_PRESENT_SWEEP_BUDGET=0` restores the unbounded sweep. `sweep_deferred` joins the image_reuse line; read `present_cost eviction_ms/reclaim_ms`.
- Existing settings are kept; docked mode is untouched. On-device effects are unmeasured.

### 1.9.11 Resolution recovery hotfix, one-late pace borrow, pool tick budget, dynamic shadow opt-in

- Pair Android 1.90.11 (code 73) with launcher 1.9.11. Verify an upgrade from signed 1.90.10 and compare the preparation stamp, tools and pack library.
- The 1.9.10 Y700 logs sat at 360 rows for about 170 s (source 30 fps, GPU 21-26 ms of the 33.3 ms hold, shown p90 a refresh late): the shown gate reset the climb count every window, and shown severity forced a useless 480->420 step on to 360. The rule (dyn_rows.h) now climbs on the GPU fit alone (`DM_RENDER_SHOWN_GATE=1` restores the gate), severe means the GPU itself over 1.15 of the hold, `DR_SHOWN_GPU` is 0.90 so a fit window is not also over, a level held inside the hold retries one level up after 30 windows (`retries`/`shown_held` logged), idle windows bank against a level's wait, and the climb wait caps at 60 s (was 160). The default floor is the game's own 480 again (loader.c: `DM_RENDER_FLOOR=420`/`360` opts in under it; the launcher and side-menu notes name 480p). Host tests replay the stuck-at-360 log shape, the shown-severe undo, the dead-band retry, and the default/opt-in floors.
- `pace_borrow.h`: one late original earns a trial (was two in four; `DM_VK_PACE_BORROW_LEASE=4`/`3` restores the two-late pattern, `DM_VK_PACE_BORROW=0` still turns it off). Cap, sleep floor, scoring and backoff unchanged; show_at and the grid never move, so input latency is unchanged by construction.
- `pool_budget.h`/`gfx_vk_gmem_lazy.inc`: a pool tick's scan/place work is budgeted to 6 ms, the rest deferred to the next tick inside a 16 ms slack (a 93 ms transition tick in the 1.9.10 log); the first pool always runs and no placement is split. `DM_VK_POOL_TICK_BUDGET=0` (or `DM_VK_POOL_BUDGET=0`) turns it off.
- Dynamic shadow (`DM_SHADOW_DYNAMIC=1`, opt-in, off by default): the chosen tier is a ceiling, 0 asked while the variable resolution is below its ceiling, restored at it and when the toggle goes off (loader.c `dm_shadow_dynamic`, a pure function of the flag so recovery cannot stick). The preset already runs tier 0, Low/Medium measured the same GPU time, and the game reads the tier in its graphics mode setup at its start, so the live effect is unproven; docked mode and tier 0 are untouched.
- Existing settings are kept; the floor change reaches variable-resolution users, the borrow reaches slipping display-grid sessions. On-device effects are unmeasured: run the heavy scene at 630p and read the fallback lines for the climb back to 630, `why_no_lease`/`pace_borrow` good/seen, `pool_tick total_ms`, and evenness.

### 1.9.10 Below the game's floor (420/360), pace-borrow lease widened

- Pair Android 1.90.10 (code 72) with launcher 1.9.10. Verify an upgrade from signed 1.90.9 and compare the preparation stamp, tools and pack library.
- `DM_RENDER_LEVELS` gains the host's 420 and 360 under the game's eight handheld levels, and `DM_RENDER_GAME_FLOOR=480` names where the game's sizes end (android_defaults.txt; the built-in profile reaches existing players over their old defaults.txt, and the launcher's toggle note names the smallest level, 360p, from the list). Under the floor the level stub is held at 480 and the view-size stubs scale that level's views by rows/480 (loader.c rows_put); +0x290 is cleared after a factor other than 1.0 so a step between scaled sizes (420 to 360) recomputes, and kept on the return to 1.0 so that return recomputes once. The rule (dyn_rows.h game_floor) goes under the floor at once while severe, crosses to 420 after three merely-over windows in a row at 480, and goes deeper than 420 only while severe; the gain guard, down-bans and idle-climb guard are unchanged, and held windows are logged (sub_held). `DM_RENDER_FLOOR=480` in env.txt trims the levels back to the game's floor. Docked mode ignores the levels and the game floor and keeps its range; a stub without the view sizes takes no host sizes. A fixed `DM_RENDER_ROWS=360`/`DM_RENDER_SCALE` down to 360/810 is taken handheld with the levels listed. On a device, run the heavy scene at 630p with the toggle on and read the fallback lines: 480 held, then 420/360 under severe or sustained load, the picture at those rows (not stuck at 420 after a step to 360), and the climb back; with the NPU upscaler, read the `[npu]` graph lines for the dispatch size the game chose under the floor and whether the six graph slots lasted.
- `pace_borrow.h`: a lease needs two lates in the last four originals (was three; `DM_VK_PACE_BORROW_LEASE=3` restores it, `DM_VK_PACE_BORROW=0` still turns the borrow off). Scoring, backoff, cap and sleep floor unchanged. On a device, compare `why_no_lease` in chain_window and pace_borrow good/seen against 1.9.9 in the same slipping stretch.
- Existing settings are kept; the new floor reaches variable-resolution users. On-device effects are unmeasured.

### 1.9.9 Pace-slack borrowing generalised, chain window

- Pair Android 1.90.9 (code 71) with launcher 1.9.9. Verify an upgrade from signed 1.90.8 and compare the preparation stamp, tools and pack library.
- `pace_borrow.h`: originals shown a refresh late twice in three earn a lease to shorten the replay's pacing sleep by up to 3 ms (3/8 of a refresh at most), generation on or off and at odd holds (2-7 refresh periods) as well as the four-slot pair the preroll already covers; the preroll keeps precedence where it fires. The grid and show_at never move, a sleep of 2 ms or less lends nothing, 0.5 ms of idle stays, and guarded/suspect/spacing stops the trial. Borrowed originals are scored on their gap against the nominal one: two crowding gaps, or few nominal gaps in twelve, back off 2 s; twelve with at least six nominal renew. `DM_VK_PACE_BORROW=0` (or `DM_VK_SAFE`) turns it off, `DM_VK_PACE_BORROW_MS` only lowers the cap. On a device, run the heavy scene at 720p/30 cap with generation on, off and at a 40 fps cap, and read `pace_borrow` (trials/used/seen/good/backoff) beside frame p95 and over37.5: the borrow should fire in all three and p95 should not worsen with it off/on (`DM_VK_PACE_BORROW=0` A/B).
- `chain_window.h` logs every 300 pace sleeps: sleep p50/p95 and the share at least 2 ms, queue depth at wake (game frames ahead of replay presents), wake-to-publish p50/p95, ready margin (show_at less publish) p50/p95 and late share, borrow/preroll/no-borrow reason counts, and the mapped parks' count, mean start offset from the frame boundary and ms per frame (`dm_mapped_park_totals` in nvn_queue.inc). Log only, on by default; `scripts/analyze-log.py` summarises it and the cumulative `pace_borrow` line.
- No default changes: settings, presets and docked mode are untouched; the borrow reaches only a display-grid session whose originals are already slipping a refresh. On-device effects are unmeasured.

### 1.9.8 Idle-climb guard, proportional step down, FG hold recovery, HUD summary

- Pair Android 1.90.8 (code 70) with launcher 1.9.8. Verify an upgrade from signed 1.90.7 and compare the preparation stamp, tools and pack library.
- The variable-resolution rule (`dyn_rows.h`) no longer counts a load or idle window (GPU p90 under 25 % of the hold, `DR_IDLE`) towards climbing: six in a row (`DR_IDLE_FITS`) step up one level, idle windows are counted in the fallback log line, and `DM_RENDER_IDLE_GUARD=0` restores the old climb. A severe window steps down to the level its excess asks for in one window (target rows = current rows times the cube root of `DR_FIT` of the hold over p90; at 1.5 of the hold 630p goes straight to 480p), skipped levels wait undoubled, and `DM_RENDER_PROP_DOWN=0` restores one-or-two steps. On a device, run the heavy scene, a loading screen and the re-entry at 630p with the toggle on and read the fallback lines: no climb during the load, one step to the floor on re-entry.
- Adaptive frame generation (`fg_load.h`) resumes after two windows once the source is at most 34.5 ms with the GPU under 31 ms, whatever the trial cost or gain; no hold runs past 20 windows (`hold_cap`), a long hold logs `hold_wait`, and the `adaptive_hold` line carries `hold_windows`/`holds`/`resumes`/`hold_caps`. `DM_VK_FG_HOLD_RELAX=0` restores the old recovery test, uncapped.
- The HUD shows generation as one summary line ("30→60 · EVEN 92%", Korean "30→60 · 균일 92%"; shown is the scanout rate where reported, else submissions) instead of SENT, OUT and EVEN rows, in the FPS, full and horizontal layouts. The launcher and HUD follow the system language unless a language was picked in the launcher (`UiLang`: system default, Korean, English).
- No default changes: the rule changes reach only variable-resolution and frame-generation users; docked mode and saved settings are untouched. On-device effects are unmeasured.

### 1.9.7 Variable-resolution toggle and rule fixes

- Pair Android 1.90.7 (code 69) with launcher 1.9.7. Verify an upgrade from signed 1.90.6 and compare the preparation stamp, tools and pack library.
- Dynamic left the 3D resolution choices: `DM_RENDER_FALLBACK` is a toggle of its own in the launcher and the side menu (on by default, handheld with the profile's levels only; docked hides it and the host quietly ignores a carried-over 1). A saved `dynamic` migrates in `showSettings` after `mergePanel` to the largest level's ceiling (810p) with the toggle on; the legacy `DM_RENDER_ROWS=dynamic` still reads that way in the host. Live reads answer the ceiling, `panel.txt` writes the rows and toggle as a pair, a ceiling that is not a level (960p) is inserted into the walk, and `LiveSettings` carries the toggle. Verify the migration, the docked screen (no toggle, 864p default), and a menu toggle off restoring the ceiling at once.
- The rule (`dyn_rows.h`) judges shown p90 beside GPU p90 (down where shown is over 1.05 of the hold and GPU over 0.85, so the 90-100 % dead band steps down and a CPU-bound slip does not), keeps or pushes further down a step that freed under 3 % of the hold while severe instead of returning, bans a useless down-step for 5 s doubling to 20 s (was 20 to 160) with blocked windows logged, drops only a hitch's sample, judges a window early once 12 frames span 0.6 s, and leaves the skipped level of a two-level jump waiting. On a device, run the heavy scene at 630p with the toggle on and read the fallback lines: steps, shown p90, guard-held lines, source fps at the floor. On-device effects are unmeasured.

### 1.9.6 Docked default, generation guard, resolution fallback and clock reading

- Pair Android 1.90.6 (code 68) with launcher 1.9.6. Verify an upgrade from signed 1.90.5 and compare the preparation stamp, tools and pack library.
- Docked mode with no saved dock choice defaults to 864p again: the profile-defaults overwrite in `Launcher.define` skips `DM_RENDER_ROWS` while docked (`defaultApplies`). Verify handheld still defaults to the preset's 630p and a saved dock choice still wins.
- The preset's generation default applies only with no saved `DM_VK_FG` choice, a 30 fps cap and a refresh 30 divides an even number of times (`fgPresetFits`: 60/120/240 Hz, not 90/144/165). A default also reaches an existing player who never saved that setting; the docs now say so instead of "new player" only.
- `DM_RENDER_FALLBACK=1` in `env.txt` (opt-in, off by default, unmeasured): a fixed size is a ceiling and the Dynamic rule walks levels at or below it (630 → 576/540 → 480 floor), stepping down on a 60-frame window whose GPU p90 at the top clock (as read where the clock is unknown) is over the hold, undoing a step that frees under 3 % of the hold, and climbing back to the ceiling when it fits. Log lines say `3D resolution fallback`. A menu pick changes the ceiling; Dynamic itself is unchanged. A/B the heavy scene with it off/on and read the step lines, source fps and `gpu_p95_ms`.
- The `fps_cap` log line gains `shadow_tier`, `fg_adaptive`, `fast_cores`, `gpu_floor` and `render_rows` (0: Dynamic; `-`/-1 unknown). `gpu_mhz` falls back from `clock_mhz` to `gpuclk` to `devfreq/cur_freq`, logging the source once; on the Y700 it read -1 before, so check the `[slow] the GPU clock is read from` line first.
- `fg_grid_mid` clears the odd slot count an odd pair snapped; the EVEN counters restart on a cap or generation change, their window is capped at 7,200 gaps (halved past it) and permille is computed in 64 bits. NPU sample rejection is back to the decision span (after the in-part to after the wait, 20 ms); odd in/out stamps only drop `in_us`/`out_us`.
- `docs/30fps-roadmap.md` records the arithmetic (26 ms GPU fits the 33.3 ms cap, 42 ms needs about a 24 % cut for margin) and the lever priorities. On-device effects are unmeasured.

### 1.9.5 Frame-generation evenness, odd-slot grid and smoothness preset

- Pair Android 1.90.5 (code 67) with launcher 1.9.5. Verify an upgrade from signed 1.90.4 and compare the preparation stamp, tools and pack library.
- Scanouts and even gaps are diagnostics: `fg_cadence`/`swap_images` gain `scanout`, `even`, `even_n`, `even_pct` (a gap strictly within half a refresh of the cap-with-generation interval; at 40 fps with generation at 120 Hz every gap sits exactly half a refresh away, so `even_pct` reads near zero there by construction). The HUD adds OUT/출력 (scanout rate) and EVEN/균일 beside SENT/제출. `scripts/analyze-log.py` summarises them.
- `DM_VK_FG_ODD_GRID=1` (off by default, `DM_VK_SAFE` disables) snaps an odd hold's midpoint (3/5/7 refreshes) half a refresh earlier onto the grid phase and puts the original `(slots+1)/2` refreshes after it; `DM_VK_FG_REBASE=1` also rebases a late pair forward. `DM_VK_FG_QUALITY=1` (off by default) pauses generation 3 s when under 35 % of 240 scanout gaps were even. Phase/spacing controllers stay four-slot only. On a device, A/B 40 fps generation with the switches off/on and read `odd_snapped`/`odd_rebased`, `mid_late`, `fg_timing` slack and the gap pattern; do not judge the odd hold by `even_pct`.
- A new player's defaults are the smoothness preset (630p, Snapdragon GSR, generation and Prioritize 30 on, low shadows, 30 fps cap, fast cores on, GPU floor off; `android_defaults.txt`). Saved launcher/panel choices still win. Verify a fresh install shows the preset and an upgrade keeps its settings.
- `npu_split` gains `in_us`/`out_us` (five timestamps; the split decision is unchanged) and `stage_pairs` gains `cap_slow`, `cap_neither`, `chain_only`, `borrow_shadow`, `borrow_ms` beside its existing fields. The launcher NPU note says GSR is usually faster for speed. On-device effects are unmeasured; see `docs/smoothness-review.md` for the verification protocol.

### 1.9.4 Retention grace and host-stage diagnostics

- Pair Android 1.90.4 (code 66) with launcher 1.9.4. Verify an upgrade from signed 1.90.3 and compare the preparation stamp, tools and pack library.
- A long-retention candidate failing only the available-memory entry/keep test (2,304/2,176 MiB) defers eviction for up to 300 presents, once per hold and never renewed, while MemAvailable stays at or above 2,048 MiB and pressure is not critical; below the floor or at critical pressure eviction is immediate. Deferred bytes compete for the same two slots and 96 MiB total. Low pressure held only by its hysteresis band does not block a hold when available memory is back at 2,304 MiB. Set `DM_VK_IMAGE_RETAIN_GRACE=0` to restore the old thresholds. On a device, check `tex_reuse event=grace`, the `drop=` reason on `event=evict` (`avail_entry`, `avail_exit`, `hard_floor`, `critical`, `priority`, `total_cap`, `idle`, `grace_expired`) and `tex_retain` `grace_now`/`grace_kib`/`grace_starts_total`/`grace_expired_total`.
- `stage_pairs` keeps its game/GPU-only fields and adds a host (replay/recorder) partition of slow intervals (`neither_host`, `host_only`, `game_noh`, `gpu_noh`, `both_noh`, `game_host`, `gpu_host`, `all_three`, `host_unknown`, summing to `slow`). The HUD's accepted-submission rate is labelled SENT/제출, not OUT/출력; it is not a scanout rate.
- `scripts/analyze-log.py` also summarises `upscale_activity` counter deltas, `npu_split`, `fg_cadence`/`fg_phase` gap buckets and the `swap_images` display metrics. Do not claim a performance gain from host or synthetic tests; on-device effects are unmeasured.

### 1.9.3 Large retained images and hitch histogram

- Pair Android 1.90.3 (code 65) with launcher 1.9.3. Verify an upgrade from signed 1.90.2 and compare the preparation stamp, tools and pack library.
- Long retention keeps at most two images and 96 MiB combined, but one image may now allocate up to 64 MiB (was 48 MiB); slot byte accounting enforces the combined cap, so a 64 MiB hold leaves at most 32 MiB for the other slot. The 14 GiB total RAM, 2,304/2,176 MiB available-memory hysteresis and pressure cutoffs are unchanged. Set `DM_VK_IMAGE_RETAIN_BIG=0` to restore the 48 MiB per-image cap, or `DM_VK_IMAGE_RETAIN=0` to disable long retention. On a device, check `tex_reuse event=hold` for a 56 MiB-class allocation at scene transitions and `tex_retain` `long_now`/`long_kib`.
- `[perf] hitch_hist` counts source frame intervals of 40-50, 50-66.7, 66.7-83.3 and 83.3-100 ms plus over-100 ms and the in-range peak, every 900 samples. The existing over-100 ms hitch gate is unchanged. Set `DM_HITCH_HIST=0` to stop counting. Summarise exported logs with `scripts/analyze-log.py`.
- Measure on a device with the [1.9.3 A/B test plan](ab-testing-1.9.3.md): same route, cold and warm runs kept separate, frame generation off and on, 630p and 720p. Do not claim a performance gain from host or synthetic tests.

### 1.9.2 GPU image lifetime and descriptor updates

- Pair Android 1.90.2 (code 64) with launcher 1.9.2. Verify an upgrade from signed 1.90.1 and compare the preparation stamp, tools and pack library.
- D/E can defer normal age eviction on at most two tracked packaged images, each over 8 MiB and up to 48 MiB of allocated memory, for up to 3,600 idle presents. Prepared images rank above large single-level arrays and other uploads taking at least 8 ms. Automatic policy requires at least 14 GiB total RAM, 2,304 MiB available on entry and 2,176 MiB to keep a hold. Pressure, RAM saving, explicit budgets, alias checks and heap drains still take precedence.
- Match `tex_reuse` by `tex_ref` and dimensions within one run. Only a subsequent `hit` confirms a held image was used. Inspect `dirty`, `release`, `evict` and its reason. The bounded recent eviction index can miss a `remake` on collision. Check `tex_retain` for totals. No image content is saved by this policy.
- C/E group compatible adjacent static vertex and pixel bindings and compare only storage rows visible to graphics c0. Set `DM_VK_SET_RUNS=0` to disable both. Keep support bindings separate. Capture, dynamic, texel-buffer and unsupported layouts use the original writes. Check packed replay with `t_set_runs` and run `CHECK_ARM64=1 CHECK_VULKAN=1 bash dm/android/tests/run_render_checks.sh`.
- Compare the same route, cache state, power mode, resolution and frame generation settings. Record first and repeat entries separately. In slow `draw_phases` frames, `set_runs` counts grouped stage updates and `set_saved` counts eliminated write records across the frame. The four `set_*_ms` fields are wall times for sampled draws and include resource preparation, retries and waits. Compare source frame intervals over 50 ms and maxima before attributing any change to the driver.

### 1.9.1 Scene loading

- Keep Android 1.90.1, code 63 and the launcher's 1.9.1 label together. Compare the preparation tools and signing certificate with the public 1.90 APK.
- On the system driver, compare identical routes with the same power mode, 720p, 30 FPS, and unchanged GSR and frame generation settings. Record cold entry and repeat entry separately. Check `swap_images` timing before comparing the maximum display gap and gaps over 50 ms per minute.
- Check `tex_boot`, both `chain_prefix` plans and the corresponding `lab_array` demand records. A queued request is not proof of reuse. Match `pool_work` with `pool_ahead` and `replay_peak` by frame. Pool allocation is part of placement time. The cumulative `tex_page_cost` reports wall time in worker reads, not extra frame time.
- The 1.9 Y700 Gen 4 log (system Qualcomm, 720p GSR, 30 FPS, adaptive 2x) showed a 603 ms source interval during a transition around 91 seconds. Use synthetic workloads for the Android build. Device testing of this update is pending.

### 1.9 Scene transitions

- Keep Android 1.90, code 62 and the launcher's 1.9 label together. Verify a signed upgrade over 1.80.8. Check the preparation stamp, tool archive and native packer against the previous APK.
- The launcher sets DM_SCENE_LAB to E by default, or A to disable. B, C and D isolate pipeline, renderer/wait and texture paths in an env override. Only opt into progressive texture loading separately.
- Compare the same route and power mode after one warm-up. Check prewarm_cache and lab_prewarm, lab_render folded, lab_sync and lab_gpu_status hits. A ready image alone does not prove reuse. Review lab_array prepared and the first six complete foreground windows in lab_summary, plus nvn_hitch at scene entry. Synthetic results do not measure gameplay.

### 1.8.8 Scene entry and reuse

- Check code 61, Android 1.80.8 and launcher 1.8.8. Test a signed update over 1.80.7 with an existing 4 GB cache.
- Replay the 4943 → 4648 → 4504 → 4436 MiB memory trace. Check image_large mid_kept and mid_65792 / mid_66048 alongside image_slow alloc_ms. All device memory still counts against the spare budget.
- With progressive loading enabled, match tex_pair warm_starts, warm_done, cold_skip, cold_prefix and repeat with tex_slow. probe_us, compare_us and copy_us accumulate on repeat probes. The worker uses private pages only. Unknown residency uses the full validation path.
- Check mip_traffic surge_holds and narrow_jobs, and adaptive_hold under both high load and recovery. Compare game_window and swap_images over the same route and power mode. The synthetic tests do not measure device performance.

### 1.8.7 Long-lived arrays and scene changes

- Verify launcher 1.8.7, package 1.80.7, code 60, an update from code 59 and the 4 GB default. Keep explicit cache choices.
- Test the two reserved slots with an intervening request. Reproduce a long lead, a split destination, partial mappings, an altered last byte, cancellation and memory pressure. Run the real file worker and the scalar comparison on the host and AArch64.
- Only with progressive loading enabled, the two slots can each reserve up to 40 MiB of source and 40 MiB of output address space on high-memory devices. The worker grows its prepared prefix in stages, touches pages on demand and trims slots under pressure. Check tex_pair ready4/ready8 and used4/used8 separately. A repeat is another delivery of an already used entry. These counters accumulate per process.
- Compare matching scene transitions on hardware. Check tex_slow cached_layers, mip_traffic bursts and secondary_trial_tid against the actual worker ID. First-use uploads and exact image reads can still block. Device performance is unverified.

### 1.8.6 Paired layers and guest wait diagnostics

- Launcher 1.8.6, Android 1.80.6, code 59. Check a signed upgrade over 1.80.5 and a clean install. Keep the existing cache and sign with the same certificate.
- Run the host and ARM64 texture worker tests with the normal slot occupied, a mapping one byte short, a changed source, early demand and cancellation. Verify the main thread never waits for the second layer. The additional reader allocation can include up to 12 MiB each of raw and decoded bytes. It is disabled in RAM saver modes.
- Compare matching power profiles, routes and antialiasing with progressive loading enabled. Correlate the short-lived tex_ref value on tex_pair_offer and tex_slow and compare tex_pair full and partial delivery counts. An accepted job or a disk lookup alone does not prove a frame used both layers.
- Check secondary_tail_ms and secondary_tail_cpu_ms when secondary_cpu_ms is unavailable. The later sample covers only the end of a wait and does not train the CPU placement policy. Measure actual frame gaps on a device separately.

### 1.8.5 Texture history and prioritized reads

- Keep the application ID and the certificate unchanged. The launcher displays 1.8.5, the APK uses 1.80.5 and version code 58. Verify an upgrade over 1.80.4.
- Run `bash dm/android/tests/run_upload_stripes.sh` with host sanitizers and AArch64 emulation. The tests exercise migration from the shipped host stamp, invalid history rejection, and a real file-backed worker with two layers, live source mutations and memory pressure.
- The history is shape metadata only. Bump its profile if the key layout or meaning of a score changes. Do not reuse arbitrary build identities. `tex_history` reports loaded entries after aging, migration and the current shape count. Saves count file writes.
- Check `tex_priority_array` hits and KiB. A partial hit can supply a single layer. `tex_demand` reports preview submissions, retries and reclaimed slots. Check `tex_mip_cache top_hits` for actual restoration and `tex_hot_pages` for bytes read before demand. A submitted request does not guarantee reuse.
- Repeat the same transition with the same driver and resolution. Compare game frame intervals and upload times. Check both RAM saver profiles and normal mode. Device testing is required for performance claims.

### 1.8.4 Texture staging verification

- Enable progressive loading, restart the game and repeat the same route with the same resolution and driver. Pair `tex_mip_cache` hits with `mip_pool published` and restores. A staging hit alone does not prove that a preview appeared on screen.
- Compare `tex_mip_pages` reads and `tex_burst` retries with frame times during scene changes. Queued registrations expire. Direct demand can still fall back to a synchronous decode.
- Use `mip_level_gate` and `tex_single` to separate single-level images from chains and check how often early full-resolution decode is possible. Test both RAM profiles and keep the same shader cache when comparing startup time.
- Run the texture async, segment, scene and mip stream tests before packaging. Device measurements are required for display quality, storage latency and frame pacing.

### 1.8.3 Streaming and pipeline verification

- With progressive loading enabled, check `mip_pool_gate` for rejection reasons. An ID marked as filtered is only an access classification. `mip_stream previews` counts recorded tails. `mip_pool published` counts descriptor changes, and `mip_stream restored` includes forced restores. Multiple IDs may refer to one image.
- `mip_traffic` reports burst frames, optional work held, expired holds, first-use routes and immediate restores. Direct reads and dirty content bypass the optional budget. A single-level image has no smaller mip.
- Check `tex_wave` for cold candidates, short mappings, slot limits and actually consumed groups. Check `tex_small_read` for read heads, merged requests and deferrals. Compare the same route and driver with and without a warm cache.
- Compare `prewarm_seed`, `prewarm_cache` and `prewarm_complete`. Worker timings overlap. Elapsed time includes background work. Preserve the shader rewrite ABI on compatible changes and bump `PW_SEED_ABI` whenever generated modules, layouts or pipeline creation become incompatible outside the existing chain stamp.
- The Lavapipe test also reuses a pool ID and samples a restricted view through a simulated burst. This is separate from actual device measurements.

### 1.8.2 Progressive pool reads

Turn on progressive texture loading and collect a log after entering and revisiting a busy area. Use the same camera path, system driver, window size, 3D resolution and power mode. Compare cold and warm sessions separately.

1. Check `mip_pool shaders`, `filtered` and `cold`. They count rewritten shaders, eligible accesses and new images. `ready` skips an already prepared image. Exact and subset accesses keep the full image.
2. `published` counts restricted descriptor changes. `promoted` counts pool images restored to full resolution, including forced restores. Different IDs can share an image. Neither counter alone measures visible pixels. Check `mip_stream forced` and `mip_gate failed` alongside them.
3. `mip_layers` counts arrays, base layer slices and transferred layers. Single-level textures have no tail. For those, check `tex_wave` for background extensions and actual use. `tex_small_read` reports prioritized registrations and late reads.
4. `producer_kind` identifies the source of long waits. `producer_help_ms` measures the time a wider CPU mask was permitted. It cannot establish which core Android actually scheduled.

From dm/android, run `bash tests/run_pool_stream.sh` and `bash tests/run_mip_vk.sh` with glslc, spirv-val, a C compiler, Vulkan headers and Lavapipe. The former checks actual rewritten marks. The latter samples synthetic array data at each upload boundary.

### 1.8.1 Texture diagnostics and controller checks

With `DM_VK_MIP_STREAM=1`, check cumulative `mip_bind` (shader and sampler eligibility), `mip_gate` (cold image exclusions) and `mip_stream`. A preview upload increments `previews`. Successful lower-resolution image view lookups increment `preview_views`, which may count several bindings of one image. Neither proves that a pixel reached the display. Compare `restored`, `forced` and `failed` after revisiting a scene. Large tracked images do not need a successful file hint. An untracked upload never qualifies.

Array textures and single-level images use a separate path. Check `tex_priority` including `small_arrays`, `low_room`, `layer_limit` and `relocated_segments`. For repeatable cold and warm runs, compare the same scene's `tex_slow` upload time, major faults, off-CPU time and `tex_stream_prep` reuse. File layout history permits a cache lookup only. Live bytes must still match. Keep RAM saver on for its original limits.

Test native, 720p and 900p with the same HUD layout. The bitmap scales once by the ratio of swapchain width to surface width. `DM_USB_XINPUT=1` is opt-in for a single matching USB Xbox controller. The launcher requests permission only on user action. The game takes over input and output as a pair, releases both on pause and checks permission again on resume. Test both face button mappings, stick axes, Guide, menu navigation, disconnection and stopping a pulse on sleep. `usb_xinput=ready` and `rumble_request=1 route=usb_xinput` indicate transport and request status. Verify motor movement physically.

### 1.8 Presentation and streaming

`DM_OPMODE` selects handheld (0) or docked (1). The launcher remembers `DM_RENDER_ROWS` separately. The profile targets 810 or 864 rows at native 3D, and the game has discrete levels. `DM_WINDOW_ROWS` caps the final 16:9 picture before the compositor (0 native, 720/900/1080/1440); preserve aspect and fall back to native on rejection. Check `display_target` against the game render and upscale sizes.

`DM_VK_MIP_STREAM=1` opts into lower mips first for eligible read-only compressed textures, then a budgeted base mip on reuse. Explicit LOD, incompatible views and writes require full content. Check `mip_stream` counts, including forced restores, and compare image stability. This is mip selection, not screen tile prediction. The largest array stalls use a separate path. `tex_priority` tracks first_layers, file_segments and read_only_offers. A session-local file admission hint never replaces a live byte check. Cache size choices and format are unchanged.

For a comparison, keep the same save, route, power mode and frame cap. Measure cold entry separately from revisits. Check late presentations and upload faults alongside header_hits, clear_mrt, clear_ds, cold_helper_kib and notified_polls. These counters are work counts, not milliseconds saved.

### 1.7 Scene streaming and frame stalls

Use versionCode 52 and versionName/tag 1.7. Exercise a clean install and update from 1.6.2 (51), including the 4 GB preference. Run dm/android/tests/run_upload_stripes.sh on the host and ARM64. Compare the multi-level copy against the serial output, change or corrupt individual cache segments, and check reserve expiration and pool generation changes.

For device testing keep driver, power mode, game route, resolution, frame cap and upscaler fixed. Run the same transition twice. Record the number of intervals over 50, 100 and 250 ms per minute, peak interval and memory pressure. Align tex_stream_prep, tex_disk, tex_grid, pool_reuse, pool_work and caller_producer by time. Treat a missing worker CPU sample as unknown. Validate first-use and repeated loads separately. DM_VK_POOL_REUSE=0 and DM_VK_UPLOAD_GRID=0 independently disable buffer recycling and batched mip copies for comparison.

### 1.6.2 Texture delivery and render scheduling

Use versionCode 51 and versionName/tag 1.6.2. Check both a clean installation and the upgrade from 1.6.1 (50). Verify the cache selector in both locales and test legacy settings below and above the new 4–8 GB range. Check the host and ARM64 render, image, texture and worker tests, and the software Vulkan output comparisons.

For matched device runs, compare slow-frame counts and frame gaps with the same driver, power profile and scene. In image_large, mid_65792 and mid_66048 count handoffs before binding. Check mid_bind_failed and mid_trim as well. Up to 193 MiB of additional staging is conditional on memory and device checks. DM_VK_IMAGE_STAGE_MID=0 disables the additional sizes. In tex_prefix, compact_reused and disk_ready describe ready layers. Use tex_disk delivered for actual disk deliveries. In exec_slow, compact_binds and compact_runs measure use of the inline path. mid_flush_ms and target_check_ms are nested in replay wall time and include waits. peak_check_ms is the maximum single timed boundary. In render_budget, compare candidates, grants, revoked and pass_extensions separately. In game_workers, check the eligibility and rejection counters and watch for regressions. Test the RAM saver separately.

### 1.6.1 Worker scheduling and Vulkan frame costs

Use versionCode 50 and versionName/tag 1.6.1. Verify fresh install and an update over 1.6 (49), using the same signing certificate. Run the host sanitizer and ARM64 tests, software Vulkan comparisons including the alternate clear pass, and both launcher locales. No game assets are needed.

For device validation hold the scene, power mode, resolution, driver and upscaler fixed. Separate first visits and repeats. Compare matched slow frames, game and GPU p95, frame presentation gaps and large hitches across comparable runs. Check `game_workers` for CPU-active signal senders and restores, `render_budget` for actual extensions, fallback clears and spread scans, and `present_cost` for the component times on a single slow frame. The latter measures host wall time including frontend pacing. Use `fg_gpu` for sampled flow and warp times where timestamps are supported. These timings overlap other work. Check images after scene transitions and avoid inferring a device performance gain from CI.

### 1.6 Persistent texture conversions and load order

Build versionCode 49 and versionName/tag 1.6. Test the 1.5.5 (48) upgrade and fresh install. Run the texture_disk test under host sanitizers and ARM64 QEMU and check launcher cache ownership, limits and deletion isolation. On device, run the same route twice with the same driver, resolution, power mode and upscaler. Compare long frames, tex_disk hit_pct and delivered_kib, tex_disk_store file_bytes versus raw_bytes, tex_order slice_hits and image_slow allocation and bind times. Counters are cumulative per process. The 4/8/16 GB estimates model only the last 8192 distinct requests by uncompressed size in this run. They exclude earlier runs and cannot measure frame savings.

### 1.5.5 NPU pipeline reuse, status and upload scheduling

Use versionCode 48 and versionName/tag 1.5.5. Test a fresh installation and an update from 1.5.4 (47). Check both launcher languages and the GPU-only path. On supported hardware, check the first split after a cold and warm launch. Compare `npu_pipeline` build times, `npu_split` samples and `npu_success`. The game menu reports only successful work from this activation. Check the early hints and copy yields in `tex_active` during large scene transitions.

### 1.5.4 game upscaler, NPU overlap and large textures

Use versionCode 47, versionName and tag 1.5.4. Verify fresh installation and a signed upgrade from 1.5.3 (46). Run the launcher tests in Korean and English, host and ARM64 row tests, asynchronous texture tests and the software Vulkan packed FXAA comparisons.

On device, compare the same scene, save, 3D resolution, AA, thermal and power mode. Change only NPU with Game's own selected. Check the changes in game_dispatches, npu_submitted, npu_success, npu_graph_fail and npu_watchdog together with row_split and npu_runtime. A device node probe alone does not establish whether HTP executed. Compare tex_active with major faults, upload times and slow frames during a cold transition. File advice can complete without bringing pages into RAM.

### 1.5.3 transition stalls and GSR direct output

Use versionCode 46, versionName and tag 1.5.3. Check a clean installation and a signed update from 1.5.2 (45). Run host and ARM64 render checks, texture worker tests, queue tests and the software Vulkan GSR comparisons. Test direct typed stores with the aggregate storage feature disabled and the specific packed format supported.

On device, repeat the same transition and camera movement with the same save, resolution, shadow settings, driver, power mode and cap. Separate first use from repeated runs. Track display intervals over 50 ms and the worst gap. Correlate pool_work, pool_budget, tex_page_read, tex_small_read, caller_producer, sync_hitch and sgsr_route. The replay and presenter observe overlapping work, so their times must not be added. Read-ahead and prepared storage counts do not measure time saved.

### 1.5.2 texture reads, waits and 720p presentation

Use versionCode 45 and versionName/tag 1.5.2. Verify clean install and update from 1.5.1 (44), including launcher discovery, signature continuity and save retention. Run the host sanitizer and ARM64 suites, texture worker tests and both tiled and plain Vulkan comparisons. Include the exact 3/4 boundary and a ratio just above it.

On device, use the same save, route, driver, display rate, power mode, shadow setting and frame cap. Repeat 720p with frame generation off and on. Separate cold loads from repeat runs. Compare source intervals over 50 and 100 ms, worst frame and generated cadence. Inspect `tex_small_read` completions, joins and demand matches, `caller_wait` at hitches, `fg_delivery` and changes in cumulative `upscale_activity` counters. SGSR dispatches record commands, and NPU successes count successful runtime returns before watchdog expiry. Neither measures displayed frames or power. Compare the game's upscaler with NPU disabled and enabled separately from GSR 1.

### 1.5.1 first scene and streaming checks

Use versionCode 44, versionName and tag 1.5.1. Check the signed package over versionCode 43 (1.50), as a clean install, and with the previous launcher's public update parser.

Run CHECK_ARM64=1 CHECK_VULKAN=1 bash dm/android/tests/run_render_checks.sh and bash dm/android/tests/run_upload_stripes.sh. Test a 297216 KiB memory requirement, exact-size reuse only after retirement, pressure and saver rejection, a zero-history first encounter, cancellation during creation, parallel upload equality and read cancellation.

For a device comparison, fix the driver, route, starting save, power mode, cap, resolution and frame generation. Separate the first visit and a return visit. Match front_hitch to the preceding frame. Check image_first, image_large, tex_source, tex_array and upload_groups before interpreting a change in long frame gaps. Counters can overlap. File read completion does not guarantee page residency at draw time. The software Vulkan checks use synthetic resources and cannot predict a device frame rate.

### 1.5 scene preparation checks

Build versionCode 43 with versionName and tag `1.50`. Verify the exact APK name `ocarina-native-z-1.50.apk`, public URL, digest, package ID and signer with the previous updater. Test both a fresh Android 14 installation and an upgrade over `1.40` (42). Check that the launcher displays `1.5` and that the upgrade keeps settings and saves.

- Compare first and repeat entries on the same route with identical power mode, driver, RAM saver, resolution and frame cap. Match `front_hitch` to the preceding replay frame. Review `replay_peak`, `exec_slow` and `draw_phases` together. Several timings overlap.
- Test both fresh Vulkan allocations and reuse after GPU completion. Compare the worker's spare hints with actual reuse. Check cancellation as available RAM falls and confirm that a late or incompatible prediction falls back to the normal allocation path.
- Verify sparse vertex ranges with slightly shifted offsets, dense overlapping draws and modified source bytes. Compare the results with a full buffer copy. Check that unused, changed or late texture prefixes reduce speculative work and that a verified hit can restore it.

The Y700 Gen 4 tests used synthetic data and the system Qualcomm driver. The low-memory scenario supplied a simulated RAM budget to the policy. Real game transitions and actual memory pressure still need device testing.

### 1.4 transition checks

Build versionCode 42 with versionName and tag `1.40`. Verify an update over `1.3.9` (41), a clean Android 14 install and the exact public APK URL, digest and literal version through the previous updater. The new launcher and log header display `1.4`. Check both the older milestone aliases and a future `1.4.1` update.

- Compare cold and repeat entries on the same route and power mode. Correlate `front_hitch`, `replay_peak`, `stage_window` and `sync_hitch` by frame. CPU and GPU waits overlap with replay work.
- Check `tex_gates` for image/virtual/linear flags (can overlap), file-only offers, queued prefixes and byte-verified hits. Sparse, linear and unverified bytes must never use this path. Check `tex_feedback` for unused predictions, throttling, reservations and verified reuse. Repeat under both RAM saver tiers.
- Inspect `vertex_plan` history hits, view lookups and partial stage binds. Check `pool_merge` direct imports, warm retries, copy faults and import duration. The bypassed range is a potential saving, not a measured copy time.
- Compare `cmd_producer` prompt counts and receipt wait with `DM_NVN_PROMPT_RECEIPT=0`. A prompt observation is a client probe, not evidence that a physical fence completed. The queue scheduler still waits for publication.

### 1.3.9 scene transitions

Build versionCode 41 with versionName and tag `1.3.9`. Check a fresh Android 14 installation and an upgrade over `1.30.8` (40). Keep the same signer and application ID. Verify the previous launcher parses the live URL and digest and checks the literal APK version.

- Compare `front_hitch` with the following `stage_window` over the same route, separately for first entry and return. Replay, texture upload and sync windows can overlap. Do not add their timings.
- `tex_large` traces mapping misses, partial layers and owner copies for large arrays. The reader gets a file offset or owned bytes. Dirty tracking and the full selected range comparison remain mandatory.
- `tex_scene` traces registration and upload bursts, order predictions and successful uses. On high-memory devices the usual 31 MiB preparation limit can temporarily reach 55 MiB. Pressure disables preparation. The 16 and 8 MiB saver caps stay fixed.
- `tex_retain` reports time-limited holds and subsequent revisits. `draw_phases` tracks geometry searches and their time separately from the remaining index work. Recheck allocation results with `t_gc_fit.c` and exercise the production texture worker with `run_upload_stripes.sh`.

### 1.3.8 large uploads and RAM saver

Build versionCode 40 with versionName and tag `1.30.8`. Check Android 14 clean install and upgrade from 1.30.7. Exercise both launcher languages, all RAM choices, grouped upload parity, pressure guards, pool copy cancellation, and first registration with no saved history.

- `DM_VK_RAM_SAVER=auto` selects the tier using reported physical memory. Manual values 0, 1 and 2 override the tier at launch. Default upper bounds for geometry are 512/256/128 MiB, spare images 256/96/64 MiB, asynchronous texture buffers 31/16/8 MiB. The normal pressure guards still apply. These are limits, not measured savings. Check `ram_saver` RSS separately from device availability and overlapping allocator counts.
- `tex_prefix` reports cumulative large jobs and actually consumed prefix bytes. Compare large_reused and prefix_kib with large_prepared. Reuse requires a matching descriptor, serial and complete byte validation of every selected layer. Late or changed data uses the ordinary path. Registration and large arrays share reserved capacity within the 12/8/4 MiB per 30 presents limit.
- Check `pool_merge` copy_helper_kib and copy_join_ms on eligible prepared and frozen merges. Set `DM_VK_RAW_GMEM_SPLIT=0` to disable. For staging, `DM_VK_STG_POST=0` restores inline cleanup. `stage_retire` counts private buffers and destruction time after completion, not time saved.
- On a device, repeat the same route with the same power mode and driver. Compare scene-entry gaps, GPU waits, memory, and revisits. Neither the host tests nor the Android emulator establish real hardware performance or low-RAM stability.

### 1.3.7 first-use texture preparation

Build versionCode 39 with versionName and tag `1.30.7`. Verify a signed upgrade from 1.30.6 and a clean install. Run the render and upload tests on the host and ARM64. Use the same route and tablet power mode on two launches. Include first entry into a new area, a return visit and a repeat after restart.

- The worker starts at Vulkan initialization. Packaged texture initialization and registration can submit one complete range from a live file piece. Up to 12 offers and 12 MiB per 30 presents, 8 MiB per texture, six slots with at most 31 MiB of input and output buffers. Common long mip chains, large surfaces and arrays can qualify on the first launch. Disable with `DM_VK_TEX_ASYNC=0`. Safe mode and explicit legacy read advice also disable the worker.
- Check cumulative `tex_async` counters. Compare deltas of cold, predicted, prepared, reused, reused_kib, late, changed, replaced and failed. Only reused counts fully validated output copies. Compare slow upload latency and major faults separately. A late pread may still warm the file cache. The 2,080-byte app-private history carries 128 shape keys and priority scores. It never supplies bytes or addresses.
- Check `tex_retain` for near returns, deferrals and revisits. The extra idle allowance only covers clean tracked images for up to 300 more presents, with at most 8 images and 16 or 32 MiB at 3 or 4 GiB available respectively. Disable with `DM_VK_IMAGE_RETAIN=0`.
- Inspect `cmd_cache` plan_hits and plan_steps and the feed_ms and latch_ms fields of mapped waits. These track buffer reuse and wait sources. Measure frame times separately. Disable capture planning with `DM_NVN_CAPTURE_PLAN=0`.

### 1.3.6 balancing game work and display timing

Build versionCode 38 with versionName and tag `1.30.6`. Test the signed upgrade over 1.30.5, the Android launcher in both languages, the host and ARM64 render tests, Vulkan output checks and diagnostic export.

Use the same route, driver, resolution, anti-aliasing and tablet power mode for both runs. Let the device cool before repeating. Exclude loading, settings changes and resume windows from steady-state comparisons and inspect those transitions separately.

- In `game_workers`, check stalled_senders, trial_pairs and reference_slow against wake_slow_frames and candidate_late_ms. An allowed CPU mask does not prove actual core residency.
- In `mapped_multi`, multi_direct counts dispatches on callback wakes that reused an intact ordered scan. Compare mapped_ms separately. In `tex_stream`, surface_sent counts accepted hints. Compare slow uploads and expired hints to assess I/O.
- With 2× interpolation at 30 FPS on 120 Hz, check alternating_trials, alternating_seen and alternating_even in `fg_cadence`. Compare the overall fraction of gap_2 intervals and final_late / samples at the same source FPS. Do not infer input latency from scanout reports.
- `stage_pairs` matches a producer interval to a completed GPU measurement by NVN frame ID. Slow means over 37.5 ms. game_only, gpu_only and both count which estimates exceeded 33.33 ms. neither can include pacing and scheduler waits. missing counts unmatched or invalid GPU probes. Samples are counted when the delayed measurement arrives and may cross a log window. Game time excludes measured waits but can still include preemption. Counts are diagnostic, never used to gate rendering.

### 1.3.5 display-aware pacing

Build versionCode 37 with tag and versionName `1.30.5`. Test the signed upgrade over 1.30.4. Run the native render tests on host and ARM64 and LauncherHomeTest in both languages.

- Check `display_mode` in an exported log for the Android window rate, Vulkan period, pacing rate and grid status. Test switching modes during gameplay and across sleep. A conflicting or unconfirmed high-frequency compositor timeline must not drive absolute presentation deadlines.
- Verify saved choices survive mode switches. Check a representative mode at 60, 90, 120, 144 and 165 Hz, as well as a fractional refresh. For example, 40 FPS is a three-refresh hold at 120 Hz and a 30 FPS effective cap at 90 Hz.
- With interpolation compare `fg_cadence`, the reported display FPS and source FPS for each stable mode. Only expect equal presentation gaps when the source spans an even number of refreshes and rendering finishes on time. On odd counts a 2× pair cannot occupy two equal whole intervals.
- Unlocked runs can show `resume_trial`, `window_trial` and `recovery`. Check rollback on continued pressure and reset on movie, power-policy or mode changes. Simulated timing tests do not establish device performance or input latency.

### 1.3.4 frame deadlines and texture streaming

Build versionCode 36 with tag and versionName `1.30.4`. Verify the signed upgrade over 1.30.3, ARM64 and host renderer tests, Vulkan validation, Java updater, notifications and exported diagnostics.

- At 120 Hz with 30 FPS interpolation, check `fg_phase` and the preroll_trials, preroll_used, preroll_seen, preroll_even and preroll_backoff counters. The original target must not move. Check near_windows and trial_gpu_ms when interpolation is suspended.
- Watch chain_split and chain_relief for texture jobs, then buffered, drained and expired in `tex_stream`. A queued hint is optional. Confirm bytes against the serial path with the first worker blocked.
- Check prep_kib, tail_offered, tail_used and pieces for large pool merges. Test insufficient headroom and cancellation. A successful offer alone does not prove overlap.
- Separately test 120 Hz unlocked after a quiet screen. Look for `resume_trial` when GPU time is available but clock frequency is unknown. Check 18 grace frames, fallback under sustained load and the 15 s cooldown. Compare 5 s source FPS and 10 s stage_window p95/p99 within the same resolution. Exclude transition windows. These times do not measure physical scanout or input latency.

### 1.3.3 frame pacing and burst handling

Build versionCode 35 with tag and versionName `1.30.3`. Verify the signed upgrade over 1.30.2. Test the ARM64 and host render suites, upload bytes with and without helper dispatch, Vulkan validation, notifications, and Android log export.

Use a 120 Hz device with the same save, 30 FPS cap and motion interpolation. Check `fg_cadence` (gap_2 as a fraction of reported intervals) and `fg_phase` (gap_31 and gap_22). Track align_sent, align_seen, align_even and align_backoff separately. These counters do not measure input latency. Check `tex_chain` for secondary helper work, `pool_tick` and `pool_merge` for slow pool preparation. The copy time is a subset of placement time. Inspect `game_workers` for leader_tid, prev_active_tid, active_mask, bridged and candidate_late_ms. An expanded mask permits scheduling and does not measure actual core residency.

### 1.3.2 unified core control and Vulkan waits

Build versionCode 34, tag and versionName `1.30.2`. Check the signed upgrade over 1.30.1. Confirm the toolbar height for both states of the update notice, the retained 630p and 720p options, and log export without the previous release comparison. Use the same signing certificate. Run ARM64, Vulkan and upload tests including the fallback paths.

On device, keep driver, resolution, anti-aliasing, frame generation, save and power mode constant. Use `game_window` for real frame intervals and `game_workers` for candidates and active worker IDs. Compare `multi_rechecks` and `multi_hits` with mapped wait time. Inspect `upload_checks`, `upload_clear`, `upload_prefix` and `source_fallback` to see which paths ran. Check `surface_jobs` and `surface_reused_kib` alongside time spent in texture uploads. Record heat and power separately.

### 1.3.1 worker scheduling and update notice

Build versionCode 33 with versionName and tag `1.30.1`. Test the signed upgrade over `1.30` with the same certificate. The launcher displays 1.3.1. Check that a saved 648p preference opens as 1120×630, that 720p still works and that a fresh release notice never starts a download. Test the badge cache, manual refresh, expiry and package change with UpdateReleaseTest.

Run the ARM64 and Vulkan render checks, upload tests and launcher tests. Compare the same warm 30 FPS route twice at a fixed resolution, driver and frame generation setting. Enable DM_WORKER_CORES only for the second pass. Compare game_workers and game_thread with source_prefix, late frames, temperature and battery power. Changing affinity is experimental and off by default. Do not count generated frames as game throughput.

### 1.3 performance comparison

Use versionCode 32, manifest versionName and tag `1.30`, APK `ocarina-native-z-1.30.apk` and the same signing certificate as 1.2.1. The previous updater maps 1.2.1 to 1.20.1, requires the archive version to equal the tag and rejects a literal 1.3. The new launcher shortens 1.30 for display. Check a signed upgrade, old panel.txt migration, English and Korean settings, both log export paths and an update check from the old parser.

- Run `CHECK_ARM64=1 CHECK_VULKAN=1 bash dm/android/tests/run_render_checks.sh`, the Android Java tests and the existing shader regressions. The hot replay, texture and NVN units keep -O2, ARMv8.2-A+LSE, x18 reservation and existing floating-point flags. The fast command path copies bounded spans without assuming alignment. Only known, unchanged mapped waits can suppress redundant progress notifications. Fence and unknown cases retain their wake path.
- Compare `queue_opt`, `draw_batch`, `tex_small`, `prewarm_priority` and `pipeline_priority`. Queue time and build time are worker totals, not a guaranteed saving on the critical path. A .wait4 sidecar stores at most 64 hashes of costly successful builds. Only validated local pipeline keys are reordered. Recheck process restart and driver changes.
- The launcher writes `DM_13_BASELINE=1` for the previous paths. A/B excludes the first sample after start or resume, panels and windows after changing live settings. Each five-second record counts source presents and gaps between real input submissions independently of interpolation. The export summarizes only the bounded head and tail of each of the two logs. Compare identical fixed settings with warm caches, reverse run order and check the same route on hardware. A delta is observational. Dynamic resolution and custom drivers have no automatic delta.
- Reviewed [Elden Native's Vulkan changes](https://github.com/0xm3trix/elden-native/commit/4b27fa280a5610ec08bc937db817cd44bc2e2103) and [Ocarina Native 0.3.0](https://github.com/steinpdh/ocarina-native/commit/95706cbc582e37916d66278c8a5798ee7b042195). Adapted the redundant state filtering and per-window measurement ideas to this recorder. Bind reuse is bounded by pipeline, command buffer, layout and set identity. Terrain writeback, pending texture registration and game-specific render passes are outside this change.

### 1.2.1 texture stalls and presentation timing

The package uses versionCode 31 with the existing signing identity. Test the upgrade from 1.2, including language retention and log export. Compare the same route and cold/warm cache state with the system Qualcomm driver, 720p, low shadows, the same GSR strength and a 30 FPS cap. Compare source FPS separately from display timing. Do not combine the current and previous sessions.

- `DM_VK_TEX_PAGES=0` restores the previous read-ahead ranges. After a major fault the new path can cover single-level 2D textures from 32 to under 128 KiB and the 512–768 KiB range of mip chains. Compare `page_single` and `page_tail` with `tex_slow` major faults and off-CPU time. Queuing a hint does not guarantee a cache hit.
- `DM_VK_STG_BORROW=0` disables borrowing surplus idle staging blocks for grouped arrays of at least 32 MiB. Compare the cumulative `array_borrow` counter with private allocation time in the same scene. The staging cap is unchanged.
- The game_thread window reports `wake_tid` (guest thread ordinal, zero if unknown), `wake_n`, `wake_ms`, `wake_total_ms` and `wake_lost`. Times measure the portion above 2 ms before a signal, averaged over sampled frames. A signaller can depend on other work. Its total is a diagnostic, not an estimate of CPU cost.
- In adaptive 30 FPS / 120 Hz mode, compare `sparse_try`, `sparse_stale`, `sparse_tight` and `sparse_hint` with `sparse_even` / `sparse_seen`. A zero denominator means no outcome is known. Check gap counts across all measured pairs, including unadjusted pairs. An earlier midpoint must not delay the original frame.

### 1.2 first stable release

The install ID remains `dev.ocarinanative.zbes`, versionCode 30. Upgrade from 1.194 using the same signing certificate. Check that 1.194 accepts the exact 1.2 asset and that a new install rejects a downgrade. Run the ARM64 and Vulkan checks below before testing the same save, camera route and power mode at 720p and 30 FPS on a 120 Hz display.

- `DM_ADDRESS_BINS=0` restores the previous wait list. Compare `address_before_ms` and `address_resume_ms`. The former includes timeouts. `address_long_ms` counts only the portion beyond 2 ms per wait.
- `DM_VK_STG_BURST=0` disables extra staging reserves. Check `burst_made`, `burst_used` and `stage_alloc_ms`. Extra slots require at least 5120 MiB available. Stop new speculative allocations after 24 ms cumulative allocation cost. The normal 128 MiB pool cap still applies.
- `DM_VK_TEX_FEEDBACK=0` disables the feedback loop. A successful upload within 32 presents counts as `medium_used`. Unmatched retired requests count as `medium_expired`. Fewer than 8 uses in 32 retired samples reduces attempts for up to 60 presents. Fault bursts and arrays are exempt.
- `DM_VK_FG_HEADROOM=0` restores the previous timing policy. Compare `lead_seen` and `lead_even` against controls. `credit_pair` counts observed pairs after clock recovery. Check actual display gaps separately from source FPS and submitted frames.

### 1.194 vertex bindings, texture streaming and frame recovery

The package uses versionCode 29. Test the signed update over 1.193. Run `CHECK_ARM64=1 CHECK_VULKAN=1 bash dm/android/tests/run_render_checks.sh` and `bash dm/android/tests/run_upload_stripes.sh`. Repeat the same save route with a warm cache, the same driver, 30 FPS and 120 Hz. Record source FPS and display gaps over 50 ms separately. Measure cold loads separately. Y700 results are pending.

- `DM_VK_VB_BATCH=0` restores individual bindings. Check `vb_groups` and `vb_saved` in vertex_plan. The draw_phases emit total is split into state, index preparation, vertex preparation and command recording.
- `DM_VK_TEX_MEDIUM=0` disables the extra read-ahead opportunity. Compare `medium_sent` and its `medium_arrays` subset against major faults. A queued hint does not guarantee a cache hit.
- `DM_VK_TEX_BULK=0` restores whole-layer scheduling. Check `bulk_arrays`, `bulk_tickets` and `bulk_join_ms` against tex_slow for large arrays. The byte tests also exercise grouped staging and unavailable helpers.
- `DM_VK_FG_CREDIT=0` restores the full clock reset after an isolated late frame. Compare `clock_credit`, solo originals and display intervals. The old image is always dropped on a missed interval.

### 1.193 address signals, small texture reads, Vulkan events and interpolation

The package uses versionCode 28. Upgrade from 1.192 without clearing app data. Run the 1.192 checks below and compare the same save and camera route with the same driver and a warm cache. Record 30 FPS / 120 Hz, SGSR, fixed 720p, 2x adaptive generation. Compare frame p95/p99, gaps over 50 ms, source FPS and display FPS separately. Host tests do not measure game performance.

- With the scheduler mutex held, count and choose the first address waiter in one traversal. Keep priority and FIFO order and redo selection after unlinking. `DM_ADDRESS_PICK=0` uses the original list walks. In `game_thread`, `address_signals` and `address_timeouts` count signals and expired waits. `address_resume_ms` is the portion of address time per frame after signal delivery, including lock reacquisition and handoff. `slow_address_ms` averages all address wait time over intervals above 37.5 ms. These are overlapping intervals, not available frame budget.
- `DM_VK_TEX_PRIME=0` removes the extra initialization opportunity for 128–256 KiB mip chains. Compare `prime_attempts` and `prime_sent` in `tex_small` with major faults in `tex_slow`.
- `DM_NVN_EVENT_RETIRE=0` restores linear event tracking. Check `event_order`, allocations, reuse and retirements in `cmd_producer`. The zero-time probe still checks both encoding and physical completion.
- `DM_VK_FG_MATCH=0` restores the sequential 1.192 trial. The new comparison alternates four eligible opportunities at a time, retaining the 8 s cooldown. `ready_short` and `ready_skip` count reduced or withheld hints based on observed midpoint completion. No extra fence wait is added.

### 1.192 CPU timing, snapshot pages, mip uploads and cadence feedback

The package uses versionCode 27. Install the signed update over 1.191. Run `CHECK_ARM64=1 CHECK_VULKAN=1 bash dm/android/tests/run_render_checks.sh` and `bash dm/android/tests/run_upload_stripes.sh` with the launcher tests.

- `game_thread` reports CPU and elapsed time for the guest main pthread over consecutive presents. Off-CPU includes scheduling, pacing, sleeping and blocking. The four service wait times include lock reacquisition and overlap the other totals. Do not sum them. A missing clock, epoch change or discontinuity produces a missed sample. Slow averages cover intervals over 37.5 ms. `DM_GAME_CLOCK=0` disables main clock registration.
- `DM_NVN_SNAPSHOT_PAGES=0` restores individual snapshot allocations and the full command scan. Release pins before returning any of the 16 KiB pages. Up to 16 retired pages are kept. Compare page reuse, fallback and sync visits in `capture_fast`.
- `DM_VK_TEX_BURST=0` restores ordinary single-chain dispatch. Reuse layout data only after validating the descriptor and both spans. Track plan hits, tail-first dispatches and helper join time in `tex_chain`.
- `DM_VK_FG_TRIAL=0` restores 1.191 midpoint hint behavior. `DM_VK_FG_PHASE=0` disables feedback. At 30 FPS on 120 Hz adaptive mode, compare 12 qualifying controls and 12 matched adjusted triples. Require at least six even triples and two more than control. Poor or missing feedback triggers a cooldown. Sum `ctrl_n`, `ctrl_even`, `trial_n`, `trial_even`, `rollbacks` and `held` over comparable gameplay.

### 1.191 Command capture, textures, descriptors and frame timing

The package uses versionCode 26. Verify the signed upgrade over 1.19. The updater compares the 1.191 tag as 1.19.1 and the planned 1.2 milestone as 1.20. Keep tag and asset strings literal. Use `CHECK_ARM64=1 CHECK_VULKAN=1 bash dm/android/tests/run_render_checks.sh` to exercise the production cache and cadence helpers.

- `DM_NVN_CAPTURE_FAST=0` disables the 512 × 4 write-once index. Each submission starts with an empty index. A full bucket sends all remaining new keys to the exact map. `overflow` counts those probes and `map_hits` counts successful map lookups.
- `DM_VK_TEX_LOOKUP=0` disables the serial lookup and second pending heap request. Only positive results in the current texture generation are eligible. Dirty content, image bindings and views remain subject to validation. Track hits, misses, synchronous growth time and background allocations in `vertex_plan`.
- `DM_VK_SET_HISTORY=0` restores one recent set per bucket. `DM_VK_SET_REPEAT=0` disables static set reuse. Only a complete match in the same recording can return a set. `history_hits` counts matches behind the newest entry.
- `DM_VK_FG_PHASE=0` disables feedback correction. With a nominal two-refresh separation, repeated measured 3/1 gaps can advance the midpoint hint by a quarter refresh when enough lead remains. Check `subslot`, `blocked`, `low_lead`, `adjusted_seen` and `adjusted_even` in `fg_phase`.

### 1.19 Vertex formats, staging, command capture and 120 Hz cadence

Version 1.19 uses versionCode 25 and the existing Android signer. Run `CHECK_ARM64=1 CHECK_VULKAN=1 bash dm/android/tests/run_render_checks.sh`, replay, upload and launcher checks. Test the signed update over 1.18. Synthetic tests cover changed layouts and shader inputs, sample timing, pressure, command isolation and snapshot collisions, missing present IDs and timing rollback.

- `DM_VK_VERTEX_PLAN=0` restores per-draw decoding. The cache matches all 16 attributes, input types and the physical device. Buffers, offsets, strides and active input masks are still resolved on every draw. `vertex_plan` counts hits and rebuilds. `DM_VK_DRAW_PHASES=0` disables sampling. `draw_phases` measures one in 64 draws and then samples densely after 40 ms from the first sample. The phase values are sums over sampled draws only.
- `DM_VK_STG_WARM=0` disables preparation of up to three additional 16 MiB staging blocks. Stop at five blocks or below 3072 MiB available memory. This uses the existing prewarm thread and pool. For up to 5400 presents, preserve up to three idle blocks during trimming and hold up to two back from large array splitting. Pressure cancels this protection. `stage_warm` counts are cumulative. Compare alloc_ms in tex_stage at the same loading transition.
- `DM_NVN_CAPTURE_FAST=0` restores map-only snapshots and ordinary heap disposal on growth. A stack index with 16 write-once slots covers one submission including nested lists. Collisions use the original full-key map. Pins belong to the job. Replaced buffers can enter the existing command cache only after copying, before publication. Compare `capture_fast` with copy_cpu_ms_per_frame and reserve_ms_per_frame.
- `DM_VK_FG_PHASE=0` restores the 1.18 policy. The 30 FPS / 120 Hz path counts consecutive original, midpoint and original IDs in `fg_phase`. After repeated 3/1 patterns a reachable midpoint can move one refresh earlier. For repeated 1/3 gaps with late originals, optional wake delay can shrink by 1/8 refresh. Real targets remain unchanged. Compare gap_22, mid_seen, real_late and display gaps together.

Repeat a fixed route and the initial transition separately on Y700 Gen 4 at 720p, game AA, GSR direct, 30 FPS with adaptive 2x and 120 Hz. Compare drivers separately after warming each cache, with identical power settings. The emulated checks do not establish device performance.

### 1.18 Display timing, small texture hints and fence notifications

Version 1.18 uses versionCode 24 and the same Android signer. Check a signed upgrade over 1.17. Run `CHECK_ARM64=1 CHECK_VULKAN=1 bash dm/android/tests/run_render_checks.sh`, the ARM replay and upload stripe checks and the Java log and update tests. The new fence test covers two sleepers, an early publication, a timeout, spurious wakes, rearming and the fallback.

- `fg_timing` joins the original and final target with a returned display timestamp by present ID. Slack is target minus time after queue submission. The CPU times measure lock acquisition, submission and presentation calls. The submit-to-display interval also includes GPU and compositor work. Reports may cross windows. Compare late counts at both targets against timed samples. `fg_cadence` counts gaps in refresh periods. These counters require display timing support.
- `DM_VK_FG_SLACK=0` disables the extra adjustment. At 30 FPS and 120 Hz two qualifying late originals in a group of twelve raise the reserve by 0.25 ms to at most 1 ms. A quiet group releases 0.125 ms. Check tight_late, trimmed, reserve_ms and midpoint confirmations. No simulation or presentation deadline changes.
- `DM_VK_TEX_SMALL=0` disables the extra read opportunity. A fault burst or a small mip chain with a major fault taking at least 8 ms opens a 720-present window. Initialization and replay share one extra attempt per present for eligible 32–256 KiB mip chains, subject to memory pressure. In `tex_small`, sent counts are accepted requests. Compare actual faults and slow copies separately.
- `DM_VK_FENCE_NOTIFY=0` restores unconditional broadcasts. The completed timeline, write-backs and queue progress calls remain unconditional. In `fence_notify`, idle counts publications without an armed request, early those below the earliest recorded target. In `sync_hitch`, receipt and physical partition logical sync waits. Direct and acquire cover the other two wait paths. Peak is the longest single call. Totals include overlapping threads and counters can straddle a sampling boundary.

Repeat the same area twice on Y700 Gen 4 at 720p, game AA, GSR direct, system driver, 30 FPS with adaptive 2x generation and 120 Hz. Hold the power mode fixed. Compare startup separately from gameplay. The synthetic tests do not measure frame rate or storage latency on the tablet.

### 1.17 Frame preparation, array reloads, Vulkan uploads and ARM64 submission

Version 1.17 uses versionCode 23 and the existing signing identity. Run `CHECK_ARM64=1 CHECK_VULKAN=1 bash dm/android/tests/run_render_checks.sh` with a software Vulkan device and `bash dm/android/tests/run_upload_stripes.sh`. Verify a signed upgrade over 1.16 and export the new counters. The host tests use synthetic data. Repeat the same scene, including a reload, on the Y700 Gen 4 at 720p with the system driver, GSR, light FXAA and 30 FPS adaptive generation on a 120 Hz display.

- `DM_VK_FG_MARGIN=0` restores the 1.16 spacing policy. The wake and pre-submit cost estimates reduce only the optional delay added by spacing. The margin rises on missed targets and decays to 1.25 ms, capped at 2.5 ms. In `fg_margin`, shaved counts requests shortened or canceled. Compare shifted and budget_ms with real_adjusted, real_late, mid_seen, mid_sent and display gaps. Presentation reports can cross sampling windows.
- `DM_VK_TEX_RELOAD=0` restores the shared ticket policy. Eligible arrays of at least 32 MiB get up to two attempts per present on each of the initialization and replay paths. Hints cover 256 KiB, 512 KiB in a fault burst or up to 1 MiB after a costly array fault. Pressure restores ordinary limits. In `tex_reload`, budget_skip includes ticket contention, span_skip includes mapping lock contention, and kib covers only accepted widened requests. Actual I/O completion is not measured.
- `DM_VK_UPLOAD_GROUPS=0` restores the contiguous path. Packed 2D arrays over 16 MiB and up to 128 MiB can use up to three already idle 16 MiB blocks and a final slice. When no free block is available the existing allocator handles the full request. No extra worker or persistent pool is needed. `upload_groups` reports successful arrays, slice count, reused and total KiB, Vulkan regions and regions avoided. Compare with tex_slow, tex_stage and tex_uploads on a repeated load.
- `DM_NVN_PRODUCER=0` disables both the spare cache and wake elision. Small retired command buffers add up to 996 KiB of idle capacity, keeping total command storage on the free lists below 3 MiB. In `cmd_producer`, pooled is part of cmd_cache hits, jumps is part of pooled and quiet counts broadcasts omitted under the queue mutex. Nonzero sync waits report queue receipt and physical fence times separately. Times can overlap across callers.

### 1.16 Display spacing, texture reads and buffer reuse

Version 1.16 uses versionCode 22 and the existing signing identity. Upgrade over 1.15 and check the log export. Run `CHECK_ARM64=1 bash dm/android/tests/run_render_checks.sh` and the existing Vulkan and Android tests. Compare matching 720p scenes at 30 FPS with adaptive frame generation on a 120 Hz display, keeping the driver, upscaler, FXAA and power mode fixed.

- `DM_VK_FG_SPACING=0` restores the previous guard. In groups of twelve timed pairs, two unresolved midpoints or four late, tightly spaced pairs activate the additional adjustment. Two quiet groups release it. Fresh timing feedback can defer the paired acquisition until at most one refresh after completion and at least half a refresh before the original target. Explicit presentation lead disables the extra adjustment. In `fg_spacing`, delay_ms is the average requested extra delay over spaced pairs. Compare with `fg_delivery` and reported presentations. Missing reports alone cannot establish a dropped frame.
- `DM_VK_TEX_COLD=0` disables the first speculative hint for eligible packaged 2D arrays larger than 8 MiB and at most 256 MiB. The automatic path shares the existing tickets and idle upload worker. `tex_cold` counts accepted requests and requested KiB. Neither confirms disk completion. Compare faults and upload latency on equivalent first loads.
- `DM_NVN_CMD_CACHE=0` disables the retired storage cache. Each power of two from 4 KiB to 1 MiB can hold one block. Check `cmd_cache` with `submit_frames`. Reserve wall time is included in copy time. The publication lock wait is separate. The queue overlap tests exercise the cache and its fallback on host and ARM64.
- `DM_VK_STG_RESERVE=0` restores the previous trim policy. A new block can keep one idle block for up to three trim windows including the current window. A second allocation in a window or one taking at least 4 ms can retain two for up to four windows. Pressure cancels protection on the next trim. In `stage_reserve`, kept_total counts additional holds across sweeps. hits_total counts borrows from the protected portion. Compare with new allocation time in `tex_stage` and watch memory pressure.

### 1.15 Display timing, foreground recovery, draw replay and texture reads

Version 1.15 uses versionCode 21 and the 1.14 signing identity. Install over 1.14 and verify the exported diagnostics. Run `CHECK_ARM64=1 bash dm/android/tests/run_render_checks.sh` and the existing Vulkan and launcher suites. No game data is required for these tests. The release tests do not establish gameplay performance. On a device, repeat the same route and foreground transition with the same save, cache state, driver and power profile. Compare 720p to 1080p SGSR with FXAA, 30 FPS priority and motion interpolation on a 120 Hz display. Exclude time in the background.

- `DM_VK_FG_GUARD=0` disables the conditional acquisition delay. Two unresolved midpoints in twelve timed pairs with confirmed originals activate it. Two clean groups release it. The delay is bounded by one refresh and leaves the real target intact. Compare `fg_delivery` with `present_ids` and `display_over50`. A pending report can return later. Expired IDs alone cannot prove a dropped frame.
- `DM_VK_FG_RELOCK=0` disables foreground and stale feedback recovery. With the feature enabled, drain pending reports after a 250 ms gap before invalidating old timing history. Allow up to 100 ms for fresh timing while presenting originals. Check `relocks`, `stale_reports` and the first six display windows after resume.
- `DM_VK_REPLAY_FAST=0` disables direct state dispatch. Keep the pending mesh path and width changes on their normal paths. In `exec_ops` and `exec_slow`, draw and target runs partition graphics time. Image creation, uploads and waits are nested and can overlap. Do not sum these into replay time a second time.
- `DM_VK_TEX_LEAD=0` restores the existing read-ahead policy. In automatic mode sampled copies taking 4–8 ms can also trigger advice when they incur major faults. Repeated faults temporarily allow up to 256 KiB for eligible small textures and arrays using two existing tickets. Compare `tex_lead` with `tex_slow` and `tex_prefetch`.

### 1.14 Command replay, image allocation, staging and adaptive interpolation

Version 1.14 uses versionCode 20 and the 1.13 signing identity. Check the signed upgrade over 1.13 and run `CHECK_ARM64=1 bash dm/android/tests/run_render_checks.sh` on a Linux host with Vulkan and the ARM64 cross toolchain. Compare the same route with the same driver, resolution, cap, power profile and cache state. Record source FPS independently of generated presents. Each change has a developer switch. Setting `DM_VK_SAFE` disables all four changes.

- `DM_VK_STATE_REUSE=0` disables comparison against live immutable blend, color, mask, multisample, polygon, depth and vertex state. Check the counters in `exec_ops` and individual long frames in `exec_slow`. The four timings cover elapsed host time, including waits. Initial setup ends at the first classified operation. Later binds and barriers belong to the current run.
- `DM_VK_IMAGE_REUSE_FAST=0` restores separate memory queries and full searches. Check cumulative `image_reuse` totals for combined queries, existing blocks, exact matches, skipped blocks and spare hits. Keep image lifetimes, dedicated allocation checks and placement order unchanged.
- `DM_VK_STG_REUSE=0` disables reuse of older tails in the same chunk and extra retention after a successful allocation of at least 4 ms. Keep the eight-block pool limit. Compare `tex_stage` with the path, chunk wait, pool access and allocation times on `tex_slow`.
- `DM_VK_FG_RECOVER=0` restores the previous adaptive policy. With 30 FPS priority enabled, `gpu_room` retains interpolation when two slow windows show a source to GPU gap of at least 5 ms, the GPU mean is below 30.5 ms and the latest GPU sample is below 30 ms. It still checks the next two windows. After a trial below 32 ms GPU time, two stable windows can resume interpolation with `gpu_recovered` when the source gain is at most 4 ms, source intervals are at most 34.5 ms and GPU samples are at most 29.5 ms. The normal headroom and pressure checks remain active.

### 1.13 NVN replay, GPU scheduling and long sessions

Version 1.13 uses versionCode 19 and the 1.12 signing identity. Run the 1.12 checks, update over 1.12, and verify the new fields through log export. Use the same save, route, driver, resolution and frame generation mode for comparisons. Compare per-frame timing and actual display gaps separately. Keep cold and warm runs separate.

- `DM_NVN_INLINE_COMMANDS=0` restores heap storage for small command packets. Packets up to 128 bytes including the terminator may reuse the unused present payload. Larger packets spill to the heap. `replay_phases` reports packet counts and per-frame elapsed milliseconds. Entry includes acquiring the worker lock and preparing the host. Begin, poll, execute and commit split command time, including time off CPU. `replay_peak` records the longest present interval in each 300-frame window and a rate-limited detail for intervals or queue ages of 100 ms or longer. The enqueue frame tag may differ from the caller frame. Do not add overlapping metrics.
- `DM_VK_RT_GAP=0` restores the previous target-change policy. Two GPU gaps of 0.25 to under 4 ms between adjacent timed chunks in one frame allow at most two additional submissions per frame through the next three frames. The recorder must have no pending submissions. The cut needs 24 draws with an empty GPU queue or 32 with one chunk outstanding. No live pass is split. The existing safe-mode and queue limits still apply. Compare cumulative `rt_gap` deltas with the in-frame GPU gaps, command count and frame time.
- `DM_NVN_EVENT_WAKE=0` restores the previous wake policy. Check `mapped_wake` alongside `mapped_multi`. Watch callback latency, polling timeouts and mapped waits. The fallback polling checks for raw stores remain active.
- `DM_VK_TEX_RESAMPLE=0` restores the old fault detection limit. In auto mode, after 80 slow uploads, sample up to eight uploads per present at 192 KiB or larger. The last two slots require 1 MiB. Only a slow sample with a major fault renews the advice window. `tex_fault_watch` counts probes, slow samples, faulting samples and windows reopened from idle. These counters can stay zero on short runs.

### 1.12 texture scheduling, multi-queue waits and hitch diagnostics

Version 1.12 uses versionCode 18 and the 1.11 signing identity. Repeat the 1.11 checks and install over 1.11 without clearing data. Compare the same route and driver at the same internal resolution, first with interpolation off. Keep cold and warm runs separate. Each switch below reverts only the indicated change.

- `DM_VK_UPLOAD_CHAIN=0` disables the extended layer and single-texture scheduling. Compare `tex_chain` work distribution, upload duration and replay CPU time. Helper bytes do not imply a speedup.
- `DM_VK_TEX_AHEAD=0` keeps replay-time advice alone. In auto mode, a slow upload with major faults opens a 240-present window for early hints. The initialization path attempts up to four 128 KiB requests per present for eligible packaged textures, using the existing idle helper and only file offsets. Eight recent offers suppress duplicates for up to eight presents. `tex_ahead` counts early attempts, accepted offers, duplicates and replay matches. The `tex_prefetch` accepted/error counters cover both paths. Advice does not guarantee residency. Compare major faults and off-CPU time on slow uploads.
- `DM_NVN_MULTI_WAIT=0` restores the original polling cadence for multi-queue waits. `mapped_multi` reports parks, timeouts, relaxed checks and wake latency. Multi-wait time is included in mapped time. Do not sum them.
- `front_hitch` and `nvn_hitch` have separate rolling one-second slots for delays over 100 ms, at least 250 ms and at least 500 ms. The next detail or a quiet-period `hitch_tail` reports suppressed count, peak delay and frame. A delayed GPU result is attributed to its original frame. Align frame IDs before comparing stages. The metrics overlap.

### 1.11 event handoff, array uploads and ARM64 command packing

Version 1.11 uses versionCode 17 and the 1.10 signing identity. Run the 1.10 checks including `CHECK_ARM64=1 bash dm/android/tests/run_render_checks.sh`, `bash dm/android/tests/run_arm_replay.sh` and `bash dm/android/tests/run_upload_stripes.sh`.

- `DM_NVN_EVENT_HANDOFF=0` restores the private post-signal receipt and the old progress notifications. Android normally retains the queue turn without allocating the internal fence or broadcasting its publication. Real fences, commits, dependencies and wakeups for mapped and GPU event waits remain. The overlap test runs both ways. In `event_handoff`, `signal_turns_saved` counts implicit bookkeeping turns. The four park fields cover unambiguous single mapped waits per frame, attributed when retired. Wake latency in microseconds is a subset of that sleep. Mixed waits and unresolved waits need separate interpretation.
- `DM_VK_UPLOAD_ARRAY=0` restores per-mip scheduling. With parallel uploads on and at least six CPUs online, eligible 2D arrays with 64 or more layers and at least 1 MiB of output use one plan for all mips. The caller and up to two helpers take disjoint layer groups. The second helper starts on demand. Unsupported layouts, conversions and sparse sources use the existing path. Compare `tex_array` jobs and `second_mib` with slow upload times, major faults and join time. This does not prevent storage stalls.
- `DM_VK_REC_PACK=0` restores two-pass descriptor packing. The producer validates and writes into contiguous unused space before publishing. ARM64 copies common 24-byte headers and payloads with NEON. Wraps, insufficient space and unsupported writes follow the previous path. `rec_pack_frames` reports packed calls and writes, with other calls counted separately. The test compares published bytes, wrap boundaries and caller reuse against the existing format.

For a device comparison, repeat the same crowded route on the same power profile with the system driver, fixed 720p input, 1080p GSR 1 and FXAA, 30 FPS cap and the same interpolation setting. Compare original FPS, display gaps over 50 ms, draw counts, and the corresponding diagnostic windows. Change one switch per run and repeat after warm-up. The host tests and emulator upgrade do not establish a device frame-rate gain.

### 1.10 replay timing, file read-ahead, recorder scheduling and adaptive FG

Version 1.10 uses versionCode 16 and the 1.09 signing identity. Run the 1.09 checks including `bash dm/android/tests/run_render_checks.sh`, `bash dm/android/tests/run_arm_replay.sh` and `bash dm/android/tests/run_upload_stripes.sh`. Compare the same route on the same device after warm-up, holding the cap, display mode, resolution, upscaler, AA and power profile constant. Check original frame intervals, late generated frames, stalls and battery use separately. Host tests do not measure handheld performance.

- `DM_NVN_MAPPED_POLL=0` restores the previous polling cadence. The replay worker keeps a bounded history. Mapped words with a prior scan completion get an earlier first check. Repeated notifications permit a longer first sleep. The predicate is always rechecked. In `mapped_events`, api, gpu, ordered and scan classify the observed release path of waits that encountered an unmet mapped word. Scan timeout is a subset of scan. Fast and relaxed count adjusted sleep requests.
- Leave `DM_VK_TEX_WILLNEED` unset for bounded advice after a sampled slow upload with a major fault. Use 0 to disable it or 1 for the older full-range hint. Only idle helpers can issue automatic advice on eligible file-backed spans, up to four 128 KiB requests per frame for 120 presents. The `tex_prefetch` counters track slow faults and advice activity. A successful hint does not guarantee resident pages or shorter uploads.
- `DM_VK_REC_FEED=0` disables the additional recorder wake opportunity. With at most one submitted GPU chunk outstanding, a sleeping recorder can be notified once earlier per submission. The normal threshold and forced wakes remain. In `rec_feed_frames`, submit lag covers enqueue to recorder handling, before ending the Vulkan command buffer. This is not GPU execution time.
- At an eligible 30 FPS cap, adaptive FG remembers a trial with less than 2 ms source interval improvement for up to 90 seconds. A similar load can produce `repeat_load` without a history reset. A higher GPU cost, a narrower source/GPU gap or expiry permits a new trial. User settings and graphics shaders are unchanged.

### 1.09 replay, uploads and frame generation

Version 1.09 uses versionCode 15 and the 1.08 signing identity. Run the 1.08 checks, `bash dm/android/tests/run_arm_replay.sh` and `bash dm/android/tests/run_upload_stripes.sh`. The host and AArch64 tests cover mapped writes without a callback, queued writes with a dependent fence, bit-exact dynamic state, mip reuse with changed input, and late completion while the window is closing.

Compare the same busy route on the same driver, power mode and graphics settings after warm-up. Check both motion interpolation on and off. Test changing the setting, returning to the launcher and suspending during a pair.

- `replay_window` splits worker `blocked_ms` into mapped words, GPU events, receipts and mixed waits. Each sleep counts once. Poll timeouts are totals per window.
- `draw_window dynamic_reused` counts complete ten-field matches. `DM_VK_DRAW_LAYOUT=0` disables this shortcut and the existing vertex layout reuse.
- `tex_uploads small_chains` counts eligible copies. `tex_slow` includes staging, copy and cleanup timing. Thread usage, context switches and faults cover the replay thread during copy and recording. A fault can come from either mapping. A missing sample is reported as -1.
- `fg_fence` separates immediate completions from worker completions, timeouts and startup fallback. Wait time measures the driver call. Wake delay runs from the worker's return to consumption on the window thread. A 32 ms timeout leaves the original fence armed. `DM_VK_FG_WAIT=0` restores direct polling. Compare source FPS, distinct display timestamps, late reports and long gaps alongside these counters.

### 1.08 presentation and CPU checks

Version 1.08 uses versionCode 14 and the 1.07 certificate. Run `CHECK_ARM64=1 bash dm/android/tests/run_render_checks.sh` and `bash dm/android/tests/run_fg.sh`. Include RunLogTest and UpdateReleaseTest with assertions enabled. The timing test covers late GPU completion, 6,000 pairs with jitter, nonmatching panels, missing reports and ID wrap.

For an on-device comparison keep the 1.07 settings below. Compare the same route after background preparation, first at 120 Hz with the 30 FPS cap and motion interpolation, then with interpolation disabled. Check input delay, suspend/resume, changing FG mid-run and a scene cut. The 1.07 test showed about 28 source FPS and 45 distinct display timestamps per second in one busy interval. No 1.08 hardware result is assumed.

- `present_ids` counts successfully submitted intermediate (mid), paired original (real) and standalone (solo) outputs with timing enabled. Seen reports have nonzero timestamps. Late reports exceed the requested time by more than one refresh. Equal or older timestamps do not advance the display clock. Reports can cross five-second boundaries or expire when their slot is reused after 64 IDs. Missing reports cannot establish how many frames were dropped.
- `replay_window` spans 300 presents, measured between ends of pacing calls. Command and present CPU and off-CPU time describe the worker. Empty and blocked measure its condition waits. Queue age runs from enqueue until the worker takes the present and can overlap these times. Peak age is per present. Suspend boundaries are excluded.
- `caller_window` splits off-CPU time inside and outside selected NVN calls on the submitting thread. That includes descheduling. Do not add these overlapping timelines to estimate frame time.

### 1.07 performance and log checks

Version 1.07 uses versionCode 13. Keep the existing package ID and certificate for upgrades from 1.06. Run `CHECK_ARM64=1 bash dm/android/tests/run_render_checks.sh` and `bash dm/android/tests/run_upload_stripes.sh`. The overlap test stalls the actual queue worker inside a synthetic backend and checks later captures, fences and object lifetimes. Upload tests compare against sequential conversion, including clipped blocks and helper startup failure.

For the Y700 comparison use the same power mode, route and save, system driver, 720p to 1080p GSR 1, light FXAA, 30 FPS and the same frame generation setting. Restart once after updating, then collect at least 60 seconds after the loading transition. The 1.06 reference includes a 50-second busy interval around 27.1 source FPS. There are no 1.07 gameplay measurements yet.

- `submit_frames` now reports capture-lock contention. It no longer includes the old wait behind Vulkan replay. Compare end-to-end frame times and display gaps as well. A shorter lock wait alone does not establish an FPS gain.
- `tex_uploads` counts reused layouts and parallel software BC conversions. Zero BC jobs is normal with hardware support or small uploads. `tex_slow` also reports conversion mode.
- `caller_window` reports per-sample mean milliseconds between returning from one present and entering the next on the same thread. Counts are totals. A presenter change, suspend or invalid clock invalidates the interval. `caller_hitch` uses the same frame ID as the delayed GPU hitch report.
- `thread_cpu_ms` includes `api_cpu_ms`. The latter covers command submission, window acquisition, blocking sync waits and queue finish. `outside_cpu_ms` includes game code, command recording and unmeasured host work. It does not isolate guest instructions. Wall time includes time off CPU. Lock and copy are inside submit. Worker replay, GPU and upload timings can overlap these intervals.

### 1.06 performance and log checks

Version 1.06 uses versionCode 12 with the same application ID and signing identity as 1.05. Run `CHECK_ARM64=1 bash dm/android/tests/run_render_checks.sh`, `bash dm/android/tests/run_arm_replay.sh` and `bash dm/android/tests/run_upload_stripes.sh`. Tests use synthetic records and textures. The command test compares the snapshot field walk with the eligible records and checks control boundaries. The upload test compares serial output with striped output, including helper startup failure.

Compare two launches on the same device, driver, refresh rate, game settings and power mode. Repeat the same crowded route after startup. Record the initial load and resumed gameplay separately. Export the filtered log. No hardware speedup or frame rate is assumed.

- `submit_frames` reports command submission across callers. Lock wait covers entry into the shared submission lock. Copy wall and CPU times cover flattening and snapshots while holding the lock. Peak values are per call. These counters can overlap game and replay activity.
- In `tex_slow`, helper join and command recording are included in copy time. Check layer count and helper bytes before comparing upload paths. A small texture may still stall on a memory read or a busy recorder.
- During cache refresh, observe `prewarm_pressure` with `compute_yields` and `graphics_yields`. A worker may yield repeatedly on one entry. A successful `checkpoint=1` includes checks with no cache growth. A value of -1 means that a checkpoint was unnecessary.
- Compare `stage_window` and source FPS separately from generated presents. The game estimate uses elapsed time less host and pacing waits. It can still include stalls on other game threads. The reported stages overlap.

The [1.05 build and tests](https://github.com/Zbes/ocarina-native/blob/93eb33db008fd774668074173d4246bb43fdc0dc/.github/workflows/port.yml) compile versionCode 11. The [signed upgrade test](https://github.com/Zbes/ocarina-native/blob/851090e39676417285e0c316929eb0f8e11ec899/.github/workflows/port.yml) installs over the published 1.0 APK. Preserve the exact tag `1.05` and asset name `ocarina-native-z-1.05.apk`. The updater in 1.05 treats this release as 1.0.5 for ordering, so 1.1 remains a valid future update. Use a higher version code and the same certificate.

### 1.05 performance and log checks

- Run `CHECK_ARM64=1 bash dm/android/tests/run_render_checks.sh` and `CC=clang sh dm/android/tests/run_aprestore.sh`. Tests include torn suffixes, failed writes, bounded retries, stable history ordering, empty and buffer-backed layouts, vertex state invalidation and missed probe frames. No shader translator or driver cache generation change is required.
- Local graphics and compute lists are append-only during play. An incomplete final record is trimmed on reopen. On a storage failure each list can defer 64 entries in memory and retry after 120 presents, with one earlier attempt under load. A process kill or a sustained outage can still lose pending records. Growth checks for sparse changes are scheduled after 120 seconds on a later present, subject to the existing worker and minimum gap. Vulkan exports complete snapshots. Only grown shards are replaced, not individual binary records.
- Compare the same crowded route with frame generation off, first at default settings and then with `DM_VK_DRAW_LAYOUT=0` to disable lock and vertex reuse. Compare `stage_window` with `draw_window` counters over multiple windows. Pipeline time sums driver calls across threads. It is not a measure of render-thread stall time. Use `prewarm_history` to check reuse across sufficiently long sessions.
- The temporal probe samples attachment and storage binding metadata before scaling. Counts are occurrences, not unique images. Neither a paired depth and RG pass nor a 2-channel format establishes velocity semantics. Verify motion direction, scale, jitter, history reset, depth convention and mapping before adding any temporal upscaler. The probe performs no readbacks.
- Both menus share `GameLogs`. The Drive intent grants read-only access to a filtered snapshot. A subsequent share removes cached snapshots older than one day. A linked file is a separate, user-chosen document with a retained write grant if permitted. No background upload is scheduled. Check a local DocumentsUI save, a later manual overwrite, unlinking, and the Drive app with a real account separately. A successful provider write cannot confirm cloud synchronization.

The [1.0 build workflow](https://github.com/Zbes/ocarina-native/blob/df4059b2a022958361c015eb733c3a7c113cf240/.github/workflows/port.yml) builds the ARM64 APK. The [signed install workflow](https://github.com/Zbes/ocarina-native/blob/60e7c17221f6f3237b90f07dcac64b3a5db32a65/.github/workflows/port.yml) verifies its contents and checks an upgrade from 0.9. Version 1.0 uses versionCode 10. The launcher reads the GitHub asset digest and size. It does not send game files or local logs.

The [0.1 build workflow](https://github.com/Zbes/ocarina-native/blob/9aebe7961ced07ca1936f5a23f4b2bfffb32c1a0/.github/workflows/port.yml) pins the NDK, CMake and Android SDK, checks both compute passes on software Vulkan, and builds the Android launcher, game host, loader and driver integration from source. It uses the self-test and on-device preparation tools from [upstream 0.1.1](https://github.com/steinpdh/ocarina-native/releases/tag/v0.1.1), including their notices. SHA-256 for that APK is `f9a341f003a3b4fbf27f43eb01658fc80b8d134bcb87f81d8c58ac9f108e25c6`. The profile, tools and host correspond to the same upstream base.

For your build, supply your own PNG, JPEG or WebP to `--icon` or omit the option to use the default project icon. Add `--icon-aspect 1.63934` for a 500×305 picture centered in a square drawable that preserves transparency. The in-app artwork and 1×1 widget use the raw image, independently of any launcher mask. The release artwork is not part of the source license. Build with `--unsigned` to get a zipaligned APK and use Android SDK apksigner with your own key. Do not use the test keystore in a published build. Your signature cannot update an app signed by a different signer.

## Rendering references

- [nxnative startup lists](https://github.com/seedds/nxnative/blob/main/docs/settings.md#startup-shader-limit) prioritize local observations. The Android implementation uses a ticket permutation during background preparation. This keeps existing cache keys and the number of jobs intact.
- [BananaNative pipeline preparation](https://git.eden-emu.dev/Wick3dPhant0m/BananaNative/pulls/1201) discusses prioritizing observed stalls. This build does not upload or import any user's pipeline list.
- [BananaNative SGSR](https://github.com/drunkitguy/BananaNative/blob/af1ed5967cfdca16b6908bb738503c6d8b0d101f/dm/gfx/vk_android/sgsr/ndsr_sgsr.comp#L43-L48) and [Asterwake's image stores](https://github.com/Link-248/asterwake/blob/d9d6cf756fc3d62716ab88863042a1b804214421/dm/gfx/vk_android/vka_draw.c#L3899-L3954) show several output formats. This fork uses its existing SGSR shader with a typed B10G11R11 store where supported and the previous intermediate when needed.

## Validation

Run `bash dm/android/tests/run_fg.sh` on Linux with glslc, SPIRV-Tools, libvulkan-dev, Mesa Vulkan and the Vulkan validation layers. It exercises interpolation and original-frame preservation with synthetic input and two colour formats. The host JVM tests cover controller HUD measurements, log filtering, app language and quick launch. The emulator test uses an empty marker to show settings without any game data.

Additional Linux tests from the repo root

```sh
bash dm/android/tests/run_sgsr.sh
for test in pw_order format_cache; do
  cc -std=c11 -O2 -pthread -Wall -Wextra -Werror dm/android/tests/t_$test.c -o /tmp/t_$test && /tmp/t_$test
done
```

The SGSR test reads both the RGBA16F intermediate and direct R11G11B10 result, allowing one packed step per channel. It does not assume a packed blit is supported. The format cache is valid for one physical device and resets before driver fallback starts rendering. The [menu fixture](https://github.com/Zbes/ocarina-native/tree/ci-menu-vc4/ci) substitutes a test host without any game files. The signed upgrade check uses the published 0.3 APK.

Real game tests on the Y700 Gen 4 are still pending. Record the graphics driver, refresh rate, scene, render resolution, thermal conditions, source FPS, presentation rate and battery power for both runs. Compare with interpolation off and on without changing another setting. Verify output cadence by capturing a trace. The presentation counter alone cannot prove physical display timing.

### 1.0 recorder and frame timing checks

Run `CHECK_ARM64=1 bash dm/android/tests/run_render_checks.sh` on Linux with Vulkan headers, GCC, AArch64 GCC, the cross libc development package and QEMU user mode. Omit the variable for native sanitizer tests only. These checks exercise the same C2 row writer, command grouping code and window statistics used by the host. The 0.9 reference for C2 is in the unit test. The Vulkan image tests cover the compositor and frame generation. They cannot assess actual game frame pacing or driver-specific behavior of the recorder.

- Keep the same route, driver, power mode, frame cap, resolution and thermal starting conditions when comparing builds. Record initial results with frame generation off. Compare several 10-second windows per run and alternate the order. Use `DM_VK_REC_FOLD=0` and `DM_VK_REC_SMALL=0` separately to isolate the two recorder changes. The diagnostic per-call timing mode and safe mode turn both off.
- The C2 writer keeps direct lookups intact. A full table writes both words per row, keeping the bound image at shared slots. The recorder checks for consecutive global write-to-read/write barriers with identical command buffer, all-commands masks and no extra dependencies. Only already published records within the same span can be grouped. Each group ends after at most eight commands. The recorder still dispatches every short draw and state command in order. See [Elden Native's experiments](https://github.com/0xm3trix/elden-native/blob/e615918ee4ebc62fe2eb3da34baa729ef2c81896/TESTING.md) for background.
- Inspect `[perf] stage_window` under the default unlocked pacer, including when capped at 30. Partial windows need two seconds and 20 frames. Place changes and gaps of at least one second separate samples. Frame interval percentiles use 0.25 ms bins. Stage percentiles saturate at 250 ms. Game time is estimated after waits. Host time is the larger of the replay and recorder CPU times. GPU busy time is sampled eight frames behind without waiting. These stages can overlap. Treat `pressure30` as a hint, especially if GPU samples are missing. The log exporter excludes scene names.

### 0.9 performance and image checks

Run `bash dm/android/tests/run_fg.sh`, `bash dm/android/tests/run_upload_stripes.sh` and `bash dm/android/tests/run_sgsr.sh` from the root. The last command compares tiled and per-pixel outputs byte for byte. Pass the path to the 0.8 shader directory as its first argument for a second comparison, including 720p to 1080p. The texture test uses host ASan and UBSan, then AArch64 GCC and qemu-aarch64.

- With `DM_VK_FG_ADAPTIVE=1`, two overloaded windows start a trial. Skip two intervals, then discard the shortest and longest of 16 intervals, as in the baseline. Keep the hold only for a gain of at least 2 ms and a mean no higher than 35 ms. Two cool windows release it. After resuming, wait for three healthy windows with generated pairs before another trial. Compare `reason`, `baseline_ms`, `source_ms` and `bypass` in the adaptive log. This replaces the 0.8 four-second probe.
- Compare `DM_VK_UPLOAD_PARALLEL=0` against the default on devices with four or more cores. The worker takes independent, roughly 128 KiB strips of eligible block-linear levels of at least 512 KiB. Check `tex_slow`, `copy_record_ms`, `strip_jobs`, `strip_mib` and `helper_mib`. Fault tracing and safe mode use serial decoding.
- `DM_VK_UP_TILES=0` requests the previous per-pixel shaders. `DM_VK_UP_DEP=0` uses full barriers even between the GSR and direct FXAA dispatches. Safe mode does both. Check `tiles=` on pipeline creation. Compare on the same device, camera route and power mode, using source FPS and stalls separately from generated frames.

### 0.8 image and frame time checks

Run the ARM, graphics, and launcher checks below. For texture batches and pipeline handover, also run from the repository root on Linux with Vulkan headers and Clang installed.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror -fsanitize=address,undefined -fno-sanitize-recover=all -no-pie dm/android/tests/t_upload_regions.c -o /tmp/t_upload_regions
/tmp/t_upload_regions
CC=clang sh dm/android/tests/run_aprestore.sh
```

- `DM_ANTIALIAS=fxaa_light` retains 35% of the original filtered scene sample. With Snapdragon GSR, `mid_bits=32` indicates a packed R11G11B10 intermediate. Both direct-storage and linear-filter support are required. `DM_VK_SGSR_DIRECT=0` selects the FP16 route. Compare the two with the same exposure and camera. Packed input rounding can change the decision at a contrast threshold.
- `DM_VK_FG_ADAPTIVE=1` applies only with motion 2× and a 30 FPS limit at a compatible refresh. Two 16-interval windows with a mean of at least 36 ms, at least four late arrivals, four generated pairs and GPU time of at least 28 ms each suspend interpolation. In 0.8, two healthy windows or a four-second probe allowed a retry. Check `adaptive_hold` and actual source and display rates.
- `DM_VK_UPLOAD_BATCH=0` forces a single copy region per command. Compare `tex_uploads`, `peak_ms`, `regions` and `copy_calls` for one route. Reads of complete block-linear groups on AArch64 use fixed offsets. Define `DM_TEX_GOB_SCALAR` at compile time for the loop.
- `DM_VK_ASYNC_RESTORE=0` forces synchronous graphics pipeline recovery. Watch `pipeline_restore_queued`, `restore_sync` and `restore_wait_ms`. Cache hits, first compilations and memory pressure must be compared separately.

### 0.7 ARM64 and Vulkan checks

Run `bash dm/android/tests/run_arm_replay.sh` on Linux with Vulkan headers, GCC, `gcc-aarch64-linux-gnu`, `libc6-dev-arm64-cross` and `qemu-user`. It checks the actual queue and cache helpers on the host, the index paths on the host and ARM64, and both texture units at both optimization levels under AArch64 emulation.

Use the same scene, save, driver, device power mode and FPS limit. Compare source frame times separately from the output cadence. Disable one change at a time in the developer environment. Avoid comparing a first-time pipeline compile with a warm start.

| Change | Disable for comparison | Diagnostic |
| --- | --- | --- |
| Adjacent queued descriptor writes | `DM_VK_REC_BATCH=0` | `desc_calls` and `desc_saved` |
| Fused 16/32-bit index copy and reduction | `DM_VK_IDX_NEON=0` | `index_neon_bytes` and `index_eligible_bytes` |
| Same-chunk static VS and PS descriptor reuse | `DM_VK_SET_REPEAT=0` | `reused` and `misses` |
| Cached compute prewarm under frame pressure | `DM_VK_PW_LOAD=0` | `prewarm_pressure` and `prewarm_yields` |
| Texture conversion and layout compilation | CMake `-DDM_ARM_TEXTURE_O2=OFF` | check the last optimization flag in compile_commands.json |

The 24-frame window slows only workers beyond the first two when at least six frames miss by over 1 ms and the mean overrun exceeds 0.75 ms. Two recovered windows clear the limit. A pause or a cadence change resets history. No worker holds a ticket while yielding.

The foreground sample includes `android_game_mode`, `thermal_status` and `power_save`. These are Android service readings, with -1 for unavailable data. Thermal status is a severity level. A vendor-specific performance mode might not affect the Android game mode. The app does not set these values.

### 0.6 Vulkan and stall checks

Run these in addition to the tests below. The two C tests have no device dependencies.

```sh
cc -std=c11 -O2 -Wall -Wextra -Werror dm/android/tests/t_rt_early.c -o /tmp/t_rt_early && /tmp/t_rt_early
cc -std=c11 -O2 -Wall -Wextra -Werror dm/android/tests/t_front_hitch.c -o /tmp/t_front_hitch && /tmp/t_front_hitch
```

- `run_fg_ab.sh` compares the tiled warp, its plain fallback and the 0.5 shader output byte for byte. With a shallow clone pass a directory containing both original shader sources. Use `DM_VK_FG_TILE=0` to restore per-pixel vector reads.
- `DM_VK_RT_EARLY=0` disables the extra 32–47 draw opportunity on a target change. Compare deltas of cumulative `rt_early` counters, idle time between chunks and frame times in the same scene.
- `run_sgsr.sh` includes FXAA and FSR 1 RCAS. Check `final_direct=1` on the active final pass. Use `DM_VK_UP_FINAL_DIRECT=0` to disable just these two direct writes.
- `front_hitch` reports gaps above 100 ms between source submissions. The previous present and copy, deferred output and current submit contribute to the gap. The remainder includes producer time and pacing. `nvn_hitch` samples the game side eight frames later using the existing GPU query. A negative GPU value means unavailable. Compare timestamps and intervals because the two frame counters have separate origins. Times may overlap. Each report is limited to once a second. No extra GPU wait is added.

### 0.5 profiling and regression tests

With glslc, spirv-val, a C11 compiler and Mesa Vulkan installed, run from the repository root:

```sh
bash dm/android/tests/run_fg.sh
bash dm/android/tests/run_fg_ab.sh
bash dm/android/tests/run_compose.sh
bash dm/android/tests/run_sgsr.sh
cc -std=c11 -O2 -Wall -Wextra -Werror dm/android/tests/t_bind_pair.c -o /tmp/t_bind_pair && /tmp/t_bind_pair
```

The A/B test needs the 0.5 render sources from commit `121a7338` in the local history or its two reference shaders in a directory supplied as argument. Compare motion vectors and interpolated bytes separately from scaling (one UNORM step tolerance). Software Vulkan checks correctness only.

For developer A/B runs set one host environment switch to 0 at a time. `DM_VK_FG_SHARED` restores the original motion search, `DM_VK_BIND_PAIR` restores separate binds, `DM_VK_PROG_MEMO` disables both program caches, `DM_VK_FG_SPLIT` waits for the entire presentation submission, `DM_VK_COMPOSE` restores blit then HUD, `DM_VK_REC_EARLY` restores the recorder threshold, and `DM_VK_ADPF_THREADS` disables fast thread-set expansion. No new dynamic layouts or shader cache reset are required.

Check `[fg] shared_grid` and the per-window `[perf]` counts for split copies, composed outputs, paired binds, recorder wakes and waits. Both halves of a displayed pair can contribute to composed outputs. With split copies, finish_ms measures the CPU's remaining wait for source release. A reduction does not establish shorter GPU frame time. Compare source FPS and frame-time percentiles in the same scene.
