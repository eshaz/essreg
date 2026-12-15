# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""first look: mono mode on the Mic path, from sigan's per-channel IR csvs."""
import re
import sys
import numpy as np

RATE = 48000
N = 1 << 16


def frame0(txt):
    m = re.search(r'\(([-0-9.]+) frames\)', open(txt).read())
    return float(m.group(1))


def load(prefix):
    a = np.genfromtxt(prefix + '-ir.csv', delimiter=',', names=True)
    x = np.zeros(N)
    x[:len(a['LRtoo'])] = a['LRtoo']
    f = np.fft.rfftfreq(N, 1.0 / RATE)
    h = np.fft.rfft(x) * np.exp(-2j * np.pi * f * a['ms'][0] / 1000.0)
    return f, h, frame0(prefix + '.txt')


def take(base):
    f, h0, a0 = load(base + '-c0')
    _, h1, a1 = load(base + '-c1')
    # put channel 1 on channel 0's time base
    h1 = h1 * np.exp(-2j * np.pi * f * (a0 - a1) / RATE)
    return f, h0, h1


def main():
    d = sys.argv[1]
    f, r0, r1 = take(d + '/an-mic-off')
    pts = (31.5, 63, 100, 160, 250, 315, 400, 450, 500, 630, 800, 1000, 1600,
           2500, 4000, 6300, 10000, 16000)
    idx = [int(np.argmin(abs(f - p))) for p in pts]
    ref = (r0 + r1) / 2
    print('off: L vs R of the reference, dB:', ' '.join(
        '%.2f' % (20 * np.log10(abs(r0[i] / r1[i]))) for i in idx[::3]))
    for t in ('mic-on', 'mic-mono'):
        _, h0, h1 = take(d + '/an-' + t)
        m = (h0 + h1) / 2 / ref
        s = (h0 - h1) / 2 / ref
        print('==', t, ' M>M and M>S (dB, deg)')
        for p, i in zip(pts, idx):
            print('%6g %8.2f %5.0f %8.2f %5.0f' % (
                p, 20 * np.log10(abs(m[i])), np.degrees(np.angle(m[i])),
                20 * np.log10(abs(s[i]) + 1e-12), np.degrees(np.angle(s[i]))))
        band = (f > 50) & (f < 5000)
        k = np.argmax(abs(s[band]))
        print('M>S peak %.2f dB at %.0f Hz' % (20 * np.log10(abs(s[band][k])),
                                               f[band][k]))


main()
