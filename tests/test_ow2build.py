# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Build every program with Open Watcom v2 (tools/ow2build.sh).

Then check the 16-bit Windows programs essctl.exe, ess3d.exe, esfmrec.exe
and esswchk.exe: expected
Windows version 4.0 (3-D look on Windows 95), a single data segment, one
for each instance (so "essctl /load" can run while the window is open, and
a second ess3d while the first one's display is up), discardable code, the
imports and the resources.

Needs Open Watcom v2 in $OW2.
"""

import os
import struct
import subprocess
import sys
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))

from retools.ne import (NEFile, SEG_DATA, SEG_DISCARDABLE,  # noqa: E402
                        SEG_MOVEABLE, SEG_PRELOAD)

OW2 = os.environ.get("OW2", "")


@unittest.skipUnless(os.path.exists(os.path.join(OW2, "binl64", "wcc")),
                     "needs Open Watcom v2 in $OW2")
class OW2BuildTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        res = subprocess.run([os.path.join(ROOT, "tools", "ow2build.sh"), OW2],
                             capture_output=True, text=True)
        if res.returncode:
            raise AssertionError("ow2build.sh failed:\n" + res.stdout[-3000:] +
                                 res.stderr[-3000:])
        cls.out = os.path.join(ROOT, "out", "ow2")
        cls.ne = cls.load("essctl.exe")
        cls.ne3d = cls.load("ess3d.exe")
        cls.nerec = cls.load("esfmrec.exe")
        cls.newchk = cls.load("esswchk.exe")

    @classmethod
    def load(cls, name):
        with open(os.path.join(cls.out, name), "rb") as f:
            return NEFile(f.read())

    def check_windows_program(self, ne, module, imports, exports):
        self.assertEqual(ne.module_name, module)
        self.assertEqual(ne.target_os, 2)
        self.assertEqual(ne.expected_version, (4, 0))
        self.assertEqual(ne.flags & 3, 2)  # MULTIPLEDATA: one per instance
        data = [s for s in ne.segments if s.is_data]
        self.assertEqual(len(data), 1)
        self.assertEqual(data[0].index, ne.autodata)
        self.assertFalse(data[0].flags & SEG_DISCARDABLE)
        for s in ne.segments:
            if not s.flags & SEG_DATA:
                self.assertTrue(s.flags & SEG_DISCARDABLE, s)
        for mod in imports:
            self.assertIn(mod, ne.modules)
        exported = {name for name, _ in ne.resident[1:]}
        self.assertEqual(exported, exports)

    @staticmethod
    def resource_kinds(ne):
        kinds = {}
        for r in ne.resources:
            kinds.setdefault(r.type, set()).add(r.id)
        return kinds

    def test_all_programs(self):
        for name in ("essreg.exe", "esfmpat.exe", "1869opl3.com",
                     "essctl.exe", "ess3d.exe", "esfmrec.exe", "nestamp.exe",
                     "sb16test.exe", "essprobe.exe", "esswchk.exe"):
            self.assertTrue(os.path.exists(os.path.join(self.out, name)), name)

    def test_windows_program(self):
        self.check_windows_program(
            self.ne, "ESSCTL",
            ("KERNEL", "USER", "GDI", "COMMDLG", "TOOLHELP", "MMSYSTEM"),
            {"MAIN_DLG_PROC", "BIT_DLG_PROC"})

    def test_resources(self):
        kinds = self.resource_kinds(self.ne)
        self.assertIn("ESSCTL", kinds[14])             # icon group
        self.assertIn("ESSCTL", kinds[4])              # menu
        self.assertEqual(kinds[5], {"ESSCTL", "BITEDIT"})  # dialogs
        self.assertIn("ESSCTL", kinds[9])              # accelerators
        self.assertIn(1, kinds[16])                    # version

    def test_ess3d(self):
        # the window procedures of the display, the tray icon, its panel
        # (drawn by ess3dpw.c, no dialog) and the measurement, which plays
        # and records through MMSYSTEM
        self.check_windows_program(self.ne3d, "ESS3D",
                                   ("KERNEL", "USER", "GDI", "MMSYSTEM"),
                                   {"OSD_PROC", "TRAY_PROC", "PW_PROC",
                                    "MEASURE_PROC"})
        kinds = self.resource_kinds(self.ne3d)
        self.assertEqual(set(kinds), {3, 5, 14, 16})  # icons, dialog, version
        # the program's icon, the tray's on and off, and the limit's steps
        self.assertEqual(kinds[14], {"ESS3D", "ICON_ON", "ICON_OFF"} |
                         {"ICON_LIM%d" % i for i in range(1, 6)})
        self.assertEqual(kinds[5], {"MEASURE"})
        self.assertIn(1, kinds[16])

    def test_ess3ddd(self):
        """ESS3DDD.DLL, the panel's 32-bit helper: a Win32 DLL for Windows
        4.0, its seven exports by name, and only KERNEL32, USER32 and
        WINMM to load it, so that it loads without DirectX too"""
        with open(os.path.join(self.out, "ess3ddd.dll"), "rb") as f:
            pe = f.read()
        at = struct.unpack_from("<I", pe, 0x3C)[0]
        self.assertEqual(pe[at:at + 4], b"PE\0\0")
        machine, nsec, _t, _p, _n, optsize, chars = struct.unpack_from(
            "<HHIIIHH", pe, at + 4)
        self.assertEqual(machine, 0x14C)                 # i386
        self.assertTrue(chars & 0x2000)                  # a DLL
        opt = at + 24
        self.assertEqual(struct.unpack_from("<H", pe, opt)[0], 0x10B)
        self.assertEqual(struct.unpack_from("<HH", pe, opt + 48), (4, 0))
        sections = [struct.unpack_from("<8sIIII", pe, opt + optsize + 40 * i)
                    for i in range(nsec)]

        def at_rva(rva):
            for _name, vsize, va, rsize, raw in sections:
                if va <= rva < va + max(vsize, rsize):
                    return raw + rva - va
            raise AssertionError("RVA %X outside the sections" % rva)

        def name(rva):
            p = at_rva(rva)
            return pe[p:pe.index(b"\0", p)].decode()

        exp_rva = struct.unpack_from("<I", pe, opt + 96)[0]
        e = at_rva(exp_rva)
        count, names_rva = struct.unpack_from("<I", pe, e + 24)[0], \
            struct.unpack_from("<I", pe, e + 32)[0]
        exports = {name(struct.unpack_from("<I", pe, at_rva(names_rva) +
                                           4 * i)[0]) for i in range(count)}
        self.assertEqual(exports, {"E3dOpen", "E3dDepth", "E3dColors",
                                   "E3dBlit", "E3dClose", "E3dTick",
                                   "E3dAck", "E3dTimes", "E3dWhere"})
        imp = at_rva(struct.unpack_from("<I", pe, opt + 104)[0])
        dlls = set()
        while True:
            dll_rva = struct.unpack_from("<I", pe, imp + 12)[0]
            if not dll_rva:
                break
            dlls.add(name(dll_rva).upper())
            imp += 20
        self.assertEqual(dlls, {"KERNEL32.DLL", "USER32.DLL", "WINMM.DLL"})

    def test_ess3dtk(self):
        """ESS3DTK.DLL, the panel's 16-bit tick: MMSYSTEM calls its timer's
        callback at interrupt time, so its code and data are fixed and
        loaded at once, never moved or discarded"""
        ne = self.load("ess3dtk.dll")
        self.assertEqual(ne.module_name, "ESS3DTK")
        self.assertEqual(ne.expected_version, (4, 0))
        for mod in ("KERNEL", "USER", "MMSYSTEM"):
            self.assertIn(mod, ne.modules)
        self.assertEqual({name for name, _ in ne.resident[1:]},
                         {"TK_TICK", "TK_START", "TK_STOP", "TK_ACK", "WEP"})
        for seg in ne.segments:
            self.assertFalse(seg.flags & SEG_MOVEABLE, seg)
            self.assertFalse(seg.flags & SEG_DISCARDABLE, seg)
            self.assertTrue(seg.flags & SEG_PRELOAD, seg)

    def test_esfmrec(self):
        # its window, and ESS's wave input through MMSYSTEM
        self.check_windows_program(self.nerec, "ESFMREC",
                                   ("KERNEL", "USER", "MMSYSTEM"),
                                   {"REC_PROC"})
        kinds = self.resource_kinds(self.nerec)
        self.assertEqual(set(kinds), {3, 5, 14, 16})   # icon, dialog, version
        self.assertEqual(kinds[5], {"ESFMREC"})
        self.assertEqual(kinds[14], {"ESFMREC"})

    def test_esswchk(self):
        # its window, the wave and MIDI devices through MMSYSTEM, and the
        # drivers' data through TOOLHELP
        self.check_windows_program(self.newchk, "ESSWCHK",
                                   ("KERNEL", "USER", "MMSYSTEM",
                                    "TOOLHELP"),
                                   {"WCHK_PROC"})
        kinds = self.resource_kinds(self.newchk)
        self.assertEqual(set(kinds), {3, 5, 14, 16})   # icon, dialog, version
        self.assertEqual(kinds[5], {"ESSWCHK"})
        self.assertEqual(kinds[14], {"ESSWCHK"})


if __name__ == "__main__":
    unittest.main()
