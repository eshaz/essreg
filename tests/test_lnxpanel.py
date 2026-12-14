# (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
#
# Licensed under GPL Version 3.0
"""ess3d on Linux (src/lnx): it builds, its commands run on the simulated
chip, --auto steers it and gives the setting back, its BMP of the panel
has the pixels that the core draws in one piece (tests/host/lnxref.c),
and in an X11 window under Xvfb the panel shows the same pixels, and a
notch of the wheel over the LEVEL slider moves 52h one step and the panel
with it.

usage: python3 -m unittest tests.test_lnxpanel   (needs gcc and libasound;
the window's part needs libX11, Xvfb, xdotool and xwd)
"""

import os
import shutil
import signal
import subprocess
import tempfile
import time
import unittest

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
SRC = os.path.join(ROOT, "src")
UI = ["gfx.c", "font.c", "fontdat.c", "artdat.c", "theme.c", "widget.c",
      "graph.c", "layout.c", "panel.c"]


def have(*names):
    return all(shutil.which(n) for n in names)


def header(path):
    return any(os.path.exists(os.path.join(d, path))
               for d in ("/usr/include", "/usr/local/include"))


def read_ref(path):
    """t_s3dui's format: the size, the palette and the pixels"""
    with open(path, "rb") as f:
        data = f.read()
    head, rest = data.split(b"\n", 1)
    _tag, w, h, n = head.split()
    w, h, n = int(w), int(h), int(n)
    pal = [tuple(rest[3 * i:3 * i + 3]) for i in range(n)]
    px = rest[3 * n:3 * n + w * h]
    return w, h, [pal[v] for v in px]


def read_bmp(path):
    """an 8-bit BMP, bottom-up: the size and each pixel's RGB"""
    with open(path, "rb") as f:
        d = f.read()

    def u32(o):
        return int.from_bytes(d[o:o + 4], "little")

    off, w, h, used = u32(10), u32(18), u32(22), u32(46)
    pal = [(d[54 + 4 * i + 2], d[54 + 4 * i + 1], d[54 + 4 * i])
           for i in range(used)]
    stride = (w + 3) & ~3
    out = []
    for y in range(h):
        row = d[off + (h - 1 - y) * stride:off + (h - 1 - y) * stride + w]
        out += [pal[v] for v in row]
    return w, h, out


def read_xwd(path):
    """an xwd dump of a 24 or 32-bit TrueColor window: the size and RGB"""
    with open(path, "rb") as f:
        d = f.read()

    def u32(o):
        return int.from_bytes(d[o:o + 4], "big")

    head = u32(0)
    w, h = u32(16), u32(20)
    order, bpp, line = u32(28), u32(44), u32(48)
    ncolors = u32(76)
    masks = u32(56), u32(60), u32(64)
    data = d[head + ncolors * 12:]
    step = bpp // 8
    shifts = [(m & -m).bit_length() - 1 for m in masks]
    out = []
    for y in range(h):
        row = data[y * line:y * line + w * step]
        for x in range(w):
            b = row[x * step:x * step + step]
            v = int.from_bytes(b, "little" if order == 0 else "big")
            out.append(tuple((v & m) >> s for m, s in zip(masks, shifts)))
    return w, h, out


@unittest.skipUnless(have("gcc", "make") and header("alsa/asoundlib.h"),
                     "needs gcc, make and libasound's headers")
class LinuxPanelTest(unittest.TestCase):

    @classmethod
    def setUpClass(cls):
        cls.tmp = tempfile.mkdtemp(prefix="lnxpanel")
        cls.x11 = header("X11/Xlib.h")
        args = ["make", "-s", "-C", os.path.join(SRC, "lnx"),
                "BUILD=" + os.path.join(cls.tmp, "build")]
        if not cls.x11:
            args.append("NO_X11=1")
        subprocess.run(args, check=True)
        cls.exe = os.path.join(cls.tmp, "build", "ess3d")
        cls.ref = os.path.join(cls.tmp, "lnxref")
        subprocess.run(
            ["gcc", "-std=gnu99", "-Wall", "-Wextra", "-Werror", "-DESS_HOST",
             "-I" + SRC, "-I" + os.path.join(SRC, "ui"),
             "-I" + os.path.join(SRC, "lnx"), "-o", cls.ref,
             os.path.join(HERE, "host", "lnxref.c")] +
            [os.path.join(SRC, "ui", n) for n in UI] +
            [os.path.join(SRC, n) for n in ("s3dmodel.c", "s3dsim.c",
                                            "s3dstrm.c", "s3dauto.c",
                                            "esscat.c")] +
            ["-lm"],
            check=True)

    @classmethod
    def tearDownClass(cls):
        shutil.rmtree(cls.tmp, ignore_errors=True)

    def conf(self, name):
        """a folder of its own for ess3d.conf, as XDG_CONFIG_HOME"""
        path = os.path.join(self.tmp, "conf-" + name)
        os.makedirs(path, exist_ok=True)
        return path

    def run_exe(self, *args, conf=None, **kw):
        env = dict(os.environ, XDG_CONFIG_HOME=conf or self.conf("none"))
        return subprocess.run([self.exe] + list(args), capture_output=True,
                              text=True, timeout=30, env=env, **kw)

    def ref_image(self, level=None, tips=True, stream=True):
        path = os.path.join(self.tmp, "ref-%s-%d-%d" % (level, tips, stream))
        args = [level or "3F"] + ([] if tips else ["notips"]) + \
            ([] if stream else ["nostream"])
        subprocess.run([self.ref, path] + args, check=True)
        return read_ref(path)

    def test_commands(self):
        """ess3d's commands run on the simulated chip"""
        cases = (("show", "3-D on, level 63 of 63"),
                 ("level 40", "3-D on, level 40 of 63"),
                 ("off limit on", "3-D off, level 63 of 63, limit on"),
                 ("level -10", "3-D on, level 53 of 63"),
                 ("hold", "3-D on, held in reset, level 63 of 63"))
        for line, want in cases:
            r = self.run_exe("--sim", *line.split())
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertEqual(r.stdout.strip(), want, line)
        r = self.run_exe("--sim", "nonsense")
        self.assertEqual(r.returncode, 2)

    def test_shot(self):
        """the BMP of --shot, drawn in bands, has the core's pixels"""
        path = os.path.join(self.tmp, "shot.bmp")
        r = self.run_exe("--sim", "--shot", path)
        self.assertEqual(r.returncode, 0, r.stderr)
        self.assertEqual(read_bmp(path), self.ref_image())

    def test_auto(self):
        """--auto steers the simulated chip at the TARGET that ess3d.conf
        keeps, says its state, and gives the setting back on SIGINT"""
        conf = self.conf("auto")
        with open(os.path.join(conf, "ess3d.conf"), "w") as f:
            f.write("auto=0\ntarget=-30\n")
        env = dict(os.environ, XDG_CONFIG_HOME=conf)
        p = subprocess.Popen([self.exe, "--sim", "--auto"], env=env,
                             stdout=subprocess.PIPE, stderr=subprocess.PIPE,
                             text=True)
        time.sleep(4)
        p.send_signal(signal.SIGINT)
        out, err = p.communicate(timeout=10)
        self.assertEqual(p.returncode, 0, err)
        lines = out.splitlines()
        self.assertTrue(lines[0].startswith("ess3d: AUTO at -3.0 dB"), out)
        self.assertTrue(any(x.startswith("AUTO: WAIT") for x in lines), out)
        self.assertTrue(any(x.startswith(("AUTO: STEER", "AUTO: HOLD"))
                            for x in lines), out)
        self.assertEqual(lines[-1], "ess3d: AUTO stopped, the setting given "
                         "back")
        # the simulated chip ends with ess3d: no marker is kept
        self.assertFalse(os.path.exists(os.path.join(conf, "ess3d.auto")))

    @unittest.skipUnless(have("Xvfb", "xdotool", "xwd"),
                         "needs Xvfb, xdotool and xwd")
    def test_window(self):
        """the X11 window shows the core's pixels, and the wheel moves 52h"""
        if not self.x11:
            self.skipTest("built without X11")
        disp = ":%d" % (90 + os.getpid() % 50)
        conf = self.conf("window")
        # STREAM off, so that the panel holds still to be compared
        with open(os.path.join(conf, "ess3d.conf"), "w") as f:
            f.write("stream=0\n")
        env = dict(os.environ, DISPLAY=disp, XDG_CONFIG_HOME=conf)
        xvfb = subprocess.Popen(["Xvfb", disp, "-screen", "0", "640x480x24",
                                 "-nolisten", "tcp"],
                                stdout=subprocess.DEVNULL,
                                stderr=subprocess.DEVNULL)
        panel = None
        try:
            for _i in range(50):
                if subprocess.run(["xdotool", "getmouselocation"], env=env,
                                  capture_output=True).returncode == 0:
                    break
                time.sleep(0.1)
            panel = subprocess.Popen([self.exe, "--sim", "--x11"], env=env)
            win = subprocess.run(
                ["xdotool", "search", "--sync", "--onlyvisible", "--name",
                 "^ess3d$"], env=env, capture_output=True, text=True,
                timeout=20).stdout.split()[0]
            # the pointer outside the window, the panel at rest
            subprocess.run(["xdotool", "mousemove", "600", "460"], env=env,
                           check=True)
            time.sleep(0.5)
            self.assertEqual(self.capture(win, env),
                             self.ref_image(stream=False))
            # a notch toward the user over LEVEL: 52h 3Fh to 3Eh
            where = subprocess.run([self.ref, "--where"], capture_output=True,
                                   text=True, check=True).stdout.split()
            subprocess.run(["xdotool", "mousemove", "--window", win] + where,
                           env=env, check=True)
            time.sleep(0.2)
            subprocess.run(["xdotool", "click", "5"], env=env, check=True)
            time.sleep(0.2)
            subprocess.run(["xdotool", "mousemove", "600", "460"], env=env,
                           check=True)
            time.sleep(0.5)
            self.assertEqual(self.capture(win, env),
                             self.ref_image("3E", stream=False))
            # TIPS clicked off: it shows, ess3d keeps it, and the next
            # ess3d starts with it
            where = subprocess.run([self.ref, "--where", "tips"],
                                   capture_output=True, text=True,
                                   check=True).stdout.split()
            subprocess.run(["xdotool", "mousemove", "--window", win] + where,
                           env=env, check=True)
            time.sleep(0.2)
            subprocess.run(["xdotool", "click", "1"], env=env, check=True)
            time.sleep(0.2)
            subprocess.run(["xdotool", "mousemove", "600", "460"], env=env,
                           check=True)
            time.sleep(0.5)
            self.assertEqual(self.capture(win, env),
                             self.ref_image("3E", tips=False, stream=False))
            with open(os.path.join(conf, "ess3d.conf")) as f:
                self.assertEqual(f.read(), "tips=0\nstream=0\nauto=0\ntarget=0\n")
            path = os.path.join(self.tmp, "notips.bmp")
            r = self.run_exe("--sim", "--shot", path, conf=conf)
            self.assertEqual(r.returncode, 0, r.stderr)
            self.assertEqual(read_bmp(path),
                             self.ref_image(tips=False, stream=False))
        finally:
            if panel:
                panel.terminate()
                panel.wait(timeout=10)
            xvfb.terminate()
            xvfb.wait(timeout=10)

    def capture(self, win, env):
        path = os.path.join(self.tmp, "win.xwd")
        subprocess.run(["xwd", "-silent", "-id", win, "-out", path], env=env,
                       check=True)
        return read_xwd(path)


if __name__ == "__main__":
    unittest.main()
