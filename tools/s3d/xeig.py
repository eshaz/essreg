#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
xeig: the cross-spectral eigen analysis of the 3-D effect, the card's
output against the emulation's (s3demu.py) for the same vector and
register writes, over every dimension of the output.

Usage:
  xeig.py TAKE.wav VECTORDIR NAME [LOG] [PLOT.png]

NAME is the vector (hs or ms), and LOG the take's s3drun log, whose 5Eh
watch then drives the emulation's counter.

Notes:

For each segment after its skip, and for each frequency of a Welch
analysis, the 6x6 cross-spectral matrix G of z = (M in, S in, M card,
S card, M emu, S emu) is decomposed:
* G's eigenvalues against the card's output power. Two independent inputs
  and a linear, time-invariant card and emulation give rank 2: a third
  eigenvalue over the noise is a dimension that no linear function of the
  inputs makes, in the card or in the emulation;
* the card's output conditioned on the inputs, G_yy.x = G_yy - G_yx
  G_xx^-1 G_xy: its eigenvalues are the output that no linear filter
  explains (noise, distortion, time variance, a randomized network), and
  their eigenvectors say whether it lies in M, in S or between;
* the error e = card - emulation, in two parts: the coherent one, G_ex
  G_xx^-1 G_xe, a linear error that a better filter in the emulation would
  remove, and the rest, G_ee.x;
and across the segments, the singular values of the card's responses
H = G_yx G_xx^-1, each centered on their mean and scaled by the baseline's
spread, count the independent ways the response moves from segment to
segment.
"""
import json
import os
import sys

import numpy as np
from scipy import signal

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import s3demu  # noqa: E402
from hs import s3dfit  # noqa: E402

RATE = 48000
NPERSEG = 8192
T = np.array([[0.5, 0.5], [0.5, -0.5]])       # (L, R) -> (M, S)
BANDS = [(50, 100), (100, 200), (200, 400), (400, 800), (800, 1600),
         (1600, 3200), (3200, 6400), (6400, 12800)]


SMOOTH = 16         # bins of one long FFT that each estimate pools


def spectra(z, nperseg=NPERSEG):
    """cross-spectral matrices G[f, i, j] = E[Z_i Z_j*] from one FFT of the
    whole segment, pooled over SMOOTH neighbouring bins: the leakage of
    the edges is the response's length over the segment's, where Welch's
    is over a window's (XEIG_WELCH=1 for Welch)"""
    if os.environ.get("XEIG_WELCH"):
        return spectra_welch(z, nperseg)
    n = len(z)
    win = signal.windows.tukey(n, 0.02)
    zf = np.fft.rfft(z * win[:, None], axis=0)
    f = np.fft.rfftfreq(n, 1.0 / RATE)
    outer = np.einsum("fi,fj->fij", zf, np.conj(zf))
    c = np.cumsum(outer, axis=0)
    k = SMOOTH
    pooled = (c[k:] - c[:-k]) / k
    # one estimate every half pool, at the pool's centre
    idx = np.arange(0, len(pooled), k // 2)
    scale = 1.0 / (np.sum(win ** 2) * RATE / 2)
    return f[idx + k // 2], pooled[idx] * scale


def spectra_welch(z, nperseg=NPERSEG):
    """Welch's cross-spectral matrices: f and G[f, i, j] = E[Z_i Z_j*]"""
    win = np.hanning(nperseg)
    hop = nperseg // 2
    k = (len(z) - nperseg) // hop + 1
    g = None
    for i in range(k):
        seg = z[i * hop:i * hop + nperseg] * win[:, None]
        zf = np.fft.rfft(seg, axis=0)
        upd = np.einsum("fi,fj->fij", zf, np.conj(zf))
        g = upd if g is None else g + upd
    f = np.fft.rfftfreq(nperseg, 1.0 / RATE)
    return f, g / (k * np.sum(win ** 2) * RATE / 2)


def conditioned(g, a, b):
    """G_bb.a: the part of the b block that no linear function of a makes"""
    gaa = g[:, a][:, :, a]
    gba = g[:, b][:, :, a]
    gbb = g[:, b][:, :, b]
    inv = np.linalg.inv(gaa)
    return gbb - gba @ inv @ np.conj(np.transpose(gba, (0, 2, 1)))


def ms_angle(v):
    """the direction of a 2-vector of (M, S): 0 degrees M, 90 S"""
    return np.degrees(np.arctan2(np.abs(v[..., 1]), np.abs(v[..., 0])))


def segment(x, y, yh):
    """one stationary segment's 6x6 cross-spectral matrices"""
    z = np.column_stack([x @ T.T, y @ T.T, yh @ T.T])
    return spectra(z)


DRIFT_BAND = (2000.0, 15000.0)


def seg_delay(f, g, c):
    """the delay (s) that best aligns a segment's card responses with the
    chain times the emulation's, over DRIFT_BAND, by the phase slope of
    their weighted inner product at each bin"""
    gxx = g[:, 0:2][:, :, 0:2]
    inv = np.linalg.inv(gxx)
    h = g[:, 2:4][:, :, 0:2] @ inv
    he = c @ (g[:, 4:6][:, :, 0:2] @ inv)
    q = np.einsum("fij,fij->f", np.conj(he), h)
    sel = (f >= DRIFT_BAND[0]) & (f <= DRIFT_BAND[1])
    ph = np.unwrap(np.angle(q[sel]))
    w = np.abs(q[sel])
    a = np.column_stack([-2 * np.pi * f[sel], np.ones(sel.sum())])
    sol = np.linalg.lstsq(a * w[:, None], ph * w, rcond=None)[0]
    return sol[0]


def shift(f, g, d):
    """G with the card's block advanced by d seconds"""
    e = np.ones((len(f), 6), complex)
    e[:, 2:4] = np.exp(2j * np.pi * f * d)[:, None]
    return g * e[:, :, None] * np.conj(e[:, None, :])


def family(name, fam):
    """a segment's family: ls's 128 levels gather into their modes"""
    if name == "ls" and not fam.startswith("off"):
        return {"n": "normal", "m": "mono"}[fam[0]]
    return fam


def chain_fit(gs):
    """the chain's 2x2 response C, card = C emulation, by least squares
    over the segments' responses: what the DAC, mixer, line out and VX do
    to both, which the emulation leaves out"""
    num = den = 0
    for g in gs:
        gxx = g[:, 0:2][:, :, 0:2]
        inv = np.linalg.inv(gxx)
        h = g[:, 2:4][:, :, 0:2] @ inv
        he = g[:, 4:6][:, :, 0:2] @ inv
        num = num + h @ np.conj(np.transpose(he, (0, 2, 1)))
        den = den + he @ np.conj(np.transpose(he, (0, 2, 1)))
    return num @ np.linalg.inv(den)


def with_chain(g, c):
    """G with the emulation's block taken through C: T G T^H"""
    t = np.zeros_like(g)
    t[:, 0, 0] = t[:, 1, 1] = t[:, 2, 2] = t[:, 3, 3] = 1
    t[:, 4:6, 4:6] = c
    return t @ g @ np.conj(np.transpose(t, (0, 2, 1)))


def analyse_g(f, g):
    """the eigen analysis of one segment's G"""
    out = {"f": f}
    pout = np.real(g[:, 2, 2] + g[:, 3, 3])
    out["pout"] = pout
    out["eig6"] = np.linalg.eigvalsh(g)[:, ::-1] / pout[:, None]
    w, v = np.linalg.eigh(conditioned(g, [0, 1], [2, 3]))
    out["card_res"] = w[:, ::-1] / pout[:, None]
    out["card_res_dir"] = ms_angle(np.transpose(v, (0, 2, 1))[:, ::-1])
    # the method's own floor: the emulation, linear and noiseless but for
    # its counter, through the same estimator
    out["emu_res"] = np.real(np.trace(conditioned(g, [0, 1], [4, 5]),
                                      axis1=1, axis2=2)) / pout
    # the error, card - emulation: its cross-spectra from G's blocks
    a = np.zeros((len(f), 4, 6), complex)
    a[:, 0, 0] = a[:, 1, 1] = 1
    a[:, 2, 2] = a[:, 3, 3] = 1
    a[:, 2, 4] = a[:, 3, 5] = -1
    ge = a @ g @ np.conj(np.transpose(a, (0, 2, 1)))
    gee = ge[:, 2:4][:, :, 2:4]
    res = conditioned(ge, [0, 1], [2, 3])
    coh = gee - res
    out["err_coh"] = np.real(np.trace(coh, axis1=1, axis2=2)) / pout
    out["err_res"] = np.real(np.trace(res, axis1=1, axis2=2)) / pout
    w, v = np.linalg.eigh(coh)
    out["err_coh_dir"] = ms_angle(np.transpose(v, (0, 2, 1))[:, -1])
    gxx = g[:, 0:2][:, :, 0:2]
    out["h"] = g[:, 2:4][:, :, 0:2] @ np.linalg.inv(gxx)
    out["h_emu"] = g[:, 4:6][:, :, 0:2] @ np.linalg.inv(gxx)
    return out


def db(v):
    return 10 * np.log10(np.maximum(v, 1e-20))


def band_rows(r):
    """each band's ratios: the mean over its bins, or with XEIG_STAT=median
    the median, which the mains hum's harmonics don't move"""
    rows = []
    stat = np.median if os.environ.get("XEIG_STAT") == "median" else np.mean

    def mean_of(v, axis=None):
        return stat(v, axis=axis)
    for lo, hi in BANDS:
        k = (r["f"] >= lo) & (r["f"] < hi)
        rows.append("  %5d-%-5d %6.1f %6.1f %6.1f   %6.1f %6.1f %4.0f %6.1f"
                    "   %6.1f %4.0f %6.1f" % (
                        lo, hi, db(mean_of(r["eig6"][k, 2])),
                        db(mean_of(r["eig6"][k, 3])),
                        db(mean_of(r["eig6"][k, 5])),
                        db(mean_of(r["card_res"][k, 0])),
                        db(mean_of(r["card_res"][k, 1])),
                        np.median(r["card_res_dir"][k, 0]),
                        db(mean_of(r["emu_res"][k])),
                        db(mean_of(r["err_coh"][k])),
                        np.median(r["err_coh_dir"][k]),
                        db(mean_of(r["err_res"][k]))))
    return rows


HEAD = ("  band Hz      eig3   eig4   eig6     card res 1, 2, dir  emu res"
        "   err coh dir  err res   (dB of the card's output)")


def counter_of(logpath, info):
    """the 5Eh watch as (vector frame, value), through the playback's S p
    lines, which map a CLOCK_MONOTONIC time to the frame being played"""
    st, tv = [], []
    for line in open(logpath):
        w = line.split()
        if not w:
            continue
        if w[:2] == ["S", "p"]:
            st.append((int(w[2]), int(w[3]) - int(w[4])))
        elif w[0] == "w" and len(w) > 3 and w[2] == "5E":
            tv.append((int(w[1]), int(w[3], 16)))
    st = np.array(st, float)
    return [(int(np.interp(t, st[:, 0], st[:, 1])), v) for t, v in tv]


def events_of(vecdir, name):
    ev = []
    for line in open(os.path.join(vecdir, name + ".sched")):
        w = line.split()
        if len(w) == 3 and w[1] == "reg":
            r, v = w[2].split("=")
            ev.append((int(w[0]), int(r, 16), int(v, 16)))
    return ev


def main(take, vecdir, name, logpath=None, plot=None):
    _r, x = s3dfit.read_wav(os.path.join(vecdir, name + ".wav"))
    info = json.load(open(os.path.join(vecdir, name + ".json")))
    _r, rec = s3dfit.read_wav(take)
    y, al = s3dfit.align(rec, info, RATE)
    print("aligned: start %.2f, clock ratio %.8f" % (al["start"], al["rho"]))
    counter = counter_of(logpath, info) if logpath else None
    # the effect alone, the common chain fitted from the card: the
    # structure fitted to round 16 (Emu3) unless XEIG_EMU asks for Emu2's
    # (2) or the port of s3dsim (1)
    which = os.environ.get("XEIG_EMU", "3")
    if which == "1":
        emu = s3demu.Emu({"gain": 1.0, "right": 1.0, "skew": 0.0})
    elif which == "2":
        emu = s3demu.Emu2()
    else:
        # XEIG_P3: Emu3's parameters changed, as JSON
        emu = s3demu.Emu3(json.loads(os.environ.get("XEIG_P3", "{}")))
    print("emulation: %s" % type(emu).__name__)
    yh = emu.run(x, events_of(vecdir, name), counter)
    skip = int(info["skip_s"] * RATE)
    if os.environ.get("XEIG_VXCLOCK") == "1":
        # the clocks as parts of the emulation: the vector and the
        # emulation carried onto the VX's frames by the take's own ratio
        # and latency; the recording as it was captured, not resampled
        lag, rho = al["lag"], al["rho"]
        x = s3demu.to_vx(x, lag, rho, len(rec))
        yh = s3demu.to_vx(yh, lag, rho, len(rec))
        y = rec
        print("on the VX's clock: ratio %.8f, latency %.2f frames" %
              (rho, lag))
    else:
        lag, rho = 0.0, 1.0
    segs, times = [], []
    for at, n, fam, writes in info["segments"][:int(os.environ.get(
            "XEIG_SEGMENTS", "100000"))]:
        a = int(round(lag + (at + skip) * rho))
        b = int(round(lag + (at + n) * rho))
        f, g = segment(x[a:b], y[a:b], yh[a:b])
        segs.append((family(name, fam), writes, g))
        times.append((a + b) / 2 / RATE)
    # the chain from the segments with the effect off, else from all
    ref = [g for fam, _w, g in segs if fam.startswith("off")] or \
        [g for _f, _w, g in segs]
    c = chain_fit(ref)
    if os.environ.get("XEIG_DRIFT", "1") == "1":
        # the clocks' wander: each segment's delay against the chain
        # times the emulation, taken out of the card's block, twice
        cum = np.zeros(len(segs))
        for _it in range(2):
            d = np.array([seg_delay(f, g, c) for _f, _w, g in segs])
            cum += d
            segs = [(fm, w, shift(f, g, dd)) for (fm, w, g), dd in
                    zip(segs, d)]
            ref = [g for fam, _w, g in segs if fam.startswith("off")] or \
                [g for _f, _w, g in segs]
            c = chain_fit(ref)
        left = np.array([seg_delay(f, g, c) for _f, _w, g in segs])
        step = max(1, len(times) // 24)
        print("the clocks' wander, each segment's delay taken out, us at"
              " seconds into the take:")
        print("  " + " ".join("%.0f:%+.2f" % (t, v * 1e6) for t, v in
                              list(zip(times, cum))[::step]))
        print("  left after the correction: rms %.3f us" %
              (np.sqrt(np.mean(left ** 2)) * 1e6))
    k1 = np.argmin(np.abs(f - 1000))
    print("chain at 1 kHz, M/S: MM %.2f dB, SS %.2f dB, S<-M %.1f dB,"
          " M<-S %.1f dB (from %d segments)" % (
              20 * np.log10(abs(c[k1, 0, 0])), 20 * np.log10(abs(c[k1, 1, 1])),
              20 * np.log10(abs(c[k1, 1, 0])), 20 * np.log10(abs(c[k1, 0, 1])),
              len(ref)))
    results = [(fam, w, analyse_g(f, with_chain(g, c))) for fam, w, g in segs]
    # per family, the mean of its segments
    fams = []
    for fam, _w, _r in results:
        if fam not in fams:
            fams.append(fam)
    for fam in fams:
        rs = [r for fm, _w, r in results if fm == fam]
        mean = {k: np.mean([r[k] for r in rs], axis=0) for k in rs[0]
                if k not in ("h", "h_emu")}
        print("\n%s, %d segments" % (fam, len(rs)))
        print(HEAD)
        print("\n".join(band_rows(mean)))
    # the segments' responses: the ways they move
    hs_all = np.array([r["h"] for _f, _w, r in results])
    f = results[0][2]["f"]
    k = (f >= 100) & (f <= 8000)
    base = np.array([r["h"] for fm, _w, r in results if fm == "base"]) \
        if any(fm == "base" for fm, _w, _r in results) else hs_all
    sd = np.sqrt(np.mean(np.abs(base - base.mean(0)) ** 2, axis=0)) + 1e-12
    a = ((hs_all - hs_all.mean(0)) / sd)[:, k].reshape(len(hs_all), -1)
    sv = np.linalg.svd(a, compute_uv=False)
    noise = np.sqrt(a.shape[1])
    print("\nsingular values of the %d segments' responses, centered and"
          " in baseline spreads (noise alone about %.0f each):" %
          (len(hs_all), noise))
    print("  " + " ".join("%.0f" % v for v in sv[:12]))
    if plot:
        draw(plot, results)


def draw(path, results):
    import matplotlib
    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    fig, ax = plt.subplots(3, 1, figsize=(10, 11), sharex=True)
    for fam, _w, r in results:
        f = r["f"]
        k = f > 20
        ax[0].semilogx(f[k], db(r["eig6"][k, 2]), lw=0.5, alpha=0.5)
        ax[1].semilogx(f[k], db(r["card_res"][k, 0]), lw=0.5, alpha=0.5)
        ax[2].semilogx(f[k], db(r["err_coh"][k]), lw=0.5, alpha=0.5)
    ax[0].set_ylabel("third eigenvalue, dB")
    ax[1].set_ylabel("card's residual, dB")
    ax[2].set_ylabel("emulation's linear error, dB")
    ax[2].set_xlabel("Hz")
    fig.savefig(path, dpi=110)


if __name__ == "__main__":
    if len(sys.argv) < 4:
        sys.exit(__doc__)
    rest = sys.argv[4:]
    log = next((r for r in rest if not r.endswith(".png")), None)
    png = next((r for r in rest if r.endswith(".png")), None)
    main(sys.argv[1], sys.argv[2], sys.argv[3], log, png)
