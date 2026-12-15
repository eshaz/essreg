/*
 * the panel as ess3d.exe /sim /shot= draws it, built with gcc: the
 * simulated chip's setting through ess3d_read, the live gain read from it,
 * "Simulated ES1869" in the strip, drawn in bands of 64 rows into the same
 * 8-bit BMP as pw_shot writes
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
#include "ess3d.h"
#include "esshw.h"
#include "panel.h"
#include "simhw.h"
#include "theme.h"
#include <stdio.h>
#include <string.h>

#define BAND_ROWS 64
static u8 band[LAY_W * BAND_ROWS];

static void put16(u8 *b, unsigned v) {
  b[0] = (u8)v;
  b[1] = (u8)(v >> 8);
}
static void put32(u8 *b, unsigned long v) {
  put16(b, (unsigned)v);
  put16(b + 2, (unsigned)(v >> 16));
}

int main(int argc, char **argv) {
  struct ess3d_state s;
  struct panel p;
  struct gfx g;
  u8 reg[S3DM_REGS], head[54], q[4], r, gr, b;
  int i, rr, y1, h, v;
  unsigned long off = 54 + 4UL * C_COUNT;
  FILE *f;

  if (argc < 2)
    return 2;
  esshw.flags = ESSHW_SAFE;
  esshw.dsp_timeout = 0x2000;
  esshw.dsp_retries = 1;
  simhw_reset(0x220, 0x800);
  simhw_attach();
  esshw.audio_base = simhw.audio_base;
  esshw.config_base = simhw.config_base;
  if (ess3d_read(&s))
    return 1;
  panel_init(&p);
  reg[S3DM_R50] =
      (u8)(s.enable << 3 | s.run << 2 | s.monitor << 1 | (s.limit & 1));
  reg[S3DM_R52] = s.level;
  for (i = 0; i < ess3d_regs(); i++) {
    rr = (ess3d_reg_addr(i) - 0x50) / 2;
    if (rr >= S3DM_R54 && rr <= S3DM_R5A)
      reg[rr] = (u8)ess3d_reg_byte(&s, i);
  }
  p.chip = 1;
  panel_set_regs(&p, reg);
  strcpy(p.status, "Simulated ES1869");
  v = esshw_mixer_read(0x5E);
  if (v >= 0)
    panel_set_live(&p, (u8)v);
  printf("regs %02X %02X %02X %02X %02X %02X live %02X\n", reg[0], reg[1],
         reg[2], reg[3], reg[4], reg[5], v);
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
    h = y1 < BAND_ROWS ? y1 : BAND_ROWS;
    gfx_band(&g, band + (long)(h - 1) * LAY_W, -(s32)LAY_W, 0, (s16)(y1 - h),
             LAY_W, (s16)h);
    panel_draw(&p, &g);
    fwrite(band, 1, (size_t)h * LAY_W, f);
  }
  fclose(f);
  return 0;
}
