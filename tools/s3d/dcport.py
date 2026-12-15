#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
dcport: the processor's DC at every value of the gain counter, read
through 5Eh's port (s3doracle.py's dcport query: a slow release in
silence, the counter and four synced stereo samples every 20 ms).

Usage:
  dcport.py PROBE.log

Notes:

The port has no coupling capacitor, so the words' means are the DC the
attenuator passes. S = (L - R) / 2 and M = (L + R) / 2 in the port's LSBs.
The S's DC is fitted as an upstream offset through the attenuator plus one
offset for each of its switched sections: DC(c) = a + u g(c) + sum of
b_k bit_k(c), g(c) = 10^(-0.1875 (252 - c) / 20).
"""
import sys
from collections import defaultdict

import numpy as np


def main(probe):
    rel, cur_c, words = False, None, defaultdict(list)
    buf = []
    for line in open(probe):
        w = line.split()
        if not w:
            continue
        if w[0] == "M":
            rel = " ".join(w[2:]) == "dcport release"
        elif not rel:
            continue
        elif w[0] == "W" and w[2] == "5C" and w[3] == "00":
            cur_c = None
        elif w[0] == "R" and w[2] == "5E" and cur_c is None:
            cur_c = int(w[3], 16)
            buf = []
        elif w[0] == "R" and w[2] == "5E":
            buf.append(int(w[3], 16))
            if len(buf) == 16:
                c = np.array(buf, float).reshape(-1, 4)
                lw = c[:, 1] * 256 + c[:, 0] - 32768
                rw = c[:, 3] * 256 + c[:, 2] - 32768
                words[cur_c] += list(zip(lw, rw))
    cs = np.array(sorted(words))
    m = np.array([np.mean(words[c], axis=0) for c in cs])
    n = np.array([len(words[c]) for c in cs])
    sd = np.array([np.std(words[c], axis=0) for c in cs])
    s_dc = (m[:, 0] - m[:, 1]) / 2
    m_dc = (m[:, 0] + m[:, 1]) / 2
    print("%d counter values, %d to %d samples each; noise %.1f LSB" % (
        len(cs), n.min(), n.max(), np.median(sd)))
    print("  c    L       R       S       M")
    for c, mm, s_, m_ in zip(cs, m, s_dc, m_dc):
        if c % 16 == 0 or c in (127, 128, 63, 64, 191, 192, 252):
            print("  %02X %7.1f %7.1f %7.1f %7.1f" % (c, mm[0], mm[1], s_, m_))
    g = 10 ** (-0.1875 * (252 - cs) / 20)
    bits = ((cs[:, None] >> np.arange(8)) & 1).astype(float)
    a = np.column_stack([np.ones(len(cs)), g, bits])
    w8 = np.sqrt(n)
    for name, dc in (("S", s_dc), ("M", m_dc)):
        sol, *_ = np.linalg.lstsq(a * w8[:, None], dc * w8, rcond=None)
        fit = a @ sol
        print("%s: constant %+.1f, through the attenuator %+.1f, sections"
              " %s LSB; what the fit leaves %.2f LSB rms (the DC moves %.1f)"
              % (name, sol[0], sol[1], " ".join("%+.1f" % v for v in sol[2:]),
                 np.sqrt(np.mean((dc - fit) ** 2)), np.ptp(dc)))


if __name__ == "__main__":
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    main(sys.argv[1])
