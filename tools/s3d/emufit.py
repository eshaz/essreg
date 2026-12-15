#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
emufit: the emulation's effect parameters (s3demu.PARAMS) fitted to the
card, from the ms vector's take: the effect off, on and in the mono mode
at 3Fh and 20h. Each condition's 2x2 response in M and S terms is taken
through the chain's inverse (fitted from the effect-off stretches), and
the emulation's analytic response is matched to it by least squares,
weighted by the coherence, from 50 Hz to 16 kHz.

Usage:
  emufit.py TAKE.wav VECTORDIR

Notes:

The effect's response, per the model: E(f) = g * HP(f) * LP(f) * LAG(f),
first-order sections by the bilinear transform as s3demu runs them, so
that the fitted numbers go straight into the emulation. On: S out = S +
E(S). Mono: S out = keep * S + model * E(M), where model may be negative
(the card's is). The level law from 3Fh to 20h comes out as its own gain.
"""
import json
import os
import sys

import numpy as np
from scipy.optimize import least_squares

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hs  # noqa: E402
import s3demu  # noqa: E402
import xeig  # noqa: E402
from hs import RATE, s3dfit  # noqa: E402

FIT = (50.0, 16000.0)


def section(ba, f):
    """a section's response at f, from its b and a"""
    z = np.exp(-2j * np.pi * f / RATE)
    b, a = ba
    return np.polyval(b[::-1], z) / np.polyval(a[::-1], z)


def effect(f, hp, lp, peak, lag):
    return (peak * section(s3demu.first(hp, True), f) *
            section(s3demu.first(lp, False), f) *
            section(s3demu.allpass(lag), f))


def main(take, vecdir):
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "ms.wav"))
    info = json.load(open(os.path.join(vecdir, "ms.json")))
    _r, rec = s3dfit.read_wav(take)
    y, al = s3dfit.align(rec, info, RATE)
    skip = int(info["skip_s"] * RATE)
    h, coh = {}, {}
    for at, n, name, _w in info["segments"]:
        f, h[name], coh[name] = hs.segment_h(x[at + skip:at + n],
                                             y[at + skip:at + n])
    band = (f >= FIT[0]) & (f <= FIT[1])
    fb = f[band]
    # the chain: card = C (effect), with the effect off the identity
    c = (h["off"] + h["off2"]) / 2
    ci = np.linalg.inv(c[band])
    eff = {k: ci @ v[band] for k, v in h.items()}
    w = {k: np.sqrt(np.clip(v[band, 1], 0, 1)) for k, v in coh.items()}

    def model(p):
        hp, lp, peak, lag, mono, keep, g20 = p
        e = effect(fb, hp, lp, peak, lag)
        return {"on": (1 + e, 0 * e), "on20": (1 + g20 * e, 0 * e),
                "mono": (keep + 0 * e, mono * e),
                "mono20": (keep + 0 * e, mono * g20 * e)}

    def resid(p):
        out = []
        for k, (ss, sm) in model(p).items():
            for got, want in ((eff[k][:, 1, 1], ss), (eff[k][:, 1, 0], sm)):
                d = (got - want) * w[k]
                out += [d.real, d.imag]
        return np.concatenate(out)

    p0 = [368.0, 551.0, 11.79, 4.2e-6, -0.75, 0.1, 10 ** (-23.25 / 20)]
    r = least_squares(resid, p0, x_scale=[100, 100, 1, 1e-6, 0.1, 0.01,
                                          0.01])
    names = ["hp", "lp", "peak", "lag", "model", "keep", "g20"]
    print("fitted (start in brackets):")
    for nm, v, v0 in zip(names, r.x, p0):
        print("  %-5s %12.6g   (%g)" % (nm, v, v0))
    print("  20h against 3Fh: %.2f dB (0.75 dB a step: -23.25)" %
          (20 * np.log10(abs(r.x[6]))))
    m = model(r.x)
    print("\nthe rest, dB under each response, by octave:")
    for k in m:
        for nm, i, want in (("SS", 1, m[k][0]), ("S<-M", 0, m[k][1])):
            got = eff[k][:, 1, 1] if i == 1 else eff[k][:, 1, 0]
            ref = np.maximum(np.abs(got), 1e-6)
            rows = []
            for lo, hi in xeig.BANDS:
                kk = (fb >= lo) & (fb < hi)
                if kk.any():
                    rows.append("%6.1f" % (20 * np.log10(np.sqrt(np.mean(
                        np.abs(got[kk] - want[kk]) ** 2 /
                        ref[kk] ** 2)) + 1e-9)))
            print("  %-7s %-5s %s" % (k, nm, " ".join(rows)))
    print("\nfor s3demu.PARAMS: hp %.2f, lp %.2f, peak %.4f, lag %.3g,"
          " model %.4f, keep %.4f" % tuple(r.x[:6]))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
