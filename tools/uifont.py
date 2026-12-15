#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Make the 3-D panel's fonts and icons from src/ui/glyphs.

usage: python3 tools/uifont.py [--check]

Reads small.txt, label.txt, title.txt and tiny.txt (fonts), icons.txt
(sprites) and pattern.txt (the face's pattern, which tools/uipattern.py
draws) and writes src/ui/fontdat.c and src/ui/artdat.c, which also holds
the sine table the drawing uses. --check only reports whether the two files
are current.
"""
import argparse
import math
import os
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
GLYPHS = os.path.join(ROOT, "src", "ui", "glyphs")
FONTS = ("small", "label", "title", "tiny")
FIRST, COUNT = 32, 95
HEADER = """/*
 * {what}.
 *
 * Made by tools/uifont.py from src/ui/glyphs: don't edit it, change the
 * glyphs and run the tool again.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
"""


def parse(path):
    """the file's settings and its glyphs or sprites, by name"""
    sets, items, name, rows = {}, {}, None, []

    def done():
        if name is not None:
            if not rows:
                sys.exit("%s: %s has no rows" % (path, name))
            if any(len(r) != len(rows[0]) for r in rows):
                sys.exit("%s: %s has rows of different widths" % (path, name))
            items[name] = list(rows)

    with open(path) as f:
        for line in f:
            line = line.rstrip("\r\n")
            if not line or line.startswith(";"):
                continue
            word, _, rest = line.partition(" ")
            if word in ("glyph", "sprite"):
                done()
                name, rows = rest, []
            elif word in ("font", "height", "base", "gap", "shift"):
                sets[word] = rest
            elif name is not None:
                rows.append(line)
            else:
                sys.exit("%s: a row before any glyph: %r" % (path, line))
    done()
    return sets, items


def char_of(name):
    return " " if name == "space" else name


def table(kind, name, values, per_line=12, fmt="%d"):
    """a C array, its rows within 80 columns"""
    widest = max(len(fmt % v) for v in values)
    per_line = max(1, min(per_line, 76 // (widest + 2)))
    out = ["static const %s %s[%d] = {" % (kind, name, len(values))]
    for i in range(0, len(values), per_line):
        out.append("    " + ", ".join(fmt % v for v in values[i:i + per_line])
                   + ",")
    out[-1] = out[-1].rstrip(",")
    out.append("};")
    return out


def font_c(fname):
    sets, glyphs = parse(os.path.join(GLYPHS, fname + ".txt"))
    height, base, gap = int(sets["height"]), int(sets["base"]), int(sets["gap"])
    widths, offs, bits = [0] * COUNT, [0] * COUNT, []
    for name, rows in glyphs.items():
        ch = char_of(name)
        if len(ch) != 1 or not FIRST <= ord(ch) < FIRST + COUNT:
            sys.exit("%s: glyph %r isn't a printable character" % (fname, name))
        if len(rows) > height:
            sys.exit("%s: glyph %r has more than %d rows" % (fname, name, height))
        rows = rows + ["." * len(rows[0])] * (height - len(rows))
        i = ord(ch) - FIRST
        widths[i] = len(rows[0])
        offs[i] = len(bits)
        for r in rows:
            if set(r) - set("#."):
                sys.exit("%s: glyph %r has a row of other than # and ." %
                         (fname, name))
            v = int(r.replace("#", "1").replace(".", "0"), 2)
            nbytes = (len(r) + 7) // 8
            v <<= nbytes * 8 - len(r)
            bits += list(v.to_bytes(nbytes, "big"))
    out = table("u8", fname + "_width", widths)
    out += table("u16", fname + "_offs", offs, 10)
    out += table("u8", fname + "_bits", bits, 12, "0x%02X")
    out.append("const struct font font_%s = {%d, %d, %d, %d, %d," %
               (fname, height, base, FIRST, COUNT, gap))
    out.append("    %s_width, %s_offs, %s_bits};" % (fname, fname, fname))
    return out


def sprite_c(name, rows):
    data = []
    for r in rows:
        if set(r) - set(".123"):
            sys.exit("icons: sprite %r has a row of other than . and 1 to 3" %
                     name)
        vals = [0 if c == "." else int(c) for c in r]
        vals += [0] * (-len(vals) % 4)
        for i in range(0, len(vals), 4):
            data.append(vals[i] << 6 | vals[i + 1] << 4 | vals[i + 2] << 2 |
                        vals[i + 3])
    out = table("u8", name + "_bits", data, 12, "0x%02X")
    out.append("const struct sprite art_%s = {%d, %d, %s_bits};" %
               (name, len(rows[0]), len(rows), name))
    return out


def crlf(lines):
    return "\r\n".join(lines) + "\r\n"


def make():
    fonts = HEADER.format(what="The 3-D panel's fonts").splitlines()
    fonts += ["", '#include "font.h"', "", "// clang-format off"]
    for f in FONTS:
        fonts += font_c(f) + [""]
    fonts[-1] = "// clang-format on"
    art = HEADER.format(what="The 3-D panel's icons and sine table")
    art = art.splitlines() + ["", '#include "artdat.h"', "",
                              "// clang-format off"]
    sines = [round(16384 * math.sin(2 * math.pi * i / 1024))
             for i in range(257)]
    art += [line.replace("static const", "const")
            for line in table("s16", "art_sin", sines, 12)] + [""]
    _sets, sprites = parse(os.path.join(GLYPHS, "icons.txt"))
    for name in sorted(sprites):
        art += sprite_c(name, sprites[name]) + [""]
    sets, sprites = parse(os.path.join(GLYPHS, "pattern.txt"))
    for name in sorted(sprites):
        art += sprite_c(name, sprites[name]) + [""]
    art += ["const s16 art_jazz_shift = %d;" % int(sets["shift"]), ""]
    art[-1] = "// clang-format on"
    return {os.path.join(ROOT, "src", "ui", "fontdat.c"): crlf(fonts),
            os.path.join(ROOT, "src", "ui", "artdat.c"): crlf(art)}


def main():
    ap = argparse.ArgumentParser(description=__doc__.split("\n")[0])
    ap.add_argument("--check", action="store_true")
    args = ap.parse_args()
    stale = 0
    for path, text in make().items():
        old = None
        if os.path.exists(path):
            with open(path, newline="") as f:
                old = f.read()
        if old == text:
            continue
        stale += 1
        if args.check:
            print("%s is not current" % os.path.relpath(path, ROOT))
        else:
            with open(path, "w", newline="") as f:
                f.write(text)
            print("wrote %s" % os.path.relpath(path, ROOT))
    return 1 if args.check and stale else 0


if __name__ == "__main__":
    sys.exit(main())
