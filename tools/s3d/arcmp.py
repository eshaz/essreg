#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
arcmp: the emulation's gain counter against the card's, under s3dvec.py's
ar vector (an S tone quiet, loud, quiet, loud with the effect off, quiet
after the switch-on) with the limit on, from the take's 5Eh watch.

Usage:
  arcmp.py TAKE.log VECTORDIR R58 [NAME] [PLOT.png]   NAME ar by default

Notes:

The emulation (s3demu.Emu) steps its counter from the vector itself, with
its detectors, levels and rates, ESS's 54h, 56h and 5Ah and the given
58h; the switch's two writes become 50h = 05h (off, the limit kept) and
0Dh. Both counters are compared part by part: where each starts and
ends, and how fast each moves.
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import s3demu  # noqa: E402
import xeig  # noqa: E402
from hs import s3dfit  # noqa: E402


def main(take_log, vecdir, r58, *rest):
    name = next((r for r in rest if not r.endswith(".png")), "ar")
    plot = next((r for r in rest if r.endswith(".png")), None)
    r58 = int(r58, 16) if isinstance(r58, str) else r58
    _r, x = s3dfit.read_wav(os.path.join(vecdir, name + ".wav"))
    info = json.load(open(os.path.join(vecdir, name + ".json")))
    meas = xeig.counter_of(take_log, info)
    sched = []
    path = os.path.join(vecdir, name + ".sched")
    for line in open(path) if os.path.exists(path) else []:
        w = line.split(None, 2)
        if len(w) == 3 and "Switch=0" in w[2]:
            sched.append((int(w[0]), 0x50, 0x05))
        elif len(w) == 3 and "Switch=1" in w[2]:
            sched.append((int(w[0]), 0x50, 0x0D))
    regs = {0x50: 0x0D, 0x52: 0x3F, 0x54: 0x8F, 0x56: 0x95, 0x58: r58,
            0x5A: 0x80}
    emu = s3demu.Emu()
    emu.run(x, sched, None, regs)
    sim = emu.counter
    mf = np.array([m[0] for m in meas], float)
    mv = np.array([m[1] for m in meas], float)
    print("58h %02X: part, card's counter (start end low) | the emulation's"
          % r58)
    parts = info.get("parts", {})
    for part, (a, n) in (parts.items() if isinstance(parts, dict) else []):
        k = (mf >= a) & (mf < a + n)
        cm = mv[k] if k.any() else np.array([np.nan])
        cs = sim[a:a + n:48]
        print("  %-7s card %5.0f %5.0f %5.0f | emu %5.0f %5.0f %5.0f" % (
            part, cm[0], cm[-1], np.nanmin(cm), cs[0], cs[-1], cs.min()))
    # the counters against each other over the whole vector, step by step
    fs = mf[(mf > 0) & (mf < len(sim))].astype(int)
    vs = mv[(mf > 0) & (mf < len(sim))]
    d = sim[fs] - vs
    print("  emulation minus card over %d readings: mean %+.1f, rms %.1f"
          " steps (%.2f dB)" % (len(d), d.mean(), np.sqrt(np.mean(d ** 2)),
                                0.1875 * np.sqrt(np.mean(d ** 2))))
    if plot:
        import matplotlib
        matplotlib.use("Agg")
        import matplotlib.pyplot as plt
        fig, ax = plt.subplots(figsize=(10, 4))
        ax.plot(np.arange(len(sim)) / 48000, sim, label="emulation")
        ax.plot(mf / 48000, mv, ".", ms=1, label="card (5Eh)")
        ax.set_xlabel("s")
        ax.set_ylabel("gain counter")
        ax.legend()
        fig.savefig(plot, dpi=110)


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
