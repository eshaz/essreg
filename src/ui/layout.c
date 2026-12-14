/*
 * Where the 3-D panel's parts go (see layout.h).
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include "layout.h"
#include "s3dmodel.h"
#include "theme.h"
#include "uievt.h"
#include "widget.h"

// clang-format off
const struct lay_card lay_cards[LAY_CARDS] = {
  {2, 2, 236, 44},   // the signal flow
  {2, 48, 236, 22},   // the effect and its monitor
  {2, 72, 236, 76},   // the band-pass's graph and readouts
  {2, 150, 236, 20},  // the level
  {2, 172, 236, 156}, // the limit, its graphs, levels and rates
  {2, 330, 236, 131}  // the output: its goniometer, meters and AUTO
};

const struct lay_ctl lay_ctls[L_COUNT] = {
  {LK_FLOW, TS_COUNT, 0, 0, 0, -1, -1, -1, 5, 4, 230, 40, 5, 4, 230, 40, 0, 0,
   "SIGNAL FLOW",
   "Traces the sound through the effect as it was measured. Left and right "
   "become the mid and the side, a band-passed copy of the side is added "
   "back at a gain that LEVEL sets and the limit moves, and the mid and "
   "the new side become left and right again. Rest the pointer on a block "
   "to learn what it does. The block of the control under the pointer "
   "lights up, and a dim block is out of use, as LIMIT is while the limit "
   "is off. In bypass the whole path dims, and the orange line carries the "
   "sound around it untouched."},
  {LK_POWER, TS_EFFECT, S3DM_R50, 3, 1, -1, 0, 0, 4, 50, 64, 18, 8, 51, 15, 15,
   0, 0, "EFFECT",
   "Switches the 3-D effect on and off (50h bits 3 and 2). Switching it on "
   "resets the effect, which then fades in over about 0.2 s. While it is "
   "off, the sound passes through untouched."},
  {LK_TOGGLE, TS_MONITOR, S3DM_R50, 1, 1, -1, 0, 1, 70, 50, 84, 18, 116, 52,
   34, 14, 0, 0, "MONITOR",
   "Switches the effect monitor (50h bit 1), which feeds the band-pass "
   "with the mid, L+R, and drops the program's own side by 20 to 28 dB, so "
   "that the side out carries the effect's output alone. Listen with it on "
   "to hear what LEVEL, the band-pass and the limit do to the sound, and "
   "tune them. With it off, they act on the program's side again. While it "
   "is on, the limit sees the processed mid, so it holds the gain "
   "differently."},
  {LK_GRAPH, TS_BANDPASS, 0, 0, 0, -1, -1, -1, 5, 74, 230, 56, 5, 74, 230, 56,
   0, 0, "FREQ",
   "Plots what the effect does at each frequency, from a model of the chip "
   "as measured: the side out against the side in (S>S), or against the "
   "mid with MONITOR on (M>S), from 50 Hz to 12.8 kHz, at the gain the "
   "limit holds. The lit area lies between the curve and 0 dB, the level "
   "that came in. With the limit on, the dashed curve shows the FULL gain, "
   "as it would be without the limit. The triangle marks the band-pass's "
   "peak, which PEAK, GAIN and DELAY read out."},
  {LK_LCD, TS_BANDPASS, 0, 0, 0, -1, -1, -1, 5, 132, 75, 14, 5, 132, 75, 14, 5,
   75, "PEAK",
   "Shows the frequency at which the band-pass peaks. The filter itself is "
   "fixed in the chip, and LEVEL sets only how much of it is added."},
  {LK_LCD, TS_BANDPASS, 0, 0, 0, -1, -1, -1, 82, 132, 76, 14, 82, 132, 76, 14,
   82, 76, "GAIN",
   "Shows the side channel's gain at the peak, with LEVEL as set, before "
   "the limit acts."},
  {LK_LCD, TS_BANDPASS, 0, 0, 0, -1, -1, -1, 160, 132, 75, 14, 160, 132, 75,
   14, 160, 75, "DELAY",
   "Shows how late the band-passed side emerges at the peak, its group "
   "delay."},
  {LK_SLIDER, TS_LEVEL, S3DM_R52, 0, 6, S3DM_T_LEVEL, 1, 0, 4, 152, 231, 16,
   121, 152, 113, 16, 66, 52, "LEVEL",
   "Sets how much of the band-passed side is added to the side (52h, the "
   "data sheet's 3-D level), from +16.7 dB at the top down in steps of "
   "0.75 dB on average, as the attenuator's eight sections give them. A "
   "change glides at 258 dB a second, so it hardly clicks."},
  {LK_TOGGLE, TS_LIMIT, S3DM_R50, 0, 1, -1, 2, 0, 4, 174, 70, 16, 38, 175, 34,
   14, 0, 0, "LIMIT",
   "Switches the limit (50h bit 0, ESS's 3D Limit), which holds the side "
   "out under a level set against the mid by lowering the band-passed "
   "side's gain, and raises the gain again when the side drops. ACTIVE "
   "lights while it holds the gain down."},
  {LK_METER, TS_LIMIT, 0, 0, 0, -1, -1, -1, 77, 174, 158, 16, 118, 180, 116, 9,
   0, 0, "REDUCTION",
   "Shows how far the limit holds the gain under LEVEL at this moment, as "
   "the chip reports it (5Eh, in steps of 0.1875 dB), on a lit bar 24 dB "
   "across. ACTIVE lights while it is above 0."},
  {LK_GRAPH, TS_LIMIT, 0, 0, 0, -1, -1, -1, 5, 192, 114, 52, 5, 192, 114, 52,
   0, 0, "LIMIT",
   "Plots the limit's levels from the measured model: the levels of the "
   "side out, against the mid, at which the limit acts, for mid levels "
   "from -60 to 0 dBFS. Above the FALL line the gain falls, below the RISE "
   "line it rises, and in the lit band between them it holds. FIXED LEVEL "
   "lifts both lines where the mid is quiet."},
  {LK_GRAPH, TS_RATES, 0, 0, 0, -1, -1, -1, 121, 192, 114, 52, 121, 192, 114,
   52, 0, 0, "TIME",
   "Plots the limit over time from the measured model: the side out "
   "against the mid over 4 s, when the program's side drops by 12 dB at 1 "
   "s, the dashed line. The lit area is the side out. With the limit on, "
   "the gain first falls (FALL) until the side out is under FALL LEVEL, "
   "and rises again after the drop (RISE), at the rates set below."},
  {LK_SLIDER, TS_LIMIT, S3DM_R56, 0, 8, S3DM_T_FALL_LEVEL, 3, 0, 4, 246, 231,
   16, 121, 246, 113, 16, 66, 52, "FALL LEVEL",
   "The gain falls while the side out is above this level, which is set "
   "against the mid (56h)."},
  {LK_SLIDER, TS_LIMIT, S3DM_R54, 0, 8, S3DM_T_RISE_LEVEL, 4, 0, 4, 262, 231,
   16, 121, 262, 113, 16, 66, 52, "RISE LEVEL",
   "The gain rises while the side out is below this level, which is set "
   "against the mid (54h)."},
  {LK_SLIDER, TS_LIMIT, S3DM_R5A, 0, 8, S3DM_T_FIXED_LEVEL, 5, 0, 4, 278, 231,
   16, 121, 278, 113, 16, 66, 52, "FIXED LEVEL",
   "Adds a fixed level, in dBFS, to both of the limit's levels, so that "
   "quiet passages keep more width (5Ah). At none, the levels follow the "
   "mid alone."},
  {LK_SLIDER, TS_RATES, S3DM_R58, 0, 4, S3DM_T_FALL_RATE, 6, 0, 4, 294, 231, 16,
   121, 294, 113, 16, 66, 52, "FALL RATE",
   "Sets how fast the limit lowers the gain while the side out is over "
   "FALL LEVEL: 258.4 dB a second over n + 1, for n in 58h bits 3 to 0, "
   "fastest at the left. With the limit on, the effect also fades in at "
   "this speed after a reset, and RISE RATE is a ratio of it."},
  {LK_SLIDER, TS_RATES, S3DM_R58, 4, 4, S3DM_T_RISE_RATE, 7, 0, 4, 310, 231, 16,
   153, 310, 81, 16, 66, 52, "RISE RATE",
   "Sets how fast the limit raises the gain again after a fall, once the "
   "side out is under RISE LEVEL, as a ratio of the fall from 1:1 to 1:16: "
   "the chip derives it from the fall's clock, dividing that by 58h bits 7 "
   "to 4 plus 1. Its readouts show the rise in dB a second, which FALL "
   "RATE moves too, and the ratio."},
  {LK_BUTTON, TS_COUNT, 0, 0, 0, -1, 0, 2, 176, 52, 58, 14, 176, 52, 58, 14, 0,
   0, "DEFAULTS",
   "Puts back ESS's settings: LEVEL at the top, MONITOR off, LIMIT off, "
   "and the limit's levels and rates as ESS's drivers set them."},
  {LK_CHECK, TS_COUNT, 0, 0, 0, -1, 10, 0, 194, 465, 40, 13, 196, 466, 11, 11,
   0, 0, "TIPS",
   "Shows what a part of the panel does when the pointer rests on it, as "
   "this bubble does. With TIPS off the help stays hidden, but F1 still "
   "shows it for the part that has the focus, and in Windows F1 again "
   "opens the manual there. ess3d remembers the setting."},
  {LK_TOGGLE, TS_STREAM, 0, 0, 0, -1, 8, 0, 4, 332, 84, 16, 50, 333, 34, 14,
   0, 0, "STREAM",
   "Reads what the processor puts out, as the chip itself sees it: mixer "
   "register 5Eh, with 5Ch bit 5 set, gives left and right after the "
   "effect and the limit, before the master volume, on the effect's own "
   "22 kHz clock. While the panel shows, ess3d reads a burst of them "
   "up to 25 times a second and puts 5Ch back after each, so the sound never "
   "changes. Switch it off to leave the chip alone. ess3d remembers the "
   "setting."},
  {LK_SCOPE, TS_STREAM, 0, 0, 0, -1, -1, -1, 4, 350, 92, 92, 4, 350, 92, 92,
   0, 0, "SCOPE",
   "Draws the output as a goniometer: the mid points up and the side "
   "across, with left on the upper left diagonal and right on the upper "
   "right one. A mono program draws an upright line, a wide one a broad "
   "figure, and a figure lying on its side has its channels opposed in "
   "phase. The trace glows and fades over 0.4 s. Its gain follows the "
   "level, up to 24 dB, shown at the lower right, and MMX at the lower "
   "left says the MMX code draws it."},
  {LK_VU, TS_STREAM, 0, 0, 0, -1, -1, -1, 100, 350, 135, 36, 108, 351, 127, 24,
   0, 0, "LEVELS",
   "Shows left's and right's levels against the processor's own full "
   "scale, where its output clips, so that 0 dB is the end of its room "
   "and the top 6 dB light orange. Each bar is the VU level, an average "
   "over 0.3 s, and its bright mark the peak, which holds for 1.5 s and "
   "then falls at 20 dB a second. The effect raises the side, so a channel "
   "can come nearer the clip than the input alone would bring it."},
  {LK_CORR, TS_STREAM, 0, 0, 0, -1, -1, -1, 100, 391, 135, 21, 122, 391, 113,
   11, 0, 0, "CORR",
   "Shows the correlation of left and right: +1 for mono, 0 for unrelated "
   "channels and -1 for channels opposed in phase. The effect lowers it as "
   "it widens the side, and a reading under 0 warns that a mono listener "
   "loses part of the program."},
  {LK_LCD, TS_STREAM, 0, 0, 0, -1, -1, -1, 100, 414, 66, 14, 100, 414, 66, 14,
   100, 66, "OUT PEAK",
   "Shows the louder channel's held peak, in dB against the processor's "
   "own full scale, where its output clips."},
  {LK_LCD, TS_STREAM, 0, 0, 0, -1, -1, -1, 169, 414, 66, 14, 169, 414, 66, 14,
   169, 66, "WIDTH",
   "Shows the side's level against the mid's, in dB: far under 0 for "
   "mono, near 0 for unrelated channels, and over 0 where the side "
   "outweighs the mid. LEVEL and the limit move it."},
  {LK_TOGGLE, TS_STREAM, 0, 0, 0, -1, 8, 1, 100, 332, 68, 16, 134, 333, 34,
   14, 0, 0, "AUTO",
   "Steers LEVEL by itself, as the Spatializer's own AutoSpace does: ess3d "
   "measures the output's side against its mid from 689 Hz to 2.8 kHz "
   "over the last second and moves the effect toward TARGET, under the "
   "LEVEL you set, which becomes its ceiling. It narrows quickly and "
   "widens slowly, holds within 1 dB of the target, takes the effect away "
   "from mono program, rests in silence, backs off near the clip, and "
   "switches the limit on a few dB over the target for sudden peaks. It "
   "runs as long as ess3d does, shown or not. Off, LEVEL and the limit "
   "come back as they were."},
  {LK_LCD, TS_STREAM, 0, 0, 0, -1, -1, -1, 172, 333, 63, 14, 172, 333, 63, 14,
   172, 63, "STATE",
   "Shows what AUTO does: STEER while it moves the effect, HOLD within 1 "
   "dB of the target or where LEVEL can go no further, GATE while mono "
   "program has the effect taken away, "
   "CLIP while it backs off from the clip, LOUD when the mid itself nears "
   "the clip and the input wants turning down, LIMIT while the chip's "
   "limit holds the gain, QUIET in silence, WAIT for a second after a "
   "change, PAUSED while the effect is off or the monitor on, and NO PACE "
   "when the driver can't read the output on the processor's clock."},
  {LK_SLIDER, TS_STREAM, 0, 0, 0, -1, 9, 0, 4, 445, 231, 16, 121, 445, 113, 16,
   66, 52, "TARGET",
   "Sets the width AUTO steers toward, from -12 to +12 dB in steps of 1 "
   "dB: the side's level against the mid's from 689 Hz to 2.8 kHz, where "
   "the effect works. At 0 dB, the default, side and mid come out alike "
   "there, the round figure that the patent's AutoSpace aims for; lower "
   "keeps the sound nearer the speakers, higher spreads it. WIDTH reads "
   "the whole band, which mono bass pulls lower. The limit follows TARGET, "
   "a few dB over it."}};

const struct lay_tip lay_flow_tips[WF_PARTS] = {
  {TS_COUNT, "M/S MATRIX",
   "Forms the mid and the side from left and right: M = (L + R) / 2, what "
   "the two speakers share, and S = (L - R) / 2, how they differ. Each "
   "takes both inputs, and the minus marks the one subtracted. Only the "
   "side is processed, and the mid goes on to the L/R matrix untouched. The "
   "right input comes in 0.35 dB louder than the left, which gives even "
   "mono a little side, 34 dB under the mid."},
  {TS_MONITOR, "MONITOR",
   "Chooses what the band-pass takes, as MONITOR sets it (50h bit 1): the "
   "side, or the mid with MONITOR on. The input not taken is dotted. With "
   "the mid, the side out is 0.14 M - 0.74 g B(M), the effect's output "
   "alone, to listen to while setting the effect up, and the mid out is "
   "0.86 M - 0.27 g B(M), changed by up to 1.3 dB, and by up to 5.7 dB "
   "near 500 Hz with the limit on. The limit then sees the processed mid "
   "and acts differently."},
  {TS_MONITOR, "SIDE",
   "Carries the program's own side to the sum, which keeps the stereo of "
   "the recording as it came. MONITOR cuts it, and it shows dotted. The "
   "program's side then falls away, all but the little mid that the louder "
   "right input makes of it, which the band-pass boosts to 20 to 28 dB "
   "under the side near its peak."},
  {TS_BANDPASS, "BAND-PASS",
   "This filter is fixed in the chip and continuous. Its two real poles lie "
   "at 333 and 600 Hz, as a fit of every measurement of the Armada's card "
   "found them, so it peaks at 447 Hz and passes little bass or treble. Its "
   "phase, 0.35 ms of delay at the peak, and a lag of 5 us are all the "
   "delay the effect has: there is no delay line. It is the high-pass of "
   "Desper's patent with a second pole, and FREQ, PEAK and DELAY show it."},
  {TS_LEVEL, "LEVEL",
   "This is the gain of the band-passed copy, an attenuator of eight "
   "sections that a counter's bits switch, 0.1875 dB a step on average, "
   "which the chip reads back at 5Eh. Without the limit, the counter goes "
   "to 4 times LEVEL (52h), the copy +16.7 dB at its peak at the top, at "
   "1378 steps a second on the effect's 22049.5 Hz clock, so a change "
   "glides at 258 dB a second. The limit below moves it down and up."},
  {TS_LIMIT, "LIMIT",
   "This loop moves the gain while the limit is on (50h bit 0). It compares "
   "the side out with the mid as the A/D samples them, both through "
   "high-passes near 420 and 460 Hz with envelopes of a few ms, so that "
   "voices drive it and bass hardly does. Above FALL LEVEL it lowers the "
   "gain at FALL RATE, below RISE LEVEL it raises it at RISE RATE, and in "
   "between it holds. While the limit is off, the loop is dim, and the "
   "gain stays at LEVEL."},
  {TS_COUNT, "SUM",
   "Adds the band-passed copy to the side: S out = S + g B(S), with g the "
   "gain and B the band-pass, which follows the measured response within "
   "0.4 dB from 20 Hz to 16 kHz. With MONITOR on, the processed mid is all "
   "that remains. Near full scale the output clips softly, its negative "
   "swing first."},
  {TS_COUNT, "L/R MATRIX",
   "Forms left and right again from the mid and the side out: L = M + S "
   "out and R = M - S out. Each output takes both, so what the speakers "
   "share keeps its place, within 0.05 dB, and only the difference between "
   "them grows."},
  {TS_STREAM, "A/D",
   "Samples the effect's output, left and right, 22049.5 times a second on "
   "the effect's own clock. The limit compares the side out with the mid "
   "that it forms from these samples, which is why it is drawn on them, "
   "and 5Eh reads the same samples for STREAM while 5Ch bit 5 is set, each "
   "word as the converter has it at that moment. 5Ch bit 6 holds them, and "
   "the limit's input with them."}};
// clang-format on

const s8 lay_tabs[] = {
    L_EFFECT,     L_MONITOR,    L_DEFAULTS,    L_LEVEL,     L_LIMIT,
    L_FALL_LEVEL, L_RISE_LEVEL, L_FIXED_LEVEL, L_FALL_RATE, L_RISE_RATE,
    L_STREAM,     L_AUTO,       L_TARGET,      L_TIPS,      -1};

int lay_hit(s16 x, s16 y) {
  int i;

  for (i = L_COUNT - 1; i >= 0; i--) {
    const struct lay_ctl *c = &lay_ctls[i];

    if (x >= c->x && x < c->x + c->w && y >= c->y && y < c->y + c->h)
      return i;
  }
  return -1;
}

int lay_in_part(int i, s16 x, s16 y) {
  const struct lay_ctl *c = &lay_ctls[i];

  return x >= c->ax && x < c->ax + c->aw && y >= c->ay && y < c->ay + c->ah;
}

// the middle of control i's cell, doubled
static s16 mid2(int i) { return (s16)(2 * lay_ctls[i].x + lay_ctls[i].w); }

int lay_next(int i, int key) {
  const struct lay_ctl *c;
  int k, best = i, row, col;
  s16 d, bd = 0x7FFF;

  if (i < 0 || i >= L_COUNT || lay_ctls[i].row < 0)
    return i;
  c = &lay_ctls[i];
  row = c->row;
  col = c->col;
  switch (key) {
  case UI_K_UP:
  case UI_K_DOWN:
    // the cell of the next row up or down nearest across
    row += key == UI_K_UP ? -1 : 1;
    if (row < 0 || row >= LAY_ROWS)
      return i;
    for (k = 0; k < L_COUNT; k++) {
      if (lay_ctls[k].row != row)
        continue;
      d = (s16)(mid2(k) - mid2(i));
      if (d < 0)
        d = (s16)-d;
      if (d < bd) {
        bd = d;
        best = k;
      }
    }
    return best;
  case UI_K_LEFT:
  case UI_K_RIGHT:
    col += key == UI_K_LEFT ? -1 : 1;
    for (k = 0; k < L_COUNT; k++)
      if (lay_ctls[k].row == row && lay_ctls[k].col == col)
        return k;
    return i;
  }
  return i;
}
