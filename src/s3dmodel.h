/*
 * What the 3-D panel shows of the Spatializer's registers, as integers:
 * the readouts in their units, from the catalog (cat_unit), and the curves,
 * delays, levels and times of the effect's model (s3dsim.c).
 *
 * Notes:
 *
 * The panel draws in integers only, so the floating point stays in here,
 * and its results are rounded to steps that the Watcom (x87) and gcc (SSE)
 * builds give alike. The physics belongs to s3dsim.c: a better model
 * changes that file and not this interface.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef S3DMODEL_H
#define S3DMODEL_H

#include "esstypes.h"

// the registers in s3dsim's order
enum { S3DM_R50, S3DM_R52, S3DM_R54, S3DM_R56, S3DM_R58, S3DM_R5A, S3DM_REGS };

// the readouts
enum {
  S3DM_T_LEVEL,       // 52h: the band-passed side's level
  S3DM_T_RISE_LEVEL,  // 54h: the level the limit's gain rises under
  S3DM_T_FALL_LEVEL,  // 56h: the level it falls over
  S3DM_T_FALL_RATE,   // 58h bits 3:0: how fast it falls
  S3DM_T_RISE_RATE,   // 58h bits 7:4: how fast it rises
  S3DM_T_FIXED_LEVEL, // 5Ah: the levels' fixed part
  S3DM_TEXTS
};

#define S3DM_N 49 // points of a curve, a sixth of an octave each from 50 Hz

// a readout's text, such as "+16.7 dB" or "M +4.3 dB": 1, or 0 and empty
int s3dm_text(int what, const u8 *reg, char *buf, unsigned size);

// point i's frequency in Hz
u16 s3dm_hz(int i);

// S>S and M>S in 8ths of a dB at the points, with the band-passed side's
// gain gain8 8ths of a dB off its full gain, as the limit leaves it
void s3dm_curves(const u8 *reg, s16 gain8, s16 *ss8, s16 *ms8);

// S>S as a power gain in 256ths at the n frequencies hz (in Hz), with the
// band-passed side's gain gain8 8ths of a dB off its full gain, as for
// s3dm_curves: what the automatic control (s3dauto.c) divides the side it
// measures by, 65535 at most
void s3dm_gains(const u8 *reg, s16 gain8, unsigned n, const u16 *hz, u16 *g256);

// the group delay at the points, in microseconds, of the S out that the
// band-pass makes: of S>S, or of M>S with the monitor on
void s3dm_delay(const u8 *reg, s16 *us);

// the peak of that S out: its frequency, its gain in 8ths of a dB and its
// group delay there in microseconds
void s3dm_peak(const u8 *reg, u16 *hz, s16 *db8, s16 *us);

// the limit against the program: at n levels of the M from -60 to 0 dBFS,
// the levels of the S out it rises under and falls over, in 8ths of a dB
// against the M
void s3dm_hold(const u8 *reg, int n, s16 *rise8, s16 *fall8);

// the limit over time: the S out against the M in 8ths of a dB every step
// ms, n of them, with the S 12 dB lower from t1 ms on, and the band-passed
// side's gain at t1 into *held8
void s3dm_step(const u8 *reg, u16 t1, u16 step, int n, s16 *out8, s16 *held8);

#endif /* S3DMODEL_H */
