/*
 * The 3-D panel on the console's framebuffer: /dev/fb0 on a virtual
 * terminal of its own, the mouse or touchpad from evdev and the keys from
 * the terminal, as the panel's input.
 *
 * Notes:
 *
 * The terminal is in graphics mode and raw input while the panel runs,
 * handed back at a switch away and drawn again at a switch back, and text
 * again at the end, also after a fatal signal, as es1869scope's fb.c does
 * it. It refuses to start without a virtual terminal, from X or ssh, where
 * it would draw over whatever shows the screen. The panel sits in the middle
 * of the screen at its scale, with a pointer of its own, since the console
 * has none. q, or a signal, ends it.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef FBDEV_H
#define FBDEV_H

#include <poll.h>

#include "uievt.h"

struct fbdev;

// the framebuffer dev for a panel of w by h at scale: 0, or -1 with *why
int fbdev_open(struct fbdev **fb, const char *dev, int w, int h, int scale,
               const char **why);
void fbdev_close(struct fbdev *fb);

// the terminal back as text, for a signal handler
void fbdev_restore(void);

// the descriptors to poll: how many went in
int fbdev_pollfds(struct fbdev *fb, struct pollfd *pfd, int max);

// the next input as the panel's, 1 when there was one; *quit for q,
// *expose when the panel must be drawn whole again
int fbdev_event(struct fbdev *fb, struct uievt *e, int *quit, int *expose);

// the panel's pixels in x, y, w, h to the screen (px is the whole panel,
// stride bytes a row, and stays the panel's for the pointer)
void fbdev_put(struct fbdev *fb, const u8 *px, int stride, int x, int y, int w,
               int h);

#endif /* FBDEV_H */
