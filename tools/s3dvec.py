#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Make the test vectors for the measurements of the ES1869's 3-D effect.

usage: s3dvec.py OUTDIR [--only NAME...] [--list]

Each vector is a 48 kHz WAV with a chirp marker at each end, played on both
channels alike: the effect leaves M alone, so the markers align a take
whatever the effect does to S. NAME.json describes the vector's segments
for tools/s3dfit.py, and NAME.sched, where there is one, holds the actions
that tools/s3drun.c runs at given frames.
"""
import argparse
import json
import math
import os
import random
import sys

import numpy as np

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import testsig as ts  # noqa: E402

RATE = 48000
LEAD_S = 0.3                # silence before the start marker
GAP_S = 0.3                 # between a marker and the body
TAIL_S = 0.3                # after the end marker
PERIOD = 2048               # the multitone's period, 42.7 ms
PARAM = "/sys/module/snd_es1869/parameters/"


def amp(db):
    return 10.0 ** (db / 20.0)


def frames(s):
    return int(round(s * RATE))


def frame(body):
    """body between an up chirp and a down chirp on both channels"""
    up, down = ts.marker(RATE), ts.marker(RATE, down=True)
    lead, gap, tail = frames(LEAD_S), frames(GAP_S), frames(TAIL_S)
    n_m = len(up)
    b = lead + n_m + gap
    c = b + len(body) + gap
    out = np.zeros((c + n_m + tail, 2))
    out[lead:lead + n_m] = up[:, None]
    out[b:b + len(body)] = body
    out[c:c + n_m] = down[:, None]
    return out, {"rate": RATE, "body": [b, len(body)], "marks": [lead, c],
                 "mark_len": n_m}


def sweep(seconds, f1=20.0, f2=22000.0):
    """Farina's sweep with testsig's ramps, at amplitude 1, and its L"""
    n = frames(seconds)
    x, big_l = ts.ess_wave(f1, f2, n, RATE)
    n_in = int(big_l * math.log(2) / 6 * RATE)
    n_out = int(big_l * math.log(2) / 24 * RATE)
    return ts.ramp(x, n_in, n_out), big_l


def lr(m, s):
    """left and right from M and S: L = M + S, R = M - S"""
    return np.column_stack([m + s, m - s])


def v_cal():
    """the 2x2 response four ways: sweeps on L, R, M and S"""
    x, big_l = sweep(4.0)
    n, gap = len(x), frames(0.5)
    kinds = (("L", amp(-20)), ("R", amp(-20)), ("M", amp(-20)),
             ("S", amp(-26)))
    body = np.zeros((4 * n + 3 * gap, 2))
    segs = []
    for i, (k, a) in enumerate(kinds):
        at = i * (n + gap)
        if k == "L":
            body[at:at + n, 0] = a * x
        elif k == "R":
            body[at:at + n, 1] = a * x
        elif k == "M":
            body[at:at + n] = lr(a * x, 0 * x)
        else:
            body[at:at + n] = lr(0 * x, a * x)
        segs.append([at, n, k, a])
    out, info = frame(body)
    b = info["body"][0]
    info.update(kind="sweeps", f1=20.0, f2=22000.0, L=big_l,
                segments=[[b + a, m, k, g] for a, m, k, g in segs])
    return out, info, None


def tone(f, n, phase=0.0):
    t = np.arange(n) / RATE
    return np.sin(2 * np.pi * f * t + phase)


def stepped(levels, hold, f, ramp_s=0.005):
    """a tone whose peak steps through levels (dBFS), each held hold s,
    with short linear ramps between steps"""
    n = frames(hold)
    env = np.concatenate([np.full(n, amp(v)) for v in levels])
    r = frames(ramp_s)
    k = np.ones(r) / r
    env = np.convolve(np.concatenate([np.full(r, env[0]), env]), k)[r:r + len(env)]
    return env * tone(f, len(env))


def v_ladder():
    """the clip points: S at 450 Hz, then M at 1 kHz, -40 to -14 dBFS"""
    levels = list(range(-40, -13))
    hold = 0.3
    s = stepped(levels, hold, 450.0)
    m = stepped(levels, hold, 1000.0)
    gap = frames(0.5)
    body = np.zeros((len(s) + gap + len(m), 2))
    body[:len(s)] = lr(0 * s, s)
    body[len(s) + gap:] = lr(m, 0 * m)
    out, info = frame(body)
    b = info["body"][0]
    info.update(kind="ladder", hold=hold, levels=levels,
                segments=[[b, len(s), "S", 450.0],
                          [b + len(s) + gap, len(m), "M", 1000.0]])
    return out, info, None


R1_TONES = (("M", 400.0, -24.0), ("S", 2000.0, -30.0), ("S", 300.0, -42.0),
            ("S", 700.0, -42.0))


def v_r1():
    """writes during steady tones, limit off: which act at once, which
    wait for a reset, and what the switch's and the hwdep's pulses do"""
    seconds = 44.0
    n = frames(seconds)
    m = np.zeros(n)
    s = np.zeros(n)
    for k, f, db in R1_TONES:
        x = amp(db) * tone(f, n)
        if k == "M":
            m += x
        else:
            s += x
    r = frames(0.05)
    env = np.ones(n)
    env[:r] = np.linspace(0, 1, r)
    env[-r:] = np.linspace(1, 0, r)
    out, info = frame(lr(m * env, s * env))
    b = info["body"][0]
    acts = [(1.0, "ctl MIXER:Master Playback Switch=0"),
            (1.1, "ctl MIXER:Master Playback Switch=1")]
    for t, v in ((3, 48), (5, 63), (7, 48), (9, 63), (11, 62), (13, 63),
                 (15, 31), (17, 32), (19, 31), (21, 63)):
        acts.append((t, "ctl MIXER:3D Control - Level=%d" % v))
    # the driver's Mono Switch is 50h bit 1, the effect monitor
    acts += [(23, "ctl CARD:3D Control - Mono Switch=1"),
             (25, "ctl CARD:3D Control - Mono Switch=0"),
             (27, "ctl MIXER:3D Control - Switch=0"),
             (29, "ctl MIXER:3D Control - Switch=1")]
    names = ("Rise Level", "Fall Level", "Rise Speed", "Fall Speed",
             "Fixed Level")
    for i, (name, v) in enumerate(zip(names, (143, 149, 9, 4, 128))):
        acts.append((31 + 0.5 * i, "ctl CARD:3D Control - Limit %s=0" % name))
        acts.append((35 + 0.5 * i, "ctl CARD:3D Control - Limit %s=%d"
                     % (name, v)))
    acts += [(39, "sysfs " + PARAM + "spatial_switch=1"),
             (41, "pulse 1000")]
    acts.sort(key=lambda a: a[0])
    sched = [(b + frames(t), a) for t, a in acts]
    info.update(kind="tones", tones=[list(t) for t in R1_TONES],
                segments=[[b, n, "steady"]],
                actions=[[b + frames(t), a] for t, a in acts])
    return out, info, sched


# AutoSpace's probe: (seconds, the S tone's dBFS or None, the M tone on)
PROBE_STEPS = ((3.0, -54.0, True), (3.0, -30.0, True), (4.0, -54.0, True),
               (3.0, -30.0, True), (4.0, -54.0, True), (3.0, None, False),
               (3.0, -30.0, False), (4.0, -54.0, True))
PROBE_TONES = (("M", 400.0, -30.0), ("S", 1000.0, -30.0))
PROBE_RESET_S = 15.0        # a reset pulse, in the fifth step's quiet S


def v_probe():
    """AutoSpace held and let go, for a watch of the registers: a steady M,
    an S that steps 24 dB over the level the hold keeps and back, silence,
    then S with no M, and a reset where the S is quiet"""
    n = sum(frames(t) for t, _s, _m in PROBE_STEPS)
    m_env, s_env = np.zeros(n), np.zeros(n)
    at, acts = 0, []
    for i, (t, sdb, m_on) in enumerate(PROBE_STEPS):
        k = frames(t)
        m_env[at:at + k] = 1.0 if m_on else 0.0
        if sdb is not None:
            s_env[at:at + k] = amp(sdb - PROBE_TONES[1][2])
        acts.append((at / RATE, "mark step %d" % i))
        at += k
    r = frames(0.005)
    m_env = np.convolve(m_env, np.ones(r) / r, mode="same")
    s_env = np.convolve(s_env, np.ones(r) / r, mode="same")
    fade = np.ones(n)
    f = frames(0.05)
    fade[:f], fade[-f:] = np.linspace(0, 1, f), np.linspace(1, 0, f)
    m = amp(PROBE_TONES[0][2]) * tone(PROBE_TONES[0][1], n) * m_env * fade
    s = amp(PROBE_TONES[1][2]) * tone(PROBE_TONES[1][1], n) * s_env * fade
    out, info = frame(lr(m, s))
    b = info["body"][0]
    acts.append((PROBE_RESET_S, "pulse 1000"))
    acts.sort(key=lambda a: a[0])
    sched = [(b + frames(t), a) for t, a in acts]
    info.update(kind="tones", tones=[list(t) for t in PROBE_TONES],
                steps=[list(st) for st in PROBE_STEPS],
                segments=[[b, n, "probe"]],
                actions=[[b + frames(t), a] for t, a in acts])
    return out, info, sched


def v_mono():
    """a sweep on the left channel alone, for the side jack (the Mic input,
    mono): played and recorded by the VX, whose streams start together"""
    x, big_l = sweep(6.0)
    out, info = frame(np.column_stack([amp(-20) * x, 0 * x]))
    out[:, 1] = 0
    b = info["body"][0]
    info.update(kind="sweeps", f1=20.0, f2=22000.0, L=big_l,
                segments=[[b, len(x), "J", amp(-20)]])
    return out, info, None


def multitone(bins, rms_db, _seed=None):
    """a low-crest multitone with one period of PERIOD frames, and each
    bin's complex amplitude"""
    a = np.ones(len(bins))
    x, _ = ts.low_crest(PERIOD, bins, a)
    x *= amp(rms_db) / np.sqrt(np.mean(x * x))
    spec = np.fft.rfft(x) / (PERIOD / 2)
    return x, [[int(k), float(spec[k].real), float(spec[k].imag)]
               for k in bins]


TF_STEPS = (-12.0, -6.0, 0.0, 6.0, 0.0, -12.0)


def tf_vector(m_steps, s_steps):
    """frequency over time: M on bins of 1 mod 4 and S on bins of 3 mod 4,
    each period 42.7 ms, with M and S stepped by their steps (dB) every 47
    periods"""
    m_bins, s_bins = ts.multitone_bins(PERIOD, RATE, 100.0, 16000.0)
    xm, m_spec = multitone(m_bins, -30.0, 1)
    xs, s_spec = multitone(s_bins, -36.0, 2)
    per = 47
    k = per * len(m_steps)

    def stepped(x, steps):
        g = np.concatenate([np.full(per * PERIOD, amp(v)) for v in steps])
        return np.tile(x, k) * g

    out, info = frame(lr(stepped(xm, m_steps), stepped(xs, s_steps)))
    b = info["body"][0]
    info.update(kind="multitone", period=PERIOD, m_bins=m_spec,
                s_bins=s_spec, m_steps=list(m_steps), s_steps=list(s_steps),
                step_periods=per, segments=[[b, k * PERIOD, "tf"]])
    return out, info, None


def v_tf():
    """S stepped under a steady M"""
    return tf_vector([0.0] * len(TF_STEPS), TF_STEPS)


def v_tfm():
    """M stepped under a steady S, for the effect monitor (50h bit 1)"""
    return tf_vector(TF_STEPS, [0.0] * len(TF_STEPS))


# the band: instruments on bins of their own, a period of 2048 frames each,
# with a level, a place (L and R gains, or "wide" for two unrelated phases)
# and a rhythm in periods; a beat is 12 periods, 0.512 s
BAND_BEAT = 12
BAND_BARS = 4               # bars of four beats, played twice
BAND = (
    # name, bins (Hz from-to, step of k mod 6, or a list), dBFS rms, place
    ("bass", [3, 5, 7, 9], -26.0, (1.0, 1.0)),
    ("kick", [2, 4, 6], -26.0, (1.0, 1.0)),
    ("snare", (200.0, 5000.0, 0), -30.0, (1.0, 1.0)),
    ("vocal", (230.0, 4000.0, 1), -28.0, (1.0, 1.0)),
    ("gtr_l", (230.0, 5000.0, 2), -38.0, (1.0, 0.0)),
    ("gtr_r", (230.0, 5000.0, 4), -38.0, (0.0, 1.0)),
    ("keys", (230.0, 2800.0, 3), -40.0, "wide"),
    ("hats", (5000.0, 15000.0, 5), -40.0, "wide"),
)


def band_rhythm(name, n):
    """an instrument's gain in each of n periods"""
    b = BAND_BEAT
    p = np.arange(n)
    beat, sub = p // b, p % b
    if name == "kick":
        return ((beat % 2 == 0) & (sub < 2)).astype(float)
    if name == "snare":
        return ((beat % 2 == 1) & (sub < 2)).astype(float)
    if name == "hats":
        return (sub % 6 == 0).astype(float)
    if name == "vocal":
        return ((p // (6 * b)) % 3 < 2).astype(float) * \
            ((p % (6 * b)) < 4 * b)
    if name == "gtr_r":
        return ((p // (8 * b)) % 2 == 0).astype(float)
    return np.ones(n)


def v_band():
    """music-like parts, each on bins of its own: bass, kick and snare,
    a vocal, guitars hard left and right, wide keys and hats, so that the
    analysis follows each one's level and place in every period, for the
    limit's two levels, with which the parts come forward and fall back"""
    n = BAND_BEAT * 4 * BAND_BARS * 2
    lo = np.zeros(PERIOD * n)
    ro = np.zeros(PERIOD * n)
    parts = []
    for name, bins, rms, place in BAND:
        if isinstance(bins, tuple):
            a = int(math.ceil(bins[0] * PERIOD / RATE))
            b = int(math.floor(bins[1] * PERIOD / RATE))
            bins = [k for k in range(a, b + 1) if k % 6 == bins[2]]
        x, spec = multitone(bins, rms, 11 + len(parts))
        if place == "wide":
            # the right channel's phases unrelated to the left's
            rot = np.exp(2j * np.pi * np.random.RandomState(
                31 + len(parts)).uniform(size=len(bins)))
            f = np.zeros(PERIOD // 2 + 1, complex)
            f[bins] = np.array([complex(b[1], b[2]) for b in spec]) * rot
            y = np.fft.irfft(f * (PERIOD / 2), PERIOD)
            spec_r = [[k, float(v.real), float(v.imag)]
                      for k, v in zip(bins, f[bins])]
            gl, gr = 1.0, 1.0
        else:
            y, spec_r = x, spec
            gl, gr = place
        env = np.repeat(band_rhythm(name, n), PERIOD)
        lo += gl * np.tile(x, n) * env
        ro += gr * np.tile(y, n) * env
        parts.append({"name": name, "bins": [b[0] for b in spec],
                      "l": [[gl * b[1], gl * b[2]] for b in spec],
                      "r": [[gr * b[1], gr * b[2]] for b in spec_r],
                      "rhythm": band_rhythm(name, n).tolist()})
    out, info = frame(np.column_stack([lo, ro]))
    b = info["body"][0]
    info.update(kind="band", period=PERIOD, parts=parts,
                segments=[[b, n * PERIOD, "band"]])
    return out, info, None


def v_lvl():
    """52h through every value, 0.5 s each from 3Fh down, under a steady
    multitone, then the effect off: the effect's gain for each step against
    the path alone"""
    m_bins, s_bins = ts.multitone_bins(PERIOD, RATE, 100.0, 16000.0)
    xm, m_spec = multitone(m_bins, -30.0, 1)
    xs, s_spec = multitone(s_bins, -36.0, 2)
    per = 12                # 0.512 s a value
    holds = 66              # 3Fh before the first write, 64 values, off
    k = per * holds
    out, info = frame(lr(np.tile(xm, k), np.tile(xs, k)))
    b = info["body"][0]
    sched = [(b + PERIOD * per * (i + 1),
              "ctl MIXER:3D Control - Level=%d" % (63 - i)) for i in range(64)]
    sched.append((b + PERIOD * per * 65, "ctl MIXER:3D Control - Switch=0"))
    info.update(kind="multitone", period=PERIOD, m_bins=m_spec,
                s_bins=s_spec, m_steps=[0.0] * holds, s_steps=[0.0] * holds,
                step_periods=per, segments=[[b, k * PERIOD, "lvl"]],
                levels=[63] + [63 - i for i in range(64)] + [-1])
    return out, info, sched


def v_rates():
    """the S quiet, loud, then quiet for long, over a steady M: the limit's
    fall and rise, which a watch of 5Eh times"""
    steps = ((1.0, -54.0, True), (1.5, -30.0, True), (5.0, -54.0, True))
    n = sum(frames(t) for t, _s, _m in steps)
    s_env = np.zeros(n)
    at = 0
    for t, sdb, _m in steps:
        k = frames(t)
        s_env[at:at + k] = amp(sdb - PROBE_TONES[1][2])
        at += k
    r = frames(0.005)
    s_env = np.convolve(s_env, np.ones(r) / r, mode="same")
    fade = np.ones(n)
    f = frames(0.05)
    fade[:f], fade[-f:] = np.linspace(0, 1, f), np.linspace(1, 0, f)
    m = amp(PROBE_TONES[0][2]) * tone(PROBE_TONES[0][1], n) * fade
    s = amp(PROBE_TONES[1][2]) * tone(PROBE_TONES[1][1], n) * s_env * fade
    out, info = frame(lr(m, s))
    b = info["body"][0]
    info.update(kind="tones", tones=[list(t) for t in PROBE_TONES],
                steps=[list(st) for st in steps], segments=[[b, n, "rates"]])
    return out, info, None


AR_STEPS = ((1.0, -54.0, "full"), (1.5, -30.0, "fall"), (5.0, -54.0, "rise"),
            (1.0, -30.0, "bypass"), (3.5, -54.0, "fadein"))
AR_OFF_S = 0.2              # the effect off this long before the bypass


def v_ar():
    """the limit's attack and release from the audio: the S quiet, loud,
    quiet for long, loud with the effect off, and quiet after it is on again"""
    # The bypass shows the S path without the effect's copy, the point where
    # the gain is zero, so the analysis reads the gain from the S out alone:
    # (S out - bypass) / (S out at full gain - bypass). The last step shows
    # the fade-in after the reset that switching the effect on makes.
    n = sum(frames(t) for t, _s, _k in AR_STEPS)
    s_env = np.zeros(n)
    at = 0
    parts = {}
    for t, sdb, key in AR_STEPS:
        k = frames(t)
        s_env[at:at + k] = amp(sdb - PROBE_TONES[1][2])
        parts[key] = [at, k]
        at += k
    r = frames(0.005)
    s_env = np.convolve(s_env, np.ones(r) / r, mode="same")
    fade = np.ones(n)
    f = frames(0.05)
    fade[:f], fade[-f:] = np.linspace(0, 1, f), np.linspace(1, 0, f)
    m = amp(PROBE_TONES[0][2]) * tone(PROBE_TONES[0][1], n) * fade
    s = amp(PROBE_TONES[1][2]) * tone(PROBE_TONES[1][1], n) * s_env * fade
    out, info = frame(lr(m, s))
    b = info["body"][0]
    for key in parts:
        parts[key][0] += b
    sched = [(parts["bypass"][0] - frames(AR_OFF_S),
              "ctl MIXER:3D Control - Switch=0"),
             (parts["fadein"][0], "ctl MIXER:3D Control - Switch=1")]
    info.update(kind="tones", tones=[list(t) for t in PROBE_TONES],
                steps=[list(st) for st in AR_STEPS], parts=parts,
                segments=[[b, n, "ar"]])
    return out, info, sched


# the noise's RMS, dBFS: its peaks stay clear of the S path's clipping at
# 52h = 3Fh
NOISE_DB = -26.0
BURST_S, BURST_GAP_S, BURST_N = 0.1, 1.9, 10
CLICK_GAP_S, CLICK_N, CLICK_AMP = 1.0, 10, 0.5
WN_S, WN_GAP_S = 20.0, 1.0
# where each burst, click or stretch of noise goes: (L, R) per sample
ROUTES = (("S", (1.0, -1.0)), ("M", (1.0, 1.0)), ("L", (1.0, 0.0)),
          ("R", (0.0, 1.0)))


def noise(n, seed):
    """white noise of RMS 1, from 40 Hz to 16 kHz"""
    x = np.random.RandomState(seed).standard_normal(n)
    spec = np.fft.rfft(x)
    f = np.fft.rfftfreq(n, 1.0 / RATE)
    spec[(f < 40.0) | (f > 16000.0)] = 0
    x = np.fft.irfft(spec, n)
    return x / np.sqrt(np.mean(x ** 2))


def v_bt():
    """bursts and clicks with long silences after them: a delay network's
    echoes or a reverb's tail, which a burst's decay shows"""
    # Each route gets the same burst BURST_N times, so that the tails can be
    # averaged both ways: coherently, for what repeats, and by energy, for
    # echoes that a randomized clock would scatter differently each time.
    burst = noise(int(BURST_S * RATE), 11) * amp(NOISE_DB)
    f = int(0.005 * RATE)
    burst[:f] *= np.linspace(0, 1, f)
    burst[-f:] *= np.linspace(1, 0, f)
    gap = int(BURST_GAP_S * RATE)
    l, r, parts = [], [], {}
    at = 0
    for name, (gl, gr) in ROUTES:
        starts = []
        for _i in range(BURST_N):
            starts.append(at)
            l.append(gl * burst)
            r.append(gr * burst)
            l.append(np.zeros(gap))
            r.append(np.zeros(gap))
            at += len(burst) + gap
        parts["burst_" + name] = starts
    click_gap = int(CLICK_GAP_S * RATE)
    for name, (gl, gr) in (ROUTES[0], ROUTES[2]):
        starts = []
        for _i in range(CLICK_N):
            c = np.zeros(click_gap)
            c[0] = CLICK_AMP
            starts.append(at)
            l.append(gl * c)
            r.append(gr * c)
            at += click_gap
        parts["click_" + name] = starts
    body = np.column_stack([np.concatenate(l), np.concatenate(r)])
    out, info = frame(body)
    b = info["body"][0]
    for k in parts:
        parts[k] = [s + b for s in parts[k]]
    info.update(kind="bursts", parts=parts, burst_frames=len(burst),
                burst_gap=gap, click_gap=click_gap, noise_dbfs=NOISE_DB,
                click_amp=CLICK_AMP, segments=[[b, len(body), "bt"]])
    return out, info, None


def v_wn():
    """steady noise on S, M, L alone and R alone, for transfer functions,
    their coherence and the output that no linear filter explains"""
    n, gap = int(WN_S * RATE), int(WN_GAP_S * RATE)
    l, r, parts = [], [], {}
    at = 0
    for i, (name, (gl, gr)) in enumerate(ROUTES):
        x = noise(n, 21 + i) * amp(NOISE_DB)
        parts[name] = [at, n]
        l += [gl * x, np.zeros(gap)]
        r += [gr * x, np.zeros(gap)]
        at += n + gap
    body = np.column_stack([np.concatenate(l), np.concatenate(r)])
    out, info = frame(body)
    b = info["body"][0]
    for k in parts:
        parts[k][0] += b
    info.update(kind="noise", parts=parts, noise_dbfs=NOISE_DB,
                segments=[[b, len(body), "wn"]])
    return out, info, None


HS_SEG_S = 2.5              # a register program, then its noise
HS_SKIP_S = 0.4             # the fade-in after a program, left out
HS_N = 120
HS_STD = ((0x54, 0x8F), (0x56, 0x95), (0x58, 0x94), (0x5A, 0x80),
          (0x52, 0x3F), (0x50, 0x0C))


def hs_programs(seed=1869):
    """the register programs of v_hs, each a family and its writes, which
    end at the standard settings (HS_STD) without a reset; every fifth is
    the standard writes alone, the baseline"""
    rng = random.Random(seed)
    std = list(HS_STD)
    others = [("single", [(r, v)]) for r in range(0x50, 0x5C, 2)
              for v in (0x00, 0xFF, 0x55, 0xAA)]
    others += [("reset", [(0x50, 0x08)])] * 6
    for _i in range(6):
        order = std[:]
        rng.shuffle(order)
        others.append(("order", order))
    while len(others) < HS_N - HS_N // 5:
        others.append(("rand", [(rng.randrange(0x50, 0x5C),
                                 rng.randrange(256))
                                for _j in range(rng.randint(1, 8))]))
    rng.shuffle(others)
    progs = []
    for i in range(HS_N):
        if i % 5 == 0:
            progs.append(("base", std))
        else:
            fam, w = others.pop()
            progs.append((fam, w if fam == "order" else w + std))
    return progs


def v_hs():
    """independent noise on L and R through register programs that all end
    at the same settings: whether the chip keeps a state of its own that
    the transfer function shows and the registers don't"""
    seg = frames(HS_SEG_S)
    n = seg * HS_N
    body = np.column_stack([noise(n, 31), noise(n, 32)]) * amp(NOISE_DB)
    out, info = frame(body)
    b = info["body"][0]
    sched, segs = [], []
    for i, (fam, writes) in enumerate(hs_programs()):
        at = b + i * seg
        sched.append((at, "mark seg %d %s" % (i, fam)))
        for r, v in writes:
            sched.append((at, "reg %02X=%02X" % (r, v)))
        segs.append([at, seg, fam, " ".join("%02X=%02X" % w for w in writes)])
    info.update(kind="programs", noise_dbfs=NOISE_DB, skip_s=HS_SKIP_S,
                segments=segs)
    return out, info, sched


MS_SEG_S = 12.0
MS_SKIP_S = 0.5
# 52h and 50h for each condition: off, on, and the mono mode (50h bit 1)
MS_CONDITIONS = (("off", 0x3F, 0x04), ("on", 0x3F, 0x0C), ("mono", 0x3F, 0x0E),
                 ("on20", 0x20, 0x0C), ("mono20", 0x20, 0x0E),
                 ("mono00", 0x00, 0x0E), ("on00", 0x00, 0x0C),
                 ("off2", 0x3F, 0x04))


def v_ms():
    """independent noise on L and R through the effect off, on and in its
    mono mode (50h bit 1) at three levels: the mono path from M into S
    against the effect's own path from S, for an all-pass of its own"""
    seg = frames(MS_SEG_S)
    n = seg * len(MS_CONDITIONS)
    body = np.column_stack([noise(n, 41), noise(n, 42)]) * amp(NOISE_DB)
    out, info = frame(body)
    b = info["body"][0]
    sched, segs = [], []
    for i, (name, r52, r50) in enumerate(MS_CONDITIONS):
        at = b + i * seg
        sched.append((at, "mark seg %d %s" % (i, name)))
        for r, v in HS_STD[:4] + ((0x52, r52), (0x50, r50)):
            sched.append((at, "reg %02X=%02X" % (r, v)))
        segs.append([at, seg, name, "52=%02X 50=%02X" % (r52, r50)])
    info.update(kind="conditions", noise_dbfs=NOISE_DB, skip_s=MS_SKIP_S,
                segments=segs)
    return out, info, sched


GL_QUIET_DB = -50.0         # S noise under 5Ah's fixed level, rising
GL_LOUD_DB = -15.0          # and over both levels, falling
# off, the fade-in after the reset (at the fall rate), loud to 0, release
GL_PARTS = (("off", 4.0, GL_QUIET_DB), ("fade", 4.0, GL_QUIET_DB),
            ("loud", 5.0, GL_LOUD_DB), ("rise", 55.0, GL_QUIET_DB))
GL_REGS = ((0x54, 0x00), (0x56, 0x00), (0x58, 0xFF), (0x5A, 0xFF),
           (0x52, 0x3F))


def v_gl():
    """noise on S alone while the limit's slowest release, after a fall
    to 0, carries the gain counter through every value up to FCh, about
    186 ms each, for the attenuator's gain at each value (the 5Eh watch
    says which holds)"""
    lens = [frames(p[1]) for p in GL_PARTS]
    n = sum(lens)
    lvl = np.concatenate([np.full(k, amp(p[2])) for k, p in
                          zip(lens, GL_PARTS)])
    f = frames(0.01)
    for at in np.cumsum(lens)[:-1]:
        lvl[at - f:at + f] = np.linspace(lvl[at - f], lvl[at + f], 2 * f)
    body = lr(np.zeros(n), noise(n, 51) * lvl)
    out, info = frame(body)
    b = info["body"][0]
    starts = b + np.concatenate([[0], np.cumsum(lens)[:-1]])
    sched = [(b, "mark off")] + [(b, "reg %02X=%02X" % w) for w in GL_REGS]
    sched += [(b, "reg 50=04"), (int(starts[1]), "mark on"),
              (int(starts[1]), "reg 50=09"), (int(starts[1]), "reg 50=0D")]
    info.update(kind="glide", quiet_dbfs=GL_QUIET_DB, loud_dbfs=GL_LOUD_DB,
                parts={p[0]: [int(a), k] for p, a, k in
                       zip(GL_PARTS, starts, lens)},
                segments=[[b, n, "gl"]])
    return out, info, sched


MC_SEG_S = 6.0
# 5Ch's modes with the effect on at 3Fh, each between normal stretches:
# (name, its writes)
MC_SEGMENTS = (
    ("base", ((0x5C, 0x00), (0x50, 0x0C))),
    ("m01", ((0x5C, 0x20),)),
    ("base", ((0x5C, 0x00),)),
    ("m11", ((0x5C, 0x20), (0x5C, 0x60))),
    ("base", ((0x5C, 0x00),)),
    ("m10", ((0x5C, 0x40),)),
    ("base", ((0x5C, 0x00),)),
    ("m01lim", ((0x50, 0x0D), (0x5C, 0x20))),
    ("base", ((0x5C, 0x00), (0x50, 0x0C))),
    ("m01off", ((0x50, 0x04), (0x5C, 0x20))),
    ("off", ((0x5C, 0x00), (0x50, 0x04))),
    ("m01", ((0x50, 0x0C), (0x5C, 0x20))),
    ("base", ((0x5C, 0x00),)))


def v_mc():
    """independent noise on L and R through 5Ch's modes (bits 6:5), with
    the effect on, the limit on and the effect off: whether the audio's
    gain follows what 5Eh shows in each mode"""
    seg = frames(MC_SEG_S)
    n = seg * len(MC_SEGMENTS)
    body = np.column_stack([noise(n, 61), noise(n, 62)]) * amp(NOISE_DB)
    out, info = frame(body)
    b = info["body"][0]
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD[:5]]
    segs = []
    for i, (name, writes) in enumerate(MC_SEGMENTS):
        at = b + i * seg
        sched.append((at, "mark seg %d %s" % (i, name)))
        sched += [(at, "reg %02X=%02X" % w) for w in writes]
        segs.append([at, seg, name, " ".join("%02X=%02X" % w
                                             for w in writes)])
    info.update(kind="modes", noise_dbfs=NOISE_DB, skip_s=0.5,
                segments=segs)
    return out, info, sched


M1_STEP_S = 2.0
# what plays in each step: route, frequency (0 for noise) and level
M1_STEPS = ([("-", 0, None)] +
            [("S", 1000.0, d) for d in (-70, -60, -50, -40, -30, -20)] +
            [("-", 0, None)] +
            [("M", 1000.0, d) for d in (-70, -60, -50, -40, -30, -20)] +
            [("-", 0, None)] +
            [("S", 400.0, d) for d in (-60, -40, -20)] +
            [("M", 400.0, d) for d in (-60, -40, -20)] +
            [("S", 0, d) for d in (-60, -40, -20)] +
            [("-", 0, None)])


def v_m1():
    """tones and noise at known levels on S and on M, twice, the limit off
    then on, for what 5Ch's mode 01 shows in 5Eh (read by s3dprobe's m1
    query while this plays)"""
    n = frames(M1_STEP_S)
    parts, segs = [], []
    t = np.arange(n) / RATE
    ramp = np.minimum(1, np.minimum(t, t[::-1]) / 0.01)
    for route, f, d in M1_STEPS:
        if route == "-":
            x = np.zeros(n)
        elif f:
            x = np.sqrt(2) * amp(d) * np.sin(2 * np.pi * f * t) * ramp
        else:
            x = amp(d) * noise(n, 71) * ramp
        parts.append(lr(x, 0 * x) if route == "M" else lr(0 * x, x))
    one = np.concatenate(parts)
    body = np.concatenate([one, one])
    out, info = frame(body)
    b = info["body"][0]
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD]
    sched += [(b + len(one), "mark limit"), (b + len(one), "reg 50=0D")]
    for k in range(2):
        for i, (route, f, d) in enumerate(M1_STEPS):
            segs.append([b + k * len(one) + i * n, n,
                         "%s %s %s %s" % ("lim" if k else "nolim", route,
                                          f, d)])
    info.update(kind="steps", skip_s=0.3, segments=segs)
    return out, info, sched


def v_gl2():
    """gl with its noise confined to 250 to 900 Hz, the effect's band, for
    23 dB more of the effect's part against the floor"""
    out, info, sched = v_gl()
    b, n = info["body"][0], info["segments"][0][1]
    x = noise(n, 52)
    spec = np.fft.rfft(x)
    f = np.fft.rfftfreq(n, 1.0 / RATE)
    spec[(f < 250.0) | (f > 900.0)] = 0
    x = np.fft.irfft(spec, n)
    x /= np.sqrt(np.mean(x ** 2))
    s = (out[b:b + n, 0] - out[b:b + n, 1]) / 2
    lvl = np.sqrt(np.convolve(s ** 2, np.ones(480) / 480, "same"))
    out[b:b + n] = lr(np.zeros(n), x * lvl)
    info.update(band_hz=[250.0, 900.0])
    return out, info, sched


GL3_M_DB = -30.0           # M noise that lifts the limit's levels


def v_gl3():
    """gl2's band-limited S over independent M noise: the limit's levels
    follow the M, so the release reaches FCh; twice over"""
    one, info, sched = v_gl2()
    b, n = info["body"][0], info["segments"][0][1]
    m = noise(n, 53) * amp(GL3_M_DB)
    s = (one[b:b + n, 0] - one[b:b + n, 1]) / 2
    body = lr(m, s)
    out, info2 = frame(np.concatenate([body, body]))
    b2 = info2["body"][0]
    regs = ((0x54, 0xFF), (0x56, 0xFF), (0x58, 0xFF), (0x5A, 0xFF),
            (0x52, 0x3F))
    sched = []
    for k in range(2):
        at = b2 + k * n
        starts = {p: a - b + at for p, (a, _l) in info["parts"].items()}
        sched += [(at, "mark pass %d" % k)]
        sched += [(at, "reg %02X=%02X" % w) for w in regs]
        sched += [(at, "reg 50=04"), (starts["fade"], "reg 50=09"),
                  (starts["fade"], "reg 50=0D")]
    parts = {"%s%d" % (p, k): [a - b + b2 + k * n, ln]
             for k in range(2) for p, (a, ln) in info["parts"].items()}
    info2.update(kind="glide", parts=parts, m_dbfs=GL3_M_DB,
                 segments=[[b2, 2 * n, "gl3"]])
    return out, info2, sched


LV_LEVELS = list(range(-40, -3, 2))
LV_STEP_S = 1.0


def v_lv():
    """a 450 Hz tone on S, stepped up 2 dB at a time from -40 dBFS, at
    3Fh and at 20h, then on M: where the S path clips, and whether its
    clipping moves with 52h"""
    n = frames(LV_STEP_S)
    t = np.arange(n) / RATE
    ramp = np.minimum(1, np.minimum(t, t[::-1]) / 0.01)
    tone = np.sqrt(2) * np.sin(2 * np.pi * 450.0 * t) * ramp
    parts, segs, sched = [], [], []
    at = 0
    for route, r52 in (("S", 0x3F), ("S", 0x20), ("M", 0x3F)):
        sched.append((at, "reg 52=%02X" % r52))
        for d in LV_LEVELS:
            x = amp(d) * tone
            parts.append(lr(x, 0 * x) if route == "M" else lr(0 * x, x))
            segs.append([at, n, "%s %02X %d" % (route, r52, d)])
            at += n
    out, info = frame(np.concatenate(parts))
    b = info["body"][0]
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD] + \
        [(a + b, w) for a, w in sched]
    sched.sort(key=lambda e: e[0])
    for sg in segs:
        sg[0] += b
    info.update(kind="levels", skip_s=0.2, segments=segs, tone_hz=450.0)
    return out, info, sched


MT_STEP_S = 6.0
MT_STEPS = (("-", 0, None), ("S", 1000.0, -20), ("S", 1000.0, -30),
            ("M", 1000.0, -20), ("S", 400.0, -20), ("S", 0, -20),
            ("-", 0, None))


def v_mt():
    """long steady tones and noise on S and on M, for s3doracle.py's msync
    query, which reads 5Ch and 5Eh in turn in mode 01: each reading with
    the clock's state, to tell the converter's inputs apart"""
    n = frames(MT_STEP_S)
    t = np.arange(n) / RATE
    ramp = np.minimum(1, np.minimum(t, t[::-1]) / 0.01)
    parts, segs = [], []
    for i, (route, f, d) in enumerate(MT_STEPS):
        if route == "-":
            x = np.zeros(n)
        elif f:
            x = np.sqrt(2) * amp(d) * np.sin(2 * np.pi * f * t) * ramp
        else:
            x = amp(d) * noise(n, 81) * ramp
        parts.append(lr(x, 0 * x) if route == "M" else lr(0 * x, x))
        segs.append([i * n, n, "%s %s %s" % (route, f, d)])
    out, info = frame(np.concatenate(parts))
    b = info["body"][0]
    for sg in segs:
        sg[0] += b
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD]
    info.update(kind="steps", skip_s=0.3, segments=segs)
    return out, info, sched


LT_STEPS = (("-", 0.0, 6.0), ("L", 1000.0, 6.0), ("R", 1000.0, 6.0),
            ("L", 100.0, 6.0), ("-", 0.0, 2.0))


def v_lt():
    """a 1 kHz tone on L alone, then on R alone, then 100 Hz on L, at -20
    dBFS, after 6 s of silence: which of 5Eh's two words in mode 01 is
    which channel, and at what rate the words take new samples"""
    parts, segs, at = [], [], 0
    for ch, f, sec in LT_STEPS:
        n = frames(sec)
        t = np.arange(n) / RATE
        ramp = np.minimum(1, np.minimum(t, t[::-1]) / 0.01)
        x = (np.sqrt(2) * amp(-20) * np.sin(2 * np.pi * f * t) * ramp
             if f else np.zeros(n))
        parts.append(np.column_stack([x if ch == "L" else 0 * x,
                                      x if ch == "R" else 0 * x]))
        segs.append([at, n, "%s %s" % (ch, f)])
        at += n
    out, info = frame(np.concatenate(parts))
    b = info["body"][0]
    for sg in segs:
        sg[0] += b
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD]
    info.update(kind="steps", skip_s=0.3, segments=segs)
    return out, info, sched


CS_STEP_S = 25.0
CS_STEPS = (("L", 1000.0, -20), ("R", 1000.0, -20), ("S", 400.0, -26),
            ("M", 400.0, -20))


def v_cs():
    """long steady tones, on L, on R, as S and as M, while s3doracle.py's
    cmd query steps 5Ch through every value and reads 5Eh's stream: what
    each value of 5Ch puts on the stream (the command set)"""
    n = frames(CS_STEP_S)
    t = np.arange(n) / RATE
    ramp = np.minimum(1, np.minimum(t, t[::-1]) / 0.01)
    parts, segs = [], []
    for i, (route, f, d) in enumerate(CS_STEPS):
        x = np.sqrt(2) * amp(d) * np.sin(2 * np.pi * f * t) * ramp
        if route == "L":
            parts.append(np.column_stack([x, 0 * x]))
        elif route == "R":
            parts.append(np.column_stack([0 * x, x]))
        elif route == "S":
            parts.append(lr(0 * x, x))
        else:
            parts.append(lr(x, 0 * x))
        segs.append([i * n, n, "%s %s %s" % (route, f, d)])
    out, info = frame(np.concatenate(parts))
    b = info["body"][0]
    for sg in segs:
        sg[0] += b
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD]
    info.update(kind="steps", skip_s=0.3, segments=segs)
    return out, info, sched


def v_ht():
    """a steady 1 kHz tone on L for 12 s, for s3doracle.py's hold query"""
    n = frames(12.0)
    t = np.arange(n) / RATE
    ramp = np.minimum(1, np.minimum(t, t[::-1]) / 0.01)
    x = np.sqrt(2) * amp(-20) * np.sin(2 * np.pi * 1000.0 * t) * ramp
    out, info = frame(np.column_stack([x, 0 * x]))
    b = info["body"][0]
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD]
    info.update(kind="tone", skip_s=0.3, segments=[[b, n, "L 1000.0"]])
    return out, info, sched


LH_SEG_S = 4.0
LH_N = 8


def v_lh():
    """S bursts, loud and quiet a second each, with the limit on, while the
    schedule sets 5Ch to 00h and 40h by turns every 4 s: whether bit 6's
    hold also freezes what the limit follows"""
    seg = frames(LH_SEG_S)
    n = seg * LH_N
    t = np.arange(n) / RATE
    lvl = np.where((t.astype(int) % 2) == 0, amp(-20), amp(-50))
    r = frames(0.005)
    lvl = np.convolve(lvl, np.ones(r) / r, mode="same")
    x = np.sqrt(2) * np.sin(2 * np.pi * 1000.0 * t) * lvl
    out, info = frame(lr(0 * x, x))
    b = info["body"][0]
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD[:5]]
    sched += [(b, "reg 50=09"), (b, "reg 50=0D")]
    segs = []
    for i in range(LH_N):
        v = 0x40 if i % 2 else 0x00
        sched.append((b + i * seg, "reg 5C=%02X" % v))
        segs.append([b + i * seg, seg, "hold" if v else "live"])
    sched.append((b + n, "reg 5C=00"))
    info.update(kind="bursts", skip_s=0.3, segments=segs)
    return out, info, sched


LB_VALUES = (0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F, 0x00)


def v_lb():
    """independent noise on L and R through segments of 5Ch's low bits
    (bits 4:0, mode 00), the effect on: whether they touch the audio"""
    seg = frames(6.0)
    n = seg * len(LB_VALUES)
    body = np.column_stack([noise(n, 91), noise(n, 92)]) * amp(NOISE_DB)
    out, info = frame(body)
    b = info["body"][0]
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD]
    segs = []
    for i, v in enumerate(LB_VALUES):
        sched.append((b + i * seg, "reg 5C=%02X" % v))
        segs.append([b + i * seg, seg, "low%02X" % v, "5C=%02X" % v])
    info.update(kind="modes", noise_dbfs=NOISE_DB, skip_s=0.5,
                segments=segs)
    return out, info, sched


CL_LEVELS = (-26, -24, -22, -20, -19, -18, -17, -16, -15, -14, -13, -12)
CL_STEP_S = 4.0


def v_cl():
    """a 450 Hz tone on S stepped through the S path's clip, 4 s a level,
    the effect on at 3Fh, for s3doracle.py's clipport query: the clip's
    curve from the processor's own output"""
    n = frames(CL_STEP_S)
    t = np.arange(n) / RATE
    ramp = np.minimum(1, np.minimum(t, t[::-1]) / 0.01)
    tone = np.sqrt(2) * np.sin(2 * np.pi * 450.0 * t) * ramp
    parts, segs = [], []
    for i, d in enumerate(CL_LEVELS):
        x = amp(d) * tone
        parts.append(lr(0 * x, x))
        segs.append([i * n, n, "S %d" % d])
    out, info = frame(np.concatenate(parts))
    b = info["body"][0]
    for sg in segs:
        sg[0] += b
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD]
    info.update(kind="levels", skip_s=0.3, segments=segs, tone_hz=450.0)
    return out, info, sched


LS_STEP_S = 1.0


def v_ls():
    """independent noise on L and R while 52h steps from 3Fh down to 00h,
    a second a step, the limit off: in the normal mode, then in the mono
    mode, with the effect off between: the effect's response at every
    level the counter settles on (4 x 52h)"""
    seg = frames(LS_STEP_S)
    levels = list(range(0x3F, -1, -1))
    plan = [("off", 0x3F, 0x04)] + [("n%02X" % v, v, 0x0C) for v in levels]
    plan += [("off2", 0x3F, 0x04)] + [("m%02X" % v, v, 0x0E) for v in levels]
    plan += [("off3", 0x3F, 0x04)]
    n = seg * len(plan)
    body = np.column_stack([noise(n, 101), noise(n, 102)]) * amp(NOISE_DB)
    out, info = frame(body)
    b = info["body"][0]
    sched = [(b, "reg %02X=%02X" % w) for w in HS_STD[:4]]
    segs = []
    for i, (name, r52, r50) in enumerate(plan):
        at = b + i * seg
        sched += [(at, "reg 52=%02X" % r52), (at, "reg 50=%02X" % r50)]
        segs.append([at, seg, name, "52=%02X 50=%02X" % (r52, r50)])
    info.update(kind="conditions", noise_dbfs=NOISE_DB, skip_s=0.3,
                segments=segs)
    return out, info, sched


VECTORS = {"cal": v_cal, "ladder": v_ladder, "r1": v_r1, "mono": v_mono,
           "tf": v_tf, "tfm": v_tfm, "probe": v_probe, "band": v_band,
           "lvl": v_lvl, "rates": v_rates, "ar": v_ar, "bt": v_bt, "wn": v_wn,
           "hs": v_hs, "ms": v_ms, "gl": v_gl,
           "mc": v_mc, "m1": v_m1, "gl2": v_gl2,
           "gl3": v_gl3, "lv": v_lv, "mt": v_mt,
           "lt": v_lt, "cs": v_cs, "ht": v_ht, "lh": v_lh, "lb": v_lb,
           "cl": v_cl, "ls": v_ls}


def write(outdir, name):
    out, info, sched = VECTORS[name]()
    peak = float(np.max(np.abs(out)))
    if peak >= 1.0:
        raise SystemExit("%s: peak %.3f clips" % (name, peak))
    data = ts.quantize(out, np.random.RandomState(ts.seed_of(name)))
    path = os.path.join(outdir, name + ".wav")
    with open(path, "wb") as f:
        f.write(ts.wav_bytes(data, RATE))
    info.update(name=name, frames=len(out),
                peak_dbfs=round(20 * math.log10(peak), 2))
    with open(os.path.join(outdir, name + ".json"), "w") as f:
        json.dump(info, f, indent=1)
    if sched:
        with open(os.path.join(outdir, name + ".sched"), "w") as f:
            for at, a in sched:
                f.write("%d %s\n" % (at, a))
    print("%-8s %6.2f s  peak %6.2f dBFS%s" % (
        name, len(out) / RATE, 20 * math.log10(peak),
        "  %d actions" % len(sched) if sched else ""))


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("outdir", nargs="?")
    ap.add_argument("--only", nargs="+", metavar="NAME", default=[])
    ap.add_argument("--list", action="store_true")
    a = ap.parse_args()
    if a.list:
        for k, f in VECTORS.items():
            print("%-8s %s" % (k, f.__doc__.split("\n")[0]))
        return
    if not a.outdir:
        ap.error("give OUTDIR")
    os.makedirs(a.outdir, exist_ok=True)
    for name in a.only or VECTORS:
        if name not in VECTORS:
            ap.error("no vector %s" % name)
        write(a.outdir, name)


if __name__ == "__main__":
    main()
