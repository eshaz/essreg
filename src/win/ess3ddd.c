/*
 * ESS3DDD.DLL, ess3d's 32-bit helper for its panel on Windows 9x: it puts
 * the STREAM card's scope on the screen with DirectDraw, and ticks the
 * panel with a multimedia timer, faster than a 16-bit program's timers go.
 * The 16-bit panel (src/win/ess3dgx.c) calls it through the generic thunks
 * (CallProc32W), so every export takes DWORDs and is WINAPI.
 *
 * Notes:
 *
 * E3dOpen creates DirectDraw for the panel's window at the normal
 * cooperative level: the primary surface with a clipper on the window, so
 * that nothing outside the panel's visible part is drawn, and an offscreen
 * surface for the scope in video memory, so that the card does the blit
 * (0.1 ms on the Armada's C&T 69000; from system memory DirectDraw copied
 * it itself in 1.7 ms, round 15), or in system memory where the card has
 * no room. E3dWhere says which it got. A Lock of video memory takes
 * Windows 9x's Win16 lock unless DDLOCK_NOSYSLOCK says not to, and with it
 * a Lock took 1.5 ms there (round 14), so E3dBlit locks without it, and
 * write-only, falling back to a plain Lock where DirectDraw refuses. E3dColors
 * makes a table of the panel's colors in the screen's format (15, 16, 24 or 32
 * bits); a display of 256 colors is left to GDI, which maps the panel's
 * palette. E3dBlit converts the scope's 8-bit pixels into the offscreen surface
 * through the table and blits it to the window. A surface lost to a mode change
 * or a full-screen program is restored, and the frame is left to GDI.
 *
 * E3dTick posts a message to the window every few milliseconds from a
 * multimedia timer, unless the last one still waits for E3dAck, so that a
 * busy panel's queue never fills. It needs a thread of the program's own,
 * which a 16-bit program can't make on Windows 98, so there ESS3DTK.DLL
 * ticks instead; under Wine, as a 32-bit program's, it runs.
 *
 * E3dTimes gives the blits' time, in microseconds of the performance
 * counter, phase by phase, for the panel's log.
 *
 * DDRAW.DLL is loaded when the panel opens, so the helper loads without
 * DirectX too, and then gives only the tick.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <windows.h>

#include <ddraw.h>
#include <mmsystem.h>

// what E3dOpen and E3dBlit return: 0, or a step in the low byte and the
// HRESULT's code in the high word
#define E3D_NOLIB 1   // no DDRAW.DLL, or no DirectDrawCreate in it
#define E3D_CREATE 2  // DirectDrawCreate
#define E3D_LEVEL 3   // SetCooperativeLevel
#define E3D_PRIMARY 4 // the primary surface
#define E3D_FORMAT 5  // a display of 256 colors, or a format not known
#define E3D_CLIPPER 6 // the clipper
#define E3D_SURFACE 7 // the offscreen surface
#define E3D_CLOSED 8  // E3dBlit before E3dOpen, or bigger than it opened
#define E3D_LOCK 9    // Lock of the offscreen surface
#define E3D_BLT 10    // the blit to the screen
#define E3D_LOST 11   // a surface was lost, and restored for the next one

#define FAIL(step, hr) ((DWORD)(step) | (DWORD)(WORD)(hr) << 16)

typedef HRESULT(WINAPI *DDCREATE)(GUID FAR *, LPDIRECTDRAW FAR *,
                                  IUnknown FAR *);

static HMODULE ddlib;
static LPDIRECTDRAW dd;
static LPDIRECTDRAWSURFACE prim, off;
static LPDIRECTDRAWCLIPPER clip;
static HWND win;
static DWORD off_w, off_h; // the offscreen surface's size
static DWORD lut[256];     // the panel's colors in the screen's format
static DWORD masks[3];     // the screen's red, green and blue bits
static int bytes;          // the screen's bytes a pixel, 2 to 4
static int where;          // the offscreen surface: 1 system, 2 video memory

// the blits since E3dTimes, and their microseconds by phase
static DWORD n_blits, t_lock, t_conv, t_unlock, t_blt;
static LARGE_INTEGER qpf; // the performance counter's rate, 0 without one

static UINT timer; // the tick's multimedia timer
static HWND tick_win;
static UINT tick_msg;
static LONG waiting; // a tick's message waits for E3dAck

BOOL WINAPI DllMain(HINSTANCE inst, DWORD why, LPVOID reserved) {
  (void)inst;
  (void)why;
  (void)reserved;
  return TRUE;
}

// the same for Open Watcom's runtime, which calls LibMain
BOOL WINAPI LibMain(HINSTANCE inst, DWORD why, LPVOID reserved) {
  return DllMain(inst, why, reserved);
}

static void release(void) {
  if (off)
    IDirectDrawSurface_Release(off);
  if (clip)
    IDirectDrawClipper_Release(clip);
  if (prim)
    IDirectDrawSurface_Release(prim);
  if (dd)
    IDirectDraw_Release(dd);
  off = prim = 0;
  clip = 0;
  dd = 0;
  off_w = off_h = 0;
  bytes = 0;
}

// a component of 8 bits put where mask has its bits
static DWORD place(BYTE v, DWORD mask) {
  int shift = 0, bits = 0;

  if (!mask)
    return 0;
  while (!(mask >> shift & 1))
    shift++;
  while (shift + bits < 32 && mask >> (shift + bits) & 1)
    bits++;
  return bits >= 8 ? (DWORD)v << (shift + bits - 8)
                   : (DWORD)(v >> (8 - bits)) << shift;
}

// the panel's window, and a scope of w by h pixels: 0 or FAIL()
DWORD WINAPI E3dOpen(DWORD hwnd, DWORD w, DWORD h) {
  DDCREATE create;
  DDSURFACEDESC sd;
  HRESULT hr;

  release();
  win = (HWND)hwnd;
  if (!ddlib)
    ddlib = LoadLibrary("DDRAW.DLL");
  create = ddlib ? (DDCREATE)GetProcAddress(ddlib, "DirectDrawCreate") : 0;
  if (!create)
    return E3D_NOLIB;
  hr = create(0, &dd, 0);
  if (hr != DD_OK) {
    dd = 0;
    return FAIL(E3D_CREATE, hr);
  }
  hr = IDirectDraw_SetCooperativeLevel(dd, win, DDSCL_NORMAL);
  if (hr != DD_OK) {
    release();
    return FAIL(E3D_LEVEL, hr);
  }
  ZeroMemory(&sd, sizeof(sd));
  sd.dwSize = sizeof(sd);
  sd.dwFlags = DDSD_CAPS;
  sd.ddsCaps.dwCaps = DDSCAPS_PRIMARYSURFACE;
  hr = IDirectDraw_CreateSurface(dd, &sd, &prim, 0);
  if (hr != DD_OK) {
    prim = 0;
    release();
    return FAIL(E3D_PRIMARY, hr);
  }
  ZeroMemory(&sd, sizeof(sd));
  sd.dwSize = sizeof(sd);
  hr = IDirectDrawSurface_GetSurfaceDesc(prim, &sd);
  if (hr != DD_OK || !(sd.ddpfPixelFormat.dwFlags & DDPF_RGB) ||
      (sd.ddpfPixelFormat.dwFlags & DDPF_PALETTEINDEXED8) ||
      sd.ddpfPixelFormat.dwRGBBitCount < 15) {
    release();
    return FAIL(E3D_FORMAT, hr);
  }
  bytes = (int)(sd.ddpfPixelFormat.dwRGBBitCount + 7) / 8;
  masks[0] = sd.ddpfPixelFormat.dwRBitMask;
  masks[1] = sd.ddpfPixelFormat.dwGBitMask;
  masks[2] = sd.ddpfPixelFormat.dwBBitMask;
  hr = IDirectDraw_CreateClipper(dd, 0, &clip, 0);
  if (hr == DD_OK)
    hr = IDirectDrawClipper_SetHWnd(clip, 0, win);
  if (hr == DD_OK)
    hr = IDirectDrawSurface_SetClipper(prim, clip);
  if (hr != DD_OK) {
    release();
    return FAIL(E3D_CLIPPER, hr);
  }
  ZeroMemory(&sd, sizeof(sd));
  sd.dwSize = sizeof(sd);
  sd.dwFlags = DDSD_CAPS | DDSD_WIDTH | DDSD_HEIGHT;
  sd.dwWidth = w;
  sd.dwHeight = h;
  sd.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_VIDEOMEMORY;
  hr = IDirectDraw_CreateSurface(dd, &sd, &off, 0);
  where = 2;
  if (hr != DD_OK) {
    sd.ddsCaps.dwCaps = DDSCAPS_OFFSCREENPLAIN | DDSCAPS_SYSTEMMEMORY;
    hr = IDirectDraw_CreateSurface(dd, &sd, &off, 0);
    where = 1;
  }
  if (hr != DD_OK) {
    off = 0;
    where = 0;
    release();
    return FAIL(E3D_SURFACE, hr);
  }
  off_w = w;
  off_h = h;
  return 0;
}

// the screen's bits a pixel, 0 while closed
DWORD WINAPI E3dDepth(void) { return (DWORD)bytes * 8; }

// where the scope's surface is: 1 in system memory, 2 in video memory, 0
// while closed
DWORD WINAPI E3dWhere(void) { return off ? (DWORD)where : 0; }

// the panel's n colors (RGBQUAD: blue, green, red, 0) in the screen's format
DWORD WINAPI E3dColors(DWORD rgb, DWORD n) {
  const BYTE *q = (const BYTE *)rgb;
  DWORD i;

  for (i = 0; i < n && i < 256; i++, q += 4)
    lut[i] =
        place(q[2], masks[0]) | place(q[1], masks[1]) | place(q[0], masks[2]);
  return i;
}

// microseconds since *t, which becomes now
static DWORD lap(LARGE_INTEGER *t) {
  LARGE_INTEGER now;
  DWORD us;

  if (!qpf.QuadPart)
    return 0;
  QueryPerformanceCounter(&now);
  us = (DWORD)((now.QuadPart - t->QuadPart) * 1000000 / qpf.QuadPart);
  *t = now;
  return us;
}

// w by h pixels of 8 bits at pix, pitch bytes from a row to the next, to
// x, y of the window's client area: 0 or FAIL()
DWORD WINAPI E3dBlit(DWORD pix, DWORD pitch, DWORD w, DWORD h, DWORD x,
                     DWORD y) {
  const BYTE *src = (const BYTE *)pix;
  DDSURFACEDESC sd;
  LARGE_INTEGER t;
  RECT from, to;
  POINT at;
  HRESULT hr;
  DWORD r, c;

  if (!off || w > off_w || h > off_h)
    return E3D_CLOSED;
  if (!qpf.QuadPart)
    QueryPerformanceFrequency(&qpf);
  if (qpf.QuadPart)
    QueryPerformanceCounter(&t);
  ZeroMemory(&sd, sizeof(sd));
  sd.dwSize = sizeof(sd);
  hr = IDirectDrawSurface_Lock(
      off, 0, &sd, DDLOCK_WAIT | DDLOCK_NOSYSLOCK | DDLOCK_WRITEONLY, 0);
  if (hr == DDERR_INVALIDPARAMS) {
    sd.dwSize = sizeof(sd);
    hr = IDirectDrawSurface_Lock(off, 0, &sd, DDLOCK_WAIT, 0);
  }
  t_lock += lap(&t);
  if (hr != DD_OK) {
    if (hr == DDERR_SURFACELOST && IDirectDrawSurface_Restore(off) == DD_OK)
      return FAIL(E3D_LOST, hr);
    return FAIL(E3D_LOCK, hr);
  }
  for (r = 0; r < h; r++, src += pitch) {
    BYTE *row = (BYTE *)sd.lpSurface + r * (DWORD)sd.lPitch;

    switch (bytes) {
    case 2:
      for (c = 0; c < w; c++)
        ((WORD *)row)[c] = (WORD)lut[src[c]];
      break;
    case 3:
      for (c = 0; c < w; c++, row += 3) {
        DWORD v = lut[src[c]];

        row[0] = (BYTE)v;
        row[1] = (BYTE)(v >> 8);
        row[2] = (BYTE)(v >> 16);
      }
      break;
    default:
      for (c = 0; c < w; c++)
        ((DWORD *)row)[c] = lut[src[c]];
    }
  }
  t_conv += lap(&t);
  IDirectDrawSurface_Unlock(off, 0);
  t_unlock += lap(&t);
  at.x = (LONG)x;
  at.y = (LONG)y;
  ClientToScreen(win, &at);
  SetRect(&from, 0, 0, (int)w, (int)h);
  SetRect(&to, at.x, at.y, at.x + (int)w, at.y + (int)h);
  hr = IDirectDrawSurface_Blt(prim, &to, off, &from, DDBLT_WAIT, 0);
  t_blt += lap(&t);
  n_blits++;
  if (hr == DDERR_SURFACELOST) {
    IDirectDrawSurface_Restore(prim);
    IDirectDrawSurface_Restore(off);
    return FAIL(E3D_LOST, hr);
  }
  return hr == DD_OK ? 0 : FAIL(E3D_BLT, hr);
}

void WINAPI E3dClose(void) { release(); }

// the blits since the last call, and their microseconds in Lock, in the
// conversion, in Unlock and in Blt, into 5 DWORDs at out; then from 0
DWORD WINAPI E3dTimes(DWORD out) {
  DWORD *p = (DWORD *)out;

  p[0] = n_blits;
  p[1] = t_lock;
  p[2] = t_conv;
  p[3] = t_unlock;
  p[4] = t_blt;
  n_blits = t_lock = t_conv = t_unlock = t_blt = 0;
  return qpf.QuadPart != 0;
}

static void CALLBACK tick(UINT id, UINT msg, DWORD user, DWORD r1, DWORD r2) {
  (void)id;
  (void)msg;
  (void)user;
  (void)r1;
  (void)r2;
  if (!InterlockedExchange(&waiting, 1))
    PostMessage(tick_win, tick_msg, 0, 0);
}

// msg to hwnd every ms milliseconds, or no more with ms 0: 0, or 1 when no
// timer was left
DWORD WINAPI E3dTick(DWORD hwnd, DWORD msg, DWORD ms) {
  if (timer) {
    timeKillEvent(timer);
    timeEndPeriod(1);
    timer = 0;
  }
  if (!ms)
    return 0;
  tick_win = (HWND)hwnd;
  tick_msg = (UINT)msg;
  waiting = 0;
  timeBeginPeriod(1);
  timer = timeSetEvent((UINT)ms, 1, tick, 0, TIME_PERIODIC);
  if (!timer) {
    timeEndPeriod(1);
    return 1;
  }
  return 0;
}

// the last tick's message was taken: the next may come
void WINAPI E3dAck(void) { InterlockedExchange(&waiting, 0); }
