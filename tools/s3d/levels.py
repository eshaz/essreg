#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
levels: the effect's response at every level the counter settles on, from
s3dvec.py's ls take (52h stepped 3Fh to 00h in the normal and the mono
mode, noise on L and R, the limit off): each step's response against the
effect-off stretches, divided by the attenuator's gain at 4 x 52h (the
measured sections), so that a fixed band-pass gives one curve at every
level; and the table of them for the emulation (levels.npz).

Usage:
  levels.py TAKE.wav VECTORDIR [OUT.npz]
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import hs  # noqa: E402
from hs import s3dfit  # noqa: E402

RATE = 48000
# the attenuator's sections, dB for each counter bit that is 0 (round 5)
SECTIONS = np.array([0.186, 0.386, 0.784, 1.509, 2.978, 5.969, 11.932,
                     24.449])


def gain(c):
    """the attenuator's gain at counter c against FCh"""
    bits = (int(c) >> np.arange(8)) & 1
    full = (0xFC >> np.arange(8)) & 1
    return 10 ** (-(np.sum((1 - bits) * SECTIONS) -
                    np.sum((1 - full) * SECTIONS)) / 20)


def main(take, vecdir, out=None):
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "ls.wav"))
    info = json.load(open(os.path.join(vecdir, "ls.json")))
    _r, rec = s3dfit.read_wav(take)
    y, al = s3dfit.align(rec, info, RATE)
    print("aligned: clock ratio %.8f" % al["rho"])
    skip = int(info["skip_s"] * RATE)
    h, cohs = {}, {}
    for at, n, name, _w in info["segments"]:
        f, hm, c = hs.segment_h(x[at + skip:at + n], y[at + skip:at + n])
        h[name] = hm
        cohs[name] = c
    off = np.mean([h[k] for k in ("off", "off2", "off3")], axis=0)
    fz = [125, 450, 1000, 2000, 4000, 8000, 12000, 15000]
    idx = [np.argmin(np.abs(f - q)) for q in fz]
    table = {"f": f}
    for mode, label in (("n", "normal, S's added path"),
                        ("m", "mono, the path from M into S")):
        print("== %s, over the attenuator's gain, dB (deg) against 3Fh's" %
              label)
        ref = None
        rows = []
        for v in range(0x3F, -1, -1):
            name = "%s%02X" % (mode, v)
            if name not in h:
                continue
            g = gain(4 * v)
            if mode == "n":
                e = h[name][:, 1, 1] / off[:, 1, 1] - 1
            else:
                e = (h[name][:, 1, 0] - off[:, 1, 0]) / off[:, 0, 0]
            shape = e / g
            if ref is None:
                ref = shape
            rows.append((v, e))
            r = shape / ref
            if v % 8 == 7 or v in (0x20, 0x1F, 0x00, 0x01, 0x02):
                print("  52h %02X (g %6.1f dB): %s" % (
                    v, 20 * np.log10(g), " ".join(
                        "%+5.1f(%+4.0f)" % (20 * np.log10(abs(r[i]) + 1e-9),
                                            np.degrees(np.angle(r[i])))
                        for i in idx)))
        table[mode] = np.array([e for _v, e in rows])
        table[mode + "_levels"] = np.array([v for v, _e in rows])
    names = [sg[2] for sg in info["segments"]]
    table["names"] = np.array(names)
    table["h"] = np.array([h[k] for k in names])
    table["coh"] = np.array([cohs[k] for k in names])
    if out:
        np.savez(out, **table)
        print("saved", out)


if __name__ == "__main__":
    if len(sys.argv) not in (3, 4):
        sys.exit(__doc__)
    main(*sys.argv[1:])
