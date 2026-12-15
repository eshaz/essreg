# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""a simulated take of a vector: S through 1 + B e^-sT, a clock offset, a delay, noise."""
import os
import sys
import numpy as np
sys.path.insert(0, os.environ.get(
    'S3D_TOOLS', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')))
import sigan  # noqa
from recan import read_wav  # noqa


def effect(x, rate, on=True, mono=False):
    n = sigan.next_pow2(len(x) + 4096)
    f = np.fft.rfftfreq(n, 1.0 / rate)
    s = 2j * np.pi * f
    a, b = 2 * np.pi * 368.0, 2 * np.pi * 551.0
    bp = 6.87 * (a + b) * s / ((s + a) * (s + b)) * np.exp(-s * 5e-6)
    m = (x[:, 0] + x[:, 1]) / 2
    sd = (x[:, 0] - x[:, 1]) / 2
    if not on:
        return x
    src = m if mono else sd
    so = np.fft.irfft(np.fft.rfft(sd, n) + np.fft.rfft(src, n) * bp, n)[:len(x)]
    return np.column_stack([m + so, m - so])


def main():
    vec, out, on = sys.argv[1], sys.argv[2], sys.argv[3] in ('on', 'mono')
    rate, x = read_wav(vec)
    y = effect(x, rate, on, sys.argv[3] == 'mono')
    # the recorder: starts 0.21 s early, its clock 244.7 ppm slow of the player's
    pad = np.zeros((int(0.21 * rate), 2))
    y = np.vstack([pad, y, pad])
    rho = 1 / (1 + 244.7e-6)
    n = int(len(y) / rho) - 10
    z = sigan.warp(y, 0.37, rho, n)
    z += 1e-5 * np.random.RandomState(1).standard_normal(z.shape)
    q = np.clip(np.rint(z * 8388608), -8388608, 8388607).astype(np.int32)
    b = np.zeros((len(q), 2, 3), np.uint8)
    for k in range(3):
        b[:, :, k] = (q >> (8 * k)) & 0xff
    import wave
    w = wave.open(out, 'wb')
    w.setnchannels(2)
    w.setsampwidth(3)
    w.setframerate(rate)
    w.writeframes(b.tobytes())
    w.close()


main()
