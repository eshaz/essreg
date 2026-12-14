/*
 * The 3-D panel's pixels on a Linux display, see lnxpix.h.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <string.h>

#include "lnxpix.h"
#include "theme.h"

// an 8-bit component into a mask: its top bits at the mask's place
static u32 fit(u8 c, u32 mask) {
  int shift = 0, bits = 0;

  if (!mask)
    return 0;
  while (!(mask >> shift & 1))
    shift++;
  while (shift + bits < 32 && (mask >> (shift + bits) & 1))
    bits++;
  if (bits >= 8)
    return (u32)c << (shift + bits - 8);
  return (u32)(c >> (8 - bits)) << shift;
}

void lnxpix_init(struct lnxpix *p, u32 rmask, u32 gmask, u32 bmask, int bytes) {
  u8 r, g, b;
  int i;

  memset(p, 0, sizeof(*p));
  p->bytes = bytes;
  for (i = 0; i < C_COUNT; i++) {
    theme_rgb((u8)i, &r, &g, &b);
    p->lut[i] = fit(r, rmask) | fit(g, gmask) | fit(b, bmask);
  }
}

void lnxpix_put(const struct lnxpix *p, const u8 *src, int sstride, int x,
                int y, int w, int h, int scale, u8 *dst, long dstride) {
  int r, c, k, s;

  for (r = 0; r < h; r++) {
    const u8 *in = src + (long)r * sstride;
    u8 *row =
        dst + (long)(y + r) * scale * dstride + (long)x * scale * p->bytes;

    // one row out, then copied to the scale's other rows
    for (c = 0; c < w; c++) {
      u32 v = p->lut[in[c]];

      for (k = 0; k < scale; k++) {
        u8 *o = row + (long)(c * scale + k) * p->bytes;

        if (p->bytes == 2) {
          o[0] = (u8)v;
          o[1] = (u8)(v >> 8);
        } else if (p->bytes == 3) {
          o[0] = (u8)v;
          o[1] = (u8)(v >> 8);
          o[2] = (u8)(v >> 16);
        } else {
          o[0] = (u8)v;
          o[1] = (u8)(v >> 8);
          o[2] = (u8)(v >> 16);
          o[3] = (u8)(v >> 24);
        }
      }
    }
    for (s = 1; s < scale; s++)
      memcpy(row + (long)s * dstride, row, (size_t)w * scale * p->bytes);
  }
}
