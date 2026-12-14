# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""session 5: the limit's attack (fall) and release (rise), from the audio
that the VX recorded and from the watch of 5Eh, for each value of 58h

usage: ar.py DIR VECTORDIR

The gain g comes from the S out at 1 kHz alone. With z the tone's tracked
complex amplitude, z_byp the S path with the effect off (the bypass part)
and z_full the S out at full gain (the first quiet part):

    g / g_full = (z - z_byp) / (z_full - z_byp)

which is real if the effect's copy is the S's band-passed copy times one
real gain, as measured. The quiet parts are 24 dB under the loud ones, so
their references scale by that exactly. Each ramp is fitted with a line in
dB between 1 dB from its ends. The counter 5Eh steps 0.1875 dB, and its
fits are steps a second over the same parts, from the watch's times.

Two hypotheses for the release, with n and h the low and high four bits:
  H1 (a ratio of the attack): rise = 1378.1 / (n + 1) / (h + 1) steps/s
  H0 (a rate of its own):     rise = 1378.1 / (h + 1) steps/s
"""
import glob
import json
import os
import re
import sys

import numpy as np

WT = os.environ.get(
    "S3D_TOOLS", os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
sys.path.insert(0, WT)
import s3dfit  # noqa: E402

RATE = 48000
WIN, HOP = 480, 48           # 10 ms windows, a point each ms
BASE = 22049.4 / 16          # the counter's fastest steps a second
STEP_DB = 0.1875
QUIET = 10 ** (-24 / 20.0)   # the quiet S against the loud


def db(x):
    return 20 * np.log10(np.maximum(np.abs(x), 1e-12))


def part(info, at, key, lo=0.0, hi=0.0):
    start, n = info["parts"][key]
    return (at >= start + lo * RATE) & (at < start + n - hi * RATE)


def fit_ramp(t, g, low, top=-1.0, margin=1.0):
    """the slope in dB/s of the ramp in g(t) between low plus margin and
    top, its RMS residual and its span: the longest run of points there"""
    k = (g < top) & (g > low + margin)
    idx = np.nonzero(k)[0]
    if len(idx) < 8:
        return float("nan"), float("nan"), 0.0, None
    # one contiguous run, the first that is long
    runs = np.split(idx, np.nonzero(np.diff(idx) > 3)[0] + 1)
    run = max(runs, key=len)
    tt, gg = t[run], g[run]
    p = np.polyfit(tt, gg, 1)
    res = gg - np.polyval(p, tt)
    return (float(p[0]), float(np.sqrt(np.mean(res ** 2))),
            float(gg.max() - gg.min()), p)


def audio(take, vecdir):
    rate, _x = s3dfit.read_wav(os.path.join(vecdir, "ar.wav"))
    info = json.load(open(os.path.join(vecdir, "ar.json")))
    _r, rec = s3dfit.read_wav(take)
    y, al = s3dfit.align(rec, info, rate)
    _m, s = s3dfit.ms_of(y)
    at, z = s3dfit.track(s, 1000.0, rate, WIN, HOP)
    z_full_q = np.median(z[part(info, at, "full", 0.3, 0.05)].real) + \
        1j * np.median(z[part(info, at, "full", 0.3, 0.05)].imag)
    zb = z[part(info, at, "bypass", 0.15, 0.05)]
    z_byp_l = np.median(zb.real) + 1j * np.median(zb.imag)
    z_byp_q = z_byp_l * QUIET
    z_full_l = z_full_q / QUIET
    out = {"align": al, "full_db": float(db(z_full_q - z_byp_q) - db(z_byp_q))}
    # each part from 20 ms after its start, where the windows have left the
    # S's step or the switch
    for key, zf, zb_ in (("fall", z_full_l, z_byp_l),
                         ("rise", z_full_q, z_byp_q),
                         ("fadein", z_full_q, z_byp_q)):
        k = part(info, at, key, 0.02, 0.05)
        r = (z[k] - zb_) / (zf - zb_)
        t = at[k] / rate
        g = db(r)
        if key == "fall":
            hold = float(np.median(g[t > t[-1] - 0.4]))
            out["hold_db"] = hold
            low = hold
        elif key == "rise":
            low = out["hold_db"]
        else:
            low = -25.0
        slope, rms, span, line = fit_ramp(t, g, low, margin=1.0)
        out[key] = (slope, rms, span)
        out[key + "_line"] = line
        big = np.abs(r) > 0.3
        out[key + "_phase"] = float(np.degrees(np.median(np.angle(r[big])))) \
            if big.any() else float("nan")
        if key == "rise" and line is not None:
            # the time from the S's drop to where the fitted rise leaves the
            # hold: no hold time before the release means a few ms, the
            # detector's lateness
            start = info["parts"]["rise"][0] / rate
            t_leave = (out["hold_db"] - line[1]) / line[0]
            out["rise_delay_ms"] = float((t_leave - start) * 1e3)
        elif key == "rise":
            out["rise_delay_ms"] = float("nan")
    return out


def counter(logpath):
    """the watch of 5Eh: (seconds, value) and the playback's frame mapping"""
    st, tv, acts = [], [], []
    for line in open(logpath):
        w = line.split()
        if not w:
            continue
        if w[:2] == ["S", "p"]:
            st.append((int(w[2]), int(w[3]) - int(w[4])))
        elif w[0] == "w" and w[2] == "5E":
            tv.append((int(w[1]), int(w[3], 16)))
        elif w[0] == "A" and w[2] != "-":
            acts.append((int(w[1]), int(w[2]), " ".join(w[5:])))
    return np.array(st, float), np.array(tv, float), acts


def counter_rates(st, tv, info):
    """steps a second of the fall, the rise and the fade-in, each a line
    through the counter's values in its part of the vector, 4 steps from
    each end; and the hold, the least value and the full value"""
    t = tv[:, 0] / 1e9
    v = tv[:, 1]
    # the vector's frame that played at each reading
    f = np.interp(tv[:, 0], st[:, 0], st[:, 1])

    def inpart(key, lo=0.0):
        start, n = info["parts"][key]
        return (f >= start + lo * RATE) & (f < start + n)

    # the watch logs each change, so the value at a frame is the last one
    # logged before it
    def value_at(frame):
        i = np.searchsorted(f, frame, side="right") - 1
        return float(v[max(i, 0)])

    fs, fn = info["parts"]["fall"]
    full = value_at(fs)
    grid = np.linspace(fs + fn - 0.4 * RATE, fs + fn, 200)
    hold = float(np.median([value_at(g) for g in grid]))
    fall = inpart("fall")
    tf_, vf_ = t[fall], v[fall]
    lo_i = int(np.argmin(vf_))
    least = float(vf_[lo_i])
    fall_k = np.arange(lo_i + 1)
    fall_k = fall_k[(vf_[fall_k] <= full - 4) & (vf_[fall_k] >= least + 4)]
    rise = inpart("rise")
    tr, vr = t[rise], v[rise]
    rise_k = np.nonzero((vr >= hold + 4) & (vr <= full - 4))[0]
    fade = inpart("fadein")
    tq, vq = t[fade], v[fade]
    fade_k = np.nonzero((vq >= 4) & (vq <= full - 4))[0]

    def slope(tt, vv):
        if len(tt) < 4:
            return float("nan")
        return float(np.polyfit(tt, vv, 1)[0])

    return {"full": full, "hold": hold, "least": least,
            "fall": slope(tf_[fall_k], vf_[fall_k]),
            "rise": slope(tr[rise_k], vr[rise_k]),
            "fadein": slope(tq[fade_k], vq[fade_k])}


def main():
    d, vecdir = sys.argv[1], sys.argv[2]
    takes = sorted(glob.glob(os.path.join(d, "ar-*.wav")),
                   key=lambda p: int(re.search(r"ar-(\d+)", p).group(1)))
    rows = []
    for path in takes:
        v58 = int(re.search(r"ar-(\d+)", path).group(1))
        n, h = v58 & 15, v58 >> 4
        a = audio(path, vecdir)
        st, tv, acts = counter(os.path.splitext(path)[0] + ".log")
        info = json.load(open(os.path.join(vecdir, "ar.json")))
        c = counter_rates(st, tv, info)
        fall_m = BASE / (n + 1) * STEP_DB
        rows.append((v58, n, h, (n + 1) * (h + 1), a, c, fall_m))
    print("dB a second; audio from the VX's S out at 1 kHz, counter from 5Eh")
    print("58h  n  h (n+1)(h+1) | fall: audio counter model | "
          "rise: audio counter  H1 ratio  H0 own | fade-in: audio counter")
    for v58, n, h, prod, a, c, fall_m in sorted(rows, key=lambda r: (r[3], r[1])):
        print("%02Xh %2d %2d %6d      | %7.2f %7.2f %6.2f   "
              "| %7.2f %7.2f %7.2f %8.2f | %7.2f %7.2f"
              % (v58, n, h, prod, -a["fall"][0], -c["fall"] * STEP_DB, fall_m,
                 a["rise"][0], c["rise"] * STEP_DB, fall_m / (h + 1),
                 BASE / (h + 1) * STEP_DB, a["fadein"][0], c["fadein"] * STEP_DB))
    print()
    print("58h  hold dB: audio counter  overshoot dB  fit RMS dB: fall rise fade"
          "  phase of g deg: fall rise  rise starts, ms after the S drops")
    for v58, n, h, prod, a, c, fall_m in sorted(rows, key=lambda r: (r[3], r[1])):
        print("%02Xh   %13.2f %7.2f %10.2f %17.3f %5.3f %5.3f %11.1f %5.1f %14.1f"
              % (v58, a["hold_db"], (c["hold"] - c["full"]) * STEP_DB,
                 (c["least"] - c["hold"]) * STEP_DB,
                 a["fall"][1], a["rise"][1], a["fadein"][1],
                 a["fall_phase"], a["rise_phase"], a["rise_delay_ms"]))


if __name__ == "__main__" and "--onsets" not in sys.argv:
    main()


def onsets(st, tv, info):
    """ms from the S's rise to the counter's first step down, and from its
    drop to the first step up out of the hold, on the playback's clock"""
    f = np.interp(tv[:, 0], st[:, 0], st[:, 1])
    v = tv[:, 1]
    fs = info["parts"]["fall"][0]
    rs = info["parts"]["rise"][0]
    down = np.nonzero((f >= fs) & (np.r_[0, np.diff(v)] < 0))[0]
    # out of the hold: the first step up after the drop that the hold's
    # dither of a step can't explain, two steps over the hold's least
    before = (f > rs - 0.4 * RATE) & (f < rs)
    top = v[before].max() if before.any() else v[0]
    up = np.nonzero((f >= rs) & (v > top))[0]
    first_up = np.nonzero((f >= rs) & (np.r_[0, np.diff(v)] > 0))[0]
    ms = lambda i: (f[i] - fs) / RATE * 1e3  # noqa: E731
    return (ms(down[0]) if len(down) else float("nan"),
            (f[first_up[0]] - rs) / RATE * 1e3 if len(first_up) else float("nan"),
            (f[up[0]] - rs) / RATE * 1e3 if len(up) else float("nan"))


if __name__ == "__main__" and "--onsets" in sys.argv:
    d = sys.argv[1]
    info = json.load(open(os.path.join(d, "ar.json")))
    print("58h  first step down after the S rises, ms | first step up after it"
          " drops, ms | over the hold's top, ms | one release step, ms")
    for path in sorted(glob.glob(os.path.join(d, "ar-*.log")),
                       key=lambda p: int(re.search(r"ar-(\d+)", p).group(1))):
        v58 = int(re.search(r"ar-(\d+)", path).group(1))
        n, h = v58 & 15, v58 >> 4
        st, tv, _a = counter(path)
        a, b, c = onsets(st, tv, info)
        print("%02Xh %22.1f %24.1f %22.1f %20.1f" % (
            v58, a, b, c, 1e3 * (n + 1) * (h + 1) / BASE))
