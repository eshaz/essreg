/*
 * The 3-D panel on the console's framebuffer, see fbdev.h.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <errno.h>
#include <fcntl.h>
#include <linux/fb.h>
#include <linux/input.h>
#include <linux/kd.h>
#include <linux/vt.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <termios.h>
#include <unistd.h>

#include "artdat.h"
#include "fbdev.h"
#include "lnxpix.h"
#include "theme.h"

#define MAX_INPUTS 8
#define QUEUE 16
#define PTR_W 11 // art_pointer's size
#define PTR_H 17

struct fbdev {
  int fd, tty;
  unsigned char *mem;
  unsigned long size;
  unsigned line, sw, sh;
  int ox, oy; // the panel's place on the screen
  int w, h, scale;
  int shown; // the terminal is ours to draw on
  struct lnxpix pix;
  int in[MAX_INPUTS];
  int nin;
  int pad[MAX_INPUTS]; // a touchpad: its x and y ranges below
  int pad_span[MAX_INPUTS][2];
  int pad_last[MAX_INPUTS][2], pad_down[MAX_INPUTS];
  int hires[MAX_INPUTS]; // a wheel in 120ths of a notch
  long px16, py16;       // the pointer in 16ths of a panel pixel
  int ptr_x, ptr_y;      // where it was drawn
  int ptr_on;
  const u8 *frame; // the panel's pixels, for under the pointer
  int frame_stride;
  struct uievt queue[QUEUE];
  int qhead, qlen;
  unsigned char keys[16];
  int nkeys;
};

static struct fbdev *live;
static struct termios saved_tio;
static int saved_tio_ok;
static volatile sig_atomic_t want_release, want_acquire;

static void on_release(int sig) {
  (void)sig;
  want_release = 1;
}

static void on_acquire(int sig) {
  (void)sig;
  want_acquire = 1;
}

// a crash gives the terminal back as text before the signal ends the program
static void on_fatal(int sig) {
  fbdev_restore();
  signal(sig, SIG_DFL);
  raise(sig);
}

static int has_bit(const unsigned long *bits, int n) {
  return (bits[n / (8 * sizeof(long))] >> (n % (8 * sizeof(long)))) & 1;
}

// the pointing devices: mice and touchpads
static void inputs_open(struct fbdev *f) {
  unsigned long ev[(EV_MAX + 8 * sizeof(long)) / (8 * sizeof(long))];
  unsigned long rel[(REL_MAX + 8 * sizeof(long)) / (8 * sizeof(long))];
  unsigned long abs[(ABS_MAX + 8 * sizeof(long)) / (8 * sizeof(long))];
  struct input_absinfo ax, ay;
  char name[32];
  int i, fd;

  for (i = 0; i < 32 && f->nin < MAX_INPUTS; i++) {
    snprintf(name, sizeof(name), "/dev/input/event%d", i);
    fd = open(name, O_RDONLY | O_NONBLOCK | O_CLOEXEC);
    if (fd < 0)
      continue;
    memset(ev, 0, sizeof(ev));
    memset(rel, 0, sizeof(rel));
    memset(abs, 0, sizeof(abs));
    ioctl(fd, EVIOCGBIT(0, sizeof(ev)), ev);
    ioctl(fd, EVIOCGBIT(EV_REL, sizeof(rel)), rel);
    ioctl(fd, EVIOCGBIT(EV_ABS, sizeof(abs)), abs);
    if (has_bit(ev, EV_REL) && has_bit(rel, REL_X)) {
      f->pad[f->nin] = 0;
      f->hires[f->nin] = has_bit(rel, REL_WHEEL_HI_RES);
      f->in[f->nin++] = fd;
    } else if (has_bit(ev, EV_ABS) && has_bit(abs, ABS_X) &&
               !ioctl(fd, EVIOCGABS(ABS_X), &ax) &&
               !ioctl(fd, EVIOCGABS(ABS_Y), &ay) && ax.maximum > ax.minimum) {
      f->pad[f->nin] = 1;
      f->pad_span[f->nin][0] = ax.maximum - ax.minimum;
      f->pad_span[f->nin][1] = ay.maximum - ay.minimum;
      f->in[f->nin++] = fd;
    } else {
      close(fd);
    }
  }
}

int fbdev_open(struct fbdev **out, const char *dev, int w, int h, int scale,
               const char **why) {
  struct fb_var_screeninfo var;
  struct fb_fix_screeninfo fix;
  struct vt_mode vm;
  struct termios tio;
  struct fbdev *f;
  u32 m[3];

  *out = 0;
  f = calloc(1, sizeof(*f));
  if (!f) {
    *why = "out of memory";
    return -1;
  }
  // a virtual terminal of its own first: from X or ssh the panel would draw
  // over whatever shows the screen
  f->tty = open("/dev/tty", O_RDWR | O_NONBLOCK | O_CLOEXEC);
  if (f->tty < 0 || ioctl(f->tty, VT_GETMODE, &vm)) {
    if (f->tty >= 0)
      close(f->tty);
    free(f);
    *why = "needs a virtual terminal: run it on the console, not under X or "
           "ssh";
    return -1;
  }
  f->fd = open(dev, O_RDWR | O_CLOEXEC);
  if (f->fd < 0) {
    close(f->tty);
    free(f);
    *why = strerror(errno);
    return -1;
  }
  if (ioctl(f->fd, FBIOGET_VSCREENINFO, &var) ||
      ioctl(f->fd, FBIOGET_FSCREENINFO, &fix) ||
      (var.bits_per_pixel != 16 && var.bits_per_pixel != 24 &&
       var.bits_per_pixel != 32)) {
    close(f->fd);
    close(f->tty);
    free(f);
    *why = "the framebuffer isn't of 16, 24 or 32 bits a pixel";
    return -1;
  }
  f->sw = var.xres;
  f->sh = var.yres;
  f->line = fix.line_length;
  f->size = fix.smem_len;
  f->w = w;
  f->h = h;
  f->scale = scale;
  if ((unsigned)(w * scale) > f->sw || (unsigned)(h * scale) > f->sh) {
    close(f->fd);
    close(f->tty);
    free(f);
    *why = "the panel doesn't fit the screen at that scale";
    return -1;
  }
  f->ox = (int)(f->sw - (unsigned)(w * scale)) / 2;
  f->oy = (int)(f->sh - (unsigned)(h * scale)) / 2;
  m[0] = ((1u << var.red.length) - 1) << var.red.offset;
  m[1] = ((1u << var.green.length) - 1) << var.green.offset;
  m[2] = ((1u << var.blue.length) - 1) << var.blue.offset;
  lnxpix_init(&f->pix, m[0], m[1], m[2], (int)var.bits_per_pixel / 8);
  f->mem = mmap(0, f->size, PROT_READ | PROT_WRITE, MAP_SHARED, f->fd, 0);
  if (f->mem == MAP_FAILED) {
    close(f->fd);
    close(f->tty);
    free(f);
    *why = strerror(errno);
    return -1;
  }
  // the terminal: graphics, raw keys, and its switches through signals
  signal(SIGUSR1, on_release);
  signal(SIGUSR2, on_acquire);
  vm.mode = VT_PROCESS;
  vm.relsig = SIGUSR1;
  vm.acqsig = SIGUSR2;
  ioctl(f->tty, VT_SETMODE, &vm);
  ioctl(f->tty, KDSETMODE, KD_GRAPHICS);
  if (!tcgetattr(f->tty, &saved_tio)) {
    saved_tio_ok = 1;
    tio = saved_tio;
    tio.c_lflag &= ~(tcflag_t)(ICANON | ECHO);
    tio.c_cc[VMIN] = 0;
    tio.c_cc[VTIME] = 0;
    tcsetattr(f->tty, TCSANOW, &tio);
  }
  live = f;
  signal(SIGQUIT, on_fatal);
  signal(SIGILL, on_fatal);
  signal(SIGABRT, on_fatal);
  signal(SIGFPE, on_fatal);
  signal(SIGSEGV, on_fatal);
  signal(SIGBUS, on_fatal);
  // stopped from the keyboard, it would leave the terminal in graphics
  signal(SIGTSTP, SIG_IGN);
  inputs_open(f);
  f->px16 = (long)w * 8;
  f->py16 = (long)h * 8;
  f->shown = 1;
  // the screen black around the panel
  memset(f->mem, 0, (size_t)f->line * f->sh);
  *out = f;
  return 0;
}

void fbdev_restore(void) {
  struct vt_mode vm;

  if (!live || live->tty < 0)
    return;
  ioctl(live->tty, KDSETMODE, KD_TEXT);
  if (!ioctl(live->tty, VT_GETMODE, &vm)) {
    vm.mode = VT_AUTO;
    ioctl(live->tty, VT_SETMODE, &vm);
  }
  if (saved_tio_ok)
    tcsetattr(live->tty, TCSANOW, &saved_tio);
}

void fbdev_close(struct fbdev *f) {
  int i;

  if (!f)
    return;
  if (f->shown)
    memset(f->mem, 0, (size_t)f->line * f->sh);
  fbdev_restore();
  munmap(f->mem, f->size);
  for (i = 0; i < f->nin; i++)
    close(f->in[i]);
  if (f->tty >= 0)
    close(f->tty);
  close(f->fd);
  live = 0;
  free(f);
}

int fbdev_pollfds(struct fbdev *f, struct pollfd *pfd, int max) {
  int i, n = 0;

  if (f->tty >= 0 && n < max) {
    pfd[n].fd = f->tty;
    pfd[n++].events = POLLIN;
  }
  for (i = 0; i < f->nin && n < max; i++) {
    pfd[n].fd = f->in[i];
    pfd[n++].events = POLLIN;
  }
  return n;
}

// the panel's pixels under x, y, w, h, with the pointer over them
static void present(struct fbdev *f, int x, int y, int w, int h) {
  u8 tmp[PTR_W * PTR_H];
  static const u8 map[4] = {GFX_NONE, C_INK, C_WHITE, C_WHITE};
  struct gfx g;
  u8 *dst = f->mem + (long)f->oy * f->line + (long)f->ox * f->pix.bytes;
  int px = f->ptr_x, py = f->ptr_y, r;

  if (!f->shown || !f->frame)
    return;
  if (x < 0) {
    w += x;
    x = 0;
  }
  if (y < 0) {
    h += y;
    y = 0;
  }
  if (x + w > f->w)
    w = f->w - x;
  if (y + h > f->h)
    h = f->h - y;
  if (w <= 0 || h <= 0)
    return;
  lnxpix_put(&f->pix, f->frame + (long)y * f->frame_stride + x, f->frame_stride,
             x, y, w, h, f->scale, dst, (long)f->line);
  if (!f->ptr_on || px >= x + w || py >= y + h || px + PTR_W <= x ||
      py + PTR_H <= y)
    return;
  // the pointer over a copy of the pixels it covers, then that copy out
  for (r = 0; r < PTR_H; r++) {
    int sy = py + r < f->h ? py + r : f->h - 1, c;

    for (c = 0; c < PTR_W; c++) {
      int sx = px + c < f->w ? px + c : f->w - 1;

      tmp[r * PTR_W + c] = f->frame[(long)sy * f->frame_stride + sx];
    }
  }
  gfx_band(&g, tmp, PTR_W, (s16)px, (s16)py, PTR_W, PTR_H);
  gfx_sprite(&g, (s16)px, (s16)py, &art_pointer, map);
  {
    int cx = px > x ? px : x, cy = py > y ? py : y;
    int cw = (px + PTR_W < x + w ? px + PTR_W : x + w) - cx;
    int ch = (py + PTR_H < y + h ? py + PTR_H : y + h) - cy;

    if (cx + cw > f->w)
      cw = f->w - cx;
    if (cy + ch > f->h)
      ch = f->h - cy;
    if (cw > 0 && ch > 0)
      lnxpix_put(&f->pix, tmp + (cy - py) * PTR_W + (cx - px), PTR_W, cx, cy,
                 cw, ch, f->scale, dst, (long)f->line);
  }
}

void fbdev_put(struct fbdev *f, const u8 *px, int stride, int x, int y, int w,
               int h) {
  f->frame = px;
  f->frame_stride = stride;
  present(f, x, y, w, h);
}

static void push(struct fbdev *f, const struct uievt *e) {
  if (f->qlen < QUEUE)
    f->queue[(f->qhead + f->qlen++) % QUEUE] = *e;
}

// the pointer to its new place: the screen under it again, and its input
static void pointer_moved(struct fbdev *f) {
  struct uievt e;
  long mx = (long)f->w * 16 - 1, my = (long)f->h * 16 - 1;
  int ox = f->ptr_x, oy = f->ptr_y, was = f->ptr_on;

  if (f->px16 < 0)
    f->px16 = 0;
  if (f->py16 < 0)
    f->py16 = 0;
  if (f->px16 > mx)
    f->px16 = mx;
  if (f->py16 > my)
    f->py16 = my;
  f->ptr_x = (int)(f->px16 / 16);
  f->ptr_y = (int)(f->py16 / 16);
  f->ptr_on = 1;
  if (was && (ox != f->ptr_x || oy != f->ptr_y))
    present(f, ox, oy, PTR_W, PTR_H);
  present(f, f->ptr_x, f->ptr_y, PTR_W, PTR_H);
  memset(&e, 0, sizeof(e));
  e.type = UI_MOVE;
  e.x = (s16)f->ptr_x;
  e.y = (s16)f->ptr_y;
  push(f, &e);
}

static void read_input(struct fbdev *f, int i) {
  struct input_event ev[32];
  struct uievt e;
  ssize_t n;
  int k, moved = 0, sx = f->scale * 16;

  while ((n = read(f->in[i], ev, sizeof(ev))) > 0) {
    for (k = 0; k < (int)(n / (ssize_t)sizeof(ev[0])); k++) {
      memset(&e, 0, sizeof(e));
      if (ev[k].type == EV_REL) {
        if (ev[k].code == REL_X) {
          f->px16 += (long)ev[k].value * 16 * 16 / sx;
          moved = 1;
        } else if (ev[k].code == REL_Y) {
          f->py16 += (long)ev[k].value * 16 * 16 / sx;
          moved = 1;
        } else if ((ev[k].code == REL_WHEEL && !f->hires[i]) ||
                   ev[k].code == REL_WHEEL_HI_RES) {
          e.type = UI_WHEEL;
          e.x = (s16)f->ptr_x;
          e.y = (s16)f->ptr_y;
          e.delta = (s16)(ev[k].code == REL_WHEEL ? ev[k].value * UI_NOTCH
                                                  : ev[k].value);
          push(f, &e);
        }
      } else if (ev[k].type == EV_ABS && f->pad[i] &&
                 (ev[k].code == ABS_X || ev[k].code == ABS_Y)) {
        // a touchpad moves the pointer by its strokes, its width about
        // one and a half panels
        int a = ev[k].code == ABS_Y, span = f->pad_span[i][a];

        if (f->pad_down[i] & (1 << a) && span > 0) {
          long d = (long)(ev[k].value - f->pad_last[i][a]) * f->w * 24 / span;

          if (a)
            f->py16 += d;
          else
            f->px16 += d;
          moved = 1;
        }
        f->pad_last[i][a] = ev[k].value;
        f->pad_down[i] |= 1 << a;
      } else if (ev[k].type == EV_KEY && ev[k].code == BTN_TOUCH &&
                 !ev[k].value) {
        f->pad_down[i] = 0;
      } else if (ev[k].type == EV_KEY && ev[k].code == BTN_LEFT &&
                 ev[k].value != 2) {
        if (moved) {
          pointer_moved(f);
          moved = 0;
        }
        e.type = ev[k].value ? UI_DOWN : UI_UP;
        e.x = (s16)f->ptr_x;
        e.y = (s16)f->ptr_y;
        push(f, &e);
      } else if (ev[k].type == EV_SYN && moved) {
        pointer_moved(f);
        moved = 0;
      }
    }
  }
  if (moved)
    pointer_moved(f);
}

// the terminal's keys: plain ones, and the escape sequences of the arrows
// and the keys about them
static void read_keys(struct fbdev *f, int *quit) {
  static const struct {
    const char *seq;
    u8 key, mods;
  } seqs[] = {
      {"[A", UI_K_UP, 0},          {"[B", UI_K_DOWN, 0},  {"[C", UI_K_RIGHT, 0},
      {"[D", UI_K_LEFT, 0},        {"[5~", UI_K_PGUP, 0}, {"[6~", UI_K_PGDN, 0},
      {"[1~", UI_K_HOME, 0},       {"[H", UI_K_HOME, 0},  {"OH", UI_K_HOME, 0},
      {"[4~", UI_K_END, 0},        {"[F", UI_K_END, 0},   {"OF", UI_K_END, 0},
      {"[[A", UI_K_F1, 0},         {"OP", UI_K_F1, 0},    {"[11~", UI_K_F1, 0},
      {"[Z", UI_K_TAB, UI_M_SHIFT}};
  struct uievt e;
  ssize_t n;
  int i, j, len;

  if (f->tty < 0)
    return;
  n = read(f->tty, f->keys + f->nkeys, sizeof(f->keys) - (size_t)f->nkeys);
  if (n > 0)
    f->nkeys += (int)n;
  i = 0;
  while (i < f->nkeys) {
    unsigned char k = f->keys[i];

    memset(&e, 0, sizeof(e));
    if (k == 27) {
      // a sequence, or Esc alone when nothing follows it
      for (j = 0, len = 0; j < (int)(sizeof(seqs) / sizeof(seqs[0])); j++) {
        int l = (int)strlen(seqs[j].seq);

        if (i + 1 + l <= f->nkeys &&
            !memcmp(f->keys + i + 1, seqs[j].seq, (size_t)l)) {
          e.type = UI_KEY;
          e.key = seqs[j].key;
          e.mods = seqs[j].mods;
          len = l;
          break;
        }
      }
      if (len) {
        push(f, &e);
        i += 1 + len;
        continue;
      }
      if (i + 1 < f->nkeys &&
          (f->keys[i + 1] == '[' || f->keys[i + 1] == 'O')) {
        // an unknown sequence: up to its last letter
        j = i + 2;
        while (j < f->nkeys && !(f->keys[j] >= '@' && f->keys[j] <= '~'))
          j++;
        if (j >= f->nkeys)
          break; // the rest of it comes with the next read
        i = j + 1;
        continue;
      }
      e.type = UI_KEY;
      e.key = UI_K_ESC;
      push(f, &e);
      i++;
      continue;
    }
    if (k == 'q') {
      *quit = 1;
    } else if (k == '\t') {
      e.type = UI_KEY;
      e.key = UI_K_TAB;
      push(f, &e);
    } else if (k == '\r' || k == '\n') {
      e.type = UI_KEY;
      e.key = UI_K_ENTER;
      push(f, &e);
    } else if (k == ' ') {
      e.type = UI_KEY;
      e.key = UI_K_SPACE;
      push(f, &e);
    } else if (k > ' ' && k < 127) {
      e.type = UI_CHAR;
      e.ch = (char)k;
      push(f, &e);
    }
    i++;
  }
  memmove(f->keys, f->keys + i, (size_t)(f->nkeys - i));
  f->nkeys -= i;
}

int fbdev_event(struct fbdev *f, struct uievt *e, int *quit, int *expose) {
  int i;

  if (want_release) {
    want_release = 0;
    f->shown = 0;
    ioctl(f->tty, VT_RELDISP, 1);
  }
  if (want_acquire) {
    want_acquire = 0;
    ioctl(f->tty, VT_RELDISP, VT_ACKACQ);
    f->shown = 1;
    memset(f->mem, 0, (size_t)f->line * f->sh);
    *expose = 1;
  }
  if (!f->qlen) {
    read_keys(f, quit);
    for (i = 0; i < f->nin; i++)
      read_input(f, i);
  }
  if (!f->qlen)
    return 0;
  *e = f->queue[f->qhead];
  f->qhead = (f->qhead + 1) % QUEUE;
  f->qlen--;
  return 1;
}
