#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
hs: stage B of the oracle, whether the 3-D effect keeps a state of its own.
Independent noise on L and R plays through register programs that all end
at the same settings (s3dvec.py's hs vector, HS_STD), and each segment's
2x2 transfer function, from L and R in to L and R out, is put in M and S
terms and compared with the baseline segments', where the program was the
standard writes alone.

Usage:
  hs.py TAKE.wav VECTORDIR [PLOT.png]

Notes:

H = Syx Sxx^-1 is the Wiener (H1) estimate for two inputs, from Welch's
cross-spectra over the segment after its HS_SKIP_S, and the multiple
coherence of each output is the part of its power that the two inputs
explain linearly. A program that leaves a state the registers don't show
moves a segment's H away from the baseline's spread at the same settings;
a time-varying or randomized network drops its coherence.
"""
import json
import os
import sys

import numpy as np
from scipy import signal

WT = os.environ.get(
    "S3D_TOOLS", os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, WT)
import s3dfit  # noqa: E402

RATE = 48000
NPERSEG = 4096
BAND = (100.0, 8000.0)
T = np.array([[0.5, 0.5], [0.5, -0.5]])     # (L, R) -> (M, S)


def segment_h(x, y):
    """the 2x2 H, in M and S terms, and each output's multiple coherence"""
    xm, ym = x @ T.T, y @ T.T
    f, _ = signal.csd(xm[:, 0], xm[:, 0], RATE, nperseg=NPERSEG)
    nf = len(f)
    sxx = np.zeros((nf, 2, 2), complex)
    syx = np.zeros((nf, 2, 2), complex)
    syy = np.zeros((nf, 2))
    for i in range(2):
        for j in range(2):
            # csd(a, b) is E[conj(A) B]: Sxx[i, j] = E[X_i X_j*]
            sxx[:, i, j] = signal.csd(xm[:, j], xm[:, i], RATE,
                                      nperseg=NPERSEG)[1]
            syx[:, i, j] = signal.csd(xm[:, j], ym[:, i], RATE,
                                      nperseg=NPERSEG)[1]
        syy[:, i] = signal.welch(ym[:, i], RATE, nperseg=NPERSEG)[1]
    inv = np.linalg.inv(sxx)
    h = syx @ inv
    coh = np.zeros((nf, 2))
    for i in range(2):
        a = syx[:, i, :]
        coh[:, i] = np.real(np.einsum("fi,fij,fj->f", a, inv,
                                      np.conj(a))) / syy[:, i]
    return f, h, coh


def main(take, vecdir, plot=None):
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "hs.wav"))
    info = json.load(open(os.path.join(vecdir, "hs.json")))
    _r, rec = s3dfit.read_wav(take)
    y, al = s3dfit.align(rec, info, RATE)
    print("aligned: start %.2f, clock ratio %.8f, markers %.2f %.2f" %
          (al["start"], al["rho"], *al["strength"]))
    skip = int(info["skip_s"] * RATE)
    res = []
    for at, n, fam, writes in info["segments"]:
        f, h, coh = segment_h(x[at + skip:at + n], y[at + skip:at + n])
        res.append((fam, writes, h, coh))
    band = (f >= BAND[0]) & (f <= BAND[1])
    peak = (f >= 300.0) & (f <= 700.0)
    base = np.array([r[2] for r in res if r[0] == "base"])
    hb = base.mean(axis=0)
    # each entry's spread over the baseline segments, bin by bin
    var = np.mean(np.abs(base - hb) ** 2, axis=0) * len(base) / (len(base) - 1)
    names = (("MM", 0, 0), ("SS", 1, 1), ("S<-M", 1, 0), ("M<-S", 0, 1))
    print("baseline, %d segments; levels in the band against MM: S<-M"
          " %.1f dB, M<-S %.1f dB" % (
              len(base),
              *(20 * np.log10(np.max(np.abs(hb[band, i, j]) /
                                     np.abs(hb[band, 0, 0])))
                for i, j in ((1, 0), (0, 1)))))
    print("coherence in the band, baseline: M %.5f, S %.5f (least)" %
          (base_coh(res, band, 0), base_coh(res, band, 1)))
    print("\nZ: the mean over 100 Hz to 8 kHz of |H - H_base|^2 over the"
          " baseline's variance, near 1 for a baseline segment")
    print("seg family   Z MM   Z SS  Z S<-M  Z M<-S  SS dB 300-700"
          "  coh S    program")
    zs, flagged = [], 0
    for k, (fam, writes, h, coh) in enumerate(res):
        z = [np.mean(np.abs(h[band, i, j] - hb[band, i, j]) ** 2 /
                     var[band, i, j]) for _n, i, j in names]
        db = np.mean(20 * np.log10(np.abs(h[peak, 1, 1] / hb[peak, 1, 1])))
        zs.append((fam, z, db))
        odd = max(z) > 3.0
        flagged += odd
        print("%3d %-7s %6.2f %6.2f %7.2f %7.2f  %+8.3f  %.5f %s %s" %
              (k, fam, *z, db, coh[band, 1].min(), "<<" if odd else "  ",
               writes[:60]))
    for fam in ("base", "rand", "single", "reset", "order"):
        zz = [max(z[1]) for z in zs if z[0] == fam]
        if zz:
            print("%-7s %3d segments, largest Z: median %.2f, worst %.2f" %
                  (fam, len(zz), np.median(zz), max(zz)))
    print("%d of %d segments with a Z over 3" % (flagged, len(res)))
    if plot:
        draw(plot, f, res, hb, band)


def base_coh(res, band, k):
    return min(r[3][band, k].min() for r in res if r[0] == "base")


def draw(path, f, res, hb, band):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(2, 1, figsize=(10, 8), sharex=True)
    colors = {"base": "#444444", "rand": "#1f77b4", "single": "#2ca02c",
              "reset": "#d62728", "order": "#9467bd"}
    for fam, _w, h, _c in res:
        d = h[:, 1, 1] / hb[:, 1, 1]
        ax[0].semilogx(f[1:], 20 * np.log10(np.abs(d[1:])),
                       color=colors[fam], lw=0.6, alpha=0.6)
        ax[1].semilogx(f[1:], np.degrees(np.angle(d[1:])),
                       color=colors[fam], lw=0.6, alpha=0.6)
    for fam, c in colors.items():
        ax[0].plot([], [], color=c, label=fam)
    ax[0].legend()
    ax[0].set_ylabel("SS against the baseline, dB")
    ax[1].set_ylabel("degrees")
    ax[1].set_xlabel("Hz")
    ax[0].set_xlim(40, 16000)
    fig.savefig(path, dpi=110)


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    main(*sys.argv[1:])
