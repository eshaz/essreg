#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
emufit3: the S path's effect fitted as g(c) B + L, from the ms take's
effect-on stretches at 3Fh, 20h and 00h: B the band-pass the attenuator
scales (two poles, a lag, a pole-zero pair), L a leak it doesn't (-tau s),
each stretch's response divided by the effect-off one's.

Usage:
  emufit3.py TAKE.wav VECTORDIR
"""
import json
import os
import sys

import numpy as np
from scipy.optimize import least_squares

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import emufit2  # noqa: E402
import hs  # noqa: E402
from hs import s3dfit  # noqa: E402

RATE = 48000
NAMES = ["hp", "lp", "peak", "lag", "fz", "fp", "tau", "g20", "g00", "fza"]
P0 = [450.0, 450.0, 13.7, 5e-6, 15000.0, 200000.0, 0.9e-6, 0.0705, 0.0032,
      15000.0]
SCALE = [20, 20, 0.5, 1e-6, 2000, 20000, 0.1e-6, 0.005, 0.001, 2000]


def effect(f, p, g):
    s = 2j * np.pi * f
    pz = (1 + s / (2 * np.pi * p["fz"])) / (1 + s / (2 * np.pi * p["fp"]))
    b = (p["peak"] * emufit2.section(emufit2.s3demu.first(p["hp"], True), f)
         * emufit2.section(emufit2.s3demu.first(p["lp"], False), f) * pz *
         np.exp(-s * p["lag"]))
    # the leak across the attenuator: none at full gain, all of it when
    # every section is in (EMUFIT3_LEAK=fixed for a leak at every gain)
    mode = os.environ.get("EMUFIT3_LEAK", "across")
    if mode == "fixed":
        return g * b - p["tau"] * s
    if mode == "shelf":
        # the divider's stray capacitance: flat at full gain, shelving up
        # toward 1 above fz_att as the attenuation grows (tau unused)
        wz = 2 * np.pi * p["fza"]
        return g * b * (1 + s / wz) / (1 + g * s / wz) * (1 + 0 * p["tau"])
    if mode == "both":
        wz = 2 * np.pi * p["fza"]
        return g * b * (1 + s / wz) / (1 + g * s / wz) - \
            (1 - g) * p["tau"] * s
    return g * b - (1 - g) * p["tau"] * s


def main(take, vecdir):
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "ms.wav"))
    info = json.load(open(os.path.join(vecdir, "ms.json")))
    _r, rec = s3dfit.read_wav(take)
    y, _al = s3dfit.align(rec, info, RATE)
    skip = int(info["skip_s"] * RATE)
    h, coh = {}, {}
    for at, n, name, _w in info["segments"]:
        f, hm, c = hs.segment_h(x[at + skip:at + n], y[at + skip:at + n])
        h[name], coh[name] = hm, c
    off = (h["off"] + h["off2"]) / 2
    band = (f > 40) & (f < 15500)
    fb = f[band]
    conds = ("on", "on20", "on00")
    e = {c: h[c][band, 1, 1] / off[band, 1, 1] - 1 for c in conds}
    w = {c: np.sqrt(np.clip(coh[c][band, 1], 0, 1)) for c in e}

    def resid(v):
        p = dict(zip(NAMES, v))
        out = []
        for c, g in (("on", 1.0), ("on20", p["g20"]), ("on00", p["g00"])):
            d = (e[c] - effect(fb, p, g)) * w[c] / (np.abs(e[c]) + 0.02)
            out += [d.real, d.imag]
        return np.concatenate(out)

    r = least_squares(resid, P0, x_scale=SCALE, max_nfev=3000)
    p = dict(zip(NAMES, r.x))
    for nm in NAMES:
        print("  %-5s %12.5g" % (nm, p[nm]))
    levels = (20 * np.log10(p["g20"]), 20 * np.log10(p["g00"]))
    print("  20h and 00h: %.2f and %.2f dB" % levels)
    fz = [125, 450, 1000, 2000, 4000, 8000, 12000, 15000]
    idx = [np.argmin(np.abs(fb - q)) for q in fz]
    print("  card over fit, dB (deg):")
    for c, g in (("on", 1.0), ("on20", p["g20"]), ("on00", p["g00"])):
        m = effect(fb, p, g)
        print("   %-5s %s" % (c, " ".join(
            "%+5.2f(%+4.1f)" % (20 * np.log10(abs(e[c][i] / m[i])),
                                np.degrees(np.angle(e[c][i] / m[i])))
            for i in idx)))


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
