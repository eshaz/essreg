/*
 * The 3-D panel's graphs (see graph.h).
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <string.h>

#include "font.h"
#include "graph.h"
#include "theme.h"
#include "widget.h"

#define DB(x) ((s16)((x) * 8))

// a plot in the pane's ground: points 0 to n - 1 across, top8 to bot8 down
struct plot {
  s16 x, y, w, h;
  s16 n;
  s16 top8, bot8;
};

// x of point i16 / 16
static s16 px(const struct plot *p, s32 i16) {
  return (s16)(p->x + 1 + i16 * (p->w - 3) / ((s32)(p->n - 1) * 16));
}

// y of v8 / 8 dB
static s16 py(const struct plot *p, s16 v8) {
  return (s16)(p->y + 1 +
               (s32)(p->top8 - v8) * (p->h - 3) / (p->top8 - p->bot8));
}

#define AA_W 90  // a trace's width, in 64ths of a pixel
#define LEVELS 8 // the phosphor's levels above the screen

// x of point i16 / 16 and y of v8 / 8 dB in 64ths of a pixel, at the
// middle of the pixels px and py name
static s32 px64(const struct plot *p, s32 i16) {
  return (s32)(p->x + 1) * 64 + 32 + i16 * (p->w - 3) * 4 / (p->n - 1);
}

static s32 py64(const struct plot *p, s16 v8) {
  return (s32)(p->y + 1) * 64 + 32 +
         (s32)(p->top8 - v8) * (p->h - 3) * 64 / (p->top8 - p->bot8);
}

// the phosphor, from the dark screen through its levels to full
static const u8 ramp[LEVELS + 1] = {C_GRAPH_BG, C_PH1, C_PH2, C_PH3, C_PH4,
                                    C_PH5,      C_PH6, C_PH7, C_PH8};

// how bright each color of the palette is on the ramp, 0 off it, filled in
// at the first trace
static u8 lvl_of[C_COUNT];
static u8 lvl_made;

static int lvl(int c) {
  int k;

  if (!lvl_made) {
    for (k = 1; k <= LEVELS; k++)
      lvl_of[ramp[k]] = (u8)k;
    lvl_made = 1;
  }
  return c < C_COUNT ? lvl_of[c] : 0;
}

// a trace's pixel at level k: like phosphor, it only ever brightens what
// is there
static void lit(struct gfx *g, s16 x, s16 y, int k) {
  int old = gfx_get(g, x, y);

  if (k > 0 && old >= 0 && lvl(old) < k)
    gfx_pixel(g, x, y, ramp[k]);
}

// the level of c 64ths of a pixel covered, at most top
static int share(s32 c, int top) { return (int)((u32)(c * top + 32) >> 6); }

// how much of the pixels from a to a + 64 the span lo to hi covers
static s32 cover(s32 a, s32 lo, s32 hi) {
  s32 l = lo > a ? lo : a, h = hi < a + 64 ? hi : a + 64;

  return h > l ? h - l : 0;
}

// a segment of a trace from x0, y0 to x1, y1 in 64ths of a pixel,
// antialiased: a line AA_W wide whose every pixel takes the share of it
// that it covers, measured across each column (or each row, where the line
// is steep), so that a line on a row's middle lights that row whole, with
// faint edges, and one between rows lights both
static void seg(struct gfx *g, s32 x0, s32 y0, s32 x1, s32 y1, int top) {
  s32 dx = x1 - x0, dy = y1 - y0, adx = dx < 0 ? -dx : dx,
      ady = dy < 0 ? -dy : dy, t, half, m, i, k, end;
  u16 len = gfx_isqrt((u32)(adx * adx + ady * ady));

  if (adx >= ady) {
    if (dx < 0) {
      t = x0, x0 = x1, x1 = t;
      t = y0, y0 = y1, y1 = t;
      dx = -dx;
      dy = -dy;
    }
    if (!dx)
      return;
    // the line's height across a column, steeper ones taller
    half = (s32)(AA_W / 2) * len / adx;
    end = (x1 - 32) / 64;
    for (i = (x0 + 31) / 64; i <= end; i++) {
      m = y0 + (i * 64 + 32 - x0) * dy / dx;
      for (k = (m - half) / 64; k * 64 < m + half; k++)
        lit(g, (s16)i, (s16)k, share(cover(k * 64, m - half, m + half), top));
    }
    return;
  }
  if (dy < 0) {
    t = x0, x0 = x1, x1 = t;
    t = y0, y0 = y1, y1 = t;
    dx = -dx;
    dy = -dy;
  }
  half = (s32)(AA_W / 2) * len / ady;
  end = (y1 - 32) / 64;
  for (i = (y0 + 31) / 64; i <= end; i++) {
    m = x0 + (i * 64 + 32 - y0) * dx / dy;
    for (k = (m - half) / 64; k * 64 < m + half; k++)
      lit(g, (s16)k, (s16)i, share(cover(k * 64, m - half, m + half), top));
  }
}

// a trace of n values up to level top; dashed draws every other segment
static void trace(struct gfx *g, const struct plot *p, const s16 *v, s16 n,
                  int top, int dashed) {
  s16 i;

  for (i = 1; i < n; i++)
    if (!dashed || i & 1)
      seg(g, px64(p, (s32)(i - 1) * 16), py64(p, v[i - 1]),
          px64(p, (s32)i * 16), py64(p, v[i]), top);
}

// v as text, with its sign when plus
static char *num(char *b, s16 v, int plus) {
  char t[8];
  s16 n = 0, i = 0;
  u16 u = (u16)(v < 0 ? -v : v);

  if (v < 0)
    b[i++] = '-';
  else if (plus && v > 0)
    b[i++] = '+';
  do {
    t[n++] = (char)('0' + u % 10);
    u /= 10;
  } while (u);
  while (n)
    b[i++] = t[--n];
  b[i] = 0;
  return b;
}

// a scale's label on a patch of the ground, clear of what is under it
static void label(struct gfx *g, s16 x, s16 y, const char *s) {
  gfx_fill(g, (s16)(x - 1), (s16)(y - 1), (s16)(font_width(&font_tiny, s) + 2),
           7, C_GRAPH_BG);
  font_draw(g, &font_tiny, x, y, s, C_PH3);
}

// the dB scale: a line every 6 dB, the 0 dB line brighter, and a label
// every 12 dB clear of the edges
static void dbgrid(struct gfx *g, const struct plot *p) {
  char b[8];
  s16 v = (s16)(p->bot8 - p->bot8 % DB(6)), y;

  for (; v <= p->top8; v = (s16)(v + DB(6))) {
    y = py(p, v);
    if (y <= p->y || y >= p->y + p->h - 1)
      continue;
    gfx_fill(g, p->x, y, p->w, 1, v ? C_GRID : C_GRID2);
    if (v % DB(12) == 0 && y > p->y + 7 && y < p->y + p->h - 8)
      label(g, (s16)(p->x + 2), (s16)(y - 6), num(b, (s16)(v / 8), 1));
  }
}

// a vertical line of the grid at point i16 / 16, and its label at the bottom
static void vline(struct gfx *g, const struct plot *p, s32 i16, u8 c,
                  const char *s) {
  s16 x = px(p, i16);

  gfx_fill(g, x, p->y, 1, p->h, c);
  if (s) {
    s16 w = font_width(&font_tiny, s);

    label(g, (s16)(x + 2 + w > p->x + p->w - 1 ? x - 1 - w : x + 2),
          (s16)(p->y + p->h - 7), s);
  }
}

// every other pixel between curve a and curve b, or base8 without b, from
// the row under where a trace on the upper curve fades out, so that the
// fill's edge stays under the trace's
static void band(struct gfx *g, const struct plot *p, const s16 *a,
                 const s16 *b, s16 base8, s16 n, u8 c) {
  s16 i, x, x0, x1, top, bot;
  s32 ya0, ya1, yb0, yb1, ya, yb;

  for (i = 1; i < n; i++) {
    x0 = px(p, (s32)(i - 1) * 16);
    x1 = px(p, (s32)i * 16);
    ya0 = py64(p, a[i - 1]);
    ya1 = py64(p, a[i]);
    yb0 = py64(p, b ? b[i - 1] : base8);
    yb1 = py64(p, b ? b[i] : base8);
    for (x = x0; x < x1; x++) {
      ya = ya0 + (ya1 - ya0) * (x - x0) / (x1 - x0);
      yb = yb0 + (yb1 - yb0) * (x - x0) / (x1 - x0);
      if (ya > yb) {
        s32 t = ya;

        ya = yb;
        yb = t;
      }
      top = (s16)((ya + AA_W / 2 + 63) / 64);
      bot = (s16)((yb - AA_W / 2) / 64);
      if (bot > top)
        gfx_dither(g, x, top, 1, (s16)(bot - top), c);
    }
  }
}

// a note in the middle of the pane
static void note(struct gfx *g, const struct plot *p, const char *s, u8 c) {
  s16 w = (s16)(font_width(&font_label, s) + 10);
  s16 x = (s16)(p->x + (p->w - w) / 2), y = (s16)(p->y + p->h / 2 - 7);

  gfx_fill(g, x, y, w, 13, C_GRAPH_BG);
  gfx_frame(g, x, y, w, 13, 1, c);
  font_draw(g, &font_label, (s16)(x + 5), (s16)(y + 3), s, c);
}

// a name over the curve v from its point i, clear of the points it spans
static void tag(struct gfx *g, const struct plot *p, const s16 *v, s16 i,
                const char *s, u8 c) {
  s16 x = px(p, (s32)i * 16), w = font_width(&font_tiny, s), k, top = v[i];

  for (k = i; k < p->n && px(p, (s32)k * 16) <= x + w; k++)
    if (v[k] > top)
      top = v[k];
  font_draw(g, &font_tiny, x, (s16)(py(p, top) - 8), s, c);
}

// a key to a curve at x, y: a stroke of its color and the name
static s16 key(struct gfx *g, s16 x, s16 y, const char *s, u8 c, int dashed) {
  if (dashed) {
    gfx_fill(g, x, (s16)(y + 2), 3, 1, c);
    gfx_fill(g, (s16)(x + 5), (s16)(y + 2), 3, 1, c);
  } else {
    gfx_fill(g, x, (s16)(y + 2), 8, 2, c);
  }
  return (s16)(font_draw(g, &font_tiny, (s16)(x + 10), y, s, c) + 6);
}

// the graph's name at the top right
static void title(struct gfx *g, const struct plot *p, const char *s) {
  font_draw(g, &font_tiny, (s16)(p->x + p->w - 2 - font_width(&font_tiny, s)),
            (s16)(p->y + 3), s, C_PH3);
}

// the bits of each register that each part of the model depends on, by
// GR_HAVE_* bit: the peak, the curves, the limit's levels, the step
static const u8 dep[GR_PARTS][S3DM_REGS] = {
    {0x0E, 0x3F, 0x00, 0x00, 0x00, 0x00},
    {0x0F, 0x3F, 0x00, 0x00, 0x00, 0x00},
    {0x00, 0x00, 0xFF, 0xFF, 0x00, 0xFF},
    {0x0F, 0x3F, 0xFF, 0xFF, 0xFF, 0xFF}};

void gr_reset(struct gr_data *d) {
  d->have = 0;
  memset(d->reg, 0xFF, sizeof(d->reg));
}

// 1 when part k (GR_HAVE_* bit k) is missing or reg changed under it, and
// then reg noted as its
static int stale(struct gr_data *d, int k, const u8 *reg) {
  int i, out = !(d->have & 1 << k);

  for (i = 0; i < S3DM_REGS && !out; i++)
    out = ((d->at[k][i] ^ reg[i]) & dep[k][i]) != 0;
  if (out) {
    memcpy(d->at[k], reg, S3DM_REGS);
    d->have = (u8)(d->have | 1 << k);
  }
  return out;
}

int gr_need(struct gr_data *d, const u8 *reg, int view) {
  int lim = (reg[0] & 0x0D) == 0x0D, did = 0;
  s16 i;

  memcpy(d->reg, reg, sizeof(d->reg));
  if (stale(d, 0, reg)) {
    s3dm_peak(reg, &d->peak_hz, &d->peak8, &d->peak_us);
    did |= GR_HAVE_PEAK;
  }
  // the step gives the gain the limit holds, which the curves need
  if ((view == GR_TIME || (view == GR_FREQ && lim)) && stale(d, 3, reg)) {
    s3dm_step(reg, GR_STEP_T1, GR_STEP_MS, GR_STEP_N, d->step8, &d->held8);
    did |= GR_HAVE_TIME;
  }
  if (view == GR_FREQ &&
      (stale(d, 1, reg) | (lim && d->freq_held8 != d->held8))) {
    s3dm_curves(reg, 0, d->ssf8, d->msf8);
    if (lim) {
      s3dm_curves(reg, d->held8, d->ss8, d->ms8);
    } else {
      for (i = 0; i < S3DM_N; i++) {
        d->ss8[i] = d->ssf8[i];
        d->ms8[i] = d->msf8[i];
      }
    }
    d->freq_held8 = d->held8;
    did |= GR_HAVE_FREQ;
  }
  if (view == GR_LIMIT && stale(d, 2, reg)) {
    s3dm_hold(reg, GR_LIMIT_N, d->rise8, d->fall8);
    did |= GR_HAVE_LIMIT;
  }
  return did;
}

// the point of hz, in 16ths, between the points of the curves
static s32 hz16(u16 hz) {
  s16 i;
  u16 a, b;

  for (i = 0; i < S3DM_N - 1; i++) {
    a = s3dm_hz(i);
    b = s3dm_hz((s16)(i + 1));
    if (hz < b)
      return (s32)i * 16 + (hz > a ? (s32)(hz - a) * 16 / (b - a) : 0);
  }
  return (s32)(S3DM_N - 1) * 16;
}

// 1 when some of curve v lies within the plot's range
static int shows(const struct plot *p, const s16 *v, s16 n) {
  s16 i;

  for (i = 0; i < n; i++)
    if (v[i] > p->bot8 && v[i] <= p->top8)
      return 1;
  return 0;
}

static void freqview(struct gfx *g, const struct plot *p,
                     const struct gr_data *d, int st) {
  int on = (d->reg[0] & 0x0C) == 0x0C, monitor = on && d->reg[0] & 2,
      lim = on && (d->reg[0] & 0x0D) == 0x0D;
  const s16 *main = monitor ? d->ms8 : d->ss8,
            *other = monitor ? d->ss8 : d->ms8;
  const s16 *full = monitor ? d->msf8 : d->ssf8;
  int dim = st & W_DIM, top = dim ? 4 : LEVELS, sub = dim ? 2 : 4;
  s16 i, x, y, kx;

  // the fill, then octaves from 100 Hz with the decades labeled over it
  band(g, p, main, 0, 0, S3DM_N, dim ? C_GRID : C_PH1);
  for (i = 1; i < 8; i++)
    vline(g, p, (s32)i * 96, C_GRID, 0);
  vline(g, p, 96, C_GRID2, "100");
  vline(g, p, 415, C_GRID2, "1k");
  vline(g, p, 734, C_GRID2, "10k");
  dbgrid(g, p);
  if (lim)
    trace(g, p, full, S3DM_N, sub, 1);
  trace(g, p, other, S3DM_N, sub, 0);
  trace(g, p, main, S3DM_N, top, 0);
  // the peak at the full gain
  if (on) {
    x = px(p, hz16(d->peak_hz));
    y = py(p, d->peak8);
    gfx_tri(g, (s16)(x - 3), (s16)(y - 8), (s16)(x + 4), (s16)(y - 8), x,
            (s16)(y - 3), ramp[top]);
  }
  // the key
  kx = key(g, (s16)(p->x + 20), (s16)(p->y + 3), monitor ? "M>S" : "S>S",
           ramp[top], 0);
  if (shows(p, other, S3DM_N))
    kx = key(g, kx, (s16)(p->y + 3), monitor ? "S>S" : "M>S", ramp[sub], 0);
  title(g, p, "FREQ");
  if (lim)
    key(g, kx, (s16)(p->y + 3), "FULL", ramp[sub], 1);
  if (!on)
    note(g, p, "BYPASS", C_PH5);
}

static void limitview(struct gfx *g, const struct plot *p,
                      const struct gr_data *d, int st) {
  static const char *const lv[] = {"-60", "-50", "-40", "-30",
                                   "-20", "-10", "0"};
  int lim = (d->reg[0] & 0x0D) == 0x0D;
  int cf = lim ? LEVELS : 2, cr = lim ? 5 : 2;
  s16 i, kx;

  (void)st;
  band(g, p, d->fall8, d->rise8, 0, GR_LIMIT_N, lim ? C_PH1 : C_GRID);
  for (i = 0; i < 7; i++)
    vline(g, p, (s32)i * 64, i == 6 ? C_GRID2 : C_GRID,
          p->w > 150 || !(i & 1) ? lv[i] : 0);
  dbgrid(g, p);
  trace(g, p, d->rise8, GR_LIMIT_N, cr, 0);
  trace(g, p, d->fall8, GR_LIMIT_N, cf, 0);
  kx = key(g, (s16)(p->x + 20), (s16)(p->y + 3), "FALL", ramp[cf], 0);
  key(g, kx, (s16)(p->y + 3), "RISE", ramp[cr], 0);
  title(g, p, "LIMIT");
  if (!lim)
    note(g, p, "LIMIT OFF", C_PH3);
}

static void timeview(struct gfx *g, const struct plot *p,
                     const struct gr_data *d, int st) {
  static const char *const sec[] = {"0", "1s", "2s", "3s"};
  int lim = (d->reg[0] & 0x0D) == 0x0D, dim = st & W_DIM,
      top = dim ? 4 : LEVELS;
  s16 i, x, t1 = GR_STEP_T1 / GR_STEP_MS;

  band(g, p, d->step8, 0, p->bot8, GR_STEP_N, dim ? C_GRID : C_PH1);
  for (i = 0; i < 8; i++)
    vline(g, p, (s32)i * 160, i & 1 ? C_GRID : C_GRID2, i & 1 ? 0 : sec[i / 2]);
  dbgrid(g, p);
  // the step of the S, under the trace
  x = px(p, (s32)t1 * 16);
  for (i = 0; i < p->h; i = (s16)(i + 4))
    gfx_fill(g, x, (s16)(p->y + i), 1, 2, C_PH3);
  font_draw(g, &font_tiny, (s16)(x + 3), (s16)(p->y + 11), "S -12 dB", C_PH5);
  trace(g, p, d->step8, GR_STEP_N, top, 0);
  if (lim && !dim) {
    tag(g, p, d->step8, 6, "FALL", C_PH8);
    tag(g, p, d->step8, (s16)(t1 + 14), "RISE", C_PH8);
  }
  key(g, (s16)(p->x + 20), (s16)(p->y + 3), "S OUT", ramp[top], 0);
  title(g, p, "TIME");
  if (!lim)
    note(g, p, "LIMIT OFF", C_PH3);
}

void gr_draw(struct gfx *g, s16 x, s16 y, s16 w, s16 h, int view,
             const struct gr_data *d, int st) {
  struct plot p;
  struct gfx in;

  if (!gfx_meets(g, x, y, w, h))
    return;
  w_pane(g, x, y, w, h);
  p.x = (s16)(x + 2);
  p.y = (s16)(y + 2);
  p.w = (s16)(w - 3);
  p.h = (s16)(h - 3);
  in = *g;
  gfx_clip(&in, p.x, p.y, p.w, p.h);
  switch (view) {
  case GR_LIMIT:
    p.n = GR_LIMIT_N;
    p.top8 = DB(32);
    p.bot8 = DB(-4);
    if (d->have & GR_HAVE_LIMIT)
      limitview(&in, &p, d, st);
    break;
  case GR_TIME:
    p.n = GR_STEP_N;
    p.top8 = DB(24);
    p.bot8 = DB(-12);
    if (d->have & GR_HAVE_TIME)
      timeview(&in, &p, d, st);
    break;
  default:
    p.n = S3DM_N;
    p.top8 = DB(24);
    p.bot8 = DB(-12);
    if (d->have & GR_HAVE_FREQ)
      freqview(&in, &p, d, st);
    break;
  }
}
