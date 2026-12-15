#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
tapls: round 16's port stream (s3doracle.py's tap2 query, 5Eh read in
bursts while s3dvec.py's ls played), as the processor's 2x2 response at
every level in bands, without the line out and the VX, and so without the
VX's clock: each segment's L and R words regressed on the vector's L and R
in bands (analytic, so each band's coefficient is complex), then the
levels compared as levcas.py does with the VX's.

Usage:
  tapls.py TAKE.log PROBE.log VECTORDIR [OUT.npz]

Notes:

A read's time goes to the vector's frames through a smooth fit of the
take's S p lines (the DAC's position against CLOCK_MONOTONIC: a cubic
spline, so the stamps' jitter of about 6 us stays out), less the port's
delay (s3demu.PORT_DELAY, and PORT_SKEW more for the R word). The input
at a fractional frame is a windowed sinc of 16 taps. The port's own
sample-and-hold and delays are the same at every level, so they leave the
ratios between levels alone.
"""
import json
import os
import sys

import numpy as np
from scipy.interpolate import make_smoothing_spline

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import s3demu  # noqa: E402
import tap  # noqa: E402
from hs import s3dfit  # noqa: E402

RATE = 48000
EDGES = np.concatenate([[40.0], np.geomspace(100.0, 16000.0, 14)])
HALF = 8


def frame_map(logpath):
    """CPU time (ns) to the DAC's frame, smoothed"""
    st = []
    for line in open(logpath):
        w = line.split()
        if w[:2] == ["S", "p"] and int(w[2]):
            st.append((int(w[2]), int(w[3]) - int(w[4])))
    st = np.array(st, float)
    t0 = st[0, 0]
    ts = (st[:, 0] - t0) / 1e9
    rate = np.polyfit(ts, st[:, 1], 1)
    resid = st[:, 1] - np.polyval(rate, ts)
    spl = make_smoothing_spline(ts, resid, lam=1e3)
    jit = np.std(resid - spl(ts))
    print("DAC stamps: %.3f Hz, jitter about the smooth curve %.2f frames"
          % (rate[0], jit))
    return lambda t: np.polyval(rate, (t - t0) / 1e9) + spl((t - t0) / 1e9)


def sinc_at(x, fr):
    """x (real or complex) at fractional frames fr, windowed sinc"""
    n0 = np.floor(fr).astype(int)
    u = fr - n0
    k = np.arange(-HALF + 1, HALF + 1)
    idx = np.clip(n0[:, None] + k[None, :], 0, len(x) - 1)
    d = u[:, None] - k[None, :]
    w = np.sinc(d) * (0.5 + 0.5 * np.cos(np.pi * d / HALF))
    return np.sum(x[idx] * w, axis=1)


def band_signals(x, fr_l, fr_r):
    """each input channel's analytic band parts at the L and R words'
    frames: arrays (2 words, bands, 2 inputs) of samples"""
    n = len(x)
    nf = 1 << int(np.ceil(np.log2(n + 4096)))
    f = np.fft.fftfreq(nf, 1.0 / RATE)
    out = np.zeros((2, len(EDGES) - 1, 2, len(fr_l)), complex)
    for ch in range(2):
        spec = np.fft.fft(x[:, ch], nf)
        for b in range(len(EDGES) - 1):
            mask = (f >= EDGES[b]) & (f < EDGES[b + 1])
            a = np.fft.ifft(spec * mask * 2)[:n]
            out[0, b, ch] = sinc_at(a, fr_l)
            out[1, b, ch] = sinc_at(a, fr_r)
    return out


def regress(word, z):
    """word ~ sum over bands and inputs of Re(alpha z), and a constant:
    alpha (bands x 2 inputs, complex) and the residual's part of the
    word's power"""
    nb = z.shape[0]
    cols = []
    for b in range(nb):
        for i in range(2):
            cols += [z[b, i].real, z[b, i].imag]
    a = np.column_stack(cols + [np.ones(len(word))])
    sol, *_ = np.linalg.lstsq(a, word, rcond=None)
    res = np.var(word - a @ sol) / np.var(word)
    c = sol[:-1].reshape(nb, 2, 2)
    return c[:, :, 0] - 1j * c[:, :, 1], res


def main(take, probe, vecdir, out=None):
    info = json.load(open(os.path.join(vecdir, "ls.json")))
    _r, x = s3dfit.read_wav(os.path.join(vecdir, "ls.wav"))
    fmap = frame_map(take)
    sm = tap.samples(probe)
    t = np.array([s[0] for s in sm], float)
    wl = np.array([s[1] for s in sm], float)
    wr = np.array([s[2] for s in sm], float)
    fr = fmap(t)
    fr_l = fr - s3demu.PORT_DELAY * RATE
    fr_r = fr - (s3demu.PORT_DELAY + s3demu.PORT_SKEW) * RATE
    z = band_signals(x, fr_l, fr_r)
    skip = int(info["skip_s"] * RATE)
    names, hs, ress, counts = [], [], [], []
    for at, n, name, _w in info["segments"]:
        k = (fr >= at + skip) & (fr < at + n)
        if k.sum() < 600:
            continue
        al, rl = regress(wl[k], z[0][:, :, k])
        ar, rr = regress(wr[k], z[1][:, :, k])
        names.append(name)
        hs.append(np.stack([al, ar], axis=1))     # bands x out x in
        ress.append((rl, rr))
        counts.append(k.sum())
    hs = np.array(hs)
    ress = np.array(ress)
    print("%d segments with port samples (median %d samples); what the"
          " fit leaves of the words: median L %.1f dB, R %.1f dB" % (
              len(names), np.median(counts),
              10 * np.log10(np.median(ress[:, 0])),
              10 * np.log10(np.median(ress[:, 1]))))
    centres = np.sqrt(EDGES[:-1] * EDGES[1:])
    if out:
        np.savez(out, names=np.array(names), h=hs, res=ress,
                 counts=np.array(counts), f=centres)
        print("saved", out)


if __name__ == "__main__":
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    main(*sys.argv[1:])
