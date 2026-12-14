#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Draw the 3-D panel's face pattern into src/ui/glyphs/pattern.txt.

usage: python3 tools/uipattern.py [--preview FILE.png]

The pattern is an early-1990s print drawn for this project, in the teal and
violet of the foam-cup prints: dry-brush swashes, each in a pale tone
streaked with a deeper one of its hue, on the cards' greige, in light
tones, so that text on them reads. It is two tiles of W by H pixels, the
teal and the violet, that the panel lays over the faces of its cards, each
row of tiles SHIFT pixels to the right of the row above it, so that the
repeat runs on a slant (gfx_tile in src/ui/gfx.c lays them the same way).
Its strokes come from a seeded random number generator and plain geometry.
The file holds the result as two sprites of . (clear), 1 (the pale tone)
and 2 (the deeper one), so the build doesn't depend on this tool: run it
after changing the design, then tools/uifont.py, which puts the sprites
into src/ui/artdat.c as art_jazz_teal and art_jazz_violet.

--preview also writes FILE.png: the pattern over 256 by 192 pixels of a
card's face, three times as big.
"""
import argparse
import math
import os
import random
import struct
import sys
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
OUT = os.path.join(ROOT, "src", "ui", "glyphs", "pattern.txt")
W, H, SHIFT = 128, 96, 40  # the tile, and how far each row of tiles moves
SEED = 1992

# the face and the pattern's colors, as src/ui/theme.c has them in RGB565:
# each hue's pale tone and its deeper one
FACE = (25, 50, 24)
TEAL, VIOLET = 0, 1
COLORS = (((20, 52, 25), (17, 49, 24)), ((24, 45, 28), (22, 40, 27)))
NAMES = ("jazz_teal", "jazz_violet")


class Tile:
    """the two tiles, the teal and the violet, their pixels 0 (clear), 1
    (pale) or 2 (deep), drawn on the slanted lattice"""

    def __init__(self):
        self.px = [[[0] * W for _ in range(H)] for _hue in (TEAL, VIOLET)]

    def plot(self, hue, x, y, v):
        xi, yi = int(math.floor(x)), int(math.floor(y))
        k = yi // H
        yi -= k * H
        xi = (xi - k * SHIFT) % W
        # the deeper tone over the pale one
        if v > self.px[hue][yi][xi]:
            self.px[hue][yi][xi] = v

    def get(self, x, y):
        """the color at x, y: 0, or 1 to 4, the violet over the teal"""
        k = y // H
        y -= k * H
        x = (x - k * SHIFT) % W
        v = self.px[VIOLET][y][x]
        return 2 + v if v else self.px[TEAL][y][x]


def bezier(p0, p1, p2, t):
    """a point of the quadratic curve, and its direction there"""
    a, b, c = (1 - t) ** 2, 2 * (1 - t) * t, t * t
    x = a * p0[0] + b * p1[0] + c * p2[0]
    y = a * p0[1] + b * p1[1] + c * p2[1]
    dx = 2 * (1 - t) * (p1[0] - p0[0]) + 2 * t * (p2[0] - p1[0])
    dy = 2 * (1 - t) * (p1[1] - p0[1]) + 2 * t * (p2[1] - p1[1])
    n = math.hypot(dx, dy) or 1.0
    return x, y, dx / n, dy / n


def swash(tile, rng, hue, cx, cy, angle, length, width, bend):
    """a dry-brush stroke of hue: full where the brush lands, its bristles
    leaving streaks of the pale and the deeper tone, with gaps between them,
    and breaking up at the edges and as it runs dry"""
    ux, uy = math.cos(angle), math.sin(angle)
    p0 = (cx - ux * length / 2, cy - uy * length / 2)
    p2 = (cx + ux * length / 2, cy + uy * length / 2)
    p1 = (cx - uy * bend, cy + ux * bend)
    bristles = int(width * 1.1)
    for k in range(bristles):
        o = (k + 0.5) / bristles * 2 - 1 + rng.uniform(-0.04, 0.04)
        start = rng.uniform(0.0, 0.06) + 0.08 * o * o
        end = rng.uniform(0.62, 1.0) - 0.2 * o * o
        rough = 0.05 + 0.18 * abs(o) ** 1.5
        shade = 2 if rng.random() < 0.35 else 1
        inked = rng.random() < 0.85
        steps = int(length * 3)
        for i in range(steps + 1):
            t = start + (end - start) * i / steps
            if inked and rng.random() < rough + 0.4 * max(0.0, t - 0.5):
                inked = False
            elif not inked and rng.random() < 0.2:
                inked = True
            if not inked:
                continue
            x, y, dx, dy = bezier(p0, p1, p2, t)
            half = width / 2 * min(1.0, t / 0.07) ** 0.4 * (1 - 0.3 * t)
            tile.plot(hue, x - dy * o * half, y + dx * o * half, shade)


def draw():
    rng = random.Random(SEED)
    tile = Tile()
    deg = math.pi / 180
    # the swashes, the teal and the violet taking turns, all in one style
    for hue, cx, cy, a, length, width, bend in (
            (TEAL, 26, 20, -24, 62, 14, 7),
            (VIOLET, 96, 12, 10, 48, 11, -4),
            (TEAL, 98, 50, -14, 58, 13, -6),
            (VIOLET, 14, 58, -32, 46, 11, 4),
            (TEAL, 50, 80, 18, 56, 12, 6)):
        swash(tile, rng, hue, cx + rng.uniform(-3, 3),
              cy + rng.uniform(-3, 3), a * deg, length, width, bend)
    return tile


def text(tile):
    lines = [
        "; the 3-D panel's face pattern, made by tools/uipattern.py: . is",
        "; clear, 1 a hue's pale tone and 2 its deeper one. Each row of tiles",
        "; lies %d pixels to the right of the row above it." % SHIFT,
        "",
        "shift %d" % SHIFT]
    for hue in (TEAL, VIOLET):
        lines += ["", "sprite " + NAMES[hue]]
        for row in tile.px[hue]:
            lines.append("".join("." if v == 0 else str(v) for v in row))
    return "\n".join(lines) + "\n"


def rgb(c):
    r, g, b = c
    return bytes((r << 3 | r >> 2, g << 2 | g >> 4, b << 3 | b >> 2))


def chunk(kind, data):
    crc = zlib.crc32(kind + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", crc)


def preview(tile, path, w=256, h=192, k=3):
    pal = rgb(FACE) + b"".join(rgb(c) for hue in COLORS for c in hue)
    rows = []
    for y in range(h):
        row = bytes(tile.get(x, y) for x in range(w) for _ in range(k))
        rows += [b"\0" + row] * k
    data = (b"\x89PNG\r\n\x1a\n" +
            chunk(b"IHDR", struct.pack(">IIBBBBB", w * k, h * k, 8, 3, 0, 0,
                                       0)) +
            chunk(b"PLTE", pal) +
            chunk(b"IDAT", zlib.compress(b"".join(rows), 9)) +
            chunk(b"IEND", b""))
    with open(path, "wb") as f:
        f.write(data)


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--preview", metavar="FILE.png")
    args = ap.parse_args()
    tile = draw()
    with open(OUT, "w", newline="") as f:
        f.write(text(tile).replace("\n", "\r\n"))
    print("wrote %s" % os.path.relpath(OUT, ROOT))
    if args.preview:
        preview(tile, args.preview)
        print("wrote %s" % args.preview)
    return 0


if __name__ == "__main__":
    sys.exit(main())
