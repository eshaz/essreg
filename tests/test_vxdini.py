# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""The SYSTEM.INI settings of the rebuilt ES1869.VXD, in a CPU emulator:
how they're read (once, at Sys_Dynamic_Device_Init, only while Windows
starts), what each one turns off, and that with all of them at ESS's
setting the extended driver makes the port accesses of ESS's own.

usage: python3 -m unittest tests.test_vxdini   (needs nasm and unicorn)
"""

import os
import sys
import unittest

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from test_vxdext import HAVE_UNICORN, VxDBuilds, have_nasm  # noqa: E402
import sbgame  # noqa: E402
import test_vxddos  # noqa: E402
from test_vxddos import adlib, note, opl3  # noqa: E402

WINDOWS = test_vxddos.DosMixerTest.WINDOWS

if HAVE_UNICORN:
    from vxdemu import (VM_SYS, VM_DOS, VM_DOS2, ADI_FM_OWNER,  # noqa: E402
                        ADI_DSP_OWNER, ADI_MPU_OWNER, ADI, ADI_DMA1, ADI_DMA2,
                        DMA1, DMA2, STACK, SVC_VDMAD_GET_PHYS_COUNT, DEVNODE)
    from unicorn.x86_const import UC_X86_REG_ESP  # noqa: E402
    from sbfronts import VxDCard, play16  # noqa: E402

VXD, DRV = "ES1869.VXD", "ES1869.DRV"
KEYS = {                            # key: its bit in ESSREG_Opts
    (VXD, "RegisterAPI"): 0x0001,
    (VXD, "VirtualFM"): 0x0002,
    (VXD, "DosTakesFM"): 0x0004,
    (VXD, "DosKeepsFM"): 0x0008,
    (VXD, "DosFMAudible"): 0x0010,
    (VXD, "DosMixerRestore"): 0x0020,
    (VXD, "ResetDosFM"): 0x0040,
    (VXD, "RecordTakesDSP"): 0x0080,
    (VXD, "DosFMDelay"): 0x0800,
    (DRV, "Audio2Oversampling"): 0x0100,
    (DRV, "Audio2Filter"): 0x0200,
    (DRV, "Audio1Filter"): 0x0400,
    (VXD, "DirectSoundLock"): 0x1000,
    (VXD, "DrqLatch"): 0x2000,
    (VXD, "SoundBlaster16"): 0x4000,
}
DEFAULT, READ = 0x48FF, 0x8000
# the keys without a bit: the Sound Blaster 16's channel and Audio 2,
# ESS's looks at a DMA count, ESFMOPL3.DRV, and the reset at Windows'
# release
OTHER = ((VXD, "SoundBlaster16DMA"), (VXD, "SoundBlaster16Audio2"),
         (VXD, "DmaCountTwice"), (VXD, "Opl3Driver"), (VXD, "QuietRelease"))
# every change off: ESS's driver
ESS = {key: "0" for key in KEYS}
ESS.update({(DRV, "Audio2Oversampling"): "1", (DRV, "Audio2Filter"): "1",
            (DRV, "Audio1Filter"): "1", (VXD, "SoundBlaster16Audio2"): "0",
            (VXD, "DmaCountTwice"): "0", (VXD, "Opl3Driver"): "0",
            (VXD, "QuietRelease"): "0"})
WIN_AUDIO = 0x220


def ds_count(m, handle):
    """DirectSound's look at a channel's count (L5_326E, cdecl)"""
    m.emu.write32(STACK - 0x100 + 4, handle)
    return m.emu.run(m.syms["L5_326E"], {})["EAX"] & 0xFFFF


def dos_mixer(m, vm=None):
    """a DOS game that knows the chip (E7h) sets up the mixer its way, with
    the chip's own registers (test_vxddos)"""
    m.outb(vm or VM_DOS, 0x22C, 0xE7)
    m.inb(vm or VM_DOS, 0x22A)
    m.inb(vm or VM_DOS, 0x22A)
    for reg in WINDOWS:
        m.outb(vm or VM_DOS, 0x224, reg)
        m.outb(vm or VM_DOS, 0x225, 0x00 if reg != 0x0E else 0x02)


@unittest.skipUnless(HAVE_UNICORN and have_nasm(), "needs nasm and unicorn")
class ReadTest(VxDBuilds, unittest.TestCase):
    def test_constants_match(self):
        m = self.machine()
        names = ("OPT_API", "OPT_VFM", "OPT_TAKES_FM", "OPT_KEEPS_FM",
                 "OPT_FM_AUDIBLE", "OPT_DOS_MIXER", "OPT_RESET_FM",
                 "OPT_REC_TAKES", "OPT_FM_TIMED", "OPT_A2_4X",
                 "OPT_A2_FILTER", "OPT_A1_FILTER", "OPT_DS_LOCK",
                 "OPT_DRQ_LATCH", "OPT_SB16")
        self.assertEqual([m.syms[n] for n in names], list(KEYS.values()))
        self.assertEqual(m.syms["OPT_READ"], READ)

    def test_defaults(self):
        m = self.machine()
        self.assertEqual(m.opts(), DEFAULT)     # before the init, too
        self.assertTrue(m.start({}))
        self.assertEqual(m.opts(), DEFAULT | READ)

    def test_each_key(self):
        for key, bit in KEYS.items():
            with self.subTest(key=key[1]):
                m = self.machine()
                m.start({key: "0"})
                self.assertEqual(m.opts(), (DEFAULT & ~bit) | READ)
                m = self.machine()
                m.start({key: "1"})
                self.assertEqual(m.opts(), DEFAULT | bit | READ)

    def test_values_read_as_the_16_bit_drivers_read_them(self):
        # GetPrivateProfileInt: the leading digits, 0 without any
        for value, on in (("1", True), (" 1", True), ("2", True),
                          ("10", True), ("0", False), ("00", False),
                          ("", False), ("yes", False), ("on", False),
                          ("1 ; ESS's", True)):
            with self.subTest(value=value):
                m = self.machine()
                m.start({(VXD, "VirtualFM"): value})
                self.assertEqual(bool(m.opts() & 0x0002), on)

    def test_sections_and_keys_in_any_case(self):
        m = self.machine()
        m.start({("es1869.vxd", "virtualfm"): "0",
                 ("Es1869.Drv", "AUDIO2FILTER"): "1"})
        self.assertEqual(m.opts(), (DEFAULT & ~0x0002) | 0x0200 | READ)

    def test_other_sections_ignored(self):
        m = self.machine()
        m.start({("386Enh", "VirtualFM"): "0", (DRV, "VirtualFM"): "0",
                 ("ESFM.DRV", "VirtualFM"): "0"})
        self.assertEqual(m.opts(), DEFAULT | READ)

    def test_loaded_after_windows_started(self):
        # VMM's profile services are gone: the defaults, and essctl sees
        # that SYSTEM.INI wasn't read (the emulator fails the call)
        m = self.machine()
        self.assertTrue(m.start({(VXD, "VirtualFM"): "0"}, 0x40000000))
        self.assertEqual(m.opts(), DEFAULT)
        m = self.machine()
        self.assertTrue(m.start({(VXD, "RegisterAPI"): "0"}, 0x50000000))
        _out, cf = m.api(VM_SYS, 0x0400)
        self.assertFalse(cf)

    def test_read_once(self):
        m = self.machine()
        m.start({(VXD, "VirtualFM"): "0"})
        calls = m.emu.services.count(0x000100B3)
        self.assertEqual(calls, len(KEYS) + len(OTHER))
        m.emu.ini = {}                          # changed while Windows runs
        opl3(m, VM_DOS)
        m.api(VM_SYS, 0x0400)
        m.api(VM_SYS, 0x0002, EBX=1, EAX=WIN_AUDIO)
        self.assertEqual(m.emu.services.count(0x000100B3), calls)
        self.assertEqual(m.opts(), (DEFAULT & ~0x0002) | READ)

    def test_info_reports_the_settings(self):
        m = self.machine()
        m.start({})
        out, cf = m.api(VM_SYS, 0x0400)
        self.assertFalse(cf)
        self.assertEqual(out["EAX"] & 0xFFFF, 0x0131)
        # DrqLatch and the DirectSound lock are off
        self.assertEqual(out["EBX"] & 0xFFFF, 0x9FFF)
        self.assertEqual(out["ECX"] & 0xFFFF, DEFAULT | READ)
        m = self.machine()
        m.start({(VXD, "VirtualFM"): "0", (VXD, "DosMixerRestore"): "0",
                 (VXD, "RecordTakesDSP"): "0",
                 (DRV, "Audio2Filter"): "1", (DRV, "Audio1Filter"): "1"})
        out, cf = m.api(VM_SYS, 0x0400)
        self.assertEqual(out["EBX"] & 0xFFFF, 0x9FFF & ~0x0D80)
        self.assertEqual(out["ECX"] & 0xFFFF, 0x405D | 0x0E00 | READ)
        m = self.machine()
        m.start({(VXD, "DrqLatch"): "1", (VXD, "DirectSoundLock"): "1"})
        out, cf = m.api(VM_SYS, 0x0400)
        self.assertEqual(out["EBX"] & 0xFFFF, 0xFFFF)
        self.assertEqual(out["ECX"] & 0xFFFF, DEFAULT | 0x3000 | READ)
        m = self.machine()
        m.start({(VXD, "SoundBlaster16"): "0"})
        out, cf = m.api(VM_SYS, 0x0400)
        self.assertEqual(out["EBX"] & 0xFFFF, 0x1FFF)
        self.assertEqual(out["ECX"] & 0xFFFF, (DEFAULT & ~0x4000) | READ)


@unittest.skipUnless(HAVE_UNICORN and have_nasm(), "needs nasm and unicorn")
class EachSettingTest(VxDBuilds, unittest.TestCase):
    """each setting at 0 gives back what ESS's driver does there"""

    def machine_with(self, ini):
        m = self.machine()
        m.start(ini)
        return m

    def test_register_api(self):
        m = self.machine_with({(VXD, "RegisterAPI"): "0"})
        for fn in (0x0400, 0x0401, 0x040C):
            out, cf = m.api(VM_SYS, fn, EAX=0x1234, EBX=0x52)
            self.assertTrue(cf, hex(fn))
            self.assertEqual(out["EAX"] & 0xFFFF, 0x1234)   # untouched
        out, cf = m.api(VM_SYS, 0x0000)         # ESS's functions stay
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (False, 0x0404))
        _out, cf = m.api(VM_SYS, 0x0002, EBX=1, EAX=WIN_AUDIO)
        self.assertFalse(cf)

    def test_virtual_fm(self):
        m = self.machine_with({(VXD, "VirtualFM"): "0"})
        note(m, VM_DOS2)
        self.assertFalse(adlib(m, VM_DOS))      # FFh, as ESS's
        self.assertTrue(m.emu.messages)         # and its "in use" message
        self.assertEqual(m.vfm(VM_DOS), 0)
        self.assertEqual(m.emu.heap, {})
        # a free chip is taken as with ESS's driver
        m = self.machine_with({(VXD, "VirtualFM"): "0"})
        self.assertTrue(opl3(m, VM_DOS))
        self.assertEqual(m.adi32(ADI_FM_OWNER), VM_DOS)

    def test_dos_takes_fm(self):
        m = self.machine_with({(VXD, "DosTakesFM"): "0"})
        m.inb(VM_SYS, 0x220)                    # a Windows program reads it
        self.assertFalse(m.adi8(0xEC) & 0x02)
        writes = list(m.hw.fm.writes)
        self.assertTrue(opl3(m, VM_DOS))        # virtual: Windows keeps it
        self.assertEqual(m.adi32(ADI_FM_OWNER), VM_SYS)
        self.assertEqual(m.hw.fm.writes, writes)

    def test_dos_keeps_fm(self):
        m = self.machine_with({(VXD, "DosKeepsFM"): "0"})
        m.opl(VM_DOS, 0x20, 0x21)
        resets = m.hw.fm_resets
        m.program_end(VM_DOS)
        m.opl(VM_DOS, 0x40, 0x10)               # reset under it, as ESS's
        self.assertEqual(m.hw.fm_resets, resets + 1)
        self.assertEqual(m.hw.fm.emu[0][0x20], 0x00)

    def test_dos_fm_audible(self):
        m = self.machine_with({(VXD, "DosFMAudible"): "0"})
        m.inb(VM_DOS, 0x388)
        self.assertEqual(m.adi32(ADI_FM_OWNER), VM_DOS)
        self.assertEqual((m.hw.mixer[0x7F], m.hw.mixer[0x36]), (0x01, 0x00))
        m.program_end(VM_DOS)
        self.assertEqual((m.hw.mixer[0x7F], m.hw.mixer[0x36]), (0x01, 0x00))

    def test_dos_mixer_restore(self):
        stock = self.machine(False)
        m = self.machine_with({(VXD, "DosMixerRestore"): "0",
                               (VXD, "SoundBlaster16"): "0",
                               (DRV, "Audio2Oversampling"): "1",
                               (DRV, "Audio2Filter"): "1"})
        for x in (stock, m):
            for reg, v in WINDOWS.items():
                x.hw.mixer[reg] = v
            dos_mixer(x)
            x.program_end(VM_DOS)
        self.assertEqual(m.hw.mixer, stock.hw.mixer)
        self.assertEqual(m.hw.mixer[0x50], 0x00)    # the game's 3-D stays
        self.assertFalse(m.adi8(0xEC) & 0x01)

    def test_sound_blaster_16(self):
        # off: the chip answers a DOS program itself, through untrapped
        # ports, as with ESS's driver; on: the front answers the version,
        # and the mixer is the CT1745's, whose Sound Blaster Pro registers
        # read back as on a Sound Blaster 16
        def program(m, mixer=dos_mixer):
            m.outb(VM_DOS, 0x226, 1)
            m.outb(VM_DOS, 0x226, 0)
            m.inb(VM_DOS, 0x22A)
            m.outb(VM_DOS, 0x22C, 0xE1)
            version = (m.inb(VM_DOS, 0x22A), m.inb(VM_DOS, 0x22A))
            n = len(m.hw.log)
            mixer(m)
            for b in (0xD1, 0x40, 0xD2, 0x48, 0xFF, 0x03, 0x1C):
                m.outb(VM_DOS, 0x22C, b)
            m.inb(VM_DOS, 0x22E)
            return version, m.hw.log[n:]

        def pro_mixer(m):
            """a Sound Blaster Pro program's mixer: its registers, written
            and read back"""
            reads = []
            for reg in (0x04, 0x0A, 0x0C, 0x0E, 0x22, 0x26, 0x28, 0x2E):
                m.outb(VM_DOS, 0x224, reg)
                m.outb(VM_DOS, 0x225, 0x11 if reg != 0x0E else 0x02)
                reads.append(m.inb(VM_DOS, 0x225))
            m.reads = reads
        stock = self.machine(False)
        off = self.machine_with({(VXD, "SoundBlaster16"): "0"})
        self.assertEqual(program(stock), program(off))
        self.assertEqual(program(off)[0], (0x03, 0x01))
        self.assertIn((VM_DOS, 0x22C), off.emu.trap_off)
        on = self.machine_with({})
        version, _log = program(on, pro_mixer)
        self.assertEqual(version, (0x04, 0x05))
        self.assertNotIn((VM_DOS, 0x22C), on.emu.trap_off)
        sb16 = sbgame.ModelCard()
        for reg in (0x04, 0x0A, 0x0C, 0x0E, 0x22, 0x26, 0x28, 0x2E):
            sbgame.mixer(sb16, reg, 0x11 if reg != 0x0E else 0x02)
        self.assertEqual(on.reads, [sbgame.mixer(sb16, reg) for reg in (
            0x04, 0x0A, 0x0C, 0x0E, 0x22, 0x26, 0x28, 0x2E)])
        # the channel: 5 to 7, or none
        for value, channel in (("5", 5), ("6", 6), ("7", 7), ("0", 0),
                               ("1", 0), ("8", 0), ("", 0)):
            with self.subTest(value=value):
                m = self.machine_with({(VXD, "SoundBlaster16DMA"): value})
                self.assertEqual(m.emu.read32(m.syms["ESSREG_S16_Chan"]),
                                 channel)
        m = self.machine_with({})
        self.assertEqual(m.emu.read32(m.syms["ESSREG_S16_Chan"]), 5)

    def test_sound_blaster_16_audio2(self):
        # on, the default: a game's 16-bit sound plays on Audio 2, on its
        # 8-bit channel; 0: on Audio 1, one transfer at a time, as before
        for value, on in (("1", True), ("2", True), ("0", False),
                          ("", False), ("no", False)):
            with self.subTest(value=value):
                m = self.machine_with({(VXD, "SoundBlaster16Audio2"): value})
                self.assertEqual(
                    m.emu.read32(m.syms["ESSREG_S16_Audio2"]) != 0, on)
        m = self.machine_with({})
        self.assertEqual(m.emu.read32(m.syms["ESSREG_S16_Audio2"]), 1)
        for ini, audio2 in (({}, True),
                            ({(VXD, "SoundBlaster16Audio2"): "0"}, False)):
            with self.subTest(ini=ini):
                c = VxDCard(dma2=3, ini=ini)
                self.assertTrue(sbgame.reset(c))
                play16(c)
                self.assertEqual(c.audio2, audio2)
                self.assertEqual(c.chip.mixer[0x78] & 0x03,
                                 0x03 if audio2 else 0x00)
                self.assertEqual(c.chip.ctrl[0xB8] & 0x01,
                                 0x00 if audio2 else 0x01)
                ch = 3 if audio2 else 1
                self.assertEqual(c.chip.dma[ch]["mask"], False)
                self.assertEqual(c.chip.dma[ch]["addr"], 0x4680)
                self.assertEqual(c.errors, [])

    def test_dma_count_twice(self):
        # on, the default: ESS's looks at a moving count, function 0004
        # (ES1869.DRV's positions) and DirectSound's position, read until
        # two readings agree within 32, four at most, and the last is kept;
        # 0: ESS's one reading. The emulated count moves `step` a look
        for ini, step, looks in (
                ({}, 0x123, 4), ({}, 0x10, 2),
                ({(VXD, "DmaCountTwice"): "0"}, 0x123, 1),
                ({(VXD, "DmaCountTwice"): "0"}, 0x10, 1),
                ({(VXD, "DmaCountTwice"): "2"}, 0x10, 2)):
            m = self.machine_with(ini)
            e = m.emu
            e.write32(ADI + ADI_DMA1, DMA1)
            e.write32(ADI + ADI_DMA2, DMA2)
            e.dma_step = step
            for name, read in (
                    ("0004", lambda: m.api(VM_SYS, 0x0004,
                                           EBX=1)[0]["EAX"] & 0xFFFF),
                    ("DirectSound", lambda: ds_count(m, DMA2))):
                with self.subTest(ini=ini, step=step, at=name):
                    e.dma_count = 0x2000
                    n = e.services.count(SVC_VDMAD_GET_PHYS_COUNT)
                    self.assertEqual(read(), 0x2000 - looks * step)
                    self.assertEqual(
                        e.services.count(SVC_VDMAD_GET_PHYS_COUNT) - n, looks)

    def resets(self, m, since):
        """the chip's resets (Audio_Base+6 bit 0 set) since log entry
        `since`"""
        return [v for op, p, v in m.hw.log[since:]
                if op == "out" and p == WIN_AUDIO + 6 and v & 1]

    def test_quiet_release(self):
        # on, the default: Windows' own release of the DSP (0003, as at a
        # wave device's close or after a mixer change) leaves the chip as
        # it is, 7Ch with it; 0: ESS's reset and 10h 80h. A DOS VM's
        # release resets either way, and ESS's acquire resets the chip
        # when the DSP goes to another VM, after a quiet release too
        for ini, quiet in (({}, True), ({(VXD, "QuietRelease"): "0"}, False),
                           ({(VXD, "QuietRelease"): "2"}, True)):
            with self.subTest(ini=ini):
                m = self.machine_with({**ini, (VXD, "SoundBlaster16"): "0"})
                _o, cf = m.api(VM_SYS, 0x0002, EBX=1, EAX=WIN_AUDIO)
                self.assertFalse(cf)
                m.hw.mixer[0x7C] = 0x88
                n = len(m.hw.log)
                _o, cf = m.api(VM_SYS, 0x0003, EBX=1, EAX=WIN_AUDIO)
                self.assertFalse(cf)
                self.assertEqual(len(self.resets(m, n)), 0 if quiet else 1)
                dsp = [v for op, p, v in m.hw.log[n:]
                       if op == "out" and p == WIN_AUDIO + 0x0C]
                self.assertEqual(dsp, [] if quiet else [0x10, 0x80])
                self.assertEqual(m.adi32(0x35), 0)      # released all the same
                # a DOS program takes the DSP: ESS's reset for the new owner
                n = len(m.hw.log)
                m.inb(VM_DOS, WIN_AUDIO + 0x0C)
                self.assertEqual(m.adi32(0x35), VM_DOS)
                self.assertEqual(len(self.resets(m, n)), 1)
                n = len(m.hw.log)
                m.program_end(VM_DOS)
                self.assertEqual(len(self.resets(m, n)), 1)

    def presence(self, m, present):
        # ESS's call at 5:0680 as the card starts, through the hook
        e = m.emu
        sp = STACK - 0x100
        for i, v in enumerate((DEVNODE, m.syms["D6_0144"], present)):
            e.write32(sp + 4 + 4 * i, v)
        regs = {"EBX": 0x1111, "ESI": 0x2222, "EDI": 0x3333, "EBP": 0x4444}
        out = e.run(m.syms["ESSREG_FM_Presence"], regs)
        self.assertEqual({r: out[r] for r in regs}, regs)
        self.assertEqual(e.uc.reg_read(UC_X86_REG_ESP), sp + 4)

    def test_opl3_driver(self):
        # ESS's VxD tells MMDEVLDR that ESFM.DRV is there as the card starts
        # (5:0680), and Windows 98 left a third MIDI driver of the card
        # inactive without such a word. On, the default: ESFMOPL3.DRV gets
        # the same answer when the card's software key has it among its
        # MIDI drivers, which essinst adds, and 040E tells ESFM.DRV that it
        # is there; 0: ESS's one call
        key = (DEVNODE, r"Drivers\midi\esfmopl3.drv", "Driver", 1)
        for ini, registry, present, want, there in (
                ({}, {key: "esfmopl3.drv"}, 1, ["midi\\esfm.drv",
                                                "midi\\esfmopl3.drv"], 1),
                ({}, {key: "esfmopl3.drv"}, 0, ["midi\\esfm.drv",
                                                "midi\\esfmopl3.drv"], 0),
                ({}, {}, 1, ["midi\\esfm.drv"], 0),
                ({}, {key[:3] + (0,): "esfmopl3.drv"}, 1,
                 ["midi\\esfm.drv"], 0),      # the hardware key
                ({(VXD, "Opl3Driver"): "0"}, {key: "esfmopl3.drv"}, 1,
                 ["midi\\esfm.drv"], 0)):
            with self.subTest(ini=ini, registry=registry, present=present):
                m = self.machine_with(ini)
                e = m.emu
                e.registry = registry
                self.presence(m, present)
                self.assertEqual([(n, d, p) for n, d, p in e.presence],
                                 [(DEVNODE, d, present) for d in want])
                out, cf = m.api(VM_SYS, 0x040E)
                self.assertEqual((cf, out["EAX"] & 0xFFFF), (False, there))

    def test_opl3_driver_api(self):
        # 040E answers for the card it was said of, and the card's next
        # start says it again or takes it back
        m = self.machine_with({})
        m.emu.registry = {(DEVNODE, r"Drivers\midi\esfmopl3.drv", "Driver",
                           1): "esfmopl3.drv"}
        out, cf = m.api(VM_SYS, 0x040E)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (False, 0))
        self.presence(m, 1)
        for vm in (VM_SYS, VM_DOS):
            out, cf = m.api(vm, 0x040E)
            self.assertEqual((cf, out["EAX"] & 0xFFFF), (False, 1))
        out, cf = m.api(VM_SYS, 0x040E, ECX=0x1234)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 1))  # NODEV
        m.emu.registry = {}                     # essinst took it out
        self.presence(m, 1)
        out, cf = m.api(VM_SYS, 0x040E)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (False, 0))

    def test_reset_dos_fm(self):
        m = self.machine_with({(VXD, "ResetDosFM"): "0"})
        note(m, VM_DOS)
        m.program_end(VM_DOS)
        resets = m.hw.fm_resets
        _out, cf = m.api(VM_SYS, 0x0002, EBX=1, EAX=WIN_AUDIO)
        self.assertFalse(cf)
        self.assertEqual(m.hw.fm_resets, resets)
        self.assertTrue(m.hw.fm.key_on(0, 0))   # the note goes on, as ESS's

    def test_audio2_mode(self):
        # (Audio2Oversampling, Audio2Filter, Audio1Filter): 71h after a VM
        # takes the DSP, from 30h (4x left on, bit 5) and from 38h (the
        # Audio 2 filter bypassed)
        for over, filt, a1, from30, from38 in (
                ("0", "0", "0", 0x2E, 0x2E),    # the default
                ("0", "1", "0", 0x26, 0x26),    # the Audio 2 filter in use
                ("1", "0", "0", 0x3E, 0x3E),    # 4x (no filter anyway)
                ("1", "1", "0", 0x36, 0x3E),    # bit 3 as it was
                ("0", "0", "1", 0x2A, 0x2A),    # the Audio 1 filter in use
                ("1", "1", "1", 0x32, 0x3A)):   # ESS's
            for old, want in ((0x30, from30), (0x38, from38)):
                with self.subTest(over=over, filt=filt, a1=a1, old=hex(old)):
                    m = self.machine_with({(DRV, "Audio2Oversampling"): over,
                                           (DRV, "Audio2Filter"): filt,
                                           (DRV, "Audio1Filter"): a1})
                    m.hw.mixer[0x71] = old
                    m.api(VM_SYS, 0x0002, EAX=WIN_AUDIO, EBX=1)
                    self.assertEqual(m.hw.mixer[0x71], want)
                    stock = self.machine(False)
                    stock.hw.mixer[0x71] = old
                    stock.api(VM_SYS, 0x0002, EAX=WIN_AUDIO, EBX=1)
                    if (over, filt, a1) == ("1", "1", "1"):
                        self.assertEqual(want, stock.hw.mixer[0x71])

    def test_drq_latch(self):
        # DrqLatch=1: each DSP acquisition sets card-level PnP register 25h
        # bit 7 through the configuration port, and puts the mixer and PnP
        # indexes back; by default the register isn't touched
        m = self.machine_with({(VXD, "DrqLatch"): "1"})
        m.hw.pnp[(None, 0x25)] = 0x31
        m.hw.cfg_index = 0x60
        m.api(VM_SYS, 0x0002, EAX=WIN_AUDIO, EBX=1)
        self.assertEqual(m.hw.pnp[(None, 0x25)], 0xB1)
        self.assertEqual(m.hw.cfg_index, 0x60)
        # the mixer index the configuration port's search changed (40h, the
        # identification sequence) came back right after it
        log = m.hw.log
        at = log.index(("out", 0x224, 0x40))
        self.assertEqual(log[at - 1][:2], ("in", 0x224))
        self.assertEqual([entry[:2] for entry in log[at + 1:at + 5]],
                         [("in", 0x225)] * 4)
        self.assertEqual(log[at + 5], ("out", 0x224, log[at - 1][2]))
        self.assertLess(at, log.index(("out", 0x251, 0xB1)))
        m.api(VM_SYS, 0x0003, EAX=WIN_AUDIO, EBX=1)
        m.hw.pnp[(None, 0x25)] = 0x31           # as a reset would leave it
        m.api(VM_DOS, 0x0002, EAX=WIN_AUDIO, EBX=1)
        self.assertEqual(m.hw.pnp[(None, 0x25)], 0xB1)
        for ini in ({}, {(VXD, "DrqLatch"): "0"}):
            m = self.machine_with(ini)
            m.api(VM_SYS, 0x0002, EAX=WIN_AUDIO, EBX=1)
            self.assertNotIn((None, 0x25), m.hw.pnp)
            self.assertNotIn(("out", 0x250, 0x25), m.hw.log)

    def test_audio1_filter(self):
        # a DOS program's Audio 1 DAC plays through the filter, bit 2 as
        # Windows left it, as with ESS's driver
        m = self.machine_with({(DRV, "Audio1Filter"): "1"})
        m.hw.mixer[0x71] = 0x30
        m.outb(VM_DOS, 0x226, 1)
        m.outb(VM_DOS, 0x226, 0)
        self.assertEqual(m.hw.mixer[0x71], 0x2A)    # the Audio 2 mode only
        m.dma(VM_DOS, 1, 0x58)
        self.assertEqual(m.hw.mixer[0x71], 0x2A)
        self.assertEqual(m.emu.services.count(0x00040004), 0)


@unittest.skipUnless(HAVE_UNICORN and have_nasm(), "needs nasm and unicorn")
class AllOffTest(VxDBuilds, unittest.TestCase):
    """every setting at ESS's value: the same port accesses, owners,
    messages and trapping as ESS's driver, step by step"""

    HW_SERVICES = (0x00030000, 0x00040000, 0x00170000)
    TRAPPING = (0x00010098, 0x0001009A)

    def run_steps(self, ext):
        m = self.machine(ext)
        if ext:
            self.assertTrue(m.start(ESS))
            self.assertEqual(m.opts(), 0x0700 | READ)
        for reg, v in WINDOWS.items():
            m.hw.mixer[reg] = v
        e = m.emu

        def api(fn, **regs):
            out, cf = m.api(VM_SYS, fn, **regs)
            return out["EAX"] & 0xFFFF, cf

        steps = [
            ("register API", lambda: api(0x0400, EAX=0x5555)),
            ("MIDI open", lambda: api(0x0102, EAX=WIN_AUDIO)),
            ("DOS FM while MIDI plays", lambda: adlib(m, VM_DOS)),
            ("MIDI close", lambda: api(0x0103, EAX=WIN_AUDIO)),
            ("DOS FM", lambda: opl3(m, VM_DOS)),
            ("a note", lambda: note(m, VM_DOS)),
            ("another DOS box", lambda: adlib(m, VM_DOS2)),
            ("program ends", lambda: m.program_end(VM_DOS)),
            ("it comes back", lambda: m.opl(VM_DOS, 0x40, 0x10)),
            ("program ends", lambda: m.program_end(VM_DOS)),
            ("Windows sound", lambda: api(0x0002, EBX=1, EAX=WIN_AUDIO)),
            ("Windows done", lambda: api(0x0003, EBX=1, EAX=WIN_AUDIO)),
            ("Windows reads FM", lambda: m.inb(VM_SYS, 0x220)),
            ("DOS FM", lambda: adlib(m, VM_DOS2)),
            ("DOS mixer", lambda: dos_mixer(m)),
            ("DOS plays", lambda: m.dma(VM_DOS, 1, 0x58)),
            ("DOS records", lambda: m.dma(VM_DOS, 1, 0x54)),
            ("DOS Audio 2", lambda: m.dma(VM_DOS, 2, 0x58)),
            ("program ends", lambda: m.program_end(VM_DOS)),
            ("Windows sound", lambda: api(0x0002, EBX=1, EAX=WIN_AUDIO)),
            ("Windows done", lambda: api(0x0003, EBX=1, EAX=WIN_AUDIO)),
            ("position", lambda: api(0x0004, EBX=1)),
            ("DirectSound position", lambda: ds_count(m, DMA2)),
            ("box closes", lambda: m.vm_close(VM_DOS2)),
        ]
        out = []
        for name, step in steps:
            log, svc, msgs = len(m.hw.log), len(e.services), len(e.messages)
            result = step()
            out.append((name, result, m.hw.log[log:], [
                s for s in e.services[svc:]
                if s & 0xFFFF0000 in self.HW_SERVICES or s in self.TRAPPING],
                e.messages[msgs:],
                [m.adi32(o) for o in (ADI_DSP_OWNER, ADI_FM_OWNER,
                                      ADI_MPU_OWNER)],
                sorted(e.trap_off)))
        return out, m

    def test_as_ess_driver(self):
        stock, sm = self.run_steps(False)
        ext, em = self.run_steps(True)
        for s, x in zip(stock, ext):
            self.assertEqual(x, s, s[0])
        self.assertEqual(em.hw.mixer, sm.hw.mixer)
        self.assertEqual(em.emu.heap, {})       # no virtual chip either
        # the steps did what they're for: ESS's refusals and message
        self.assertEqual([s[1] for s in stock[:5]],
                         [(0x5555, True), (0, False), False, (0, False),
                          True])
        self.assertTrue(any(s[4] for s in stock))
        # and the positions looked at the count, once
        for s in stock:
            if s[0] in ("position", "DirectSound position"):
                self.assertEqual(s[3].count(SVC_VDMAD_GET_PHYS_COUNT), 1,
                                 s[0])


if __name__ == "__main__":
    unittest.main()
