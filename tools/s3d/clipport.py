#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
clipport: the S path's clip from the processor's own output, read through
5Eh's port (s3doracle.py's clipport query) while s3dvec.py's cl steps a
450 Hz S tone through it: each sample of the port's S against what the
emulation's linear processor gives at its time, step by step, for the
clip's curve and its asymmetry.

Usage:
  clipport.py TAKE.log PROBE.log VECTORDIR

Notes:

The port's words are the output inverted, 24 us late and 0.63 of full
scale (s3demu.port); the linear prediction is s3demu.Emu2 on the vector,
taken through the same port model, and fitted to the step's samples by a
gain and a small time shift at the lowest level, where nothing clips.
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import m1  # noqa: E402
import s3demu  # noqa: E402
import tap  # noqa: E402
from hs import s3dfit  # noqa: E402


def main(take, probe, vecdir):
    info = json.load(open(os.path.join(vecdir, "cl.json")))
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "cl.wav"))
    ev = []
    for line in open(os.path.join(vecdir, "cl.sched")):
        w = line.split()
        if len(w) == 3 and w[1] == "reg":
            r, v = w[2].split("=")
            ev.append((int(w[0]), int(r, 16), int(v, 16)))
    emu = s3demu.Emu2()
    y = emu.run(x, ev)
    pw = s3demu.port(y)
    lin_s = (pw[:, 0] - pw[:, 1]) / 2
    frame_at = m1.played(take)
    sm = tap.samples(probe)
    t = np.array([s[0] for s in sm], float)
    fr = frame_at(t)
    out_s = (np.array([s[1] for s in sm], float) -
             np.array([s[2] for s in sm], float)) / 2
    skip = int(info["skip_s"] * 48000)
    gain = None
    print("level   n     ideal peak   +peak   -peak   compression +/- dB")
    for at, n, name in info["segments"]:
        k = (fr >= at + skip) & (fr < at + n)
        if k.sum() < 100:
            continue
        ideal = np.interp(fr[k], np.arange(len(lin_s)), lin_s)
        o = out_s[k] - np.median(out_s[k])
        if gain is None:
            gain = np.dot(ideal, o) / np.dot(ideal, ideal)
        ideal = ideal * gain
        pk = np.max(np.abs(ideal))
        hi = np.percentile(o, 99.5)
        lo = np.percentile(o, 0.5)
        ihi = np.percentile(ideal, 99.5)
        ilo = np.percentile(ideal, 0.5)
        print("%-6s %5d  %8.0f  %8.0f %8.0f   %+6.2f %+6.2f" % (
            name.split()[1], k.sum(), pk, hi, lo,
            20 * np.log10(hi / ihi), 20 * np.log10(lo / ilo)))


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
