# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Run ess3d's MMX kernels (src/win/s3dmmx.asm) in a 16-bit CPU emulator
against the C kernels of src/s3dstrm.c, and the host's MMX kernels (GCC's
intrinsics) against them too.

The assembly is built as a flat binary (-DBIN) and each routine called as
Watcom's large model calls it: far pointers and a far return, the caller
popping the arguments. Every result must be the C kernel's, bit for bit,
on random samples, extremes and edge cases, and every register the
routines keep must come back as it went in, upper halves included.

Needs nasm, gcc and unicorn.
"""

import ctypes
import os
import random
import shutil
import struct
import subprocess
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

try:
    from unicorn import Uc, UC_ARCH_X86, UC_MODE_16, UC_HOOK_INTR
    from unicorn import x86_const as X
    HAVE_UNICORN = True
except ImportError:
    HAVE_UNICORN = False

CODE_SEG = 0x1000
SEGS = (0x2000, 0x3000, 0x4000)     # the buffers the pointers name
STACK_SEG, STACK_TOP = 0x9000, 0xFFF0
RET_SEG, RET_OFF = 0x0000, 0x0500   # an INT 3 to come back to
SIDE = 88

KEPT = ("EBX", "ECX", "ESI", "EDI", "EBP", "DS", "SS")
NAMES = ("cpu", "convert", "measure", "decay", "plot", "shade")


class Sums(ctypes.Structure):
    _fields_ = [("ll", ctypes.c_long), ("rr", ctypes.c_long),
                ("lr", ctypes.c_long), ("l", ctypes.c_long),
                ("r", ctypes.c_long), ("pl", ctypes.c_ushort),
                ("pr", ctypes.c_ushort)]

    def tup(self):
        return (self.ll, self.rr, self.lr, self.l, self.r, self.pl, self.pr)


def build_lib(tmp):
    so = os.path.join(tmp, "libs3dstrm.so")
    subprocess.run(["gcc", "-std=gnu99", "-O2", "-shared", "-fPIC",
                    "-DESS_HOST", "-I" + os.path.join(ROOT, "src"), "-o", so,
                    os.path.join(ROOT, "src", "s3dstrm.c")], check=True)
    lib = ctypes.CDLL(so)
    vp, u, s16, u8 = (ctypes.c_void_p, ctypes.c_uint, ctypes.c_short,
                      ctypes.c_ubyte)
    lib.s3ds_convert.argtypes = [vp, vp, u, s16, s16]
    lib.s3ds_measure.argtypes = [vp, u, ctypes.POINTER(Sums)]
    lib.s3ds_decay.argtypes = [vp, u, u8]
    lib.s3ds_plot.argtypes = [vp, vp, u, s16, u8]
    lib.s3ds_shade.argtypes = [vp, vp, u, u8]
    lib.s3ds_use_mmx.argtypes = [ctypes.c_int]
    return lib


def samples(rng, n, kind):
    if kind == "edges":
        pool = [-32768, -32767, -1, 0, 1, 32766, 32767, -16, 15, -17]
        return [rng.choice(pool) for _ in range(2 * n)]
    if kind == "quiet":
        return [rng.randint(-40, 40) for _ in range(2 * n)]
    return [rng.randint(-32768, 32767) for _ in range(2 * n)]


class Host:
    """the C kernels, or the host's MMX ones, through ctypes"""

    def __init__(self, lib, mmx):
        self.lib, self.mmx = lib, mmx

    def use(self):
        self.lib.s3ds_use_mmx(1 if self.mmx else 0)

    def convert(self, raw, n, dcl, dcr):
        self.use()
        out = (ctypes.c_short * (2 * n + 1))()
        self.lib.s3ds_convert(out, bytes(raw), n, dcl, dcr)
        return list(out[:2 * n])

    def measure(self, x, n):
        self.use()
        s = Sums()
        self.lib.s3ds_measure((ctypes.c_short * len(x or [0]))(*x), n,
                              ctypes.byref(s))
        return s.tup()

    def decay(self, buf, amount):
        self.use()
        b = (ctypes.c_ubyte * len(buf)).from_buffer_copy(bytes(buf))
        self.lib.s3ds_decay(b, len(buf), amount)
        return bytes(b)

    def plot(self, phos, x, n, k, inc):
        self.use()
        b = (ctypes.c_ubyte * len(phos)).from_buffer_copy(bytes(phos))
        self.lib.s3ds_plot(b, (ctypes.c_short * len(x or [0]))(*x), n, k,
                           inc)
        return bytes(b)

    def shade(self, row, src, base):
        self.use()
        b = (ctypes.c_ubyte * len(row)).from_buffer_copy(bytes(row))
        self.lib.s3ds_shade(b, bytes(src), len(row), base)
        return bytes(b)


class Emu:
    """s3dmmx.asm's routines in a 16-bit CPU emulator"""

    def __init__(self, binary):
        self.uc = Uc(UC_ARCH_X86, UC_MODE_16)
        self.uc.mem_map(0, 0x100000)
        self.uc.mem_write(CODE_SEG * 16, binary)
        self.uc.mem_write(RET_SEG * 16 + RET_OFF, b"\xCC")
        self.entry = dict(zip(NAMES, struct.unpack_from("<6H", binary)))
        self.uc.hook_add(UC_HOOK_INTR, lambda uc, n, _u: uc.emu_stop())

    def put(self, i, data):
        self.uc.mem_write(SEGS[i] * 16, bytes(data))

    def get(self, i, n):
        return bytes(self.uc.mem_read(SEGS[i] * 16, n))

    def call(self, name, args):
        """args: ("far", seg index) or ("word", value), left to right"""
        uc = self.uc
        words = []
        for kind, v in args:
            if kind == "far":
                words += [0, SEGS[v]]
            else:
                words.append(v & 0xFFFF)
        # the far return, then the arguments, as the caller left them
        words = [RET_OFF, RET_SEG] + words
        sp = STACK_TOP - 2 * len(words)
        uc.mem_write(STACK_SEG * 16 + sp,
                     struct.pack("<%dH" % len(words), *words))
        # the registers the routines keep, with odd upper halves
        kept = {"EBX": 0xA5A51234, "ECX": 0x5A5A5678, "ESI": 0x13579BDF,
                "EDI": 0x2468ACE0, "EBP": 0x7E7E0000, "DS": 0x5000,
                "SS": STACK_SEG}
        for name_, v in kept.items():
            uc.reg_write(getattr(X, "UC_X86_REG_" + name_), v)
        uc.reg_write(X.UC_X86_REG_SP, sp)
        uc.reg_write(X.UC_X86_REG_ES, 0x6000)
        uc.reg_write(X.UC_X86_REG_CS, CODE_SEG)
        uc.emu_start(CODE_SEG * 16 + self.entry[name], 0, count=2000000)
        assert uc.reg_read(X.UC_X86_REG_CS) == RET_SEG
        assert uc.reg_read(X.UC_X86_REG_IP) == RET_OFF + 1
        lost = [r for r in KEPT
                if uc.reg_read(getattr(X, "UC_X86_REG_" + r)) != kept[r]]
        assert not lost, "%s lost %s" % (name, lost)
        assert uc.reg_read(X.UC_X86_REG_SP) == sp + 4, "stack off"
        return uc.reg_read(X.UC_X86_REG_AX)


@unittest.skipUnless(HAVE_UNICORN and shutil.which("nasm") and
                     shutil.which("gcc"), "needs unicorn, nasm and gcc")
class MmxTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.TemporaryDirectory()
        out = os.path.join(cls.tmp.name, "s3dmmx.bin")
        subprocess.run(["nasm", "-f", "bin", "-DBIN", "-o", out,
                        os.path.join(ROOT, "src", "win", "s3dmmx.asm")],
                       check=True)
        with open(out, "rb") as f:
            cls.emu = Emu(f.read())
        lib = build_lib(cls.tmp.name)
        cls.c = Host(lib, False)
        cls.gcc = Host(lib, True)
        cls.rng = random.Random(1869)

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    # the 16-bit routines with the C kernels' arguments

    def asm_convert(self, raw, n, dcl, dcr):
        self.emu.put(1, raw)
        self.emu.put(0, b"\x55" * (4 * n + 8))
        self.emu.call("convert", [("far", 0), ("far", 1), ("word", n),
                                  ("word", dcl), ("word", dcr)])
        got = self.emu.get(0, 4 * n + 8)
        self.assertEqual(got[4 * n:], b"\x55" * 8, "wrote past the end")
        return list(struct.unpack("<%dh" % (2 * n), got[:4 * n]))

    def asm_measure(self, x, n):
        self.emu.put(0, struct.pack("<%dh" % len(x), *x))
        self.emu.put(1, b"\x55" * 28)
        self.emu.call("measure", [("far", 0), ("word", n), ("far", 1)])
        got = self.emu.get(1, 28)
        self.assertEqual(got[24:], b"\x55" * 4, "wrote past the sums")
        return struct.unpack("<5i2H", got[:24])

    def asm_decay(self, buf, amount):
        self.emu.put(0, bytes(buf) + b"\x55" * 8)
        self.emu.call("decay", [("far", 0), ("word", len(buf)),
                                ("word", amount)])
        got = self.emu.get(0, len(buf) + 8)
        self.assertEqual(got[len(buf):], b"\x55" * 8)
        return got[:len(buf)]

    def asm_plot(self, phos, x, n, k, inc):
        self.emu.put(0, bytes(phos))
        self.emu.put(1, struct.pack("<%dh" % len(x), *x) if x else b"")
        self.emu.call("plot", [("far", 0), ("far", 1), ("word", n),
                               ("word", k), ("word", inc)])
        return self.emu.get(0, len(phos))

    def asm_shade(self, row, src, base):
        self.emu.put(0, bytes(row) + b"\x55" * 8)
        self.emu.put(1, bytes(src))
        self.emu.call("shade", [("far", 0), ("far", 1), ("word", len(row)),
                                ("word", base)])
        got = self.emu.get(0, len(row) + 8)
        self.assertEqual(got[len(row):], b"\x55" * 8)
        return got[:len(row)]

    def test_cpu(self):
        self.assertEqual(self.emu.call("cpu", []), 1)

    def test_convert(self):
        rng = self.rng
        for n in (0, 2, 4, 30, 256):
            for dc in ((182, -586), (0, 0), (32767, -32768), (-5, 9)):
                raw = bytes(rng.randrange(256) for _ in range(4 * n))
                want = self.c.convert(raw, n, *dc)
                self.assertEqual(self.asm_convert(raw, n, *dc), want)
                self.assertEqual(self.gcc.convert(raw, n, *dc), want)

    def test_measure(self):
        rng = self.rng
        for n in (0, 2, 6, 64, 256):
            for kind in ("random", "edges", "quiet"):
                x = samples(rng, n, kind)
                want = self.c.measure(x, n)
                self.assertEqual(self.asm_measure(x, n), want, (n, kind))
                self.assertEqual(self.gcc.measure(x, n), want, (n, kind))
        # full scale throughout: the sums at their largest
        for v in (-32768, 32767):
            x = [v] * 512
            want = self.c.measure(x, 256)
            self.assertEqual(self.asm_measure(x, 256), want)
            self.assertEqual(want[0], 256 * (v >> 4) ** 2)

    def test_decay(self):
        rng = self.rng
        for amount in (0, 1, 32, 200, 255):
            buf = bytes(rng.randrange(256) for _ in range(SIDE * SIDE))
            want = self.c.decay(buf, amount)
            self.assertEqual(self.asm_decay(buf, amount), want)
            self.assertEqual(self.gcc.decay(buf, amount), want)

    def test_plot(self):
        rng = self.rng
        for k in (44, 101, 704, 32767):
            for inc in (1, 64, 255):
                for kind in ("random", "edges", "quiet"):
                    n = rng.choice((2, 4, 100, 256))
                    x = samples(rng, n, kind)
                    phos = bytes(rng.choice((0, 0, 50, 200, 255))
                                 for _ in range(SIDE * SIDE))
                    want = self.c.plot(phos, x, n, k, inc)
                    self.assertEqual(self.asm_plot(phos, x, n, k, inc), want,
                                     (k, inc, kind))
                    self.assertEqual(self.gcc.plot(phos, x, n, k, inc), want)

    def test_plot_places(self):
        # where a full-scale left, right, mid and side land: the shift is
        # the floor, so the right half reaches 87 and the left 0
        cases = {(32767, 0): (22, 22), (0, 32767): (65, 22),
                 (32767, 32767): (44, 0), (-32768, 32767): (87, 44),
                 (0, 0): (44, 44)}
        for (l, r), (x, y) in cases.items():
            phos = self.c.plot(bytes(SIDE * SIDE), [l, r, 0, 0], 2, 44, 64)
            lit = [i for i, v in enumerate(phos) if v]
            expect = [] if x >= SIDE else [y * SIDE + x]
            self.assertEqual([i for i in lit if i != 44 * SIDE + 44],
                             [i for i in expect if i != 44 * SIDE + 44],
                             (l, r))

    def test_shade(self):
        rng = self.rng
        for base in (40, 0, 200, 255):
            row = bytes(rng.randrange(256) for _ in range(SIDE))
            src = bytes(rng.choice((0, 0, 1, 31, 32, 128, 255))
                        for _ in range(SIDE))
            want = self.c.shade(row, src, base)
            self.assertEqual(self.asm_shade(row, src, base), want)
            self.assertEqual(self.gcc.shade(row, src, base), want)


if __name__ == "__main__":
    unittest.main()
