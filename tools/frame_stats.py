#!/usr/bin/env python3
"""G4 numbers from a NITINOL_II_FRAME_LOG (one frame delta in ms per line).

Optionally reads a nitinol log containing NITINOL_IDLE_PROFILE output to derive
the mean work per rendered frame and the render count of one surface.
"""
import argparse
import re
import sys

import numpy as np

SURFACES_RE = re.compile(
    r"idle profile surfaces:.*?prepare=(\d+) ([\d.]+)ms frameTick=(\d+) ([\d.]+)ms animation=(\d+) ([\d.]+)ms"
    r".*?renders=(\d+) ([\d.]+)ms")
SURFACE_RE = re.compile(r"idle profile surface (\S+?):.*?renders=(\d+) ([\d.]+)ms")


def read_deltas(path):
    vals = []
    with open(path, encoding="utf-8") as f:
        for n, line in enumerate(f, 1):
            line = line.strip()
            if not line:
                continue
            try:
                vals.append(float(line))
            except ValueError:
                sys.exit(f"frame_stats: {path}:{n}: not a number: {line!r}")
    return vals


def work_per_frame(log_path):
    """Sum prepare+frameTick+animation+render ms over all report windows, divided by renders."""
    work = renders = 0.0
    with open(log_path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = SURFACES_RE.search(line)
            if m:
                work += sum(float(m.group(i)) for i in (2, 4, 6, 8))
                renders += int(m.group(7))
    return (work / renders if renders else None), int(renders)


def surface_renders(log_path, pattern):
    total = 0
    rx = re.compile(pattern)
    with open(log_path, encoding="utf-8", errors="replace") as f:
        for line in f:
            m = SURFACE_RE.search(line)
            if m and rx.search(m.group(1)):
                total += int(m.group(2))
    return total


def main():
    ap = argparse.ArgumentParser(description=__doc__)
    ap.add_argument("frame_log")
    ap.add_argument("--period-ms", type=float, default=1000.0 / 60.0, help="monitor frame period T (default 60 Hz)")
    ap.add_argument("--keep-first", action="store_true", help="do not drop the first tick")
    ap.add_argument("--idle-log", help="nitinol log with NITINOL_IDLE_PROFILE output")
    ap.add_argument("--work-limit-ms", type=float, default=4.0)
    ap.add_argument("--surface", help="regex of a surface label; print its render count from --idle-log")
    args = ap.parse_args()

    d = read_deltas(args.frame_log)
    if not args.keep_first and d:
        d = d[1:]
    if len(d) < 10:
        sys.exit(f"frame_stats: only {len(d)} ticks after dropping the first; need at least 10")
    a, t = np.array(d), args.period_ms
    dropped = float((a > 1.5 * t).mean())
    p95, mx = float(np.percentile(a, 95)), float(a.max())
    rows = [
        ("ticks", f"{len(a)}", "", None),
        ("period T (ms)", f"{t:.2f}", "", None),
        ("mean delta (ms)", f"{a.mean():.2f}", "", None),
        ("dropped (>1.5T)", f"{dropped * 100:.2f} %", "<= 2 %", dropped <= 0.02),
        ("p95 delta (ms)", f"{p95:.2f}", f"<= {1.25 * t:.2f}", p95 <= 1.25 * t),
        ("max delta (ms)", f"{mx:.2f}", f"<= {3 * t:.2f}", mx <= 3 * t),
    ]
    work_ok = None
    if args.idle_log:
        w, n = work_per_frame(args.idle_log)
        if w is None:
            rows.append(("work/frame (ms)", "no renders in idle profile", f"< {args.work_limit_ms}", None))
        else:
            work_ok = w < args.work_limit_ms
            rows.append(("work/frame (ms)", f"{w:.3f} over {n} renders", f"< {args.work_limit_ms}", work_ok))
        if args.surface:
            rows.append((f"renders[{args.surface}]", str(surface_renders(args.idle_log, args.surface)), "", None))
    print(f"{'G4 metric':<22}{'value':>30}{'limit':>14}  result")
    for name, value, limit, ok in rows:
        print(f"{name:<22}{value:>30}{limit:>14}  {'' if ok is None else ('PASS' if ok else 'FAIL')}")
    interval_ok = all(ok for _, _, _, ok in rows[3:6])
    if interval_ok and work_ok is not False:
        print("G4 interval criteria: PASS")
    elif work_ok:
        print("G4 interval criteria: FAIL, work time passes -> rerun with NITINOL_II_SPIKE_ANIM_BASELINE=1")
    else:
        print("G4: FAIL")
    return 0


if __name__ == "__main__":
    sys.exit(main())
