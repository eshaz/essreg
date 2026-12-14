/*
 * ess3d's panel on Windows: the 3-D panel of src/ui in a popup window,
 * which the tray opens from its icon (see ess3dpw.c).
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef ESS3DPW_H
#define ESS3DPW_H

#include <windows.h>

#include "ess3d.h"

#define PW_CLASS "Ess3dPanel"

// the panel's window, hidden and owned by owner so that it gets no taskbar
// button; 0 when there was no memory for it
HWND pw_create(HINSTANCE inst, HWND owner);

// draws it whole into the memory it keeps, so that opening it only copies
// that to the screen; an open does it too if it wasn't done
void pw_prepare(void);

// shows it with its bottom right corner at x, y on the screen, kept on the
// screen, and hides it
void pw_show(int x, int y);
void pw_hide(void);

// the setting as the chip returned it, or err, a negative ESSHW_E* code
void pw_set(const struct ess3d_state *s, int err);

// a message in the status strip, "" for the panel's own text
void pw_status(const char *text);

// the 3-D setting that AUTO changed when a tray ended by force, which
// ESS3DA.RST keeps, put back on the chip unless Windows restarted since;
// after winio_init, and only while no tray runs
void pw_put_back(void);

// AUTO stopped and the user's setting back on the chip, as Windows ends
void pw_end(void);

// AUTO's ceiling, LEVEL while it steers, set to level (0 to 63) if set:
// 100h | the ceiling while AUTO steers, else 0 (TRAY_AUTO's answer)
int pw_auto_level(int set, int level);

// the panel with the setting s, the live gain where it can be read and
// status in its strip ("" for its own), drawn to an 8-bit BMP file: 0, or
// -1 when the file couldn't be written
int pw_shot(const char *path, const struct ess3d_state *s, const char *status);

// called after the panel wrote the chip, with what ess3d_run returned and
// the setting the chip returned; quiet for AUTO's own writes, which need
// no line in the log
extern void (*pw_changed)(int err, const struct ess3d_state *s, int quiet);

// called when the panel hides itself, from Esc
extern void (*pw_hidden)(void);

// called with a problem to log, such as TIPS not kept in ESS3D.INI
extern void (*pw_log)(const char *text);

// called for the manual at a topic, from F1 over a part's help: its number
// in ESS3D.HLP (LAY_TOPIC_CTL or LAY_TOPIC_BLOCK in src/ui/layout.h)
extern void (*pw_manual)(int topic);

#endif /* ESS3DPW_H */
