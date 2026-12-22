#!/usr/bin/env python3
"""Checks a --notes CSV against the game's tempo, apart from the host's own sum.

A Bug at speed s crosses a dot in 8/STEP[s] ticks of 31 ms. Prints, per Bug and
speed: the ticks between its notes (whole numbers, so nothing is rounded to
fit), and how far each note's clock time is from the straight line
31 ms x tick through all of them.

usage: timing.py notes.csv
"""
import collections, csv, statistics as st, sys

STEP = [.125, .25, .5, .75, 1, 1.5, 2, 3, 4]
TICK = 31.0


def report(rows):
    notes = [(float(r["ms"]), int(r["tick"]), int(r["bug"]), int(r["speed"])) for r in rows if r["kind"] == "W" and int(r["bug"]) >= 0]
    gaps, last = collections.defaultdict(collections.Counter), {}
    for ms, tick, bug, speed in notes:
        if bug in last and last[bug][1] == speed:
            gaps[bug, speed][tick - last[bug][0]] += 1
        last[bug] = tick, speed
    for (bug, speed), c in sorted(gaps.items()):
        print(f"Bug {bug + 1} speed {speed}: {8 / STEP[speed]:g} ticks a dot; ticks between notes {c.most_common(5)}")
    x, y = [n[1] for n in notes], [n[0] for n in notes]
    slope, base = st.linear_regression(x, y)
    off = [ms - TICK * tick for ms, tick, *_ in notes]
    mid = st.median(off)
    err = sorted(abs(o - mid) for o in off)
    print(f"{len(notes)} notes over {(y[-1] - y[0]) / 1000:.1f} s: {slope:.4f} ms a tick ({(slope / TICK - 1) * 100:+.4f}% of tempo)")
    print(f"note time against tick x 31 ms: median {st.median(err):.2f}, 95% within {err[int(len(err) * .95)]:.2f}, worst {err[-1]:.2f} ms")
    return slope


if __name__ == "__main__":
    # self-check: a clock 1% slow reads as 1% slow
    import contextlib, io
    with contextlib.redirect_stdout(io.StringIO()):
        s = report([dict(ms=str(i * 8 * 31.31), tick=str(i * 8), kind="W", bug="0", speed="4") for i in range(50)])
    assert abs(s / 31 - 1.01) < 1e-6
    report(list(csv.DictReader(open(sys.argv[1]))))
