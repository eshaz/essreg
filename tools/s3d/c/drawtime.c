/*
 * the panel's drawing, timed on the host: all of it in bands of 64 rows,
 * and the graph's rows only, as the popup draws a dirty part
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
#include "gfx.h"
#include "layout.h"
#include "panel.h"
#include <stdio.h>
#include <string.h>
#include <time.h>

static u8 band[LAY_W * 64];

static double now(void) {
  struct timespec t;
  clock_gettime(CLOCK_MONOTONIC, &t);
  return t.tv_sec + t.tv_nsec / 1e9;
}

static void draw(struct panel *p, int y0, int y1) {
  struct gfx g;
  int y, h;

  for (y = y0; y < y1; y += h) {
    h = y1 - y < 64 ? y1 - y : 64;
    gfx_band(&g, band, LAY_W, 0, (s16)y, LAY_W, (s16)h);
    panel_draw(p, &g);
  }
}

int main(void) {
  static struct panel p;
  u8 reg[S3DM_REGS] = {0x0D, 0x3F, 0x60, 0x90, 0x94, 0x08};
  int i, n = 200;
  double t0;

  panel_init(&p);
  p.chip = 1;
  panel_set_regs(&p, reg);
  panel_model(&p);
  t0 = now();
  for (i = 0; i < n; i++)
    draw(&p, 0, LAY_H);
  printf("whole panel: %7.1f us\n", (now() - t0) / n * 1e6);
  t0 = now();
  for (i = 0; i < n; i++)
    draw(&p, LAY_MODEL_Y, LAY_MODEL_Y + LAY_MODEL_H);
  printf("graph rows : %7.1f us (rows %d to %d)\n", (now() - t0) / n * 1e6,
         LAY_MODEL_Y, LAY_MODEL_Y + LAY_MODEL_H);
  return 0;
}
