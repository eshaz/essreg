# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""52h's step table from the lvl take: for each value, the S>S gain at a
few frequencies and the boost B = S>S / path - 1 at the peak, against the
take's last hold (the effect off)"""
import sys
import numpy as np

r = np.load(sys.argv[1])
per = 12
ss = r['SS']
f = r['s_hz']
holds = ss.shape[0] // per
levels = [63] + [63 - i for i in range(64)] + [-1]
# the mean complex response over each hold's last 8 periods
mean = np.array([ss[h * per + 4:(h + 1) * per].mean(axis=0)
                 for h in range(holds)])
off = mean[-1]
cols = [int(np.argmin(abs(f - hz))) for hz in (164, 445, 1008, 2039, 5039)]
print('52h   S>S/off dB at ' + ' '.join('%7.0f' % f[c] for c in cols) +
      '   |B| dB at 445 Hz  phase   step dB')
prev = None
for h in range(1, holds - 1):
    rel = mean[h] / off
    b = rel[cols[1]] - 1
    bdb = 20 * np.log10(abs(b))
    step = '' if prev is None else '%7.3f' % (prev - bdb)
    print('%3d   %s   %8.2f %8.1f  %s' % (
        levels[h],
        ' '.join('%7.2f' % (20 * np.log10(abs(rel[c]))) for c in cols),
        bdb, np.degrees(np.angle(b)), step))
    prev = bdb
