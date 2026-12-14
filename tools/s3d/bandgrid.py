# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""the band's parts across the grid of the limit's two levels: each part's
level against the effect-off take, and how much it moves (pumping), per
rise level (rows) and fall level (columns); and 5Eh's mean and range"""
import glob
import os
import re
import sys
import numpy as np

d = sys.argv[1]
ref = np.load(os.path.join(d, 'band-off.npz'))
names = [str(n) for n in ref['names']]
takes = {}
for f in glob.glob(os.path.join(d, 'band-r*-f*.npz')):
    m = re.search(r'band-r(\d+)-f(\d+)\.npz', f)
    takes[(int(m.group(1)), int(m.group(2)))] = np.load(f)
on = np.load(os.path.join(d, 'band-on.npz')) \
    if os.path.exists(os.path.join(d, 'band-on.npz')) else None
rs = sorted(set(k[0] for k in takes))
fs = sorted(set(k[1] for k in takes))


def gain5e(path):
    """5Eh's values over the take's body, each weighted by how long it
    held (the watch logs changes only): mean, 10th and 90th percentile"""
    tv, end = [], None
    for line in open(path):
        w = line.split()
        if w and w[0] == 'w' and w[2] == '5E':
            tv.append((int(w[1]), int(w[3], 16)))
        elif w[:2] == ['T', 'end']:
            end = int(w[2])
    if len(tv) < 2:
        return np.array([tv[0][1] if tv else 0]), np.ones(1)
    # skip the first 2 s, the markers and the start of the body
    t0 = tv[0][0] + 2000000000
    t = np.array([a for a, _v in tv] + [end or tv[-1][0]], float)
    v = np.array([b for _a, b in tv], float)
    dt = np.diff(np.maximum(t, t0))
    return v, dt


for name in names:
    base = np.nanmean(ref[name + '_level'])
    print('== %s: level against the effect off (dB); in brackets its spread'
          ' over time' % name)
    if on is not None:
        print('   limit off: %+6.2f [%.2f]   width %+6.2f dB' % (
            np.nanmean(on[name + '_level']) - base, np.nanstd(on[name + '_level']),
            np.nanmean(on[name + '_width'])))
    print('   rise\\fall ' + ''.join('%14d' % f for f in fs))
    for r in rs:
        row = []
        for f in fs:
            t = takes.get((r, f))
            if t is None:
                row.append('%14s' % '-')
                continue
            lv = t[name + '_level']
            row.append('%+8.2f [%4.1f]' % (np.nanmean(lv) - base, np.nanstd(lv)))
        print('   %9d ' % r + ''.join(row))
print('== 5Eh (the gain, 4 x 52h = FCh full): mean and 10-90%% range in the body')
print('   rise\\fall ' + ''.join('%14d' % f for f in fs))
for r in rs:
    row = []
    for f in fs:
        p = os.path.join(d, 'band-r%d-f%d.log' % (r, f))
        if not os.path.exists(p):
            row.append('%14s' % '-')
            continue
        v, dt = gain5e(p)
        if dt.sum() <= 0:
            row.append('%14s' % '?')
            continue
        o = np.argsort(v)
        c = np.cumsum(dt[o]) / dt.sum()
        p10, p90 = v[o][np.searchsorted(c, 0.1)], \
            v[o][min(np.searchsorted(c, 0.9), len(v) - 1)]
        row.append('%6.0f %3.0f-%3.0f' % (np.sum(v * dt) / dt.sum(), p10, p90))
    print('   %9d ' % r + ''.join(row))
