/*
 * ess3d's panel on Windows: the 3-D panel of src/ui in a popup window of
 * its own, which the tray opens from its icon. The panel is drawn in bands
 * of an 8-bit DIB and takes the mouse, the wheel and the keys, and what it
 * sets goes to the chip at once, through ess3d's commands.
 *
 * Notes:
 *
 * The panel draws BAND_ROWS rows at a time into a bottom-up DIB, which
 * SetDIBitsToDevice puts on the screen, so no buffer comes near 64 KB. The
 * bands drawn are kept, a global block each, and what the panel marks
 * dirty is drawn into them at once, hidden or not, so that WM_PAINT only
 * copies them to the screen: the panel is drawn whole once, as the tray
 * starts, and an open costs a copy. Without the memory for them it draws
 * each band as it paints, as before. The log gives the time of the whole
 * draw and of each open. On
 * a display of 256 colors the window realizes a palette of the panel's
 * colors and the DIB indexes it (DIB_PAL_COLORS); with more colors the DIB
 * carries them as RGB, which the theme keeps exact in RGB565.
 *
 * The registers an input sets are written once no more mouse or key input
 * waits, or at the timer's next tick, so that a fast drag writes the chip
 * as often as it can take it rather than at every pixel, inside one winio
 * bracket: a switch of 50h through ess3d_run, which reads the setting
 * first and back after, and a slider's register alone, read back once
 * (ess3d_set_level, ess3d_set_byte). The chip's answer goes back to the
 * panel and to the tray (pw_changed). A timer every PW_MS reads the live
 * gain (5Eh) for the limit's reduction where reading has no side effects,
 * ticks the panel's help and notices the pointer leaving. The graph's model
 * is worked out after an input once no more mouse or key input waits, so
 * that the graph follows a drag, a key held down or the wheel, and a slow
 * machine leaves out steps of the graph rather than of the input. The wheel
 * comes from wheel.c's wheel_other a notch at a time, and the dirty part is
 * drawn at once.
 *
 * While the panel shows and STREAM is on, it reads a burst of the
 * processor's output (src/s3dstrm.h) at every frame. With ES1869.VXD's
 * function 0410 (version 1.32) the VxD reads FAST_N samples, each right
 * after a rising edge of the processor's clock, so the samples are
 * conversions one after another, in about 3 ms. Without it the panel reads
 * STREAM_N samples a register at a time through esshw (5Ch bit 5 set, a
 * read of 5Ch and four of 5Eh a sample, 5Ch put back) in one winio bracket,
 * where reading has no side effects, as for the live gain. With /sim the
 * output is simulated (panel_sim). The log gives the time of the first
 * bursts, and at the close the time spent in bursts, drawing and the blits.
 *
 * ESS3DTK.DLL, the panel's 16-bit helper (ess3dgx.h), ticks the frames
 * every PW_FRAME_MS from a multimedia timer. With DirectDraw=1 in ESS3D.INI
 * ESS3DDD.DLL, the 32-bit one, puts the scope on the screen with DirectDraw:
 * a dirty part that lies in the scope goes into the cache as any other,
 * then to the screen through the helper instead of WM_PAINT. It is off by
 * default because on the Armada's C&T 69000 a DirectDraw frame took 1.9 ms
 * (its Lock 1.5 ms, with or without the Win16 lock, rounds 14-16) and
 * GDI's copy 0.7 ms. Without the tick the frames come from a timer, every
 * PW_FAST_MS with function 0410 and every PW_STREAM_MS without.
 *
 * TIPS and STREAM are kept in ESS3D.INI in the Windows folder (Tips= and
 * Stream=, 1 or 0, in its [ess3d] section), read when the panel starts and
 * for a shot, and written when they change. DirectDraw= is only read.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <windows.h>

#include <mmsystem.h>
#include <stdio.h>
#include <string.h>

#include "ess3d.h"
#include "ess3dgx.h"
#include "ess3dpw.h"
#include "esshw.h"
#include "layout.h"
#include "panel.h"
#include "theme.h"
#include "vxdapi.h"
#include "wheel.h"
#include "winio.h"

#define PW_TIMER 1
#define PW_MS 100 // the live gain, the help's clock, the pointer's leaving
#define PW_STREAM 2
#define PW_STREAM_MS 110 // a burst of the output, two of the timer's ticks
#define PW_FAST_MS 55    // the same with function 0410: every tick
#define PW_FRAME (WM_USER + 0x40) // the helper's tick
#define PW_FRAME_MS 40            // its frames: 25 a second
#define STREAM_N 128              // samples a burst, 5 register reads each
#define FAST_N 64      // samples a frame through function 0410, about 3 ms
#define SHOT_BURSTS 12 // what a shot shows of the output
#define BAND_ROWS 64   // rows of a band, LAY_W bytes each
#define BANDS ((LAY_H + BAND_ROWS - 1) / BAND_ROWS)
#define PW_INI "ESS3D.INI" // the panel's settings, in the Windows folder
#define PW_SECTION "ess3d"

void (*pw_changed)(int err, const struct ess3d_state *s);
void (*pw_hidden)(void);
void (*pw_log)(const char *text);
void (*pw_manual)(int topic);

static HWND pw;
static HINSTANCE pw_inst; // ess3d.exe, whose folder holds the helper
static struct panel pnl;
static struct ess3d_state st;  // the setting as the chip returned it
static HPALETTE pal;           // the panel's colors on a display of 256
static int model_due;          // the graph waits for panel_model()
static int regs_due;           // registers the panel set wait to be written
static DWORD chip_ms, draw_ms; // since the panel opened: in the chip, drawing
static unsigned writes, draws; // and how many times
static DWORD burst_ms, shown;  // reading the output, and the open's time
static unsigned bursts;        // and how many bursts
static DWORD blit_ms;          // the scope's blits through DirectDraw
static unsigned blits, blit_fails;
static DWORD paint_ms; // WM_PAINT's copies to the screen
static unsigned paints;
static unsigned gx_state; // GX_* of the helper, while the stream runs
static int use_dd;        // DirectDraw=1 in ESS3D.INI: the scope through it
static unsigned late;     // the last burst's samples read without the clock
static int inside;        // the pointer is over the panel
static u8 band[LAY_W * BAND_ROWS];
static HGLOBAL cache_mem[BANDS];
static u8 FAR *cache[BANDS]; // the panel as drawn, a band each, bottom up
static int cached;           // 1 while the cache holds all of the panel
static u8 raw[4 * STREAM_N]; // a burst of the output as read
static DWORD stream_at;      // when the last one was
static unsigned stream_logs; // the bursts whose time went to the log
static int stream_err;       // the last burst's error, told once

// the band's DIB header, with the panel's colors as RGB or as indexes
static struct {
  BITMAPINFOHEADER h;
  RGBQUAD c[C_COUNT];
} dib;
static struct {
  BITMAPINFOHEADER h;
  WORD i[C_COUNT];
} dibp;

// --- the chip ---------------------------------------------------------------

// the panel's registers from a setting: 50h from its bits, 52h from the
// level, 54h-5Ah from their fields
static void regs_of(const struct ess3d_state *s, u8 *reg) {
  int i, r;

  reg[S3DM_R50] =
      (u8)(s->enable << 3 | s->run << 2 | s->monitor << 1 | (s->limit & 1));
  reg[S3DM_R52] = s->level;
  for (i = 0; i < ess3d_regs(); i++) {
    r = (ess3d_reg_addr(i) - 0x50) / 2;
    if (r >= S3DM_R54 && r <= S3DM_R5A)
      reg[r] = (u8)ess3d_reg_byte(s, i);
  }
}

static void add(struct ess3d_cmd *c, int op, int arg, u8 reg, u8 value) {
  struct ess3d_action *a;

  if (c->nact >= ESS3D_MAX_ACTIONS)
    return;
  a = &c->act[c->nact++];
  a->op = (u8)op;
  a->arg = (s8)arg;
  a->reg = reg;
  a->value = value;
}

// a slider's registers, 52h to 5Ah, each written whole and read back
// once: 58h's two fields, the fall and the rise, in one byte
static int write_quick(int mask) {
  int r, e, err = winio_begin();

  if (err < 0)
    return err;
  if (mask & 1 << S3DM_R52)
    err = ess3d_set_level(&st, (u8)(pnl.reg[S3DM_R52] & 63));
  for (r = S3DM_R54; err >= 0 && r <= S3DM_R5A; r++) {
    if (!(mask & 1 << r))
      continue;
    e = ess3d_set_byte(&st, (u8)(0x50 + 2 * r), pnl.reg[r]);
    if (e < 0 || err == 0)
      err = e;
  }
  winio_end();
  return err;
}

// 50h's switches as ess3d's commands, which release the reset too, as on
// the command line, with whatever else changed: 1 with *err, or 0 when
// nothing needs writing
static int write_switches(int mask, int *err) {
  struct ess3d_cmd c;
  u8 v = pnl.reg[S3DM_R50];
  int r;

  memset(&c, 0, sizeof(c));
  if ((v >> 3 & 1) != st.enable || (v & 8 && !st.run))
    add(&c, v & 8 ? ESS3D_ON : ESS3D_OFF, 0, 0, 0);
  if ((v >> 1 & 1) != st.monitor)
    add(&c, ESS3D_MONITOR, v >> 1 & 1, 0, 0);
  if ((v & 1) != st.limit)
    add(&c, ESS3D_LIMIT, v & 1, 0, 0);
  if (mask & 1 << S3DM_R52)
    add(&c, ESS3D_LEVEL, pnl.reg[S3DM_R52] & 63, 0, 0);
  for (r = S3DM_R54; r <= S3DM_R5A; r++)
    if (mask & 1 << r)
      add(&c, ESS3D_REG, 0, (u8)(0x50 + 2 * r), pnl.reg[r]);
  if (!c.nact)
    return 0;
  *err = winio_begin();
  if (*err == 0) {
    *err = ess3d_run(&c, &st);
    winio_end();
  }
  return 1;
}

// the registers the panel changed: a slider's alone, quickly, 50h's as
// commands; the chip's answer goes to the panel and the tray
static void write_changed(int mask) {
  u8 reg[S3DM_REGS];
  DWORD t0 = timeGetTime();
  int err;

  if (!mask)
    return;
  if (!(mask & 1 << S3DM_R50))
    err = write_quick(mask);
  else if (!write_switches(mask, &err))
    return;
  chip_ms += timeGetTime() - t0;
  writes++;
  if (err >= 0) {
    // the chip's answer, where it differs from what the panel set
    regs_of(&st, reg);
    if (memcmp(reg, pnl.reg, sizeof(reg)))
      panel_set_regs(&pnl, reg);
  }
  if (pw_changed)
    pw_changed(err, &st);
}

// the live gain, only where reading the mixer has no side effects
static int live_read(void) {
  int v, err;

  if (!winio_can_poll())
    return 0;
  err = winio_begin();
  if (err)
    return 0;
  v = esshw_mixer_read(0x5E);
  winio_end();
  return v >= 0 ? panel_set_live(&pnl, (u8)v) : 0;
}

// 1 when ES1869.VXD reads a burst itself (function 0410, version 1.32)
static int stream_fast(void) {
  return winio_path == WIO_VXDEXT && vxd.ext_version >= 0x0132;
}

// a burst of n samples of the processor's output: through function 0410,
// or in a winio bracket: 5Ch
// bit 5 set (bit 6, the hold, clear), a read of 5Ch to start each sample's
// cycle and four of 5Eh, and 5Ch put back; n, or a negative esshw error
static int stream_burst(unsigned n) {
  int old, v = 0, err;
  unsigned i, k;

  late = 0;
  if (stream_fast()) {
    err = vxd_ext_stream(raw, n, 1, &late);
    return err ? -err : (int)n;
  }
  err = winio_begin();
  if (err < 0)
    return err;
  old = esshw_mixer_read(0x5C);
  if (old < 0) {
    winio_end();
    return old;
  }
  err = esshw_mixer_write(0x5C, (u8)((old & 0x1F) | 0x20));
  for (i = 0; i < n && err >= 0 && v >= 0; i++) {
    v = esshw_mixer_read(0x5C);
    for (k = 0; k < 4 && v >= 0; k++) {
      v = esshw_mixer_read(0x5E);
      raw[4 * i + k] = (u8)v;
    }
  }
  esshw_mixer_write(0x5C, (u8)(old & 0x7F));
  winio_end();
  return err < 0 ? err : v < 0 ? v : (int)n;
}

// the output dt ms after the last burst, from the chip or simulated: what
// the panel answers; an error goes to the status strip, once
static int stream_read(unsigned dt) {
  DWORD t0 = timeGetTime();
  char b[96];
  int n;

  if (winio_path == WIO_SIM)
    return panel_sim(&pnl, 1);
  if (!winio_can_poll())
    n = -ESSHW_EINUSE;
  else {
    n = stream_burst(stream_fast() ? FAST_N : STREAM_N);
    burst_ms += timeGetTime() - t0;
    bursts++;
  }
  if (n < 0) {
    if (n != stream_err) {
      _bprintf(b, sizeof(b), "STREAM: %s", esshw_strerror(n));
      pw_status(b);
      stream_err = n;
    }
    return 0;
  }
  if (stream_err) {
    stream_err = 0;
    pw_status("");
  }
  if (stream_logs < 3 && pw_log) {
    stream_logs++;
    _bprintf(b, sizeof(b),
             "panel: a burst of %d samples in %lu ms, %s, %u without the "
             "clock, %s",
             n, (unsigned long)(timeGetTime() - t0),
             stream_fast() ? "0410" : "a register at a time", late,
             s3ds_mmx() ? "MMX" : "no MMX");
    pw_log(b);
  }
  return panel_feed(&pnl, raw, (unsigned)n, dt);
}

// the helper, with DirectDraw for the scope and its tick, while the
// stream runs; what it gives goes to the log
static void gx_start(void) {
  const struct lay_ctl *c = &lay_ctls[L_SCOPE];
  char b[96], why[64];

  why[0] = 0;
  gx_state = gx_open(pw_inst, pw, (unsigned)c->w, (unsigned)c->h, dib.c,
                     C_COUNT, PW_FRAME, PW_FRAME_MS, use_dd, why, sizeof(why));
  if (!pw_log)
    return;
  if (gx_state & GX_DRAW)
    _bprintf(b, sizeof(b), "panel: DirectDraw at %u bits, %s memory, %s",
             gx_depth(), gx_where() == 1 ? "system" : "video",
             gx_state & GX_TICK16 ? "ESS3DTK.DLL's tick of 40 ms"
             : gx_state & GX_TICK ? "ESS3DDD.DLL's tick of 40 ms"
                                  : "on the timer");
  else
    _bprintf(b, sizeof(b), "panel: GDI (%s), %s", why,
             gx_state & GX_TICK16 ? "ESS3DTK.DLL's tick of 40 ms"
             : gx_state & GX_TICK ? "ESS3DDD.DLL's tick of 40 ms"
                                  : "on the timer");
  pw_log(b);
}

// the stream's frames, while the panel shows with STREAM on: the helper's
// tick, or a timer
static void stream_timer(void) {
  int want = pw && IsWindowVisible(pw) && panel_stream(&pnl);

  KillTimer(pw, PW_STREAM);
  if (!want) {
    gx_close();
    gx_state = 0;
    return;
  }
  stream_at = timeGetTime();
  if (!gx_state)
    gx_start();
  if (gx_state & GX_TICK)
    return;
  if (!SetTimer(pw, PW_STREAM, stream_fast() ? PW_FAST_MS : PW_STREAM_MS, 0))
    pw_status("No timer left: no stream");
}

// --- drawing ----------------------------------------------------------------

static void log_ms(const char *what, DWORD t0) {
  char b[64];

  if (!pw_log)
    return;
  _bprintf(b, sizeof(b), "panel: %s in %lu ms", what,
           (unsigned long)(timeGetTime() - t0));
  pw_log(b);
}

// the cache's band b as a canvas; its rows run bottom up, as the DIB's
static void cache_band(struct gfx *g, int b) {
  int y0 = b * BAND_ROWS, h = LAY_H - y0 < BAND_ROWS ? LAY_H - y0 : BAND_ROWS;

  gfx_band(g, cache[b] + (long)(h - 1) * LAY_W, -(s32)LAY_W, 0, (s16)y0, LAY_W,
           (s16)h);
}

// x, y, w, h of the panel drawn into the cache
static void cache_draw(s16 x, s16 y, s16 w, s16 h) {
  struct gfx g;
  int b;

  for (b = y / BAND_ROWS; b < BANDS && b * BAND_ROWS < y + h; b++) {
    cache_band(&g, b);
    gfx_clip(&g, x, y, w, h);
    panel_draw(&pnl, &g);
  }
}

// the cache's blocks, kept locked, and the panel drawn whole into them:
// 1, or 0 without the memory, when painting draws instead
static int cache_fill(void) {
  DWORD t0 = timeGetTime();
  s16 x, y, w, h;
  int b;

  if (!cached) {
    for (b = 0; b < BANDS; b++) {
      if (!cache_mem[b])
        cache_mem[b] = GlobalAlloc(GMEM_MOVEABLE, (DWORD)LAY_W * BAND_ROWS);
      if (cache_mem[b] && !cache[b])
        cache[b] = (u8 FAR *)GlobalLock(cache_mem[b]);
      if (!cache[b])
        return 0;
    }
  }
  while (panel_dirty(&pnl, &x, &y, &w, &h))
    ;
  cache_draw(0, 0, LAY_W, LAY_H);
  cached = 1;
  log_ms("drawn whole", t0);
  return 1;
}

static void cache_free(void) {
  int b;

  cached = 0;
  for (b = 0; b < BANDS; b++) {
    if (cache[b])
      GlobalUnlock(cache_mem[b]);
    if (cache_mem[b])
      GlobalFree(cache_mem[b]);
    cache[b] = 0;
    cache_mem[b] = 0;
  }
}

// the scope, as the cache holds it, to the screen through DirectDraw: 1,
// or 0 when GDI has to
static int scope_blit(void) {
  const struct lay_ctl *c = &lay_ctls[L_SCOPE];
  DWORD t0 = timeGetTime(), err;
  int r, y, b, h;

  // its rows top down, from the cache's bands, into the band buffer, which
  // a full cache leaves free
  for (r = 0; r < c->h; r++) {
    y = c->y + r;
    b = y / BAND_ROWS;
    h = LAY_H - b * BAND_ROWS < BAND_ROWS ? LAY_H - b * BAND_ROWS : BAND_ROWS;
    _fmemcpy(band + (long)r * c->w,
             cache[b] + (long)(h - 1 - y % BAND_ROWS) * LAY_W + c->x,
             (size_t)c->w);
  }
  err =
      gx_blit(band, (unsigned)c->w, (unsigned)c->w, (unsigned)c->h, c->x, c->y);
  blit_ms += timeGetTime() - t0;
  if (!err) {
    blits++;
    return 1;
  }
  if (blit_fails++ < 3 && pw_log) {
    char m[64];

    _bprintf(m, sizeof(m), "panel: DirectDraw's blit: step %u, code %04X",
             (unsigned)(err & 0xFF), (unsigned)(err >> 16));
    pw_log(m);
  }
  return 0;
}

// 1 when x, y, w, h lies in the scope
static int in_scope(s16 x, s16 y, s16 w, s16 h) {
  const struct lay_ctl *c = &lay_ctls[L_SCOPE];

  return x >= c->x && y >= c->y && x + w <= c->x + c->w && y + h <= c->y + c->h;
}

// what the panel marked dirty: drawn into the cache at once, hidden or not,
// and put on the screen if it shows, the scope through DirectDraw where the
// helper has it
static void redraw(void) {
  s16 x, y, w, h;
  RECT rc;
  int shows = pw && IsWindowVisible(pw), scope = 0;

  if (!pw || (!cached && !shows))
    return;
  while (panel_dirty(&pnl, &x, &y, &w, &h)) {
    if (cached) {
      DWORD t0 = timeGetTime();

      cache_draw(x, y, w, h);
      draw_ms += timeGetTime() - t0;
      draws++;
    }
    if (!shows)
      continue;
    if (cached && (gx_state & GX_DRAW) && in_scope(x, y, w, h)) {
      scope = 1;
      continue;
    }
    SetRect(&rc, x, y, x + w, y + h);
    InvalidateRect(pw, &rc, FALSE);
  }
  if (scope && !scope_blit()) {
    const struct lay_ctl *c = &lay_ctls[L_SCOPE];

    SetRect(&rc, c->x, c->y, c->x + c->w, c->y + c->h);
    InvalidateRect(pw, &rc, FALSE);
  }
  if (shows)
    UpdateWindow(pw);
}

static void paint(HDC dc, const RECT *rc) {
  struct gfx g;
  HPALETTE old = 0;
  int b, y0, h, top = rc->top < 0 ? 0 : rc->top;
  int bottom = rc->bottom > LAY_H ? LAY_H : rc->bottom;

  if (pal) {
    old = SelectPalette(dc, pal, FALSE);
    RealizePalette(dc);
  }
  for (b = top / BAND_ROWS; b < BANDS && b * BAND_ROWS < bottom; b++) {
    y0 = b * BAND_ROWS;
    h = LAY_H - y0 < BAND_ROWS ? LAY_H - y0 : BAND_ROWS;
    if (!cached) {
      // the DIB's rows run bottom up, so the band's top row is its last
      gfx_band(&g, band + (long)(h - 1) * LAY_W, -(s32)LAY_W, 0, (s16)y0, LAY_W,
               (s16)h);
      gfx_clip(&g, (s16)rc->left, (s16)top, (s16)(rc->right - rc->left),
               (s16)(bottom - top));
      panel_draw(&pnl, &g);
    }
    dib.h.biHeight = dibp.h.biHeight = h;
    SetDIBitsToDevice(dc, 0, y0, LAY_W, h, 0, 0, 0, h, cached ? cache[b] : band,
                      pal ? (BITMAPINFO FAR *)&dibp : (BITMAPINFO FAR *)&dib,
                      pal ? DIB_PAL_COLORS : DIB_RGB_COLORS);
  }
  if (pal)
    SelectPalette(dc, old, FALSE);
}

// the DIB headers, and a palette on a display of 256 colors
static void colors_make(void) {
  struct {
    WORD ver, n;
    PALETTEENTRY e[C_COUNT];
  } lp;
  HDC dc = GetDC(0);
  int c, palette = dc && (GetDeviceCaps(dc, RASTERCAPS) & RC_PALETTE);
  u8 r, g, b;

  if (dc)
    ReleaseDC(0, dc);
  memset(&dib, 0, sizeof(dib));
  dib.h.biSize = sizeof(BITMAPINFOHEADER);
  dib.h.biWidth = LAY_W;
  dib.h.biPlanes = 1;
  dib.h.biBitCount = 8;
  dib.h.biCompression = BI_RGB;
  dib.h.biClrUsed = C_COUNT;
  dibp.h = dib.h;
  lp.ver = 0x300;
  lp.n = C_COUNT;
  for (c = 0; c < C_COUNT; c++) {
    theme_rgb((u8)c, &r, &g, &b);
    dib.c[c].rgbRed = r;
    dib.c[c].rgbGreen = g;
    dib.c[c].rgbBlue = b;
    dibp.i[c] = (WORD)c;
    lp.e[c].peRed = r;
    lp.e[c].peGreen = g;
    lp.e[c].peBlue = b;
    lp.e[c].peFlags = PC_NOCOLLAPSE;
  }
  pal = palette ? CreatePalette((LOGPALETTE FAR *)&lp) : 0;
}

// --- settings ---------------------------------------------------------------

// TIPS and STREAM as the user left them
static void prefs_load(void) {
  panel_set_tips(&pnl, GetPrivateProfileInt(PW_SECTION, "Tips", 1, PW_INI));
  panel_set_stream(&pnl, GetPrivateProfileInt(PW_SECTION, "Stream", 1, PW_INI));
  use_dd = GetPrivateProfileInt(PW_SECTION, "DirectDraw", 0, PW_INI) != 0;
}

// and as they are now, flushed to the file at once
static void prefs_save(void) {
  if (!WritePrivateProfileString(PW_SECTION, "Tips",
                                 panel_tips(&pnl) ? "1" : "0", PW_INI) ||
      !WritePrivateProfileString(PW_SECTION, "Stream",
                                 panel_stream(&pnl) ? "1" : "0", PW_INI)) {
    if (pw_log)
      pw_log("could not keep TIPS and STREAM in " PW_INI);
    return;
  }
  WritePrivateProfileString(0, 0, 0, PW_INI);
}

// --- input ------------------------------------------------------------------

// the registers the panel set, written now
static void flush_regs(void) {
  if (!regs_due)
    return;
  regs_due = 0;
  write_changed(panel_changed(&pnl));
}

static void handle(int r) {
  if (r & PANEL_REGS)
    regs_due = 1;
  if (r & PANEL_HIDE)
    flush_regs();
  if (r & PANEL_PREFS)
    prefs_save();
  if (r & PANEL_STREAM)
    stream_timer();
  if (r & PANEL_MODEL)
    model_due = 1;
  if (r & PANEL_REDRAW)
    redraw();
  if ((r & PANEL_MANUAL) && pw_manual)
    pw_manual(panel_topic(&pnl));
  if (r & PANEL_HIDE) {
    pw_hide();
    if (pw_hidden)
      pw_hidden();
  }
}

// the registers the panel set and the graph's model, once no more input
// waits for the panel
static void model_now(void) {
  MSG m;

  if ((!model_due && !regs_due) ||
      PeekMessage(&m, pw, WM_MOUSEFIRST, WM_MOUSELAST,
                  PM_NOREMOVE | PM_NOYIELD) ||
      PeekMessage(&m, pw, WM_KEYFIRST, WM_KEYLAST, PM_NOREMOVE | PM_NOYIELD))
    return;
  flush_regs();
  if (!model_due)
    return;
  model_due = 0;
  handle(panel_model(&pnl));
}

static void event(int type, int x, int y) {
  struct uievt e;

  memset(&e, 0, sizeof(e));
  e.type = (u8)type;
  e.x = (s16)x;
  e.y = (s16)y;
  handle(panel_event(&pnl, &e));
  model_now();
}

static int key_of(WPARAM vk) {
  switch (vk) {
  case VK_LEFT:
    return UI_K_LEFT;
  case VK_RIGHT:
    return UI_K_RIGHT;
  case VK_UP:
    return UI_K_UP;
  case VK_DOWN:
    return UI_K_DOWN;
  case VK_PRIOR:
    return UI_K_PGUP;
  case VK_NEXT:
    return UI_K_PGDN;
  case VK_HOME:
    return UI_K_HOME;
  case VK_END:
    return UI_K_END;
  case VK_TAB:
    return UI_K_TAB;
  case VK_RETURN:
    return UI_K_ENTER;
  case VK_SPACE:
    return UI_K_SPACE;
  case VK_ESCAPE:
    return UI_K_ESC;
  case VK_F1:
    return UI_K_F1;
  }
  return UI_K_NONE;
}

static void key(WPARAM vk) {
  struct uievt e;

  memset(&e, 0, sizeof(e));
  e.type = UI_KEY;
  e.key = (u8)key_of(vk);
  if (e.key == UI_K_NONE)
    return;
  if (GetKeyState(VK_SHIFT) < 0)
    e.mods |= UI_M_SHIFT;
  if (GetKeyState(VK_CONTROL) < 0)
    e.mods |= UI_M_CTRL;
  handle(panel_event(&pnl, &e));
  model_now();
}

// wheel.c's turn elsewhere than on a slider: the panel's, when over it
static int pw_wheel(POINT pt, int steps) {
  struct uievt e;
  POINT p = pt;

  if (!pw || !IsWindowVisible(pw) || WindowFromPoint(pt) != pw)
    return 0;
  ScreenToClient(pw, &p);
  memset(&e, 0, sizeof(e));
  e.type = UI_WHEEL;
  e.x = (s16)p.x;
  e.y = (s16)p.y;
  e.delta = (s16)(steps * UI_NOTCH);
  handle(panel_event(&pnl, &e));
  model_now();
  return 1;
}

// every PW_MS: the live gain, the help's clock, the pointer's leaving, and
// the model if input was waiting at the last one
static void tick(void) {
  struct uievt e;
  POINT pt;
  RECT rc;

  GetCursorPos(&pt);
  GetWindowRect(pw, &rc);
  if (inside && !PtInRect(&rc, pt) && GetCapture() != pw) {
    inside = 0;
    event(UI_LEAVE, 0, 0);
  }
  // registers wait no longer than a tick, input or not
  flush_regs();
  handle(live_read());
  memset(&e, 0, sizeof(e));
  e.type = UI_TICK;
  e.ms = PW_MS;
  handle(panel_event(&pnl, &e));
  model_now();
}

LRESULT CALLBACK __export pw_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
  PAINTSTRUCT ps;
  HDC dc;

  switch (msg) {
  case WM_PAINT: {
    DWORD t0 = timeGetTime();

    dc = BeginPaint(w, &ps);
    paint(dc, &ps.rcPaint);
    EndPaint(w, &ps);
    paint_ms += timeGetTime() - t0;
    paints++;
    return 0;
  }
  case WM_ERASEBKGND:
    return 1;
  case WM_QUERYNEWPALETTE:
  case WM_PALETTECHANGED:
    if (!pal || (msg == WM_PALETTECHANGED && (HWND)wp == w))
      return 0;
    dc = GetDC(w);
    SelectPalette(dc, pal, FALSE);
    if (RealizePalette(dc))
      InvalidateRect(w, 0, FALSE);
    ReleaseDC(w, dc);
    return 1;
  case WM_LBUTTONDOWN:
  case WM_LBUTTONDBLCLK:
    SetCapture(w);
    SetFocus(w);
    event(UI_DOWN, (short)LOWORD(lp), (short)HIWORD(lp));
    return 0;
  case WM_MOUSEMOVE:
    inside = 1;
    event(UI_MOVE, (short)LOWORD(lp), (short)HIWORD(lp));
    return 0;
  case WM_LBUTTONUP:
    if (GetCapture() == w)
      ReleaseCapture();
    event(UI_UP, (short)LOWORD(lp), (short)HIWORD(lp));
    return 0;
  case WM_KEYDOWN:
    key(wp);
    return 0;
  case WM_CHAR:
    if (wp == '+' || wp == '-' || wp == '=') {
      struct uievt e;

      memset(&e, 0, sizeof(e));
      e.type = UI_CHAR;
      e.ch = (char)wp;
      handle(panel_event(&pnl, &e));
      model_now();
    }
    return 0;
  case WM_TIMER:
    if (wp == PW_TIMER) {
      tick();
    } else if (wp == PW_STREAM) {
      DWORD now = timeGetTime();

      handle(stream_read((unsigned)(now - stream_at)));
      stream_at = now;
    }
    return 0;
  case PW_FRAME: {
    DWORD now = timeGetTime();

    gx_ack();
    if (IsWindowVisible(w) && panel_stream(&pnl))
      handle(stream_read((unsigned)(now - stream_at)));
    stream_at = now;
    return 0;
  }
  case WM_DESTROY:
    KillTimer(w, PW_TIMER);
    KillTimer(w, PW_STREAM);
    gx_close();
    gx_state = 0;
    cache_free();
    if (pal)
      DeleteObject(pal);
    pal = 0;
    pw = 0;
    return 0;
  }
  return DefWindowProc(w, msg, wp, lp);
}

// --- the window -------------------------------------------------------------

HWND pw_create(HINSTANCE inst, HWND owner) {
  WNDCLASS wc;

  memset(&wc, 0, sizeof(wc));
  wc.lpfnWndProc = pw_proc;
  wc.hInstance = inst;
  wc.hCursor = LoadCursor(0, IDC_ARROW);
  wc.lpszClassName = PW_CLASS;
  if (!RegisterClass(&wc))
    return 0;
  pw_inst = inst;
  colors_make();
  panel_init(&pnl);
  prefs_load();
  pw = CreateWindow(PW_CLASS, "ES1869 3-D", WS_POPUP, 0, 0, LAY_W, LAY_H, owner,
                    0, inst, 0);
  if (pw)
    wheel_other = pw_wheel;
  return pw;
}

void pw_show(int x, int y) {
  int sw = GetSystemMetrics(SM_CXSCREEN), sh = GetSystemMetrics(SM_CYSCREEN);
  DWORD t0 = timeGetTime();

  if (!pw)
    return;
  if (!cached)
    cache_fill();
  x -= LAY_W;
  y -= LAY_H;
  if (x > sw - LAY_W)
    x = sw - LAY_W;
  if (y > sh - LAY_H)
    y = sh - LAY_H;
  if (x < 0)
    x = 0;
  if (y < 0)
    y = 0;
  handle(live_read());
  SetWindowPos(pw, HWND_TOPMOST, x, y, 0, 0, SWP_NOSIZE | SWP_SHOWWINDOW);
  InvalidateRect(pw, 0, FALSE);
  UpdateWindow(pw);
  SetFocus(pw);
  log_ms("shown", t0);
  shown = timeGetTime();
  if (!SetTimer(pw, PW_TIMER, PW_MS, 0))
    pw_status("No timer left: no live gain");
  stream_timer();
}

void pw_hide(void) {
  char b[160];
  DWORD t[5];

  if (!pw)
    return;
  flush_regs();
  if ((writes || draws || bursts) && pw_log && IsWindowVisible(pw)) {
    _bprintf(b, sizeof(b),
             "panel: %u writes in %lu ms, %u draws in %lu ms, %u bursts in "
             "%lu ms, %u blits in %lu ms, shown %lu ms",
             writes, (unsigned long)chip_ms, draws, (unsigned long)draw_ms,
             bursts, (unsigned long)burst_ms, blits, (unsigned long)blit_ms,
             (unsigned long)(timeGetTime() - shown));
    pw_log(b);
    _bprintf(b, sizeof(b), "panel: %u paints in %lu ms", paints,
             (unsigned long)paint_ms);
    pw_log(b);
    if (gx_times(t) && t[0]) {
      _bprintf(b, sizeof(b),
               "panel: DirectDraw's %lu blits, us a blit: lock %lu, convert "
               "%lu, unlock %lu, blt %lu",
               t[0], t[1] / t[0], t[2] / t[0], t[3] / t[0], t[4] / t[0]);
      pw_log(b);
    }
  }
  writes = draws = bursts = blits = blit_fails = paints = 0;
  chip_ms = draw_ms = burst_ms = blit_ms = paint_ms = 0;
  gx_close();
  gx_state = 0;
  // no hover or help left for the next open
  event(UI_LEAVE, 0, 0);
  KillTimer(pw, PW_TIMER);
  KillTimer(pw, PW_STREAM);
  if (GetCapture() == pw)
    ReleaseCapture();
  if (IsWindowVisible(pw))
    ShowWindow(pw, SW_HIDE);
  inside = 0;
}

void pw_prepare(void) {
  if (pw && !cached && !cache_fill() && pw_log)
    pw_log("panel: no memory to keep it drawn, so it draws as it opens");
}

void pw_set(const struct ess3d_state *s, int err) {
  u8 reg[S3DM_REGS];

  if (err < 0) {
    pnl.chip = 0;
    pw_status(esshw_strerror(err));
    return;
  }
  st = *s;
  pnl.chip = 1;
  regs_of(s, reg);
  if (memcmp(reg, pnl.reg, sizeof(reg))) {
    panel_set_regs(&pnl, reg);
    model_due = 1;
  }
  redraw();
  model_now();
}

// a BMP's headers, little-endian as on the PC
static void put16(u8 *b, unsigned v) {
  b[0] = (u8)v;
  b[1] = (u8)(v >> 8);
}

static void put32(u8 *b, unsigned long v) {
  put16(b, (unsigned)v);
  put16(b + 2, (unsigned)(v >> 16));
}

// a screenshot goes straight to its own name, as a plain bitmap: nothing
// depends on it, and one that fails to write is removed
int pw_shot(const char *path, const struct ess3d_state *s, const char *status) {
  u8 head[54];
  struct gfx g;
  unsigned long off = 54 + 4UL * C_COUNT, size = off + (long)LAY_W * LAY_H;
  int c, y1, h, ok;
  u8 r, gr, b, q[4];
  FILE *f;

  colors_make();
  panel_init(&pnl);
  cached = 0;
  prefs_load();
  pw_set(s, 0);
  pw_status(status);
  live_read();
  // the output as it shows after a while
  for (c = 0; c < SHOT_BURSTS && panel_stream(&pnl); c++)
    stream_read(PANEL_SIM_MS);
  f = fopen(path, "wb");
  if (!f)
    return -1;
  memset(head, 0, sizeof(head));
  head[0] = 'B';
  head[1] = 'M';
  put32(head + 2, size);
  put32(head + 10, off);
  put32(head + 14, 40);
  put32(head + 18, LAY_W);
  put32(head + 22, LAY_H);
  put16(head + 26, 1);
  put16(head + 28, 8);
  put32(head + 34, (long)LAY_W * LAY_H);
  put32(head + 46, C_COUNT);
  ok = fwrite(head, 1, sizeof(head), f) == sizeof(head);
  for (c = 0; c < C_COUNT; c++) {
    theme_rgb((u8)c, &r, &gr, &b);
    q[0] = b;
    q[1] = gr;
    q[2] = r;
    q[3] = 0;
    ok = ok && fwrite(q, 1, 4, f) == 4;
  }
  // the rows bottom up: the lowest band first, each bottom up
  for (y1 = LAY_H; y1 > 0; y1 -= h) {
    h = y1 < BAND_ROWS ? y1 : BAND_ROWS;
    gfx_band(&g, band + (long)(h - 1) * LAY_W, -(s32)LAY_W, 0, (s16)(y1 - h),
             LAY_W, (s16)h);
    panel_draw(&pnl, &g);
    ok = ok && fwrite(band, 1, (unsigned)h * LAY_W, f) == (unsigned)h * LAY_W;
  }
  if (fclose(f))
    ok = 0;
  if (!ok) {
    remove(path);
    return -1;
  }
  return 0;
}

void pw_status(const char *text) { handle(panel_set_status(&pnl, text)); }
