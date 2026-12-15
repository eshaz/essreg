#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
ms: the mono mode (50h bit 1) against the effect's own path, from noise
on L and R (s3dvec.py's ms vector). With the effect on, S out = S + E(S),
so E = H_SS(on) - H_SS(off); in the mono mode the path from M into S is
P = H_SM(mono). If the mode only feeds M to the same band-pass, P / E is
flat; WO 98/54927's mono path adds a third-order all-pass on the sum, which
would turn P / E's phase by up to 540 degrees.

Usage:
  ms.py TAKE.wav VECTORDIR [PLOT.png]
"""
import json
import os
import sys

import numpy as np
from scipy.optimize import least_squares

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hs  # noqa: E402
from hs import RATE, s3dfit  # noqa: E402

FIT = (80.0, 10000.0)


def allpass_phase(f, corners):
    """the phase of first-order all-pass sections, (a - s)/(a + s)"""
    return -2 * sum(np.arctan(f / a) for a in corners)


def fit_allpass(f, ratio, w, k):
    """P / E as gain, delay and k first-order all-pass sections"""
    ph = np.unwrap(np.angle(ratio))

    def resid(p):
        g, tau, *ln_a = p
        ph_model = allpass_phase(f, np.exp(ln_a)) - 2 * np.pi * f * tau
        model = np.log(abs(g)) + 1j * ph_model
        model_ph = np.imag(model)
        # the phase up to a whole number of turns, weighted
        d = np.angle(np.exp(1j * (ph - model_ph)))
        dm = np.log(np.abs(ratio)) - np.real(model)
        return np.concatenate([w * d, w * dm])

    best = None
    for start in ([200.0] * k, [500.0] * k, [2000.0] * k,
                  list(np.geomspace(150, 5000, k)) if k else []):
        p0 = [np.median(np.abs(ratio)), 0.0] + list(np.log(start))
        r = least_squares(resid, p0)
        if best is None or r.cost < best.cost:
            best = r
    return best


def main(take, vecdir, plot=None):
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "ms.wav"))
    info = json.load(open(os.path.join(vecdir, "ms.json")))
    _r, rec = s3dfit.read_wav(take)
    y, al = s3dfit.align(rec, info, RATE)
    print("aligned: start %.2f, clock ratio %.8f" % (al["start"], al["rho"]))
    skip = int(info["skip_s"] * RATE)
    h, coh = {}, {}
    for at, n, name, _w in info["segments"]:
        f, h[name], coh[name] = hs.segment_h(x[at + skip:at + n],
                                             y[at + skip:at + n])
    band = (f >= FIT[0]) & (f <= FIT[1])
    fb = f[band]
    print("\ncondition  |MM| dB  |SS| dB at 450 Hz  |S<-M| dB at 450 Hz"
          "  coh S least")
    i450 = np.argmin(np.abs(f - 450))
    for name in h:
        hh = h[name]
        print("%-9s %7.2f %10.2f %18.2f %14.5f" % (
            name, 20 * np.log10(np.abs(hh[i450, 0, 0])),
            20 * np.log10(np.abs(hh[i450, 1, 1])),
            20 * np.log10(np.abs(hh[i450, 1, 0]) + 1e-12),
            coh[name][band, 1].min()))
    off = (h["off"] + h["off2"]) / 2
    out = {}
    for lvl, on, mono in (("3Fh", "on", "mono"), ("20h", "on20", "mono20")):
        e = h[on][:, 1, 1] - off[:, 1, 1]
        # the mono path less the chain's own leak from M into S
        p = h[mono][:, 1, 0] - off[:, 1, 0]
        ratio = p[band] / e[band]
        w = np.sqrt(np.clip(coh[mono][band, 1], 0, 1))
        print("\n%s: P/E at 100, 450, 1000, 3000 Hz: %s" % (lvl, "  ".join(
            "%.2f dB %+.1f deg" % (20 * np.log10(abs(ratio[np.argmin(
                np.abs(fb - fq))])), np.degrees(np.angle(ratio[np.argmin(
                    np.abs(fb - fq))]))) for fq in (100, 450, 1000, 3000))))
        for k in range(4):
            r = fit_allpass(fb, ratio, w, k)
            g, tau, *ln_a = r.x
            print("  %d all-pass sections: rms error %.3f, gain %.3f, delay"
                  " %.1f us, corners %s Hz" % (
                      k, np.sqrt(np.mean(r.fun ** 2)), abs(g), tau * 1e6,
                      ", ".join("%.0f" % a for a in np.exp(ln_a)) or "-"))
        out[lvl] = (e, p)
    if plot:
        draw(plot, f, band, out)


def draw(path, f, band, out):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(2, 1, figsize=(10, 8), sharex=True)
    for lvl, (e, p) in out.items():
        r = p[band] / e[band]
        ax[0].semilogx(f[band], 20 * np.log10(np.abs(r)), label=lvl)
        ax[1].semilogx(f[band], np.degrees(np.unwrap(np.angle(r))),
                       label=lvl)
    ax[0].set_ylabel("mono path over the effect's path, dB")
    ax[1].set_ylabel("degrees")
    ax[1].set_xlabel("Hz")
    ax[0].legend()
    fig.savefig(path, dpi=110)


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    main(*sys.argv[1:])
