# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""5Eh and 5Ch bit 7 over a probe take: 5Eh's value and 5Ch's duty in
windows, against the S tone's gain and the probe's steps"""
import json
import os
import sys
import numpy as np
sys.path.insert(0, os.environ.get(
    'S3D_TOOLS', os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')))
import s3dfit  # noqa
from recan import read_wav  # noqa

vec, take, log = sys.argv[1:4]
win_s = float(sys.argv[4]) if len(sys.argv) > 4 else 0.25
rate, x = read_wav(vec)
info = json.load(open(vec[:-4] + '.json'))
st, ws = [], {}
for line in open(log):
    w = line.split()
    if w[:2] == ['S', 'p']:
        st.append((int(w[2]), int(w[3]) - int(w[4])))
    elif w and w[0] == 'w':
        ws.setdefault(int(w[2], 16), []).append((int(w[1]), int(w[3], 16)))
t, f = np.array(st, float).T
body = info['segments'][0][0]


def sec(tn):
    return (np.interp(tn, t, f) - body) / rate


_r, rec = read_wav(take)
y, al = s3dfit.align(rec, info, rate)
tr = s3dfit.an_tones(y, x, info, rate)


def track(key, s):
    at = tr[key + '_at']
    i = np.clip(np.searchsorted(at, body + np.asarray(s) * rate), 0, len(at) - 1)
    return s3dfit.db(tr[key][i])


# 5Eh as a step function (logged on change); 5Ch's samples: the 2 ms scan
# logs only changes, so rebuild its value at each scan from the changes
e = np.array([(sec(a), v) for a, v in ws[0x5E]])
c = np.array([(sec(a), v) for a, v in ws[0x5C]])
steps = info['steps']
edges = np.cumsum([0] + [s[0] for s in steps])
print('   time    5Eh   5Ch=80 share   S1000 dB  M400 dB   step')
for s0 in np.arange(-0.5, edges[-1] + 0.5, win_s):
    s1 = s0 + win_s
    # 5Eh at the window's end
    k = np.searchsorted(e[:, 0], s1) - 1
    ev = int(e[k, 1]) if k >= 0 else -1
    # time share of 5Ch=80 within the window
    k0 = max(np.searchsorted(c[:, 0], s0) - 1, 0)
    k1 = np.searchsorted(c[:, 0], s1)
    seg = c[k0:k1 + 1]
    on = 0.0
    for i in range(len(seg)):
        a = max(seg[i, 0], s0)
        b = min(seg[i + 1, 0] if i + 1 < len(seg) else s1, s1)
        if b > a and seg[i, 1] == 0x80:
            on += b - a
    share = on / win_s
    si = int(np.searchsorted(edges, s1, side='right')) - 1
    stx = ''
    if 0 <= si < len(steps):
        sdb, mon = steps[si][1], steps[si][2]
        stx = 'S %s M %s' % ('off' if sdb is None else '%d' % sdb,
                             'on' if mon else 'off')
    print('%7.2f   %4s   %8.2f   %8.2f %8.2f   %s' % (
        s1, '%02X' % ev if ev >= 0 else '--', share,
        track('S1000', s1 - 0.01), track('M400', s1 - 0.01), stx))
