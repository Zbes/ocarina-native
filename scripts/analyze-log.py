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


def report_session(name, records, top):
    out = []
    counts = Counter(tag for _, tag, _ in records)
    stamps = [s for s, _, _ in records]
    span = f"{min(stamps):.1f}-{max(stamps):.1f}s" if stamps else "no timestamps"
    out.append(f"== session {name} ({span}, {len(records)} [perf] lines) ==")
    watched = ("window", "stage_window", "stage_pairs", "nvn_hitch", "front_hitch",
               "replay_peak", "caller_wait", "tex_slow", "pool_work")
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
            share = 100.0 * total[key] / total["slow"] if total["slow"] else 0.0
            out.append(f"  {key:<28} {total[key]:<6} ({share:.1f}% of slow)")
    sources = Counter(f.get("hitch_source") for _, t, f in records if t == "nvn_hitch")
    longest = Counter(f.get("longest") for _, t, f in records if t == "caller_wait")
    if sources:
        out.append("  nvn_hitch hitch_source: " +
                   ", ".join(f"{k}={v}" for k, v in sources.most_common()))
    if longest:
        out.append("  caller_wait longest: " +
                   ", ".join(f"{k}={v}" for k, v in longest.most_common()))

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
