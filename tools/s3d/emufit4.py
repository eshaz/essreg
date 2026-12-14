#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
emufit4: the effect's structure fitted to round 16's ls take (the effect
at every level the counter settles on, normal and mono mode, and off), on
the responses with the clock's wander taken out (drift.py, levels.py's
table), so that no segment is compared with another at a different time.

Usage:
  emufit4.py UNDRIFT.npz [VARIANT] [OUT.json]

Notes:

The model, in L/R terms, B(x) = peak HP LP D(lag) X g(c), g(c) the
attenuator's sections (counter bits 2-7 fitted, 0-1 fixed):
  before:  L' = L, R' = rb D(rb_lag) R
  off:     M' = M, S' = S
  normal:  M' = M, S' = S + B(S)
  mono:    M' = kmm M + kmb B(M), S' = ksm M + kss S + ksb B(M)
  after:   L out = cL (M' + S'), R out = cR (M' - S')
with M = (L' + R')/2, S = (L' - R')/2, D(t) a pure delay, cL and cR the
chain's response at each bin (solved in closed form) and X by VARIANT:
"none", "pole" (an extra low-pass pole fx) or "shelf" ((1 + s/wz) /
(1 + s/wp)). The mono segments whose drift was interpolated (52h over
0Fh) get delays of their own, fitted in turn with the structure.
"""
import json
import os
import sys

import numpy as np
from scipy.optimize import least_squares, minimize_scalar

RATE = 48000
FIT = (100.0, 15500.0)
STEP = 2
T = np.array([[0.5, 0.5], [0.5, -0.5]])
TI = np.linalg.inv(T)
SECT01 = (0.186, 0.386)


def first(hz, high):
    k = np.tan(np.pi * hz / RATE)
    if high:
        b = np.array([1, -1]) / (1 + k)
    else:
        b = np.array([k, k]) / (1 + k)
    return b, np.array([1, (k - 1) / (k + 1)])


def section(ba, f):
    z = np.exp(-2j * np.pi * f / RATE)
    b, a = ba
    return np.polyval(b[::-1], z) / np.polyval(a[::-1], z)


def names_for(variant):
    base = ["peak", "hp", "lp", "lag", "rb", "rb_lag", "kmm", "kmb", "ksm",
            "kss", "ksb", "A2", "A3", "A4", "A5", "A6", "A7"]
    return base + {"none": [], "pole": ["fx"], "shelf": ["fz", "fp"],
                   "analog": ["analog"], "analog_pole": ["analog", "fx"],
                   "analog_shelf": ["analog", "fz", "fp"],
                   "analog_equal": ["analog", "equal"],
                   "analog_hpsec": ["analog", "dh2", "dh3", "dh4", "dh5",
                                    "dh6", "dh7"]}[variant]


P0 = {"peak": 13.7, "hp": 450.0, "lp": 450.0, "lag": 10e-6, "rb": 1.037,
      "rb_lag": 2.2e-6, "kmm": 0.86, "kmb": -0.28, "ksm": 0.164,
      "kss": 0.002, "ksb": -0.74, "A2": 0.78, "A3": 1.52, "A4": 3.0,
      "A5": 6.0, "A6": 11.95, "A7": 24.5, "fx": 60000.0, "fz": 20000.0,
      "fp": 25000.0, "analog": 1.0, "equal": 1.0, "dh2": 0.0, "dh3": 0.0,
      "dh4": 0.0, "dh5": 0.0, "dh6": 0.0, "dh7": 0.0}
SCALE = {"peak": 1.0, "hp": 50.0, "lp": 50.0, "lag": 1e-6, "rb": 0.01,
         "rb_lag": 1e-6, "kmm": 0.05, "kmb": 0.05, "ksm": 0.05, "kss": 0.01,
         "ksb": 0.05, "A2": 0.1, "A3": 0.1, "A4": 0.1, "A5": 0.1, "A6": 0.1,
         "A7": 0.1, "fx": 5000.0, "fz": 2000.0, "fp": 2000.0,
         "analog": 1e9, "equal": 1e9, "dh2": 0.01, "dh3": 0.01,
         "dh4": 0.01, "dh5": 0.01, "dh6": 0.01, "dh7": 0.01}


def gain(p, c):
    """the attenuator at counter c against FCh"""
    a = [SECT01[0], SECT01[1]] + [p["A%d" % k] for k in range(2, 8)]
    db = 0.0
    for k in range(8):
        if not (c >> k) & 1:
            db -= a[k]
        if not (0xFC >> k) & 1:
            db += a[k]
    return 10 ** (db / 20)


def band(f, p, c=0xFC):
    s = 2j * np.pi * f
    if "analog" in p:
        shift = sum(p.get("dh%d" % k, 0.0) for k in range(2, 8)
                    if not (c >> k) & 1)
        wh = 2 * np.pi * p["hp"] * np.exp(shift)
        wl = wh if "equal" in p else 2 * np.pi * p["lp"]
        b = p["peak"] * (s / wh) / (1 + s / wh) / (1 + s / wl) * \
            np.exp(-s * p["lag"])
    else:
        b = (p["peak"] * section(first(p["hp"], True), f) *
             section(first(p["lp"], False), f) * np.exp(-s * p["lag"]))
    if "fx" in p:
        b = b / (1 + s / (2 * np.pi * p["fx"]))
    if "fz" in p:
        b = b * (1 + s / (2 * np.pi * p["fz"])) / (1 + s / (2 * np.pi *
                                                            p["fp"]))
    return b


def states(names):
    """(mode, counter) for each segment: mode 0 off, 1 normal, 2 mono"""
    out = []
    for n in names:
        if n.startswith("off"):
            out.append((0, 0))
        else:
            out.append((1 if n[0] == "n" else 2, 4 * int(n[1:], 16)))
    return out


def model(f, p, st):
    """Y (segments x bins x 2 x 2, L/R out by L/R in), before the chain"""
    s = 2j * np.pi * f
    rb = p["rb"] * np.exp(-s * p["rb_lag"])
    one = np.ones_like(f, dtype=complex)
    # M and S as rows over (L, R) in
    m = np.stack([one / 2, rb / 2], axis=-1)
    sv = np.stack([one / 2, -rb / 2], axis=-1)
    y = np.zeros((len(st), len(f), 2, 2), complex)
    for k, (mode, c) in enumerate(st):
        g = gain(p, c) if mode else 0.0
        b = band(f, p, c)[:, None]
        if mode == 0:
            mo, so = m, sv
        elif mode == 1:
            mo, so = m, sv + g * b * sv
        else:
            mo = p["kmm"] * m + p["kmb"] * g * b * m
            so = p["ksm"] * m + p["kss"] * sv + p["ksb"] * g * b * m
        y[k, :, 0, :] = mo + so
        y[k, :, 1, :] = mo - so
    return y


def chain(h, y, w):
    """cL and cR at each bin, weighted least squares over segments and
    inputs"""
    w2 = (w ** 2)[:, :, None, None]
    num = np.einsum("kfij,kfij->fi", w2 * np.conj(y), h)
    den = np.einsum("kfij,kfij->fi", w2 * np.conj(y), y).real
    return num / den


def residual(f, h, p, st, delays, w):
    """the weighted residual, and the chain"""
    y = model(f, p, st) * np.exp(-2j * np.pi * f[None, :] *
                                 delays[:, None])[:, :, None, None]
    c = chain(h, y, w)
    return (h - c[None, :, :, None] * y) * w[:, :, None, None], c


def weights(h_ms, coh, floor=1e-5):
    """1 / the H estimate's noise at each segment and bin: each M/S output
    row's (1 - coh) / coh of its power, summed, as both L/R rows carry
    both"""
    rel = np.maximum((1 - coh) / np.maximum(coh, 1e-6), floor)
    var = rel * np.sum(np.abs(h_ms) ** 2, axis=-1)
    w = 1 / np.sqrt(var.sum(axis=-1))
    return w / np.median(w)


def main(path, variant="none", out=None):
    u = np.load(path)
    f_all = u["f"]
    sel = np.where((f_all >= FIT[0]) & (f_all <= FIT[1]))[0][::STEP]
    f = f_all[sel]
    names = [str(n) for n in u["names"]]
    # the responses in L/R terms: H_LR = TI H_MS T
    h = np.einsum("ij,kfjl,lm->kfim", TI, u["h"][:, sel], T)
    coh = u["coh"][:, sel] if "coh" in u.files else \
        np.load(path.replace("undrift.npz", "levels.npz"))["coh"][:, sel]
    w = weights(u["h"][:, sel], coh)
    st = states(names)
    # EMUFIT4_MODES: the modes fitted, of 0 (off), 1 (normal), 2 (mono)
    modes = [int(ch) for ch in os.environ.get("EMUFIT4_MODES", "012")]
    keep = [k for k, s in enumerate(st) if s[0] in modes]
    h, w, st = h[keep], w[keep], [st[k] for k in keep]
    names = [names[k] for k in keep]
    free = [k for k, n in enumerate(names)
            if n[0] == "m" and int(n[1:], 16) > 0x0F]
    delays = np.zeros(len(names))
    keys = names_for(variant)
    p0 = dict(P0)
    # EMUFIT4_P0: a JSON file of starting values (an earlier fit's
    # "params"); EMUFIT4_FIX: keys held at them
    if os.environ.get("EMUFIT4_P0"):
        p0.update(json.load(open(os.environ["EMUFIT4_P0"]))["params"])
    fixed = {k: p0[k] for k in os.environ.get("EMUFIT4_FIX", "").split(",")
             if k}
    keys = [k for k in keys if k not in fixed and k not in ("analog", "equal")]
    fixed.update({k: 1.0 for k in ("analog", "equal") if k in names_for(variant)})
    p = {k: p0[k] for k in keys}
    x0 = np.array([p[k] / SCALE[k] for k in keys])
    scale = np.array([SCALE[k] for k in keys])

    def res(x):
        q = dict(zip(keys, x * scale))
        q.update(fixed)
        r, _c = residual(f, h, q, st, delays, w)
        return np.concatenate([r.real.ravel(), r.imag.ravel()])

    for it in range(4):
        sol = least_squares(res, x0, method="trf", x_scale=1.0,
                            xtol=1e-10, ftol=1e-10, max_nfev=200)
        x0 = sol.x
        p = dict(zip(keys, x0 * scale))
        p.update(fixed)
        y = model(f, p, st)
        c = chain(h, y * np.exp(-2j * np.pi * f[None, :] *
                                delays[:, None])[:, :, None, None], w)
        # each free segment's own delay, with the rest held
        for k in free:
            yk = c[:, :, None] * y[k]

            def cost(d):
                e = h[k] - yk * np.exp(-2j * np.pi * f * d)[:, None, None]
                return np.sum(np.abs(e * w[k][:, None, None]) ** 2)
            delays[k] = minimize_scalar(cost, bounds=(-8e-6, 8e-6),
                                        method="bounded",
                                        options={"xatol": 1e-10}).x
        r, c = residual(f, h, p, st, delays, w)
        print("pass %d: rms %.3e" % (it, np.sqrt(np.mean(np.abs(r) ** 2))))
    report(f, h, p, st, delays, names, keys, variant, w)
    if out:
        json.dump({"variant": variant, "params": p,
                   "delays_us": dict(zip(names, (delays * 1e6).tolist()))},
                  open(out, "w"), indent=1)
        print("saved", out)


def report(f, h, p, st, delays, names, keys, variant, w):
    r, c = residual(f, h, p, st, delays, w)
    r = r / w[:, :, None, None]
    y = model(f, p, st) * np.exp(-2j * np.pi * f[None, :] *
                                 delays[:, None])[:, :, None, None]
    fit = c[None, :, :, None] * y
    print("== variant %s" % variant)
    for k in keys:
        v = p[k]
        print("  %-7s %s" % (k, ("%.4f us" % (v * 1e6)) if "lag" in k
                             else "%.5f" % v))
    # residual against the signal, by mode and band, dB, and the same
    # with each bin's noise as the unit (1 where the fit is at the noise)
    bands = ((100, 1000), (1000, 4000), (4000, 8000), (8000, 15500))
    rw = r * w[:, :, None, None]
    unit = np.median(w) ** 2 * 1e-5 * 2
    print("weighted residual power over the noise floor's, by mode and band:")
    for mode, label in ((0, "off"), (1, "normal"), (2, "mono")):
        ks = [k for k, s in enumerate(st) if s[0] == mode]
        print("  %-7s " % label + " ".join(
            "%5.0f-%-5.0f %6.2f" % (lo, hi, np.mean(np.abs(
                rw[ks][:, (f >= lo) & (f < hi)]) ** 2) / unit)
            for lo, hi in bands))
    print("residual / response rms, dB, by mode and band:")
    for mode, label in ((0, "off"), (1, "normal"), (2, "mono")):
        ks = [k for k, s in enumerate(st) if s[0] == mode]
        row = []
        for lo, hi in bands:
            b = (f >= lo) & (f < hi)
            e = np.mean(np.abs(r[ks][:, b]) ** 2)
            s = np.mean(np.abs(fit[ks][:, b]) ** 2)
            row.append(10 * np.log10(e / s))
        print("  %-7s " % label + " ".join("%5.0f-%-5.0f %6.1f" % (lo, hi, v)
                                           for (lo, hi), v in zip(bands,
                                                                  row)))
    # the effect's part alone: the S out of the normal mode against S in
    ks = [k for k, s in enumerate(st) if s[0] == 1 and s[1] == 0xFC]
    print("free delays (us):", " ".join(
        "%s %.2f" % (names[k], delays[k] * 1e6) for k in range(len(names))
        if names[k][0] == "m" and int(names[k][1:], 16) > 0x0F and
        int(names[k][1:], 16) % 8 == 0))
    del ks


if __name__ == "__main__":
    if len(sys.argv) not in (2, 3, 4):
        sys.exit(__doc__)
    main(*sys.argv[1:])
