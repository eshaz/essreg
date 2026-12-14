/*
 * t_s3dui tests the drawing core of ess3d's panel (src/ui) on the host: the

 * * panel drawn in bands of any height, bottom-up as a DIB holds them, or only

 * * in a dirty rectangle, gives the same pixels as drawn whole and touches
 * none
 * outside its clip; every pixel gets a color of the palette; every
 * string the
 * panel draws has its glyphs, every readout fits its place at
 * every value of
 * its register, and every help shows whole within the panel;
 * the palette has
 * at most 64 colors, each one exact in RGB565; each block of
 * the signal-flow
 * diagram has a box of its own, which takes the pointer and
 * shows the block's
 * help; TIPS turns the help that comes by itself on and
 * off, F1's either way;
 * the input moves the controls as
 * it should, the
 * wheel a step a notch, adding up parts of notches; an input
 * reports the
 * registers it set at once, and makes dirty all that its change
 * shows but
 * the graphs, whose model waits for panel_model(); and every arrow
 * key goes
 * to the control that is next to the focused one that way, or stays
 * put.
 *

 * * With "dump STATE FILE" it writes a named state's pixels and palette for
 *
 * tools/uishot.py, with "swatch FILE" the palette's colors, with "list" it
 *
 * names the states, and with "bench" it times a notch of the wheel, the
 *
 * redraw it asks for and the model's work.
 *
 * (c) 2026 Ethan Halsall
 * <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "check.h"
#include "s3dmodel.h"
#include "s3dsim.h"
#include "ui/font.h"
#include "ui/panel.h"
#include "ui/theme.h"
#include "ui/widget.h"

#define W LAY_W
#define H LAY_H
#define CANARY 0xEE

struct state {
  const char *name;
  u8 reg[S3DM_REGS];
  s8 hover;
  u8 help;
  s16 live; // 5Eh, or -1 while unknown
  s8 focus;
  u8 keys;
  const char *status;
  s8 part; // the diagram's block under the pointer, or -1
  u8 tips;
  u8 au; // AUTO on, at a target of 0 dB, for 5 s of the simulated output
};

// clang-format off
static const struct state states[] = {
  {"defaults", {0x0C, 0x3F, 0x8F, 0x95, 0x94, 0x80}, -1, 0, 0xFC, -1, 0,
   "ES1869 at 220h, defaults", -1, 1, 0},
  {"monitor", {0x0E, 0x3F, 0x8F, 0x95, 0x94, 0x80}, -1, 0, 0xFC, L_MONITOR, 0,
   "ES1869 at 220h, monitor", -1, 1, 0},
  {"limit", {0x0D, 0x3F, 0x8F, 0x95, 0x94, 0x80}, L_FALL_LEVEL, 1, 0xB3, -1,
   0, "ES1869 at 220h, limit holding", -1, 1, 0},
  {"idle", {0x0D, 0x3F, 0x8F, 0x95, 0x94, 0x80}, -1, 0, 0xFC, -1, 0,
   "ES1869 at 220h, limit on", -1, 1, 0},
  {"off", {0x04, 0x3F, 0x8F, 0x95, 0x94, 0x80}, -1, 0, 0xFC, -1, 0,
   "ES1869 at 220h, effect off", -1, 1, 0},
  {"focus", {0x0D, 0x30, 0x8F, 0x95, 0x94, 0x80}, -1, 0, 0xC0, L_LEVEL, 1,
   "ES1869 at 220h", -1, 1, 0},
  {"slow", {0x0F, 0x20, 0x00, 0xFF, 0xFF, 0x00}, L_FALL_RATE, 1, -1,
   L_FALL_RATE, 1, "", -1, 1, 0},
  {"block", {0x0D, 0x3F, 0x8F, 0x95, 0x94, 0x80}, L_FLOW, 1, 0xB3, -1, 0,
   "ES1869 at 220h, the limit's help", WF_LIMIT, 1, 0},
  {"notips", {0x0E, 0x3F, 0x8F, 0x95, 0x94, 0x80}, L_FLOW, 0, 0xFC, -1, 0,
   "ES1869 at 220h, no tips", WF_MONITOR, 0, 0},
  {"auto", {0x0C, 0x3F, 0x8F, 0x95, 0x94, 0x80}, -1, 0, -1, -1, 0,
   "ES1869 at 220h, AUTO", -1, 1, 1}};
// clang-format on

#define STATES (int)(sizeof(states) / sizeof(states[0]))

static u8 whole[W * H], other[W * H], third[W * H], band[W * 64];

static void setup(struct panel *p, const struct state *s) {
  panel_init(p);
  panel_set_regs(p, s->reg);
  p->chip = s->status[0] != 0;
  p->hover = s->hover;
  p->help = s->help;
  if (s->live >= 0)
    panel_set_live(p, (u8)s->live);
  p->focus = s->focus;
  p->keys = s->keys;
  strcpy(p->status, s->status);
  p->part = s->part;
  panel_set_tips(p, s->tips);
  if (s->au)
    panel_set_auto(p, 1, 0);
  // the output as a shot shows it, its phosphor lit
  panel_sim(p, s->au ? 100 : 12);
}

// the panel in bands of rows, top-down into buf, or bottom-up through a
// band of its own, as a DIB section holds them
static void draw(struct panel *p, u8 *buf, int rows, int flip) {
  struct gfx g;
  int y, h, r;

  for (y = 0; y < H; y += rows) {
    h = H - y < rows ? H - y : rows;
    if (!flip) {
      gfx_band(&g, buf + (long)y * W, W, 0, (s16)y, W, (s16)h);
      panel_draw(p, &g);
      continue;
    }
    memset(band, CANARY, sizeof(band));
    gfx_band(&g, band + (long)(h - 1) * W, -W, 0, (s16)y, W, (s16)h);
    panel_draw(p, &g);
    for (r = 0; r < h; r++)
      memcpy(buf + (long)(y + r) * W, band + (long)(h - 1 - r) * W, W);
  }
}

// the panel drawn into buf within x, y, w, h only
static void draw_rect(struct panel *p, u8 *buf, s16 x, s16 y, s16 w, s16 h) {
  struct gfx g;

  gfx_band(&g, buf, W, 0, 0, W, H);
  gfx_clip(&g, x, y, w, h);
  panel_draw(p, &g);
}

static int same(const u8 *a, const u8 *b) {
  return memcmp(a, b, (size_t)W * H) == 0;
}

static void test_bands(void) {
  static const int rows[] = {1, 7, 64, 13};
  struct panel p;
  int s, k, n;

  for (s = 0; s < STATES; s++) {
    setup(&p, &states[s]);
    memset(whole, CANARY, sizeof(whole));
    draw(&p, whole, H, 0);
    // every pixel drawn, in a color of the palette
    for (k = n = 0; k < W * H; k++)
      n += whole[k] >= C_COUNT;
    CHECK_EQ(n, 0);
    for (k = 0; k < 4; k++) {
      memset(other, CANARY, sizeof(other));
      draw(&p, other, rows[k], k == 3);
      if (!same(whole, other))
        printf("%s in bands of %d differs\n", states[s].name, rows[k]);
      CHECK(same(whole, other));
    }
  }
}

// a dirty rectangle: the same pixels in it, and none drawn outside it
static void test_clip(void) {
  struct panel p;
  struct gfx g;
  int s, k, x, y, cx, cy, cw, ch, bad;

  srand(7);
  for (s = 0; s < STATES; s++) {
    setup(&p, &states[s]);
    draw(&p, whole, H, 0);
    for (k = 0; k < 40; k++) {
      cx = rand() % W;
      cy = rand() % H;
      cw = 1 + rand() % (W - cx);
      ch = 1 + rand() % (H - cy) % 120;
      memset(other, CANARY, sizeof(other));
      gfx_band(&g, other, W, 0, 0, W, H);
      gfx_clip(&g, (s16)cx, (s16)cy, (s16)cw, (s16)ch);
      panel_draw(&p, &g);
      bad = 0;
      for (y = 0; y < H; y++)
        for (x = 0; x < W; x++) {
          int in = x >= cx && x < cx + cw && y >= cy && y < cy + ch;
          u8 v = other[y * W + x];

          bad += in ? v != whole[y * W + x] : v != CANARY;
        }
      CHECK_EQ(bad, 0);
    }
  }
}

static int fits(const struct font *f, const char *s) {
  for (; *s; s++)
    if (!font_has(f, *s))
      return 0;
  return 1;
}

static void test_glyphs(void) {
  struct panel p;
  int i, k, s, v, n;
  char b[24];
  u8 reg[S3DM_REGS];

  for (i = 0; i < L_COUNT; i++) {
    CHECK(fits(&font_label, lay_ctls[i].label));
    CHECK(fits(&font_small, lay_ctls[i].help));
  }
  for (i = 0; i < WF_PARTS; i++) {
    CHECK(fits(&font_label, lay_flow_tips[i].label));
    CHECK(fits(&font_small, lay_flow_tips[i].help));
  }
  // every string drawn, with each help shown
  font_missing = 0;
  for (s = 0; s < STATES; s++)
    for (i = -1; i < L_COUNT; i++) {
      setup(&p, &states[s]);
      p.hover = (s8)i;
      p.help = 1;
      draw(&p, whole, H, 0);
    }
  for (s = 0; s < STATES; s++)
    for (i = 0; i < WF_PARTS; i++) {
      setup(&p, &states[s]);
      p.hover = L_FLOW;
      p.part = (s8)i;
      p.help = 1;
      draw(&p, whole, H, 0);
    }
  CHECK_EQ(font_missing, 0);
  // every readout at every value of its register fits its place
  n = 0;
  for (i = 0; i < L_COUNT; i++) {
    const struct lay_ctl *c = &lay_ctls[i];

    if (c->text < 0)
      continue;
    for (v = 0; v < 256; v++) {
      memcpy(reg, panel_defaults, sizeof(reg));
      reg[c->reg] = (u8)v;
      s3dm_text(c->text, reg, b, sizeof(b));
      k = w_lcd_width(b);
      if (k <= 0 || k > c->lw) {
        if (n++ < 5)
          printf("readout of %s at %02X: [%s] needs %d of %d\n", c->label, v, b,
                 k, c->lw);
      }
    }
  }
  CHECK_EQ(n, 0);
  // RISE RATE's ratio, 1:1 to 1:16, in its 7-segment cells with the colon,
  // with no cell to spare: a cell is 7 pixels on
  for (n = 0, v = 1; v <= 16; v++) {
    sprintf(b, "1:%d", v);
    k = w_lcd_width(b);
    CHECK(k > 0);
    if (k > n)
      n = k;
  }
  CHECK(n <= LAY_RATIO_W && n + 7 > LAY_RATIO_W);
}

// every help shows whole within the panel, above the status strip, the
// graphs' and the flow's as wide as the panel
static void test_help(void) {
  struct panel p;
  s16 x, y, w, h, tx, ty;
  int i;

  for (i = 0; i < L_COUNT; i++) {
    setup(&p, &states[0]);
    p.hover = (s8)i;
    p.help = 1;
    CHECK(panel_help_box(&p, &x, &y, &w, &h, &tx, &ty));
    CHECK(x >= 0 && x + w <= W);
    CHECK(y >= 0 && y + h <= LAY_FOOT_Y);
    if (lay_ctls[i].kind == LK_GRAPH || lay_ctls[i].kind == LK_FLOW)
      CHECK(w > 200);
  }
  // each block's help, its tail under the block
  for (i = 0; i < WF_PARTS; i++) {
    s16 bx, by, bw, bh;

    setup(&p, &states[0]);
    p.hover = L_FLOW;
    p.part = (s8)i;
    p.help = 1;
    CHECK(panel_help_box(&p, &x, &y, &w, &h, &tx, &ty));
    CHECK(x >= 0 && x + w <= W);
    CHECK(y >= 0 && y + h <= LAY_FOOT_Y);
    w_flow_box(i, &bx, &by, &bw, &bh);
    bx = (s16)(bx + lay_ctls[L_FLOW].x);
    CHECK(tx >= bx && tx < bx + bw);
    CHECK_EQ(ty, lay_ctls[L_FLOW].y + lay_ctls[L_FLOW].h + 1);
  }
  setup(&p, &states[0]);
  p.hover = -1;
  p.help = 1;
  CHECK(!panel_help_box(&p, &x, &y, &w, &h, &tx, &ty));
}

// the diagram's blocks: each box within the diagram, and its middle takes
// the pointer for its own block
static void test_flow(void) {
  s16 bx, by, bw, bh;
  int i;

  for (i = 0; i < WF_PARTS; i++) {
    w_flow_box(i, &bx, &by, &bw, &bh);
    CHECK(bx >= 0 && by >= 0 && bw > 0 && bh > 0);
    CHECK(bx + bw <= lay_ctls[L_FLOW].w && by + bh <= W_FLOW_H);
    CHECK_EQ(w_flow_part((s16)(bx + bw / 2), (s16)(by + bh / 2)), i);
  }
  CHECK_EQ(lay_ctls[L_FLOW].h, W_FLOW_H);
  CHECK_EQ(w_flow_part(-1, 0), -1);
  CHECK_EQ(w_flow_part(0, W_FLOW_H), -1);
}

static void test_palette(void) {
  u8 r, g, b, r2, g2, b2;
  int i, k;

  CHECK(C_COUNT <= 64);
  for (i = 0; i < C_COUNT; i++) {
    u16 v = theme_565((u8)i);

    theme_rgb((u8)i, &r, &g, &b);
    // the 8-bit values are the 565 ones with their top bits repeated
    CHECK_EQ(r, (v >> 11) << 3 | (v >> 11) >> 2);
    CHECK_EQ(g, (v >> 5 & 63) << 2 | (v >> 5 & 63) >> 4);
    CHECK_EQ(b, (v & 31) << 3 | (v & 31) >> 2);
    for (k = 0; k < i; k++) {
      theme_rgb((u8)k, &r2, &g2, &b2);
      CHECK(r != r2 || g != g2 || b != b2);
    }
  }
}

static struct uievt ev(u8 type, s16 x, s16 y) {
  struct uievt e;

  memset(&e, 0, sizeof(e));
  e.type = type;
  e.x = x;
  e.y = y;
  return e;
}

static struct uievt keyev(u8 key) {
  struct uievt e = ev(UI_KEY, 0, 0);

  e.key = key;
  return e;
}

static int at(struct panel *p, u8 type, int i, s16 dx) {
  const struct lay_ctl *c = &lay_ctls[i];
  struct uievt e =
      ev(type, (s16)(c->ax + c->aw / 2 + dx), (s16)(c->ay + c->ah / 2));

  return panel_event(p, &e);
}

static int click(struct panel *p, int i, s16 dx) {
  return at(p, UI_DOWN, i, dx) | at(p, UI_UP, i, dx);
}

static int wheel_on(struct panel *p, int i, s16 delta) {
  const struct lay_ctl *c = &lay_ctls[i];
  struct uievt e = ev(UI_WHEEL, (s16)(c->x + c->w / 2), (s16)(c->y + c->h / 2));

  e.delta = delta;
  return panel_event(p, &e);
}

// a slider's cap at v of vmax, its middle, as widget.c places it
static s16 cap_mid(int i, s16 v) {
  const struct lay_ctl *c = &lay_ctls[i];
  s16 vmax = panel_vmax(i), travel = (s16)(c->aw - 8);

  return (s16)(c->ax + ((long)travel * v * 2 + vmax) / (2 * vmax) + 4);
}

static void test_input(void) {
  struct panel p;
  struct uievt e;
  int r, v, i;
  const struct lay_ctl *c;

  panel_init(&p);
  // power off and on, released from reset either way
  r = click(&p, L_EFFECT, 0);
  CHECK(r & PANEL_REGS);
  CHECK_EQ(panel_changed(&p), 1 << S3DM_R50);
  CHECK_EQ(panel_changed(&p), 0);
  CHECK_EQ(p.reg[S3DM_R50], 0x04);
  click(&p, L_EFFECT, 0);
  CHECK_EQ(p.reg[S3DM_R50], 0x0C);
  // the monitor turns on and off
  click(&p, L_MONITOR, 0);
  CHECK_EQ(p.reg[S3DM_R50], 0x0E);
  click(&p, L_MONITOR, 0);
  CHECK_EQ(p.reg[S3DM_R50], 0x0C);
  click(&p, L_LIMIT, 0);
  CHECK_EQ(p.reg[S3DM_R50], 0x0D);
  panel_changed(&p);
  // the pointer on a slider's cap at each value gives a value with its cap
  // there, the same where the track has a pixel for each value
  for (i = 0; i < L_COUNT; i++) {
    s16 vmax, got;

    c = &lay_ctls[i];
    if (c->kind != LK_SLIDER)
      continue;
    vmax = panel_vmax(i);
    for (v = 0; v <= vmax; v++) {
      got = w_slider_value(c->ax, c->aw, cap_mid(i, (s16)v), vmax);
      CHECK_EQ(cap_mid(i, got), cap_mid(i, (s16)v));
      if (vmax < c->aw - 8)
        CHECK_EQ(got, v);
    }
  }
  // a press on the track sets the value there, and a drag follows
  c = &lay_ctls[L_FALL_RATE];
  e = ev(UI_DOWN, (s16)(c->ax + 1), (s16)(c->ay + 8));
  r = panel_event(&p, &e);
  CHECK(r & PANEL_REGS);
  CHECK_EQ(p.reg[S3DM_R58], 0x90);
  e = ev(UI_MOVE, (s16)(c->ax + c->aw + 20), (s16)(c->ay - 30));
  panel_event(&p, &e);
  CHECK_EQ(p.reg[S3DM_R58], 0x9F);
  e.type = UI_UP;
  panel_event(&p, &e);
  CHECK_EQ(p.drag, 0);
  // a press beside the track only takes the focus
  c = &lay_ctls[L_FIXED_LEVEL];
  e = ev(UI_DOWN, (s16)(c->x + 10), (s16)(c->y + 8));
  CHECK_EQ(panel_event(&p, &e) & PANEL_REGS, 0);
  CHECK_EQ(p.focus, L_FIXED_LEVEL);
  e.type = UI_UP;
  CHECK_EQ(panel_event(&p, &e) & PANEL_REGS, 0);
  panel_changed(&p);
  // the help shows once the pointer rests
  at(&p, UI_MOVE, L_FIXED_LEVEL, 0);
  CHECK_EQ(p.hover, L_FIXED_LEVEL);
  e = ev(UI_TICK, 0, 0);
  e.ms = 400;
  CHECK_EQ(panel_event(&p, &e), 0);
  CHECK(panel_event(&p, &e) & PANEL_REDRAW);
  CHECK_EQ(p.help, 1);
  e = ev(UI_LEAVE, 0, 0);
  panel_event(&p, &e);
  CHECK_EQ(p.help, 0);
  CHECK_EQ(p.hover, -1);
  // a block of the diagram takes the pointer, and its help follows it
  {
    const struct lay_ctl *f = &lay_ctls[L_FLOW];
    s16 bx, by, bw, bh;

    w_flow_box(WF_BANDPASS, &bx, &by, &bw, &bh);
    e = ev(UI_MOVE, (s16)(f->x + bx + bw / 2), (s16)(f->y + by + bh / 2));
    CHECK(panel_event(&p, &e) & PANEL_REDRAW);
    CHECK_EQ(p.hover, L_FLOW);
    CHECK_EQ(p.part, WF_BANDPASS);
    e = ev(UI_TICK, 0, 0);
    e.ms = PANEL_HELP_MS;
    panel_event(&p, &e);
    CHECK_EQ(p.help, 1);
    w_flow_box(WF_LIMIT, &bx, &by, &bw, &bh);
    e = ev(UI_MOVE, (s16)(f->x + bx + bw / 2), (s16)(f->y + by + bh / 2));
    CHECK(panel_event(&p, &e) & PANEL_REDRAW);
    CHECK_EQ(p.part, WF_LIMIT);
    CHECK_EQ(p.help, 1);
    // F1 over a block's help: the manual at its topic
    CHECK_EQ(panel_topic(&p), LAY_TOPIC_BLOCK + WF_LIMIT);
    {
      struct uievt k = keyev(UI_K_F1);

      CHECK(panel_event(&p, &k) & PANEL_MANUAL);
      CHECK_EQ(p.help, 0);
      CHECK_EQ(panel_topic(&p), LAY_TOPIC_BLOCK + WF_LIMIT);
    }
    // between the blocks, the diagram's own help
    e = ev(UI_MOVE, (s16)(f->x + 180), (s16)(f->y + 20));
    panel_event(&p, &e);
    CHECK_EQ(p.part, -1);
    CHECK_EQ(p.hover, L_FLOW);
    e = ev(UI_LEAVE, 0, 0);
    panel_event(&p, &e);
    CHECK_EQ(p.part, -1);
    CHECK_EQ(p.help, 0);
  }
  // TIPS off: no help comes by itself, and F1 still shows it
  CHECK(panel_tips(&p));
  r = click(&p, L_TIPS, 0);
  CHECK(r & PANEL_PREFS);
  CHECK_EQ(r & PANEL_REGS, 0);
  CHECK_EQ(panel_tips(&p), 0);
  at(&p, UI_MOVE, L_FIXED_LEVEL, 0);
  e = ev(UI_TICK, 0, 0);
  e.ms = 2 * PANEL_HELP_MS;
  CHECK_EQ(panel_event(&p, &e), 0);
  CHECK_EQ(p.help, 0);
  p.focus = L_FIXED_LEVEL;
  e = keyev(UI_K_F1);
  CHECK_EQ(panel_event(&p, &e) & PANEL_MANUAL, 0);
  CHECK_EQ(p.help, 1);
  // and F1 again hides it and asks for the manual at its topic
  CHECK(panel_event(&p, &e) & PANEL_MANUAL);
  CHECK_EQ(p.help, 0);
  CHECK_EQ(panel_topic(&p), LAY_TOPIC_CTL + L_FIXED_LEVEL);
  CHECK(click(&p, L_TIPS, 0) & PANEL_PREFS);
  CHECK_EQ(panel_tips(&p), 1);
  // Space ticks it from the keyboard too
  p.focus = L_TIPS;
  e = keyev(UI_K_SPACE);
  CHECK(panel_event(&p, &e) & PANEL_PREFS);
  CHECK_EQ(panel_tips(&p), 0);
  panel_set_tips(&p, 1);
  e = ev(UI_LEAVE, 0, 0);
  panel_event(&p, &e);
  // Tab goes round every control
  e = keyev(UI_K_TAB);
  p.focus = -1;
  for (i = 0; lay_tabs[i] >= 0; i++) {
    panel_event(&p, &e);
    CHECK_EQ(p.focus, lay_tabs[i]);
  }
  panel_event(&p, &e);
  CHECK_EQ(p.focus, lay_tabs[0]);
  // the keys step the focused slider
  p.focus = L_FIXED_LEVEL;
  e = keyev(UI_K_HOME);
  panel_event(&p, &e);
  CHECK_EQ(p.reg[S3DM_R5A], 0);
  e.key = UI_K_PGUP;
  panel_event(&p, &e);
  CHECK_EQ(p.reg[S3DM_R5A], 32);
  e.key = UI_K_LEFT;
  panel_event(&p, &e);
  CHECK_EQ(p.reg[S3DM_R5A], 31);
  e.key = UI_K_RIGHT;
  CHECK(panel_event(&p, &e) & PANEL_REGS);
  CHECK_EQ(p.reg[S3DM_R5A], 32);
  CHECK_EQ(panel_changed(&p), 1 << S3DM_R5A);
  e.key = UI_K_END;
  panel_event(&p, &e);
  CHECK_EQ(p.reg[S3DM_R5A], 255);
  e = ev(UI_CHAR, 0, 0);
  e.ch = '+';
  CHECK_EQ(panel_event(&p, &e), 0);
  e.ch = '-';
  panel_event(&p, &e);
  CHECK_EQ(p.reg[S3DM_R5A], 254);
  // Space presses the focused button, and a slider ignores it
  e = keyev(UI_K_SPACE);
  CHECK_EQ(panel_event(&p, &e) & PANEL_REGS, 0);
  p.focus = L_MONITOR;
  panel_event(&p, &e);
  CHECK_EQ(p.reg[S3DM_R50] & 2, 2);
  panel_event(&p, &e);
  CHECK_EQ(p.reg[S3DM_R50] & 2, 0);
  // the defaults, and Esc, which closes the panel and its help
  panel_changed(&p);
  CHECK(click(&p, L_DEFAULTS, 0) & PANEL_REGS);
  CHECK(memcmp(p.reg, panel_defaults, S3DM_REGS) == 0);
  CHECK_EQ(panel_changed(&p), (1 << S3DM_REGS) - 1);
  p.help = 1;
  e = keyev(UI_K_ESC);
  CHECK(panel_event(&p, &e) & PANEL_HIDE);
  CHECK_EQ(p.help, 0);
  CHECK(panel_event(&p, &e) & PANEL_HIDE);
}

// the wheel: a notch is a step of one register, reported at once; parts
// of notches add up; nothing changes, nothing is reported
static void test_wheel(void) {
  struct panel p;
  int r, i, n;

  panel_init(&p);
  r = wheel_on(&p, L_LEVEL, -UI_NOTCH);
  CHECK_EQ(r, PANEL_REDRAW | PANEL_REGS | PANEL_MODEL);
  CHECK_EQ(p.reg[S3DM_R52], 0x3E);
  CHECK_EQ(panel_changed(&p), 1 << S3DM_R52);
  CHECK(memcmp(p.reg + 2, panel_defaults + 2, S3DM_REGS - 2) == 0);
  CHECK_EQ(p.reg[S3DM_R50], panel_defaults[0]);
  // at the top a notch up changes nothing and reports nothing
  wheel_on(&p, L_LEVEL, UI_NOTCH);
  panel_changed(&p);
  CHECK_EQ(wheel_on(&p, L_LEVEL, UI_NOTCH), 0);
  CHECK_EQ(panel_changed(&p), 0);
  // a third of a notch three times is one step
  CHECK_EQ(wheel_on(&p, L_FALL_LEVEL, -40), 0);
  CHECK_EQ(wheel_on(&p, L_FALL_LEVEL, -40), 0);
  CHECK_EQ(p.reg[S3DM_R56], 0x95);
  CHECK(wheel_on(&p, L_FALL_LEVEL, -40) & PANEL_REGS);
  CHECK_EQ(p.reg[S3DM_R56], 0x94);
  CHECK_EQ(panel_changed(&p), 1 << S3DM_R56);
  // a smooth wheel's small parts make even steps, none lost
  for (i = n = 0; i < 64; i++)
    n += (wheel_on(&p, L_FALL_LEVEL, 15) & PANEL_REGS) != 0;
  CHECK_EQ(n, 8);
  CHECK_EQ(p.reg[S3DM_R56], 0x9C);
  // what is left over stays with its slider
  wheel_on(&p, L_FALL_LEVEL, 60);
  CHECK_EQ(wheel_on(&p, L_RISE_LEVEL, 60), 0);
  CHECK_EQ(p.reg[S3DM_R54], 0x8F);
  // two notches at once are two steps; off a slider the wheel does nothing
  wheel_on(&p, L_RISE_LEVEL, 2 * UI_NOTCH);
  CHECK_EQ(p.reg[S3DM_R54], 0x91);
  CHECK_EQ(wheel_on(&p, L_EFFECT, UI_NOTCH), 0);
  CHECK_EQ(wheel_on(&p, L_GR_FREQ, UI_NOTCH), 0);
}

// the control that is next to i the way of key, by where they are
static int neighbor(int i, int key) {
  const struct lay_ctl *a = &lay_ctls[i], *b;
  int k, best = i;
  long bd = 0, d, md;

  for (k = 0; k < L_COUNT; k++) {
    b = &lay_ctls[k];
    if (k == i || b->row < 0)
      continue;
    md = labs((long)(2 * b->x + b->w) - (2 * a->x + a->w));
    switch (key) {
    case UI_K_UP:
      if (b->y + b->h > a->y)
        continue;
      d = (long)(a->y - b->y - b->h) * 1000 + md;
      break;
    case UI_K_DOWN:
      if (b->y < a->y + a->h)
        continue;
      d = (long)(b->y - a->y - a->h) * 1000 + md;
      break;
    case UI_K_LEFT:
      if (b->x + b->w > a->x || b->y >= a->y + a->h || b->y + b->h <= a->y)
        continue;
      d = a->x - b->x - b->w;
      break;
    default:
      if (b->x < a->x + a->w || b->y >= a->y + a->h || b->y + b->h <= a->y)
        continue;
      d = b->x - a->x - a->w;
      break;
    }
    if (best == i || d < bd) {
      best = k;
      bd = d;
    }
  }
  return best;
}

static void test_arrows(void) {
  static const u8 keys[] = {UI_K_UP, UI_K_DOWN, UI_K_LEFT, UI_K_RIGHT};
  struct panel p;
  struct uievt e;
  int i, k, j, v, want;

  for (i = 0; i < L_COUNT; i++) {
    if (lay_ctls[i].row < 0)
      continue;
    for (k = 0; k < 4; k++) {
      panel_init(&p);
      p.focus = (s8)i;
      p.keys = 1;
      p.reg[S3DM_R5A] = 0x40;
      v = panel_value(&p, i);
      e = keyev(keys[k]);
      panel_event(&p, &e);
      j = p.focus;
      want = neighbor(i, keys[k]);
      if (lay_ctls[i].kind == LK_SLIDER &&
          (keys[k] == UI_K_LEFT || keys[k] == UI_K_RIGHT)) {
        // alone in its row, the slider takes the key as a step
        CHECK_EQ(want, i);
        CHECK_EQ(j, i);
        CHECK_EQ(panel_value(&p, i), keys[k] == UI_K_LEFT ? (v ? v - 1 : 0)
                                     : v == panel_vmax(i) ? v
                                                          : v + 1);
        continue;
      }
      if (j != want)
        printf("arrow %d from %s goes to %s, not %s\n", keys[k],
               lay_ctls[i].label, lay_ctls[j].label, lay_ctls[want].label);
      CHECK_EQ(j, want);
    }
  }
  // the first arrow with nothing focused takes the first control
  panel_init(&p);
  e = keyev(UI_K_DOWN);
  panel_event(&p, &e);
  CHECK_EQ(p.focus, lay_tabs[0]);
}

// the live gain: the reduction under 52h's full gain, and the light only
// while the limit is on
static void test_live(void) {
  struct panel p;
  s16 x, y, w, h;

  panel_init(&p);
  CHECK_EQ(panel_reduction(&p), 0);
  CHECK_EQ(panel_set_live(&p, 0xFC), PANEL_REDRAW);
  CHECK_EQ(panel_set_live(&p, 0xFC), 0);
  CHECK_EQ(panel_reduction(&p), 0);
  CHECK_EQ(panel_active(&p), 0);
  while (panel_dirty(&p, &x, &y, &w, &h))
    ;
  panel_set_live(&p, 0xB3);
  // only the meter's row is dirty
  CHECK(panel_dirty(&p, &x, &y, &w, &h));
  CHECK_EQ(y, lay_ctls[L_REDUCTION].y);
  CHECK_EQ(h, lay_ctls[L_REDUCTION].h);
  CHECK_EQ(panel_reduction(&p), 73);
  CHECK_EQ(panel_active(&p), 0);
  p.reg[S3DM_R50] = 0x0D;
  CHECK_EQ(panel_active(&p), 1);
  // a lower level's full gain: 4 times 52h
  p.reg[S3DM_R52] = 0x20;
  CHECK_EQ(panel_reduction(&p), 0);
  CHECK_EQ(panel_active(&p), 0);
  // a new status makes only the status strip dirty, and the same one
  // nothing
  while (panel_dirty(&p, &x, &y, &w, &h))
    ;
  CHECK_EQ(panel_set_status(&p, "Replaced"), PANEL_REDRAW);
  CHECK(panel_dirty(&p, &x, &y, &w, &h));
  CHECK_EQ(y, LAY_FOOT_Y);
  CHECK_EQ(h, LAY_H - LAY_FOOT_Y);
  CHECK_EQ(panel_set_status(&p, "Replaced"), 0);
  CHECK_EQ(strcmp(p.status, "Replaced"), 0);
}

// what act does to p: the dirty area drawn over p's old pixels must give
// its new ones but in the model's graphs and readouts, which panel_model()
// then makes dirty, and the model mustn't be worked out before that unless
// the dirty area holds some of them
static int (*act)(struct panel *);

// 1 when x, y, w, h meets a control that shows the model: a graph or the
// peak's readouts
static int meets_model(int x, int y, int w, int h) {
  int i;

  for (i = 0; i < L_COUNT; i++) {
    const struct lay_ctl *c = &lay_ctls[i];

    if ((c->kind == LK_GRAPH || i == L_PEAK || i == L_GAIN || i == L_DELAY) &&
        x < c->x + c->w && x + w > c->x && y < c->y + c->h && y + h > c->y)
      return 1;
  }
  return 0;
}

static int dirty_ok(struct panel *p, const char *what) {
  struct panel q;
  s16 x, y, w, h;
  int k, bad = 0, xx, yy, r, in;

  draw(p, whole, H, 0);
  while (panel_dirty(p, &x, &y, &w, &h))
    ;
  r = act(p);
  q = *p;
  draw(&q, third, H, 0);
  memcpy(other, whole, sizeof(other));
  in = 0;
  while (panel_dirty(p, &x, &y, &w, &h)) {
    in |= meets_model(x, y, w, h);
    draw_rect(p, other, x, y, w, h);
  }
  // a step left the model alone
  if (!in && (r & PANEL_MODEL) && !memcmp(p->gr.reg, p->reg, S3DM_REGS))
    bad++;
  for (k = 0; k < W * H; k++) {
    xx = k % W;
    yy = k / W;
    if (meets_model(xx, yy, 1, 1))
      continue;
    bad += other[k] != third[k];
  }
  if (panel_model(p) & PANEL_REDRAW)
    while (panel_dirty(p, &x, &y, &w, &h))
      draw_rect(p, other, x, y, w, h);
  bad += !same(other, third);
  if (bad)
    printf("%s: %d pixels not redrawn\n", what, bad);
  return bad;
}

static int a_notch(struct panel *p) { return wheel_on(p, L_LEVEL, -UI_NOTCH); }
static int a_fall(struct panel *p) {
  return wheel_on(p, L_FALL_RATE, UI_NOTCH);
}
// a band of the peak's readouts drawn before panel_model(), which works the
// model out there: the graphs that changed must follow
static int a_fall_peak(struct panel *p) {
  const struct lay_ctl *c = &lay_ctls[L_PEAK];
  int r = wheel_on(p, L_FALL_RATE, UI_NOTCH);

  panel_mark(p, c->x, c->y, c->w, c->h);
  return r;
}
static int a_fixed(struct panel *p) {
  return wheel_on(p, L_FIXED_LEVEL, -UI_NOTCH);
}
static int a_power(struct panel *p) { return click(p, L_EFFECT, 0); }
static int a_live(struct panel *p) { return panel_set_live(p, 0x90); }
static int a_hover(struct panel *p) { return at(p, UI_MOVE, L_RISE_LEVEL, 0); }
static int a_monitor(struct panel *p) { return click(p, L_MONITOR, 0); }
static int a_tips(struct panel *p) { return click(p, L_TIPS, 0); }
static int a_block(struct panel *p) {
  const struct lay_ctl *f = &lay_ctls[L_FLOW];
  s16 bx, by, bw, bh;
  struct uievt e;

  w_flow_box(WF_LEVEL, &bx, &by, &bw, &bh);
  e = ev(UI_MOVE, (s16)(f->x + bx + bw / 2), (s16)(f->y + by + bh / 2));
  return panel_event(p, &e);
}
static int a_down(struct panel *p) {
  struct uievt e = keyev(UI_K_DOWN);

  return panel_event(p, &e);
}
static int a_right(struct panel *p) {
  struct uievt e = keyev(UI_K_RIGHT);

  return panel_event(p, &e);
}

static void test_dirty(void) {
  static const struct {
    int (*act)(struct panel *);
    const char *what;
  } acts[] = {{a_notch, "a notch of LEVEL"},
              {a_fall, "a notch of FALL RATE"},
              {a_fall_peak, "FALL RATE, then the peak's readouts drawn"},
              {a_fixed, "a notch of FIXED LEVEL"},
              {a_power, "the power"},
              {a_live, "the live gain"},
              {a_hover, "the pointer"},
              {a_monitor, "the monitor"},
              {a_down, "an arrow down"},
              {a_right, "an arrow right"},
              {a_tips, "TIPS"},
              {a_block, "the pointer on a block"}};
  struct panel p;
  int s, k;

  for (s = 0; s < STATES; s++)
    for (k = 0; k < (int)(sizeof(acts) / sizeof(acts[0])); k++) {
      setup(&p, &states[s]);
      p.help = 0;
      act = acts[k].act;
      CHECK_EQ(dirty_ok(&p, acts[k].what), 0);
    }
}

// the readouts that show no model, the output's, AUTO's and RELEASE, drawn
// before panel_model() as a stream's frame comes in a drag: the model waits
// for panel_model(), so that a slow machine leaves out steps of it
static void test_model_waits(void) {
  static const int ids[] = {L_OUT_PEAK, L_WIDTH, L_AUTO_STATE};
  struct panel p;
  s16 x, y, w, h;
  int k;

  setup(&p, &states[0]);
  draw(&p, whole, H, 0);
  while (panel_dirty(&p, &x, &y, &w, &h))
    ;
  CHECK(wheel_on(&p, L_FALL_RATE, UI_NOTCH) & PANEL_MODEL);
  for (k = 0; k < (int)(sizeof(ids) / sizeof(ids[0])); k++) {
    const struct lay_ctl *c = &lay_ctls[ids[k]];

    panel_mark(&p, c->x, c->y, c->w, c->h);
  }
  while (panel_dirty(&p, &x, &y, &w, &h))
    draw_rect(&p, other, x, y, w, h);
  CHECK(memcmp(p.gr.reg, p.reg, S3DM_REGS) != 0);
  CHECK_EQ(panel_model(&p), PANEL_REDRAW);
}

// the peak the model finds is the most power of the whole scan, a 48th of
// an octave each from 100 Hz to 3.2 kHz, at every level, on and off, with
// the monitor and the limit or not
static void test_peak(void) {
  static const u8 r50[] = {0x0C, 0x0D, 0x0E, 0x0F, 0x04, 0x08};
  double re, im, m, best, f, at;
  u8 reg[S3DM_REGS];
  u16 hz;
  s16 db8, us;
  int a, v, i, bad = 0;

  memcpy(reg, panel_defaults, sizeof(reg));
  for (a = 0; a < (int)sizeof(r50); a++)
    for (v = 0; v < 64; v++) {
      reg[0] = r50[a];
      reg[1] = (u8)v;
      best = -1;
      at = 0;
      for (i = 0; i <= 240; i++) {
        f = 100 * pow(2.0, i / 48.0);
        s3dsim_boosted(reg, f, &re, &im);
        m = re * re + im * im;
        if (m > best) {
          best = m;
          at = f;
        }
      }
      s3dm_peak(reg, &hz, &db8, &us);
      if (hz != (u16)floor(at + 0.5) && bad++ < 5)
        printf("peak at 50h %02X 52h %02X: %u Hz, the scan's %u Hz\n", reg[0],
               v, hz, (u16)floor(at + 0.5));
    }
  CHECK_EQ(bad, 0);
}

// what each change makes the model work out again: only the parts that
// depend on it, and of the graphs only those that show them
static int parts(struct gr_data *d, const u8 *reg) {
  int v, did = 0;

  for (v = 0; v < GR_VIEWS; v++)
    did |= gr_need(d, reg, v);
  return did;
}

static void test_parts(void) {
  static struct gr_data d;
  u8 reg[S3DM_REGS];

  memcpy(reg, panel_defaults, sizeof(reg));
  gr_reset(&d);
  CHECK_EQ(parts(&d, reg),
           GR_HAVE_PEAK | GR_HAVE_FREQ | GR_HAVE_LIMIT | GR_HAVE_TIME);
  CHECK_EQ(parts(&d, reg), 0);
  // the level: the peak, the curves and the step, not the limit's levels
  reg[S3DM_R52] = 0x30;
  CHECK_EQ(parts(&d, reg), GR_HAVE_PEAK | GR_HAVE_FREQ | GR_HAVE_TIME);
  // the rates, with the limit off: the step alone
  reg[S3DM_R58] = 0x33;
  CHECK_EQ(parts(&d, reg), GR_HAVE_TIME);
  // a level of the limit: its levels and the step
  reg[S3DM_R54] = 0x70;
  CHECK_EQ(parts(&d, reg), GR_HAVE_LIMIT | GR_HAVE_TIME);
  // the limit on: the curves follow the gain it holds
  reg[S3DM_R50] = 0x0D;
  CHECK(parts(&d, reg) & GR_HAVE_FREQ);
  reg[S3DM_R58] = 0x11;
  CHECK(parts(&d, reg) & GR_HAVE_TIME);
  CHECK_EQ(parts(&d, reg), 0);
}

static double now(void) {
  struct timespec t;

  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec * 1e-9;
}

// what a notch costs: the event, the redraw of its dirty area, and the
// model's work, timed on this machine
static int bench(void) {
  struct panel p;
  s16 x, y, w, h;
  double t;
  int i, n = 20000;

  panel_init(&p);
  draw(&p, whole, H, 0);
  while (panel_dirty(&p, &x, &y, &w, &h))
    ;
  t = now();
  for (i = 0; i < n; i++)
    wheel_on(&p, L_LEVEL, i & 1 ? UI_NOTCH : -UI_NOTCH);
  printf("notch, the event alone:       %8.2f us\n", (now() - t) / n * 1e6);
  while (panel_dirty(&p, &x, &y, &w, &h))
    ;
  t = now();
  for (i = 0; i < n; i++) {
    wheel_on(&p, L_LEVEL, i & 1 ? UI_NOTCH : -UI_NOTCH);
    panel_changed(&p);
    while (panel_dirty(&p, &x, &y, &w, &h))
      draw_rect(&p, whole, x, y, w, h);
  }
  printf("notch, with its redraw:       %8.2f us (%dx%d)\n",
         (now() - t) / n * 1e6, w, h);
  n = 300;
  t = now();
  for (i = 0; i < n; i++) {
    p.reg[S3DM_R52] = (u8)(i & 1 ? 0x3F : 0x3E);
    panel_model(&p);
  }
  printf("model, all three graphs:      %8.2f us\n", (now() - t) / n * 1e6);
  n = 300;
  t = now();
  for (i = 0; i < n; i++)
    draw(&p, whole, H, 0);
  printf("the whole panel drawn:        %8.2f us\n", (now() - t) / n * 1e6);
  return 0;
}

// writes pixels of w by h and the palette for tools/uishot.py
static int save(const char *file, const u8 *px, int w, int h) {
  FILE *f = fopen(file, "wb");
  u8 rgb[3];
  int i;

  if (!f)
    return 1;
  fprintf(f, "S3DUI %d %d %d\n", w, h, C_COUNT);
  for (i = 0; i < C_COUNT; i++) {
    theme_rgb((u8)i, &rgb[0], &rgb[1], &rgb[2]);
    fwrite(rgb, 1, 3, f);
  }
  fwrite(px, 1, (size_t)w * h, f);
  return fclose(f) != 0;
}

// a named state, drawn in bands as a back end would
static int dump(const char *name, const char *file) {
  struct panel p;
  int s;

  for (s = 0; s < STATES && strcmp(states[s].name, name); s++)
    ;
  if (s == STATES) {
    fprintf(stderr, "no state %s\n", name);
    return 1;
  }
  setup(&p, &states[s]);
  draw(&p, whole, 64, 0);
  return save(file, whole, W, H);
}

// the palette: each color with its number and its RGB565 value
#define SW_W 452
#define SW_H 184

static int swatch(const char *file) {
  struct gfx g;
  char b[12];
  int i;

  gfx_band(&g, whole, SW_W, 0, 0, SW_W, SW_H);
  gfx_fill(&g, 0, 0, SW_W, SW_H, C_FACE);
  for (i = 0; i < C_COUNT; i++) {
    s16 x = (s16)(4 + i % 8 * 56), y = (s16)(4 + i / 8 * 30);

    gfx_fill(&g, x, y, 52, 18, C_INK);
    gfx_fill(&g, (s16)(x + 1), (s16)(y + 1), 50, 16, (u8)i);
    sprintf(b, "%02d %04X", i, theme_565((u8)i));
    font_draw(&g, &font_tiny, x, (s16)(y + 20), b, C_INK);
  }
  return save(file, whole, SW_W, SW_H);
}

// STREAM: the switch, what it answers, and the output's parts with it off
static void test_stream(void) {
  const struct lay_ctl *c = &lay_ctls[L_STREAM];
  struct panel p;
  struct uievt e;
  s16 x, y, w, h;
  int r;

  panel_init(&p);
  CHECK_EQ(panel_stream(&p), 1);
  CHECK(panel_sim(&p, 3) & PANEL_REDRAW);
  CHECK_EQ(p.out.have, 1);
  while (panel_dirty(&p, &x, &y, &w, &h))
    ;
  // a click on the switch: off, said, and the meters dark
  memset(&e, 0, sizeof(e));
  e.type = UI_DOWN;
  e.x = (s16)(c->ax + 4);
  e.y = (s16)(c->ay + 4);
  panel_event(&p, &e);
  e.type = UI_UP;
  r = panel_event(&p, &e);
  CHECK(r & PANEL_STREAM);
  CHECK(r & PANEL_PREFS);
  CHECK_EQ(panel_stream(&p), 0);
  CHECK_EQ(p.out.have, 0);
  CHECK_EQ(panel_sim(&p, 1), 0);
  CHECK_EQ(p.out.have, 0);
  // and on again
  panel_set_stream(&p, 1);
  CHECK_EQ(panel_stream(&p), 1);
  CHECK_EQ(panel_value(&p, L_STREAM), 1);
}

// a clip within the goniometer, which draws it alone, gives the pixels of
// the whole panel; and once the meters settle, a burst dirties only it
static void test_scope_clip(void) {
  const struct lay_ctl *c = &lay_ctls[L_SCOPE];
  static u8 quiet[4 * 64];
  struct panel p;
  struct gfx g;
  s16 x, y, w, h, r[3][4] = {{0, 0, 0, 0}, {10, 20, 30, 17}, {1, 1, 60, 90}};
  int k, i, bad, others;

  setup(&p, &states[0]);
  draw(&p, whole, H, 0);
  r[0][2] = c->w;
  r[0][3] = c->h;
  for (k = 0; k < 3; k++) {
    memset(other, CANARY, sizeof(other));
    gfx_band(&g, other, W, 0, 0, W, H);
    gfx_clip(&g, (s16)(c->x + r[k][0]), (s16)(c->y + r[k][1]), r[k][2],
             r[k][3]);
    panel_draw(&p, &g);
    for (bad = 0, y = 0; y < H; y++)
      for (x = 0; x < W; x++) {
        int in = x >= c->x + r[k][0] && x < c->x + r[k][0] + r[k][2] &&
                 y >= c->y + r[k][1] && y < c->y + r[k][1] + r[k][3];

        bad += in ? other[y * W + x] != whole[y * W + x]
                  : other[y * W + x] != CANARY;
      }
    CHECK_EQ(bad, 0);
  }
  // silence, the port's words at their offsets: after a few bursts the
  // meters hold still and only the phosphor fades
  for (i = 0; i < 64; i++) {
    quiet[4 * i] = (u8)(182 ^ 0x8000);
    quiet[4 * i + 1] = (u8)((182 ^ 0x8000) >> 8);
    quiet[4 * i + 2] = (u8)((u16)-586 ^ 0x8000);
    quiet[4 * i + 3] = (u8)(((u16)-586 ^ 0x8000) >> 8);
  }
  for (i = 0; i < 300; i++)
    panel_feed(&p, quiet, 64, 50);
  while (panel_dirty(&p, &x, &y, &w, &h))
    ;
  panel_feed(&p, quiet, 64, 50);
  for (others = 0; panel_dirty(&p, &x, &y, &w, &h);)
    others +=
        x < c->x || y < c->y || x + w > c->x + c->w || y + h > c->y + c->h;
  CHECK_EQ(others, 0);
}

// AUTO on the simulated output: the switch sets the limit, the servo
// brings the side to TARGET under LEVEL, which reads out its ceiling and
// sets it, TARGET moves the limit's levels, a change from elsewhere is the
// user's, and AUTO off gives the user's setting back
static void test_auto(void) {
  struct panel p;
  int r;

  panel_init(&p);
  CHECK_EQ(panel_auto(&p), 0);
  CHECK_EQ(panel_value(&p, L_AUTO), 0);
  CHECK_EQ(panel_target(&p), 0);
  CHECK_EQ(panel_value(&p, L_TARGET), 12);
  CHECK_EQ(panel_sim(&p, 1) & PANEL_REGS, 0);
  // on: without a chip it starts with the first frame of the output
  r = click(&p, L_AUTO, 0);
  CHECK(r & PANEL_AUTO);
  CHECK(r & PANEL_PREFS);
  CHECK_EQ(r & PANEL_REGS, 0);
  CHECK_EQ(panel_auto(&p), 1);
  panel_changed(&p);
  CHECK(panel_sim(&p, 1) & PANEL_REGS);
  CHECK_EQ(panel_changed(&p),
           1 << S3DM_R50 | 1 << S3DM_R54 | 1 << S3DM_R56 | 1 << S3DM_R5A);
  CHECK_EQ(p.reg[S3DM_R50], 0x0D);
  CHECK_EQ(p.reg[S3DM_R54], 0x81);
  CHECK_EQ(p.reg[S3DM_R56], 0x91);
  CHECK_EQ(p.reg[S3DM_R58], 0x94);
  CHECK_EQ(p.reg[S3DM_R5A], 0x00);
  CHECK(!strcmp(p.auto_shown, "WAIT"));
  // 5 s later the side is at the target, 52h under LEVEL's 3Fh
  panel_sim(&p, 100);
  CHECK(p.reg[S3DM_R52] < 0x3F);
  CHECK(p.reg[S3DM_R52] > 0x20);
  CHECK(p.au.err >= -10 && p.au.err <= 10);
  CHECK(!strncmp(p.auto_shown, "HOLD ", 5));
  CHECK_EQ(panel_value(&p, L_LEVEL), 0x3F);
  // LEVEL under the servo's 52h: the ceiling, and 52h under it at once
  r = panel_set_value(&p, L_LEVEL, 0x20);
  CHECK(r & PANEL_REGS);
  CHECK_EQ(p.reg[S3DM_R52], 0x20);
  CHECK_EQ(panel_value(&p, L_LEVEL), 0x20);
  panel_sim(&p, 40);
  CHECK(p.reg[S3DM_R52] <= 0x20);
  // TARGET at -6 dB: the limit's levels at -3 and -2 dB
  r = panel_set_value(&p, L_TARGET, 6);
  CHECK(r & PANEL_PREFS);
  CHECK(r & PANEL_REGS);
  CHECK_EQ(panel_target(&p), -60);
  CHECK_EQ(p.reg[S3DM_R54], 0x41);
  CHECK_EQ(p.reg[S3DM_R56], 0x48);
  // 52h set elsewhere, a hotkey or the mixer: the new ceiling
  p.reg[S3DM_R52] = 0x30;
  panel_sim(&p, 1);
  CHECK_EQ(p.au.ceiling, 0x30);
  CHECK_EQ(panel_value(&p, L_LEVEL), 0x30);
  // off: the user's setting back
  r = click(&p, L_AUTO, 0);
  CHECK(r & PANEL_AUTO);
  CHECK(r & PANEL_REGS);
  CHECK_EQ(panel_auto(&p), 0);
  CHECK_EQ(p.reg[S3DM_R50], 0x0C);
  CHECK_EQ(p.reg[S3DM_R52], 0x30);
  CHECK_EQ(p.reg[S3DM_R54], 0x8F);
  CHECK_EQ(p.reg[S3DM_R56], 0x95);
  CHECK_EQ(p.reg[S3DM_R58], 0x94);
  CHECK_EQ(p.reg[S3DM_R5A], 0x80);
  CHECK_EQ(panel_sim(&p, 20) & PANEL_REGS, 0);
  // with a chip, AUTO starts at the switch, and a stop gives it back
  panel_init(&p);
  p.chip = 1;
  r = click(&p, L_AUTO, 0);
  CHECK(r & PANEL_REGS);
  CHECK_EQ(p.reg[S3DM_R50], 0x0D);
  CHECK_EQ(p.reg[S3DM_R5A], 0x00);
  CHECK(panel_auto_stop(&p) & PANEL_REGS);
  CHECK_EQ(p.reg[S3DM_R50], 0x0C);
  CHECK_EQ(p.reg[S3DM_R5A], 0x80);
  CHECK_EQ(panel_auto(&p), 1);
  // a chip that has the writes only once the back end wrote them, after
  // the frame: AUTO keeps the limit it set, and gives the user's back
  {
    static u8 raw[4 * 256];
    u8 chip[S3DM_REGS];
    u32 t = 0;
    int i;

    panel_init(&p);
    p.chip = 1;
    panel_set_auto(&p, 1, 0);
    memcpy(chip, p.reg, sizeof(chip));
    for (i = 0; i < 60; i++) {
      s3ds_sim(raw, 256, &t, 200);
      panel_auto_frame(&p, raw, 256, 1, 50, chip,
                       (u8)(4 * (chip[S3DM_R52] & 0x3F)));
      panel_changed(&p);
      memcpy(chip, p.reg, sizeof(chip));
    }
    CHECK_EQ(p.au.limit, 1);
    CHECK_EQ(chip[S3DM_R5A], 0x00);
    panel_auto_stop(&p);
    CHECK_EQ(p.reg[S3DM_R50], 0x0C);
    CHECK_EQ(p.reg[S3DM_R54], 0x8F);
    CHECK_EQ(p.reg[S3DM_R5A], 0x80);
  }
  // the monitor on pauses it

  panel_init(&p);
  panel_set_auto(&p, 1, -30);
  CHECK_EQ(panel_target(&p), -30);
  p.reg[S3DM_R50] = 0x0E;
  panel_sim(&p, 30);
  CHECK(!strcmp(p.auto_shown, "PAUSED"));
  CHECK_EQ(p.reg[S3DM_R52], 0x3F);
}

int main(int argc, char **argv) {
  int s;

  if (argc == 2 && !strcmp(argv[1], "list")) {
    for (s = 0; s < STATES; s++)
      printf("%s\n", states[s].name);
    return 0;
  }
  if (argc == 2 && !strcmp(argv[1], "bench"))
    return bench();
  if (argc == 4 && !strcmp(argv[1], "dump"))
    return dump(argv[2], argv[3]);
  if (argc == 3 && !strcmp(argv[1], "swatch"))
    return swatch(argv[2]);
  test_palette();
  test_bands();
  test_clip();
  test_glyphs();
  test_help();
  test_flow();
  test_peak();
  test_parts();
  test_input();
  test_wheel();
  test_arrows();
  test_live();
  test_dirty();
  test_model_waits();
  test_stream();
  test_scope_clip();
  test_auto();
  return CHECK_DONE("t_s3dui");
}
