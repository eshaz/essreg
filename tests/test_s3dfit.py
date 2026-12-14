# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""tools/s3dfit.py, the analysis of a take of the 3-D effect, on takes made
from tools/s3dvec.py's vectors: the vector through a model of the effect
(S through 1 + B e^-sT, B a band-pass of two real poles, as the ES1869
measured), then a recorder that starts early and runs 244.7 ppm slow of
the player, with noise. The analysis has to find the clocks, the effect's
response and the monitor's M to S, each to a hundredth of a dB.

usage: python3 -m unittest tests.test_s3dfit   (needs numpy)
"""

import os
import sys
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "tools"))

try:
    import numpy as np
    import s3dfit
    import s3dvec
    import sigan
except ImportError:             # the analysis needs numpy
    np = s3dfit = s3dvec = sigan = None

RATE = 48000
PPM = 244.7                     # the VX Pocket against Audio 2, measured
LATE = 0.21                     # s the recorder starts before the player
POLES = (368.0, 551.0)          # Hz, the band-pass B
CENTER = 6.87                   # B's gain at its center
DELAY = 5e-6                    # s, of B against the direct S


def band(f):
    """B at f Hz"""
    s = 2j * np.pi * f
    a, b = (2 * np.pi * p for p in POLES)
    return CENTER * (a + b) * s / ((s + a) * (s + b)) * np.exp(-s * DELAY)


def effect(x, monitor=False):
    """frames through the model: S plus B of S, or of M with the monitor on"""
    n = sigan.next_pow2(len(x) + 4096)
    f = np.fft.rfftfreq(n, 1.0 / RATE)
    m, s = (x[:, 0] + x[:, 1]) / 2, (x[:, 0] - x[:, 1]) / 2
    src = np.fft.rfft(m if monitor else s, n)
    so = np.fft.irfft(np.fft.rfft(s, n) + src * band(f), n)[:len(x)]
    return np.column_stack([m + so, m - so])


def record(y):
    """y as the VX Pocket records it"""
    pad = np.zeros((int(LATE * RATE), 2))
    y = np.vstack([pad, y, pad])
    rho = 1 / (1 + PPM * 1e-6)
    z = sigan.warp(y, 0.37, rho, int(len(y) / rho) - 10)
    return z + 1e-5 * np.random.RandomState(1).standard_normal(z.shape)


@unittest.skipIf(np is None, "needs numpy")
class AnalysisTest(unittest.TestCase):

    def take(self, name, on=True, monitor=False):
        out, info, _sched = s3dvec.VECTORS[name]()
        info.update(frames=len(out))
        rec = record(effect(out, monitor) if on else out)
        y, al = s3dfit.align(rec, info, RATE)
        return out, info, y, al

    def test_clock_and_start(self):
        """the markers give the recorder's clock and start exactly"""
        _x, _i, _y, al = self.take("cal")
        self.assertAlmostEqual((al["rho"] - 1) * 1e6, PPM, delta=0.01)
        start = (LATE * RATE + 0.3 * RATE - 0.37) * (1 + PPM * 1e-6)
        self.assertAlmostEqual(al["start"], start, delta=0.05)

    def test_sweeps(self):
        """the sweeps give S through 1 + B and M alone, across the band"""
        x, info, y, _al = self.take("cal")
        res = s3dfit.an_sweeps(y, x, info, RATE)
        f = res["f"]
        for hz in (100, 450, 2500, 6300):
            i = int(np.argmin(abs(f - hz)))
            want = 1 + band(f[i])
            self.assertAlmostEqual(s3dfit.db(res["SS"][i]),
                                   s3dfit.db(want), delta=0.05, msg=hz)
            self.assertAlmostEqual(s3dfit.db(res["MM"][i]), 0.0, delta=0.05)
            self.assertLess(s3dfit.db(res["MS"][i]), -40.0)

    def test_multitone_monitor(self):
        """the monitor's multitone: M reaches S through B in every
        period, at every level of M"""
        x, info, y, _al = self.take("tfm", monitor=True)
        res = s3dfit.an_multitone(y, x, info, RATE)
        want = s3dfit.db(band(res["m_hz"]))
        for p in (5, 60, 150, 270):
            got = s3dfit.db(res["MS"][p])
            self.assertLess(np.max(np.abs(got - want)[res["m_hz"] < 12000]),
                            0.05, msg=p)
            self.assertLess(np.max(np.abs(s3dfit.db(res["MM"][p]))), 0.05)

    def test_tones(self):
        """the tones' tracks hold the effect's gain at their frequencies"""
        x, info, y, _al = self.take("r1")
        res = s3dfit.an_tones(y, x, info, RATE)
        for kind, hz, _level in info["tones"]:
            v = res["%s%g" % (kind, hz)]
            want = 0.0 if kind == "M" else s3dfit.db(1 + band(hz))
            self.assertAlmostEqual(s3dfit.db(np.median(np.abs(v[100:-100]))),
                                   want, delta=0.05, msg=hz)


if __name__ == "__main__":
    unittest.main()
