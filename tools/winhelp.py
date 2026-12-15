#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Write and read WinHelp 4.0 help files (.HLP), for ess3d's manual.

usage: python3 tools/winhelp.py FILE.HLP    list a help file's topics

A help file is the format of Windows 95's and 98's own help: an internal
file system whose directory is a B+ tree, with |SYSTEM (the title and the
contents topic), |FONT, |TOPIC (the topics' records in 4 KB blocks of LZ77
data), |CONTEXT (a hash of each topic's name, for jumps), |CTXOMAP (the
numbers that a program's WinHelp(HELP_CONTEXT) gives) and |TTLBTREE (the
titles). The writer keeps to what text needs: a topic is a title and
paragraphs of runs in a few fonts, with jumps to other topics, tabs and
line breaks. It writes the LZ77 data as literals and uses no phrases. The
reader reads what the writer writes, and Windows 98's own help files, which
compress their text with phrases (|PhrIndex and |PhrImage).

Notes:

A TOPICPOS is a record's place in |TOPIC: its block times 4000h, plus its
offset in the block's decompressed data, which counts the block's 12-byte
header, so a block's first record is at 0Ch.

A TOPICOFFSET, which |CONTEXT, |CTXOMAP and |TTLBTREE give, is the block of
a record times 8000h, plus the characters (each display record's
TopicLength) of the records before it that start in the same block.

Each formatting command of a paragraph ends a string of its text: the text
is the strings with a NUL after each, the closing FFh's included.

The writer starts a new block where a record wouldn't fit, so no record
crosses into the next block, and where a topic's header and first
paragraph wouldn't both fit: a topic's TOPICOFFSET is that of its first
character, which Windows 98's files give as the first paragraph's where the
header ends a block. It pads every block but the last to 4 KB, as WinHelp
reads block n at n times 4 KB.
"""

import struct
import sys
import zlib

TOPIC_BLOCK = 4096
DECOMPRESSED = 0x4000
# the most data a block of 4096 bytes holds as LZ77 literals: 9 bytes for
# every 8, after the 12-byte header
BLOCK_DATA = (TOPIC_BLOCK - 12) * 8 // 9

# fonts: the face, half points, attributes (1 bold, 2 italic) and family
# (1 modern, 2 roman, 3 swiss)
FACES = ("Arial", "Courier New")
FONTS = (
    (0, 18, 0, 3),   # F_TEXT
    (0, 18, 1, 3),   # F_BOLD
    (0, 24, 1, 3),   # F_TITLE
    (1, 18, 0, 1),   # F_CODE
    (0, 18, 2, 3),   # F_ITALIC
    (0, 20, 1, 3),   # F_HEAD
)
F_TEXT, F_BOLD, F_TITLE, F_CODE, F_ITALIC, F_HEAD = range(6)

# a paragraph's spacing, in the units of HCW's files: its left and right
# margins as Windows 98's help has them
LEFT = 12
RIGHT = 13


def ctx_hash(name):
    """a topic name's hash, as WinHelp makes it, signed"""
    h = 0
    for c in name:
        if "A" <= c <= "Z":
            x = ord(c) - ord("A") + 17
        elif "a" <= c <= "z":
            x = ord(c) - ord("a") + 17
        elif "1" <= c <= "9":
            x = ord(c) - ord("0")
        elif c == "0":
            x = 10
        elif c == ".":
            x = 12
        elif c == "_":
            x = 13
        else:
            raise ValueError("a topic name may hold A-Z, a-z, 0-9, . and _:"
                             " %r" % name)
        h = (h * 43 + x) & 0xFFFFFFFF
    return h - (1 << 32) if h & 0x80000000 else h


# --- compressed numbers -----------------------------------------------------

def cword(v):
    """compressed unsigned short"""
    if not 0 <= v < 0x8000:
        raise ValueError(v)
    return bytes([v << 1]) if v < 0x80 else struct.pack("<H", v << 1 | 1)


def cint(v):
    """compressed signed short"""
    if -0x40 <= v < 0x40:
        return bytes([(v + 0x40) << 1])
    if not -0x4000 <= v < 0x4000:
        raise ValueError(v)
    return struct.pack("<H", (v + 0x4000) << 1 | 1)


def cslong(v):
    """compressed signed long"""
    if -0x4000 <= v < 0x4000:
        return struct.pack("<H", (v + 0x4000) << 1)
    return struct.pack("<L", (v + 0x40000000) << 1 | 1)


# --- the writer -------------------------------------------------------------

class Para:
    """a paragraph: runs of ("text", font, str), ("jump", font, str,
    topic), ("br",) and ("tab",), with its indents and spacing"""

    def __init__(self, runs, left=LEFT, first=0, above=0, below=0,
                 tabs=()):
        self.runs = runs
        self.left = left
        self.first = first
        self.above = above
        self.below = below
        self.tabs = tabs

    def encode(self):
        """LinkData1 and LinkData2 of its display record"""
        strings = []
        cmds = bytearray()
        cur = []
        font = None

        def end(cmd):
            strings.append("".join(cur))
            del cur[:]
            cmds.extend(cmd)

        for run in self.runs:
            kind = run[0]
            if kind in ("text", "jump") and run[1] != font:
                font = run[1]
                end(b"\x80" + struct.pack("<h", font))
            if kind == "text":
                cur.append(run[2])
            elif kind == "jump":
                end(b"\xe3" + struct.pack("<l", ctx_hash(run[3])))
                cur.append(run[2])
                end(b"\x89")
            elif kind == "br":
                end(b"\x81")
            elif kind == "tab":
                end(b"\x83")
            else:
                raise ValueError(kind)
        end(b"\x82")
        end(b"\xff")
        link2 = b"".join(s.encode("cp1252") + b"\0" for s in strings)
        bits = 0x0010 | 0x0020
        info = bytearray()
        if self.above:
            bits |= 0x0002
        if self.below:
            bits |= 0x0004
        if self.first:
            bits |= 0x0040
        if self.tabs:
            bits |= 0x0200
        info += b"\x00\x80" + struct.pack("<HH", 0, bits)
        if self.above:
            info += cint(self.above)
        if self.below:
            info += cint(self.below)
        info += cint(self.left) + cint(RIGHT)
        if self.first:
            info += cint(self.first)
        if self.tabs:
            info += cint(len(self.tabs))
            for t in self.tabs:
                info += cword(t)
        rest = bytes(info) + bytes(cmds)
        link1 = cslong(len(rest)) + cword(len(link2)) + rest
        return link1, link2


class _Rec:
    def __init__(self, rtype, link1, link2, chars, topic):
        self.type = rtype
        self.link1 = link1
        self.link2 = link2
        self.chars = chars
        self.topic = topic
        # a topic header's LinkData1 is 28 bytes, filled in once the
        # records have their places
        self.size = 21 + (28 if link1 is None else len(link1)) + len(link2)


class HelpFile:
    """the topics of a help file, the first of them its contents"""

    def __init__(self, title):
        self.title = title
        self.topics = []
        self.names = {}
        self.numbers = {}

    def topic(self, name, title, paras, number=None):
        """a topic, which jumps reach by name and programs by number"""
        if ctx_hash(name) in self.names:
            raise ValueError("two topics hash alike: %s and %s" % (
                self.names[ctx_hash(name)], name))
        self.names[ctx_hash(name)] = name
        if number is not None:
            if number in self.numbers:
                raise ValueError("topic number %d twice" % number)
            self.numbers[number] = name
        self.topics.append((name, title, paras))

    def check(self):
        """every jump reaches a topic"""
        for name, title, paras in self.topics:
            for p in paras:
                for run in p.runs:
                    if run[0] == "jump" and \
                            ctx_hash(run[3]) not in self.names:
                        raise ValueError("%s jumps to %s, which isn't a "
                                         "topic" % (name, run[3]))

    def write(self):
        """the help file's bytes"""
        self.check()
        recs = []
        for k, (name, title, paras) in enumerate(self.topics):
            recs.append(_Rec(2, None, title.encode("cp1252") + b"\0", 0, k))
            for p in paras:
                link1, link2 = p.encode()
                if 21 + len(link1) + len(link2) > BLOCK_DATA:
                    raise ValueError("a paragraph of %s is too long for a "
                                     "block" % name)
                recs.append(_Rec(0x20, link1, link2, len(link2), k))
        # places: a new block where a record doesn't fit, or a topic's
        # header and first paragraph, whose TOPICOFFSET names the topic
        block, used, chars = 0, 0, 0
        for i, r in enumerate(recs):
            need = r.size
            if r.type == 2 and i + 1 < len(recs) and recs[i + 1].type != 2:
                need += recs[i + 1].size
            if used + need > BLOCK_DATA:
                block, used, chars = block + 1, 0, 0
            r.block = block
            r.pos = block * DECOMPRESSED + 12 + used
            r.offset = (block << 15) + chars
            used += r.size
            chars += r.chars
        nblocks = block + 1
        heads = [r for r in recs if r.type == 2]
        offset = {self.topics[r.topic][0]: r.offset for r in heads}
        # the records with their links
        data = [bytearray() for _ in range(nblocks)]
        for i, r in enumerate(recs):
            prev = recs[i - 1].pos if i else -1
            nxt = recs[i + 1].pos if i + 1 < len(recs) else -1
            if r.type == 2:
                k = heads.index(r)
                mine = [x for x in recs if x.topic == r.topic]
                scroll = mine[1].pos if len(mine) > 1 else -1
                after = heads[k + 1].pos if k + 1 < len(heads) else -1
                r.link1 = struct.pack("<7l", sum(x.size for x in mine), -1,
                                      -1, r.topic, -1, scroll, after)
            data[r.block] += struct.pack("<5lB", r.size, len(r.link2), prev,
                                         nxt, 21 + len(r.link1), r.type)
            data[r.block] += r.link1 + r.link2
        topic = bytearray()
        for b in range(nblocks):
            mine = [r for r in recs if r.block == b]
            last_link = [r for r in recs if r.block == b - 1]
            last_head = [r for r in heads if r.block < b]
            head = struct.pack(
                "<3l", last_link[-1].pos if last_link else -1, mine[0].pos,
                last_head[-1].pos if last_head else 0)
            block = head + literals(bytes(data[b]))
            if b + 1 < nblocks:
                block = block.ljust(TOPIC_BLOCK, b"\0")
            topic += block
        files = {
            "|SYSTEM": self._system(bytes(topic), offset),
            "|FONT": font_file(),
            "|TOPIC": bytes(topic),
            "|CONTEXT": btree(
                [(struct.pack("<l", ctx_hash(n)), struct.pack("<l", o))
                 for n, o in sorted(offset.items(),
                                    key=lambda x: ctx_hash(x[0]))],
                2048, b"L4", 0x0002),
            "|CTXOMAP": struct.pack("<H", len(self.numbers)) + b"".join(
                struct.pack("<ll", num, offset[name])
                for num, name in sorted(self.numbers.items())),
            "|TTLBTREE": btree(
                [(struct.pack("<l", r.offset), r.link2) for r in heads],
                2048, b"Lz", 0x0002),
        }
        return assemble(files)

    def _system(self, topic, offset):
        # a generation date from the contents, so a new file has a new one
        # and the same sources make the same file
        gen = 0x30000000 | zlib.crc32(topic) & 0x0FFFFFFF
        out = struct.pack("<HHHlH", 0x036C, 33, 1, gen, 4)
        for rtype, rdata in (
                (1, self.title.encode("cp1252") + b"\0"),
                (3, struct.pack("<l", offset[self.topics[0][0]])),
                (9, b"\0" * 8 + b"\x09\x04")):
            out += struct.pack("<HH", rtype, len(rdata)) + rdata
        return out


def literals(data):
    """data as LZ77 of literals only: a flag byte of 0 before each 8"""
    out = bytearray()
    for i in range(0, len(data), 8):
        out += b"\0" + data[i:i + 8]
    return bytes(out)


def font_file():
    out = struct.pack("<4H", len(FACES), len(FONTS), 8, 8 + 32 * len(FACES))
    for f in FACES:
        out += f.encode("cp1252").ljust(32, b"\0")
    for face, half, attr, family in FONTS:
        # 01 01 00 for both colors: the default ones, as HCW writes them
        out += struct.pack("<BBBH", attr, half, family, face)
        out += b"\x01\x01\x00\x01\x01\x00"
    return out


def btree(entries, pagesize, structure, flags):
    """a B+ tree of sorted (key, value) entries, as bytes each: leaf pages,
    and an index page over them where they are more than one"""
    leaves = [[]]
    size = 8
    for k, v in entries:
        if size + len(k) + len(v) > pagesize and leaves[-1]:
            leaves.append([])
            size = 8
        leaves[-1].append((k, v))
        size += len(k) + len(v)
    pages = []
    for i, leaf in enumerate(leaves):
        body = b"".join(k + v for k, v in leaf)
        page = struct.pack("<Hhhh", pagesize - 8 - len(body), len(leaf),
                           i - 1 if i else -1,
                           i + 1 if i + 1 < len(leaves) else -1) + body
        pages.append(page.ljust(pagesize, b"\0"))
    root, levels = 0, 1
    if len(leaves) > 1:
        # the first child in PreviousPage, then each other's first key
        body = b"".join(leaves[i][0][0] + struct.pack("<h", i)
                        for i in range(1, len(leaves)))
        if 6 + len(body) > pagesize:
            raise ValueError("a B+ tree too big for one index page")
        page = struct.pack("<Hhh", pagesize - 6 - len(body),
                           len(leaves) - 1, 0) + body
        pages.append(page.ljust(pagesize, b"\0"))
        root, levels = len(pages) - 1, 2
    head = struct.pack("<HHH16shhhhhhl", 0x293B, flags, pagesize,
                       structure.ljust(16, b"\0"), 0, 0, root, -1,
                       len(pages), levels, len(entries))
    return head + b"".join(pages)


def assemble(files):
    """the internal files after the 16-byte header, the directory last"""
    out = bytearray(16)
    where = {}
    for name in sorted(files):
        where[name] = len(out)
        out += struct.pack("<llB", len(files[name]) + 9, len(files[name]), 0)
        out += files[name]
    directory = btree(
        [(n.encode("latin-1") + b"\0", struct.pack("<l", where[n]))
         for n in sorted(files, key=lambda n: n.encode("latin-1"))],
        1024, b"z4", 0x0402)
    start = len(out)
    out += struct.pack("<llB", len(directory) + 9, len(directory), 4)
    out += directory
    struct.pack_into("<4l", out, 0, 0x00035F3F, start, -1, len(out))
    return bytes(out)


# --- the reader -------------------------------------------------------------

def lz77(data, limit):
    out = bytearray()
    i = 0
    while i < len(data) and len(out) < limit:
        flags = data[i]
        i += 1
        for bit in range(8):
            if i >= len(data) or len(out) >= limit:
                break
            if flags & 1 << bit:
                w = struct.unpack_from("<H", data, i)[0]
                i += 2
                back = (w & 0x0FFF) + 1
                for _ in range((w >> 12) + 3):
                    out.append(out[-back])
            else:
                out.append(data[i])
                i += 1
    return bytes(out[:limit])


class _In:
    def __init__(self, b):
        self.b = b
        self.i = 0

    def take(self, fmt):
        v = struct.unpack_from(fmt, self.b, self.i)
        self.i += struct.calcsize(fmt)
        return v[0] if len(v) == 1 else v

    def cword(self):
        if self.b[self.i] & 1:
            return self.take("<H") >> 1
        return self.take("<B") >> 1

    def cint(self):
        if self.b[self.i] & 1:
            return (self.take("<H") >> 1) - 0x4000
        return (self.take("<B") >> 1) - 0x40

    def cslong(self):
        if self.b[self.i] & 1:
            return (self.take("<L") >> 1) - 0x40000000
        return (self.take("<H") >> 1) - 0x4000


class Reader:
    """a help file's internal files, topics and maps"""

    def __init__(self, data):
        self.b = data
        magic, start, free, size = struct.unpack_from("<4l", data, 0)
        if magic != 0x00035F3F:
            raise ValueError("not a WinHelp file")
        if size != len(data):
            raise ValueError("the header's size is %d, the file's %d" % (
                size, len(data)))
        self.dir = dict(self.btree(start, "z"))
        self._system()
        self.phrases = self._phrases() if "|PhrIndex" in self.dir else None
        self._topics()

    def file(self, name):
        off = self.dir[name]
        reserved, used, flags = struct.unpack_from("<llB", self.b, off)
        return self.b[off + 9:off + 9 + used]

    def btree(self, off, key):
        reserved, used, flags = struct.unpack_from("<llB", self.b, off)
        d = self.b[off + 9:off + 9 + used]
        (magic, bflags, pagesize, structure, zero, splits, root, negone,
         pages, levels, entries) = struct.unpack_from("<HHH16shhhhhhl", d)
        if magic != 0x293B:
            raise ValueError("not a B+ tree")
        page = root
        for _ in range(levels - 1):
            page = struct.unpack_from("<Hhh", d, 38 + page * pagesize)[2]
        out = []
        while page != -1:
            base = 38 + page * pagesize
            free, n, prev, nxt = struct.unpack_from("<Hhhh", d, base)
            i = base + 8
            for _ in range(n):
                if key == "z":
                    e = d.index(b"\0", i)
                    k = d[i:e].decode("latin-1")
                    v = struct.unpack_from("<l", d, e + 1)[0]
                    i = e + 5
                elif key == "L4":
                    k, v = struct.unpack_from("<ll", d, i)
                    i += 8
                else:   # Lz
                    k = struct.unpack_from("<l", d, i)[0]
                    e = d.index(b"\0", i + 4)
                    v = d[i + 4:e].decode("cp1252")
                    i = e + 1
                out.append((k, v))
            page = nxt
        if len(out) != entries:
            raise ValueError("a B+ tree holds %d entries, says %d" % (
                len(out), entries))
        return out

    def _system(self):
        d = self.file("|SYSTEM")
        magic, minor, major, gen, flags = struct.unpack_from("<HHHlH", d)
        self.minor, self.flags = minor, flags
        self.title = ""
        self.contents = 0
        i = 12
        while minor > 16 and i + 4 <= len(d):
            t, n = struct.unpack_from("<HH", d, i)
            if t == 1:
                self.title = d[i + 4:i + 4 + n].split(b"\0")[0].decode(
                    "cp1252")
            elif t == 3:
                self.contents = struct.unpack_from("<l", d, i + 4)[0]
            i += 4 + n
        self.blocksize = 2048 if minor <= 16 or flags == 8 else 4096
        self.compressed = minor > 16 and flags in (4, 8)
        self.dsize = DECOMPRESSED if self.compressed else self.blocksize

    def _phrases(self):
        d = self.file("|PhrIndex")
        entries, imgsize, imgcsize = struct.unpack_from("<lxxxxll", d, 4)
        bits = struct.unpack_from("<H", d, 24)[0] & 0x0F
        stream = d[28:]
        pos = [0]

        def bit():
            k = pos[0]
            pos[0] += 1
            return stream[k >> 3] >> (k & 7) & 1

        offs = [0]
        for _ in range(entries):
            n = 1
            while bit():
                n += 1 << bits
            for i in range(bits):
                if bit():
                    n += 1 << i
            offs.append(offs[-1] + n)
        img = self.file("|PhrImage")
        if imgcsize != imgsize:
            img = lz77(img, imgsize)
        return [img[offs[i]:offs[i + 1]] for i in range(entries)]

    def _text(self, stored, n):
        if len(stored) >= n:
            return stored[:n]
        out = bytearray()
        i = 0
        while i < len(stored) and len(out) < n:
            b = stored[i]
            i += 1
            if b & 1 == 0:
                out += self.phrases[b >> 1]
            elif b & 3 == 1:
                out += self.phrases[128 + (b >> 2) * 256 + stored[i]]
                i += 1
            elif b & 7 == 3:
                out += stored[i:i + (b >> 3) + 1]
                i += (b >> 3) + 1
            elif b & 15 == 7:
                out += b" " * ((b >> 4) + 1)
            else:
                out += b"\0" * ((b >> 4) + 1)
        return bytes(out[:n])

    def _topics(self):
        d = self.file("|TOPIC")
        blocks = []
        for k in range(0, len(d), self.blocksize):
            raw = d[k:k + self.blocksize]
            body = lz77(raw[12:], self.dsize - 12) if self.compressed \
                else raw[12:]
            blocks.append((struct.unpack_from("<3l", raw), raw[:12] + body))
        self.blocks = blocks

        def read(pos, n):
            out = bytearray()
            blk, off = divmod(pos, self.dsize)
            while len(out) < n and blk < len(blocks):
                out += blocks[blk][1][off:off + n - len(out)]
                blk += 1
                off = 12
            return bytes(out)

        self.records = []
        self.topics = []
        pos = blocks[0][0][1]
        seen = set()
        cur_block, chars = None, 0
        while pos != -1:
            if pos in seen:
                raise ValueError("the records loop at %x" % pos)
            seen.add(pos)
            size, len2, prev, nxt, len1, rtype = struct.unpack(
                "<5lB", read(pos, 21))
            body = read(pos, size)
            r = dict(pos=pos, type=rtype, prev=prev, next=nxt,
                     link1=body[21:len1],
                     text=self._text(body[len1:], len2))
            blk = pos // self.dsize
            if blk != cur_block:
                cur_block, chars = blk, 0
            r["offset"] = (blk << 15) + chars
            if rtype == 2:
                self.topics.append(dict(
                    offset=r["offset"], pos=pos,
                    head=struct.unpack_from("<7l", r["link1"]),
                    title=r["text"].split(b"\0")[0].decode("cp1252"),
                    paras=[]))
            elif rtype in (0x20, 0x23):
                p = _In(r["link1"])
                p.cslong()
                chars += p.cword()
                if rtype == 0x20 and self.topics:
                    self.topics[-1]["paras"].append(
                        self.paragraph(r["link1"], r["text"]))
            self.records.append(r)
            pos = nxt

    def paragraph(self, link1, text):
        """a display record's spacing, and its text as runs"""
        p = _In(link1)
        p.cslong()
        p.cword()
        p.take("<BBH")
        bits = p.take("<H")
        out = dict(bits=bits)
        if bits & 0x0001:
            p.cslong()
        for name, bit in (("above", 2), ("below", 4), ("lines", 8),
                          ("left", 0x10), ("right", 0x20),
                          ("first", 0x40)):
            if bits & bit:
                out[name] = p.cint()
        if bits & 0x0100:
            p.take("<Bh")
        if bits & 0x0200:
            tabs = []
            for _ in range(p.cint()):
                t = p.cword()
                if t & 0x4000:
                    p.cword()
                tabs.append(t)
            out["tabs"] = tabs
        strings = text.split(b"\0")
        runs = []
        k = 0
        font = None
        while True:
            s = strings[k].decode("cp1252") if k < len(strings) else ""
            k += 1
            if s:
                runs.append(("text", font, s))
            c = p.take("<B")
            if c == 0xFF:
                break
            if c == 0x80:
                font = p.take("<h")
            elif c in (0xE2, 0xE3, 0xE6, 0xE7):
                runs.append(("jump", p.take("<l")))
            elif c == 0x89:
                runs.append(("end",))
            elif c == 0x81:
                runs.append(("br",))
            elif c == 0x82:
                runs.append(("para",))
            elif c == 0x83:
                runs.append(("tab",))
            else:
                runs.append(("cmd", c))
                break
        out["runs"] = runs
        return out

    def contexts(self):
        return dict(self.btree(self.dir["|CONTEXT"], "L4"))

    def numbers(self):
        d = self.file("|CTXOMAP")
        n = struct.unpack_from("<H", d)[0]
        return dict(struct.unpack_from("<ll", d, 2 + 8 * i)
                    for i in range(n))

    def titles(self):
        return dict(self.btree(self.dir["|TTLBTREE"], "Lz"))

    def problems(self):
        """what doesn't hold together: maps to no topic, jumps to no
        context, links that don't chain"""
        out = []
        heads = {t["offset"] for t in self.topics}
        for name, table in (("|CONTEXT", self.contexts()),
                            ("|CTXOMAP", self.numbers())):
            for k, v in table.items():
                if v not in heads:
                    out.append("%s %x: %x is no topic" % (name, k, v))
        ctx = self.contexts()
        for t in self.topics:
            for p in t["paras"]:
                for run in p["runs"]:
                    if run[0] == "jump" and run[1] not in ctx:
                        out.append("%s: a jump to %x, no such context" % (
                            t["title"], run[1] & 0xFFFFFFFF))
        for a, b in zip(self.records, self.records[1:]):
            if b["prev"] != a["pos"]:
                out.append("the record at %x says it follows %x" % (
                    b["pos"], b["prev"]))
        if self.contents not in heads:
            out.append("the contents topic %x is no topic" % self.contents)
        return out


def main(argv):
    if len(argv) != 2:
        print(__doc__.split("\n\n")[1])
        return 2
    r = Reader(open(argv[1], "rb").read())
    print("%s: %s, version %d, %d topics" % (argv[1], r.title, r.minor,
                                             len(r.topics)))
    numbers = {v: k for k, v in r.numbers().items()}
    for t in r.topics:
        print("  %08x %s%s" % (t["offset"], t["title"] or "(untitled)",
                               "  [%d]" % numbers[t["offset"]]
                               if t["offset"] in numbers else ""))
    for p in r.problems():
        print("problem:", p)
    return 1 if r.problems() else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv))
