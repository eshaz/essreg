/*
 * The 3-D panel's input: what a back end hands panel_event(), in the
 * panel's pixels and milliseconds, whatever the system it runs on.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef UIEVT_H
#define UIEVT_H

#include "esstypes.h"

enum {
  UI_MOVE,  // the pointer is at x, y
  UI_DOWN,  // the button went down at x, y
  UI_UP,    // and up at x, y
  UI_WHEEL, // the wheel turned delta at x, y, away from the user > 0
  UI_KEY,   // a key went down: key, with mods
  UI_CHAR,  // a character was typed: ch
  UI_LEAVE, // the pointer left the panel
  UI_TICK   // ms milliseconds went by
};

// keys
enum {
  UI_K_NONE,
  UI_K_LEFT,
  UI_K_RIGHT,
  UI_K_UP,
  UI_K_DOWN,
  UI_K_PGUP,
  UI_K_PGDN,
  UI_K_HOME,
  UI_K_END,
  UI_K_TAB,
  UI_K_ENTER,
  UI_K_SPACE,
  UI_K_ESC,
  UI_K_F1
};

#define UI_M_SHIFT 1
#define UI_M_CTRL 2

#define UI_NOTCH 120 // a wheel's notch in delta, as Windows counts it

struct uievt {
  u8 type; // UI_*
  u8 key;  // UI_K_*
  u8 mods; // UI_M_*
  char ch;
  s16 x, y;
  s16 delta; // the wheel's turn in UI_NOTCH parts of a notch
  u16 ms;
};

#endif /* UIEVT_H */
