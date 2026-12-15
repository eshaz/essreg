/*
 * The DOS side of sb16test and essprobe, see dosplat.h.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <bios.h>
#include <conio.h>
#include <ctype.h>
#include <dos.h>
#include <fcntl.h>
#include <i86.h>
#include <io.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "dosplat.h"

static int lock_depth;
static unsigned lock_flags;

static void(__interrupt __far *old_vect)(void);
static void (*irq_fn)(void);
static u8 irq_num, vect, irq_on_pic2, old_mask, hooked;
static u8 pit_mode2;
static u32 last_now;
static u8 clk_vxd;           // the clock is ES1869.VXD's (a Windows DOS box)
static u16 clk_seg, clk_off; // its API entry
static u16 clk_fl;           // the flags of its last call
static u32 clk_base;

static int report_fd = -1;
static int report_bad;
static char report_name[80];

static unsigned area_seg; // the DMA area's DOS block

static unsigned save_flags(void);
static void put_flags(unsigned f);
// clang-format off
#pragma aux save_flags = "pushf" "pop ax" "cli" value[ax];
#pragma aux put_flags = "push ax" "popf" parm[ax];
// clang-format on

void plat_lock(void) {
  unsigned f = save_flags();

  if (lock_depth++ == 0)
    lock_flags = f;
}

void plat_unlock(void) {
  if (--lock_depth == 0)
    put_flags(lock_flags);
}

// --- the clock ---------------------------------------------------------------

// ES1869.VXD's clock: function 040F of its register API (from the
// extension 1.29), EDX:EAX = VTD_Get_Real_Time, the time since Windows
// started in the PIT's 840 ns units; the low dword, and the call's flags in
// clk_fl. The handler's path reads it too, so every 32-bit register the
// call may change is kept and nothing takes the address of a local.
// clang-format off
static u32 vxd_time(void) {
  u16 lo = 0, hi = 0;

  _asm {
    push eax
    push ebx
    push ecx
    push edx
    push esi
    push edi
    push es
    push bp
    mov dx, 0x040F
    push clk_seg
    push clk_off
    mov bp, sp
    call dword ptr [bp]
    pop bp
    pop bp
    pop bp
    pushf
    pop clk_fl
    mov lo, ax
    shr eax, 16
    mov hi, ax
    pop es
    pop edi
    pop esi
    pop edx
    pop ecx
    pop ebx
    pop eax
  }
  return ((u32)hi << 16) | lo;
}
// clang-format on

// in a Windows DOS box, ES1869.VXD's API (int 2Fh 1684h, BX 3B07h), if its
// function 040F answers with CF clear: ESS's driver and the extension
// before 1.29 fail it
static int vxd_find(void) {
  union REGS r;
  struct SREGS sr;

  if (!plat_windows())
    return 0;
  segread(&sr);
  r.x.ax = 0x1684;
  r.x.bx = 0x3B07;
  r.x.di = 0;
  sr.es = 0;
  int86x(0x2F, &r, &r, &sr);
  if (sr.es == 0 && r.x.di == 0)
    return 0;
  clk_seg = sr.es;
  clk_off = r.x.di;
  clk_fl = 1;
  vxd_time();
  return !(clk_fl & 1);
}

// whether the VxD's clock keeps the rate of the VM's BIOS ticks over 8 of
// them within 40%, wider than the 3 ticks that a VM's late ticks can be
// off: a clock that doesn't move, or counts in other units, fails. 2 s of
// the clock at most, and 200,000 readings
static int vxd_holds(void) {
  volatile u32 __far *ticks = (volatile u32 __far *)MK_FP(0x40, 0x6C);
  u32 k0, t0, t, n;
  int edge = 0;

  k0 = *ticks;
  t0 = t = vxd_time();
  for (n = 0; n < 200000UL; n++) {
    t = vxd_time();
    if (clk_fl & 1)
      return 0;
    if (!edge && *ticks != k0) {
      edge = 1;
      k0 = *ticks;
      t0 = t;
    } else if (edge && *ticks - k0 >= 8)
      break;
    if (t - t0 > 2 * PLAT_PIT_HZ)
      return 0;
  }
  if (!edge || *ticks - k0 < 8)
    return 0;
  t -= t0;
  return t > 8UL * 65536 * 6 / 10 && t < 8UL * 65536 * 14 / 10;
}

int plat_pit_init(void) {
  unsigned f;
  int r = PLAT_CLK_PIT;

  if (vxd_find()) {
    if (vxd_holds()) {
      clk_base = vxd_time();
      clk_vxd = 1;
      return PLAT_CLK_VXD;
    }
    r = PLAT_CLK_SLIPS;
  }
  f = save_flags();
  outp(0x43, 0x34);
  outp(0x40, 0);
  outp(0x40, 0);
  put_flags(f);
  pit_mode2 = 1;
  return r;
}

void plat_pit_done(void) {
  unsigned f;

  clk_vxd = 0;
  if (!pit_mode2)
    return;
  f = save_flags();
  outp(0x43, 0x36);
  outp(0x40, 0);
  outp(0x40, 0);
  put_flags(f);
  pit_mode2 = 0;
}

// in 1.193 MHz ticks: ES1869.VXD's clock in a Windows DOS box, else the
// PIT's
// count and the BIOS's ticks, where a wrap whose tick the BIOS hasn't
// counted yet (its interrupt waits) is added. The interrupts stay off
// until last_now is written, which the handler's reading also writes.
u32 plat_now(void) {
  u32 ticks, t;
  u16 c;
  unsigned f;

  if (clk_vxd)
    return vxd_time() - clk_base;
  f = save_flags();
  ticks = *(u32 __far *)MK_FP(0x40, 0x6C);
  outp(0x43, 0x00);
  c = (u16)inp(0x40);
  c |= (u16)inp(0x40) << 8;
  t = (ticks << 16) + (u16)(0 - c);
  if ((s32)(t - last_now) < 0 && last_now - t < 0x18000UL)
    t += 0x10000UL;
  last_now = t;
  put_flags(f);
  return t;
}

// --- the card's interrupt ----------------------------------------------------

static void __interrupt __far plat_isr(void) {
  irq_fn();
  if (irq_on_pic2)
    outp(0xA0, 0x20);
  outp(0x20, 0x20);
}

void plat_irq_mask(int masked) {
  u16 port = irq_on_pic2 ? 0xA1 : 0x21;
  u8 bit = (u8)(1 << (irq_num & 7));

  if (masked)
    outp(port, inp(port) | bit);
  else
    outp(port, inp(port) & ~bit);
}

void plat_hook_irq(u8 irq, void (*fn)(void)) {
  irq_num = irq;
  irq_fn = fn;
  irq_on_pic2 = irq >= 8;
  vect = (u8)(irq_on_pic2 ? 0x70 + irq - 8 : 8 + irq);
  old_vect = _dos_getvect(vect);
  old_mask = (u8)inp(irq_on_pic2 ? 0xA1 : 0x21);
  _dos_setvect(vect, plat_isr);
  hooked = 1;
  plat_irq_mask(0);
}

void plat_unhook_irq(void) {
  u16 port;
  u8 bit;

  if (!hooked)
    return;
  port = irq_on_pic2 ? 0xA1 : 0x21;
  bit = (u8)(1 << (irq_num & 7));
  outp(port, (inp(port) & ~bit) | (old_mask & bit));
  _dos_setvect(vect, old_vect);
  hooked = 0;
}

// --- the keyboard ------------------------------------------------------------

int plat_key(void) { return _bios_keybrd(_KEYBRD_READ) & 0xFF; }

int plat_key_ready(void) { return _bios_keybrd(_KEYBRD_READY) != 0; }

// --- the files ---------------------------------------------------------------

static int report_with(const char *name, int how) {
  strncpy(report_name, name, sizeof(report_name) - 1);
  report_bad = 0;
  report_fd =
      open(report_name, O_WRONLY | O_CREAT | how | O_TEXT, S_IREAD | S_IWRITE);
  if (report_fd < 0)
    return 0;
  // on the disk at once: a machine that stops before the first line still
  // leaves the file, which says that the program got that far
  _commit(report_fd);
  return 1;
}

int plat_report_open(const char *name) { return report_with(name, O_TRUNC); }

int plat_report_append(const char *name) { return report_with(name, O_APPEND); }

void plat_line(const char *text) {
  static char buf[260];
  int n;

  if (report_fd < 0 || report_bad)
    return;
  n = (int)strlen(text);
  if (n > 256)
    n = 256;
  memcpy(buf, text, n);
  buf[n++] = '\n';
  if (write(report_fd, buf, n) != n) {
    report_bad = 1;
    printf("can't write %.60s: is the disk full?\n", report_name);
  }
  _commit(report_fd); // every line, for a machine that stops in a case
}

void plat_report_close(void) {
  if (report_fd < 0)
    return;
  _commit(report_fd);
  close(report_fd);
  report_fd = -1;
}

int plat_save(const char *tmp, const char *name, const u8 *head, u16 nhead,
              const u8 *data, u16 n) {
  int fd =
      open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY, S_IREAD | S_IWRITE);

  if (fd < 0)
    return 0;
  if (write(fd, head, nhead) != (int)nhead || write(fd, data, n) != (int)n) {
    close(fd);
    remove(tmp);
    return 0;
  }
  _commit(fd);
  if (close(fd) != 0) {
    remove(tmp);
    return 0;
  }
  remove(name);
  return rename(tmp, name) == 0;
}

// --- the machine -------------------------------------------------------------

void plat_blaster(struct plat_blaster *b) {
  const char *v = getenv("BLASTER"), *p;

  b->base = 0x220;
  b->irq = 5;
  b->dma8 = 1;
  b->dma16 = 5;
  b->mpu = 0x330;
  b->text[0] = 0;
  if (v == NULL)
    return;
  strncpy(b->text, v, sizeof(b->text) - 1);
  b->text[sizeof(b->text) - 1] = 0;
  for (p = v; *p;) {
    if (*p == ' ') { // between the fields
      p++;
      continue;
    }
    switch (toupper(*p)) {
    case 'A':
      b->base = (u16)strtoul(p + 1, NULL, 16);
      break;
    case 'I':
      b->irq = (u8)strtoul(p + 1, NULL, 10);
      break;
    case 'D':
      b->dma8 = (u8)strtoul(p + 1, NULL, 10);
      break;
    case 'H':
      b->dma16 = (u8)strtoul(p + 1, NULL, 10);
      break;
    case 'P':
      b->mpu = (u16)strtoul(p + 1, NULL, 16);
      break;
    }
    while (*p && *p != ' ') // past the field
      p++;
  }
  if (b->irq == 2)
    b->irq = 9;
  if (b->dma16 == b->dma8 || b->dma16 < 4 || b->dma16 > 7)
    b->dma16 = 0;
}

u32 plat_area(u32 bytes) {
  u32 a, next;

  if (_dos_allocmem((unsigned)((bytes * 2 + 15) >> 4), &area_seg) != 0) {
    area_seg = 0;
    return 0;
  }
  a = (u32)area_seg << 4;
  next = (a + 0xFFFFUL) & ~0xFFFFUL;
  return (a & 0xFFFFUL) + bytes <= 0x10000UL ? a : next;
}

void plat_area_free(void) {
  if (area_seg) {
    _dos_freemem(area_seg);
    area_seg = 0;
  }
}

int plat_device(const char *name) {
  int fd = open(name, O_RDONLY | O_BINARY);

  if (fd < 0)
    return 0;
  close(fd);
  return 1;
}

// esssb16's resident block: a program's own block with its signature at
// 103h, as its installed check finds it, also in upper memory (LH): the
// UMBs are linked into the chain while it looks, and the link put back
u16 plat_find_tsr(void) {
  union REGS r;
  struct SREGS sr;
  u16 mcb, owner, size, found = 0, link;
  const char __far *sig;

  r.x.ax = 0x5802;
  intdos(&r, &r);
  link = r.x.cflag ? 0xFFFF : r.h.al;
  if (link != 0xFFFF) {
    r.x.ax = 0x5803;
    r.x.bx = 1;
    intdos(&r, &r);
  }
  segread(&sr);
  r.h.ah = 0x52;
  intdosx(&r, &r, &sr);
  mcb = *(u16 __far *)MK_FP(sr.es, r.x.bx - 2);
  for (;;) {
    char kind = *(char __far *)MK_FP(mcb, 0);
    if (kind != 'M' && kind != 'Z')
      break;
    owner = *(u16 __far *)MK_FP(mcb, 1);
    size = *(u16 __far *)MK_FP(mcb, 3);
    if (owner == mcb + 1 && size >= 0x20) {
      sig = (const char __far *)MK_FP(owner, 0x103);
      if (_fmemcmp(sig, "ESSSB16", 8) == 0 && owner != _psp) {
        found = owner;
        break;
      }
    }
    if (kind == 'Z')
      break;
    mcb = (u16)(mcb + size + 1);
  }
  if (link != 0xFFFF) {
    r.x.ax = 0x5803;
    r.x.bx = link;
    intdos(&r, &r);
  }
  return found;
}

u16 plat_windows(void) {
  union REGS r;

  r.x.ax = 0x1600;
  int86(0x2F, &r, &r);
  if (r.h.al == 0 || r.h.al == 0x80)
    return 0;
  return (u16)((r.h.al << 8) | r.h.ah);
}
