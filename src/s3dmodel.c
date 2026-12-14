/*
 * What the 3-D panel shows of the Spatializer's registers, as integers,
 * from the catalog and the effect's model (see s3dmodel.h).
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <math.h>
#include <string.h>

#include "esscat.h"
#include "s3dmodel.h"
#include "s3dsim.h"

#define PI 3.14159265358979
#define RATE 48000UL // the model's rate for its responses
#define CLAMP 4000.0 // 8ths of a dB: 500 dB either way

// x in 8ths, rounded and kept to an s16
static s16 eighths(double x) {
  x *= 8;
  if (x > CLAMP)
    x = CLAMP;
  if (x < -CLAMP)
    x = -CLAMP;
  return (s16)floor(x + 0.5);
}

int s3dm_text(int what, const u8 *reg, char *buf, unsigned size) {
  static const struct {
    u16 field;
    u8 reg;
  } map[S3DM_TEXTS] = {{F_3D_LEVEL, S3DM_R52}, {F_3D_R54, S3DM_R54},
                       {F_3D_R56, S3DM_R56},   {F_3D_FALL, S3DM_R58},
                       {F_3D_RISE, S3DM_R58},  {F_3D_R5A, S3DM_R5A}};

  if (what < 0 || what >= S3DM_TEXTS) {
    if (size)
      buf[0] = 0;
    return 0;
  }
  return cat_unit(&ess_fields[map[what].field], reg[map[what].reg], buf, size);
}

u16 s3dm_hz(int i) {
  return (u16)floor(S3DSIM_CURVE_HZ * pow(2.0, i / 6.0) + 0.5);
}

void s3dm_curves(const u8 *reg, s16 gain8, s16 *ss8, s16 *ms8) {
  float ss[S3DSIM_CURVE_N], ms[S3DSIM_CURVE_N];
  int i;

  s3dsim_curves(reg, gain8 / 8.0, ss, ms);
  for (i = 0; i < S3DM_N; i++) {
    ss8[i] = eighths(ss[i]);
    ms8[i] = eighths(ms[i]);
  }
}

void s3dm_gains(const u8 *reg, s16 gain8, unsigned n, const u16 *hz,
                u16 *g256) {
  double ss, ms, p;
  unsigned i;

  for (i = 0; i < n; i++) {
    s3dsim_curve(reg, hz[i], gain8 / 8.0, &ss, &ms);
    p = floor(256.0 * pow(10.0, ss / 10) + 0.5);
    g256[i] = (u16)(p > 65535 ? 65535 : p < 1 ? 1 : p);
  }
}

// the response that carries the band-passed side: S>S, or M>S with the
// monitor on
#define BOOSTED(reg) ((reg)[0] & 2 ? 2 : 1)

// its phase at hz
static double phase(const u8 *reg, double hz) {
  double re[4], im[4];

  s3dsim_response(reg, RATE, hz, re, im);
  return atan2(im[BOOSTED(reg)], re[BOOSTED(reg)]);
}

// and its group delay at hz in seconds
static double delay(const u8 *reg, double hz) {
  double d = phase(reg, hz * 1.01) - phase(reg, hz / 1.01);

  while (d > PI)
    d -= 2 * PI;
  while (d < -PI)
    d += 2 * PI;
  return -d / (2 * PI * hz * (1.01 - 1 / 1.01));
}

static s16 micro(double s) {
  s *= 1e6;
  if (s > 30000)
    s = 30000;
  if (s < -30000)
    s = -30000;
  return (s16)floor(s + 0.5);
}

void s3dm_delay(const u8 *reg, s16 *us) {
  int i;

  for (i = 0; i < S3DM_N; i++)
    us[i] = micro(delay(reg, s3dm_hz(i)));
}

// the power of that S out at point i of the peak's search, a 48th of an
// octave each from 100 Hz to 3.2 kHz
#define PEAK_N 241
static double peak_f(int i) { return 100 * pow(2.0, i / 48.0); }

static double peak_m(const u8 *reg, int i) {
  double re[4], im[4];

  s3dsim_response(reg, RATE, peak_f(i), re, im);
  return re[BOOSTED(reg)] * re[BOOSTED(reg)] +
         im[BOOSTED(reg)] * im[BOOSTED(reg)];
}

// the point of the most power: the response has one peak, so a ternary
// search over the points finds it in some 20 of them, checked against its
// neighbors, and the whole scan decides where it can't tell
static int peak_at(const u8 *reg, double *best) {
  int lo = 0, hi = PEAK_N - 1, a, b, i, k;
  double ma, mb, m;

  while (hi - lo > 2) {
    a = lo + (hi - lo) / 3;
    b = hi - (hi - lo) / 3;
    ma = peak_m(reg, a);
    mb = peak_m(reg, b);
    if (ma == mb)
      break;
    if (ma < mb)
      lo = a + 1;
    else
      hi = b - 1;
  }
  if (hi - lo <= 2) {
    k = lo;
    *best = peak_m(reg, lo);
    for (i = lo + 1; i <= hi; i++)
      if ((m = peak_m(reg, i)) > *best) {
        *best = m;
        k = i;
      }
    // a peak inside the range, over both its neighbors
    if (k > 0 && k < PEAK_N - 1 && peak_m(reg, k - 1) < *best &&
        peak_m(reg, k + 1) < *best)
      return k;
  }
  k = 0;
  *best = -1;
  for (i = 0; i < PEAK_N; i++)
    if ((m = peak_m(reg, i)) > *best) {
      *best = m;
      k = i;
    }
  return k;
}

void s3dm_peak(const u8 *reg, u16 *hz, s16 *db8, s16 *us) {
  // the last few, as a drag goes back and forth over the same settings
  static struct {
    u8 r50, r52, used;
    u16 hz;
    s16 db8, us;
  } seen[8];
  static u8 next;
  double best, at;
  int i;

  for (i = 0; i < 8; i++)
    if (seen[i].used && seen[i].r50 == reg[0] && seen[i].r52 == reg[1]) {
      *hz = seen[i].hz;
      *db8 = seen[i].db8;
      *us = seen[i].us;
      return;
    }
  at = peak_f(peak_at(reg, &best));
  *hz = (u16)floor(at + 0.5);
  *db8 = eighths(best > 0 ? 10 * log10(best) : -120);
  *us = micro(delay(reg, at));
  i = next++ & 7;
  seen[i].used = 1;
  seen[i].r50 = reg[0];
  seen[i].r52 = reg[1];
  seen[i].hz = *hz;
  seen[i].db8 = *db8;
  seen[i].us = *us;
}

void s3dm_hold(const u8 *reg, int n, s16 *rise8, s16 *fall8) {
  double rise, fall;
  int i;

  for (i = 0; i < n; i++) {
    s3dsim_levels(reg, pow(10.0, (-60.0 + 60.0 * i / (n > 1 ? n - 1 : 1)) / 20),
                  &rise, &fall);
    rise8[i] = eighths(rise);
    fall8[i] = eighths(fall);
  }
}

void s3dm_step(const u8 *reg, u16 t1, u16 step, int n, s16 *out8, s16 *held8) {
  static float out[256];
  double held, rise, fall;
  int i;

  if (n > 256)
    n = 256;
  s3dsim_step(reg, t1 / 1000.0, step / 1000.0, n, out, &held, &rise, &fall);
  for (i = 0; i < n; i++)
    out8[i] = eighths(out[i]);
  *held8 = eighths(held);
}
