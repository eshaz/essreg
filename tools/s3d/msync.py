#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
msync: 5Ch mode 01's readings with the 22 kHz clock, from s3doracle.py's
msync query (5Ch and 5Eh read in turn) while s3dvec.py's mt vector plays:
each reading of 5Eh is split by the clock's state (5Ch bit 7) at the time,
and for each step and state, the values' spread, the step's tone fitted
by least squares, and the strongest frequency of a Lomb-Scargle
periodogram on the readings' own times (a converter that samples slowly
shows the tone at an alias).

Usage:
  msync.py TAKE.log PROBE.log VECTORDIR
"""
import json
import os
import sys

import numpy as np
from scipy.signal import lombscargle

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import m1  # noqa: E402


def readings(probe):
    """(time ns, 5Eh value, clock bit, ns since the clock's last change)"""
    t0, out = None, []
    clk, edge = None, None
    for line in open(probe):
        w = line.split()
        if not w:
            continue
        if w[0] == "H":
            sec, nsec = w[-1].split(".")
            t0 = int(sec) * 10 ** 9 + int(nsec)
        elif w[0] == "C":
            t = t0 + int(w[1]) * 1000
            v = int(w[3], 16)
            if w[2] == "5C":
                if clk is not None and (v >> 7) != clk:
                    edge = t
                clk = v >> 7
            elif w[2] == "5E" and clk is not None and edge is not None:
                out.append((t, v, clk, t - edge))
        elif w[0] == "M":
            clk, edge = None, None         # a new burst
    return out


def main(take, probe, vecdir):
    info = json.load(open(os.path.join(vecdir, "mt.json")))
    frame_at = m1.played(take)
    rd = readings(probe)
    t = np.array([r[0] for r in rd], float)
    v = np.array([r[1] for r in rd], float)
    clk = np.array([r[2] for r in rd])
    since = np.array([r[3] for r in rd], float) / 1e3
    fr = frame_at(t)
    skip = int(info["skip_s"] * 48000)
    print("%d readings with the clock" % len(rd))
    print("time since the clock's last change, us: %s" % " ".join(
        "%.0f" % q for q in np.percentile(since, [5, 25, 50, 75, 95])))
    freqs = np.linspace(20, 11000, 4000)
    for at, n, name in info["segments"]:
        k = (fr >= at + skip) & (fr < at + n)
        f0 = float(name.split()[1])
        print("== %s" % name)
        for c in (0, 1):
            kk = k & (clk == c)
            vv, tt = v[kk], (t[kk] - t[kk][0]) / 1e9 if kk.any() else None
            if len(vv) < 20:
                print("  clock %d: %d readings" % (c, len(vv)))
                continue
            top = np.argsort(np.bincount(vv.astype(int),
                                         minlength=256))[::-1][:4]
            line = "  clock %d: %5d readings, mean %6.1f sd %5.1f, most %s" % (
                c, len(vv), vv.mean(), vv.std(),
                " ".join("%02X" % x for x in top))
            if f0:
                a = np.column_stack([np.cos(2 * np.pi * f0 * tt),
                                     np.sin(2 * np.pi * f0 * tt),
                                     np.ones(len(tt))])
                cf, *_ = np.linalg.lstsq(a, vv, rcond=None)
                line += "; sine of %.0f Hz %.1f counts" % (
                    f0, np.hypot(cf[0], cf[1]))
            p = lombscargle(tt, vv - vv.mean(), 2 * np.pi * freqs,
                            normalize=True)
            i = int(np.argmax(p))
            line += "; strongest %.0f Hz (%.2f)" % (freqs[i], p[i])
            print(line)


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
