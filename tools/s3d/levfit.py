#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
levfit: what levels.py's table holds. Each level's added response e_v(f)
is tried as g_v E(f) + L(f): one response scaled by the attenuator plus a
part that the level doesn't move. Differences between levels cancel L, so
D_v(f) = (e_v - e_00) / (e_3F - e_00) is flat in f where the model holds,
and its value is the attenuator's gain at v against 3Fh, less 00h's. The
SVD of the table, less its mean over the levels, counts the level-dependent
shapes.

Usage:
  levfit.py LEVELS.npz
"""
import sys

import numpy as np

SECTIONS = np.array([0.186, 0.386, 0.784, 1.509, 2.978, 5.969, 11.932,
                     24.449])
FZ = [125, 250, 450, 1000, 2000, 4000, 8000, 12000, 15000]


def gain_db(c):
    bits = (int(c) >> np.arange(8)) & 1
    return -np.sum((1 - bits) * SECTIONS)


def report(f, e, lv, label):
    print("== %s" % label)
    band = (f >= 60) & (f <= 16000)
    idx = [np.argmin(np.abs(f - q)) for q in FZ]
    top = np.where(lv == 0x3F)[0][0]
    bot = np.where(lv == 0x00)[0][0]
    d = (e - e[bot]) / (e[top] - e[bot])
    print("D_v at the frequencies, dB (deg), against the sections' gain")
    print("  52h  sections  " + " ".join("%13d" % q for q in FZ))
    for k, v in enumerate(lv):
        if v % 4 != 3 and v not in (0x20, 0x1F, 0x01):
            continue
        g = gain_db(4 * v) - gain_db(0xFC)
        print("  %02X  %7.2f  " % (v, g) + " ".join(
            "%6.2f(%+5.1f)" % (20 * np.log10(abs(d[k, i]) + 1e-12),
                               np.degrees(np.angle(d[k, i]))) for i in idx))
    # the flatness of D_v over 100 Hz-4 kHz, where the effect is strong
    mid = (f >= 100) & (f <= 4000)
    print("D_v's spread over 100 Hz-4 kHz, dB rms about its median:")
    spread = []
    for k, v in enumerate(lv):
        x = 20 * np.log10(np.abs(d[k, mid]) + 1e-12)
        spread.append((v, np.sqrt(np.mean((x - np.median(x)) ** 2)),
                       np.median(x)))
    for v, s, m in spread:
        if v % 8 == 7 or v in (0x20, 0x1F, 0x01):
            print("  %02X  %.3f dB rms, median %+.2f dB" % (v, s, m))
    # the SVD over levels in the band
    x = e[:, band]
    sv = np.linalg.svd(x - x.mean(axis=0), compute_uv=False)
    print("singular values of the table less its mean, dB under the first:",
          " ".join("%.1f" % (20 * np.log10(s / sv[0])) for s in sv[1:6]))
    # L: e_v - g_v E with E from the top two levels' difference
    g = np.array([10 ** ((gain_db(4 * v) - gain_db(0xFC)) / 20) for v in lv])
    gt, gb = g[top], g[bot]
    big_e = (e[top] - e[bot]) / (gt - gb)
    big_l = e[bot] - gb * big_e
    print("L (the level-free part) and E (at 3Fh), dB re the dry path:")
    for i in idx:
        print("  %6.0f Hz  L %6.1f dB (%+5.0f deg)   E %6.1f dB (%+5.0f deg)"
              % (f[i], 20 * np.log10(abs(big_l[i]) + 1e-12),
                 np.degrees(np.angle(big_l[i])),
                 20 * np.log10(abs(big_e[i]) + 1e-12),
                 np.degrees(np.angle(big_e[i]))))
    pred = g[:, None] * big_e[None, :] + big_l[None, :]
    err = np.abs(e - pred) / np.abs(e[top])
    print("|e_v - (g_v E + L)| / |e_3F|, dB, worst over the levels:")
    print("  " + " ".join("%6.0f:%6.1f" % (f[i], 20 * np.log10(
        err[:, i].max() + 1e-12)) for i in idx))
    return big_e, big_l


def main(path):
    t = np.load(path)
    f = t["f"]
    for mode, label in (("n", "normal mode, S->S added"),
                        ("m", "mono mode, M->S")):
        report(f, t[mode], t[mode + "_levels"], label)


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
