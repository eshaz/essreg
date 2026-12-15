/*
 * The 3-D panel in an X11 window, see xwin.h.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <X11/Xlib.h>
#include <X11/Xutil.h>
#include <X11/extensions/XShm.h>
#include <X11/keysym.h>
#include <stdlib.h>
#include <string.h>
#include <sys/ipc.h>
#include <sys/shm.h>

#include "lnxpix.h"
#include "xwin.h"

struct xwin {
  Display *dpy;
  Window win;
  GC gc;
  XImage *img;
  Atom wm_delete;
  struct lnxpix pix;
  int w, h, scale;
  int shown;
  XShmSegmentInfo shm;
  int use_shm; // the image is in shared memory, which the server reads
};

static int x_failed; // an X error came while shm_image waited for one

static int on_x_error(Display *dpy, XErrorEvent *e) {
  (void)dpy;
  (void)e;
  x_failed = 1;
  return 0;
}

// the image in shared memory, which the server attaches: 0, or -1 when the
// server can't (another machine, or no MIT-SHM), with nothing left behind
static int shm_image(struct xwin *xw, XVisualInfo *vi, int bytes) {
  int (*old)(Display *, XErrorEvent *);
  XImage *img;

  if (!XShmQueryExtension(xw->dpy))
    return -1;
  img = XShmCreateImage(xw->dpy, vi->visual, (unsigned)vi->depth, ZPixmap, 0,
                        &xw->shm, (unsigned)(xw->w * xw->scale),
                        (unsigned)(xw->h * xw->scale));
  if (!img)
    return -1;
  if (img->bits_per_pixel != bytes * 8) {
    XDestroyImage(img);
    return -1;
  }
  xw->shm.shmid = shmget(IPC_PRIVATE, (size_t)img->bytes_per_line * img->height,
                         IPC_CREAT | 0600);
  if (xw->shm.shmid < 0) {
    XDestroyImage(img);
    return -1;
  }
  xw->shm.shmaddr = img->data = shmat(xw->shm.shmid, 0, 0);
  xw->shm.readOnly = False;
  // freed once the panel and the server have both let it go
  shmctl(xw->shm.shmid, IPC_RMID, 0);
  if (xw->shm.shmaddr == (char *)-1) {
    img->data = 0;
    XDestroyImage(img);
    return -1;
  }
  x_failed = 0;
  old = XSetErrorHandler(on_x_error);
  XShmAttach(xw->dpy, &xw->shm);
  XSync(xw->dpy, False);
  XSetErrorHandler(old);
  if (x_failed) {
    shmdt(xw->shm.shmaddr);
    img->data = 0;
    XDestroyImage(img);
    return -1;
  }
  memset(img->data, 0, (size_t)img->bytes_per_line * img->height);
  xw->img = img;
  xw->use_shm = 1;
  return 0;
}

int xwin_open(struct xwin **out, int w, int h, int scale, const char **why) {
  struct xwin *xw;
  XVisualInfo vi;
  XSizeHints *hints;
  XSetWindowAttributes wa;
  int screen, bytes;
  char *data;

  *out = 0;
  xw = calloc(1, sizeof(*xw));
  if (!xw) {
    *why = "out of memory";
    return -1;
  }
  xw->dpy = XOpenDisplay(0);
  if (!xw->dpy) {
    free(xw);
    *why = "can't open the X display";
    return -1;
  }
  screen = DefaultScreen(xw->dpy);
  if (!XMatchVisualInfo(xw->dpy, screen, DefaultDepth(xw->dpy, screen),
                        TrueColor, &vi) ||
      (vi.depth != 16 && vi.depth != 24 && vi.depth != 32)) {
    XCloseDisplay(xw->dpy);
    free(xw);
    *why = "the X screen isn't TrueColor of 16, 24 or 32 bits";
    return -1;
  }
  xw->w = w;
  xw->h = h;
  xw->scale = scale;
  bytes = vi.depth == 16 ? 2 : 4;
  if (getenv("ESS3D_NO_SHM") || shm_image(xw, &vi, bytes) < 0) {
    data = calloc((size_t)w * scale * h * scale, (size_t)bytes);
    if (!data) {
      XCloseDisplay(xw->dpy);
      free(xw);
      *why = "out of memory";
      return -1;
    }
    xw->img = XCreateImage(xw->dpy, vi.visual, (unsigned)vi.depth, ZPixmap, 0,
                           data, (unsigned)(w * scale), (unsigned)(h * scale),
                           bytes * 8, 0);
    if (!xw->img || xw->img->bits_per_pixel != bytes * 8) {
      if (xw->img)
        XDestroyImage(xw->img);
      else
        free(data);
      XCloseDisplay(xw->dpy);
      free(xw);
      *why = "the X server's pixel format isn't 16 or 32 bits";
      return -1;
    }
  }
  // the pixels are written low byte first, and Xlib swaps them if need be
  xw->img->byte_order = LSBFirst;
  lnxpix_init(&xw->pix, (u32)vi.red_mask, (u32)vi.green_mask, (u32)vi.blue_mask,
              bytes);
  memset(&wa, 0, sizeof(wa));
  wa.background_pixel = BlackPixel(xw->dpy, screen);
  wa.event_mask = ExposureMask | ButtonPressMask | ButtonReleaseMask |
                  PointerMotionMask | KeyPressMask | LeaveWindowMask |
                  StructureNotifyMask;
  xw->win =
      XCreateWindow(xw->dpy, RootWindow(xw->dpy, screen), 0, 0,
                    (unsigned)(w * scale), (unsigned)(h * scale), 0, vi.depth,
                    InputOutput, vi.visual, CWBackPixel | CWEventMask, &wa);
  XStoreName(xw->dpy, xw->win, "ess3d");
  hints = XAllocSizeHints();
  if (hints) {
    hints->flags = PMinSize | PMaxSize;
    hints->min_width = hints->max_width = w * scale;
    hints->min_height = hints->max_height = h * scale;
    XSetWMNormalHints(xw->dpy, xw->win, hints);
    XFree(hints);
  }
  xw->wm_delete = XInternAtom(xw->dpy, "WM_DELETE_WINDOW", False);
  XSetWMProtocols(xw->dpy, xw->win, &xw->wm_delete, 1);
  xw->gc = XCreateGC(xw->dpy, xw->win, 0, 0);
  XMapWindow(xw->dpy, xw->win);
  XFlush(xw->dpy);
  *out = xw;
  return 0;
}

void xwin_close(struct xwin *xw) {
  if (!xw)
    return;
  if (xw->use_shm) {
    XShmDetach(xw->dpy, &xw->shm);
    XSync(xw->dpy, False);
    shmdt(xw->shm.shmaddr);
    xw->img->data = 0;
  }
  XDestroyImage(xw->img);
  XFreeGC(xw->dpy, xw->gc);
  XDestroyWindow(xw->dpy, xw->win);
  XCloseDisplay(xw->dpy);
  free(xw);
}

int xwin_fd(const struct xwin *xw) { return ConnectionNumber(xw->dpy); }

int xwin_shm(const struct xwin *xw) { return xw->use_shm; }

static int key_of(KeySym k, unsigned state, struct uievt *e) {
  static const struct {
    KeySym sym;
    u8 key;
  } map[] = {{XK_Left, UI_K_LEFT},      {XK_Right, UI_K_RIGHT},
             {XK_Up, UI_K_UP},          {XK_Down, UI_K_DOWN},
             {XK_Prior, UI_K_PGUP},     {XK_Next, UI_K_PGDN},
             {XK_Home, UI_K_HOME},      {XK_End, UI_K_END},
             {XK_Tab, UI_K_TAB},        {XK_ISO_Left_Tab, UI_K_TAB},
             {XK_Return, UI_K_ENTER},   {XK_KP_Enter, UI_K_ENTER},
             {XK_space, UI_K_SPACE},    {XK_Escape, UI_K_ESC},
             {XK_F1, UI_K_F1},          {XK_KP_Left, UI_K_LEFT},
             {XK_KP_Right, UI_K_RIGHT}, {XK_KP_Up, UI_K_UP},
             {XK_KP_Down, UI_K_DOWN},   {XK_KP_Prior, UI_K_PGUP},
             {XK_KP_Next, UI_K_PGDN},   {XK_KP_Home, UI_K_HOME},
             {XK_KP_End, UI_K_END}};
  unsigned i;

  for (i = 0; i < sizeof(map) / sizeof(map[0]); i++)
    if (map[i].sym == k) {
      e->type = UI_KEY;
      e->key = map[i].key;
      e->mods = (u8)((state & ShiftMask ? UI_M_SHIFT : 0) |
                     (state & ControlMask ? UI_M_CTRL : 0));
      if (k == XK_ISO_Left_Tab)
        e->mods |= UI_M_SHIFT;
      return 1;
    }
  return 0;
}

int xwin_event(struct xwin *xw, struct uievt *e, int *quit, int *expose,
               int *shown) {
  XEvent ev, next;
  KeySym sym;
  char text[8];
  int n;

  while (XPending(xw->dpy)) {
    XNextEvent(xw->dpy, &ev);
    memset(e, 0, sizeof(*e));
    switch (ev.type) {
    case Expose:
      *expose = 1;
      break;
    case MapNotify:
      *shown = xw->shown = 1;
      *expose = 1;
      break;
    case UnmapNotify:
      *shown = xw->shown = 0;
      break;
    case ClientMessage:
      if ((Atom)ev.xclient.data.l[0] == xw->wm_delete)
        *quit = 1;
      break;
    case MotionNotify:
      // only the last of a run of motions
      while (XPending(xw->dpy)) {
        XPeekEvent(xw->dpy, &next);
        if (next.type != MotionNotify)
          break;
        XNextEvent(xw->dpy, &ev);
      }
      e->type = UI_MOVE;
      e->x = (s16)(ev.xmotion.x / xw->scale);
      e->y = (s16)(ev.xmotion.y / xw->scale);
      return 1;
    case ButtonPress:
    case ButtonRelease:
      e->x = (s16)(ev.xbutton.x / xw->scale);
      e->y = (s16)(ev.xbutton.y / xw->scale);
      if (ev.xbutton.button == Button1) {
        e->type = ev.type == ButtonPress ? UI_DOWN : UI_UP;
        return 1;
      }
      if (ev.type == ButtonPress &&
          (ev.xbutton.button == Button4 || ev.xbutton.button == Button5)) {
        e->type = UI_WHEEL;
        e->delta = ev.xbutton.button == Button4 ? UI_NOTCH : -UI_NOTCH;
        return 1;
      }
      break;
    case LeaveNotify:
      // the grab of a press reports a leave of its own
      if (ev.xcrossing.mode != NotifyNormal)
        break;
      e->type = UI_LEAVE;
      return 1;
    case KeyPress:
      n = XLookupString(&ev.xkey, text, sizeof(text), &sym, 0);
      if (key_of(sym, ev.xkey.state, e))
        return 1;
      if (n == 1 && text[0] >= ' ' && text[0] < 127) {
        e->type = UI_CHAR;
        e->ch = text[0];
        return 1;
      }
      break;
    }
  }
  return 0;
}

void xwin_put(struct xwin *xw, const u8 *px, int stride, int x, int y, int w,
              int h) {
  int s = xw->scale;

  if (w <= 0 || h <= 0)
    return;
  lnxpix_put(&xw->pix, px + (long)y * stride + x, stride, x, y, w, h, s,
             (u8 *)xw->img->data, xw->img->bytes_per_line);
  if (xw->use_shm) {
    XShmPutImage(xw->dpy, xw->win, xw->gc, xw->img, x * s, y * s, x * s, y * s,
                 (unsigned)(w * s), (unsigned)(h * s), False);
    // the server reads the image where it is: done before it's written again
    XSync(xw->dpy, False);
    return;
  }
  XPutImage(xw->dpy, xw->win, xw->gc, xw->img, x * s, y * s, x * s, y * s,
            (unsigned)(w * s), (unsigned)(h * s));
  XFlush(xw->dpy);
}
