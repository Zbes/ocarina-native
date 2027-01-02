#!/usr/bin/env python3
# Summarize the [perf] hitch diagnostics in an Ocarina Android log export.
#
# A log export holds two game sessions, the current one under "--- log.txt ---"
# and the previous one under "--- log.prev.txt ---"; each is reported on its
# own, because frame numbers restart per session and the previous session of a
# newer export is usually the current session of an older one. Files are never
# merged, so passing several exports cannot double-count a session.
#
# Hitch lines from the different stages are joined by frame number:
#   nvn_hitch    frame=        the game's frame time and its NVN/GPU split
#   front_hitch  prev_frame=   the present gap that frame caused
#   replay_peak  queued_frame= the Vulkan replay interval (kind=stall only;
#                              kind=window repeats the window's worst stall)
#   caller_wait  frame=        the longest wait the calling thread sat in
#   tex_slow     frame=        slow texture uploads on that frame (summed)
#   pool_work    frame=        texture pool placement work (summed)
# The periodic window (window_ms/source_fps/present_fps/gpu_ms), stage_window
# and stage_pairs lines are aggregated as distributions and slow-frame causes.
# draw_phases lines are one slow frame's sampled phases (window_frames=1,
# or absent in older logs) or a ~300-frame window's sums of the same fields
# (window_frames>1, dense then counts dense frames); window lines are
# reported as sampled ms per frame. npu_buf lines say where each NPU
# buffer was allocated (memory type and heap), last allocation per name.
# upscale_activity counters are cumulative, so they are reported as deltas
# over the sampled lines of the session; npu_split timings are weighted by
# their sample counts; fg_cadence/fg_phase gap buckets and the swap_images
# display counters are summed over their ~5 s windows. stage_pairs lines
# from newer builds also partition slow intervals by the host (replay /
# recorder) stage; older lines have no host split, and their "neither"
# includes host-bound frames.
#
# Only hitch events are logged, each stage with its own threshold (front_hitch
# fires past ~100 ms, nvn_hitch much earlier), so the interval histogram counts
# logged events, not all frames; stage_window's over37_5ms over its frame
# count is the slow-frame rate. Intervals over 5 s are treated as pauses (the
# app backgrounded or suspended), counted separately and kept out of the
# histogram and the worst-frame table.
#
# Usage: analyze-log.py [--top N] [--session all|current|prev] <log.txt> [...]
# Exit status is non-zero on any error (no input, unreadable file, no [perf]
# diagnostics found).

import argparse
import math
import re
import sys
from collections import Counter, defaultdict
from pathlib import Path

PAUSE_MS = 5000.0
BUCKETS = (40.0, 50.0, 66.0, 100.0)  # upper edges; last bucket is open-ended

LINE_RE = re.compile(r"^\[\s*(\d+(?:\.\d+)?)\]\s+\[dm\]\s+\[perf\]\s+(\S+)(?:\s+(.*))?$")
KV_RE = re.compile(r"(\w+)=([^\s]+)")
SESSION_RE = re.compile(r"^---\s+(\S+)\s+---\s*$")


class Error(Exception):
    pass


def number(text):
    try:
        return int(text)
    except ValueError:
        pass
    try:
        return float(text)
    except ValueError:
        return text


def parse(text):
    """Split an export into (header lines, [(session name, [records])]).

    A record is (timestamp seconds or None, tag, {key: value}). The window
    line starts with window_ms=..., so its tag is "window"; tex_slow starts
    with tex_slow=1024x1024, kept as the "size" key.
    """
    header, sessions, current = [], [], None
    for line in text.splitlines():
        m = SESSION_RE.match(line)
        if m:
            current = []
            sessions.append((m.group(1), current))
            continue
        m = LINE_RE.match(line)
        if not m:
            if current is None and line.strip():
                header.append(line.strip())
            continue
        if current is None:  # diagnostics before any separator: one session
            current = []
            sessions.append(("(whole file)", current))
        stamp, first, rest = float(m.group(1)), m.group(2), m.group(3) or ""
        fields = {k: number(v) for k, v in KV_RE.findall(rest)}
        if "=" in first:
            key, _, value = first.partition("=")
            if key == "window_ms":
                tag, fields["window_ms"] = "window", number(value)
            elif key == "tex_slow":
                tag, fields["size"] = "tex_slow", value
            else:
                tag, fields[key] = key, number(value)
        else:
            tag = first
        current.append((stamp, tag, fields))
    return header, sessions


def percentile(sorted_values, q):
    if not sorted_values:
        return math.nan
    pos = q * (len(sorted_values) - 1)
    lo, hi = math.floor(pos), math.ceil(pos)
    if lo == hi:
        return sorted_values[lo]
    return sorted_values[lo] + (sorted_values[hi] - sorted_values[lo]) * (pos - lo)


def describe(label, values, unit=""):
    """One distribution line: n, mean, p50, p95, max (linear-interpolated)."""
    if not values:
        return f"  {label:<28} n=0"
    ordered = sorted(values)
    mean = sum(ordered) / len(ordered)
    return (f"  {label:<28} n={len(ordered):<5} mean={mean:8.2f}{unit} "
            f"p50={percentile(ordered, 0.50):8.2f}{unit} "
            f"p95={percentile(ordered, 0.95):8.2f}{unit} max={ordered[-1]:8.2f}{unit}")


def histogram(label, values):
    counts = [0] * (len(BUCKETS) + 1)
    for v in values:
        for i, edge in enumerate(BUCKETS):
            if v <= edge:
                counts[i] += 1
                break
        else:
            counts[-1] += 1
    edges = [f"<={BUCKETS[0]:.0f}"] + \
            [f"{BUCKETS[i - 1]:.0f}-{BUCKETS[i]:.0f}" for i in range(1, len(BUCKETS))] + \
            [f">{BUCKETS[-1]:.0f}"]
    cells = "  ".join(f"{edge}ms:{count}" for edge, count in zip(edges, counts))
    return f"  {label:<28} {cells}"


def fmt(value, spec=".1f"):
    return "-" if value is None else format(value, spec)


class Frame:
    """Everything the stages logged about one frame number."""

    def __init__(self):
        self.stamp = None
        self.nvn = None        # nvn_hitch fields
        self.front = None      # front_hitch fields (gap after this frame)
        self.replay = None     # worst replay_peak kind=stall fields
        self.caller = None     # caller_wait fields with the largest peak_ms
        self.tex_ms = 0.0
        self.tex_count = 0
        self.pool_ms = 0.0
        self.pool_count = 0

    @property
    def severity(self):
        candidates = [
            self.nvn and self.nvn.get("frame_ms"),
            self.front and self.front.get("gap_ms"),
            self.replay and self.replay.get("interval_ms"),
            self.caller and self.caller.get("peak_ms"),
        ]
        values = [v for v in candidates if isinstance(v, (int, float))]
        return max(values) if values else 0.0


def join_frames(records):
    frames = defaultdict(Frame)
    for stamp, tag, f in records:
        if tag == "nvn_hitch" and isinstance(f.get("frame"), int):
            fr = frames[f["frame"]]
            fr.nvn, fr.stamp = f, stamp
        elif tag == "front_hitch" and isinstance(f.get("prev_frame"), int):
            fr = frames[f["prev_frame"]]
            if fr.front is None or f.get("gap_ms", 0) > fr.front.get("gap_ms", 0):
                fr.front = f
            fr.stamp = fr.stamp if fr.stamp is not None else stamp
        elif tag == "replay_peak" and f.get("kind") == "stall" \
                and isinstance(f.get("queued_frame"), int):
            fr = frames[f["queued_frame"]]
            if fr.replay is None or f.get("interval_ms", 0) > fr.replay.get("interval_ms", 0):
                fr.replay = f
            fr.stamp = fr.stamp if fr.stamp is not None else stamp
        elif tag == "caller_wait" and isinstance(f.get("frame"), int):
            fr = frames[f["frame"]]
            if fr.caller is None or f.get("peak_ms", 0) > fr.caller.get("peak_ms", 0):
                fr.caller = f
            fr.stamp = fr.stamp if fr.stamp is not None else stamp
        elif tag == "tex_slow" and isinstance(f.get("frame"), int):
            fr = frames[f["frame"]]
            fr.tex_ms += f.get("total_ms", 0.0)
            fr.tex_count += 1
            fr.stamp = fr.stamp if fr.stamp is not None else stamp
        elif tag == "pool_work" and isinstance(f.get("frame"), int):
            fr = frames[f["frame"]]
            fr.pool_ms += f.get("place_ms", 0.0)
            fr.pool_count += 1
            fr.stamp = fr.stamp if fr.stamp is not None else stamp
    return frames


def series(records, tag, key, where=None):
    return [f[key] for _, t, f in records
            if t == tag and isinstance(f.get(key), (int, float))
            and (where is None or where(f))]


def fields_of(records, tag):
    return [f for _, t, f in records if t == tag]


def total(rows, key):
    return sum(f[key] for f in rows if isinstance(f.get(key), (int, float)))


def cumulative_delta(rows, key):
    """Delta of a cumulative counter over sampled lines: the sum of its
    positive steps, so a counter reset or a cut middle cannot go negative."""
    values = [f[key] for f in rows if isinstance(f.get(key), (int, float))]
    return sum(max(0, b - a) for a, b in zip(values, values[1:]))


def share(part, whole):
    return 100.0 * part / whole if whole else 0.0


def upscale_lines(records):
    rows = fields_of(records, "upscale_activity")
    if not rows:
        return []
    frames = cumulative_delta(rows, "frame")
    keys = ("sgsr_dispatches", "compact_dispatches", "game_dispatches",
            "npu_submitted", "npu_success", "npu_failure", "npu_no_slot",
            "npu_skipped", "npu_graph_ok", "npu_graph_fail")
    deltas = {k: cumulative_delta(rows, k) for k in keys}
    last = rows[-1]
    out = [f"upscale_activity ({len(rows)} lines, frame delta {frames:.0f}, "
           f"requested_id={last.get('requested_id')} "
           f"npu_requested={last.get('npu_requested')} "
           f"npu_runtime={last.get('npu_runtime')} "
           f"watchdog_max={max((f.get('npu_watchdog', 0) for f in rows), default=0)}):"]
    for key in keys:
        per = f"  ({1000.0 * deltas[key] / frames:.1f}/1000 frames)" if frames else ""
        out.append(f"  {key:<28} delta={deltas[key]:<8.0f}{per}")
    submitted = deltas["npu_submitted"]
    if submitted:
        out.append(f"  npu success share of submitted: "
                   f"{share(deltas['npu_success'], submitted):.1f}%  "
                   f"failure {share(deltas['npu_failure'], submitted):.1f}%  "
                   f"skipped {share(deltas['npu_skipped'], submitted):.1f}%")
    return out


def npu_split_lines(records):
    rows = fields_of(records, "npu_split")
    if not rows:
        return []
    samples = total(rows, "samples")
    out = [f"npu_split ({len(rows)} windows, samples={samples:.0f}):"]
    splits = Counter((f.get("npu_rows"), f.get("gpu_rows")) for f in rows)
    out.append("  rows npu/gpu: " + ", ".join(
        f"{n}/{g} x{c}" for (n, g), c in splits.most_common()))
    for key in ("gpu_us", "wait_us", "htp_us", "in_us", "out_us"):
        weighted = sum(f[key] * f.get("samples", 0) for f in rows
                       if isinstance(f.get(key), (int, float)))
        mean = weighted / samples if samples else math.nan
        out.append(describe(f"npu_split {key} (sample-weighted mean {mean:.0f}us)",
                            series(records, "npu_split", key), "us"))
    proposed = Counter(f.get("proposed") for f in rows)
    out.append("  proposed npu_rows: " + ", ".join(
        f"{k} x{v}" for k, v in proposed.most_common()))
    return out



def latch_spec_lines(records):
    # Cumulative counters: the last line is the session's whole story, and
    # how its slices ended is what decides whether the experiment measured
    # anything (a forced-out trivial slice in a light scene is not a test).
    rows = fields_of(records, "latch_spec")
    if not rows:
        return []
    last = rows[-1]
    keys = ("slices", "early", "refused", "tiny", "heads", "prefix",
            "cand_ops_max", "cand_bytes_max", "seg_ops_max", "seg_bytes_max",
            "chains", "chain_segs", "chain_segs_max", "chain_waits",
            "stop_job_end", "stop_signal", "stop_update", "stop_copy",
            "stop_other_op", "stop_broken", "stop_fence", "stop_sync",
            "stop_cap", "stop_segs", "judged_segs_max", "judged_waits_max",
            "judged_multi", "judged_job_cross", "job_chains", "chain_jobs",
            "chain_jobs_max", "end_null", "end_event_noncmd", "end_present",
            "end_next_present", "end_next_fence", "end_next_sync",
            "end_next_empty", "end_next_frame", "end_receipt_refs",
            "end_spec_state", "end_waits", "refused_signal", "refused_update",
            "refused_copy", "refused_clear", "refused_report", "refused_reset",
            "refused_render_cond", "refused_dlss", "refused_fence_sync",
            "refused_wait", "refused_nested", "refused_other",
            "refused_rest_ops_max", "refused_rest_bytes_max", "next_none",
            "next_commands", "next_event_commands", "next_present",
            "next_fence", "next_sync", "next_other", "next_ops_max",
            "next_bytes_max", "forced_other",
            "forced_present", "submit_waits", "hard_commit",
            "hard_external", "guest_write_parks", "long", "overruns",
            "clean", "soft_trips")
    out = [f"latch_spec ({len(rows)} lines, budget_ms={last.get('budget_ms')} "
           f"off={last.get('off')} cooldown={last.get('cooldown')} "
           f"slice_ms={last.get('slice_ms')} held_ms={last.get('held_ms')}):"]
    out.append("  " + " ".join(f"{k}={last[k]:.0f}" if isinstance(last.get(k), (int, float))
                               else f"{k}=-" for k in keys))
    return out

def fg_lines(records):
    out = []
    cadence = fields_of(records, "fg_cadence")
    if cadence:
        gaps = {k: total(cadence, k)
                for k in ("gap_1", "gap_2", "gap_3", "gap_4plus")}
        whole = sum(gaps.values())
        out.append(f"fg_cadence ({len(cadence)} windows, display gaps={whole:.0f}):")
        for key, value in gaps.items():
            out.append(f"  {key:<28} {value:<8.0f} ({share(value, whole):.1f}% of gaps)")
        even_n = total(cadence, "even_n")
        if even_n:
            out.append(f"  scanout={total(cadence, 'scanout'):.0f}  "
                       f"even={total(cadence, 'even'):.0f}/{even_n:.0f} "
                       f"({share(total(cadence, 'even'), even_n):.1f}% even)  "
                       f"odd_grid={cadence[-1].get('odd_grid')} "
                       f"rebase={cadence[-1].get('rebase')} "
                       f"odd_snapped={total(cadence, 'odd_snapped'):.0f} "
                       f"odd_rebased={total(cadence, 'odd_rebased'):.0f} "
                       f"quality={cadence[-1].get('quality')} "
                       f"quality_holds={total(cadence, 'quality_holds'):.0f}")
        out.append(f"  tight_late={total(cadence, 'tight_late'):.0f}  "
                   f"trimmed={total(cadence, 'trimmed'):.0f}  "
                   f"reserve_ms last={cadence[-1].get('reserve_ms')} "
                   f"max={max((f.get('reserve_ms', 0) for f in cadence), default=0)}  "
                   f"preroll used/seen/even="
                   f"{total(cadence, 'preroll_used'):.0f}/"
                   f"{total(cadence, 'preroll_seen'):.0f}/"
                   f"{total(cadence, 'preroll_even'):.0f}  "
                   f"alternating seen/even="
                   f"{total(cadence, 'alternating_seen'):.0f}/"
                   f"{total(cadence, 'alternating_even'):.0f}")
    ids = fields_of(records, "present_ids")
    if ids:
        mid_sent, mid_seen = total(ids, "mid_sent"), total(ids, "mid_seen")
        real_sent = total(ids, "real_sent")
        out.append(f"present_ids ({len(ids)} windows): "
                   f"mid seen/sent={mid_seen:.0f}/{mid_sent:.0f} "
                   f"({share(mid_seen, mid_sent):.1f}%)  "
                   f"mid_late={total(ids, 'mid_late'):.0f} "
                   f"({share(total(ids, 'mid_late'), mid_seen):.1f}% of seen)  "
                   f"real seen/sent={total(ids, 'real_seen'):.0f}/{real_sent:.0f} "
                   f"real_late={total(ids, 'real_late'):.0f}  "
                   f"expired={total(ids, 'expired'):.0f}")
    phase = fields_of(records, "fg_phase")
    if phase:
        gaps = {k: total(phase, k)
                for k in ("gap_13", "gap_22", "gap_31", "other")}
        whole = sum(gaps.values())
        enabled = sum(1 for f in phase if f.get("enabled"))
        out.append(f"fg_phase ({len(phase)} windows, enabled {enabled}, "
                   f"phase gaps={whole:.0f}):")
        for key, value in gaps.items():
            out.append(f"  {key:<28} {value:<8.0f} ({share(value, whole):.1f}% of phase gaps)")
        out.append(f"  mid_earlier={total(phase, 'mid_earlier'):.0f}  "
                   f"real_earlier={total(phase, 'real_earlier'):.0f}  "
                   f"blocked={total(phase, 'blocked'):.0f}  "
                   f"rollbacks={total(phase, 'rollbacks'):.0f}  "
                   f"held={total(phase, 'held'):.0f}  "
                   f"ready_short={total(phase, 'ready_short'):.0f}  "
                   f"ready_skip={total(phase, 'ready_skip'):.0f}")
        for name in ("ctrl", "trial"):
            n = total(phase, f"{name}_n")
            if n:
                out.append(f"  {name}: n={n:.0f} even={total(phase, f'{name}_even'):.0f} "
                           f"({share(total(phase, f'{name}_even'), n):.1f}% even)")
    return out



def cpu_clock_lines(records):
    rows = fields_of(records, "cpu_clock")
    if not rows:
        return []
    last = rows[-1]
    prime = [f["prime_mhz"] for f in rows
             if isinstance(f.get("prime_mhz"), (int, float)) and f["prime_mhz"] > 0]
    main = [f["main_mhz"] for f in rows
            if isinstance(f.get("main_mhz"), (int, float)) and f["main_mhz"] > 0]
    out = [f"cpu_clock ({len(rows)} lines, uclamp={last.get('uclamp')} "
           f"applied={last.get('uclamp_applied')} clears={last.get('uclamp_clears')} "
           f"restores={last.get('uclamp_restores')} refused={last.get('uclamp_refused')} "
           f"thermal={last.get('thermal')}):"]
    if prime:
        out.append(f"  prime_mhz mean={sum(prime)/len(prime):.0f} max={max(prime):.0f} "
                   f"(cpuinfo max {last.get('prime_max_mhz')})")
    if main:
        out.append(f"  main_mhz mean={sum(main)/len(main):.0f} max={max(main):.0f} "
                   f"(cpuinfo max {last.get('main_max_mhz')})")
    return out


def chain_lines(records):
    """chain_window (300-present windows) and pace_borrow counters.

    The quantiles are per-window; report their frame-weighted mean and
    the worst window's p95 rather than pretending to re-derive a
    distribution. Why counters sum over windows. pace_borrow counters
    are cumulative per process, so the last line is the session total.
    """
    out = []
    rows = fields_of(records, "chain_window")
    if rows:
        frames = total(rows, "frames")
        def wmean(key, weight="frames"):
            num = sum(f[key] * f.get(weight, 0) for f in rows
                      if isinstance(f.get(key), (int, float)) and f[key] >= 0)
            den = sum(f.get(weight, 0) for f in rows
                      if isinstance(f.get(key), (int, float)) and f[key] >= 0)
            return num / den if den else math.nan
        out.append(f"chain_window ({len(rows)} windows, frames={frames:.0f}):")
        out.append(f"  sleep p50={wmean('sleep_p50_ms'):.2f}ms "
                   f"p95={wmean('sleep_p95_ms'):.2f}ms "
                   f"(worst p95={max(f.get('sleep_p95_ms', 0) for f in rows):.2f}ms)  "
                   f"sleep>=2ms={wmean('sleep_ge2_pct'):.1f}%  "
                   f"queue_avg={wmean('queue_avg'):.2f} "
                   f"queue_max={max(f.get('queue_max', 0) for f in rows):.0f}")
        out.append(f"  wake->publish p50={wmean('wake_publish_p50_ms', 'wake_publish_n'):.2f}ms "
                   f"p95={wmean('wake_publish_p95_ms', 'wake_publish_n'):.2f}ms "
                   f"(n={total(rows, 'wake_publish_n'):.0f})  "
                   f"ready margin p50={wmean('ready_margin_p50_ms', 'ready_n'):.2f}ms "
                   f"p95={wmean('ready_margin_p95_ms', 'ready_n'):.2f}ms "
                   f"late={wmean('ready_late_pct', 'ready_n'):.1f}% "
                   f"(n={total(rows, 'ready_n'):.0f})")
        why_keys = ("borrowed", "preroll", "why_off", "why_no_lease",
                    "why_backoff", "why_guarded", "why_sleep",
                    "why_period", "why_stale")
        why = {k: total(rows, k) for k in why_keys}
        whole = sum(why.values())
        out.append("  pace wake: " + "  ".join(
            f"{k}={why[k]:.0f} ({share(why[k], whole):.1f}%)" for k in why_keys))
        parks = total(rows, "mapped_parks")
        if parks:
            at = sum(f["mapped_at_ms"] * f.get("mapped_parks", 0) for f in rows
                     if isinstance(f.get("mapped_at_ms"), (int, float))
                     and f["mapped_at_ms"] >= 0)
            out.append(f"  mapped parks={parks:.0f} "
                       f"({parks / frames:.2f}/frame)  "
                       f"park starts {at / parks:.2f}ms into the frame  "
                       f"mapped={wmean('mapped_ms'):.3f}ms/frame")
    borrow = fields_of(records, "pace_borrow")
    if borrow:
        last = borrow[-1]
        seen = last.get("seen", 0)
        out.append(f"pace_borrow (cumulative, last of {len(borrow)} lines): "
                   f"enabled={last.get('enabled')} cap_ms={last.get('cap_ms')} "
                   f"trials={last.get('trials')} used={last.get('used')} "
                   f"seen={seen} good={last.get('good')} "
                   f"({share(last.get('good', 0), seen):.1f}% good) "
                   f"backoff={last.get('backoff')} active={last.get('active')}")
    return out


def display_lines(records):
    rows = fields_of(records, "swap_images")
    if not rows:
        return []
    gaps = total(rows, "display_gaps")
    weighted = sum(f["display_fps"] * f.get("display_gaps", 0) for f in rows
                   if isinstance(f.get("display_fps"), (int, float)))
    timing = Counter(f.get("timing") for f in rows)
    out = [f"display (swap_images, {len(rows)} windows, "
           f"swap_images={rows[-1].get('swap_images')} "
           f"timing={dict(timing)}, display_gaps={gaps:.0f}):"]
    out.append(describe("display_fps", series(records, "swap_images", "display_fps")))
    if gaps:
        out.append(f"  display_fps gap-weighted mean={weighted / gaps:.2f}  "
                   f"display_over50={total(rows, 'display_over50'):.0f} "
                   f"({share(total(rows, 'display_over50'), gaps):.2f}% of gaps)")
    out.append(describe("display_gap_max_ms",
                        series(records, "swap_images", "display_gap_max_ms"), "ms"))
    even_n = total(rows, "even_n")
    if even_n:
        out.append(f"  scanout={total(rows, 'scanout'):.0f}  "
                   f"even={total(rows, 'even'):.0f}/{even_n:.0f} "
                   f"({share(total(rows, 'even'), even_n):.1f}% even)")
    out.append(f"  fg_acquire_retries={total(rows, 'fg_acquire_retries'):.0f}  "
               f"async_fence_timeouts={total(rows, 'async_fence_timeouts'):.0f}")
    return out


def tex_reuse_lines(records):
    rows = fields_of(records, "tex_reuse")
    retain = fields_of(records, "tex_retain")
    if not rows and not retain:
        return []
    out = []
    if rows:
        events = Counter(f.get("event") for f in rows)
        out.append("tex_reuse events: " + ", ".join(
            f"{k}={v}" for k, v in events.most_common()))
        drops = Counter(f.get("drop", "(no drop field)") for f in rows
                        if f.get("event") == "evict")
        if drops:
            out.append("  evict drop reasons: " + ", ".join(
                f"{k}={v}" for k, v in drops.most_common()))
    if retain:
        last = retain[-1]
        grace = ""
        if "grace_now" in last:
            grace = (f"grace_now={last.get('grace_now')} "
                     f"grace_kib={last.get('grace_kib')} "
                     f"grace_starts_total={last.get('grace_starts_total')} "
                     f"grace_expired_total={last.get('grace_expired_total')} ")
        out.append(f"tex_retain last: long_now={last.get('long_now')} "
                   f"long_kib={last.get('long_kib')} {grace}"
                   f"available_mib={last.get('available_mib')} "
                   f"pressure={last.get('pressure')}")
    return out



def draw_phase_lines(records):
    rows = fields_of(records, "draw_phases")
    out = []
    if rows:
        window = [f for f in rows
                  if isinstance(f.get("window_frames"), (int, float))
                  and f["window_frames"] > 1]
        hitch = [f for f in rows if id(f) not in {id(w) for w in window}]
        keys = ("prog_ms", "view_ms", "texture_ms", "pipeline_ms", "sets_ms",
                "emit_ms", "tail_ms")
        if window:
            frames = total(window, "window_frames")
            sampled = sum(total(window, k) for k in keys)
            out.append(f"draw_phases window ({len(window)} lines, "
                       f"frames={frames:.0f}, "
                       f"draws/frame={total(window, 'draws') / frames:.1f}, "
                       f"samples/frame={total(window, 'samples') / frames:.2f}, "
                       f"dense_frames={total(window, 'dense'):.0f}):")
            out.append("  sampled ms/frame: " + "  ".join(
                f"{k[:-3]}={total(window, k) / frames:.3f}"
                f"({share(total(window, k), sampled):.1f}%)" for k in keys))
            out.append("  set ms/frame: " + "  ".join(
                f"{k[4:-3]}={total(window, k) / frames:.3f}"
                for k in ("set_ubo_ms", "set_ssbo_ms", "set_image_ms",
                          "set_write_ms"))
                + f"  set_runs/frame={total(window, 'set_runs') / frames:.1f}"
                f"  set_saved/frame={total(window, 'set_saved') / frames:.1f}")
        if hitch:
            out.append(f"draw_phases slow frames ({len(hitch)} lines):")
            for key in keys:
                out.append(describe(f"draw_phases {key}",
                                    [f[key] for f in hitch
                                     if isinstance(f.get(key), (int, float))],
                                    "ms"))
    bufs = fields_of(records, "npu_buf")
    if bufs:
        last = {}
        for f in bufs:
            last[f.get("name")] = f
        out.append(f"npu_buf ({len(bufs)} allocations, last per buffer):")
        for name in sorted(last, key=str):
            f = last[name]
            out.append(f"  {name:<6} bytes={f.get('bytes')} "
                       f"alloc_bytes={f.get('alloc_bytes')} "
                       f"mem_type={f.get('mem_type')} "
                       f"mem_flags={f.get('mem_flags')} heap={f.get('heap')} "
                       f"heap_flags={f.get('heap_flags')} "
                       f"heap_mib={f.get('heap_mib')} host={f.get('host')} "
                       f"mapped={f.get('mapped')}")
    return out

def report_session(name, records, top):
    out = []
    counts = Counter(tag for _, tag, _ in records)
    stamps = [s for s, _, _ in records]
    span = f"{min(stamps):.1f}-{max(stamps):.1f}s" if stamps else "no timestamps"
    out.append(f"== session {name} ({span}, {len(records)} [perf] lines) ==")
    watched = ("window", "stage_window", "stage_pairs", "nvn_hitch", "front_hitch",
               "replay_peak", "caller_wait", "tex_slow", "pool_work",
               "upscale_activity", "npu_split", "fg_cadence", "fg_phase",
               "swap_images", "tex_reuse", "tex_retain", "chain_window",
               "pace_borrow", "draw_phases", "npu_buf")
    out.append("  lines: " + "  ".join(f"{t}={counts.get(t, 0)}" for t in watched))
    if not any(counts.get(t) for t in watched):
        out.append("  no hitch/window diagnostics in this session")
        return out

    # Periodic windows: source/present fps and GPU time per ~5 s window.
    out.append("windows (one line per window_ms, unweighted):")
    out.append(describe("source_fps", series(records, "window", "source_fps")))
    out.append(describe("present_fps", series(records, "window", "present_fps")))
    gpu = [v for v in series(records, "window", "gpu_ms") if v >= 0]
    dropped = len(series(records, "window", "gpu_ms")) - len(gpu)
    out.append(describe("gpu_ms", gpu, "ms") +
               (f"  ({dropped} negative/no-reading dropped)" if dropped else ""))
    out.append(describe("stage_window frame_p95_ms",
                        series(records, "stage_window", "frame_p95_ms"), "ms"))
    out.append(describe("stage_window gpu_p95_ms",
                        series(records, "stage_window", "gpu_p95_ms"), "ms"))
    frames_total = sum(series(records, "stage_window", "frames"))
    if frames_total:
        over = sum(series(records, "stage_window", "over37_5ms"))
        h250 = sum(series(records, "stage_window", "hitches250"))
        out.append(f"  stage_window frames={frames_total:.0f}  over37.5ms={over:.0f} "
                   f"({100.0 * over / frames_total:.2f}%)  hitches250={h250:.0f}")

    # Slow-frame causes as stage_pairs classified them, summed over windows.
    pairs = [f for _, t, f in records if t == "stage_pairs"]
    if pairs:
        total = {k: sum(f.get(k, 0) for f in pairs)
                 for k in ("matched", "missing", "slow", "game_only",
                           "gpu_only", "both", "neither")}
        out.append(f"slow-frame causes (stage_pairs, {len(pairs)} windows, "
                   f"matched={total['matched']} missing={total['missing']} "
                   f"slow={total['slow']}):")
        for key in ("game_only", "gpu_only", "both", "neither"):
            out.append(f"  {key:<28} {total[key]:<6} "
                       f"({share(total[key], total['slow']):.1f}% of slow)")
        host_keys = ("neither_host", "host_only", "game_noh", "gpu_noh",
                     "both_noh", "game_host", "gpu_host", "all_three",
                     "host_unknown")
        if any(k in f for f in pairs for k in host_keys):
            host_total = {k: sum(f.get(k, 0) for f in pairs) for k in host_keys}
            out.append("  with host (replay/recorder) counted:")
            for key in host_keys:
                out.append(f"  {key:<28} {host_total[key]:<6} "
                           f"({share(host_total[key], total['slow']):.1f}% of slow)")
        else:
            out.append("  no host split in these lines: neither includes "
                       "host-bound slow frames")
        cap_keys = ("cap_slow", "cap_neither", "chain_only",
                    "borrow_shadow")
        if any(k in f for f in pairs for k in cap_keys):
            cap_total = {k: sum(f.get(k, 0) for f in pairs)
                         for k in cap_keys}
            out.append("  cap-relative (all matched intervals, against "
                       "each interval's own hold):")
            for key in cap_keys:
                out.append(f"  {key:<28} {cap_total[key]:<6} "
                           f"({share(cap_total[key], total['matched']):.1f}% of matched)")
            out.append(f"  borrow_ms total="
                       f"{sum(f.get('borrow_ms', 0) for f in pairs):.1f}")
    sources = Counter(f.get("hitch_source") for _, t, f in records if t == "nvn_hitch")
    longest = Counter(f.get("longest") for _, t, f in records if t == "caller_wait")
    if sources:
        out.append("  nvn_hitch hitch_source: " +
                   ", ".join(f"{k}={v}" for k, v in sources.most_common()))
    if longest:
        out.append("  caller_wait longest: " +
                   ", ".join(f"{k}={v}" for k, v in longest.most_common()))

    out.extend(upscale_lines(records))
    out.extend(npu_split_lines(records))
    out.extend(latch_spec_lines(records))
    out.extend(fg_lines(records))
    out.extend(cpu_clock_lines(records))
    out.extend(chain_lines(records))
    out.extend(display_lines(records))
    out.extend(tex_reuse_lines(records))
    out.extend(draw_phase_lines(records))

    # Logged hitch intervals, pauses aside.
    out.append("logged hitch intervals (events only, each stage's own threshold; "
               f">{PAUSE_MS:.0f}ms pauses excluded):")
    for label, values in (
            ("front_hitch gap_ms", series(records, "front_hitch", "gap_ms")),
            ("nvn_hitch frame_ms", series(records, "nvn_hitch", "frame_ms")),
            ("replay_peak stall interval_ms",
             series(records, "replay_peak", "interval_ms",
                    lambda f: f.get("kind") == "stall")),
            ("caller_wait peak_ms", series(records, "caller_wait", "peak_ms"))):
        pauses = sum(1 for v in values if v > PAUSE_MS)
        kept = [v for v in values if v <= PAUSE_MS]
        out.append(histogram(label, kept) +
                   (f"  pauses:{pauses}" if pauses else ""))
        out.append(describe(label, kept, "ms"))

    # Texture/pool work totals, and how much of it landed on hitch frames.
    frames = join_frames(records)
    hitch_frames = {n for n, fr in frames.items()
                    if fr.nvn or fr.front or fr.replay or fr.caller}
    tex = series(records, "tex_slow", "total_ms")
    pool = series(records, "pool_work", "place_ms")
    if tex or pool:
        on_hitch = sum(fr.tex_ms for n, fr in frames.items() if n in hitch_frames)
        out.append(f"texture/pool work: tex_slow n={len(tex)} total={sum(tex):.1f}ms "
                   f"max={max(tex) if tex else 0:.1f}ms ({on_hitch:.1f}ms on hitch frames); "
                   f"pool_work n={len(pool)} place_total={sum(pool):.1f}ms "
                   f"max={max(pool) if pool else 0:.1f}ms")

    # Worst frames with every stage joined; pauses listed only as a count.
    ranked = sorted(((n, fr) for n, fr in frames.items() if fr.severity > 0),
                    key=lambda item: item[1].severity, reverse=True)
    pauses = [(n, fr) for n, fr in ranked if fr.severity > PAUSE_MS]
    worst = [(n, fr) for n, fr in ranked if fr.severity <= PAUSE_MS][:top]
    out.append(f"worst hitch frames (joined by frame, top {len(worst)}"
               + (f"; {len(pauses)} pause frame(s) over {PAUSE_MS:.0f}ms not shown"
                  if pauses else "") + "):")
    out.append("  frame      t_s  frame_ms   gap_ms  replay_ms  caller_ms(longest)"
               "   tex_ms(n)  pool_ms(n)  gpu_ms  create_ms  upload_ms  empty_ms  other_ms")
    for n, fr in worst:
        caller = "-" if fr.caller is None else \
            f"{fr.caller.get('peak_ms', 0):.1f}({fr.caller.get('longest', '?')})"
        out.append(
            f"  {n:<8} {fmt(fr.stamp, '.1f'):>6} "
            f"{fmt(fr.nvn and fr.nvn.get('frame_ms')):>9} "
            f"{fmt(fr.front and fr.front.get('gap_ms')):>8} "
            f"{fmt(fr.replay and fr.replay.get('interval_ms')):>10} "
            f"{caller:>18} "
            f"{fr.tex_ms:>7.1f}({fr.tex_count}) "
            f"{fr.pool_ms:>8.1f}({fr.pool_count}) "
            f"{fmt(fr.nvn and fr.nvn.get('gpu_ms')):>7} "
            f"{fmt(fr.nvn and fr.nvn.get('create_ms')):>10} "
            f"{fmt(fr.nvn and fr.nvn.get('upload_ms')):>10} "
            f"{fmt(fr.replay and fr.replay.get('empty_ms')):>9} "
            f"{fmt(fr.front and fr.front.get('other_ms')):>9}")
    return out


def main(argv=None):
    parser = argparse.ArgumentParser(
        description="Summarize [perf] hitch diagnostics in Ocarina Android "
                    "log exports, per session, joining stages by frame.")
    parser.add_argument("--top", type=int, default=10, metavar="N",
                        help="worst hitch frames to list per session (default 10)")
    parser.add_argument("--session", choices=("all", "current", "prev"),
                        default="all",
                        help="current = log.txt only, prev = log.prev.txt only "
                             "(default all)")
    parser.add_argument("logs", nargs="+", metavar="LOG",
                        help="log export file(s) to analyze")
    args = parser.parse_args(argv)
    if args.top < 0:
        parser.error("--top must not be negative")

    wanted = {"all": None, "current": "log.txt", "prev": "log.prev.txt"}[args.session]
    failures = 0
    for name in args.logs:
        path = Path(name)
        try:
            text = path.read_text(encoding="utf-8", errors="replace")
        except OSError as exc:
            print(f"analyze-log: {exc}", file=sys.stderr)
            failures += 1
            continue
        header, sessions = parse(text)
        if wanted is not None:
            sessions = [(n, r) for n, r in sessions if n == wanted]
            if not sessions:
                print(f"analyze-log: {path}: no '{wanted}' session found",
                      file=sys.stderr)
                failures += 1
                continue
        if not any(records for _, records in sessions):
            print(f"analyze-log: {path}: no [perf] diagnostics found",
                  file=sys.stderr)
            failures += 1
            continue
        print(f"# {path}" + (f"  ({'; '.join(header[:2])})" if header else ""))
        for session_name, records in sessions:
            print("\n".join(report_session(session_name, records, args.top)))
        print()
    return 1 if failures else 0


if __name__ == "__main__":
    sys.exit(main())
