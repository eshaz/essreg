#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Analyze a take of one of tools/s3dvec.py's vectors.

usage: s3dfit.py take VECTOR.wav TAKE.wav [-o OUT.npz]
       s3dfit.py ratio ON.npz OFF.npz
       s3dfit.py actions VECTOR.wav TAKE.wav TAKE.log

take finds the vector's markers in the recording's M, (L + R) / 2, which
the effect leaves alone, maps the recording onto the vector's frames, and
measures what the vector's kind asks: the 2x2 response of the sweeps, the
tones' level and phase over time, the ladder's distortion or the
multitone's response in each period. VECTOR.json must lie next to the
vector. ratio divides a take's responses by a reference take's, such as
the same vector with the effect off. actions puts each write of a tones
take's schedule, from tools/s3drun.c's log, on the vector's frames and
shows what it did to each tone: the level before and after, when the step
crossed its middle and when it settled. Needs numpy.
"""
import argparse
import json
import math
import os
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import sigan  # noqa: E402
import testsig as ts  # noqa: E402
from recan import read_wav  # noqa: E402

TAIL_S = 0.4                # of a sweep's window after its end
GATE_PRE_S = 0.002          # an impulse response kept from before zero
GATE_S = 0.3                # and after
POINTS = (31.5, 63, 100, 160, 250, 315, 400, 450, 500, 630, 800, 1000,
          1600, 2500, 4000, 6300, 10000, 16000)


def db(v):
    return 20 * np.log10(np.maximum(np.abs(v), 1e-12))


def deg(v):
    return np.degrees(np.angle(v))


def ms_of(x):
    """M and S of frames by L and R"""
    return (x[:, 0] + x[:, 1]) / 2, (x[:, 0] - x[:, 1]) / 2


def find(m, x, lo, hi):
    """the start of m in x between lo and hi, to a fraction of a frame,
    and the match's normalized strength"""
    lo, hi = max(lo, 0), min(hi, len(x))
    seg = x[lo:hi]
    if len(seg) < len(m):
        return None, 0.0
    nfft = sigan.next_pow2(len(seg) + len(m))
    r = np.fft.irfft(np.fft.rfft(seg, nfft) * np.conj(np.fft.rfft(m, nfft)),
                     nfft)[:len(seg) - len(m) + 1]
    i = int(np.argmax(r))
    e = np.sqrt(np.dot(m, m) * np.dot(seg[i:i + len(m)], seg[i:i + len(m)]))
    return lo + i + refine(m, x, lo + i), float(r[i] / e) if e > 0 else 0.0


def refine(m, x, i, rate=48000, band=(600.0, 3800.0)):
    """the fraction of a frame by which m starts after frame i of x, from
    the slope of their cross-spectrum's phase over the marker's band"""
    pad = 64
    if i - pad < 0 or i + len(m) + pad > len(x):
        return 0.0
    seg = x[i - pad:i + len(m) + pad]
    ref = np.zeros(len(seg))
    ref[pad:pad + len(m)] = m
    nfft = sigan.next_pow2(len(seg))
    c = np.fft.rfft(seg, nfft) * np.conj(np.fft.rfft(ref, nfft))
    f = np.fft.rfftfreq(nfft, 1.0 / rate)
    k = (f > band[0]) & (f < band[1])
    ph = np.unwrap(np.angle(c[k]))
    w = np.abs(c[k])
    slope = np.polyfit(f[k], ph, 1, w=w)[0]
    return -slope * rate / (2 * np.pi)


def align(rec, info, rate):
    """the recording mapped onto the vector's frames, and how"""
    m, _ = ms_of(rec)
    up, down = ts.marker(rate), ts.marker(rate, down=True)
    a0, a1 = info["marks"]
    span = a1 - a0
    p0, q0 = find(up, m, 0, len(m) - span)
    if p0 is None or q0 < 0.5:
        raise SystemExit("no start marker in the M of the recording")
    p1, q1 = find(down, m, int(p0 + span * 0.999) - 2000,
                  int(p0 + span * 1.001) + len(down) + 2000)
    if p1 is None or q1 < 0.5:
        raise SystemExit("no end marker in the M of the recording")
    rho = (p1 - p0) / span
    lag = p0 - a0 * rho
    # a chirp stretched by the clocks' difference correlates off its start,
    # the other way for a down chirp, so find both again on the vector's
    # frames and correct the mapping
    for _i in range(2):
        y = sigan.warp(rec, lag, rho, info["frames"])
        ym, _ = ms_of(y)
        d0 = find(up, ym, a0 - 200, a0 + len(up) + 200)[0] - a0
        d1 = find(down, ym, a1 - 200, a1 + len(down) + 200)[0] - a1
        r0 = lag + (a0 + d0) * rho
        rho = ((a1 + d1) - (a0 + d0)) * rho / span
        lag = r0 - a0 * rho
    y = sigan.warp(rec, lag, rho, info["frames"])
    return y, {"start": lag + a0 * rho, "end": lag + a1 * rho, "rho": rho,
               "lag": lag, "strength": [q0, q1], "left": [d0, d1]}


def gated(y, x, n):
    """y over x, its impulse response gated around zero"""
    nfft = sigan.next_pow2(n)
    xf = np.fft.rfft(x, nfft)
    # regularized where the sweep has no energy
    eps = 1e-8 * np.max(np.abs(xf)) ** 2
    h = np.fft.irfft(np.fft.rfft(y, nfft) * np.conj(xf) /
                     (np.abs(xf) ** 2 + eps), nfft)
    rate = 48000
    keep = np.zeros(nfft)
    pre, post = int(GATE_PRE_S * rate), int(GATE_S * rate)
    keep[:post] = 1
    keep[nfft - pre:] = 1
    taper = int(0.001 * rate)
    keep[post - taper:post] = np.linspace(1, 0, taper)
    keep[nfft - pre:nfft - pre + taper] = np.linspace(0, 1, taper)
    return np.fft.rfft(h * keep, nfft), np.fft.rfftfreq(nfft, 1.0 / rate)


def an_sweeps(y, x, info, rate):
    res = {}
    f = None
    tail = int(TAIL_S * rate)
    for start, n, kind, _a in info["segments"]:
        w = slice(start, start + n + tail)
        xl, xr = x[w, 0], x[w, 1]
        ym, ys = ms_of(y[w])
        xm, xs = (xl + xr) / 2, (xl - xr) / 2
        if kind == "L":
            res["LL"], f = gated(y[w, 0], xl, n + tail)
            res["LR"], f = gated(y[w, 1], xl, n + tail)
        elif kind == "R":
            res["RL"], f = gated(y[w, 0], xr, n + tail)
            res["RR"], f = gated(y[w, 1], xr, n + tail)
        elif kind == "M":
            res["MM"], f = gated(ym, xm, n + tail)
            res["MS"], f = gated(ys, xm, n + tail)
        elif kind == "S":
            res["SS"], f = gated(ys, xs, n + tail)
            res["SM"], f = gated(ym, xs, n + tail)
        elif kind == "J":
            # the side jack: the left channel reaches both outputs as M
            res["JL"], f = gated(y[w, 0], xl, n + tail)
            res["JR"], f = gated(y[w, 1], xl, n + tail)
            res["JM"], f = gated(ym, xl, n + tail)
            res["JS"], f = gated(ys, xl, n + tail)
    res["f"] = f
    return res


def print_resp(res, keys):
    f = res["f"]
    idx = [int(np.argmin(abs(f - p))) for p in POINTS]
    print("     Hz" + "".join("%16s" % k for k in keys))
    for p, i in zip(POINTS, idx):
        print("%7g" % p + "".join("%9.2f %6.1f" % (db(res[k][i]),
                                                   deg(res[k][i]))
                                  for k in keys))


def track(z, f, rate, win, hop):
    """the complex amplitude of a tone f in z, a Hann window of win frames
    every hop frames: amplitude 1 for a sine of peak 1"""
    w = np.hanning(win)
    w /= w.sum() / 2
    t = np.arange(len(z)) / rate
    d = z * np.exp(-2j * np.pi * f * t)
    view = np.lib.stride_tricks.sliding_window_view(d, win)[::hop]
    a = view @ w
    # a sine of phase 0 at the segment's start gives 1
    return np.arange(len(a)) * hop + win // 2, a * 1j


def an_tones(y, x, info, rate):
    start, n, _k = info["segments"][0]
    ym, ys = ms_of(y[start:start + n])
    freqs = [t[1] for t in info["tones"]]
    res = {"tones": info["tones"], "start": start}
    for kind, f, level in info["tones"]:
        gap = min([abs(f - g) for g in freqs if g != f] or [1000.0])
        win = int(max(0.001, 4.0 / gap) * rate)
        hop = max(win // 3, int(0.0005 * rate))
        z = ym if kind == "M" else ys
        at, a = track(z, f, rate, win, hop)
        key = "%s%g" % (kind, f)
        res[key + "_at"] = at + start
        res[key] = a / (10 ** (level / 20.0))
    return res


def an_ladder(y, x, info, rate):
    hold = int(info["hold"] * rate)
    res = {"levels": np.array(info["levels"], float)}
    for start, n, kind, f in info["segments"]:
        rows = []
        for i, lv in enumerate(info["levels"]):
            a = start + i * hold + hold // 10
            b = start + (i + 1) * hold - hold // 10
            seg = y[a:b]
            t = np.arange(len(seg)) / rate
            basis = np.column_stack([np.sin(2 * np.pi * f * t),
                                     np.cos(2 * np.pi * f * t),
                                     np.ones(len(t))])
            row = []
            for c in range(2):
                coef, *_ = np.linalg.lstsq(basis, seg[:, c], rcond=None)
                fit = basis @ coef
                amp = math.hypot(coef[0], coef[1])
                resid = np.sqrt(np.mean((seg[:, c] - fit) ** 2))
                row += [20 * math.log10(max(amp, 1e-12)),
                        20 * math.log10(max(resid, 1e-12) / max(amp, 1e-12)
                                        * math.sqrt(2))]
            rows.append(row)
        res[kind] = np.array(rows)
    return res


def an_multitone(y, x, info, rate):
    per = info["period"]
    start, n, _k = info["segments"][0]
    count = n // per
    ym, ys = ms_of(y[start:start + count * per])
    fm = np.fft.rfft(ym.reshape(count, per), axis=1) / (per / 2)
    fs = np.fft.rfft(ys.reshape(count, per), axis=1) / (per / 2)
    mk = np.array([b[0] for b in info["m_bins"]])
    mx = np.array([complex(b[1], b[2]) for b in info["m_bins"]])
    sk = np.array([b[0] for b in info["s_bins"]])
    sx = np.array([complex(b[1], b[2]) for b in info["s_bins"]])
    gm, gs = (np.repeat([10 ** (g / 20.0) for g in info[key]],
                        info["step_periods"])[:count, None]
              for key in ("m_steps", "s_steps"))
    return {"m_hz": mk * rate / per, "s_hz": sk * rate / per,
            "MM": fm[:, mk] / (mx * gm), "MS": fs[:, mk] / (mx * gm),
            "SS": fs[:, sk] / (sx * gs), "SM": fm[:, sk] / (sx * gs),
            "m_gain": gm[:, 0], "s_gain": gs[:, 0], "period": per}


def an_band(y, x, info, rate):
    """each part of the band in each period: its level against what was
    played, the width it comes out with (S against M) and its balance (L
    against R), in dB; NaN where the part is silent"""
    per = info["period"]
    start, n, _k = info["segments"][0]
    count = n // per
    seg = y[start:start + count * per]
    fl = np.fft.rfft(seg[:, 0].reshape(count, per), axis=1) / (per / 2)
    fr = np.fft.rfft(seg[:, 1].reshape(count, per), axis=1) / (per / 2)
    res = {"names": np.array([pt["name"] for pt in info["parts"]]),
           "period": per}
    for pt in info["parts"]:
        k = np.array(pt["bins"])
        li = np.array([complex(*v) for v in pt["l"]])
        ri = np.array([complex(*v) for v in pt["r"]])
        g = np.array(pt["rhythm"][:count])[:, None]
        lo, ro = fl[:, k], fr[:, k]
        e_in = np.sum(np.abs(li) ** 2 + np.abs(ri) ** 2) * g[:, 0] ** 2
        e_out = np.sum(np.abs(lo) ** 2 + np.abs(ro) ** 2, axis=1)
        mo, so = (lo + ro) / 2, (lo - ro) / 2
        on = g[:, 0] > 0
        with np.errstate(divide="ignore", invalid="ignore"):
            level = np.where(on, 10 * np.log10(e_out / e_in), np.nan)
            width = np.where(on, 10 * np.log10(np.sum(np.abs(so) ** 2, 1) /
                                               np.sum(np.abs(mo) ** 2, 1)),
                             np.nan)
            bal = np.where(on, 10 * np.log10(np.sum(np.abs(lo) ** 2, 1) /
                                             np.sum(np.abs(ro) ** 2, 1)),
                           np.nan)
        res[pt["name"] + "_level"] = level
        res[pt["name"] + "_width"] = width
        res[pt["name"] + "_bal"] = bal
    return res


def cmd_take(a):
    rate, x = read_wav(a.vector)
    info = json.load(open(os.path.splitext(a.vector)[0] + ".json"))
    rrate, rec = read_wav(a.take)
    if rrate != rate:
        raise SystemExit("the take's rate isn't the vector's")
    y, al = align(rec, info, rate)
    print("align  start %.2f end %.2f frames, clock %+.3f ppm, markers %.2f %.2f"
          % (al["start"], al["end"], (al["rho"] - 1) * 1e6, *al["strength"]))
    kind = info["kind"]
    if kind == "sweeps":
        res = an_sweeps(y, x, info, rate)
        keys = [k for k in ("SS", "MS", "SM", "MM", "LL", "RR", "JM", "JS")
                if k in res]
        print_resp(res, keys)
    elif kind == "tones":
        res = an_tones(y, x, info, rate)
        for k in res:
            if k.endswith("_at") or k in ("tones", "start"):
                continue
            v = res[k]
            print("%-7s first second %7.2f dB  last second %7.2f dB" % (
                k, db(np.median(np.abs(v[:200]))), db(np.median(np.abs(v[-200:])))))
    elif kind == "ladder":
        res = an_ladder(y, x, info, rate)
        print("  level   S: out L dB  THD+N   out R dB  THD+N"
              "    M: out L dB  THD+N   out R dB  THD+N")
        for i, lv in enumerate(info["levels"]):
            s, m = res["S"][i], res["M"][i]
            print("%7d %10.2f %6.1f %10.2f %6.1f %12.2f %6.1f %10.2f %6.1f"
                  % (lv, *s, *m))
    elif kind == "band":
        res = an_band(y, x, info, rate)
        print("part      level dB  spread   width dB  balance dB")
        for name in res["names"]:
            lv, wd, bl = (res[name + k] for k in ("_level", "_width", "_bal"))
            print("%-8s %9.2f %7.2f %10.2f %11.2f" % (
                name, np.nanmean(lv), np.nanstd(lv), np.nanmean(wd),
                np.nanmean(bl)))
    elif kind == "multitone":
        res = an_multitone(y, x, info, rate)
        hz = (200, 450, 1000, 2000, 5000)
        for k in ("SS", "MS", "MM"):
            f = res["s_hz" if k[0] == "S" else "m_hz"]
            cols = [int(np.argmin(abs(f - h))) for h in hz]
            print("%s period" % k + "".join("%9.0f Hz" % f[c] for c in cols))
            for p in range(0, len(res[k]), 8):
                print("%9d " % p + "".join("%12.2f" % db(res[k][p, c])
                                           for c in cols))
    else:
        raise SystemExit("unknown kind %s" % kind)
    res["align"] = np.array([al["start"], al["end"], al["rho"], al["lag"]])
    if a.out:
        np.savez(a.out, **{k: np.asarray(v) for k, v in res.items()})


def cmd_ratio(a):
    on, off = np.load(a.on, allow_pickle=True), np.load(a.off, allow_pickle=True)
    keys = [k for k in ("SS", "MS", "SM", "MM", "JM", "JS") if k in on.files]
    res = {"f": on["f"]}
    for k in keys:
        ref = off[k[0] * 2] if k[0] * 2 in off.files else off[k]
        if k.startswith("J"):
            ref = off["JM"]
        res[k] = on[k] / ref
    print_resp(res, keys)


def log_actions(path):
    """an s3drun log's actions, each with the vector's frame that played as
    it started, from the playback's status lines"""
    st, acts = [], []
    for line in open(path):
        w = line.split()
        if w[:2] == ["S", "p"]:
            st.append((int(w[2]), int(w[3]) - int(w[4])))
        elif w and w[0] == "A" and w[2] != "-":
            acts.append({"frame": int(w[1]), "t0": int(w[2]),
                         "t1": int(w[3]), "text": " ".join(w[5:])})
    t, f = np.array(st, float).T
    for b in acts:
        b["played"] = float(np.interp(b["t0"], t, f))
    return acts


def step_of(at, v, w, lo, hi, rate):
    """a tone's step at frame w, from its track in dB: the level before and
    after, the ms from w to the middle of the step and to the end of its
    settling within 0.5 dB, and the extremes around w"""
    pre = (at > max(lo, w - 0.5 * rate)) & (at < w - 0.05 * rate)
    post = (at > w + 0.1 * rate) & (at < min(hi, w + rate) - 0.05 * rate)
    if not pre.any() or not post.any():
        return None
    b, e = float(np.median(v[pre])), float(np.median(v[post]))
    near = (at > w - 0.05 * rate) & (at < w + 0.1 * rate)
    lo_db, hi_db = float(v[near].min()), float(v[near].max())
    mid = settle = float("nan")
    span = (at > w - 0.05 * rate) & (at <= at[post][-1])
    a2, v2 = at[span], v[span]
    if abs(e - b) >= 3.0:
        cross = np.nonzero((v2 - (b + e) / 2) * np.sign(e - b) > 0)[0]
        if len(cross):
            mid = (a2[cross[0]] - w) / rate * 1e3
    off = np.nonzero(np.abs(v2 - e) >= 0.5)[0]
    if len(off) and off[-1] + 1 < len(a2):
        settle = (a2[off[-1] + 1] - w) / rate * 1e3
    return b, e, mid, settle, lo_db - b, hi_db - b


def cmd_actions(a):
    rate, x = read_wav(a.vector)
    info = json.load(open(os.path.splitext(a.vector)[0] + ".json"))
    _r, rec = read_wav(a.take)
    y, al = align(rec, info, rate)
    print("align  start %.2f, clock %+.3f ppm"
          % (al["start"], (al["rho"] - 1) * 1e6))
    res = an_tones(y, x, info, rate)
    keys = ["%s%g" % (k, f) for k, f, _l in info["tones"]]
    acts = log_actions(a.log)
    played = [b["played"] for b in acts] + [len(y)]
    print("%-46s %8s %10s %7s %7s %7s %7s %7s" % (
        "", "tone", "before", "after", "mid ms", "settle", "min", "max"))
    for i, b in enumerate(acts):
        w = b["played"]
        print("%s: frame %d played %+.2f ms later, the write took %.0f us"
              % (b["text"], b["frame"], (w - b["frame"]) / rate * 1e3,
                 (b["t1"] - b["t0"]) / 1e3))
        for k in keys:
            r = step_of(res[k + "_at"], db(res[k]), w, played[i - 1] if i
                        else 0, played[i + 1], rate)
            if r:
                print("%46s %8s %10.2f %7.2f %7.1f %7.1f %7.2f %7.2f"
                      % ("", k, *r))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    sub = ap.add_subparsers(dest="cmd", required=True)
    t = sub.add_parser("take")
    t.add_argument("vector")
    t.add_argument("take")
    t.add_argument("-o", dest="out")
    r = sub.add_parser("ratio")
    r.add_argument("on")
    r.add_argument("off")
    c = sub.add_parser("actions")
    c.add_argument("vector")
    c.add_argument("take")
    c.add_argument("log")
    a = ap.parse_args()
    {"take": cmd_take, "ratio": cmd_ratio, "actions": cmd_actions}[a.cmd](a)


if __name__ == "__main__":
    main()
