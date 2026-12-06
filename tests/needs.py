# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""The files a tree can leave out, and the skips of the tests that read
them: ESS's drivers (driver/), the committed binaries (build/), the patch
banks that ESFM.DRV links (esfm_patch_banks/), the MIDI files of Windows
(third_party/windows_midi) and HDPMI32i (third_party/hdpmi32i). A test
that reads one of them skips, naming the file, where the tree hasn't got
it, instead of failing.

    from needs import needs
    @needs("driver/ESFM.DRV")
    class RebuildTest(unittest.TestCase): ...
"""

import os
import unittest

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))

# ESS's drivers, which the stock builds are compared with
ESS_DRV = "driver/ES1869.DRV"
ESS_VXD = "driver/ES1869.VXD"
ESS_FM = "driver/ESFM.DRV"
# the banks that both builds of ESFM.DRV link (tools/build_esfm.py)
ESS_BANK = "esfm_patch_banks/bnk_com.bin"
SQUARE_BANK = "esfm_patch_banks/bnk_com_better_square_wave.bin"
FM_BANKS = (ESS_BANK, SQUARE_BANK)
WIN_MIDI = "third_party/windows_midi"
HDPMI = "third_party/hdpmi32i/HDPMI32i.EXE"
# the folders a tree can leave out whole
FOLDERS = ("driver", "build", "esfm_patch_banks", "docs/datasheet",
           WIN_MIDI, "third_party/hdpmi32i")


def path(rel):
    return os.path.join(ROOT, *rel.split("/"))


def missing(*rels):
    """those of the files (paths from the tree's root) it hasn't got"""
    return [r for r in rels if not os.path.exists(path(r))]


def left_out(dest):
    """True where dest, an absolute path, is in a folder of FOLDERS that
    the tree hasn't got at all"""
    rel = os.path.relpath(dest, ROOT).replace(os.sep, "/")
    return any((rel == f or rel.startswith(f + "/")) and missing(f)
               for f in FOLDERS)


def reason(*rels):
    """why a test skips, or None where every file is there"""
    gone = missing(*rels)
    if not gone:
        return None
    return "needs %s, which this tree leaves out" % ", ".join(gone)


def needs(*rels):
    """skip the test or class where the tree hasn't got one of the files"""
    why = reason(*rels)
    return unittest.skipIf(why is not None, why or "")


def need(case, *rels):
    """inside a test: skip it where the tree hasn't got one of the files"""
    why = reason(*rels)
    if why:
        case.skipTest(why)
