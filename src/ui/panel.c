/*
 * The 3-D panel (see panel.h).
 *
 * (c) 2026 Ethan Halsall
 * <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <string.h>

#include "font.h"
#include "panel.h"
#include "theme.h"
#include "widget.h"

#define BUBBLE_W 172
#define BUBBLE_WIDE (LAY_W - 12) // the graphs' and the flow's longer help
#define METER_Q 128 // the reduction meter's range, 24 dB in 0.1875 dB steps
#define WHEEL_MAX (UI_NOTCH * 64) // the most of a turn kept

const u8 panel_defaults[S3DM_REGS] = {0x0C, 0x3F, 0x8F, 0x95, 0x94, 0x80};

// the graph of the model that control i draws
static int view_of(int i) {
  return i == L_GR_LIMIT ? GR_LIMIT : i == L_GR_TIME ? GR_TIME : GR_FREQ;
}

// 1 when control i shows the model: a graph or the peak's readouts, the
// only readouts that read it
static int shows_model(int i) {
  return lay_ctls[i].kind == LK_GRAPH || i == L_PEAK || i == L_GAIN ||
         i == L_DELAY;
}

static int power_on(const struct panel *p) {
  return (p->reg[S3DM_R50] & 0x0C) == 0x0C;
}

static int limit_on(const struct panel *p) {
  return power_on(p) && (p->reg[S3DM_R50] & 1);
}

#define TARGET_STEPS 24 // TARGET's steps of 1 dB, -12 to +12
#define AUTO_N 256      // samples of a burst that AUTO takes, at most

s16 panel_vmax(int i) {
  return i == L_TARGET ? TARGET_STEPS : (s16)((1 << lay_ctls[i].bits) - 1);
}

// 1 while the automatic control steers 52h
static int auto_on(const struct panel *p) { return p->auto_want && p->au.on; }

static int slider(int i) {
  return i >= 0 && i < L_COUNT && lay_ctls[i].kind == LK_SLIDER;
}

// the area of rectangle r, x0, y0, x1, y1
static s32 area(const s16 *r) { return (s32)(r[2] - r[0]) * (r[3] - r[1]); }

// a grown to hold b too
static void hull(s16 *a, const s16 *b) {
  if (b[0] < a[0])
    a[0] = b[0];
  if (b[1] < a[1])
    a[1] = b[1];
  if (b[2] > a[2])
    a[2] = b[2];
  if (b[3] > a[3])
    a[3] = b[3];
}

// x, y, w, h to draw again: joined with the rectangles it meets, in a free
// one, or else joined with the one it makes the least bigger
static void mark(struct panel *p, s16 x, s16 y, s16 w, s16 h) {
  s16 r[4], t[4];
  int i, best = 0;
  s32 grow, least = 0x7FFFFFFFL;

  if (w <= 0 || h <= 0)
    return;
  r[0] = x;
  r[1] = y;
  r[2] = (s16)(x + w);
  r[3] = (s16)(y + h);
  for (i = 0; i < PANEL_DIRTY; i++) {
    s16 *d = p->dirty[i];

    if (d[2] > d[0] && r[0] < d[2] && d[0] < r[2] && r[1] < d[3] &&
        d[1] < r[3]) {
      // it overlaps this one: both together, met with the rest again
      hull(r, d);
      d[0] = d[2] = 0;
      i = -1;
    }
  }
  for (i = 0; i < PANEL_DIRTY; i++)
    if (p->dirty[i][2] <= p->dirty[i][0]) {
      memcpy(p->dirty[i], r, sizeof(r));
      return;
    }
  for (i = 0; i < PANEL_DIRTY; i++) {
    memcpy(t, p->dirty[i], sizeof(t));
    hull(t, r);
    grow = area(t) - area(p->dirty[i]);
    if (grow < least) {
      least = grow;
      best = i;
    }
  }
  hull(p->dirty[best], r);
}

void panel_mark(struct panel *p, s16 x, s16 y, s16 w, s16 h) {
  mark(p, x, y, w, h);
}

static void mark_all(struct panel *p) { mark(p, 0, 0, LAY_W, LAY_H); }

// control i's cell, with its focus ring
static void mark_ctl(struct panel *p, int i) {
  const struct lay_ctl *c;

  if (i < 0 || i >= L_COUNT)
    return;
  c = &lay_ctls[i];
  mark(p, c->x, c->y, c->w, c->h);
}

static void mark_foot(struct panel *p) {
  mark(p, 0, LAY_FOOT_Y, LAY_W, LAY_H - LAY_FOOT_Y);
}

// v / 10^dec as text, with its sign when plus
static char *fixed(char *b, s32 v, int dec, int plus) {
  char t[12];
  s16 n = 0, i = 0;
  u32 u = (u32)(v < 0 ? -v : v);

  if (v < 0)
    b[i++] = '-';
  else if (plus && v > 0)
    b[i++] = '+';
  do {
    t[n++] = (char)('0' + u % 10);
    u /= 10;
  } while (u || n <= dec);
  while (n) {
    b[i++] = t[--n];
    if (n == dec && dec)
      b[i++] = '.';
  }
  b[i] = 0;
  return b;
}

// a over b over c, into d of size
static char *join(char *d, unsigned size, const char *a, const char *b,
                  const char *c) {
  d[0] = 0;
  if (strlen(a) + strlen(b) + strlen(c) < size) {
    strcpy(d, a);
    strcat(d, b);
    strcat(d, c);
  }
  return d;
}

// 8ths rounded to 10ths, the same either side of 0
static s32 tenths(s16 v8) {
  s32 v = (s32)v8 * 10;

  return v >= 0 ? (v + 4) / 8 : -((-v + 4) / 8);
}

int panel_reduction(const struct panel *p) {
  int full = 4 * (p->reg[S3DM_R52] & 0x3F);

  return p->have_live && p->live < full ? full - p->live : 0;
}

int panel_active(const struct panel *p) {
  return limit_on(p) && panel_reduction(p) > 0;
}

// AUTO's readout: what it does, and how far the output's width is from
// TARGET, or the program's own width in the gate's band while the gate is
// closed
static void auto_text(const struct panel *p, char *b, unsigned size) {
  const struct s3da *a = &p->au;
  const char *w = 0;
  char n[12];
  s16 v = a->err;

  if (!p->auto_want)
    w = "OFF";
  else if (!a->on)
    w = "WAIT";
  else if (a->state & S3DA_PAUSED)
    w = "PAUSED";
  else if (a->state & S3DA_NOPACE)
    w = "NO PACE";
  else if (!a->have)
    w = "WAIT";
  if (w) {
    strncpy(b, w, size - 1);
    b[size - 1] = 0;
    return;
  }
  if (a->state & S3DA_GATE) {
    w = "GATE ";
    v = a->w_gate;
  } else if (a->state & S3DA_CLIP) {
    w = "CLIP ";
  } else if (a->state & S3DA_LOUD) {
    w = "LOUD ";
  } else if (a->state & S3DA_QUIET) {
    w = "QUIET ";
  } else if (a->state & S3DA_SETTLE) {
    w = "WAIT ";
  } else if (a->state & S3DA_HELD) {
    w = "LIMIT ";
  } else {
    w = a->state & S3DA_STEER ? "STEER " : "HOLD ";
  }
  v = (s16)(v > 999 ? 999 : v < -999 ? -999 : v);
  join(b, size, w, fixed(n, v, 1, 1), " dB");
}

// what control i reads out
// RISE RATE's ratio to the fall: 1:(h + 1), for h in 58h bits 7:4
static void ratio(const struct panel *p, char *b, unsigned size) {
  char n[12];

  join(b, size, "1:", fixed(n, (p->reg[S3DM_R58] >> 4) + 1, 0, 0), "");
}

static void readout(struct panel *p, int i, char *b, unsigned size) {
  char n[12];

  b[0] = 0;
  switch (i) {
  case L_PEAK:
  case L_GAIN:
  case L_DELAY:
    if (!power_on(p)) {
      strcpy(b, "OFF");
      break;
    }
    if (i == L_PEAK)
      join(b, size, "PEAK ", fixed(n, p->gr.peak_hz, 0, 0), " Hz");
    else if (i == L_GAIN)
      join(b, size, "GAIN ", fixed(n, tenths(p->gr.peak8), 1, 1), " dB");
    else
      join(b, size, "DELAY ",
           fixed(n,
                 p->gr.peak_us >= 0 ? (p->gr.peak_us + 5) / 10
                                    : -((5 - p->gr.peak_us) / 10),
                 2, 0),
           " ms");
    break;
  case L_OUT_PEAK:
  case L_WIDTH:
    if (!p->stream || !p->out.have) {
      strcpy(b, "OFF");
      break;
    }
    if (i == L_OUT_PEAK) {
      s16 v = s3ds_peak(&p->out, 0) > s3ds_peak(&p->out, 1)
                  ? s3ds_peak(&p->out, 0)
                  : s3ds_peak(&p->out, 1);

      join(b, size, "PEAK ", fixed(n, v, 1, 1), " dB");
    } else {
      join(b, size, "WIDTH ", fixed(n, s3ds_width(&p->out), 1, 1), " dB");
    }
    break;
  case L_AUTO_STATE:
    auto_text(p, b, size);
    break;
  case L_TARGET:
    join(b, size, "", fixed(n, p->target, 1, 1), " dB");
    break;
  case L_LEVEL:
    if (auto_on(p)) {
      // the ceiling the user set, under which the control steers
      u8 r[S3DM_REGS];

      memcpy(r, p->reg, sizeof(r));
      r[S3DM_R52] = p->au.ceiling;
      s3dm_text(lay_ctls[i].text, r, b, size);
      break;
    }
    /* fall through */
  default:
    if (lay_ctls[i].text >= 0)
      s3dm_text(lay_ctls[i].text, p->reg, b, size);
  }
}

// 1 when control i does nothing as the registers are
static int dimmed(const struct panel *p, int i) {
  switch (i) {
  case L_EFFECT:
  case L_DEFAULTS:
  case L_TIPS:
  case L_STREAM:
  case L_AUTO:
    return 0;
  case L_AUTO_STATE:
  case L_TARGET:
    return !p->auto_want;
  case L_SCOPE:
  case L_VU:
  case L_CORR:
  case L_OUT_PEAK:
  case L_WIDTH:
    return !p->stream;
  case L_REDUCTION:
  case L_FALL_LEVEL:
  case L_RISE_LEVEL:
  case L_FIXED_LEVEL:
  case L_FALL_RATE:
  case L_RISE_RATE:
    return !limit_on(p);
  }
  return !power_on(p);
}

static int state(const struct panel *p, int i) {
  int st = dimmed(p, i) ? W_DIM : 0;

  if (p->hover == i)
    st |= W_HOVER;
  if (p->press == i && (p->hover == i || p->drag))
    st |= W_PRESS;
  return st;
}

// g clipped to x, y, w, h into c: 0 when the band has none of it
static int within(struct gfx *c, const struct gfx *g, s16 x, s16 y, s16 w,
                  s16 h) {
  *c = *g;
  gfx_clip(c, x, y, w, h);
  return gfx_meets(c, x, y, w, h);
}

// a strip of the ground: its color with its stipple
static void soil(struct gfx *g, s16 x, s16 y, s16 w, s16 h) {
  if (w <= 0 || h <= 0)
    return;
  gfx_fill(g, x, y, w, h, C_GROUND);
  gfx_dither(g, x, y, w, h, C_GROUND_TEX);
}

// the ground where no card covers it: the strips at the sides, and between
// the cards, which lie one under the other across the panel
static void ground(struct gfx *g) {
  const struct lay_card *c = lay_cards;
  s16 y = 0;
  int i;

  for (i = 0; i < LAY_CARDS; i++) {
    soil(g, 0, y, LAY_W, (s16)(c[i].y - y));
    soil(g, 0, c[i].y, c[i].x, c[i].h);
    soil(g, (s16)(c[i].x + c[i].w), c[i].y, (s16)(LAY_W - c[i].x - c[i].w),
         c[i].h);
    y = (s16)(c[i].y + c[i].h);
  }
  soil(g, 0, y, LAY_W, (s16)(LAY_FOOT_Y - y));
}

// a key cap at x, y on the status strip, 11 high: its arrows, ud and lr,
// or its word in the tiny font; the x after it
static s16 keycap(struct gfx *g, s16 x, s16 y, int ud, int lr,
                  const char *word) {
  s16 w = (s16)(word ? font_width(&font_tiny, word) + 6
                     : 4 + (lr ? 11 : 0) + (ud ? 7 : 0));
  s16 ax = (s16)(x + 3), cy = (s16)(y + 5);

  gfx_fill(g, x, y, w, 11, C_EDGE);
  gfx_fill(g, (s16)(x + 1), y, (s16)(w - 2), 10, C_METAL1);
  gfx_fill(g, (s16)(x + 1), (s16)(y + 9), (s16)(w - 2), 1, C_METAL2);
  if (word) {
    font_draw(g, &font_tiny, ax, (s16)(y + 2), word, C_INK);
    return (s16)(x + w);
  }
  if (lr) {
    gfx_tri(g, ax, cy, (s16)(ax + 3), (s16)(cy - 3), (s16)(ax + 3),
            (s16)(cy + 3), C_INK);
    gfx_tri(g, (s16)(ax + 9), cy, (s16)(ax + 6), (s16)(cy - 3), (s16)(ax + 6),
            (s16)(cy + 3), C_INK);
    ax = (s16)(ax + 11);
  }
  if (ud) {
    ax = (s16)(ax + 1);
    gfx_tri(g, (s16)(ax + 2), (s16)(y + 1), (s16)(ax - 1), (s16)(y + 4),
            (s16)(ax + 5), (s16)(y + 4), C_INK);
    gfx_tri(g, (s16)(ax + 2), (s16)(y + 9), (s16)(ax - 1), (s16)(y + 6),
            (s16)(ax + 5), (s16)(y + 6), C_INK);
  }
  return (s16)(x + w);
}

// the keys the focused control takes, on the status strip
static void hints(struct gfx *g, const struct panel *p, s16 x, s16 y) {
  s16 t = (s16)(y + 1);

  if (slider(p->focus)) {
    x = keycap(g, x, y, 0, 1, 0);
    x = font_draw(g, &font_small, (s16)(x + 3), t, "step", C_FACE);
    x = keycap(g, (s16)(x + 6), y, 1, 0, 0);
    x = font_draw(g, &font_small, (s16)(x + 3), t, "row", C_FACE);
    x = keycap(g, (s16)(x + 6), y, 0, 0, "PG");
    x = font_draw(g, &font_small, (s16)(x + 3), t, "x8", C_FACE);
  } else {
    x = keycap(g, x, y, 1, 1, 0);
    x = font_draw(g, &font_small, (s16)(x + 3), t, "move", C_FACE);
    x = keycap(g, (s16)(x + 6), y, 0, 0, "SPACE");
    x = font_draw(g, &font_small, (s16)(x + 3), t, "set", C_FACE);
  }
  x = keycap(g, (s16)(x + 6), y, 0, 0, "F1");
  font_draw(g, &font_small, (s16)(x + 3), t, "help", C_FACE);
}

// the status strip: the chip's light, then the status or, once the
// keyboard is in use, the keys of the focused control, clear of the button
// at its right
static void foot(const struct gfx *g0, const struct panel *p) {
  struct gfx g;

  if (!within(&g, g0, 0, LAY_FOOT_Y, LAY_W, LAY_H - LAY_FOOT_Y))
    return;
  gfx_fill(&g, 0, LAY_FOOT_Y, LAY_W, LAY_H - LAY_FOOT_Y, C_BAR);
  gfx_dots(&g, 0, (s16)(LAY_FOOT_Y + 1), LAY_W, LAY_H - LAY_FOOT_Y - 1, 2,
           C_BAR_TEX);
  gfx_fill(&g, 0, LAY_FOOT_Y, LAY_W, 1, C_BURNT);
  w_led(&g, 7, LAY_FOOT_Y + 9, p->chip ? C_GREEN : C_LAMP, C_GREEN_DIM, 1);
  gfx_clip(&g, 0, LAY_FOOT_Y, (s16)(lay_ctls[L_TIPS].x - 3),
           LAY_H - LAY_FOOT_Y);
  if (p->keys && p->focus >= 0)
    hints(&g, p, 13, (s16)(LAY_FOOT_Y + 4));
  else
    font_draw(&g, &font_small, 13, (s16)(LAY_FOOT_Y + 5),
              p->status[0] ? p->status
              : p->chip    ? "ES1869"
                           : "No chip: the model",
              C_FACE);
}

// the light, and the reduction's meter with its name and range
static void meter(struct gfx *g, struct panel *p, const struct lay_ctl *c,
                  int st) {
  s16 w;
  u8 ink = st & W_DIM ? C_FACE_LO : C_INK;

  w_led(g, (s16)(c->x + 3), (s16)(c->y + 8), C_LAMP, C_LAMP_DIM,
        panel_active(p));
  w_text(g, &font_label, (s16)(c->x + 8), (s16)(c->y + 5), "ACTIVE",
         limit_on(p) ? C_INK : C_FACE_LO);
  w_text(g, &font_tiny, c->ax, c->y, c->label, ink);
  w = font_width(&font_tiny, "24 dB");
  w_text(g, &font_tiny, (s16)(c->ax + c->aw - w), c->y, "24 dB", ink);
  w_meter(g, c->ax, c->ay, c->aw, c->ah, (s16)panel_reduction(p), METER_Q,
          c->sect, st);
}

// the output's meters: L and R, each a bar, and their scale under them
static void vu(struct gfx *g, struct panel *p, const struct lay_ctl *c,
               int st) {
  static const s16 at[] = {-400, -200, 0};
  static const char *const name[] = {"-40", "-20", "0"};
  s16 n = (s16)((c->aw - 5) / 3), i, x, ch, v, k;
  u8 ink = st & W_DIM ? C_FACE_LO : C_INK;
  int have = p->stream && p->out.have;

  for (ch = 0; ch < 2; ch++) {
    k = (s16)(c->ay + 13 * ch);
    w_text(g, &font_label, (s16)(c->x + 1), (s16)(k + 2), ch ? "R" : "L", ink);
    w_vu(g, c->ax, k, c->aw, 11, have ? s3ds_vu(&p->out, ch) : S3DS_FLOOR,
         have ? s3ds_peak(&p->out, ch) : S3DS_FLOOR, c->sect, st);
  }
  for (i = 0; i < 3; i++) {
    v = (s16)((s32)(at[i] - S3DS_FLOOR) * n / (S3DS_TOP - S3DS_FLOOR));
    x = (s16)(c->ax + 3 + 3 * v - font_width(&font_tiny, name[i]) / 2);
    w_text(g, &font_tiny, x, (s16)(c->ay + 27), name[i], ink);
  }
  x = (s16)(c->ax + c->aw - font_width(&font_tiny, "dB"));
  w_text(g, &font_tiny, x, (s16)(c->ay + 27), "dB", ink);
}

// the output's correlation: its name before its bar, its scale under it
static void corr(struct gfx *g, struct panel *p, const struct lay_ctl *c,
                 int st) {
  u8 ink = st & W_DIM ? C_FACE_LO : C_INK;
  s16 mid = (s16)(c->ax + c->aw / 2), y = (s16)(c->ay + c->ah + 2);

  w_text(g, &font_tiny, (s16)(c->x + 1), (s16)(c->ay + 2), c->label, ink);
  w_text(g, &font_tiny, c->ax, y, "-1", ink);
  w_text(g, &font_tiny, (s16)(mid - 1), y, "0", ink);
  w_text(g, &font_tiny, (s16)(c->ax + c->aw - font_width(&font_tiny, "+1")), y,
         "+1", ink);
  w_corr(g, c->ax, c->ay, c->aw, c->ah,
         p->stream && p->out.have ? s3ds_corr(&p->out) : 0, c->sect, st);
}

static void control(struct gfx *g, struct panel *p, int i) {
  const struct lay_ctl *c = &lay_ctls[i];
  int st = state(p, i), on = power_on(p);
  char b[24];
  s16 v = panel_value(p, i), ty = (s16)(c->y + (c->h - 7) / 2);

  switch (c->kind) {
  case LK_FLOW: {
    int hot =
        p->hover >= 0 && p->hover != L_FLOW ? lay_ctls[p->hover].sect : -1;

    w_flow(g, c->x, c->y, c->w, p->reg, hot, p->hover == L_FLOW ? p->part : -1);
    break;
  }
  case LK_CHECK:
    w_check(g, c->ax, c->ay, st | (p->tips ? W_ON : 0));
    font_draw(g, &font_label, (s16)(c->ax + c->aw + 4), (s16)(c->ay + 2),
              c->label, st & W_HOVER ? C_WHITE : C_FACE);
    break;
  case LK_POWER:
    w_power(g, (s16)(c->ax + 7), (s16)(c->ay + 7), 7, st | (on ? W_ON : 0));
    w_text(g, &font_label, (s16)(c->ax + c->aw + 3), ty, on ? "ON" : "BYPASS",
           on ? C_INK : C_BURNT_LO);
    break;
  case LK_TOGGLE:
    w_head(g, (s16)(c->x + 2), ty, c->sect, c->label, st | W_PRINT);
    w_toggle(g, c->ax, c->ay, c->aw, c->ah, c->sect, st | (v ? W_ON : 0));
    break;
  case LK_METER:
    meter(g, p, c, st);
    break;
  case LK_SLIDER:
    if (i == L_LEVEL)
      w_head(g, (s16)(c->x + 2), ty, c->sect, c->label, st | W_PRINT);
    else
      w_text(g, &font_label, (s16)(c->x + 7), ty, c->label,
             st & W_DIM ? C_FACE_LO : C_INK);
    readout(p, i, b, sizeof(b));
    w_lcd(g, c->lx, (s16)(c->y + 1), c->lw, b, st & W_DIM);
    if (i == L_RISE_RATE) {
      ratio(p, b, sizeof(b));
      w_lcd(g, LAY_RATIO_X, (s16)(c->y + 1), LAY_RATIO_W, b, st & W_DIM);
    }
    w_slider(g, c->ax, c->ay, c->aw, v, panel_vmax(i), c->sect, st);
    break;
  case LK_LCD:
    readout(p, i, b, sizeof(b));
    w_lcd(g, c->x, c->y, c->w, b, st & W_DIM);
    break;
  case LK_GRAPH:
    gr_draw(g, c->x, c->y, c->w, c->h, view_of(i), &p->gr, st & W_DIM);
    break;
  case LK_BUTTON:
    w_button(g, c->x, c->y, c->w, c->h, c->label, st);
    break;
  case LK_SCOPE:
    w_scope(g, c->x, c->y, c->w, c->h, p->out.have ? s3ds_phosphor() : 0,
            s3ds_zoom(&p->out), s3ds_mmx(),
            !p->stream     ? "STREAM OFF"
            : !p->out.have ? "NO STREAM"
                           : 0,
            st & W_DIM);
    break;
  case LK_VU:
    vu(g, p, c, st);
    break;
  case LK_CORR:
    corr(g, p, c, st);
    break;
  }
}

// the rule between the limit's levels and its rates, which no control draws
static void decor(struct gfx *g) {
  gfx_fill(g, 6, 293, 228, 1, C_FACE_LO);
  gfx_fill(g, 6, 294, 228, 1, C_FACE_HI);
}

// the help that shows: the hovered block's of the diagram, or the
// control's
static void tip(const struct panel *p, int *sect, const char **label,
                const char **text) {
  const struct lay_ctl *c = &lay_ctls[p->hover];

  if (p->hover == L_FLOW && p->part >= 0 && p->part < WF_PARTS) {
    *sect = lay_flow_tips[p->part].sect;
    *label = lay_flow_tips[p->part].label;
    *text = lay_flow_tips[p->part].help;
    return;
  }
  *sect = c->sect;
  *label = c->label;
  *text = c->help;
}

int panel_help_box(const struct panel *p, s16 *x, s16 *y, s16 *w, s16 *h,
                   s16 *tx, s16 *ty) {
  const struct lay_ctl *c;
  const char *label, *text;
  int sect;
  s16 b, ax, aw, ay, ah;

  if (!p->help || p->hover < 0)
    return 0;
  c = &lay_ctls[p->hover];
  tip(p, &sect, &label, &text);
  // what the tail points at: the control, or under the diagram its block
  ax = c->x;
  aw = c->w;
  if (p->hover == L_FLOW && p->part >= 0) {
    w_flow_box(p->part, &ax, &ay, &aw, &ah);
    ax = (s16)(ax + c->x);
  }
  *w = c->kind == LK_GRAPH || c->kind == LK_FLOW ? BUBBLE_WIDE : BUBBLE_W;
  *h = w_bubble_height(*w, text);
  *x = (s16)(ax + aw / 2 - *w / 2);
  if (*x < 4)
    *x = 4;
  if (*x > LAY_W - 6 - *w)
    *x = (s16)(LAY_W - 6 - *w);
  // under the control, over what comes after it in the flow, or over it
  *tx = (s16)(ax + aw / 2);
  b = (s16)(c->y + c->h);
  if (b + 7 + *h <= LAY_FOOT_Y) {
    *y = (s16)(b + 7);
    *ty = (s16)(b + 1);
  } else {
    *y = (s16)(c->y - *h - 7);
    *ty = (s16)(c->y - 2);
  }
  return 1;
}

static void help(struct gfx *g, const struct panel *p) {
  const char *label, *text;
  int sect;
  s16 x, y, w, h, tx, ty;

  if (!panel_help_box(p, &x, &y, &w, &h, &tx, &ty))
    return;
  tip(p, &sect, &label, &text);
  w_bubble(g, x, y, w, h, tx, ty, sect, label, text);
}

void panel_init(struct panel *p) {
  memset(p, 0, sizeof(*p));
  memcpy(p->reg, panel_defaults, sizeof(p->reg));
  p->hover = p->press = p->focus = p->wheel_ctl = p->part = -1;
  p->tips = 1;
  p->stream = 1;
  s3ds_reset(&p->out);
  memset(p->seen, 0x80, sizeof(p->seen)); // nothing shown yet
  s3da_reset(&p->au);
  gr_reset(&p->gr);
  mark_all(p);
}

void panel_set_tips(struct panel *p, int on) {
  if (p->tips == (on != 0))
    return;
  p->tips = (u8)(on != 0);
  mark_ctl(p, L_TIPS);
}

int panel_tips(const struct panel *p) { return p->tips; }

// the output's parts, all of them, and what they show forgotten
static void mark_out(struct panel *p) {
  int i;

  mark_ctl(p, L_SCOPE);
  mark_ctl(p, L_VU);
  mark_ctl(p, L_CORR);
  mark_ctl(p, L_OUT_PEAK);
  mark_ctl(p, L_WIDTH);
  for (i = 0; i < 7; i++)
    p->seen[i] = -32768;
}

// what a burst changed: the phosphor always, and each meter only where its
// segments or its number changed, so that a slow machine draws little more
// than the goniometer
static void mark_changed(struct panel *p) {
  const struct lay_ctl *v = &lay_ctls[L_VU], *c = &lay_ctls[L_CORR];
  s16 now[7], pk;
  int i;

  for (i = 0; i < 2; i++) {
    now[2 * i] = w_vu_seg(s3ds_vu(&p->out, i), v->aw);
    now[2 * i + 1] = w_vu_seg(s3ds_peak(&p->out, i), v->aw);
  }
  now[4] = w_corr_reach(s3ds_corr(&p->out), c->aw);
  pk = s3ds_peak(&p->out, 0);
  now[5] = pk > s3ds_peak(&p->out, 1) ? pk : s3ds_peak(&p->out, 1);
  now[6] = s3ds_width(&p->out);
  mark_ctl(p, L_SCOPE);
  if (memcmp(now, p->seen, 4 * sizeof(s16)))
    mark_ctl(p, L_VU);
  if (now[4] != p->seen[4])
    mark_ctl(p, L_CORR);
  if (now[5] != p->seen[5])
    mark_ctl(p, L_OUT_PEAK);
  if (now[6] != p->seen[6])
    mark_ctl(p, L_WIDTH);
  memcpy(p->seen, now, sizeof(now));
}

void panel_set_stream(struct panel *p, int on) {
  if (p->stream == (on != 0))
    return;
  p->stream = (u8)(on != 0);
  s3ds_reset(&p->out);
  mark_ctl(p, L_STREAM);
  mark_out(p);
}

int panel_stream(const struct panel *p) { return p->stream; }

int panel_feed(struct panel *p, const u8 *raw, unsigned n, unsigned dt) {
  if (!p->stream)
    return 0;
  s3ds_feed(&p->out, raw, n, dt);
  mark_changed(p);
  return PANEL_REDRAW;
}

// the simulated side's width, 64 with the effect off, and more by the
// model's boost of the side at 52h, so that AUTO steers the simulated chip
// as it would a real one
static s16 sim_width(struct panel *p) {
  s16 db, lo = 64, hi = 512, w;

  if (!power_on(p))
    return 64;
  db = s3da_band(&p->au, p->reg, p->reg[S3DM_R52] & 0x3F);
  while (lo < hi) {
    w = (s16)((lo + hi) / 2);
    if (s3ds_db10((u32)w * (u32)w) - s3ds_db10(64UL * 64) < db)
      lo = (s16)(w + 1);
    else
      hi = w;
  }
  return lo;
}

int panel_sim(struct panel *p, unsigned bursts) {
  static u8 raw[4 * PANEL_SIM_N];
  int r = 0;

  while (bursts--) {
    s3ds_sim(raw, PANEL_SIM_N, &p->sim_t, sim_width(p));
    r |= panel_feed(p, raw, PANEL_SIM_N, PANEL_SIM_MS);
    r |= panel_auto_frame(p, raw, PANEL_SIM_N, 1, PANEL_SIM_MS, p->reg,
                          (u8)(4 * (p->reg[S3DM_R52] & 0x3F)));
  }
  return r;
}

int panel_topic(const struct panel *p) {
  if (p->hover == L_FLOW && p->part >= 0)
    return LAY_TOPIC_BLOCK + p->part;
  return LAY_TOPIC_CTL + (p->hover >= 0 ? p->hover : 0);
}

int panel_set_status(struct panel *p, const char *text) {
  if (!strncmp(p->status, text, sizeof(p->status) - 1))
    return 0;
  strncpy(p->status, text, sizeof(p->status) - 1);
  p->status[sizeof(p->status) - 1] = 0;
  mark_foot(p);
  return PANEL_REDRAW;
}

void panel_set_regs(struct panel *p, const u8 *reg) {
  if (memcmp(p->reg, reg, sizeof(p->reg)) == 0)
    return;
  memcpy(p->reg, reg, sizeof(p->reg));
  mark_all(p);
}

int panel_set_live(struct panel *p, u8 v) {
  if (p->have_live && p->live == v)
    return 0;
  p->live = v;
  p->have_live = 1;
  mark_ctl(p, L_REDUCTION);
  return PANEL_REDRAW;
}

int panel_changed(struct panel *p) {
  int c = p->changed;

  p->changed = 0;
  return c;
}

int panel_dirty(struct panel *p, s16 *x, s16 *y, s16 *w, s16 *h) {
  int i;

  for (i = 0; i < PANEL_DIRTY; i++) {
    s16 *d = p->dirty[i];

    if (d[2] <= d[0] || d[3] <= d[1])
      continue;
    *x = d[0] < 0 ? 0 : d[0];
    *y = d[1] < 0 ? 0 : d[1];
    *w = (s16)((d[2] > LAY_W ? LAY_W : d[2]) - *x);
    *h = (s16)((d[3] > LAY_H ? LAY_H : d[3]) - *y);
    d[0] = d[1] = d[2] = d[3] = 0;
    if (*w > 0 && *h > 0)
      return 1;
  }
  return 0;
}

// works out what every graph needs, and marks only what shows the parts
// worked out: the peak's readouts and marker, the curves, the limit's
// levels and the step; their GR_HAVE_* bits
static int need_model(struct panel *p) {
  int v, did = 0;

  for (v = 0; v < GR_VIEWS; v++)
    did |= gr_need(&p->gr, p->reg, v);
  if (did & GR_HAVE_PEAK) {
    mark_ctl(p, L_PEAK);
    mark_ctl(p, L_GAIN);
    mark_ctl(p, L_DELAY);
  }
  if (did & (GR_HAVE_PEAK | GR_HAVE_FREQ))
    mark_ctl(p, L_GR_FREQ);
  if (did & GR_HAVE_LIMIT)
    mark_ctl(p, L_GR_LIMIT);
  if (did & GR_HAVE_TIME)
    mark_ctl(p, L_GR_TIME);
  return did;
}

int panel_model(struct panel *p) { return need_model(p) ? PANEL_REDRAW : 0; }

// 1 when g's clip lies within control i's cell
static int clip_in(const struct gfx *g, int i) {
  const struct lay_ctl *c = &lay_ctls[i];

  return g->cx0 >= c->x && g->cx1 <= c->x + c->w && g->cy0 >= c->y &&
         g->cy1 <= c->y + c->h;
}

void panel_draw(struct panel *p, struct gfx *g) {
  int i;

  // the goniometer's pane covers its cell and nothing else draws in it but
  // a help bubble, so a clip within it, as each burst's, draws it alone
  if (clip_in(g, L_SCOPE)) {
    control(g, p, L_SCOPE);
    help(g, p);
    return;
  }

  // the model only for a band that shows it, which marks the rest of what
  // shows the parts it worked out, so that none stays behind the registers
  for (i = 0; i < L_COUNT; i++)
    if (shows_model(i) && gfx_meets(g, lay_ctls[i].x, lay_ctls[i].y,
                                    lay_ctls[i].w, lay_ctls[i].h)) {
      need_model(p);
      break;
    }
  ground(g);
  // every card printed but the diagram's, whose wires are a pixel thin
  for (i = 0; i < LAY_CARDS; i++)
    w_card(g, lay_cards[i].x, lay_cards[i].y, lay_cards[i].w, lay_cards[i].h,
           i != 0);
  decor(g);
  foot(g, p);
  for (i = 0; i < L_COUNT; i++)
    control(g, p, i);
  if (p->keys && p->focus >= 0) {
    const struct lay_ctl *c = &lay_ctls[p->focus];

    w_focus(g, c->x, c->y, c->w, c->h);
  }
  help(g, p);
}

// the automatic control's writes into the registers, as an input's would
// be: PANEL_REGS and the like when there were any
static int auto_writes(struct panel *p, const struct s3da_write *w, int n) {
  int i, k, r = 0;

  for (i = 0; i < n; i++) {
    if (p->reg[w[i].reg] == w[i].val)
      continue;
    p->reg[w[i].reg] = w[i].val;
    p->changed = (u8)(p->changed | 1 << w[i].reg);
    r = PANEL_REDRAW | PANEL_REGS | PANEL_MODEL;
    if (w[i].reg == S3DM_R50)
      mark_all(p);
    for (k = 0; k < L_COUNT; k++)
      if (lay_ctls[k].bits && lay_ctls[k].reg == w[i].reg)
        mark_ctl(p, k);
    if (w[i].reg == S3DM_R52)
      mark_ctl(p, L_REDUCTION);
  }
  return r;
}

// TARGET at step (0 to TARGET_STEPS), and the limit's levels with it
static int set_target(struct panel *p, s16 step) {
  struct s3da_write w[S3DA_WRITES];
  s16 t = (s16)(10 * step - 10 * TARGET_STEPS / 2);

  if (t == p->target)
    return 0;
  p->target = t;
  mark_ctl(p, L_TARGET);
  mark_ctl(p, L_AUTO_STATE);
  return PANEL_REDRAW | PANEL_PREFS |
         auto_writes(p, w, s3da_target(&p->au, t, w));
}

// LEVEL while AUTO steers: the ceiling, and 52h under it at once
static int set_ceiling(struct panel *p, s16 v) {
  struct s3da *a = &p->au;
  struct s3da_write w;
  int r = PANEL_REDRAW;

  if (v == a->ceiling)
    return 0;
  a->ceiling = (u8)v;
  a->user[S3DM_R52] = (u8)((a->user[S3DM_R52] & 0xC0) | v);
  if (a->level > v) {
    a->level = v;
    a->acc = 0;
  }
  if (a->pregate > v)
    a->pregate = v;
  else if (a->pregate < -v)
    a->pregate = (s16)-v;
  if ((p->reg[S3DM_R52] & 0x3F) > v) {
    w.reg = S3DM_R52;
    w.val = (u8)((p->reg[S3DM_R52] & 0xC0) | v);
    a->expect[S3DM_R52] = w.val;
    r |= auto_writes(p, &w, 1);
  }
  mark_ctl(p, L_LEVEL);
  return r;
}

// AUTO switched on or off: the control starts from the registers as they
// are, or gives the user's setting back
static int switch_auto(struct panel *p, int on) {
  struct s3da_write w[S3DA_WRITES];
  int r = PANEL_REDRAW | PANEL_PREFS | PANEL_AUTO;

  if (on == p->auto_want)
    return 0;
  p->auto_want = (u8)on;
  if (on && p->chip) {
    p->au.target = p->target;
    r |= auto_writes(p, w, s3da_start(&p->au, p->reg, w));
  } else if (!on) {
    r |= auto_writes(p, w, s3da_stop(&p->au, p->reg, w));
  }
  mark_ctl(p, L_AUTO);
  mark_ctl(p, L_AUTO_STATE);
  mark_ctl(p, L_TARGET);
  mark_ctl(p, L_LEVEL);
  return r;
}

void panel_set_auto(struct panel *p, int on, s16 target) {
  target = (s16)(target < -120 ? -120 : target > 120 ? 120 : target);
  p->auto_want = (u8)(on != 0);
  p->target = (s16)(target / 10 * 10);
  mark_ctl(p, L_AUTO);
  mark_ctl(p, L_AUTO_STATE);
  mark_ctl(p, L_TARGET);
}

int panel_auto(const struct panel *p) { return p->auto_want; }

s16 panel_target(const struct panel *p) { return p->target; }

int panel_auto_frame(struct panel *p, const u8 *raw, unsigned n, int paced,
                     unsigned dt, const u8 *chip, u8 counter) {
  static s16 lr[2 * AUTO_N];
  struct s3da_write w[S3DA_WRITES];
  char t[16];
  int r = 0;

  if (!p->auto_want)
    return 0;
  if (!p->au.on) {
    // the start, and its frame ends: chip doesn't have its writes yet,
    // which the next frame reads back
    p->au.target = p->target;
    r |= auto_writes(p, w, s3da_start(&p->au, chip, w));
    auto_text(p, t, sizeof(t));
    strcpy(p->auto_shown, t);
    mark_ctl(p, L_AUTO_STATE);
    return r | PANEL_REDRAW;
  }
  n &= ~1u;
  if (n > AUTO_N)
    n = AUTO_N;
  // the offsets as the meters took them out last, the card's own before
  s3ds_convert(lr, raw, n, (s16)((p->out.dc[0] + 8) >> 4),
               (s16)((p->out.dc[1] + 8) >> 4));
  r |=
      auto_writes(p, w, s3da_frame(&p->au, lr, n, paced, dt, chip, counter, w));
  auto_text(p, t, sizeof(t));
  if (strcmp(t, p->auto_shown)) {
    strcpy(p->auto_shown, t);
    mark_ctl(p, L_AUTO_STATE);
    r |= PANEL_REDRAW;
  }
  return r;
}

void panel_auto_hidden(struct panel *p, int hidden) {
  p->au.window = hidden ? S3DA_HIDDEN : S3DA_SHOWN;
}

int panel_auto_stop(struct panel *p) {
  struct s3da_write w[S3DA_WRITES];

  return auto_writes(p, w, s3da_stop(&p->au, p->reg, w));
}

s16 panel_value(const struct panel *p, int i) {
  const struct lay_ctl *c = &lay_ctls[i];

  if (i == L_STREAM)
    return p->stream;
  if (i == L_AUTO)
    return p->auto_want;
  if (i == L_TARGET)
    return (s16)((p->target + 10 * TARGET_STEPS / 2) / 10);
  if (i == L_LEVEL && auto_on(p))
    return p->au.ceiling;
  if (!c->bits)
    return 0;
  return (s16)(p->reg[c->reg] >> c->shift & panel_vmax(i));
}

int panel_set_value(struct panel *p, int i, s16 v) {
  const struct lay_ctl *c = &lay_ctls[i];
  u8 mask, n;

  if (i == L_TARGET)
    return set_target(p, (s16)(v < 0              ? 0
                               : v > TARGET_STEPS ? TARGET_STEPS
                                                  : v));
  if (i == L_LEVEL && auto_on(p))
    return set_ceiling(p, (s16)(v < 0 ? 0 : v > 63 ? 63 : v));
  if (!c->bits)
    return 0;
  if (v < 0)
    v = 0;
  if (v > panel_vmax(i))
    v = panel_vmax(i);
  mask = (u8)(panel_vmax(i) << c->shift);
  n = (u8)((p->reg[c->reg] & ~mask) | (v << c->shift & mask));
  if (i == L_EFFECT)
    n |= 0x04; // released from reset whenever it is on or off
  if (n == p->reg[c->reg])
    return 0;
  p->reg[c->reg] = n;
  p->changed = (u8)(p->changed | 1 << c->reg);
  // what shows the register: its row, or all of it for 50h's switches
  if (c->reg == S3DM_R50) {
    mark_all(p);
  } else {
    mark_ctl(p, i);
    if (c->reg == S3DM_R58) {
      mark_ctl(p, L_FALL_RATE);
      mark_ctl(p, L_RISE_RATE);
    }
    if (c->reg == S3DM_R52)
      mark_ctl(p, L_REDUCTION);
  }
  return PANEL_REDRAW | PANEL_REGS | PANEL_MODEL;
}

static void set_hover(struct panel *p, int i) {
  int was = p->hover >= 0 ? lay_ctls[p->hover].sect : -1;

  if (i == p->hover)
    return;
  if (p->help)
    mark_all(p);
  mark_ctl(p, p->hover);
  mark_ctl(p, i);
  // the flow lights the block of the section under the pointer
  if (was != (i >= 0 ? lay_ctls[i].sect : -1) || p->part >= 0)
    mark_ctl(p, L_FLOW);
  p->hover = (s8)i;
  p->part = -1;
  p->rest = 0;
  p->help = 0;
}

// the diagram's block under the pointer at x, y, as it moves over the
// diagram: the block lights, and a help that shows follows it
static int set_part(struct panel *p, s16 x, s16 y) {
  const struct lay_ctl *c = &lay_ctls[L_FLOW];
  int k = w_flow_part((s16)(x - c->x), (s16)(y - c->y));

  if (k == p->part)
    return 0;
  p->part = (s8)k;
  mark_ctl(p, L_FLOW);
  if (p->help)
    mark_all(p);
  else
    p->rest = 0;
  return PANEL_REDRAW;
}

static void set_focus(struct panel *p, int i) {
  if (i == p->focus)
    return;
  mark_ctl(p, p->focus);
  mark_ctl(p, i);
  mark_foot(p);
  p->focus = (s8)i;
}

static int focusable(int i) { return i >= 0 && lay_ctls[i].row >= 0; }

// a click on control i, or its key
static int click(struct panel *p, int i) {
  const struct lay_ctl *c = &lay_ctls[i];

  if (i == L_STREAM) {
    panel_set_stream(p, !p->stream);
    return PANEL_REDRAW | PANEL_STREAM | PANEL_PREFS;
  }
  if (i == L_AUTO)
    return switch_auto(p, !p->auto_want);
  switch (c->kind) {
  case LK_POWER:
  case LK_TOGGLE:
    return panel_set_value(p, i, (s16)!panel_value(p, i));
  case LK_CHECK:
    panel_set_tips(p, !p->tips);
    if (!p->tips && p->help) {
      p->help = 0;
      mark_all(p);
    }
    return PANEL_REDRAW | PANEL_PREFS;
  case LK_BUTTON:
    if (memcmp(p->reg, panel_defaults, sizeof(p->reg)) == 0)
      return 0;
    memcpy(p->reg, panel_defaults, sizeof(p->reg));
    p->changed = (u8)((1 << S3DM_REGS) - 1);
    mark_all(p);
    return PANEL_REDRAW | PANEL_REGS | PANEL_MODEL;
  }
  return 0;
}

// the next control for Tab after i, or before it
static s8 tab(s8 i, int back) {
  int k, n = 0;

  while (lay_tabs[n] >= 0)
    n++;
  for (k = 0; k < n && lay_tabs[k] != i; k++)
    ;
  if (k == n)
    return lay_tabs[back ? n - 1 : 0];
  return lay_tabs[(k + (back ? n - 1 : 1)) % n];
}

// a step of the focused slider, by d
static int step(struct panel *p, s16 d) {
  return panel_set_value(p, p->focus, (s16)(panel_value(p, p->focus) + d));
}

static int key(struct panel *p, const struct uievt *e) {
  int i = p->focus, r = 0, was = p->keys;

  p->keys = 1;
  if (!was && i >= 0) {
    // the ring and the keys show from the first key on
    mark_ctl(p, i);
    mark_foot(p);
    r = PANEL_REDRAW;
  }
  switch (e->key) {
  case UI_K_TAB:
    set_focus(p, tab(p->focus, e->mods & UI_M_SHIFT));
    if (p->help)
      mark_all(p);
    p->help = 0;
    return PANEL_REDRAW;
  case UI_K_F1:
    // the focused control's help, and again the manual there, or at the
    // part whose help came by itself
    if (p->help) {
      p->help = 0;
      mark_all(p);
      return PANEL_REDRAW | PANEL_MANUAL;
    }
    if (i < 0)
      return r;
    p->hover = (s8)i;
    p->help = 1;
    mark_all(p);
    return PANEL_REDRAW;
  case UI_K_ESC:
    // closes the panel, and its help with it
    if (p->help) {
      p->help = 0;
      mark_all(p);
    }
    return PANEL_REDRAW | PANEL_HIDE;
  case UI_K_ENTER:
  case UI_K_SPACE:
    return r | (i >= 0 && !slider(i) ? click(p, i) : 0);
  case UI_K_UP:
  case UI_K_DOWN:
  case UI_K_LEFT:
  case UI_K_RIGHT:
    if (i < 0) {
      set_focus(p, lay_tabs[0]);
      return PANEL_REDRAW;
    }
    // a slider is alone in its row, and takes left and right as steps
    if (slider(i) && (e->key == UI_K_LEFT || e->key == UI_K_RIGHT))
      return r | step(p, (s16)(e->key == UI_K_LEFT ? -1 : 1));
    set_focus(p, lay_next(i, e->key));
    return r | PANEL_REDRAW;
  }
  if (!slider(i))
    return r;
  switch (e->key) {
  case UI_K_PGDN:
    return r | step(p, (s16)(-(panel_vmax(i) / 8 + 1)));
  case UI_K_PGUP:
    return r | step(p, (s16)(panel_vmax(i) / 8 + 1));
  case UI_K_HOME:
    return r | panel_set_value(p, i, 0);
  case UI_K_END:
    return r | panel_set_value(p, i, panel_vmax(i));
  }
  return r;
}

// the wheel's turn on control i: whole notches step it, and the rest waits
// for more of the same turn
static int wheel(struct panel *p, int i, s16 delta) {
  s32 t;
  s16 n;

  if (!slider(i)) {
    p->wheel = 0;
    p->wheel_ctl = -1;
    return 0;
  }
  if (i != p->wheel_ctl) {
    p->wheel = 0;
    p->wheel_ctl = (s8)i;
  }
  t = (s32)p->wheel + delta;
  if (t > WHEEL_MAX)
    t = WHEEL_MAX;
  if (t < -WHEEL_MAX)
    t = -WHEEL_MAX;
  n = (s16)(t / UI_NOTCH);
  p->wheel = (s16)(t - (s32)n * UI_NOTCH);
  if (!n)
    return 0;
  return panel_set_value(p, i, (s16)(panel_value(p, i) + n));
}

int panel_event(struct panel *p, const struct uievt *e) {
  const struct lay_ctl *c;
  int r = 0, i;

  switch (e->type) {
  case UI_MOVE:
    if (p->drag && slider(p->press)) {
      c = &lay_ctls[p->press];
      return panel_set_value(
          p, p->press,
          w_slider_value(c->ax, c->aw, e->x, panel_vmax(p->press)));
    }
    i = lay_hit(e->x, e->y);
    if (i == p->hover)
      return i == L_FLOW ? set_part(p, e->x, e->y) : 0;
    set_hover(p, i);
    if (i == L_FLOW)
      set_part(p, e->x, e->y);
    return PANEL_REDRAW;
  case UI_DOWN:
    i = lay_hit(e->x, e->y);
    set_hover(p, i);
    p->press = (s8)i;
    p->drag = 0;
    if (p->keys) {
      // the mouse hides the ring and the keys again
      p->keys = 0;
      mark_ctl(p, p->focus);
      mark_foot(p);
    }
    if (focusable(i))
      set_focus(p, i);
    mark_ctl(p, i);
    if (slider(i) && lay_in_part(i, e->x, e->y)) {
      c = &lay_ctls[i];
      p->drag = 1;
      r = panel_set_value(p, i,
                          w_slider_value(c->ax, c->aw, e->x, panel_vmax(i)));
    }
    return r | PANEL_REDRAW;
  case UI_UP:
    i = lay_hit(e->x, e->y);
    if (p->press >= 0 && i == p->press && !p->drag &&
        (lay_ctls[i].kind != LK_SLIDER))
      r |= click(p, i);
    mark_ctl(p, p->press);
    p->press = -1;
    p->drag = 0;
    set_hover(p, i);
    return r | PANEL_REDRAW;
  case UI_WHEEL:
    return wheel(p, lay_hit(e->x, e->y), e->delta);
  case UI_CHAR:
    if (!slider(p->focus))
      return 0;
    if (e->ch == '+' || e->ch == '=')
      return step(p, 1);
    if (e->ch == '-')
      return step(p, -1);
    return 0;
  case UI_KEY:
    return key(p, e);
  case UI_LEAVE:
    if (p->hover < 0 && !p->help)
      return 0;
    set_hover(p, -1);
    return PANEL_REDRAW;
  case UI_TICK:
    if (!p->tips || p->hover < 0 || p->help || p->press >= 0)
      return 0;
    p->rest = (u16)(p->rest + e->ms);
    if (p->rest < PANEL_HELP_MS)
      return 0;
    p->help = 1;
    mark_all(p);
    return PANEL_REDRAW;
  }
  return 0;
}
