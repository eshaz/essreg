# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""first look: the effect's M/S response from sigan's IR csvs (on over off)."""
import sys
import numpy as np

RATE = 48000


def load(prefix):
    a = np.genfromtxt(prefix + '-ir.csv', delimiter=',', names=True)
    n = 1 << 16
    h = {}
    for k in ('LtoL', 'LtoR', 'RtoL', 'RtoR'):
        x = np.zeros(n)
        x[:len(a[k])] = a[k]
        h[k] = np.fft.rfft(x)
    f = np.fft.rfftfreq(n, 1.0 / RATE)
    t0 = a['ms'][0] / 1000.0
    ph = np.exp(-2j * np.pi * f * t0)  # the csv starts before zero
    return f, {k: v * ph for k, v in h.items()}


def effect(on, off):
    e = {}
    e['LtoL'] = on['LtoL'] / off['LtoL']
    e['RtoR'] = on['RtoR'] / off['RtoR']
    g = np.sqrt(off['LtoL'] * off['RtoR'])
    e['LtoR'] = on['LtoR'] / g
    e['RtoL'] = on['RtoL'] / g
    ms = {}
    ms['M>M'] = (e['LtoL'] + e['LtoR'] + e['RtoL'] + e['RtoR']) / 2
    ms['S>M'] = (e['LtoL'] + e['LtoR'] - e['RtoL'] - e['RtoR']) / 2
    ms['M>S'] = (e['LtoL'] - e['LtoR'] + e['RtoL'] - e['RtoR']) / 2
    ms['S>S'] = (e['LtoL'] - e['LtoR'] - e['RtoL'] + e['RtoR']) / 2
    return e, ms


def main():
    off = sys.argv[1]
    f, hoff = load(off)
    pts = (31.5, 63, 100, 160, 250, 315, 400, 450, 500, 630, 800, 1000, 1600,
           2500, 4000, 6300, 10000, 16000)
    idx = [int(np.argmin(abs(f - p))) for p in pts]
    for on in sys.argv[2:]:
        _, hon = load(on)
        e, ms = effect(hon, hoff)
        print('==', on.split('/')[-1], ' (dB, deg)')
        print('    Hz' + ''.join('%15s' % k for k in ('S>S', 'M>S', 'S>M', 'M>M',
                                                      'L>L', 'R>R')))
        for p, i in zip(pts, idx):
            row = '%6g' % p
            for k in ('S>S', 'M>S', 'S>M', 'M>M'):
                v = ms[k][i]
                row += '%9.2f %5.0f' % (20 * np.log10(abs(v) + 1e-12),
                                        np.degrees(np.angle(v)))
            for k in ('LtoL', 'RtoR'):
                v = e[k][i]
                row += '%9.2f %5.0f' % (20 * np.log10(abs(v) + 1e-12),
                                        np.degrees(np.angle(v)))
            print(row)
        s = ms['S>S']
        band = (f > 20) & (f < 20000)
        k = np.argmax(abs(s[band]))
        print('S>S peak %.2f dB at %.0f Hz' % (20 * np.log10(abs(s[band][k])),
                                               f[band][k]))


def realign():
    """take out each on-take's alignment error, from M>M's phase slope."""
    off = sys.argv[1]
    f, hoff = load(off)
    band = (f > 200) & (f < 16000)
    for on in sys.argv[2:]:
        _, hon = load(on)
        e, ms = effect(hon, hoff)
        ph = np.unwrap(np.angle(ms['M>M'][band]))
        w = np.abs(ms['M>M'][band])
        tau = np.polyfit(2 * np.pi * f[band], ph, 1, w=w)[0]
        rot = np.exp(-1j * 2 * np.pi * f * tau)
        s = ms['S>S'] * rot
        m = ms['M>M'] * rot
        print('== %s: M>M slope %.2f us' % (on.split('/')[-1], -tau * 1e6))
        for p in (100, 450, 1000, 2500, 4000, 6300, 10000, 16000):
            i = int(np.argmin(abs(f - p)))
            print('  %6g Hz  S>S %6.2f dB %6.1f deg   M>M %5.2f dB %5.1f deg' % (
                p, 20 * np.log10(abs(s[i])), np.degrees(np.angle(s[i])),
                20 * np.log10(abs(m[i])), np.degrees(np.angle(m[i]))))


if __import__("os").environ.get("REALIGN"):
    realign()
else:
    main()
