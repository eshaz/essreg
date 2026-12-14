/*
 * The 3-D panel's canvas: a band of 8-bit palette indexes, and the shapes
 * and patterns drawn into it, in integers only.
 *
 * Notes:
 *
 * A band is a few rows of the panel, or all of them: a buffer, the bytes
 * from one row to the next (negative for a bottom-up DIB), its rectangle in
 * panel coordinates and a clip. Every shape works out its pixels from panel
 * coordinates alone and only then clips them, so the panel drawn in bands
 * of any height comes out the same, byte for byte. The patterns, dither,
 * dots and tiles, follow the panel's coordinates for the same reason.
 *
 * Watcom's int has 16 bits, so a product of two coordinates goes through
 * s32.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef GFX_H
#define GFX_H

#include "esstypes.h"

struct gfx {
  u8 *buf;                // the band's top row
  s32 stride;             // bytes from a row to the next one down
  s16 x0, y0, w, h;       // the band's rectangle in the panel
  s16 cx0, cy0, cx1, cy1; // the clip, ends excluded
};

// a sprite of 2 bits a pixel, rows of (w + 3) / 4 bytes, the high bits first
struct sprite {
  u8 w, h;
  const u8 *bits;
};

#define GFX_NONE 0xFF // a sprite's color that leaves the pixel alone

// a band of w by h pixels at x0, y0, clipped to itself
void gfx_band(struct gfx *g, u8 *buf, s32 stride, s16 x0, s16 y0, s16 w, s16 h);

// the clip, the band's rectangle within x, y, w, h
void gfx_clip(struct gfx *g, s16 x, s16 y, s16 w, s16 h);

// 1 if x, y, w, h meets the clip
int gfx_meets(const struct gfx *g, s16 x, s16 y, s16 w, s16 h);

void gfx_pixel(struct gfx *g, s16 x, s16 y, u8 c);

// the pixel at x, y as drawn so far, or -1 outside the clip
int gfx_get(const struct gfx *g, s16 x, s16 y);
void gfx_fill(struct gfx *g, s16 x, s16 y, s16 w, s16 h, u8 c);

// a frame t pixels thick inside x, y, w, h
void gfx_frame(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 t, u8 c);

// a line with a square pen of t pixels
void gfx_line(struct gfx *g, s16 x0, s16 y0, s16 x1, s16 y1, s16 t, u8 c);

// a disc and a ring of radius r around the pixel cx, cy, 2 r + 1 across
void gfx_disc(struct gfx *g, s16 cx, s16 cy, s16 r, u8 c);
void gfx_ring(struct gfx *g, s16 cx, s16 cy, s16 r, s16 t, u8 c);

// the pixels of the ring of radius r around cx, cy, a pixel thick, whose
// direction from cx, cy lies within cos64 / 64 of the direction ux, uy:
// an arc facing that way, for r up to 15 and ux, uy within 16
void gfx_arc(struct gfx *g, s16 cx, s16 cy, s16 r, s16 ux, s16 uy, s16 cos64,
             u8 c);

// a filled triangle, the pixels whose centers it holds
void gfx_tri(struct gfx *g, s16 ax, s16 ay, s16 bx, s16 by, s16 cx, s16 cy,
             u8 c);

// every other pixel, by the parity of the panel's x + y
void gfx_dither(struct gfx *g, s16 x, s16 y, s16 w, s16 h, u8 c);

// a grid of dots every step pixels
void gfx_dots(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 step, u8 c);

// a wave along x from x, y: amp pixels up and down, a period of per pixels
void gfx_squiggle(struct gfx *g, s16 x, s16 y, s16 len, s16 amp, s16 per, s16 t,
                  u8 c);

// a sprite whose values 0 to 3 take the colors of map
void gfx_sprite(struct gfx *g, s16 x, s16 y, const struct sprite *s,
                const u8 *map);

// the sprite s as a tile over x, y, w, h, laid by the panel's coordinates,
// each row of tiles shift pixels to the right of the row above it, its
// values 0 to 3 taking the colors of map
void gfx_tile(struct gfx *g, s16 x, s16 y, s16 w, s16 h, const struct sprite *s,
              s16 shift, const u8 *map);

// sine and cosine of a in 1024ths of a turn, 16384 for 1
s16 gfx_sin(s16 a);
s16 gfx_cos(s16 a);

// the integer square root
u16 gfx_isqrt(u32 v);

#endif /* GFX_H */
