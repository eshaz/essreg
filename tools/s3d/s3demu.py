#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
s3demu: the ES1869's 3-D effect as measured, run on a test vector with its
register writes, for the comparison with the card's recording (xeig.py).
A port of the tree's src/s3dsim.c, with the Armada's corners and the gain
counter as the card steps it.

Usage (as a module):
  emu = Emu(PARAMS)
  y = emu.run(x, events)              # x: frames x 2, at 48 kHz
  y = emu.run(x, events, counter)     # the counter replayed: (frame, 5Eh)

Notes:

events are (frame, register, value) in the order the card took them. The
path, per sample: M = (L + R')/2 and S = (L - R')/2, with R' the right
channel at its level; the boost B = g(c) * LP(HP(S)), or of M in the mono
mode (50h bit 1), with its lag; S out = S + B, or S/32 + B in the mono
mode; L out = GAIN (M + S out) and R out = GAIN (M - S out) with the right
channel's skew. g(c) = PEAK * 10^(-0.1875 (252 - c) / 20) for the counter
c, which steps once a tick, 16 periods of the 22049.4 Hz clock: toward 4 *
52h with the limit off, and with the limit on down every n + 1 ticks while
the S out's envelope is over both levels, up every (n + 1)(h + 1) while it
is under 54h's, at the fall rate after a reset.
"""
import numpy as np
from scipy import signal

RATE = 48000
CLOCK = 22049.4
TICK = 16 * RATE / CLOCK            # samples per tick, 34.83

# The clocks, each against CLOCK_MONOTONIC on 2026-12-14's boot: the
# ES1869's DAC (the vector's frames) from s3drun's playback stamps over 47
# takes, its 3-D block from the counter's ticks (lat traces), and the VX's
# ADC from the capture stamps. They come from different dividers and
# crystals, so the tick is 16 * F_DAC / F_3D frames of the vector, and the
# recording's frames run F_VX / F_DAC as fast as the vector's.
F_DAC = 48011.10
F_3D = 22049.50
F_VX = 47999.37

PARAMS = {
    "gain": 0.5,          # the path's gain, both channels
    "right": 1.0257,      # the right channel's level against the left
    "hp": 368.0,          # the boost's high-pass, Hz
    "lp": 551.0,          # and low-pass, both first order
    "peak": 11.79,        # the boost at the full counter, 3Fh
    "lag": 4.2e-6,        # the boost's lag, seconds
    "skew": 1.7e-6,       # the right channel's lag, seconds
    "model": 0.70710678,  # the mono mode's boost against the S's
    "keep": 1.0 / 32,     # the S the mono mode keeps
    # the limit, fitted by limfit.py to 12 attack and release takes (s5,
    # orc4; 2026-12-14): the counter within 0.90 steps rms
    "detect": 402.28,     # the limit's high-pass on the S out
    "detect_1k": 1.0844,  # its gain at 1 kHz brought to 0 dB
    "detect_m": 495.55,   # its high-pass on the M, 0 dB at 400 Hz
    "k_step": 0.010697,   # a level's part of the M, a step of 54h or 56h
    "d_step": 1.0427e-4,  # a step of 5Ah
    "rise": 1.0599,       # 54h's level for the rise, 0.5 dB higher
    "env": 0.0018222,     # each stage of the envelopes, seconds
}


def first(hz, high):
    """a first-order section by the bilinear transform: b, a"""
    k = np.tan(np.pi * hz / RATE)
    if high:
        b = np.array([1, -1]) / (1 + k)
    else:
        b = np.array([k, k]) / (1 + k)
    return b, np.array([1, (k - 1) / (k + 1)])


def allpass(t):
    """a first-order all-pass that delays by t seconds at low frequencies"""
    a = (1 - t * RATE) / (1 + t * RATE)
    return np.array([a, 1.0]), np.array([1.0, a])


def to_vx(y, lag, rho=None, n=None):
    """the emulation's output (the vector's frames) on the VX's frames:
    recording frame k is vector frame (k - lag) / rho, rho = F_VX / F_DAC
    unless given (a take's own, from its markers or stamps)"""
    import sys as _sys
    import os as _os
    tools = _os.environ.get(
        "S3D_TOOLS",
        _os.path.join(_os.path.dirname(_os.path.abspath(__file__)), ".."))
    if tools not in _sys.path:
        _sys.path.insert(0, tools)
    import sigan
    rho = F_VX / F_DAC if rho is None else rho
    n = int(len(y) * rho + lag) if n is None else n
    return sigan.warp(y, -lag / rho, 1.0 / rho, n)


# 5Eh's port (5Ch bit 5): the processor's output as its converter sees
# it, from the tap of round 13 (tap.py): inverted, 24 us after the DAC's
# frame, the R word 14 us after the L word, 0.63 of full scale for a
# full-scale input, 16-bit offset binary
PORT_SCALE = -0.63 * 32768
PORT_DELAY = 24e-6
PORT_SKEW = 14e-6


def port(y):
    """the port's L and R words for an emulated output y (vector frames),
    before the offsets of PORT_DC"""
    out = np.empty_like(y)
    for ch, extra in ((0, 0.0), (1, PORT_SKEW)):
        d = (PORT_DELAY + extra) * RATE
        f = np.arange(len(y)) - d
        out[:, ch] = np.interp(f, np.arange(len(y)), y[:, ch])
    return out * PORT_SCALE


class Filt:
    """an IIR section that keeps its state from block to block"""

    def __init__(self, ba):
        self.b, self.a = ba
        self.z = np.zeros(max(len(self.a), len(self.b)) - 1)

    def __call__(self, x):
        y, self.z = signal.lfilter(self.b, self.a, x, zi=self.z)
        return y


class Emu:
    def __init__(self, params=None):
        self.p = dict(PARAMS)
        if params:
            self.p.update(params)

    def boost(self, c):
        return self.p["peak"] * 10 ** (-0.1875 * (252 - c) / 20)

    def run(self, x, events, counter=None, regs=None, c0=0):
        """c0: the counter at the start, for an effect already running"""
        p = self.p
        reg = {0x50: 0x04, 0x52: 0x3F, 0x54: 0x8F, 0x56: 0x95, 0x58: 0x94,
               0x5A: 0x80}
        if regs:
            reg.update(regs)
        n = len(x)
        left = x[:, 0]
        r = x[:, 1] * p["right"]
        m = (left + r) / 2
        s = (left - r) / 2
        hp, lp = Filt(first(p["hp"], True)), Filt(first(p["lp"], False))
        hp_m, lp_m = Filt(first(p["hp"], True)), Filt(first(p["lp"], False))
        lag = Filt(allpass(p["lag"]))
        det_s, det_m = Filt(first(p["detect"], True)), \
            Filt(first(p["detect_m"], True))
        # the boost of S and of M for the whole vector: linear, so filtered
        # once; the counter only scales it
        bs = lp(hp(s))
        bm = lp_m(hp_m(m)) * p["model"]
        # the detectors' high-passes on M (linear) once; on S out per block
        hm = det_m(m)
        zi = np.exp(-2j * np.pi * 400 / RATE)
        m400 = 1 / abs(np.polyval(det_m.b[::-1], zi) /
                       np.polyval(det_m.a[::-1], zi))
        k_env = 1 - np.exp(-1.0 / (p["env"] * RATE))
        env_m = env_s = 0.0
        e_m1 = e_s1 = 0.0
        ev = sorted(events, key=lambda e: e[0])
        ei = 0
        cn = list(counter) if counter is not None else None
        ci = 0
        c, ticks, fading = c0, 0, c0 == 0
        # the tick in the vector's frames, from the card's two clocks
        tick = 16 * p.get("f_dac", F_DAC) / p.get("f_3d", F_3D)
        gain_c = np.zeros(n)
        mono = np.zeros(n, bool)
        on = np.zeros(n, bool)
        out_s = np.zeros(n)
        start = 0
        while start < n:
            # one tick's block of samples
            ticks += 1
            end = min(n, int(round(ticks * tick)))
            while ei < len(ev) and ev[ei][0] < end:
                _f, rr, vv = ev[ei]
                rr &= ~1
                old = reg.get(0x50, 0)
                reg[rr] = vv
                if rr == 0x50 and (vv & 0x0C) != 0x0C:
                    c, fading = 0, True
                elif rr == 0x50 and (old & 0x0C) != 0x0C:
                    fading = True
                ei += 1
            run = (reg[0x50] & 0x0C) == 0x0C
            md = bool(reg[0x50] & 2)
            if cn is not None:
                while ci + 1 < len(cn) and cn[ci + 1][0] <= start:
                    ci += 1
                c = cn[ci][1] if cn and cn[ci][0] <= start else 0
            sl = slice(start, end)
            on[sl], mono[sl], gain_c[sl] = run, md, c
            if run:
                b = (bm[sl] if md else bs[sl]) * self.boost(c)
                sk = s[sl] * (p["keep"] if md else 1)
                so = sk + b
            else:
                so = s[sl]
            out_s[sl] = so
            if cn is None and run:
                target = 4 * (reg[0x52] & 0x3F)
                n4, h4 = reg[0x58] & 15, reg[0x58] >> 4
                if not reg[0x50] & 1:
                    if c != target:
                        c += 1 if c < target else -1
                else:
                    # the envelopes over the block, then the decision
                    ds = np.abs(det_s(so) * p["detect_1k"])
                    dm = np.abs(hm[sl]) * m400
                    for v_s, v_m in ((ds.mean(), dm.mean()),):
                        kk = 1 - (1 - k_env) ** len(ds)
                        env_m += (v_m - env_m) * kk
                        e_m1 += (env_m - e_m1) * kk
                        env_s += (v_s - env_s) * kk
                        e_s1 += (env_s - e_s1) * kk
                    lo = p["k_step"] * reg[0x54] * e_m1 + \
                        2 / np.pi * p["d_step"] * reg[0x5A]
                    hi = max(lo, p["k_step"] * reg[0x56] * e_m1 +
                             2 / np.pi * p["d_step"] * reg[0x5A])
                    if c > target:
                        c -= 1
                    elif e_s1 > hi + 1e-4:
                        if ticks % (n4 + 1) == 0 and c > 0:
                            c -= 1
                            fading = False
                    elif e_s1 < lo * p["rise"] + 1e-4 and c < target:
                        div = (n4 + 1) if fading else (n4 + 1) * (h4 + 1)
                        if ticks % div == 0:
                            c += 1
                    if c >= target:
                        fading = False
            elif not run:
                c = 0
            start = end
        # the lag of the boost, applied to S out's boost part: S out's
        # departure from the S it kept, filtered once
        kept = np.where(mono & on, s * p["keep"], s)
        boost = lag(out_s - kept)
        so = kept + boost
        yl = p["gain"] * (m + so)
        yr = p["gain"] * (m - so)
        yr = signal.lfilter(*allpass(p["skew"]), yr)
        self.counter = gain_c
        return np.column_stack([yl, yr])


# the structure fitted by emufit2.py to the Armada's card (ms take of
# 2026-12-14): the right channel before and after the effect, the boost as
# two poles at 450 Hz with a lag and a zero near 15 kHz, and the mono mode
# as a matrix of the sum and its boost
PARAMS2 = {
    "hp": 450.16, "lp": 449.56, "peak": 13.7292, "lag": 1.37878e-05,
    "fz": 624400.0, "fp": 624400.0,       # the zero: now the leak
    "rb": 1.03718, "rb_lag": 2.23e-6, "ra": 0.98140, "ra_lag": 1.40e-6,
    "kmm": 0.851627, "kmb": -0.275466, "ksm": 0.138416, "kss": 0.00200249,
    "ksb": -0.735077,
    # a leak into S that the attenuator doesn't scale: -tau dS/dt, a
    # capacitive feedthrough (effect at 20h against 3Fh, and at 00h)
    "leak_tau": 0.94e-6,
    # the S output's soft clip (round 15, clipport.py), in input full
    # scales: out = y / (1 + |y / L|^p)^(1/p), L by the swing's sign
    "clip_neg": 1.56, "clip_pos": 1.65, "clip_p": 4.5,
}

# the processor's DC (round 15, dcport.py, the port's LSBs): M's is fixed;
# S's is flat with bit 7 of the counter set and falls with bits 6:0's
# attenuation below it
DC_M = -202.1
DC_S_TOP, DC_S_FLOOR = 384.5, 147.0


def _dc_table():
    """the measured S DC by counter value, if dc_table.json is there"""
    import json as _json
    import os as _os
    path = _os.path.join(_os.path.dirname(_os.path.abspath(__file__)),
                         "dc_table.json")
    if not _os.path.exists(path):
        return None
    t = _json.load(open(path))["S_M_n_by_counter"]
    cs = np.array(sorted(int(k) for k in t))
    return cs, np.array([t[str(k)][0] for k in cs])


DC_TABLE = _dc_table()


def dc_s(c):
    """S's DC in the port's LSBs at counter values c: the measured table
    (interpolated over values the release skipped), else the formula"""
    if DC_TABLE is not None:
        return np.interp(np.asarray(c, float), *DC_TABLE)
    c = np.asarray(c, float)
    fine = 10 ** (-0.1875 * (127 - np.minimum(c, 127)) / 20)
    return np.where(c >= 128, DC_S_TOP,
                    DC_S_FLOOR + (DC_S_TOP - 21.3 - DC_S_FLOOR) * fine)


def differentiate(x, taps=31):
    """dx/dt per second by a windowed ideal differentiator (linear phase,
    centred, so no delay)"""
    k = np.arange(-(taps // 2), taps // 2 + 1)
    h = np.zeros(taps)
    nz = k != 0
    h[nz] = np.cos(np.pi * k[nz]) / k[nz]
    h *= np.hanning(taps + 2)[1:-1]
    return np.convolve(x, h, mode="same") * RATE


def soft_clip(y, neg, pos, p):
    lim = np.where(y < 0, neg, pos)
    return y / (1 + np.abs(y / lim) ** p) ** (1 / p)


def shelf(fz, fp):
    """(1 + s/wz) / (1 + s/wp) by the bilinear transform"""
    b, a = signal.bilinear([1 / (2 * np.pi * fz), 1],
                           [1 / (2 * np.pi * fp), 1], RATE)
    return b, a


class Emu2(Emu):
    """the fitted structure, with the counter stepped as Emu steps it"""

    def __init__(self, params=None):
        super().__init__()
        self.p2 = dict(PARAMS2)
        if params:
            self.p2.update(params)

    def run(self, x, events, counter=None, regs=None):
        p = self.p2
        # the counter and the effect's state, from Emu's own stepping
        emu1 = Emu({"gain": 1.0, "right": 1.0, "skew": 0.0})
        emu1.run(x, events, counter, regs)
        c = emu1.counter
        on, mono = self.states(x, events, regs)
        g = 10 ** (-0.1875 * (252 - c) / 20) * p["peak"]
        left = x[:, 0]
        right = signal.lfilter(*allpass(p["rb_lag"]), x[:, 1] * p["rb"])
        m, s = (left + right) / 2, (left - right) / 2

        def boost(v):
            v = signal.lfilter(*first(p["hp"], True), v)
            v = signal.lfilter(*first(p["lp"], False), v)
            v = signal.lfilter(*shelf(p["fz"], p["fp"]), v)
            return v * g

        bs, bm = boost(s), boost(m)
        lag = allpass(p["lag"])
        bs, bm = signal.lfilter(*lag, bs), signal.lfilter(*lag, bm)
        mo = np.where(on & mono, p["kmm"] * m + p["kmb"] * bm, m)
        so = np.where(on & mono, p["ksm"] * m + p["kss"] * s + p["ksb"] * bm,
                      np.where(on, s + bs, s))
        # the leak past the attenuator, with the effect on
        so = so - np.where(on, p["leak_tau"] * differentiate(s), 0.0)
        # the DC the processor leaves (port LSBs to full scale, the port
        # being the output inverted at 0.63) and the S output's clip
        unit = -1.0 / (0.63 * 32768)
        so = so + np.where(on, dc_s(c), DC_S_FLOOR) * unit
        mo = mo + DC_M * unit
        so = soft_clip(so, p["clip_neg"], p["clip_pos"], p["clip_p"])
        yl = mo + so
        yr = signal.lfilter(*allpass(p["ra_lag"]), (mo - so) * p["ra"])
        self.counter = c
        return np.column_stack([yl, yr])

    def states(self, x, events, regs):
        """the effect on, and the mono mode, at each sample"""
        n = len(x)
        reg50 = 0x04 if not regs else regs.get(0x50, 0x04)
        on, mono = np.zeros(n, bool), np.zeros(n, bool)
        last = 0
        for f, r, v in sorted(events, key=lambda e: e[0]) + [(n, 0x50,
                                                             None)]:
            f = min(max(int(f), 0), n)
            on[last:f] = (reg50 & 0x0C) == 0x0C
            mono[last:f] = bool(reg50 & 2)
            last = f
            if v is not None and (r & ~1) == 0x50:
                reg50 = v
        return on, mono


# the structure fitted by emufit4.py to round 16's ls take (2026-12-14):
# 64 levels in the normal and the mono mode and the effect off, each
# segment's response with the clocks' wander taken out (drift.py), fitted
# to the noise floor in every band from 100 Hz to 15.5 kHz. The band-pass
# is analog (two real poles, no zero) with a pure lag against the dry
# path; the attenuator is eight sections of fixed gain, flat in frequency;
# the right channel's level differs before the effect and not after; no
# leak (Emu2's leak_tau, its right channel's lags and the zero near 15 kHz
# were the wander and the bilinear low-pass's warping)
PARAMS3 = {
    "hp": 333.313, "lp": 600.361, "peak": 10.6085, "lag": 5.2632e-6,
    "rb": 1.04094, "ra": 0.99232,
    "kmm": 0.85876, "kmb": -0.27217, "ksm": 0.14182, "kss": 0.00009,
    "ksb": -0.73517,
    # dB of each counter bit's section, bits 0-7: 0-1 from the gl3 glide
    # (round 5), 2-7 from the ls take
    "sections": (0.186, 0.386, 0.75554, 1.51751, 3.02898, 6.00405,
                 11.96910, 24.67204),
    "clip_neg": 1.56, "clip_pos": 1.65, "clip_p": 4.5,
}


def section_gain(sections):
    """the attenuator's gain at every counter value, against FCh"""
    a = np.asarray(sections, float)
    bits = (np.arange(256)[:, None] >> np.arange(8)) & 1
    db = -((1 - bits) * a).sum(axis=1)
    return 10 ** ((db - db[0xFC]) / 20)


def analog(x, resp, pad=4800):
    """x filtered by an analog response resp(f) (f in Hz, complex), by
    FFT over the whole signal with pad samples of zeros after it"""
    n = len(x) + pad
    nf = 1 << int(np.ceil(np.log2(n)))
    f = np.fft.rfftfreq(nf, 1.0 / RATE)
    return np.fft.irfft(np.fft.rfft(x, nf) * resp(f), nf)[:len(x)]


class Emu3(Emu2):
    """emufit4's structure, with the counter stepped as Emu steps it"""

    def __init__(self, params=None):
        Emu.__init__(self)
        self.p3 = dict(PARAMS3)
        if params:
            self.p3.update(params)

    def band(self, f):
        p = self.p3
        s = 2j * np.pi * f
        wh, wl = 2 * np.pi * p["hp"], 2 * np.pi * p["lp"]
        return p["peak"] * (s / wh) / (1 + s / wh) / (1 + s / wl) * \
            np.exp(-s * p["lag"])

    def run(self, x, events, counter=None, regs=None):
        p = self.p3
        emu1 = Emu({"gain": 1.0, "right": 1.0, "skew": 0.0})
        emu1.run(x, events, counter, regs)
        c = np.asarray(emu1.counter, int)
        on, mono = self.states(x, events, regs)
        g = section_gain(p["sections"])[np.clip(c, 0, 255)]
        left, right = x[:, 0], x[:, 1] * p["rb"]
        m, s = (left + right) / 2, (left - right) / 2
        bs, bm = analog(s, self.band) * g, analog(m, self.band) * g
        mo = np.where(on & mono, p["kmm"] * m + p["kmb"] * bm, m)
        so = np.where(on & mono, p["ksm"] * m + p["kss"] * s + p["ksb"] * bm,
                      np.where(on, s + bs, s))
        unit = -1.0 / (0.63 * 32768)
        so = so + np.where(on, dc_s(c), DC_S_FLOOR) * unit
        mo = mo + DC_M * unit
        so = soft_clip(so, p["clip_neg"], p["clip_pos"], p["clip_p"])
        self.counter = c
        return np.column_stack([mo + so, (mo - so) * p["ra"]])
