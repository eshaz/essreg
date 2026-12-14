/*
 * The 3-D panel's pixels on a Linux display: its palette as the display's
 * pixel values, from the display's color masks, and a rectangle of the
 * panel's 8-bit pixels written out at an integer scale.
 *
 * Notes:
 *
 * Each of the palette's colors is exact in RGB565 (src/ui/theme.h), so
 * keeping a component's top bits gives the same color at 16, 24 and 32 bits.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef LNXPIX_H
#define LNXPIX_H

#include "esstypes.h"

struct lnxpix {
  u32 lut[256]; // each palette color as the display's pixel
  int bytes;    // a pixel's bytes on the display: 2, 3 or 4
};

// the palette for a display whose pixels have these masks and size
void lnxpix_init(struct lnxpix *p, u32 rmask, u32 gmask, u32 bmask, int bytes);

// w by h of the panel's pixels from src, sstride bytes a row, to the
// panel's x, y on dst, the display's pixel of the panel's 0, 0, dstride
// bytes a row, each pixel scale by scale
void lnxpix_put(const struct lnxpix *p, const u8 *src, int sstride, int x,
                int y, int w, int h, int scale, u8 *dst, long dstride);

#endif /* LNXPIX_H */
