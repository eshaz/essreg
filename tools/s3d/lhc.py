#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
lhc: the gain counter under S bursts with the limit on, in the segments
where 5Ch is 00h (live) and 40h (bit 6's hold), from s3dvec.py's lh take
and its 5Eh watch: whether the hold freezes what the limit follows.

Usage:
  lhc.py TAKE.log VECTORDIR
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import xeig  # noqa: E402


def main(take, vecdir):
    info = json.load(open(os.path.join(vecdir, "lh.json")))
    cnt = xeig.counter_of(take, info)
    f = np.array([c[0] for c in cnt])
    v = np.array([c[1] for c in cnt])
    print("segment  counter: first  last  low  high  changes  (loud and"
          " quiet bursts a second each)")
    for at, n, name in info["segments"]:
        k = (f >= at) & (f < at + n)
        if not k.any():
            print("  %-6s no readings" % name)
            continue
        vv = v[k]
        row = (name, vv[0], vv[-1], vv.min(), vv.max(), int(k.sum()))
        print("  %-6s %5d %5d %5d %5d %6d" % row)


if __name__ == "__main__":
    if len(sys.argv) != 3:
        sys.exit(__doc__)
    main(*sys.argv[1:])
