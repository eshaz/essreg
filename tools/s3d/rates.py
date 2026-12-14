# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""the limit's fall and rise from 5Eh in the rates takes: the counter's
steps a second while it falls and while it rises, against 22050 / 16 /
(n + 1) and the same over (h + 1)"""
import glob
import os
import re
import sys
import numpy as np

d = sys.argv[1]
base = 22050.0 / 16
print('  58h   n  h   fall steps/s (model)      rise steps/s (model)')
for path in sorted(glob.glob(os.path.join(d, 'rates-*.log')),
                   key=lambda p: int(re.search(r'rates-(\d+)', p).group(1))):
    v58 = int(re.search(r'rates-(\d+)', path).group(1))
    n, h = v58 & 15, v58 >> 4
    tv = []
    for line in open(path):
        w = line.split()
        if w and w[0] == 'w' and w[2] == '5E':
            tv.append((int(w[1]) / 1e9, int(w[3], 16)))
    tv = np.array(tv)
    if len(tv) < 10:
        print('%5d: too few 5Eh changes' % v58)
        continue
    dv = np.diff(tv[:, 1])
    dt = np.diff(tv[:, 0])
    # runs of single steps down and up: the time per step
    down = dt[1:][(dv[1:] == -1) & (dv[:-1] == -1)]
    up = dt[1:][(dv[1:] == 1) & (dv[:-1] == 1)]
    fall = 1 / np.median(down) if len(down) > 5 else float('nan')
    rise = 1 / np.median(up) if len(up) > 5 else float('nan')
    print('%5d %3d %2d   %9.1f (%9.1f)       %9.2f (%9.2f)' % (
        v58, n, h, fall, base / (n + 1), rise, base / (n + 1) / (h + 1)))
