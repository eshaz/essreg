/*
 * The 3-D panel's controls, drawn in the panel's pixels: cards, section
 * heads, sliders, buttons, switches, a check box, 7-segment readouts,
 * lights, meters, the graph's pane, the signal-flow diagram and the help's
 * bubble.
 *
 * Notes:
 *
 * Each function draws its control whole, clipped to the band, from its
 * arguments alone, so that any band gives the same pixels. The state (W_*)
 * says how it looks: under the pointer, pressed, focused, grayed or on.
 *
 * The controls are a desktop computer's of the time: putty plastics,
 * bevels a pixel wide, a dark rim, light from the top left, and the
 * section's accent only on what is lit.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef WIDGET_H
#define WIDGET_H

#include "font.h"
#include "gfx.h"
#include "theme.h"

#define W_HOVER 1  // under the pointer
#define W_PRESS 2  // held down
#define W_FOCUS 4  // has the keyboard
#define W_DIM 8    // grayed: it does nothing as things are
#define W_ON 16    // lit or set
#define W_PRINT 32 // on a printed face: text keeps a margin of the face

#define W_LCD_CELLS 4 // a readout's digits
#define W_LCD_H 14    // and its height
#define W_SLIDER_H 16 // a slider's height: its cap is 8 by 12

// the colors of section sect, gray with W_DIM, and gray for TS_COUNT
struct theme_sect w_colors(int sect, int st);

// a raised (lt light, rb dark) or sunken bevel a pixel wide in x, y, w, h
void w_bevel(struct gfx *g, s16 x, s16 y, s16 w, s16 h, u8 lt, u8 rb);

// a card: its outline, the grained face, printed when printed, and its
// bevel
void w_card(struct gfx *g, s16 x, s16 y, s16 w, s16 h, int printed);

// a section's head at x, y: the marker of its accent and its name, 7
// pixels high; the x after the name
s16 w_head(struct gfx *g, s16 x, s16 y, int sect, const char *name, int st);

// text in font f at x, y with a margin of the face a pixel wide around it,
// so that it reads on a printed face; the x after it
s16 w_text(struct gfx *g, const struct font *f, s16 x, s16 y, const char *s,
           u8 c);

// a horizontal slider in x, y, w, W_SLIDER_H at v of 0 to vmax, vmax at
// its right
void w_slider(struct gfx *g, s16 x, s16 y, s16 w, s16 v, s16 vmax, int sect,
              int st);

// the value of a slider in x, w with the pointer at px
s16 w_slider_value(s16 x, s16 w, s16 px, s16 vmax);

// a push button that stays down when on (W_ON), with its light and ON or
// OFF
void w_toggle(struct gfx *g, s16 x, s16 y, s16 w, s16 h, int sect, int st);

// a push button
void w_button(struct gfx *g, s16 x, s16 y, s16 w, s16 h, const char *text,
              int st);

// the square power button around cx, cy, 2 r + 1 across, on with W_ON
void w_power(struct gfx *g, s16 cx, s16 cy, s16 r, int st);

// a light around cx, cy, 5 pixels across, of color lit or dark
void w_led(struct gfx *g, s16 cx, s16 cy, u8 lit, u8 dark, int on);

// a readout W_LCD_H high: text's number in as many 7-segment cells as w
// holds, up to W_LCD_CELLS, a point or a colon after a cell as text has it
// ("1:10"), and what comes before the number over its unit in the tiny font
// at the right
void w_lcd(struct gfx *g, s16 x, s16 y, s16 w, const char *text, int st);

// the narrowest w that shows text whole in w_lcd, or 0 if a character of it
// can't be shown
s16 w_lcd_width(const char *text);

// a bar of segments in a readout's glass, v of vmax lit from the left
void w_meter(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 v, s16 vmax,
             int sect, int st);

// the keyboard's focus ring around x, y, w, h
void w_focus(struct gfx *g, s16 x, s16 y, s16 w, s16 h);

// a graph's pane: the sunken frame and the ground
void w_pane(struct gfx *g, s16 x, s16 y, s16 w, s16 h);

// a level meter of segments in a readout's glass, x, y, w, h: lit from
// the left up to vu, its scale running from S3DS_FLOOR to S3DS_TOP (0.1
// dB), orange past S3DS_WARN, and the segment of peak bright
void w_vu(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 vu, s16 peak, int sect,
          int st);

// the segment of a level meter w wide that level v lights up to, or -1:
// what w_vu draws, for a back end that draws only what changed
s16 w_vu_seg(s16 v, s16 w);

// how far a correlation's bar w wide lights from its middle for c, in
// segments, negative to the left
s16 w_corr_reach(s16 c, s16 w);

// a correlation's bar of segments in a readout's glass: lit from its middle
// toward c, of -100 to 100, orange under 0
void w_corr(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 c, int sect, int st);

// a goniometer in x, y, w, h: its pane with the axes of left and right,
// mid and side, the phosphor of S3DS_SIDE by S3DS_SIDE bytes in its middle,
// its gain in dB at the lower right, MMX at the lower left when mmx, and
// note across it, if any
void w_scope(struct gfx *g, s16 x, s16 y, s16 w, s16 h, const u8 ESS_FAR *phos,
             s16 gain, int mmx, const char *note, int st);

#define W_FLOW_H 40 // the signal-flow diagram's height

// the parts of the signal-flow diagram that have help of their own, in the
// order the signal meets them
enum {
  WF_IN,       // the matrix that makes the mid and the side
  WF_MONITOR,  // what the band-pass takes, the side or the mid
  WF_SIDE,     // the side's own way to the sum
  WF_BANDPASS, // the band-pass
  WF_LEVEL,    // the gain that LEVEL sets
  WF_LIMIT,    // the loop that moves the gain
  WF_SUM,      // the side and its band-passed copy added
  WF_OUT,      // the matrix that makes left and right again
  WF_ADC,      // the converter that samples the output for the limit
  WF_PARTS
};

// the signal flow through the effect, as reg sets it, in x, y, w,
// W_FLOW_H, with the blocks of section hot and the part lit (-1 for none)
void w_flow(struct gfx *g, s16 x, s16 y, s16 w, const u8 *reg, int hot,
            int part);

// the part of the diagram at x, y from its top left, or -1
int w_flow_part(s16 x, s16 y);

// where part is in the diagram, from its top left
void w_flow_box(int part, s16 *x, s16 *y, s16 *w, s16 *h);

// a check box of the time, 11 by 11 at x, y: ticked with W_ON, and gray
// while pressed
void w_check(struct gfx *g, s16 x, s16 y, int st);

// the help's bubble in x, y, w, h, its tail pointing at tx, ty: the title
// after a marker of sect's accent, and the text, wrapped
void w_bubble(struct gfx *g, s16 x, s16 y, s16 w, s16 h, s16 tx, s16 ty,
              int sect, const char *title, const char *text);

// the bubble's height for text wrapped in w
s16 w_bubble_height(s16 w, const char *text);

#endif /* WIDGET_H */
