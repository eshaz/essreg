# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""session 6: is there a delay network or a reverb in the ES1869's 3-D
effect? Bursts, clicks and steady noise through S, M, L alone and R alone

usage: bbd.py TAKEDIR VECTORDIR [CONFIG...]
       bbd.py --synth OUTDIR VECTORDIR   (fake takes to check the methods)

For each setting (CONFIG) it reads CONFIG-bt.wav and CONFIG-wn.wav, maps
each onto its vector through the markers, and measures:

* the bursts' tails, averaged three ways over the ten repeats: coherently
  (what repeats), by energy (everything, randomized echoes too) and as the
  residual about the mean (only what does not repeat), in dB against the
  burst's own output, in windows after the burst and in octave bands;
* the clicks' responses the same three ways;
* from the steady noise, Welch estimates of H1 = Sxy / Sxx (the Wiener
  estimate of the linear response), the coherence |Sxy|^2 / (Sxx Syy), the
  output that no linear filter explains, (1 - coherence) Syy, and the
  Wiener impulse response out to 1.3 s;
* left against right (the L-only and R-only routes), for any steering;
* where the markers put each take, for a delay that both channels share,
  which the alignment would otherwise hide.

A delay line shows as spikes in the impulse responses and the coherent
tails; a feedback network as a decaying tail; a randomized or jittered
clock as energy and residual tails above the effect-off reference and as a
drop of coherence, since its echoes don't repeat from one burst to the next
and no fixed filter predicts them.
"""
import json
import os
import sys
import wave

import numpy as np
from scipy import signal

WT = os.environ.get(
    "S3D_TOOLS", os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, WT)
import s3dfit  # noqa: E402

RATE = 48000
CONFIGS = ["off", "on", "on2", "lim", "mon", "r00", "rff", "b4", "b5", "b6",
           "b7", "l6", "l7"]
ROUTES = {"S": (1.0, -1.0), "M": (1.0, 1.0), "L": (1.0, 0.0), "R": (0.0, 1.0)}
OCTAVES = [125, 250, 500, 1000, 2000, 4000, 8000]
TAIL_WINDOWS = [(0.11, 0.15), (0.15, 0.3), (0.3, 0.6), (0.6, 1.0), (1.0, 1.9)]
IR_WINDOWS = [(0.005, 0.02), (0.02, 0.1), (0.1, 0.5), (0.5, 1.2)]


def db(x):
    return 10 * np.log10(np.maximum(x, 1e-30))


def path(y, route):
    """the output path that answers a route: S out for S, M out for M, and
    the same channel for L and R"""
    if route == "S":
        return (y[:, 0] - y[:, 1]) / 2
    if route == "M":
        return (y[:, 0] + y[:, 1]) / 2
    return y[:, 0] if route == "L" else y[:, 1]


def other(y, route):
    """the other channel for L and R: what crosses over"""
    return y[:, 1] if route == "L" else y[:, 0]


def band(x, lo, hi):
    """an octave of x through a 4th-order Butterworth band-pass, forwards
    and backwards, which rings for a few of its cycles, not for the whole
    segment as a brick wall would"""
    sos = signal.butter(4, [lo, min(hi, 0.45 * RATE)], "bandpass", fs=RATE,
                        output="sos")
    return signal.sosfiltfilt(sos, x, axis=-1)


def three_ways(segs):
    """segments (reps, n): energy of the coherent mean, mean energy, and the
    unbiased residual energy about the mean, each per sample"""
    k = segs.shape[0]
    mean = segs.mean(axis=0)
    energy = (segs ** 2).mean(axis=0)
    resid = ((segs - mean) ** 2).sum(axis=0) / (k - 1)
    return mean ** 2, energy, resid


def window_db(e, t, lo, hi, ref):
    k = (t >= lo) & (t < hi)
    return db(e[k].mean() / ref) if k.any() else float("nan")


def bursts(y, info):
    out = {}
    n = info["burst_frames"] + info["burst_gap"]
    t = np.arange(n) / RATE
    for route in ROUTES:
        starts = info["parts"]["burst_" + route]
        segs = np.array([path(y[s:s + n], route) for s in starts])
        burst = t < info["burst_frames"] / RATE
        for name, x in [("all", segs)] + [
                ("%d" % f, band(segs, f / np.sqrt(2), f * np.sqrt(2)))
                for f in OCTAVES]:
            coh, energy, resid = three_ways(x)
            ref = energy[burst].mean()
            out[(route, name)] = {
                "coh": [window_db(coh, t, a, b, ref) for a, b in TAIL_WINDOWS],
                "energy": [window_db(energy, t, a, b, ref)
                           for a, b in TAIL_WINDOWS],
                "resid": [window_db(resid, t, a, b, ref)
                          for a, b in TAIL_WINDOWS],
                "resid_burst": float(db(resid[burst].mean() / ref)),
            }
    return out


def clicks(y, info):
    out = {}
    n = info["click_gap"] - 960
    pre = 480
    t = (np.arange(n + pre) - pre) / RATE
    for route in ("S", "L"):
        segs = np.array([path(y[s - pre:s + n], route)
                         for s in info["parts"]["click_" + route]])
        coh, energy, resid = three_ways(segs)
        peak = coh.max()
        windows = [(0.0, 0.005)] + IR_WINDOWS[:3] + [(0.5, 0.95)]
        out[route] = {
            "coh": [db(coh[(t >= a) & (t < b)].max() / peak) for a, b in windows],
            "energy": [db(energy[(t >= a) & (t < b)].mean() / peak)
                       for a, b in windows],
            "resid": [db(resid[(t >= a) & (t < b)].mean() / peak)
                      for a, b in windows],
        }
    return out


def hann_lag_weight(n):
    """how much Welch's Hann segments of n samples keep of lag t, from 0"""
    w = np.hanning(n)
    r = np.fft.irfft(np.abs(np.fft.rfft(w, 2 * n)) ** 2)[:n]
    return r / r[0]


def noise(x, y, info):
    out = {}
    for route, (gl, gr) in ROUTES.items():
        start, n = info["parts"][route]
        xin = x[start:start + n] @ np.array([gl, gr]) / (gl * gl + gr * gr)
        yo = path(y[start:start + n], route)
        f, sxx = signal.welch(xin, RATE, nperseg=16384)
        _f, syy = signal.welch(yo, RATE, nperseg=16384)
        _f, sxy = signal.csd(xin, yo, RATE, nperseg=16384)
        h1 = sxy / sxx
        coh = np.abs(sxy) ** 2 / (sxx * syy)
        # the same at segments eight times longer: the incoherence of a
        # fixed long tail shrinks with the segments, a randomized one's stays
        fl, sxxl = signal.welch(xin, RATE, nperseg=131072)
        _f, syyl = signal.welch(yo, RATE, nperseg=131072)
        _f, sxyl = signal.csd(xin, yo, RATE, nperseg=131072)
        cohl = np.abs(sxyl) ** 2 / (sxxl * syyl)
        bands = {}
        for fc in OCTAVES:
            k = (f >= fc / np.sqrt(2)) & (f < fc * np.sqrt(2))
            kl = (fl >= fc / np.sqrt(2)) & (fl < fc * np.sqrt(2))
            bands[fc] = {"coh": float(np.median(coh[k])),
                         "incoh_db": float(db(np.median(1 - coh[k]))),
                         "incoh_long_db": float(db(np.median(1 - cohl[kl]))),
                         "gain_db": float(20 * np.log10(np.median(np.abs(h1[k]))))}
        # the Wiener impulse response out to 1.3 s, from Welch segments of
        # 5.5 s: Welch weighs lag t by the window's autocorrelation at t over
        # the segment (65536-sample Hann segments would read a tail 8 dB low
        # at 0.5 s and 40 dB low at 1 s), which is known and divided out
        nps = 262144
        f2, sxx2 = signal.welch(xin, RATE, nperseg=nps)
        _f, sxy2 = signal.csd(xin, yo, RATE, nperseg=nps)
        # only where the noise had energy, 40 Hz to 16 kHz, tapered
        taper = np.clip(np.minimum((f2 - 40.0) / 40.0, (16000.0 - f2) / 1000.0), 0, 1)
        taper = 0.5 - 0.5 * np.cos(np.pi * taper)
        h = np.fft.irfft(taper * sxy2 / np.maximum(sxx2, 1e-30))
        h[:int(1.3 * RATE)] /= hann_lag_weight(nps)[:int(1.3 * RATE)]
        tt = np.arange(len(h)) / RATE
        pk = np.abs(h).max()
        late = [db(np.max(h[(tt >= a) & (tt < b)] ** 2) / pk ** 2)
                for a, b in IR_WINDOWS]
        res = {"bands": bands, "ir_late": late, "h1": h1, "f": f}
        if route in ("L", "R"):
            yx = other(y[start:start + n], route)
            _f, sxyx = signal.csd(xin, yx, RATE, nperseg=16384)
            res["cross"] = sxyx / sxx
        out[route] = res
    return out


def symmetry(nz):
    """L->L against R->R, and L->R against R->L, by octave, in dB"""
    f = nz["L"]["f"]
    rows = []
    for fc in OCTAVES:
        k = (f >= fc / np.sqrt(2)) & (f < fc * np.sqrt(2))
        same = 20 * np.log10(np.median(np.abs(nz["L"]["h1"][k])) /
                             np.median(np.abs(nz["R"]["h1"][k])))
        cross = 20 * np.log10(np.median(np.abs(nz["L"]["cross"][k])) /
                              np.median(np.abs(nz["R"]["cross"][k])))
        rows.append((fc, float(same), float(cross)))
    return rows


def analyse_one(takedir, vecdir, c):
    """one setting's bursts, clicks and noise, or None without its takes"""
    pb, pw = (os.path.join(takedir, "%s-%s.wav" % (c, v)) for v in ("bt", "wn"))
    if not (os.path.exists(pb) and os.path.exists(pw)):
        return c, None
    _r, xwn = s3dfit.read_wav(os.path.join(vecdir, "wn.wav"))
    ibt = json.load(open(os.path.join(vecdir, "bt.json")))
    iwn = json.load(open(os.path.join(vecdir, "wn.json")))
    try:
        _r, rec = s3dfit.read_wav(pb)
        ybt, abt = s3dfit.align(rec, ibt, RATE)
        _r, rec = s3dfit.read_wav(pw)
        ywn, awn = s3dfit.align(rec, iwn, RATE)
    except SystemExit as e:
        print("%s left out: %s" % (c, e), file=sys.stderr)
        return c, None
    nz = noise(xwn, ywn, iwn)
    print("analysed", c, file=sys.stderr)
    return c, {"start_bt": abt["start"], "start_wn": awn["start"],
               "bursts": bursts(ybt, ibt), "clicks": clicks(ybt, ibt),
               "noise": nz, "symmetry": symmetry(nz)}


def analyse(takedir, vecdir, configs):
    """every setting, BBD_JOBS of them at once"""
    jobs = int(os.environ.get("BBD_JOBS", "1"))
    if jobs > 1:
        from concurrent.futures import ProcessPoolExecutor
        with ProcessPoolExecutor(jobs) as ex:
            out = list(ex.map(analyse_one, [takedir] * len(configs),
                              [vecdir] * len(configs), configs))
    else:
        out = [analyse_one(takedir, vecdir, c) for c in configs]
    return {c: r for c, r in out if r is not None}


def report(res):
    cs = list(res)
    print("Where the markers put each take (frames; a delay of both channels "
          "would move it):")
    print("  " + "  ".join("%s %.1f/%.1f" % (c, res[c]["start_bt"],
                                             res[c]["start_wn"]) for c in cs))
    for route in ("S", "M", "L"):
        print()
        print("Bursts through %s, the whole band: dB under the burst's output, "
              "after the burst ends (0.1 s)" % route)
        print("  setting   energy %s   | residual (not repeating)" %
              " ".join("%9s" % ("%.2f-%.2f" % w) for w in TAIL_WINDOWS))
        for c in cs:
            b = res[c]["bursts"][(route, "all")]
            print("  %-7s %s | %s   during the burst %.1f" % (
                c, " ".join("%9.1f" % v for v in b["energy"]),
                " ".join("%7.1f" % v for v in b["resid"]), b["resid_burst"]))
    print()
    print("Bursts through S by octave, energy 0.15-0.3 s and 0.3-0.6 s after "
          "the burst, dB under the burst's output in that octave")
    print("  setting " + "".join("%14d" % f for f in OCTAVES))
    for c in cs:
        print("  %-7s" % c + "".join(
            "%7.1f %6.1f" % tuple(res[c]["bursts"][("S", "%d" % f)]["energy"][1:3])
            for f in OCTAVES))
    print()
    print("Clicks: the coherent response's peak in each window, dB under the "
          "click's peak; then the residual's mean")
    print("  setting  route  0-5ms  5-20ms 20-100 100-500 500-950 | residual")
    for c in cs:
        for route in ("S", "L"):
            k = res[c]["clicks"][route]
            print("  %-7s  %s  %s | %s" % (
                c, route, " ".join("%7.1f" % v for v in k["coh"]),
                " ".join("%7.1f" % v for v in k["resid"])))
    print()
    print("Steady noise: coherence by octave (median), and the Wiener impulse "
          "response's largest value in 5-20, 20-100, 100-500 and 500-1200 ms, "
          "dB under its peak")
    for route in ("S", "M", "L"):
        print("  route %s" % route)
        for c in cs:
            nzr = res[c]["noise"][route]
            print("  %-7s coh %s | incoh dB %s | IR late %s" % (
                c, " ".join("%.4f" % nzr["bands"][f]["coh"] for f in OCTAVES),
                " ".join("%6.1f/%.1f" % (nzr["bands"][f]["incoh_db"],
                                         nzr["bands"][f]["incoh_long_db"])
                         for f in OCTAVES),
                " ".join("%6.1f" % v for v in nzr["ir_late"])))
    print()
    print("Left against right, by octave: L->L over R->R, and L->R over R->L, dB")
    for c in cs:
        print("  %-7s %s" % (c, "  ".join("%d: %+.2f %+.2f" % r
                                          for r in res[c]["symmetry"])))


def synth(outdir, vecdir):
    """fake takes from the vectors: off (the vector itself) and rev, the
    vector plus a reverb of randomly placed echoes at -25 dB that change
    every 50 ms, as a jittered clock would make them, on S only"""
    rng = np.random.RandomState(5)
    os.makedirs(outdir, exist_ok=True)
    for v in ("bt", "wn"):
        rate, x = s3dfit.read_wav(os.path.join(vecdir, v + ".wav"))
        for name in ("off", "rev"):
            y = x.copy()
            if name == "rev":
                s = (x[:, 0] - x[:, 1]) / 2
                wet = np.zeros(len(s))
                blk = int(0.05 * RATE)
                for b in range(0, len(s) - blk, blk):
                    for _e in range(12):
                        d = rng.randint(int(0.01 * RATE), int(0.4 * RATE))
                        if b + d + blk > len(s):
                            continue
                        g = 10 ** (-25 / 20) * np.exp(-d / (0.15 * RATE)) * \
                            rng.choice([-1, 1])
                        wet[b + d:b + d + blk] += g * s[b:b + blk]
                y[:, 0] += wet
                y[:, 1] -= wet
            y += rng.standard_normal(y.shape) * 10 ** (-95 / 20)
            data = np.clip(np.round(y * 32767), -32768, 32767).astype("<i2")
            with wave.open(os.path.join(outdir, "%s-%s.wav" % (name, v)), "wb") as w:
                w.setnchannels(2)
                w.setsampwidth(2)
                w.setframerate(rate)
                w.writeframes(data.tobytes())


def main():
    if sys.argv[1] == "--synth":
        synth(sys.argv[2], sys.argv[3])
        return
    takedir, vecdir = sys.argv[1], sys.argv[2]
    configs = sys.argv[3:] or CONFIGS
    report(analyse(takedir, vecdir, configs))


if __name__ == "__main__":
    main()
