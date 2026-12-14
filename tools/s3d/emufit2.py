#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
emufit2: the effect's structure fitted to the card in L/R terms, from the
ms vector's take (off, on, mono at 3Fh, 20h and 00h): the chain's level
and lag on the right channel before and after the effect, the band-pass
with a high-frequency pole-zero pair, and the mono mode as a general
matrix of the sum and its band-pass.

Usage:
  emufit2.py TAKE.wav VECTORDIR

Notes:

Every response is first divided by the chain's common response, the mean
of L<-L and R<-R with the effect off. The model, with B(x) = g(c) * peak *
HP * LP * LAG * PZ, PZ = (1 + s/wz) / (1 + s/wp):
  before:  L' = L, R' = rb R (rb complex: level and lag)
  normal:  M' = M, S' = S + B(S)
  mono:    M' = kmm M + kmb B(M), S' = ksm M + kss S + ksb B(M)
  after:   L out = L', R out = ra R' (ra complex)
with M = (L' + R')/2, S = (L' - R')/2 and g(c) 1 at 3Fh and g20, g00
fitted at 20h and 00h.
"""
import json
import os
import sys

import numpy as np
from scipy.optimize import least_squares

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hs  # noqa: E402
import s3demu  # noqa: E402
from hs import RATE, s3dfit  # noqa: E402

FIT = (40.0, 16000.0)
T = np.array([[0.5, 0.5], [0.5, -0.5]])
TI = np.linalg.inv(T)
NAMES = ["hp", "lp", "peak", "lag", "fz", "fp", "rb_re", "rb_im", "ra_re",
         "ra_im", "kmm", "kmb", "ksm", "kss", "ksb", "g20", "g00"]
P0 = [368.0, 551.0, 11.0, 4.2e-6, 20000.0, 21000.0, 1.0, 0.0, 1.04, 0.0,
      0.875, -0.4, 0.145, 0.0, -0.72, 0.067, 0.0045]
SCALE = [50, 50, 1, 1e-6, 2000, 2000, 0.01, 0.01, 0.01, 0.01, 0.05, 0.1,
         0.05, 0.01, 0.1, 0.01, 0.001]


def section(ba, f):
    z = np.exp(-2j * np.pi * f / RATE)
    b, a = ba
    return np.polyval(b[::-1], z) / np.polyval(a[::-1], z)


def band(f, p):
    s = 2j * np.pi * f
    pz = (1 + s / (2 * np.pi * p["fz"])) / (1 + s / (2 * np.pi * p["fp"]))
    return (p["peak"] * section(s3demu.first(p["hp"], True), f) *
            section(s3demu.first(p["lp"], False), f) *
            section(s3demu.allpass(p["lag"]), f) * pz)


def response(f, p, mode, g):
    """the model's 2x2 L/R response at f"""
    n = len(f)
    rb = p["rb_re"] + 1j * p["rb_im"]
    ra = p["ra_re"] + 1j * p["ra_im"]
    pre = np.zeros((n, 2, 2), complex)
    pre[:, 0, 0], pre[:, 1, 1] = 1, rb
    post = np.zeros((n, 2, 2), complex)
    post[:, 0, 0], post[:, 1, 1] = 1, ra
    b = g * band(f, p)
    eff = np.zeros((n, 2, 2), complex)       # M/S in -> M/S out
    if mode == "off":
        eff[:, 0, 0] = eff[:, 1, 1] = 1
    elif mode == "on":
        eff[:, 0, 0], eff[:, 1, 1] = 1, 1 + b
    else:
        eff[:, 0, 0] = p["kmm"] + p["kmb"] * b
        eff[:, 1, 0] = p["ksm"] + p["ksb"] * b
        eff[:, 1, 1] = p["kss"]
    return post @ (TI @ eff @ T) @ pre


CONDS = {"off": ("off", 0), "off2": ("off", 0), "on": ("on", 1),
         "on20": ("on", "g20"), "on00": ("on", "g00"), "mono": ("mono", 1),
         "mono20": ("mono", "g20"), "mono00": ("mono", "g00")}


def main(take, vecdir):
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "ms.wav"))
    info = json.load(open(os.path.join(vecdir, "ms.json")))
    _r, rec = s3dfit.read_wav(take)
    y, al = s3dfit.align(rec, info, RATE)
    skip = int(info["skip_s"] * RATE)
    h, coh = {}, {}
    for at, n, name, _w in info["segments"]:
        f, hm, c = hs.segment_h(x[at + skip:at + n], y[at + skip:at + n])
        h[name] = TI @ hm @ T           # L/R out from L/R in
        coh[name] = c
    k = (f >= FIT[0]) & (f <= FIT[1])
    fb = f[k][::2]
    sel = np.nonzero(k)[0][::2]
    common = (h["off"][sel, 0, 0] + h["off"][sel, 1, 1] +
              h["off2"][sel, 0, 0] + h["off2"][sel, 1, 1]) / 4
    got = {c: h[c][sel] / common[:, None, None] for c in CONDS}
    w = {c: np.sqrt(np.clip(coh[c][sel].min(axis=1), 0, 1)) for c in CONDS}

    def unpack(v):
        return dict(zip(NAMES, v))

    def resid(v):
        p = unpack(v)
        out = []
        for c, (mode, gk) in CONDS.items():
            g = gk if isinstance(gk, int) else p[gk]
            d = (got[c] - response(fb, p, mode, g)) * w[c][:, None, None]
            out += [d.real.ravel(), d.imag.ravel()]
        return np.concatenate(out)

    r = least_squares(resid, P0, x_scale=SCALE, max_nfev=4000)
    p = unpack(r.x)
    print("fitted:")
    for nm in NAMES:
        print("  %-6s %12.6g" % (nm, p[nm]))
    print("  the right channel: before %.2f dB %.2f us, after %.2f dB %.2f us"
          % (20 * np.log10(abs(p["rb_re"] + 1j * p["rb_im"])),
             -np.angle(p["rb_re"] + 1j * p["rb_im"]) / (2 * np.pi * 1000)
             * 1e6,
             20 * np.log10(abs(p["ra_re"] + 1j * p["ra_im"])),
             -np.angle(p["ra_re"] + 1j * p["ra_im"]) / (2 * np.pi * 1000)
             * 1e6))
    print("  20h and 00h against 3Fh: %.2f and %.2f dB" %
          (20 * np.log10(abs(p["g20"])), 20 * np.log10(abs(p["g00"]))))
    print("\nwhat is left, dB under each condition's output, by band:")
    bands = [(40, 200), (200, 800), (800, 3200), (3200, 8000),
             (8000, 16000)]
    for c, (mode, gk) in CONDS.items():
        g = gk if isinstance(gk, int) else p[gk]
        d = got[c] - response(fb, p, mode, g)
        rows = []
        for lo, hi in bands:
            kk = (fb >= lo) & (fb < hi)
            e = np.sum(np.abs(d[kk]) ** 2)
            ref = np.sum(np.abs(got[c][kk]) ** 2)
            rows.append("%6.1f" % (10 * np.log10(e / ref + 1e-20)))
        print("  %-7s %s" % (c, " ".join(rows)))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
