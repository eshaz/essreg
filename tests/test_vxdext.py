# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Run the essreg register API (V86/PM API group 4) of the rebuilt
ES1869.VXD in a CPU emulator against a simulated ES1869.

usage: python3 -m unittest tests.test_vxdext   (needs nasm and unicorn)
"""

import os
import struct
import subprocess
import sys
import tempfile
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

try:
    import unicorn  # noqa: F401
    HAVE_UNICORN = True
except ImportError:
    HAVE_UNICORN = False


def have_nasm():
    try:
        subprocess.run(["nasm", "-v"], capture_output=True, check=True)
        return True
    except (OSError, subprocess.CalledProcessError):
        return False


class VxDBuilds:
    """the extended and the stock ES1869.VXD, built once per class"""

    @classmethod
    def setUpClass(cls):
        import build_vxd
        from retools import elf32
        from retools.le import LEFile
        cls.tmp = tempfile.TemporaryDirectory()
        builds = {}
        for ext in (True, False):
            out = os.path.join(cls.tmp.name, "ext.vxd" if ext else "stock.vxd")
            data, _o, _f = build_vxd.build(ext, out, cls.tmp.name)
            elf = elf32.read_elf(os.path.join(
                cls.tmp.name, "es1869-%s.o" % ("ext" if ext else "stock")))
            builds[ext] = (LEFile(data), elf)
        cls.builds = builds

    @classmethod
    def tearDownClass(cls):
        cls.tmp.cleanup()

    def machine(self, ext=True):
        import vxdemu
        le, elf = self.builds[ext]
        return vxdemu.Machine(le, elf, ext)


@unittest.skipUnless(HAVE_UNICORN and have_nasm(), "needs nasm and unicorn")
class ExtensionTest(VxDBuilds, unittest.TestCase):
    def emu(self, ext=True, dsp_owner=0, fm_owner=0, mpu_owner=0):
        import vxdemu
        m = self.machine(ext)
        m.set_owner(vxdemu.ADI_DSP_OWNER, dsp_owner)
        m.set_owner(vxdemu.ADI_FM_OWNER, fm_owner)
        m.set_owner(vxdemu.ADI_MPU_OWNER, mpu_owner)
        m.emu.uc.mem_write(vxdemu.ADI + vxdemu.ADI_FLAGS, b"\x00\x01")
        return m, m.hw

    def api(self, m, fn, vm=None, **regs):
        import vxdemu
        return m.api(vm or vxdemu.VM_SYS, fn, **regs)

    # -- tests --------------------------------------------------------------

    def test_stock_rejects_group4_and_keeps_group0(self):
        m, _hw = self.emu(ext=False)
        out, cf = self.api(m, 0x0400)
        self.assertTrue(cf)
        out, cf = self.api(m, 0x0000)
        self.assertFalse(cf)
        self.assertEqual(out["EAX"] & 0xFFFF, 0x0404)

    def test_info(self):
        m, _hw = self.emu()
        out, cf = self.api(m, 0x0400)
        self.assertFalse(cf)
        self.assertEqual(out["EAX"] & 0xFFFF, 0x0132)
        # DrqLatch and the DirectSound lock are off
        self.assertEqual(out["EBX"] & 0xFFFF, 0x9FFF)
        self.assertEqual(out["EDX"] & 0xFFFF, 17)
        out, cf = self.api(m, 0x0000)            # stock functions still work
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (False, 0x0404))
        _out, cf = self.api(m, 0x0411)           # past the end of group 4
        self.assertTrue(cf)
        _out, cf = self.api(m, 0x0500)           # no group 5
        self.assertTrue(cf)

    def test_time(self):
        """040F: VTD_Get_Real_Time, EDX:EAX in the PIT's ticks, for a DOS
        program's clock in a DOS box; no devnode needed"""
        m, _hw = self.emu()
        out, cf = self.api(m, 0x040F, ECX=0)
        self.assertFalse(cf)
        t0 = out["EDX"] << 32 | out["EAX"]
        m.hw.clock.us += 1000000
        out, cf = self.api(m, 0x040F, ECX=0)
        self.assertFalse(cf)
        t1 = out["EDX"] << 32 | out["EAX"]
        self.assertAlmostEqual(t1 - t0, 1193182, delta=50)

    def test_mixer_read_write_restore_index(self):
        m, hw = self.emu()
        hw.mixer[0x52] = 0x2A
        hw.index = 0x36                          # someone else's selection
        out, cf = self.api(m, 0x0401, EBX=0x52)
        self.assertFalse(cf)
        self.assertEqual(out["EAX"] & 0xFFFF, 0x2A)
        self.assertEqual(hw.index, 0x36)
        _out, cf = self.api(m, 0x0402, EBX=0x0C50)   # 50h <- 0Ch
        self.assertFalse(cf)
        self.assertEqual(hw.mixer[0x50], 0x0C)
        self.assertEqual(hw.index, 0x36)

    def test_bad_devnode(self):
        m, _hw = self.emu()
        out, cf = self.api(m, 0x0401, EBX=0x52, ECX=0x1234)
        self.assertTrue(cf)
        self.assertEqual(out["EAX"] & 0xFFFF, 1)

    def test_controller_read_write(self):
        m, hw = self.emu()
        hw.ctrl[0xBA] = 0x13
        out, cf = self.api(m, 0x0403, EBX=0xBA)
        self.assertFalse(cf)
        self.assertEqual(out["EAX"] & 0xFFFF, 0x13)
        # C7h at the end: nobody owns the DSP, so it's left as after a reset
        self.assertEqual(hw.dsp_writes(), [0xC6, 0xC0, 0xBA, 0xC7])
        self.assertFalse(hw.ext_mode)
        self.assertFalse(any(op == "in" and p == 0x22E for op, p, v in hw.log),
                         "must not read Audio_Base+Eh (clears the IRQ)")
        _out, cf = self.api(m, 0x0404, EBX=0x05BB)   # BBh <- 05h
        self.assertFalse(cf)
        self.assertEqual(hw.ctrl[0xBB], 0x05)
        out, cf = self.api(m, 0x0403, EBX=0x40)
        self.assertTrue(cf)
        self.assertEqual(out["EAX"] & 0xFFFF, 3)

    def test_controller_timeout(self):
        m, hw = self.emu()
        hw._dsp = lambda v: None               # DSP never answers
        out, cf = self.api(m, 0x0403, EBX=0xA1)
        self.assertTrue(cf)
        self.assertEqual(out["EAX"] & 0xFFFF, 5)

    def test_controller_refused_when_other_vm_owns_dsp(self):
        import vxdemu
        m, hw = self.emu(dsp_owner=vxdemu.VM_DOS)
        out, cf = self.api(m, 0x0403, EBX=0xBA)
        self.assertTrue(cf)
        self.assertEqual(out["EAX"] & 0xFFFF, 2)
        self.assertFalse(any(p == 0x22C for op, p, v in hw.log))
        hw.mixer[0x7D] = 0x08                   # mixer access still works
        out, cf = self.api(m, 0x0401, EBX=0x7D)
        self.assertEqual((cf, out["EAX"] & 0xFF), (False, 0x08))

    def test_controller_allowed_for_own_vm(self):
        import vxdemu
        m, hw = self.emu(dsp_owner=vxdemu.VM_SYS)
        hw.ctrl[0xB4] = 0x88
        hw.ext_mode = True                      # ES1869.DRV's
        out, cf = self.api(m, 0x0403, EBX=0xB4)
        self.assertEqual((cf, out["EAX"] & 0xFF), (False, 0x88))
        # the owner uses Extended mode: no C7h
        self.assertEqual(hw.dsp_writes(), [0xC6, 0xC0, 0xB4])

    def test_controller_powered_down_fails_at_once(self):
        import vxdemu
        m, hw = self.emu()
        m.emu.uc.mem_write(vxdemu.ADI + vxdemu.ADI_FLAGS, b"\x80\x01")
        out, cf = self.api(m, 0x0403, EBX=0xB4)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 4))
        self.assertEqual(hw.log, [])

    def test_controller_busy_dsp(self):
        m, hw = self.emu()
        hw.busy = True
        out, cf = self.api(m, 0x0404, EBX=0x05BB)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 4))
        self.assertEqual(hw.dsp_writes(), [])

    def test_controller_drops_a_stale_byte(self):
        m, hw = self.emu()
        hw.ctrl[0xA1] = 0x55
        hw.out = [0x99]                         # an answer nobody read
        out, cf = self.api(m, 0x0403, EBX=0xA1)
        self.assertEqual((cf, out["EAX"] & 0xFF), (False, 0x55))

    def test_audio_ports(self):
        m, hw = self.emu()
        hw.ports[7] = 0x0B
        out, cf = self.api(m, 0x0405, EBX=0x07)
        self.assertEqual((cf, out["EAX"] & 0xFF), (False, 0x0B))
        _out, cf = self.api(m, 0x0406, EBX=0x0807)
        self.assertEqual((cf, hw.ports[7]), (False, 0x08))
        out, cf = self.api(m, 0x0405, EBX=0x10)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 3))

    def test_audio_ports_of_another_vms_dsp(self):
        import vxdemu
        m, hw = self.emu(dsp_owner=vxdemu.VM_DOS)
        for off in (0x0A, 0x0E, 0x0F):          # its data and interrupt
            out, cf = self.api(m, 0x0405, EBX=off)
            self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 2), off)
        for off in (0x06, 0x0C, 0x0F):          # its reset and commands
            out, cf = self.api(m, 0x0406, EBX=off | 0x0100)
            self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 2), off)
        self.assertEqual(hw.log, [])
        out, cf = self.api(m, 0x0405, EBX=0x0C)   # its status can be read
        self.assertFalse(cf)
        _out, cf = self.api(m, 0x0406, EBX=0x0807)
        self.assertFalse(cf)

    def test_fm_ports_of_another_vm(self):
        import vxdemu
        m, hw = self.emu(fm_owner=vxdemu.VM_DOS)
        out, cf = self.api(m, 0x0406, EBX=0x2000)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 2))
        self.assertEqual(hw.fm.writes, [])
        out, cf = self.api(m, 0x0405, EBX=0x00)   # the status can be read
        self.assertFalse(cf)
        m.set_owner(vxdemu.ADI_FM_OWNER, 0)
        m.set_owner(vxdemu.ADI_FM_LAST, vxdemu.VM_DOS)
        _out, cf = self.api(m, 0x0406, EBX=0x2000)
        self.assertFalse(cf)
        # the chip changed: a returning DOS VM gets it reset
        self.assertEqual(m.adi32(vxdemu.ADI_FM_LAST), 0xFFFFFFFF)

    def test_config_ports_via_id_sequence(self):
        m, hw = self.emu()
        hw.cfg_ports[6] = 0x21
        hw.index = 0x14
        out, cf = self.api(m, 0x0407, EBX=0x06)
        self.assertEqual((cf, out["EAX"] & 0xFF), (False, 0x21))
        self.assertEqual(hw.index, 0x14)        # the mixer index is back
        _out, cf = self.api(m, 0x0408, EBX=0x5507)
        self.assertEqual((cf, hw.cfg_ports[7]), (False, 0x55))

    def test_config_eeprom_ports_never_written(self):
        m, hw = self.emu()
        for off in (2, 3, 4):
            out, cf = self.api(m, 0x0408, EBX=0x0100 | off)
            self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 3))
        self.assertFalse(any(op == "out" and 0x252 <= p <= 0x254
                             for op, p, v in hw.log))
        out, cf = self.api(m, 0x0407, EBX=0x03)   # reads are fine
        self.assertFalse(cf)

    def test_config_port_is_checked(self):
        m, hw = self.emu()
        hw.id_cfg = 0x1869                      # nonsense from the sequence
        out, cf = self.api(m, 0x0407, EBX=0x06)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 6))
        hw.id_cfg = 0x0253                      # not a multiple of 8
        out, cf = self.api(m, 0x0407, EBX=0x06)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 6))
        hw.id_cfg = 0x0250
        hw.pnp[(1, 0x61)] = 0x40                # another chip's (240h)
        out, cf = self.api(m, 0x0407, EBX=0x06)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 6))
        hw.pnp[(1, 0x61)] = 0x20                # checked again every time
        out, cf = self.api(m, 0x0407, EBX=0x06)
        self.assertFalse(cf)

    def test_pnp_registers_restore_index_and_ldn(self):
        m, hw = self.emu()
        hw.pnp[(None, 0x22)] = 0x44
        hw.cfg_index, hw.ldn = 0x25, 3
        out, cf = self.api(m, 0x0409, EBX=0x6001)    # LDN 1, reg 60h
        self.assertEqual((cf, out["EAX"] & 0xFF), (False, 0x02))
        self.assertEqual((hw.cfg_index, hw.ldn), (0x25, 3))
        out, cf = self.api(m, 0x0409, EBX=0x22FF)    # card level 22h
        self.assertEqual((cf, out["EAX"] & 0xFF), (False, 0x44))
        _out, cf = self.api(m, 0x040A, EBX=0x7001, EAX=0x05)
        self.assertFalse(cf)
        self.assertEqual(hw.pnp[(1, 0x70)], 0x05)
        self.assertEqual((hw.cfg_index, hw.ldn), (0x25, 3))
        # Config Control, Activate and I/O Range Check: refused, untouched
        for reg in (0x02, 0x30, 0x31):
            for ldn in (0x01, 0xFF):
                out, cf = self.api(m, 0x040A, EBX=(reg << 8) | ldn, EAX=0x01)
                self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 3))
        self.assertNotIn((1, 0x30), hw.pnp)
        self.assertNotIn((None, 0x02), hw.pnp)
        self.assertEqual((hw.cfg_index, hw.ldn), (0x25, 3))

    def test_mixer_block(self):
        import vxdemu
        m, hw = self.emu()
        for r in range(256):
            hw.mixer[r] = (r * 7) & 0xFF
        hw.index = 0x14
        _out, cf = self.api(m, 0x040B, ES=0x1234, EDI=0x10)
        self.assertFalse(cf)
        buf = bytes(m.emu.uc.mem_read(vxdemu.BUFFER + 0x10, 0x80))
        want = bytes(0 if r == 0x40 else (r * 7) & 0xFF for r in range(0x80))
        self.assertEqual(buf, want)
        self.assertEqual(hw.index, 0x14)
        _out, cf = self.api(m, 0x040B, ES=0x9999, EDI=0)  # unmappable
        self.assertTrue(cf)

    def test_mixer_block_buffer_checks(self):
        import vxdemu
        m, _hw = self.emu()
        e = m.emu
        e.add_selector(0x2237, vxdemu.BUFFER, 0x17F)            # 384 bytes
        e.add_selector(0x223F, vxdemu.BUFFER, 0xFFFF, 0xF0)     # read-only
        e.add_selector(0x2247, vxdemu.BUFFER, 0xFFFF, 0xF6)     # expand-down
        e.add_selector(0x224F, vxdemu.BUFFER, 0xFFFF, 0x72)     # not present

        def block(es, di, eflags=0):
            out, cf = self.api(m, 0x040B, ES=es, EDI=di, EFlags=eflags)
            return cf, out["EAX"] & 0xFFFF
        self.assertEqual(block(0x2237, 0x100), (False, 0))
        self.assertEqual(block(0x2237, 0x101), (True, 3))    # past the limit
        for sel in (0x223F, 0x2247, 0x224F, 0x0000, 0x0003):
            self.assertEqual(block(sel, 0), (True, 3), hex(sel))
        # Map_Flat uses only DI for a 16-bit program: EDI's high word
        # doesn't matter, what Map_Flat used is checked
        self.assertEqual(block(0x2237, 0xABCD0100), (False, 0))
        e.use32.add(vxdemu.VM_SYS)
        self.assertEqual(block(0x2237, 0xABCD0100), (True, 3))
        e.use32.discard(vxdemu.VM_SYS)
        # V86 mode: 64K segments, DI up to FF80h
        self.assertEqual(block(0x1000, 0xFF80, 0x20000), (False, 0))
        self.assertEqual(block(0xFFFF, 0xFF81, 0x20000), (True, 3))

    def stream(self, n, pace, running=True, es=0x1234, di=0x10):
        """0410 on the port's model: (CF, AX, DX, the samples as (L, R)
        words, the port's model)"""
        import vxdemu
        m, hw = self.emu()
        hw.s3d = port = vxdemu.S3DPort(hw.clock)
        port.running = running
        hw.mixer[0x5C] = 0x45              # the hold set, bits 4:0 at 05h
        hw.index = 0x36                    # someone else's selection
        t0 = hw.clock.us
        out, cf = self.api(m, 0x0410, EBX=n, EAX=pace, ES=es, EDI=di)
        self.us = hw.clock.us - t0
        if not cf:
            self.assertEqual(hw.mixer[0x5C], 0x45)     # put back
            self.assertEqual(hw.index, 0x36)
        raw = bytes(m.emu.uc.mem_read(vxdemu.BUFFER + di, 4 * max(n, 0)))
        words = [(raw[i] | raw[i + 1] << 8, raw[i + 2] | raw[i + 3] << 8)
                 for i in range(0, len(raw), 4)]
        return cf, out["EAX"] & 0xFFFF, out["EDX"] & 0xFFFF, words, port

    def test_stream_paced(self):
        """0410 with AL bit 0: one sample a rising edge of 5Ch bit 7, each
        sample's four bytes from one conversion, the conversions one after
        another, in the port's order (L low, L high, R low, R high)"""
        import vxdemu
        cf, ax, dx, words, port = self.stream(64, 1)
        self.assertEqual((cf, ax, dx), (False, 64, 0))
        convs = [k for k, _pos in port.reads]
        self.assertEqual([pos for _k, pos in port.reads], [0, 1, 2, 3] * 64)
        groups = [convs[i:i + 4] for i in range(0, len(convs), 4)]
        self.assertTrue(all(len(set(g)) == 1 for g in groups))
        firsts = [g[0] for g in groups]
        self.assertEqual(firsts, list(range(firsts[0], firsts[0] + 64)))
        self.assertEqual(words, [vxdemu.S3DPort.sample(k) for k in firsts])
        # 64 periods of the clock, give or take one
        self.assertAlmostEqual(self.us / vxdemu.S3DPort.PERIOD, 64, delta=1)

    def test_stream_unpaced(self):
        """without AL bit 0 the samples follow each other as quickly as the
        port allows, several in a conversion"""
        import vxdemu
        cf, ax, dx, words, port = self.stream(64, 0)
        self.assertEqual((cf, ax, dx), (False, 64, 0))
        self.assertLess(self.us, 64 * 12)
        self.assertEqual([pos for _k, pos in port.reads], [0, 1, 2, 3] * 64)
        convs = {k for k, _pos in port.reads}
        self.assertLess(len(convs), 20)
        self.assertTrue(set(words) <= {vxdemu.S3DPort.sample(k)
                                       for k in convs} | set(words))

    def test_stream_without_the_clock(self):
        """a wait that sees no edge gives up after ESSREG_STREAM_POLLS
        reads of 5Ch and reads the rest without waiting: DX counts it"""
        cf, ax, dx, words, port = self.stream(64, 1, running=False)
        self.assertEqual((cf, ax, dx), (False, 64, 1))
        self.assertLess(self.us, 200 * 2 + 64 * 12)
        self.assertEqual(len(port.reads), 256)

    def test_stream_keeps_another_write(self):
        """5Ch's bits 4:0 written by another caller between two samples
        stay, and bits 6:5 come back as they were"""
        import vxdemu
        m, hw = self.emu()
        hw.s3d = port = vxdemu.S3DPort(hw.clock)
        hw.mixer[0x5C] = 0x45                    # hold set, bits 4:0 05h

        def poke(n):
            if n == 40:                          # mid-burst: bits 4:0 to 0Ah
                hw.mixer[0x5C] = (hw.mixer[0x5C] & 0x60) | 0x0A
        port.poke = poke
        out, cf = self.api(m, 0x0410, EBX=32, EAX=0, ES=0x1234, EDI=0x10)
        self.assertFalse(cf)
        self.assertEqual(hw.mixer[0x5C], 0x4A)

    def test_stream_checks(self):
        """BX from 1 to 256, and a buffer of 4 bytes a sample inside the
        segment"""
        import vxdemu
        self.assertEqual(self.stream(0, 1)[:2], (True, 3))
        self.assertEqual(self.stream(257, 1)[:2], (True, 3))
        self.assertEqual(self.stream(256, 0)[:3], (False, 256, 0))
        m, hw = self.emu()
        m.emu.add_selector(0x2237, vxdemu.BUFFER, 0x17F)     # 384 bytes
        hw.s3d = vxdemu.S3DPort(hw.clock)
        out, cf = self.api(m, 0x0410, EBX=96, EAX=0, ES=0x2237, EDI=0)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (False, 96))
        out, cf = self.api(m, 0x0410, EBX=97, EAX=0, ES=0x2237, EDI=0)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 3))
        out, cf = self.api(m, 0x0410, EBX=4, EAX=0, ES=0x2237, EDI=0x171)
        self.assertEqual((cf, out["EAX"] & 0xFFFF), (True, 3))

    def test_owners(self):
        import vxdemu
        m, _hw = self.emu(dsp_owner=vxdemu.VM_SYS, fm_owner=0,
                          mpu_owner=vxdemu.VM_DOS)
        out, cf = self.api(m, 0x040C)
        self.assertFalse(cf)
        self.assertEqual(out["EAX"] & 0xFFFF, 0x0001)   # DSP mine, FM none
        self.assertEqual(out["EBX"] & 0xFF, 2)          # MPU another VM
        self.assertEqual(out["EDX"] & 0xFFFF, 0x0100)   # ADI flags


# where the extension changes ESS's code: (object, first byte, last byte),
# each an instruction of the same length or a constant (CLAUDE.md)
HOOKS = [
    (1, 0x03EE, 0x03F1),    # VM_Not_Executeable: ESSREG_VM_Not_Executeable
    (1, 0x0400, 0x0403),    # Sys_Dynamic_Device_Init: ESSREG_Dynamic_Init
    (1, 0x0409, 0x040C),    # Sys_Dynamic_Device_Exit: ESSREG_Dynamic_Exit
    (1, 0x0511, 0x0516),    # the DOSMGR hook's last jump: ESSREG_App_End
    (1, 0x0546, 0x054B),    # Audio 1's DMA handler: ESSREG_DMA1
    (1, 0x0870, 0x0875),    # Audio 2's DMA handler: ESSREG_DMA2
    (4, 0x00AC, 0x00AC),    # the per-VM node's size
    (4, 0x0236, 0x0237),    # the ADI's size
    (4, 0x09C2, 0x09C5),    # a node removed: ESSREG_Node_Remove
    (5, 0x100E, 0x100E),    # the per-VM node's size
    (5, 0x10B2, 0x10B5),    # Release_Resources, FM: ESSREG_FM_Released
    (5, 0x1105, 0x1108),    # Release_Resources, DSP: ESSREG_Release_Reset
    (5, 0x110C, 0x110F),    # Release_Resources, DSP: ESSREG_DSP_Restore
    (5, 0x122A, 0x122D),    # Acquire_Resources, FM: ESSREG_FM_Reset
    (5, 0x127A, 0x127D),    # Acquire_Resources, DSP: ESSREG_DSP_Save
    (5, 0x127F, 0x1282),    # its untrapping: ESSREG_DSP_Untrap
    (5, 0x14DB, 0x14E0),    # 0004's count: ESSREG_Count
    (5, 0x1362, 0x1362),    # the API's groups: 0-4
    (5, 0x136D, 0x1370),    # and their table
    (5, 0x198D, 0x1990),    # a VM takes the DSP, 71h: ESSREG_A2_Mode
    (5, 0x327C, 0x3281),    # DirectSound's count: ESSREG_Count
    (5, 0x3604, 0x3607),    # the VxD's Audio 2 start, 71h: ESSREG_A2_Mode
    (5, 0x0680, 0x0685),    # ESFM.DRV is there: ESSREG_FM_Presence
    (7, 0x0043, 0x0043),    # the per-VM node's size
    (6, 0x0368, 0x036B),    # the audio IRQ's EOI: ESSREG_EOI
    (6, 0x0494, 0x0497),    # IDsDriver::GetDriverDesc: ESSREG_DS_GetDriverDesc
    (6, 0x04D4, 0x04DB),    # IDsDriverBuffer::Lock and Unlock: ESSREG_DS_*
    (6, 0x04F0, 0x04F3),    # IDsDriverBuffer::Play: ESSREG_DS_Play
] + [(6, off, off + 3) for off in (     # the FM ports' trap handler
    0x02D6, 0x02DC, 0x02E2, 0x02E8, 0x0306, 0x030C,
    0x0338, 0x033E, 0x0344, 0x034A)] + [
    (6, off, off + 3) for off in (      # the DSP ports' trap handler
        [0x0274 + 6 * i for i in range(16)] +
        [0x02EE, 0x02F4, 0x02FA, 0x0300, 0x0312, 0x0318, 0x031E, 0x0324,
         0x032A, 0x0330])]


def image(le):
    """every object of le with its fixups applied, each at its own base"""
    import struct
    mem = {o.index: bytearray(o.data) for o in le.objects}
    for f in le.fixups:
        src = 0x10000000 * f.obj + f.off
        tgt = 0x10000000 * f.tobj + f.toff
        val = tgt if f.type == 7 else tgt - (src + 4)
        mem[f.obj][f.off:f.off + 4] = struct.pack("<I", val & 0xFFFFFFFF)
    return mem


@unittest.skipUnless(have_nasm(), "needs nasm")
class EssCodeTest(VxDBuilds, unittest.TestCase):
    """ESS's code keeps its place in the extended driver: Windows' sound,
    DirectSound and the interrupt handlers run the same bytes."""

    def test_ess_code_unchanged(self):
        stock, ext = image(self.builds[False][0]), image(self.builds[True][0])
        hooks = {(o, i) for o, a, b in HOOKS for i in range(a, b + 1)}
        for obj, old in stock.items():
            new = ext[obj]
            if obj in (1, 6):       # the extension goes after ESS's LCOD, PDAT
                self.assertGreater(len(new), len(old))
            else:
                self.assertEqual(len(new), len(old), "object %d" % obj)
            moved = ["%d:%04X" % (obj, i) for i in range(len(old))
                     if old[i] != new[i] and (obj, i) not in hooks]
            self.assertEqual(moved, [])
        # and each hook is still there, so the list stays current
        for obj, a, b in HOOKS:
            self.assertNotEqual(stock[obj][a:b + 1], ext[obj][a:b + 1],
                                "%d:%04X" % (obj, a))


@unittest.skipUnless(HAVE_UNICORN and have_nasm(), "needs nasm and unicorn")
class PcmPathTest(VxDBuilds, unittest.TestCase):
    """Windows' own sound, without DOS programs, does what it does with ESS's
    driver: ES1869.DRV's calls around a wave device, a mixer change, and
    DirectSound taking and giving back the DSP make the same port accesses,
    hardware service calls and owners."""

    # the services that touch the hardware or its trapping
    HW_SERVICES = (0x00030000, 0x00040000, 0x00170000)
    TRAPPING = (0x00010098, 0x0001009A)

    DSP_PORTS = (0x226, 0x22A, 0x22C, 0x22E)

    def run_steps(self, ext, quiet="1"):
        import vxdemu
        m = self.machine(ext)
        if ext:
            # one look at a count, as ESS's: the emulated count moves at
            # every look, and DmaCountTwice=1 looks until two agree
            # (test_vxdini's test_dma_count_twice)
            m.start({("ES1869.VXD", "DmaCountTwice"): "0",
                     ("ES1869.VXD", "QuietRelease"): quiet})
        e = m.emu
        e.write32(vxdemu.ADI + 0x4D, 0x7100)    # the DMA channels' handles
        e.write32(vxdemu.ADI + 0x7A, 0x7101)
        # DirectSound's devnode, as its driver's open sets it (L1_0F3C)
        e.write32(m.syms["Global_Flag_0329"], vxdemu.DEVNODE)
        sys_vm = vxdemu.VM_SYS

        def ds(name):
            # DirectSound's buffer takes or gives back the DSP: cdecl, the
            # devnode on the stack
            e.write32(vxdemu.STACK - 0x100 + 4, vxdemu.DEVNODE)
            return e.run(m.syms[name], {"EBX": sys_vm})["EAX"]

        def api(fn):
            # ES1869.DRV: AX = Audio_Base, BX = 1 (the DSP)
            return m.api(sys_vm, fn, EAX=0x220, EBX=1)

        steps = [
            ("wave open", lambda: api(0x0002)),
            ("position", lambda: api(0x0004)),
            ("position", lambda: api(0x0004)),
            ("mixer", lambda: m.outb(sys_vm, 0x224, 0x7C)),
            ("mixer", lambda: m.outb(sys_vm, 0x225, 0x88)),
            ("wave close", lambda: api(0x0003)),
            ("mixer change", lambda: api(0x0002)),
            ("mixer change", lambda: api(0x0003)),
            ("DirectSound", lambda: ds("L1_125C")),
            ("position", lambda: api(0x0004)),
            ("DirectSound", lambda: ds("L1_12BA")),
            # ESSDC.EXE's look at the mixer, while nobody has the DSP
            ("mixer port", lambda: m.inb(sys_vm, 0x224)),
            ("wave close", lambda: api(0x0003)),
        ]
        out = []
        for name, step in steps:
            log, svc = len(m.hw.log), len(e.services)
            result = step()
            if isinstance(result, tuple):       # an API call: AX and CF
                result = (result[0]["EAX"] & 0xFFFF, result[1])
            out.append((name, result, m.hw.log[log:], [
                s for s in e.services[svc:]
                if s & 0xFFFF0000 in self.HW_SERVICES or s in self.TRAPPING],
                [m.adi32(o) for o in (vxdemu.ADI_DSP_OWNER,
                                      vxdemu.ADI_FM_OWNER,
                                      vxdemu.ADI_MPU_OWNER)],
                sorted(e.trap_off)))
        return out

    @staticmethod
    def a2_mode(step):
        """the step as the extended driver makes it: mixer 71h without 4x
        oversampling and with both filters bypassed (ESSREG_A2_Mode)"""
        name, result, log, svc, owners, traps = step
        out, index = [], None
        for op, port, value in log:
            if op == "out" and port == 0x224:
                index = value
            elif op == "out" and port == 0x225 and index == 0x71:
                value = (value & ~0x10) | 0x0C
            out.append((op, port, value))
        return name, result, out, svc, owners, traps

    def test_windows_sound_as_with_ess_driver(self):
        import vxdemu
        stock, ext = self.run_steps(False), self.run_steps(True)
        for s, x in zip(stock, ext):
            want = self.a2_mode(s)
            if not s[4][0]:
                # Windows gave the DSP back (0003, DirectSound's too):
                # QuietRelease leaves the chip as it is, without ESS's
                # reset and 10h 80h
                want = (want[0], want[1],
                        [a for a in want[2] if a[1] not in self.DSP_PORTS]
                        ) + want[3:]
            self.assertEqual(x, want, s[0])
        # with QuietRelease=0, ESS's reset at every release
        loud = self.run_steps(True, quiet="0")
        for s, x in zip(stock, loud):
            self.assertEqual(x, self.a2_mode(s), s[0])
        # the one difference: 71h, here at the first acquisition
        self.assertIn(("out", 0x225, 0x12), stock[0][2])
        self.assertIn(("out", 0x225, 0x0E), ext[0][2])
        # the steps did what they're for: Windows took the DSP and gave it
        # back each time, DirectSound too, and the position moved
        sys_vm = vxdemu.VM_SYS
        self.assertEqual([step[4][0] for step in stock],
                         [sys_vm] * 5 + [0, sys_vm, 0, sys_vm, sys_vm, 0,
                                         sys_vm, 0])
        self.assertEqual([step[1] for step in stock
                          if step[0] in ("wave open", "wave close",
                                         "mixer change", "DirectSound")],
                         [(0, False)] * 4 + [1, 0, (0, False)])
        self.assertNotEqual(stock[1][1], stock[2][1])
        self.assertTrue(stock[5][2])            # the DSP reset of a release


def words(data):
    """the 16-bit DMA channel's form of data: each byte in the low byte of
    a word, as L5_3309 copies it (the high byte is the pair's high byte)"""
    out = bytearray()
    for i in range(0, len(data) - 1, 2):
        out += bytes([data[i], data[i + 1], data[i + 1], data[i + 1]])
    return bytes(out)


@unittest.skipUnless(HAVE_UNICORN and have_nasm(), "needs nasm and unicorn")
class DirectSoundTest(VxDBuilds, unittest.TestCase):
    """ESS's DirectSound driver, the IDsDriver and IDsDriverBuffer in PDAT,
    in both builds: on a 16-bit DMA channel the extended driver with
    DirectSoundLock=1 asks for Lock and Unlock, fills the channel's buffer
    in Unlock and starts without ESS's time-out; on an 8-bit channel, and
    with DirectSoundLock=0, the default, it does as ESS's."""

    A = 0x28000000          # DirectSound's buffer (64 KB mapped)
    B = 0x29000000          # the 16-bit channel's (128 KB)
    SIZE = 0x8000
    VXD = "ES1869.VXD"
    DRV = "ES1869.DRV"
    # the keys a DirectSound playback goes through, at ESS's values
    ESS = {(VXD, "DirectSoundLock"): "0", (DRV, "Audio2Oversampling"): "1",
           (DRV, "Audio2Filter"): "1", (DRV, "Audio1Filter"): "1",
           (VXD, "DmaCountTwice"): "0"}
    E_NOTIMPL = 0x80004001
    DSERR_INVALIDPARAM = 0x80070057
    LOCK = {(VXD, "DirectSoundLock"): "1"}

    def machine_ds(self, ext, channel, ini=None):
        """the driver with Audio 2 on the DMA channel, as ADI_Create leaves
        it, and the IDsDriver object as L5_2D00 makes it; the extended
        driver with the DirectSound lock unless ini says otherwise"""
        import vxdemu
        m = self.machine(ext)
        if ext:
            m.start(self.LOCK if ini is None else ini)
        e, adi = m.emu, vxdemu.ADI
        e.uc.mem_map(self.A, 0x10000)
        e.uc.mem_map(self.B, 0x20000)
        e.uc.mem_write(adi + 0x79, bytes([channel]))
        e.write32(adi + 0x7A, vxdemu.DMA2)
        e.write32(adi + 0x82, 0x00100000)       # physical
        e.write32(adi + 0x86, self.A)           # linear
        e.write32(adi + 0x8A, self.SIZE)
        e.write32(adi + 0xCF, 0x00200000)
        e.write32(adi + 0xD3, self.B)
        drv = vxdemu.LISTS + 0x800      # vtable, devnode, dsound's handle,
        e.write32(drv, m.syms["D6_0488"])       # references, buffers
        e.write32(drv + 4, vxdemu.DEVNODE)
        for off in (8, 0xC, 0x10):
            e.write32(drv + off, 0)
        return m, drv

    def call(self, m, this, index, *args):
        """a method of the COM object at this, entry index of its vtable:
        stdcall, EAX back"""
        import vxdemu
        e = m.emu
        sp = vxdemu.STACK - 0x100
        e.write32(sp + 4, this)
        for i, a in enumerate(args):
            e.write32(sp + 8 + 4 * i, a)
        proc = e.read32(e.read32(this) + 4 * index)
        return e.run(proc, {"EBX": vxdemu.VM_SYS})["EAX"]

    def buffer(self, m, drv):
        """CreateSoundBuffer for 44.1 kHz 16-bit stereo: the buffer object"""
        import vxdemu
        e = m.emu
        wfx, out = vxdemu.LISTS + 0x900, vxdemu.LISTS + 0x920
        e.uc.mem_write(wfx, struct.pack("<HHIIHHH", 1, 2, 44100, 176400,
                                        4, 16, 0))
        e.write32(out, self.SIZE)
        self.assertEqual(self.call(m, drv, 7, wfx, 0, 0, out, out + 4,
                                   out + 8), 0)
        self.assertEqual(e.read32(out), self.SIZE)
        self.assertEqual(e.read32(out + 4), self.A)
        return e.read32(out + 8)

    def lock(self, m, buf, pos, length, flags=0):
        import vxdemu
        e, out = m.emu, vxdemu.LISTS + 0x940
        rc = self.call(m, buf, 3, out, out + 4, out + 8, out + 12, pos,
                       length, flags)
        return rc, tuple(e.read32(out + 4 * i) for i in range(4))

    def desc_flags(self, m, drv):
        import vxdemu
        e = m.emu
        e.uc.mem_write(vxdemu.BUFFER, bytes(0x240))
        self.assertEqual(self.call(m, drv, 3, vxdemu.BUFFER), 0)
        self.assertEqual(e.cstr(vxdemu.BUFFER + 0x104), "ES1869.VXD")
        return e.read32(vxdemu.BUFFER)

    def test_description_asks_for_lock(self):
        # DSDDESC_DOMMSYSTEMOPEN with DONTNEEDPRIMARYLOCK (8) in ESS's
        m, drv = self.machine_ds(False, 5)
        self.assertEqual(self.desc_flags(m, drv), 0x9)
        m, drv = self.machine_ds(True, 5)
        self.assertEqual(self.desc_flags(m, drv), 0x1)
        m, drv = self.machine_ds(True, 5, {(self.VXD, "DirectSoundLock"): "0"})
        self.assertEqual(self.desc_flags(m, drv), 0x9)

    def test_lock_in_two_pieces(self):
        m, drv = self.machine_ds(True, 5)
        buf = self.buffer(m, drv)
        self.assertEqual(self.lock(m, buf, 0x100, 0x200),
                         (0, (self.A + 0x100, 0x200, 0, 0)))
        self.assertEqual(self.lock(m, buf, 0x7F00, 0x200),
                         (0, (self.A + 0x7F00, 0x100, self.A, 0x100)))
        # more than the buffer: the buffer, from the position
        self.assertEqual(self.lock(m, buf, 0x10, 0x9000),
                         (0, (self.A + 0x10, 0x7FF0, self.A, 0x10)))
        # a position past the end wraps, and DSBLOCK_ENTIREBUFFER (2) is
        # the buffer from its start
        self.assertEqual(self.lock(m, buf, 0x8000, 4),
                         (0, (self.A, 4, 0, 0)))
        self.assertEqual(self.lock(m, buf, 0x100, 0x200, 2),
                         (0, (self.A, 0x8000, 0, 0)))
        # ESS's: not implemented, as the description said
        for ext, ini in ((False, None),
                         (True, {(self.VXD, "DirectSoundLock"): "0"})):
            m, drv = self.machine_ds(ext, 5, ini)
            buf = self.buffer(m, drv)
            self.assertEqual(self.lock(m, buf, 0x100, 0x200)[0],
                             self.E_NOTIMPL)
            self.assertEqual(self.call(m, buf, 4, self.A, 0x100, 0, 0),
                             self.E_NOTIMPL)

    def test_unlock_fills_the_16_bit_channels_buffer(self):
        m, drv = self.machine_ds(True, 5)
        buf = self.buffer(m, drv)
        e = m.emu
        head = bytes(range(0x100))
        tail = bytes(range(0xFF, -1, -1))
        e.uc.mem_write(self.A + 0x7F00, tail)
        e.uc.mem_write(self.A, head)
        self.assertEqual(self.call(m, buf, 4, self.A + 0x7F00, 0x100,
                                   self.A, 0x100), 0)
        self.assertEqual(bytes(e.uc.mem_read(self.B + 0xFE00, 0x200)),
                         words(tail))
        self.assertEqual(bytes(e.uc.mem_read(self.B, 0x200)), words(head))
        # nothing else was touched
        self.assertEqual(bytes(e.uc.mem_read(self.B + 0x200, 0xFC00)),
                         bytes(0xFC00))
        # a piece outside the buffer is refused and copied nowhere
        for piece in ((self.A + 0x8000, 0x10), (self.A - 0x10, 0x10),
                      (self.A + 0x7FF8, 0x10)):
            self.assertEqual(self.call(m, buf, 4, piece[0], piece[1], 0, 0),
                             self.DSERR_INVALIDPARAM)
        self.assertEqual(bytes(e.uc.mem_read(self.B + 0x200, 0xFC00)),
                         bytes(0xFC00))
        # an 8-bit channel plays DirectSound's buffer itself
        m, drv = self.machine_ds(True, 1)
        buf = self.buffer(m, drv)
        m.emu.uc.mem_write(self.A, head)
        self.assertEqual(self.call(m, buf, 4, self.A, 0x100, 0, 0), 0)
        self.assertEqual(bytes(m.emu.uc.mem_read(self.B, 0x200)),
                         bytes(0x200))

    def play(self, m, drv):
        """Play, with the buffer filled with a pattern first: the buffer
        object, and what the channel's buffer holds afterwards"""
        e = m.emu
        buf = self.buffer(m, drv)
        data = bytes((i * 7 + i // 256) & 0xFF for i in range(self.SIZE))
        e.uc.mem_write(self.A, data)
        self.assertEqual(self.call(m, buf, 10, 0, 0, 0), 0)
        self.assertEqual(e.read32(buf + 8), 1)      # playing
        return buf, data, bytes(e.uc.mem_read(self.B, 2 * self.SIZE))

    def test_play_without_the_time_out(self):
        m, drv = self.machine_ds(True, 5)
        buf, data, b = self.play(m, drv)
        self.assertEqual(b, words(data))        # the whole buffer, at once
        self.assertEqual(m.emu.timeouts, {})
        # playing twice is refused, as in ESS's
        self.assertEqual(self.call(m, buf, 10, 0, 0, 0), 0x80004005)
        # Stop is ESS's: the DMA stops, still no time-out
        self.assertEqual(self.call(m, buf, 11), 0)
        self.assertEqual(m.emu.read32(buf + 8), 0)
        self.assertEqual(m.emu.timeouts, {})
        # on an 8-bit channel the channel's buffer is never touched
        m, drv = self.machine_ds(True, 1)
        _buf, _data, b = self.play(m, drv)
        self.assertEqual(b, bytes(2 * self.SIZE))
        self.assertEqual(m.emu.timeouts, {})

    def test_ess_play_copies_from_a_time_out(self):
        # ESS's: the first 80 ms (14,112 bytes at 44.1 kHz 16-bit stereo),
        # then a time-out every 20 ms that copies 80 ms from the DMA's
        # position; the same with DirectSoundLock=0
        chunk = 44100 * 4 * 20 // 1000 * 4
        for ext, ini in ((False, None),
                         (True, {(self.VXD, "DirectSoundLock"): "0"})):
            with self.subTest(ext=ext):
                m, drv = self.machine_ds(ext, 5, ini)
                buf, data, b = self.play(m, drv)
                self.assertEqual(b[:2 * chunk], words(data[:chunk]))
                self.assertEqual(b[2 * chunk:], bytes(2 * self.SIZE - 2 * chunk))
                self.assertEqual([t[0] - m.hw.clock.us // 1000
                                  for t in m.emu.timeouts.values()], [20])
                m.advance(20)       # it ran: 80 ms more from where the
                pos = self.SIZE - m.emu.dma_count   # DMA is, and comes again
                self.assertEqual(bytes(m.emu.uc.mem_read(
                    self.B + 2 * pos, 0x200)), words(data[pos:pos + 0x100]))
                self.assertEqual(len(m.emu.timeouts), 1)
                self.assertEqual(self.call(m, buf, 11), 0)

    def test_as_ess_driver_with_the_key_off(self):
        """the port accesses, services and time-outs of a DirectSound
        playback are ESS's with every key at ESS's value"""
        runs = []
        for ext, ini in ((False, None), (True, self.ESS)):
            m, drv = self.machine_ds(ext, 5, ini)
            e = m.emu
            log, svc = len(m.hw.log), len(e.services)
            self.desc_flags(m, drv)
            buf, _data, b = self.play(m, drv)
            self.call(m, buf, 9, vxdemu_out(e), vxdemu_out(e) + 4)
            self.call(m, buf, 11)
            runs.append((m.hw.log[log:], [s for s in e.services[svc:]
                                          if s & 0xFFFF0000 == 0x00040000],
                         sorted(t[0] for t in e.timeouts.values()), b))
        self.assertEqual(runs[0], runs[1])

    def test_position_from_the_dma_count(self):
        # both cursors at the DMA's position, ESS's code in both builds
        for ext in (False, True):
            m, drv = self.machine_ds(ext, 5)
            buf, _data, _b = self.play(m, drv)
            e = m.emu
            out = vxdemu_out(e)
            self.assertEqual(self.call(m, buf, 9, out, out + 4), 0)
            play, write = e.read32(out), e.read32(out + 4)
            self.assertEqual(play, write)
            self.assertLess(play, self.SIZE)
            self.assertEqual(play, self.SIZE - (e.dma_count + 1))


def vxdemu_out(e):
    """scratch memory for a method's results"""
    import vxdemu
    return vxdemu.LISTS + 0x960


@unittest.skipUnless(HAVE_UNICORN and have_nasm(), "needs nasm and unicorn")
class Audio2ModeTest(VxDBuilds, unittest.TestCase):
    """The VxD's own Audio 2 start (L5_3594) and a VM taking the DSP set
    mixer 71h: ESS's driver 4x oversampling, the extended one no
    oversampling and both switched-capacitor filters bypassed."""

    def start(self, ext, old):
        import vxdemu
        m = self.machine(ext)
        m.hw.mixer[0x71] = old
        # demand transfers, as without "Single Mode DMA" (ADI 13h bit 0)
        m.emu.uc.mem_write(vxdemu.ADI + 0x13, b"\x01\x00")
        # cdecl: the Audio_Base the ADI is found by, the transfer count
        m.emu.write32(vxdemu.STACK - 0x100 + 4, 0x220)
        m.emu.write32(vxdemu.STACK - 0x100 + 8, 0x1000)
        m.emu.run(m.syms["L5_3594"], {"EBX": vxdemu.VM_SYS})
        return m.hw.mixer[0x71], m.hw.mixer[0x78]

    def test_audio2_start(self):
        for old in (0x00, 0x01, 0x10, 0x12, 0x20, 0x32):
            with self.subTest(old=hex(old)):
                self.assertEqual(self.start(False, old),
                                 (old | 0x12, 0x93))
                # bit 5 (48 kHz rates) and bit 0 stay, bit 1 as ESS's
                self.assertEqual(self.start(True, old),
                                 ((old | 0x0E) & ~0x10, 0x93))

    def test_acquire(self):
        import vxdemu
        for ext, want in ((False, 0x32), (True, 0x2E)):
            m = self.machine(ext)
            m.hw.mixer[0x71] = 0x30             # 4x left on, bit 5 set
            m.api(vxdemu.VM_SYS, 0x0002, EAX=0x220, EBX=1)
            self.assertEqual(m.hw.mixer[0x71], want, ext)


if __name__ == "__main__":
    unittest.main()
