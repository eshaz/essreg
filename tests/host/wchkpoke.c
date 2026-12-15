/*
 * wchkpoke is a 16-bit Windows helper for tests/test_wine.py.
 *
 * Usage:
 *   wchkpoke [close]
 *
 * It waits up to a minute for esswchk's window, by its caption, and
 * posts it what Escape gives a dialog, WM_COMMAND with IDCANCEL, which
 * must not stop the run. Two seconds later it posts the Stop button's
 * WM_COMMAND, or with close the WM_CLOSE of the window's close box.
 * Exit codes: 0 posted, 1 no window.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <windows.h>

#include <string.h>

#define IDC_STOP 105 // esswchk's Stop button

// ms pass with the messages pumped
static void wait_ms(DWORD ms) {
  DWORD t0 = GetTickCount();
  MSG msg;

  while (GetTickCount() - t0 < ms)
    if (PeekMessage(&msg, 0, 0, 0, PM_REMOVE)) {
      TranslateMessage(&msg);
      DispatchMessage(&msg);
    } else {
      Yield();
    }
}

int PASCAL WinMain(HINSTANCE inst, HINSTANCE prev, LPSTR cmd, int show) {
  DWORD t0 = GetTickCount();
  HWND w;

  (void)inst;
  (void)prev;
  (void)show;
  while (!(w = FindWindow(NULL, "ES1869 Windows checks")))
    if (GetTickCount() - t0 > 60000)
      return 1;
    else
      wait_ms(100);
  PostMessage(w, WM_COMMAND, IDCANCEL, 0);
  wait_ms(2000);
  if (cmd && !_fstrcmp(cmd, "close"))
    PostMessage(w, WM_CLOSE, 0, 0);
  else
    PostMessage(w, WM_COMMAND, IDC_STOP, 0);
  return 0;
}
