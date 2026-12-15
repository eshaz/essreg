/*
 * ESS3DTK.DLL, the tick of ess3d's panel on Windows: a multimedia timer
 * that posts a message to the panel's window every few milliseconds, faster
 * than a 16-bit program's own timers, at 18 a second at best. ESS3DDD.DLL's
 * tick doesn't run on Windows 98, whose 32-bit multimedia timer needs a
 * thread of the program's own, which a 16-bit program can't make.
 *
 * Notes:
 *
 * MMSYSTEM calls a timer's callback at interrupt time, so it lives in a
 * DLL whose code and data are fixed (ess3d.mk1's link), loads its own data
 * segment, and does nothing but PostMessage, which Windows allows there,
 * and that only once the last message was taken (tk_ack), so that the
 * panel's queue never fills. WEP stops a timer left running.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <windows.h>

#include <mmsystem.h>

static HWND tk_win;
static UINT tk_msg;
static UINT tk_id;              // the timer, 0 while none runs
static volatile int tk_waiting; // a message waits for the panel

// MMSYSTEM's callback, at interrupt time
void CALLBACK __export __loadds tk_tick(UINT id, UINT msg, DWORD user, DWORD r1,
                                        DWORD r2) {
  (void)id;
  (void)msg;
  (void)user;
  (void)r1;
  (void)r2;
  if (tk_waiting)
    return;
  tk_waiting = 1;
  if (!PostMessage(tk_win, tk_msg, 0, 0))
    tk_waiting = 0;
}

void FAR PASCAL __export tk_stop(void) {
  if (!tk_id)
    return;
  timeKillEvent(tk_id);
  timeEndPeriod(1);
  tk_id = 0;
}

// msg to w every ms milliseconds: 0, or -1 when no timer was left
int FAR PASCAL __export tk_start(HWND w, UINT msg, UINT ms) {
  tk_stop();
  tk_win = w;
  tk_msg = msg;
  tk_waiting = 0;
  timeBeginPeriod(1);
  tk_id = timeSetEvent(ms, 1, (LPTIMECALLBACK)tk_tick, 0, TIME_PERIODIC);
  if (!tk_id) {
    timeEndPeriod(1);
    return -1;
  }
  return 0;
}

// the last tick's message was taken: the next may come
void FAR PASCAL __export tk_ack(void) { tk_waiting = 0; }

int FAR PASCAL LibMain(HINSTANCE inst, WORD dataseg, WORD heapsize,
                       LPSTR cmdline) {
  (void)inst;
  (void)dataseg;
  (void)heapsize;
  (void)cmdline;
  return 1;
}

int FAR PASCAL __export WEP(int exiting) {
  (void)exiting;
  tk_stop();
  return 1;
}
