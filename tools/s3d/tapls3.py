#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
tapls3: round 16's port stream as each segment's response in bands, at the
conversion instants of the port's 22049.5 Hz grid (tapls2.py), robustly,
for levcas.py's comparison of the levels: the port's own response and
delays are the same at every level and cancel there.

Usage:
  tapls3.py TAKE.log PROBE.log VECTORDIR OUT.npz
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import tapls  # noqa: E402
import tapls2  # noqa: E402
from hs import s3dfit  # noqa: E402

RATE = 48000


def regress(word, z, cols_extra=None):
    nb = z.shape[0]
    cols = []
    for b in range(nb):
        for i in range(2):
            cols += [z[b, i].real, z[b, i].imag]
    a = np.column_stack(cols + [np.ones(len(word))])
    sol, res, kept = tapls2.robust(a, word)
    c = sol[:-1].reshape(nb, 2, 2)
    return c[:, :, 0] - 1j * c[:, :, 1], res, kept


def main(take, probe, vecdir, out):
    info = json.load(open(os.path.join(vecdir, "ls.json")))
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "ls.wav"))
    fmap = tapls.frame_map(take)
    rd = tapls2.reads(probe)
    rd = rd[rd[:, 1] < tapls2.SPAN]
    fr_read = fmap(rd[:, 0])
    skip = int(info["skip_s"] * RATE)
    per = 1e9 / tapls2.F_CONV
    names, hs, ress = [], [], []
    for at, n, name, _w in info["segments"]:
        k = np.where((fr_read >= at + skip) & (fr_read < at + n))[0]
        if len(k) < 600:
            continue
        lo = max(0, int(at) - 48000)
        xs = x[lo:int(at + n) + 48000]
        best = None
        for ph in np.linspace(0, per, 12, endpoint=False):
            tc = np.floor((rd[k, 0] - ph) / per) * per + ph
            fr = fmap(tc) - tapls2.DELAY * RATE - lo
            z = tapls.band_signals(xs, fr, fr)
            al, rl, kl = regress(rd[k, 2], z[0])
            if best is None or rl < best[1]:
                best = (al, rl, ph, z)
        al, rl, ph, z = best
        ar, rr, kr = regress(rd[k, 3], z[1])
        names.append(name)
        hs.append(np.stack([al, ar], axis=1))
        ress.append((rl, rr))
        print("%-6s %5d phase %5.1f us  resid L %.1f R %.1f dB" % (
            name, len(k), ph / 1e3, 10 * np.log10(rl), 10 * np.log10(rr)))
    np.savez(out, names=np.array(names), h=np.array(hs), res=np.array(ress),
             f=np.sqrt(tapls.EDGES[:-1] * tapls.EDGES[1:]))
    print("saved", out)


if __name__ == "__main__":
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    main(*sys.argv[1:])
