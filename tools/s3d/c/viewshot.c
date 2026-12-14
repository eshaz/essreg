/*
 * the panel in a given setting and graph view, to a BMP: for a look at
 * what lights up where
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
#include "gfx.h"
#include "layout.h"
#include "panel.h"
#include "theme.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static u8 band[LAY_W * 64];
static void put16(u8 *b, unsigned v) {
  b[0] = (u8)v;
  b[1] = (u8)(v >> 8);
}
static void put32(u8 *b, unsigned long v) {
  put16(b, (unsigned)v);
  put16(b + 2, (unsigned)(v >> 16));
}

int main(int argc, char **argv) {
  static struct panel p;
  struct gfx g;
  u8 reg[S3DM_REGS], head[54], q[4], r, gr, b;
  int i, y1, h, help = -1;
  unsigned long off = 54 + 4UL * C_COUNT;
  FILE *f;

  if (argc < 10) {
    fprintf(stderr,
            "usage: viewshot OUT 50 52 54 56 58 5A VIEW LIVE [HELPCTL]\n");
    return 2;
  }
  for (i = 0; i < 6; i++)
    reg[i] = (u8)strtoul(argv[2 + i], 0, 16);
  panel_init(&p);
  p.chip = 1;
  panel_set_regs(&p, reg);
  p.view = atoi(argv[8]);
  panel_set_live(&p, (u8)strtoul(argv[9], 0, 16));
  if (argc > 10) {
    help = atoi(argv[10]);
    p.hover = help;
    p.help = 1;
  }
  panel_model(&p);
  f = fopen(argv[1], "wb");
  memset(head, 0, sizeof(head));
  head[0] = 'B';
  head[1] = 'M';
  put32(head + 2, off + (unsigned long)LAY_W * LAY_H);
  put32(head + 10, off);
  put32(head + 14, 40);
  put32(head + 18, LAY_W);
  put32(head + 22, LAY_H);
  put16(head + 26, 1);
  put16(head + 28, 8);
  put32(head + 34, (unsigned long)LAY_W * LAY_H);
  put32(head + 46, C_COUNT);
  fwrite(head, 1, 54, f);
  for (i = 0; i < C_COUNT; i++) {
    theme_rgb((u8)i, &r, &gr, &b);
    q[0] = b;
    q[1] = gr;
    q[2] = r;
    q[3] = 0;
    fwrite(q, 1, 4, f);
  }
  for (y1 = LAY_H; y1 > 0; y1 -= h) {
    h = y1 < 64 ? y1 : 64;
    gfx_band(&g, band + (long)(h - 1) * LAY_W, -(s32)LAY_W, 0, (s16)(y1 - h),
             LAY_W, (s16)h);
    panel_draw(&p, &g);
    fwrite(band, 1, (size_t)h * LAY_W, f);
  }
  fclose(f);
  return 0;
}
