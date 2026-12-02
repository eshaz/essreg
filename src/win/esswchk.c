/*
 * esswchk checks in Windows 98 that the drivers' fixes work on the card:
 * the VxD's reads of a moving DMA count, the Audio 1 player's positions and
 * its drain, the FM's sides on the ESFM and OPL3 MIDI devices and its rate
 * through the FM recording device, a song played to its end through both
 * MIDI devices and in the program for .MID files, and sb16test in a DOS box
 * on the VxD's Sound Blaster 16. A recorded run adds sounds after DTMF
 * markers, which tools/wchkrec.py measures in the recording of the line
 * out.
 *
 * Usage:
 *   `esswchk [options]`
 *
 *   (none)     the whole run, after an OK: as /go
 *   /go        essinst puts the drivers of esswchk's folder in, then
 *              Windows ends for ESSCHECK.BAT in DOS and comes back by
 *              itself, where ESSCHECK's StartUp batch runs esswchk /auto /R
 *   /auto      every check at once, with no question; the summary stays
 *              in the window
 *   /R         a recorded run: a level tone, a start marker, the sounds
 *              after their markers, an end marker
 *   /once=FILE delete FILE as the run starts, and again when it ends if it
 *              is still there, as ESSCHECK's StartUp batch wants, so that
 *              the next start of Windows doesn't run it again
 *   /out=FILE  the report, WCHECK.TXT in esswchk's directory if left out
 *   /log=FILE  the log, ESSWCHK.LOG next to the report if left out
 *   /nobox     no DOS box: the report gives sb16test's command line
 *   /midi=FILE the song played to its end, the first .MID or .RMI file in
 *              esswchk's directory if left out, GMCHECK.MID only when
 *              there's no other
 *   /nomidi    no song
 *   /q         the window closes when the run ends
 *   /sim       made-up measures of the fixed drivers, without the card;
 *              /sim=old those of the drivers before the fixes; /sim=ends
 *              and /sim=place a program for .MID files that stops a song
 *              where a track ends, or at a place in it
 *   /base=220, /cfg=800, /novxd  as for essctl
 *
 * Notes:
 *
 * The checks run one after the other, each straight through, with
 * Windows' messages pumped between its steps, so that the other programs
 * and the driver's messages run; a WM_QUIT there stops the run and is
 * posted again for the main loop. The measures and verdicts are wchk.c's.
 * Each check's lines go to the report as they come, committed to the disk,
 * as NAME.$$$, which gets its name once the run ends: a run ended by force
 * leaves what it measured.
 *
 * Nothing shows a message box, since nobody may be watching: problems go to
 * the log and to the window. Only the whole run started without options,
 * by a person, asks its OK and says when Windows didn't end.
 * ExitWindowsExec runs ESSCHECK.BAT through COMSPEC with /W and esswchk's
 * folder, so that the batch finds the programs there and leaves Windows'
 * start to WIN.COM. esswchk changes no setting: it opens the
 * devices as any program does, sends each FM device program 0 and its
 * controllers' reset (CC121) before it closes it, and leaves the mixer to
 * the drivers. Before the DOS box it closes every device it opened. The
 * report lists the MIDI list of the Multimedia control panel, where essinst
 * adds the OPL3 device's driver, ESFMOPL3.DRV, the card's MIDI drivers, and
 * the MIDI mapper's choice, and checks that Windows kept the OPL3 device's
 * entry (opl.list).
 *
 * The song (midi.*) plays through the OPL3 device and the ESFM device,
 * each as short messages sent on time, as Winamp's MIDI output sends them,
 * and as a midiStream, as Media Player plays it, while the FM recording
 * device records the FM digitally. Every 250 ms esswchk reads ESFM.DRV's
 * counts of the device's session (version 8): the messages the driver took
 * and the ones it refused. A run passes when the sound lasts to the song's
 * end, the driver took every message, and nothing was refused. The devices'
 * sessions before esswchk ran come first, such as a player's just before,
 * and then the song opens in the program for .MID files, before the DOS
 * box, whose VM can hold the card until it closes. esswchk watches
 * every session it opens on either device, and Winamp's own state and
 * position through its window's messages (IPC_ISPLAYING,
 * IPC_GETOUTPUTTIME), until the song is over, then tells Winamp to stop.
 * When the program's messages stop early with nothing refused, it plays two
 * copies of the song in the same program, written next to esswchk and
 * deleted after: WCHKENDS.MID, whose tracks all end at the song's end, and
 * if that stops too, WCHKLATE.MID, the song from 45 s before the stop. The
 * first tells a stop where a track ends from the rest, the second a place
 * in the song from a time of playing (midi.copies).
 *
 * The recorded run's markers are BADC at the start, CDAB at the end and #,
 * the sound's number in three digits, * before each sound, so that one
 * recording can hold essprobe's run too, whose markers differ. A sound
 * expects its tone on a side (left), the same with a pause (lpause), both
 * DACs in step (step), or the FM's piano, not a clean tone, on a side by
 * its level (fml, fmr).
 *
 * Exit codes: 0 done, 1 stopped, 2 could not run, 3 bad command line, 4
 * some check failed.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <windows.h>

#include <dos.h>
#include <errno.h>
#include <fcntl.h>
#include <io.h>
#include <math.h>
#include <mmsystem.h>
#include <shellapi.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <time.h>

#include "esfmlive.h"
#include "esshw.h"
#include "midifile.h"
#include "midireg.h"
#include "sbtsound.h"
#include "vxdapi.h"
#include "wavestat.h"
#include "wchk.h"
#include "winio.h"

#define VERSION "1.15"
#define TITLE "ES1869 Windows checks"
#define SIM_ENDS 1  // /sim=ends
#define SIM_PLACE 2 // /sim=place
#define IDC_CHECK 101
#define IDC_STEP 102
#define IDC_COUNTS 103
#define IDC_LAST 104
#define IDC_STOP 105
#define IDC_CLOSE 106

#define READINGS 100000UL // VxD 0004 calls a count check takes
#define CHUNK 250         // of them in a row, then the messages
#define POS_SECS 60       // a1.position's stream
#define DRAIN_RUNS 3
#define FM_NOTE_MS 600
#define MIDI_LIST 24        // the MIDI list's entries in the report
#define ESFM_MIDI "ESFM"    // ESFM.DRV's devices: ESS's
#define OPL3_MIDI "OPL3 FM" // and the OPL3 device
#define FM_RATE_SECS 30
#define OPL_RATE_SECS 20 // the music DAC's rate on the OPL3 mode
#define FM_BUFS 12
#define FM_FRAMES 4096 // 82 ms a block
#define BOX_SECS 600   // sb16test in the DOS box at most
#define SND_MS 1000    // each recorded sound
#define MAX_HDRS 32

static const char usage[] =
    "esswchk [options]\n\n"
    "Checks the drivers' fixes on the ES1869 in Windows and writes a "
    "report. Without options, or with /go, it runs all the checks: the "
    "drivers go in, and Windows ends for ESSCHECK in DOS and comes back "
    "for its own.\n\n"
    "Options: /go, /auto, /R, /once=file, /out=file, /log=file, /nobox, "
    "/midi=file, /nomidi, /q, /sim, /sim=old, /sim=ends, /sim=place, "
    "/base=220, /cfg=800, /novxd";

static struct {
  char out[144], log[144], once[144], midi[144];
  int autorun, record, nobox, quiet, sim, old, nomidi;
  int sim_play; // /sim's program for .MID files: SIM_ENDS, SIM_PLACE or 0
  int go, ask;  // the whole run, from Windows; after an OK
  struct winio_opts io;
} opt;

static HINSTANCE inst;
static HWND dlg;
static int stop_now, running;
static const char *stop_why = ""; // what stopped the run
static char step_now[120];        // the step the window shows
static char line[300];
static char once_note[200]; // what became of /once's file (once_done)

// --- the window, the log
// ------------------------------------------------------

// relative names are in esswchk.exe's directory
static void full_path(const char *name, char *path, unsigned size) {
  char *slash;

  if (name[0] && (name[1] == ':' || name[0] == '\\')) {
    strncpy(path, name, size - 1);
    path[size - 1] = 0;
    return;
  }
  GetModuleFileName(inst, path, size - 13);
  slash = strrchr(path, '\\');
  if (slash)
    slash[1] = 0;
  else
    path[0] = 0;
  strncat(path, name, size - 1 - strlen(path));
}

// the directory of a path, with its backslash
static void dir_of(const char *path, char *dir, unsigned size) {
  char *slash;

  strncpy(dir, path, size - 1);
  dir[size - 1] = 0;
  slash = strrchr(dir, '\\');
  if (slash)
    slash[1] = 0;
  else
    dir[0] = 0;
}

// the log: /log's, else ESSWCHK.LOG next to the report, which ESSCHECK puts
// in its RESULTS folder
static void log_path(char *path, unsigned size) {
  char out[144];

  if (opt.log[0] || !opt.out[0]) {
    full_path(opt.log[0] ? opt.log : "ESSWCHK.LOG", path, size);
    return;
  }
  full_path(opt.out, out, sizeof(out));
  dir_of(out, path, size - 12);
  strcat(path, "ESSWCHK.LOG");
}

// a line with the time, committed to the disk so a crash can't lose it
static void log_line(const char *text) {
  char path[144], stamp[32];
  time_t now = time(0);
  FILE *f;

  log_path(path, sizeof(path));
  f = fopen(path, "a");
  if (!f)
    return;
  strftime(stamp, sizeof(stamp), "%Y-%m-%d %H:%M:%S", localtime(&now));
  fprintf(f, "%s %s\n", stamp, text);
  fflush(f);
  _commit(fileno(f));
  fclose(f);
}

static void show(int id, const char *text) {
  if (id == IDC_STEP) {
    strncpy(step_now, text, sizeof(step_now) - 1);
    step_now[sizeof(step_now) - 1] = 0;
  }
  if (dlg)
    SetDlgItemText(dlg, id, text);
}

// the run stops at its next step, and the log says why and in which step
static void stop_by(const char *why) {
  char text[250];

  if (stop_now)
    return;
  stop_now = 1;
  stop_why = why;
  _bprintf(text, sizeof(text), "Stopped by %s, in the step: %.120s", why,
           step_now);
  log_line(text);
}

// the other programs run; 1 once the run has to stop (the Stop button, or
// WM_QUIT, posted again for the main loop)
static int pump(void) {
  MSG msg;

  while (PeekMessage(&msg, 0, 0, 0, PM_REMOVE)) {
    if (msg.message == WM_QUIT) {
      PostQuitMessage(msg.wParam);
      stop_by("WM_QUIT");
      break;
    }
    if (!dlg || !IsDialogMessage(dlg, &msg)) {
      TranslateMessage(&msg);
      DispatchMessage(&msg);
    }
  }
  return stop_now;
}

// ms pass with the messages pumped; 0 if the run has to stop
static int wait_ms(DWORD ms) {
  DWORD t0 = timeGetTime();

  while (timeGetTime() - t0 < ms)
    if (pump())
      return 0;
  return 1;
}

#define IDT_IDLE 1

// ms pass with esswchk idle between a timer's messages, so that a DOS box
// gets the processor; wait_ms without the timer. 0 if the run has to stop
static int idle_ms(DWORD ms) {
  static int told;
  DWORD t0 = timeGetTime();

  if (!dlg || !SetTimer(dlg, IDT_IDLE, 250, NULL)) {
    if (!told++)
      log_line("No timer: esswchk keeps the processor while it waits");
    return wait_ms(ms);
  }
  while (timeGetTime() - t0 < ms && !pump())
    WaitMessage();
  KillTimer(dlg, IDT_IDLE);
  return !stop_now;
}

// --- the report
// ---------------------------------------------------------------

static int rep_fd = -1;
static int rep_bad; // a write failed: the disk is full
static char rep_path[144], rep_tmp[144];
static unsigned counts[5];
static char failed[16][24];
static unsigned nfailed;

static void put(const char *fmt, ...) {
  va_list ap;
  unsigned n;

  va_start(ap, fmt);
  _vbprintf(line, sizeof(line) - 2, fmt, ap);
  va_end(ap);
  n = strlen(line);
  line[n] = '\r';
  line[n + 1] = '\n';
  if (rep_fd >= 0 && write(rep_fd, line, n + 2) != (int)(n + 2))
    rep_bad = 1;
  line[n] = 0;
}

// a section's heading, on the disk at once, so that the report of a machine
// that stopped in a step says which
static void section(const char *name, const char *what) {
  put("");
  put("[%s] %s", name, what);
  if (rep_fd >= 0)
    _commit(rep_fd);
  show(IDC_CHECK, what);
}

// a check's line, on the disk at once
static void res(const char *id, int r, const char *fmt, ...) {
  char text[WCHK_TEXT + 40];
  va_list ap;

  va_start(ap, fmt);
  _vbprintf(text, sizeof(text), fmt, ap);
  va_end(ap);
  put("%-20s %-5s %s", id, wchk_rname[r], text);
  if (rep_fd >= 0)
    _commit(rep_fd);
  counts[r]++;
  if (r == WCHK_FAIL && nfailed < sizeof(failed) / sizeof(failed[0])) {
    strncpy(failed[nfailed], id, sizeof(failed[0]) - 1);
    nfailed++;
  }
  _bprintf(text, sizeof(text), "pass %u, fail %u, known %u, info %u, skip %u",
           counts[0], counts[1], counts[2], counts[3], counts[4]);
  show(IDC_COUNTS, text);
  _bprintf(text, sizeof(text), "%.20s: %s", id, wchk_rname[r]);
  show(IDC_LAST, text);
}

static int report_open(void) {
  char *dot;

  full_path(opt.out[0] ? opt.out : "WCHECK.TXT", rep_path, sizeof(rep_path));
  strcpy(rep_tmp, rep_path);
  dot = strrchr(rep_tmp, '.');
  if (dot && !strchr(dot, '\\'))
    *dot = 0;
  if (strlen(rep_tmp) + 5 > sizeof(rep_tmp))
    return -1;
  strcat(rep_tmp, ".$$$");
  rep_fd = open(rep_tmp, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY,
                S_IREAD | S_IWRITE);
  return rep_fd < 0 ? -1 : 0;
}

// the summary, then NAME.$$$ checked and renamed over NAME; 0 or -1
static int report_close(void) {
  char text[16 * 25 + 8];
  unsigned i;
  char *p;

  section("summary", "done");
  put("pass=%u fail=%u known=%u info=%u skip=%u%s%.40s%s", counts[0], counts[1],
      counts[2], counts[3], counts[4], stop_now ? " (stopped by " : "",
      stop_now ? stop_why : "", stop_now ? ")" : "");
  if (nfailed) {
    p = text + sprintf(text, "failed:");
    for (i = 0; i < nfailed; i++)
      p += sprintf(p, " %.23s", failed[i]);
    put("%s", text);
  }
  if (rep_fd < 0)
    return -1;
  _commit(rep_fd);
  if (close(rep_fd) || rep_bad) {
    rep_fd = -1;
    log_line("The report could not be written whole: is the disk full?");
    return -1;
  }
  rep_fd = -1;
  remove(rep_path);
  if (rename(rep_tmp, rep_path)) {
    log_line("The report kept its name NAME.$$$: the rename failed");
    return -1;
  }
  return 0;
}

// --- the devices
// --------------------------------------------------------------

// a WAVEHDR and its data in shared global memory, as MMSYSTEM wants them
struct wbuf {
  HGLOBAL hh, hd;
  WAVEHDR FAR *h;
};

static int wbuf_new(struct wbuf *b, DWORD bytes) {
  memset(b, 0, sizeof(*b));
  b->hh =
      GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT, sizeof(WAVEHDR));
  b->hd = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT, bytes);
  if (!b->hh || !b->hd) {
    if (b->hh)
      GlobalFree(b->hh);
    if (b->hd)
      GlobalFree(b->hd);
    memset(b, 0, sizeof(*b));
    log_line("Not enough memory for a wave buffer");
    return -1;
  }
  b->h = (WAVEHDR FAR *)GlobalLock(b->hh);
  b->h->lpData = (LPSTR)GlobalLock(b->hd);
  b->h->dwBufferLength = bytes;
  return 0;
}

static void wbuf_free(struct wbuf *b) {
  if (b->hd) {
    GlobalUnlock(b->hd);
    GlobalFree(b->hd);
  }
  if (b->hh) {
    GlobalUnlock(b->hh);
    GlobalFree(b->hh);
  }
  memset(b, 0, sizeof(*b));
}

// the wave output whose name starts so, or -1
static int find_out(const char *name) {
  WAVEOUTCAPS caps;
  UINT i, n = waveOutGetNumDevs();

  for (i = 0; i < n; i++)
    if (!waveOutGetDevCaps(i, &caps, sizeof(caps)) &&
        !strncmp(caps.szPname, name, strlen(name)))
      return (int)i;
  return -1;
}

static int find_in(const char *name) {
  WAVEINCAPS caps;
  UINT i, n = waveInGetNumDevs();

  for (i = 0; i < n; i++)
    if (!waveInGetDevCaps(i, &caps, sizeof(caps)) &&
        !strncmp(caps.szPname, name, strlen(name)))
      return (int)i;
  return -1;
}

// the MIDI output device whose name holds part, or -1
static int find_midi(const char *part) {
  MIDIOUTCAPS caps;
  UINT i, n = midiOutGetNumDevs();

  for (i = 0; i < n; i++)
    if (!midiOutGetDevCaps(i, &caps, sizeof(caps)) &&
        strstr(caps.szPname, part))
      return (int)i;
  return -1;
}

#define A1_DEV "ESS AudioDrive Audio 1"
#define A2_DEV "ESS AudioDrive Audio 2"
#define A2_DEV_ESS "ESS AudioDrive" // ESS's own driver names it so
#define FM_DEV "ESS AudioDrive FM Digital"

// Audio 2's device: the rebuilt driver's name, or ESS's first
static int find_a2(void) {
  int d = find_out(A2_DEV);

  return d >= 0 ? d : find_out(A2_DEV_ESS);
}

static void pcm_format(PCMWAVEFORMAT *f, DWORD rate, int chans, int bits) {
  memset(f, 0, sizeof(*f));
  f->wf.wFormatTag = WAVE_FORMAT_PCM;
  f->wf.nChannels = (WORD)chans;
  f->wf.nSamplesPerSec = rate;
  f->wf.nBlockAlign = (WORD)(chans * bits / 8);
  f->wf.nAvgBytesPerSec = rate * f->wf.nBlockAlign;
  f->wBitsPerSample = (WORD)bits;
}

// --- what the drivers are ----------------------------------------------------

static struct {
  int vxd_ext;     // the extended VxD's version, 0x0126 for 1.26
  int count_fixed; // its 0004 reads until two agree
  int sb16;        // its Sound Blaster 16 for DOS boxes is on
  int true_sides;  // ESFM.DRV plays a left channel on the left
  int dct, ts;     // DmaCountTwice and TrueSides in SYSTEM.INI
  int esfm_fixed;  // ESFM.DRV is the fixed driver, its settings in:
  unsigned esfm_opts;
} drv;

// ESFMOPL3.DRV's entry in the MIDI list of n entries, as Windows keeps it
// after a start: among the card's MIDI drivers, active on the card's
// devnode, the driver loaded, and its device once among the MIDI devices
// what Windows made of ESFMOPL3.DRV, whatever the verdict: its entry in
// the MIDI list, the card's drivers, the VxD's word to Windows at the
// card's start (040E), the driver loaded or not and whether the installed
// file loads, which of the two drivers counts the OPL3 device, and the
// devices of that name
static void opl3_facts(const struct mr_entry *e, const struct mr_entry *ess,
                       const char *want, int among, int same) {
  static char path[160];
  char node[40], said[40], load[96];
  HINSTANCE h;
  HMODULE mod;
  u16 d;
  int r;

  if (!e)
    strcpy(node, "no entry");
  else
    _bprintf(node, sizeof(node), "Active %ld, DevNode %s", e->active,
             !e->has_devnode              ? "none"
             : e->devnode == ess->devnode ? "the card's"
                                          : "not the card's");
  r = vxd.entry ? vxd_ext_midi(&d) : ESSHW_ENODEV;
  if (!vxd.entry)
    strcpy(said, "no ES1869.VXD answers");
  else if (r)
    _bprintf(said, sizeof(said), "can't tell (extension %X.%02X)",
             vxd.ext_version >> 8, vxd.ext_version & 0xFF);
  else
    strcpy(said, d & VXD_MIDI_OPL3 ? "yes" : "no");
  res("env.opl3", WCHK_INFO,
      "%s: %s; %s the card's MIDI drivers; ES1869.VXD told Windows that "
      "it is there: %s",
      want, node, among ? "among" : "not among", said);
  mod = GetModuleHandle("ESFMOPL3");
  if (mod)
    _bprintf(load, sizeof(load), "loaded, %d users", GetModuleUsage(mod));
  else {
    GetSystemDirectory(path, sizeof(path) - 16);
    strcat(path, "\\ESFMOPL3.DRV");
    h = LoadLibrary(path);
    if ((UINT)h >= 32) {
      FreeLibrary(h);
      strcpy(load, "not loaded, but SYSTEM's copy loads");
    } else
      _bprintf(load, sizeof(load), "not loaded, and SYSTEM's copy %s (%u)",
               (UINT)h == 2 ? "is missing" : "doesn't load", (UINT)h);
  }
  res("env.opl3", WCHK_INFO,
      "ESFMOPL3.DRV %s; ESFM.DRV %s; %d MIDI device%s called %s Synthesis",
      load,
      !drv.esfm_fixed                     ? "isn't the fixed one"
      : drv.esfm_opts & ESFM_OPT_OPL3_DRV ? "leaves the OPL3 device to it"
                                          : "counts the OPL3 device itself",
      same, same == 1 ? "" : "s", OPL3_MIDI);
}

static void check_opl3_list(const struct mr_entry *list, int n) {
  static char drivers[120], low[120];
  struct mr_entry ess;
  MIDIOUTCAPS mc;
  char want[MR_KEY];
  const char *p;
  UINT i, devs;
  int j, found = -1, same = 0, k;

  if (GetPrivateProfileInt("ESFM.DRV", "Opl3Device", 1, "SYSTEM.INI") != 2) {
    res("opl.list", WCHK_SKIP,
        "Opl3Device isn't 2: the OPL3 device is ESFM.DRV's device 1, "
        "without an entry of its own");
    return;
  }
  if (mr_ess(&ess)) {
    res("opl.list", WCHK_FAIL,
        "the MIDI list has no active entry of "
        "ESFM.DRV, the card's");
    return;
  }
  k = mr_drivers(ess.soft, drivers, sizeof(drivers));
  res("env.card", WCHK_INFO, "%s\\Drivers\\midi: %s", ess.soft,
      k < 0 ? "can't be read"
      : k   ? drivers
            : "none");
  strcpy(low, drivers);
  strlwr(low);
  p = strchr(ess.key, '<');
  _bprintf(want, sizeof(want), "%s%s", MR_OPL3_DRIVER, p ? p : "");
  for (j = 0; j < n; j++)
    if (!lstrcmpi(list[j].key, want))
      found = j;
  for (i = 0, devs = midiOutGetNumDevs(); i < devs; i++)
    if (!midiOutGetDevCaps(i, &mc, sizeof(mc)) &&
        !strncmp(mc.szPname, OPL3_MIDI, strlen(OPL3_MIDI)))
      same++;
  opl3_facts(found < 0 ? 0 : &list[found], &ess, want,
             strstr(low, MR_OPL3_DRIVER) != 0, same);
  if (found < 0)
    res("opl.list", WCHK_FAIL, "%s isn't in the MIDI list", want);
  else if (list[found].active != 1)
    res("opl.list", WCHK_FAIL,
        "%s is inactive (Active %ld): Windows didn't take it over at the "
        "start",
        want, list[found].active);
  else if (!list[found].has_devnode || list[found].devnode != ess.devnode)
    res("opl.list", WCHK_FAIL, "%s has DevNode %08lX, the card's is %08lX",
        want, list[found].devnode, ess.devnode);
  else if (!strstr(low, MR_OPL3_DRIVER))
    res("opl.list", WCHK_FAIL, "the card's MIDI drivers have no %s",
        MR_OPL3_DRIVER);
  else if (!GetModuleHandle("ESFMOPL3"))
    res("opl.list", WCHK_FAIL, "ESFMOPL3.DRV isn't loaded");
  else if (drv.esfm_fixed && !(drv.esfm_opts & ESFM_OPT_OPL3_DRV))
    res("opl.list", WCHK_FAIL,
        "ESFM.DRV serves the OPL3 device itself: ESFMOPL3.DRV wasn't "
        "loaded when Windows first counted ESFM.DRV's devices");
  else if (same != 1)
    res("opl.list", WCHK_FAIL, "%d MIDI devices are called %s Synthesis", same,
        OPL3_MIDI);
  else
    res("opl.list", WCHK_PASS,
        "%s, %s, active on the card's devnode %08lX; ESFMOPL3.DRV loaded, "
        "its device once among the MIDI devices",
        want, list[found].name, ess.devnode);
}

// the MIDI list of the Multimedia control panel, an entry a line, and the
// MIDI mapper's choice
static void env_midi(void) {
  static struct mr_entry list[MIDI_LIST];
  char map[MR_NAME], port[12], act[12], node[12];
  int i, n = mr_list(list, MIDI_LIST);

  if (n < 0) {
    res("env.midi", WCHK_INFO, "no MIDI list in the registry");
    return;
  }
  if (!n)
    res("env.midi", WCHK_INFO, "the MIDI list is empty");
  for (i = 0; i < n; i++) {
    strcpy(port, "none");
    strcpy(act, "none");
    strcpy(node, "none");
    if (list[i].port >= 0)
      sprintf(port, "%ld", list[i].port);
    if (list[i].active >= 0)
      sprintf(act, "%ld", list[i].active);
    if (list[i].has_devnode)
      sprintf(node, "%08lX", list[i].devnode);
    res("env.midi", WCHK_INFO,
        "%s: %s; Driver %s, Port %s, Active %s, DevNode %s", list[i].key,
        list[i].name[0] ? list[i].name : "no name",
        list[i].driver[0] ? list[i].driver : "none", port, act, node);
  }
  mr_mapper(map);
  res("env.mapper", WCHK_INFO, "the MIDI mapper's CurrentInstrument: %s",
      map[0] ? map : "none");
  check_opl3_list(list, n);
}

static void check_env(void) {
  static char bank[128], opl3_bank[128];
  struct wavestat ws;
  struct esfm_diag d;
  WAVEOUTCAPS oc;
  WAVEINCAPS ic;
  MIDIOUTCAPS mc;
  char text[WCHK_TEXT];
  UINT i, n;
  int r, k;

  section("env", "the drivers and their settings");
  drv.dct =
      GetPrivateProfileInt("ES1869.VXD", "DmaCountTwice", 1, "SYSTEM.INI");
  drv.ts = GetPrivateProfileInt("ESFM.DRV", "TrueSides", 1, "SYSTEM.INI");
  if (opt.sim) {
    drv.vxd_ext = opt.old ? 0x0125 : 0x0126;
    drv.sb16 = 1;
    drv.true_sides = !opt.old && drv.ts;
    res("env.vxd", WCHK_INFO, "/sim%s: ES1869.VXD with the extension %X.%02X",
        opt.old ? "=old" : "", drv.vxd_ext >> 8, drv.vxd_ext & 0xFF);
    res("env.esfm", WCHK_INFO, "/sim%s: ESFM.DRV with TrueSides %s",
        opt.old ? "=old" : "", drv.true_sides ? "on" : "off");
  } else {
    drv.vxd_ext = vxd.ext_version;
    drv.sb16 = vxd.ext_version && (vxd.ext_features & VXD_F_SB16);
    if (vxd.entry)
      res("env.vxd", WCHK_INFO,
          "ES1869.VXD %X.%02X, the extension %X.%02X, features %04Xh, "
          "settings %04Xh",
          vxd.version >> 8, vxd.version & 0xFF, vxd.ext_version >> 8,
          vxd.ext_version & 0xFF, vxd.ext_features, vxd.ext_settings);
    else
      res("env.vxd", WCHK_INFO, "no ES1869.VXD answers");
    r = wave_live(&ws);
    if (r == 0 && ws.rebuilt)
      res("env.wave", WCHK_INFO,
          "ES1869.DRV rebuilt, version %u, settings %04Xh", ws.version,
          ws.opts);
    else
      res("env.wave", WCHK_INFO, "ES1869.DRV %s",
          r == 1  ? "isn't loaded"
          : r < 0 ? "isn't ESS's"
                  : "is ESS's");
    r = esfm_diag_read(&d, 0);
    drv.true_sides =
        r == 0 && d.fixed && d.version >= 4 && (d.opts & ESFM_OPT_SIDES) != 0;
    drv.esfm_fixed = r == 0 && d.fixed;
    drv.esfm_opts = drv.esfm_fixed ? d.opts : 0;
    if (r == 0 && d.fixed)
      res("env.esfm", WCHK_INFO,
          "ESFM.DRV fixed, version %u, settings %04Xh: TrueSides %s", d.version,
          d.opts, drv.true_sides ? "on" : "off");
    else
      res("env.esfm", WCHK_INFO, "ESFM.DRV %s",
          r == 0 ? "is ESS's: no TrueSides" : "can't be read");
  }
  drv.count_fixed = drv.vxd_ext >= 0x0126 && drv.dct;
  res("env.ini", WCHK_INFO,
      "SYSTEM.INI: [ES1869.VXD] DmaCountTwice=%d, SoundBlaster16DMA=%d, "
      "Opl3Driver=%d; [ES1869.DRV] FMKeepsDAC=%d; [ESFM.DRV] "
      "TrueSides=%d, Opl3Device=%d, Opl3Headroom=%d, MpcSongs=%d, "
      "Opl3Release=%d",
      drv.dct,
      GetPrivateProfileInt("ES1869.VXD", "SoundBlaster16DMA", 5, "SYSTEM.INI"),
      GetPrivateProfileInt("ES1869.VXD", "Opl3Driver", 1, "SYSTEM.INI"),
      GetPrivateProfileInt("ES1869.DRV", "FMKeepsDAC", 1, "SYSTEM.INI"), drv.ts,
      GetPrivateProfileInt("ESFM.DRV", "Opl3Device", 1, "SYSTEM.INI"),
      GetPrivateProfileInt("ESFM.DRV", "Opl3Headroom", 6, "SYSTEM.INI"),
      GetPrivateProfileInt("ESFM.DRV", "MpcSongs", 1, "SYSTEM.INI"),
      GetPrivateProfileInt("ESFM.DRV", "Opl3Release", 1, "SYSTEM.INI"));
  // the patch banks that the devices play, as the box of the Multimedia
  // control panel's Settings button chose them (ESFMCFG.DLL)
  GetPrivateProfileString("ESFM.DRV", "Bank", "", bank, sizeof(bank),
                          "SYSTEM.INI");
  GetPrivateProfileString("ESFM.DRV", "Opl3Bank", "", opl3_bank,
                          sizeof(opl3_bank), "SYSTEM.INI");
  res("env.banks", WCHK_INFO,
      "SYSTEM.INI: [ESFM.DRV] Bank=%.80s, Opl3Bank=%.80s", bank, opl3_bank);
  if (opt.once[0])
    res("env.once", WCHK_INFO, "the StartUp batch, %s", once_note);
  if (opt.sim)
    return;
  k = sprintf(text, "out:");
  for (i = 0, n = waveOutGetNumDevs(); i < n; i++)
    if (!waveOutGetDevCaps(i, &oc, sizeof(oc)) && k < 150)
      k += sprintf(text + k, " %u %.31s;", i, oc.szPname);
  res("env.out", WCHK_INFO, "%s", text);
  k = sprintf(text, "in:");
  for (i = 0, n = waveInGetNumDevs(); i < n; i++)
    if (!waveInGetDevCaps(i, &ic, sizeof(ic)) && k < 150)
      k += sprintf(text + k, " %u %.31s;", i, ic.szPname);
  k += sprintf(text + k, " midi:");
  for (i = 0, n = midiOutGetNumDevs(); i < n; i++)
    if (!midiOutGetDevCaps(i, &mc, sizeof(mc)) && k < 160)
      k += sprintf(text + k, " %u %.31s;", i, mc.szPname);
  res("env.in", WCHK_INFO, "%s", text);
  env_midi();
}

// --- a device that plays silence while a check runs
// ---------------------------

static struct {
  HWAVEOUT h;
  struct wbuf b;
  int open;
} hum;

// dev plays 44.1 kHz 16-bit stereo silence in a loop; 0, or an MMSYSERR
static UINT hum_start(int dev) {
  PCMWAVEFORMAT f;
  UINT err;

  pcm_format(&f, 44100, 2, 16);
  err = waveOutOpen(&hum.h, dev, (LPWAVEFORMAT)&f, 0, 0, CALLBACK_NULL);
  if (err)
    return err;
  hum.open = 1;
  if (wbuf_new(&hum.b, 44100L * 4 / 2))
    return MMSYSERR_NOMEM;
  hum.b.h->dwFlags = WHDR_BEGINLOOP | WHDR_ENDLOOP;
  hum.b.h->dwLoops = 0x7FFFFFFFL;
  err = waveOutPrepareHeader(hum.h, hum.b.h, sizeof(WAVEHDR));
  if (!err)
    err = waveOutWrite(hum.h, hum.b.h, sizeof(WAVEHDR));
  return err;
}

static void hum_stop(void) {
  if (hum.open) {
    waveOutReset(hum.h);
    if (hum.b.h && (hum.b.h->dwFlags & WHDR_PREPARED))
      waveOutUnprepareHeader(hum.h, hum.b.h, sizeof(WAVEHDR));
    waveOutClose(hum.h);
  }
  wbuf_free(&hum.b);
  hum.open = 0;
}

// --- vxd.count2 and vxd.count1
// ------------------------------------------------

// the count of Audio 1's channel (a1) or Audio 2's, as VxD 0004 reads it,
// for reading i; 0, or -1
static int count_read(int a1, u32 i, u16 *count) {
  if (opt.sim) {
    *count = wchk_sim_count(i * 15, 176400.0, 0x2000, i, opt.old || !drv.dct);
    return 0;
  }
  return vxd_dma_count(a1 ? 0 : 1, count) ? -1 : 0;
}

// a burst slower than this had Windows run something else in it, long
// enough for the ring to wrap unseen: it's left out
#define BURST_MS 40

static void check_count(int a1) {
  static u16 c[CHUNK];
  static struct wchk_cnt w;
  const char *id = a1 ? "vxd.count1" : "vxd.count2";
  char text[WCHK_TEXT];
  u32 i, t0;
  int j, k, dev, r, bad = 0;
  u16 *v;
  UINT err;

  show(IDC_STEP, a1 ? "Audio 1's count through VxD 0004"
                    : "Audio 2's count through VxD 0004");
  if (!opt.sim) {
    if (!vxd.entry) {
      res(id, WCHK_SKIP, "no ES1869.VXD answers");
      return;
    }
    dev = a1 ? find_out(A1_DEV) : find_a2();
    if (dev < 0) {
      res(id, WCHK_SKIP, "no %s device", a1 ? A1_DEV : "Audio 2");
      return;
    }
    err = hum_start(dev);
    if (err) {
      hum_stop();
      res(id, WCHK_FAIL, "the device didn't play silence (MMSYSERR %u)", err);
      return;
    }
    if (!wait_ms(200)) {
      hum_stop();
      return;
    }
  }
  // bursts of readings, each a series of its own, the messages between
  wchk_cnt_init(&w);
  for (i = 0; i < READINGS && !bad && !stop_now; i += CHUNK) {
    t0 = timeGetTime();
    for (j = 0; j < CHUNK; j++)
      if (count_read(a1, i + j, &c[j])) {
        bad = 1;
        break;
      }
    if (!opt.sim && timeGetTime() - t0 > BURST_MS)
      w.slow++;
    else
      wchk_cnt_add(&w, c, (unsigned)j);
    pump();
  }
  if (!opt.sim)
    hum_stop();
  if (bad) {
    res(id, WCHK_FAIL, "VxD 0004 failed");
    return;
  }
  if (stop_now)
    return;
  r = wchk_count(&w, drv.count_fixed, text);
  if (w.slow)
    res(id, r, "%s; the count up to %u, %lu wraps; %lu bursts left out, slow",
        text, w.most, (unsigned long)w.wraps, (unsigned long)w.slow);
  else
    res(id, r, "%s; the count up to %u, %lu wraps", text, w.most,
        (unsigned long)w.wraps);
  // the torn readings kept, as counts, with their neighbours
  for (k = 0; k < w.t.nrec; k++) {
    v = w.t.rec[k];
    res(a1 ? "vxd.count1.torn" : "vxd.count2.torn", WCHK_INFO,
        w.t.rec_first >> k & 1
            ? "reading %lu, a series' first: count %u, then %u and %u"
            : "reading %lu: count %u between %u and %u",
        (unsigned long)w.t.rec_at[k],
        (unsigned)(0xFFFF - v[w.t.rec_first >> k & 1 ? 0 : 1]),
        (unsigned)(0xFFFF - v[w.t.rec_first >> k & 1 ? 1 : 0]),
        (unsigned)(0xFFFF - v[2]));
  }
}

// --- a1.position
// ---------------------------------------------------------------

#define POS_BUFS 8
#define POS_BYTES 8820 // 50 ms

static void check_position(void) {
  static struct wchk_pos p;
  struct wbuf b[POS_BUFS];
  PCMWAVEFORMAT f;
  HWAVEOUT h = 0;
  MMTIME mt;
  char text[WCHK_TEXT];
  u32 t0, now, us, i = 0, secs = opt.sim ? 4 : POS_SECS;
  int k, j, opened = 0, r;
  UINT err = 0;

  show(IDC_STEP, "the Audio 1 device's positions while it streams");
  memset(b, 0, sizeof(b));
  wchk_pos_init(&p);
  if (!opt.sim) {
    k = find_out(A1_DEV);
    if (k < 0) {
      res("a1.position", WCHK_SKIP, "no %s device: ESS's ES1869.DRV", A1_DEV);
      return;
    }
    pcm_format(&f, 44100, 2, 16);
    err = waveOutOpen(&h, k, (LPWAVEFORMAT)&f, 0, 0, CALLBACK_NULL);
    opened = !err;
    for (j = 0; !err && j < POS_BUFS; j++) {
      if (wbuf_new(&b[j], POS_BYTES))
        err = MMSYSERR_NOMEM;
      else if ((err = waveOutPrepareHeader(h, b[j].h, sizeof(WAVEHDR))) == 0)
        err = waveOutWrite(h, b[j].h, sizeof(WAVEHDR));
    }
  }
  t0 = timeGetTime();
  while (!err && !stop_now && timeGetTime() - t0 < secs * 1000UL &&
         (!opt.sim || i < READINGS)) {
    // a burst of readings, then the headers that came back queued again
    for (j = 0; j < CHUNK && !err; j++, i++) {
      if (opt.sim) {
        us = i / CHUNK * 55000UL + i % CHUNK * 20;
        wchk_pos_add(&p, wchk_sim_pos(us, 176.4, i, opt.old), us / 1000, 176.4);
        continue;
      }
      mt.wType = TIME_BYTES;
      err = waveOutGetPosition(h, &mt, sizeof(mt));
      now = timeGetTime();
      if (!err)
        wchk_pos_add(&p, mt.u.cb, now - t0, 176.4);
    }
    for (j = 0; !opt.sim && !err && j < POS_BUFS; j++)
      if (b[j].h->dwFlags & WHDR_DONE) {
        b[j].h->dwFlags &= ~WHDR_DONE;
        err = waveOutWrite(h, b[j].h, sizeof(WAVEHDR));
      }
    pump();
  }
  if (opened) {
    waveOutReset(h);
    for (j = 0; j < POS_BUFS; j++)
      if (b[j].h && (b[j].h->dwFlags & WHDR_PREPARED))
        waveOutUnprepareHeader(h, b[j].h, sizeof(WAVEHDR));
    waveOutClose(h);
  }
  for (j = 0; j < POS_BUFS; j++)
    wbuf_free(&b[j]);
  if (err) {
    res("a1.position", WCHK_FAIL, "the device failed (MMSYSERR %u)", err);
    return;
  }
  r = wchk_position(&p, opt.sim ? p.last_ms : timeGetTime() - t0, text);
  res("a1.position", r, "%s", text);
}

// --- a1.drain
// ------------------------------------------------------------------

// eight headers of 500 bytes at 8 kHz 8-bit mono written at once: when
// the last came back, ms after the first write, 0 if it never did
static u32 drain_run(int dev, UINT *err) {
  struct wbuf b[8];
  PCMWAVEFORMAT f;
  HWAVEOUT h;
  u32 t0, last = 0;
  int j, opened;

  memset(b, 0, sizeof(b));
  pcm_format(&f, 8000, 1, 8);
  *err = waveOutOpen(&h, dev, (LPWAVEFORMAT)&f, 0, 0, CALLBACK_NULL);
  opened = !*err;
  for (j = 0; !*err && j < 8; j++) {
    if (wbuf_new(&b[j], 500))
      *err = MMSYSERR_NOMEM;
    else {
      _fmemset(b[j].h->lpData, 0x80, 500);
      *err = waveOutPrepareHeader(h, b[j].h, sizeof(WAVEHDR));
    }
  }
  t0 = timeGetTime();
  for (j = 0; !*err && j < 8; j++)
    *err = waveOutWrite(h, b[j].h, sizeof(WAVEHDR));
  while (!*err && !stop_now && timeGetTime() - t0 < 2000) {
    if (b[7].h->dwFlags & WHDR_DONE) {
      last = timeGetTime() - t0;
      break;
    }
    pump();
  }
  if (opened) {
    waveOutReset(h);
    for (j = 0; j < 8; j++)
      if (b[j].h && (b[j].h->dwFlags & WHDR_PREPARED))
        waveOutUnprepareHeader(h, b[j].h, sizeof(WAVEHDR));
    waveOutClose(h);
  }
  for (j = 0; j < 8; j++)
    wbuf_free(&b[j]);
  return last;
}

static void check_drain(void) {
  u32 last[DRAIN_RUNS];
  char text[WCHK_TEXT];
  int dev = 0, i, r;
  UINT err = 0;

  show(IDC_STEP, "the Audio 1 device's last buffer back once it played");
  if (!opt.sim && (dev = find_out(A1_DEV)) < 0) {
    res("a1.drain", WCHK_SKIP, "no %s device: ESS's ES1869.DRV", A1_DEV);
    return;
  }
  for (i = 0; i < DRAIN_RUNS && !err && !stop_now; i++) {
    last[i] = opt.sim ? wchk_sim_drain(i, opt.old) : drain_run(dev, &err);
    if (!wait_ms(300))
      break;
  }
  if (err) {
    res("a1.drain", WCHK_FAIL, "the device failed (MMSYSERR %u)", err);
    return;
  }
  if (i < DRAIN_RUNS)
    return;
  r = wchk_drain(last, DRAIN_RUNS, text);
  res("a1.drain", r, "%s", text);
}

// --- the FM through the FM recording device
// ------------------------------------

static struct {
  HWAVEIN h;
  struct wbuf b[FM_BUFS];
  int open;
  u32 frames, at;
  u32 rate; // the rate it opened at
} fm;

// the FM recording device opened at the music DAC's rate and recording;
// 0, an MMSYSERR, or -1 without the device
static int fm_start(void) {
  PCMWAVEFORMAT f;
  int dev = find_in(FM_DEV), j;
  UINT err;

  memset(&fm, 0, sizeof(fm));
  if (opt.sim)
    return 0;
  if (dev < 0)
    return -1;
  pcm_format(&f, 49613L, 2, 16);
  err = waveInOpen(&fm.h, dev, (LPWAVEFORMAT)&f, 0, 0, CALLBACK_NULL);
  if (err) {
    pcm_format(&f, 49716L, 2, 16);
    err = waveInOpen(&fm.h, dev, (LPWAVEFORMAT)&f, 0, 0, CALLBACK_NULL);
  }
  if (err)
    return (int)err;
  fm.open = 1;
  fm.rate = f.wf.nSamplesPerSec;
  for (j = 0; !err && j < FM_BUFS; j++) {
    if (wbuf_new(&fm.b[j], FM_FRAMES * 4L))
      err = MMSYSERR_NOMEM;
    else if ((err = waveInPrepareHeader(fm.h, fm.b[j].h, sizeof(WAVEHDR))) == 0)
      err = waveInAddBuffer(fm.h, fm.b[j].h, sizeof(WAVEHDR));
  }
  if (!err)
    err = waveInStart(fm.h);
  return (int)err;
}

static void fm_stop(void) {
  int j;

  if (fm.open) {
    waveInReset(fm.h);
    for (j = 0; j < FM_BUFS; j++)
      if (fm.b[j].h && (fm.b[j].h->dwFlags & WHDR_PREPARED))
        waveInUnprepareHeader(fm.h, fm.b[j].h, sizeof(WAVEHDR));
    waveInClose(fm.h);
  }
  for (j = 0; j < FM_BUFS; j++)
    wbuf_free(&fm.b[j]);
  fm.open = 0;
}

// the blocks that came in, into sides (or NULL) and fit (or NULL), each
// queued again; /sim makes them up, the note on side, a block each 82 ms
static void fm_take(struct wchk_sides *sides, struct wchk_fit *fit, char side,
                    u32 t0) {
  static s16 pcm[2 * 512];
  u32 now = timeGetTime() - t0;
  u16 n, k;
  int j;

  if (opt.sim) {
    while ((fm.at + FM_FRAMES) * 1000.0 / WCHK_FM_HZ <= now) {
      for (k = 0; k < FM_FRAMES; k += 512) {
        wchk_sim_fm(pcm, 512, fm.at + k, side, opt.old);
        if (sides && side)
          wchk_sides_add(sides, pcm, 512);
      }
      fm.at += FM_FRAMES;
      if (fit)
        wchk_fit_add(fit, (fm.at * 1000.0 / WCHK_FM_HZ + fm.at % 7) / 1000,
                     fm.at);
    }
    return;
  }
  for (j = 0; j < FM_BUFS; j++)
    if (fm.b[j].h->dwFlags & WHDR_DONE) {
      n = (u16)(fm.b[j].h->dwBytesRecorded / 4);
      fm.frames += n;
      if (sides)
        wchk_sides_add(sides, (const s16 *)fm.b[j].h->lpData, n);
      if (fit)
        wchk_fit_add(fit, now / 1000.0, fm.frames);
      fm.b[j].h->dwFlags &= ~WHDR_DONE;
      waveInAddBuffer(fm.h, fm.b[j].h, sizeof(WAVEHDR));
    }
}

static HMIDIOUT midi;

// the ESFM device, or with opl3 the OPL3 device, opened: 0, an
// MMSYSERR, or -1 without the device
static int midi_open(int opl3) {
  int dev;

  if (opt.sim)
    return opl3 && opt.old ? -1 : 0;
  dev = find_midi(opl3 ? OPL3_MIDI : ESFM_MIDI);
  if (dev < 0)
    return -1;
  return (int)midiOutOpen(&midi, dev, 0, 0, CALLBACK_NULL);
}

static void midi_msg(BYTE status, BYTE d1, BYTE d2) {
  if (!opt.sim)
    midiOutShortMsg(midi, status | ((DWORD)d1 << 8) | ((DWORD)d2 << 16));
}

// program 0, the controllers reset, the note off; then closed
static void midi_close(void) {
  if (opt.sim)
    return;
  midi_msg(0x80, 69, 0);
  midi_msg(0xB0, 121, 0);
  midi_msg(0xC0, 0, 0);
  midiOutClose(midi);
}

// note 69 on channel 1 panned to pan for ms, with program 0; while the
// FM recording runs, its blocks into sides
static int fm_note(BYTE pan, u32 ms, struct wchk_sides *sides, u32 t0) {
  u32 t1;

  midi_msg(0xC0, 0, 0);
  midi_msg(0xB0, 10, pan);
  midi_msg(0x90, 69, 100);
  t1 = timeGetTime();
  while (timeGetTime() - t1 < ms) {
    if (sides)
      fm_take(sides, NULL, pan < 64 ? 'l' : 'r', t0);
    if (pump())
      return 0;
  }
  midi_msg(0x80, 69, 0);
  return 1;
}

// a note panned to pan on the ESFM device, or with opl3 on the OPL3
// device, recorded digitally: on the side it was sent to?
static void check_fm_pan(BYTE pan, int opl3) {
  static const char *const ids[2][2] = {{"fm.pan0", "fm.pan127"},
                                        {"opl.pan0", "opl.pan127"}};
  struct wchk_sides sides;
  char text[WCHK_TEXT];
  const char *id = ids[opl3 != 0][pan != 0];
  const char *what = opl3 ? OPL3_MIDI : ESFM_MIDI;
  u32 t0;
  int err, r;

  show(IDC_STEP, opl3 ? "the OPL3 device's sides, recorded digitally"
                      : "the FM's sides, recorded digitally");
  memset(&sides, 0, sizeof(sides));
  err = fm_start();
  if (err) {
    fm_stop();
    if (err < 0)
      res(id, WCHK_SKIP, "no %s device", FM_DEV);
    else
      res(id, WCHK_FAIL, "the FM recording failed (MMSYSERR %d)", err);
    return;
  }
  err = midi_open(opl3);
  if (err) {
    fm_stop();
    if (err < 0)
      res(id, WCHK_SKIP, "no %s MIDI device%s", what,
          opl3 ? ": ESS's ESFM.DRV, or Opl3Device=0" : "");
    else
      res(id, WCHK_SKIP, "the %s MIDI device is busy (MMSYSERR %d)", what, err);
    return;
  }
  t0 = timeGetTime();
  r = wait_ms(100) && fm_note(pan, FM_NOTE_MS, &sides, t0);
  midi_close();
  fm_stop();
  if (!r)
    return;
  r = wchk_fm_side(wchk_side_db(&sides, 0), wchk_side_db(&sides, 1),
                   pan < 64 ? 'l' : 'r', drv.true_sides, text);
  res(id, r, "%s; %lu frames", text, (unsigned long)sides.frames);
}

static void check_fm_rate(void) {
  struct wchk_fit fit;
  char text[WCHK_TEXT];
  u32 t0, secs = opt.sim ? 3 : FM_RATE_SECS;
  int err, r;

  show(IDC_STEP, "the music DAC's rate, by the clock");
  memset(&fit, 0, sizeof(fit));
  err = fm_start();
  if (err) {
    fm_stop();
    if (err < 0)
      res("fm.rate", WCHK_SKIP, "no %s device", FM_DEV);
    else
      res("fm.rate", WCHK_FAIL, "the FM recording failed (MMSYSERR %d)", err);
    return;
  }
  t0 = timeGetTime();
  while (timeGetTime() - t0 < secs * 1000UL) {
    fm_take(NULL, &fit, 0, t0);
    if (pump())
      break;
  }
  fm_stop();
  if (stop_now)
    return;
  r = wchk_fm_rate(wchk_fit_slope(&fit), secs, text);
  res("fm.rate", r, "%s", text);
}

// the music DAC's rate while the OPL3 device has the chip in its OPL3 mode,
// by the clock: the data, next to fm.rate's in ESFM's native mode, of
// whether the two modes run at the master clock over 478 and over 480
static void check_opl3_rate(void) {
  struct wchk_fit fit;
  char text[WCHK_TEXT];
  u32 t0, secs = opt.sim ? 3 : OPL_RATE_SECS;
  double hz;
  int err;

  show(IDC_STEP, "the music DAC's rate on the OPL3 mode, by the clock");
  err = fm_start();
  if (err) {
    fm_stop();
    res("opl.rate", WCHK_SKIP, "no %s device", FM_DEV);
    return;
  }
  err = midi_open(1);
  if (err) {
    fm_stop();
    res("opl.rate", WCHK_SKIP, "no %s MIDI device, or it is busy", OPL3_MIDI);
    return;
  }
  // the open put the chip in OPL3 mode: its blocks from here on
  t0 = timeGetTime();
  while (timeGetTime() - t0 < 300 && !stop_now) {
    fm_take(NULL, NULL, 0, t0);
    pump();
  }
  memset(&fit, 0, sizeof(fit));
  t0 = timeGetTime();
  while (timeGetTime() - t0 < secs * 1000UL) {
    fm_take(NULL, &fit, 0, t0);
    if (pump())
      break;
  }
  midi_close();
  fm_stop();
  if (stop_now)
    return;
  hz = wchk_fit_slope(&fit);
  sprintf(text,
          "%.2f Hz over %lu s on the OPL3 mode: %+.0f ppm from %.1f Hz, the "
          "master / 480, as in the native mode",
          hz, (unsigned long)secs, hz ? (hz / WCHK_FM_HZ - 1) * 1e6 : 0,
          WCHK_FM_HZ);
  res("opl.rate", hz ? WCHK_INFO : WCHK_FAIL, "%s", text);
}

// --- a song to its end
// ----------------------------------------------------------

#define SONG_LEAD_MS 500U      // the recording runs this long before a song
#define SONG_TAIL_MS 3000U     // and after its last message
#define SONG_MAX_BLOCKS 16000U // the recording's blocks, 22 minutes
#define SONG_READ_MS 250U      // the driver's counts read this often
#define SONG_E_NONE -1         // song.err: no file
#define SONG_E_READ -2         // it can't be read
#define SONG_E_MEM -3          // not enough memory for it
#define SBUFS 8                // a stream's buffers
#define SBUF_BYTES 4096U       // each
#define SBUF_LATE_MS 15000U    // a stream this late after the song is stuck
#define PLAYER_OPEN_MS 20000U  // the player opens a device by then
#define PLAYER_MORE_MS 30000U  // its session ends by the song's end and this
#define WINAMP_CLASS "Winamp v1.x"
#define WINAMP_STOP 40047 // Winamp's Stop

// the song: its file in memory and its events, which stay for the player
static struct {
  char path[144];
  HGLOBAL hdata, hev;
  u8 MF_HUGE *data;
  struct mf_event MF_HUGE *ev;
  u32 size;
  struct mf_song s;
  int err; // 0, an MF_E_*, or a SONG_E_*
} song;

// the devices' sessions as esswchk found them, before it opened anything
static struct {
  int ok; // ESFM.DRV 8 or later counted them
  struct esfm_session dev[2];
} before;

// a session as ESFM.DRV 8 and up counts it, 0 for none
static int drv_sessions(struct esfm_session *s, int *suspended) {
  struct esfm_diag d;

  if (esfm_diag_read(&d, 0) || !d.fixed || d.version < 8)
    return 0;
  s[0] = d.dev[0];
  s[1] = d.dev[1];
  if (suspended && d.suspended)
    *suspended = 1;
  return 1;
}

static void read_before(void) {
  memset(&before, 0, sizeof(before));
  before.ok = opt.sim ? !opt.old : drv_sessions(before.dev, NULL);
}

// /midi's song, or the first .MID or .RMI file in esswchk's directory by
// name; GMCHECK.MID, the General MIDI check that build/ holds, only when
// there's no other; 0 or -1
static int song_find(char *path, unsigned size) {
  static const char *const pats[] = {"*.MID", "*.RMI"};
  struct find_t ff;
  char spec[144], best[13];
  int i, rc, gm = 0;

  if (opt.midi[0]) {
    full_path(opt.midi, path, size);
    return access(path, 0) ? -1 : 0;
  }
  best[0] = 0;
  for (i = 0; i < 2; i++) {
    full_path(pats[i], spec, sizeof(spec));
    for (rc = _dos_findfirst(spec, _A_NORMAL | _A_RDONLY | _A_ARCH, &ff); !rc;
         rc = _dos_findnext(&ff))
      if (!stricmp(ff.name, "GMCHECK.MID"))
        gm = 1;
      else if (!best[0] || strcmp(ff.name, best) < 0)
        strcpy(best, ff.name);
  }
  if (!best[0] && gm)
    strcpy(best, "GMCHECK.MID");
  if (!best[0])
    return -1;
  full_path(best, path, size);
  return 0;
}

static void song_free(void) {
  if (song.hev) {
    GlobalUnlock(song.hev);
    GlobalFree(song.hev);
  }
  if (song.hdata) {
    GlobalUnlock(song.hdata);
    GlobalFree(song.hdata);
  }
  song.hev = song.hdata = 0;
  song.ev = 0;
  song.data = 0;
}

// the song read and its events merged; 0, an MF_E_* or a SONG_E_*
static int song_load(void) {
  u32 at = 0;
  long len;
  int fd, n;

  memset(&song, 0, sizeof(song));
  song.err = SONG_E_NONE;
  if (song_find(song.path, sizeof(song.path)))
    return song.err;
  song.err = SONG_E_READ;
  fd = open(song.path, O_RDONLY | O_BINARY);
  if (fd < 0)
    return song.err;
  len = filelength(fd);
  if (len > 0 && len < 4000000L) {
    song.hdata = GlobalAlloc(GMEM_MOVEABLE, len);
    if (!song.hdata)
      song.err = SONG_E_MEM;
  }
  if (song.hdata) {
    song.data = (u8 MF_HUGE *)GlobalLock(song.hdata);
    // 16 KB at a time, which never crosses a 64 KB segment
    for (; at < (u32)len; at += n) {
      n = read(fd, (void __far *)(song.data + at),
               (u32)len - at > 16384 ? 16384 : (unsigned)((u32)len - at));
      if (n <= 0)
        break;
    }
  }
  close(fd);
  if (!song.hdata || at != (u32)len) {
    song_free();
    return song.err;
  }
  song.size = len;
  song.err = mf_read(song.data, song.size, &song.s, 0, 0);
  if (!song.err) {
    song.hev = GlobalAlloc(GMEM_MOVEABLE,
                           song.s.events * (u32)sizeof(struct mf_event));
    if (!song.hev)
      song.err = SONG_E_MEM;
  }
  if (!song.err) {
    song.ev = (struct mf_event MF_HUGE *)GlobalLock(song.hev);
    song.err = mf_read(song.data, song.size, &song.s, song.ev, song.s.events);
  }
  if (song.err)
    song_free();
  return song.err;
}

static const char *song_name(void) {
  const char *slash = strrchr(song.path, '\\');

  return slash ? slash + 1 : song.path;
}

// the recording of a run: its blocks' levels, and the song's notes on in
// each, in blocks of FM_FRAMES at the rate the FM recording opened at
static struct {
  HGLOBAL hl, hn;
  u8 __far *level;
  u16 __far *notes;
  u32 blocks, max; // blocks taken, and room
  int next;        // the FM buffer that comes in next
  int on;          // it records
  double block_ms;
} rec;

static void rec_free(void) {
  if (rec.hl) {
    GlobalUnlock(rec.hl);
    GlobalFree(rec.hl);
  }
  if (rec.hn) {
    GlobalUnlock(rec.hn);
    GlobalFree(rec.hn);
  }
  memset(&rec, 0, sizeof(rec));
}

// room for the song's length and more, its blocks counted from 0, and the
// FM recording started; 0, or -1 with no recording (the run goes on)
static int rec_start(u32 more_ms) {
  u32 max;

  rec_free();
  rec.block_ms = FM_FRAMES * 1000.0 / WCHK_FM_HZ;
  max = (u32)((song.s.ms + SONG_LEAD_MS + SONG_TAIL_MS + more_ms) /
              rec.block_ms) +
        2;
  rec.max = max < SONG_MAX_BLOCKS ? max : SONG_MAX_BLOCKS;
  rec.hl = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, rec.max);
  rec.hn = GlobalAlloc(GMEM_MOVEABLE | GMEM_ZEROINIT, rec.max * 2);
  if (!rec.hl || !rec.hn) {
    log_line("Not enough memory for a song's recording");
    rec_free();
    return -1;
  }
  rec.level = (u8 __far *)GlobalLock(rec.hl);
  rec.notes = (u16 __far *)GlobalLock(rec.hn);
  if (opt.sim)
    return 0;
  if (fm_start()) {
    fm_stop();
    return -1;
  }
  rec.on = 1;
  if (fm.rate)
    rec.block_ms = FM_FRAMES * 1000.0 / fm.rate;
  return 0;
}

// the blocks that came in, in their order, each queued again
static void rec_take(void) {
  WAVEHDR FAR *h;
  u16 n;

  if (!rec.on)
    return;
  for (h = fm.b[rec.next].h; h->dwFlags & WHDR_DONE; h = fm.b[rec.next].h) {
    n = (u16)(h->dwBytesRecorded / 4);
    if (rec.blocks < rec.max)
      rec.level[rec.blocks] = wchk_level((const s16 FAR *)h->lpData, n);
    rec.blocks++;
    h->dwFlags &= ~WHDR_DONE;
    waveInAddBuffer(fm.h, h, sizeof(WAVEHDR));
    rec.next = (rec.next + 1) % FM_BUFS;
  }
}

static void rec_stop(void) {
  if (rec.on) {
    rec_take();
    fm_stop();
  }
  rec.on = 0;
}

// a run of the song through a device
struct songrun {
  struct wchk_song w;
  struct esfm_session s[2]; // the driver's last counts
  int which;                // the device's: 0 ESFM, 1 OPL3
  u32 rec0, t0;             // the recording's start, the song's
  u32 drv_ms;               // the song's time its message count last grew
  u32 late;                 // the latest message sent, in ms
  u32 last_read;
};

// the driver's counts of the run's device, at the song's time now
static void run_read(struct songrun *r, u32 now) {
  struct esfm_session s[2];

  if (opt.sim || !drv_sessions(s, &r->w.suspended))
    return;
  r->w.have_drv = 1;
  if (s[r->which].msgs != r->s[r->which].msgs)
    r->drv_ms = now;
  r->s[0] = s[0];
  r->s[1] = s[1];
}

// the recording, the reads and the messages, until the song's time stop;
// 0 if the run has to stop
static int run_wait(struct songrun *r, u32 stop) {
  u32 now;

  while ((now = timeGetTime() - r->t0) < stop) {
    rec_take();
    if (now - r->last_read >= SONG_READ_MS) {
      run_read(r, now);
      r->last_read = now;
    }
    if (pump())
      return 0;
  }
  return 1;
}

// /sim: the song played at once, each message taken, its sound to the end
static void run_sim(struct songrun *r) {
  r->w.sent = song.s.msgs;
  r->w.have_drv = !opt.old;
  r->s[r->which].msgs = song.s.msgs;
  r->drv_ms = song.s.ms;
  r->w.lead_ms = SONG_LEAD_MS;
  rec.blocks = rec.max;
}

// the song's notes on a block each, and the run's verdict and its lines
static void run_end(struct songrun *r, const char *id, const char *what) {
  char text[WCHK_TEXT], tid[24];
  const struct esfm_session *s = &r->s[r->which];
  u32 i, k;
  int v;

  for (i = 0; rec.notes && i < song.s.events; i++) {
    u32 d = song.ev[i].data;
    if (MF_KIND(d) == MF_MSG && (d & 0xF0) == 0x90 && (d >> 16 & 0x7F)) {
      k = (u32)((song.ev[i].ms + r->w.lead_ms) / rec.block_ms);
      if (k < rec.max && rec.notes[k] < 0xFFFF)
        rec.notes[k]++;
    }
  }
  r->w.level = 0;
  if (rec.level && (rec.on || opt.sim || rec.blocks)) {
    r->w.level = rec.level;
    r->w.notes = rec.notes;
    r->w.blocks = rec.blocks < rec.max ? rec.blocks : rec.max;
    r->w.block_ms = rec.block_ms;
    if (opt.sim)
      for (k = 0; k < r->w.blocks; k++)
        rec.level[k] = wchk_sim_level(rec.notes, rec.max, k, rec.block_ms);
  }
  r->w.song_ms = song.s.ms;
  r->w.drv_msgs = s->msgs;
  r->w.drv_refused = s->refused;
  r->w.drv_first = s->first;
  r->w.drv_first_at = s->first_at;
  v = wchk_song(&r->w, text);
  res(id, v, "%s", text);
  _bprintf(tid, sizeof(tid), "%s.time", id);
  if (r->w.have_drv)
    res(tid, WCHK_INFO,
        "%s; esswchk at most %lu ms late; the driver's messages to %.1f s",
        what, (unsigned long)r->late, r->drv_ms / 1000.0);
  else
    res(tid, WCHK_INFO, "%s; esswchk at most %lu ms late", what,
        (unsigned long)r->late);
}

// a long message in a buffer of its own, sent and its MOM_DONE awaited
static UINT send_long(const struct mf_event MF_HUGE *e) {
  HGLOBAL hh, hd;
  MIDIHDR FAR *h;
  u8 FAR *p;
  u32 t0;
  UINT rc, i, n = e->len;
  const u8 MF_HUGE *src = song.data + song.s.body + (e->data & 0xFFFFFFUL);

  hh = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT, sizeof(MIDIHDR));
  hd = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE, n);
  if (!hh || !hd) {
    if (hh)
      GlobalFree(hh);
    if (hd)
      GlobalFree(hd);
    return MMSYSERR_NOMEM;
  }
  h = (MIDIHDR FAR *)GlobalLock(hh);
  p = (u8 FAR *)GlobalLock(hd);
  i = 0;
  if (MF_KIND(e->data) == MF_SYSEX)
    p[i++] = 0xF0;
  for (; i < n; i++)
    p[i] = *src++;
  h->lpData = (LPSTR)p;
  h->dwBufferLength = h->dwBytesRecorded = n;
  rc = midiOutPrepareHeader(midi, h, sizeof(MIDIHDR));
  if (!rc) {
    rc = midiOutLongMsg(midi, h, sizeof(MIDIHDR));
    for (t0 = timeGetTime();
         !rc && !(h->dwFlags & MHDR_DONE) && timeGetTime() - t0 < 1000;)
      pump();
    // not back in a second: the reset gives it back before it's freed,
    // and the run counts it as MMSYSERR_ERROR
    if (!rc && !(h->dwFlags & MHDR_DONE)) {
      midiOutReset(midi);
      rc = MMSYSERR_ERROR;
    }
    midiOutUnprepareHeader(midi, h, sizeof(MIDIHDR));
  }
  GlobalUnlock(hd);
  GlobalFree(hd);
  GlobalUnlock(hh);
  GlobalFree(hh);
  return rc;
}

// a run's answer of a call
static void run_answer(struct songrun *r, UINT rc) {
  if (rc && !r->w.refused++) {
    r->w.first = (u16)rc;
    r->w.first_at = r->w.sent;
  }
}

// the song as short messages, each sent on its time, as Winamp's MIDI
// output does, with its sysex as long messages
static void song_short(int opl3) {
  const char *id = opl3 ? "midi.opl" : "midi.esfm";
  const char *what = opl3 ? OPL3_MIDI : ESFM_MIDI;
  struct songrun r;
  u32 i = 0, now;
  int err;

  show(IDC_STEP, opl3 ? "the song on the OPL3 device, as Winamp sends it"
                      : "the song on the ESFM device, as Winamp sends it");
  memset(&r, 0, sizeof(r));
  r.which = opl3 != 0;
  err = midi_open(opl3);
  if (err) {
    if (err < 0)
      res(id, WCHK_SKIP, "no %s MIDI device%s", what,
          opl3 ? ": ESS's ESFM.DRV, or Opl3Device=0" : "");
    else
      res(id, WCHK_SKIP, "the %s MIDI device is busy (MMSYSERR %d)", what, err);
    return;
  }
  rec_start(0);
  r.rec0 = timeGetTime();
  r.t0 = r.rec0 + SONG_LEAD_MS;
  r.w.lead_ms = SONG_LEAD_MS;
  if (opt.sim) {
    run_sim(&r);
  } else {
    while (rec_take(), timeGetTime() - r.rec0 < SONG_LEAD_MS)
      if (pump())
        break;
    r.t0 = timeGetTime();
    r.w.lead_ms = r.t0 - r.rec0;
    while (!stop_now && i < song.s.events) {
      now = timeGetTime() - r.t0;
      for (; i < song.s.events && song.ev[i].ms <= now; i++) {
        const struct mf_event MF_HUGE *e = &song.ev[i];
        u8 kind = MF_KIND(e->data);
        if (now - e->ms > r.late)
          r.late = now - e->ms;
        if (kind == MF_MSG) {
          r.w.sent++;
          run_answer(&r, midiOutShortMsg(midi, e->data));
        } else if (kind == MF_SYSEX || kind == MF_RAW) {
          run_answer(&r, send_long(e));
        }
      }
      rec_take();
      if (now - r.last_read >= SONG_READ_MS) {
        run_read(&r, now);
        r.last_read = now;
      }
      pump();
    }
    if (!stop_now)
      run_wait(&r, song.s.ms + SONG_TAIL_MS);
    // the session's counts, before the close's own messages
    run_read(&r, timeGetTime() - r.t0);
  }
  midi_close();
  rec_stop();
  if (!stop_now)
    run_end(&r, id, "short messages, as Winamp sends them");
}

// the midiStream functions, 16-bit MMSYSTEM's of Windows 95 and later,
// with Windows 95's MIDIHDR
typedef UINT(FAR PASCAL *MS_OPEN)(UINT FAR *, UINT FAR *, DWORD, DWORD, DWORD,
                                  DWORD);
typedef UINT(FAR PASCAL *MS_ONE)(UINT);
typedef UINT(FAR PASCAL *MS_PROP)(UINT, LPBYTE, DWORD);
typedef UINT(FAR PASCAL *MS_OUT)(UINT, LPMIDIHDR, UINT);
struct mhdr95 {
  LPSTR lpData;
  DWORD dwBufferLength, dwBytesRecorded, dwUser, dwFlags;
  struct mhdr95 FAR *lpNext;
  DWORD reserved, dwOffset, dwReserved[8];
};
#define MIDIPROP_SET 0x80000000UL
#define MIDIPROP_TIMEDIV 0x00000001UL
#define MEVT_F_LONG 0x80000000UL

static struct {
  MS_OPEN open;
  MS_ONE close, restart, stop;
  MS_PROP prop;
  MS_OUT out;
} ms;

static int ms_find(void) {
  HMODULE m = GetModuleHandle("MMSYSTEM");

  if (!m)
    return -1;
  ms.open = (MS_OPEN)GetProcAddress(m, "MIDISTREAMOPEN");
  ms.close = (MS_ONE)GetProcAddress(m, "MIDISTREAMCLOSE");
  ms.restart = (MS_ONE)GetProcAddress(m, "MIDISTREAMRESTART");
  ms.stop = (MS_ONE)GetProcAddress(m, "MIDISTREAMSTOP");
  ms.prop = (MS_PROP)GetProcAddress(m, "MIDISTREAMPROPERTY");
  ms.out = (MS_OUT)GetProcAddress(m, "MIDISTREAMOUT");
  return ms.open && ms.close && ms.restart && ms.stop && ms.prop && ms.out ? 0
                                                                           : -1;
}

static struct {
  HGLOBAL hh, hd;
  struct mhdr95 FAR *h;
  int queued;
} sb[SBUFS];

static void sb_free(void) {
  int j;

  for (j = 0; j < SBUFS; j++) {
    if (sb[j].hd) {
      GlobalUnlock(sb[j].hd);
      GlobalFree(sb[j].hd);
    }
    if (sb[j].hh) {
      GlobalUnlock(sb[j].hh);
      GlobalFree(sb[j].hh);
    }
  }
  memset(sb, 0, sizeof(sb));
}

static int sb_new(void) {
  int j;

  memset(sb, 0, sizeof(sb));
  for (j = 0; j < SBUFS; j++) {
    sb[j].hh = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE | GMEM_ZEROINIT,
                           sizeof(struct mhdr95));
    sb[j].hd = GlobalAlloc(GMEM_MOVEABLE | GMEM_SHARE, SBUF_BYTES);
    if (!sb[j].hh || !sb[j].hd) {
      sb_free();
      return -1;
    }
    sb[j].h = (struct mhdr95 FAR *)GlobalLock(sb[j].hh);
    sb[j].h->lpData = (LPSTR)GlobalLock(sb[j].hd);
    sb[j].h->dwBufferLength = SBUF_BYTES;
  }
  return 0;
}

// the song's events from i on into a buffer as MIDIEVENTs, delta ticks
// from *tick, a long one padded to a DWORD; the next event, and its short
// messages counted in *sent. A sysex too long for a buffer is left out
static u32 sb_fill(struct mhdr95 FAR *h, u32 i, u32 *tick, u32 *sent) {
  u8 FAR *p = (u8 FAR *)h->lpData;
  u32 used = 0, need;

  for (; i < song.s.events; i++) {
    const struct mf_event MF_HUGE *e = &song.ev[i];
    u8 kind = MF_KIND(e->data);
    DWORD FAR *w = (DWORD FAR *)(p + used);
    need =
        kind == MF_SYSEX || kind == MF_RAW ? 12 + ((e->len + 3UL) & ~3UL) : 12;
    if (need > SBUF_BYTES)
      continue;
    if (used + need > SBUF_BYTES)
      break;
    w[0] = e->tick - *tick;
    w[1] = 0;
    if (kind == MF_MSG || kind == MF_TEMPO) {
      w[2] = e->data; // MEVT_SHORTMSG's or MEVT_TEMPO's dwEvent
      if (kind == MF_MSG)
        (*sent)++;
    } else {
      const u8 MF_HUGE *src = song.data + song.s.body + (e->data & 0xFFFFFFUL);
      u8 FAR *q = (u8 FAR *)(w + 3);
      u16 k = 0;
      w[2] = MEVT_F_LONG | e->len;
      if (kind == MF_SYSEX)
        q[k++] = 0xF0;
      for (; k < e->len; k++)
        q[k] = *src++;
      for (; k & 3; k++)
        q[k] = 0;
    }
    *tick = e->tick;
    used += need;
  }
  h->dwBytesRecorded = used;
  return i;
}

// the song as a midiStream, as Media Player plays it: MMSYSTEM sends the
// driver its messages on time
static void song_stream(int opl3) {
  const char *id = opl3 ? "midi.opl.strm" : "midi.esfm.strm";
  const char *what = opl3 ? OPL3_MIDI : ESFM_MIDI;
  struct {
    DWORD cb, div;
  } td;
  struct songrun r;
  u32 i = 0, tick = 0, now;
  UINT hms = 0, rc, hsize = sizeof(struct mhdr95);
  UINT dev;
  int j, d;

  show(IDC_STEP, opl3
                     ? "the song on the OPL3 device, as Media Player plays it"
                     : "the song on the ESFM device, as Media Player plays it");
  memset(&r, 0, sizeof(r));
  r.which = opl3 != 0;
  r.w.stream = 1;
  d = opt.sim ? 0 : find_midi(opl3 ? OPL3_MIDI : ESFM_MIDI);
  if (opt.sim && opl3 && opt.old)
    d = -1;
  if (d < 0) {
    res(id, WCHK_SKIP, "no %s MIDI device%s", what,
        opl3 ? ": ESS's ESFM.DRV, or Opl3Device=0" : "");
    return;
  }
  if (opt.sim) {
    rec_start(0);
    run_sim(&r);
    r.w.bufs = r.w.bufs_back = song.s.events / (SBUF_BYTES / 12) + 1;
    r.w.took_ms = song.s.ms;
    run_end(&r, id, "a midiStream, as Media Player plays it");
    return;
  }
  if (ms_find()) {
    res(id, WCHK_SKIP, "MMSYSTEM has no midiStream functions");
    return;
  }
  if (sb_new()) {
    res(id, WCHK_SKIP, "not enough memory for the stream's buffers");
    return;
  }
  dev = (UINT)d;
  rc = ms.open(&hms, &dev, 1, 0, 0, CALLBACK_NULL);
  if (rc) {
    sb_free();
    res(id, rc == MMSYSERR_ALLOCATED ? WCHK_SKIP : WCHK_FAIL,
        "midiStreamOpen of the %s device: MMSYSERR %u", what, rc);
    return;
  }
  td.cb = sizeof(td);
  td.div = song.s.division;
  rc = ms.prop(hms, (LPBYTE)&td, MIDIPROP_SET | MIDIPROP_TIMEDIV);
  for (j = 0; !rc && j < SBUFS; j++) {
    rc = midiOutPrepareHeader((HMIDIOUT)hms, (LPMIDIHDR)sb[j].h, hsize);
    if (rc == MMSYSERR_INVALPARAM && j == 0) {
      hsize = sizeof(MIDIHDR); // an MMSYSTEM that knows only 3.1's
      rc = midiOutPrepareHeader((HMIDIOUT)hms, (LPMIDIHDR)sb[j].h, hsize);
    }
  }
  if (rc) {
    for (j = 0; j < SBUFS; j++)
      if (sb[j].h->dwFlags & MHDR_PREPARED)
        midiOutUnprepareHeader((HMIDIOUT)hms, (LPMIDIHDR)sb[j].h, hsize);
    ms.close(hms);
    sb_free();
    res(id, WCHK_FAIL, "the stream's time division or buffers: MMSYSERR %u",
        rc);
    return;
  }
  rec_start(SBUF_LATE_MS);
  r.rec0 = timeGetTime();
  while (rec_take(), timeGetTime() - r.rec0 < SONG_LEAD_MS)
    if (pump())
      break;
  // every buffer queued, then the stream started
  for (j = 0; j < SBUFS && i < song.s.events; j++) {
    i = sb_fill(sb[j].h, i, &tick, &r.w.sent);
    rc = ms.out(hms, (LPMIDIHDR)sb[j].h, hsize);
    run_answer(&r, rc);
    if (!rc) {
      sb[j].queued = 1;
      r.w.bufs++;
    }
  }
  r.t0 = timeGetTime();
  r.w.lead_ms = r.t0 - r.rec0;
  run_answer(&r, ms.restart(hms));
  while (!stop_now && r.w.bufs_back < r.w.bufs) {
    now = timeGetTime() - r.t0;
    for (j = 0; j < SBUFS; j++)
      if (sb[j].queued && (sb[j].h->dwFlags & MHDR_DONE)) {
        sb[j].queued = 0;
        r.w.bufs_back++;
        r.w.took_ms = now;
        if (i < song.s.events) {
          sb[j].h->dwFlags &= ~MHDR_DONE;
          i = sb_fill(sb[j].h, i, &tick, &r.w.sent);
          rc = ms.out(hms, (LPMIDIHDR)sb[j].h, hsize);
          run_answer(&r, rc);
          if (!rc) {
            sb[j].queued = 1;
            r.w.bufs++;
          }
        }
      }
    rec_take();
    if (now - r.last_read >= SONG_READ_MS) {
      run_read(&r, now);
      r.last_read = now;
    }
    if (now > song.s.ms + SBUF_LATE_MS || pump())
      break;
  }
  if (!stop_now)
    run_wait(&r, (r.w.took_ms > song.s.ms ? r.w.took_ms : song.s.ms) +
                     SONG_TAIL_MS);
  run_read(&r, timeGetTime() - r.t0);
  ms.stop(hms);
  for (j = 0; j < SBUFS; j++)
    midiOutUnprepareHeader((HMIDIOUT)hms, (LPMIDIHDR)sb[j].h, hsize);
  ms.close(hms);
  sb_free();
  rec_stop();
  if (!stop_now)
    run_end(&r, id, "a midiStream, as Media Player plays it");
}

static void check_songs(void) {
  char text[WCHK_TEXT];
  int err;

  show(IDC_STEP, "the song");
  if (before.ok) {
    esfm_session_text(&before.dev[0], "ESFM device", text, sizeof(text));
    res("midi.esfm.before", WCHK_INFO, "%s", text);
    esfm_session_text(&before.dev[1], "OPL3 device", text, sizeof(text));
    res("midi.opl.before", WCHK_INFO, "%s", text);
  } else {
    res("midi.before", WCHK_INFO,
        "ESFM.DRV isn't the fixed one 8 or later: no sessions counted");
  }
  err = song_load();
  if (err == SONG_E_NONE) {
    res("midi.song", WCHK_SKIP,
        "no .MID or .RMI file in esswchk's directory, and no /midi=");
    return;
  }
  if (err) {
    res("midi.song", WCHK_SKIP, "%.100s: %s", song.path,
        err == SONG_E_READ  ? "can't be read"
        : err == SONG_E_MEM ? "not enough memory"
                            : mf_error(err));
    return;
  }
  res("midi.song", WCHK_INFO,
      "%.60s: format %u, %u tracks, %lu messages, %lu notes on, %lu sysex, "
      "%.1f s",
      song_name(), song.s.format, song.s.tracks, (unsigned long)song.s.msgs,
      (unsigned long)song.s.notes, (unsigned long)song.s.sysex,
      song.s.ms / 1000.0);
  if (!stop_now)
    song_short(1);
  if (!stop_now)
    song_stream(1);
  if (!stop_now)
    song_short(0);
  if (!stop_now)
    song_stream(0);
  rec_free();
}

// --- the song in the program for .MID files
// -------------------------------------

#define PLAYER_READ_MS 100U   // the driver's counts read this often
#define PLAYER_WA_MS 250U     // and Winamp's state
#define PLAYER_STOP_MS 2000U  // a stopped program's devices close by then
#define PLAYER_LATE_MS 45000U // a copy from a beat starts this before a stop
#define WA_IPC WM_USER        // Winamp's WM_WA_IPC
#define WA_VERSION 0          // IPC_GETVERSION
#define WA_PLAYING 104        // IPC_ISPLAYING: 1 playing, 3 paused, 0 not
#define WA_TIME 105 // IPC_GETOUTPUTTIME: the position in ms, the length in s
#define COPY_ENDS "WCHKENDS.MID"
#define COPY_LATE "WCHKLATE.MID"

// a run of the program on a file: the song, or one of its copies
struct prun {
  const char *id; // its report lines' name
  char path[144];
  struct wchk_watch w;
  int suspended;    // a device was seen suspended
  u32 len_ms, msgs; // the file's length and messages
  // a copy from a beat: its messages at its start, the song's first event
  // after them, and the beat's time in the song
  u32 chase, first, from_ms;
  long wa_version, wa_len; // Winamp's, -1 unread
  u32 reach_ms;            // the file's time its messages reached
  u32 t_end;               // the watch's end, and why it ended
  const char *end_why;
  // what the log has: the sessions opened and closed, Winamp's play
  // and stop
  int logged, log_play, log_stop;
  u8 log_close[WCHK_SESSIONS];
};

static struct prun prun;

// Winamp told to stop, so that its MIDI device closes
static void winamp_stop(void) {
  HWND w = FindWindow(WINAMP_CLASS, NULL);

  if (w)
    PostMessage(w, WM_COMMAND, WINAMP_STOP, 0);
}

// Winamp's state: -1 without its window or an answer, 0 stopped, 1
// playing, 3 paused; its position in ms into *pos
static int wa_read(u32 *pos) {
  HWND w = FindWindow(WINAMP_CLASS, NULL);
  DWORD st, p;

  *pos = 0;
  if (!w)
    return -1;
  st = SendMessage(w, WA_IPC, 0, WA_PLAYING);
  if (st != 0 && st != 1 && st != 3)
    return -1;
  p = SendMessage(w, WA_IPC, 0, WA_TIME);
  if (p != 0xFFFFFFFFUL)
    *pos = p;
  return (int)st;
}

// Winamp's version and its length of the song, while it plays
static void wa_info(struct prun *p) {
  HWND w = FindWindow(WINAMP_CLASS, NULL);

  if (!w)
    return;
  p->wa_version = (long)SendMessage(w, WA_IPC, 0, WA_VERSION);
  p->wa_len = (long)SendMessage(w, WA_IPC, 1, WA_TIME);
}

// both devices' counts, and whether one is suspended; 0 without them
static int drv_counts(struct wchk_count *c, int *suspended) {
  struct esfm_session s[2];
  int i;

  if (!drv_sessions(s, suspended))
    return 0;
  for (i = 0; i < 2; i++) {
    c[i].msgs = s[i].msgs;
    c[i].notes = s[i].notes;
    c[i].longs = s[i].longs;
    c[i].first_at = s[i].first_at;
    c[i].last = s[i].last;
    c[i].resets = s[i].resets;
    c[i].refused = s[i].refused;
    c[i].first = s[i].first;
    c[i].opens = s[i].opens;
    c[i].closes = s[i].closes;
    c[i].open = s[i].open;
  }
  return 1;
}

static void pl_init(struct prun *p, const char *id) {
  memset(p, 0, sizeof(*p));
  p->id = id;
  strcpy(p->path, song.path);
  p->len_ms = song.s.ms;
  p->msgs = song.s.msgs;
  p->wa_version = p->wa_len = -1;
}

// event i's time in the file of p
static u32 ev_ms(const struct prun *p, u32 i) {
  return song.ev[i].ms > p->from_ms ? song.ev[i].ms - p->from_ms : 0;
}

// a message as the driver keeps it, the bytes of its kind compared
static int same_msg(u32 a, u32 b) {
  return !((a ^ b) & ((a & 0xE0) == 0xC0 ? 0xFFFFUL : 0xFFFFFFUL));
}

// how far into the file its messages reached: the time of the session's
// count, or of its last message where that is near the count, since the
// program's own messages at its start and stop move the count
static u32 pl_reach(const struct prun *p, const struct wchk_sess *x) {
  u32 at, i, j;

  if (x->c.msgs <= p->chase)
    return 0;
  at = mf_nth_msg(song.ev, song.s.events, p->first, x->c.msgs - p->chase);
  if (at >= song.s.events)
    return p->len_ms;
  for (j = 0; j < 64; j++) {
    i = at - j;
    if (at >= p->first + j && MF_KIND(song.ev[i].data) == MF_MSG &&
        same_msg(song.ev[i].data, x->c.last))
      return ev_ms(p, i);
    i = at + j;
    if (i < song.s.events && MF_KIND(song.ev[i].data) == MF_MSG &&
        same_msg(song.ev[i].data, x->c.last))
      return ev_ms(p, i);
  }
  return ev_ms(p, at);
}

// the file's notes on a block each, its start at lead_ms of the recording
static void pl_notes(const struct prun *p, double lead_ms) {
  u32 i, k;

  if (!rec.notes)
    return;
  _fmemset(rec.notes, 0, (size_t)rec.max * 2);
  for (i = p->first; i < song.s.events; i++) {
    u32 d = song.ev[i].data;
    if (MF_KIND(d) == MF_MSG && (d & 0xF0) == 0x90 && (d >> 16 & 0x7F)) {
      k = (u32)((ev_ms(p, i) + lead_ms) / rec.block_ms);
      if (k < rec.max && rec.notes[k] < 0xFFFF)
        rec.notes[k]++;
    }
  }
}

// a file read back into a song, without its events; 0, or -1
static int file_song(const char *path, struct mf_song *s) {
  HGLOBAL h = 0;
  u8 MF_HUGE *d;
  long len;
  u32 at = 0;
  int fd, n, err = -1;

  fd = open(path, O_RDONLY | O_BINARY);
  if (fd < 0)
    return -1;
  len = filelength(fd);
  if (len > 0 && len < 4000000L)
    h = GlobalAlloc(GMEM_MOVEABLE, len);
  if (h) {
    d = (u8 MF_HUGE *)GlobalLock(h);
    for (; at < (u32)len; at += n) {
      n = read(fd, (void __far *)(d + at),
               (u32)len - at > 16384 ? 16384 : (unsigned)((u32)len - at));
      if (n <= 0)
        break;
    }
    if (at == (u32)len && !mf_read(d, len, s, 0, 0))
      err = 0;
    GlobalUnlock(h);
    GlobalFree(h);
  }
  close(fd);
  return err;
}

// a copy of the song next to esswchk, written as NAME.$$$ and renamed:
// the one whose tracks all end at the song's end, or with late the one
// from the beat nearest from_ms; 0, or -1 with the log saying why
static int copy_write(struct prun *p, const char *name, int late, u32 from_ms) {
  char tmp[144], text[220];
  struct mf_cut cut;
  HGLOBAL h;
  u8 MF_HUGE *out;
  u32 len, at = 0, i;
  int err, fd = -1, n, ok = 0;

  full_path(name, p->path, sizeof(p->path));
  err = late ? mf_copy_from(song.data, &song.s, song.ev, from_ms, 0, 0, &len,
                            &cut)
             : mf_copy_ends(song.data, song.size, 0, 0, &len);
  h = err ? 0 : GlobalAlloc(GMEM_MOVEABLE, len);
  if (h) {
    out = (u8 MF_HUGE *)GlobalLock(h);
    err = late ? mf_copy_from(song.data, &song.s, song.ev, from_ms, out, len,
                              &len, &cut)
               : mf_copy_ends(song.data, song.size, out, len, &len);
    strcpy(tmp, p->path);
    strcpy(strrchr(tmp, '.'), ".$$$");
    if (!err)
      fd = open(tmp, O_WRONLY | O_CREAT | O_TRUNC | O_BINARY,
                S_IREAD | S_IWRITE);
    if (fd >= 0) {
      for (; at < len; at += n) {
        n = write(fd, (void __far *)(out + at),
                  len - at > 16384 ? 16384 : (unsigned)(len - at));
        if (n <= 0)
          break;
      }
      ok = at == len;
      if (close(fd))
        ok = 0;
      if (ok) {
        remove(p->path);
        ok = !rename(tmp, p->path);
      }
      if (!ok)
        remove(tmp);
    }
    GlobalUnlock(h);
    GlobalFree(h);
  }
  if (!ok) {
    _bprintf(text, sizeof(text), "Can't write the copy %.140s (%s)", p->path,
             err ? mf_error(err)
             : h ? "the disk"
                 : "no memory");
    log_line(text);
    return -1;
  }
  if (late) {
    p->chase = cut.chase;
    p->first = cut.first;
    p->from_ms = cut.ms;
    p->len_ms = song.s.ms > cut.ms ? song.s.ms - cut.ms : 0;
    p->msgs = cut.chase;
    for (i = cut.first; i < song.s.events; i++)
      if (MF_KIND(song.ev[i].data) == MF_MSG)
        p->msgs++;
  }
  return 0;
}

// the copy gone once the program let it go
static void copy_remove(const struct prun *p) {
  char text[200];
  int i;

  for (i = 0; i < 10 && remove(p->path); i++)
    if (!wait_ms(500))
      break;
  if (!access(p->path, 0)) {
    _bprintf(text, sizeof(text), "Can't delete the copy %.140s", p->path);
    log_line(text);
  }
}

// /sim=ends: where the model stops a song, the first end of a track past
// three quarters of it that comes WCHK_LATE_MS or more before its end
static u32 sim_stop(const struct mf_song *s) {
  u32 best = s->ms;
  int t;

  for (t = 0; t < s->tracks; t++)
    if (s->ends[t] >= s->ms / 4 * 3 && s->ends[t] + WCHK_LATE_MS < s->ms &&
        s->ends[t] < best)
      best = s->ends[t];
  return best;
}

// /sim: a model of the program on the OPL3 device: it plays the file from
// the watch's first second to its end, or with /sim=ends to where a track
// of the file ends past three quarters of it, as Winamp did with One Stop,
// and with /sim=place to that place of the song in any copy; then a
// reset, its position on to the file's end, its stop and the close
static void pl_sim(struct prun *p) {
  struct wchk_count c[2];
  struct mf_song fs;
  u32 t, pos, lim, i = p->first, k, stop = p->len_ms, at;
  int closed = 0;

  if (opt.sim_play == SIM_ENDS && !file_song(p->path, &fs)) {
    stop = sim_stop(&fs);
  } else if (opt.sim_play == SIM_PLACE) {
    at = sim_stop(&song.s);
    stop = at > p->from_ms ? at - p->from_ms : 0;
  }
  memset(c, 0, sizeof(c));
  c[0].opens = c[0].closes = 3;
  c[1].opens = c[1].closes = 4;
  wchk_watch_start(&p->w, c);
  c[1].opens++;
  c[1].open = 1;
  if (rec.notes)
    _fmemset(rec.notes, 0, (size_t)rec.max * 2);
  for (t = 0; t <= p->len_ms + 3000; t += 250) {
    pos = t > 1000 ? t - 1000 : 0;
    if (t >= 1000) {
      wchk_watch_player(&p->w, t, pos <= p->len_ms, pos <= p->len_ms ? pos : 0);
      lim = pos < stop ? pos : stop;
      if (!c[1].msgs)
        c[1].msgs = p->chase;
      for (; i < song.s.events && ev_ms(p, i) <= lim; i++) {
        u32 d = song.ev[i].data;
        if (MF_KIND(d) != MF_MSG)
          continue;
        c[1].msgs++;
        c[1].last = d;
        if ((d & 0xF0) == 0x90 && (d >> 16 & 0x7F)) {
          c[1].notes++;
          k = (u32)((ev_ms(p, i) + 1000) / rec.block_ms);
          if (rec.notes && k < rec.max && rec.notes[k] < 0xFFFF)
            rec.notes[k]++;
        }
      }
      if (pos > stop)
        c[1].resets = 1;
    }
    if (t >= p->len_ms + 2000 && !closed) {
      c[1].closes++;
      c[1].open = 0;
      closed = 1;
    }
    wchk_watch_read(&p->w, t, c);
  }
  // the sound while a note on was sent in the two seconds before, recorded
  // to the watch's end
  rec.blocks = (u32)((p->len_ms + 4000) / rec.block_ms);
  if (rec.blocks > rec.max)
    rec.blocks = rec.max;
  for (k = 0; rec.level && k < rec.max; k++)
    rec.level[k] = wchk_sim_level(rec.notes, rec.max, k, rec.block_ms);
  p->wa_version = 0x2091;
  p->wa_len = (long)(p->len_ms / 1000);
}

// why the watch of p can end at now, or NULL while it goes on
static const char *pl_over(const struct prun *p, u32 now) {
  const struct wchk_watch *w = &p->w;
  u32 closed = 0;
  int i, open = 0;

  for (i = 0; i < w->n; i++)
    if (!w->s[i].closed)
      open = 1;
    else if (w->s[i].t_close > closed)
      closed = w->s[i].t_close;
  if (!w->n) // nothing opened: it plays elsewhere
    return now > PLAYER_OPEN_MS ? "no MIDI device of the card opened" : 0;
  if (w->t_first == WCHK_NONE) // opened, and nothing sent
    return now > PLAYER_OPEN_MS + PLAYER_MORE_MS ? "no message came" : 0;
  if (now - w->t_first > p->len_ms + PLAYER_MORE_MS)
    return "the song's length and 30 s more passed";
  if (w->t_stop != WCHK_NONE &&
      now - w->t_stop > (open ? 5 : 1) * PLAYER_STOP_MS)
    return open ? "Winamp stopped 10 s ago" : "Winamp stopped";
  if (w->restarts && w->p_back > 10000) // it started over after playing
    return "Winamp went back to its start";
  // a program whose state can't be read: its sessions closed a while ago
  if (w->t_play == WCHK_NONE && !open && now - closed > 5000)
    return "the program's sessions closed";
  return 0;
}

// what the watch saw since the last time, into the log: the sessions that
// opened and closed, and Winamp's start and stop
static void pl_log(struct prun *p) {
  const struct wchk_watch *w = &p->w;
  char text[220];
  int i;

  for (; p->logged < w->n; p->logged++) {
    _bprintf(text, sizeof(text), "%s: the %s device opened at %.1f s", p->id,
             w->s[p->logged].dev ? "OPL3" : "ESFM",
             w->s[p->logged].t_open / 1000.0);
    log_line(text);
  }
  for (i = 0; i < w->n; i++)
    if (w->s[i].closed && !p->log_close[i]) {
      p->log_close[i] = 1;
      _bprintf(text, sizeof(text), "%s.%d: ", p->id, i + 1);
      wchk_sess_text(&w->s[i], text + strlen(text));
      log_line(text);
    }
  if (w->t_play != WCHK_NONE && !p->log_play) {
    p->log_play = 1;
    _bprintf(text, sizeof(text),
             "%s: Winamp %lXh plays it from %.1f s, %ld s long by it", p->id,
             p->wa_version, w->t_play / 1000.0, p->wa_len);
    log_line(text);
  }
  if (w->t_stop != WCHK_NONE && !p->log_stop) {
    p->log_stop = 1;
    _bprintf(text, sizeof(text),
             "%s: Winamp stopped at %.1f s, its position on to %.1f s", p->id,
             w->t_stop / 1000.0, w->p_max / 1000.0);
    log_line(text);
  }
}

// the watch in the window, once a second, so that it shows the run goes on
static void pl_show(const struct prun *p, u32 now) {
  const struct wchk_watch *w = &p->w;
  const char *name = strrchr(p->path, '\\');
  char text[120];
  int m = wchk_watch_main(w), n;

  name = name ? name + 1 : p->path;
  if (!w->n)
    n = _bprintf(text, sizeof(text),
                 "%.13s: %lu s, no MIDI device of the "
                 "card open yet",
                 name, now / 1000);
  else
    n = _bprintf(text, sizeof(text),
                 "%.13s: %lu s, %lu messages on the %s "
                 "device",
                 name, now / 1000, m >= 0 ? w->s[m].c.msgs : 0UL,
                 w->s[m >= 0 ? m : w->n - 1].dev ? "OPL3" : "ESFM");
  if (w->t_play != WCHK_NONE)
    _bprintf(text + n, sizeof(text) - n, ", Winamp %s at %.1f s",
             w->state == 1 ? "playing" : "stopped", w->pos / 1000.0);
  show(IDC_STEP, text);
}

// the file of p played in the program for .MID files, its sessions on both
// devices watched until it ends, with the FM recorded; 0, or
// ShellExecute's error
static UINT pl_play(struct prun *p) {
  struct wchk_count c[2];
  u32 t0, now = 0, last_read = 0, last_wa = 0, last_show = 0, pos;
  char text[200];
  HINSTANCE h;
  int st, i, open;

  rec_start(PLAYER_OPEN_MS + PLAYER_MORE_MS);
  if (opt.sim) {
    pl_sim(p);
    p->end_why = "the model of Winamp ended";
    pl_log(p);
    return 0;
  }
  if (!drv_counts(c, NULL))
    memset(c, 0, sizeof(c));
  wchk_watch_start(&p->w, c);
  t0 = timeGetTime();
  h = ShellExecute(dlg, "open", p->path, NULL, NULL, SW_SHOWMINNOACTIVE);
  if ((UINT)h <= 32) {
    rec_stop();
    return (UINT)h ? (UINT)h : 1;
  }
  for (;;) {
    now = timeGetTime() - t0;
    rec_take();
    if (now - last_wa >= PLAYER_WA_MS) {
      st = wa_read(&pos);
      wchk_watch_player(&p->w, now, st, pos);
      if (st == 1 && p->wa_len <= 0)
        wa_info(p);
      last_wa = now;
      if (now / 1000 != last_show) {
        pl_show(p, now);
        last_show = now / 1000;
      }
    }
    if (now - last_read >= PLAYER_READ_MS && drv_counts(c, &p->suspended)) {
      wchk_watch_read(&p->w, now, c);
      pl_log(p);
      last_read = now;
    }
    p->end_why = pl_over(p, now);
    if (p->end_why || pump())
      break;
  }
  p->t_end = now;
  if (!p->end_why)
    p->end_why = "the run stopped";
  _bprintf(text, sizeof(text), "%s: the watch ended at %.1f s: %s", p->id,
           now / 1000.0, p->end_why);
  log_line(text);
  winamp_stop();
  // the closes after the stop, 3 s at most
  for (i = 0; i < 30 && wait_ms(100); i++) {
    rec_take();
    if (drv_counts(c, &p->suspended))
      wchk_watch_read(&p->w, timeGetTime() - t0, c);
    for (open = 0, st = 0; st < p->w.n; st++)
      if (!p->w.s[st].closed)
        open = 1;
    if (!open)
      break;
  }
  pl_log(p);
  rec_stop();
  return 0;
}

// the program's state as the reads saw it, into text
static void pl_prog_text(const struct prun *p, int m, char *text) {
  const struct wchk_watch *w = &p->w;
  unsigned n;

  if (w->t_play == WCHK_NONE) {
    strcpy(text, "the program's state can't be read: it isn't Winamp, or it "
                 "never played");
    return;
  }
  n = _bprintf(text, WCHK_TEXT,
               "Winamp %lXh, the song %ld s long by it: "
               "playing from %.1f s",
               p->wa_version, p->wa_len, w->t_play / 1000.0);
  if (m >= 0 && w->s[m].t_last != WCHK_NONE)
    n += _bprintf(text + n, WCHK_TEXT - n, ", at %.1f s at its last message",
                  w->s[m].p_last / 1000.0);
  n += _bprintf(text + n, WCHK_TEXT - n, ", on to %.1f s", w->p_max / 1000.0);
  if (w->t_stop != WCHK_NONE)
    n += _bprintf(text + n, WCHK_TEXT - n, ", stopped at %.1f s",
                  w->t_stop / 1000.0);
  else
    n += _bprintf(text + n, WCHK_TEXT - n, ", playing at the end");
  if (w->restarts)
    _bprintf(text + n, WCHK_TEXT - n, ", back to its start %u times",
             w->restarts);
}

// a run's lines: its verdict (a check for the song, INFO for a copy),
// each session, the program's state, and what the run says of the stop;
// how far it reached into r, for the copies
static void pl_report(struct prun *p, int check, struct wchk_reach *r) {
  struct wchk_song ws;
  char text[WCHK_TEXT], id[24];
  double lead;
  int m, i, v;

  memset(r, 0, sizeof(*r));
  if (stop_now && !p->w.n) {
    res(p->id, WCHK_INFO,
        "stopped by %.40s after %.1f s, before the program opened a MIDI "
        "device of the card",
        stop_why, p->t_end / 1000.0);
    return;
  }
  if (!p->w.n) {
    res(p->id, WCHK_INFO,
        "the program for .MID files opened neither the ESFM nor the OPL3 "
        "device in %u s: it plays elsewhere%s",
        PLAYER_OPEN_MS / 1000,
        p->w.t_play != WCHK_NONE ? " (Winamp played it)" : "");
    return;
  }
  m = wchk_watch_main(&p->w);
  lead = p->w.zero != WCHK_NONE      ? p->w.zero
         : p->w.t_first != WCHK_NONE ? p->w.t_first
                                     : 0;
  memset(&ws, 0, sizeof(ws));
  pl_notes(p, lead);
  if (rec.level && rec.blocks) {
    ws.level = rec.level;
    ws.notes = rec.notes;
    ws.blocks = rec.blocks < rec.max ? rec.blocks : rec.max;
    ws.block_ms = rec.block_ms;
  }
  ws.lead_ms = lead;
  ws.song_ms = p->len_ms;
  ws.have_drv = 1;
  ws.suspended = p->suspended;
  p->reach_ms =
      m >= 0 ? wchk_watch_reach(&p->w, m, pl_reach(p, &p->w.s[m])) : 0;
  v = wchk_player(&ws, &p->w, p->msgs, p->reach_ms, text);
  res(p->id, check && !stop_now ? v : WCHK_INFO, "%s", text);
  if (stop_now) {
    _bprintf(id, sizeof(id), "%s.stop", p->id);
    res(id, WCHK_INFO, "stopped by %.40s %.1f s into the watch", stop_why,
        p->t_end / 1000.0);
  }
  for (i = 0; i < p->w.n; i++) {
    _bprintf(id, sizeof(id), "%s.%d", p->id, i + 1);
    wchk_sess_text(&p->w.s[i], text);
    res(id, WCHK_INFO, "%s", text);
  }
  if (p->w.unseen || p->w.more) {
    _bprintf(id, sizeof(id), "%s.more", p->id);
    res(id, WCHK_INFO,
        "%u sessions opened and closed between two reads, %u more past the "
        "%d kept",
        p->w.unseen, p->w.more, WCHK_SESSIONS);
  }
  _bprintf(id, sizeof(id), "%s.prog", p->id);
  pl_prog_text(p, m, text);
  res(id, WCHK_INFO, "%s", text);
  _bprintf(id, sizeof(id), "%s.cause", p->id);
  wchk_player_cause(&ws, &p->w, p->reach_ms, text);
  res(id, WCHK_INFO, "%s", text);
  r->played = 1;
  r->refused = m >= 0 && p->w.s[m].c.refused;
  r->reach_ms = p->reach_ms;
  r->song_ms = p->len_ms;
}

// the song opened in the program for .MID files, every session it opens on
// the ESFM and the OPL3 device watched with Winamp's own position, to the
// song's end; when its messages stop early with nothing refused, two
// copies of the song in the same program tell a stop where a track ends
// from one at a place in the song
static void check_player(void) {
  struct wchk_reach orig, ends, late;
  struct esfm_session s[2];
  char text[WCHK_TEXT], where[WCHK_TEXT];
  u32 late_from = 0;
  UINT err;

  section("player", "the song in the program for .MID files");
  if (song.err || !song.ev) {
    res("midi.player", WCHK_SKIP, "no song");
    return;
  }
  if (opt.sim ? opt.old : !drv_sessions(s, NULL)) {
    res("midi.player", WCHK_SKIP,
        "ESFM.DRV isn't the fixed one 8 or later: no sessions counted");
    return;
  }
  show(IDC_STEP, "the song in the program for .MID files");
  pl_init(&prun, "midi.player");
  err = pl_play(&prun);
  if (err) {
    rec_free();
    res("midi.player", WCHK_SKIP, "no program opens %.60s (error %u)",
        song_name(), err);
    return;
  }
  pl_report(&prun, 1, &orig);
  memset(&ends, 0, sizeof(ends));
  late = ends;
  if (stop_now || !wchk_reach_early(&orig)) {
    rec_free();
    return;
  }
  // the tracks that end near the stop
  wchk_ends_text(song.s.ends, song.s.tracks, orig.reach_ms, where);
  show(IDC_STEP, "a copy of the song whose tracks all end at its end");
  pl_init(&prun, "midi.ends");
  if (!copy_write(&prun, COPY_ENDS, 0, 0)) {
    if (!pl_play(&prun))
      pl_report(&prun, 0, &ends);
    copy_remove(&prun);
  }
  if (!stop_now && wchk_reach_early(&ends)) {
    show(IDC_STEP, "a copy of the song from before the stop");
    pl_init(&prun, "midi.late");
    if (!copy_write(&prun, COPY_LATE, 1,
                    orig.reach_ms > PLAYER_LATE_MS
                        ? orig.reach_ms - PLAYER_LATE_MS
                        : 0)) {
      late_from = prun.from_ms;
      if (!pl_play(&prun))
        pl_report(&prun, 0, &late);
      copy_remove(&prun);
    }
  }
  rec_free();
  if (stop_now)
    return;
  wchk_copies_text(&orig, &ends, &late, late_from, where, text);
  if (text[0])
    res("midi.copies", WCHK_INFO, "%s", text);
}

// --- a recorded run
// --------------------------------------------------------------

static u8 __huge *poke_at;
static u32 rec_t0; // the start marker's time, ms
static unsigned sound_no;

static void poke(u32 addr, const u8 *src, u16 n) {
  u8 __huge *d = poke_at + addr;

  while (n--)
    *d++ = *src++;
}

// frames of the tone at p, 16-bit: stereo, or 4 channels for dual
// playback, Audio 1's left and Audio 2's right, the other two silent
static void fill(s16 __huge *p, u32 frames, int chans, struct snd_tone *t) {
  s16 l, r;

  while (frames--) {
    l = snd_next(t, 0);
    r = snd_next(t, 1);
    *p++ = l;
    if (chans == 4) {
      *p++ = 0;
      *p++ = 0;
    }
    *p++ = r;
  }
}

// the last sound's times, for its times line: when its writes returned,
// when its pause was called, and when each header came back, ms after its
// first write, "-" for one that didn't
static char play_times[256];

static void times_text(u32 t0, u32 wrote, u32 paused, const u32 *back, int k) {
  int j;

  _bprintf(play_times, sizeof(play_times), "writes back at %lu ms", wrote - t0);
  if (paused)
    _bprintf(play_times + strlen(play_times),
             sizeof(play_times) - strlen(play_times),
             ", pause called at %lu ms", paused - t0);
  _bprintf(play_times + strlen(play_times),
           sizeof(play_times) - strlen(play_times), "; headers back at");
  for (j = 0; j < k && strlen(play_times) < sizeof(play_times) - 8; j++)
    if (back[j])
      _bprintf(play_times + strlen(play_times),
               sizeof(play_times) - strlen(play_times), " %lu", back[j] - t0);
    else
      strcat(play_times, " -");
}

// 16-bit frames of the tone into headers of an eighth of a second, on
// dev, played to the end, with a pause of 400 ms pause_at ms in where it
// isn't 0; parts gets when they began, paused, went on and ended, and
// play_times the rest; 0, or an MMSYSERR
static UINT play(int dev, DWORD rate, int chans, struct snd_tone *t, u32 frames,
                 u32 pause_at, u32 *parts) {
  static struct wbuf b[MAX_HDRS];
  static u32 back[MAX_HDRS];
  PCMWAVEFORMAT f;
  HWAVEOUT h;
  u32 per = rate / 8, left = frames, n, wrote, paused = 0, now;
  int j, k = 0, opened, last;
  UINT err;

  play_times[0] = 0;
  memset(back, 0, sizeof(back));
  pcm_format(&f, rate, chans, 16);
  err = waveOutOpen(&h, dev, (LPWAVEFORMAT)&f, 0, 0, CALLBACK_NULL);
  opened = !err;
  for (k = 0; !err && left && k < MAX_HDRS; k++, left -= n) {
    n = left < per ? left : per;
    if (wbuf_new(&b[k], n * chans * 2)) {
      err = MMSYSERR_NOMEM;
      break;
    }
    fill((s16 __huge *)b[k].h->lpData, n, chans, t);
    err = waveOutPrepareHeader(h, b[k].h, sizeof(WAVEHDR));
  }
  parts[0] = timeGetTime() - rec_t0;
  for (j = 0; !err && j < k; j++)
    err = waveOutWrite(h, b[j].h, sizeof(WAVEHDR));
  wrote = timeGetTime() - rec_t0;
  if (!err && pause_at) {
    wait_ms(pause_at);
    paused = timeGetTime() - rec_t0;
    waveOutPause(h);
    parts[1] = timeGetTime() - rec_t0;
    wait_ms(400);
    parts[2] = timeGetTime() - rec_t0;
    waveOutRestart(h);
  }
  // the last header's flag first: the driver gives the headers back in
  // order, so once it is done the scan finds every one before it done,
  // also when an interrupt gives back two in the middle of the scan
  while (!err && k && !stop_now) {
    now = timeGetTime() - rec_t0;
    last = (b[k - 1].h->dwFlags & WHDR_DONE) != 0;
    for (j = 0; j < k; j++)
      if (!back[j] && (b[j].h->dwFlags & WHDR_DONE))
        back[j] = now;
    if (last)
      break;
    pump();
  }
  parts[pause_at ? 3 : 1] = timeGetTime() - rec_t0;
  times_text(parts[0], wrote, paused, back, k);
  if (opened) {
    waveOutReset(h);
    for (j = 0; j < k; j++)
      if (b[j].h->dwFlags & WHDR_PREPARED)
        waveOutUnprepareHeader(h, b[j].h, sizeof(WAVEHDR));
    waveOutClose(h);
  }
  for (j = 0; j < k; j++)
    wbuf_free(&b[j]);
  return err;
}

// a marker's DTMF on Audio 2's device, 22050 Hz 8-bit mono, 100 ms a
// symbol after 200 ms of quiet; the time it began, ms. /sim takes as long
static u32 marker(const char *syms) {
  struct wbuf b;
  PCMWAVEFORMAT f;
  HWAVEOUT h;
  u32 t;
  int dev = find_a2();

  wait_ms(200);
  t = timeGetTime();
  if (opt.sim || dev < 0 || wbuf_new(&b, 22050L)) {
    wait_ms(100UL * strlen(syms));
    return t;
  }
  pcm_format(&f, 22050, 1, 8);
  if (!waveOutOpen(&h, dev, (LPWAVEFORMAT)&f, 0, 0, CALLBACK_NULL)) {
    poke_at = (u8 __huge *)b.h->lpData;
    b.h->dwBufferLength = snd_dtmf(poke, 0, syms, 22050.0, 1323);
    if (!waveOutPrepareHeader(h, b.h, sizeof(WAVEHDR))) {
      t = timeGetTime();
      if (!waveOutWrite(h, b.h, sizeof(WAVEHDR)))
        while (!(b.h->dwFlags & WHDR_DONE) && !stop_now)
          pump();
      waveOutUnprepareHeader(h, b.h, sizeof(WAVEHDR));
    }
    waveOutClose(h);
  }
  wbuf_free(&b);
  return t;
}

// a sound's line: its marker, when its parts played, what it should hold,
// then its spec
static void sound_line(const char *id, const char *syms, u32 tm,
                       const u32 *parts, int n, const char *expect,
                       const char *spec) {
  char p[64];
  int i, k = 0;

  p[0] = 0;
  for (i = 0; i + 1 < n; i += 2)
    k += sprintf(p + k, " %lu-%lu", parts[i] * 1000UL, parts[i + 1] * 1000UL);
  res(id, WCHK_INFO, SND_RECORDED, syms, (tm - rec_t0) * 1000UL, p, expect);
  put("%-20s spec  %s", id, spec);
}

// a sound's marker, # its number in three digits *; when it began, ms
static u32 sound_marker(char *syms) {
  sprintf(syms, "#%03u*", ++sound_no);
  return marker(syms);
}

static void rec_tone(const char *id, int dev, DWORD rate, int chans,
                     double hz_l, double hz_r, u32 pause_ms, const char *expect,
                     const char *spec) {
  static char full[96];
  struct snd_tone t;
  char syms[8];
  u32 parts[4], tm;
  UINT err = 0;

  // the spec, and the tone's length for tools/wchkrec.py
  _bprintf(full, sizeof(full), "%.80s ms=%u", spec, SND_MS);
  tm = sound_marker(syms);
  memset(parts, 0, sizeof(parts));
  snd_tone(&t, hz_l, hz_r, (double)rate, 12000);
  if (opt.sim) {
    parts[0] = timeGetTime() - rec_t0;
    if (pause_ms) {
      wait_ms(pause_ms);
      parts[1] = timeGetTime() - rec_t0;
      wait_ms(400);
      parts[2] = timeGetTime() - rec_t0;
    }
    wait_ms(SND_MS);
    parts[pause_ms ? 3 : 1] = timeGetTime() - rec_t0;
  } else if (dev < 0) {
    res(id, WCHK_SKIP, "no device for it");
    return;
  } else
    err = play(dev, rate, chans, &t, rate * (SND_MS + pause_ms) / 1000,
               pause_ms, parts);
  if (err) {
    res(id, WCHK_FAIL, "the device failed (MMSYSERR %u)", err);
    return;
  }
  sound_line(id, syms, tm, parts, pause_ms ? 4 : 2, expect, full);
  if (!opt.sim && play_times[0])
    put("%-20s times %s", id, play_times);
}

static void rec_fm(BYTE pan) {
  const char *id = pan ? "p.fm127" : "p.fm0";
  char syms[8];
  u32 parts[2], tm;

  tm = sound_marker(syms);
  if (midi_open(0)) {
    res(id, WCHK_SKIP, "no ESFM MIDI device free");
    return;
  }
  parts[0] = timeGetTime() - rec_t0;
  fm_note(pan, SND_MS, NULL, 0);
  parts[1] = timeGetTime() - rec_t0;
  midi_close();
  sound_line(id, syms, tm, parts, 2, pan ? "fmr" : "fml",
             pan ? "dev=esfm cc10=127 note=69" : "dev=esfm cc10=0 note=69");
}

static void check_sounds(void) {
  struct snd_tone t;
  u32 parts[2];
  int a1 = opt.sim ? 0 : find_out(A1_DEV), a2 = opt.sim ? 0 : find_a2();
  char id[16];
  int i;

  section("rec", "a recorded run's sounds, for tools/wchkrec.py");
  show(IDC_STEP, "a level tone, then each sound after its marker");
  snd_init();
  // the level tone: 441 Hz full scale on both sides of Audio 2's device
  rec_t0 = timeGetTime();
  snd_tone(&t, SND_HZ, SND_HZ, 44100.0, 32767);
  if (!opt.sim && a2 >= 0)
    play(a2, 44100, 2, &t, 44100UL * 3, 0, parts);
  rec_t0 = marker("BADC");
  res("rec.start", WCHK_INFO,
      "marker BADC at 0 us; the level tone was %u Hz, 16-bit stereo at "
      "44100 Hz, full scale, on Audio 2's device",
      (unsigned)SND_HZ);
  for (i = 0; i < 3 && !stop_now; i++) {
    sprintf(id, "p.start44%c", 'a' + i);
    rec_tone(id, a1, 44100, 2, SND_HZ, 0, 0, "left",
             "dev=a1 r=44100 f=16s side=l");
  }
  if (!stop_now)
    rec_tone("p.start22", a1, 22050, 2, SND_HZ, 0, 0, "left",
             "dev=a1 r=22050 f=16s side=l");
  if (!stop_now)
    rec_tone("p.restart", a1, 44100, 2, SND_HZ, 0, 600, "lpause",
             "dev=a1 r=44100 f=16s side=l pause=600");
  for (i = 0; i < 3 && !stop_now; i++) {
    sprintf(id, "p.dual44%c", 'a' + i);
    rec_tone(id, a1, 44100, 4, SND_HZ, SND_HZ, 0, "step",
             "dev=a1 r=44100 f=16s ch=4 left=a1 right=a2");
  }
  if (!stop_now)
    rec_fm(0);
  if (!stop_now)
    rec_fm(127);
  if (!stop_now)
    res("rec.end", WCHK_INFO, "marker CDAB at %lu us",
        (marker("CDAB") - rec_t0) * 1000UL);
}

// --- sb16test in a DOS box
// ---------------------------------------------------------

// the DOS box of SB16BOX.BAT closed once its batch ended: Windows keeps a
// finished box's window, "Finished - SB16BOX", which looks like a run that
// hangs. A box that still runs is left alone, since closing it asks first
static void box_close(void) {
  char cls[16], title[80], text[160];
  u32 t0 = timeGetTime();
  HWND w;

  do {
    for (w = GetWindow(GetDesktopWindow(), GW_CHILD); w;
         w = GetWindow(w, GW_HWNDNEXT)) {
      GetClassName(w, cls, sizeof(cls));
      GetWindowText(w, title, sizeof(title));
      strupr(title);
      if (!stricmp(cls, "tty") && strstr(title, "SB16BOX"))
        break;
    }
    if (!w)
      return; // it closed by itself
    if (!strncmp(title, "FINISHED", 8)) {
      PostMessage(w, WM_CLOSE, 0, 0);
      log_line("The DOS box of SB16BOX.BAT finished, and esswchk closed it");
      return;
    }
  } while (timeGetTime() - t0 < 15000 && idle_ms(500));
  _bprintf(text, sizeof(text),
           "The DOS box of SB16BOX.BAT is still open after its summary: "
           "%.70s",
           title);
  log_line(text);
}

static void check_box(void) {
  char dir[144], rdir[144], bat[160], txt[160], cmd[200], text[WCHK_TEXT];
  struct wchk_sbt s;
  u16 base = 0x220, mpu = 0x330;
  u8 irq = 5, dma = 1;
  int h, r;
  u32 t0;
  FILE *f;

  section("box", "sb16test in a DOS box, on the VxD's Sound Blaster 16");
  show(IDC_STEP, "sb16test /A in a DOS box");
  if (!drv.sb16) {
    res("sb.box", WCHK_SKIP, "the VxD's Sound Blaster 16 is off");
    return;
  }
  full_path("SB16TEST.EXE", cmd, sizeof(cmd));
  if (!opt.sim && access(cmd, 0)) {
    res("sb.box", WCHK_SKIP, "no %.140s: it goes next to esswchk.exe", cmd);
    return;
  }
  dir_of(cmd, dir, sizeof(dir));
  dir_of(rep_path, rdir, sizeof(rdir));
  _bprintf(bat, sizeof(bat), "%.140sSB16BOX.BAT", dir);
  _bprintf(txt, sizeof(txt), "%.140sSB16BOX.TXT", rdir);
  if (!opt.sim && vxd.adi_valid) {
    base = vxd_adi_word(ADI_AUDIO_BASE);
    irq = vxd.adi[ADI_IRQ];
    dma = vxd.adi[ADI_DMA1];
    mpu = vxd_adi_word(ADI_MPU_BASE);
  }
  h = GetPrivateProfileInt("ES1869.VXD", "SoundBlaster16DMA", 5, "SYSTEM.INI");
  f = fopen(bat, "w");
  if (!f) {
    res("sb.box", WCHK_FAIL, "%.140s can't be written", bat);
    return;
  }
  fprintf(f, "@ECHO OFF\n");
  fprintf(f, "REM esswchk: sb16test on the VxD's Sound Blaster 16\n");
  fprintf(f, "SET BLASTER=A%X I%u D%u", base, irq, dma);
  if (h >= 5 && h <= 7)
    fprintf(f, " H%d", h);
  if (mpu && mpu != 0xFFFF) // without an MPU-401, no P
    fprintf(f, " P%X", mpu);
  fprintf(f, " T6\n");
  fprintf(f, "%sSB16TEST.EXE /A /O:%s\n", dir, txt);
  fprintf(f, "EXIT\n");
  r = fclose(f);
  if (r) {
    res("sb.box", WCHK_FAIL, "%.140s can't be written", bat);
    return;
  }
  if (opt.nobox) {
    res("sb.box", WCHK_SKIP, "/nobox: run %.140s in a DOS box", bat);
    return;
  }
  if (!opt.sim) {
    remove(txt);
    if (WinExec(bat, SW_SHOWNORMAL) < 32) {
      res("sb.box", WCHK_FAIL, "Windows didn't start %.140s", bat);
      return;
    }
  }
  // the report's summary, once sb16test wrote it
  t0 = timeGetTime();
  for (;;) {
    _bprintf(text, sizeof(text), "sb16test /A in a DOS box: %lu s, %u at most",
             (timeGetTime() - t0) / 1000, BOX_SECS);
    show(IDC_STEP, text);
    wchk_sbt_init(&s);
    f = fopen(txt, "r");
    if (f) {
      while (fgets(line, sizeof(line), f))
        wchk_sbt_line(&s, line);
      fclose(f);
    }
    if (s.found || !idle_ms(1000) ||
        timeGetTime() - t0 > (opt.sim ? 2000UL : BOX_SECS * 1000UL))
      break;
  }
  if (!opt.sim && s.found)
    box_close();
  if (stop_now)
    return;
  if (!s.found && opt.sim) {
    res("sb.box", WCHK_SKIP, "/sim: no DOS box, and no %.140s", txt);
    return;
  }
  r = wchk_sbt_verdict(&s, text);
  if (s.found)
    res("sb.box", r, "%s", text);
  else
    res("sb.box", r, "no summary in %.140s after %u minutes", txt,
        BOX_SECS / 60);
}

// --- the run
// ----------------------------------------------------------------------

// the /sim option as given, with a space before it, or ""
static const char *sim_option(void) {
  return !opt.sim                    ? ""
         : opt.old                   ? " /sim=old"
         : opt.sim_play == SIM_ENDS  ? " /sim=ends"
         : opt.sim_play == SIM_PLACE ? " /sim=place"
                                     : " /sim";
}

static void run_all(void) {
  running = 1;
  timeBeginPeriod(1);
  put("esswchk %s: the drivers' fixes on the ES1869, in Windows", VERSION);
  put("Send this file back, with the recording of a recorded run. Each line");
  put("is a check: PASS, FAIL, KNOWN (a known difference), INFO, SKIP.");
  put("options:%s%s%s%s%s%.60s", opt.autorun ? " /auto" : "",
      opt.record ? " /R" : "", sim_option(), opt.nobox ? " /nobox" : "",
      opt.nomidi ? " /nomidi" : "", opt.midi[0] ? " /midi=" : "");
  if (opt.midi[0])
    put("the song: %.120s", opt.midi);
  check_env();
  if (!stop_now) {
    section("vxd", "VxD 0004's reads of a moving count");
    check_count(0);
  }
  if (!stop_now)
    check_count(1);
  if (!stop_now) {
    section("a1", "the Audio 1 device's positions and drain");
    check_position();
  }
  if (!stop_now)
    check_drain();
  if (!stop_now) {
    section("fm", "the FM, recorded digitally");
    check_fm_pan(0, 0);
  }
  if (!stop_now)
    check_fm_pan(127, 0);
  if (!stop_now)
    check_fm_pan(0, 1);
  if (!stop_now)
    check_fm_pan(127, 1);
  if (!stop_now)
    check_fm_rate();
  if (!stop_now)
    check_opl3_rate();
  if (!stop_now && !opt.nomidi) {
    section("midi", "a song through each MIDI device to its end");
    check_songs();
  }
  // the program for .MID files before the DOS box, which can hold the card
  if (!stop_now && !opt.nomidi)
    check_player();
  if (!stop_now && opt.record)
    check_sounds();
  if (!stop_now)
    check_box();
  song_free();
  rec_free();
  timeEndPeriod(1);
  running = 0;
}

BOOL CALLBACK __export wchk_proc(HWND w, UINT msg, WPARAM wp, LPARAM lp) {
  (void)lp;
  switch (msg) {
  case WM_INITDIALOG:
    dlg = w;
    return TRUE;

  case WM_COMMAND:
    if (wp == IDC_STOP && running) {
      stop_by("the Stop button");
      show(IDC_STEP, "stopping");
    } else if (wp == IDCANCEL && running) {
      // Escape: a run of half an hour doesn't end by a key by chance
      show(IDC_CHECK, "Escape doesn't stop the run: the Stop button does");
    } else if (wp == IDC_CLOSE || wp == IDCANCEL) {
      if (running)
        stop_by("the Close button");
      else
        DestroyWindow(w);
    }
    return TRUE;

  case WM_CLOSE:
    if (running)
      stop_by("closing the window");
    else
      DestroyWindow(w);
    return TRUE;

  case WM_DESTROY:
    dlg = 0;
    PostQuitMessage(0);
    return TRUE;
  }
  return FALSE;
}

// the options; none at all is the whole run, after an OK
static int parse(LPSTR p) {
  char word[160], *arg;
  unsigned n, words = 0;

  memset(&opt, 0, sizeof(opt));
  for (;; words++) {
    while (*p == ' ' || *p == '\t')
      p++;
    if (!*p) {
      if (!words)
        opt.go = opt.ask = 1;
      return 0;
    }
    for (n = 0; *p && *p != ' ' && *p != '\t'; p++)
      if (n + 1 < sizeof(word))
        word[n++] = *p;
      else
        return -1;
    word[n] = 0;
    if (word[0] != '/' && word[0] != '-')
      return -1;
    arg = strchr(word, '=');
    if (arg)
      *arg++ = 0;
    strlwr(word);
    if (!strcmp(word + 1, "auto"))
      opt.autorun = 1;
    else if (!strcmp(word + 1, "r"))
      opt.record = 1;
    else if (!strcmp(word + 1, "nobox"))
      opt.nobox = 1;
    else if (!strcmp(word + 1, "nomidi"))
      opt.nomidi = 1;
    else if (!strcmp(word + 1, "midi") && arg && *arg)
      strncpy(opt.midi, arg, sizeof(opt.midi) - 1);
    else if (!strcmp(word + 1, "q"))
      opt.quiet = 1;
    else if (!strcmp(word + 1, "go"))
      opt.go = 1;
    else if (!strcmp(word + 1, "once") && arg && *arg)
      strncpy(opt.once, arg, sizeof(opt.once) - 1);
    else if (!strcmp(word + 1, "out") && arg && *arg)
      strncpy(opt.out, arg, sizeof(opt.out) - 1);
    else if (!strcmp(word + 1, "log") && arg && *arg)
      strncpy(opt.log, arg, sizeof(opt.log) - 1);
    else if (!strcmp(word + 1, "sim") &&
             (!arg || !stricmp(arg, "old") || !stricmp(arg, "ends") ||
              !stricmp(arg, "place"))) {
      opt.sim = opt.io.sim = 1;
      opt.old = arg && !stricmp(arg, "old");
      opt.sim_play = !arg                     ? 0
                     : !stricmp(arg, "ends")  ? SIM_ENDS
                     : !stricmp(arg, "place") ? SIM_PLACE
                                              : 0;
    } else if (!strcmp(word + 1, "novxd"))
      opt.io.novxd = 1;
    else if (!strcmp(word + 1, "base") && arg)
      opt.io.audio_base = (u16)strtoul(arg, 0, 16);
    else if (!strcmp(word + 1, "cfg") && arg)
      opt.io.config_base = (u16)strtoul(arg, 0, 16);
    else
      return -1;
  }
}

// the StartUp batch gone, whatever the run does: as the run starts, so
// that a run that doesn't end doesn't come again at the next start of
// Windows, and at its end if it's still there. A file gone already (the
// batch deletes itself) is no failure; once_note says what became of it
static void once_done(void) {
  char path[144];

  if (!opt.once[0])
    return;
  full_path(opt.once, path, sizeof(path));
  if (access(path, 0)) {
    if (!once_note[0])
      _bprintf(once_note, sizeof(once_note), "%.140s: gone already", path);
    return;
  }
  if (remove(path)) {
    _bprintf(once_note, sizeof(once_note),
             "%.140s couldn't be deleted (errno %d)", path, errno);
    log_line(once_note);
  } else {
    _bprintf(once_note, sizeof(once_note), "%.140s: deleted", path);
  }
}

// --- the whole run, from Windows
// ------------------------------------------------

// the program WinExec started at h ended; 0, or -1 after ms
static int wait_end(UINT h, DWORD ms) {
  DWORD t0 = timeGetTime();

  while (GetModuleUsage((HINSTANCE)h)) {
    if (timeGetTime() - t0 > ms)
      return -1;
    pump();
    Yield();
  }
  return 0;
}

// essinst stages the rebuilt drivers of esswchk's folder, then Windows
// ends for ESSCHECK.BAT /W in DOS, which leaves the StartUp batch that
// runs esswchk /auto /R; Windows comes back by itself after it, with the
// drivers in place. /sim logs the two steps only. 1 if not started, 2 if
// Windows didn't end
static int whole_run(void) {
  char dir[144], bat[160], cmd[200], tail[200];
  const char *shell = getenv("COMSPEC");
  unsigned n;
  UINT h;

  full_path("", dir, sizeof(dir));
  n = strlen(dir);
  if (n && dir[n - 1] == '\\')
    dir[n - 1] = 0;
  if (opt.ask &&
      MessageBox(0,
                 "All the checks, about 25 minutes and five times a song's "
                 "length with a .MID file in this folder: the drivers in "
                 "this folder are installed, and Windows ends for the checks "
                 "in DOS and comes back for its own. Start the recorder on "
                 "the line out first.",
                 TITLE, MB_OKCANCEL | MB_ICONINFORMATION) != IDOK) {
    log_line("The whole run: not started");
    return 1;
  }
  _bprintf(bat, sizeof(bat), "%.140s\\ESSCHECK.BAT", dir);
  if (access(bat, 0)) {
    _bprintf(line, sizeof(line), "The whole run needs %.140s", bat);
    log_line(line);
    if (opt.ask)
      MessageBox(0, line, TITLE, MB_OK | MB_ICONSTOP);
    return 2;
  }
  _bprintf(cmd, sizeof(cmd), "%.140s\\ESSINST.EXE /y /norestart", dir);
  _bprintf(line, sizeof(line), "The whole run: %s", cmd);
  log_line(line);
  if (!opt.sim) {
    h = WinExec(cmd, SW_SHOWMINNOACTIVE);
    if (h < 32)
      log_line("essinst didn't start: the drivers stay as they are");
    else if (wait_end(h, 120000UL))
      log_line("essinst didn't end in 2 minutes");
  }
  if (!shell || !*shell)
    shell = "C:\\COMMAND.COM";
  _bprintf(tail, sizeof(tail), "/C %.60s /W %.60s", bat, dir);
  _bprintf(line, sizeof(line), "The whole run: Windows ends for %.80s %s",
           shell, tail);
  log_line(line);
  if (opt.sim)
    return 0;
  ExitWindowsExec(shell, tail);
  // still here: a program refused to end
  _bprintf(line, sizeof(line),
           "Windows didn't end: restart in MS-DOS mode and run %.140s", bat);
  log_line(line);
  if (opt.ask)
    MessageBox(0, line, TITLE, MB_OK | MB_ICONSTOP);
  return 2;
}

int PASCAL WinMain(HINSTANCE hinst, HINSTANCE prev, LPSTR cmdline, int show_) {
  char text[200];
  DLGPROC proc;
  MSG msg;
  int q, code, err;

  inst = hinst;
  (void)prev;
  // a disk's error comes back to the call, with no box (SB16BOX.TXT is the
  // DOS box's while sb16test writes it)
  SetErrorMode(SEM_FAILCRITICALERRORS | SEM_NOOPENFILEERRORBOX);
  for (q = 64; !SetMessageQueue(q) && q > 8; q /= 2)
    ;
  if (parse(cmdline) < 0) {
    log_line("A bad command line; the options are /go, /auto, /R, /once=, "
             "/out=, /log=, /nobox, /midi=, /nomidi, /q, /sim, /sim=old, "
             "/sim=ends, /sim=place, /base=, /cfg=, /novxd");
    if (!opt.quiet && !opt.autorun)
      MessageBox(0, usage, TITLE, MB_OK | MB_ICONINFORMATION);
    once_done();
    return 3;
  }
  if (opt.go)
    return whole_run();
  err = winio_init(&opt.io);
  proc = (DLGPROC)MakeProcInstance((FARPROC)wchk_proc, inst);
  dlg = CreateDialog(inst, "ESSWCHK", 0, proc);
  if (dlg)
    ShowWindow(dlg, show_);
  else
    log_line("No window: CreateDialog failed; the checks go on");
  if (report_open()) {
    log_line("The report's file can't be made");
    if (dlg)
      DestroyWindow(dlg);
    FreeProcInstance((FARPROC)proc);
    once_done();
    return 2;
  }
  // the StartUp batch goes before anything else can stop the run
  once_done();
  if (err < 0 && !opt.sim)
    log_line("No ES1869 answers: the checks of the devices go on");
  // the devices' sessions before esswchk opens any, such as a player's
  read_before();
  _bprintf(text, sizeof(text), "esswchk %s started:%s%s%s", VERSION,
           opt.autorun ? " /auto" : "", opt.record ? " /R" : "", sim_option());
  log_line(text);
  run_all();
  code = report_close() ? 2 : stop_now ? 1 : counts[WCHK_FAIL] ? 4 : 0;
  _bprintf(text, sizeof(text),
           "esswchk %s: pass=%u fail=%u known=%u info=%u skip=%u, exit %d",
           stop_now ? "stopped" : "done", counts[0], counts[1], counts[2],
           counts[3], counts[4], code);
  log_line(text);
  once_done();
  if (dlg) {
    show(IDC_CHECK, stop_now ? "Stopped." : "Done.");
    show(IDC_STEP, rep_path);
    if (opt.quiet)
      DestroyWindow(dlg);
    else
      EnableWindow(GetDlgItem(dlg, IDC_STOP), FALSE);
  }
  if (!opt.quiet)
    while (dlg && GetMessage(&msg, 0, 0, 0))
      if (!IsDialogMessage(dlg, &msg)) {
        TranslateMessage(&msg);
        DispatchMessage(&msg);
      }
  FreeProcInstance((FARPROC)proc);
  return code;
}
