#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
drift: the clock wander inside a take, from its segments' responses. The
take is aligned on its two markers with one clock ratio, but the ES1869's
DAC and the VX wander against each other by tenths of a ppm over minutes,
so a segment in the middle lands microseconds early or late. Each
segment's delay is the phase slope of a path the segment's settings don't
touch, against the same path in the reference segment, over 2-15 kHz.

  segment_delays(f, h, ref, use) -> delays in seconds, one per segment

where use[k] names the path (i, j) that is free of the effect in segment
k, or None, and the delays of the others are interpolated in time.
"""
import numpy as np

BAND = (2000.0, 15000.0)


def phase_delay(f, r, band=BAND):
    """the delay (s) of a response ratio r, by its phase slope over band,
    with a free constant phase; and that phase, degrees"""
    sel = (f >= band[0]) & (f <= band[1])
    ph = np.unwrap(np.angle(r[sel]))
    a = np.column_stack([-2 * np.pi * f[sel], np.ones(sel.sum())])
    sol = np.linalg.lstsq(a, ph, rcond=None)[0]
    return sol[0], np.degrees(sol[1])


def segment_delays(f, h, ref, times, use, smooth=None):
    """each segment's delay against ref (a 2x2 response per bin), from the
    path in use[k]; segments without one get the time interpolation of
    the others (a cubic spline through them, or smooth(t, d, tq))"""
    d = np.full(len(h), np.nan)
    for k, u in enumerate(use):
        if u is not None:
            i, j = u
            d[k] = phase_delay(f, h[k][:, i, j] / ref[:, i, j])[0]
    ok = ~np.isnan(d)
    if not ok.all():
        if smooth is None:
            from scipy.interpolate import CubicSpline
            d[~ok] = CubicSpline(times[ok], d[ok])(times[~ok])
        else:
            d[~ok] = smooth(times[ok], d[ok], times[~ok])
    return d


def undrift(f, h, d):
    """the responses with each segment's delay taken out"""
    return h * np.exp(2j * np.pi * f * d[:, None])[:, :, None, None]
