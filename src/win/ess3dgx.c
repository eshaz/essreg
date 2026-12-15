/*
 * ess3d's panel through ESS3DDD.DLL, its 32-bit helper: the generic thunks
 * that reach it (see ess3dgx.h).
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <stdio.h>
#include <string.h>

#include "ess3dgx.h"

typedef DWORD(FAR PASCAL *LOADLIB32)(LPCSTR, DWORD, DWORD);
typedef DWORD(FAR PASCAL *GETPROC32)(DWORD, LPCSTR);
typedef BOOL(FAR PASCAL *FREELIB32)(DWORD);
// CallProc32W: the arguments, the function, the pointers to convert (bit
// 0 the last argument) and how many arguments
typedef DWORD(FAR PASCAL *CALL32_0)(DWORD, DWORD, DWORD);
typedef DWORD(FAR PASCAL *CALL32_1)(DWORD, DWORD, DWORD, DWORD);
typedef DWORD(FAR PASCAL *CALL32_2)(DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD(FAR PASCAL *CALL32_3)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);
typedef DWORD(FAR PASCAL *CALL32_6)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD,
                                    DWORD, DWORD, DWORD);

#define GX_DLL "ESS3DDD.DLL"
#define TK_DLL "ESS3DTK.DLL"

typedef int(FAR PASCAL *TK_START)(HWND, UINT, UINT);
typedef void(FAR PASCAL *TK_VOID)(void);

static struct {
  FREELIB32 free;
  FARPROC call;
  DWORD lib;
  DWORD open, depth, colors, blit, close, tick, ack, times, where; // exports
  unsigned state;                                                  // GX_*
  HINSTANCE tk; // ESS3DTK.DLL, when its tick runs
  TK_START tk_start;
  TK_VOID tk_stop, tk_ack;
} gx;

// the path of name in the folder of the module inst, in path: 0 or -1
static int beside(HINSTANCE inst, const char *name, char *path, unsigned size) {
  char *p;

  if (!GetModuleFileName(inst, path, size - 13))
    return -1;
  p = strrchr(path, '\\');
  strcpy(p ? p + 1 : path, name);
  return 0;
}

// ESS3DTK.DLL's tick of msg to w every ms milliseconds: 0 or -1
static int tk_open(HINSTANCE inst, HWND w, UINT msg, unsigned ms) {
  char path[144];
  UINT old = SetErrorMode(SEM_NOOPENFILEERRORBOX);

  if (beside(inst, TK_DLL, path, sizeof(path)) < 0) {
    SetErrorMode(old);
    return -1;
  }
  gx.tk = LoadLibrary(path);
  SetErrorMode(old);
  if ((UINT)gx.tk < 32) {
    gx.tk = 0;
    return -1;
  }
  gx.tk_start = (TK_START)GetProcAddress(gx.tk, "TK_START");
  gx.tk_stop = (TK_VOID)GetProcAddress(gx.tk, "TK_STOP");
  gx.tk_ack = (TK_VOID)GetProcAddress(gx.tk, "TK_ACK");
  if (gx.tk_start && gx.tk_stop && gx.tk_ack && !gx.tk_start(w, msg, ms))
    return 0;
  FreeLibrary(gx.tk);
  gx.tk = 0;
  return -1;
}

// the helper and its exports, from the folder of the module inst: 0 or -1
static int load(HINSTANCE inst) {
  HMODULE k = GetModuleHandle("KERNEL");
  LOADLIB32 load32;
  GETPROC32 proc32;
  char path[144];
  WORD v = LOWORD(GetVersion());

  // Windows 95 and later, where 16-bit programs see version 3.95
  if (LOBYTE(v) < 3 || (LOBYTE(v) == 3 && HIBYTE(v) < 95))
    return -1;
  load32 = (LOADLIB32)GetProcAddress(k, MAKEINTRESOURCE(513));
  gx.free = (FREELIB32)GetProcAddress(k, MAKEINTRESOURCE(514));
  proc32 = (GETPROC32)GetProcAddress(k, MAKEINTRESOURCE(515));
  gx.call = GetProcAddress(k, MAKEINTRESOURCE(517));
  if (!load32 || !gx.free || !proc32 || !gx.call)
    return -1;
  if (beside(inst, GX_DLL, path, sizeof(path)) < 0)
    return -1;
  gx.lib = load32(path, 0, 0);
  if (!gx.lib)
    return -1;
  gx.open = proc32(gx.lib, "E3dOpen");
  gx.depth = proc32(gx.lib, "E3dDepth");
  gx.colors = proc32(gx.lib, "E3dColors");
  gx.blit = proc32(gx.lib, "E3dBlit");
  gx.close = proc32(gx.lib, "E3dClose");
  gx.tick = proc32(gx.lib, "E3dTick");
  gx.ack = proc32(gx.lib, "E3dAck");
  gx.times = proc32(gx.lib, "E3dTimes");
  gx.where = proc32(gx.lib, "E3dWhere");
  if (gx.open && gx.depth && gx.colors && gx.blit && gx.close && gx.tick &&
      gx.ack && gx.times && gx.where)
    return 0;
  gx.free(gx.lib);
  gx.lib = 0;
  return -1;
}

unsigned gx_open(HINSTANCE inst, HWND w, unsigned sw, unsigned sh,
                 const RGBQUAD FAR *colors, unsigned n, UINT msg, unsigned ms,
                 int draw, char *why, unsigned why_size) {
  DWORD err;

  gx_close();
  if (ms && tk_open(inst, w, msg, ms) == 0)
    gx.state |= GX_TICK | GX_TICK16;
  if (!draw && (gx.state & GX_TICK)) {
    _bprintf(why, why_size, "DirectDraw=0");
    return gx.state;
  }
  if (load(inst) < 0) {
    _bprintf(why, why_size, "no %s", GX_DLL);
    return gx.state;
  }
  if (!draw)
    _bprintf(why, why_size, "DirectDraw=0");
  else if ((err = ((CALL32_3)gx.call)((DWORD)(UINT)w, sw, sh, gx.open, 0, 3)) !=
           0)
    _bprintf(why, why_size, "%s's DirectDraw: step %u, code %04X", GX_DLL,
             (unsigned)(err & 0xFF), (unsigned)(err >> 16));
  else {
    gx.state |= GX_DRAW;
    ((CALL32_2)gx.call)((DWORD)colors, n, gx.colors, 2, 2);
  }
  if (ms && !(gx.state & GX_TICK) &&
      !((CALL32_3)gx.call)((DWORD)(UINT)w, msg, ms, gx.tick, 0, 3))
    gx.state |= GX_TICK;
  return gx.state;
}

unsigned gx_where(void) {
  return gx.state & GX_DRAW ? (unsigned)((CALL32_0)gx.call)(gx.where, 0, 0) : 0;
}

unsigned gx_depth(void) {
  return gx.state & GX_DRAW ? (unsigned)((CALL32_0)gx.call)(gx.depth, 0, 0) : 0;
}

DWORD gx_blit(const u8 FAR *pix, unsigned pitch, unsigned w, unsigned h, int x,
              int y) {
  if (!(gx.state & GX_DRAW))
    return 0xFF;
  return ((CALL32_6)gx.call)((DWORD)pix, pitch, w, h, (DWORD)(long)x,
                             (DWORD)(long)y, gx.blit, 0x20, 6);
}

void gx_ack(void) {
  if (gx.tk)
    gx.tk_ack();
  else if (gx.state & GX_TICK)
    ((CALL32_0)gx.call)(gx.ack, 0, 0);
}

int gx_times(DWORD *t) {
  if (!(gx.state & GX_DRAW))
    return 0;
  return (int)((CALL32_1)gx.call)((DWORD)(void FAR *)t, gx.times, 1, 1);
}

void gx_close(void) {
  if (gx.tk) {
    gx.tk_stop();
    FreeLibrary(gx.tk);
    gx.tk = 0;
  }
  if (gx.lib) {
    ((CALL32_3)gx.call)(0, 0, 0, gx.tick, 0, 3);
    ((CALL32_0)gx.call)(gx.close, 0, 0);
    gx.free(gx.lib);
    gx.lib = 0;
  }
  gx.state = 0;
}
