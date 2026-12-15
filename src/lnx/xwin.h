/*
 * The 3-D panel in an X11 window, with Xlib alone: the panel's pixels at
 * an integer scale in an XImage of the screen's own format, and the mouse,
 * the wheel and the keys as the panel's input.
 *
 * Notes:
 *
 * The window takes TrueColor visuals of 16, 24 and 32 bits. Only the part
 * that changed goes to the server, through shared memory (MIT-SHM) where
 * the server is on the same machine and has the extension, so that the
 * scope's frames don't go through the connection: the server reads the
 * image where the panel wrote it, and xwin_put waits for it to be done
 * before the next frame writes it again. Without MIT-SHM the image goes
 * through the connection. The wheel's buttons 4 and 5 are a notch each; a
 * press holds the pointer through X's own grab until the release, so a
 * slider follows it out of the window.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef XWIN_H
#define XWIN_H

#include "uievt.h"

struct xwin;

// the window, w by h panel pixels at scale: 0, or -1 with *why said
int xwin_open(struct xwin **xw, int w, int h, int scale, const char **why);
void xwin_close(struct xwin *xw);

// 1 when the image goes to the server through shared memory
int xwin_shm(const struct xwin *xw);

// the connection's descriptor, to poll
int xwin_fd(const struct xwin *xw);

// the next input as the panel's, 1 when there was one; *quit when the
// window was closed, *expose when the screen lost part of it, *shown while
// it is mapped
int xwin_event(struct xwin *xw, struct uievt *e, int *quit, int *expose,
               int *shown);

// the panel's pixels in x, y, w, h to the window (px is the whole panel,
// stride bytes a row)
void xwin_put(struct xwin *xw, const u8 *px, int stride, int x, int y, int w,
              int h);

#endif /* XWIN_H */
