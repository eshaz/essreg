#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
levcas: the attenuator as a cascade of switched sections, fitted bin by
bin to levels.py's table. At counter 4v the sections of the bits of v that
are 0 are in, so each level's added response is

  e_v(f) = L(f) + E(f) exp(sum_k off_k(v) lambda_k(f))

with lambda_k the complex log gain of section k (counter bits 2-7, 52h's
bits 0-5), E the effect at 3Fh and L the part no level moves. The fit's
residual says whether a cascade of fixed sections holds; lambda_k's shape
over frequency says what each section is.

Usage:
  levcas.py LEVELS.npz [OUT.npz]
"""
import sys

import numpy as np
from scipy.optimize import least_squares

SECTIONS = np.array([0.186, 0.386, 0.784, 1.509, 2.978, 5.969, 11.932,
                     24.449])
FZ = [60, 125, 250, 450, 1000, 2000, 4000, 8000, 12000, 15000, 18000]
BAND = (40.0, 20000.0)
LN = np.log(10) / 20


def offbits(levels):
    """off_k for counter bits 2-7: 1 where 52h's bit k-2 is 0"""
    return np.array([[1 - ((v >> b) & 1) for b in range(6)] for v in levels],
                    float)


def model(p, off):
    lam = p[4:10] + 1j * p[10:16]
    return (p[0] + 1j * p[1]) + (p[2] + 1j * p[3]) * np.exp(off @ lam)


def fit_bin(e, off, p0):
    def res(p):
        d = model(p, off) - e
        return np.concatenate([d.real, d.imag])
    r = least_squares(res, p0, method="lm", xtol=1e-12, ftol=1e-12)
    return r.x, np.sqrt(np.mean(np.abs(model(r.x, off) - e) ** 2))


def fit(f, e, lv):
    off = offbits(lv)
    sel = np.where((f >= BAND[0]) & (f <= BAND[1]))[0]
    start = sel[np.argmin(np.abs(f[sel] - 450.0))]
    top = np.where(lv == 0x3F)[0][0]
    bot = np.where(lv == 0x00)[0][0]
    g00 = np.exp(-LN * SECTIONS[2:].sum())
    lam0 = -LN * SECTIONS[2:]

    def first(i):
        lo = (e[bot, i] - g00 * e[top, i]) / (1 - g00)
        big = e[top, i] - lo
        return np.concatenate([[lo.real, lo.imag, big.real, big.imag],
                               lam0, np.zeros(6)])
    out = {}
    for order in (sel[sel >= start], sel[sel < start][::-1]):
        p = None
        for i in order:
            p0 = first(i) if p is None else p
            p, rms = fit_bin(e[:, i], off, p0)
            # a fresh start where the carried one did worse
            p2, rms2 = fit_bin(e[:, i], off, first(i))
            if rms2 < rms:
                p, rms = p2, rms2
            out[i] = (p, rms)
    idx = np.array(sorted(out))
    par = np.array([out[i][0] for i in idx])
    rms = np.array([out[i][1] for i in idx])
    return idx, par, rms


def show(f, e, lv, label):
    print("== %s" % label)
    idx, par, rms = fit(f, e, lv)
    ff = f[idx]
    top = np.where(lv == 0x3F)[0][0]
    rel = rms / np.abs(e[top, idx])
    at = [np.argmin(np.abs(ff - q)) for q in FZ]
    print("section   " + " ".join("%13.0f" % ff[a] for a in at))
    for k in range(6):
        lam = par[:, 4 + k] + 1j * par[:, 10 + k]
        print("  %d %5.2f " % (k + 2, SECTIONS[k + 2]) + " ".join(
            "%6.2f(%+5.1f)" % (-lam[a].real / LN, np.degrees(lam[a].imag))
            for a in at))
    lo = par[:, 0] + 1j * par[:, 1]
    big = par[:, 2] + 1j * par[:, 3]
    print("  L       " + " ".join(
        "%6.1f(%+5.0f)" % (20 * np.log10(abs(lo[a]) + 1e-12),
                           np.degrees(np.angle(lo[a]))) for a in at))
    print("  E       " + " ".join(
        "%6.1f(%+5.0f)" % (20 * np.log10(abs(big[a]) + 1e-12),
                           np.degrees(np.angle(big[a]))) for a in at))
    print("  resid   " + " ".join(
        "%13.1f" % (20 * np.log10(rel[a] + 1e-12)) for a in at))
    print("  residual over |e_3F|, dB: median %.1f, 100 Hz-4 kHz %.1f,"
          " 4-16 kHz %.1f" % (
              20 * np.log10(np.median(rel)),
              20 * np.log10(np.median(rel[(ff >= 100) & (ff <= 4000)])),
              20 * np.log10(np.median(rel[(ff >= 4000) & (ff <= 16000)]))))
    return idx, par, rms


def routing(t):
    """the M path's response with the effect on, against off"""
    names = list(t["names"])
    h = t["h"]
    f = t["f"]
    off = np.mean([h[names.index(k)] for k in ("off", "off2", "off3")],
                  axis=0)
    at = [np.argmin(np.abs(f - q)) for q in FZ]
    print("== the paths against off, dB (deg), mean over the levels"
          " (spread over the levels, dB)")
    for mode, label in (("n", "normal"), ("m", "mono")):
        segs = [names.index(n) for n in names if n[0] == mode]
        for i, j, nm in ((0, 0, "M->M"), (1, 1, "S->S"), (0, 1, "M<-S")):
            if mode == "n" and nm == "S->S":
                continue
            r = h[segs][:, :, i, j] / off[None, :, i, j] if nm != "M<-S" \
                else h[segs][:, :, i, j] / off[None, :, 1, 1]
            m = r.mean(axis=0)
            sp = np.std(20 * np.log10(np.abs(r) + 1e-12), axis=0)
            print("  %-6s %-5s " % (label, nm) + " ".join(
                "%5.2f(%+4.0f,%.2f)" % (20 * np.log10(abs(m[a]) + 1e-12),
                                        np.degrees(np.angle(m[a])), sp[a])
                for a in at))
    r = off[:, 1, 1] / off[:, 0, 0]
    print("  off    S/M   " + " ".join(
        "%5.2f(%+4.0f)     " % (20 * np.log10(abs(r[a])),
                                np.degrees(np.angle(r[a]))) for a in at))


def main(path, out=None):
    t = np.load(path)
    f = t["f"]
    routing(t)
    res = {}
    for mode, label in (("n", "normal mode, S->S added"),
                        ("m", "mono mode, M->S")):
        idx, par, rms = show(f, t[mode], t[mode + "_levels"], label)
        res[mode + "_idx"] = idx
        res[mode + "_par"] = par
        res[mode + "_rms"] = rms
    if out:
        np.savez(out, f=f, **res)
        print("saved", out)


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    main(*sys.argv[1:])
