#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
dcclicks: the attenuator's clicks, one for each step of the gain counter
in a slow release in silence (s3doracle.py's dc query, recorded by the
VX), and the DC offsets they come from.

Usage:
  dcclicks.py DIR [LOG...]   DIR holds rec.wav and rec.log, and the
                             probe's logs (a-dc.log by default)

Notes:

The probe reads 5Eh every 20 ms, so each step of the counter (one every
186 ms) is known within 20 ms; the click is the S's largest excursion in
that window, after a high-pass at 20 Hz, and its size is the step of the
S's mean across it, from 60 ms before to 60 ms after with 5 ms left out
around the step, under a low-pass at 200 Hz: the step of DC that the
VX's coupling turns into a click. The DC at the output is fitted as an
upstream offset through the attenuator plus one offset for each of its
switched sections: DC(c) = u * g(c) + sum over bits of b_k * bit_k(c),
with g(c) = 10^(-0.1875 (252 - c) / 20).
"""
import os
import sys

import numpy as np
from scipy.signal import butter, sosfiltfilt

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import orcaudio  # noqa: E402

RATE = 48000


def main(d, *logs):
    x = orcaudio.read24(os.path.join(d, "rec.wav"))
    frame_at = orcaudio.capture_clock(os.path.join(d, "rec.log"))
    sos = butter(2, 20, "highpass", fs=RATE, output="sos")
    s = sosfiltfilt(sos, (x[:, 0] - x[:, 1]) / 2)
    lp = sosfiltfilt(butter(2, 200, "lowpass", fs=RATE, output="sos"),
                     (x[:, 0] - x[:, 1]) / 2)
    steps = []
    for log in logs or ["a-dc.log"]:
        steps += release_steps(os.path.join(d, log), frame_at, s, lp)
    report(steps, s)


def release_steps(path, frame_at, s, lp):
    t0, reads, inrel = None, [], False
    for line in open(path):
        w = line.split()
        if not w:
            continue
        if w[0] == "H":
            sec, nsec = w[-1].split(".")
            t0 = int(sec) * 10 ** 9 + int(nsec)
        elif w[0] == "M":
            inrel = " ".join(w[2:]) == "dc release"
        elif w[0] == "R" and inrel:
            reads.append((frame_at(t0 + int(w[1]) * 1000), int(w[3], 16)))
    steps = []
    for (f0, c0), (f1, c1) in zip(reads, reads[1:]):
        if c1 == c0 + 1:
            a, b = int(f0) - 480, int(f1) + 480
            seg = np.abs(s[a:b])
            on = a + int(np.argmax(seg))
            size = (np.mean(lp[on + 240:on + 2880]) -
                    np.mean(lp[on - 2880:on - 240]))
            steps.append((c0, on, s[on], size))
    return steps


def report(steps, s):
    print("%d single steps found" % len(steps))
    noise = np.median(np.abs(s)) * 1.4826
    print("S's noise %.2e (%.1f dBFS)" % (noise, 20 * np.log10(noise)))
    cs = np.array([p[0] for p in steps])
    size = np.array([p[3] for p in steps])
    peak = np.array([p[2] for p in steps])
    for c, pk, sz in zip(cs, peak, size):
        if c % 16 == 15 or c in (126, 127, 128, 62, 63, 64):
            print("  %02X->%02X peak %+.2e (%.1f dB over the noise), step"
                  " %+.3e" % (c, c + 1, pk, 20 * np.log10(abs(pk) / noise),
                              sz))

    def dc(c, u, b):
        g = 10 ** (-0.1875 * (252 - c) / 20)
        bits = (c[:, None] >> np.arange(8)) & 1
        return u * g + bits @ b

    # the steps: DC(c + 1) - DC(c), by least squares
    gstep = (10 ** (-0.1875 * (252 - cs - 1) / 20) -
             10 ** (-0.1875 * (252 - cs) / 20))
    bstep = (((cs[:, None] + 1) >> np.arange(8)) & 1) - \
        ((cs[:, None] >> np.arange(8)) & 1)
    m = np.column_stack([gstep, bstep])
    sol, *_ = np.linalg.lstsq(m, size, rcond=None)
    fit = m @ sol
    print("\nfit of the step sums: upstream %+.3e, sections %s" % (
        sol[0], " ".join("%+.2e" % v for v in sol[1:])))
    print("rms of the steps %.2e, of what the fit leaves %.2e" %
          (np.sqrt(np.mean(size ** 2)), np.sqrt(np.mean((size - fit) ** 2))))
    del dc


if __name__ == "__main__":
    if len(sys.argv) < 2:
        sys.exit(__doc__)
    main(*sys.argv[1:])
