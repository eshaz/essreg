/*
 * The 3-D panel's graph: what the registers do, from the effect's model.
 * FREQ shows S>S and M>S against frequency, LIMIT the levels of the S out
 * that the limit acts at against the program's level, and TIME the S out
 * over a step of the program, the limit's gain falling and rising.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef GRAPH_H
#define GRAPH_H

#include "gfx.h"
#include "s3dmodel.h"

enum { GR_FREQ, GR_LIMIT, GR_TIME, GR_VIEWS };

#define GR_LIMIT_N 25   // program levels 2.5 dB apart from -60 dBFS
#define GR_STEP_N 80    // the time graph's steps
#define GR_STEP_MS 50   // and their length
#define GR_STEP_T1 1000 // when the S steps down, in ms

#define GR_HAVE_PEAK 1
#define GR_HAVE_FREQ 2
#define GR_HAVE_LIMIT 4
#define GR_HAVE_TIME 8

// what the graph shows of reg, in 8ths of a dB, worked out as views need it
#define GR_PARTS 4 // the parts of the model, GR_HAVE_* by bit

struct gr_data {
  u8 reg[S3DM_REGS];              // the registers the graphs show
  u8 at[GR_PARTS][S3DM_REGS];     // each part's, when it was worked out
  u8 have;                        // GR_HAVE_*
  s16 freq_held8;                 // the held gain the curves were made at
  s16 ss8[S3DM_N], ms8[S3DM_N];   // S>S and M>S at the gain the limit holds
  s16 ssf8[S3DM_N], msf8[S3DM_N]; // and at the full gain
  s16 rise8[GR_LIMIT_N];          // the level the gain rises under
  s16 fall8[GR_LIMIT_N];          // and falls over, against the M
  s16 step8[GR_STEP_N];           // the S out against the M
  s16 held8;                      // the gain the limit holds at the step
  u16 peak_hz;                    // the band-pass's peak
  s16 peak8, peak_us;             // its gain, and S>S's delay there
};

// forgets what d holds
void gr_reset(struct gr_data *d);

// works out what view needs of reg, and the peak, where d's is out of
// date: each part only when a register it depends on changed (the peak on
// 50h and 52h, the curves on those and with the limit on the gain it holds,
// the limit's levels on 54h, 56h and 5Ah, the step on all); the GR_HAVE_*
// of the parts it worked out, 0 when none
int gr_need(struct gr_data *d, const u8 *reg, int view);

// the graph of view in its pane at x, y, w, h, gray with W_DIM
void gr_draw(struct gfx *g, s16 x, s16 y, s16 w, s16 h, int view,
             const struct gr_data *d, int st);

#endif /* GRAPH_H */
