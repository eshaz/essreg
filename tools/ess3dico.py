#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Write the tray icons of ess3d: src/win/ess3doff.ico, ess3don.ico and
ess3dl1.ico to ess3dl5.ico, and the Linux panel's menu icon, the cube that
is on, as src/lnx/icons/ess3d-16.png, -32.png and -48.png.

usage: ess3dico.py

Each is a small cube, its outline black, in the colors of Windows 98's
bevels, as the system's own tray icons are: the top and the front take the
state's colors, and the right side is the bevel's shadow, gray in all of
them. While the effect is off the top is the highlight, white, and the front
the face, silver. While it is on the front is green, and while the limit
holds the effect down it is five steps from yellow-green through yellow,
amber and orange to red as it holds the effect further down (ess3dtr.c picks
them). The ground is clear, so the tray shows through. Each icon carries its
own 16-entry palette.
"""

import os
import struct
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# 16 x 16: K the outline, T the top, L the front, R the right side, and a
# period the clear ground; the 32 x 32 image is the same doubled, so that the
# tray's shrinking of the 32 x 32 one (16-bit programs only load that size)
# gives back this one
ART = [
    "................",
    ".......KK.......",
    ".....KKTTKK.....",
    "...KKTTTTTTKK...",
    ".KKTTTTTTTTTTKK.",
    ".KLKKTTTTTTKKRK.",
    ".KLLLKKTTKKRRRK.",
    ".KLLLLLKKRRRRRK.",
    ".KLLLLLKRRRRRRK.",
    ".KLLLLLKRRRRRRK.",
    ".KLLLLLKRRRRRRK.",
    ".KKLLLLKRRRRRKK.",
    "...KKLLKRRRKK...",
    ".....KKKRKK.....",
    ".......KK.......",
    "................",
]

SHADE = (128, 128, 128)  # the bevel's shadow: the right side of every icon

# each icon's name, its top and its front
ICONS = [
    ("ess3doff.ico", (255, 255, 255), (192, 192, 192)),
    ("ess3don.ico", (140, 230, 140), (0, 200, 0)),
    ("ess3dl1.ico", (217, 244, 140), (170, 230, 0)),
    ("ess3dl2.ico", (255, 242, 140), (255, 230, 0)),
    ("ess3dl3.ico", (255, 211, 140), (255, 170, 0)),
    ("ess3dl4.ico", (255, 166, 140), (255, 110, 0)),
    ("ess3dl5.ico", (255, 140, 140), (255, 0, 0)),
]

# palette indexes: the outline, the top, the front and the right side
K, T, L, R = 0, 1, 2, 3
INDEX = {"K": K, "T": T, "L": L, "R": R, ".": K}


def image(size, top, front):
    """BITMAPINFOHEADER, palette, 4-bit color bits and the AND mask."""
    k = size // 16
    rows = [[ART[y // k][x // k] for x in range(size)] for y in range(size)]
    xor = bytearray()
    mask = bytearray()
    for row in reversed(rows):  # bottom-up
        idx = [INDEX[c] for c in row]
        line = bytes((idx[i] << 4) | idx[i + 1] for i in range(0, size, 2))
        xor += line + bytes(-len(line) % 4)
        bits = 0
        line = bytearray()
        for i, c in enumerate(row):
            bits = (bits << 1) | (c == ".")  # 1 = transparent
            if i % 8 == 7:
                line.append(bits)
                bits = 0
        mask += line + bytes(-len(line) % 4)
    head = struct.pack("<IiiHHIIiiII", 40, size, 2 * size, 1, 4, 0,
                       len(xor) + len(mask), 0, 0, 16, 0)
    pal = [(0, 0, 0), top, front, SHADE] + [(0, 0, 0)] * 12
    return head + b"".join(bytes((b, g, r, 0)) for r, g, b in pal) + \
        bytes(xor) + bytes(mask)


def ico(top, front):
    images = [image(s, top, front) for s in (32, 16)]
    out = struct.pack("<HHH", 0, 1, len(images))
    offset = 6 + 16 * len(images)
    for s, data in zip((32, 16), images):
        out += struct.pack("<BBBBHHII", s, s, 16, 0, 1, 4, len(data), offset)
        offset += len(data)
    return out + b"".join(images)


def png(size, top, front):
    """the cube at size pixels, an RGBA PNG whose ground is clear"""
    k = size // 16
    color = {"K": (0, 0, 0, 255), "T": top + (255,), "L": front + (255,),
             "R": SHADE + (255,), ".": (0, 0, 0, 0)}
    raw = bytearray()
    for y in range(size):
        raw.append(0)  # no filter
        for x in range(size):
            raw += bytes(color[ART[y // k][x // k]])

    def chunk(kind, data):
        return (struct.pack(">I", len(data)) + kind + data +
                struct.pack(">I", zlib.crc32(kind + data) & 0xFFFFFFFF))
    head = struct.pack(">IIBBBBB", size, size, 8, 6, 0, 0, 0)
    return (b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", head) +
            chunk(b"IDAT", zlib.compress(bytes(raw), 9)) +
            chunk(b"IEND", b""))


def main():
    for name, top, front in ICONS:
        path = os.path.join(ROOT, "src", "win", name)
        with open(path, "wb") as f:
            f.write(ico(top, front))
        print(os.path.relpath(path, ROOT))
    _name, top, front = ICONS[1]
    os.makedirs(os.path.join(ROOT, "src", "lnx", "icons"), exist_ok=True)
    for size in (16, 32, 48):
        path = os.path.join(ROOT, "src", "lnx", "icons",
                            "ess3d-%d.png" % size)
        with open(path, "wb") as f:
            f.write(png(size, top, front))
        print(os.path.relpath(path, ROOT))


if __name__ == "__main__":
    main()
