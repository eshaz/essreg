#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
port: 5Eh's data port in 5Ch's mode 01 (s3doracle.py's port query, while
s3dvec.py's lt plays): which other reads and writes move its pointer, which
of its two words is which channel, and when the words take new samples.

Usage:
  port.py TAKE.log PROBE.log VECTORDIR

Notes:

In silence a read is a low byte (near B4h, the noise) or a high byte (80h
or 7Dh, the two words' offsets), so the four reads before an operation and
the four after it show how far the operation moved the pointer: 0 when the
pattern goes on, 2 when it goes on with the two words swapped, odd when a
high byte comes where a low one was due. The runs of 2000 reads are cut
into the 4-read cycle at the phase whose words change least from one cycle
to the next, and each word made a 16-bit sample (high * 256 + low - 32768).
"""
import json
import os
import sys
from collections import defaultdict

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import m1  # noqa: E402


def steps(probe):
    t0, out, cur = None, [], None
    for line in open(probe):
        w = line.split()
        if not w:
            continue
        if w[0] == "H":
            sec, nsec = w[-1].split(".")
            t0 = int(sec) * 10 ** 9 + int(nsec)
        elif w[0] == "M" and len(w) > 3 and w[2] == "port":
            cur = [w[3], []]
            out.append(cur)
        elif w[0] in "RW" and cur is not None:
            cur[1].append((w[0], t0 + int(w[1]) * 1000, w[2], int(w[3], 16)))
    return out


def kind(v):
    return "L" if v >= 0x90 else ("H%02X" % v)


def main(take, probe, vecdir):
    info = json.load(open(os.path.join(vecdir, "lt.json")))
    frame_at = m1.played(take)
    st = steps(probe)
    print("== the pointer (silence): before | operation | after")
    moves = defaultdict(list)
    for name, ev in st:
        if name == "run":
            continue
        reads = [e for e in ev if e[0] == "R" and e[2] == "5E"]
        if len(reads) < 8:
            continue
        before, after = [kind(e[3]) for e in reads[:4]], \
            [kind(e[3]) for e in reads[4:8]]
        op = [e for e in ev if not (e[0] == "R" and e[2] == "5E")]
        # what comes next if nothing moved: the cycle of 4 goes on
        cyc = before
        expect = [cyc[i % 4] for i in range(4)]
        shift = None
        for k in range(4):
            if [cyc[(i + k) % 4] for i in range(4)] == after:
                shift = k
                break
        moves[name].append(shift)
        if len(moves[name]) <= 2:
            print("  %-5s %s | %s | %s  (moved %s)" % (
                name, " ".join(before),
                " ".join("%s:%s=%02X" % (e[0], e[2], e[3]) for e in op),
                " ".join(after), shift))
        del expect
    for name, ms in moves.items():
        print("  %-5s moves the pointer by %s" % (name, ms))
    print("== the runs")
    skip = int(info["skip_s"] * 48000)
    for at, n, name in info["segments"]:
        runs = []
        for nm, ev in st:
            if nm != "run":
                continue
            reads = [e for e in ev if e[0] == "R"]
            if not reads:
                continue
            f = frame_at(np.array([reads[0][1]], float))[0]
            if at + skip <= f < at + n:
                runs.append(reads)
        if not runs:
            continue
        amp = {1: [], 2: []}
        changes = []
        for reads in runs:
            v = np.array([e[3] for e in reads], float)
            t = np.array([e[1] for e in reads], float) / 1e3
            best = None
            for ph in range(4):
                c = v[ph:ph + (len(v) - ph) // 4 * 4].reshape(-1, 4)
                # high bytes (1, 3) change least from cycle to cycle
                d = np.mean(np.abs(np.diff(c[:, 1]))) + \
                    np.mean(np.abs(np.diff(c[:, 3])))
                if best is None or d < best[0]:
                    best = (d, ph, c, t[ph:ph + len(c) * 4].reshape(-1, 4))
            _d, ph, c, tc = best
            w1 = c[:, 1] * 256 + c[:, 0] - 32768
            w2 = c[:, 3] * 256 + c[:, 2] - 32768
            amp[1].append(np.std(w1))
            amp[2].append(np.std(w2))
            for w, tt in ((w1, tc[:, 0]), (w2, tc[:, 2])):
                ch = np.nonzero(np.diff(w) != 0)[0]
                changes += list(np.diff(tt[ch]))
        ch = np.array(changes)
        print("  %-10s %2d runs: word 1 %.0f rms, word 2 %.0f rms (of"
              " 32768); a word changes every %s us (5/25/50/75/95%%)" % (
                  name, len(runs), np.mean(amp[1]), np.mean(amp[2]),
                  " ".join("%.0f" % q for q in np.percentile(ch, [5, 25, 50,
                                                                  75, 95]))
                  if len(ch) else "-"))


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
