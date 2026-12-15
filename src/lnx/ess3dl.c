/*
 * ess3d on Linux: the panel of the ES1869's 3-D effect in an X11 window or
 * on the console's framebuffer, and ess3d's commands from the command line.
 *
 * Usage:
 *   `ess3d [--x11 | --fb] [--scale N] [--card NAME] [--sim]`
 *   `ess3d [--card NAME] [--sim] --shot FILE.bmp`
 *   `ess3d [--card NAME] [--sim] --auto`
 *   `ess3d [--card NAME] [--sim] COMMAND...`
 *
 * Notes:
 *
 * Without commands it shows the panel: in X11 when DISPLAY is set, else on
 * the framebuffer. The commands are ess3d.exe's (on, off, level N, limit
 * on, monitor off, reg 54 8F, defaults, show), which src/ess3d.c runs on the
 * chip through lnxchip.c as esshw's VxD backend.
 *
 * The registers the panel's input changed are written once all the input
 * that waited is in, the last of each only, and the effect's model behind
 * the graphs is worked out after them, so that the chip and the graphs
 * follow a drag or the wheel without falling behind it. While the panel shows,
 * 5Eh, the effect's live gain, is read every LIVE_MS, and the driver's control
 * events bring changes made elsewhere at once; nothing else wakes it.
 *
 * While the panel shows and STREAM is on, a burst of STREAM_N samples of the
 * processor's output is read every STREAM_MS, 25 frames a second for the
 * scope (src/s3dstrm.h), each sample right after a rising edge of the
 * processor's clock (5Ch bit 7): in one call of the driver where it has its
 * burst ioctl (lnx_stream), else through the hwdep, 5Ch bit 5 set, then
 * reads of 5Ch until the edge and four of 5Eh, a sample a period of the
 * clock (45 us), and 5Ch put back. On X11 the frames reach the server
 * through shared memory where it has MIT-SHM (xwin.h). Writing 5Ch takes
 * the hwdep's write, so the driver's regs_write and root, as for a register
 * without a control; without them the status strip says so and the chip is
 * left alone.
 *
 * AUTO (src/s3dauto.h) steers 52h from the output as long as the panel
 * runs, shown or not: on the stream's frames while it shows with STREAM on,
 * else on a burst of AUTO_N samples every AUTO_MS. Each frame reads 50h to
 * 5Ah and the gain counter back after the writes the panel had waiting, so
 * that a change from elsewhere (alsamixer, ess3d's commands) is the
 * user's, and writes AUTO's own changes at once. A burst with more than
 * AUTO_LATE samples off the clock is not paced, which AUTO leaves alone.
 * Before its first write AUTO keeps the user's setting in ess3d.auto beside
 * ess3d.conf, with the kernel's boot id and the limit's registers as AUTO
 * set them; the next panel puts the setting back if the chip still has
 * AUTO's limit, or it is the same boot. The panel gives the setting back
 * as it ends, also on SIGINT, SIGTERM and SIGHUP. --auto runs AUTO alone,
 * without the panel, at the TARGET that ess3d.conf keeps, and prints its
 * state on stdout as its word changes and every AUTO_SAY_MS.
 *
 * TIPS, STREAM, AUTO and TARGET are kept in $XDG_CONFIG_HOME/ess3d.conf, or
 * ~/.config/ess3d.conf, as tips=, stream= and auto=, 1 or 0, and target=, in
 * tenths of a dB, read as the panel starts and for a shot, and written
 * through ess3d.conf.new when they change. A shot of a card shows AUTO off.
 *
 * --sim keeps the registers in a simulated ES1869 (src/simhw.c), set as
 * ESS's driver sets them, with 5Eh at 4 times 52h while the effect is on,
 * and its output simulated (panel_sim). --shot draws the panel once, in
 * bands, into an 8-bit BMP and ends, after LNX_SHOT_BURSTS of the output.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <errno.h>
#include <poll.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>
#include <unistd.h>

#include "ess3d.h"
#include "esshw.h"
#include "fbdev.h"
#include "lnxchip.h"
#include "lnxpanel.h"
#include "panel.h"
#include "simhw.h"
#include "theme.h"
#ifndef NO_X11
#include "xwin.h"
#endif

#define LIVE_MS 100   // 5Eh read and the panel's clock while it shows
#define BAND 64       // rows a band, as a display's back end draws
#define STREAM_MS 40  // a burst of the output read while it shows
#define STREAM_N 64   // samples a burst, 5 register reads each at least
#define AUTO_MS 100   // AUTO's frames while the stream's don't run
#define AUTO_N 64     // and their samples
#define AUTO_LATE 8   // samples off the clock a paced burst may have
#define EDGE_READS 32 // reads of 5Ch that wait for an edge, at most
#define EDGE_NS 68000 // a sample later than 1.5 periods after the last is late
#define AUTO_SAY_MS 5000 // --auto's state at least this often

static const u8 addr[S3DM_REGS] = {0x50, 0x52, 0x54, 0x56, 0x58, 0x5A};
static u8 frame[LAY_W * LAY_H];
static volatile sig_atomic_t stop;
static int sim;
static u8 raw[4 * STREAM_N];
static int stream_err;      // the last burst's error, told once
static unsigned burst_late; // the last burst's samples off the clock
static int auto_err;        // AUTO's last error, told once
static int auto_marked;     // ess3d.auto holds auto_kept
static char own_text[64];   // the status strip's text without a problem
static u8 auto_kept[2 * S3DM_REGS + 1]; // the user's registers, AUTO's, and
                                        // 1 when AUTO keeps the limit's

static void on_signal(int sig) {
  (void)sig;
  stop = 1;
}

static long now_ms(void) {
  struct timespec ts;

  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000L + ts.tv_nsec / 1000000L;
}

// the chip, through the driver or the simulation
static int reg_read(u8 reg) {
  int r50, r52;

  if (!sim)
    return lnx_read(reg);
  if (reg != 0x5E)
    return esshw_mixer_read(reg);
  r50 = esshw_mixer_read(0x50);
  r52 = esshw_mixer_read(0x52);
  return LNX_SIM_LIVE(r50, r52);
}

static int reg_write(u8 reg, u8 value) {
  if (sim)
    return esshw_mixer_write(reg, value) < 0 ? -EIO : 0;
  return lnx_write(reg, value);
}

static int read_regs(u8 *reg) {
  int i, v;

  for (i = 0; i < S3DM_REGS; i++) {
    v = reg_read(addr[i]);
    if (v < 0)
      return v;
    reg[i] = (u8)v;
  }
  return 0;
}

static int chip_open(const char *card) {
  int i, err;

  if (sim) {
    // ESS's settings, as its driver makes them when Windows starts
    simhw_reset(0x220, 0x800);
    simhw_attach();
    for (i = 0; i < S3DM_REGS; i++)
      simhw.mixer[addr[i]] = panel_defaults[i];
    return 0;
  }
  err = lnx_open(card);
  if (err < 0)
    return err;
  esshw.backend = ESSHW_VXDEXT;
  esshw.ext_call = lnx_ext_call;
  return 0;
}

static void status(struct panel *p, const char *text) {
  panel_set_status(p, text);
}

// the settings' file: 0 and its name, or -1 without a home
static int conf_path(char *b, size_t size, const char *suffix) {
  const char *xdg = getenv("XDG_CONFIG_HOME"), *home = getenv("HOME");
  int n;

  if (xdg && *xdg)
    n = snprintf(b, size, "%s/ess3d.conf%s", xdg, suffix);
  else if (home && *home)
    n = snprintf(b, size, "%s/.config/ess3d.conf%s", home, suffix);
  else
    return -1;
  return n > 0 && (size_t)n < size ? 0 : -1;
}

// TIPS and STREAM as the user left them, on unless the file says 0, and
// AUTO and TARGET, off and 0 dB unless it says otherwise
static void prefs_load(struct panel *p) {
  char path[512], line[64];
  int on = 0, target = 0;
  FILE *f;

  if (conf_path(path, sizeof(path), "") < 0 || !(f = fopen(path, "r")))
    return;
  while (fgets(line, sizeof(line), f)) {
    if (!strncmp(line, "tips=", 5))
      panel_set_tips(p, line[5] != '0');
    if (!strncmp(line, "stream=", 7))
      panel_set_stream(p, line[7] != '0');
    if (!strncmp(line, "auto=", 5))
      on = line[5] != '0';
    if (!strncmp(line, "target=", 7))
      target = atoi(line + 7);
  }
  fclose(f);
  panel_set_auto(p, on, (s16)target);
}

// and as it is now, written whole beside it and renamed over it
static void prefs_save(const struct panel *p) {
  char path[512], tmp[520];
  FILE *f;
  int ok;

  if (conf_path(path, sizeof(path), "") < 0 ||
      conf_path(tmp, sizeof(tmp), ".new") < 0)
    return;
  // its folder, made the first time
  *strrchr(tmp, '/') = 0;
  mkdir(tmp, 0700);
  conf_path(tmp, sizeof(tmp), ".new");
  f = fopen(tmp, "w");
  if (!f) {
    fprintf(stderr, "ess3d: %s: %s\n", tmp, strerror(errno));
    return;
  }
  ok = fprintf(f, "tips=%d\nstream=%d\nauto=%d\ntarget=%d\n", panel_tips(p),
               panel_stream(p), panel_auto(p), panel_target(p)) > 0;
  ok = fclose(f) == 0 && ok;
  if (!ok || rename(tmp, path) < 0) {
    fprintf(stderr, "ess3d: could not keep the panel's settings in %s\n", path);
    remove(tmp);
  }
}

// --- AUTO's marker ----------------------------------------------------------

// the kernel's boot id, "" without one
static void boot_id(char *b, size_t size) {
  FILE *f = fopen("/proc/sys/kernel/random/boot_id", "r");

  b[0] = 0;
  if (!f)
    return;
  if (!fgets(b, (int)size, f))
    b[0] = 0;
  fclose(f);
  b[strcspn(b, "\n")] = 0;
}

// the user's setting in ess3d.auto before AUTO changes the chip, and
// whenever it or AUTO's limit changes: what s3da_stop gives back, the boot,
// and the limit as AUTO set it. 0, or -1 when it couldn't be written.
// Nothing with --sim, whose chip ends with ess3d.
static int auto_mark(const struct panel *p) {
  const struct s3da *a = &p->au;
  u8 kept[sizeof(auto_kept)];
  char path[512], tmp[520], boot[64];
  FILE *f;
  int r, ok;

  if (sim)
    return 0;
  memcpy(kept, a->user, S3DM_REGS);
  memcpy(kept + S3DM_REGS, a->expect, S3DM_REGS);
  kept[S3DM_REGS + S3DM_R52] = 0; // AUTO's 52h moves: not kept
  kept[2 * S3DM_REGS] = a->limit;
  if (auto_marked && !memcmp(kept, auto_kept, sizeof(kept)))
    return 0;
  if (conf_path(path, sizeof(path), "") < 0)
    return -1;
  strcpy(strrchr(path, '/') + 1, "ess3d.auto");
  snprintf(tmp, sizeof(tmp), "%s.new", path);
  *strrchr(tmp, '/') = 0;
  mkdir(tmp, 0700);
  snprintf(tmp, sizeof(tmp), "%s.new", path);
  f = fopen(tmp, "w");
  if (!f)
    return -1;
  boot_id(boot, sizeof(boot));
  ok = fprintf(f, "boot=%s\n52=%02X\n", boot, a->user[S3DM_R52] & 0x3F) > 0;
  if (a->limit) {
    for (r = S3DM_R54; r <= S3DM_R5A; r++)
      ok = fprintf(f, "%02X=%02X\nauto%02X=%02X\n", addr[r], a->user[r],
                   addr[r], a->expect[r]) > 0 &&
           ok;
    ok = fprintf(f, "limit=%u\n", a->user[S3DM_R50] & 1) > 0 && ok;
  }
  ok = fflush(f) == 0 && fsync(fileno(f)) == 0 && ok;
  ok = fclose(f) == 0 && ok;
  if (!ok || rename(tmp, path) < 0) {
    remove(tmp);
    return -1;
  }
  memcpy(auto_kept, kept, sizeof(kept));
  auto_marked = 1;
  return 0;
}

// the chip has the user's setting back
static void auto_unmark(void) {
  char path[512];

  if (!auto_marked || conf_path(path, sizeof(path), "") < 0)
    return;
  strcpy(strrchr(path, '/') + 1, "ess3d.auto");
  remove(path);
  auto_marked = 0;
}

// the setting that AUTO left on the chip when a panel ended by force, put
// back if the chip still has AUTO's limit or this is the same boot
static void auto_put_back(void) {
  char path[512], line[96], boot[64], now[64];
  unsigned r, v, lim = 2, n = 0, kept = 0, same = 0;
  u8 regs[8], vals[8];
  int i, cur;
  FILE *f;

  if (sim || conf_path(path, sizeof(path), "") < 0)
    return;
  strcpy(strrchr(path, '/') + 1, "ess3d.auto");
  f = fopen(path, "r");
  if (!f)
    return;
  boot[0] = 0;
  boot_id(now, sizeof(now));
  while (fgets(line, sizeof(line), f)) {
    if (!strncmp(line, "boot=", 5)) {
      snprintf(boot, sizeof(boot), "%.40s", line + 5);
      boot[strcspn(boot, "\n")] = 0;
    } else if (sscanf(line, "limit=%u", &v) == 1) {
      lim = v & 1;
    } else if (sscanf(line, "auto%2x=%2x", &r, &v) == 2) {
      cur = lnx_read((u8)r);
      kept++;
      same += cur == (int)v;
    } else if (sscanf(line, "%2x=%2x", &r, &v) == 2 && n < 8 &&
               (r == 0x52 || (r >= 0x54 && r <= 0x5A && !(r & 1)))) {
      regs[n] = (u8)r;
      vals[n++] = (u8)v;
    }
  }
  fclose(f);
  if ((boot[0] && !strcmp(boot, now)) || (kept && same == kept)) {
    for (i = 0; i < (int)n; i++) {
      cur = lnx_read(regs[i]);
      // 52h's other bits as they are
      if (regs[i] == 0x52 && cur >= 0)
        vals[i] = (u8)((cur & 0xC0) | (vals[i] & 0x3F));
      reg_write(regs[i], vals[i]);
    }
    cur = lnx_read(0x50);
    if (lim < 2 && cur >= 0)
      reg_write(0x50, (u8)((cur & ~1) | lim));
    fprintf(stderr, "ess3d: the 3-D setting that AUTO had changed is put "
                    "back\n");
  }
  remove(path);
}

// the panel with the chip's registers, its live gain and the status, after
// what an AUTO ended by force left on the chip is put back
static void panel_start(struct panel *p, const char *card) {
  u8 reg[S3DM_REGS];
  char text[64];
  int v;

  panel_init(p);
  prefs_load(p);
  auto_put_back();
  p->chip = 1;
  if (read_regs(reg) == 0)
    panel_set_regs(p, reg);
  v = reg_read(0x5E);
  if (v >= 0)
    panel_set_live(p, (u8)v);
  if (sim)
    snprintf(text, sizeof(text), "%s", LNX_SIM_STATUS);
  else
    snprintf(text, sizeof(text), "ES1869 at hw:%.30s%s", card,
             lnx_live() ? "" : ", no live gain");
  status(p, text);
  snprintf(own_text, sizeof(own_text), "%s", text);
}

static long long now_ns(void) {
  struct timespec ts;

  clock_gettime(CLOCK_MONOTONIC, &ts);
  return ts.tv_sec * 1000000000LL + ts.tv_nsec;
}

// a burst of n samples of the processor's output, each right after a
// rising edge of its clock (5Ch bit 7): through the driver's burst ioctl
// (lnx_stream) where it has it; else 5Ch bit 5 set (bit 6, the hold,
// clear), reads of 5Ch until the edge, the last of which starts the
// sample's cycle, four of 5Eh, and 5Ch put back, which takes regs_write
// and root. burst_late gets the samples read without their edge, or more
// than 1.5 periods after the last; n, or -errno
static int stream_burst(u8 *r, unsigned n) {
  static int no_ioctl; // the driver answered ENOTTY: register reads alone
  int old, v = 0, err;
  unsigned i, k;
  long long t, last = 0;

  burst_late = 0;
  if (!no_ioctl) {
    v = lnx_stream(r, n, 1, &burst_late);
    if (v != -ENOTTY && v != -EINVAL)
      return v;
    no_ioctl = 1;
    v = 0;
  }
  old = lnx_read(0x5C);
  if (old < 0)
    return old;
  err = lnx_write(0x5C, (u8)((old & 0x1F) | 0x20));
  if (err < 0)
    return err;
  for (i = 0; i < n && v >= 0; i++) {
    // the clock low, then high
    for (k = 0; k < EDGE_READS && (v = lnx_read(0x5C)) >= 0 && (v & 0x80); k++)
      ;
    for (; k < EDGE_READS && (v = lnx_read(0x5C)) >= 0 && !(v & 0x80); k++)
      ;
    t = now_ns();
    if (k >= EDGE_READS || (i && t - last > EDGE_NS))
      burst_late++;
    last = t;
    for (k = 0; k < 4 && v >= 0; k++) {
      v = lnx_read(0x5E);
      r[4 * i + k] = (u8)v;
    }
  }
  err = lnx_write(0x5C, (u8)(old & 0x7F));
  return v < 0 ? v : err < 0 ? err : (int)n;
}

// the output dt ms after the last burst, from the chip or simulated; an
// error goes to the status strip, once
static int auto_frame(struct panel *p, int n, unsigned dt);

static int stream_read(struct panel *p, unsigned dt) {
  char text[64];
  int n, r;

  if (sim)
    return panel_sim(p, 1);
  n = stream_burst(raw, STREAM_N);
  if (n < 0) {
    if (n != stream_err) {
      snprintf(text, sizeof(text), "STREAM: %s",
               n == -EPERM ? "needs regs_write" : strerror(-n));
      status(p, text);
      stream_err = n;
    }
    return 0;
  }
  stream_err = 0;
  r = panel_feed(p, raw, (unsigned)n, dt);
  if (panel_auto(p))
    r |= auto_frame(p, n, dt);
  return r;
}

// the panel's pixels in a band of rows through the clip x, y, w, h
static void draw(struct panel *p, s16 x, s16 y, s16 w, s16 h) {
  struct gfx g;

  gfx_band(&g, frame, LAY_W, 0, 0, LAY_W, LAY_H);
  gfx_clip(&g, x, y, w, h);
  panel_draw(p, &g);
}

static int bmp_write(const char *file, const u8 *px, int w, int h) {
  u8 head[54], quad[4];
  FILE *f = fopen(file, "wb");
  long size = 54 + 4L * C_COUNT + (long)w * h;
  int i, y;

  if (!f)
    return -errno;
  memset(head, 0, sizeof(head));
  head[0] = 'B';
  head[1] = 'M';
  for (i = 0; i < 4; i++) {
    head[2 + i] = (u8)(size >> (8 * i));
    head[10 + i] = (u8)((54 + 4 * C_COUNT) >> (8 * i));
    head[18 + i] = (u8)(w >> (8 * i));
    head[22 + i] = (u8)(h >> (8 * i));
    head[46 + i] = (u8)(C_COUNT >> (8 * i));
  }
  head[14] = 40;
  head[26] = 1;
  head[28] = 8;
  fwrite(head, 1, sizeof(head), f);
  for (i = 0; i < C_COUNT; i++) {
    theme_rgb((u8)i, &quad[2], &quad[1], &quad[0]);
    quad[3] = 0;
    fwrite(quad, 1, 4, f);
  }
  // bottom-up rows, each of w bytes rounded up to 4
  for (y = h - 1; y >= 0; y--) {
    fwrite(px + (long)y * w, 1, (size_t)w, f);
    fwrite("\0\0\0", 1, (size_t)((4 - w % 4) % 4), f);
  }
  return fclose(f) ? -errno : 0;
}

static int shot(const char *card, const char *file) {
  struct panel p;
  struct gfx g;
  int y, err;

  panel_start(&p, card);
  // a shot never writes the chip: AUTO only on the simulated one
  if (!sim)
    panel_set_auto(&p, 0, panel_target(&p));
  // the output as it shows after a while
  for (y = 0; y < LNX_SHOT_BURSTS && panel_stream(&p); y++) {
    if (!sim) {
      struct timespec ts = {0, STREAM_MS * 1000000L};

      nanosleep(&ts, 0);
    }
    stream_read(&p, STREAM_MS);
  }
  for (y = 0; y < LAY_H; y += BAND) {
    int h = LAY_H - y < BAND ? LAY_H - y : BAND;

    gfx_band(&g, frame + (long)y * LAY_W, LAY_W, 0, (s16)y, LAY_W, (s16)h);
    panel_draw(&p, &g);
  }
  err = bmp_write(file, frame, LAY_W, LAY_H);
  if (err < 0) {
    fprintf(stderr, "ess3d: %s: %s\n", file, strerror(-err));
    return 1;
  }
  return 0;
}

static int commands(const struct ess3d_cmd *c) {
  struct ess3d_state s;
  char text[96];
  int err;

  if (c->tray || c->exit || c->measure) {
    fprintf(stderr, "ess3d: tray and measure are Windows' only\n");
    return 2;
  }
  err = ess3d_run(c, &s);
  if (err < 0) {
    fprintf(stderr, "ess3d: %s\n", esshw_strerror(err));
    return 1;
  }
  ess3d_text(&s, text, sizeof(text));
  printf("%s%s\n", text,
         err == ESS3D_MISMATCH ? " (not what was written)" : "");
  return err == ESS3D_MISMATCH ? 1 : 0;
}

// the display, whichever the panel is on
struct display {
#ifndef NO_X11
  struct xwin *xw;
#endif
  struct fbdev *fb;
};

static int display_pollfds(struct display *d, struct pollfd *pfd, int max) {
#ifndef NO_X11
  if (d->xw) {
    pfd[0].fd = xwin_fd(d->xw);
    pfd[0].events = POLLIN;
    return 1;
  }
#endif
  return fbdev_pollfds(d->fb, pfd, max);
}

static int display_event(struct display *d, struct uievt *e, int *quit,
                         int *expose, int *shown) {
#ifndef NO_X11
  if (d->xw)
    return xwin_event(d->xw, e, quit, expose, shown);
#endif
  (void)shown;
  return fbdev_event(d->fb, e, quit, expose);
}

static void display_put(struct display *d, int x, int y, int w, int h) {
#ifndef NO_X11
  if (d->xw) {
    xwin_put(d->xw, frame, LAY_W, x, y, w, h);
    return;
  }
#endif
  fbdev_put(d->fb, frame, LAY_W, x, y, w, h);
}

// the registers the panel set, written at once; while AUTO changes the
// chip, ess3d.auto keeps the user's setting first, or AUTO stops
static void write_changed(struct panel *p) {
  u8 reg[S3DM_REGS];
  char text[64];
  int m = panel_changed(p), i, err, bad = 0;

  if (!m)
    return;
  if (p->au.on && auto_mark(p) < 0) {
    // no marker, no AUTO: the user's setting stays on the chip
    panel_auto_stop(p);
    panel_set_auto(p, 0, panel_target(p));
    m |= panel_changed(p);
    status(p, "AUTO: can't write ess3d.auto");
  }
  for (i = 0; i < S3DM_REGS; i++) {
    if (!(m & (1 << i)))
      continue;
    err = reg_write(addr[i], p->reg[i]);
    if (err < 0) {
      snprintf(text, sizeof(text), "%02Xh not written: %s", addr[i],
               err == -EPERM ? "needs regs_write" : strerror(-err));
      status(p, text);
      // the panel shows what the chip has
      if (read_regs(reg) == 0)
        panel_set_regs(p, reg);
      bad = 1;
    }
  }
  if (!bad && !p->au.on)
    auto_unmark();
}

// AUTO's frame, dt ms after its last: 50h to 5Ah and the gain counter read
// back, a burst of the output unless the stream's frame brought n samples,
// and AUTO's writes at once; what the panel answers. An error goes to the
// status strip, once.
static int auto_frame(struct panel *p, int n, unsigned dt) {
  u8 reg[S3DM_REGS];
  char text[64];
  int v, r;

  if (sim)
    return n > 0 ? 0 : panel_sim(p, 1);
  v = read_regs(reg);
  if (v >= 0)
    v = reg_read(0x5E);
  if (v >= 0 && n <= 0) {
    n = stream_burst(raw, AUTO_N);
    if (n < 0)
      v = n;
  }
  if (v < 0) {
    if (v != auto_err) {
      snprintf(text, sizeof(text), "AUTO: %s",
               v == -EPERM ? "needs regs_write" : strerror(-v));
      status(p, text);
      auto_err = v;
    }
    return 0;
  }
  if (auto_err) {
    auto_err = 0;
    status(p, own_text);
  }
  // a change from elsewhere: the panel shows it, and AUTO takes it as the
  // user's
  if (memcmp(reg, p->reg, sizeof(reg)))
    panel_set_regs(p, reg);
  r = panel_auto_frame(p, raw, (unsigned)n, burst_late <= AUTO_LATE, dt, reg,
                       (u8)v);
  if (r & PANEL_REGS)
    write_changed(p);
  return r & ~PANEL_REGS;
}

static int run_panel(int x11, int scale, const char *card) {
  struct display d;
  struct panel p;
  struct pollfd pfd[16];
  struct uievt e;
  const char *why = "";
  long next_live, next_stream, last_stream, next_auto, last_auto, now, wait;
  int shown = 1, quit = 0, model = 0, regs = 0, own, n, nd, i, r, v, expose;
  s16 x, y, w, h;
  u8 reg[S3DM_REGS];

  memset(&d, 0, sizeof(d));
  panel_start(&p, card);
#ifndef NO_X11
  if (x11 && xwin_open(&d.xw, LAY_W, LAY_H, scale, &why) < 0) {
    fprintf(stderr, "ess3d: %s\n", why);
    return 1;
  }
#else
  if (x11) {
    fprintf(stderr, "ess3d: built without X11\n");
    return 1;
  }
#endif
  if (!x11 && fbdev_open(&d.fb, "/dev/fb0", LAY_W, LAY_H, scale, &why) < 0) {
    fprintf(stderr, "ess3d: /dev/fb0: %s\n", why);
    return 1;
  }
  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
  signal(SIGHUP, on_signal);
  draw(&p, 0, 0, LAY_W, LAY_H);
  while (panel_dirty(&p, &x, &y, &w, &h))
    ;
  display_put(&d, 0, 0, LAY_W, LAY_H);
  next_live = now_ms() + LIVE_MS;
  next_stream = last_stream = next_auto = last_auto = now_ms();
  while (!stop && !quit) {
    // AUTO's own frames, while the stream's don't run
    own = panel_auto(&p) && !(shown && panel_stream(&p));
    panel_auto_hidden(&p, own);
    now = now_ms();
    wait = shown ? next_live - now : -1;
    if (shown && panel_stream(&p) && next_stream - now < wait)
      wait = next_stream - now;
    if (own && (wait < 0 || next_auto - now < wait))
      wait = next_auto - now;
    if (wait < 0 && (shown || own))
      wait = 0;
    nd = display_pollfds(&d, pfd, 8);
    n = nd + lnx_pollfds(pfd + nd, 8);
    if (poll(pfd, (nfds_t)n, shown || own ? (int)wait : -1) < 0 &&
        errno != EINTR)
      break;
    now = now_ms();
    // the display's input, all that waits
    expose = 0;
    while (display_event(&d, &e, &quit, &expose, &shown)) {
      r = panel_event(&p, &e);
      if (r & PANEL_REGS)
        regs = 1;
      if (r & PANEL_PREFS)
        prefs_save(&p);
      if (r & PANEL_STREAM)
        next_stream = last_stream = now;
      if (r & PANEL_AUTO)
        next_auto = last_auto = now;
      if (r & PANEL_MODEL)
        model = 1;
      if (r & PANEL_HIDE)
        quit = 1;
    }
    // what the input set reaches the chip before AUTO reads it back
    if (regs) {
      write_changed(&p);
      regs = 0;
    }
    // changes made elsewhere
    for (i = nd; i < n; i++)
      if (pfd[i].revents) {
        if (lnx_events() && read_regs(reg) == 0)
          panel_set_regs(&p, reg);
        break;
      }
    // the live gain, and the panel's clock for its help
    if (shown && now >= next_live) {
      v = reg_read(0x5E);
      if (v >= 0)
        panel_set_live(&p, (u8)v);
      memset(&e, 0, sizeof(e));
      e.type = UI_TICK;
      e.ms = (u16)(now - next_live + LIVE_MS);
      panel_event(&p, &e);
      next_live = now + LIVE_MS;
    }
    // the output, every STREAM_MS, and AUTO's frames with it or of its own
    if (shown && panel_stream(&p) && now >= next_stream) {
      if (stream_read(&p, (unsigned)(now - last_stream)) & PANEL_MODEL)
        model = 1;
      last_stream = now;
      next_stream = now + STREAM_MS;
    } else if (own && now >= next_auto) {
      if (auto_frame(&p, 0, (unsigned)(now - last_auto)) & PANEL_MODEL)
        model = 1;
      last_auto = now;
      next_auto = now + AUTO_MS;
    }
    if (model) {
      panel_model(&p);
      model = 0;
    }
    if (expose)
      panel_mark(&p, 0, 0, LAY_W, LAY_H);
    while (panel_dirty(&p, &x, &y, &w, &h)) {
      draw(&p, x, y, w, h);
      display_put(&d, x, y, w, h);
    }
  }
  // AUTO gives the user's setting back
  if (p.au.on) {
    panel_auto_stop(&p);
    write_changed(&p);
  }
#ifndef NO_X11
  xwin_close(d.xw);
#endif
  fbdev_close(d.fb);
  return 0;
}

// two states with the same first word, as AUTO's readout gives them
static int same_word(const char *a, const char *b) {
  while (*a && *a != ' ' && *a == *b) {
    a++;
    b++;
  }
  return (!*a || *a == ' ') && (!*b || *b == ' ');
}

// AUTO without the panel, until a signal: its frames every AUTO_MS, and its
// state on stdout
static int run_auto(const char *card) {
  struct panel p;
  struct timespec ts = {0, AUTO_MS * 1000000L};
  char said[16] = "", status_said[sizeof(p.status)] = "";
  long last, now, said_at = 0;

  panel_start(&p, card);
  snprintf(status_said, sizeof(status_said), "%s", p.status);
  panel_set_auto(&p, 1, panel_target(&p));
  panel_auto_hidden(&p, 1);
  signal(SIGINT, on_signal);
  signal(SIGTERM, on_signal);
  signal(SIGHUP, on_signal);
  printf("ess3d: AUTO at %+d.%d dB on %s, until interrupted\n",
         panel_target(&p) / 10, abs(panel_target(&p)) % 10, p.status);
  last = now_ms();
  while (!stop) {
    u8 was[S3DM_REGS], kept = p.au.limit;
    int r;

    memcpy(was, p.au.expect, sizeof(was));
    nanosleep(&ts, 0);
    now = now_ms();
    auto_frame(&p, 0, (unsigned)(now - last));
    last = now;
    // what made AUTO leave the limit to the user
    for (r = 0; kept && !p.au.limit && r < S3DM_REGS; r++)
      if (p.au.expect[r] != was[r])
        printf("ess3d: %02Xh reads %02Xh, not %02Xh: the limit is the user's\n",
               addr[r], p.au.expect[r], was[r]);
    if (strcmp(status_said, p.status)) {
      snprintf(status_said, sizeof(status_said), "%s", p.status);
      printf("ess3d: %s\n", p.status);
    }
    if (same_word(said, p.auto_shown) && now - said_at < AUTO_SAY_MS)
      continue;
    snprintf(said, sizeof(said), "%s", p.auto_shown);
    said_at = now;
    printf("AUTO: %s, 52h %02Xh of %02Xh, out %d, in %d, mid %d (0.1 dB), "
           "counter %u, late %u\n",
           p.auto_shown, p.reg[S3DM_R52], p.au.ceiling, p.au.w_out, p.au.w_in,
           p.au.m_db, p.au.counter, burst_late);
    fflush(stdout);
  }
  // the user's setting back
  if (p.au.on) {
    panel_auto_stop(&p);
    write_changed(&p);
  }
  printf("ess3d: AUTO stopped, the setting given back\n");
  return 0;
}

static void usage(void) {
  fprintf(stderr,
          "usage: ess3d [--x11 | --fb] [--scale N] [--card NAME] [--sim]\n"
          "       ess3d [--card NAME] [--sim] --shot FILE.bmp\n"
          "       ess3d [--card NAME] [--sim] --auto\n"
          "       ess3d [--card NAME] [--sim] COMMAND...  "
          "(on, off, level N, limit on, show...)\n");
  exit(2);
}

int main(int argc, char **argv) {
  struct ess3d_cmd c;
  const char *card = "ES1869", *shot_file = 0;
  char line[512];
  int autonomous = 0;
  int i, x11 = -1, scale = 1, err;

  line[0] = 0;
  for (i = 1; i < argc; i++) {
    if (!strcmp(argv[i], "--x11"))
      x11 = 1;
    else if (!strcmp(argv[i], "--fb"))
      x11 = 0;
    else if (!strcmp(argv[i], "--sim"))
      sim = 1;
    else if (!strcmp(argv[i], "--scale") && i + 1 < argc)
      scale = atoi(argv[++i]);
    else if (!strcmp(argv[i], "--card") && i + 1 < argc)
      card = argv[++i];
    else if (!strcmp(argv[i], "--shot") && i + 1 < argc)
      shot_file = argv[++i];
    else if (!strcmp(argv[i], "--auto"))
      autonomous = 1;
    else if (!strcmp(argv[i], "-h") || !strcmp(argv[i], "--help"))
      usage();
    else if (strlen(line) + strlen(argv[i]) + 2 < sizeof(line)) {
      strcat(line, " ");
      strcat(line, argv[i]);
    }
  }
  if (scale < 1 || scale > 8)
    usage();
  memset(&c, 0, sizeof(c));
  if (line[0] && ess3d_parse(line, &c) < 0) {
    fprintf(stderr, "ess3d: %s\n", c.err);
    return 2;
  }
  if (c.sim)
    sim = 1;
  err = chip_open(card);
  if (err < 0) {
    fprintf(stderr, "ess3d: hw:%s: %s\n", card,
            err == -ENOENT ? "no 3-D controls (not snd-es1869?)"
                           : lnx_strerror(err));
    return 1;
  }
  if (shot_file)
    err = shot(card, shot_file);
  else if (autonomous)
    err = run_auto(card);
  else if (line[0])
    err = commands(&c);
  else
    err = run_panel(x11 < 0 ? getenv("DISPLAY") != 0 : x11, scale, card);
  if (!sim)
    lnx_close();
  return err;
}
