# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Run a DOS program (an MZ .exe) in a CPU emulator in front of a card.

The program runs in real mode with the DOS and BIOS calls an Open Watcom
program makes as Python behind the interrupt hook: its console output, a
few files in memory, memory blocks, the date and time, vectors, Windows'
absence, the BIOS keyboard and the BIOS tick. The keyboard has the keys
given, or asks a person: keys(output), the console's text so far, gives
the key the person has pressed by now, or None.
The PIT's channel 0 counts from the card's clock in the mode the program
sets, the PIC holds the card's interrupt until the program unmasks it and
sends its EOI, and every other port is the card's (sbgame's cards, with
the DMA controllers behind them). An interrupt of the card goes into the
program as the CPU would: at an instruction boundary with IF set, through
the vector the program set.

With a TSRCard the program shares the first megabyte of esssb16.com's
machine, as a game does: the DMA reads its buffers there, its MCB chain
includes the TSR's block, in upper memory while the program links the
UMBs, and the trapped ports run the TSR's shims on their own CPU. With
`vxd`, the program runs in a Windows 98 DOS box, as far as int 2Fh tells,
where ES1869.VXD's API answers functions 0001 and
0400 (VXD_API.md) with vxd["adi"] and vxd["info"], AX, BX and CX, or None
for ESS's driver, which fails 0400, and 040F, Windows' clock, with
vxd["clock"], a function of the time in microseconds that gives EDX:EAX
at the PIT's rate, where the key is there. There the VM's
BIOS ticks come as Windows hands it its timer interrupts: with
`tick_lag`, a function of the time in microseconds, they count that many
microseconds behind the PIT, which is what a DOS box's ticks do while
Windows runs other VMs. With `umb`, (image, paragraphs), a
program is resident in upper memory, as LH loads one: its block joins the
MCB chain while the program links the UMBs (int 21h 5803h). With `emm386`,
(major, minor), EMM386 is loaded: DOS runs in V86 mode, which the
program's `smsw ax` shows, the EMMXXXX0 device (EMMQXXX0 with `noems`)
answers its version through IOCTL 4402h, and int 2Fh 4A15h traps ports
for the program, whose handler EMM386 calls at ring 0 (tsremu.EmmCpu) on
an access, with the card's ports as ring 0 reaches them (the card's
phys_in and phys_out, past EMM386's DMA translation).

usage: from dosrun import Dos; Dos(exe_bytes, card).run("/A")
"""

import datetime
import os
import struct
import sys

from unicorn import UC_HOOK_CODE, UC_MODE_16

sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))

from tsremu import Cpu, BufferMemory, EmmCpu, EmuError  # noqa: E402

IF = 0x0200
ZF = 0x0040
PSP = 0x2001                # the program's PSP, after the TSR's block
ENV = 0x1F00                # its environment
MCB = 0x2000                # its memory block's MCB
SIZE = 0x1DFE               # its block in paragraphs, room for essprobe
ALLOC = 0x4000              # the block int 21h 48h gives
ALLOC_MAX = 0x5000          # its paragraphs at most
LOL = 0x0090
PIT_HZ = 1193182
PIT_US = 4                  # a PIT access, with the loop around it
KEY_US = 20                 # the BIOS's look at the keyboard
VXD_PARA = 0x9F00           # ES1869.VXD's API entry: int E6h, retf
UMB_PARA = 0xC801           # the program in upper memory, its MCB before
INT_VXD = 0xE6
ADI_DEVNODE = 0x55
SMSW_AX = b"\x0F\x01\xE0"
EMM_SLOTS = 6               # EMM386's traps at most (4.48)


class _Ring0:
    """what EmmCpu takes of a machine: the first megabyte, and the card's
    ports as ring 0 reaches them"""

    def __init__(self, dos):
        self.memory = dos.memory
        self.sharers = []
        self.chip = self
        self.card = dos.card

    def inb(self, port):
        if hasattr(self.card, "phys_in"):
            return self.card.phys_in(port)
        return self.card.inp(port)

    def outb(self, port, v):
        if hasattr(self.card, "phys_out"):
            self.card.phys_out(port, v)
        else:
            self.card.out(port, v)


class Dos(Cpu):
    """the program, DOS and the BIOS; `files` are the files it wrote"""

    def __init__(self, exe, card, env="BLASTER=A220 I5 D1 H5 P330 T6",
                 keys="", memory=None, vxd=None, umb=None, emm386=None,
                 noems=False, tick_lag=None):
        tsr = getattr(card, "m", None)
        if memory is None and tsr is not None and hasattr(tsr, "memory"):
            memory = tsr.memory     # the TSR's machine: one first megabyte
        super().__init__(UC_MODE_16, None, memory)
        self.card = card
        self.person = keys if callable(keys) else None
        self.keys = [] if self.person else list(keys)
        self.output = ""
        self.files, self.handles = {}, {}
        self.pit_mode, self.pit_latch = 3, None
        self.pit_lsb = True
        self.pic_mask = [0xB8, 0xFF]    # timer, keyboard, cascade on
        self.in_service = False
        self.pending = False
        self.exit = None
        self.allocated = []
        self.alloc_at, self.alloc_last = ALLOC, None   # int 21h 48h's blocks
        self.tsr = tsr
        self.vxd, self.vxd_calls = vxd, []
        self.tick_lag, self.clock_calls = tick_lag, 0
        self.umb, self.umb_linked, self.umb_calls = umb, False, []
        self.emm386, self.noems = emm386, noems
        self.emm_traps, self.emm_calls = [], []     # 4A15h: dicts, (BX, SI)
        self.emm_fail = set()       # the 4A15h installs that fail (0, 1, ...)
        self.emm_keep = False       # EMM386 removes no trap (BX 1 refused)
        self.emm_ring0 = _Ring0(self)
        card.isr = self._raise
        if tsr is None:
            self.card_memory(card)
        self._load(exe, env)

    def card_memory(self, card):
        """the card's DMA reads the program's memory"""
        mem = BufferMemory(self.memory)
        if hasattr(card, "dma"):
            card.dma.memory = mem
            card.memory = mem

    def _load(self, exe, env):
        (_sig, last, pages, nrel, hdr, minalloc, _max, ss, sp, _csum, ip, cs,
         lfarlc) = struct.unpack("<2sHHHHHHHHHHHH", exe[:26])
        size = (pages - 1) * 512 + (last or 512)
        image = bytearray(exe[hdr * 16:size])
        seg = PSP + 0x10
        for i in range(nrel):
            off, rseg = struct.unpack_from("<HH", exe, lfarlc + 4 * i)
            at = rseg * 16 + off
            v = struct.unpack_from("<H", image, at)[0]
            struct.pack_into("<H", image, at, (v + seg) & 0xFFFF)
        self.put(seg * 16, bytes(image))
        if self.emm386 is not None:     # V86 mode: smsw ax reads PE set
            at = image.find(SMSW_AX)
            while at >= 0:
                self.uc.hook_add(UC_HOOK_CODE, self._smsw, None,
                                 seg * 16 + at, seg * 16 + at)
                at = image.find(SMSW_AX, at + 1)
        bss = seg * 16 + len(image)
        self.put(bss, bytes(min(minalloc * 16, 0x30000)))
        # the PSP, the environment, the memory blocks
        self.put(PSP * 16, b"\xCD\x20" + struct.pack("<H", PSP + SIZE))
        self.put(PSP * 16 + 0x2C, struct.pack("<H", ENV))
        e = env.encode("latin-1") + b"\0" if env else b""
        self.put(ENV * 16, e + b"\0" + struct.pack("<H", 1) +
                 b"C:\\SB16TEST.EXE\0")
        if self.tsr is None:
            self.put(LOL * 16, struct.pack("<H", MCB))
        self.mcb(MCB, b"M", PSP, SIZE)
        self.mcb(MCB + SIZE + 1, b"M", 0, ALLOC - MCB - SIZE - 3)
        self.mcb(ALLOC - 1, b"Z", 0, 0x1000)
        self.w16("ds", PSP)
        self.w16("es", PSP)
        self.w16("ss", seg + ss)
        self.w16("esp", sp)
        self.w16("cs", seg + cs)
        self.w16("eip", ip)
        self.w("eflags", IF | 2)
        self.bios_ticks(0)
        if self.vxd is not None:
            self.put(VXD_PARA * 16, bytes((0xCD, INT_VXD, 0xCB)))
        if self.umb is not None:
            image, paras = self.umb
            self.mcb(UMB_PARA - 1, b"M", UMB_PARA, paras)
            self.put(UMB_PARA * 16, image)
            self.mcb(UMB_PARA + paras, b"Z", 0, 0x100)

    def link_umbs(self, on):
        """the UMBs in the chain: the last block of conventional memory
        'M', followed by the system's block over the adapters' memory up to
        the first UMB's MCB; else 'Z' again"""
        last = ALLOC - 1
        kind = b"M" if on else b"Z"
        self.put(last * 16, kind)
        if on:
            hole = last + 0x1000 + 1
            self.mcb(hole, b"M", 0x0008, UMB_PARA - 1 - hole - 1)
        self.umb_linked = on

    def mcb(self, para, kind, owner, size):
        self.put(para * 16, kind + struct.pack("<HH", owner, size) +
                 b"\0" * 11)

    def tail(self, text):
        t = text.encode("latin-1")
        self.put(PSP * 16 + 0x80, bytes([len(t)]) + t + b"\r")

    # --- time and the card ---------------------------------------------------
    def now_us(self):
        c = self.card
        return c.clock.us if hasattr(c, "clock") else c.chip.clock.us

    def pit_count(self):
        clocks = self.tick_on()
        if self.pit_mode == 2:
            return (-clocks) & 0xFFFF
        return (-2 * clocks) & 0xFFFF

    def tick_on(self):
        """the BIOS's ticks to the time, as late as tick_lag has them: the
        PIT's clocks so far"""
        us = self.now_us()
        clocks = int(us * PIT_HZ / 1e6)
        late = int(self.tick_lag(us) * PIT_HZ / 1e6) if self.tick_lag else 0
        self.bios_ticks(max(clocks - late, 0) >> 16)
        return clocks

    def bios_ticks(self, n):
        self.put(0x46C, struct.pack("<I", n & 0xFFFFFFFF))

    def _raise(self, card):
        self.pending = True

    def _smsw(self, uc, addr, size, _user):
        """smsw ax in V86 mode: PE and ET set"""
        self.w16("eax", 0x0011)
        self.w16("eip", self.r16("eip") + len(SMSW_AX))

    def deliverable(self):
        irq = self.irq
        masked = (self.pic_mask[1] >> (irq - 8) & 1) or \
            (self.pic_mask[0] >> 2 & 1) if irq >= 8 else \
            self.pic_mask[0] >> irq & 1
        return self.pending and not self.in_service and not masked and \
            self.r("eflags") & IF

    # a pending interrupt waits for IF: the run goes on a few instructions
    # at a time until the CPU would take it
    def _after_io(self):
        if self.pending and not self.in_service:
            self.uc.emu_stop()

    def _in(self, uc, port, size, _user):
        pci = getattr(self.card, "pci", None)
        if pci is not None and pci.handles(port):   # the size a program asks
            self.card.wait(1)
            v = pci.read(port, size)
            self._after_io()
            return v
        if 0x40 <= port <= 0x43:
            self.card.wait(PIT_US)
            if port == 0x40:
                if self.pit_latch is None:
                    self.pit_latch = self.pit_count()
                v = self.pit_latch & 0xFF if self.pit_lsb else \
                    self.pit_latch >> 8
                if not self.pit_lsb:
                    self.pit_latch = None
                self.pit_lsb = not self.pit_lsb
            else:
                v = 0xFF
        elif port in (0x21, 0xA1):
            v = self.pic_mask[port == 0xA1]
        elif port in (0x20, 0xA0):
            v = 0
        elif self._emm_trap_of(port) is not None:
            al, cf = self._emm_call(port, None)
            v = self.emm_ring0.inb(port) if cf else al
        else:
            v = self.card.inp(port)
        self._after_io()
        return v

    def _out(self, uc, port, size, value, _user):
        pci = getattr(self.card, "pci", None)
        if pci is not None and pci.handles(port):
            self.card.wait(1)
            pci.write(port, size, value)
            self._after_io()
            return
        value &= 0xFF
        if 0x40 <= port <= 0x43:
            self.card.wait(PIT_US)
            if port == 0x43 and (value & 0xC0) == 0:
                if (value & 0x30) == 0:         # channel 0's latch
                    self.pit_latch, self.pit_lsb = self.pit_count(), True
                else:                           # its mode
                    self.pit_mode = (value >> 1) & 7
                    self.pit_latch, self.pit_lsb = None, True
        elif port in (0x21, 0xA1):
            self.pic_mask[port == 0xA1] = value
        elif port in (0x20, 0xA0):
            if value == 0x20 and port == 0x20:
                self.in_service = False
        elif self._emm_trap_of(port) is not None:
            _al, cf = self._emm_call(port, value)
            if cf:
                self.emm_ring0.outb(port, value)
        else:
            self.card.out(port, value)
        self._after_io()

    def _inject(self):
        """the card's interrupt: FLAGS, CS and IP pushed, IF and TF clear,
        CS:IP from the vector"""
        self.pending = False
        self.in_service = True
        vect = 0x70 + self.irq - 8 if self.irq >= 8 else 8 + self.irq
        ip, cs = struct.unpack("<HH", self.mem(vect * 4, 4))
        ss, sp = self.r16("ss"), self.r16("esp")
        flags = self.r("eflags") & 0xFFFF
        frame = struct.pack("<HHH", self.r16("eip"), self.r16("cs"), flags)
        sp = (sp - 6) & 0xFFFF
        self.put(ss * 16 + sp, frame)
        self.w16("esp", sp)
        self.w("eflags", self.r("eflags") & ~(IF | 0x0100))
        self.w16("cs", cs)
        self.w16("eip", ip)

    # --- the run -------------------------------------------------------------
    # every run has a count: unicorn adds its counting hook at the first and
    # removes it at a run without one, and blocks translated in between
    # would then run uncounted
    def run(self, tail="", irq=5):
        """the program until it exits; its exit code"""
        self.tail(tail)
        self.irq = irq
        while self.exit is None:
            waiting = self.pending and not self.in_service
            self.uc.emu_start(self.r16("cs") * 16 + self.r16("eip"), 0,
                              count=8 if waiting else 1 << 40)
            if self.exit is None and self.deliverable():
                self._inject()
        return self.exit

    # --- the interrupts --------------------------------------------------------
    def _intr(self, uc, intno, _user):
        if intno == 0x21:
            self._dos()
        elif intno == 0x2F:
            ax = self.r16("eax")
            if ax == 0x1600:
                self.w16("eax", 0x0A04 if self.vxd is not None else 0)
            elif ax == 0x1687:
                self.w16("eax", 0x8687)     # no DPMI host
            elif ax == 0x1684:
                box, bx = self.vxd is not None, self.r16("ebx")
                self.w16("es", VXD_PARA if box and bx == 0x3B07 else 0)
                self.w16("edi", 0)
            elif ax == 0x4A15 and self.emm386 is not None:
                self._emm_4a15()
        elif intno == INT_VXD:
            self._vxd_api()
        elif intno == 0x16:
            ah = self.r16("eax") >> 8
            flags = self.r("eflags")
            if self.person and not self.keys:
                k = self.person(self.output)
                if k:
                    self.keys.append(k)
            if ah in (0x01, 0x11):
                self.card.wait(KEY_US)
                self._after_io()
                if self.keys:
                    self.w16("eax", ord(self.keys[0]))
                    self.w("eflags", flags & ~ZF)
                else:
                    self.w("eflags", flags | ZF)
            elif ah in (0x00, 0x10):
                if not self.keys:
                    raise EmuError("the program waits for a key")
                self.w16("eax", ord(self.keys.pop(0)))
        elif intno == 0x1A:
            self.w16("ecx", 0)
            self.w16("edx", 0)
        else:
            raise EmuError("int %02Xh at %04x:%04x" % (
                intno, self.r16("cs"), self.r16("eip")))

    def _vxd_api(self):
        """ES1869.VXD's 0001, the first device's structure into ES:BX, as
        many bytes as its first dword says, and 0400 with the devnode in
        ECX; every call in vxd_calls, (DX, AX, ECX, the bytes asked), but
        040F's, the clock's, which clock_calls counts"""
        fn, ax, ecx = self.r16("edx"), self.r16("eax"), self.r("ecx")
        if fn == 0x040F:
            self._vxd_clock()
            return
        buf = self.r16("es") * 16 + self.r16("ebx")
        want = struct.unpack("<I", self.mem(buf, 4))[0] if fn == 1 else None
        self.vxd_calls.append((fn, ax, ecx, want))
        adi, info = self.vxd["adi"], self.vxd["info"]
        if fn == 0x0001 and ax == 0 and want <= 0xE9:
            self.put(buf, adi[:want])
            self.w16("eax", 1)
            self.carry(False)
        elif fn == 0x0400 and info is not None and ecx == struct.unpack_from(
                "<I", adi, ADI_DEVNODE)[0]:
            for reg, v in zip(("eax", "ebx", "ecx"), info):
                self.w16(reg, v)
            self.carry(False)
        else:
            self.carry(True)

    def _vxd_clock(self):
        """040F: EDX:EAX = vxd["clock"] of the time, VTD_Get_Real_Time's
        840 ns units; it fails without the key, as ESS's driver and the
        extension before 1.29 do"""
        clock = self.vxd.get("clock")
        if clock is None:
            self.carry(True)
            return
        self.clock_calls += 1
        self.card.wait(PIT_US)
        self.tick_on()
        t = int(clock(self.now_us())) & 0xFFFFFFFFFFFFFFFF
        self.w("eax", t & 0xFFFFFFFF)
        self.w("edx", t >> 32)
        self.carry(False)

    # --- EMM386's port traps ------------------------------------------------
    def _emm_device(self):
        return "EMMQXXX0" if self.noems else "EMMXXXX0"

    def _emm_4a15(self):
        """int 2Fh 4A15h: BX 0 traps CX ports, EDX's halves the last and the
        first, DS:SI their (port, handler) table, DI the bytes of DS that
        EMM386 maps at ring 0, and gives the handle in AX; BX 1 removes the
        trap of handle SI. CF set when refused"""
        bx, si = self.r16("ebx"), self.r16("esi")
        self.emm_calls.append((bx, si))
        if bx == 1:
            if self.emm_keep:
                self.carry(True)
                return
            for t in self.emm_traps:
                if t["handle"] == si:
                    self.emm_traps.remove(t)
                    self.carry(False)
                    return
            self.carry(True)
            return
        if bx != 0:
            self.carry(True)
            return
        edx, cx, ds = self.r("edx"), self.r16("ecx"), self.r16("ds")
        size = self.r16("edi")
        n = sum(1 for b, _s in self.emm_calls if b == 0) - 1
        if n in self.emm_fail or len(self.emm_traps) >= EMM_SLOTS:
            self.carry(True)
            return
        if si + 4 * cx > size:
            raise EmuError("the dispatch table (%04Xh-%04Xh) is beyond the "
                           "%04Xh bytes EMM386 maps" %
                           (si, si + 4 * cx - 1, size))
        for i in range(cx):
            port, handler = struct.unpack("<HH", self.mem(ds * 16 + si + 4 * i,
                                                          4))
            if handler >= size:
                raise EmuError("the handler of port %03Xh (%04Xh) is beyond "
                               "the %04Xh bytes EMM386 maps" %
                               (port, handler, size))
        handle = 1 + max([t["handle"] for t in self.emm_traps] + [0])
        self.emm_traps.append({"first": edx & 0xFFFF, "last": edx >> 16,
                               "count": cx, "ds": ds, "si": si, "size": size,
                               "handle": handle})
        self.w16("eax", handle)
        self.carry(False)

    def _emm_trap_of(self, port):
        for t in self.emm_traps:
            if t["first"] <= port <= t["last"]:
                return t
        return None

    def _emm_call(self, port, value):
        """EMM386 at a trapped access: its dispatch table searched where the
        program left it, the handler called at ring 0; (AL, CF), CF set when
        EMM386 is to do the access itself"""
        t = self._emm_trap_of(port)
        base = t["ds"] * 16
        for i in range(t["count"]):
            entry = t["si"] + 4 * i
            p, handler = struct.unpack("<HH", self.mem(base + entry, 4))
            if p == port:
                break
        else:
            return None, True
        if "cpu" not in t:
            t["cpu"] = EmmCpu(self.emm_ring0, t)
        return t["cpu"].call(handler, entry, port, value, 4)

    def _str(self, seg, off, n):
        return self.mem(seg * 16 + off, n)

    def _dos(self):
        ax = self.r16("eax")
        ah, al = ax >> 8, ax & 0xFF
        bx, cx, dx = self.r16("ebx"), self.r16("ecx"), self.r16("edx")
        ds = self.r16("ds")
        ok = self.carry
        if ah == 0x30:
            self.w16("eax", 0x0A07)     # DOS 7.10
            self.w16("ebx", 0)
        elif ax == 0x3306:
            self.w16("ebx", 0x0A07)
        elif ah == 0x33:
            self.w8("edx", 3 if al == 0x05 else 0)     # 3305h: booted from C:
        elif ah == 0x4A:
            ok(False)
        elif ah == 0x48:
            # one block after the other, the first at ALLOC, the last 'Z'
            self.allocated.append(bx)
            at = self.alloc_at
            size = max(bx, 0x1000) if at == ALLOC else bx
            if bx > ALLOC_MAX or at + size >= VXD_PARA:
                self.w16("eax", 8)
                self.w16("ebx", ALLOC_MAX)
                ok(True)
            else:
                if self.alloc_last is not None:
                    self.put((self.alloc_last - 1) * 16, b"M")
                self.mcb(at - 1, b"Z", PSP, size)
                self.alloc_last, self.alloc_at = at, at + size + 1
                self.w16("eax", at)
                ok(False)
        elif ah == 0x49:
            ok(False)
        elif ah == 0x35:
            ip, cs = struct.unpack("<HH", self.mem(al * 4, 4))
            self.w16("es", cs)
            self.w16("ebx", ip)
        elif ah == 0x25:
            self.put(al * 4, struct.pack("<HH", dx, ds))
        elif ah == 0x2A:
            d = datetime.date(2026, 10, 25)
            self.w16("ecx", d.year)
            self.w16("edx", (d.month << 8) | d.day)
            self.w8("eax", d.weekday())
        elif ah == 0x2C:
            self.w16("ecx", 0x0C00)
            self.w16("edx", 0)
        elif ah == 0x62:
            self.w16("ebx", PSP)
        elif ah == 0x52:
            self.w16("es", LOL)
            self.w16("ebx", 2)
        elif ah == 0x44:
            device = self.handles.get(bx, [None])[0] == self._emm_device()
            if al == 0x00:
                self.w16("edx", 0x80D3 if bx < 5 else
                         0xC0C0 if device else 0x0002)
                ok(False)
            elif al == 0x02 and device:
                at = ds * 16 + dx
                data = bytes(self.emm386) if self.mem(at, 1) == b"\x02" \
                    else bytes(6)       # subfunction 2: the version
                self.put(at, data[:cx])
                self.w16("eax", len(data[:cx]))
                ok(False)
            else:
                self.w16("eax", 1)
                ok(True)
        elif ah in (0x3C, 0x3D, 0x6C):
            if ah == 0x6C:
                name = self.cstr(ds * 16 + self.r16("esi"))
                create = bool(dx & 0x10) or bool(dx & 0x02)
            else:
                name = self.cstr(ds * 16 + dx)
                create = ah == 0x3C
            name = name.upper()
            if self.emm386 is not None and name == self._emm_device():
                h = 5 + len(self.handles)
                while h in self.handles:
                    h += 1
                self.handles[h] = [name, 0]
                self.w16("eax", h)
                if ah == 0x6C:
                    self.w16("ecx", 1)
                ok(False)
                return
            if not create and name not in self.files:
                self.w16("eax", 2)
                ok(True)
                return
            if create:
                self.files[name] = bytearray()
            h = 5 + len(self.handles)
            while h in self.handles:
                h += 1
            self.handles[h] = [name, 0]
            self.w16("eax", h)
            if ah == 0x6C:
                self.w16("ecx", 2 if create else 1)
            ok(False)
        elif ah == 0x3E:
            self.handles.pop(bx, None)
            ok(False)
        elif ah == 0x40:
            data = self._str(ds, dx, cx)
            if bx in (1, 2):
                self.output += data.decode("latin-1")
            else:
                f = self.handles[bx]
                buf = self.files[f[0]]
                buf[f[1]:f[1] + cx] = data
                f[1] += cx
            self.w16("eax", cx)
            ok(False)
        elif ah == 0x3F:
            f = self.handles.get(bx)
            if f is None:
                self.w16("eax", 0)
                ok(False)
                return
            data = self.files[f[0]][f[1]:f[1] + cx]
            self.put(ds * 16 + dx, bytes(data))
            f[1] += len(data)
            self.w16("eax", len(data))
            ok(False)
        elif ah == 0x42:
            f = self.handles[bx]
            pos = (cx << 16) | dx
            base = (0, f[1], len(self.files[f[0]]))[al]
            f[1] = base + pos
            self.w16("eax", f[1] & 0xFFFF)
            self.w16("edx", f[1] >> 16)
            ok(False)
        elif ah == 0x41:
            name = self.cstr(ds * 16 + dx).upper()
            if name in self.files:
                del self.files[name]
                ok(False)
            else:
                self.w16("eax", 2)
                ok(True)
        elif ah == 0x56:
            old = self.cstr(ds * 16 + dx).upper()
            new = self.cstr(self.r16("es") * 16 + self.r16("edi")).upper()
            if old not in self.files or new in self.files:
                self.w16("eax", 5)
                ok(True)
            else:
                self.files[new] = self.files.pop(old)
                ok(False)
        elif ah == 0x68:
            ok(False)
        elif ax == 0x5802:          # the UMB link
            self.w8("eax", int(self.umb_linked))
            ok(False)
        elif ax == 0x5803:
            self.umb_calls.append(bx)
            if self.umb is not None or getattr(self.tsr, "umbs", ()):
                self.link_umbs(bool(bx & 1))
            ok(False)
        elif ax == 0x6601:          # the code page: 437
            self.w16("ebx", 437)
            self.w16("edx", 437)
            ok(False)
        elif ax == 0x6300:          # the DBCS lead bytes: none
            self.put(0x510, b"\0\0")
            self.w16("ds", 0x0050)
            self.w16("esi", 0x0010)
            self.w8("eax", 0)
            ok(False)
        elif ah == 0x02:
            self.output += chr(dx & 0xFF)
        elif ah == 0x09:
            s = b""
            while True:
                c = self.mem(ds * 16 + dx + len(s), 1)
                if c == b"$":
                    break
                s += c
            self.output += s.decode("latin-1")
        elif ah == 0x0B:
            self.w8("eax", 0)
        elif ah == 0x19:
            self.w8("eax", 2)
        elif ah == 0x47:
            self.put(ds * 16 + self.r16("esi"), b"\0")
            ok(False)
        elif ah == 0x4C:
            self.exit = al
            self.uc.emu_stop()
        else:
            raise EmuError("int 21h AX=%04X at %04x:%04x" % (
                ax, self.r16("cs"), self.r16("eip")))
