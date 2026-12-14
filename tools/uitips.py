#!/usr/bin/env python3
# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""Write the 3-D panel's help into the manual, from src/ui/layout.c.

usage:
  python3 tools/uitips.py            write it into docs/ESS3D.md
  python3 tools/uitips.py --check    fail if it is stale

The panel shows a control's help when the pointer rests on it while TIPS
is ticked, or with F1: its text in lay_ctls, and for each block of the
signal-flow diagram its text in lay_flow_tips. The manual's section "The
parts of the panel" lists the same texts, a control at a time in the
panel's order, the blocks under the diagram, so that the manual says what
the panel says. This tool writes the list, from the end of the section's
first paragraph to the next heading, and tools/ess3dman.py takes the same
texts into the help file and the man page. The manual is formatted by
tools/mdfmt.py.
"""

import os
import re
import sys

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
LAYOUT = os.path.join(ROOT, "src", "ui", "layout.c")
MANUAL = os.path.join(ROOT, "docs", "ESS3D.md")
HEADING = "### The parts of the panel"
sys.path.insert(0, os.path.join(ROOT, "tools"))
import mdfmt  # noqa: E402

STRING = r'"((?:[^"\\]|\\.)*)"'


def unescape(s):
    """a C string literal's text"""
    return re.sub(r"\\(.)", r"\1", s)


def array(text, name):
    """the body of the array name, between its { and its };"""
    m = re.search(re.escape(name) + r"\[[^\]]*\]\s*=\s*\{", text)
    if not m:
        sys.exit("uitips: no %s in %s" % (name, LAYOUT))
    end = text.find("};", m.end())
    return text[m.end():end]


def controls(text):
    """(kind, label, help) of each control in lay_ctls, in order"""
    out = []
    for kind, body in re.findall(r"\{\s*(LK_\w+)\s*,([^{}]*)\}",
                                 array(text, "lay_ctls")):
        s = [unescape(x) for x in re.findall(STRING, body)]
        out.append((kind, s[0], "".join(s[1:])))
    return out


def blocks(text):
    """(label, help) of each block of the diagram in lay_flow_tips, in order"""
    out = []
    for _sect, body in re.findall(r"\{\s*(TS_\w+)\s*,([^{}]*)\}",
                                  array(text, "lay_flow_tips")):
        s = [unescape(x) for x in re.findall(STRING, body)]
        out.append((s[0], "".join(s[1:])))
    return out


def parts(text):
    """the list of the panel's parts, as markdown"""
    lines = []
    for kind, label, help_ in controls(text):
        if kind == "LK_GRAPH":
            lines.append("* The *%s* graph: %s" % (label, help_))
        else:
            lines.append("* *%s*: %s" % (label, help_))
        if kind == "LK_FLOW":
            lines.append("  Its blocks, in the order the signal meets them:")
            for blabel, bhelp in blocks(text):
                lines.append("  * *%s*: %s" % (blabel, bhelp))
    return "\n".join(lines) + "\n"


def manual():
    """docs/ESS3D.md as it should be, with LF line endings"""
    text = open(MANUAL, "rb").read().decode("ascii").replace("\r\n", "\n")
    head = text.find("\n" + HEADING + "\n")
    if head < 0:
        sys.exit("uitips: no %r in %s" % (HEADING, MANUAL))
    # the section's first paragraph stays, and the list runs to the next
    # heading
    para = text.index("\n\n", text.index("\n\n", head + 1) + 2)
    end = text.find("\n#", para)
    end = len(text) if end < 0 else end + 1
    layout = open(LAYOUT, encoding="ascii").read()
    text = text[:para] + "\n\n" + parts(layout) + "\n" + text[end:]
    return mdfmt.format_text(text, MANUAL)


def main(argv):
    new = manual()
    old = open(MANUAL, "rb").read().decode("ascii").replace("\r\n", "\n")
    if "--check" in argv:
        if old != new:
            print("docs/ESS3D.md's parts of the panel are stale: run "
                  "python3 tools/uitips.py")
            return 1
        return 0
    if old != new:
        with open(MANUAL, "wb") as f:
            f.write(new.replace("\n", "\r\n").encode("ascii"))
        print("wrote docs/ESS3D.md")
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
