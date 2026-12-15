# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""the registers that s3drun's -w saw change in a take, against the
vector's time and the tones' levels"""
import json
import os
import sys
from collections import defaultdict
import numpy as np
sys.path.insert(0, os.environ.get(
    'S3D_TOOLS', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')))
import s3dfit  # noqa
from recan import read_wav  # noqa

vec, take, log = sys.argv[1:4]
rate, x = read_wav(vec)
info = json.load(open(vec[:-4] + '.json'))
st, ws, acts = [], [], []
for line in open(log):
    w = line.split()
    if w[:2] == ['S', 'p']:
        st.append((int(w[2]), int(w[3]) - int(w[4])))
    elif w and w[0] == 'w':
        ws.append((int(w[1]), int(w[2], 16), int(w[3], 16)))
    elif w and w[0] == 'A' and w[2] != '-':
        acts.append((int(w[2]), ' '.join(w[5:])))
t, f = np.array(st, float).T
body = info['segments'][0][0]


def sec(tn):
    return (np.interp(tn, t, f) - body) / rate


tracks = None
if len(sys.argv) > 4:
    _r, rec = read_wav(take)
    y, al = s3dfit.align(rec, info, rate)
    tracks = s3dfit.an_tones(y, x, info, rate)


def level(key, s):
    at = tracks[key + '_at']
    v = s3dfit.db(tracks[key])
    i = int(np.searchsorted(at, body + s * rate))
    return v[min(i, len(v) - 1)]


hist = defaultdict(list)
for tn, reg, v in ws:
    hist[reg].append((tn, v))
first = {r: h[0][1] for r, h in hist.items()}
print('registers read: %d, values logged: %d' % (len(hist), len(ws)))
changed = [r for r, h in sorted(hist.items()) if len(h) > 1]
print('registers that changed: ' + ' '.join('%02X' % r for r in changed))
for r in changed:
    h = hist[r]
    vals = sorted(set(v for _t, v in h))
    print('== %02Xh: %d changes, values %s' % (
        r, len(h) - 1, ' '.join('%02X' % v for v in vals[:24])))
    for tn, v in h[:int(sys.argv[5]) if len(sys.argv) > 5 else 40]:
        extra = ''
        if tracks is not None:
            extra = '  S1000 %6.2f dB  M400 %6.2f dB' % (
                level('S1000', sec(tn)), level('M400', sec(tn)))
        print('   %8.3f s  %02X%s' % (sec(tn), v, extra))
print('actions:')
for tn, a in acts:
    print('   %8.3f s  %s' % (sec(tn), a))
