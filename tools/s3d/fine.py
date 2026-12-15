# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""fine tracks of r1's S tones around chosen writes: a least-squares fit of
all S tones in short sliding windows"""
import json
import os
import sys
import numpy as np
sys.path.insert(0, os.environ.get(
    'S3D_TOOLS', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')))
import s3dfit  # noqa
from recan import read_wav  # noqa

vec, take, log = sys.argv[1:4]
which = sys.argv[4:]
rate, x = read_wav(vec)
info = json.load(open(vec[:-4] + '.json'))
_r, rec = read_wav(take)
y, al = s3dfit.align(rec, info, rate)
ym, ys = s3dfit.ms_of(y)
acts = s3dfit.log_actions(log)
tones = info['tones']
win, hop = int(0.002 * rate), int(0.0005 * rate)
for b in acts:
    if not any(w in b['text'] for w in which):
        continue
    w0 = int(b['played'])
    print('==', b['text'])
    for chan, z, kinds in (('S', ys, 'S'), ('M', ym, 'M')):
        fs = [t[1] for t in tones]
        lv = {t[1]: 10 ** (t[2] / 20) for t in tones}
        t = np.arange(win) / rate
        rows = []
        for i in range(w0 - int(0.01 * rate), w0 + int(0.3 * rate), hop):
            tt = (i + np.arange(win)) / rate
            A = np.column_stack([f(2 * np.pi * fr * tt) for fr in fs
                                 for f in (np.cos, np.sin)])
            c, *_ = np.linalg.lstsq(A, z[i:i + win], rcond=None)
            amps = [np.hypot(c[2 * k], c[2 * k + 1]) / lv[fr]
                    for k, fr in enumerate(fs)]
            rows.append(((i + win / 2 - w0) / rate * 1e3, amps))
        names = ['%s%g' % (t[0], t[1]) for t in tones]
        keep = [k for k, tn in enumerate(tones) if tn[0] == kinds]
        print('   ms ' + ''.join('%9s' % names[k] for k in keep) +
              '   (%s channel)' % chan)
        step = 1 if len(sys.argv) > 5 else 2
        for ms, amps in rows[::step]:
            if ms > 60 and int(ms * 2) % 20:
                continue
            print('%6.1f ' % ms + ''.join(
                '%9.2f' % (20 * np.log10(max(amps[k], 1e-9))) for k in keep))
