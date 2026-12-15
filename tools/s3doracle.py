#!/usr/bin/env python3
"""
s3doracle writes the register queries of the ES1869 3-D effect's oracle,
which tools/s3dprobe.c runs on the machine, and checks the answers against
the model of the registers and of the gain counter in docs/SPATIALIZER.md.

Usage:
  s3doracle.py make DIR           the query files, DIR/q-NAME.txt
  s3doracle.py sim DIR            the model's answers, DIR/m-NAME.log
  s3doracle.py sim QUERY LOG      the model's answers to one query
  s3doracle.py check DIR [m]      the machine's answers, DIR/a-NAME.log,
                                  or the model's with m

Notes:

Each query is a list of s3dprobe operations whose markers (m lines) name
the experiment and its parameters, so that the check finds the answers of
each step in the log. The experiments, in the order to run them:

  survey   reads only: every mixer register but 40h, four times, each 16
           times in a row, and a trace of 5Ch and 5Eh, for the registers
           that change by themselves and reads that move a sequence on
  map      every value into each of 50h to 5Bh, with 50h to 5Fh and D0h to
           DFh read after each write: the writable bits, the copies and
           any register that a write changes besides its own
  unlock   every value into each of 50h to 5Bh, then 00h and FFh into each
           other even register: whether a value opens bits elsewhere
  history  random sequences of writes, each read back: whether what reads
           back depends on more than the last write
  loop     the gain counter in silence after a reset, and after 52h moves
           down and up, with the limit off and on, for several values of
           58h: which clock divides each glide
  cmp      the limit's comparators in silence: whether the counter falls,
           holds or rises for a grid of 54h, 56h and 5Ah
  timing   short pulses of 52h and of the reset, the counter's steps
           against the 22 kHz clock of 5Ch, and the delay from a write of
           52h to the counter's first step
  ro       every value into 5Eh, 5Fh, 5Ch and 5Dh, with the counter and
           the clock traced after each: whether they take a write

(c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>

Licensed under GPL Version 3.0
"""
import os
import random
import sys
from collections import Counter, defaultdict

import numpy as np

CLOCK = 22049.4         # Hz, 5Ch bit 7's frequency
TICK = CLOCK / 16       # the counter's fastest steps a second
BASE = {0x54: 0x8F, 0x56: 0x95, 0x58: 0x94, 0x5A: 0x80, 0x52: 0x3F}
EVEN = [0x50, 0x52, 0x54, 0x56, 0x58, 0x5A]
RW = list(range(0x50, 0x5C))
ORDER = ['survey', 'map', 'unlock', 'history', 'loop', 'cmp', 'timing',
         'ro', 'm5c', 'rel', 'lat', 'click', 'lat2', 'rel2', 'dc', 'm1',
         'lat3', 'msync', 'seq', 'port', 'port2', 'cmd', 'hold', 'driver',
         'inject', 'tap', 'snapsel', 'dcport', 'clipport']


def base(lim=0, **regs):
    """the ESS settings, the effect reset and running, with the limit or
    not"""
    r = dict(BASE)
    r.update({int(k[1:], 16): v for k, v in regs.items()})
    out = ['m setup'] + ['w %02X %02X' % (k, r[k])
                         for k in (0x54, 0x56, 0x58, 0x5A, 0x52)]
    return out + ['w 50 %02X' % (0x08 | lim), 'w 50 %02X' % (0x0C | lim)]


def q_survey():
    q = []
    for i in range(4):
        q += ['m survey dump %d' % i, 'd 00-3F,41-FF', 's 50000']
    q.append('m survey reads')
    q += ['r %02X 16' % r for r in range(256) if r != 0x40]
    q += ['m survey trace', 't 5C,5E 200000', 'm survey clock', 't 5C 50000']
    return q


def q_map():
    q = base()
    for r in RW:
        for v in range(256):
            q += ['m map %02X %02X' % (r, v), 'w %02X %02X' % (r, v),
                  'd 50-5F,D0-DF']
        q += base()
    return q


def q_unlock():
    q = base()
    for r in RW:
        for v in range(256):
            q += ['m unlock %02X %02X' % (r, v), 'w %02X %02X' % (r, v)]
            for r2 in EVEN:
                if r2 == r & ~1:
                    continue
                back = 0x0C if r2 == 0x50 else BASE[r2]
                q += ['w %02X 00' % r2, 'r %02X' % r2, 'w %02X FF' % r2,
                      'r %02X' % r2, 'w %02X %02X' % (r2, back)]
            q.append('w %02X %02X' % (r, 0x0C if r & ~1 == 0x50 else
                                      BASE[r & ~1]))
    return q


def q_history(trials=2000, seed=1869):
    rng = random.Random(seed)
    q = base()
    for i in range(trials):
        q.append('m history %d' % i)
        for _ in range(rng.randint(1, 6)):
            q.append('w %02X %02X' % (rng.choice(RW), rng.randrange(256)))
        q.append('d 50-5F')
    return q + base()


LOOP58 = [0x00, 0x03, 0x30, 0x94, 0x0F, 0xF0, 0x33]


def glide_us(steps, divider):
    return int(min(4.0, 1.3 * steps * divider / TICK + 0.05) * 1e6)


def q_loop():
    q = []
    for r58 in LOOP58:
        n, h = r58 & 15, r58 >> 4
        slow = (n + 1) * (h + 1)
        tag = 'm loop %02X' % r58
        q += base(r58=r58) + ['t 5E %d' % glide_us(260, 1)]
        q += [tag + ' A', 'w 50 08', 'w 50 0C', 't 5E %d' % glide_us(260, 1)]
        q += [tag + ' E', 'w 52 30', 't 5E %d' % glide_us(60, 1)]
        q += [tag + ' F', 'w 52 3F', 't 5E %d' % glide_us(60, 1)]
        q += [tag + ' B', 'w 50 09', 'w 50 0D',
              't 5E %d' % glide_us(260, slow)]
        q += [tag + ' C', 'w 52 30', 't 5E %d' % glide_us(60, slow)]
        q += [tag + ' D', 'w 52 3F', 't 5E %d' % glide_us(60, slow)]
        # the limit off a third of the way into the fade-in
        q += [tag + ' G', 'w 50 09', 'w 50 0D',
              't 5E %d' % (glide_us(260, n + 1) // 3), 'w 50 0C',
              't 5E %d' % glide_us(260, 1)]
    return q


CMP5A = [0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x20, 0x40, 0x7F, 0x80, 0x81,
         0xC0, 0xFF]
CMP_LEVELS = [(0x00, 0x00), (0x8F, 0x95), (0xFF, 0xFF), (0x00, 0xFF),
              (0xFF, 0x00)]


def q_cmp():
    q = []
    for r5a in CMP5A:
        for r54, r56 in CMP_LEVELS:
            tag = 'm cmp %02X %02X %02X' % (r5a, r54, r56)
            # full first, with the ESS levels, then the grid's
            q += base(lim=1, r58=0x00) + ['t 5E 300000', tag + ' full',
                                          'w 5A %02X' % r5a,
                                          'w 54 %02X' % r54,
                                          'w 56 %02X' % r56, 't 5E 400000']
            # and from 0, with the grid's levels at the reset
            q += [tag + ' zero', 'w 50 09', 'w 50 0D', 't 5E 400000']
    return q + base()


def q_timing():
    q = base() + ['t 5E 300000']
    for i in range(50):
        q += ['m timing pulse52 %d' % i, 'e 5C 80 200', 'w 52 00', 'w 52 3F',
              't 5E 3000']
    for width in [0, 10, 25, 50, 100, 200, 500, 1000]:
        for i in range(5):
            q += base() + ['t 5E 300000',
                           'm timing reset %d %d' % (width, i), 'w 50 08']
            if width:
                q.append('t 5C %d' % width)
            q += ['w 50 0C', 't 5C,5E 4000']
    q += base() + ['m timing phase', 'w 50 08', 'w 50 0C', 't 5C,5E 150000']
    for i in range(40):
        q += ['m timing latency %d' % i, 'w 52 3F', 't 5E 20000',
              'e 5C 80 200', 'w 52 3E', 't 5C,5E 12000']
    return q + base()


def q_ro():
    q = base() + ['t 5E 300000']
    for r in [0x5E, 0x5F, 0x5C, 0x5D]:
        for v in range(256):
            q += ['m ro %02X %02X' % (r, v), 'w %02X %02X' % (r, v),
                  't 5C,5E 2000']
        q += base() + ['t 5E 300000']
    return q


def q_m5c():
    """5Ch's modes (bits 6:5) with some of its low bits, mode 01 against
    the effect's state and the limit's levels, and mode 11's hold"""
    q = base() + ['t 5E 300000']
    for mode in (0x00, 0x20, 0x40, 0x60):
        for low in (0x00, 0x01, 0x02, 0x04, 0x08, 0x10, 0x1F):
            v = mode | low
            q += ['m m5c low %02X' % v, 'w 5C %02X' % v, 'r 5C 4',
                  't 5E 20000', 'w 5C 00', 't 5E 2000']
    for name, r50 in (('off', 0x04), ('reset', 0x08), ('on', 0x0C),
                      ('limit', 0x0D), ('mono', 0x0E), ('zero', 0x00)):
        for r52 in (0x00, 0x20, 0x3F):
            q += base() + ['t 5E 300000', 'w 52 %02X' % r52,
                           'w 50 %02X' % r50, 't 5E 50000',
                           'm m5c state %s %02X' % (name, r52), 'w 5C 20',
                           't 5E 30000', 'w 5C 00', 't 5E 5000']
    for r54, r56, r5a in ((0x00, 0x00, 0x00), (0xFF, 0xFF, 0xFF),
                          (0x8F, 0x95, 0x80), (0x00, 0x00, 0xFF)):
        q += base(lim=1, r54=r54, r56=r56, r5a=r5a) + [
            't 5E 300000', 'm m5c levels %02X %02X %02X' % (r54, r56, r5a),
            'w 5C 20', 't 5E 30000', 'w 5C 00', 't 5E 5000']
    q += base() + ['t 5E 300000']
    for i in range(10):
        q += ['m m5c hold %d' % i, 'w 5C 20', 't 5E 3000', 'w 5C 60',
              't 5E 3000', 'w 5C 40', 't 5E 3000', 'w 5C 20', 't 5E 1000',
              'w 5C 00', 't 5E 3000']
    return q + ['w 5C 00'] + base()


REL58 = [0x94, 0x30, 0x33, 0xF0]


def q_rel():
    """the gain loop's release flag: the comparators made to fall in
    silence (54h, 56h and 5Ah at 00h), then the levels back, and what each
    rise runs at afterwards"""
    q = []
    down = ['w 54 00', 'w 56 00', 'w 5A 00']
    back = ['w 54 8F', 'w 56 95', 'w 5A 80']
    for r58 in REL58:
        n, h = r58 & 15, r58 >> 4
        fall, rel = glide_us(260, n + 1), glide_us(260, (n + 1) * (h + 1))
        tag = 'm rel %02X' % r58
        q += base(lim=1, r58=r58) + ['t 5E %d' % fall]
        q += [tag + ' fall'] + down + ['t 5E %d' % fall]
        q += [tag + ' release'] + back + ['t 5E %d' % rel]
        q += [tag + ' down52', 'w 52 30', 't 5E %d' % glide_us(60, n + 1)]
        q += [tag + ' up52', 'w 52 3F', 't 5E %d' % glide_us(60, (n + 1) *
                                                             (h + 1))]
        q += [tag + ' partfall'] + down + ['t 5E %d' % (fall // 3)]
        q += [tag + ' partrel'] + back + ['t 5E %d' % rel]
        q += [tag + ' fall2'] + down + ['t 5E %d' % fall]
        q += [tag + ' relreset'] + back + ['t 5E %d' % (rel // 4),
                                           'w 50 09', 'w 50 0D',
                                           't 5E %d' % rel]
        q += [tag + ' hold', 'w 54 00', 'w 56 FF', 'w 5A 00', 't 5E 200000',
              'w 52 30', 't 5E %d' % glide_us(60, n + 1)]
        q += [tag + ' holdup'] + back + ['w 52 3F',
                                         't 5E %d' % glide_us(60, (n + 1) *
                                                              (h + 1))]
    return q + base()


def q_lat():
    """the delay from a write of 52h to the counter's first step, with 5Eh
    read alone (run it with nothing else on the machine)"""
    q = base() + ['t 5E 300000']
    for i in range(60):
        q += ['m lat %d' % i, 'w 52 3E', 't 5E 8000', 'w 52 3F', 't 5E 8000']
    return q + base()


def q_click():
    """writes of 5Eh and 5Ch, one every 150 ms, for the recording: which of
    them make a sound"""
    q = base() + ['t 5E 300000']
    modes = (0x00, 0x20, 0x40, 0x60, 0x00)
    for r, vals in ((0x5E, range(0xE0, 0x100)), (0x5C, modes)):
        for v in vals:
            q += ['m click %02X %02X' % (r, v), 'w %02X %02X' % (r, v),
                  's 150000']
    return q + ['w 5C 00'] + base()


def q_lat2():
    """lat again for several 58h, the limit off: whether 52h is taken up on
    the attack's clock, every n + 1 ticks"""
    q = []
    for r58 in (0x00, 0x03, 0x0F, 0x94):
        q += base(r58=r58) + ['t 5E 300000']
        for i in range(30):
            q += ['m lat %02X %d' % (r58, i), 'w 52 3E', 't 5E 12000',
                  'w 52 3F', 't 5E 12000']
    return q + base()


def q_rel2():
    """a write of the same value during a release: of 52h, 54h and 50h"""
    q = []
    down = ['w 54 00', 'w 56 00', 'w 5A 00']
    back = ['w 54 8F', 'w 56 95', 'w 5A 80']
    for r58 in (0x94, 0xF0):
        n, h = r58 & 15, r58 >> 4
        fall, rel = glide_us(260, n + 1), glide_us(260, (n + 1) * (h + 1))
        for reg, val in (('52', '3F'), ('54', '8F'), ('50', '0D')):
            tag = 'm rel %02X' % r58
            q += base(lim=1, r58=r58) + ['t 5E %d' % fall]
            q += [tag + ' fall'] + down + ['t 5E %d' % fall]
            q += [tag + ' release'] + back + ['t 5E %d' % (rel // 4)]
            q += [tag + ' same%s' % reg, 'w %s %s' % (reg, val),
                  't 5E %d' % rel]
    return q + base()


def q_dc():
    """a slow release in silence, one step every 186 ms, for the clicks of
    the attenuator's sections in the recording"""
    q = base(lim=1, r58=0xFF)
    q += ['t 5E 3500000', 'm dc fall', 'w 54 00', 'w 56 00', 'w 5A 00',
          't 5E 3500000', 'm dc release', 'w 54 8F', 'w 56 95', 'w 5A 80']
    for i in range(2500):
        q += ['s 20000', 'r 5E']
    return q + base()


def q_m1():
    """5Ch mode 01 read in bursts while a vector plays: 100 ms of 5Eh every
    half second, for 107 s"""
    q = ['m m1 start', 'w 5C 20']
    for i in range(215):
        q += ['m m1 burst %d' % i, 't 5E 100000 20', 's 400000']
    return q + ['w 5C 00']


def q_lat3():
    """lat2 for n = 15 alone, with windows long enough for 16 ticks"""
    q = base(r58=0x0F) + ['t 5E 300000']
    for i in range(30):
        q += ['m lat 0F %d' % i, 'w 52 3E', 't 5E 20000', 'w 52 3F',
              't 5E 20000']
    return q + base()


def q_msync():
    """5Ch mode 01 with the clock: 5Ch and 5Eh read in turn in 50 ms
    bursts every half second, for 46 s, so that each reading of 5Eh comes
    with the state of the 22 kHz clock"""
    q = ['m msync start', 'w 5C 20']
    for i in range(92):
        q += ['m msync burst %d' % i, 't 5C,5E 50000', 's 450000']
    return q + ['w 5C 00']


def q_seq():
    """5Eh's readout in mode 01 as a sequence: runs of reads back to back,
    reads after a read of 5Ch or of 50h, reads 200 us apart, and the
    copies; 140 trials 0.3 s apart, over the 42 s of s3dvec.py's mt"""
    q = ['m seq start', 'w 5C 20']
    for i in range(140):
        q += ['m seq run %d' % i, 'r 5E 32']
        q += ['m seq after5C %d' % i, 'r 5C', 'r 5E 4']
        q += ['m seq after50 %d' % i, 'r 50', 'r 5E 4']
        q += ['m seq spaced %d' % i] + ['r 5E', 's 200'] * 8
        q += ['m seq copies %d' % i, 'r 5F 4', 'r DE 4', 'r DF 4']
        q += ['s 290000']
    return q + ['w 5C 00']


PORT_OPS = (('r50', ['r 50']), ('r52', ['r 52']), ('r54', ['r 54']),
            ('r5A', ['r 5A']), ('r5C', ['r 5C']), ('r5F', ['r 5F']),
            ('w5C', ['w 5C 20']), ('w50', ['w 50 0C']),
            ('none', []))


def q_port():
    """5Eh's data port in mode 01: in the vector's first seconds of
    silence, which other reads and writes move its pointer (four reads of
    5Eh, the operation, four more); then runs of 2000 reads every half
    second while the tones of s3dvec.py's lt play"""
    q = ['m port start', 'w 5C 20']
    for i in range(6):
        for name, ops in PORT_OPS:
            q += ['m port %s %d' % (name, i), 'r 5E 4'] + ops + ['r 5E 4']
        q += ['s 300000']
    for i in range(48):
        q += ['m port run %d' % i, 'r 5E 2000', 's 400000']
    return q + ['w 5C 00']


def q_port2():
    """the data port's runs synced by a read of 5Ch while s3dvec.py's lt
    plays, run once with the effect off and once on: which word is which
    channel"""
    q = ['m port2 start', 'w 5C 20']
    for i in range(64):
        q += ['m port2 run %d' % i, 'r 5C', 'r 5E 400', 's 400000']
    return q + ['w 5C 00']


def q_cmd():
    """the command set: in each 25 s step of s3dvec.py's cs, 5Ch through
    every value from 00h to 7Fh, each followed by two runs of 32 reads of
    5Eh, each run synced by a read of 5Ch; after the first step's sweep,
    3000 samples of the L word alone (a sync and two reads), for the
    stream's sample rate"""
    # each step's sweep about 12.9 s from 3 s into it, the rest waited
    # out so that the probe's steps keep to the vector's 25 s
    q = ['s 2000000']
    for k in range(4):
        q.append('m cmd step %d' % k)
        for v in range(0x80):
            q += ['m cmd %d %02X' % (k, v), 'w 5C %02X' % v,
                  'r 5C', 'r 5E 32', 'r 5C', 'r 5E 32', 's 100000']
        q += ['w 5C 20', 'm cmd rate %d' % k]
        if k == 0:
            q += ['r 5C', 'r 5E 2'] * 3000
        q += ['w 5C 00', 's %d' % (12050000 if k == 0 else 12110000)]
    return q + ['w 5C 00']


def snap(tag):
    """a stream reading: a sync, then 8 cycles"""
    return ['m %s' % tag, 'r 5C', 'r 5E 32']


def q_hold():
    """5Ch bit 6's hold, with a tone playing: which changes of 5Ch take a
    new snapshot of the port, and which keep it"""
    q = ['s 2000000']
    for i in range(8):
        t = 'hold %d' % i
        q += ['w 5C 20'] + snap(t + ' live1') + ['s 20000'] + \
            snap(t + ' live2')
        q += ['w 5C 60'] + snap(t + ' 01to11a') + ['s 50000'] + \
            snap(t + ' 01to11b')
        q += ['w 5C 20'] + snap(t + ' back01') + ['w 5C 60'] + \
            snap(t + ' 01to11again')
        q += ['w 5C 00', 's 20000', 'w 5C 60'] + snap(t + ' 00to11')
        q += ['w 5C 00', 'w 5C 40', 's 50000', 'w 5C 60'] + \
            snap(t + ' 10to11')
        q += ['w 5C 40', 's 50000', 'w 5C 60'] + snap(t + ' 11to10to11')
        q += ['w 5C 00', 's 50000', 'w 5C 20', 's 20000', 'w 5C 60'] + \
            snap(t + ' 00to01to11')
        q += ['w 5C 00', 's 200000']
    return q + ['w 5C 00']


def q_driver():
    """the 3-D setups of ESS's and Linux's drivers, write for write, from
    the effect off, with the counter traced after each (5Ch 00)"""
    win95 = ['w 50 00', 'w 50 0C', 'w 50 0D', 'w 52 3F', 'w 54 8F',
             'w 56 95', 'w 58 94', 'w 5A 80', 'w 52 3F']
    nt = ['w 50 01', 'w 50 0D', 'w 52 3F', 'w 54 8F', 'w 56 95', 'w 58 94',
          'w 5A 80']
    linux = ['w 54 8F', 'w 56 95', 'w 58 94', 'w 5A 80', 'w 52 3F',
             'w 50 08', 'w 50 0C']
    es938 = ['w 54 49', 'w 56 00', 'w 58 00', 'w 5A 00', 'w 52 3F',
             'w 50 08', 'w 50 0D']
    q = ['w 5C 00']
    for i in range(3):
        for name, seq in (('win95', win95), ('nt', nt), ('linux', linux),
                          ('es938', es938)):
            q += ['w 50 04', 'w 54 8F', 'w 56 95', 'w 58 94', 'w 5A 80',
                  't 5E 50000', 'm driver %s %d' % (name, i)] + seq
            q += ['t 5E 1500000']
    return q + base()


def q_inject():
    """whether the port takes writes: in hold (mode 11) and live (01),
    four bytes written to 5Eh or 5Fh, then the port read back after a
    sync; then, with the limit on at full gain, a square wave written
    sample by sample (L +-20000, R -+20000), and the counter traced"""
    q = base()
    for i in range(4):
        for mode in ('60', '20'):
            for reg in ('5E', '5F'):
                q += ['m inject write %s %s %d' % (mode, reg, i), 'w 5C 00',
                      'w 5C %s' % mode, 'r 5C', 'r 5E 4']
                q += ['w %s %02X' % (reg, b)
                      for b in (0x11, 0x22, 0x33, 0x44)]
                q += ['r 5C', 'r 5E 8', 'r 5E 4']
        q.append('w 5C 00')
    q += base(lim=1, r58=0x00) + ['t 5E 300000']
    hi, lo = 32768 + 20000, 32768 - 20000
    for i in range(3):
        q += ['m inject square %d' % i, 'w 5C 60']
        for k in range(1500):
            v1, v2 = (hi, lo) if k % 2 else (lo, hi)
            q += ['w 5E %02X' % (v1 & 0xFF), 'w 5E %02X' % (v1 >> 8),
                  'w 5E %02X' % (v2 & 0xFF), 'w 5E %02X' % (v2 >> 8)]
            if k % 50 == 0:
                q.append('r 5C')
        q += ['m inject after %d' % i, 'w 5C 00', 't 5E 400000']
    return q + ['w 5C 00'] + base()


def q_tap():
    """the port as a tap on the processor's output while s3dvec.py's ms
    plays: bursts of stereo samples, each a sync and four reads, 5 ms of
    them every 50 ms, for 100 s"""
    q = ['w 5C 20']
    for i in range(2000):
        q += ['m tap %d' % i] + ['r 5C', 'r 5E 4'] * 150 + ['s 45000']
    return q + ['w 5C 00']


SNAP_SETS = (('ess', {}), ('lvl20', {'r52': 0x20}),
             ('lim11', {'r54': 0x11, 'r56': 0x22, 'r58': 0x33, 'r5a': 0x44}),
             ('limAA', {'r54': 0xAA, 'r56': 0xBB, 'r58': 0xCC, 'r5a': 0xDD}))


def q_snapsel():
    """5Ch bits 4:0 as an address for bit 6's snapshot taken with bit 5 at
    0: for each value b, 40h|b written from 00h (the rising edge with bit
    5 clear), then 60h|b to read the latch (a sync, 8 bytes), under four
    settings of 52h and 54h-5Ah, the effect on; then writes to D0h-DBh
    read back at 50h-5Bh, for whether the high copies take writes"""
    q = []
    for name, regs in SNAP_SETS:
        q += base(**regs) + ['t 5E 300000']
        for i in range(2):
            for b in range(0x20):
                q += ['m snapsel %s %d %02X' % (name, i, b), 'w 5C 00',
                      's 2000', 'w 5C %02X' % (0x40 | b),
                      'w 5C %02X' % (0x60 | b), 'r 5C', 'r 5E 8']
        q.append('w 5C 00')
    q += base()
    for r in range(0xD0, 0xDC, 2):
        for v in (0x00, 0x5A):
            q += ['m snapsel alias %02X %02X' % (r, v), 'w %02X %02X' % (r, v),
                  'd 50-5F,D0-DF']
        q += base()
    return q + ['w 5C 00'] + base()


def q_dcport():
    """the attenuator's DC read through the port: a slow release in
    silence (dc's), and every 20 ms the counter (5Ch 00h) and four synced
    stereo samples (5Ch 20h)"""
    q = base(lim=1, r58=0xFF)
    q += ['t 5E 3500000', 'm dcport fall', 'w 54 00', 'w 56 00', 'w 5A 00',
          't 5E 3500000', 'm dcport release', 'w 54 8F', 'w 56 95',
          'w 5A 80']
    for i in range(3000):
        q += ['s 16000', 'w 5C 00', 'r 5E', 'w 5C 20', 'r 5C', 'r 5E 16']
    return q + ['w 5C 00'] + base()


def q_clipport():
    """the port during s3dvec.py's cl (a 450 Hz S tone stepped through the
    clip): bursts of synced stereo samples, 5 ms every 50 ms"""
    q = ['w 5C 20']
    for i in range(1000):
        q += ['m clipport %d' % i] + ['r 5C', 'r 5E 4'] * 150 + ['s 45000']
    return q + ['w 5C 00']


QUERIES = {'survey': q_survey, 'map': q_map, 'unlock': q_unlock,
           'history': q_history, 'loop': q_loop, 'cmp': q_cmp,
           'timing': q_timing, 'ro': q_ro, 'm5c': q_m5c, 'rel': q_rel,
           'lat': q_lat, 'click': q_click, 'lat2': q_lat2, 'rel2': q_rel2,
           'dc': q_dc, 'm1': q_m1, 'lat3': q_lat3, 'msync': q_msync,
           'seq': q_seq, 'port': q_port, 'port2': q_port2,
           'cmd': q_cmd, 'hold': q_hold, 'driver': q_driver,
           'inject': q_inject, 'tap': q_tap, 'snapsel': q_snapsel,
           'dcport': q_dcport, 'clipport': q_clipport}


def make(outdir):
    os.makedirs(outdir, exist_ok=True)
    for name in ORDER:
        lines = QUERIES[name]()
        with open(os.path.join(outdir, 'q-%s.txt' % name), 'w') as f:
            f.write('# s3doracle %s\n' % name + '\n'.join(lines) + '\n')
        print('%-8s %6d operations' % (name, len(lines)))


# the answers


class Log:
    """an s3dprobe log, its events split at the markers"""

    def __init__(self, path):
        self.header = ''
        self.steps = []          # (marker words, events)
        self.errors = []
        self.start = {}
        cur = (['start'], [])
        self.steps.append(cur)
        with open(path) as f:
            for line in f:
                p = line.split()
                if not p:
                    continue
                k = p[0]
                if k == 'H':
                    self.header = line.strip()
                    continue
                if k == 'M':
                    cur = (p[2:], [])
                    self.steps.append(cur)
                    continue
                if k == 'X':
                    self.errors.append(line.strip())
                    continue
                t = int(p[1]) if len(p) > 1 else 0
                if k == 'D':
                    first = int(p[2], 16)
                    vals = bytes.fromhex(p[3]) if len(p) > 3 else b''
                    cur[1].append(('D', t, {first + i: v for i, v in
                                            enumerate(vals)}))
                elif k in 'WRC':
                    cur[1].append((k, t, int(p[2], 16), int(p[3], 16),
                                   'restore' in p))
                elif k == 'E':
                    cur[1].append(('E', t, int(p[2], 16), int(p[3]),
                                   int(p[4])))
                elif k in 'YT':
                    cur[1].append((k, t, int(p[2], 16),
                                   [int(x, 16) for x in p[3:]]))
                elif k == 'Z':
                    self.end = t
        for ev in self.steps[0][1]:
            if ev[0] == 'D':
                self.start.update(ev[2])

    def find(self, *words):
        return [s for s in self.steps if s[0][:len(words)] == list(words)]


def dumps(events):
    out = {}
    for ev in events:
        if ev[0] == 'D':
            out.update(ev[2])
    return out


def trace(events, reg):
    """(time, value) of a register's traced changes, and the reads"""
    pts = [(ev[1], ev[3]) for ev in events if ev[0] == 'C' and ev[2] == reg]
    return pts


def glide(pts):
    """the steps of a counter trace: direction, steps, rate a second, and
    the clock divider that rate means, from the first step to the last"""
    if len(pts) < 3:
        v = pts[-1][1] if pts else None
        return {'from': pts[0][1] if pts else None, 'to': v, 'steps': 0,
                'rate': 0.0, 'div': None}
    t = np.array([p[0] for p in pts], float) / 1e6
    v = np.array([p[1] for p in pts], float)
    dv = np.diff(v)
    steps = int(np.sum(np.abs(dv)))
    span = t[-1] - t[1] if len(t) > 2 else 0
    moving = int(np.sum(np.abs(dv[1:]))) if len(dv) > 1 else 0
    rate = moving / span if span > 0 else 0.0
    return {'from': int(v[0]), 'to': int(v[-1]), 'steps': steps,
            'rate': rate, 'div': TICK / rate if rate else None,
            'single': bool(np.all(np.abs(dv) <= 1)),
            'dt_med': float(np.median(np.diff(t))) if len(t) > 1 else 0}


def check_survey(log):
    print('== survey: registers that change by themselves')
    seen = defaultdict(set)
    for s in log.find('survey', 'dump'):
        for r, v in dumps(s[1]).items():
            seen[r].add(v)
    moving = {r: vs for r, vs in seen.items() if len(vs) > 1}
    for r in sorted(moving):
        bits = 0
        vals = sorted(moving[r])
        for v in vals:
            bits |= v ^ vals[0]
        print('  %02X: %d values over 4 dumps, bits %02X moving' %
              (r, len(vals), bits))
    print('== survey: reads that move on (16 in a row)')
    reads = defaultdict(list)
    for s in log.find('survey', 'reads'):
        for ev in s[1]:
            if ev[0] == 'R':
                reads[ev[2]].append(ev[3])
    for r in sorted(reads):
        vals = reads[r]
        if len(set(vals)) > 1:
            print('  %02X: %s' % (r, ' '.join('%02X' % v for v in vals)))
    for s in log.find('survey', 'trace') + log.find('survey', 'clock'):
        c = trace(s[1], 0x5C)
        e = [ev for ev in s[1] if ev[0] == 'E']
        if len(c) > 3:
            t = np.array([p[0] for p in c], float) / 1e6
            half = (t[-1] - t[1]) / (len(t) - 2)
            print('  %s: 5Ch %d changes, values %s, %.2f us apart,'
                  ' clock %.1f Hz; reads %s, longest gap %s us' %
                  (' '.join(s[0]), len(c),
                   ' '.join('%02X' % v for v in sorted({p[1] for p in c})),
                   half * 1e6, 0.5 / half,
                   [x[3] for x in e], [x[4] for x in e]))
        g = trace(s[1], 0x5E)
        if g:
            print('  %s: 5Eh %s' % (' '.join(s[0]),
                                    ' '.join('%02X' % p[1] for p in g[:20])))
    all_regs = {}
    for s in log.find('survey', 'dump', '0'):
        all_regs = dumps(s[1])
    return moving, all_regs


def check_map(log, dynamic):
    print('== map: what reads back after each write')
    table = {}           # (reg, value) -> the dump after it
    for s in log.find('map'):
        r, v = int(s[0][1], 16), int(s[0][2], 16)
        table[(r, v)] = dumps(s[1])
    masks = {}
    for r in RW:
        if (r, 0) not in table:
            continue
        follow, stuck0, stuck1 = 0, 0xFF, 0xFF
        for v in range(256):
            rb = table[(r, v)].get(r)
            if rb is None:
                continue
            follow |= ~(rb ^ v) & 0xFF
            stuck0 &= ~rb & 0xFF
            stuck1 &= rb
        exact = [v for v in range(256) if table[(r, v)].get(r) == v]
        same = 0xFF
        for v in range(256):
            same &= ~(table[(r, v)].get(r, 0) ^ v) & 0xFF
        masks[r] = same
        print('  %02X: bits that always read as written %02X, read 0 always'
              ' %02X, read 1 always %02X, %d values read back exactly' %
              (r, same, stuck0, stuck1, len(exact)))
        # the other registers that follow the value
        copies = []
        for r2 in sorted(table[(r, 0)]):
            if r2 == r or r2 in dynamic:
                continue
            if all(table[(r, v)].get(r2) is not None and
                   (table[(r, v)][r2] ^ v) & same == 0 for v in range(256)):
                copies.append(r2)
        changed = []
        for r2 in sorted(table[(r, 0)]):
            if r2 == r or r2 in copies or r2 in dynamic:
                continue
            vals = {table[(r, v)].get(r2) for v in range(256)}
            if len(vals) > 1:
                changed.append('%02X(%d values)' % (r2, len(vals)))
        print('      copies: %s; others changed: %s' %
              (' '.join('%02X' % c for c in copies) or 'none',
               ' '.join(changed) or 'none'))
    return table, masks


def check_unlock(log):
    print('== unlock: whether a value opens bits elsewhere')
    got = defaultdict(dict)   # (r, v) -> {r2: (rb00, rbFF)}
    for s in log.find('unlock'):
        r, v = int(s[0][1], 16), int(s[0][2], 16)
        rs = [ev for ev in s[1] if ev[0] == 'R']
        for i in range(0, len(rs) - 1, 2):
            got[(r, v)][rs[i][2]] = (rs[i][3], rs[i + 1][3])
    usual = {}
    for r2 in EVEN:
        c = Counter(d[r2] for d in got.values() if r2 in d)
        if c:
            usual[r2] = c.most_common(1)[0][0]
            print('  %02X: 00h reads %02X and FFh reads %02X in %d of %d' %
                  (r2, usual[r2][0], usual[r2][1], c.most_common(1)[0][1],
                   sum(c.values())))
    odd = [(k, r2, d) for k, dd in got.items() for r2, d in dd.items()
           if d != usual.get(r2)]
    for (r, v), r2, d in odd[:40]:
        print('  after %02X=%02X: %02X reads %02X and %02X' %
              (r, v, r2, d[0], d[1]))
    print('  %d of %d probes differ' %
          (len(odd), sum(len(d) for d in got.values())))


def check_history(log, table, dynamic):
    print('== history: the read-back against the last writes')
    bad, total = [], 0
    for s in log.find('history'):
        # the writes before the read-back
        evs = s[1][:next((i for i, ev in enumerate(s[1]) if ev[0] == 'D'),
                         len(s[1]))]
        writes = [(ev[2], ev[3]) for ev in evs if ev[0] == 'W']
        got = dumps(s[1])
        # each register's prediction: map's read-back after the last write
        # to the register or its copy, else the state before the step
        last = {}
        for r, v in writes:
            last[r & ~1] = (r, v)
        for pair, (r, v) in last.items():
            want = table.get((r, v), {})
            for reg in (pair, pair + 1):
                if reg in dynamic or reg not in got or reg not in want:
                    continue
                total += 1
                if got[reg] != want[reg]:
                    bad.append((s[0][1], reg, writes, got[reg], want[reg]))
    for b in bad[:30]:
        print('  trial %s: %02X read %02X, map says %02X, after %s' %
              (b[0], b[1], b[3], b[4],
               ' '.join('%02X=%02X' % w for w in b[2])))
    print('  %d of %d read-backs differ from the map' % (len(bad), total))


def check_loop(log):
    print('== loop: the counter in silence (divider = 1378.1 / rate)')
    print('  58h  n  h  event                    from  to   steps rate/s'
          '   divider  model')
    names = {'A': 'fade-in, limit off', 'E': '52h down, limit off',
             'F': '52h up, limit off', 'B': 'fade-in, limit on',
             'C': '52h down, limit on', 'D': '52h up, limit on',
             'G': 'limit off mid fade-in'}
    for s in log.find('loop'):
        r58, ev = int(s[0][1], 16), s[0][2]
        n, h = r58 & 15, r58 >> 4
        model = {'A': 1, 'E': 1, 'F': 1, 'B': n + 1}.get(ev)
        pts = trace(s[1], 0x5E)
        if ev == 'G':
            # the part after the limit went off
            w = [e for e in s[1] if e[0] == 'W' and e[2] == 0x50 and
                 e[3] == 0x0C]
            t_off = w[0][1] if w else 0
            g1 = glide([p for p in pts if p[0] < t_off])
            g2 = glide([p for p in pts if p[0] >= t_off])
            print('  %02X  %2d %2d  %-23s  %3s  %3s  %4d %8.1f %8s  %s' %
                  (r58, n, h, 'G before', g1['from'], g1['to'], g1['steps'],
                   g1['rate'], '%.2f' % g1['div'] if g1['div'] else '-',
                   n + 1))
            g = g2
            label = 'G after the limit off'
            model = 1
        else:
            g = glide(pts)
            label = names[ev]
        print('  %02X  %2d %2d  %-23s  %3s  %3s  %4d %8.1f %8s  %s' %
              (r58, n, h, label, g['from'], g['to'], g['steps'], g['rate'],
               '%.2f' % g['div'] if g['div'] else '-',
               model if model else '?'))


def check_cmp(log):
    print('== cmp: the counter in silence with the limit on, n = 0')
    print('  5Ah 54h 56h   from full                 from zero')
    rows = defaultdict(dict)
    for s in log.find('cmp'):
        key = tuple(int(x, 16) for x in s[0][1:4])
        rows[key][s[0][4]] = glide(trace(s[1], 0x5E))
    for key in sorted(rows):
        cells = []
        for phase in ('full', 'zero'):
            g = rows[key].get(phase)
            if not g:
                cells.append('-')
                continue
            d = g['to'] - g['from'] if g['from'] is not None else 0
            what = 'holds' if g['steps'] == 0 else (
                'rises' if d > 0 else 'falls' if d < 0 else 'moves')
            cells.append('%-5s %3s->%-3s %7.1f/s' %
                         (what, g['from'], g['to'], g['rate']))
        print('  %02X  %02X  %02X   %-25s %s' % (key + tuple(cells)))


def check_timing(log):
    print('== timing')
    hit = 0
    pulses = log.find('timing', 'pulse52')
    for s in pulses:
        g = trace(s[1], 0x5E)
        if len({p[1] for p in g}) > 1:
            hit += 1
    print('  a 52h pulse of two writes moved the counter in %d of %d' %
          (hit, len(pulses)))
    by_width = defaultdict(list)
    for s in log.find('timing', 'reset'):
        width = int(s[0][2])
        g = trace(s[1], 0x5E)
        lo = min((p[1] for p in g), default=None)
        w = [e for e in s[1] if e[0] == 'W' and e[2] == 0x50]
        held = w[1][1] - w[0][1] if len(w) > 1 else None
        by_width[width].append((lo, held))
    for width in sorted(by_width):
        print('  reset held %4d us (measured %s us): lowest 5Eh after it %s'
              % (width, [x[1] for x in by_width[width]],
                 [x[0] for x in by_width[width]]))
    for s in log.find('timing', 'phase'):
        c = trace(s[1], 0x5C)
        g = trace(s[1], 0x5E)
        tc = np.array([p[0] for p in c])
        edges = []
        for a, b in zip(g[1:], g[2:]):
            edges.append(int(np.sum((tc > a[0]) & (tc <= b[0]))))
        if edges:
            cnt = Counter(edges)
            print('  5Ch changes between 5Eh steps: %s' %
                  ', '.join('%d x%d' % kv for kv in sorted(cnt.items())))
    lat = []
    for s in log.find('timing', 'latency'):
        w = [e for e in s[1] if e[0] == 'W' and e[3] == 0x3E]
        g = trace(s[1], 0x5E)
        c = trace(s[1], 0x5C)
        if not w or len(g) < 2:
            continue
        tw = w[0][1]
        before = [p[1] for p in g if p[0] <= tw]
        step = [p for p in g if p[0] > tw and before and p[1] != before[-1]]
        if not step:
            continue
        edges = sum(1 for p in c if tw < p[0] <= step[0][0])
        lat.append((step[0][0] - tw, edges))
    if lat:
        us = np.array([x[0] for x in lat])
        print('  52h 3Fh->3Eh to the first step: %d to %d us, median %d;'
              ' 5Ch changes in between %s' %
              (us.min(), us.max(), np.median(us),
               sorted(Counter(x[1] for x in lat).items())))


def check_ro(log):
    print('== ro: writes to 5Ch to 5Fh')
    for reg in (0x5E, 0x5F, 0x5C, 0x5D):
        moved, clock_lost, examples = 0, 0, []
        steps = log.find('ro', '%02X' % reg)
        for s in steps:
            v = int(s[0][2], 16)
            g = trace(s[1], 0x5E)
            c = trace(s[1], 0x5C)
            vals = {p[1] for p in g}
            if len(vals) > 1:
                moved += 1
                if len(examples) < 6:
                    examples.append('%02X: %s' % (
                        v, ' '.join('%02X' % p[1] for p in g[:6])))
            if len(c) < 40:
                clock_lost += 1
        print('  %02X: counter moved after %d of %d writes, the clock slow'
              ' or stopped after %d; %s' %
              (reg, moved, len(steps), clock_lost, '; '.join(examples)))


def spread(vals):
    a = np.array(vals, float)
    return ('%3d values, mean %5.1f sd %4.1f, %02X..%02X' %
            (len(a), a.mean(), a.std(), int(a.min()), int(a.max()))
            if len(a) else 'no values')


def check_m5c(log):
    print('== m5c: 5Eh in each mode of 5Ch')
    for s in log.find('m5c', 'low'):
        rb = [ev[3] for ev in s[1] if ev[0] == 'R']
        w = [ev[1] for ev in s[1] if ev[0] == 'W' and ev[2] == 0x5C]
        g = [p[1] for p in trace(s[1], 0x5E) if w and p[0] < w[-1]]
        print('  5Ch %s reads %s; 5Eh %s' % (
            s[0][2], ' '.join('%02X' % v for v in sorted(set(rb))),
            spread(g)))
    for kind in ('state', 'levels'):
        for s in log.find('m5c', kind):
            w = [ev[1] for ev in s[1] if ev[0] == 'W' and ev[2] == 0x5C]
            g = [p[1] for p in trace(s[1], 0x5E) if len(w) > 1 and
                 w[0] < p[0] < w[1]]
            what = ' '.join(s[0][2:])
            print('  mode 01, %s %s: 5Eh %s' % (kind, what, spread(g)))
    for s in log.find('m5c', 'hold'):
        w = [(ev[1], ev[3]) for ev in s[1] if ev[0] == 'W' and ev[2] == 0x5C]
        g = trace(s[1], 0x5E)
        parts = []
        for (t0, v), (t1, _v) in zip(w, w[1:] + [(1 << 62, None)]):
            vals = [p[1] for p in g if t0 < p[0] < t1]
            before = [p[1] for p in g if p[0] < t0]
            parts.append('%02X: %s%s' % (
                v, ' '.join('%02X' % x for x in vals[:5]),
                ' (last before %02X)' % before[-1] if before else ''))
        print('  hold %s: %s' % (s[0][2], ' | '.join(parts)))


def check_rel(log):
    print('== rel: the rise after each kind of fall (divider = 1378.1 /'
          ' rate)')
    for s in log.find('rel'):
        r58 = int(s[0][1], 16)
        n, h = r58 & 15, r58 >> 4
        g = glide(trace(s[1], 0x5E))
        print('  %02X n %2d h %2d  %-9s %3s -> %-3s %4d steps %8.1f/s'
              ' divider %6s   (n+1 %d, (n+1)(h+1) %d)' % (
                  r58, n, h, s[0][2], g['from'], g['to'], g['steps'],
                  g['rate'], '%.2f' % g['div'] if g['div'] else '-', n + 1,
                  (n + 1) * (h + 1)))


def check_lat(log):
    print('== lat: a write of 52h to the counter\'s first step')
    groups = sorted({s[0][1] for s in log.find('lat') if len(s[0]) > 2})
    for group in groups or [None]:
        if group is not None:
            print('  58h %s:' % group)
        lat_group(log, group)


def lat_group(log, group):
    tick = 16e6 / CLOCK
    for want, name in ((0x3E, 'down'), (0x3F, 'up')):
        first, nxt, phase = [], [], []
        for s in log.find('lat'):
            if group is not None and s[0][1] != group:
                continue
            w = [ev[1] for ev in s[1] if ev[0] == 'W' and ev[3] == want]
            if not w:
                continue
            # the trace's first read after the write is the value then,
            # up to the step's next write
            nxt_w = [ev[1] for ev in s[1] if ev[0] == 'W' and ev[1] > w[0]]
            end = nxt_w[0] if nxt_w else 1 << 62
            g = [p for p in trace(s[1], 0x5E) if w[0] < p[0] < end]
            if len(g) < 3:
                continue
            steps = [p for p in g[1:] if p[1] != g[0][1]]
            if not steps:
                continue
            first.append(steps[0][0] - w[0])
            ts = [p[0] for p in steps]
            nxt += list(np.diff(ts))
            # where the write fell between two ticks of the steps' grid
            phase.append(((w[0] - ts[0]) / tick) % 1)
        if first:
            a = np.array(first) / tick
            print('  %s: %d trials, first step after %.2f to %.2f ticks'
                  ' (median %.2f); the next steps %d to %d us apart' % (
                      name, len(a), a.min(), a.max(), np.median(a),
                      min(nxt), max(nxt)))
            hist = np.histogram(a, bins=np.arange(0, 18))[0]
            print('    ticks to the first step: %s' %
                  ' '.join('%d-%d: %d' % (i, i + 1, c)
                           for i, c in enumerate(hist)))


def check(d, prefix='a'):
    logs = {n: os.path.join(d, '%s-%s.log' % (prefix, n)) for n in ORDER}
    have = {n: Log(p) for n, p in logs.items() if os.path.exists(p)}
    for n, lg in have.items():
        if lg.errors:
            print('%s: %s' % (n, '; '.join(lg.errors[:3])))
    dynamic = set()
    if 'survey' in have:
        moving, _ = check_survey(have['survey'])
        dynamic = set(moving)
    dynamic |= {0x5C, 0x5D, 0x5E, 0x5F, 0xDC, 0xDD, 0xDE, 0xDF}
    table = {}
    if 'map' in have:
        table, _ = check_map(have['map'], dynamic)
    if 'unlock' in have:
        check_unlock(have['unlock'])
    if 'history' in have and table:
        check_history(have['history'], table, dynamic)
    if 'loop' in have:
        check_loop(have['loop'])
    if 'cmp' in have:
        check_cmp(have['cmp'])
    if 'timing' in have:
        check_timing(have['timing'])
    if 'ro' in have:
        check_ro(have['ro'])
    if 'm5c' in have:
        check_m5c(have['m5c'])
    if 'rel' in have:
        check_rel(have['rel'])
    if 'lat' in have:
        check_lat(have['lat'])
    if 'lat2' in have:
        check_lat(have['lat2'])
    if 'lat3' in have:
        check_lat(have['lat3'])
    if 'rel2' in have:
        check_rel(have['rel2'])


class Model:
    """the registers and the gain counter as docs/SPATIALIZER.md has them,
    answering s3dprobe's operations in its log format, an access taking
    ACCESS_US; where the documents say nothing, the guesses are marked"""

    ACCESS_US = 4.0

    # the port in silence (rounds 7-10): L and R out, 16-bit offset binary,
    # with the DC the effect leaves and the noise of the converter
    PORT_DC = (182, -586)
    PORT_NOISE = 9

    def __init__(self):
        self.reg = {0x50: 0x0C, 0x52: 0x3F, 0x54: 0x8F, 0x56: 0x95,
                    0x58: 0x94, 0x5A: 0x80, 0x5C: 0x00}
        self.ptr = 0             # the port's byte: L lo, L hi, R lo, R hi
        self.held = None         # bit 6's snapshot
        self.rng = random.Random(5)
        self.t = 0.0             # microseconds
        self.count = 0
        self.ticks = 0           # counter ticks so far, 16 clock periods
        self.fading = False      # after a reset, up at the attack (guess)
        self.out = []

    def running(self):
        return (self.reg[0x50] & 0x0C) == 0x0C

    def advance(self, us):
        """the counter's steps up to self.t + us"""
        end = self.t + us
        period = 16e6 / CLOCK
        k = int(end / period)
        while self.ticks < k:
            self.ticks += 1
            if not self.running():
                self.count = 0
                continue
            target = 4 * (self.reg[0x52] & 0x3F)
            r58 = self.reg[0x58]
            n, h = r58 & 15, r58 >> 4
            if not self.reg[0x50] & 1:
                div = 1
            elif self.count < target:
                div = (n + 1) if self.fading else (n + 1) * (h + 1)
            else:
                div = 1          # a lowered 52h glides down at once (guess)
            if self.count != target and self.ticks % div == 0:
                self.count += 1 if self.count < target else -1
            if self.count >= target:
                self.fading = False
        self.t = end

    def sample(self):
        """the port's L and R words now, in silence"""
        return [d + self.rng.randint(-self.PORT_NOISE, self.PORT_NOISE)
                for d in self.PORT_DC]

    def port_byte(self):
        words = self.held if self.held is not None else self.sample()
        w = words[self.ptr // 2] + 32768
        b = (w >> 8) if self.ptr & 1 else (w & 0xFF)
        self.ptr = (self.ptr + 1) % 4
        return b

    def read(self, r):
        self.advance(self.ACCESS_US)
        r &= 0x7F if 0x50 <= r & 0x7F <= 0x5F else 0xFF
        if r in (0x5C, 0x5D):
            # bits 6:0 hold what was written; a read puts the port's
            # pointer back to L low (rounds 8-10)
            self.ptr = 0
            half = int(self.t * 2e-6 * CLOCK)
            return (0x80 if half & 1 else 0) | self.reg.get(0x5C, 0)
        if r in (0x5E, 0x5F):
            # 5Ch bit 5: the port (L and R out, read by turns) or the counter
            if self.reg.get(0x5C, 0) & 0x20:
                return self.port_byte()
            return self.count
        if 0x50 <= r <= 0x5B:
            return self.reg[r & ~1]
        return 0

    def write(self, r, v):
        self.advance(self.ACCESS_US)
        if r in (0x5E, 0x5F) and self.held is not None and \
                self.reg.get(0x5C, 0) & 0x20:
            # in hold the port takes writes, byte by byte at its pointer
            # (round 12); what the limit follows is not touched
            w = self.held[self.ptr // 2] + 32768
            w = (w & 0x00FF) | (v << 8) if self.ptr & 1 else \
                (w & 0xFF00) | v
            self.held[self.ptr // 2] = w - 32768
            self.ptr = (self.ptr + 1) % 4
        if r in (0x5C, 0x5D):
            # bit 6's rising edge takes a snapshot, kept while it stays set
            if v & 0x40 and not self.reg.get(0x5C, 0) & 0x40:
                self.held = self.sample()
            elif not v & 0x40:
                self.held = None
            self.reg[0x5C] = v & 0x7F
        if 0x50 <= r <= 0x5B:
            r &= ~1
            old = self.reg[r]
            self.reg[r] = v
            if r == 0x50 and (v & 0x0C) != 0x0C:
                self.count = 0
                self.fading = True
            elif r == 0x50 and (old & 0x0C) != 0x0C:
                self.fading = True

    def skip(self, regs, until):
        """reads that would find nothing new pass in one go: up to the
        next tick of the counter, or edge of the clock if it is read"""
        nxt = (int(self.t / (16e6 / CLOCK)) + 1) * (16e6 / CLOCK)
        if any(r & 0x7F in (0x5C, 0x5D) for r in regs):
            half = 0.5e6 / CLOCK
            nxt = min(nxt, (int(self.t / half) + 1) * half)
        nxt = min(nxt, until)
        if nxt > self.t + self.ACCESS_US * len(regs):
            self.advance(nxt - self.t)

    def log(self, s):
        self.out.append(s)

    def run(self, query):
        start = {r: self.read(r) for r in range(0x50, 0x60)}
        self.log('H %s model' % query)
        vals = ''.join('%02X' % start[r] for r in range(0x50, 0x60))
        self.log('D %d 50 %s' % (self.t, vals))
        with open(query) as f:
            for line in f:
                p = line.split()
                if not p or p[0].startswith('#'):
                    continue
                self.op(p, line)
        self.log('Z %d' % self.t)
        return '\n'.join(self.out) + '\n'

    def op(self, p, line):
        k = p[0]
        if k == 'w':
            r, v = int(p[1], 16), int(p[2], 16)
            self.write(r, v)
            self.log('W %d %02X %02X' % (self.t, r, v))
        elif k == 'r':
            for _ in range(int(p[2]) if len(p) > 2 else 1):
                v = self.read(int(p[1], 16))
                self.log('R %d %s %02X' % (self.t, p[1].upper(), v))
        elif k == 'd':
            for part in p[1].split(','):
                a, _, b = part.partition('-')
                a, b = int(a, 16), int(b or a, 16)
                t = self.t
                vals = ''.join('%02X' % self.read(r) for r in range(a, b + 1))
                self.log('D %d %02X %s' % (t, a, vals))
        elif k == 't':
            regs = [int(x, 16) for x in p[1].split(',')]
            us, t0, last = int(p[2]), self.t, {}
            while True:
                for r in regs:
                    v = self.read(r)
                    if last.get(r) != v:
                        self.log('C %d %02X %02X' % (self.t, r, v))
                        last[r] = v
                if self.t - t0 >= us:
                    break
                self.skip(regs, t0 + us)
            for r in regs:
                self.log('E %d %02X %d %d' % (
                    self.t, r, (self.t - t0) / self.ACCESS_US / len(regs),
                    self.ACCESS_US))
        elif k == 'e':
            r, mask, us = int(p[1], 16), int(p[2], 16), int(p[3])
            t0, first = self.t, self.read(r)
            while True:
                v = self.read(r)
                if (v ^ first) & mask:
                    self.log('Y %d %02X %02X %02X' % (self.t, r, first, v))
                    break
                if self.t - t0 >= us:
                    self.log('T %d %02X %02X' % (self.t, r, v))
                    break
                self.skip([r], t0 + us)
        elif k == 's':
            self.advance(int(p[1]))
        elif k == 'm':
            self.log('M %d %s' % (self.t, line.split(None, 1)[1].strip()))


def sim(query, log):
    with open(log, 'w') as f:
        f.write(Model().run(query))


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ('make', 'check', 'sim'):
        sys.exit(__doc__)
    if sys.argv[1] == 'make':
        make(sys.argv[2])
    elif sys.argv[1] == 'sim':
        if len(sys.argv) == 4:
            sim(sys.argv[2], sys.argv[3])
        else:
            # every query of a directory, into its m-NAME.log files
            for n in ORDER:
                q = os.path.join(sys.argv[2], 'q-%s.txt' % n)
                if os.path.exists(q):
                    sim(q, os.path.join(sys.argv[2], 'm-%s.log' % n))
    else:
        check(sys.argv[2], sys.argv[3] if len(sys.argv) > 3 else 'a')


if __name__ == '__main__':
    main()
