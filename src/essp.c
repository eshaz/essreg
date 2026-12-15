/*
 * essprobe's cases, see essp.h.
 *
 * Notes:
 *
 * A case starts from the chip's own reset (Audio_Base+6 = 3, which clears
 * the FIFO too) and Extended mode, programs what its spec says, plays for
 * its time while the DMA counts are sampled, and ends with a reset, so
 * that nothing of it is left for the next. What the cases change outside
 * the chip's volatile registers goes to the restore list first (the
 * mixer, the audio device's PnP registers, the interrupt mask, the VGA
 * DAC), and comes back at the end. The DMA counts are read past the
 * memory manager where the platform has a window, else as a game reads
 * them. The rates the cases ask for are computed with the clocks the
 * first report measured, 793.8 and 396.9 kHz for A1h, 793.8 and 768 kHz
 * for 70h; the meas group checks what the drivers' fixes rest on against
 * what Linux's driver and the probe measured (the 768 kHz clock at
 * 768,193.5 Hz, the music DAC at 49,612.5 Hz, the ADC clean up to 52,920
 * Hz).
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <math.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "essp.h"
#include "piix4.h"
#include "sbtsound.h"
#include "tears.h"

#ifdef ESS_HOST
#define esp_vfmt vsnprintf
#else
#define esp_vfmt _vbprintf
#endif

#define F16 SND_F16
#define FST SND_FST
#define FSG SND_FSG

enum { R_PASS, R_FAIL, R_KNOWN, R_INFO, R_SKIP };
static const char *const rname[] = {"PASS", "FAIL", "KNOWN", "INFO", "SKIP"};

static const struct esp_hal *H;
static const struct esp_card *C;
static unsigned O;
static u16 B;      // Audio_Base
static u16 cfg;    // Config_Base, 0 if unknown
static u8 irq;     // the audio interrupt (PnP 70h)
static u8 dma1;    // Audio 1's channel (PnP 74h)
static u8 dma2;    // Audio 2's (PnP 75h), 4 for none
static u8 pins[4]; // the channels the card's DMA pins are wired to (23h, 24h)
static int window; // the platform has a window on the real ports
static int stop_now;

static u16 counts[5];
static char failed[12][24];
static u16 nfailed;
static char text[260];
static u16 sound_no; // the recorded sounds so far

static u32 rec_t0; // the clock as the start marker began

// the DMA area's parts, from C->area
#define G_A 0x0000UL  // guard, 4 KB
#define BUF1 0x1000UL // Audio 1's buffer, 16 KB
#define G_B 0x5000UL  // guard
#define BUF2 0x6000UL // Audio 2's, 32 KB (a 16-bit channel's words)
#define G_C 0xE000UL  // guard
#define SCR 0xF000UL  // what a transfer the wrong way round writes
#define GUARD 0x1000U
#define BUF1_MAX 0x4000U
#define BUF2_MAX 0x8000U

// the 8237's modes, the channel's bits 1:0 clear
#define DMA_SINGLE 0x40
#define DMA_DEMAND 0x00
#define DMA_BLOCK 0x80
#define DMA_AUTO 0x10
#define DMA_READ 0x08  // from memory: playback
#define DMA_WRITE 0x04 // into memory

static const u8 page_port[8] = {0x87, 0x83, 0x81, 0x82, 0x8F, 0x8B, 0x89, 0x8A};

// --- the report --------------------------------------------------------------

static void put(const char *fmt, ...) {
  va_list ap;

  va_start(ap, fmt);
  esp_vfmt(text, sizeof(text), fmt, ap);
  va_end(ap);
  H->line(text);
}

static void say(const char *s) {
  if (H->say != NULL)
    H->say(s);
}

static void section(const char *name, const char *what) {
  put("");
  put("[%s] %s", name, what);
  say(what);
}

static void res(const char *id, int r, const char *fmt, ...) {
  va_list ap;
  int n;

  n = sprintf(text, "%-20s %-5s ", id, rname[r]);
  va_start(ap, fmt);
  esp_vfmt(text + n, sizeof(text) - n, fmt, ap);
  va_end(ap);
  H->line(text);
  counts[r]++;
  if (r == R_FAIL && nfailed < ESS_ARRAY_SIZE(failed)) {
    strncpy(failed[nfailed], id, sizeof(failed[0]) - 1);
    failed[nfailed][sizeof(failed[0]) - 1] = 0;
    nfailed++;
  }
}

// --- time --------------------------------------------------------------------

static u32 tk(u32 us) { return (u32)((double)us * (double)C->hz / 1e6 + 0.5); }

static u32 us_of(u32 t) { return (u32)((double)t * 1e6 / (double)C->hz + 0.5); }

static u32 since(u32 t0) { return (H->now() - t0) & 0xFFFFFFFFUL; }

static int escaped(void) {
  if (!stop_now && H->esc != NULL && H->esc())
    stop_now = 1;
  return stop_now;
}

// time passes; 0 if the person stopped
static int pass_time(u32 us) {
  u32 t0 = H->now(), n = tk(us);

  while (since(t0) < n) {
    H->idle();
    if (escaped())
      return 0;
  }
  return 1;
}

// --- the chip ----------------------------------------------------------------

// a byte to the command port, once it takes one: 0, or -1 after 20 ms
static int dsp_out(u8 v) {
  u32 t0 = H->now(), lim = tk(20000);

  while (H->inb((u16)(B + 0x0C)) & 0x80) {
    if (since(t0) > lim)
      return -1;
    H->idle();
  }
  H->outb((u16)(B + 0x0C), v);
  return 0;
}

// a byte from the read port, once there is one, or -1
static int dsp_in(u32 us) {
  u32 t0 = H->now(), lim = tk(us);

  while (!(H->inb((u16)(B + 0x0E)) & 0x80)) {
    if (since(t0) > lim)
      return -1;
    H->idle();
  }
  return H->inb((u16)(B + 0x0A));
}

// the chip's reset: +6 = kind (3 Extended, the FIFO too; 1 Compatibility),
// a few microseconds, 0, then its AAh; 1 if it answered
static int chip_reset(u8 kind) {
  u32 t0;
  int i, v;

  H->outb((u16)(B + 6), kind);
  t0 = H->now();
  while (since(t0) < tk(10))
    H->idle();
  H->outb((u16)(B + 6), 0);
  for (i = 0; i < 4; i++) {
    v = dsp_in(20000);
    if (v == 0xAA)
      return 1;
    if (v < 0)
      break;
  }
  return 0;
}

// Audio 1's FIFO emptied (+6 bit 1, DS p.48)
static void fifo_reset(void) {
  H->outb((u16)(B + 6), 2);
  H->outb((u16)(B + 6), 0);
}

static int ext_on(void) { return dsp_out(0xC6); }

// a controller register (A0h-BFh) in Extended mode
static void reg_w(u8 reg, u8 v) {
  dsp_out(reg);
  dsp_out(v);
}

static int reg_r(u8 reg) {
  if (dsp_out(0xC0) < 0 || dsp_out(reg) < 0)
    return -1;
  return dsp_in(20000);
}

static u8 mix_r(u8 reg) {
  u8 v;

  H->lock();
  H->outb((u16)(B + 4), reg);
  v = H->inb((u16)(B + 5));
  H->unlock();
  return v;
}

static u8 cfg_r(u8 off) { return cfg ? H->inb((u16)(cfg + off)) : 0xFF; }

// a PnP register through the configuration port (LDN 0xFF: card level),
// the index and the logical device put back; -1 without the port
static int pnp_r(u8 ldn, u8 reg) {
  u8 old_index, old_ldn, v;

  if (cfg == 0)
    return -1;
  H->lock();
  old_index = H->inb(cfg);
  H->outb(cfg, 0x07);
  old_ldn = H->inb((u16)(cfg + 1));
  if (ldn != 0xFF)
    H->outb((u16)(cfg + 1), ldn);
  H->outb(cfg, reg);
  v = H->inb((u16)(cfg + 1));
  H->outb(cfg, 0x07);
  H->outb((u16)(cfg + 1), old_ldn);
  H->outb(cfg, old_index);
  H->unlock();
  return v;
}

// --- the restore list --------------------------------------------------------

static u8 keep[ESP_KEEP];
static u16 nkeep;

static int kept(u8 kind, u8 index) {
  u16 i = 0;

  while (i < nkeep) {
    if (keep[i] == kind && keep[i + 1] == index)
      return 1;
    i = (u16)(i + (keep[i] == ESP_K_DAC ? 5 : 3));
  }
  return 0;
}

static void keep_add(u8 kind, u8 index, const u8 *v, u16 n) {
  u16 i;

  if (kept(kind, index) || nkeep + 2 + n > ESP_KEEP)
    return;
  keep[nkeep++] = kind;
  keep[nkeep++] = index;
  for (i = 0; i < n; i++)
    keep[nkeep++] = v[i];
  if (H->keep != NULL)
    H->keep(keep, nkeep);
}

static void mix_w(u8 reg, u8 v) {
  u8 old;

  if (!kept(ESP_K_MIXER, reg) && reg != 0x00) {
    old = mix_r(reg);
    keep_add(ESP_K_MIXER, reg, &old, 1);
  }
  H->lock();
  H->outb((u16)(B + 4), reg);
  H->outb((u16)(B + 5), v);
  H->unlock();
}

static void pnp_w(u8 reg, u8 v) {
  int old = pnp_r(1, reg);
  u8 o;

  if (old < 0)
    return;
  o = (u8)old;
  keep_add(ESP_K_PNP, reg, &o, 1);
  H->lock();
  H->outb(cfg, 0x07);
  H->outb((u16)(cfg + 1), 1);
  H->outb(cfg, reg);
  H->outb((u16)(cfg + 1), v);
  H->unlock();
}

static void cfg_w(u8 off, u8 v) {
  u8 old;

  if (!cfg)
    return;
  old = cfg_r(off);
  keep_add(ESP_K_CONFIG, off, &old, 1);
  H->outb((u16)(cfg + off), v);
}

static void dac_get(u8 i, u8 *rgb) {
  H->lock();
  H->outb(0x3C7, i);
  rgb[0] = H->inb(0x3C9);
  rgb[1] = H->inb(0x3C9);
  rgb[2] = H->inb(0x3C9);
  H->unlock();
}

static void dac_put(u8 i, const u8 *rgb) {
  H->lock();
  H->outb(0x3C8, i);
  H->outb(0x3C9, rgb[0]);
  H->outb(0x3C9, rgb[1]);
  H->outb(0x3C9, rgb[2]);
  H->unlock();
}

// everything back as it was, the last change first
static void restore_all(void) {
  static u16 at[ESP_KEEP / 3];
  u16 i = 0, n = 0;
  u8 *e;

  while (i < nkeep && n < ESS_ARRAY_SIZE(at)) {
    at[n++] = i;
    i = (u16)(i + (keep[i] == ESP_K_DAC ? 5 : 3));
  }
  while (n--) {
    e = keep + at[n];
    switch (e[0]) {
    case ESP_K_MIXER:
      H->lock();
      H->outb((u16)(B + 4), e[1]);
      H->outb((u16)(B + 5), e[2]);
      H->unlock();
      break;
    case ESP_K_PNP:
      H->lock();
      H->outb(cfg, 0x07);
      H->outb((u16)(cfg + 1), 1);
      H->outb(cfg, e[1]);
      H->outb((u16)(cfg + 1), e[2]);
      H->unlock();
      break;
    case ESP_K_CONFIG:
      H->outb((u16)(cfg + e[1]), e[2]);
      break;
    case ESP_K_DAC:
      dac_put(e[1], e + 2);
      break;
    case ESP_K_TYPEF:
      if (H->bridge_set != NULL) {
        u8 r[2];
        H->bridge_set(e[1], e[2], r);
      }
      break;
    }
  }
  nkeep = 0;
  if (H->keep != NULL)
    H->keep(keep, 0);
}

// --- the DMA controllers -----------------------------------------------------

static u16 ff_port(u8 ch) { return ch >= 4 ? 0xD8 : 0x0C; }
static u16 mask_port(u8 ch) { return ch >= 4 ? 0xD4 : 0x0A; }
static u16 mode_port(u8 ch) { return ch >= 4 ? 0xD6 : 0x0B; }
static u16 addr_port(u8 ch) {
  return (u16)(ch >= 4 ? 0xC0 + 4 * (ch - 4) : 2 * ch);
}
static u16 count_port(u8 ch) {
  return (u16)(ch >= 4 ? 0xC2 + 4 * (ch - 4) : 2 * ch + 1);
}

static void dma_mask(u8 ch, int masked) {
  H->outb(mask_port(ch), (u8)((masked ? 4 : 0) | (ch & 3)));
}

// a channel for bytes at addr in mode (DMA_*), in Creative's order, still
// masked unless unmask; a 16-bit channel's address and count in words
static void dma_set(u8 ch, u32 addr, u32 bytes, u8 mode, int unmask) {
  u16 a, n;
  u8 page;

  if (ch >= 4) {
    a = (u16)((addr >> 1) & 0xFFFF);
    n = (u16)((bytes >> 1) - 1);
    page = (u8)((addr >> 16) & 0xFE);
  } else {
    a = (u16)(addr & 0xFFFF);
    n = (u16)(bytes - 1);
    page = (u8)(addr >> 16);
  }
  H->lock();
  dma_mask(ch, 1);
  H->outb(mode_port(ch), (u8)(mode | (ch & 3)));
  H->outb(ff_port(ch), 0);
  H->outb(addr_port(ch), (u8)a);
  H->outb(addr_port(ch), (u8)(a >> 8));
  H->outb(page_port[ch], page);
  H->outb(count_port(ch), (u8)n);
  H->outb(count_port(ch), (u8)(n >> 8));
  if (unmask)
    dma_mask(ch, 0);
  H->unlock();
}

// the count and address as a program reads them, twice until they agree
static void dma_read(u8 ch, u16 *count, u16 *addr) {
  u16 c1, c2 = 0, a1 = 0;
  int i;

  for (i = 0; i < 4; i++) {
    H->lock();
    H->outb(ff_port(ch), 0);
    a1 = H->inb(addr_port(ch));
    a1 |= (u16)(H->inb(addr_port(ch)) << 8);
    c1 = H->inb(count_port(ch));
    c1 |= (u16)(H->inb(count_port(ch)) << 8);
    H->outb(ff_port(ch), 0);
    c2 = H->inb(count_port(ch));
    c2 |= (u16)(H->inb(count_port(ch)) << 8);
    H->unlock();
    if ((u16)(c1 - c2) <= 0x40)
      break;
  }
  *count = c2;
  if (addr != NULL)
    *addr = a1;
}

// an entry of a window's list
static void io_add(struct esp_io *io, u16 *n, u8 kind, u16 port, u8 v) {
  io[*n].kind = kind;
  io[*n].port = port;
  io[*n].value = v;
  (*n)++;
}

// the same past the memory manager, the count read twice until the two
// agree, as its bytes can change between the reads: 0 without a window
static int dma_phys(u8 ch, u16 *count, u16 *addr, u8 *page) {
  static struct esp_io io[10];
  u16 n, c1, c2 = 0;
  int i;

  if (!window)
    return 0;
  for (i = 0; i < 4; i++) {
    n = 0;
    io_add(io, &n, ESP_OUT, ff_port(ch), 0);
    io_add(io, &n, ESP_IN, addr_port(ch), 0);
    io_add(io, &n, ESP_IN, addr_port(ch), 0);
    io_add(io, &n, ESP_IN, count_port(ch), 0);
    io_add(io, &n, ESP_IN, count_port(ch), 0);
    io_add(io, &n, ESP_IN, page_port[ch], 0);
    io_add(io, &n, ESP_OUT, ff_port(ch), 0);
    io_add(io, &n, ESP_IN, count_port(ch), 0);
    io_add(io, &n, ESP_IN, count_port(ch), 0);
    if (!H->phys(io, n))
      return 0;
    c1 = (u16)(io[3].value | (io[4].value << 8));
    c2 = (u16)(io[7].value | (io[8].value << 8));
    if ((u16)(c1 - c2) <= 0x40)
      break;
  }
  if (addr != NULL)
    *addr = (u16)(io[1].value | (io[2].value << 8));
  if (count != NULL)
    *count = c2;
  if (page != NULL)
    *page = io[5].value;
  return 1;
}

// the count a case measures: past the memory manager where it can
static u16 dma_left(u8 ch) {
  u16 c;

  if (dma_phys(ch, &c, NULL, NULL))
    return c;
  dma_read(ch, &c, NULL);
  return c;
}

// --- the samples -------------------------------------------------------------

static void mem_poke(u32 addr, const u8 *src, u16 n) { H->poke(addr, src, n); }

static u16 frame_bytes(u8 fmt) {
  return (u16)(((fmt & F16) ? 2 : 1) * ((fmt & FST) ? 2 : 1));
}

// a tone's frames at addr; spread: each byte into a word's low byte, as
// Audio 2 takes them from a 16-bit channel
static void put_tone(u32 addr, u16 frames, u8 fmt, struct snd_tone *t,
                     int spread) {
  static u8 buf[256];
  u16 i = 0, f, w;
  int c, chans = (fmt & FST) ? 2 : 1, j, k;
  u8 b[2];
  s16 s;

  for (f = 0; f < frames; f++) {
    for (c = 0; c < chans; c++) {
      s = snd_next(t, c);
      w = (u16)s;
      if (fmt & F16) {
        if (!(fmt & FSG))
          w ^= 0x8000;
        b[0] = (u8)w;
        b[1] = (u8)(w >> 8);
        k = 2;
      } else {
        w >>= 8;
        if (!(fmt & FSG))
          w ^= 0x80;
        b[0] = (u8)w;
        k = 1;
      }
      for (j = 0; j < k; j++) {
        buf[i++] = b[j];
        if (spread)
          buf[i++] = 0;
      }
    }
    if (i >= sizeof(buf) - 8) {
      H->poke(addr, buf, i);
      addr += i;
      i = 0;
    }
  }
  if (i)
    H->poke(addr, buf, i);
}

// guards: a pattern in the area's gaps, and how many bytes of it changed
static u8 guard_byte(u16 i, u8 which) { return (u8)(0x5A ^ i ^ (which << 6)); }

static void guards_set(void) {
  static u8 buf[256];
  static const u32 at[3] = {G_A, G_B, G_C};
  u16 g, i, j;

  for (g = 0; g < 3; g++)
    for (i = 0; i < GUARD; i = (u16)(i + sizeof(buf))) {
      for (j = 0; j < sizeof(buf); j++)
        buf[j] = guard_byte((u16)(i + j), (u8)g);
      H->poke(C->area + at[g] + i, buf, sizeof(buf));
    }
}

// the bytes that changed, and the first's offset in the area
static u16 guards_check(u32 *first) {
  static u8 buf[256];
  static const u32 at[3] = {G_A, G_B, G_C};
  u16 g, i, j, n = 0;

  *first = 0;
  for (g = 0; g < 3; g++)
    for (i = 0; i < GUARD; i = (u16)(i + sizeof(buf))) {
      H->peek(C->area + at[g] + i, buf, sizeof(buf));
      for (j = 0; j < sizeof(buf); j++)
        if (buf[j] != guard_byte((u16)(i + j), (u8)g)) {
          if (!n)
            *first = at[g] + i + j;
          n++;
        }
    }
  return n;
}

// --- the rates ---------------------------------------------------------------

#define A1_HI 793800.0 // A1h's clocks, as the first report measured them
#define A1_LO 396900.0
#define A2_HI 793800.0 // 70h's: bit 7 clear
#define A2_768 768000.0

static double rnd(double x) { return floor(x + 0.5); }

// ES1869.DRV's filter dividers for playback (DGROUP 4Eh, which 6:2308
// takes unless its flag says recording) for the 793.8 kHz clock's
// divisors 18-35
static const u8 filter_play[18] = {3, 5, 5, 5, 6, 6, 6, 7, 7,
                                   7, 7, 8, 8, 8, 8, 9, 9, 9};

// A1h and A2h for rate: clk 1 the low clock, 2 the high one, 0 as the
// rate needs (the high one above 22050 Hz); the rate they give
static double a1_regs(double rate, u8 clk, u8 *a1, u8 *a2) {
  double d, got, f;

  if (clk == 1 || (clk == 0 && rate <= 22050)) {
    d = rnd(A1_LO / rate);
    if (d < 1)
      d = 1;
    if (d > 128)
      d = 128;
    *a1 = (u8)(128 - d);
    got = A1_LO / d;
  } else {
    d = rnd(A1_HI / rate);
    if (d < 1)
      d = 1;
    if (d > 128)
      d = 128;
    *a1 = (u8)(256 - d);
    got = A1_HI / d;
  }
  if (*a1 & 0x80 && d >= 18 && d <= 35)
    f = filter_play[(int)d - 18];
  else
    f = rnd(199606.6 / got);
  *a2 = (u8)(256 - f);
  return got;
}

// 70h and 72h: the clock that comes nearer, the divisor 128 at most
static double a2_regs(double rate, u8 *r70, u8 *r72) {
  double d1 = rnd(A2_HI / rate), d2 = rnd(A2_768 / rate), got;

  if (d1 > 128)
    d1 = 128;
  if (d2 > 128)
    d2 = 128;
  if (fabs(A2_768 / d2 - rate) < fabs(A2_HI / d1 - rate)) {
    *r70 = (u8)(0x80 | ((128 - (int)d2) & 0x7F));
    got = A2_768 / d2;
  } else {
    *r70 = (u8)((128 - (int)d1) & 0x7F);
    got = A2_HI / d1;
  }
  *r72 = rate >= 44100 ? 0xFD : (u8)(256 - rnd(199606.6 / got));
  return got;
}

// --- the interrupts ----------------------------------------------------------

static volatile u16 n1, n2;    // Audio 1's and Audio 2's interrupts
static volatile u32 t1a, t1b;  // the first and the last of Audio 1's
static volatile u32 t2a, t2b;  // and of Audio 2's
static volatile u8 ack1, ack2; // the handler acknowledges them
static volatile u16 nother;    // the card's line, from neither
static volatile u8 irq_ready;  // the handler may touch the chip
static u16 mpu;                // the MPU-401's base (LDN 1 64h, 65h), 0: off
static volatile u16 nmpu;      // the MPU-401's interrupts (Config_Base+6
static volatile u8 mpu_st;     // bit 3), +6 at the first of them, and after
static volatile u8 mpu_after;  // the handler read the bytes
static volatile u32 mpu_ta, mpu_tb; // the first and the last of them
static volatile u8 mpu_in[96];      // the bytes the handler read
static volatile u16 mpu_n;

void esp_irq(void) {
  u8 st, idx, v;
  u32 t;

  if (!irq_ready)
    return;
  st = cfg ? H->inb((u16)(cfg + 6)) : 0x03;
  t = H->now();
  if (st & 0x01) {
    if (!n1)
      t1a = t;
    t1b = t;
    n1++;
    if (ack1)
      H->inb((u16)(B + 0x0E));
  }
  if (st & 0x02) {
    idx = H->inb((u16)(B + 4));
    H->outb((u16)(B + 4), 0x7A);
    v = H->inb((u16)(B + 5));
    if (v & 0x80) {
      if (!n2)
        t2a = t;
      t2b = t;
      n2++;
      if (ack2)
        H->outb((u16)(B + 5), (u8)(v & 0x7F));
    }
    H->outb((u16)(B + 4), idx);
  }
  // the MPU-401's request: its bytes read until it has none, so that the
  // shared line drops (Config_Base+6 bit 3, through mixer 64h bit 6)
  if ((st & 0x08) && mpu) {
    if (!nmpu) {
      mpu_st = st;
      mpu_ta = t;
    }
    mpu_tb = t;
    nmpu++;
    for (idx = 0; idx < 16 && !(H->inb((u16)(mpu + 1)) & 0x80); idx++) {
      v = H->inb(mpu);
      if (mpu_n < sizeof(mpu_in))
        mpu_in[mpu_n++] = v;
    }
    mpu_after = H->inb((u16)(cfg + 6));
  }
  if (!(st & 0x0B))
    nother++;
}

static void irq_clear(void) {
  H->lock();
  n1 = n2 = nother = 0;
  t1a = t1b = t2a = t2b = 0;
  nmpu = mpu_n = 0;
  mpu_st = mpu_after = 0;
  mpu_ta = mpu_tb = 0;
  H->unlock();
}

// a block's period in ms from an engine's interrupts, the first left out,
// which the FIFO brings early; 0 for fewer than three
static double irq_ms(u16 n, u32 ta, u32 tb) {
  if (n < 3)
    return 0;
  return (double)us_of((tb - ta) & 0xFFFFFFFFUL) / 1000.0 / (n - 1);
}

// --- the cases ---------------------------------------------------------------

// what runs a case
enum {
  RUN_PLAY,    // the engines play a tone (a1, a2, both)
  RUN_MACHINE, // the platform's lines about the machine
  RUN_CARD,    // the card's identity and its PnP registers
  RUN_MIXER,   // the registers as the program found them
  RUN_DMA,     // the DMA controllers as found
  RUN_RST,     // what a reset clears
  RUN_REACH,   // when a program's DMA programming reaches the 8237
  RUN_READ,    // what a program reads of a channel while it moves
  RUN_FF,      // whether the memory manager's flip-flop is its own
  RUN_CROSS,   // a buffer across a page: the memory manager's own buffer
  RUN_STALE,   // a channel carried over before or after its unmask
  RUN_LOAD,    // what the engines do to the CPU, the VGA, memory
  RUN_STREAM,  // a game's refills behind the count
  RUN_MIRROR,  // the same through a channel carried over, as esssb16 does
  RUN_MASK,    // when a program's mask and unmask reach the 8237's mask
  RUN_PACE,    // the same with esssb16's pace on the game's channel
  RUN_TYPEF,   // a transfer with the PIIX4's Type F timing off or on
  RUN_MPU,     // the MPU-401 (k: what of it)
  RUN_MEAS     // what the drivers' fixes rest on (k: what of it)
};

#define E1 0x01 // Audio 1
#define E2 0x02 // Audio 2

// the pauses
enum { P_NONE, P_B2, P_B8, P_B7, P_B72, P_B7W, P_78F, P_78D, P_78FD, P_D0 };

// a case's spec, parsed
struct pc {
  u8 run, eng, ch, kind;
  u8 fmt1, fmt2;    // F16 | FST | FSG
  u16 rate1, rate2; // Hz
  u8 clk;           // A1h's clock: 0 as the rate needs, 1 low, 2 high
  u8 newa1;         // 71h bit 5: A1h as 70h
  u8 once;          // normal mode: one block
  u8 b9;            // B9h
  u8 dmd;           // the channels in demand mode: 1 Audio 1's, 2 Audio 2's
  u8 blk;           // and in block mode
  u8 t2;            // 78h bits 7:6
  u8 wide;          // 78h bit 5
  u8 packed;        // a 16-bit channel's buffer as a game's words
  u8 slaved;        // 71h bit 1 clear: Audio 2 on Audio 1's clock
  u8 x4;            // 71h bit 4
  u8 fb;            // 71h bits 3:2, 0xFF as they are
  u8 vol1, vol2;    // 14h and 7Ch
  u8 master;        // 60h and 62h, 0xFF as they are; back after the case
  u16 amp;          // the tones' amplitude
  u8 fifo;          // 0 a reset first, 1 kept, 2 filled before the DAC
  u8 pause;         // P_*
  u8 irq1, irq2;    // the engines' interrupts on
  u8 noack;         // never acknowledged
  u8 after;         // the DMA unmasked after the start
  u16 late;         // and this many us after it
  u8 hold;          // the pause's end with the DMA masked, unmasked after
  u16 b2late;       // Audio 1's DMA requests on this many us after B8h
  u8 order;         // Audio 1's registers in the Windows player's order
  u8 b7;            // B7h's first write: 0 as Table 16, 1 none, 2 bit 0 clear
  u8 start2;        // Audio 2 started in two steps: 78h bit 1, then bit 0
  u8 go;            // both: the Windows player's dual start (a1_start)
  u8 pv;            // the pace: 0 as esssb16's, 1 with 74h-76h, 2 with Audio 1
  u16 ms;           // how long it plays
  u16 masked;       // typef: the channel unmasked this many ms after B8h
  u8 tf;            // typef: Type F as found (0), off (1) or on (2)
  u8 rec;           // typef: Audio 1 records
  u8 side;          // 0, 'l' or 'r'
  u16 hz1, hz2;     // the tones, 0 for none
  u8 wrong;         // the channel programmed the wrong way round
  u8 sh;            // in the short run
};

struct ecase {
  const char *id, *spec, *expect;
};

// Each line: the id (its group, a dot, its name), the spec over the
// group's base (spec_base) and what the recording should hold: tone, left,
// right, dual (294 Hz and 882 Hz), low (294 Hz alone), none, pause, glide,
// loop, clean (the tone with no clipping), any (what the chip does there
// is to be found), or - (no sound). S marks the short run's cases.
static const struct ecase cases[] = {
    // the machine and the card
    {"env.machine", "run=machine S", "-"},
    {"env.card", "run=card S", "-"},
    {"env.regs", "run=mixer S", "-"},
    {"env.dma", "run=dma S", "-"},
    // what each reset clears: +6 = 3, 1, 2, and mixer 00h
    {"rst.ext", "run=rst k=3 S", "-"},
    {"rst.compat", "run=rst k=1", "-"},
    {"rst.fifo", "run=rst k=2", "-"},
    {"rst.mixer", "run=rst k=0", "-"},
    // Audio 1 alone: 16-bit stereo at 44100 Hz, auto-initialized, B9h 2
    {"a1.base", "S", "tone"},
    {"a1.f8m", "f=8m", "tone"},
    {"a1.f8s", "f=8s S", "tone"},
    {"a1.f16m", "f=16m", "tone"},
    {"a1.s8", "f=8m sg=1", "tone"},
    {"a1.u16", "sg=0", "tone"},
    {"a1.r8000", "r=8000", "tone"},
    {"a1.r11025", "r=11025", "tone"},
    {"a1.r22050", "r=22050 S", "tone"},
    {"a1.r48000", "r=48000", "tone"},
    {"a1.lo44100", "clk=lo", "tone"},
    {"a1.hi22050", "r=22050 clk=hi", "tone"},
    {"a1.new48000", "r=48000 new", "tone"},
    {"a1.once", "once r=11025", "tone"},
    {"a1.b9_0", "b9=0 S", "tone"},
    {"a1.b9_1", "b9=1", "tone"},
    {"a1.b9_3", "b9=3", "tone"},
    {"a1.dmd", "dmd", "tone"},
    {"a1.keep", "fifo=keep", "tone"},
    {"a1.prime", "fifo=prime", "tone"},
    {"a1.pause_b2", "pause=b2 S", "pause"},
    {"a1.pause_b8", "pause=b8", "pause"},
    {"a1.pause_d0", "pause=d0", "any"},
    {"a1.after", "after S", "tone"},
    {"a1.left", "side=l", "left"},
    {"a1.right", "side=r S", "right"},
    {"a1.irq_off", "irq=0", "tone"},
    {"a1.noack", "noack", "tone"},
    {"a1.muted", "v1=0", "none"},
    // Audio 2 alone: the same, on the card's channel, demand transfers of 4
    // bytes, each byte in a word's low byte on a 16-bit channel
    {"a2.base", "S", "tone"},
    {"a2.f8m", "f=8m", "tone"},
    {"a2.f8s", "f=8s", "tone"},
    {"a2.f16m", "f=16m S", "tone"},
    {"a2.s8", "f=8m sg=1", "tone"},
    {"a2.u16", "sg=0", "tone"},
    {"a2.r8000", "r=8000", "tone"},
    {"a2.r22050", "r=22050 S", "tone"},
    {"a2.r48000", "r=48000", "tone"},
    {"a2.t2_0", "t2=0 S", "tone"},
    {"a2.t2_1", "t2=1", "tone"},
    {"a2.t2_3", "t2=3", "tone"},
    {"a2.dmd", "dmd=2 S", "tone"},
    {"a2.slaved", "slaved r1=22050 S", "tone"},
    {"a2.x4", "x4", "tone"},
    {"a2.fb", "fb=2", "tone"},
    {"a2.once", "once r=11025", "tone"},
    {"a2.pause_f", "pause=f S", "pause"},
    {"a2.pause_d", "pause=d", "pause"},
    {"a2.after", "after", "tone"},
    {"a2.left", "side=l", "left"},
    {"a2.right", "side=r", "right"},
    {"a2.start2", "start2", "tone"},
    {"a2.left2", "side=l start2", "left"},
    {"a2.irq_off", "irq=0", "tone"},
    {"a2.noack", "noack", "tone"},
    {"a2.muted", "v2=0", "none"},
    {"a2.packed", "packed", "any"},
    {"a2.wide", "wide", "any"},
    {"a2.wide_packed", "wide packed S", "any"},
    // both: Audio 1 at 294 Hz and Audio 2 at 882 Hz
    {"both.base", "S", "dual"},
    {"both.slaved", "slaved S", "dual"},
    {"both.f8_16", "f1=8m", "dual"},
    {"both.f16_8", "f2=8m", "dual"},
    {"both.r22_44", "r1=22050", "dual"},
    {"both.t2_0", "t2=0 S", "dual"},
    {"both.single", "b9=0 t2=0", "dual"},
    {"both.dmd", "dmd=3", "dual"},
    {"both.muted2", "v2=0 t2=0", "low"},
    {"both.pace", "v2=0 t2=0 slaved f2=8s irq2=0 S", "low"},
    // the Windows player's dual start (ES1869.DRV's a1_start): Audio 2's
    // channel unmasked, Audio 1 started with its own masked, a1_settle's
    // polls, then Audio 1's channel unmasked and 78h written once with
    // interrupts off; Audio 2 on Audio 1's clock without its interrupt
    {"both.go1", "slaved order=win go irq2=0 S", "dual"},
    {"both.go2", "slaved order=win go irq2=0 r=22050", "dual"},
    {"both.go3", "slaved order=win go irq2=0 f=8s", "dual"},
    // the DMA controllers behind the memory manager
    {"h1.reach1", "run=reach ch=1 S", "-"},
    {"h1.reach5", "run=reach ch=5 S", "-"},
    {"h1.mask1", "run=mask ch=1 S", "-"},
    {"h1.mask5", "run=mask ch=5 S", "-"},
    {"h1.read1", "run=read ch=1", "-"},
    {"h1.read5", "run=read ch=5", "-"},
    {"h1.ff1", "run=ff ch=1", "-"},
    {"h1.ff5", "run=ff ch=5", "-"},
    {"h1.cross1", "run=cross ch=1", "-"},
    {"h1.cross5", "run=cross ch=5", "-"},
    {"h1.stale", "run=stale S", "any"},
    {"h1.fresh", "run=stale after", "tone"},
    // what the engines do to the machine
    {"h4.idle", "run=load e=0 S", "none"},
    {"h4.a1", "run=load e=1 dmd", "tone"},
    {"h4.a1s", "run=load e=1 b9=0", "tone"},
    {"h4.a2", "run=load e=2", "tone"},
    {"h4.a2s", "run=load e=2 t2=0 S", "tone"},
    {"h4.pace", "run=load e=3 v2=0 t2=0 slaved f2=8s irq2=0 S", "tone"},
    {"h4.both", "run=load e=3", "any"},
    {"h4.wrong1", "run=load e=1 wrong", "any"},
    {"h4.wrong2", "run=load e=2 wrong", "any"},
    // a game's refills behind the count, a glide that rises
    {"stream.a1", "run=stream e=1 S", "glide"},
    {"stream.a1_8", "run=stream e=1 f=8s", "glide"},
    {"stream.mirror", "run=mirror S", "loop"},
    {"stream.a2", "run=stream e=2 S", "glide"},
    {"stream.a2w", "run=stream e=2 wide packed", "any"},
    {"stream.pace", "run=pace S", "glide"},
    {"stream.pacec", "run=pace pv=1 S", "glide"},
    {"stream.pacew", "run=pace pv=2 S", "glide"},
    // which start keeps a 16-bit stream in step, and which pause keeps it
    // after the continue: the tone on the left alone, so that a stream a
    // byte off is noise and two bytes off is on the right; Audio 1 by
    // default, and the cases repeated, since a start is a race
    {"fix.base1", "S", "left"},
    {"fix.base2", "", "left"},
    {"fix.late0", "late=0", "left"},
    {"fix.late20", "late=20", "left"},
    {"fix.late50", "late=50", "left"},
    {"fix.late100a", "late=100 S", "left"},
    {"fix.late100b", "late=100", "left"},
    {"fix.late100c", "late=100", "left"},
    {"fix.late300", "late=300", "left"},
    {"fix.late2000", "late=2000", "left"},
    {"fix.win1", "order=win S", "left"},
    {"fix.win2", "order=win", "left"},
    {"fix.win3", "order=win", "left"},
    {"fix.once7a", "b7=once S", "left"},
    {"fix.once7b", "b7=once", "left"},
    {"fix.noload1", "b7=nl", "left"},
    {"fix.noload2", "b7=nl", "left"},
    {"fix.winlate1", "order=win late=100 S", "left"},
    {"fix.winlate2", "order=win late=100", "left"},
    {"fix.r22late", "r=22050 late=200", "left"},
    {"fix.r11late", "r=11025 late=300", "left"},
    {"fix.r8late", "r=8000 late=400", "left"},
    {"fix.r22win", "r=22050 order=win", "left"},
    {"fix.r11win", "r=11025 order=win", "left"},
    {"fix.s8base", "f=8s", "left"},
    {"fix.s8late", "f=8s late=100", "left"},
    {"fix.pb2late", "late=100 pause=b2 ms=1500", "lpause"},
    {"fix.pb2late2", "late=100 pause=b2 ms=1500", "lpause"},
    {"fix.pb2late3", "late=100 pause=b2 ms=1500", "lpause"},
    {"fix.pb8late", "late=100 pause=b8 ms=1500", "lpause"},
    {"fix.pb2hold1", "late=100 pause=b2 hold S ms=1500", "lpause"},
    {"fix.pb2hold2", "late=100 pause=b2 hold ms=1500", "lpause"},
    {"fix.pb2hold3", "late=100 pause=b2 hold ms=1500", "lpause"},
    {"fix.pb8hold1", "late=100 pause=b8 hold ms=1500", "lpause"},
    {"fix.pb8hold2", "late=100 pause=b8 hold ms=1500", "lpause"},
    {"fix.b2late1", "b2late=100 S", "left"},
    {"fix.b2late2", "b2late=100", "left"},
    {"fix.b2late3", "b2late=100", "left"},
    {"fix.r11b2late", "r=11025 b2late=300", "left"},
    {"fix.pb7a", "late=100 pause=b7 S ms=1500", "lpause"},
    {"fix.pb7b", "late=100 pause=b7 ms=1500", "lpause"},
    {"fix.pb7c", "late=100 pause=b7 ms=1500", "lpause"},
    {"fix.pb7m", "f=16m late=100 pause=b7 ms=1500", "pause"},
    {"fix.pb7s8", "f=8s late=100 pause=b7 ms=1500", "lpause"},
    {"fix.pb7r22", "r=22050 late=200 pause=b7 ms=1500", "lpause"},
    {"fix.pb72a", "late=100 pause=b72 S ms=1500", "lpause"},
    {"fix.pb72b", "late=100 pause=b72 ms=1500", "lpause"},
    {"fix.pb72c", "late=100 pause=b72 ms=1500", "lpause"},
    {"fix.pb72m", "f=16m late=100 pause=b72 ms=1500", "pause"},
    {"fix.pb72s8", "f=8s late=100 pause=b72 ms=1500", "lpause"},
    {"fix.pb72r22", "r=22050 late=200 pause=b72 ms=1500", "lpause"},
    {"fix.pb7d", "late=100 pause=b7 ms=1500", "lpause"},
    {"fix.pb7e", "late=100 pause=b7 ms=1500", "lpause"},
    {"fix.pb7f", "late=100 pause=b7 ms=1500", "lpause"},
    {"fix.pb72d", "late=100 pause=b72 ms=1500", "lpause"},
    {"fix.pb72e", "late=100 pause=b72 ms=1500", "lpause"},
    {"fix.pb72f", "late=100 pause=b72 ms=1500", "lpause"},
    {"fix.pb7wa", "late=100 pause=b7w S ms=1500", "lpause"},
    {"fix.pb7wb", "late=100 pause=b7w ms=1500", "lpause"},
    {"fix.pb7wc", "late=100 pause=b7w ms=1500", "lpause"},
    {"fix.pb7wd", "late=100 pause=b7w ms=1500", "lpause"},
    {"fix.pb7we", "late=100 pause=b7w ms=1500", "lpause"},
    {"fix.pb7wf", "late=100 pause=b7w ms=1500", "lpause"},
    {"fix.a2base1", "e=2 S", "left"},
    {"fix.a2base2", "e=2", "left"},
    {"fix.a2pf1", "e=2 pause=f ms=1500", "lpause"},
    {"fix.a2pf2", "e=2 pause=f ms=1500", "lpause"},
    {"fix.a2pd1", "e=2 pause=d S ms=1500", "lpause"},
    {"fix.a2pd2", "e=2 pause=d ms=1500", "lpause"},
    {"fix.a2pd3", "e=2 pause=d ms=1500", "lpause"},
    {"fix.a2pfd1", "e=2 pause=fd S ms=1500", "lpause"},
    {"fix.a2pfd2", "e=2 pause=fd ms=1500", "lpause"},
    {"fix.a2pfd3", "e=2 pause=fd ms=1500", "lpause"},
    {"fix.a2pdhold1", "e=2 pause=d hold S ms=1500", "lpause"},
    {"fix.a2pdhold2", "e=2 pause=d hold ms=1500", "lpause"},
    {"fix.a2pfdhold", "e=2 pause=fd hold ms=1500", "lpause"},
    // a full-scale tone on Audio 1 at the levels a game's full volume gives
    // the chip: the probe's own (CCh, -3 dB, and the master's 54, -6.75
    // dB), Audio 1 at unity (EEh) with the master's 5.25 dB pad before the
    // 3-D stage (56) and without it (63, a top level, DS p.59), and Audio
    // 1's +1.5 dB (FFh), which esssb16 1.1 gave a game's full volume
    {"lvl.base", "m=54 S", "clean"},
    {"lvl.pad", "v1=238 m=56 S", "clean"},
    {"lvl.unity", "v1=238 m=63 S", "clean"},
    {"lvl.a1top", "v1=255 m=63 S", "clean"},
    {"lvl.a1gain", "v1=255 m=56 S", "clean"},
    // the MPU-401 at its base in LDN 1 (64h, 65h), never turned on: its
    // setup, the acknowledges of FFh and 3Fh, its interrupt with Linux's
    // settings (28h, mixer 64h bit 6, Config_Base+7 bit 3) and with each
    // mask off, then MIDI out to MIDI in through a loopback cable, polled
    // and by interrupt
    {"mpu.cfg", "run=mpu k=0 S", "-"},
    {"mpu.reset", "run=mpu k=1", "-"},
    {"mpu.uart", "run=mpu k=2", "-"},
    {"mpu.irq", "run=mpu k=3", "-"},
    {"mpu.irq_64off", "run=mpu k=4", "-"},
    {"mpu.irq_7off", "run=mpu k=5", "-"},
    {"mpu.loop", "run=mpu k=6", "-"},
    {"mpu.loopi", "run=mpu k=7", "-"},
    // what the drivers' fixes rest on, measured on the chip: a channel's
    // count read as a game reads it, once (torn), and as the fixes read it,
    // until two readings agree within 32 (agree), while it moves at 176,400
    // bytes a second; Audio 1's clock against Audio 2's 768 kHz one and the
    // PIT (clk768); the music DAC's rate and the FM's sides, recorded on
    // Audio 1 through mixer 7Fh bit 4 (fmrate, fm4 for register 6 bit 4,
    // fm5 for bit 5); and the ADC at its top rate through record source 7
    // (adc52). Audio 1 records as typef.off.r1_s_b2 does, a START line first
    {"meas.torn1", "k=1 e=1 S", "-"},
    {"meas.torn2", "k=1 e=2", "-"},
    {"meas.agree1", "k=2 e=1 S", "-"},
    {"meas.agree2", "k=2 e=2", "-"},
    {"meas.clk768", "k=3 e=3 r2=48000 S", "-"},
    {"meas.fmrate", "k=4 e=3", "-"},
    {"meas.fm4", "k=5 ms=1000 S", "right"},
    {"meas.fm5", "k=6 ms=1000", "left"},
    {"meas.adc52", "k=7 e=3 r1=52920 clk=hi v2=204 S", "tone"},
    // every DMA mode with the PIIX4's Type F off, then on, for the
    // channel the transfer uses: only when named (/C:typef), the safest
    // first, a START line on the disk before each. found is the bridge as
    // the BIOS or the run before left it. p1 is Audio 1's playback, p2
    // Audio 2's (its 16-bit channel takes words), r1 Audio 1's recording,
    // 16-bit stereo at 44100 Hz; s, d and k the 8237 in single, demand and
    // block mode; b B9h and t 78h bits 7:6, the chip's request size; hold1
    // and linux start a recording with the channel masked, for 1 ms or for
    // 1.5 s as Linux's driver did
    {"typef.found", "k=1", "-"},
    {"typef.off.p1_s_b0", "tf=off b9=0", "-"},
    {"typef.off.p1_s_b2", "tf=off", "-"},
    {"typef.off.p1_d_b1", "tf=off dmd b9=1", "-"},
    {"typef.off.p1_d_b2", "tf=off dmd", "-"},
    {"typef.off.p2_s_t0", "tf=off e=2 t2=0", "-"},
    {"typef.off.p2_d_t1", "tf=off e=2 dmd=2 t2=1", "-"},
    {"typef.off.p2_d_t2", "tf=off e=2 dmd=2", "-"},
    {"typef.off.p2_d_t3", "tf=off e=2 dmd=2 t2=3", "-"},
    {"typef.off.r1_s_b0", "tf=off rec b9=0", "-"},
    {"typef.off.r1_s_b1", "tf=off rec b9=1", "-"},
    {"typef.off.r1_s_b2", "tf=off rec", "-"},
    {"typef.off.r1_d_b0", "tf=off rec dmd b9=0", "-"},
    {"typef.off.r1_d_b1", "tf=off rec dmd b9=1", "-"},
    {"typef.off.r1_d_b2", "tf=off rec dmd", "-"},
    {"typef.off.r1_d_hold1", "tf=off rec dmd masked=1", "-"},
    {"typef.off.r1_d_linux", "tf=off rec dmd masked=1500", "-"},
    {"typef.off.p1_k_b2", "tf=off blk", "-"},
    {"typef.off.p2_k_t2", "tf=off e=2 blk=2", "-"},
    {"typef.off.r1_k_b2", "tf=off rec blk", "-"},
    {"typef.on.p1_s_b0", "tf=on b9=0", "-"},
    {"typef.on.p1_s_b2", "tf=on", "-"},
    {"typef.on.p1_d_b1", "tf=on dmd b9=1", "-"},
    {"typef.on.p1_d_b2", "tf=on dmd", "-"},
    {"typef.on.p2_s_t0", "tf=on e=2 t2=0", "-"},
    {"typef.on.p2_d_t1", "tf=on e=2 dmd=2 t2=1", "-"},
    {"typef.on.p2_d_t2", "tf=on e=2 dmd=2", "-"},
    {"typef.on.p2_d_t3", "tf=on e=2 dmd=2 t2=3", "-"},
    {"typef.on.r1_s_b0", "tf=on rec b9=0", "-"},
    {"typef.on.r1_s_b1", "tf=on rec b9=1", "-"},
    {"typef.on.r1_s_b2", "tf=on rec", "-"},
    {"typef.on.r1_d_b0", "tf=on rec dmd b9=0", "-"},
    {"typef.on.r1_d_b1", "tf=on rec dmd b9=1", "-"},
    {"typef.on.r1_d_b2", "tf=on rec dmd", "-"},
    {"typef.on.r1_d_hold1", "tf=on rec dmd masked=1", "-"},
    {"typef.on.r1_d_linux", "tf=on rec dmd masked=1500", "-"},
    {"typef.on.p1_k_b2", "tf=on blk", "-"},
    {"typef.on.p2_k_t2", "tf=on e=2 blk=2", "-"},
    {"typef.on.r1_k_b2", "tf=on rec blk", "-"},
};

u16 esp_cases(void) { return (u16)ESS_ARRAY_SIZE(cases); }
const char *esp_case_id(u16 i) { return cases[i].id; }
const char *esp_case_spec(u16 i) { return cases[i].spec; }
const char *esp_case_expect(u16 i) { return cases[i].expect; }

// a format's name: 8-bit unsigned or 16-bit signed, mono or stereo; FFh
// if it isn't one
static u8 fmt_of(const char *v) {
  if (!strcmp(v, "8m"))
    return 0;
  if (!strcmp(v, "8s"))
    return FST;
  if (!strcmp(v, "16m"))
    return F16 | FSG;
  if (!strcmp(v, "16s"))
    return F16 | FST | FSG;
  return 0xFF;
}

// the base case of a group
static void spec_base(struct pc *p, const char *id) {
  memset(p, 0, sizeof(*p));
  p->fmt1 = p->fmt2 = F16 | FST | FSG;
  p->rate1 = p->rate2 = 44100;
  p->b9 = 2;
  p->t2 = 2;
  p->fb = 0xFF;
  p->vol1 = p->vol2 = 0xCC;
  p->master = 0xFF;
  p->amp = 12000;
  p->irq1 = p->irq2 = 1;
  p->ms = 1500;
  p->hz1 = p->hz2 = (u16)SND_HZ;
  if (!strncmp(id, "a1.", 3))
    p->eng = E1;
  else if (!strncmp(id, "a2.", 3))
    p->eng = E2;
  else if (!strncmp(id, "both.", 5)) {
    p->eng = E1 | E2;
    p->ms = 2000;
    p->hz1 = 294;
    p->hz2 = 882;
  } else if (!strncmp(id, "fix.", 4)) {
    p->eng = E1;
    p->ms = 800;
    p->side = 'l';
  } else if (!strncmp(id, "lvl.", 4)) { // full scale, a start in step
    p->eng = E1;
    p->amp = 32767;
    p->after = 1;
    p->late = 100;
  } else if (!strncmp(id, "typef.", 6)) { // a recording, as Windows starts it
    p->run = RUN_TYPEF;
    p->eng = E1;
  } else if (!strncmp(id, "meas.", 5)) { // muted but where a spec says
    p->run = RUN_MEAS;
    p->eng = E1;
    p->vol1 = p->vol2 = 0;
    p->ms = 3000;
  }
}

// one key of a spec, k with its value v (NULL for a flag); 0 if unknown
static int spec_key(struct pc *p, const char *k, const char *v) {
  unsigned n = v != NULL ? (unsigned)strtoul(v, NULL, 10) : 1;

#define IS(name) (!strcmp(k, name))
  if (IS("S"))
    p->sh = 1;
  else if (IS("run") && v != NULL) {
    static const char *const runs[] = {
        "play", "machine", "card",  "mixer", "dma",  "rst",    "reach",
        "read", "ff",      "cross", "stale", "load", "stream", "mirror",
        "mask", "pace",    "typef", "mpu",   "meas"};
    unsigned i;
    for (i = 0; i < ESS_ARRAY_SIZE(runs); i++)
      if (!strcmp(v, runs[i]))
        break;
    if (i == ESS_ARRAY_SIZE(runs))
      return 0;
    p->run = (u8)i;
  } else if (IS("e"))
    p->eng = (u8)n;
  else if (IS("ch"))
    p->ch = (u8)n;
  else if (IS("k"))
    p->kind = (u8)n;
  else if ((IS("f") || IS("f1") || IS("f2")) && v != NULL) {
    u8 f = fmt_of(v);
    if (f == 0xFF)
      return 0;
    if (k[1] != '2')
      p->fmt1 = f;
    if (k[1] != '1')
      p->fmt2 = f;
  } else if (IS("sg")) {
    p->fmt1 = (u8)(n ? p->fmt1 | FSG : p->fmt1 & ~FSG);
    p->fmt2 = (u8)(n ? p->fmt2 | FSG : p->fmt2 & ~FSG);
  } else if (IS("r"))
    p->rate1 = p->rate2 = (u16)n;
  else if (IS("r1"))
    p->rate1 = (u16)n;
  else if (IS("r2"))
    p->rate2 = (u16)n;
  else if (IS("clk") && v != NULL && (!strcmp(v, "lo") || !strcmp(v, "hi")))
    p->clk = (u8)(!strcmp(v, "lo") ? 1 : 2);
  else if (IS("new"))
    p->newa1 = 1;
  else if (IS("once"))
    p->once = 1;
  else if (IS("b9"))
    p->b9 = (u8)(n & 3);
  else if (IS("dmd"))
    p->dmd = (u8)(n & 3);
  else if (IS("blk"))
    p->blk = (u8)(n & 3);
  else if (IS("t2"))
    p->t2 = (u8)(n & 3);
  else if (IS("wide"))
    p->wide = 1;
  else if (IS("packed"))
    p->packed = 1;
  else if (IS("slaved"))
    p->slaved = 1;
  else if (IS("x4"))
    p->x4 = 1;
  else if (IS("fb"))
    p->fb = (u8)(n & 3);
  else if (IS("v1"))
    p->vol1 = (u8)n;
  else if (IS("v2"))
    p->vol2 = (u8)n;
  else if (IS("m") && v != NULL && n <= 63)
    p->master = (u8)n;
  else if (IS("amp") && v != NULL && n >= 1 && n <= 32767)
    p->amp = (u16)n;
  else if (IS("fifo") && v != NULL &&
           (!strcmp(v, "keep") || !strcmp(v, "prime")))
    p->fifo = (u8)(!strcmp(v, "keep") ? 1 : 2);
  else if (IS("pause") && v != NULL) {
    if (!strcmp(v, "b2"))
      p->pause = P_B2;
    else if (!strcmp(v, "b8"))
      p->pause = P_B8;
    else if (!strcmp(v, "b7"))
      p->pause = P_B7;
    else if (!strcmp(v, "b72"))
      p->pause = P_B72;
    else if (!strcmp(v, "b7w"))
      p->pause = P_B7W;
    else if (!strcmp(v, "f"))
      p->pause = P_78F;
    else if (!strcmp(v, "d"))
      p->pause = P_78D;
    else if (!strcmp(v, "fd"))
      p->pause = P_78FD;
    else if (!strcmp(v, "d0"))
      p->pause = P_D0;
    else
      return 0;
  } else if (IS("irq"))
    p->irq1 = p->irq2 = (u8)n;
  else if (IS("irq1"))
    p->irq1 = (u8)n;
  else if (IS("irq2"))
    p->irq2 = (u8)n;
  else if (IS("noack"))
    p->noack = 1;
  else if (IS("after"))
    p->after = 1;
  else if (IS("late")) {
    p->after = 1;
    p->late = (u16)n;
  } else if (IS("hold"))
    p->hold = 1;
  else if (IS("b2late"))
    p->b2late = (u16)n;
  else if (IS("order") && v != NULL && !strcmp(v, "win"))
    p->order = 1;
  else if (IS("b7") && v != NULL && (!strcmp(v, "once") || !strcmp(v, "nl")))
    p->b7 = (u8)(!strcmp(v, "once") ? 1 : 2);
  else if (IS("start2"))
    p->start2 = 1;
  else if (IS("go")) {
    p->go = 1;
    p->after = 1;
  } else if (IS("pv"))
    p->pv = (u8)(n & 3);
  else if (IS("ms"))
    p->ms = (u16)n;
  else if (IS("side") && v != NULL && (!strcmp(v, "l") || !strcmp(v, "r")))
    p->side = (u8)v[0];
  else if (IS("hz1"))
    p->hz1 = (u16)n;
  else if (IS("hz2"))
    p->hz2 = (u16)n;
  else if (IS("wrong"))
    p->wrong = 1;
  else if (IS("masked"))
    p->masked = (u16)n;
  else if (IS("tf") && v != NULL && (!strcmp(v, "off") || !strcmp(v, "on")))
    p->tf = (u8)(!strcmp(v, "off") ? 1 : 2);
  else if (IS("rec"))
    p->rec = 1;
  else
    return 0;
#undef IS
  return 1;
}

// a spec into p over the base: 0, or the position of the first key that
// doesn't parse, from 1
static int spec_parse(struct pc *p, const char *spec) {
  static char key[16], val[16];
  const char *s = spec, *e;
  unsigned n;

  while (*s) {
    while (*s == ' ')
      s++;
    if (!*s)
      break;
    e = s;
    while (*e && *e != ' ' && *e != '=')
      e++;
    n = (unsigned)(e - s);
    if (n >= sizeof(key))
      return (int)(s - spec) + 1;
    memcpy(key, s, n);
    key[n] = 0;
    if (*e == '=') {
      s = ++e;
      while (*e && *e != ' ')
        e++;
      n = (unsigned)(e - s);
      if (n == 0 || n >= sizeof(val))
        return (int)(s - spec) + 1;
      memcpy(val, s, n);
      val[n] = 0;
      if (!spec_key(p, key, val))
        return (int)(s - spec) + 1;
    } else if (!spec_key(p, key, NULL))
      return (int)(s - spec) + 1;
    s = e;
  }
  return 0;
}

int esp_parse_check(const char *spec) {
  struct pc p;

  spec_base(&p, "a1.");
  return spec_parse(&p, spec);
}

// --- the engines -------------------------------------------------------------

// an engine's transfer in a case
struct eng {
  u8 on, ch, fmt;
  u8 spread;    // each byte in a word's low byte (Audio 2, a 16-bit channel)
  u8 per_unit;  // the stream's bytes a DMA unit carries: 2 for words whole
  u8 r1, r2;    // A1h and A2h, or 70h and 72h
  u32 addr;     // the buffer
  u16 frames;   // its frames, whole cycles of the tone
  u16 sbytes;   // its stream bytes
  u16 units;    // the channel's units (bytes, or words) it takes
  double rate;  // the rate the registers give
  u16 last;     // the last count read
  u32 moved;    // units moved since the start
  u32 ta, ma;   // the clock and the units at the first sample counted
  u32 tb, mb;   // at the last that moved
  u32 stall;    // the time it stood for 20 ms or more in between
  u32 pause_at; // the units when the pause began, and during it
  u32 in_pause;
};

static struct eng en[2];
static u8 b8_run, r78_run; // B8h and 78h while the engines run

// the frames a buffer of bytes holds; 2048 bytes of samples at most in
// the short sounds
static u16 most_frames(u8 fmt, int spread, u16 bytes) {
  u16 n = (u16)(bytes / (frame_bytes(fmt) * (spread ? 2 : 1)));

  if (O & ESP_O_TINY && n > 2048 / frame_bytes(fmt))
    n = (u16)(2048 / frame_bytes(fmt));
  return n;
}

// the rates and buffers of the case's engines
static void plan(const struct pc *p) {
  struct eng *a = &en[0], *b = &en[1];
  u8 x70, x72;

  memset(en, 0, sizeof(en));
  a->on = (u8)((p->eng & E1) != 0);
  b->on = (u8)((p->eng & E2) != 0);
  a->ch = dma1;
  a->fmt = p->fmt1;
  a->per_unit = 1;
  a->addr = C->area + BUF1;
  if (p->newa1) {
    a->rate = a2_regs(p->rate1, &a->r1, &x72);
    a->r2 = x72;
  } else
    a->rate = a1_regs(p->rate1, p->clk, &a->r1, &a->r2);
  b->ch = dma2;
  b->fmt = p->fmt2;
  b->spread = (u8)(b->ch >= 4 && !p->packed);
  b->per_unit = (u8)(b->ch >= 4 && p->wide ? 2 : 1);
  b->addr = C->area + BUF2;
  b->rate = a2_regs(p->rate2, &x70, &x72);
  b->r1 = x70;
  b->r2 = x72;
  if (p->slaved)
    b->rate = a->rate;
}

// the engine's buffer: whole cycles of hz at its rate, on one side or both
static void fill_tone(struct eng *e, u16 hz, u8 side, long amp) {
  struct snd_tone t;
  u16 most = most_frames(e->fmt, e->spread, e->spread ? BUF2_MAX : BUF1_MAX);
  double f;

  e->frames = snd_whole_cycles(hz, e->rate, most, 2);
  f = snd_fit_hz(hz, e->frames, e->rate);
  if (e->fmt & FST)
    snd_tone(&t, side == 'r' ? 0 : f, side == 'l' ? 0 : f, e->rate, amp);
  else
    snd_tone(&t, f, 0, e->rate, amp);
  put_tone(e->addr, e->frames, e->fmt, &t, e->spread);
  e->sbytes = (u16)(e->frames * frame_bytes(e->fmt));
  e->units =
      e->ch >= 4 ? (u16)(e->spread ? e->sbytes : e->sbytes / 2) : e->sbytes;
}

// the 8237's transfer mode for engine bit (1 Audio 1, 2 Audio 2): block,
// demand or single
static u8 xfer_mode(const struct pc *p, u8 bit) {
  return (u8)((p->blk & bit)   ? DMA_BLOCK
              : (p->dmd & bit) ? DMA_DEMAND
                               : DMA_SINGLE);
}

// the channel of an engine: auto-initialized, from memory, or into the
// scratch area the wrong way round
static void eng_dma(const struct pc *p, struct eng *e, int unmask) {
  u8 mode = (u8)(xfer_mode(p, (u8)(e == &en[0] ? 1 : 2)) | DMA_AUTO);
  u32 bytes = e->ch >= 4 ? (u32)e->units * 2 : e->units;

  if (p->wrong) {
    if (bytes > GUARD)
      bytes = GUARD;
    dma_set(e->ch, C->area + SCR, bytes, (u8)(mode | DMA_WRITE), unmask);
  } else
    dma_set(e->ch, e->addr, bytes, (u8)(mode | DMA_READ), unmask);
}

// mixer 71h for the case: Audio 2's own clock unless slaved, 4x, A1h's
// mode, the filters
static void set_71(const struct pc *p) {
  u8 r = mix_r(0x71);

  r = (u8)(r & ~0x33);
  if (!p->slaved)
    r |= 0x02;
  if (p->x4)
    r |= 0x10;
  if (p->newa1)
    r |= 0x20;
  if (p->fb != 0xFF)
    r = (u8)((r & ~0x0C) | (p->fb << 2));
  mix_w(0x71, r);
}

// Audio 1's count, A4h and A5h: minus a block's bytes
static void a1_count(const struct pc *p, const struct eng *e) {
  u16 block = (u16)(p->once ? e->sbytes : e->sbytes / 2), cnt;

  cnt = (u16)(0 - block);
  reg_w(0xA4, (u8)cnt);
  reg_w(0xA5, (u8)(cnt >> 8));
}

// Audio 1's format: B6h, B7h's first write (51h or 71h, with its bit 0,
// as Table 16 has it, or without, or none), then B7h's format
static void a1_format(const struct pc *p, const struct eng *e) {
  u8 b7;

  reg_w(0xB6, (u8)((e->fmt & FSG) ? 0x00 : 0x80));
  if (p->b7 != 1)
    reg_w(0xB7, (u8)(((e->fmt & FSG) ? 0x71 : 0x51) & (p->b7 ? 0xFE : 0xFF)));
  b7 = 0xD0;
  if (e->fmt & FSG)
    b7 ^= 0x20;
  if (e->fmt & F16)
    b7 ^= 0x04;
  if (e->fmt & FST)
    b7 ^= 0x48;
  reg_w(0xB7, (u8)(p->fifo == 2 ? b7 & 0x7F : b7));
}

// B1h and B2h with their bits 6 and 4, the volume and the DAC's way in
static void a1_on(const struct pc *p) {
  u8 v;
  int r;

  r = reg_r(0xB1);
  v = (u8)((r < 0 ? 0 : r) | 0x10);
  reg_w(0xB1, (u8)(p->irq1 ? v | 0x40 : v & ~0x40));
  r = reg_r(0xB2);
  reg_w(0xB2, (u8)((r < 0 ? 0 : r) | 0x50));
  mix_w(0x14, p->vol1);
  dsp_out(0xD1);
}

// Audio 1 as the native drivers start it, stopped: B8h, B9h, A8h, A1h,
// A2h, A4h and A5h, the FIFO emptied, B6h, B7h twice, B1h, B2h, D1h; or in
// the order of build/ES1869.DRV's player, which writes the format when a
// device opens, and B8h, the FIFO and the count at each start: A1h, A2h,
// A8h, B9h, the format, B1h, B2h, D1h, then B8h, the FIFO, A4h and A5h
static void a1_program(const struct pc *p, struct eng *e) {
  int r;

  b8_run = (u8)(p->once ? 0x00 : 0x04);
  if (p->order) {
    reg_w(0xA1, e->r1);
    reg_w(0xA2, e->r2);
    r = reg_r(0xA8);
    reg_w(0xA8, (u8)(((r < 0 ? 0 : r) & 0xFC) | ((e->fmt & FST) ? 1 : 2)));
    reg_w(0xB9, p->b9);
    a1_format(p, e);
    a1_on(p);
    reg_w(0xB8, b8_run);
    if (p->fifo == 0)
      fifo_reset();
    a1_count(p, e);
    return;
  }
  reg_w(0xB8, b8_run);
  reg_w(0xB9, p->b9);
  r = reg_r(0xA8);
  reg_w(0xA8, (u8)(((r < 0 ? 0 : r) & 0xFC) | ((e->fmt & FST) ? 1 : 2)));
  reg_w(0xA1, e->r1);
  reg_w(0xA2, e->r2);
  a1_count(p, e);
  if (p->fifo == 0)
    fifo_reset();
  a1_format(p, e);
  a1_on(p);
}

// Audio 2 as ES1869.DRV starts it, stopped: 78h, 70h and 72h, 74h and
// 76h, 7Ah, 7Ch
static void a2_program(const struct pc *p, struct eng *e) {
  u16 block = (u16)(p->once ? e->sbytes : e->sbytes / 2), cnt;

  mix_w(0x78, 0x00);
  mix_w(0x70, e->r1);
  mix_w(0x72, e->r2);
  cnt = (u16)(0 - block);
  mix_w(0x74, (u8)cnt);
  mix_w(0x76, (u8)(cnt >> 8));
  mix_w(0x7A, (u8)((p->irq2 ? 0x40 : 0) | ((e->fmt & FSG) ? 4 : 0) |
                   ((e->fmt & FST) ? 2 : 0) | ((e->fmt & F16) ? 1 : 0)));
  mix_w(0x7C, p->vol2);
  r78_run =
      (u8)((p->t2 << 6) | (p->wide ? 0x20 : 0) | (p->once ? 0 : 0x10) | 0x03);
}

// Audio 1's DMA requests on or off (B2h bit 6); 0 if B2h doesn't read
static int b2_dma(int on) {
  int r = reg_r(0xB2);

  if (r < 0)
    return 0;
  reg_w(0xB2, (u8)(on ? r | 0x40 : r & ~0x40));
  return 1;
}

// the engines' channels masked or unmasked
static void eng_masks(int masked) {
  int i;

  for (i = 0; i < 2; i++)
    if (en[i].on)
      dma_mask(en[i].ch, masked);
}

// Audio_Base+Ch read 64 + 4,000,000 / rate times, as the Windows
// player's a1_settle lets Audio 1's start settle before its channel is
// unmasked
static void settle_polls(double rate) {
  u16 i, n = (u16)(64 + 4000000.0 / rate);

  for (i = 0; i < n; i++)
    H->inb((u16)(B + 0x0C));
}

// the engines start: Audio 2's DMA first, its FIFO off the DAC, then
// Audio 1 and the FIFO onto the DAC with interrupts off, as ESS's dual
// playback starts them; with go as the Windows player's a1_start: Audio
// 2's channel unmasked, Audio 1 started with its own masked, the settle's
// polls, then with interrupts off Audio 1's channel unmasked and 78h
// written once, the DMA and the FIFO onto the DAC together. With b2late,
// Audio 1 starts without its DMA requests, which come that much later
static void eng_start(const struct pc *p) {
  if (p->go && en[1].on && en[0].on) {
    dma_mask(en[1].ch, 0);
    reg_w(0xB8, (u8)(b8_run | 1));
    settle_polls(en[0].rate);
    H->lock();
    dma_mask(en[0].ch, 0);
    mix_w(0x78, r78_run);
    H->unlock();
    return;
  }
  if (en[1].on && en[0].on) {
    mix_w(0x78, (u8)(r78_run & ~0x01));
    pass_time(2000);
    H->lock();
    reg_w(0xB8, (u8)(b8_run | 1));
    mix_w(0x78, r78_run);
    H->unlock();
  } else if (en[1].on) {
    if (p->start2) { // the DMA first, the FIFO onto the DAC 10 us later
      mix_w(0x78, (u8)(r78_run & ~0x01));
      pass_time(10);
    }
    mix_w(0x78, r78_run);
  } else if (en[0].on) {
    if (p->b2late)
      b2_dma(0);
    reg_w(0xB8, (u8)(b8_run | 1));
    if (p->b2late) {
      pass_time(p->b2late);
      b2_dma(1);
    }
  }
  if (p->after) {
    if (p->late)
      pass_time(p->late);
    eng_masks(0);
  }
  if (p->fifo == 2 && en[0].on) {
    pass_time(20000);
    reg_w(0xB7, (u8)(reg_r(0xB7) | 0x80));
  }
}

// the engines stop, their channels masked, the chip reset
static void eng_stop(void) {
  if (en[0].on)
    reg_w(0xB8, 0x00);
  if (en[1].on)
    mix_w(0x78, 0x00);
  if (en[0].on)
    dma_mask(en[0].ch, 1);
  if (en[1].on)
    dma_mask(en[1].ch, 1);
  chip_reset(3);
}

// the counts sampled: each engine's units moved, counted from the first
// sample after settle, once the FIFOs had their fill
static u32 settle;

static void eng_sample(u32 t0) {
  struct eng *e;
  u16 c, pos, lastpos;
  u32 t = H->now();
  int i;

  for (i = 0; i < 2; i++) {
    e = &en[i];
    if (!e->on || e->units == 0)
      continue;
    c = dma_left(e->ch);
    if (c >= e->units)
      c = (u16)(e->units - 1); // a count beyond the buffer: as at its end
    pos = (u16)(e->units - 1 - c);
    lastpos = (u16)(e->units - 1 - e->last);
    e->moved += (u16)((pos + e->units - lastpos) % e->units);
    e->last = c;
    if (!e->ta && since(t0) >= settle) {
      e->ta = e->tb = t;
      e->ma = e->mb = e->moved;
    } else if (e->ta && e->moved != e->mb) {
      // a stop of 20 ms or more (a pause, a block's end) isn't the rate's
      if (((t - e->tb) & 0xFFFFFFFFUL) >= tk(20000))
        e->stall += (t - e->tb) & 0xFFFFFFFFUL;
      e->tb = t;
      e->mb = e->moved;
    }
  }
}

static void eng_first_counts(void) {
  int i;

  for (i = 0; i < 2; i++)
    if (en[i].on)
      en[i].last = (u16)(en[i].units - 1);
}

// an engine's rate as the DMA measured it, in frames a second; 0 if it
// didn't move
static double eng_rate(const struct eng *e) {
  u32 us = us_of((e->tb - e->ta - e->stall) & 0xFFFFFFFFUL);

  if (!e->ta || us < 20000 || e->mb == e->ma)
    return 0;
  return (double)(e->mb - e->ma) * e->per_unit / frame_bytes(e->fmt) * 1e6 / us;
}

// --- the recording -----------------------------------------------------------

// Audio 1 plays n bytes at BUF1 once, 8-bit mono at 22050 Hz: a marker,
// after 200 ms of quiet (50 in the short sounds); the clock as it began
static u32 marker(const char *syms) {
  u8 a1, a2;
  u16 n, cnt;
  u32 t0;
  double rate;

  pass_time((O & ESP_O_TINY) ? 50000UL : 200000UL);
  chip_reset(3);
  ext_on();
  rate = a1_regs(22050, 1, &a1, &a2);
  n = snd_dtmf(mem_poke, C->area + BUF1, syms, rate,
               (O & ESP_O_TINY) ? 662 : 1323);
  dma_set(dma1, C->area + BUF1, n, DMA_SINGLE | DMA_READ, 1);
  reg_w(0xB8, 0x00);
  reg_w(0xB9, 0x02);
  reg_w(0xA8, (u8)((reg_r(0xA8) & 0xFC) | 2));
  reg_w(0xA1, a1);
  reg_w(0xA2, a2);
  cnt = (u16)(0 - n);
  reg_w(0xA4, (u8)cnt);
  reg_w(0xA5, (u8)(cnt >> 8));
  reg_w(0xB6, 0x80);
  reg_w(0xB7, 0x51);
  reg_w(0xB7, 0xD0);
  reg_w(0xB1, (u8)((reg_r(0xB1) | 0x10) & ~0x40));
  reg_w(0xB2, (u8)(reg_r(0xB2) | 0x50));
  mix_w(0x14, 0xCC);
  dsp_out(0xD1);
  t0 = H->now();
  reg_w(0xB8, 0x01);
  pass_time((u32)(n * 1e6 / rate) + 30000UL);
  reg_w(0xB8, 0x00);
  dma_mask(dma1, 1);
  chip_reset(3);
  return t0;
}

static u32 rec_us(u32 t) { return us_of((t - rec_t0) & 0xFFFFFFFFUL); }

// the master, 60h and 62h, at m (to the restore list), its levels before
// in old
static void master_set(u8 m, u8 *old) {
  old[0] = mix_r(0x60);
  old[1] = mix_r(0x62);
  mix_w(0x60, m);
  mix_w(0x62, m);
}

static void master_back(const u8 *old) {
  mix_w(0x60, old[0]);
  mix_w(0x62, old[1]);
}

#define LEVEL_US 10000000UL // ESP_O_LEVEL's level tone

// the recorded run's start: a full-scale tone until the person, who sets
// the recorder's level by it, presses Enter, or for LEVEL_US with
// ESP_O_LEVEL; then the start marker. With loud, the run's loudest levels
// play it (14h FFh, the master at 63), so that the recorder takes the lvl
// cases without clipping
static void record_start(int loud) {
  struct pc p;
  u8 old[2];
  int a;

  section("record", "a recorded run: set the recorder's level");
  spec_base(&p, "a1.");
  p.fmt1 = 0;
  p.rate1 = 22050;
  p.b9 = 2;
  p.irq1 = 0;
  if (loud)
    p.vol1 = 0xFF;
  chip_reset(3);
  ext_on();
  plan(&p);
  fill_tone(&en[0], (u16)SND_HZ, 0, 32767);
  set_71(&p);
  if (loud)
    master_set(63, old);
  a1_program(&p, &en[0]);
  eng_dma(&p, &en[0], 1);
  eng_start(&p);
  if (O & ESP_O_LEVEL) {
    H->say("A full-scale tone plays 10 seconds: the recorder's level goes "
           "just under clipping by it");
    a = pass_time(O & ESP_O_TINY ? 200000UL : LEVEL_US) ? '\r' : 0;
  } else
    a = H->ask("r.level",
               "A full-scale tone plays: set the recorder's level\n just "
               "under clipping, start recording, and press Enter",
               "\r");
  eng_stop();
  if (loud)
    master_back(old);
  if (a != '\r') {
    stop_now = 1;
    res("rec.level", R_SKIP, "stopped");
    return;
  }
  rec_t0 = marker("ABCD");
  res("rec.start", R_INFO,
      "marker ABCD at 0 us; the level tone was %u Hz, 8-bit mono at "
      "22050 Hz, full scale, at 14h %02Xh and %s",
      (unsigned)SND_HZ, (unsigned)p.vol1,
      loud ? "the master at 63" : "the master as it was");
}

static void record_end(void) {
  u32 t = marker("DCBA");

  res("rec.end", R_INFO, "marker DCBA at %lu us", (unsigned long)rec_us(t));
}

// a sound's marker, * its number in three digits #, in a recorded run;
// the clock as it began, or 0
static u32 sound_marker(char *syms) {
  sound_no++;
  sprintf(syms, "*%03u#", sound_no);
  if (!(O & ESP_O_RECORD))
    return 0;
  return marker(syms);
}

// a sound's recorded line: its marker, its parts, what it should hold
static void sound_line(const char *id, const char *syms, u32 tm,
                       const u32 *parts, u16 n, const char *expect) {
  static char p[64];
  char *q = p;
  u16 i;

  if (!(O & ESP_O_RECORD))
    return;
  p[0] = 0;
  for (i = 0; i + 1 < n && q < p + sizeof(p) - 24; i += 2)
    q += sprintf(q, " %lu-%lu", (unsigned long)rec_us(parts[i]),
                 (unsigned long)rec_us(parts[i + 1]));
  res(id, R_INFO, SND_RECORDED, syms, (unsigned long)rec_us(tm), p, expect);
}

// --- playing -----------------------------------------------------------------

// +Ch reads until bit 5 says the FIFO is full, at most 2000: how many
// (b7w's pause)
static u16 full_polls;

// the pause (on) or its end; with hold, the end comes with the engines'
// channels masked, unmasked late us after it (100 without late); 0 if the
// pause can't be made. B7h bit 7 takes the FIFO off the DAC, so that it
// fills and the DMA stops when it is full; b72 then turns the DMA requests
// off too (B2h bit 6), and on again before the FIFO goes back to the DAC,
// as the fronts pause; b7w turns them off only once the FIFO is full (+Ch
// bit 5), so that no DMA request is cut short
static int pause_on(const struct pc *p, int on) {
  int ok = 1, r;
  int b2 = p->pause == P_B72 || p->pause == P_B7W;

  if (!on && p->hold)
    eng_masks(1);
  switch (p->pause) {
  case P_B2:
    ok = b2_dma(!on);
    break;
  case P_B8:
    reg_w(0xB8, (u8)(on ? b8_run : b8_run | 1));
    break;
  case P_B7:
  case P_B72:
  case P_B7W:
    if (!on && b2)
      ok = b2_dma(1);
    r = reg_r(0xB7);
    if (r < 0)
      ok = 0;
    else
      reg_w(0xB7, (u8)(on ? r & ~0x80 : r | 0x80));
    if (on && p->pause == P_B7W)
      for (full_polls = 0; full_polls < 2000; full_polls++)
        if (H->inb((u16)(B + 0x0C)) & 0x20)
          break;
    if (on && b2)
      ok = b2_dma(0) && ok;
    break;
  case P_78F:
    mix_w(0x78, (u8)(on ? r78_run & ~0x01 : r78_run));
    break;
  case P_78D:
    mix_w(0x78, (u8)(on ? r78_run & ~0x02 : r78_run));
    break;
  case P_78FD:
    mix_w(0x78, (u8)(on ? r78_run & ~0x03 : r78_run));
    break;
  case P_D0:
    ok = dsp_out((u8)(on ? 0xD0 : 0xD4)) == 0;
    break;
  default:
    ok = 0;
  }
  if (!on && p->hold) {
    pass_time(p->late ? p->late : 100);
    eng_masks(0);
  }
  return ok;
}

// the engines run for the case's time, sampled; with a pause in the
// middle; parts gets when the sound played (on, off, ...); the parts
static u16 eng_run(const struct pc *p, u32 *parts) {
  u32 t0, ms = p->ms, half, tp = 0;
  u16 n = 0;
  int i, paused = 0, done_pause = 0;
  u32 pause_us = (O & ESP_O_TINY) ? 60000UL : 300000UL;

  if ((O & ESP_O_TINY) && !p->once)
    ms = ms / 8 < 80 ? 80 : ms / 8;
  settle = tk(p->once ? 10000UL : 60000UL);
  half = tk(ms * 500UL);
  eng_first_counts();
  irq_clear();
  t0 = H->now();
  parts[n++] = t0;
  eng_start(p);
  while (since(t0) < tk(ms * 1000UL) + (done_pause ? tk(pause_us) : 0)) {
    eng_sample(t0);
    if (p->pause && !done_pause && !paused && since(t0) >= half) {
      if (pause_on(p, 1)) {
        paused = 1;
        tp = H->now();
        parts[n++] = tp;
        for (i = 0; i < 2; i++)
          en[i].pause_at = en[i].moved;
      } else
        done_pause = 1;
    }
    if (paused && since(tp) >= tk(pause_us)) {
      // what moved after the FIFOs had their fill, the last 3/4 of it
      for (i = 0; i < 2; i++)
        en[i].in_pause = en[i].moved - en[i].pause_at;
      pause_on(p, 0);
      paused = 0;
      done_pause = 1;
      parts[n++] = H->now();
    }
    if (!pass_time(1000))
      break;
  }
  parts[n++] = H->now();
  return n;
}

// an engine's results into the line
static int eng_text(char *q, const char *name, const struct eng *e, u16 nirq,
                    u32 ta, u32 tb, const struct pc *p) {
  double got = eng_rate(e), ms = irq_ms(nirq, ta, tb);
  int ok = got > 0 && fabs(got - e->rate) <= e->rate * 0.03;

  sprintf(q, "; %s ch %u %.0f Hz set, %.0f measured, %u irq%s", name, e->ch,
          e->rate, got, nirq, nirq == 1 ? "" : "s");
  if (ms > 0)
    sprintf(q + strlen(q), " every %.1f ms", ms);
  if (p->pause) {
    sprintf(q + strlen(q), ", %lu moved in the pause",
            (unsigned long)e->in_pause);
    if (p->pause == P_B7W)
      sprintf(q + strlen(q),
              full_polls < 2000 ? ", full after %u polls"
                                : ", never full in %u polls",
              full_polls);
    if (e->in_pause > 512)
      ok = 0;
  }
  return ok;
}

// SKIP where Audio 2 has no channel; 1 then
static int no_a2(const struct ecase *c) {
  if (dma2 < 8 && dma2 != 4 && dma2 != 2)
    return 0;
  res(c->id, R_SKIP, "Audio 2 has no channel (PnP 75h %u)", dma2);
  return 1;
}

static void run_play(const struct ecase *c, const struct pc *spec) {
  static char syms[8], line[200];
  struct pc q = *spec, *p = &q;
  u32 parts[6], tm;
  u16 np;
  u8 old[2];
  int ok = 1, any = !strcmp(c->expect, "any");
  double t;

  if (p->eng & E2) {
    if (no_a2(c))
      return;
    if ((p->packed || p->wide) && dma2 < 4) {
      res(c->id, R_SKIP,
          "Audio 2 is on the 8-bit channel %u, as the card is configured",
          dma2);
      return;
    }
  }
  tm = sound_marker(syms);
  chip_reset(3);
  ext_on();
  plan(p);
  if (en[0].on)
    fill_tone(&en[0], p->hz1, p->side, p->amp);
  if (en[1].on)
    fill_tone(&en[1], p->hz2, p->side, p->amp);
  if (p->once) { // one block: as long as the longer of the buffers
    t = 0;
    if (en[0].on)
      t = en[0].frames / en[0].rate;
    if (en[1].on && en[1].frames / en[1].rate > t)
      t = en[1].frames / en[1].rate;
    p->ms = (u16)(t * 1000 + 10);
  }
  if (p->slaved && !en[0].on) {
    reg_w(0xA1, en[0].r1);
    reg_w(0xA2, en[0].r2);
  }
  set_71(p);
  ack1 = (u8)!p->noack;
  ack2 = (u8)!p->noack;
  if (en[0].on) {
    a1_program(p, &en[0]);
    eng_dma(p, &en[0], !p->after);
  }
  if (en[1].on) {
    a2_program(p, &en[1]);
    eng_dma(p, &en[1], !p->after);
  }
  if (p->master != 0xFF)
    master_set(p->master, old);
  np = eng_run(p, parts);
  eng_stop();
  if (p->master != 0xFF)
    master_back(old);
  line[0] = 0;
  if (en[0].on)
    ok &= eng_text(line, "a1", &en[0], n1, t1a, t1b, p);
  if (en[1].on)
    ok &= eng_text(line + strlen(line), "a2", &en[1], n2, t2a, t2b, p);
  res(c->id,
      any  ? R_INFO
      : ok ? R_PASS
           : R_FAIL,
      "%s", line[0] ? line + 2 : "nothing ran");
  put("%-20s spec  %s", c->id, c->spec);
  sound_line(c->id, syms, tm, parts, np, c->expect);
}

// --- the card ----------------------------------------------------------------

// the chip at B: its reset's AAh, the mixer's 40h sequence (18h 69h and
// Config_Base, DS p.28), and from its PnP registers the interrupt, both
// channels and the DMA pins
static int find_card(void) {
  u8 id[4];
  int i, v;
  u16 base;

  if (!chip_reset(1))
    return 0;
  H->lock();
  H->outb((u16)(B + 4), 0x40);
  for (i = 0; i < 4; i++)
    id[i] = H->inb((u16)(B + 5));
  H->unlock();
  if (id[0] != 0x18 || id[1] != 0x69)
    return 0;
  base = (u16)((id[2] << 8) | id[3]);
  cfg = (base >= 0x100 && base <= 0xFF8 && !(base & 7)) ? base : 0;
  irq = 5;
  dma1 = 1;
  dma2 = 4;
  memset(pins, 0xFF, sizeof(pins));
  if (cfg) {
    v = pnp_r(1, 0x70);
    irq = (u8)(v & 0x0F);
    dma1 = (u8)(pnp_r(1, 0x74) & 0x07);
    dma2 = (u8)(pnp_r(1, 0x75) & 0x07);
    // the MPU-401's base, if the BIOS gave it one in LDN 1 (card 25h bit 0
    // clear: no LDN of its own)
    mpu = 0;
    if (!(pnp_r(0xFF, 0x25) & 0x01))
      mpu = (u16)(((pnp_r(1, 0x64) & 0x0F) << 8) | (pnp_r(1, 0x65) & 0xFC));
    for (i = 0; i < 2; i++) {
      v = pnp_r(0xFF, (u8)(0x23 + i));
      pins[2 * i] = (u8)(v & 0x0F);
      pins[2 * i + 1] = (u8)((v >> 4) & 0x0F);
    }
  }
  return 1;
}

static void run_machine(const struct ecase *c) {
  const char *const *e;
  u16 n = 0;

  for (e = C->env; e != NULL && *e != NULL; e++, n++)
    res(c->id, R_INFO, "%s", *e);
  if (!n)
    res(c->id, R_INFO, "no lines about the machine");
}

static void run_card(const struct ecase *c) {
  static const u8 card_regs[] = {0x20, 0x21, 0x22, 0x23, 0x24,
                                 0x25, 0x26, 0x27, 0x28};
  static const u8 ldn_regs[] = {0x30, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65,
                                0x70, 0x71, 0x72, 0x73, 0x74, 0x75};
  int e7a, e7b, va, vb;
  char *q;
  u16 i;

  chip_reset(1);
  dsp_out(0xE7);
  e7a = dsp_in(20000);
  e7b = dsp_in(20000);
  dsp_out(0xE1);
  va = dsp_in(20000);
  vb = dsp_in(20000);
  res(c->id, R_INFO, "E7h %02X %02X, E1h %02X %02X, Config_Base %Xh", e7a, e7b,
      va, vb, cfg);
  res(c->id, R_INFO,
      "audio IRQ %u, Audio 1 DMA %u, Audio 2 DMA %u, DMA pins wired to %u %u "
      "%u %u (15: none)",
      irq, dma1, dma2, pins[0], pins[1], pins[2], pins[3]);
  if (!cfg)
    return;
  q = text + sprintf(text, "%-20s %-5s card:", c->id, "INFO");
  for (i = 0; i < sizeof(card_regs); i++)
    q += sprintf(q, " %02X=%02X", card_regs[i], pnp_r(0xFF, card_regs[i]));
  H->line(text);
  counts[R_INFO]++;
  q = text + sprintf(text, "%-20s %-5s ldn1:", c->id, "INFO");
  for (i = 0; i < sizeof(ldn_regs); i++)
    q += sprintf(q, " %02X=%02X", ldn_regs[i], pnp_r(1, ldn_regs[i]));
  q += sprintf(q, " config +5=%02X +6=%02X +7=%02X", cfg_r(5), cfg_r(6),
               cfg_r(7));
  H->line(text);
  counts[R_INFO]++;
}

// the mixer's registers and the controller's as the program found them
static void run_mixer(const struct ecase *c) {
  char *q;
  int i, n, v;

  for (i = 0; i < 0x80; i += 0x20) {
    q = text + sprintf(text, "%-20s %-5s mixer %02X:", c->id, "INFO", i);
    for (n = i; n < i + 0x20; n++)
      q += n == 0x40 ? sprintf(q, " id") : sprintf(q, " %02X", mix_r((u8)n));
    H->line(text);
    counts[R_INFO]++;
  }
  chip_reset(3);
  ext_on();
  q = text + sprintf(text, "%-20s %-5s after a reset, A0-BF:", c->id, "INFO");
  for (i = 0xA0; i <= 0xBF; i++) {
    v = reg_r((u8)i);
    q += v < 0 ? sprintf(q, " --") : sprintf(q, " %02X", v);
  }
  H->line(text);
  counts[R_INFO]++;
  chip_reset(3);
}

// the DMA controllers as found: the status registers, what the mask
// registers read, the channels' registers as a program reads them and,
// through the window, as they are
static void run_dma(const struct ecase *c) {
  static const u8 chans[] = {0, 1, 3, 5, 6, 7};
  u16 cnt, addr, pc, pa, i;
  u8 page;
  char *q;

  res(c->id, R_INFO,
      "status 08h=%02X D0h=%02X, 0Fh reads %02X, DEh %02X (the mask where "
      "a chipset gives it), window: %s",
      H->inb(0x08), H->inb(0xD0), H->inb(0x0F), H->inb(0xDE),
      window ? "yes" : "none");
  q = text + sprintf(text, "%-20s %-5s", c->id, "INFO");
  for (i = 0; i < sizeof(chans); i++) {
    dma_read(chans[i], &cnt, &addr);
    q += sprintf(q, " ch%u %04X/%04X p%02X", chans[i], addr, cnt,
                 H->inb(page_port[chans[i]]));
    if (dma_phys(chans[i], &pc, &pa, &page) && (pc != cnt || pa != addr))
      q += sprintf(q, " (8237 %04X/%04X p%02X)", pa, pc, page);
  }
  H->line(text);
  counts[R_INFO]++;
}

// --- the resets --------------------------------------------------------------

// the registers a reset may clear, with the values set before it
static const u8 rst_mix[] = {0x70, 0x71, 0x72, 0x74, 0x76, 0x78, 0x7A, 0x7C,
                             0x14, 0x36, 0x38, 0x3A, 0x3C, 0x3E, 0x50, 0x52};
static const u8 rst_mix_v[] = {0x6E, 0x22, 0xF4, 0x34, 0xF8, 0x00, 0x47, 0xA5,
                               0x99, 0x77, 0x66, 0x55, 0x44, 0x33, 0x00, 0x00};
static const u8 rst_ctl[] = {0xA1, 0xA2, 0xA4, 0xA5, 0xA8,
                             0xB1, 0xB2, 0xB6, 0xB7, 0xB9};
static const u8 rst_ctl_v[] = {0x6E, 0xF6, 0x12, 0xF3, 0x01,
                               0x50, 0x50, 0x80, 0x51, 0x01};

static void run_rst(const struct ecase *c, const struct pc *p) {
  static u8 before[sizeof(rst_mix)], after[sizeof(rst_mix)];
  static int cb[sizeof(rst_ctl)], ca[sizeof(rst_ctl)];
  char *q, *m;
  u16 i;
  int ext;

  chip_reset(3);
  ext_on();
  for (i = 0; i < sizeof(rst_mix); i++)
    mix_w(rst_mix[i], rst_mix_v[i]);
  for (i = 0; i < sizeof(rst_ctl); i++)
    reg_w(rst_ctl[i], rst_ctl_v[i]);
  for (i = 0; i < sizeof(rst_mix); i++)
    before[i] = mix_r(rst_mix[i]);
  for (i = 0; i < sizeof(rst_ctl); i++)
    cb[i] = reg_r(rst_ctl[i]);
  if (p->kind == 0) {
    // a mixer reset sets every level: all of them go to the restore list
    for (i = 1; i < 0x80; i++)
      if (i != 0x40 && !kept(ESP_K_MIXER, (u8)i)) {
        u8 old = mix_r((u8)i);
        keep_add(ESP_K_MIXER, (u8)i, &old, 1);
      }
    mix_w(0x00, 0x00);
  } else if (p->kind == 2)
    fifo_reset();
  else
    chip_reset(p->kind);
  for (i = 0; i < sizeof(rst_mix); i++)
    after[i] = mix_r(rst_mix[i]);
  // the controller's registers: C6h again, since a register command in
  // Compatibility mode is undefined; the reset's AAh says whether it was
  // one (+6 bit 0)
  ext = p->kind == 0 || p->kind == 2;
  ext_on();
  for (i = 0; i < sizeof(rst_ctl); i++)
    ca[i] = reg_r(rst_ctl[i]);
  q = text + sprintf(text, "%-20s %-5s %s; mixer", c->id, "INFO",
                     ext ? "no reset of the DSP" : "Compatibility mode");
  m = q;
  for (i = 0; i < sizeof(rst_mix); i++)
    if (after[i] != before[i])
      q += sprintf(q, " %02X:%02X>%02X", rst_mix[i], before[i], after[i]);
  if (q == m)
    q += sprintf(q, " kept");
  q += sprintf(q, "; regs");
  m = q;
  for (i = 0; i < sizeof(rst_ctl); i++)
    if (ca[i] != cb[i])
      q +=
          sprintf(q, " %02X:%02X>%02X", rst_ctl[i], cb[i] & 0xFF, ca[i] & 0xFF);
  if (q == m)
    sprintf(q, " kept");
  H->line(text);
  counts[R_INFO]++;
  chip_reset(3);
  for (i = 0; i < sizeof(rst_mix); i++)
    if (rst_mix[i] >= 0x70 && rst_mix[i] <= 0x7C)
      mix_w(rst_mix[i], 0x00);
}

// --- the DMA controllers behind the memory manager ---------------------------

// the card's channel for a case's: Audio 1's for an 8-bit one, Audio 2's
// for a 16-bit one where it is one; 0xFF without. The cases use the
// channels the card is configured for (PnP 74h and 75h), never another
// device's
static u8 card_ch(u8 ch) {
  if (ch < 4)
    return dma1;
  return (u8)(dma2 >= 5 && dma2 <= 7 ? dma2 : 0xFF);
}

static int no_ch(const struct ecase *c, u8 ch) {
  if (ch != 0xFF)
    return 0;
  res(c->id, R_SKIP, "the card has no 16-bit channel (PnP 75h %u)", dma2);
  return 1;
}

static const char *reach_word(int at_write, int at_unmask) {
  return at_write ? "at once" : at_unmask ? "at the unmask" : "not at all";
}

// a program programs the channel while it is masked, then unmasks it:
// when the 8237 gets it, and what the program reads back meanwhile
static void run_reach(const struct ecase *c, const struct pc *p) {
  u8 ch = card_ch(p->ch), page, page2;
  u32 addr = C->area + BUF2;
  u16 want_a, want_c, a0, c0, a1, c1, a2, c2, va, vc;
  int w, u;

  if (no_ch(c, ch))
    return;
  if (!window) {
    dma_mask(ch, 1);
    dma_set(ch, addr, 0x200, DMA_SINGLE | DMA_AUTO | DMA_READ, 0);
    dma_read(ch, &vc, &va);
    res(c->id, R_SKIP, "no window on the 8237; reads back %04X/%04X", va, vc);
    return;
  }
  want_a = (u16)(ch >= 4 ? (addr >> 1) & 0xFFFF : addr & 0xFFFF);
  want_c = (u16)(ch >= 4 ? 0xFF : 0x1FF);
  dma_mask(ch, 1);
  dma_phys(ch, &c0, &a0, &page);
  dma_set(ch, addr, 0x200, DMA_SINGLE | DMA_AUTO | DMA_READ, 0);
  dma_phys(ch, &c1, &a1, &page2);
  dma_read(ch, &vc, &va);
  dma_mask(ch, 0);
  dma_phys(ch, &c2, &a2, &page2);
  dma_mask(ch, 1);
  w = a1 == want_a && c1 == want_c;
  u = a2 == want_a && c2 == want_c;
  res(c->id, R_INFO,
      "programmed %04X/%04X masked: the 8237 had %04X/%04X, then %04X/%04X, "
      "%04X/%04X after the unmask (page %02X): it gets it %s; the program "
      "reads %04X/%04X",
      want_a, want_c, a0, c0, a1, c1, a2, c2, page2, reach_word(w, u), va, vc);
}

// the 8237's mask of channel ch through the window, where the chipset
// gives the mask back (DEh bit 0, the cascade, clear): 1 masked, 0 not,
// -1 unknown
static int phys_mask(u8 ch) {
  static struct esp_io io[2];
  u16 n = 0;

  if (!window)
    return -1;
  io_add(io, &n, ESP_IN, 0xDE, 0);
  io_add(io, &n, ESP_IN, (u16)(ch >= 4 ? 0xDE : 0x0F), 0);
  if (!H->phys(io, n) || (io[0].value & 0x01))
    return -1;
  return (io[1].value >> (ch & 3)) & 1;
}

static const char *mask_word(int m) {
  return m < 0 ? "unknown" : m ? "masked" : "unmasked";
}

// a program unmasks a programmed channel, masks it, programs it anew and
// unmasks it: the 8237's mask after each, as a front reads it at ring 0
// while a game programs its channel (esssb16's pace)
static void run_mask(const struct ecase *c, const struct pc *p) {
  u8 ch = card_ch(p->ch);
  u32 addr = C->area + BUF2;
  int m[4];

  if (no_ch(c, ch))
    return;
  dma_mask(ch, 1);
  if (phys_mask(ch) < 0) {
    res(c->id, R_SKIP, "no window on the 8237, or no mask that reads back");
    return;
  }
  dma_set(ch, addr, 0x200, DMA_SINGLE | DMA_AUTO | DMA_READ, 1);
  m[0] = phys_mask(ch);
  dma_mask(ch, 1);
  m[1] = phys_mask(ch);
  dma_set(ch, addr + 0x400, 0x200, DMA_SINGLE | DMA_AUTO | DMA_READ, 0);
  m[2] = phys_mask(ch);
  dma_mask(ch, 0);
  m[3] = phys_mask(ch);
  dma_mask(ch, 1);
  res(c->id, R_INFO,
      "the 8237's mask: %s after the program's unmask, %s after its mask, %s "
      "after its programming, %s after its unmask: it follows the program %s",
      mask_word(m[0]), mask_word(m[1]), mask_word(m[2]), mask_word(m[3]),
      m[0] == 0 && m[1] == 1 && m[2] == 1 && m[3] == 0 ? "at once"
                                                       : "otherwise");
}

// a transfer moves the channel: what a program reads, against the 8237
static void run_read(const struct ecase *c, const struct pc *p) {
  struct pc q = *p;
  u16 vc = 0, va = 0, pc, pa;
  int i, same = 0, n = 0;

  q.ch = card_ch(p->ch);
  if (no_ch(c, q.ch))
    return;
  q.eng = (u8)(q.ch == dma1 ? E1 : E2);
  q.ms = 300;
  chip_reset(3);
  ext_on();
  plan(&q);
  set_71(&q);
  if (en[0].on) {
    fill_tone(&en[0], 441, 0, 0);
    a1_program(&q, &en[0]);
    eng_dma(&q, &en[0], 1);
  }
  if (en[1].on) {
    fill_tone(&en[1], 441, 0, 0);
    a2_program(&q, &en[1]);
    eng_dma(&q, &en[1], 1);
  }
  eng_start(&q);
  pass_time(30000);
  for (i = 0; i < 16; i++) {
    dma_read(q.ch, &vc, &va);
    if (!dma_phys(q.ch, &pc, &pa, NULL))
      break;
    n++;
    if ((u16)(pc - vc) <= 0x20 || (u16)(vc - pc) <= 0x20)
      same++;
    pass_time(3000);
  }
  eng_stop();
  if (!n)
    res(c->id, R_SKIP, "no window on the 8237; the program read %04X/%04X", va,
        vc);
  else
    res(c->id, R_INFO,
        "while it moves, %d of %d reads agree with the 8237 (the last %04X "
        "against %04X): the program reads %s",
        same, n, vc, pc, same == n ? "the 8237" : "something else");
}

// the flip-flop: the window sets the count to 1234h and clears it; a
// program then reads one byte of the count, or writes one of the address;
// the window reads one byte without clearing it again: the high byte if
// the program's access toggled the 8237's flip-flop
static u8 ff_after(u8 ch, int write) {
  static struct esp_io io[8];
  u16 n = 0;

  io_add(io, &n, ESP_OUT, ff_port(ch), 0);
  io_add(io, &n, ESP_OUT, count_port(ch), 0x34);
  io_add(io, &n, ESP_OUT, count_port(ch), 0x12);
  io_add(io, &n, ESP_OUT, ff_port(ch), 0);
  H->phys(io, n);
  H->outb(ff_port(ch), 0);
  if (write)
    H->outb(addr_port(ch), 0x00);
  else
    H->inb(count_port(ch));
  n = 0;
  io_add(io, &n, ESP_IN, count_port(ch), 0);
  H->phys(io, n);
  return io[0].value;
}

static const char *ff_word(u8 v) {
  return v == 0x12   ? "the 8237's"
         : v == 0x34 ? "the memory manager's own"
                     : "neither";
}

static void run_ff(const struct ecase *c, const struct pc *p) {
  u8 ch = card_ch(p->ch), r, w;

  if (no_ch(c, ch))
    return;
  if (!window) {
    res(c->id, R_SKIP, "no window on the 8237");
    return;
  }
  dma_mask(ch, 1);
  r = ff_after(ch, 0);
  w = ff_after(ch, 1);
  res(c->id, R_INFO,
      "count 1234h, the 8237 then gave %02X after a read, %02X after a "
      "write: a read toggles %s flip-flop, a write %s",
      r, w, r == 0x12 ? "the 8237's" : ff_word(r), ff_word(w));
}

// a buffer across a page: the memory manager puts its own buffer there;
// under one, the channel isn't auto-initialized, because EMM386 stops the
// machine at an auto-initialized transfer that it would have to buffer
// ("DMA mode not supported")
static void run_cross(const struct ecase *c, const struct pc *p) {
  u8 ch = card_ch(p->ch), page;
  u8 mode = (u8)(C->flags & ESP_F_EMM386 ? DMA_SINGLE | DMA_READ
                                         : DMA_SINGLE | DMA_AUTO | DMA_READ);
  u32 addr = C->area + 0xFF80UL;
  u16 pc, pa;

  if (no_ch(c, ch))
    return;
  // the 16-bit channel's pages are 128 KB: the area's end, or its start
  if (ch >= 4)
    addr = (C->area + 0x10000UL) & 0x1FFFFUL ? C->area - 0x100UL
                                             : C->area + 0xFF00UL;

  dma_set(ch, addr, 0x200, mode, 0);
  dma_mask(ch, 0);
  if (!dma_phys(ch, &pc, &pa, &page)) {
    dma_mask(ch, 1);
    res(c->id, R_SKIP, "no window on the 8237");
    return;
  }
  dma_mask(ch, 1);
  res(c->id, R_INFO,
      "512 bytes at %05lXh, across %s, %s: the 8237 got %04X page %02X, "
      "count %04X (%s)",
      (unsigned long)addr, ch >= 4 ? "a 128 KB page" : "a 64 KB page",
      C->flags & ESP_F_EMM386 ? "single-cycle" : "auto-initialized", pa, page,
      pc,
      (ch >= 4 ? (u32)page << 16 | (u32)pa << 1 : (u32)page << 16 | pa) == addr
          ? "the program's buffer"
          : "a buffer of the memory manager's");
}

// esssb16 under EMM386: a game programs its 16-bit channel while it is
// masked and sends the command; the front carries the channel over to
// Audio 1's from the 8237 as it has it then (or after the unmask), Audio
// 1 plays; the game unmasks after
static void run_stale(const struct ecase *c, const struct pc *p) {
  static char syms[8];
  struct pc q = *p;
  u32 parts[6], tm;
  u16 cnt, addr, np;
  u8 page, gch = card_ch(5);
  u32 from;

  if (no_ch(c, gch))
    return;
  spec_base(&q, "a1.");
  q.after = 0;
  tm = sound_marker(syms);
  chip_reset(3);
  ext_on();
  plan(&q);
  en[0].addr = C->area + BUF2;
  fill_tone(&en[0], (u16)SND_HZ, 0, 12000);
  // the game's channel 5, masked
  dma_set(gch, en[0].addr, en[0].sbytes, DMA_SINGLE | DMA_AUTO | DMA_READ, 0);
  if (p->after)
    dma_mask(gch, 0);
  if (!dma_phys(gch, &cnt, &addr, &page)) {
    dma_read(gch, &cnt, &addr);
    page = H->inb(page_port[gch]);
  }
  from = ((u32)page << 16) | ((u32)addr << 1);
  set_71(&q);
  a1_program(&q, &en[0]);
  dma_set(dma1, from, (u32)(cnt + 1) * 2, DMA_SINGLE | DMA_AUTO | DMA_READ, 1);
  np = eng_run(&q, parts);
  eng_stop();
  dma_mask(gch, 1);
  res(c->id, R_INFO,
      "the game's buffer at %05lXh; carried over %s the unmask: %05lXh, "
      "%lu bytes (%s)",
      (unsigned long)en[0].addr, p->after ? "after" : "before",
      (unsigned long)from, (unsigned long)(cnt + 1) * 2,
      from == en[0].addr && (u32)(cnt + 1) * 2 == en[0].sbytes ? "the game's"
                                                               : "stale");
  put("%-20s spec  %s", c->id, c->spec);
  sound_line(c->id, syms, tm, parts, np, c->expect);
}

// --- what the engines do to the machine --------------------------------------

// a busy loop's rounds in 20 ms
static u32 cpu_rounds(void) {
  static volatile u16 x;
  u32 t0 = H->now(), n = 0, lim = tk(20000);
  u16 k;

  while (since(t0) < lim) {
    for (k = 0; k < 32; k++)
      x++;
    n++;
    H->idle();
  }
  return n;
}

// the VGA's vertical retrace: its period and the most a period was off,
// in us, over up to 10 periods; 0 without one
static u32 retrace(u32 *worst) {
  u32 t0 = H->now(), lim = tk(200000), last = 0, sum = 0, d, mean;
  static u32 per[10];
  u16 n = 0, i;
  u8 was = 1, now;

  *worst = 0;
  while (since(t0) < lim && n < 10) {
    now = (u8)(H->inb(0x3DA) & 0x08);
    if (now && !was) {
      if (last)
        per[n++] = us_of((H->now() - last) & 0xFFFFFFFFUL);
      last = H->now();
    }
    was = now;
    H->idle();
  }
  if (!n)
    return 0;
  for (i = 0; i < n; i++)
    sum += per[i];
  mean = sum / n;
  for (i = 0; i < n; i++) {
    d = per[i] > mean ? per[i] - mean : mean - per[i];
    if (d > *worst)
      *worst = d;
  }
  return mean;
}

// the pattern in the VGA DAC's entries 192-255, which text modes don't use
static void dac_want(u16 i, u8 *rgb) {
  u16 c;

  for (c = 0; c < 3; c++)
    rgb[c] = (u8)((i * 7 + c * 13) & 0x3F);
}

static void run_load(const struct ecase *c, const struct pc *p) {
  static char syms[8];
  static u8 dac0[256][3];
  struct pc q = *p;
  u32 parts[6], tm, idle, busy, per, worst, first;
  u16 np = 0, i, bad_dac = 0, bad;
  u8 rgb[3], want[3];
  static u32 idle_rounds;

  if (p->eng == 0) {
    idle_rounds = cpu_rounds();
    per = retrace(&worst);
    res(c->id, R_INFO,
        "%lu rounds in 20 ms; the retrace every %lu us, off by %lu at most",
        (unsigned long)idle_rounds, (unsigned long)per, (unsigned long)worst);
    return;
  }
  if (q.eng & E1)
    q.hz1 = (u16)SND_HZ;
  if (q.eng & E2)
    q.hz2 = q.eng & E1 ? 882 : (u16)SND_HZ;
  for (i = 0; i < 256; i++)
    dac_get((u8)i, dac0[i]);
  for (i = 192; i < 256; i++) {
    keep_add(ESP_K_DAC, (u8)i, dac0[i], 3);
    dac_want(i, want);
    dac_put((u8)i, want);
  }
  guards_set();
  if (q.wrong)
    snd_fill_byte(mem_poke, C->area + SCR, GUARD, 0x5A);
  tm = sound_marker(syms);
  chip_reset(3);
  ext_on();
  plan(&q);
  if (en[0].on)
    fill_tone(&en[0], q.hz1, 0, 12000);
  if (en[1].on)
    fill_tone(&en[1], q.hz2, 0, 12000);
  set_71(&q);
  if (en[0].on) {
    a1_program(&q, &en[0]);
    eng_dma(&q, &en[0], 1);
  }
  if (en[1].on) {
    a2_program(&q, &en[1]);
    eng_dma(&q, &en[1], 1);
  }
  irq_clear();
  eng_first_counts();
  parts[np++] = H->now();
  eng_start(&q);
  pass_time(60000);
  busy = cpu_rounds();
  per = retrace(&worst);
  pass_time(300000);
  parts[np++] = H->now();
  eng_stop();
  for (i = 0; i < 256; i++) {
    dac_get((u8)i, rgb);
    if (i >= 192)
      dac_want(i, want);
    else
      memcpy(want, dac0[i], 3);
    if (memcmp(rgb, want, 3))
      bad_dac++;
  }
  for (i = 192; i < 256; i++)
    dac_put((u8)i, dac0[i]);
  bad = guards_check(&first);
  idle = idle_rounds ? idle_rounds : busy;
  res(c->id, R_INFO,
      "%lu rounds in 20 ms (%lu%% of idle); the retrace every %lu us, off by "
      "%lu at most; %u DAC entries changed; %u guard bytes changed",
      (unsigned long)busy, (unsigned long)(idle ? busy * 100 / idle : 0),
      (unsigned long)per, (unsigned long)worst, bad_dac, bad);
  if (bad)
    res(c->id, R_INFO, "the first changed guard byte at area+%05lXh",
        (unsigned long)first);
  if (q.wrong) {
    static u8 buf[16];
    H->peek(C->area + SCR, buf, sizeof(buf));
    res(c->id, R_INFO,
        "the channel the wrong way round wrote: %02X %02X %02X %02X %02X "
        "%02X %02X %02X",
        buf[0], buf[1], buf[2], buf[3], buf[4], buf[5], buf[6], buf[7]);
  }
  put("%-20s spec  %s", c->id, c->spec);
  sound_line(c->id, syms, tm, parts, np, c->expect);
}

// --- a game's refills behind the count ---------------------------------------

// the glide: a sine that rises from 300 Hz by 400 Hz a second
struct glide {
  u32 ph, inc, dinc;
};

static void glide_init(struct glide *g, double rate) {
  g->ph = 0;
  g->inc = (u32)(300.0 / rate * 4294967296.0);
  g->dinc = (u32)(400.0 / rate / rate * 4294967296.0);
}

static s16 glide_next(struct glide *g) {
  s16 v = (s16)(((long)snd_sine((u16)(g->ph >> 22)) * 12000L) >> 15);

  g->ph = (g->ph + g->inc) & 0xFFFFFFFFUL;
  g->inc = (g->inc + g->dinc) & 0xFFFFFFFFUL;
  return v;
}

// n frames of the glide into the buffer from frame at (mod its frames)
static void glide_put(struct eng *e, struct glide *g, u16 at, u16 n) {
  static u8 buf[64];
  u16 fb = frame_bytes(e->fmt), i, k, c, chans = (e->fmt & FST) ? 2 : 1;
  u16 step = (u16)(e->spread ? 2 : 1), w;
  s16 s;

  while (n--) {
    s = glide_next(g);
    k = 0;
    for (c = 0; c < chans; c++) {
      w = (u16)s;
      if (e->fmt & F16) {
        if (!(e->fmt & FSG))
          w ^= 0x8000;
        buf[k] = (u8)w;
        buf[k + step] = (u8)(w >> 8);
        k = (u16)(k + 2 * step);
      } else {
        buf[k] = (u8)((w >> 8) ^ ((e->fmt & FSG) ? 0 : 0x80));
        k = (u16)(k + step);
      }
    }
    if (e->spread)
      for (i = 1; i < k; i += 2)
        buf[i] = 0;
    H->poke(e->addr + (u32)at * fb * step, buf, k);
    at = (u16)((at + 1) % e->frames);
  }
}

static u16 frames_at(const struct eng *e, u16 count, u8 ch) {
  u16 units = ch >= 4 && !e->spread ? (u16)(e->sbytes / 2) : e->units;
  u16 pos;

  if (count >= units)
    count = (u16)(units - 1);
  pos = (u16)(units - 1 - count);
  return (u16)((u32)pos * e->frames / units);
}

// the pace's mode, as esssb16 sets it: 71h without bits 4, 1 and 0
// (Audio 2 on Audio 1's clock), 7Ch muted, 7Ah 8-bit without the
// interrupt, mono or stereo as r7a
static void pace_regs(u8 r7a) {
  mix_w(0x71, (u8)(mix_r(0x71) & 0xEC));
  mix_w(0x7C, 0x00);
  mix_w(0x7A, r7a);
}

// Audio 1 started with its channel held masked, unmasked 100 us later, as
// esssb16 starts it, and Audio 2 on the game's channel in the pace's mode,
// single transfers, auto-initialized, so that it moves the count the game
// reads. pv 0: after Audio 1, as esssb16 does it; 1: the same after Audio
// 2's counter (74h, 76h), with 78h stopped first; 2: with the counter,
// started with Audio 1, its DMA 2 ms before both FIFOs reach their DACs,
// as both.pace and ES1869.DRV's dual playback start
static void pace_start(const struct pc *p, const struct eng *e) {
  u16 cnt = (u16)(0 - e->sbytes / 4); // half the bytes Audio 2 takes a lap
  u8 r7a = (u8)((e->fmt & FST) ? 0x02 : 0x00);

  if (p->pv) {
    mix_w(0x78, 0x00);
    mix_w(0x74, (u8)cnt);
    mix_w(0x76, (u8)(cnt >> 8));
  }
  if (p->pv == 2) {
    pace_regs(r7a);
    mix_w(0x78, 0x12);
    pass_time(2000);
    H->lock();
    reg_w(0xB8, (u8)(b8_run | 1));
    mix_w(0x78, 0x13);
    H->unlock();
  } else
    reg_w(0xB8, (u8)(b8_run | 1));
  pass_time(100);
  dma_mask(dma1, 0);
  if (p->pv != 2) {
    pace_regs(r7a);
    mix_w(0x78, 0x13);
  }
}

// the game: a buffer of two ticks of 20 ms, and at each tick the frames
// behind the position its channel's count gives filled for their next time
// round. stream.mirror: the game's channel is 5, which Audio 1 plays from
// its own, carried over at the command; stream.pace: the same for a game
// that unmasks its channel before the command (DSMI), with esssb16's pace
static void run_stream(const struct ecase *c, const struct pc *p) {
  static char syms[8];
  struct pc q = *p;
  struct glide g;
  struct eng *e;
  u32 parts[4], tm, t0, ticks = 0, n_ticks, done, pos, last = 0, laps = 0;
  u16 np = 0, cnt, addr, count;
  u8 gch, page;
  int pace = p->run == RUN_PACE;
  int mirror = p->run == RUN_MIRROR || pace;

  if (mirror)
    q.eng = E1;
  e = &en[(q.eng & E2) ? 1 : 0];
  gch = mirror ? card_ch(5) : 0;
  if (mirror && no_ch(c, gch))
    return;
  if ((q.wide || q.packed) && dma2 < 4) {
    res(c->id, R_SKIP,
        "Audio 2 is on the 8-bit channel %u, as the card is configured", dma2);
    return;
  }
  tm = sound_marker(syms);
  chip_reset(3);
  ext_on();
  plan(&q);
  e->frames = (u16)(e->rate * 0.040 + 0.5) & 0xFFFE;
  if (e->frames < 64)
    e->frames = 64;
  e->sbytes = (u16)(e->frames * frame_bytes(e->fmt));
  e->units =
      e->ch >= 4 ? (u16)(e->spread ? e->sbytes : e->sbytes / 2) : e->sbytes;
  if (!mirror)
    gch = e->ch;
  if (mirror)
    e->addr = C->area + BUF2;
  glide_init(&g, e->rate);
  glide_put(e, &g, 0, e->frames);
  set_71(&q);
  if (mirror) {
    // the game's channel 5, masked, as a game programs it, and for the
    // pace unmasked; Audio 1's own carried over from it as the 8237 has
    // it, then the game's unmask, or for the pace Audio 1's held masked
    dma_set(gch, e->addr, e->sbytes, DMA_SINGLE | DMA_AUTO | DMA_READ, pace);
    if (!dma_phys(gch, &cnt, &addr, &page)) {
      dma_read(gch, &cnt, &addr);
      page = H->inb(page_port[gch]);
    }
    a1_program(&q, e);
    dma_set(dma1, ((u32)page << 16) | ((u32)addr << 1), (u32)(cnt + 1) * 2,
            DMA_SINGLE | DMA_AUTO | DMA_READ, !pace);
  } else if (e == &en[0]) {
    a1_program(&q, e);
    eng_dma(&q, e, 1);
  } else {
    a2_program(&q, e);
    eng_dma(&q, e, 1);
  }
  irq_clear();
  t0 = H->now();
  parts[np++] = t0;
  if (pace)
    pace_start(&q, e);
  else
    eng_start(&q);
  if (mirror && !pace)
    dma_mask(gch, 0);
  done = e->frames;
  n_ticks = (O & ESP_O_TINY) ? 8 : 75;
  while (ticks < n_ticks && !escaped()) {
    pass_time(20000);
    ticks++;
    dma_read(gch, &count, NULL);
    pos = frames_at(e, count, gch);
    if (pos < last)
      laps++;
    last = pos;
    pos += laps * e->frames;
    if (pos + e->frames > done) {
      glide_put(e, &g, (u16)(done % e->frames), (u16)(pos + e->frames - done));
      done = pos + e->frames;
    }
  }
  parts[np++] = H->now();
  if (pace)
    mix_w(0x78, 0x00);
  eng_stop();
  if (mirror)
    dma_mask(gch, 1);
  res(c->id, R_INFO,
      "%u frames a lap at %.0f Hz on channel %u; the game mixed %lu frames "
      "in %lu ticks, %lu laps",
      e->frames, e->rate, gch, (unsigned long)(done - e->frames),
      (unsigned long)ticks, (unsigned long)laps);
  put("%-20s spec  %s", c->id, c->spec);
  sound_line(c->id, syms, tm, parts, np, c->expect);
}

// --- the DMA modes with the PIIX4's Type F timing off and on --------------

#define TF_FILL 0xA5 // what the recording's buffer holds before it

// Type F for channel ch as the bridge has it, its register into q: 1 on, 0
// off, -1 without a PIIX4 or a register that names the channel
static int typef_of(u8 ch, char *q) {
  u8 r[2];
  int i;

  if (H->bridge == NULL || H->bridge(r) < 0) {
    strcpy(q, "no Intel PIIX4 on PCI bus 0");
    return -1;
  }
  for (i = 0; i < 2; i++)
    if ((r[i] & PIIX4_CH) == ch) {
      sprintf(q, "%02Xh=%02Xh, Type F %s for DMA %u", PIIX4_REG + i, r[i],
              (r[i] & PIIX4_TYPEF) ? "on" : "off", ch);
      return (r[i] & PIIX4_TYPEF) != 0;
    }
  sprintf(q, "76h=%02Xh 77h=%02Xh, neither names DMA %u", r[0], r[1], ch);
  return -1;
}

// Type F off (tf 1) or on (2) for channel ch, through the register that
// names it only, the old setting on the restore list first; its state into
// q. A channel that no register names, as after Windows, whose way to
// MS-DOS mode clears both, or a machine without a PIIX4, has it off. 0
// with the reason in q where it can't be set
static int typef_set(u8 tf, u8 ch, char *q) {
  u8 r[2], old;
  int now = typef_of(ch, q);

  if (!tf || (now < 0 && tf == 1))
    return 1;
  if (now < 0) {
    if (strstr(q, "neither") != NULL)
      strcat(q, ": start straight in DOS, where the BIOS names the "
                "card's channels");
    return 0;
  }
  if (H->bridge_set == NULL) {
    strcpy(q, "the bridge can't be written here");
    return 0;
  }
  old = (u8)now;
  keep_add(ESP_K_TYPEF, ch, &old, 1);
  if (H->bridge_set(ch, (u8)(tf == 2), r) < 0 || typef_of(ch, q) != tf - 1) {
    strcat(q, ": not set");
    return 0;
  }
  return 1;
}

// before the first typef case: the person goes on (Enter) or stops (Esc)
static int typef_ask(void) {
  static char t1[48], t2[48], q[400];

  typef_of(dma1, t1);
  typef_of(dma2, t2);
  sprintf(q,
          "%s; %s. Every DMA mode runs with Type F off, then on. Under "
          "Linux a recording with Type F on stopped the machine until a "
          "power cycle: have nothing unsaved and no SMARTDRV write-behind, "
          "and after a stop run TYPEF again. Enter: go on",
          t1, t2);
  return H->ask("typef", q, "\r") != 0;
}

// Audio 1 set to record into its buffer as ES1869.DRV starts a recording
// (6:28A4), not going yet: A1h and A2h, the FIFO emptied, B9h, A4h and
// A5h, A8h, B1h and B2h, B7h once, and its channel in write mode, masked
// unless unmask; the buffer filled with TF_FILL first, in guards
static void rec_program(const struct pc *p, struct eng *e, int unmask) {
  static u8 buf[256];
  u16 i, n;
  int r;

  e->frames = most_frames(e->fmt, 0, BUF1_MAX);
  e->sbytes = (u16)(e->frames * frame_bytes(e->fmt));
  e->units = e->sbytes;
  memset(buf, TF_FILL, sizeof(buf));
  for (i = 0; i < e->sbytes; i = (u16)(i + n)) {
    n = (u16)(e->sbytes - i);
    if (n > (u16)sizeof(buf))
      n = (u16)sizeof(buf);
    H->poke(e->addr + i, buf, n);
  }
  guards_set();
  reg_w(0xA1, e->r1);
  reg_w(0xA2, e->r2);
  fifo_reset();
  reg_w(0xB9, p->b9);
  a1_count(p, e);
  r = reg_r(0xA8);
  reg_w(0xA8, (u8)(((r < 0 ? 0 : r) & 0xF4) | ((e->fmt & FST) ? 1 : 2)));
  r = reg_r(0xB1);
  r = (r < 0 ? 0 : r) | 0x10;
  reg_w(0xB1, (u8)(p->irq1 ? r | 0x40 : r & ~0x40));
  r = reg_r(0xB2);
  reg_w(0xB2, (u8)((r < 0 ? 0 : r) | 0x50));
  reg_w(0xB7,
        (u8)(((e->fmt & FST) ? 0x98 : 0x90) + ((e->fmt & F16) ? 0x24 : 0)));
  dma_set(dma1, e->addr, e->units, (u8)(xfer_mode(p, 1) | DMA_AUTO | DMA_WRITE),
          unmask);
}

// a recording's part of the line: the bytes that came, the rate, how much
// of the buffer it wrote and the guards; 0 when it failed
static int typef_rec_text(char *q, struct eng *e) {
  static u8 buf[256];
  u32 first;
  u16 i, j, n, wrote = 0, bad;
  double got;

  for (i = 0; i < e->sbytes; i = (u16)(i + n)) {
    n = (u16)(e->sbytes - i);
    if (n > (u16)sizeof(buf))
      n = (u16)sizeof(buf);
    H->peek(e->addr + i, buf, n);
    for (j = 0; j < n; j++)
      if (buf[j] != TF_FILL)
        wrote++;
  }
  bad = guards_check(&first);
  got = eng_rate(e);
  sprintf(q,
          "%lu bytes in, %.0f Hz measured, %.0f set, %u irq%s; %u of "
          "the buffer's %u bytes written",
          (unsigned long)e->moved, got, e->rate, n1, n1 == 1 ? "" : "s", wrote,
          e->sbytes);
  if (bad)
    sprintf(q + strlen(q),
            "; %u guard bytes changed, the first at "
            "%05lXh",
            bad, (unsigned long)first);
  return got > 0 && fabs(got - e->rate) <= e->rate * 0.03 && !bad;
}

// typef: a transfer with the PIIX4's Type F as the case sets it for its
// channel. A recording (rec) starts as ES1869.DRV starts one
// (rec_program), then B8h = 0Fh with the channel unmasked before it, or,
// with masked=, that many ms after it, as Linux's driver did; a playback
// of Audio 1 or Audio 2 plays a tone as the play cases do, in the 8237's
// mode and with B9h or 78h's request size as the spec says. The START line
// reaches the disk before the transfer: a report that ends with one names
// the case that stopped the machine (/K). k=1 only reports the bridge as
// found, before any case changed it
static void run_typef(const struct ecase *c, const struct pc *p) {
  static char tf[160], line[200];
  struct eng *e = &en[0];
  u32 t0, ms = p->ms, hold = p->masked;
  u8 ch = (u8)((p->eng & E2) ? dma2 : dma1);
  u32 parts[6];
  int ok;

  if (p->kind == 1) {
    static char t2[48];
    typef_of(dma1, tf);
    typef_of(dma2, t2);
    res(c->id, R_INFO, "%s; %s", tf, t2);
    return;
  }
  if ((p->eng & E2) && no_a2(c))
    return;
  if (p->rec && dma1 >= 4) {
    res(c->id, R_SKIP, "Audio 1 is on the 16-bit channel %u", dma1);
    return;
  }
  if (!typef_set(p->tf, ch, tf)) {
    res(c->id, R_SKIP, "%s", tf);
    return;
  }
  if (O & ESP_O_TINY) {
    ms = ms / 8 < 80 ? 80 : ms / 8;
    if (hold > 8)
      hold /= 8;
  }
  chip_reset(3);
  ext_on();
  plan(p);
  if (!p->rec) { // a tone, as the play cases have it
    if (en[0].on)
      fill_tone(&en[0], p->hz1, p->side, p->amp);
    if (en[1].on)
      fill_tone(&en[1], p->hz2, p->side, p->amp);
    set_71(p);
    ack1 = ack2 = 1;
    if (en[0].on) {
      a1_program(p, &en[0]);
      eng_dma(p, &en[0], 1);
    }
    if (en[1].on) {
      a2_program(p, &en[1]);
      eng_dma(p, &en[1], 1);
    }
    put("%-20s spec  %s", c->id, c->spec);
    put("%-20s START %s", c->id, tf);
    eng_run(p, parts);
    eng_stop();
    line[0] = 0;
    ok = 1;
    if (en[0].on)
      ok &= eng_text(line, "a1", &en[0], n1, t1a, t1b, p);
    if (en[1].on)
      ok &= eng_text(line + strlen(line), "a2", &en[1], n2, t2a, t2b, p);
    res(c->id, ok ? R_PASS : R_FAIL, "%s; %s", line + 2, tf);
    return;
  }
  rec_program(p, e, !hold);
  put("%-20s spec  %s", c->id, c->spec);
  put("%-20s START %s", c->id, tf);
  settle = tk(60000UL);
  eng_first_counts();
  irq_clear();
  ack1 = 1;
  t0 = H->now();
  reg_w(0xB8, 0x0F);
  if (hold) {
    pass_time(hold * 1000UL);
    dma_mask(dma1, 0);
  }
  while (since(t0) < tk((hold + ms) * 1000UL)) {
    eng_sample(t0);
    if (!pass_time(1000))
      break;
  }
  eng_stop();
  ok = typef_rec_text(line, e);
  res(c->id, ok ? R_PASS : R_FAIL, "%s; %s", line, tf);
}

// --- the MPU-401
// ---------------------------------------------------------------

#define MPU_ACK 0xFE

// MIDI out for the loop: note on and off on channel 16, with running
// status, then a SysEx of the non-commercial ID 7Dh with 64 data bytes
static const u8 mpu_msg[] = {
    0x9F, 0x3C, 0x40, 0x3E, 0x40, 0x8F, 0x3C, 0x00, 0x3E, 0x00, 0xF0,
    0x7D, 0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09,
    0x0A, 0x0B, 0x0C, 0x0D, 0x0E, 0x0F, 0x10, 0x11, 0x12, 0x13, 0x14,
    0x15, 0x16, 0x17, 0x18, 0x19, 0x1A, 0x1B, 0x1C, 0x1D, 0x1E, 0x1F,
    0x20, 0x21, 0x22, 0x23, 0x24, 0x25, 0x26, 0x27, 0x28, 0x29, 0x2A,
    0x2B, 0x2C, 0x2D, 0x2E, 0x2F, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35,
    0x36, 0x37, 0x38, 0x39, 0x3A, 0x3B, 0x3C, 0x3D, 0x3E, 0x3F, 0xF7};

static u8 mpu_status(void) { return H->inb((u16)(mpu + 1)); }

// the bytes that wait, read: how many
static u16 mpu_drain(void) {
  u16 n = 0;

  while (n < 64 && !(mpu_status() & 0x80)) {
    H->inb(mpu);
    n++;
  }
  return n;
}

// a command to base+1 once it takes one, then its acknowledge: the us
// until FEh came, or -1 without it in 20 ms; polls gets the status reads
// it took, as Linux's driver counts them (10,000 at most)
static long mpu_cmd(u8 cmd, u16 *polls) {
  u32 t0 = H->now(), lim = tk(20000);
  u16 n = 0;

  while (mpu_status() & 0x40)
    if (since(t0) > lim)
      return -1;
  H->outb((u16)(mpu + 1), cmd);
  t0 = H->now();
  for (;;) {
    if (n < 0xFFFF)
      n++;
    if (!(mpu_status() & 0x80) && H->inb(mpu) == MPU_ACK)
      break;
    if (since(t0) > lim) {
      *polls = n;
      return -1;
    }
  }
  *polls = n;
  return (long)us_of(since(t0));
}

// Smart mode, as the MPU-401 starts: FFh, which UART mode doesn't
// acknowledge, then FFh again, which Smart mode does
static long mpu_smart(void) {
  u16 polls;

  mpu_drain();
  mpu_cmd(0xFF, &polls);
  mpu_drain();
  return mpu_cmd(0xFF, &polls);
}

// Linux's settings for the MPU-401's interrupt: card 28h at the audio IRQ,
// mixer 64h bit 6 and Config_Base+7 bit 3 on (or off where asked); old
// gets what was there
static void mpu_irq_on(int m64, int m7, u8 *old) {
  old[0] = (u8)pnp_r(0xFF, 0x28);
  old[1] = mix_r(0x64);
  old[2] = cfg_r(7);
  if ((old[0] & 0x0F) != irq)
    pnp_w(0x28, irq);
  mix_w(0x64, (u8)(m64 ? old[1] | 0x40 : old[1] & ~0x40));
  cfg_w(7, (u8)(m7 ? old[2] | 0x08 : old[2] & ~0x08));
}

// the same put back, the bytes that wait read first
static void mpu_irq_back(const u8 *old) {
  mix_w(0x64, (u8)(old[1] & ~0x40));
  mpu_drain();
  cfg_w(7, old[2]);
  mix_w(0x64, old[1]);
  if ((old[0] & 0x0F) != irq)
    pnp_w(0x28, old[0]);
}

// how the loop went, into q: 0 nothing came back, 1 all of it in order,
// 2 something else
static int mpu_compare(char *q, const volatile u8 *in, u16 n) {
  u16 i;

  if (!n) {
    strcpy(q, "nothing came back: no loopback cable, or MIDI out doesn't "
              "leave the machine");
    return 0;
  }
  for (i = 0; i < n && i < sizeof(mpu_msg); i++)
    if (in[i] != mpu_msg[i])
      break;
  if (i == n && n == sizeof(mpu_msg)) {
    sprintf(q, "all %u bytes came back in order", n);
    return 1;
  }
  sprintf(q, "%u of %u bytes came back, the first %u in order", n,
          (u16)sizeof(mpu_msg), i);
  if (i < n)
    sprintf(q + strlen(q), ", then %02X for %02X", in[i],
            i < sizeof(mpu_msg) ? mpu_msg[i] : 0);
  return 2;
}

// the MPU-401's setup as found, with what es18xx makes of it
static void mpu_cfg(const struct ecase *c) {
  int v25 = pnp_r(0xFF, 0x25);

  res(c->id, R_INFO,
      "Config_Base %Xh (mixer 40h's third and fourth reads); card 25h=%02X "
      "(MPU-401 %s), 27h=%02X, 28h=%02X (its IRQ)",
      cfg, v25, (v25 & 1) ? "in LDN 3" : "in LDN 1, on the audio IRQ",
      pnp_r(0xFF, 0x27), pnp_r(0xFF, 0x28));
  res(c->id, R_INFO,
      "ldn1 30h=%02X 64h=%02X 65h=%02X (MPU-401 at %Xh) 70h=%02X; mixer "
      "64h=%02X (bit 6, its IRQ mask: %s); config +5=%02X +6=%02X +7=%02X "
      "(bit 3, its IRQ mask: %s); status %02X",
      pnp_r(1, 0x30), pnp_r(1, 0x64), pnp_r(1, 0x65), mpu, pnp_r(1, 0x70),
      mix_r(0x64), (mix_r(0x64) & 0x40) ? "on" : "off", cfg_r(5), cfg_r(6),
      cfg_r(7), (cfg_r(7) & 0x08) ? "on" : "off", mpu ? mpu_status() : 0xFF);
}

// k=1: FFh in Smart mode, and its acknowledge; k=2: 3Fh, UART mode
static void mpu_ack(const struct ecase *c, u8 cmd) {
  long us;
  u16 polls = 0;

  mpu_smart();
  us = mpu_cmd(cmd, &polls);
  if (cmd == 0x3F)
    mpu_smart();
  if (us < 0)
    res(c->id, R_FAIL, "%02Xh: no acknowledge in 20 ms (%u status reads)", cmd,
        polls);
  else
    res(c->id, polls <= 10000 ? R_PASS : R_FAIL,
        "%02Xh: FEh after %ld us, %u status read%s (Linux reads 10,000 at "
        "most)",
        cmd, us, polls, polls == 1 ? "" : "s");
}

// k=3, 4, 5: FFh's acknowledge as the request, with both masks on, 64h
// bit 6 off, or Config_Base+7 bit 3 off
static void mpu_irq(const struct ecase *c, u8 k) {
  u8 old[3], seen;
  u32 t0;
  int ok;

  mpu_smart();
  mpu_irq_on(k != 4, k != 5, old);
  irq_clear();
  H->outb((u16)(mpu + 1), 0xFF);
  t0 = H->now();
  while (!nmpu && since(t0) < tk(20000))
    H->idle();
  seen = cfg_r(6);
  if (k == 3)
    ok = nmpu && (mpu_st & 0x08) && !(mpu_after & 0x08) && mpu_n &&
         mpu_in[0] == MPU_ACK;
  else
    ok = !nmpu && (k == 4 ? !(seen & 0x08) : (seen & 0x08) != 0);
  if (nmpu)
    res(c->id, ok ? R_PASS : R_FAIL,
        "%u interrupt%s, the first %lu us after FFh, Config_Base+6 %02X at it "
        "and %02X after the handler read %u byte%s (%02X)",
        nmpu, nmpu == 1 ? "" : "s", (unsigned long)us_of(mpu_ta - t0), mpu_st,
        mpu_after, mpu_n, mpu_n == 1 ? "" : "s", mpu_in[0]);
  else
    res(c->id, ok ? R_PASS : R_FAIL,
        "no interrupt in 20 ms, Config_Base+6 %02X with the byte waiting "
        "(status %02X)",
        seen, mpu_status());
  mpu_irq_back(old);
  mpu_smart();
}

// k=6, 7: MIDI out through the loopback cable to MIDI in, in UART mode,
// the bytes read as they come, with the MPU-401's interrupt off (polled),
// or by the handler, with Linux's settings for the interrupt
static void mpu_loop(const struct ecase *c, u8 k) {
  static u8 in[sizeof(mpu_msg)];
  static char q[120];
  u8 old[3];
  u16 polls, n = 0, i;
  u32 t0, tw = 0, tl = 0, tf = 0, ts, w;
  long us;
  int r;

  mpu_smart();
  us = mpu_cmd(0x3F, &polls);
  if (us < 0) {
    res(c->id, R_FAIL, "3Fh: no acknowledge, so no UART mode");
    return;
  }
  mpu_irq_on(k == 7, k == 7, old);
  irq_clear();
  t0 = H->now();
  for (i = 0; i < sizeof(mpu_msg); i++) {
    w = H->now();
    while (mpu_status() & 0x40) {
      if (k == 6)
        while (n < sizeof(in) && !(mpu_status() & 0x80)) {
          if (!n)
            tf = H->now();
          in[n++] = (u8)H->inb(mpu);
          tl = H->now();
        }
      if (since(w) > tk(20000))
        break;
    }
    if (since(w) > tw)
      tw = since(w);
    H->outb(mpu, mpu_msg[i]);
  }
  ts = since(t0);
  w = H->now(); // the rest, and 20 ms of nothing
  while (since(w) < tk(20000)) {
    if (k == 6 && n < sizeof(in) && !(mpu_status() & 0x80)) {
      if (!n)
        tf = H->now();
      in[n++] = (u8)H->inb(mpu);
      tl = w = H->now();
    } else if (k == 7 && mpu_n && mpu_tb != tl)
      tl = w = mpu_tb;
    H->idle();
  }
  if (k == 7) {
    for (i = 0; i < mpu_n && i < sizeof(in); i++)
      in[i] = mpu_in[i];
    n = mpu_n;
    tf = mpu_ta;
    tl = mpu_tb;
  }
  r = mpu_compare(q, in, n);
  if (n > 1)
    res(c->id, r == 1 ? R_PASS : R_FAIL,
        "%s; the first %lu us after the start, then %lu us a byte; out: %u "
        "bytes in %lu us, %lu us at most for room",
        q, (unsigned long)us_of(tf - t0),
        (unsigned long)(us_of(tl - tf) / (n - 1)), (u16)sizeof(mpu_msg),
        (unsigned long)us_of(ts), (unsigned long)us_of(tw));
  else
    res(c->id, n ? R_FAIL : R_INFO,
        "%s; out: %u bytes in %lu us, %lu us at most for room", q,
        (u16)sizeof(mpu_msg), (unsigned long)us_of(ts),
        (unsigned long)us_of(tw));
  if (k == 7 && nmpu)
    res(c->id, R_INFO,
        "%u interrupts for %u bytes, Config_Base+6 %02X at the first and %02X "
        "after its bytes",
        nmpu, mpu_n, mpu_st, mpu_after);
  mpu_irq_back(old);
  mpu_smart();
}

static void run_mpu(const struct ecase *c, const struct pc *p) {
  u8 old64;

  if (!cfg) {
    res(c->id, R_SKIP, "no Config_Base");
    return;
  }
  if (!mpu) {
    res(c->id, R_SKIP,
        "the BIOS left the MPU-401 off (LDN 1 64h and 65h are 0, or card 25h "
        "bit 0 puts it in LDN 3), and the probe doesn't turn it on");
    return;
  }
  chip_reset(3);
  // the MPU-401's request off while the case reads its bytes itself, so
  // that the handler takes no acknowledge; on again only where asked
  old64 = mix_r(0x64);
  if (p->kind && (old64 & 0x40))
    mix_w(0x64, (u8)(old64 & ~0x40));
  switch (p->kind) {
  case 0:
    mpu_cfg(c);
    break;
  case 1:
    mpu_ack(c, 0xFF);
    break;
  case 2:
    mpu_ack(c, 0x3F);
    break;
  case 3:
  case 4:
  case 5:
    mpu_irq(c, p->kind);
    break;
  default:
    mpu_loop(c, p->kind);
    break;
  }
  if (p->kind && (old64 & 0x40))
    mix_w(0x64, old64);
  chip_reset(3);
}

// --- what the drivers' fixes rest on -----------------------------------------

#define CLK_768 768193.5  // the "768 kHz" clock as measured: the master / 31
#define FM_HZ 49612.5     // the music DAC's rate, the master / 480
#define FM_F 583          // fm_note's F-number at block 4: 441.3 Hz
#define FM 0x388          // the FM's ports (ESFM)
#define READINGS 100000UL // count readings a case takes (400 in the short)
#define PIECE 32          // readings in a row, time between them
#define SKIP 256          // a recording's bytes left out by its end
#define RATIO_PPM 50      // two of the chip's rates against each other
#define PIT_PPM 150       // a rate against the PIT, whose crystal is off too

// the case kinds (k)
enum { K_TORN = 1, K_AGREE, K_CLK, K_FMRATE, K_FM4, K_FM5, K_ADC };

// a channel's count read once as a game reads it: the flip-flop cleared,
// the low byte, the high byte, interrupts off; past the memory manager
// where there is a window
static u16 count_once(u8 ch) {
  static struct esp_io io[3];
  u16 n = 0, c;

  if (window) {
    io_add(io, &n, ESP_OUT, ff_port(ch), 0);
    io_add(io, &n, ESP_IN, count_port(ch), 0);
    io_add(io, &n, ESP_IN, count_port(ch), 0);
    if (H->phys(io, n))
      return (u16)(io[1].value | (io[2].value << 8));
  }
  H->lock();
  H->outb(ff_port(ch), 0);
  c = H->inb(count_port(ch));
  c |= (u16)(H->inb(count_port(ch)) << 8);
  H->unlock();
  return c;
}

// the count as the fixes read it (esssb16's ch8_read, the VxD's and
// ES1869.DRV's DmaCountTwice and a1_count): until two readings in a row
// agree within 32, four at most, the last kept
static u16 count_agree(u8 ch) {
  u16 x = count_once(ch), old;
  int i;

  for (i = 0; i < 3; i++) {
    old = x;
    x = count_once(ch);
    if ((u16)(x - old + 32) <= 64)
      break;
  }
  return x;
}

// the position a count gives in a ring of units, from 0
static u16 count_pos(u16 count, u16 units) {
  long p = (long)units - 1 - (long)count;

  p %= (long)units;
  return (u16)(p < 0 ? p + units : p);
}

// a least-squares line through (time, units moved): its slope is a rate
struct fit {
  double n, t, m, tt, tm;
};

static void fit_add(struct fit *f, double t, double m) {
  f->n += 1;
  f->t += t;
  f->m += m;
  f->tt += t * t;
  f->tm += t * m;
}

static double fit_slope(const struct fit *f) {
  double d = f->n * f->tt - f->t * f->t;

  return f->n < 3 || d <= 0 ? 0 : (f->n * f->tm - f->t * f->m) / d;
}

// a case's time, its sounds' shorter
static u32 meas_ms(const struct pc *p) {
  u32 ms = p->ms;

  if (O & ESP_O_TINY)
    ms = ms / 8 < 80 ? 80 : ms / 8;
  return ms;
}

// the engines' counts read every millisecond for ms, from when the FIFOs
// had their fill on, through a least-squares line each: their rates in
// frames a second into rate; when it began and ended into parts
static void meas_rates(u32 ms, double *rate, u32 *parts) {
  static struct fit f[2];
  u32 t0 = H->now(), t;
  int i;

  memset(f, 0, sizeof(f));
  settle = tk(60000UL);
  parts[0] = t0;
  while (since(t0) < tk(ms * 1000UL)) {
    t = since(t0);
    eng_sample(t0);
    if (t >= settle)
      for (i = 0; i < 2; i++)
        if (en[i].on)
          fit_add(&f[i], (double)us_of(t) / 1e6, (double)en[i].moved);
    if (!pass_time(1000))
      break;
  }
  parts[1] = H->now();
  for (i = 0; i < 2; i++)
    rate[i] = en[i].on
                  ? fit_slope(&f[i]) * en[i].per_unit / frame_bytes(en[i].fmt)
                  : 0;
}

// how far a from b, in parts a million
static double ppm(double a, double b) { return b ? (a / b - 1) * 1e6 : 0; }

// torn and agree: the engine's channel read READINGS times while it plays,
// muted, PIECE readings in a row with time between, once each (a game's
// way) or until two agree (the fixes'); the torn readings among them
// (tears.c), and steps back of more than 2 units
static void meas_count(const struct ecase *c, const struct pc *p) {
  static u16 pos[PIECE];
  static struct tears t;
  struct eng *e = &en[(p->eng & E2) ? 1 : 0];
  u32 n = (O & ESP_O_TINY) ? 400 : READINGS, i;
  u16 j, k;
  int agree = p->kind == K_AGREE, ok;

  chip_reset(3);
  ext_on();
  plan(p);
  fill_tone(e, p->hz1, 0, p->amp);
  set_71(p);
  ack1 = ack2 = 1;
  if (e == &en[0])
    a1_program(p, e);
  else
    a2_program(p, e);
  eng_dma(p, e, 1);
  irq_clear();
  eng_start(p);
  pass_time(60000UL);
  tears_init(&t, e->units, 2, 256);
  for (i = 0; i < n && !escaped(); i += k) {
    k = (u16)(n - i < PIECE ? n - i : PIECE);
    for (j = 0; j < k; j++)
      pos[j] =
          count_pos(agree ? count_agree(e->ch) : count_once(e->ch), e->units);
    tears_add(&t, pos, k);
    H->idle();
  }
  eng_stop();
  ok = !tears_torn(&t) && !t.back;
  res(c->id, agree ? (ok ? R_PASS : R_FAIL) : R_INFO,
      "%lu readings of channel %u's count %s, %lu torn (%lu near 128, %lu "
      "near 256, %lu more), the worst %ld off; %lu steps back, %lu jumps; "
      "a ring of %u",
      (unsigned long)t.readings, e->ch,
      agree ? "until two agree within 32" : "once each, as a game reads it",
      (unsigned long)tears_torn(&t), (unsigned long)t.torn128,
      (unsigned long)t.torn256, (unsigned long)t.torn_other, (long)t.worst,
      (unsigned long)t.back, (unsigned long)t.jumps, e->units);
}

// clk768: Audio 1 at 44,100 Hz on the 793.8 kHz clock (A1h EEh) and Audio
// 2 at 48 kHz on the 768 kHz one (70h F0h) together, muted: their rates by
// the PIT, and against each other, which the PIT doesn't enter
static void meas_clock(const struct ecase *c, const struct pc *p) {
  u32 parts[2];
  double rate[2], r, dr, da;
  int ok;

  if (no_a2(c))
    return;
  chip_reset(3);
  ext_on();
  plan(p);
  fill_tone(&en[0], p->hz1, 0, p->amp);
  fill_tone(&en[1], p->hz2, 0, p->amp);
  set_71(p);
  ack1 = ack2 = 1;
  a1_program(p, &en[0]);
  eng_dma(p, &en[0], 1);
  a2_program(p, &en[1]);
  eng_dma(p, &en[1], 1);
  eng_first_counts();
  irq_clear();
  eng_start(p);
  meas_rates(meas_ms(p), rate, parts);
  eng_stop();
  r = rate[0] ? rate[1] / rate[0] : 0;
  dr = ppm(r, 540.0 / 496.0);
  da = ppm(rate[1], CLK_768 / 16);
  ok = r && fabs(dr) <= RATIO_PPM && fabs(da) <= PIT_PPM;
  res(c->id, ok ? R_PASS : R_FAIL,
      "Audio 1 %.2f Hz, Audio 2 %.2f Hz by the clock; Audio 2 / Audio 1 "
      "%.6f, %+.0f ppm from 540/496 (the clocks 30/31 apart); Audio 2 %+.0f "
      "ppm from 768193.5/16 Hz, %+.0f ppm from 48000 Hz",
      rate[0], rate[1], r, dr, da, ppm(rate[1], 48000.0));
}

// a register of the FM in ESFM's native mode: its address's low and high
// bytes at 388h+2 and +3, its value at +1
static void fm_w(u16 reg, u8 v) {
  H->outb(FM + 2, (u8)reg);
  H->outb(FM + 3, (u8)(reg >> 8));
  H->outb(FM + 1, v);
}

// voice 0's operator 0 alone keyed on, a sine at full level at 441.3 Hz
// (F-number 583 and block 4 at 49,612.5 Hz) on the sides that register 6
// bits 5:4 give it (sides), its other operators silent; with sides 0 the
// key off, every operator silent, and native mode left. Native mode comes
// with 105h = 80h through the OPL3's second bank (the Linux report), and
// ends with a write to 388h
static void fm_note(u8 sides) {
  static const u8 op0[8] = {
      0x21, 0x00, 0xF0, 0x0F, FM_F & 0xFF, 0x10 | FM_F >> 8, 0x00, 0xE0};
  u16 op, r;
  u8 v;

  H->outb(FM + 2, 0x05);
  H->outb(FM + 3, 0x80);
  if (!sides)
    fm_w(0x240, 0x00);
  for (op = 0; op < 4; op++)
    for (r = 0; r < 8; r++) {
      v = (u8)(r == 1 ? 0x3F : 0x00);
      if (op == 0 && sides)
        v = (u8)(r == 6 ? sides : op0[r]);
      fm_w((u16)(op * 8 + r), v);
    }
  if (sides)
    fm_w(0x240, 0x01);
  else
    H->outb(FM, 0x00);
}

// what a recording holds: each side's level and the tone's, in dBFS (a
// full-scale sine at 0), the means taken out, and how far the tone is over
// the rest of the sound
struct heard {
  u16 frames;
  double lv[2], tone, snr;
};

static double dbfs(double power) {
  power /= 32768.0 * 32768.0 / 2;
  return power > 1e-12 ? 10 * log10(power) : -120;
}

// the last lap of Audio 1's ring of 16-bit frames, from the oldest frame
// on (SKIP bytes after where the DMA stood at count, to SKIP before it),
// whole cycles of hz at rate where it can: its levels and hz's
static void listen(const struct eng *e, u16 count, double hz, double rate,
                   struct heard *h) {
  static u8 buf[256];
  u16 fb = frame_bytes(e->fmt), at, len, j, n, cyc;
  double s[2], ss[2], x, m, c1, s1, cr = 1, ci = 0, t, re = 0, im = 0;
  double sc = 0, ssn = 0, smm = 0, tot, a2;
  int k, chans = (e->fmt & FST) ? 2 : 1;

  memset(h, 0, sizeof(*h));
  s[0] = s[1] = ss[0] = ss[1] = 0;
  n = (u16)((e->units - 2 * SKIP) / fb);
  cyc = (u16)(rate / hz + 0.5);
  if (cyc && fabs(rate / hz - cyc) < 1e-6 && n >= cyc)
    n = (u16)(n - n % cyc);
  at = (u16)((count_pos(count, e->units) + SKIP + fb - 1) / fb * fb);
  c1 = cos(2 * 3.14159265358979 * hz / rate);
  s1 = sin(2 * 3.14159265358979 * hz / rate);
  for (h->frames = 0; h->frames < n;) {
    at = (u16)(at % e->units);
    len = (u16)(sizeof(buf) - sizeof(buf) % fb);
    if (len > e->units - at)
      len = (u16)(e->units - at);
    if (len > (u16)((n - h->frames) * fb))
      len = (u16)((n - h->frames) * fb);
    H->peek(e->addr + at, buf, len);
    for (j = 0; j < len; j = (u16)(j + fb), h->frames++) {
      m = 0;
      for (k = 0; k < chans; k++) {
        x = (double)(s16)(buf[j + 2 * k] | (buf[j + 2 * k + 1] << 8));
        s[k] += x;
        ss[k] += x * x;
        m += x / chans;
      }
      smm += m * m;
      re += m * cr;
      im += m * ci;
      sc += cr;
      ssn += ci;
      t = cr * c1 - ci * s1;
      ci = cr * s1 + ci * c1;
      cr = t;
    }
    at = (u16)(at + len);
  }
  if (!h->frames)
    return;
  for (k = 0; k < 2; k++) {
    m = s[k < chans ? k : 0] / h->frames;
    h->lv[k] = dbfs(ss[k < chans ? k : 0] / h->frames - m * m);
  }
  // the tone's amplitude from the sound with its mean out, and its share
  m = (s[0] + (chans > 1 ? s[1] : 0)) / chans / h->frames;
  re -= m * sc;
  im -= m * ssn;
  a2 = 4 * (re * re + im * im) / ((double)h->frames * h->frames);
  tot = smm - (double)h->frames * m * m;
  h->tone = dbfs(a2 / 2);
  t = tot - a2 / 2 * h->frames;
  h->snr = t > 0 ? 10 * log10(a2 / 2 * h->frames / t) : 99;
}

// fmrate, fm4, fm5 and adc52: Audio 1 records 16-bit stereo as
// typef.off.r1_s_b2 does, the music DAC's samples through 7Fh bit 4 (bit 0
// clear, the DAC the FM's) with the FM at 36h CCh and, for fm4 and fm5, a
// note on the side its register 6 says; for adc52 at 52,920 Hz through
// record source 7, Audio 2's tone, with B4h at 0 dB and the mixer's other
// inputs muted. Audio 2 plays against it where the spec has it, for
// fmrate muted, as the rates' reference
static void meas_rec(const struct ecase *c, const struct pc *p) {
  static const u8 inputs[] = {0x14, 0x1A, 0x36, 0x38, 0x3A, 0x3C, 0x3E, 0x6D};
  static char syms[8], tf[48];
  static u8 old_in[sizeof(inputs)];
  struct eng *a = &en[0], *b = &en[1];
  struct heard h;
  u32 parts[2], tm = 0;
  double rate[2], r, dr, da;
  u8 old7f = 0, old36 = 0, old1c = 0, sides = 0;
  u16 count, i;
  int b4 = -1, adc = p->kind == K_ADC, ok;

  if (dma1 >= 4) {
    res(c->id, R_SKIP, "Audio 1 is on the 16-bit channel %u", dma1);
    return;
  }
  if ((p->eng & E2) && no_a2(c))
    return;
  if (p->kind == K_FM4)
    sides = 0x10;
  else if (p->kind == K_FM5)
    sides = 0x20;
  if (strcmp(c->expect, "-"))
    tm = sound_marker(syms);
  chip_reset(3);
  ext_on();
  plan(p);
  ack1 = ack2 = 1;
  set_71(p);
  if (b->on) {
    fill_tone(b, p->hz2, 0, p->amp);
    a2_program(p, b);
    eng_dma(p, b, 1);
  }
  rec_program(p, a, 1);
  if (adc) {
    b4 = reg_r(0xB4);
    reg_w(0xB4, 0x44);
    old1c = mix_r(0x1C);
    mix_w(0x1C, (u8)((old1c & ~0x17) | 0x07));
    for (i = 0; i < sizeof(inputs); i++) {
      old_in[i] = mix_r(inputs[i]);
      mix_w(inputs[i], 0x00);
    }
  } else {
    old7f = mix_r(0x7F);
    mix_w(0x7F, (u8)((old7f | 0x10) & ~0x01));
    old36 = mix_r(0x36);
    mix_w(0x36, 0xCC);
  }
  typef_of(dma1, tf);
  put("%-20s spec  %s", c->id, c->spec);
  put("%-20s START %s", c->id, tf);
  eng_first_counts();
  irq_clear();
  if (b->on)
    mix_w(0x78, r78_run);
  reg_w(0xB8, 0x0F);
  if (sides)
    fm_note(sides);
  meas_rates(meas_ms(p), rate, parts);
  if (sides)
    fm_note(0);
  reg_w(0xB8, 0x00);
  count = dma_left(dma1);
  eng_stop();
  if (adc) {
    ext_on();
    if (b4 >= 0)
      reg_w(0xB4, (u8)b4);
    for (i = sizeof(inputs); i--;)
      mix_w(inputs[i], old_in[i]);
    mix_w(0x1C, old1c);
  } else {
    mix_w(0x36, old36);
    mix_w(0x7F, old7f);
  }
  listen(a, count, adc ? SND_HZ : FM_F * FM_HZ / 65536.0, adc ? a->rate : FM_HZ,
         &h);
  if (adc) {
    ok = h.tone >= -40 && h.snr >= 30 && fabs(ppm(rate[0], a->rate)) <= 5000;
    res(c->id, ok ? R_PASS : R_FAIL,
        "Audio 1 records at %.1f Hz (%.0f set) by the clock; %u frames: the "
        "tone %.1f dBFS, %.1f dB over the rest; left %.1f, right %.1f dBFS",
        rate[0], a->rate, h.frames, h.tone, h.snr, h.lv[0], h.lv[1]);
  } else if (p->kind == K_FMRATE) {
    r = rate[1] ? rate[0] / rate[1] : 0;
    dr = ppm(r, 540.0 / 480.0);
    da = ppm(rate[0], FM_HZ);
    ok = r && fabs(dr) <= RATIO_PPM && fabs(da) <= PIT_PPM;
    res(c->id, ok ? R_PASS : R_FAIL,
        "the music DAC records at %.2f Hz, Audio 2 plays at %.2f by the "
        "clock; their ratio %.6f, %+.0f ppm from 540/480; the music DAC %+.0f "
        "ppm from 49612.5 Hz",
        rate[0], rate[1], r, dr, da);
  } else {
    // the note's side 20 dB over the other: the side ESFM.DRV's TrueSides
    // puts a channel panned that way on
    double lv = sides == 0x20 ? h.lv[0] : h.lv[1];
    double other = sides == 0x20 ? h.lv[1] : h.lv[0];
    ok = lv >= -50 && lv - other >= 20;
    res(c->id, ok ? R_PASS : R_FAIL,
        "register 6 %02Xh: left %.1f, right %.1f dBFS, the tone %.1f dBFS, "
        "%u frames at %.1f Hz%s",
        sides, h.lv[0], h.lv[1], h.tone, h.frames, rate[0],
        ok ? ""
        : lv < -50 && other < -50
            ? "; no FM in the recording"
            : "; not on its side alone: TrueSides would be wrong here");
  }
  if (strcmp(c->expect, "-"))
    sound_line(c->id, syms, tm, parts, 2, c->expect);
}

static void run_meas(const struct ecase *c, const struct pc *p) {
  if (p->kind == K_TORN || p->kind == K_AGREE) {
    if ((p->eng & E2) && no_a2(c))
      return;
    meas_count(c, p);
  } else if (p->kind == K_CLK)
    meas_clock(c, p);
  else
    meas_rec(c, p);
}

// --- the run -----------------------------------------------------------------

static unsigned group_of(const char *id) {
  static const char *const names[] = {"env",   "rst", "a1",     "a2",  "both",
                                      "h1",    "h4",  "stream", "fix", "lvl",
                                      "typef", "mpu", "meas"};
  unsigned i, n;

  for (i = 0; i < ESS_ARRAY_SIZE(names); i++) {
    n = (unsigned)strlen(names[i]);
    if (!strncmp(id, names[i], n) && id[n] == '.')
      return 1U << i;
  }
  return 0;
}

// whether one of only's names starts id, a name least long at least; all
// of them without names, unless a name is needed
static int wanted(const char *id, const char *only, unsigned least) {
  const char *s = only, *e;
  unsigned n;

  if (only == NULL || !*only)
    return !least;
  while (*s) {
    e = strchr(s, ',');
    n = e ? (unsigned)(e - s) : (unsigned)strlen(s);
    if (n && n >= least && !strncmp(id, s, n))
      return 1;
    if (!e)
      break;
    s = e + 1;
  }
  return 0;
}

static int has_sound(const struct ecase *c) { return strcmp(c->expect, "-"); }

// whether the run takes case c: its group, the names asked for (an opt-in
// group's only by a name as long as the group's), the short and the silent
// runs
static int in_run(const struct ecase *c, unsigned groups, const char *only) {
  struct pc p;
  unsigned g = group_of(c->id);

  if (!(g & groups) ||
      !wanted(c->id, only,
              (g & ESP_G_OPTIN) ? (unsigned)(strchr(c->id, '.') - c->id) : 0))
    return 0;
  if ((O & ESP_O_SILENT) && has_sound(c))
    return 0;
  spec_base(&p, c->id);
  return spec_parse(&p, c->spec) || !(O & ESP_O_SHORT) || p.sh;
}

static void run_case(const struct ecase *c) {
  struct pc p;
  int bad;

  spec_base(&p, c->id);
  bad = spec_parse(&p, c->spec);
  if (bad) {
    res(c->id, R_FAIL, "the spec doesn't parse at %d: %s", bad, c->spec);
    return;
  }
  say(c->id);
  switch (p.run) {
  case RUN_PLAY:
    run_play(c, &p);
    break;
  case RUN_MACHINE:
    run_machine(c);
    break;
  case RUN_CARD:
    run_card(c);
    break;
  case RUN_MIXER:
    run_mixer(c);
    break;
  case RUN_DMA:
    run_dma(c);
    break;
  case RUN_RST:
    run_rst(c, &p);
    break;
  case RUN_REACH:
    run_reach(c, &p);
    break;
  case RUN_READ:
    run_read(c, &p);
    break;
  case RUN_FF:
    run_ff(c, &p);
    break;
  case RUN_CROSS:
    run_cross(c, &p);
    break;
  case RUN_STALE:
    run_stale(c, &p);
    break;
  case RUN_LOAD:
    run_load(c, &p);
    break;
  case RUN_STREAM:
  case RUN_MIRROR:
  case RUN_PACE:
    run_stream(c, &p);
    break;
  case RUN_MASK:
    run_mask(c, &p);
    break;
  case RUN_TYPEF:
    run_typef(c, &p);
    break;
  case RUN_MPU:
    run_mpu(c, &p);
    break;
  case RUN_MEAS:
    run_meas(c, &p);
    break;
  }
}

static void head(unsigned groups, const char *only) {
  put("essprobe %s: the ES1869 itself, without a front", ESP_VERSION);
  put("Send this file back, and the recording of a recorded run. Each line");
  put("is a case: PASS, FAIL, INFO (what was measured), SKIP; spec lines");
  put("give each case's settings.");
  section("probe", "the run");
  put("base %Xh, clock %luHz, area %05lXh, options %04X, groups %04X%s%s",
      C->base, (unsigned long)C->hz, (unsigned long)C->area, O, groups,
      only != NULL && *only ? ", only " : "", only != NULL ? only : "");
}

static void summary(void) {
  u16 i;
  char *q;

  section("summary", "done");
  put("pass=%u fail=%u info=%u skip=%u%s", counts[R_PASS], counts[R_FAIL],
      counts[R_INFO], counts[R_SKIP], stop_now ? " (stopped)" : "");
  if (nfailed) {
    q = text + sprintf(text, "failed:");
    for (i = 0; i < nfailed; i++)
      q += sprintf(q, " %s", failed[i]);
    H->line(text);
  }
}

int esp_run(const struct esp_hal *hal, const struct esp_card *card,
            unsigned opts, unsigned groups, const char *only) {
  static const char *const gname[] = {"env",   "rst", "a1",     "a2",  "both",
                                      "h1",    "h4",  "stream", "fix", "lvl",
                                      "typef", "mpu", "meas"};
  static const char *const gwhat[] = {
      "the machine and the card",
      "what each reset clears",
      "Audio 1 alone",
      "Audio 2 alone",
      "both engines at once",
      "the DMA controllers behind the memory manager",
      "what the engines do to the machine",
      "a game's refills behind the count",
      "which start keeps a 16-bit stream in step",
      "full scale at the top levels: where the chip clips",
      "recordings under the PIIX4's Type F timing, which can stop the "
      "machine",
      "the MPU-401: its setup, its interrupt, and MIDI through a loopback "
      "cable",
      "what the drivers' fixes rest on: torn count readings, the clocks, the "
      "FM's sides and rate, the ADC's top rate"};
  u16 i;
  unsigned g, last_g = 0;
  int v, loud = 0, asked = 0, skip = 0;

  H = hal;
  C = card;
  O = opts;
  B = card->base;
  stop_now = 0;
  memset(counts, 0, sizeof(counts));
  nfailed = 0;
  nkeep = 0;
  sound_no = 0;
  irq_ready = 0;
  window = 0;
  snd_init();
  head(groups, only);
  if (!find_card()) {
    res("card", R_FAIL, "no ES1869 answers at %Xh: is BLASTER's A right?", B);
    summary();
    H = NULL;
    return counts[R_FAIL];
  }
  if (H->phys != NULL) {
    static struct esp_io io[1];
    io[0].kind = ESP_IN, io[0].port = 0x08;
    window = H->phys(io, 1);
  }
  // both engines' interrupts on Audio 1's, unmasked at Config_Base+7
  if (cfg) {
    v = pnp_r(1, 0x72);
    if (v >= 0 && (v & 0x0F) != irq)
      pnp_w(0x72, irq);
    v = cfg_r(7);
    if ((v & 0x03) != 0x03)
      cfg_w(7, (u8)(v | 0x03));
  }
  if (H->hook != NULL)
    H->hook(irq);
  irq_ready = 1;
  for (i = 0; i < ESS_ARRAY_SIZE(cases); i++)
    if (group_of(cases[i].id) == ESP_G_LVL && in_run(&cases[i], groups, only))
      loud = 1;
  // after /K: the cases up to the one the last run stopped in are left
  // out, when that one is in this run
  if (C->hung != NULL)
    for (i = 0; i < ESS_ARRAY_SIZE(cases); i++)
      if (!strcmp(cases[i].id, C->hung) && in_run(&cases[i], groups, only))
        skip = 1;
  if (O & ESP_O_RECORD)
    record_start(loud);
  for (i = 0; i < ESS_ARRAY_SIZE(cases) && !stop_now; i++) {
    const struct ecase *c = &cases[i];
    if (!in_run(c, groups, only))
      continue;
    if (skip && strcmp(c->id, C->hung))
      continue;
    g = group_of(c->id);
    if (g != last_g) {
      unsigned k = 0;
      while ((1U << k) != g)
        k++;
      section(gname[k], gwhat[k]);
      last_g = g;
    }
    if (skip) {
      skip = 0;
      res(c->id, R_FAIL,
          "the machine stopped in this case; /K went on after "
          "it");
      continue;
    }
    if (g == ESP_G_TYPEF && !asked) {
      asked = 1;
      if (!typef_ask()) {
        stop_now = 1;
        break;
      }
    }
    run_case(c);
  }
  if ((O & ESP_O_RECORD) && !stop_now)
    record_end();
  chip_reset(3);
  irq_ready = 0;
  if (H->hook != NULL)
    H->hook(0);
  restore_all();
  summary();
  H = NULL;
  return counts[R_FAIL];
}
