/*
 * ddcall drives ESS3DDD.DLL, ess3d's 32-bit helper, as the 16-bit panel
 * does, for tests/test_wine.py: a window, DirectDraw opened on it, four
 * colors, a scope of 92 by 92 pixels in quadrants blitted at 4, 50 of the
 * window, the four quadrants read back from the screen, the blit's times,
 * and the tick counted for a second.
 *
 * Usage:
 *   `ddcall`, in the folder of ESS3DDD.DLL; it prints what it found
 *
 * Notes:
 *
 * Wine shows a DirectDraw blit on the window a moment after it returns, so
 * the screen is read after 300 ms of the window's messages.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <windows.h>

#include <stdio.h>

#define TICK (WM_USER + 0x40)

typedef DWORD(WINAPI *F0)(void);
typedef DWORD(WINAPI *F1)(DWORD);
typedef DWORD(WINAPI *F2)(DWORD, DWORD);
typedef DWORD(WINAPI *F3)(DWORD, DWORD, DWORD);
typedef DWORD(WINAPI *F6)(DWORD, DWORD, DWORD, DWORD, DWORD, DWORD);

static F0 ack;
static int ticks;

static LRESULT CALLBACK proc(HWND w, UINT m, WPARAM a, LPARAM b) {
  if (m == TICK) {
    ticks++;
    ack();
    return 0;
  }
  return DefWindowProc(w, m, a, b);
}

// the window's messages for ms milliseconds
static void pump(DWORD ms) {
  DWORD t0 = GetTickCount();
  MSG msg;

  while (GetTickCount() - t0 < ms) {
    while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE))
      DispatchMessage(&msg);
    Sleep(1);
  }
}

int main(void) {
  // blue, green, red, 0 a color: black, red, green, blue
  static BYTE quad[16] = {0, 0, 0, 0, 0, 0, 255, 0, 0, 255, 0, 0, 255, 0, 0, 0};
  static BYTE pix[92 * 92];
  HMODULE h = LoadLibrary("ESS3DDD.DLL");
  F0 depth, close_dd;
  F1 times;
  DWORD t[5];
  F2 colors;
  F3 open_dd, tick;
  F6 blit;
  WNDCLASS wc;
  HWND w;
  HDC dc;
  DWORD r;
  int x, y;

  if (!h) {
    printf("no helper\n");
    return 1;
  }
  open_dd = (F3)GetProcAddress(h, "E3dOpen");
  depth = (F0)GetProcAddress(h, "E3dDepth");
  colors = (F2)GetProcAddress(h, "E3dColors");
  blit = (F6)GetProcAddress(h, "E3dBlit");
  close_dd = (F0)GetProcAddress(h, "E3dClose");
  tick = (F3)GetProcAddress(h, "E3dTick");
  ack = (F0)GetProcAddress(h, "E3dAck");
  times = (F1)GetProcAddress(h, "E3dTimes");
  if (!open_dd || !depth || !colors || !blit || !close_dd || !tick || !ack ||
      !times) {
    printf("exports missing\n");
    return 1;
  }
  memset(&wc, 0, sizeof(wc));
  wc.lpfnWndProc = proc;
  wc.hInstance = GetModuleHandle(0);
  wc.lpszClassName = "ddcall";
  RegisterClass(&wc);
  w = CreateWindow("ddcall", "ddcall", WS_POPUP | WS_VISIBLE, 100, 100, 240,
                   200, 0, 0, wc.hInstance, 0);
  pump(100);
  r = open_dd((DWORD)w, 92, 92);
  printf("open %08lx depth %lu\n", r, depth());
  printf("colors %lu\n", colors((DWORD)quad, 4));
  for (y = 0; y < 92; y++)
    for (x = 0; x < 92; x++)
      pix[y * 92 + x] = (BYTE)(((y < 46 ? 1 : 3) + (x >= 46)) & 3);
  printf("blit %08lx\n", blit((DWORD)pix, 92, 92, 92, 4, 50));
  pump(300);
  dc = GetDC(0);
  printf("screen %06lx %06lx %06lx %06lx\n", GetPixel(dc, 114, 160),
         GetPixel(dc, 184, 160), GetPixel(dc, 114, 230),
         GetPixel(dc, 184, 230));
  ReleaseDC(0, dc);
  printf("oversize %08lx\n", blit((DWORD)pix, 92, 93, 92, 4, 50));
  r = times((DWORD)t);
  printf("times %lu %lu\n", r, t[0]);
  printf("tick %lu\n", tick((DWORD)w, TICK, 40));
  pump(1000);
  tick(0, 0, 0);
  printf("ticks %d\n", ticks);
  close_dd();
  printf("closed %08lx\n", blit((DWORD)pix, 92, 92, 92, 4, 50));
  DestroyWindow(w);
  return 0;
}
