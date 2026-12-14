#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
m1deep: the readings of 5Ch's mode 01 in detail, for chosen steps of the m1
vector: every value's share, the times between changes (whether they keep
to the 22049.4 Hz clock), and the readings against the tone that played,
with a sine of the step's frequency fitted to them in each half of the
clock's cycle in turn (if the converter takes two inputs by turns, the
halves differ).

Usage:
  m1deep.py TAKE.log PROBE.log VECTORDIR [STEP...]
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import m1  # noqa: E402

CLOCK = 22049.4


def main(take, probe, vecdir, *steps):
    info = json.load(open(os.path.join(vecdir, "m1.json")))
    frame_at = m1.played(take)
    rd = m1.readings(probe)
    t = np.array([r[0] for r in rd], float)
    fr = frame_at(t)
    val = np.array([r[1] for r in rd])
    skip = int(info["skip_s"] * 48000)
    want = steps or ("nolim - 0 None", "nolim S 1000.0 -20",
                     "nolim M 1000.0 -20", "nolim S 400.0 -20")
    seen = set()
    for at, n, name in info["segments"]:
        if name not in want or name in seen:
            continue
        seen.add(name)
        k = (fr >= at + skip) & (fr < at + n)
        tv, v = t[k], val[k]
        print("== %s: %d readings" % (name, len(v)))
        cnt = np.bincount(v, minlength=256) / len(v)
        top = np.argsort(cnt)[::-1]
        print("  values over 1%%: %s" % " ".join(
            "%02X:%.0f%%" % (c, 100 * cnt[c]) for c in top if cnt[c] > 0.01))
        # the times between changes, in clock periods (one burst at a time)
        dt = np.diff(tv) / 1e3            # us
        dt = dt[dt < 1000]
        per = 1e6 / CLOCK
        qs = [5, 25, 50, 75, 95]
        print("  between changes: %s us; in clock periods: %s" % (
            " ".join("%.0f" % q for q in np.percentile(dt, qs)),
            " ".join("%.2f" % q for q in np.percentile(dt / per, qs))))
        # the clock's phase of each reading: whether the values in the two
        # halves of the 22 kHz cycle belong to two inputs
        ph = (tv / 1e3 / per) % 1
        for lo, hi in ((0, 0.5), (0.5, 1)):
            kk = (ph >= lo) & (ph < hi)
            print("  clock phase %.1f-%.1f: mean %.1f sd %.1f" % (
                lo, hi, v[kk].mean(), v[kk].std()))
        f0 = float(name.split()[2])
        if f0:
            # a sine of f0 by least squares on the readings' times
            ts = (tv - tv[0]) / 1e9
            a = np.column_stack([np.cos(2 * np.pi * f0 * ts),
                                 np.sin(2 * np.pi * f0 * ts),
                                 np.ones(len(ts))])
            # bursts are 100 ms apart by 400 ms: fit each burst on its own
            starts = np.nonzero(np.diff(tv) > 50e6)[0] + 1
            amps = []
            for s0, s1 in zip(np.r_[0, starts], np.r_[starts, len(tv)]):
                if s1 - s0 > 50:
                    c, *_ = np.linalg.lstsq(a[s0:s1], v[s0:s1], rcond=None)
                    fit = a[s0:s1] @ c
                    amps.append((np.hypot(c[0], c[1]), c[2],
                                 np.std(v[s0:s1] - fit)))
            if amps:
                am = np.array(amps)
                print("  sine of %.0f Hz: amplitude %.1f counts, centre %.1f,"
                      " what is left %.1f counts rms (%d bursts)" % (
                          f0, am[:, 0].mean(), am[:, 1].mean(),
                          am[:, 2].mean(), len(am)))


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
