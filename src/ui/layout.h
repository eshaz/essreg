/*
 * Where the 3-D panel's parts go, 240 by 480 pixels: the cards of its
 * sections in the order the signal flows through the effect, the output's
 * last, and the
 * controls, each with the field it sets, its readout, its name, its help
 * and its place in the keyboard's grid, and the help of each block of the
 * signal-flow diagram.
 *
 * Notes:
 *
 * The controls sit in rows, and the cells of a row in columns, as they
 * look: the arrow keys go up and down the rows, and left and right along
 * a row, where a slider, alone in its row, takes them as steps.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef LAYOUT_H
#define LAYOUT_H

#include "esstypes.h"

#define LAY_W 240
#define LAY_H 480
#define LAY_FOOT_Y 463 // the status strip

// the controls' kinds
enum {
  LK_BUTTON, // a push button
  LK_POWER,  // the power button
  LK_TOGGLE, // a button that stays down while on
  LK_SLIDER, // a slider, with its readout beside it
  LK_LCD,    // a readout in 7-segment cells
  LK_GRAPH,  // a graph of the model
  LK_FLOW,   // the signal-flow diagram
  LK_METER,  // the limit's light and reduction
  LK_CHECK,  // a check box
  LK_SCOPE,  // the output's goniometer
  LK_VU,     // the output's meters, left and right
  LK_CORR    // the output's correlation
};

// the controls
enum {
  L_FLOW,
  L_EFFECT,
  L_MONITOR,
  L_GR_FREQ, // the graph against frequency
  L_PEAK,
  L_GAIN,
  L_DELAY,
  L_LEVEL,
  L_LIMIT,
  L_REDUCTION,
  L_GR_LIMIT, // the limit's levels against the mid
  L_GR_TIME,  // the limit over time
  L_FALL_LEVEL,
  L_RISE_LEVEL,
  L_FIXED_LEVEL,
  L_FALL_RATE,
  L_RISE_RATE,
  L_DEFAULTS,
  L_TIPS,       // the help's bubbles on or off
  L_STREAM,     // the output read from the chip, on or off
  L_SCOPE,      // its goniometer
  L_VU,         // its meters
  L_CORR,       // its correlation
  L_OUT_PEAK,   // its held peak
  L_WIDTH,      // the side's level against the mid's
  L_AUTO,       // the automatic control, on or off
  L_AUTO_STATE, // what it does
  L_TARGET,     // the width it steers toward
  L_COUNT
};

#define LAY_ROWS 11 // the keyboard's grid

struct lay_card {
  s16 x, y, w, h;
};

struct lay_ctl {
  u8 kind;             // LK_*
  u8 sect;             // TS_*
  u8 reg, shift, bits; // the field it sets: S3DM_R*, its low bit and width
  s8 text;             // its readout, S3DM_T_*, or -1
  s8 row, col;         // its place in the keyboard's grid, or -1
  s16 x, y, w, h;      // its cell: what takes the pointer, in the focus ring
  s16 ax, ay, aw, ah;  // the part in it that acts: a slider's track, a button
  s16 lx, lw;          // its readout's x and width, in the cell's row
  const char *label;   // its name, or a button's text
  const char *help;    // what it does, for the help's bubble
};

// the help of a block of the signal-flow diagram
struct lay_tip {
  u8 sect;           // TS_*
  const char *label; // its name
  const char *help;  // what it does
};

#define LAY_CARDS 6

// the topics of the help file (tools/ess3dman.py): control i's is
// RISE RATE's ratio, a readout of its own in RISE RATE's row, between the
// rise's speed and the slider
#define LAY_RATIO_X 121
#define LAY_RATIO_W 29

// LAY_TOPIC_CTL + i, and block i's of the diagram LAY_TOPIC_BLOCK + i
#define LAY_TOPIC_CTL 100
#define LAY_TOPIC_BLOCK 200

extern const struct lay_card lay_cards[LAY_CARDS];
// tools/uitips.py puts the controls' help and the blocks' into the manual,
// docs/ESS3D.md, and tools/ess3dman.py into its help file and man page
extern const struct lay_ctl lay_ctls[L_COUNT];
// the help of each block of the diagram, WF_* in widget.h
extern const struct lay_tip lay_flow_tips[];

// the controls in the keyboard's order for Tab, ending with -1
extern const s8 lay_tabs[];

// the control whose cell holds x, y, or -1
int lay_hit(s16 x, s16 y);

// 1 if x, y is in control i's part that acts
int lay_in_part(int i, s16 x, s16 y);

// where the arrow key (UI_K_UP, _DOWN, _LEFT or _RIGHT) goes from control
// i: the control in the grid next to it that way, or i at an edge
int lay_next(int i, int key);

#endif /* LAYOUT_H */
