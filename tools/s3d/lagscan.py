# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""the lag of a recording against its vector in chunks, to find dropped or
added frames"""
import os
import sys
import numpy as np
sys.path.insert(0, os.environ.get(
    'S3D_TOOLS', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')))
import s3dfit  # noqa
from recan import read_wav  # noqa

vec, take = sys.argv[1:3]
rate, x = read_wav(vec)
_r, rec = read_wav(take)
xm = x[:, 0]
ym = (rec[:, 0] + rec[:, 1]) / 2
chunk = int(0.5 * rate)
for st in range(0, len(xm) - chunk, chunk):
    seg = xm[st:st + chunk]
    if np.sqrt(np.mean(seg ** 2)) < 1e-4:
        continue
    lo = max(st - 2000, 0)
    hi = min(st + chunk + 4000, len(ym))
    pos, q = s3dfit.find(seg, ym, lo, hi)
    if pos is None:
        continue
    print("%7.2f s  lag %10.2f  strength %.2f" % (st / rate, pos - st, q))
