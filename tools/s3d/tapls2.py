#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
tapls2: round 16's port stream against Emu3, segment by segment: each
word is taken as the emulated output's dry part and its effect part, at
the conversion instant of the port's 22049.5 Hz grid (the 3-D clock's),
with the effect's gain free (and its quadrature, for a phase), so that
the attenuator's gain at every level comes from the processor's own
output, without the line out and the VX and their clocks.

Usage:
  tapls2.py TAKE.log PROBE.log VECTORDIR

Notes:

What round 16's port showed: a word holds the output at the last
conversion of a grid at the 3-D clock's 22049.5 Hz (no other rate fits),
about 9 us before it, inverted at 0.54-0.63 of full scale; words read in
a cycle stretched past 45 us (an interrupt between the sync and the R
high byte) are torn, and the rest carry a white error of about -16 dB
under a signal (+-9 LSB in silence). The fit is robust: words over three
spreads off are dropped and the fit repeated, and the grid's phase is
searched in each segment.
"""
import json
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import s3demu  # noqa: E402
import tapls  # noqa: E402
from hs import s3dfit  # noqa: E402

RATE = 48000
F_CONV = 22049.53
DELAY = -9e-6
SPAN = 42e3          # ns: a longer read cycle is torn


def reads(probe):
    """(sync time, read cycle's span, L word, R word) of each cycle"""
    t0, rows = None, []
    for line in open(probe):
        w = line.split()
        if not w:
            continue
        if w[0] == "H":
            sec, nsec = w[-1].split(".")
            t0 = int(sec) * 10 ** 9 + int(nsec)
        elif w[0] == "R":
            rows.append((t0 + int(w[1]) * 1000, w[2], int(w[3], 16)))
    out, i = [], 0
    while i + 4 < len(rows):
        if rows[i][1] == "5C" and all(r[1] == "5E" for r in rows[i + 1:i + 5]):
            b = [r[2] for r in rows[i + 1:i + 5]]
            out.append((rows[i][0], rows[i + 4][0] - rows[i][0],
                        b[1] * 256 + b[0] - 32768, b[3] * 256 + b[2] - 32768))
            i += 5
        else:
            i += 1
    return np.array(out, float)


def parts(x, p):
    """Emu3's pieces for every frame: m, s and the band-pass of each"""
    left, right = x[:, 0], x[:, 1] * p["rb"]
    m, s = (left + right) / 2, (left - right) / 2
    emu = s3demu.Emu3()
    return m, s, s3demu.analog(s, emu.band), s3demu.analog(m, emu.band)


def robust(a, w):
    keep = np.ones(len(w), bool)
    for _ in range(4):
        sol = np.linalg.lstsq(a[keep], w[keep], rcond=None)[0]
        res = w - a @ sol
        mad = np.median(np.abs(res[keep])) * 1.4826
        keep = np.abs(res) < 3 * mad
    res = w - a @ sol
    return sol, np.mean(res[keep] ** 2) / np.var(w[keep]), keep.mean()


def main(take, probe, vecdir):
    info = json.load(open(os.path.join(vecdir, "ls.json")))
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "ls.wav"))
    p = s3demu.PARAMS3
    m, s, bs, bm = parts(x, p)
    # the analytic effect parts, for a quadrature regressor
    hb_s = np.imag(analytic(bs))
    hb_m = np.imag(analytic(bm))
    fmap = tapls.frame_map(take)
    rd = reads(probe)
    rd = rd[rd[:, 1] < SPAN]
    fr_read = fmap(rd[:, 0])
    skip = int(info["skip_s"] * RATE)
    per = 1e9 / F_CONV
    gains = section_gains(p)
    print("seg     words  phase  resid  kept   g_port/g_sections dB (deg)")
    rows = []
    for at, n, name, _w in info["segments"]:
        k = np.where((fr_read >= at + skip) & (fr_read < at + n))[0]
        if len(k) < 600:
            continue
        mode = 0 if name.startswith("off") else (1 if name[0] == "n" else 2)
        best = None
        for ph in np.linspace(0, per, 23, endpoint=False):
            tc = np.floor((rd[k, 0] - ph) / per) * per + ph
            fr = fmap(tc) - DELAY * RATE
            a, kind = regressors(fr, mode, m, s, bs, bm, hb_s, hb_m, p)
            sol, res, kept = robust(a, rd[k, 2])
            if best is None or res < best[1]:
                best = (sol, res, kept, ph, kind)
        sol, res, kept, ph, kind = best
        line = "%-6s %5d %6.1f %6.1f %5.1f%%" % (name, len(k), ph / 1e3,
                                                 10 * np.log10(res),
                                                 100 * kept)
        if mode:
            v = int(name[1:], 16)
            g = (sol[1] + 1j * sol[2]) / sol[0]
            ratio = g / gains[4 * v]
            line += "   %+6.2f (%+5.1f)" % (20 * np.log10(abs(ratio)),
                                            np.degrees(np.angle(ratio)))
            rows.append((name, v, ratio))
        print(line)
    for mode in "nm":
        r = np.array([rr[2] for rr in rows if rr[0][0] == mode])
        v = np.array([rr[1] for rr in rows if rr[0][0] == mode])
        for lo, hi in ((0x30, 0x3F), (0x20, 0x2F), (0x10, 0x1F),
                       (0x00, 0x0F)):
            sel = (v >= lo) & (v <= hi)
            if sel.any():
                print("%s %02X-%02X: port against the sections %+.2f dB"
                      " (sd %.2f), %+.1f deg" % (
                          mode, lo, hi,
                          np.median(20 * np.log10(np.abs(r[sel]))),
                          np.std(20 * np.log10(np.abs(r[sel]))),
                          np.degrees(np.median(np.angle(r[sel])))))


def analytic(v):
    n = len(v)
    nf = 1 << int(np.ceil(np.log2(n)))
    spec = np.fft.fft(v, nf)
    spec[nf // 2 + 1:] = 0
    spec[1:nf // 2] *= 2
    return np.fft.ifft(spec)[:n]


def section_gains(p):
    """Emu3's effect gain at every counter value, the band-pass's peak
    included"""
    return s3demu.section_gain(p["sections"])


def regressors(fr, mode, m, s, bs, bm, hb_s, hb_m, p):
    """the dry part, the effect part and its quadrature at frames fr, for
    the L word; the effect's coefficient over the dry's is its gain"""
    at = tapls.sinc_at
    ms, ss = at(m, fr), at(s, fr)
    one = np.ones(len(fr))
    if mode == 0:
        return np.column_stack([ms + ss, one]), "off"
    if mode == 1:
        return np.column_stack([ms + ss, at(bs, fr), at(hb_s, fr), one]), \
            "normal"
    dry = (p["kmm"] + p["ksm"]) * ms + p["kss"] * ss
    k = p["kmb"] + p["ksb"]
    return np.column_stack([dry, k * at(bm, fr), k * at(hb_m, fr), one]), \
        "mono"


if __name__ == "__main__":
    if len(sys.argv) != 4:
        sys.exit(__doc__)
    main(*sys.argv[1:])
