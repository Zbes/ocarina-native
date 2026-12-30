"""Summarize two comparable real runs. No upload or guessing missing metrics.

python dm/android/tools/transition_report.py A.txt B.txt
python dm/android/tools/transition_report.py export.txt  # previous then current
Supply matched routes and power modes. Real-frame gaps are overlapping
observations with draw and upload costs. Never add them to infer savings.
"""
import argparse
import math
import re
from pathlib import Path

LINE = re.compile(r'^\[\s*([\d.]+)\].*?\[perf\] (.*)')
KV = re.compile(r'(\w+)=([^\s]+)')


def read_run(text, start, end):
    windows, hitches, profiles, sizes, flags, counters = [], [], [], set(), set(), {}
    for line in text.splitlines():
        m = LINE.match(line)
        if not m:
            continue
        when = float(m[1])
        if not start <= when <= end:
            continue
        data = dict(KV.findall(m[2]))
        event = m[2].split(' ', 1)[0]
        if event.startswith("window_ms=") and data.get('input', '0x0') != '0x0':
            sizes.add((data.get("input"), data.get("output")))
            if 'source_fps' in data:
                profiles.append((float(data["source_fps"]), float(data["window_ms"])))
        if event == 'game_window' and float(data.get('intervals', 0)) > 0:
            windows.append((float(data['ms']), int(data['intervals']), int(data['over50']), float(data['peak_ms'])))
        if event == 'front_hitch' and data.get('kind') == 'real':
            hitches.append((float(data['gap_ms']), int(data['frame']), int(data.get('suppressed', 0))))
        if event == 'draw_phases' and 'vr_on' in data:
            flags.add(data['vr_on'])
        keys = {'image_ahead': ('offers','hits','memory','late'),
                'pool_merge': ('pair_asked_total','pair_used_total','pair_cancel_total'),
                'tex_stream_trial': ('queued','reused','kib','deferred')}
        for field in keys.get(event, ()):
            if field in data:
                counters[event+'.'+field] = int(data[field])
    duration = sum(w[0] for w in windows)
    count = sum(w[1] for w in windows)
    fps_time = sum(t for _, t in profiles)
    return dict(seconds=duration/1000, intervals=count,
                fps=sum(f*t for f,t in profiles)/fps_time if fps_time else None,
                over50=sum(w[2] for w in windows)*1000/count if count else None,
                worst=max((w[3] for w in windows), default=None),
                hitches=sorted(hitches, reverse=True), sizes=sizes, flags=flags, totals=counters)


def show(name, run):
    print(name, 'source', sorted(run['sizes']), 'vertex_trial', sorted(run['flags']) or 'unknown')
    if not run['intervals'] or run['fps'] is None:
        print('  Incomplete. No gameplay comparison.')
        return
    print(f"  Logged windows {run['seconds']:.1f}s, source {run['fps']:.2f} FPS, "
          f"over 50 ms per 1000 intervals {run['over50']:.2f}, peak {run['worst']:.2f} ms")
    print('  Top real gaps (ms, frame, suppressed)',run['hitches'][:4])
    if run['totals']:
        print('  Last cumulative counters', run['totals'])


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument('logs', nargs='+', type=Path)
    ap.add_argument('--from-s', type=float, default=15)
    ap.add_argument('--to-s', type=float, default=math.inf)
    args = ap.parse_args()
    if len(args.logs)>2 or not 0 <= args.from_s < args.to_s:
        ap.error('Use one combined export or two individual exports and a valid time range')
    files = [p.read_text(encoding='utf-8-sig').split('--- log.prev.txt ---',1) for p in args.logs]
    if len(files)==1:
        if len(files[0])!=2:
            ap.error('No previous run in this export')
        texts = files[0][::-1]
    else:
        texts = [x[0] for x in files]
    a,b = [read_run(t,args.from_s,args.to_s) for t in texts]
    show('A', a)
    show('B', b)
    if not (a['flags']=={'0'} and b['flags']=={'1'} and len(a['sizes'])==1 and
            a['sizes']==b['sizes'] and a['worst'] and b['worst'] and a['fps'] and b['fps']):
        print('No paired estimate. Require the same resolution and explicit off/on runs.')
        return
    print(f"Observed peak change {(b['worst']/a['worst']-1)*100:+.1f}%. "
          "Check route, duration, thermal state, power and image quality separately.")


if __name__ == '__main__':
    main()
