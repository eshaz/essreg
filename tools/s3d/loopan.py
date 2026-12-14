#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""loopan: s3dloop's takes, the processor's output fed back through the host:
the echoes after each burst of the program, their mid's and side's levels,
and how the side grows against the mid from echo to echo.

usage: loopan.py TAKE.wav MARKS.json [TAKE2.wav ...]
"""
import json
import sys
import wave

import numpy as np

FS = 48000


def read(path):
    w = wave.open(path)
    x = np.frombuffer(w.readframes(w.getnframes()), "<i2").reshape(-1, 2)
    return x.astype(float) / 32768


def period(x, start):
    """the echoes' spacing: the strongest repeat of the first burst's
    envelope from 100 to 400 ms after it"""
    e = np.abs(x[start:start + int(1.0 * FS)]).sum(axis=1)
    e = np.convolve(e, np.ones(96) / 96, mode="same")
    a = e[:int(0.06 * FS)] - e[:int(0.06 * FS)].mean()
    best, lag = 0, 0
    for k in range(int(0.1 * FS), int(0.4 * FS)):
        b = e[k:k + len(a)] - e[k:k + len(a)].mean()
        c = float(a @ b) / (np.linalg.norm(a) * np.linalg.norm(b) + 1e-12)
        if c > best:
            best, lag = c, k
    return lag


def main(marks_path, takes):
    marks = json.load(open(marks_path))
    for take in takes:
        x = read(take)
        m, s = (x[:, 0] + x[:, 1]) / 2, (x[:, 0] - x[:, 1]) / 2
        # where the first burst comes back first: its own latency
        e = np.abs(x).sum(axis=1)
        first = int(np.argmax(e[:int(0.6 * FS) + 24000] > 0.02))
        lat = first - marks["left burst"]
        T = period(x, first)
        print("== %s: first burst %d ms after its mark, echoes %.1f ms apart"
              % (take, round(lat / 48), T / 48))
        for name, at in marks.items():
            t0 = at + lat
            print("  %s: echo  M dB    S dB    S/M dB" % name)
            for k in range(0, 12):
                a = t0 + k * T
                seg = slice(a, a + int(0.06 * FS))
                if seg.stop > len(x):
                    break
                lm = 10 * np.log10(np.mean(m[seg] ** 2) + 1e-12)
                ls = 10 * np.log10(np.mean(s[seg] ** 2) + 1e-12)
                if max(lm, ls) < -75:
                    break
                print("    %2d  %7.1f %7.1f %+7.1f" % (k, lm, ls, ls - lm))


if __name__ == "__main__":
    if len(sys.argv) < 3:
        sys.exit(__doc__)
    main(sys.argv[2], [sys.argv[1]] + sys.argv[3:])
