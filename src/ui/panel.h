/*
 * The 3-D panel: its state, its drawing and its answers to input, whatever
 * the system it runs on. A back end hands it the Spatializer's registers,
 * the effect's live gain and the input, draws what it says is dirty, and
 * writes the registers it says changed to the chip.
 *
 * Notes:
 *
 * An input that sets a register answers PANEL_REGS at once, and
 * panel_changed() says which registers to write: the panel keeps no timer
 * and defers nothing. The answer also has PANEL_REDRAW, with only the
 * control's row dirty, and PANEL_MODEL, since the graphs and the peak's
 * readouts now show the registers before the change. A back end calls
 * panel_model() once no more input waits, which works the model out and
 * makes dirty what shows the parts that changed, so that the graphs follow
 * a drag or the wheel, and a slow machine leaves out steps of the graphs
 * rather than of the input. Drawing a graph or the peak's readouts works
 * the model out too, and makes dirty the rest of what shows those parts,
 * so keep calling panel_dirty() after a draw until it says 0.
 *
 * The live gain is mixer register 5Eh, which the chip counts in steps of
 * 0.1875 dB up to 4 times 52h, its full gain. The limit moves it down and
 * up, and a reset starts it from 0. A back end reads it every 100 ms or so
 * and hands it over with panel_set_live().
 *
 * The wheel moves the slider under the pointer one step a notch, adding up
 * parts of a notch from a smooth wheel until they make a step.
 *
 * The help of the part under the pointer shows once the pointer rests on
 * it, while TIPS is ticked, and with F1 for the focused control either
 * way. Each block of the signal-flow diagram has help of its own. F1 while
 * a part's help shows hides it and answers PANEL_MANUAL, for the manual's
 * topic of that part, which a back end opens where it can (WinHelp in
 * Windows). TIPS is the user's, not the chip's: the back end sets it with
 * panel_set_tips() and keeps it when an input answers PANEL_PREFS.
 *
 * (c) 2026 Ethan Halsall
 * <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef PANEL_H
#define PANEL_H

#include "gfx.h"
#include "graph.h"
#include "layout.h"
#include "s3dauto.h"
#include "s3dstrm.h"
#include "uievt.h"

#define PANEL_REDRAW 1  // part of its look changed: panel_dirty() says where
#define PANEL_REGS 2    // registers changed: panel_changed() says which
#define PANEL_HIDE 4    // the user asked to hide it
#define PANEL_MODEL 8   // the graph is out of date: call panel_model()
#define PANEL_PREFS 16  // TIPS changed: keep panel_tips()
#define PANEL_MANUAL 32 // F1 again: open the manual at panel_topic()
#define PANEL_STREAM 64 // STREAM changed: read the output, or stop
#define PANEL_AUTO 128  // AUTO changed: read the output for it, or stop

#define PANEL_HELP_MS 700 // how long the pointer rests before the help
#define PANEL_DIRTY 6     // the rectangles it keeps to draw again

struct panel {
  u8 reg[S3DM_REGS];         // the registers it shows and sets, 50h to 5Ah
  u8 chip;                   // 1 when they come from a chip
  u8 live, have_live;        // the effect's live gain (5Eh), once known
  u8 help;                   // 1 while the help of hover shows
  u8 tips;                   // 1 while the help shows when the pointer rests
  u8 keys;                   // 1 once the keyboard moved the focus
  u8 drag;                   // 1 while the pressed slider follows the pointer
  u8 changed;                // the registers set: bit S3DM_R* for each
  s8 hover, press, focus;    // controls, L_*, or -1
  s8 part;                   // the diagram's block under the pointer, WF_*
  s8 wheel_ctl;              // the control the wheel's remainder belongs to
  s16 wheel;                 // the wheel's turn short of a step, in UI_NOTCH
  u16 rest;                  // how long the pointer rested on hover, in ms
  s16 dirty[PANEL_DIRTY][4]; // what to draw again: x0, y0, x1, y1 each,
                             // or x1 <= x0
  char status[40];           // the status strip's text
  struct gr_data gr;         // what the graph shows
  u8 stream;                 // 1 while the output is read and shown
  struct s3ds out;           // the output's meters
  s16 seen[7];               // what the output's parts showed last
  u32 sim_t;                 // the simulated output's next sample
  u8 auto_want;              // AUTO as the user left it
  s16 target;                // TARGET, 0.1 dB of S over M
  struct s3da au;            // the automatic control (s3dauto.h)
  char auto_shown[16];       // what AUTO's readout showed last
};

// ESS's settings, 50h to 5Ah
extern const u8 panel_defaults[S3DM_REGS];

// a panel with ESS's settings, all of it dirty
void panel_init(struct panel *p);

// shows reg, as read from the chip
void panel_set_regs(struct panel *p, const u8 *reg);

// TIPS, as the user left it, and as it is
void panel_set_tips(struct panel *p, int on);
int panel_tips(const struct panel *p);

// STREAM, as the user left it, and as it is: 1 while the back end is to
// read the output
void panel_set_stream(struct panel *p, int on);
int panel_stream(const struct panel *p);

// a burst of the output as read (s3ds_feed), dt ms after the last one:
// PANEL_REDRAW, with the output's parts dirty, or 0 while STREAM is off
int panel_feed(struct panel *p, const u8 *raw, unsigned n, unsigned dt);

#define PANEL_SIM_N 256 // samples of a simulated burst
#define PANEL_SIM_MS 50 // ms between them

// bursts of a simulated output, PANEL_SIM_MS apart, for a chip without
// one: a chord whose side the effect widens with LEVEL while it is on, as
// panel_feed
int panel_sim(struct panel *p, unsigned bursts);

// AUTO and TARGET as the user left them; AUTO starts with the next
// panel_auto_frame, once the chip's registers are known
void panel_set_auto(struct panel *p, int on, s16 target);

// 1 while AUTO is on, so that the back end reads the output for it, even
// with STREAM off or the panel hidden; and TARGET, 0.1 dB
int panel_auto(const struct panel *p);
s16 panel_target(const struct panel *p);

// a burst of the output for AUTO, as read (n samples, on the processor's
// clock if paced), dt ms after the last, with the chip's registers 50h to
// 5Ah as read back now and its gain counter (5Eh): PANEL_REGS with the
// writes it wants in reg (panel_changed), PANEL_REDRAW when its readout
// changed, or 0 while AUTO is off. A frame that starts AUTO measures
// nothing: the chip has the start's writes only once the back end wrote
// them, and the next frame reads them back.
int panel_auto_frame(struct panel *p, const u8 *raw, unsigned n, int paced,
                     unsigned dt, const u8 *chip, u8 counter);

// AUTO's pooling for a panel that shows (a second) or is hidden (two)
void panel_auto_hidden(struct panel *p, int hidden);

// AUTO stopped as the program ends, the user's setting given back:
// PANEL_REGS when there is something to write; AUTO stays wanted
int panel_auto_stop(struct panel *p);

// the manual's topic of the part whose help showed last: LAY_TOPIC_CTL plus
// its control, or LAY_TOPIC_BLOCK plus the diagram's block
int panel_topic(const struct panel *p);

// the status strip's text, "" for the panel's own: PANEL_REDRAW when it
// changed, with the strip dirty
int panel_set_status(struct panel *p, const char *text);

// shows the live gain, 5Eh as read from the chip: PANEL_REDRAW when it
// changed
int panel_set_live(struct panel *p, u8 v);

// how far the limit holds the gain under 52h's now, in steps of 0.1875 dB:
// 0 while the live gain is unknown or full
int panel_reduction(const struct panel *p);

// 1 while the limit is on and holds the gain down
int panel_active(const struct panel *p);

// draws what of the panel meets g's clip, which may make more of it dirty
// (see the notes)
void panel_draw(struct panel *p, struct gfx *g);

// takes an input: PANEL_* for what came of it
int panel_event(struct panel *p, const struct uievt *e);

// the registers set since the last call, bit S3DM_R* for each, forgotten
int panel_changed(struct panel *p);

// 1 and a rectangle to draw again, forgotten, or 0 when there is none:
// call it until it says 0. It keeps a few apart, so that a change draws only
// the parts that show it, joining those that meet.
int panel_dirty(struct panel *p, s16 *x, s16 *y, s16 *w, s16 *h);

// x, y, w, h to draw again, such as what a display lost
void panel_mark(struct panel *p, s16 x, s16 y, s16 w, s16 h);

// works out the model if it is out of date: PANEL_REDRAW, with what shows
// the parts that changed dirty, when it did, 0 when there was nothing to do
int panel_model(struct panel *p);

// where the help of the control under the pointer shows, if it does, or
// of the diagram's block under it: its bubble, and the point its tail
// meets; 1, or 0 while no help shows
int panel_help_box(const struct panel *p, s16 *x, s16 *y, s16 *w, s16 *h,
                   s16 *tx, s16 *ty);

// slider i's largest value
s16 panel_vmax(int i);

// the value of control i's field, and setting it: PANEL_* as panel_event
s16 panel_value(const struct panel *p, int i);
int panel_set_value(struct panel *p, int i, s16 v);

#endif /* PANEL_H */
