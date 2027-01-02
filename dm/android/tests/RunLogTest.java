package org.nxnative.android;

import java.io.File;
import java.io.RandomAccessFile;
import java.io.StringWriter;
import java.nio.charset.StandardCharsets;
import java.nio.file.Files;
import java.nio.file.Path;

public final class RunLogTest {
    private static void require(boolean value) {
        if (!value) throw new AssertionError();
    }
    private static String capture(File root) throws Exception {
        StringWriter w = new StringWriter();
        RunLog.write(root, w);
        return w.toString();
    }

    public static void main(String[] args) throws Exception {
        // Match log_reader("%8.3f"), LOG("[dm] ...") and native FG reports.
        String prefix = "[  34.567] [dm] ";
        String frame = prefix + "[fg] source_fps=30.00 present_fps=60.00 generated=30 skipped=0 unpaired=0 size=1280x720";
        require(RunLog.event(prefix + "[perf] serial=12345") == null);
        for (String diagnostic : new String[] {
                "[perf] tex_reuse event=hit frame=3227 tex_ref=19 size=1775x1175 layers=8 levels=1 allocation_kib=32768 kind=3 held=1 last=765 reason=none available_mib=2353 pressure=0",
                "[perf] tex_retain frame=3300 long_now=1 long_kib=32768 long_hits_total=1 long_dirty_total=0 long_drops_total=2 long_remade_total=1",
                "[perf] draw_phases frame=776 set_ubo_ms=2.250 set_ssbo_ms=0.020 set_image_ms=3.125 set_write_ms=0.120 set_runs=4 set_saved=7",
                "[perf] tex_pair_offer tex_ref=19 frame=537 size=1775x1175 reg=1 file_only=1 mapped=8 score=5 balance=0 reason=compare_only selected=2 retry=0",
                "[perf] tex_pair reserved=3 promoted=1 deferred=2 full=2 partial=1 failed=0 ready4=3 ready8=1 used4=1 used8=2 repeat=1 displaced=0 trimmed=0 ahead_kib=8123 advice_error=0",
                "[perf] tex_slow=1775x1175 cached_layers=2 tex_ref=19",
                "[perf] caller_producer frame=538 secondary_tail_ms=124.000 secondary_tail_cpu_ms=1.000 secondary_trial_tid=23 secondary_trial_ms=65.100",
                "[perf] tex_history loaded=77 imported=1 upgraded=1 shapes=82 saves=14 errors=0",
                "[perf] tex_priority_array queued=24 hits=12 kib=94208 short_map=2",
                "[perf] tex_demand preview_queued=43 preview_blocked=5 retry_wait=2 reclaimed=6",
                "[perf] tex_hot_pages queued=16 matched=6 late=1 before_kib=384",
                "[perf] tex_mip_cache tail_hits=31 top_hits=41 kib=7128 disk_kib=384 changed=2 late=7",
                "[perf] tex_burst saved=64 queued=10 hits=8 expired=26 demand_first=18 cooldown=3 duplicate=0 late=1 released=8",
                "[perf] tex_single offers=44 queued=12 taken=10 kib=2560",
                "[perf] tex_mip_pages probes=52 matched=36 late=6 trimmed=212",
                "[perf] mip_level_gate raw_zero=0 raw_one=311 view_one=17 implicit=100 explicit_one=200 all=28",
                "[perf] caller_window frame=300 samples=299 missed=1 calls=1794 wall_ms=33.302 thread_cpu_ms=19.3 api_wall_ms=6.1 api_cpu_ms=2.1 outside_wall_ms=27.202 outside_cpu_ms=17.2 submit_ms=4.1 acquire_ms=1.2 sync_finish_ms=0.8 lock_ms=0.4 copy_ms=0.9 copy_cpu_ms=0.8 outside_offcpu_ms=10.002 api_offcpu_ms=4.0",
                "[perf] replay_window frame=300 samples=299 missed=1 interval_ms=33.330 cmd_cpu_ms=21.800 cmd_offcpu_ms=0.800 present_cpu_ms=0.350 present_offcpu_ms=0.310 pace_ms=6.000 pace_cpu_ms=0.020 empty_ms=3.210 blocked_ms=0.010 queue_age_ms=17.000 queue_peak_ms=23.010 mapped_ms=0.003 gpu_event_ms=0.002 receipt_ms=0.004 mixed_ms=0.001 poll_timeouts=1",
                "[perf] event_handoff frame=300 signal_turns_saved=1800 api_park_ms=2.010 gpu_park_ms=0.020 ordered_park_ms=3.310 scan_park_ms=0.001 wake_count=175 wake_us=37.4",
                "[perf] tex_array jobs=2 mib=8.34 second_mib=2.72 bulk_arrays=2 bulk_tickets=900 bulk_join_ms=0.95",
                "[perf] rec_pack_frames=300 enabled=1 packed_calls=432007 packed_writes=642043 pack_other=62",
                "[perf] tex_chain wide_jobs=2 single_jobs=19 single_mib=4.25 single_helper_mib=1.21",
                "[perf] tex_ahead init_attempts=8 init_queued=6 init_kib=768 init_duplicates=1 replay_matches=5",
                "[perf] game_thread frame=300 samples=150 missed=0 wall_ms=33.31 main_cpu_ms=19.23 main_offcpu_ms=14.08 lock_wait_ms=0.11 cond_wait_ms=4.45 address_wait_ms=0.19 event_wait_ms=2.11 cpu_over30=3 slow_n=7 slow_cpu_ms=24.80 slow_offcpu_ms=16.33 address_signals=4 address_timeouts=2 address_resume_ms=0.03 slow_address_ms=1.08 address_before_ms=0.16 address_long_ms=0.02 address_long_n=1 slow_before_ms=1.02 wake_tid=9 wake_n=1 wake_ms=0.02 wake_total_ms=0.02 wake_lost=0",
                "[perf] capture_fast frame=900 pages=1 page_objs=3245 page_blocks=712 page_reused=701 page_fallback=0 sync_visits=31",
                "[perf] tex_chain wide_jobs=0 single_jobs=894 burst_plans=687 tail_first=292 burst_join_ms=0.99",
                "[perf] fg_phase enabled=1 trial=1 ctrl_n=12 ctrl_even=7 trial_n=12 trial_even=4 rollbacks=1 held=18 matched=1 ready_short=2 ready_skip=3 credit=1 clock_credit=5 headroom=1 lead_hint=5 lead_seen=4 lead_even=2 credit_pair=3 sparse_try=5 sparse_stale=1 sparse_tight=1 sparse_hint=2 sparse_seen=2 sparse_even=1",
                "[perf] vertex_plan frame=600 enabled=1 hits=4000 builds=278 tex_lookup=1 tex_hits=141 tex_misses=53 img_sync=12 img_sync_ms=1.92 img_ahead=4 img_pending=3",
                "[perf] draw_phases frame=4100 draws=2078 samples=491 dense=1 prog_ms=1.20 view_ms=3.20 texture_ms=20.37 pipeline_ms=1.05 sets_ms=4.30 emit_ms=2.13 tail_ms=0.50 state_ms=0.12 index_ms=0.21 vertex_ms=1.60 cmd_ms=0.20",
                "[perf] draw_phases frame=4400 draws=300000 samples=4800 dense=2 prog_ms=300.000 view_ms=600.000 texture_ms=900.000 pipeline_ms=60.000 sets_ms=120.000 emit_ms=90.000 tail_ms=30.000 state_ms=10.000 index_ms=10.000 vertex_ms=40.000 cmd_ms=30.000 window_frames=300",
                "[perf] npu_buf name=dump bytes=8388608 alloc_bytes=8388608 mem_type=3 mem_flags=0xf heap=0 heap_flags=0x1 heap_mib=8192 host=1 mapped=1",
                "[perf] stage_warm enabled=1 made=3 used=2 held=1 failed=0 canceled=0 keep=3 alloc_ms=6.00 burst=1 burst_made=2 burst_used=1 array_borrow=4",
                "[perf] capture_fast frame=600 enabled=1 local_hits=3601 local_new=312 overflow=941 map_hits=38 recycled=225 recycled_kib=3200",
                "[perf] fg_phase enabled=1 gap_13=13 gap_22=20 gap_31=10 other=2 mid_earlier=1 real_earlier=3 bias=0 subslot=1 low_lead=2 blocked=2 adjusted_seen=1 adjusted_even=1",
                "[perf] fg_timing samples=129 original_late=23 final_late=20 moved=3 lock_ms=0.04 submit_ms=0.15 present_ms=0.23 original_slack_ms=-0.02 final_slack_ms=0.15 to_display_ms=12.2",
                "[perf] fg_cadence gap_1=10 gap_2=240 gap_3=12 gap_4plus=2 adaptive=1 tight_late=6 trimmed=3 reserve_ms=0.25",
                "[perf] tex_small faults=3 arms=1 init_sent=12 replay_sent=4 matched=2 busy=1 span_skip=1 kib=1600 prime_attempts=3 prime_sent=2 medium_attempts=3 medium_sent=2 medium_arrays=1 medium_kib=720 medium_used=14 medium_expired=5 medium_skip=4 page_tail=3 page_single=2",
                "[perf] sync_hitch frame=389 calls=4 receipt_ms=210.01 physical_ms=15.23 direct_ms=0.00 acquire_ms=0.00 peak_ms=175.22",
                "[perf] fence_notify frame=600 idle=220 early=18 broadcasts=171 sleeping=1",
                "[perf] fg_margin samples=128 shaved=37 shifted=2 wake_ms=0.534 prep_ms=0.283 budget_ms=1.427",
                "[perf] tex_reload eligible=12 budget_skip=3 span_skip=1 widened=4 kib=3072 pressure=0",
                "[perf] upload_groups arrays=1 parts=4 reused_kib=49104 total_kib=55040 regions=44 saved=946",
                "[perf] cmd_producer frame=600 enabled=1 pooled=2881 jumps=1028 quiet=7924 receipt_ms=15.410 fence_ms=11.326 event_order=1 event_fresh=1 event_reused=14 event_retired=13 event_stops=2",
                "[perf] fg_spacing samples=144 late_ready=56 tight_pairs=31 spaced=76 capped=12 delay_ms=2.350",
                "[perf] tex_cold init_sent=6 replay_sent=2 matched=3 busy=1 kib=2048",
                "[perf] cmd_cache frame=300 enabled=1 hits=172 fresh=84 reallocs=24 cmd_kib_per_frame=627.15 reserve_ms_per_frame=0.1721 publish_wait_ms_per_frame=0.0084",
                "[perf] stage_reserve enabled=1 blocks=6 unused=3 kept_total=27 hits_total=11 pressure=0",
                "[perf] fg_delivery guarded=1 deferred=9 mid_pending=3 mid_expired=2 real_expired=0 solo_expired=0 relocks=1 stale_reports=1 mid_returned=1",
                "[perf] exec_ops frame=600 ms=6942.4 gfx_ms=6516.22 draw_run_ms=6428.10 target_run_ms=88.12 image_ms=44.51 upload_in_ms=213.45 wait_in_ms=11.05 fast_binds=312822 vertex_updates=41300",
                "[perf] tex_lead early_faults=7 bursts=3 wide_init=154 wide_replay=98",
                "[perf] exec_ops frame=300 lists=1673 ms=2147.003 gfx_ms=1826.124 transfer_ms=157.721 compute_ms=111.612 setup_ms=51.546 gfx_ops=532797 transfer_ops=3412 dispatches=601 runs=2218 reuse=1 checked=346728 reused=155754",
                "[perf] exec_slow frame=213 ms=163.022 gfx_ms=127.145 transfer_ms=30.221 compute_ms=2.001 setup_ms=3.655",
                "[perf] image_reuse fast=1 combined=316 existing_block=206 exact=179 blocks_skipped=1435 spare_hits=99 cumulative=1",
                "[perf] tex_stage reuse=1 current=287 tail=75 free=21 new=3 private=0 chunk_ms=0.12 pool_ms=0.24 alloc_ms=32.51",
                "[perf] tex_slow staging_ms=12.45 stage_path=new stage_chunk_ms=0.00 stage_pool_ms=0.22 stage_alloc_ms=12.23",
                "[fg] adaptive_hold=0 source_ms=37.05 gpu_ms=29.81 reason=gpu_room baseline_ms=36.76 bypass=0",
                "[fg] adaptive_hold=0 source_ms=33.50 gpu_ms=29.40 reason=gpu_recovered baseline_ms=37.00 bypass=1",
                "[perf] replay_phases frame=300 packets=1821 inline_packets=437 enter_ms=0.04 begin_ms=0.08 poll_ms=0.14 exec_ms=22.34 commit_ms=1.02 oldest_frame=270 oldest_ms=151.15",
                "[perf] replay_peak queued_frame=270 kind=stall interval_ms=176.980 age_ms=151.150 packets=18 cmd_cpu_ms=35.221 enter_ms=1.001 begin_ms=1.024 poll_ms=8.881 exec_ms=126.025 commit_ms=5.124 present_ms=1.52 pace_ms=0.01 empty_ms=0.1 blocked_ms=2.1",
                "[perf] rt_gap frame=300 gap_idle_cuts=14 gap_ahead_cuts=105 gap_capped=6",
                "[perf] mapped_wake frame=300 progress_wakes=253 extra_wakes=36 filtered_signals=713 merged_signals=55 lookup_skips=587",
                "[perf] tex_fault_watch late_probes=72 late_slow=5 late_faults=3 late_rearms=2",
                "[perf] mapped_multi frame=300 multi_ms=2.333 multi_parks=47 multi_heads=96 multi_timeouts=4 multi_relaxed=33 multi_wakes=28 multi_submits=2 multi_wake_us=47.1",
                "[perf] nvn_hitch frame=3516 upload_count=5 reuploads=0 hitch_slot=2 hitch_source=frame suppressed=1 suppressed_frame=3515 suppressed_peak_ms=180.00",
                "[perf] mapped_events frame=300 mapped_api=8 mapped_gpu=1 mapped_ordered=2 mapped_scan=12 mapped_scan_timeout=4 mapped_fast=5 mapped_relaxed=3",
                "[perf] tex_prefetch slow_faults=3 attempts=130 queued=28 kib=3012 accepted=27 errors=0",
                "[perf] rec_feed_frames=300 feed_wakes=84 submit_samples=10801 submit_lag_us=58.3 submit_lag_ge500=51",
                "[fg] adaptive_hold=0 source_ms=37.49 gpu_ms=29.43 reason=repeat_load baseline_ms=36.87 bypass=0",
                "[perf] fg_fence instant=12 completed=126 worker_timeout=1 fallback=0 wait_ms=1.344 wake_ms=0.083 wake_max_ms=0.175",
                "[perf] tex_slow=256x256 fmt=0x49 mib=0.04 total_ms=58.65 view_ms=0.01 setup_ms=0.05 copy_record_ms=58.59 strip_mib=0.00 helper_mib=0.00 layers=1 levels=9 join_ms=0.00 record_ms=0.01 conv=0 bc_jobs=0 staging_ms=0.02 pooled=1 small_chain=1 copy_work_ms=58.53 tail_ms=0.05 replay_cpu_ms=0.44 replay_offcpu_ms=58.15 minflt=5 majflt=1 nvcsw=3 nivcsw=2",
                "[perf] present_ids mid_sent=141 real_sent=140 solo_sent=0 mid_seen=136 real_seen=130 solo_seen=0 mid_late=25 real_late=12 solo_late=0 zero_time=2 same_time=4 older=1 unknown=0 expired=2 partial=0 mid_rebased=32 real_adjusted=10",
                "[perf] caller_hitch frame=304 samples=1 missed=0 calls=6 wall_ms=108.0 thread_cpu_ms=37.0",
                "[perf] pipeline_save paced=0 ok=1 ms=25.7",
                "[perf] pipeline_list graphics_restored=1 dropped=0",
                "[perf] prewarm_history local=200 latest=100 prior=110 repeated=77",
                "[perf] temporal_probe frame=100 scene=1280x720 output=1920x1080 passes=81 depth_passes=34 first_depth_vk=126 rg_passes=1 first_rg_vk=83 rg_slot_mask=4 paired_passes=1 cs_rg_binds=0 first_cs_vk=0 motion=unknown jitter=unknown",
                "[perf] draw_window present=300 frames=300 draws_avg=987.4 draws_peak=2012 passes_avg=211.3 registry_locks_avoided=12345 vertex_layout_reused=1024 dynamic_reused=40235 pending_waits=100 pipeline_count=64 pipeline_total_ms=87.20",
                "[perf] driver=system fps=10.06",
                "[perf] bind_frames=300 bind_pairs=140 bind_other_draws=160 c2_full_fills=17",
                "[perf] rec_group_frames=300 barriers=900 barriers_folded=4 small_groups=256 read_updates_saved=983",
                "[perf] stage_window frames=300 source_fps=30.00 frame_p95_ms=33.38 frame_p99_ms=41.62 hold_p50_ms=33.38 game_p95_ms=12.25 host_cpu_p95_ms=13.75 gpu_p95_ms=35.38 game_n=300 host_n=300 gpu_n=292 game_over30=0 host_over30=0 gpu_over30=19 pressure30=gpu over37_5ms=5 hitches250=0 gpu_mhz=988 thermal_max=1",
                "[perf] front_hitch frame=390 prev_frame=389 gap_ms=303.55 kind=mid extra=1 async_timeouts=2 other_ms=2.44",
                "[perf] nvn_hitch frame=389 t_s=34.501 frame_ms=301.41 pq_ms=243.45 gpu_wait_ms=0.23 gpu_ms=-1.00",
                "[perf] android_game_mode=2 thermal_status=1 power_save=0",
                "[perf] android_game_mode=-1 thermal_status=-1 power_save=-1",
                "[perf] rec_batch_frames=300 desc_calls=19423 desc_saved=4100 desc_groups=4100",
                "[perf] set_repeat_frames=300 reused=1342 misses=372 history_hits=442",
                "[perf] index_frames=300 index_copy_bytes=18446 index_eligible_bytes=16400 index_neon_bytes=16400",
                "[perf] prewarm_pressure=1 target_ms=33.33",
                "[perf] rt_early frame=300 checks=39 idle=8 extra_cuts=7 (cumulative)",
                "[vk] upscaler: RCAS final_direct=1 output=1920x1080",
                "[fg] shared_grid=1 warp_tile=1",
                "[RED] [fg] fallback=original size=1280x720 format=44 reason=unsupported_or_setup",
                "vulkan: Adreno (TM) 830, API 1.3.0, driver 0x123, vendor 0x5143 device 0x1",
                "[vk] start-up list: 32 of 48 entries ready",
                "[perf] background=1 clock_held=1",
                "[vk] driver ID 18: turnip, Mesa 25.0",
                "[vk] GPU busy 53.09 ms per frame over the last 300 frames (600 command buffers in all)",
                "[vk] the GPU idle between chunks: in a frame 5.00 ms a frame",
                "[nvn] frame rate: fixed at 30 fps: each frame held 4 refreshes of the 120 Hz screen (30.0 fps)",
                "[nvn] on-screen up to frame 300: 300 frames, dropped 15 (discarded 0), p99 85.00 ms"}) {
            require((prefix + diagnostic).equals(RunLog.event(prefix + diagnostic)));
            require(("[dm] " + diagnostic).equals(RunLog.event("[dm] " + diagnostic)));
        }
        require((prefix + "[vk] fragment shader <id>: inputs at locations 3, 7").equals(
            RunLog.event(prefix + "[vk] fragment shader a01b23cd4567ef89: inputs at locations 3, 7")));
        String timing = prefix + "[nvn] timing up to frame 300: frame time p50 43.15 / p95 54.00 / max 109.01 ms (300 frames);";
        String interval = prefix + "[nvn] frame interval up to frame 300: >33.3ms 164 / 300 frames, p99 88.55 ms";
        require(RunLog.event(timing).contains("43.15, p95 54.00, max 109.01"));
        require(RunLog.event(interval).contains("164 of 300 frames"));
        require(RunLog.event(prefix + "[vk] frame 300: write-backs whole 0 / changed bytes only 3 (21 KB) / nothing changed 0")
                .contains("whole 0, changed bytes only 3 (21 KB), nothing changed 0"));
        require(RunLog.event(prefix + "[nvn] unlisted event") == null);
        require(RunLog.event(prefix + "[dm] [perf] repeated prefix") == null);
        require(frame.equals(RunLog.event(frame)));
        require(RunLog.event("[RED] [fg] no compatible format") != null);
        require(RunLog.event("[  2.000] [RED] [npu] slow run") != null);
        require(RunLog.event("[vk] upscaler network 1234abcd1234abcd replaced by GSR").contains("<id>"));
        require(RunLog.event("[vk] upscaler: AMD FSR 1 (DM_VK_UPSCALER=fsr)") != null);
        for (String privateText : new String[] {"content://picked", "/storage/emulated/0", "D:\\Game",
                "email@example.org", "game.nup", "archive.zip", "ACCESS_TOKEN=hidden", "prod.keys",
                "0123456789abcdef0123456789abcdef", "keyboard input", "password", "\rforged", "name\u0000end"}) {
            require(RunLog.event("[RED] [npu] " + privateText) == null);
            require(RunLog.event(prefix + "[perf] " + privateText) == null);
            require(RunLog.event(timing + " " + privateText) == null);
            require(RunLog.event(interval + " " + privateText) == null);
        }
        require(RunLog.event("random guest supplied [fg] line") == null);
        Path dir = Files.createTempDirectory("run-log");
        Path current = dir.resolve("log.txt"), previous = dir.resolve("log.prev.txt"), other = dir.resolve("env.txt");
        try {
            require(capture(dir.toFile()).contains("Unavailable"));
            String gameWindow = prefix + "[perf] game_window ms=5000.000 frames=150 intervals=150 over37=7 over50=0 peak_ms=47.000\n";
            Files.write(current, gameWindow.getBytes(StandardCharsets.UTF_8));
            Files.write(previous, (prefix + "[perf] compare mode=base rows=648\n" +
                    prefix + "[perf] compare_start mode=base rows=648\n").getBytes(StandardCharsets.UTF_8));
            String exported = capture(dir.toFile());
            require(exported.contains("game_window ms=5000.000") && !exported.contains("compare"));
            Files.write(current, new byte[0]);
            Files.write(previous, (prefix + "[perf] /private/file\n" + prefix + "[fg] partial").getBytes(StandardCharsets.UTF_8));
            require(RunLog.write(dir.toFile(), new StringWriter()) == 0);
            String empty = capture(dir.toFile());
            require(empty.contains("Selected records: 0\nSource file is empty."));
            require(empty.contains("Selected records: 0\nNo complete matching diagnostics"));
            require(!empty.contains("private") && !empty.contains("partial"));
            Files.write(other, "[perf] never export settings\n".getBytes(StandardCharsets.UTF_8));
            Files.write(previous, (prefix + "[perf] previous\r\n[npu] ignored partial").getBytes(StandardCharsets.UTF_8));
            try (RandomAccessFile f = new RandomAccessFile(current.toFile(), "rw")) {
                f.writeBytes("[front] beginning\n");
                f.seek(RunLog.HEAD + 32);
                f.writeBytes("\n[perf] ignored middle\n");
                f.seek(RunLog.HEAD + RunLog.TAIL + 64);
                f.writeBytes("\n" + frame + "\n");
            }
            require(RunLog.write(dir.toFile(), new StringWriter()) == 3);
            String body = capture(dir.toFile());
            require(body.contains("beginning") && body.contains("previous") && body.contains(frame));
            require(!body.contains("ignored") && !body.contains("never export"));
            require(body.contains("Selected records: 2") && body.contains("Selected records: 1"));
        } finally {
            Files.deleteIfExists(current);
            Files.deleteIfExists(previous);
            Files.deleteIfExists(other);
            Files.deleteIfExists(dir);
        }
        System.out.println("PASS: two bounded, filtered log windows with no settings or partial lines");
    }
}
