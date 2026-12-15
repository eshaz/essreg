/*
 * The 3-D panel's pixel fonts, drawn for this project (src/ui/glyphs), and
 * text in them.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef FONT_H
#define FONT_H

#include "gfx.h"

struct font {
  u8 height;       // rows of every glyph
  u8 base;         // rows from the top to the baseline
  u8 first, count; // the characters it holds
  u8 gap;          // pixels between glyphs
  const u8 *width; // each glyph's width, 0 where it has none
  const u16 *offs; // each glyph's first byte in bits
  const u8 *bits;  // rows of (width + 7) / 8 bytes, the high bit first
};

extern const struct font font_small; // text, 9 rows with descenders
extern const struct font font_label; // capitals, 7 rows, set apart
extern const struct font font_title; // the name, 14 rows
extern const struct font font_tiny;  // units and scales, 3 by 5

// the characters font_draw met that had no glyph, for the tests
extern u16 font_missing;

// 1 if the font has a glyph for ch
int font_has(const struct font *f, char ch);

// the width of s in pixels
s16 font_width(const struct font *f, const char *s);

// s with its top left at x, y: the x after it
s16 font_draw(struct gfx *g, const struct font *f, s16 x, s16 y, const char *s,
              u8 c);

// s broken at spaces into lines of w pixels at most, lh apart, drawn when
// g isn't null: the number of lines
s16 font_wrap(struct gfx *g, const struct font *f, s16 x, s16 y, s16 w, s16 lh,
              const char *s, u8 c);

#endif /* FONT_H */
