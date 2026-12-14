#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
seq: 5Eh read as a sequence in 5Ch's mode 01 (s3doracle.py's seq query)
while s3dvec.py's mt vector plays: for each step, examples of each kind of
trial and the values' spread by their position in the trial's reads.

Usage:
  seq.py TAKE.log PROBE.log VECTORDIR
"""
import json
import os
import sys
from collections import defaultdict

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import m1  # noqa: E402


def trials(probe):
    """(kind, time ns of the first read, [(reg, value)...])"""
    t0, out, cur = None, [], None
    for line in open(probe):
        w = line.split()
        if not w:
            continue
        if w[0] == "H":
            sec, nsec = w[-1].split(".")
            t0 = int(sec) * 10 ** 9 + int(nsec)
        elif w[0] == "M" and len(w) > 3 and w[2] == "seq":
            cur = [w[3], None, []]
            out.append(cur)
        elif w[0] == "R" and cur is not None:
            if cur[1] is None:
                cur[1] = t0 + int(w[1]) * 1000
            cur[2].append((w[2], int(w[3], 16)))
    return [c for c in out if c[1] is not None]


def main(take, probe, vecdir):
    info = json.load(open(os.path.join(vecdir, "mt.json")))
    frame_at = m1.played(take)
    tr = trials(probe)
    skip = int(info["skip_s"] * 48000)
    for at, n, name in info["segments"]:
        mine = [t for t in tr
                if at + skip <= frame_at(np.array([t[1]], float))[0] < at + n]
        print("== %s: %d trials" % (name, len(mine)))
        by_kind = defaultdict(list)
        for kind, _t, reads in mine:
            by_kind[kind].append(reads)
        for kind in ("run", "after5C", "after50", "spaced", "copies"):
            seqs = by_kind.get(kind, [])
            if not seqs:
                continue
            for reads in seqs[:2]:
                print("  %-8s %s" % (kind, " ".join(
                    ("%s:%02X" % (r, v)) if r != "5E" else "%02X" % v
                    for r, v in reads[:20])))
            # the spread at each position of the 5Eh reads
            pos = defaultdict(list)
            for reads in seqs:
                k = 0
                for r, v in reads:
                    if r == "5E":
                        pos[k].append(v)
                        k += 1
            if kind == "run":
                ev = [v for k, vs in pos.items() if k % 2 == 0 for v in vs]
                od = [v for k, vs in pos.items() if k % 2 for v in vs]
                print("    even reads: mean %.1f sd %.1f; odd reads: mean %.1f"
                      " sd %.1f" % (np.mean(ev), np.std(ev), np.mean(od),
                                    np.std(od)))
            elif kind in ("after5C", "after50", "spaced"):
                print("    by position: %s" % "  ".join(
                    "%d: %.1f/%.1f" % (k, np.mean(vs), np.std(vs))
                    for k, vs in sorted(pos.items())))


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
