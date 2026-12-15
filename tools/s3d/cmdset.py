#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
cmdset: what each value of 5Ch puts on 5Eh's stream (s3doracle.py's cmd
query, while s3dvec.py's cs plays steady tones on L, on R, as S and as M).

Usage:
  cmdset.py TAKE.log PROBE.log VECTORDIR

Notes:

Each run is synced by a read of 5Ch, so its 32 reads are 8 cycles of word
1 low, high, word 2 low, high; a word is high * 256 + low - 32768. For
each value and step the two words are fitted against each other (w1 = a
w2 + b, the reads 12 us apart, nearly at once), and each with a sine of the
step's frequency on the reads' times, for its amplitude. With the effect
on, the full output gives a near -1.3 on the L tone, -0.77 on the R tone and
+1 on the M tone; the effect's own part alone -1, -1 and silence; the dry
input w2 or w1 silent, and +1 on M. Values whose reads don't cycle (the
counter, in modes 00 and 10) show as such.
"""
import json
import os
import sys
from collections import defaultdict

import numpy as np


def runs(probe):
    """{(step, value): [[(t ns, byte) x 32], ...]}"""
    t0, out, key, cur = None, defaultdict(list), None, None
    for line in open(probe):
        w = line.split()
        if not w:
            continue
        if w[0] == "H":
            sec, nsec = w[-1].split(".")
            t0 = int(sec) * 10 ** 9 + int(nsec)
        elif w[0] == "M" and len(w) == 5 and w[2] == "cmd" and \
                w[3].isdigit():
            key = (int(w[3]), int(w[4], 16))
            cur = None
        elif w[0] == "M":
            key, cur = None, None
        elif w[0] == "R" and key is not None:
            if w[2] == "5C":
                cur = []
                out[key].append(cur)
            elif w[2] == "5E" and cur is not None:
                cur.append((t0 + int(w[1]) * 1000, int(w[3], 16)))
    return out


def words(run):
    v = np.array([b for _t, b in run], float)
    t = np.array([t for t, _b in run], float) / 1e9
    n = len(v) // 4 * 4
    c = v[:n].reshape(-1, 4)
    tc = t[:n].reshape(-1, 4)
    return (c[:, 1] * 256 + c[:, 0] - 32768, tc[:, 1],
            c[:, 3] * 256 + c[:, 2] - 32768, tc[:, 3], v)


def sine_amp(t, w, f):
    a = np.column_stack([np.cos(2 * np.pi * f * t), np.sin(2 * np.pi * f * t),
                         np.ones(len(t))])
    c, *_ = np.linalg.lstsq(a, w, rcond=None)
    return float(np.hypot(c[0], c[1])), float(c[2])


def main(take, probe, vecdir):
    info = json.load(open(os.path.join(vecdir, "cs.json")))
    steps = [s[2] for s in info["segments"]]
    rr = runs(probe)
    sig = {}
    for (k, v), rs in sorted(rr.items()):
        f = float(steps[k].split()[1])
        w1s, t1s, w2s, t2s, raw = [], [], [], [], []
        for r in rs:
            if len(r) < 8:
                continue
            w1, t1, w2, t2, b = words(r)
            w1s.append(w1)
            t1s.append(t1)
            w2s.append(w2)
            t2s.append(t2)
            raw.append(b)
        if not w1s:
            continue
        w1, t1 = np.concatenate(w1s), np.concatenate(t1s)
        w2, t2 = np.concatenate(w2s), np.concatenate(t2s)
        b = np.concatenate(raw)
        cycles = len(set(b.astype(int))) > 3
        a1, m1_ = sine_amp(t1 - t1[0], w1, f)
        a2, m2_ = sine_amp(t2 - t1[0], w2, f)
        ratio = np.polyfit(w2, w1, 1)[0] if np.std(w2) > 1 else np.nan
        sig[(k, v)] = (cycles, a1, a2, ratio, m1_, m2_, b[:4])
    print("5Ch  " + "".join("%-30s" % s for s in steps))
    print("     " + "".join("%-30s" % "amp1   amp2   w1/w2   " for _ in steps))
    for v in range(0x80):
        row = []
        for k in range(len(steps)):
            s = sig.get((k, v))
            if s is None:
                row.append("%-30s" % "-")
            elif not s[0]:
                row.append("%-30s" % ("fixed %s" % " ".join(
                    "%02X" % int(x) for x in s[6])))
            else:
                row.append("%-30s" % ("%6.0f %6.0f %+7.2f" % (
                    s[1], s[2], s[3])))
        print("%02X   %s" % (v, "".join(row)))


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
