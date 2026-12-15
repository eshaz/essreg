/*
 * ess3d's panel through its helpers: ESS3DDD.DLL (src/win/ess3ddd.c), 32-bit,
 * which blits the STREAM card's scope with DirectDraw, and ESS3DTK.DLL
 * (src/win/ess3dtk.c), 16-bit, which ticks the panel from a multimedia
 * timer.
 *
 * Notes:
 *
 * Both come from the folder of ess3d.exe: ESS3DDD.DLL through Windows 9x's
 * generic thunks (KERNEL's LoadLibraryEx32W, GetProcAddress32W and
 * CallProc32W), which pass a 16-bit far pointer on as a flat one, and
 * ESS3DTK.DLL as any 16-bit DLL. The tick is ESS3DTK.DLL's, or else
 * ESS3DDD.DLL's, which runs where a 32-bit program's would (Wine, not
 * Windows 98). Without the helpers, on Windows 3.1, or without DirectDraw
 * the panel goes on through GDI on its own timers.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef ESS3DGX_H
#define ESS3DGX_H

#include <windows.h>

#include "esstypes.h"

#define GX_DRAW 1   // DirectDraw puts the scope on the screen
#define GX_TICK 2   // a helper ticks the panel
#define GX_TICK16 4 // ESS3DTK.DLL's tick, the 16-bit one

// the helpers for window w and a scope of sw by sh pixels in the panel's n
// colors, ticking msg every ms milliseconds, with DirectDraw only when draw
// asks for it: GX_* of what works, and in why, when DirectDraw doesn't, the
// helper's code or what is missing
unsigned gx_open(HINSTANCE inst, HWND w, unsigned sw, unsigned sh,
                 const RGBQUAD FAR *colors, unsigned n, UINT msg, unsigned ms,
                 int draw, char *why, unsigned why_size);

// the screen's bits a pixel, while DirectDraw is open
unsigned gx_depth(void);

// where the scope's surface is: 1 in system memory, 2 in video memory
unsigned gx_where(void);

// w by h pixels at pix, pitch bytes a row, to x, y of the window: 0, or
// the helper's code (a step in the low byte, an HRESULT's code above)
DWORD gx_blit(const u8 FAR *pix, unsigned pitch, unsigned w, unsigned h, int x,
              int y);

// the tick's message was taken: the next may come
void gx_ack(void);

// the blits since the last call and their microseconds in DirectDraw's
// Lock, the conversion, Unlock and Blt (5 DWORDs at t): 1, or 0 when
// DirectDraw isn't open or the machine has no performance counter
int gx_times(DWORD *t);

// no more ticks, DirectDraw closed, the helper freed
void gx_close(void);

#endif /* ESS3DGX_H */
