# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""src/midifile.c, esswchk's reader of a standard MIDI file, built for the
host and checked against tests/midiref.py: every song of
third_party/windows_midi and build/GMCHECK.MID gives the same messages and
sysex at the same times, in the same order, and broken files give their
errors. The copies that esswchk plays to find where a player stops a song
keep the song's messages: the one whose tracks all end at the song's end
changes only the End of Track events, and the one from a beat on starts
with each channel's state there.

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

u16, ul = ctypes.c_ushort, ctypes.c_ulong      # esstypes.h's u16 and u32
MF_MSG, MF_TEMPO, MF_SYSEX, MF_RAW = range(4)
MF_E_FORMAT, MF_E_SMPTE, MF_E_TRACK, MF_E_TRACKS, MF_E_FULL, MF_E_CUT = \
    range(1, 7)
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


class CUT(ctypes.Structure):
    _fields_ = [("tick", ul), ("ms", ul), ("chase", ul), ("first", ul)]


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
        lib.mf_nth_msg.argtypes = [ctypes.POINTER(EVENT), ul, ul, ul]
        lib.mf_nth_msg.restype = ul
        lib.mf_copy_ends.argtypes = [ctypes.c_char_p, ul, ctypes.c_void_p,
                                     ul, ctypes.POINTER(ul)]
        lib.mf_copy_ends.restype = ctypes.c_int
        lib.mf_copy_from.argtypes = [ctypes.c_char_p, ctypes.POINTER(SONG),
                                     ctypes.POINTER(EVENT), ul,
                                     ctypes.c_void_p, ul, ctypes.POINTER(ul),
                                     ctypes.POINTER(CUT)]
        lib.mf_copy_from.restype = ctypes.c_int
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


def copy_ends(data, cap=None):
    """mf_copy_ends on data: (error, the copy); the length counted first"""
    lib = library()
    n = ul()
    err = lib.mf_copy_ends(data, len(data), None, 0, ctypes.byref(n))
    if err:
        return err, b""
    size = n.value if cap is None else cap
    buf = ctypes.create_string_buffer(max(size, 1))
    err = lib.mf_copy_ends(data, len(data), buf, size, ctypes.byref(n))
    return err, buf.raw[:n.value] if not err else b""


def copy_from(data, from_ms):
    """mf_copy_from on data from from_ms: (error, the copy, its start)"""
    lib = library()
    err, song, ev = read(data, array=True)
    assert not err
    n, cut = ul(), CUT()
    err = lib.mf_copy_from(data, ctypes.byref(song), ev, from_ms, None, 0,
                           ctypes.byref(n), ctypes.byref(cut))
    if err:
        return err, b"", cut
    buf = ctypes.create_string_buffer(n.value)
    err = lib.mf_copy_from(data, ctypes.byref(song), ev, from_ms, buf, n.value,
                           ctypes.byref(n), ctypes.byref(cut))
    return err, buf.raw[:n.value], cut


def chunks(data):
    """an SMF's track chunks' data"""
    i = 8 + struct.unpack(">I", data[4:8])[0]
    out = []
    while i + 8 <= len(data):
        n = struct.unpack(">I", data[i + 4:i + 8])[0]
        if data[i:i + 4] == b"MTrk":
            out.append(data[i + 8:i + 8 + n])
        i += 8 + n
    return out


def end_of_track(t):
    """a track's data before its End of Track's delta, and the tick before
    it and its own"""
    i = tick = st = 0
    while i < len(t):
        start = i
        v, i = midiref._vlq(t, i)
        b = t[i]
        if b == 0xFF:
            if t[i + 1] == 0x2F:
                return t[:start], tick, tick + v
            n, i = midiref._vlq(t, i + 2)
            i += n
        elif b in (0xF0, 0xF7):
            n, i = midiref._vlq(t, i + 1)
            i += n
            st = 0
        else:
            if b & 0x80:
                st, i = b, i + 1
            i += 1 if st & 0xE0 == 0xC0 else 2
        tick += v
    raise AssertionError("no End of Track")


def ref_bytes(data):
    """midiref's events of a song in memory"""
    with tempfile.NamedTemporaryFile(suffix=".mid", delete=False) as f:
        f.write(data)
    try:
        return midiref.read_smf(f.name)
    finally:
        os.remove(f.name)


def msg_bytes(data):
    """an mf_event's channel message"""
    st = data & 0xFF
    return bytes([st, data >> 8 & 0xFF, data >> 16 & 0xFF][
        :2 if st & 0xE0 == 0xC0 else 3])


RPN = (6, 38, 96, 97, 98, 99, 100, 101)   # mf_copy_from's rpn()


def state_of(msgs):
    """each channel's program, controllers but the RPNs', pitch bend and
    pressure after msgs"""
    state = {}
    for b in msgs:
        c, k = b[0] & 15, b[0] & 0xF0
        if k == 0xB0 and b[1] < 120 and b[1] not in RPN:
            state[(c, "cc", b[1])] = b[2]
        elif k == 0xC0:
            state[(c, "prog")] = b[1]
        elif k == 0xD0:
            state[(c, "press")] = b[1]
        elif k == 0xE0:
            state[(c, "bend")] = (b[1], b[2])
    return state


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
        # the n-th message's event
        lib = library()
        ev = (EVENT * len(events))(*events)
        msgs = [i for i, e in enumerate(events) if e.data >> 24 == MF_MSG]
        self.assertEqual(lib.mf_nth_msg(ev, len(events), 0, 1), msgs[0])
        self.assertEqual(lib.mf_nth_msg(ev, len(events), 0, 7623), msgs[7622])
        self.assertEqual(events[msgs[7622]].ms, 195690)
        self.assertEqual(lib.mf_nth_msg(ev, len(events), msgs[100] + 1, 1),
                         msgs[101])
        self.assertEqual(lib.mf_nth_msg(ev, len(events), 0, 12464),
                         len(events))
        self.assertEqual(lib.mf_nth_msg(ev, len(events), 0, 0), len(events))

    def test_copy_ends(self):
        """every track ends at the song's last tick, its bytes before the
        End of Track as they were, and the song's messages and times as
        they were, RIFF or not"""
        for path in self.songs():
            with self.subTest(os.path.basename(path)):
                with open(path, "rb") as f:
                    data = f.read()
                err, copy = copy_ends(data)
                self.assertEqual(err, 0)
                body = smf_body(data)
                self.assertEqual(copy[:14], body[:10] + struct.pack(
                    ">H", len(chunks(body))) + body[12:14])
                old, new = chunks(body), chunks(copy)
                self.assertEqual(len(old), len(new))
                ends = [end_of_track(t) for t in old]
                last = max(e[2] for e in ends)
                for (head, before, _tick), t in zip(ends, new):
                    self.assertEqual(t, head + vlq(last - before) +
                                     b"\xFF\x2F\x00")
                self.assertEqual(ref_bytes(copy), ref_bytes(data))
                err, song, _ev = read(copy)
                self.assertEqual(err, 0)
                self.assertEqual(len(set(song.ends[:song.tracks])), 1)
        # too small a buffer, and a file that isn't one
        with open(self.songs()[0], "rb") as f:
            data = f.read()
        self.assertEqual(copy_ends(data, cap=100)[0], MF_E_FULL)
        self.assertEqual(copy_ends(b"hello, not a song")[0], MF_E_FORMAT)
        # a track without an End of Track gets one
        bare = smf(track((0, b"\x90\x3C\x64")),
                   b"MTrk" + struct.pack(">I", 4) + b"\x60\x90\x3E\x64")
        err, copy = copy_ends(bare)
        self.assertEqual(err, 0)
        self.assertEqual(chunks(copy)[1],
                         b"\x60\x90\x3E\x64\x00\xFF\x2F\x00")
        self.assertEqual(chunks(copy)[0], b"\x00\x90\x3C\x64\x60\xFF\x2F\x00")

    def test_copy_from(self):
        """One Stop from 150 s: one track, the tempo and each channel's
        state at its start, then the song's messages from the beat, their
        times the beat's less"""
        path = os.path.join(ROOT, "third_party", "windows_midi", "winxp",
                            "202 - One Stop.mid")
        with open(path, "rb") as f:
            data = f.read()
        err, copy, cut = copy_from(data, 150000)
        self.assertEqual(err, 0)
        self.assertEqual(struct.unpack(">HHH", copy[8:14]), (0, 1, 192))
        self.assertEqual(cut.tick % 192, 0)
        self.assertLess(abs(cut.ms - 150000), 800)
        err, song, events = read(data)
        self.assertEqual(cut.first, min(i for i, e in enumerate(events)
                                        if e.tick >= cut.tick))
        got = [(s, k, bytes(b)) for s, k, b in ref_bytes(copy)]
        self.assertTrue(all(s == 0 and k == "msg"
                            for s, k, _b in got[:cut.chase]))
        chase = [b for _s, _k, b in got[:cut.chase]]
        # the state: each channel's last program, controllers, bend and
        # pressure before the beat, and nothing else at its start
        before = [msg_bytes(e.data) for e in events[:cut.first]
                  if e.data >> 24 == MF_MSG]
        self.assertEqual(state_of(chase), state_of(before))
        self.assertEqual(len(chase), len(state_of(before)) + len(
            [b for b in before if b[0] & 0xF0 == 0xB0 and b[1] in RPN]))
        # programs after their banks, before the other controllers
        for c in range(16):
            mine = [b for b in chase if b[0] & 15 == c]
            kinds = [b[0] & 0xF0 for b in mine]
            if 0xC0 in kinds:
                at = kinds.index(0xC0)
                self.assertTrue(all(b[0] & 0xF0 == 0xB0 and b[1] in (0, 32)
                                    for b in mine[:at]))
        # then the song's own messages from the beat, their times the
        # beat's less, 1 ms off at most
        src = [(e.ms - cut.ms, msg_bytes(e.data)) for e in events[cut.first:]
               if e.data >> 24 == MF_MSG]
        mine = [(s * 1000, b) for s, _k, b in got[cut.chase:]]
        self.assertEqual([b for _t, b in mine], [b for _t, b in src])
        self.assertLessEqual(max(abs(a[0] - b[0]) for a, b in zip(mine, src)),
                             1)
        # past the song's end, nothing to copy
        self.assertEqual(copy_from(data, 300000)[0], MF_E_CUT)

    def test_copy_from_sysex_and_riff(self):
        """a RIFF's sysex before the beat goes at the copy's start, an
        escape too, with the tempo in force there"""
        gm_on = bytes([0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7])
        song = smf(track((0, b"\xFF\x51\x03\x07\xA1\x20"),
                         (0, b"\xF0\x05" + gm_on[1:]),
                         (0, b"\xF7\x02\xF8\xFA"),
                         (0, b"\xB2\x07\x50"), (0, b"\xC2\x05"),
                         (0, b"\xB2\x65\x00"), (0, b"\x64\x00"),
                         (0, b"\x06\x0C"), (0, b"\xE2\x00\x50"),
                         (96, b"\xFF\x51\x03\x0F\x42\x40"),
                         (96, b"\x92\x3C\x64"), (96, b"\x3C\x00")))
        rmid = b"RIFF" + struct.pack("<I", 4 + 8 + len(song)) + b"RMID" + \
            b"data" + struct.pack("<I", len(song)) + song
        err, rsong, _ev = read(rmid)
        self.assertEqual((err, rsong.body), (0, 20))
        err, copy, cut = copy_from(rmid, 1200)
        self.assertEqual(err, 0)
        # the beat at tick 192, 1.5 s in, at 60 bpm there
        self.assertEqual((cut.tick, cut.ms, cut.chase, cut.first),
                         (192, 1500, 6, 10))
        self.assertEqual(copy[22:29], b"\x00\xFF\x51\x03\x0F\x42\x40")
        self.assertEqual(copy[29:37], b"\x00\xF0\x05" + gm_on[1:])
        self.assertEqual(copy[37:42], b"\x00\xF7\x02\xF8\xFA")
        got = [(s, k, bytes(b)) for s, k, b in ref_bytes(copy)]
        self.assertEqual(got, [
            (0, "sysex", gm_on), (0, "msg", b"\xC2\x05"),
            (0, "msg", b"\xB2\x07\x50"), (0, "msg", b"\xE2\x00\x50"),
            (0, "msg", b"\xB2\x65\x00"), (0, "msg", b"\xB2\x64\x00"),
            (0, "msg", b"\xB2\x06\x0C"), (0, "msg", b"\x92\x3C\x64"),
            (1.0, "msg", b"\x92\x3C\x00")])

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
