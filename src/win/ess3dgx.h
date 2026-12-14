/*
 * ess3d's panel through ESS3DDD.DLL, its 32-bit helper (src/win/ess3ddd.c):
 * the STREAM card's scope blitted with DirectDraw, and the panel's tick
 * from a multimedia timer.
 *
 * Notes:
 *
 * The helper is loaded from the folder of ess3d.exe through Windows 9x's
 * generic thunks (KERNEL's LoadLibraryEx32W, GetProcAddress32W and
 * CallProc32W), which pass a 16-bit far pointer on as a flat one. Without
 * the helper, on Windows 3.1, or without DirectDraw the panel goes on
 * through GDI on its own timers.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef ESS3DGX_H
#define ESS3DGX_H

#include <windows.h>

#include "esstypes.h"

#define GX_DRAW 1 // DirectDraw puts the scope on the screen
#define GX_TICK 2 // the helper ticks the panel

// the helper for window w and a scope of sw by sh pixels in the panel's n
// colors, ticking msg every ms milliseconds: GX_* of what works, and in
// why, when DirectDraw doesn't, the helper's code or what is missing
unsigned gx_open(HINSTANCE inst, HWND w, unsigned sw, unsigned sh,
                 const RGBQUAD FAR *colors, unsigned n, UINT msg, unsigned ms,
                 char *why, unsigned why_size);

// the screen's bits a pixel, while DirectDraw is open
unsigned gx_depth(void);

// w by h pixels at pix, pitch bytes a row, to x, y of the window: 0, or
// the helper's code (a step in the low byte, an HRESULT's code above)
DWORD gx_blit(const u8 FAR *pix, unsigned pitch, unsigned w, unsigned h, int x,
              int y);

// the tick's message was taken: the next may come
void gx_ack(void);

// no more ticks, DirectDraw closed, the helper freed
void gx_close(void);

#endif /* ESS3DGX_H */
