#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
segresp: any take's segments as levels.py and drift.py give round 16's:
each segment's 2x2 response in M/S terms and its coherence, with each
segment's delay taken out (the M path's phase slope for the segments the
effect leaves M alone in, the time interpolation for the mono mode's at
levels over 0Fh), saved under emufit4.py's names (off, nXX, mXX).

Usage:
  segresp.py TAKE.wav VECTORDIR NAME OUT.npz
"""
import json
import os
import re
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import drift  # noqa: E402
import hs  # noqa: E402
from hs import s3dfit  # noqa: E402

RATE = 48000


def name_of(seg_name, writes):
    """emufit4's name for a segment from its 52h and 50h writes"""
    r52 = re.search(r"52=([0-9A-F]{2})", writes)
    r50 = re.search(r"50=([0-9A-F]{2})", writes)
    if not r50 or not r52:
        return None
    v50, v52 = int(r50.group(1), 16), int(r52.group(1), 16) & 0x3F
    if v50 & 0x0C != 0x0C:
        return "off" + seg_name
    if v50 & 1:
        return None                     # the limit on: not this fit's
    return ("m" if v50 & 2 else "n") + "%02X" % v52


def main(take, vecdir, name, out):
    _r, x = s3dfit.read_wav(os.path.join(vecdir, name + ".wav"))
    info = json.load(open(os.path.join(vecdir, name + ".json")))
    _r, rec = s3dfit.read_wav(take)
    y, al = s3dfit.align(rec, info, RATE)
    skip = int(info["skip_s"] * RATE)
    names, hh, coh, times = [], [], [], []
    for at, n, seg, writes in info["segments"]:
        nm = name_of(seg, writes)
        if nm is None:
            continue
        f, h, c = hs.segment_h(x[at + skip:at + n], y[at + skip:at + n])
        names.append(nm)
        hh.append(h)
        coh.append(c)
        times.append((at + (skip + n) / 2) / RATE)
    hh, times = np.array(hh), np.array(times)
    ref = hh[[k for k, n in enumerate(names) if n.startswith("off")][0]]
    use = [(0, 0) if (n.startswith("off") or n[0] == "n" or
                      int(n[1:], 16) <= 0x0F) else None for n in names]
    d = drift.segment_delays(f, hh, ref, times, use)
    for n, t, dd in zip(names, times, d):
        print("%-8s %6.1f s  %+6.2f us" % (n, t, dd * 1e6))
    np.savez(out, f=f, h=drift.undrift(f, hh, d), coh=np.array(coh),
             names=np.array(names), times=times, d=d)
    print("saved", out)


if __name__ == "__main__":
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    main(*sys.argv[1:])
