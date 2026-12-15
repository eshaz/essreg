#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Write ess3d's manual as a Windows help file and a man page.

usage:
  python3 tools/ess3dman.py            write build/ESS3D.HLP, src/lnx/ess3d.1
  python3 tools/ess3dman.py --check    fail if either is stale

The manual is docs/ESS3D.md, whose section "The parts of the panel" has
the help of each part of the 3-D panel as src/ui/layout.c holds it and the
panel shows it (tools/uitips.py writes it there), so all of them stay in
step. In the help file each section of ESS3D.md is a topic, and so is each
part of the panel and each block of its diagram, from layout.c:
ess3d opens the topic of a part with WinHelp(HELP_CONTEXT), its number
LAY_TOPIC_CTL plus the part's L_ number, or LAY_TOPIC_BLOCK plus the
block's WF_ number (src/ui/layout.h). The man page has the sections in
order, and the parts of the panel at the end.

The markdown is the plain kind the docs are written in: headings,
paragraphs, lists of * and of 1., fenced code, tables of two columns,
quotes of messages, rules of ---, and *emphasis*, **bold**, `code` and
[links] in the text. A link to a heading of the manual jumps to its topic,
and other links keep only their text. The list of the sections near the
top is for the markdown alone: the help file's contents topic lists the
sections itself, and a man page has none.
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
MANUAL = os.path.join(ROOT, "docs", "ESS3D.md")
LAYOUT_H = os.path.join(ROOT, "src", "ui", "layout.h")
HLP = os.path.join(ROOT, "build", "ESS3D.HLP")
MAN = os.path.join(ROOT, "src", "lnx", "ess3d.1")
sys.path.insert(0, os.path.join(ROOT, "tools"))
import uitips  # noqa: E402
import winhelp as wh  # noqa: E402

PARTS = "the-parts-of-the-panel"
TITLE = "ess3d Help"     # the help file's, which WinHelp's window shows
NAME = "control the 3-D effect of the ESS ES1869 sound chip"
MAN_DATE = "December 2026"
SYNOPSIS = r""".B ess3d
[\fB\-\-x11\fR | \fB\-\-fb\fR] [\fB\-\-scale\fR \fIN\fR]
[\fB\-\-card\fR \fINAME\fR] [\fB\-\-sim\fR]
.br
.B ess3d
[\fB\-\-card\fR \fINAME\fR] [\fB\-\-sim\fR] \fB\-\-shot\fR \fIFILE.bmp\fR
.br
.B ess3d
[\fB\-\-card\fR \fINAME\fR] [\fB\-\-sim\fR] \fIcommand\fR ...
"""


# --- the markdown -----------------------------------------------------------

def slug(text):
    """a heading's anchor, as GitHub makes it"""
    text = re.sub(r"[*`]", "", text).lower()
    text = re.sub(r"[^a-z0-9 -]", "", text)
    return text.replace(" ", "-")


def blocks(text):
    """the manual as blocks: ("h", level, text), ("p", text),
    ("ul", [text...]), ("ol", [text...]), ("code", [line...]),
    ("table", [[cell...]...]) and ("quote", text)"""
    lines = text.replace("\r\n", "\n").split("\n")
    out = []
    i = 0
    while i < len(lines):
        line = lines[i]
        if not line.strip():
            i += 1
        elif line.startswith("```"):
            j = i + 1
            while not lines[j].startswith("```"):
                j += 1
            out.append(("code", lines[i + 1:j]))
            i = j + 1
        elif re.fullmatch(r"-{3,}\s*", line):
            i += 1
        elif line.startswith(">"):
            quote = []
            while i < len(lines) and lines[i].startswith(">"):
                quote.append(lines[i][1:].strip())
                i += 1
            out.append(("quote", " ".join(quote)))
        elif line.startswith("#"):
            level = len(line) - len(line.lstrip("#"))
            out.append(("h", level, line[level:].strip()))
            i += 1
        elif line.startswith("|"):
            rows = []
            while i < len(lines) and lines[i].startswith("|"):
                cells = [c.strip() for c in lines[i].strip("|").split("|")]
                if not all(re.fullmatch(r":?-+:?", c) for c in cells):
                    rows.append(cells)
                i += 1
            out.append(("table", rows))
        elif re.match(r"(\*|\d+\.) ", line):
            kind = "ul" if line.startswith("*") else "ol"
            items = []
            while i < len(lines) and re.match(r"(\*|\d+\.) ", lines[i]):
                item = re.sub(r"^(\*|\d+\.) ", "", lines[i])
                i += 1
                while i < len(lines) and lines[i].startswith("  ") and \
                        lines[i].strip():
                    item += " " + lines[i].strip()
                    i += 1
                items.append(item)
            out.append((kind, items))
        else:
            para = []
            while i < len(lines) and lines[i].strip() and \
                    not re.match(r"(#|\||```|>|\* |\d+\. )", lines[i]):
                para.append(lines[i].strip())
                i += 1
            out.append(("p", " ".join(para)))
    return out


INLINE = re.compile(r"\*\*(.+?)\*\*|\*(.+?)\*|`(.+?)`|\[(.+?)\]\((.+?)\)")


def inline(text):
    """text as runs: ("text", style, str) with style "" "b" "i" or "c",
    and ("link", str, target)"""
    out = []
    pos = 0
    for m in INLINE.finditer(text):
        if m.start() > pos:
            out.append(("text", "", text[pos:m.start()]))
        if m.group(1):
            out.append(("text", "b", m.group(1)))
        elif m.group(2):
            out.append(("text", "i", m.group(2)))
        elif m.group(3):
            out.append(("text", "c", m.group(3)))
        else:
            out.append(("link", re.sub(r"[*`]", "", m.group(4)),
                        m.group(5)))
        pos = m.end()
    if pos < len(text):
        out.append(("text", "", text[pos:]))
    return out


def sections(text):
    """the title, the blocks before the first section, and each section:
    (level, title, anchor, blocks)"""
    title, intro, out = None, [], []
    for b in blocks(text):
        if b[0] == "h" and b[1] == 1:
            title = b[2]
        elif b[0] == "h":
            out.append((b[1], b[2], slug(b[2]), []))
        elif out:
            out[-1][3].append(b)
        elif not is_toc(b):
            intro.append(b)
    return title, intro, out


def is_toc(b):
    """a list of nothing but links to the manual's own headings"""
    return b[0] == "ul" and all(re.fullmatch(r"\[[^\]]+\]\(#[^)]+\)", item)
                                for item in b[1])


def own(anchor, blks):
    """a section's blocks, but for the parts of the panel only those before
    its list, which the help file and the man page make from layout.c"""
    if anchor != PARTS:
        return blks
    out = []
    for b in blks:
        if b[0] == "ul":
            break
        out.append(b)
    return out


def topic_bases():
    text = open(LAYOUT_H, encoding="ascii").read()
    ctl = int(re.search(r"#define LAY_TOPIC_CTL (\d+)", text).group(1))
    blk = int(re.search(r"#define LAY_TOPIC_BLOCK (\d+)", text).group(1))
    return ctl, blk


def panel_parts():
    """(label, help, kind) of each control, and (label, help) of each block
    of the diagram, from src/ui/layout.c"""
    text = open(uitips.LAYOUT, encoding="ascii").read()
    return uitips.controls(text), uitips.blocks(text)


def part_name(kind, label):
    """a part's topic name: the diagram's blocks, the graphs and the other
    controls apart, as LIMIT is a control, a graph and a block"""
    pre = {"block": "block_", "LK_GRAPH": "graph_"}.get(kind, "part_")
    return pre + re.sub(r"[^a-z0-9]+", "_", label.lower()).strip("_")


def nice(label):
    """a panel label in sentence case, M/S and L/R as they are"""
    words = [w.upper() if "/" in w else w for w in label.lower().split()]
    text = " ".join(words)
    return text[:1].upper() + text[1:]


def part_title(kind, label):
    if kind == "LK_GRAPH":
        return "The %s graph" % nice(label)
    return nice(label)


# --- the help file ----------------------------------------------------------

STYLE = {"": wh.F_TEXT, "b": wh.F_BOLD, "i": wh.F_ITALIC, "c": wh.F_CODE}
# spacing and indents in HCW's units of 10 twips, half a point
SPACE = 6           # above a paragraph
INDENT = 30         # a list item's text


def term_width(terms):
    """where a table's second column starts: past its widest first cell,
    at about 7 points a character of code and 5.5 of text"""
    widest = 0
    for t in terms:
        width = 0
        for r in inline(t):
            text = r[2] if r[0] == "text" else r[1]
            width += len(text) * (14 if r[0] == "text" and r[1] == "c"
                                  else 11)
        widest = max(widest, width)
    return min(270, max(90, widest + 16))


class Manual:
    def __init__(self):
        text = open(MANUAL, encoding="ascii").read()
        self.title, self.intro, self.sections = sections(text)
        self.anchors = {a: "s_" + a.replace("-", "_")
                        for _, _, a, _ in self.sections}
        self.controls, self.blocks = panel_parts()

    def runs(self, text, font=None):
        out = []
        for r in inline(text):
            if r[0] == "text":
                out.append(("text", font if font is not None
                            else STYLE[r[1]], r[2]))
                continue
            label, target = r[1], r[2]
            if target.startswith("#") and target[1:] in self.anchors:
                out.append(("jump", wh.F_TEXT, label,
                            self.anchors[target[1:]]))
            else:
                out.append(("text", font if font is not None
                            else wh.F_TEXT, label))
        return out

    def paras(self, blks):
        out = []
        for b in blks:
            if b[0] == "p":
                out.append(wh.Para(self.runs(b[1]), above=SPACE))
            elif b[0] in ("ul", "ol"):
                for n, item in enumerate(b[1], 1):
                    mark = "\u2022" if b[0] == "ul" else "%d." % n
                    out.append(wh.Para(
                        [("text", wh.F_TEXT, mark), ("tab",)] +
                        self.runs(item), left=wh.LEFT + INDENT,
                        first=-INDENT + 6, above=3,
                        tabs=(wh.LEFT + INDENT,)))
            elif b[0] == "code":
                runs = []
                for k, line in enumerate(b[1]):
                    if k:
                        runs.append(("br",))
                    runs.append(("text", wh.F_CODE, line or " "))
                out.append(wh.Para(runs, left=wh.LEFT + 12, above=SPACE))
            elif b[0] == "table":
                term = term_width([row[0] for row in b[1]])
                for k, row in enumerate(b[1]):
                    font = wh.F_BOLD if k == 0 else None
                    runs = self.runs(row[0], font) + [("tab",)] + \
                        self.runs(" ".join(row[1:]), font)
                    out.append(wh.Para(runs, left=wh.LEFT + term,
                                       first=-term, above=3,
                                       tabs=(wh.LEFT + term,)))
            elif b[0] == "quote":
                # a message or a symptom, before what to do about it
                out.append(wh.Para(self.runs(b[1], wh.F_BOLD),
                                   above=SPACE * 2))
        return out

    def title_para(self, text):
        return wh.Para([("text", wh.F_TITLE, text)], below=4)

    def helpfile(self):
        h = wh.HelpFile(TITLE)
        ctl_base, blk_base = topic_bases()
        # the contents: the introduction, and a jump to each section
        toc = [self.title_para(self.title)] + self.paras(self.intro)
        for level, title, anchor, _ in self.sections:
            left = wh.LEFT + (0 if level == 2 else INDENT)
            toc.append(wh.Para([("jump", wh.F_TEXT, title,
                                 self.anchors[anchor])],
                               left=left, above=3 if level == 3 else SPACE))
        h.topic("contents", self.title, toc, number=1)
        # each section, with jumps to its subsections, and the parts of
        # the panel under theirs
        for k, (level, title, anchor, blks) in enumerate(self.sections):
            body = [self.title_para(title)] + self.paras(own(anchor, blks))
            subs = []
            for level2, title2, anchor2, _ in self.sections[k + 1:]:
                if level2 <= level:
                    break
                subs.append(wh.Para([("jump", wh.F_TEXT, title2,
                                      self.anchors[anchor2])],
                                    above=SPACE))
            body += subs
            if anchor == PARTS:
                for i, (kind, label, _) in enumerate(self.controls):
                    body.append(wh.Para(
                        [("text", wh.F_TEXT, "\u2022"), ("tab",),
                         ("jump", wh.F_TEXT, part_title(kind, label),
                          part_name(kind, label))],
                        left=wh.LEFT + INDENT, first=-INDENT + 6, above=3,
                        tabs=(wh.LEFT + INDENT,)))
            body.append(wh.Para([("jump", wh.F_TEXT, "Contents",
                                  "contents")], above=SPACE * 2))
            h.topic(self.anchors[anchor], title, body)
        # each part, and each block of the diagram
        for i, (kind, label, help_) in enumerate(self.controls):
            body = [self.title_para(part_title(kind, label)),
                    wh.Para(self.runs(help_), above=SPACE)]
            if kind == "LK_FLOW":
                body.append(wh.Para([("text", wh.F_TEXT,
                                      "Its blocks, in the order the "
                                      "signal meets them:")], above=SPACE))
                for label2, _ in self.blocks:
                    body.append(wh.Para(
                        [("text", wh.F_TEXT, "\u2022"), ("tab",),
                         ("jump", wh.F_TEXT, nice(label2),
                          part_name("block", label2))],
                        left=wh.LEFT + INDENT, first=-INDENT + 6, above=3,
                        tabs=(wh.LEFT + INDENT,)))
            body.append(wh.Para([("jump", wh.F_TEXT, "The parts of the "
                                  "panel", self.anchors[PARTS])],
                                above=SPACE * 2))
            h.topic(part_name(kind, label), part_title(kind, label), body,
                    number=ctl_base + i)
        flow = [label for kind, label, _ in self.controls
                if kind == "LK_FLOW"][0]
        for j, (label, help_) in enumerate(self.blocks):
            body = [self.title_para(nice(label)),
                    wh.Para(self.runs(help_), above=SPACE),
                    wh.Para([("jump", wh.F_TEXT, part_title("LK_FLOW", flow),
                              part_name("LK_FLOW", flow))],
                            above=SPACE * 2)]
            h.topic(part_name("block", label), nice(label), body,
                    number=blk_base + j)
        return h.write()


# --- the man page -----------------------------------------------------------

def roff(text):
    """text with roff's backslash and the hyphens of options escaped"""
    return text.replace("\\", "\\e")


def man_runs(m, text):
    out = []
    for r in inline(text):
        if r[0] == "link":
            out.append(roff(r[1]))
        elif r[1] == "":
            out.append(roff(r[2]))
        elif r[1] == "i":
            out.append("\\fI%s\\fR" % roff(r[2]))
        else:
            out.append("\\fB%s\\fR" % roff(r[2]).replace("-", "\\-"))
    line = "".join(out)
    return "\\&" + line if line[:1] in (".", "'") else line


def man_blocks(m, blks):
    out = []
    for b in blks:
        if b[0] == "p":
            out += [".PP", man_runs(m, b[1])]
        elif b[0] in ("ul", "ol"):
            for n, item in enumerate(b[1], 1):
                out.append(".IP \\(bu 2" if b[0] == "ul"
                           else ".IP %d. 4" % n)
                out.append(man_runs(m, item))
        elif b[0] == "code":
            out += [".PP", ".RS 4", ".nf"]
            out += ["\\&" + roff(line).replace("-", "\\-")
                    for line in b[1]]
            out += [".fi", ".RE"]
        elif b[0] == "table":
            for row in b[1][1:]:
                out += [".TP", man_runs(m, row[0]),
                        man_runs(m, " ".join(row[1:]))]
        elif b[0] == "quote":
            out += [".PP", "\\fB%s\\fR" % man_runs(m, b[1])]
    return out


def manpage(m):
    out = ['.TH ESS3D 1 "%s" "essreg" "essreg Manual"' % MAN_DATE,
           ".SH NAME", "%s \\- %s" % (m.title, roff(NAME)),
           ".SH SYNOPSIS", SYNOPSIS.rstrip("\n"), ".SH DESCRIPTION"]
    out += man_blocks(m, m.intro)
    for level, title, anchor, blks in m.sections:
        out.append('.SH "%s"' % title.upper() if level == 2
                   else '.SS "%s"' % title)
        out += man_blocks(m, own(anchor, blks))
        if anchor == PARTS:
            for kind, label, help_ in m.controls:
                out += [".TP", "\\fB%s\\fR" % part_title(kind, label),
                        man_runs(m, help_)]
                if kind == "LK_FLOW":
                    for label2, help2 in m.blocks:
                        out += [".RS", ".TP", "\\fB%s\\fR" % nice(label2),
                                man_runs(m, help2), ".RE"]
    out += [".SH \"SEE ALSO\"",
            "The essreg project's docs: SPATIALIZER.md, how the effect "
            "works, and S3DMEASURE.md, how it was measured."]
    return "\n".join(out) + "\n"


def main(argv):
    m = Manual()
    files = ((HLP, m.helpfile()), (MAN, manpage(m).encode("ascii")))
    stale = []
    for path, data in files:
        old = open(path, "rb").read() if os.path.exists(path) else None
        if old == data:
            continue
        stale.append(os.path.relpath(path, ROOT))
        if "--check" not in argv:
            with open(path, "wb") as f:
                f.write(data)
            print("wrote", os.path.relpath(path, ROOT))
    if "--check" in argv and stale:
        print("stale: %s: run python3 tools/ess3dman.py" % ", ".join(stale))
        return 1
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
