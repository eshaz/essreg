/*
 * The 3-D panel's canvas: shapes and patterns drawn into a band of 8-bit
 * palette indexes, in integers only (see gfx.h).
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include "gfx.h"
#include "artdat.h"

#define MIN(a, b) ((a) < (b) ? (a) : (b))
#define MAX(a, b) ((a) > (b) ? (a) : (b))

void gfx_band(struct gfx *g, u8 *buf, s32 stride, s16 x0, s16 y0, s16 w,
              s16 h) {
  g->buf = buf;
  g->stride = stride;
  g->x0 = x0;
  g->y0 = y0;
  g->w = w;
  g->h = h;
  g->cx0 = x0;
  g->cy0 = y0;
  g->cx1 = (s16)(x0 + w);
  g->cy1 = (s16)(y0 + h);
}

void gfx_clip(struct gfx *g, s16 x, s16 y, s16 w, s16 h) {
  g->cx0 = MAX(g->cx0, x);
  g->cy0 = MAX(g->cy0, y);
  g->cx1 = MIN(g->cx1, (s16)(x + w));
  g->cy1 = MIN(g->cy1, (s16)(y + h));
  if (g->cx1 < g->cx0)
    g->cx1 = g->cx0;
  if (g->cy1 < g->cy0)
    g->cy1 = g->cy0;
}

int gfx_meets(const struct gfx *g, s16 x, s16 y, s16 w, s16 h) {
  return w > 0 && h > 0 && x < g->cx1 && y < g->cy1 && x + w > g->cx0 &&
         y + h > g->cy0;
}

// the pixels xa to xb of row y
static void span(struct gfx *g, s16 y, s16 xa, s16 xb, u8 c) {
  u8 *p;

  if (y < g->cy0 || y >= g->cy1)
    return;
  if (xa < g->cx0)
    xa = g->cx0;
  if (xb >= g->cx1)
    xb = (s16)(g->cx1 - 1);
  if (xa > xb)
    return;
  p = g->buf + (s32)(y - g->y0) * g->stride + (xa - g->x0);
  for (; xa <= xb; xa++)
    *p++ = c;
}

void gfx_pixel(struct gfx *g, s16 x, s16 y, u8 c) {
  if (x < g->cx0 || x >= g->cx1 || y < g->cy0 || y >= g->cy1)
    return;
  g->buf[(s32)(y - g->y0) * g->stride + (x - g->x0)] = c;
}

int gfx_get(const struct gfx *g, s16 x, s16 y) {
  if (x < g->cx0 || x >= g->cx1 || y < g->cy0 || y >= g->cy1)
    return -1;
  return g->buf[(s32)(y - g->y0) * g->stride + (x - g->x0)];
}

void gfx_fill(struct gfx *g, s16 x, s16 y, s16 w, s16 h, u8 c) {
  s16 y1 = (s16)(y + h);

  if (!gfx_meets(g, x, y, w, h))
    return;
  for (; y < y1; y++)
    span(g, y, x, (s16)(x + w - 1), c);
}

void gfx_frame(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 t, u8 c) {
  gfx_fill(g, x, y, w, t, c);
  gfx_fill(g, x, (s16)(y + h - t), w, t, c);
  gfx_fill(g, x, (s16)(y + t), t, (s16)(h - 2 * t), c);
  gfx_fill(g, (s16)(x + w - t), (s16)(y + t), t, (s16)(h - 2 * t), c);
}

void gfx_line(struct gfx *g, s16 x0, s16 y0, s16 x1, s16 y1, s16 t, u8 c) {
  s16 dx = (s16)(x1 > x0 ? x1 - x0 : x0 - x1);
  s16 dy = (s16)(y1 > y0 ? y1 - y0 : y0 - y1);
  s16 sx = (s16)(x0 < x1 ? 1 : -1), sy = (s16)(y0 < y1 ? 1 : -1);
  s16 o = (s16)((t - 1) / 2);
  s32 err = (s32)dx - dy, e2;

  if (!gfx_meets(g, (s16)(MIN(x0, x1) - o), (s16)(MIN(y0, y1) - o),
                 (s16)(dx + t), (s16)(dy + t)))
    return;
  for (;;) {
    if (t <= 1)
      gfx_pixel(g, x0, y0, c);
    else
      gfx_fill(g, (s16)(x0 - o), (s16)(y0 - o), t, t, c);
    if (x0 == x1 && y0 == y1)
      break;
    e2 = 2 * err;
    if (e2 > -(s32)dy) {
      err -= dy;
      x0 = (s16)(x0 + sx);
    }
    if (e2 < (s32)dx) {
      err += dx;
      y0 = (s16)(y0 + sy);
    }
  }
}

// half the width of a disc of radius r at dy from its middle row
static s16 half(s16 r, s16 dy) {
  return (s16)gfx_isqrt((u32)((s32)r * r + r - (s32)dy * dy));
}

void gfx_disc(struct gfx *g, s16 cx, s16 cy, s16 r, u8 c) {
  s16 dy, dx;

  if (r < 0 || !gfx_meets(g, (s16)(cx - r), (s16)(cy - r), (s16)(2 * r + 1),
                          (s16)(2 * r + 1)))
    return;
  for (dy = (s16)-r; dy <= r; dy++) {
    dx = half(r, dy);
    span(g, (s16)(cy + dy), (s16)(cx - dx), (s16)(cx + dx), c);
  }
}

void gfx_ring(struct gfx *g, s16 cx, s16 cy, s16 r, s16 t, u8 c) {
  s16 ri = (s16)(r - t), dy, dxo, dxi;

  if (r < 0 || !gfx_meets(g, (s16)(cx - r), (s16)(cy - r), (s16)(2 * r + 1),
                          (s16)(2 * r + 1)))
    return;
  for (dy = (s16)-r; dy <= r; dy++) {
    dxo = half(r, dy);
    if (ri >= 0 && dy >= -ri && dy <= ri) {
      // what a disc of radius ri would fill stays out
      dxi = half(ri, dy);
      span(g, (s16)(cy + dy), (s16)(cx - dxo), (s16)(cx - dxi - 1), c);
      span(g, (s16)(cy + dy), (s16)(cx + dxi + 1), (s16)(cx + dxo), c);
    } else {
      span(g, (s16)(cy + dy), (s16)(cx - dxo), (s16)(cx + dxo), c);
    }
  }
}

void gfx_arc(struct gfx *g, s16 cx, s16 cy, s16 r, s16 ux, s16 uy, s16 cos64,
             u8 c) {
  s32 out = (s32)r * r + r, in = (s32)(r - 1) * (r - 1) + (r - 1);
  s32 uu = (s32)ux * ux + (s32)uy * uy, d2, dot;
  s16 dx, dy;

  if (r < 1 || !uu ||
      !gfx_meets(g, (s16)(cx - r), (s16)(cy - r), (s16)(2 * r + 1),
                 (s16)(2 * r + 1)))
    return;
  for (dy = (s16)-r; dy <= r; dy++)
    for (dx = (s16)-r; dx <= r; dx++) {
      // on the ring as gfx_disc fills it, and in the cone, squared
      d2 = (s32)dx * dx + (s32)dy * dy;
      dot = (s32)dx * ux + (s32)dy * uy;
      if (d2 > out || d2 <= in || dot <= 0 ||
          dot * dot * 4096 < (s32)cos64 * cos64 * d2 * uu)
        continue;
      gfx_pixel(g, (s16)(cx + dx), (s16)(cy + dy), c);
    }
}

// which side of the edge a to b the doubled point px, py lies on
static s32 edge(s16 ax, s16 ay, s16 bx, s16 by, s32 px, s32 py) {
  return (2L * bx - 2L * ax) * (py - 2L * ay) -
         (2L * by - 2L * ay) * (px - 2L * ax);
}

void gfx_tri(struct gfx *g, s16 ax, s16 ay, s16 bx, s16 by, s16 cx, s16 cy,
             u8 c) {
  s16 x0 = MIN(ax, MIN(bx, cx)), x1 = MAX(ax, MAX(bx, cx));
  s16 y0 = MIN(ay, MIN(by, cy)), y1 = MAX(ay, MAX(by, cy));
  s32 area = (s32)(bx - ax) * (cy - ay) - (s32)(by - ay) * (cx - ax);
  s16 x, y, t;

  if (!area || !gfx_meets(g, x0, y0, (s16)(x1 - x0 + 1), (s16)(y1 - y0 + 1)))
    return;
  if (area < 0) {
    // the other winding: b and c change places
    t = bx;
    bx = cx;
    cx = t;
    t = by;
    by = cy;
    cy = t;
  }
  y0 = MAX(y0, g->cy0);
  y1 = MIN(y1, (s16)(g->cy1 - 1));
  x0 = MAX(x0, g->cx0);
  x1 = MIN(x1, (s16)(g->cx1 - 1));
  for (y = y0; y <= y1; y++)
    for (x = x0; x <= x1; x++)
      if (edge(ax, ay, bx, by, 2L * x + 1, 2L * y + 1) >= 0 &&
          edge(bx, by, cx, cy, 2L * x + 1, 2L * y + 1) >= 0 &&
          edge(cx, cy, ax, ay, 2L * x + 1, 2L * y + 1) >= 0)
        gfx_pixel(g, x, y, c);
}

// x, y, w, h cut to the clip, as ends: 0 when nothing is left
static int cut(const struct gfx *g, s16 *x0, s16 *y0, s16 *x1, s16 *y1, s16 x,
               s16 y, s16 w, s16 h) {
  *x0 = MAX(x, g->cx0);
  *y0 = MAX(y, g->cy0);
  *x1 = MIN((s16)(x + w), g->cx1);
  *y1 = MIN((s16)(y + h), g->cy1);
  return *x0 < *x1 && *y0 < *y1;
}

void gfx_dither(struct gfx *g, s16 x, s16 y, s16 w, s16 h, u8 c) {
  s16 i, j, x0, y0, x1, y1;
  u8 *p;

  // only the clipped part, the pattern still by the panel's coordinates
  if (!cut(g, &x0, &y0, &x1, &y1, x, y, w, h))
    return;
  for (j = y0; j < y1; j++) {
    i = (s16)(x0 + ((x0 + j) & 1));
    p = g->buf + (s32)(j - g->y0) * g->stride + (i - g->x0);
    for (; i < x1; i = (s16)(i + 2), p += 2)
      *p = c;
  }
}

void gfx_dots(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 step, u8 c) {
  s16 i, j, x0, y0, x1, y1, k;
  u8 *p;

  if (step < 1 || !cut(g, &x0, &y0, &x1, &y1, x, y, w, h))
    return;
  for (j = y0; j < y1; j++) {
    if (j % step)
      continue;
    // the first dot at or after x0 in this row
    k = (s16)((x0 + (j / step & 1) * (step / 2)) % step);
    i = (s16)(k ? x0 + step - k : x0);
    p = g->buf + (s32)(j - g->y0) * g->stride + (i - g->x0);
    for (; i < x1; i = (s16)(i + step), p += step)
      *p = c;
  }
}

// v / 16384 to the nearest, the same way for either sign
static s16 q14(s32 v) {
  return (s16)(v >= 0 ? (v + 8192) / 16384 : -((-v + 8192) / 16384));
}

void gfx_squiggle(struct gfx *g, s16 x, s16 y, s16 len, s16 amp, s16 per, s16 t,
                  u8 c) {
  s16 i, px = x, py = y, ny;

  if (per < 2 || !gfx_meets(g, (s16)(x - t), (s16)(y - amp - t),
                            (s16)(len + 2 * t), (s16)(2 * amp + 2 * t + 1)))
    return;
  for (i = 1; i <= len; i++) {
    ny = (s16)(y - q14((s32)amp * gfx_sin((s16)((s32)i * 1024 / per))));
    gfx_line(g, px, py, (s16)(x + i), ny, t, c);
    px = (s16)(x + i);
    py = ny;
  }
}

void gfx_sprite(struct gfx *g, s16 x, s16 y, const struct sprite *s,
                const u8 *map) {
  s16 i, j, row = (s16)((s->w + 3) / 4);
  u8 v;

  if (!gfx_meets(g, x, y, s->w, s->h))
    return;
  for (j = 0; j < s->h; j++)
    for (i = 0; i < s->w; i++) {
      v = (u8)(s->bits[j * row + i / 4] >> (6 - 2 * (i & 3)) & 3);
      if (map[v] != GFX_NONE)
        gfx_pixel(g, (s16)(x + i), (s16)(y + j), map[v]);
    }
}

void gfx_tile(struct gfx *g, s16 x, s16 y, s16 w, s16 h, const struct sprite *s,
              s16 shift, const u8 *map) {
  s16 i, j, x0, y0, x1, y1, tx, k, row = (s16)((s->w + 3) / 4);
  const u8 *b;
  u8 *p, v;

  if (!cut(g, &x0, &y0, &x1, &y1, x, y, w, h))
    return;
  for (j = y0; j < y1; j++) {
    // the row of tiles, and where in its tile x0 falls
    k = (s16)(j / s->h);
    b = s->bits + (s16)(j - k * s->h) * row;
    tx = (s16)(((s32)x0 - (s32)k * shift) % s->w);
    if (tx < 0)
      tx = (s16)(tx + s->w);
    p = g->buf + (s32)(j - g->y0) * g->stride + (x0 - g->x0);
    for (i = x0; i < x1;) {
      // most of a print is clear: four pixels of a clear byte at once
      if (!(tx & 3) && !b[tx >> 2] && i + 4 <= x1 && tx + 4 <= s->w) {
        i = (s16)(i + 4);
        p += 4;
        tx = (s16)(tx + 4 == s->w ? 0 : tx + 4);
        continue;
      }
      v = (u8)(b[tx >> 2] >> (6 - 2 * (tx & 3)) & 3);
      if (map[v] != GFX_NONE)
        *p = map[v];
      i++;
      p++;
      if (++tx == s->w)
        tx = 0;
    }
  }
}

s16 gfx_sin(s16 a) {
  u16 u = (u16)a & 1023;

  if (u < 256)
    return art_sin[u];
  if (u < 512)
    return art_sin[512 - u];
  if (u < 768)
    return (s16)-art_sin[u - 512];
  return (s16)-art_sin[1024 - u];
}

s16 gfx_cos(s16 a) { return gfx_sin((s16)(a + 256)); }

u16 gfx_isqrt(u32 v) {
  u32 r = 0, b = 1UL << 30;

  while (b > v)
    b >>= 2;
  while (b) {
    if (v >= r + b) {
      v -= r + b;
      r = (r >> 1) + b;
    } else {
      r >>= 1;
    }
    b >>= 2;
  }
  return (u16)r;
}
