/*
 * Text in the 3-D panel's pixel fonts.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <string.h>

#include "font.h"

// the glyph's index, or -1 where the font has none
static int glyph(const struct font *f, char ch) {
  u8 u = (u8)ch;

  if (u < f->first || u >= f->first + f->count || !f->width[u - f->first])
    return -1;
  return u - f->first;
}

u16 font_missing;

int font_has(const struct font *f, char ch) { return glyph(f, ch) >= 0; }

s16 font_width(const struct font *f, const char *s) {
  s16 w = 0;
  int i;

  for (; *s; s++) {
    i = glyph(f, *s);
    if (i >= 0)
      w = (s16)(w + f->width[i] + f->gap);
  }
  return (s16)(w ? w - f->gap : 0);
}

s16 font_draw(struct gfx *g, const struct font *f, s16 x, s16 y, const char *s,
              u8 c) {
  const u8 *p;
  s16 r, k, bytes;
  int i;

  for (; *s; s++) {
    i = glyph(f, *s);
    if (i < 0) {
      font_missing++;
      continue;
    }
    if (gfx_meets(g, x, y, f->width[i], f->height)) {
      p = f->bits + f->offs[i];
      bytes = (s16)((f->width[i] + 7) / 8);
      for (r = 0; r < f->height; r++, p += bytes)
        for (k = 0; k < f->width[i]; k++)
          if (p[k / 8] & 0x80 >> (k & 7))
            gfx_pixel(g, (s16)(x + k), (s16)(y + r), c);
    }
    x = (s16)(x + f->width[i] + f->gap);
  }
  return x;
}

s16 font_wrap(struct gfx *g, const struct font *f, s16 x, s16 y, s16 w, s16 lh,
              const char *s, u8 c) {
  char line[96];
  const char *start = s, *brk;
  s16 lines = 0;
  unsigned n;

  while (*start) {
    // the most words that fit, or one word cut where a word alone doesn't
    brk = 0;
    for (n = 0; start[n] && n < sizeof(line) - 1; n++) {
      memcpy(line, start, n + 1);
      line[n + 1] = 0;
      if (font_width(f, line) > w)
        break;
      if (start[n + 1] == ' ' || !start[n + 1])
        brk = start + n + 1;
    }
    if (!brk)
      brk = start + (n ? n : 1);
    n = (unsigned)(brk - start);
    memcpy(line, start, n);
    line[n] = 0;
    if (g)
      font_draw(g, f, x, (s16)(y + lines * lh), line, c);
    lines++;
    for (start = brk; *start == ' '; start++)
      ;
  }
  return lines;
}
