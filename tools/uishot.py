#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Draw ess3d's 3-D panel on the host, as indexed PNGs.

usage: python3 tools/uishot.py [-o DIR] [STATE ...]

Builds tests/host/t_s3dui.c with the panel's drawing core (src/ui) and the
effect's model with gcc, has it draw each named state, every state when
none is named, and writes STATE.png at the panel's size and STATE_3x.png
three times as big, both with the panel's palette, and palette.png and
palette_3x.png, its colors with their numbers and RGB565 values. DIR is
out/uishot unless given.
"""
import argparse
import os
import struct
import subprocess
import sys
import tempfile
import zlib

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SRC = os.path.join(ROOT, "src")
SOURCES = ["ui/gfx.c", "ui/font.c", "ui/fontdat.c", "ui/artdat.c",
           "ui/theme.c", "ui/widget.c", "ui/graph.c", "ui/layout.c",
           "ui/panel.c", "s3dmodel.c", "s3dsim.c", "s3dstrm.c", "s3dauto.c",
           "esscat.c"]


def build(tmp):
    """t_s3dui, built into tmp"""
    exe = os.path.join(tmp, "t_s3dui")
    cmd = ["gcc", "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-DESS_HOST",
           "-I" + SRC, "-I" + os.path.join(ROOT, "tests", "host"), "-o", exe,
           os.path.join(ROOT, "tests", "host", "t_s3dui.c")]
    cmd += [os.path.join(SRC, s) for s in SOURCES] + ["-lm"]
    res = subprocess.run(cmd, capture_output=True, text=True)
    if res.returncode:
        sys.exit("gcc failed:\n" + res.stderr)
    return exe


def load(path):
    """the width, height, palette and pixels of a t_s3dui dump"""
    with open(path, "rb") as f:
        data = f.read()
    head, rest = data.split(b"\n", 1)
    magic, w, h, n = head.split()
    if magic != b"S3DUI":
        sys.exit("%s: not a dump" % path)
    w, h, n = int(w), int(h), int(n)
    return w, h, rest[:3 * n], rest[3 * n:3 * n + w * h]


def chunk(kind, data):
    crc = zlib.crc32(kind + data) & 0xFFFFFFFF
    return struct.pack(">I", len(data)) + kind + data + struct.pack(">I", crc)


def png(path, w, h, pal, px, k=1):
    """px as an indexed PNG, each pixel k by k"""
    rows = []
    for y in range(h):
        row = px[y * w:(y + 1) * w]
        if k > 1:
            row = bytes(b for b in row for _ in range(k))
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
    ap.add_argument("-o", "--out",
                    default=os.path.join(ROOT, "out", "uishot"))
    ap.add_argument("states", nargs="*")
    args = ap.parse_args()
    os.makedirs(args.out, exist_ok=True)
    with tempfile.TemporaryDirectory() as tmp:
        exe = build(tmp)
        names = args.states or subprocess.run(
            [exe, "list"], capture_output=True, text=True,
            check=True).stdout.split()
        jobs = [(n, [exe, "dump", n]) for n in names]
        jobs.append(("palette", [exe, "swatch"]))
        for name, cmd in jobs:
            raw = os.path.join(tmp, name + ".raw")
            if subprocess.run(cmd + [raw]).returncode:
                sys.exit("t_s3dui couldn't draw %s" % name)
            w, h, pal, px = load(raw)
            for k, suffix in ((1, ""), (3, "_3x")):
                out = os.path.join(args.out, name + suffix + ".png")
                png(out, w, h, pal, px, k)
                print(out)


if __name__ == "__main__":
    main()
