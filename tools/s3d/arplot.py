# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""session 5's gain against time, from the audio: one panel per group of
58h values that share (n + 1)(h + 1)

usage: arplot.py [DIR]   DIR holds the ar-*.wav takes, ar.wav and ar.json
                         (S3D_DATA, else the current folder)
"""
import json
import os
import sys

import matplotlib
matplotlib.use("Agg")
import matplotlib.pyplot as plt  # noqa: E402
import numpy as np  # noqa: E402

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import ar  # noqa: E402

D = sys.argv[1] if len(sys.argv) > 1 else os.environ.get("S3D_DATA", ".")
GROUPS = [(16, [0x33, 0xF0, 0x0F]), (32, [0xF1, 0x1F]),
          (50, [0x94, 0x49]), (64, [0x77, 0x3F, 0xF3])]
COLORS = ["#257de0", "#f47230", "#00b894"]
INK, INK2, GRID = "#1f1f1f", "#6b6b6b", "#e6e6e6"


def gain(v58):
    """seconds from the S's rise, and the gain in dB from the audio, over
    the fall and the rise"""
    rate, _x = ar.s3dfit.read_wav(os.path.join(D, "ar.wav"))
    info = json.load(open(os.path.join(D, "ar.json")))
    _r, rec = ar.s3dfit.read_wav(os.path.join(D, "ar-%d.wav" % v58))
    y, _al = ar.s3dfit.align(rec, info, rate)
    _m, s = ar.s3dfit.ms_of(y)
    at, z = ar.s3dfit.track(s, 1000.0, rate, ar.WIN, ar.HOP)
    med = lambda zz: np.median(zz.real) + 1j * np.median(zz.imag)  # noqa: E731
    zfq = med(z[ar.part(info, at, "full", 0.3, 0.05)])
    zbl = med(z[ar.part(info, at, "bypass", 0.15, 0.05)])
    ts, gs = [], []
    for key, zf, zb in (("fall", zfq / ar.QUIET, zbl),
                        ("rise", zfq, zbl * ar.QUIET)):
        k = ar.part(info, at, key, 0.012, 0.25)
        ts.append(at[k] / rate)
        gs.append(ar.db((z[k] - zb) / (zf - zb)))
    t0 = info["parts"]["fall"][0] / rate
    return np.concatenate(ts) - t0, np.concatenate(gs)


fig, axes = plt.subplots(1, 4, figsize=(15, 4.6), sharey=True)
for ax, (prod, values) in zip(axes, GROUPS):
    for i, v58 in enumerate(values):
        n, h = v58 & 15, v58 >> 4
        t, g = gain(v58)
        fall = ar.BASE / (n + 1) * ar.STEP_DB
        rise = fall / (h + 1)
        ax.plot(t, g, color=COLORS[i], lw=2,
                label="%02Xh: attack %.1f, release %.2f dB/s" % (v58, fall, rise))
        # a direct label on each attack, where the lines part
        fall_k = np.nonzero((t < 1.5) & (g < (-3.0, -7.0, -11.0)[i]))[0]
        j = fall_k[0] if len(fall_k) else 0
        ax.annotate("%02Xh" % v58, (t[j], g[j]), xytext=(5, 0),
                    textcoords="offset points", color=INK, fontsize=9,
                    va="center")
    ax.set_title("(n+1)(h+1) = %d: release %.2f dB/s for all" % (
        prod, ar.BASE / prod * ar.STEP_DB), color=INK, fontsize=10)
    ax.axvline(1.5, color=INK2, lw=1, ls=":")
    ax.text(1.53, -15.6, "S drops", color=INK2, fontsize=8)
    ax.set_xlim(-0.1, 4.8)
    ax.set_ylim(-16, 6.5)
    ax.grid(color=GRID, lw=0.8)
    ax.set_axisbelow(True)
    for sp in ("top", "right"):
        ax.spines[sp].set_visible(False)
    for sp in ("left", "bottom"):
        ax.spines[sp].set_color(INK2)
    ax.tick_params(colors=INK2, labelsize=8)
    ax.set_xlabel("seconds after the S rises", color=INK2, fontsize=9)
    ax.legend(loc="upper right", fontsize=7.5, frameon=False, labelcolor=INK)
axes[0].set_ylabel("gain of the effect's copy, dB under full", color=INK2,
                   fontsize=9)
fig.suptitle("ES1869 limit, measured through the VX Pocket: equal (n+1)(h+1) "
             "gives the same release, whatever the attack", color=INK,
             fontsize=12, x=0.01, ha="left")
fig.tight_layout(rect=(0, 0, 1, 0.94))
out = os.path.join(D, "ar-groups.png")
fig.savefig(out, dpi=110)
print(out)
