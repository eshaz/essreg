#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
lv: where the 3-D effect's paths clip, from s3dvec.py's lv vector (a
450 Hz tone stepped up 2 dB at a time on S at 3Fh, on S at 20h, and on M).

Usage:
  lv.py TAKE.wav VECTORDIR

Notes:

Each step's output on the tone's own route (S out for S, M out for M)
gives the fundamental's gain against the step's input and the harmonics
2 to 5 against the fundamental, from a Hann-windowed FFT over the step
less its first 0.2 s. A path that clips in front of the attenuator keeps
its clip level as 52h moves; one that clips behind it moves with 52h.
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
from hs import s3dfit  # noqa: E402

RATE = 48000


def tone_db(v, f0):
    """the amplitude of f0 and its harmonics, dBFS, from a windowed FFT"""
    n = len(v)
    w = np.hanning(n)
    spec = np.abs(np.fft.rfft(v * w)) * 2 / np.sum(w)
    f = np.fft.rfftfreq(n, 1.0 / RATE)
    out = []
    for k in range(1, 6):
        i = np.argmin(np.abs(f - k * f0))
        out.append(20 * np.log10(np.max(spec[i - 2:i + 3]) + 1e-12))
    return out


def main(take, vecdir):
    info = json.load(open(os.path.join(vecdir, "lv.json")))
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "lv.wav"))
    _r, rec = s3dfit.read_wav(take)
    y, al = s3dfit.align(rec, info, RATE)
    skip = int(info["skip_s"] * RATE)
    f0 = info["tone_hz"]
    print("route 52h  in dBFS   gain dB  H2    H3    H4    H5 (dB under"
          " the fundamental)")
    first = {}
    for at, n, name in info["segments"]:
        route, r52, lvl = name.split()
        sl = slice(at + skip, at + n)
        if route == "S":
            xi = (x[sl, 0] - x[sl, 1]) / 2
            yo = (y[sl, 0] - y[sl, 1]) / 2
        else:
            xi = (x[sl, 0] + x[sl, 1]) / 2
            yo = (y[sl, 0] + y[sl, 1]) / 2
        a_in = tone_db(xi, f0)[0]
        h = tone_db(yo, f0)
        gain = h[0] - a_in
        key = (route, r52)
        first.setdefault(key, gain)
        print("%-5s %s  %6s  %7.2f %5.1f %5.1f %5.1f %5.1f   %+.2f" % (
            route, r52, lvl, gain, *[v - h[0] for v in h[1:]],
            gain - first[key]))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
