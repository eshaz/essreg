#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
m1: what 5Eh shows in 5Ch's mode 01 while tones and noise play at known
levels (s3dvec.py's m1 vector, read in bursts by s3doracle.py's m1 query).

Usage:
  m1.py TAKE.log PROBE.log VECTORDIR

Notes:

Both logs keep CLOCK_MONOTONIC times: the take's S p lines give the frame
of the vector being played at a time, and the probe's H line its start,
so each reading of 5Eh lands on the step that was playing.
"""
import json
import os
import sys

import numpy as np


def played(logpath):
    st = []
    for line in open(logpath):
        w = line.split()
        if w[:2] == ["S", "p"] and int(w[2]):
            st.append((int(w[2]), int(w[3]) - int(w[4])))
    st = np.array(st, float)
    return lambda t: np.interp(t, st[:, 0], st[:, 1])


def readings(probe):
    t0, out = None, []
    for line in open(probe):
        w = line.split()
        if w and w[0] == "H":
            sec, nsec = w[-1].split(".")
            t0 = int(sec) * 10 ** 9 + int(nsec)
        elif w and w[0] == "C" and w[2] == "5E":
            out.append((t0 + int(w[1]) * 1000, int(w[3], 16)))
    return out


def main(take, probe, vecdir):
    info = json.load(open(os.path.join(vecdir, "m1.json")))
    frame_at = played(take)
    rd = readings(probe)
    fr = frame_at(np.array([r[0] for r in rd], float))
    val = np.array([r[1] for r in rd])
    skip = int(info["skip_s"] * 48000)
    print("step                       n   mean    sd  median   p5  p95"
          "  most common")
    for at, n, name in info["segments"]:
        k = (fr >= at + skip) & (fr < at + n)
        v = val[k]
        if not len(v):
            print("%-24s   -" % name)
            continue
        common = np.bincount(v, minlength=256).argsort()[::-1][:4]
        print("%-24s %5d %6.1f %5.1f %6.0f %4.0f %4.0f  %s" % (
            name, len(v), v.mean(), v.std(), np.median(v),
            np.percentile(v, 5), np.percentile(v, 95),
            " ".join("%02X" % c for c in common)))


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
