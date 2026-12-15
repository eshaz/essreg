#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
hold: 5Ch bit 6's hold, from s3doracle.py's hold query (a tone playing):
for each case, whether the port's two words stay put over the 8 cycles
read (held), and whether its snapshot is new or the one before.

Usage:
  hold.py PROBE.log
"""
import sys
from collections import defaultdict

import numpy as np


def main(probe):
    reads, tag = defaultdict(list), None
    for line in open(probe):
        w = line.split()
        if not w:
            continue
        if w[0] == "M" and len(w) >= 5 and w[2] == "hold":
            tag = (int(w[3]), w[4])
        elif w[0] == "M":
            tag = None
        elif w[0] == "R" and tag is not None and w[2] == "5E":
            reads[tag].append(int(w[3], 16))
    cases = ["live1", "live2", "01to11a", "01to11b", "back01",
             "01to11again", "00to11", "10to11", "11to10to11", "00to01to11"]
    print("case          held  word 1  word 2   (first of each of 4 trials)")
    snaps = defaultdict(list)
    for case in cases:
        rows = []
        for i in range(8):
            b = np.array(reads.get((i, case), []), float)
            if len(b) < 32:
                continue
            c = b[:32].reshape(-1, 4)
            w1 = c[:, 1] * 256 + c[:, 0] - 32768
            w2 = c[:, 3] * 256 + c[:, 2] - 32768
            held = np.ptp(w1) == 0 and np.ptp(w2) == 0
            rows.append((held, int(w1[0]), int(w2[0])))
            snaps[case].append((int(w1[0]), int(w2[0])))
        if rows:
            print("%-13s %d/%d  %s" % (case, sum(r[0] for r in rows),
                                       len(rows), "  ".join(
                                           "%+6d %+6d" % r[1:]
                                           for r in rows[:4])))
    print("\nthe same snapshot as the case before, trial by trial:")
    for a, b in (("01to11a", "01to11b"), ("01to11b", "01to11again"),
                 ("01to11again", "00to11"), ("00to11", "10to11"),
                 ("10to11", "11to10to11"), ("11to10to11", "00to01to11")):
        same = [x == y for x, y in zip(snaps[a], snaps[b])]
        print("  %-12s -> %-12s %d of %d" % (a, b, sum(same), len(same)))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
