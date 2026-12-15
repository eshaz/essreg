/*
 * ess3d's tray icon. "ess3d tray" puts an icon in the taskbar's
 * notification area: a small cube in the colors of Windows 98's bevels, its
 * front green while the effect is heard and silver when it's off, and while
 * the limit holds the effect down, a color from yellow-green to red as it
 * holds it further down. A left click on it opens the 3-D panel (ess3dpw.c),
 * a popup of its own drawn by src/ui with every 3-D setting, and a right
 * click its menu: Open panel, Help, which opens the manual ESS3D.HLP next to
 * ess3d.exe through WinHelp, and Close tray icon, which ends the tray. F1
 * over a part's help in the panel opens the manual at that part.
 *
 * Notes:
 *
 * Shell_NotifyIcon is only in the 32-bit SHELL32.DLL. A 16-bit program
 * reaches it through the generic thunks of Windows 95's KERNEL:
 * LoadLibraryEx32W (513), GetProcAddress32W (515) and CallProc32W (517).
 * On Windows 9x a 16-bit window or icon handle is also the 32-bit one.
 *
 * While the effect and the limit are on, the tray reads 5Eh, the effect's
 * live gain, every LIMIT_MS where reading the mixer has no side effects,
 * and gives the shell a new icon only when its color's step changes; the
 * log has the step, at most a line a second. The tooltip and the log
 * follow the panel's changes once they stop, so that a drag calls neither
 * the shell nor the file at every step.
 *
 * The panel opens above the mouse, where the icon was clicked, and closes
 * when another window comes to the front, like the tray's menus, on a
 * second click on the icon, or with Esc. It
 * watches the foreground window instead of its own activation, since
 * Windows may not let it take the focus. What the panel sets goes to the
 * chip at once, and the icon, its tooltip and the log follow. If
 * ess3d.exe was replaced while the tray runs, the panel's status strip
 * says so, as Windows starts every ess3d from the running copy. With the
 * register interface of the rebuilt ES1869.VXD, the icon also checks the
 * setting every few seconds, so it follows the Windows mixer, and the
 * panel reads the effect's live gain.
 *
 * With AUTO on, the panel steers the level from the processor's output as
 * long as the tray runs, shown or not (ess3dpw.c): its writes move the icon
 * and the tooltip without a line in the log for each, a level from the
 * command line reaches its ceiling through TRAY_AUTO, and the tray gives
 * the user's setting back as it closes and as Windows ends, which sends
 * WM_ENDSESSION but no WM_DESTROY.
 *
 * Explorer may not be ready when the tray starts from the StartUp folder,
 * and on Windows 98 it restarts after a crash: an icon the shell refused
 * is added again every 2 s until it's there, and again when the new
 * taskbar says "TaskbarCreated".
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <windows.h>

#include <mmsystem.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "ess3d.h"
#include "ess3dpw.h"
#include "ess3dtr.h"
#include "esscat.h"
#include "esshw.h"
#include "essio.h"
#include "wheel.h"
#include "winio.h"

#define TRAY_TITLE "ES1869 3-D"
#define WM_TRAYICON (WM_USER + 20) // lParam: the mouse message on the icon
#define TRAY_ID 1
#define POLL_TIMER 1
#define POLL_MS 3000
#define PANEL_TIMER 2 // while the panel is up: is it still in front
#define PANEL_MS 250
#define ADD_TIMER 3    // the shell refused the icon: try again
#define SETTLE_TIMER 4 // the panel's changes stopped: the tooltip and log
#define SETTLE_MS 300
#define LIMIT_TIMER 5 // while the limit is on: how far it holds the gain
#define LIMIT_MS 250
#define LIM_STEPS 5 // the icon's colors for that, yellow-green to red
#define IDM_OPEN 1  // the icon's menu
#define IDM_CLOSE 2
#define IDM_HELP 3
#define ADD_MS 2000

// Shell_NotifyIcon
#define NIM_ADD 0
#define NIM_MODIFY 1
#define NIM_DELETE 2
#define NIF_MESSAGE 1
#define NIF_ICON 2
#define NIF_TIP 4

// NOTIFYICONDATA of Windows 95, as the 32-bit shell reads it
struct nid32 {
  DWORD size;
  DWORD hwnd;
  DWORD id;
  DWORD flags;
  DWORD message;
  DWORD icon;
  char tip[64];
};

// the generic thunks: CallProc32W(args..., proc, pointer mask, count)
typedef DWORD(FAR PASCAL *LOADLIB32)(LPCSTR, DWORD, DWORD);
typedef DWORD(FAR PASCAL *GETPROC32)(DWORD, LPCSTR);
typedef BOOL(FAR PASCAL *FREELIB32)(DWORD);
typedef DWORD(FAR PASCAL *CALL32_0)(DWORD, DWORD, DWORD);
typedef DWORD(FAR PASCAL *CALL32_1)(DWORD, DWORD, DWORD, DWORD);
typedef DWORD(FAR PASCAL *CALL32_2)(DWORD, DWORD, DWORD, DWORD, DWORD);

static struct {
  LOADLIB32 load;
  GETPROC32 proc;
  FREELIB32 free;
  FARPROC call;
  DWORD shell32, user32;
  DWORD notify;     // Shell_NotifyIconA
  DWORD foreground; // SetForegroundWindow
  DWORD getfg;      // GetForegroundWindow
} w32;

static HINSTANCE inst;
static const struct ess3d_cmd *cmd;
static HWND tray, panel;
static HICON icon_on, icon_off, icon_lim[LIM_STEPS];
static int lim_step; // 0, or 1 to LIM_STEPS as the limit holds the gain down
static struct nid32 nid;
static struct ess3d_state cur; // the setting as the chip returned it
static int cur_err;            // reading or writing it failed
static UINT taskbar_created;   // Explorer restarted: add the icon again
static int shown;              // the shell has the icon
static UINT panel_fg;          // the window in front while the panel is up
static DWORD hidden_at;        // GetTickCount() when the panel last hid
static long exe_time;          // ess3d.exe's time and size at the start
static long exe_size;

HWND tray_window(void) { return FindWindow(TRAY_CLASS, 0); }

void tray_changed(void) {
  HWND w = tray_window();

  if (w)
    PostMessage(w, TRAY_CHANGED, 0, 0);
}

static void tray_log(const char *text) {
  char line[136];

  if (!cmd->log[0])
    return;
  sprintf(line, "tray: %.128s", text);
  ess3d_log(cmd->log, line);
}

// --- the 32-bit shell -------------------------------------------------------

static int w32_load(void) {
  HMODULE k = GetModuleHandle("KERNEL");

  // Windows 95 and later, where 16-bit programs see version 3.95
  if (LOBYTE(LOWORD(GetVersion())) < 3 ||
      (LOBYTE(LOWORD(GetVersion())) == 3 && HIBYTE(LOWORD(GetVersion())) < 95))
    return -1;
  w32.load = (LOADLIB32)GetProcAddress(k, MAKEINTRESOURCE(513));
  w32.free = (FREELIB32)GetProcAddress(k, MAKEINTRESOURCE(514));
  w32.proc = (GETPROC32)GetProcAddress(k, MAKEINTRESOURCE(515));
  w32.call = GetProcAddress(k, MAKEINTRESOURCE(517));
  if (!w32.load || !w32.free || !w32.proc || !w32.call)
    return -1;
  w32.shell32 = w32.load("SHELL32.DLL", 0, 0);
  w32.user32 = w32.load("USER32.DLL", 0, 0);
  if (w32.shell32)
    w32.notify = w32.proc(w32.shell32, "Shell_NotifyIconA");
  if (w32.user32) {
    w32.foreground = w32.proc(w32.user32, "SetForegroundWindow");
    w32.getfg = w32.proc(w32.user32, "GetForegroundWindow");
  }
  return w32.notify ? 0 : -1;
}

static void w32_free(void) {
  if (w32.shell32)
    w32.free(w32.shell32);
  if (w32.user32)
    w32.free(w32.user32);
}

// Shell_NotifyIconA(msg, &nid), the pointer converted to a flat one
static BOOL notify(DWORD msg) {
  return (BOOL)((CALL32_2)w32.call)(msg, (DWORD)(void FAR *)&nid, w32.notify, 1,
                                    2);
}

// bring the panel to the front, so a click elsewhere closes it
static void to_front(HWND w) {
  if (w32.foreground)
    ((CALL32_1)w32.call)((DWORD)(UINT)w, w32.foreground, 0, 1);
  else
    SetActiveWindow(w);
}

// the window in front, as the low word of its handle: the 16-bit one
static UINT foreground(void) {
  return w32.getfg ? LOWORD(((CALL32_0)w32.call)(w32.getfg, 0, 0)) : 0;
}

// --- the setting ------------------------------------------------------------

static void read_setting(void) {
  int err = winio_begin();

  if (err == 0) {
    err = ess3d_read(&cur);
    winio_end();
  }
  cur_err = err < 0 ? err : 0;
}

static void state_text(char *buf, unsigned size) {
  if (cur_err)
    sprintf(buf, "3-D: %.50s", esshw_strerror(cur_err));
  else
    ess3d_text(&cur, buf, size);
}

// the icon and its tooltip follow the setting; one the shell doesn't
// have is added, and one it refuses is tried again on a timer
static DWORD icon_now(void) {
  if (cur_err || !cur.enable || !cur.run)
    return (DWORD)(UINT)icon_off;
  return (DWORD)(UINT)(cur.limit && lim_step ? icon_lim[lim_step - 1]
                                             : icon_on);
}

// the steps of the icon's color by how far the limit holds the gain under
// its full 4 times 52h, in 5Eh's steps of 0.1875 dB: up to 2, 4, 7 and 11 dB
// and more; 0 while it doesn't
static int lim_of(int live) {
  static const u8 top[LIM_STEPS - 1] = {10, 21, 37, 58};
  int held = 4 * cur.level - live, k;

  if (live < 0 || held <= 0)
    return 0;
  for (k = 0; k < LIM_STEPS - 1 && held > top[k]; k++)
    ;
  return k + 1;
}

// the limit's watch, while the effect and the limit are on and the mixer
// can be read without side effects
static int watching;

static void limit_watch(void) {
  int want = !cur_err && cur.enable && cur.run && cur.limit && winio_can_poll();

  if (want && !watching)
    watching = SetTimer(tray, LIMIT_TIMER, LIMIT_MS, 0) != 0;
  if (!want && watching) {
    KillTimer(tray, LIMIT_TIMER);
    watching = 0;
  }
  if (!watching)
    lim_step = 0;
}

static void icon_update(void);

static int lim_said = -1; // the step the log gave last
static DWORD lim_said_at; // and when, by GetTickCount()

// how far the limit holds the gain now, and the icon's color for it, in
// the log at most once a second
static void limit_look(void) {
  char line[48];
  int v = -1, k;

  if (winio_begin() == 0) {
    v = esshw_mixer_read(0x5E);
    winio_end();
  }
  k = lim_of(v);
  if (k != lim_step) {
    lim_step = k;
    icon_update();
  }
  if (k != lim_said && GetTickCount() - lim_said_at >= 1000) {
    sprintf(line, "limit step %d, 5Eh at %d", k, v);
    tray_log(line);
    lim_said = k;
    lim_said_at = GetTickCount();
  }
}

static void icon_update(void) {
  char tip[sizeof(nid.tip)];

  limit_watch();
  // the shell only when the icon or its tooltip changed
  state_text(tip, sizeof(tip));
  if (shown && nid.icon == icon_now() && !strcmp(tip, nid.tip))
    return;
  nid.icon = icon_now();
  strcpy(nid.tip, tip);
  if (shown && notify(NIM_MODIFY))
    return;
  // gone without "TaskbarCreated", or never added
  shown = notify(NIM_ADD) != 0;
  if (shown)
    KillTimer(tray, ADD_TIMER);
  else if (!SetTimer(tray, ADD_TIMER, ADD_MS, 0))
    tray_log("no timer left to add the icon again");
}

static int settle_err;  // what the panel's changes returned, the worst
static int settle_loud; // one of them was the user's, not AUTO's

// the panel's changes stopped: the tooltip, and the log unless they were
// all AUTO's
static void settled(void) {
  char text[96];

  KillTimer(tray, SETTLE_TIMER);
  icon_update();
  state_text(text, sizeof(text));
  if (settle_err == ESS3D_MISMATCH)
    strncat(text, " (not what was written)", sizeof(text) - 1 - strlen(text));
  if (settle_loud || settle_err)
    tray_log(text);
  settle_err = settle_loud = 0;
}

// a change from the panel: the icon at once if it turns on or off, and the
// tooltip and the log once the changes stop, so that a drag doesn't call
// the shell or write the log at every step
static void changed(int err, int quiet) {
  cur_err = err < 0 ? err : 0;
  if (err < 0)
    read_setting();
  if (nid.icon != icon_now())
    icon_update();
  pw_set(&cur, cur_err);
  if (err < 0 || (err == ESS3D_MISMATCH && settle_err >= 0))
    settle_err = err;
  if (!quiet)
    settle_loud = 1;
  if (!SetTimer(tray, SETTLE_TIMER, SETTLE_MS, 0))
    settled();
}

// the panel wrote the chip: the icon, its tooltip and the log follow
static void panel_wrote(int err, const struct ess3d_state *s, int quiet) {
  if (err >= 0)
    cur = *s;
  changed(err, quiet);
}

static void panel_hide(void) {
  KillTimer(tray, PANEL_TIMER);
  if (panel && IsWindowVisible(panel)) {
    pw_hide();
    hidden_at = GetTickCount();
  }
}

// the panel closed itself, from Esc
static void panel_closed(void) {
  KillTimer(tray, PANEL_TIMER);
  hidden_at = GetTickCount();
}

// close the panel when another window comes to the front: first note
// the one in front when it opened (or the panel), then watch for a change
static void panel_check(void) {
  UINT fg = foreground();

  if (!fg)
    return;
  if (fg == (UINT)panel || !panel_fg)
    panel_fg = fg;
  else if (fg != panel_fg)
    panel_hide();
}

// ess3d.exe's time and size, 0 if it can't be read
static void exe_stat(long *t, long *size) {
  char path[144];
  struct stat st;

  *t = *size = 0;
  if (GetModuleFileName(inst, path, sizeof(path)) && stat(path, &st) == 0) {
    *t = (long)st.st_mtime;
    *size = (long)st.st_size;
  }
}

// a different ess3d.exe was copied over the one this copy started from
static int exe_replaced(void) {
  long t, size;

  exe_stat(&t, &size);
  return exe_time && t && (t != exe_time || size != exe_size);
}

// the panel above the mouse, where the icon was clicked
static void panel_show(void) {
  POINT pt;

  if (!panel)
    return;
  read_setting();
  icon_update();
  pw_set(&cur, cur_err);
  // while this copy runs, every ess3d starts from it, also after a newer
  // ess3d.exe was copied over it
  pw_status(exe_replaced() ? "Replaced: start ess3d tray again" : "");
  if (exe_replaced())
    tray_log("ess3d.exe was replaced: this is still the old copy");
  GetCursorPos(&pt);
  pw_show(pt.x, pt.y);
  to_front(panel);
  panel_fg = 0;
  if (!SetTimer(tray, PANEL_TIMER, PANEL_MS, 0))
    tray_log("no timer left: the panel closes with Esc");
  tray_log("panel");
}

// the manual, ESS3D.HLP next to ess3d.exe, at a topic of the panel's, or
// at its contents for 0; WinHelp says itself if the file is missing
static int helped; // WinHelp has had the manual
static void manual(int topic) {
  char path[144];

  ess3d_path("ESS3D.HLP", path, sizeof(path));
  if (WinHelp(tray, path, topic ? HELP_CONTEXT : HELP_CONTENTS, (DWORD)topic))
    helped = 1;
  else
    tray_log("WinHelp refused ESS3D.HLP");
}

// the icon's menu at the mouse; its choice comes back as WM_COMMAND
static void icon_menu(void) {
  HMENU m = CreatePopupMenu();
  POINT pt;

  if (!m) {
    tray_log("no memory for the icon's menu");
    return;
  }
  AppendMenu(m, MF_STRING, IDM_OPEN, "&Open panel");
  AppendMenu(m, MF_STRING, IDM_HELP, "&Help");
  AppendMenu(m, MF_SEPARATOR, 0, 0);
  AppendMenu(m, MF_STRING, IDM_CLOSE, "&Close tray icon");
  GetCursorPos(&pt);
  // a menu of a window that isn't in front stays up after a click
  // elsewhere, and the message after it lets the menu close at once
  to_front(tray);
  TrackPopupMenu(m, TPM_RIGHTALIGN | TPM_RIGHTBUTTON, pt.x, pt.y, 0, tray, 0);
  PostMessage(tray, WM_NULL, 0, 0);
  DestroyMenu(m);
}

// --- the tray window --------------------------------------------------------

LRESULT CALLBACK __export tray_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
  struct ess3d_state old;

  if (msg == taskbar_created && msg) {
    // a new taskbar, after Explorer restarted
    shown = 0;
    icon_update();
    tray_log("icon added again");
    return 0;
  }
  switch (msg) {
  case WM_TRAYICON:
    if (lp == WM_RBUTTONUP) {
      if (panel && IsWindowVisible(panel))
        panel_hide();
      icon_menu();
      return 0;
    }
    if (lp != WM_LBUTTONUP)
      return 0;
    // a second click closes it, also when pressing the button on the
    // taskbar just closed it
    if (panel && IsWindowVisible(panel))
      panel_hide();
    else if (GetTickCount() - hidden_at > 500)
      panel_show();
    return 0;
  case TRAY_PANEL:
    // a second ess3d tray, as a click on the icon: it opens or closes
    if (panel && IsWindowVisible(panel))
      panel_hide();
    else
      panel_show();
    return 0;
  case TRAY_CHANGED:
    read_setting();
    icon_update();
    pw_set(&cur, cur_err);
    return 0;
  case TRAY_AUTO:
    // a command's level, while AUTO steers: its ceiling
    return (LRESULT)pw_auto_level((int)wp, (int)lp);
  case WM_ENDSESSION:
    // Windows ends without WM_DESTROY: AUTO gives the setting back now
    if (wp) {
      pw_end();
      tray_log("Windows ends");
    }
    return 0;
  case WM_TIMER:
    if (wp == PANEL_TIMER) {
      panel_check();
      return 0;
    }
    if (wp == SETTLE_TIMER) {
      settled();
      return 0;
    }
    if (wp == LIMIT_TIMER) {
      limit_look();
      return 0;
    }
    if (wp == ADD_TIMER) {
      icon_update();
      if (shown)
        tray_log("icon added");
      return 0;
    }
    // with the register interface, reading has no side effects
    old = cur;
    read_setting();
    if (memcmp(&old, &cur, sizeof(cur))) {
      icon_update();
      pw_set(&cur, cur_err);
    }
    return 0;
  case WM_COMMAND:
    if (wp == IDM_OPEN)
      panel_show();
    else if (wp == IDM_HELP)
      manual(0);
    else if (wp == IDM_CLOSE)
      DestroyWindow(w);
    return 0;
  case WM_CLOSE:
    DestroyWindow(w);
    return 0;
  case WM_DESTROY:
    // AUTO gives the setting back while the icon can still follow it, and
    // the panel's window, which goes after the icon, calls back no more
    pw_end();
    KillTimer(w, POLL_TIMER);
    KillTimer(w, PANEL_TIMER);
    KillTimer(w, ADD_TIMER);
    KillTimer(w, LIMIT_TIMER);
    watching = 0;
    if (settle_err || KillTimer(w, SETTLE_TIMER))
      settled();
    if (shown)
      notify(NIM_DELETE);
    pw_changed = 0;
    if (panel)
      DestroyWindow(panel);
    panel = 0; // the message loop runs until WM_QUIT
    if (helped) {
      char path[144];

      ess3d_path("ESS3D.HLP", path, sizeof(path));
      WinHelp(w, path, HELP_QUIT, 0);
    }
    tray_log("closed");
    PostQuitMessage(0);
    return 0;
  }
  return DefWindowProc(w, msg, wp, lp);
}

HWND tray_claim(HINSTANCE hinst) {
  WNDCLASS wc;

  inst = hinst;
  memset(&wc, 0, sizeof(wc));
  wc.lpfnWndProc = tray_proc;
  wc.hInstance = inst;
  wc.lpszClassName = TRAY_CLASS;
  RegisterClass(&wc);
  tray = CreateWindow(TRAY_CLASS, TRAY_TITLE, WS_OVERLAPPED, 0, 0, 0, 0, 0, 0,
                      inst, 0);
  return tray;
}

int tray_run(const struct ess3d_cmd *c) {
  MSG msg;

  cmd = c;
  if (w32_load() < 0) {
    if (!c->quiet)
      MessageBox(0, "The tray icon needs Windows 95 or later.", TRAY_TITLE,
                 MB_OK | MB_ICONEXCLAMATION);
    tray_log("no tray on this Windows");
    DestroyWindow(tray);
    return 2;
  }
  taskbar_created = RegisterWindowMessage("TaskbarCreated");
  icon_on = LoadIcon(inst, "ICON_ON");
  icon_off = LoadIcon(inst, "ICON_OFF");
  icon_lim[0] = LoadIcon(inst, "ICON_LIM1");
  icon_lim[1] = LoadIcon(inst, "ICON_LIM2");
  icon_lim[2] = LoadIcon(inst, "ICON_LIM3");
  icon_lim[3] = LoadIcon(inst, "ICON_LIM4");
  icon_lim[4] = LoadIcon(inst, "ICON_LIM5");
  // owned by the tray's window, so the panel gets no taskbar button
  panel = pw_create(inst, tray);
  if (!panel) {
    tray_log("not enough memory for the panel");
    DestroyWindow(tray);
    w32_free();
    return 2;
  }
  pw_changed = panel_wrote;
  pw_hidden = panel_closed;
  pw_log = tray_log;
  pw_manual = manual;

  memset(&nid, 0, sizeof(nid));
  nid.size = sizeof(nid);
  nid.hwnd = (DWORD)(UINT)tray;
  nid.id = TRAY_ID;
  nid.flags = NIF_MESSAGE | NIF_ICON | NIF_TIP;
  nid.message = WM_TRAYICON;
  read_setting();
  icon_update();
  // the panel drawn now, so that its first open only copies it
  pw_set(&cur, cur_err);
  pw_prepare();
  tray_log(shown ? "started" : "started, the icon comes when the taskbar does");
  if (winio_can_poll() && !SetTimer(tray, POLL_TIMER, POLL_MS, 0))
    tray_log("no timer left: the icon won't follow the Windows mixer");

  // the mouse wheel turns the panel's slider under the pointer
  wheel_init();
  exe_stat(&exe_time, &exe_size);
  while (wheel_get(&msg)) {
    TranslateMessage(&msg);
    DispatchMessage(&msg);
  }
  wheel_free();
  w32_free();
  return 0;
}
