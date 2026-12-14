# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""a multitone take's S and M bins in windows of one period, every hop
frames, around the body's start: the response over time at a fine step"""
import json
import os
import sys
import numpy as np
sys.path.insert(0, os.environ.get(
    'S3D_TOOLS', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')))
import s3dfit  # noqa
from recan import read_wav  # noqa

vec, take = sys.argv[1:3]
t0, t1, hop = float(sys.argv[3]), float(sys.argv[4]), int(sys.argv[5])
rate, x = read_wav(vec)
info = json.load(open(vec[:-4] + '.json'))
_r, rec = read_wav(take)
y, al = s3dfit.align(rec, info, rate)
per = info['period']
start = info['segments'][0][0]
ym, ys = s3dfit.ms_of(y)
mk = np.array([b[0] for b in info['m_bins']])
mx = np.array([complex(b[1], b[2]) for b in info['m_bins']])
sk = np.array([b[0] for b in info['s_bins']])
sx = np.array([complex(b[1], b[2]) for b in info['s_bins']])
fs = sk * rate / per
fm = mk * rate / per
cs = [int(np.argmin(abs(fs - h))) for h in (164, 445, 2039, 5039)]
cm = [int(np.argmin(abs(fm - h))) for h in (211, 492, 1992)]
print('    ms ' + ''.join('  SS%5.0f' % fs[c] for c in cs) +
      ''.join('  MS%5.0f' % fm[c] for c in cm) +
      ''.join('  MM%5.0f' % fm[c] for c in cm))
for a in range(start + int(t0 * rate), start + int(t1 * rate), hop):
    sh = (a - start) % per
    fm_ = np.fft.rfft(ym[a:a + per]) / (per / 2)
    fs_ = np.fft.rfft(ys[a:a + per]) / (per / 2)
    rot = np.exp(2j * np.pi * np.arange(len(fm_)) * sh / per)
    ss = fs_[sk] / (sx * rot[sk])
    ms = fs_[mk] / (mx * rot[mk])
    mm = fm_[mk] / (mx * rot[mk])
    ms_ = (a + per / 2 - start) / rate * 1e3
    print('%6.1f ' % ms_ + ''.join('%9.2f' % s3dfit.db(ss[c]) for c in cs) +
          ''.join('%9.2f' % s3dfit.db(ms[c]) for c in cm) +
          ''.join('%9.2f' % s3dfit.db(mm[c]) for c in cm))
