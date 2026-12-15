/*
 * The 3-D panel's controls (see widget.h).
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include "widget.h"
#include "artdat.h"
#include "font.h"
#include "s3dstrm.h"

#define CAP_W 8 // a slider's cap
#define CAP_H 12
#define LCD_PAD 3

// text centered in x, w
static void center(struct gfx *g, const struct font *f, s16 x, s16 y, s16 w,
                   const char *s, u8 c) {
  font_draw(g, f, (s16)(x + (w - font_width(f, s)) / 2), y, s, c);
}

struct theme_sect w_colors(int sect, int st) {
  static const struct theme_sect gray = {C_FACE_LO, C_METAL2, C_METAL3, C_FACE};
  static const struct theme_sect plain = {C_TEXT2, C_PETROL_HI, C_PETROL_LO,
                                          C_FACE};

  if (st & W_DIM)
    return gray;
  return sect >= 0 && sect < TS_COUNT ? theme_sects[sect] : plain;
}

void w_bevel(struct gfx *g, s16 x, s16 y, s16 w, s16 h, u8 lt, u8 rb) {
  gfx_fill(g, x, y, w, 1, lt);
  gfx_fill(g, x, y, 1, h, lt);
  gfx_fill(g, (s16)(x + 1), (s16)(y + h - 1), (s16)(w - 1), 1, rb);
  gfx_fill(g, (s16)(x + w - 1), (s16)(y + 1), 1, (s16)(h - 1), rb);
}

// a raised block: the rim, the face and its bevel, or sunken
static void block3d(struct gfx *g, s16 x, s16 y, s16 w, s16 h, u8 face,
                    int sunk) {
  gfx_fill(g, x, y, w, h, C_METAL3);
  gfx_fill(g, (s16)(x + 1), (s16)(y + 1), (s16)(w - 2), (s16)(h - 2), face);
  if (sunk)
    w_bevel(g, (s16)(x + 1), (s16)(y + 1), (s16)(w - 2), (s16)(h - 2), C_METAL2,
            C_FACE_HI);
  else
    w_bevel(g, (s16)(x + 1), (s16)(y + 1), (s16)(w - 2), (s16)(h - 2), C_WHITE,
            C_METAL2);
}

void w_card(struct gfx *g, s16 x, s16 y, s16 w, s16 h, int printed) {
  static const u8 teal[4] = {GFX_NONE, C_JAZZ_TEAL, C_JAZZ_TEAL2, GFX_NONE};
  static const u8 violet[4] = {GFX_NONE, C_JAZZ_VIOLET, C_JAZZ_VIOLET2,
                               GFX_NONE};

  if (!gfx_meets(g, x, y, w, h))
    return;
  gfx_frame(g, x, y, w, h, 1, C_EDGE);
  gfx_fill(g, (s16)(x + 1), (s16)(y + 1), (s16)(w - 2), (s16)(h - 2), C_FACE);
  gfx_dots(g, (s16)(x + 2), (s16)(y + 2), (s16)(w - 4), (s16)(h - 4), 2,
           C_FACE_TEX);
  if (printed) {
    gfx_tile(g, (s16)(x + 2), (s16)(y + 2), (s16)(w - 4), (s16)(h - 4),
             &art_jazz_teal, art_jazz_shift, teal);
    gfx_tile(g, (s16)(x + 2), (s16)(y + 2), (s16)(w - 4), (s16)(h - 4),
             &art_jazz_violet, art_jazz_shift, violet);
  }
  w_bevel(g, (s16)(x + 1), (s16)(y + 1), (s16)(w - 2), (s16)(h - 2), C_FACE_HI,
          C_FACE_LO);
}

s16 w_text(struct gfx *g, const struct font *f, s16 x, s16 y, const char *s,
           u8 c) {
  s16 dx, dy;

  for (dy = -1; dy <= 1; dy++)
    for (dx = -1; dx <= 1; dx++)
      if (dx || dy)
        font_draw(g, f, (s16)(x + dx), (s16)(y + dy), s, C_FACE);
  return font_draw(g, f, x, y, s, c);
}

s16 w_head(struct gfx *g, s16 x, s16 y, int sect, const char *name, int st) {
  struct theme_sect t = w_colors(sect, st);
  u8 c = st & W_DIM ? C_FACE_LO : C_INK;

  if (st & W_PRINT)
    gfx_fill(g, (s16)(x - 1), (s16)(y - 1), 4, 9, C_FACE);
  gfx_fill(g, x, y, 2, 7, t.accent);
  if (st & W_PRINT)
    return w_text(g, &font_label, (s16)(x + 5), y, name, c);
  return font_draw(g, &font_label, (s16)(x + 5), y, name, c);
}

// the cap's left edge at v of vmax
static s16 cap_x(s16 x, s16 w, s16 v, s16 vmax) {
  s16 travel = (s16)(w - CAP_W);

  return (s16)(x + (vmax > 0 ? ((s32)travel * v * 2 + vmax) / (2 * vmax) : 0));
}

s16 w_slider_value(s16 x, s16 w, s16 px, s16 vmax) {
  s16 travel = (s16)(w - CAP_W);
  s32 v;

  if (travel <= 0)
    return 0;
  v = ((s32)(px - x - CAP_W / 2) * vmax * 2 + travel) / (2 * travel);
  return (s16)(v < 0 ? 0 : v > vmax ? vmax : v);
}

void w_slider(struct gfx *g, s16 x, s16 y, s16 w, s16 v, s16 vmax, int sect,
              int st) {
  struct theme_sect t = w_colors(sect, st);
  s16 cx = cap_x(x, w, v, vmax), x0 = (s16)(x + CAP_W / 2),
      x1 = (s16)(x + w - CAP_W / 2), i, tx;

  if (!gfx_meets(g, x, y, w, W_SLIDER_H) || vmax <= 0)
    return;
  // ticks every eighth of the travel, longer at the ends and the middle
  for (i = 0; i <= 8; i++) {
    tx = (s16)(x0 + (s32)(x1 - x0 - 1) * i / 8);
    gfx_fill(g, tx, (s16)(y + 11), 1, (s16)(i % 4 ? 1 : 2), C_FACE_LO);
  }
  // the slot, sunken, lit up to the cap
  w_bevel(g, (s16)(x0 - 1), (s16)(y + 6), (s16)(x1 - x0 + 2), 4, C_FACE_LO,
          C_FACE_HI);
  gfx_fill(g, x0, (s16)(y + 7), (s16)(x1 - x0), 2, C_INK);
  gfx_fill(g, x0, (s16)(y + 7), (s16)(cx + CAP_W / 2 - x0), 2,
           st & W_DIM ? C_METAL2 : t.accent);
  // the cap, with a grip of two lines in the accent's shade
  block3d(g, cx, (s16)(y + 2), CAP_W, CAP_H,
          st & W_HOVER ? C_FACE_HI : C_METAL1, st & W_PRESS);
  gfx_fill(g, (s16)(cx + 3), (s16)(y + 5), 1, 6, st & W_DIM ? C_FACE_LO : t.lo);
  gfx_fill(g, (s16)(cx + 4), (s16)(y + 5), 1, 6, C_FACE_HI);
}

void w_toggle(struct gfx *g, s16 x, s16 y, s16 w, s16 h, int sect, int st) {
  struct theme_sect t = w_colors(sect, st);
  int on = st & W_ON, d = on || (st & W_PRESS);

  if (!gfx_meets(g, x, y, w, h))
    return;
  block3d(g, x, y, w, h, st & W_HOVER ? C_FACE_HI : C_METAL1, d);
  w_led(g, (s16)(x + 6 + d), (s16)(y + h / 2 + d), t.hi, C_METAL2, on);
  font_draw(g, &font_label, (s16)(x + 11 + d), (s16)(y + (h - 7) / 2 + d),
            on ? "ON" : "OFF", st & W_DIM ? C_FACE_LO : C_INK);
}

void w_button(struct gfx *g, s16 x, s16 y, s16 w, s16 h, const char *text,
              int st) {
  s16 d = (s16)(st & W_PRESS ? 1 : 0);

  if (!gfx_meets(g, x, y, w, h))
    return;
  block3d(g, x, y, w, h, st & W_HOVER ? C_FACE_HI : C_METAL1, d);
  center(g, &font_label, (s16)(x + d), (s16)(y + (h - 7) / 2 + d), w, text,
         C_INK);
}

void w_power(struct gfx *g, s16 cx, s16 cy, s16 r, int st) {
  int on = st & W_ON;
  s16 d = (s16)(st & W_PRESS ? 1 : 0), rs = (s16)(r / 2 + 1);
  u8 sym = on ? C_BURNT : C_TEXT2, face = st & W_HOVER ? C_FACE_HI : C_METAL1;

  if (!gfx_meets(g, (s16)(cx - r), (s16)(cy - r), (s16)(2 * r + 1),
                 (s16)(2 * r + 1)))
    return;
  block3d(g, (s16)(cx - r), (s16)(cy - r), (s16)(2 * r + 1), (s16)(2 * r + 1),
          face, d);
  cx = (s16)(cx + d);
  cy = (s16)(cy + d);
  // the symbol: a ring open at the top, and a bar through the opening
  gfx_ring(g, cx, (s16)(cy + 1), rs, 1, sym);
  gfx_fill(g, (s16)(cx - 1), (s16)(cy - rs), 3, rs, face);
  gfx_fill(g, cx, (s16)(cy - rs - 1), 1, (s16)(rs + 1), sym);
}

void w_led(struct gfx *g, s16 cx, s16 cy, u8 lit, u8 dark, int on) {
  gfx_disc(g, cx, cy, 2, C_EDGE);
  gfx_disc(g, cx, cy, 1, on ? lit : dark);
  if (on)
    gfx_pixel(g, (s16)(cx - 1), (s16)(cy - 1), C_WHITE);
}

// a readout's text in parts: before the number, its cells, and its unit
struct lcdtext {
  char pre[8], unit[8];
  char cell[W_LCD_CELLS];
  u8 dp; // the cells with a point after them, cell 0 in bit 0
  u8 cl; // and with a colon after them, as in a ratio
  s16 n; // cells used, right-aligned
};

// the segments a to g of a character, bits 0 to 6, or 0xFF for none
static u8 segs(char c) {
  static const u8 digit[10] = {0x3F, 0x06, 0x5B, 0x4F, 0x66,
                               0x6D, 0x7D, 0x07, 0x7F, 0x6F};

  if (c >= '0' && c <= '9')
    return digit[c - '0'];
  switch (c) {
  case ' ':
    return 0x00;
  case '-':
    return 0x40;
  case 'A':
    return 0x77;
  case 'b':
    return 0x7C;
  case 'C':
    return 0x39;
  case 'd':
    return 0x5E;
  case 'E':
  case 'e':
    return 0x79;
  case 'F':
    return 0x71;
  case 'H':
    return 0x76;
  case 'L':
    return 0x38;
  case 'n':
    return 0x54;
  case 'O':
    return 0x3F;
  case 'o':
    return 0x5C;
  case 'P':
    return 0x73;
  case 'r':
    return 0x50;
  case 't':
    return 0x78;
  case 'U':
    return 0x3E;
  }
  return 0xFF;
}

static int isnum(char c) { return c >= '0' && c <= '9'; }

// copies s[0..n) without the spaces at its ends into d of 8
static int part(char *d, const char *s, s16 n) {
  s16 i = 0;

  while (n > 0 && *s == ' ') {
    s++;
    n--;
  }
  while (n > 0 && s[n - 1] == ' ')
    n--;
  if (n > 7)
    return 0;
  for (; i < n; i++)
    if (!font_has(&font_tiny, s[i]))
      return 0;
    else
      d[i] = s[i];
  d[n] = 0;
  return 1;
}

// 1 if the text can be shown
static int lcd_parse(const char *s, struct lcdtext *t) {
  s16 i = 0, len = 0, k;

  while (s[len])
    len++;
  t->n = 0;
  t->dp = t->cl = 0;
  t->pre[0] = t->unit[0] = 0;
  // where the number starts: a digit, or a sign or point before one
  for (i = 0; i < len; i++)
    if (isnum(s[i]) || ((s[i] == '-' || s[i] == '+' || s[i] == '.') &&
                        (isnum(s[i + 1]) || s[i + 1] == '.')))
      break;
  if (i == len) {
    // a word, in the cells, or over the unit where they can't show it
    for (i = 0; i < len; i++)
      if (segs(s[i]) == 0xFF || i >= W_LCD_CELLS)
        break;
      else
        t->cell[t->n++] = s[i];
    if (i == len)
      return 1;
    t->n = 0;
    return part(t->pre, s, len);
  }
  if (!part(t->pre, s, i))
    return 0;
  if (s[i] == '+')
    i++;
  else if (s[i] == '-')
    t->cell[t->n++] = s[i++];
  for (; i < len && (isnum(s[i]) || s[i] == '.' || s[i] == ':'); i++) {
    if (s[i] == '.' || s[i] == ':') {
      if (!t->n || (t->dp | t->cl) >> (t->n - 1) & 1)
        return 0;
      if (s[i] == '.')
        t->dp = (u8)(t->dp | 1 << (t->n - 1));
      else
        t->cl = (u8)(t->cl | 1 << (t->n - 1));
    } else if (t->n >= W_LCD_CELLS) {
      return 0;
    } else {
      t->cell[t->n++] = s[i];
    }
  }
  k = (s16)(len - i);
  return part(t->unit, s + i, k);
}

#define DIG_W 5 // a cell's width, height and advance
#define DIG_H 9
#define DIG_ADV 7

// a digit's hairline segments at x, y, the point with bit 7
static void digit(struct gfx *g, s16 x, s16 y, u8 s, u8 c) {
  if (s & 0x01)
    gfx_fill(g, (s16)(x + 1), y, DIG_W - 2, 1, c);
  if (s & 0x02)
    gfx_fill(g, (s16)(x + DIG_W - 1), (s16)(y + 1), 1, 3, c);
  if (s & 0x04)
    gfx_fill(g, (s16)(x + DIG_W - 1), (s16)(y + 5), 1, 3, c);
  if (s & 0x08)
    gfx_fill(g, (s16)(x + 1), (s16)(y + DIG_H - 1), DIG_W - 2, 1, c);
  if (s & 0x10)
    gfx_fill(g, x, (s16)(y + 5), 1, 3, c);
  if (s & 0x20)
    gfx_fill(g, x, (s16)(y + 1), 1, 3, c);
  if (s & 0x40)
    gfx_fill(g, (s16)(x + 1), (s16)(y + 4), DIG_W - 2, 1, c);
  if (s & 0x80)
    gfx_pixel(g, (s16)(x + DIG_W + 1), (s16)(y + DIG_H - 1), c);
}

// the cells a readout w wide holds before a unit uw wide, up to W_LCD_CELLS
static s16 lcd_cells(s16 w, s16 uw) {
  s16 n = (s16)((w - 2 * LCD_PAD - 2 - uw) / DIG_ADV);

  return n > W_LCD_CELLS ? W_LCD_CELLS : n < 0 ? 0 : n;
}

s16 w_lcd_width(const char *text) {
  struct lcdtext t;
  s16 uw, pw;

  if (!lcd_parse(text, &t))
    return 0;
  uw = font_width(&font_tiny, t.unit);
  pw = font_width(&font_tiny, t.pre);
  if (pw > uw)
    uw = pw;
  return (s16)(2 * LCD_PAD + t.n * DIG_ADV + 2 + uw);
}

// a readout's frame: sunken into the face, a dark rim and the glass
static void glass(struct gfx *g, s16 x, s16 y, s16 w, s16 h) {
  w_bevel(g, x, y, w, h, C_FACE_LO, C_FACE_HI);
  gfx_frame(g, (s16)(x + 1), (s16)(y + 1), (s16)(w - 2), (s16)(h - 2), 1,
            C_INK);
  gfx_fill(g, (s16)(x + 2), (s16)(y + 2), (s16)(w - 4), (s16)(h - 4), C_LCD_BG);
}

void w_lcd(struct gfx *g, s16 x, s16 y, s16 w, const char *text, int st) {
  struct lcdtext t;
  s16 uw, pw, ux, cx, cy = (s16)(y + 2), i, k, nc;
  u8 lit = st & W_DIM ? C_LCD_DIM : C_LCD_ON, s;

  if (!gfx_meets(g, x, y, w, W_LCD_H))
    return;
  glass(g, x, y, w, W_LCD_H);
  if (!lcd_parse(text, &t))
    t.n = 0;
  uw = font_width(&font_tiny, t.unit);
  pw = font_width(&font_tiny, t.pre);
  if (pw > uw)
    uw = pw;
  ux = (s16)(x + w - LCD_PAD - uw);
  nc = lcd_cells(w, uw);
  cx = (s16)(ux - 2 - nc * DIG_ADV);
  for (i = 0; i < nc; i++) {
    k = (s16)(i - (nc - t.n));
    s = 0;
    if (k >= 0)
      s = (u8)(segs(t.cell[k]) | (t.dp >> k & 1 ? 0x80 : 0));
    digit(g, (s16)(cx + i * DIG_ADV), cy, (u8)(~s & 0xFF), C_LCD_GHOST);
    digit(g, (s16)(cx + i * DIG_ADV), cy, s, lit);
    if (k >= 0 && t.cl >> k & 1) {
      gfx_pixel(g, (s16)(cx + i * DIG_ADV + DIG_W + 1), (s16)(cy + 2), lit);
      gfx_pixel(g, (s16)(cx + i * DIG_ADV + DIG_W + 1), (s16)(cy + 6), lit);
    }
  }
  // what comes before the number over the unit, or the unit at the foot
  font_draw(g, &font_tiny, ux, cy, t.pre, lit);
  font_draw(g, &font_tiny, ux, (s16)(t.pre[0] ? cy + 5 : cy + DIG_H - 5),
            t.unit, C_LCD_DIM);
}

void w_meter(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 v, s16 vmax,
             int sect, int st) {
  struct theme_sect t = w_colors(sect, st);
  s16 n = (s16)((w - 5) / 3), lit, i;

  if (!gfx_meets(g, x, y, w, h) || vmax <= 0)
    return;
  glass(g, x, y, w, h);
  lit = (s16)(v <= 0 ? 0 : v >= vmax ? n : ((s32)v * n + vmax - 1) / vmax);
  for (i = 0; i < n; i++)
    gfx_fill(g, (s16)(x + 3 + 3 * i), (s16)(y + 3), 2, (s16)(h - 6),
             i < lit ? (st & W_DIM ? C_LCD_DIM : t.hi) : C_LCD_GHOST);
}

// the segment of a meter of n segments that level v lights up to, or -1
static s16 vu_seg(s16 v, s16 n) {
  if (v <= S3DS_FLOOR)
    return -1;
  if (v >= S3DS_TOP)
    return (s16)(n - 1);
  return (s16)((s32)(v - S3DS_FLOOR) * n / (S3DS_TOP - S3DS_FLOOR));
}

s16 w_vu_seg(s16 v, s16 w) { return vu_seg(v, (s16)((w - 5) / 3)); }

s16 w_corr_reach(s16 c, s16 w) {
  return (s16)((s32)c * ((w - 5) / 3 / 2) / 100);
}

void w_vu(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 vu, s16 peak, int sect,
          int st) {
  struct theme_sect t = w_colors(sect, st);
  s16 n = (s16)((w - 5) / 3), lit = vu_seg(vu, n), top = vu_seg(peak, n);
  s16 over = (s16)((s32)(S3DS_WARN - S3DS_FLOOR) * n / (S3DS_TOP - S3DS_FLOOR));
  s16 i;
  u8 c;

  if (!gfx_meets(g, x, y, w, h))
    return;
  glass(g, x, y, w, h);
  for (i = 0; i < n; i++) {
    if (st & W_DIM)
      c = C_LCD_GHOST;
    else if (i == top && top >= 0)
      c = i >= over ? C_LAMP : C_WHITE;
    else if (i <= lit)
      c = i >= over ? C_LAMP : t.hi;
    else
      c = i == over ? C_LCD_DIM : C_LCD_GHOST;
    gfx_fill(g, (s16)(x + 3 + 3 * i), (s16)(y + 3), 2, (s16)(h - 6), c);
  }
}

void w_corr(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 c, int sect,
            int st) {
  struct theme_sect t = w_colors(sect, st);
  s16 n = (s16)((w - 5) / 3 | 1), mid = (s16)(n / 2), k, i, lo, hi;

  if (!gfx_meets(g, x, y, w, h))
    return;
  glass(g, x, y, w, h);
  k = w_corr_reach(c, w);
  lo = k < 0 ? (s16)(mid + k) : mid;
  hi = k > 0 ? (s16)(mid + k) : mid;
  for (i = 0; i < n; i++)
    gfx_fill(g, (s16)(x + 3 + 3 * i), (s16)(y + 3), 2, (s16)(h - 6),
             st & W_DIM           ? (i == mid ? C_LCD_DIM : C_LCD_GHOST)
             : i == mid           ? C_LCD_DIM
             : i >= lo && i <= hi ? (c < 0 ? C_LAMP : t.hi)
                                  : C_LCD_GHOST);
}

// a phosphor's label on a patch of the screen, clear of the trace
static void scope_label(struct gfx *g, s16 x, s16 y, const char *s) {
  gfx_fill(g, (s16)(x - 1), (s16)(y - 1), (s16)(font_width(&font_tiny, s) + 2),
           7, C_GRAPH_BG);
  font_draw(g, &font_tiny, x, y, s, C_PH3);
}

void w_scope(struct gfx *g, s16 x, s16 y, s16 w, s16 h, const u8 ESS_FAR *phos,
             s16 gain, int mmx, const char *note, int st) {
  s16 sx = (s16)(x + (w - S3DS_SIDE) / 2), sy = (s16)(y + (h - S3DS_SIDE) / 2);
  s16 e = S3DS_SIDE - 1, r, py, c0, c1, k;
  struct gfx in = *g;
  char b[8];
  u8 *row;

  if (!gfx_meets(g, x, y, w, h))
    return;
  w_pane(g, x, y, w, h);
  gfx_clip(&in, sx, sy, S3DS_SIDE, S3DS_SIDE);
  // the axes: left and right on the diagonals, the mid up, the side across
  gfx_fill(&in, (s16)(sx + S3DS_MID), sy, 1, S3DS_SIDE, C_GRID);
  gfx_fill(&in, sx, (s16)(sy + S3DS_MID), S3DS_SIDE, 1, C_GRID);
  gfx_line(&in, sx, sy, (s16)(sx + e), (s16)(sy + e), 1, C_GRID2);
  gfx_line(&in, (s16)(sx + e), sy, sx, (s16)(sy + e), 1, C_GRID2);
  // the phosphor over them, a row at a time, where the clip has all of it
  // or else a pixel at a time
  if (!(st & W_DIM) && phos) {
    c0 = in.cx0 > sx ? in.cx0 : sx;
    c1 = in.cx1 < sx + S3DS_SIDE ? in.cx1 : (s16)(sx + S3DS_SIDE);
    for (r = 0; r < S3DS_SIDE && c0 < c1; r++) {
      py = (s16)(sy + r);
      if (py < in.cy0 || py >= in.cy1)
        continue;
      row = in.buf + (s32)(py - in.y0) * in.stride + (c0 - in.x0);
      if (c0 == sx && c1 == sx + S3DS_SIDE) {
        s3ds_shade(row, phos + (unsigned)r * S3DS_SIDE, S3DS_SIDE, C_PH1);
      } else {
        for (k = c0; k < c1; k++, row++) {
          u8 v = phos[(unsigned)r * S3DS_SIDE + (k - sx)];

          if (v)
            *row = (u8)(C_PH1 + (v >> 5));
        }
      }
    }
  }
  scope_label(&in, (s16)(sx + 2), (s16)(sy + 2), "L");
  scope_label(&in, (s16)(sx + S3DS_SIDE - 6), (s16)(sy + 2), "R");
  scope_label(&in, (s16)(sx + S3DS_MID + 3), (s16)(sy + 2), "M");
  if (!(st & W_DIM)) {
    if (mmx)
      scope_label(&in, (s16)(sx + 2), (s16)(sy + S3DS_SIDE - 7), "MMX");
    k = 0;
    b[k++] = '+';
    if (gain >= 10)
      b[k++] = (char)('0' + gain / 10);
    b[k++] = (char)('0' + gain % 10);
    b[k] = 0;
    scope_label(&in, (s16)(sx + S3DS_SIDE - 2 - font_width(&font_tiny, b)),
                (s16)(sy + S3DS_SIDE - 7), b);
  }
  if (note) {
    s16 nw = (s16)(font_width(&font_label, note) + 10);
    s16 nx = (s16)(sx + (S3DS_SIDE - nw) / 2), ny = (s16)(sy + S3DS_MID - 7);

    gfx_fill(&in, nx, ny, nw, 13, C_GRAPH_BG);
    gfx_frame(&in, nx, ny, nw, 13, 1, C_PH3);
    font_draw(&in, &font_label, (s16)(nx + 5), (s16)(ny + 3), note, C_PH3);
  }
}

void w_focus(struct gfx *g, s16 x, s16 y, s16 w, s16 h) {
  gfx_frame(g, x, y, w, h, 1, C_FOCUS);
}

void w_pane(struct gfx *g, s16 x, s16 y, s16 w, s16 h) {
  if (!gfx_meets(g, x, y, w, h))
    return;
  w_bevel(g, x, y, w, h, C_FACE_LO, C_FACE_HI);
  gfx_frame(g, (s16)(x + 1), (s16)(y + 1), (s16)(w - 2), (s16)(h - 2), 1,
            C_INK);
  gfx_fill(g, (s16)(x + 2), (s16)(y + 2), (s16)(w - 4), (s16)(h - 4),
           C_GRAPH_BG);
}

// the signal flow's rows and columns, from its top left
#define FL_YD 2   // the side's own way
#define FL_YS 11  // the side
#define FL_YL 23  // the limit
#define FL_YM 32  // the mid
#define FL_MX 15  // the input's matrix
#define FL_MW 20  // a matrix's width
#define FL_TAP 42 // where the side's own way leaves the side
#define FL_SEL 46 // where the mid comes up to the band-pass
#define FL_BX 49  // the band-pass
#define FL_BW 41  // and its width
#define FL_LX 100 // the level, and the limit under it
#define FL_LW 30  // the level's width
#define FL_KW 40  // the limit's width
#define FL_SX 146 // the sum's middle
#define FL_DX 150 // the converter, which takes the side out and the mid
#define FL_DW 21  // at its middle, and its width
#define FL_OX 195 // the output's matrix

// each part's box, from the diagram's top left: x, y, w, h
static const s16 fl_parts[WF_PARTS][4] = {
    {FL_MX - 1, FL_YS - 6, FL_MW + 2, FL_YM - FL_YS + 13}, // WF_IN
    {FL_MX + FL_MW + 1, FL_YS - 3, FL_BX - FL_MX - FL_MW - 1,
     FL_YM - FL_YS + 7},                                   // WF_MONITOR
    {FL_TAP - 2, 0, FL_SX - FL_TAP + 5, FL_YD + 4},        // WF_SIDE
    {FL_BX, FL_YS - 4, FL_BW, 9},                          // WF_BANDPASS
    {FL_LX, FL_YS - 4, FL_LW, 9},                          // WF_LEVEL
    {FL_LX, FL_YL - 4, FL_KW, 9},                          // WF_LIMIT
    {FL_SX - 5, FL_YS - 5, 11, 11},                        // WF_SUM
    {FL_OX - 1, FL_YS - 6, FL_MW + 2, FL_YM - FL_YS + 13}, // WF_OUT
    {FL_DX, FL_YL - 4, FL_DW, 9}                           // WF_ADC
};

void w_flow_box(int part, s16 *x, s16 *y, s16 *w, s16 *h) {
  const s16 *b = fl_parts[part < 0 || part >= WF_PARTS ? 0 : part];

  *x = b[0];
  *y = b[1];
  *w = b[2];
  *h = b[3];
}

int w_flow_part(s16 x, s16 y) {
  int i;

  for (i = 0; i < WF_PARTS; i++) {
    const s16 *b = fl_parts[i];

    if (x >= b[0] && x < b[0] + b[2] && y >= b[1] && y < b[1] + b[3])
      return i;
  }
  return -1;
}

// a block of the flow, h high: a rim, the face with a stripe of its
// section's accent at the left, lit when hot, and its label; an outline
// when idle
static void block(struct gfx *g, s16 x, s16 y, s16 w, s16 h, int sect,
                  const char *s, int on, int idle, int hot) {
  struct theme_sect t = w_colors(sect, on ? 0 : W_DIM);

  gfx_fill(g, x, y, w, h, idle ? C_FACE_LO : C_METAL3);
  gfx_fill(g, (s16)(x + 1), (s16)(y + 1), (s16)(w - 2), (s16)(h - 2),
           idle        ? C_FACE
           : hot && on ? t.hi
                       : C_METAL1);
  if (!idle && *s)
    gfx_fill(g, (s16)(x + 1), (s16)(y + 1), 2, (s16)(h - 2), t.accent);
  center(g, &font_tiny, (s16)(x + (*s && !idle ? 2 : 0)),
         (s16)(y + (h - 5) / 2), w, s, on && !idle ? C_INK : C_FACE_LO);
}

// a wire a pixel thick, ending in an arrow when arrow
static void wire(struct gfx *g, s16 x0, s16 y, s16 x1, u8 c, int arrow) {
  gfx_fill(g, x0, y, (s16)(x1 - x0), 1, c);
  if (arrow)
    gfx_tri(g, (s16)(x1 - 3), (s16)(y - 2), x1, y, (s16)(x1 - 3), (s16)(y + 3),
            c);
}

// a wire right to left from x0, its arrow pointing left at x1
static void back(struct gfx *g, s16 x0, s16 y, s16 x1, u8 c) {
  gfx_fill(g, x1, y, (s16)(x0 - x1 + 1), 1, c);
  gfx_tri(g, (s16)(x1 + 3), (s16)(y - 2), x1, y, (s16)(x1 + 3), (s16)(y + 3),
          c);
}

// a wire up or down
static void vwire(struct gfx *g, s16 x, s16 y0, s16 y1, u8 c) {
  if (y1 < y0)
    gfx_fill(g, x, y1, 1, (s16)(y0 - y1 + 1), c);
  else
    gfx_fill(g, x, y0, 1, (s16)(y1 - y0 + 1), c);
}

// a wire up from y0, its arrow pointing up at y1
static void up(struct gfx *g, s16 x, s16 y0, s16 y1, u8 c) {
  if (y0 > y1 + 2)
    vwire(g, x, y0, (s16)(y1 + 3), c);
  gfx_tri(g, (s16)(x - 2), (s16)(y1 + 3), x, y1, (s16)(x + 3), (s16)(y1 + 3),
          c);
}

// a wire down from y0, its arrow pointing down at y1
static void down(struct gfx *g, s16 x, s16 y0, s16 y1, u8 c) {
  if (y1 > y0 + 2)
    vwire(g, x, y0, (s16)(y1 - 3), c);
  gfx_tri(g, (s16)(x - 2), (s16)(y1 - 2), (s16)(x + 3), (s16)(y1 - 2), x,
          (s16)(y1 + 1), c);
}

// where a wire branches
static void node(struct gfx *g, s16 x, s16 y, u8 c) {
  gfx_fill(g, (s16)(x - 1), (s16)(y - 1), 3, 3, c);
}

// a cut wire, dotted
static void cut(struct gfx *g, s16 x0, s16 y0, s16 x1, s16 y1, u8 c) {
  s16 i;

  if (y0 == y1)
    for (i = x0; i < x1; i = (s16)(i + 2))
      gfx_pixel(g, i, y0, c);
  else
    for (i = y0 < y1 ? y0 : y1; i <= (y0 < y1 ? y1 : y0); i = (s16)(i + 2))
      gfx_pixel(g, x0, i, c);
}

// a matrix at x from the side's row ys to the mid's ym: a tall block in
// which every output takes both inputs, straight through and across, with
// the minus at my beside the output that takes the second input away
static void matrix(struct gfx *g, s16 x, s16 ys, s16 ym, s16 my, int on,
                   int hot, u8 wc) {
  s16 top = (s16)(ys - 5), h = (s16)(ym - ys + 11), r = (s16)(x + FL_MW - 1);

  gfx_fill(g, x, top, FL_MW, h, C_METAL3);
  gfx_fill(g, (s16)(x + 1), (s16)(top + 1), (s16)(FL_MW - 2), (s16)(h - 2),
           hot && on ? C_PETROL_HI : C_METAL1);
  gfx_fill(g, (s16)(x + 1), ys, (s16)(FL_MW - 2), 1, wc);
  gfx_fill(g, (s16)(x + 1), ym, (s16)(FL_MW - 2), 1, wc);
  gfx_line(g, (s16)(x + 3), ys, (s16)(r - 3), ym, 1, wc);
  gfx_line(g, (s16)(x + 3), ym, (s16)(r - 3), ys, 1, wc);
  gfx_fill(g, (s16)(r - 5), my, 3, 1, wc);
}

// a glow behind a wire of a lit part
static void glow(struct gfx *g, s16 x0, s16 y0, s16 x1, s16 y1) {
  gfx_fill(g, (s16)(x0 - 1), (s16)(y0 - 1), (s16)(x1 - x0 + 3),
           (s16)(y1 - y0 + 3), C_TEAL_HI);
}

void w_flow(struct gfx *g, s16 x, s16 y, s16 w, const u8 *reg, int hot,
            int part) {
  int on = (reg[0] & 0x0C) == 0x0C, mon = reg[0] & 2, lim = on && reg[0] & 1;
  int lit_side = on && part == WF_SIDE,
      lit_sel = on && (part == WF_MONITOR || hot == TS_MONITOR);
  s16 xr = (s16)(x + w), ys = (s16)(y + FL_YS), ym = (s16)(y + FL_YM),
      yd = (s16)(y + FL_YD), yl = (s16)(y + FL_YL), sx = (s16)(x + FL_SX),
      tap = (s16)(x + FL_TAP), sel = (s16)(x + FL_SEL), bx = (s16)(x + FL_BX),
      ix = (s16)(x + FL_MX + FL_MW), ox = (s16)(x + FL_OX),
      lx = (s16)(x + FL_LX), yb = (s16)(y + W_FLOW_H - 1),
      dx = (s16)(x + FL_DX), dm = (s16)(dx + FL_DW / 2);
  u8 wc = on ? C_TEXT2 : C_FACE_LO, tc = on ? C_INK : C_FACE_LO,
     mc = on ? C_TEAL : C_FACE_LO, kc = lim ? C_TEXT2 : C_FACE_LO;

  if (!gfx_meets(g, x, y, w, W_FLOW_H))
    return;
  // in and out
  font_draw(g, &font_tiny, (s16)(x + 1), (s16)(ys - 2), "L", tc);
  font_draw(g, &font_tiny, (s16)(x + 1), (s16)(ym - 2), "R", tc);
  font_draw(g, &font_tiny, (s16)(xr - 4), (s16)(ys - 2), "L", tc);
  font_draw(g, &font_tiny, (s16)(xr - 4), (s16)(ym - 2), "R", tc);
  wire(g, (s16)(x + 6), ys, (s16)(x + FL_MX), wc, 1);
  wire(g, (s16)(x + 6), ym, (s16)(x + FL_MX), wc, 1);
  wire(g, (s16)(ox + FL_MW), ys, (s16)(xr - 6), wc, 1);
  wire(g, (s16)(ox + FL_MW), ym, (s16)(xr - 6), wc, 1);
  // the matrices: S = (L - R) / 2 and M = (L + R) / 2, then L = M + S and
  // R = M - S
  matrix(g, (s16)(x + FL_MX), ys, ym, (s16)(ys - 2), on, part == WF_IN, wc);
  matrix(g, ox, ys, ym, (s16)(ym + 2), on, part == WF_OUT, wc);
  font_draw(g, &font_tiny, (s16)(ix + 2), (s16)(ys - 7), "S", tc);
  font_draw(g, &font_tiny, (s16)(ix + 2), (s16)(ym - 7), "M", tc);
  font_draw(g, &font_tiny, (s16)(x + 180), (s16)(ys - 7), "S'", tc);
  // the mid, straight to the output's matrix
  wire(g, ix, ym, ox, wc, 1);
  // the side's own way, over the blocks to the sum, cut by the monitor
  if (lit_side) {
    glow(g, tap, yd, sx, yd);
    glow(g, tap, yd, tap, ys);
    glow(g, sx, yd, sx, (s16)(ys - 5));
  }
  if (lit_sel)
    glow(g, mon ? sel : ix, mon ? ys : ys, bx, mon ? ym : ys);
  if (mon) {
    cut(g, ix, ys, sel, ys, C_FACE_LO);
    cut(g, tap, yd, tap, ys, C_FACE_LO);
    cut(g, tap, yd, sx, yd, C_FACE_LO);
    cut(g, sx, yd, sx, (s16)(ys - 5), C_FACE_LO);
    // the mid feeds the band-pass
    node(g, sel, ym, mc);
    vwire(g, sel, ym, ys, mc);
    wire(g, sel, ys, bx, mc, 1);
  } else {
    wire(g, ix, ys, bx, wc, 1);
    node(g, tap, ys, wc);
    vwire(g, tap, ys, yd, wc);
    wire(g, tap, yd, sx, wc, 0);
    vwire(g, sx, yd, (s16)(ys - 5), wc);
    gfx_tri(g, (s16)(sx - 2), (s16)(ys - 7), (s16)(sx + 3), (s16)(ys - 7), sx,
            (s16)(ys - 4), wc);
    // the mid, not taken
    cut(g, sel, (s16)(ys + 2), sel, (s16)(ym - 2), C_FACE_LO);
  }
  // the band-passed side at the gain that LEVEL sets, into the sum
  block(g, bx, (s16)(ys - 4), FL_BW, 9, TS_BANDPASS, "BAND-PASS", on, 0,
        hot == TS_BANDPASS || part == WF_BANDPASS);
  wire(g, (s16)(bx + FL_BW), ys, lx, wc, 1);
  block(g, lx, (s16)(ys - 4), FL_LW, 9, TS_LEVEL, "LEVEL", on, 0,
        hot == TS_LEVEL || part == WF_LEVEL);
  wire(g, (s16)(lx + FL_LW), ys, (s16)(sx - 4), wc, 1);
  // the sum, and the side out
  if (on && part == WF_SUM)
    gfx_disc(g, sx, ys, 3, C_PETROL_HI);
  gfx_ring(g, sx, ys, 4, 1, wc);
  gfx_fill(g, (s16)(sx - 2), ys, 5, 1, wc);
  gfx_fill(g, sx, (s16)(ys - 2), 1, 5, wc);
  wire(g, (s16)(sx + 5), ys, ox, wc, 1);
  // the converter samples the output, drawn as the side out and the mid
  // that the limit forms from it, and 5Eh's port reads it for STREAM
  node(g, dm, ys, wc);
  down(g, dm, (s16)(ys + 2), (s16)(yl - 5), wc);
  node(g, dm, ym, wc);
  up(g, dm, (s16)(ym - 2), (s16)(yl + 5), wc);
  block(g, dx, (s16)(yl - 4), FL_DW, 9, TS_STREAM, "A/D", on, 0,
        hot == TS_STREAM || part == WF_ADC);
  // the limit: it compares the two and moves the gain
  back(g, (s16)(dx - 1), yl, (s16)(lx + FL_KW), kc);
  block(g, lx, (s16)(yl - 4), FL_KW, 9, TS_LIMIT, "LIMIT", on, !lim,
        hot == TS_LIMIT || hot == TS_RATES || part == WF_LIMIT);
  up(g, (s16)(lx + FL_LW / 2), (s16)(yl - 5), (s16)(ys + 5), kc);
  if (!on) {
    // the bypass, around it all
    vwire(g, (s16)(x + 9), (s16)(ys - 1), y, C_BURNT);
    gfx_fill(g, (s16)(x + 9), y, (s16)(w - 18), 1, C_BURNT);
    vwire(g, (s16)(xr - 10), y, (s16)(ys - 1), C_BURNT);
    vwire(g, (s16)(x + 9), (s16)(ym + 1), yb, C_BURNT);
    gfx_fill(g, (s16)(x + 9), yb, (s16)(w - 18), 1, C_BURNT);
    vwire(g, (s16)(xr - 10), yb, (s16)(ym + 1), C_BURNT);
  }
}

void w_check(struct gfx *g, s16 x, s16 y, int st) {
  // the tick, a row a byte, its left column in bit 6
  static const u8 tick[7] = {0x01, 0x03, 0x47, 0x6E, 0x7C, 0x38, 0x10};
  s16 i, j;

  if (!gfx_meets(g, x, y, 11, 11))
    return;
  w_bevel(g, x, y, 11, 11, C_METAL2, C_WHITE);
  w_bevel(g, (s16)(x + 1), (s16)(y + 1), 9, 9, C_INK, C_METAL1);
  gfx_fill(g, (s16)(x + 2), (s16)(y + 2), 7, 7,
           st & W_PRESS ? C_METAL1 : C_WHITE);
  if (st & W_ON)
    for (j = 0; j < 7; j++)
      for (i = 0; i < 7; i++)
        if (tick[j] >> (6 - i) & 1)
          gfx_pixel(g, (s16)(x + 2 + i), (s16)(y + 2 + j), C_INK);
}

s16 w_bubble_height(s16 w, const char *text) {
  return (s16)(22 + 10 * font_wrap(0, &font_small, 0, 0, (s16)(w - 12), 10,
                                   text, 0));
}

void w_bubble(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 tx, s16 ty,
              int sect, const char *title, const char *text) {
  s16 bx = tx, ey;
  int down = ty >= y + h;

  if (bx < x + 10)
    bx = (s16)(x + 10);
  if (bx > x + w - 20)
    bx = (s16)(x + w - 20);
  ey = (s16)(down ? y + h - 1 : y);
  // the tail under the bubble, then the bubble over its root
  gfx_tri(g, (s16)(bx - 1), ey, (s16)(bx + 10), ey, tx, ty, C_EDGE);
  gfx_fill(g, (s16)(x + 1), (s16)(y + 1), w, h, C_METAL3);
  gfx_fill(g, x, y, w, h, C_EDGE);
  gfx_fill(g, (s16)(x + 1), (s16)(y + 1), (s16)(w - 2), (s16)(h - 2), C_BUBBLE);
  gfx_tri(g, (s16)(bx + 1), ey, (s16)(bx + 8), ey,
          (s16)(tx + (bx + 4 - tx) / 3), (s16)(ty + (down ? -3 : 3)), C_BUBBLE);
  w_head(g, (s16)(x + 5), (s16)(y + 5), sect, title, 0);
  gfx_fill(g, (s16)(x + 5), (s16)(y + 15), (s16)(w - 10), 1, C_FACE);
  font_wrap(g, &font_small, (s16)(x + 6), (s16)(y + 18), (s16)(w - 12), 10,
            text, C_INK);
}
