# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""what drives the limit in the band takes: the side parts' level in the
periods where each centre part plays against those where it doesn't

usage: drivers.py DIR VECTORDIR
"""
import glob
import json
import os
import re
import sys
import numpy as np

d = sys.argv[1]
info = json.load(open(os.path.join(sys.argv[2], 'band.json')))
rh = {p['name']: np.array(p['rhythm']) for p in info['parts']}
ref = np.load(os.path.join(d, 'band-off.npz'))
print('gtr_l level (dB re effect off) with each centre part on / off, and the difference')
print('%-14s' % 'take' + ''.join('%22s' % c for c in ('kick', 'snare', 'vocal', 'gtr_r')))
for f in sorted(glob.glob(os.path.join(d, 'band-r*-f*.npz')),
                key=lambda p: tuple(int(v) for v in
                                    re.findall(r'\d+', os.path.basename(p)))):
    t = np.load(f)
    g = t['gtr_l_level'] - np.nanmean(ref['gtr_l_level'])
    n = len(g)
    # leave out each beat's first periods after a change, where the limit moves
    row = []
    for c in ('kick', 'snare', 'vocal', 'gtr_r'):
        r = rh[c][:n] > 0
        a, b = np.nanmean(g[r]), np.nanmean(g[~r])
        row.append('%6.2f /%6.2f %+6.2f' % (a, b, a - b))
    print('%-14s' % os.path.basename(f)[5:-4] + ''.join('%22s' % x for x in row))
