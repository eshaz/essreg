# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""tools/winhelp.py's help files, and build/ESS3D.HLP, ess3d's manual.

The writer's files go through the reader, which reads Windows 98's own help
files too (tested by hand on them, as they can't be part of the project):
each topic is where |CONTEXT, |CTXOMAP and |TTLBTREE say, each jump reaches
a topic, and the records chain. The manual has a topic for each section of
docs/ESS3D.md and for each part of the panel, at the numbers ess3d gives
WinHelp. With Wine and Xvfb, Wine's WinHelp opens the manual.
"""

import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
sys.path.insert(0, os.path.join(ROOT, "tools"))
import ess3dman  # noqa: E402
import winhelp as wh  # noqa: E402

HLP = os.path.join(ROOT, "build", "ESS3D.HLP")


def text_para(text, font=wh.F_TEXT):
    return wh.Para([("text", font, text)])


def runs_text(para):
    return "".join(r[2] for r in para["runs"] if r[0] == "text")


class NumbersTest(unittest.TestCase):
    def test_compressed(self):
        for v in (0, 1, 0x7F, 0x80, 0x7FFF):
            r = wh._In(wh.cword(v))
            self.assertEqual(r.cword(), v)
            self.assertEqual(r.i, 1 if v < 0x80 else 2)
        for v in (-0x4000, -0x41, -0x40, 0, 0x3F, 0x40, 0x3FFF):
            r = wh._In(wh.cint(v))
            self.assertEqual(r.cint(), v)
        for v in (-0x40000000, -0x4001, -0x4000, 0, 15, 0x3FFF, 0x4000,
                  0x3FFFFFFF):
            r = wh._In(wh.cslong(v))
            self.assertEqual(r.cslong(), v)
        # Windows 98's files: a TopicSize of 15 is 1E 80
        self.assertEqual(wh.cslong(15), b"\x1e\x80")

    def test_hash(self):
        # A-Z and a-z alike, 1-9, 0 as 10, . and _
        self.assertEqual(wh.ctx_hash("a"), 17)
        self.assertEqual(wh.ctx_hash("A"), 17)
        self.assertEqual(wh.ctx_hash("ab"), 17 * 43 + 18)
        self.assertEqual(wh.ctx_hash("0"), 10)
        self.assertEqual(wh.ctx_hash("_."), 13 * 43 + 12)
        self.assertEqual(wh.ctx_hash("contents"), wh.ctx_hash("CONTENTS"))
        with self.assertRaises(ValueError):
            wh.ctx_hash("no spaces")


class WriterTest(unittest.TestCase):
    def build(self, topics, words=40):
        h = wh.HelpFile("Test help")
        toc = [wh.Para([("text", wh.F_TITLE, "Contents")], below=4)]
        for i in range(1, topics):
            toc.append(wh.Para([("jump", wh.F_TEXT, "Topic %d" % i,
                                 "t%d" % i)]))
        h.topic("contents", "Contents", toc, number=1)
        for i in range(1, topics):
            body = [wh.Para([("text", wh.F_TITLE, "Topic %d" % i)])]
            for k in range(5):
                body.append(text_para(" ".join(["word%d" % i] * words)))
            body.append(wh.Para([("text", wh.F_TEXT, "•"), ("tab",),
                                 ("text", wh.F_BOLD, "bold"), ("br",),
                                 ("text", wh.F_CODE, "code")],
                                left=42, first=-24, tabs=(42,)))
            body.append(wh.Para([("jump", wh.F_TEXT, "Back", "contents")]))
            h.topic("t%d" % i, "Topic %d" % i, body, number=100 + i)
        return wh.Reader(h.write())

    def test_round_trip(self):
        r = self.build(40)
        self.assertEqual(r.problems(), [])
        self.assertEqual(r.title, "Test help")
        self.assertEqual(r.minor, 33)
        self.assertGreater(len(r.blocks), 4)
        self.assertEqual([t["title"] for t in r.topics],
                         ["Contents"] + ["Topic %d" % i for i in range(1, 40)])
        numbers = r.numbers()
        titles = r.titles()
        for i in range(1, 40):
            offset = numbers[100 + i]
            self.assertEqual(titles[offset], "Topic %d" % i)
            self.assertEqual(r.contexts()[wh.ctx_hash("t%d" % i)], offset)
        self.assertEqual(r.contents, numbers[1])

    def test_paragraphs(self):
        r = self.build(3)
        t = r.topics[1]
        self.assertEqual(runs_text(t["paras"][0]), "Topic 1")
        self.assertEqual(runs_text(t["paras"][1]),
                         " ".join(["word1"] * 40))
        item = t["paras"][6]
        self.assertEqual(item["left"], 42)
        self.assertEqual(item["first"], -24)
        self.assertEqual(item["tabs"], [42])
        self.assertEqual([r[0] for r in item["runs"]],
                         ["text", "tab", "text", "br", "text", "para"])
        self.assertEqual(item["runs"][0][2], "•")
        self.assertEqual([r[1] for r in item["runs"] if r[0] == "text"],
                         [wh.F_TEXT, wh.F_BOLD, wh.F_CODE])
        back = t["paras"][7]["runs"]
        self.assertEqual(back[0], ("jump", wh.ctx_hash("contents")))
        self.assertEqual(back[1][2], "Back")
        self.assertEqual(back[2], ("end",))

    def test_blocks(self):
        """no record crosses a block, a topic's header and first paragraph
        share one, and each block's header names its neighbors"""
        r = self.build(30, words=60)
        recs = r.records
        dsize = wh.DECOMPRESSED
        for k, (head, data) in enumerate(r.blocks):
            mine = [x for x in recs if x["pos"] // dsize == k]
            before = [x for x in recs if x["pos"] // dsize < k]
            heads = [x for x in before if x["type"] == 2]
            self.assertEqual(head[1], mine[0]["pos"])
            self.assertEqual(head[0], before[-1]["pos"] if before else -1)
            self.assertEqual(head[2], heads[-1]["pos"] if heads else 0)
            for x in mine:
                size = struct.unpack_from("<l", data, x["pos"] % dsize)[0]
                self.assertLessEqual(x["pos"] % dsize + size, len(data))
        for a, b in zip(recs, recs[1:]):
            if a["type"] == 2:
                self.assertEqual(a["pos"] // dsize, b["pos"] // dsize)

    def test_big_tree(self):
        """titles past a page of |TTLBTREE make two leaves and an index"""
        r = self.build(200, words=4)
        self.assertEqual(r.problems(), [])
        self.assertEqual(len(r.titles()), 200)
        d = r.file("|TTLBTREE")
        levels, entries = struct.unpack_from("<hl", d, 32)
        self.assertEqual((levels, entries), (2, 200))

    def test_refusals(self):
        h = wh.HelpFile("x")
        h.topic("a", "A", [text_para("a")])
        with self.assertRaises(ValueError):
            h.topic("A", "again", [text_para("b")])
        h.topic("b", "B", [wh.Para([("jump", wh.F_TEXT, "c", "c")])])
        with self.assertRaises(ValueError):
            h.write()
        h = wh.HelpFile("x")
        h.topic("a", "A", [text_para("w" * 4000)])
        with self.assertRaises(ValueError):
            h.write()


class ManualTest(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.r = wh.Reader(open(HLP, "rb").read())

    def test_whole(self):
        self.assertEqual(self.r.problems(), [])
        self.assertEqual(self.r.title, ess3dman.TITLE)
        self.assertEqual(self.r.contents, self.r.numbers()[1])

    def test_sections(self):
        text = open(ess3dman.MANUAL, encoding="ascii").read()
        heads = re.findall(r"^##+ (.+)$", text, re.M)
        titles = set(self.r.titles().values())
        for h in heads:
            self.assertIn(h.strip(), titles)

    def test_parts(self):
        """each part of the panel at LAY_TOPIC_CTL plus its control, each
        block of the diagram at LAY_TOPIC_BLOCK plus its block, with the
        panel's help"""
        ctl, blk = ess3dman.topic_bases()
        controls, blocks = ess3dman.panel_parts()
        numbers = self.r.numbers()
        titles = self.r.titles()
        by_offset = {t["offset"]: t for t in self.r.topics}
        for i, (kind, label, help_) in enumerate(controls):
            offset = numbers[ctl + i]
            self.assertEqual(titles[offset],
                             ess3dman.part_title(kind, label))
            body = " ".join(runs_text(p) for p in by_offset[offset]["paras"])
            self.assertIn(re.sub(r"[*`]", "", help_)[:40], body)
        for j, (label, help_) in enumerate(blocks):
            self.assertEqual(titles[numbers[blk + j]], ess3dman.nice(label))
        self.assertEqual(len(numbers), 1 + len(controls) + len(blocks))


def viewer():
    return (shutil.which("wine") and shutil.which("Xvfb") and
            shutil.which("xdotool"))


def wineserver():
    """wineserver, on the path or where Debian's packages put it"""
    for path in [shutil.which("wineserver") or "",
                 "/usr/lib/wine/wineserver",
                 "/usr/lib/x86_64-linux-gnu/wine/wineserver",
                 "/usr/lib/i386-linux-gnu/wine/wineserver"]:
        if path and os.path.exists(path):
            return path
    return None


@unittest.skipUnless(viewer(), "needs wine, Xvfb and xdotool")
class ViewerTest(unittest.TestCase):
    def test_wine_opens_it(self):
        """Wine's WinHelp opens the manual, its window named by its title"""
        with tempfile.TemporaryDirectory() as tmp:
            env = dict(os.environ, WINEDEBUG="-all", DISPLAY=":94",
                       WINEPREFIX=os.path.join(tmp, "prefix"))
            xvfb = subprocess.Popen(["Xvfb", ":94", "-screen", "0",
                                     "800x600x24", "-nolisten", "tcp"],
                                    stdout=subprocess.DEVNULL,
                                    stderr=subprocess.DEVNULL)
            try:
                time.sleep(1.5)
                shutil.copy(HLP, tmp)
                subprocess.run(["wineboot", "-i"], env=env, timeout=300,
                               stdout=subprocess.DEVNULL,
                               stderr=subprocess.DEVNULL)
                path = "Z:" + os.path.join(tmp, "ESS3D.HLP").replace(
                    "/", "\\")
                view = subprocess.Popen(["wine", "winhlp32.exe", path],
                                        env=env, stdout=subprocess.DEVNULL,
                                        stderr=subprocess.DEVNULL)
                found = b""
                deadline = time.time() + 60
                while not found and time.time() < deadline:
                    time.sleep(1)
                    found = subprocess.run(
                        ["xdotool", "search", "--name", "ess3d Help"],
                        env=env, capture_output=True).stdout.strip()
                view.kill()
                view.wait(timeout=30)
                if wineserver():
                    subprocess.run([wineserver(), "-k"], env=env)
                self.assertTrue(found, "no window of WinHelp's")
            finally:
                xvfb.kill()
                xvfb.wait(timeout=30)


if __name__ == "__main__":
    unittest.main()
