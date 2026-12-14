#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
limfit: the emulation's limit (s3demu.Emu) fitted to the card's gain
counter over attack and release takes (s3dvec.py's ar vector, 5Eh watched
every millisecond), by Nelder-Mead on the counter's squared error.

Usage:
  limfit.py VECTORDIR TAKE.log:R58 [TAKE.log:R58 ...]

Notes:

The fitted constants are the limit's: the high-pass of the S out it
follows (detect), the M's (detect_m), a step of 54h or 56h (k_step), a
step of 5Ah (d_step), the rise's margin (rise) and each envelope stage's
time (env). The switch's writes are put where the card took them: the
take's A lines give the times, and its S p lines the frame then played.
The takes run in parallel, each worker loading a take once.
"""
import json
import os
import sys
from multiprocessing import Pool

import numpy as np
from scipy.optimize import minimize

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import s3demu  # noqa: E402
import xeig  # noqa: E402
from hs import s3dfit  # noqa: E402

NAMES = ["detect", "detect_m", "k_step", "d_step", "rise", "env"]
CACHE = {}


def actual_events(logpath):
    """the switch's writes at the frames the card took them"""
    st, acts = [], []
    for line in open(logpath):
        w = line.split()
        if w[:2] == ["S", "p"] and int(w[2]):
            st.append((int(w[2]), int(w[3]) - int(w[4])))
        elif w and w[0] == "A" and w[2] != "-":
            acts.append((int(w[2]), " ".join(w[5:])))
    st = np.array(st, float)
    ev = []
    for t, text in acts:
        f = int(np.interp(t, st[:, 0], st[:, 1]))
        if "Switch=0" in text:
            ev.append((f, 0x50, 0x05))
        elif "Switch=1" in text:
            ev.append((f, 0x50, 0x0D))
    return ev


def take(vecdir, spec):
    """a take, loaded once in each worker"""
    if spec not in CACHE:
        path, r58 = spec.rsplit(":", 1)
        _r, x = s3dfit.read_wav(os.path.join(vecdir, "ar.wav"))
        info = json.load(open(os.path.join(vecdir, "ar.json")))
        CACHE[spec] = dict(x=x, meas=xeig.counter_of(path, info),
                           ev=actual_events(path), r58=int(r58, 16))
    return CACHE[spec]


def cost(args):
    vecdir, spec, params = args
    tk = take(vecdir, spec)
    p = dict(zip(NAMES, params))
    regs = {0x50: 0x0D, 0x52: 0x3F, 0x54: 0x8F, 0x56: 0x95,
            0x58: tk["r58"], 0x5A: 0x80}
    emu = s3demu.Emu(p)
    # the effect was on and settled before the take: the counter at full
    emu.run(tk["x"], tk["ev"], None, regs, c0=252)
    sim = emu.counter
    f = np.array([m[0] for m in tk["meas"]])
    v = np.array([m[1] for m in tk["meas"]], float)
    k = (f > 0) & (f < len(sim))
    d = sim[f[k]] - v[k]
    return float(np.sum(d ** 2)), int(k.sum())


def main(vecdir, *specs):
    pool = Pool(len(specs))
    p0 = np.array([s3demu.PARAMS[n] for n in NAMES], float)
    best = [None]

    def total(lp):
        p = np.exp(lp)
        res = pool.map(cost, [(vecdir, s, p) for s in specs], chunksize=1)
        err = sum(r[0] for r in res) / max(1, sum(r[1] for r in res))
        if best[0] is None or err < best[0][0]:
            best[0] = (err, p)
            print("rms %.2f steps: %s" % (np.sqrt(err), " ".join(
                "%s %.4g" % kv for kv in zip(NAMES, p))), flush=True)
        return err

    r = minimize(total, np.log(p0), method="Nelder-Mead",
                 options={"maxfev": 400, "xatol": 1e-3, "fatol": 1e-3})
    p = np.exp(r.x)
    print("\nfitted: %s" % " ".join("%s %.5g" % kv for kv in zip(NAMES, p)))
    print("start:  %s" % " ".join("%s %.5g" % kv for kv in zip(NAMES, p0)))
    print("per take, rms steps:")
    res = pool.map(cost, [(vecdir, s, p) for s in specs], chunksize=1)
    for spec, (e, n) in zip(specs, res):
        print("  %-28s %.2f" % (os.path.basename(spec), np.sqrt(e / n)))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
