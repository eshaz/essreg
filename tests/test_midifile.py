# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""src/midifile.c, esswchk's reader of a standard MIDI file, built for the
host and checked against tests/midiref.py: every song of
third_party/windows_midi and build/GMCHECK.MID gives the same messages and
sysex at the same times, in the same order, and broken files give their
errors.

usage: python3 -m unittest tests.test_midifile   (needs gcc)
"""

import ctypes
import glob
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "src")
sys.path.insert(0, os.path.join(ROOT, "tests"))

import midiref  # noqa: E402
from needs import WIN_MIDI, needs  # noqa: E402

u16, ul = ctypes.c_ushort, ctypes.c_ulong      # esstypes.h's u16 and u32
MF_MSG, MF_TEMPO, MF_SYSEX, MF_RAW = range(4)
MF_E_FORMAT, MF_E_SMPTE, MF_E_TRACK, MF_E_TRACKS, MF_E_FULL = range(1, 6)
MF_MAX_TRACKS = 64


class EVENT(ctypes.Structure):
    _fields_ = [("tick", ul), ("ms", ul), ("data", ul), ("len", u16),
                ("track", u16)]


class SONG(ctypes.Structure):
    _fields_ = [("format", u16), ("tracks", u16), ("division", u16),
                ("events", ul), ("msgs", ul), ("notes", ul), ("sysex", ul),
                ("tempos", ul), ("ms", ul), ("first_note_ms", ul),
                ("last_note_ms", ul), ("body", ul),
                ("ends", ul * MF_MAX_TRACKS)]


_LIB = {}


def library():
    """src/midifile.c built as a shared library, once"""
    if "lib" not in _LIB:
        tmp = _LIB["tmp"] = tempfile.TemporaryDirectory()
        out = os.path.join(tmp.name, "libmidifile.so")
        subprocess.run(["gcc", "-std=gnu99", "-Wall", "-Wextra", "-Werror",
                        "-DESS_HOST", "-O1", "-fPIC", "-shared", "-I" + SRC,
                        "-o", out, os.path.join(SRC, "midifile.c")],
                       check=True, capture_output=True)
        lib = ctypes.CDLL(out)
        lib.mf_read.argtypes = [ctypes.c_char_p, ul, ctypes.POINTER(SONG),
                                ctypes.POINTER(EVENT), ul]
        lib.mf_read.restype = ctypes.c_int
        lib.mf_error.argtypes = [ctypes.c_int]
        lib.mf_error.restype = ctypes.c_char_p
        _LIB["lib"] = lib
    return _LIB["lib"]


def read(data, cap=None, array=False):
    """mf_read on data: (error, the song, its events), the events as
    mf_read's array with array"""
    lib = library()
    song = SONG()
    err = lib.mf_read(data, len(data), ctypes.byref(song), None, 0)
    if err:
        return err, song, []
    n = song.events if cap is None else cap
    ev = (EVENT * max(n, 1))()
    err = lib.mf_read(data, len(data), ctypes.byref(song), ev, n)
    if array:
        return err, song, ev
    return err, song, list(ev[:song.events]) if not err else []


def smf_body(data):
    """the SMF inside a file, which a RIFF RMID wraps"""
    if data[:4] == b"RIFF" and data[8:12] == b"RMID":
        return midiref._smf(data)
    return data


def as_ref(data, events):
    """the events as midiref has them: (ms, kind, bytes), tempos and F7
    escapes left out, which midiref doesn't give"""
    body = smf_body(data)
    out = []
    for e in events:
        kind = e.data >> 24
        if kind == MF_MSG:
            st = e.data & 0xFF
            size = 2 if st & 0xE0 == 0xC0 else 3
            out.append((e.ms, "msg", bytes([st, e.data >> 8 & 0xFF,
                                            e.data >> 16 & 0xFF][:size])))
        elif kind == MF_SYSEX:
            at = e.data & 0xFFFFFF
            out.append((e.ms, "sysex", b"\xF0" + body[at:at + e.len - 1]))
    return out


def track(*events):
    """an MTrk chunk of (delta, bytes) events, with its end"""
    body = b"".join(vlq(d) + b for d, b in events) + b"\x00\xFF\x2F\x00"
    return b"MTrk" + struct.pack(">I", len(body)) + body


def vlq(v):
    out = [v & 0x7F]
    v >>= 7
    while v:
        out.append(0x80 | (v & 0x7F))
        v >>= 7
    return bytes(reversed(out))


def smf(*tracks, division=96, fmt=1):
    return (b"MThd" + struct.pack(">IHHH", 6, fmt, len(tracks), division) +
            b"".join(tracks))


@unittest.skipUnless(shutil.which("gcc"), "needs gcc")
class MidiFileTest(unittest.TestCase):
    def songs(self):
        files = sorted(glob.glob(os.path.join(ROOT, "third_party",
                                              "windows_midi", "*", "*")))
        files = [f for f in files if f.lower().endswith((".mid", ".rmi"))]
        gmcheck = os.path.join(ROOT, "build", "GMCHECK.MID")
        if os.path.exists(gmcheck):
            files.append(gmcheck)
        self.assertGreater(len(files), 20)
        return files

    @needs(WIN_MIDI)
    def test_songs_as_the_reference_reads_them(self):
        for path in self.songs():
            with self.subTest(os.path.basename(path)):
                with open(path, "rb") as f:
                    data = f.read()
                err, song, events = read(data)
                self.assertEqual(err, 0)
                ref = midiref.read_smf(path)
                mine = as_ref(data, events)
                self.assertEqual([(k, b) for _ms, k, b in mine],
                                 [(k, bytes(b)) for _s, k, b in ref])
                worst = max(abs(ms - s * 1000) for (ms, _k, _b), (s, _kk, _bb)
                            in zip(mine, ref))
                self.assertLessEqual(worst, 0.5)
                msgs = [b for _s, k, b in ref if k == "msg"]
                notes = [b for b in msgs if b[0] & 0xF0 == 0x90 and b[2]]
                self.assertEqual((song.msgs, song.notes), (len(msgs),
                                                           len(notes)))
                self.assertEqual(song.ms, mine[-1][0])
                ons = [ms for ms, k, b in mine if k == "msg" and
                       b[0] & 0xF0 == 0x90 and b[2]]
                self.assertEqual((song.first_note_ms, song.last_note_ms),
                                 (ons[0], ons[-1]))
                # the tracks, and each tick's events by track
                order = [(e.tick, e.track) for e in events]
                self.assertEqual(order, sorted(order))
                body = smf_body(data)
                self.assertEqual(song.tracks, struct.unpack(">H",
                                                            body[10:12])[0])

    @needs(WIN_MIDI)
    def test_one_stop(self):
        path = os.path.join(ROOT, "third_party", "windows_midi", "winxp",
                            "202 - One Stop.mid")
        with open(path, "rb") as f:
            err, song, events = read(f.read())
        self.assertEqual(err, 0)
        self.assertEqual((song.format, song.tracks, song.division,
                          song.msgs, song.notes, song.tempos),
                         (1, 17, 192, 12463, 4279, 20))
        self.assertEqual(song.ms, 247411)
        # the tempos are events of their own, for midiStream's MEVT_TEMPO
        tempos = [e for e in events if e.data >> 24 == MF_TEMPO]
        self.assertEqual(len(tempos), 20)
        self.assertEqual(tempos[-1].data & 0xFFFFFF, 0x0B96C6)

    def test_sysex_and_escapes(self):
        gm_on = bytes([0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7])
        data = smf(track((0, b"\xF0\x05" + gm_on[1:]),
                         (0, b"\xF7\x02\xF8\xFA"),
                         (96, b"\x90\x3C\x64"), (96, b"\x3C\x00")))
        err, song, events = read(data)
        self.assertEqual(err, 0)
        self.assertEqual([e.data >> 24 for e in events],
                         [MF_SYSEX, MF_RAW, MF_MSG, MF_MSG])
        self.assertEqual(as_ref(data, events)[0], (0, "sysex", gm_on))
        raw = events[1]
        self.assertEqual(data[raw.data & 0xFFFFFF:][:raw.len], b"\xF8\xFA")
        self.assertEqual((song.sysex, song.msgs, song.notes, song.ms),
                         (2, 2, 1, 1000))
        # running status ends at a sysex: data without a status after it
        bad = smf(track((0, b"\x90\x3C\x64"), (0, b"\xF0\x01\xF7"),
                        (0, b"\x3C\x00")))
        self.assertEqual(read(bad)[0], MF_E_TRACK)

    def test_tempo_and_division(self):
        # 96 ticks a quarter at 120 bpm, then 60 bpm from tick 192
        data = smf(track((0, b"\xFF\x51\x03\x07\xA1\x20"),
                         (192, b"\xFF\x51\x03\x0F\x42\x40"),
                         (96, b"\x90\x3C\x64")))
        err, song, events = read(data)
        self.assertEqual(err, 0)
        self.assertEqual([e.ms for e in events], [0, 1000, 2000])
        self.assertEqual(song.ms, 2000)

    @needs(WIN_MIDI)
    def test_track_ends(self):
        path = os.path.join(ROOT, "third_party", "windows_midi", "winxp",
                            "202 - One Stop.mid")
        with open(path, "rb") as f:
            err, song, events = read(f.read())
        self.assertEqual(err, 0)
        self.assertEqual(list(song.ends[:17]), [
            164883, 165302, 247359, 112399, 195690, 247359, 195852, 246944,
            246723, 247411, 247359, 146315, 152016, 62359, 81088, 118362,
            246778])
        self.assertEqual(song.body, 0)

    def test_errors(self):
        good = smf(track((0, b"\x90\x3C\x64")))
        self.assertEqual(read(b"hello, not a song")[0], MF_E_FORMAT)
        self.assertEqual(read(good[:-30] + b"\xE7\x28")[0], MF_E_FORMAT)
        smpte = bytearray(good)
        smpte[12] = 0xE7
        self.assertEqual(read(bytes(smpte))[0], MF_E_SMPTE)
        # a delta of five bytes, and an event cut off at the track's end
        long_vlq = b"MTrk" + struct.pack(">I", 9) + b"\x81\x81\x81\x81\x01" \
            b"\x90\x3C\x64\x00"
        self.assertEqual(read(smf(long_vlq))[0], MF_E_TRACK)
        cut = b"MTrk" + struct.pack(">I", 3) + b"\x00\x90\x3C"
        self.assertEqual(read(smf(cut))[0], MF_E_TRACK)
        self.assertEqual(read(smf(*[track((0, b"\x90\x3C\x64"))] * 65))[0],
                         MF_E_TRACKS)
        self.assertEqual(read(good, cap=0)[0], MF_E_FULL)
        # RIFF RMID with its data chunk, and without one
        rmid = b"RIFF" + struct.pack("<I", 4 + 8 + len(good)) + b"RMID" + \
            b"data" + struct.pack("<I", len(good)) + good
        self.assertEqual(read(rmid)[0], 0)
        empty = b"RIFF" + struct.pack("<I", 12) + b"RMIDLIST" + \
            struct.pack("<I", 0)
        self.assertEqual(read(empty)[0], MF_E_FORMAT)
        self.assertEqual(library().mf_error(MF_E_SMPTE), b"in SMPTE time")


if __name__ == "__main__":
    unittest.main()
