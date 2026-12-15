#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
tap: the processor's own response, from 5Eh's port read as a tap on its
output (s3doracle.py's tap query) while s3dvec.py's ms plays, without the
line out and the VX: for each condition, an FIR from the vector's L and R
to each word, fitted by least squares on the samples' times.

Usage:
  tap.py TAKE.log PROBE.log VECTORDIR [VXTAKE.wav]

Notes:

Each stereo sample is a read of 5Ch (the sync) and four of 5Eh: L low,
L high, R low, R high; its time is the second read's, put on the vector's
frames by the take's S p lines. The input at a fractional frame is
interpolated linearly, good to a few kilohertz; the FIR's taps run from
-32 to +95 frames, which takes in the DAC's delay. The responses are
given in M and S terms at a few frequencies, next to the VX's (with the
chain of the effect-off stretches divided out) when its take is given.
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hs  # noqa: E402
import m1  # noqa: E402
from hs import s3dfit  # noqa: E402

RATE = 48000
TAPS = np.arange(-32, 96)
FREQS = (100, 250, 450, 1000, 2000, 4000)
T = np.array([[0.5, 0.5], [0.5, -0.5]])
TI = np.linalg.inv(T)


def samples(probe):
    t0, out, rows = None, [], []
    for line in open(probe):
        w = line.split()
        if not w:
            continue
        if w[0] == "H":
            sec, nsec = w[-1].split(".")
            t0 = int(sec) * 10 ** 9 + int(nsec)
        elif w[0] == "R":
            rows.append((t0 + int(w[1]) * 1000, w[2], int(w[3], 16)))
    i = 0
    while i + 4 < len(rows):
        if rows[i][1] == "5C" and all(r[1] == "5E" for r in rows[i + 1:i + 5]):
            b = [r[2] for r in rows[i + 1:i + 5]]
            out.append((rows[i + 2][0], b[1] * 256 + b[0] - 32768,
                        b[3] * 256 + b[2] - 32768))
            i += 5
        else:
            i += 1
    return out


def fir_response(h):
    """the FIR's response at FREQS, with its taps' frame offsets"""
    f = np.array(FREQS, float)
    return np.exp(-2j * np.pi * np.outer(f, TAPS) / RATE) @ h


def main(take, probe, vecdir, vxtake=None):
    info = json.load(open(os.path.join(vecdir, "ms.json")))
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "ms.wav"))
    frame_at = m1.played(take)
    sm = samples(probe)
    t = np.array([s[0] for s in sm], float)
    wl = np.array([s[1] for s in sm], float)
    wr = np.array([s[2] for s in sm], float)
    fr = frame_at(t)
    print("%d stereo samples" % len(sm))
    vx = None
    if vxtake:
        _r, rec = s3dfit.read_wav(vxtake)
        y, _al = s3dfit.align(rec, info, RATE)
        vx = {}
        skip = int(info["skip_s"] * RATE)
        for at, n, name, _w in info["segments"]:
            f, hm, _c = hs.segment_h(x[at + skip:at + n], y[at + skip:at + n])
            vx[name] = (f, hm)
    skip = int(info["skip_s"] * RATE)
    tap = {}
    for at, n, name, _w in info["segments"]:
        k = (fr >= at + skip) & (fr < at + n)
        if k.sum() < 2000:
            continue
        fk = fr[k]
        cols = []
        for ch in (0, 1):
            for j in TAPS:
                cols.append(np.interp(fk - j, np.arange(len(x)), x[:, ch]))
        a = np.column_stack(cols + [np.ones(len(fk))])
        hl, *_ = np.linalg.lstsq(a, wl[k], rcond=None)
        hr, *_ = np.linalg.lstsq(a, wr[k], rcond=None)
        nt = len(TAPS)
        # out L/R from in L/R at FREQS, then in M/S terms
        hlr = np.zeros((len(FREQS), 2, 2), complex)
        hlr[:, 0, 0], hlr[:, 0, 1] = fir_response(hl[:nt]), \
            fir_response(hl[nt:2 * nt])
        hlr[:, 1, 0], hlr[:, 1, 1] = fir_response(hr[:nt]), \
            fir_response(hr[nt:2 * nt])
        tap[name] = T @ hlr @ TI
        res = np.std(wl[k] - a @ hl) / np.std(wl[k])
        print("%-7s %6d samples, what the fit leaves of L: %.1f dB" % (
            name, k.sum(), 20 * np.log10(res)))
    # the word's scale: the effect-off stretches' MM at 1 kHz
    ref = np.mean([abs(tap[c][FREQS.index(1000), 0, 0])
                   for c in ("off", "off2") if c in tap])
    print("\nthe tap, relative to the effect off's MM at 1 kHz; dB (deg)"
          "%s" % ("; the VX the same way after it" if vx else ""))
    print("cond     term  " + "".join("%14d" % f for f in FREQS))
    vref = None
    if vx:
        f0, h0 = vx["off"]
        vref = abs(h0[np.argmin(np.abs(f0 - 1000)), 0, 0])
    for name, h in tap.items():
        for nm, i, j in (("MM", 0, 0), ("SS", 1, 1), ("S<-M", 1, 0)):
            row = "".join("  %6.1f(%4.0f)" % (
                20 * np.log10(abs(v) / ref + 1e-9), np.degrees(np.angle(v)))
                for v in h[:, i, j])
            print("%-7s  %-5s %s" % (name, nm, row))
            if vx and name in vx:
                f0, hm = vx[name]
                idx = [np.argmin(np.abs(f0 - q)) for q in FREQS]
                print("%-7s  %-5s %s" % ("  VX", nm, "".join(
                    "  %6.1f(%4.0f)" % (20 * np.log10(abs(v) / vref + 1e-9),
                                        np.degrees(np.angle(v)))
                    for v in hm[idx, i, j])))


if __name__ == "__main__":
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    main(*sys.argv[1:])
