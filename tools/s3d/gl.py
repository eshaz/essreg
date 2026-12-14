#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
gl: the 3-D effect's attenuator at every value of the gain counter, from
s3dvec.py's gl vector (S noise while the limit's slowest release carries
5Eh from 0 to FCh) and the take's 5Eh watch.

Usage:
  gl.py TAKE.wav TAKE.log VECTORDIR [NAME]     NAME gl (default) or gl2

Notes:

For each counter value that held 100 ms or more, the S path's response
over its span gives the effect's own part, E_c = H_c - H_off at 300 to
700 Hz, which is compared with E at FCh. The attenuator is then fitted as
eight switched sections, one for each bit of the counter, in dB: gain(c) =
G - sum over the bits that are 0 of a_k, where an ideal one has a_k =
0.1875 * 2^k dB.
"""
import json
import os
import sys

import numpy as np
from scipy import signal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import xeig  # noqa: E402
from hs import s3dfit  # noqa: E402

RATE = 48000
NPERSEG = 2048
BAND = (300.0, 700.0)


def h_s(x, y):
    """the S path's response, S in to S out, over a stretch"""
    xs = (x[:, 0] - x[:, 1]) / 2
    ys = (y[:, 0] - y[:, 1]) / 2
    f, sxy = signal.csd(xs, ys, RATE, nperseg=NPERSEG)
    _f, sxx = signal.welch(xs, RATE, nperseg=NPERSEG)
    return f, sxy / sxx


def main(take, logpath, vecdir, name="gl"):
    _r, x = s3dfit.read_wav(os.path.join(vecdir, name + ".wav"))
    info = json.load(open(os.path.join(vecdir, name + ".json")))
    _r, rec = s3dfit.read_wav(take)
    y, al = s3dfit.align(rec, info, RATE)
    print("aligned: start %.2f, clock ratio %.8f" % (al["start"], al["rho"]))
    parts = info["parts"]
    passes = [""] if "off" in parts else sorted(
        {k[3:] for k in parts if k.startswith("off")})
    skip = int(0.3 * RATE)
    cnt = xeig.counter_of(logpath, info)
    e, held = {}, {}
    for ps in passes:
        a, n = parts["off" + ps]
        f, h_off = h_s(x[a + skip:a + n], y[a + skip:a + n])
        band = (f >= BAND[0]) & (f <= BAND[1])
        a, n = parts["rise" + ps]
        for (f0, c), (f1, _c) in zip(cnt, cnt[1:] + [(a + n, None)]):
            lo = max(f0, a) + int(0.01 * RATE)
            hi = min(f1, a + n) - int(0.005 * RATE)
            if hi - lo < int(0.1 * RATE):
                continue
            _f, h = h_s(x[lo:hi], y[lo:hi])
            e.setdefault(c, []).append(h - h_off)
            held[c] = held.get(c, 0) + 1
    e = {c: np.mean(v, axis=0) for c, v in e.items()}
    print("%d counter values held 100 ms or more in the release (%d"
          " passes, %d values in more than one)" % (
              len(e), len(passes), sum(1 for v in held.values() if v > 1)))
    # the reference: FCh, or the highest value that held (the limit can
    # stop the release short of full with the noise all in the band)
    top = 0xFC if 0xFC in e else max(e)
    print("reference %02Xh" % top)
    ref = e[top]
    rows = []
    for c in sorted(e):
        r = e[c][band] / ref[band]
        g = np.mean(np.abs(r))
        rows.append((c, 20 * np.log10(g), np.degrees(np.angle(np.mean(r)))))
    print("\n  c    dB     ideal   error  phase")
    for c, d, ph in rows:
        ideal = -0.1875 * (top - c)
        print("  %02X %7.2f %7.2f %+6.2f %+6.1f" %
              (c, d, ideal, d - ideal, ph))
    # the sections: dB = G - sum (1 - bit_k) a_k, by least squares, with
    # the low values (under -40 dB, near the floor) weighed less
    cs = np.array([r[0] for r in rows])
    d = np.array([r[1] for r in rows])
    bits = ((cs[:, None] >> np.arange(8)) & 1).astype(float)
    w = np.where(d > -40, 1.0, 0.2)
    m = np.column_stack([np.ones(len(cs)), -(1 - bits)])
    sol, *_ = np.linalg.lstsq(m * w[:, None], d * w, rcond=None)
    fit = m @ sol
    print("\nsections, dB (ideal 0.1875 * 2^k):")
    for k in range(8):
        print("  bit %d: %7.3f  (ideal %7.3f, %+.3f)" %
              (k, sol[1 + k], 0.1875 * 2 ** k, sol[1 + k] - 0.1875 * 2 ** k))
    print("  rms error of the fit: %.3f dB over %d values (%.3f above -40)"
          % (np.sqrt(np.mean((fit - d) ** 2)), len(d),
             np.sqrt(np.mean((fit - d)[d > -40] ** 2))))


if __name__ == "__main__":
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    main(*sys.argv[1:])
