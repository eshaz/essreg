/*
 * lnxref draws the 3-D panel as ess3d on Linux shows a simulated chip, in
 * one piece through the core alone, for tests/test_lnxpanel.py to compare
 * with what ess3d drew in bands and put out as a BMP or in a window.
 *
 * Usage:
 *   `lnxref FILE [52H [notips] [nostream]]`  the panel, with 52h at 52H
 *       (hex, 3F by default), TIPS off with notips, and STREAM off with
 *       nostream, else with LNX_SHOT_BURSTS of the simulated output
 *   `lnxref --where [tips]`       a point on the LEVEL slider's track, or on
 *                                 the TIPS check box
 *
 * Notes:
 *
 * FILE is t_s3dui's format: "S3DUI w h colors", the palette's RGB, then the
 * pixels, a byte each.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "lnxpanel.h"
#include "panel.h"
#include "theme.h"

static u8 px[LAY_W * LAY_H];

int main(int argc, char **argv) {
  const struct lay_ctl *c = &lay_ctls[L_LEVEL];
  struct panel p;
  struct gfx g;
  u8 reg[S3DM_REGS], rgb[3];
  FILE *f;
  int i;

  if (argc >= 2 && !strcmp(argv[1], "--where")) {
    if (argc > 2 && !strcmp(argv[2], "tips"))
      c = &lay_ctls[L_TIPS];
    printf("%d %d\n", c->ax + c->aw / 2, c->ay + c->ah / 2);
    return 0;
  }
  if (argc < 2)
    return 2;
  memcpy(reg, panel_defaults, sizeof(reg));
  if (argc > 2)
    reg[S3DM_R52] = (u8)strtol(argv[2], 0, 16);
  panel_init(&p);
  p.chip = 1;
  panel_set_regs(&p, reg);
  for (i = 3; i < argc; i++) {
    if (!strcmp(argv[i], "notips"))
      panel_set_tips(&p, 0);
    if (!strcmp(argv[i], "nostream"))
      panel_set_stream(&p, 0);
  }
  panel_set_live(&p, (u8)LNX_SIM_LIVE(reg[S3DM_R50], reg[S3DM_R52]));
  strcpy(p.status, LNX_SIM_STATUS);
  if (panel_stream(&p))
    panel_sim(&p, LNX_SHOT_BURSTS);
  gfx_band(&g, px, LAY_W, 0, 0, LAY_W, LAY_H);
  panel_draw(&p, &g);
  f = fopen(argv[1], "wb");
  if (!f)
    return 1;
  fprintf(f, "S3DUI %d %d %d\n", LAY_W, LAY_H, C_COUNT);
  for (i = 0; i < C_COUNT; i++) {
    theme_rgb((u8)i, &rgb[0], &rgb[1], &rgb[2]);
    fwrite(rgb, 1, 3, f);
  }
  fwrite(px, 1, sizeof(px), f);
  return fclose(f) != 0;
}
