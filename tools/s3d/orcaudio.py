#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""
orcaudio: what the line out did while the oracle's register queries ran
(tools/s3doracle.py, run by s3dprobe while s3drun played a silent vector
and recorded the VX): the clicks and the sounds of the recording, each
put on the probe's step and write that came before it.

Usage:
  orcaudio.py DIR [REC]   DIR holds REC.wav and REC.log (rec by default)
                          and the a-NAME.log files

Notes:

The capture's S c lines give its frame at CLOCK_MONOTONIC times, and each
probe log's H line its start on the same clock, so a frame of the
recording maps onto the probe's microseconds. A click is where the 1 ms
envelope of S, M, L or R passes the take's floor by CLICK_DB; a sound is
a 50 ms block whose RMS passes it by SOUND_DB.
"""
import glob
import os
import sys
import wave

import numpy as np
from scipy.signal import butter, sosfiltfilt

CLICK_DB = 15.0
SOUND_DB = 6.0
RATE = 48000


def read24(path):
    w = wave.open(path)
    n, ch, sw = w.getnframes(), w.getnchannels(), w.getsampwidth()
    raw = np.frombuffer(w.readframes(n), np.uint8)
    if sw == 3:
        b = raw.reshape(-1, 3).astype(np.int32)
        v = (b[:, 0] | (b[:, 1] << 8) | (b[:, 2] << 16))
        v = np.where(v & 0x800000, v - 0x1000000, v) / 8388608.0
    else:
        v = np.frombuffer(raw, np.int16) / 32768.0
    return v.reshape(-1, ch)


def capture_clock(logpath):
    """frame = a + b * t_ns, from the capture's S c lines"""
    t, f = [], []
    for line in open(logpath):
        w = line.split()
        # (the first status can come before the stream, with no time)
        if len(w) >= 5 and w[0] == 'S' and w[1] == 'c' and int(w[2]):
            t.append(int(w[2]))
            f.append(int(w[3]) + int(w[4]))
    t, f = np.array(t, float), np.array(f, float)
    b, a = np.polyfit(t - t[0], f, 1)
    return lambda tn: a + b * (tn - t[0])


def probe_events(path):
    """the probe's start in ns, its steps (marker, us) and its writes"""
    t0, steps, writes = None, [], []
    for line in open(path):
        w = line.split()
        if not w:
            continue
        if w[0] == 'H':
            sec, nsec = w[-1].split('.')
            t0 = int(sec) * 10**9 + int(nsec)
        elif w[0] == 'M':
            steps.append((int(w[1]), ' '.join(w[2:])))
        elif w[0] == 'W':
            writes.append((int(w[1]), w[2], w[3]))
    return t0, steps, writes


def main(d, rec='rec'):
    x = read24(os.path.join(d, rec + '.wav'))
    frame_at = capture_clock(os.path.join(d, rec + '.log'))
    sos = butter(2, 20, 'highpass', fs=RATE, output='sos')
    x = sosfiltfilt(sos, x, axis=0)
    sig = {'L': x[:, 0], 'R': x[:, 1], 'S': (x[:, 0] - x[:, 1]) / 2,
           'M': (x[:, 0] + x[:, 1]) / 2}
    # every probe log's events on the recording's frames
    events = []
    for p in sorted(glob.glob(os.path.join(d, 'a-*.log'))):
        name = os.path.basename(p)[2:-4]
        t0, steps, writes = probe_events(p)
        for us, text in steps:
            events.append((frame_at(t0 + us * 1000), name, 'M', text))
        for us, reg, val in writes:
            events.append((frame_at(t0 + us * 1000), name, 'W',
                           '%s=%s' % (reg, val)))
    events.sort()
    ef = np.array([e[0] for e in events])

    def before(frame):
        """the last step and write before a frame"""
        i = np.searchsorted(ef, frame) - 1
        step = write = None
        while i >= 0 and (step is None or write is None):
            e = events[i]
            if e[2] == 'M' and step is None:
                step = '%s %s' % (e[1], e[3])
            if e[2] == 'W' and write is None:
                write = (e[3], (frame - e[0]) / RATE * 1e3)
            i -= 1
        return step, write

    blk = RATE // 20
    for k, v in sig.items():
        n = len(v) // blk
        rms = np.sqrt(np.mean(v[:n * blk].reshape(n, blk) ** 2, axis=1))
        floor = np.median(rms)
        print('%s: floor %.1f dBFS, loudest 50 ms %.1f dBFS' %
              (k, 20 * np.log10(floor), 20 * np.log10(rms.max())))
        loud = np.nonzero(rms > floor * 10 ** (SOUND_DB / 20))[0]
        shown = 0
        for i in loud:
            if shown >= 15:
                break
            step, write = before(i * blk)
            print('  sound at %.2f s, %.1f dB over: %s; last write %s' %
                  (i * blk / RATE, 20 * np.log10(rms[i] / floor), step,
                   '%s %.1f ms before' % write if write else '-'))
            shown += 1
        if len(loud) > shown:
            print('  and %d more blocks' % (len(loud) - shown))
        env = np.convolve(np.abs(v), np.ones(48) / 48, 'same')
        efloor = np.median(env)
        hot = np.nonzero(env > efloor * 10 ** (CLICK_DB / 20))[0]
        # one click per run of hot samples
        starts = hot[np.insert(np.diff(hot) > RATE // 100, 0, True)] \
            if len(hot) else []
        print('  %d clicks' % len(starts))
        for f in starts[:25]:
            step, write = before(f)
            print('  click at %.4f s, %.1f dB over: %s; last write %s' %
                  (f / RATE, 20 * np.log10(env[f:f + 480].max() / efloor),
                   step, '%s %.2f ms before' % write if write else '-'))


if __name__ == '__main__':
    if len(sys.argv) not in (2, 3):
        sys.exit(__doc__)
    main(*sys.argv[1:])
