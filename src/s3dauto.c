/*
 * The automatic 3-D control, see s3dauto.h.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <string.h>

#include "s3dauto.h"
#include "s3dstrm.h"

#define HOLD_DB 10     // the servo's dead band, 0.1 dB
#define NARROW_MS 1000 // its time constant narrowing
#define WIDEN_MS 4000  // and widening
#define DOWN_DB 80     // the fastest narrowing, 0.1 dB of the band's boost a s
#define UP_DB 20       // and the fastest widening
#define GATE_CLOSE (-200) // W_in the gate closes under, 0.1 dB
#define GATE_OPEN (-150)  // and opens over
#define CLOSE_MS 1500     // after this long under
#define OPEN_MS 300       // or over
#define QUIET_DB (-500)   // the band's M under this is silence, 0.1 dB
#define FULL_DB 1445      // a full-scale bin's M energy, 0.1 dB
#define CLIP_AT 29205     // a sample within 1 dB of the full scale
#define CUT_STEPS 2       // the clip watch takes 1.5 dB off
#define CUT_MAX 16
#define CUT_HOLD_MS 3000
#define CUT_BACK_Q8 341 // and gives it back at 1 dB a second
#define SETTLE_MS 1000  // unmeasured after a change of 50h
#define DUTY_MS 30000   // the limit's share of holding, pooled
#define DUTY_HIGH 85    // a third, of 256
#define DUTY_LOW 26     // a tenth
#define LIM_LOW 3       // the rise level over the target, dB
#define LIM_HIGH 7
#define R58 0x94  // ESS's rates
#define BAND_LO 1 // bins of the servo's band: 2 to 8 (index 1 on)
#define GATE_HI 3 // and of the gate's: 2 and 3 (index 1, 2)

// bins 1 to 8 of a 64-sample block at the processor's 22049.5 Hz
static const u16 bin_hz[S3DA_BINS] = {345,  689,  1034, 1378,
                                      1723, 2067, 2412, 2756};

// the DFT's twiddles, cos(2 pi i / 64) in Q12
static const s16 cos64[64] = {
    4096,  4076,  4017,  3920,  3784,  3612,  3406,  3166,  2896,  2598,  2276,
    1931,  1567,  1189,  799,   401,   0,     -401,  -799,  -1189, -1567, -1931,
    -2276, -2598, -2896, -3166, -3406, -3612, -3784, -3920, -4017, -4076, -4096,
    -4076, -4017, -3920, -3784, -3612, -3406, -3166, -2896, -2598, -2276, -1931,
    -1567, -1189, -799,  -401,  0,     401,   799,   1189,  1567,  1931,  2276,
    2598,  2896,  3166,  3406,  3612,  3784,  3920,  4017,  4076};

// the periodic Hann window over 64, Q12
static const s16 hann64[64] = {
    0,    10,   39,   88,   156,  242,  345,  465,  600,  749,  910,
    1083, 1264, 1453, 1648, 1847, 2048, 2249, 2448, 2643, 2832, 3013,
    3186, 3347, 3496, 3631, 3751, 3854, 3940, 4008, 4057, 4086, 4096,
    4086, 4057, 4008, 3940, 3854, 3751, 3631, 3496, 3347, 3186, 3013,
    2832, 2643, 2448, 2249, 2048, 1847, 1648, 1453, 1264, 1083, 910,
    749,  600,  465,  345,  242,  156,  88,   39,   10};

// 91.2 times the ratio of -12 to +21 dB: 54h's and 56h's values with 5Ah
// at 00h
static const u8 lim_val[34] = {23,  26,  29,  32,  36,  41,  46,  51,  58,
                               65,  72,  81,  91,  102, 115, 129, 145, 162,
                               182, 204, 229, 255, 255, 255, 255, 255, 255,
                               255, 255, 255, 255, 255, 255, 255};

u8 s3da_limit_value(s16 d) {
  return lim_val[d < -12 ? 0 : d > 21 ? 33 : d + 12];
}

// 10 log10(v), 0.1 dB, -1 for 0
static s16 db64(s3da_u64 v) {
  int b = 0;

  if (!v)
    return -1;
  while (v >> 31) {
    v >>= 1;
    b++;
  }
  return (s16)(s3ds_db10((u32)v) + (b * 30103L + 500) / 1000);
}

void s3da_reset(struct s3da *a) {
  memset(a, 0, sizeof(*a));
  a->window = S3DA_SHOWN;
  a->gains_key = 0xFFFF;
}

// a write of register r, unless it holds v already, noted as expected
static int put(struct s3da *a, struct s3da_write *w, int nw, int r, u8 v) {
  if (a->expect[r] == v || nw >= S3DA_WRITES)
    return nw;
  w[nw].reg = (u8)r;
  w[nw].val = v;
  a->expect[r] = v;
  if (r == S3DM_R50)
    a->settle_ms = SETTLE_MS;
  return nw + 1;
}

// the limit's levels a few dB over the target, a pure ratio, ESS's rates
static int put_limit(struct s3da *a, struct s3da_write *w, int nw) {
  s16 t = (s16)((a->target + (a->target < 0 ? -5 : 5)) / 10);

  nw = put(a, w, nw, S3DM_R54, s3da_limit_value((s16)(t + a->lim_db)));
  nw = put(a, w, nw, S3DM_R56, s3da_limit_value((s16)(t + a->lim_db + 1)));
  nw = put(a, w, nw, S3DM_R58, R58);
  return put(a, w, nw, S3DM_R5A, 0x00);
}

int s3da_start(struct s3da *a, const u8 *reg, struct s3da_write *w) {
  int nw = 0;

  memcpy(a->user, reg, S3DM_REGS);
  memcpy(a->expect, reg, S3DM_REGS);
  a->ceiling = reg[S3DM_R52] & 0x3F;
  a->level = a->ceiling;
  a->acc = a->pregate = 0;
  a->cut = 0;
  a->cut_ms = a->gate_ms = a->duty_ms = 0;
  a->cut_acc = 0;
  a->duty = 0;
  a->have = 0;
  a->limit = 1;
  a->lim_db = LIM_LOW;
  a->on = 1;
  nw = put_limit(a, w, nw);
  nw = put(a, w, nw, S3DM_R50, (u8)(reg[S3DM_R50] | 0x01));
  return nw;
}

int s3da_target(struct s3da *a, s16 target, struct s3da_write *w) {
  a->target = target < -S3DA_TARGET  ? -S3DA_TARGET
              : target > S3DA_TARGET ? S3DA_TARGET
                                     : target;
  return a->on && a->limit ? put_limit(a, w, 0) : 0;
}

// the registers as read back: what the control didn't write is the user's
static void readback(struct s3da *a, const u8 *reg) {
  int r;

  for (r = 0; r < S3DM_REGS; r++) {
    if (reg[r] == a->expect[r])
      continue;
    if (r == S3DM_R52) {
      // a new LEVEL: the new ceiling, and the servo goes on from it
      a->user[r] = reg[r];
      a->ceiling = reg[r] & 0x3F;
      a->level = a->ceiling;
      a->acc = 0;
      if (a->pregate)
        a->pregate = a->ceiling;
    } else if (r == S3DM_R50) {
      // the user's bits are the user's; the limit switched off is too
      if ((a->expect[r] & 0x01) && !(reg[r] & 0x01))
        a->limit = 0;
      a->user[r] = (u8)((reg[r] & ~0x01) |
                        (a->limit ? a->user[r] & 0x01 : reg[r] & 0x01));
      a->settle_ms = SETTLE_MS;
    } else {
      // the user took the limit's settings
      a->limit = 0;
      a->user[r] = reg[r];
    }
    a->expect[r] = reg[r];
  }
}

int s3da_stop(struct s3da *a, const u8 *reg, struct s3da_write *w) {
  int nw = 0, r;

  if (!a->on)
    return 0;
  readback(a, reg);
  nw = put(a, w, nw, S3DM_R52, a->user[S3DM_R52]);
  if (a->limit) {
    for (r = S3DM_R54; r <= S3DM_R5A; r++)
      nw = put(a, w, nw, r, a->user[r]);
    nw = put(a, w, nw, S3DM_R50,
             (u8)((reg[S3DM_R50] & ~0x01) | (a->user[S3DM_R50] & 0x01)));
  }
  a->on = 0;
  a->state = 0;
  return nw;
}

// the model's gains of S at the bins for 52h and the counter
static void gains(struct s3da *a, const u8 *reg, u8 counter) {
  u8 r[S3DM_REGS];
  int full = 4 * (reg[S3DM_R52] & 0x3F);
  u16 key = (u16)((reg[S3DM_R52] & 0x3F) << 8 | counter);

  if (key == a->gains_key)
    return;
  memcpy(r, reg, S3DM_REGS);
  r[S3DM_R50] = (u8)((r[S3DM_R50] & ~0x02) | 0x0C);
  // a count is 0.1875 dB, 1.5 eighths
  s3dm_gains(r, (s16)(counter < full ? -(full - counter) * 3 / 2 : 0),
             S3DA_BINS, bin_hz, a->gains);
  a->gains_key = key;
}

s16 s3da_band(struct s3da *a, const u8 *reg, int level) {
  u8 r[S3DM_REGS];
  u16 g[S3DA_BINS];
  u32 sum = 0;
  int k;

  if (level < 0)
    level = 0;
  if (level > 63)
    level = 63;
  if (a->band_known[level >> 5] & (1UL << (level & 31)))
    return a->band_db[level];
  memcpy(r, reg, S3DM_REGS);
  r[S3DM_R50] = (u8)((r[S3DM_R50] & ~0x02) | 0x0C);
  r[S3DM_R52] = (u8)level;
  s3dm_gains(r, 0, S3DA_BINS, bin_hz, g);
  for (k = BAND_LO; k < S3DA_BINS; k++)
    sum += g[k];
  a->band_db[level] =
      (s16)(s3ds_db10(sum) - s3ds_db10(256UL * (S3DA_BINS - BAND_LO)));
  a->band_known[level >> 5] |= 1UL << (level & 31);
  return a->band_db[level];
}

// one block's bins 1 to 8 of L and R, the block's mean taken out and its
// samples shifted down by *sh so that they fit 12 bits, then Hann-windowed
static void dft(const s16 *lr, s32 re[2][S3DA_BINS], s32 im[2][S3DA_BINS],
                int *sh) {
  s16 x[2][S3DA_N];
  s32 mean[2] = {0, 0}, v, big = 0, r, m;
  int i, c, k, p, s = 0;

  for (i = 0; i < S3DA_N; i++) {
    mean[0] += lr[2 * i];
    mean[1] += lr[2 * i + 1];
  }
  for (c = 0; c < 2; c++)
    mean[c] = (mean[c] + (mean[c] < 0 ? -32 : 32)) / S3DA_N;
  for (c = 0; c < 2; c++)
    for (i = 0; i < S3DA_N; i++) {
      v = lr[2 * i + c] - mean[c];
      v = v > 32767 ? 32767 : v < -32767 ? -32767 : v;
      x[c][i] = (s16)v;
      if ((v < 0 ? -v : v) > big)
        big = v < 0 ? -v : v;
    }
  while ((big >> s) >= 4096)
    s++;
  for (c = 0; c < 2; c++)
    for (i = 0; i < S3DA_N; i++)
      x[c][i] = (s16)(((s32)(x[c][i] >> s) * hann64[i]) >> 12);
  for (c = 0; c < 2; c++)
    for (k = 1; k <= S3DA_BINS; k++) {
      r = m = 0;
      for (i = 0; i < S3DA_N; i++) {
        p = (k * i) & 63;
        r += (s32)x[c][i] * cos64[p];
        m -= (s32)x[c][i] * cos64[(p + 48) & 63];
      }
      re[c][k - 1] = r;
      im[c][k - 1] = m;
    }
  *sh = s;
}

// cos and sin of t (Q14 radians, |t| under 0.8), Q14
static void turn(s32 t, s32 *c, s32 *s) {
  s32 t2 = t * t >> 14, t3 = t2 * t >> 14;

  *c = 16384 - t2 / 2 + (t2 * t2 >> 14) / 24;
  *s = t - t3 / 6 + (t3 * t2 >> 14) / 120;
}

// a frame's energies, per block, into f: the band's M, S out and S in,
// the gate band's M and S in, and the bass bin's M and S; the clip watch's
// findings into *side and *mid; the number of blocks
static unsigned measure(struct s3da *a, const s16 *lr, unsigned n, s3da_u64 *f,
                        int *side, int *mid) {
  s32 re[2][S3DA_BINS], im[2][S3DA_BINS], c, s, lr_re, lr_im, t;
  s3da_s64 rr, ri, mr, mi, sr, si;
  s3da_u64 em, es;
  unsigned b, blocks = n / S3DA_N;
  int sh, k, i;
  s32 l, r, pk;

  memset(f, 0, 7 * sizeof(*f));
  *side = *mid = 0;
  for (b = 0; b < blocks; b++, lr += 2 * S3DA_N) {
    // the clip watch: the block's largest sample, and which leads there
    pk = -1;
    for (i = 0; i < S3DA_N; i++) {
      l = lr[2 * i];
      r = lr[2 * i + 1];
      if ((l < 0 ? -l : l) > pk || (r < 0 ? -r : r) > pk) {
        pk = (l < 0 ? -l : l) > (r < 0 ? -r : r) ? (l < 0 ? -l : l)
                                                 : (r < 0 ? -r : r);
        if (pk >= CLIP_AT) {
          if ((l - r < 0 ? r - l : l - r) > (l + r < 0 ? -(l + r) : l + r))
            *side = 1;
          else
            *mid = 1;
        }
      }
    }
    dft(lr, re, im, &sh);
    for (k = 0; k < S3DA_BINS; k++) {
      // R turned back by the skew: R behind L by d samples has its bin
      // k's phase -2 pi k d / 64 short
      t = (s32)(((s3da_s64)(k + 1) * a->skew * 102944L + 8192) >> 14);
      turn(t, &c, &s);
      lr_re = re[1][k] >> 8;
      lr_im = im[1][k] >> 8;
      rr = ((s3da_s64)lr_re * c - (s3da_s64)lr_im * s) >> 14;
      ri = ((s3da_s64)lr_re * s + (s3da_s64)lr_im * c) >> 14;
      mr = (re[0][k] >> 8) + rr;
      mi = (im[0][k] >> 8) + ri;
      sr = (re[0][k] >> 8) - rr;
      si = (im[0][k] >> 8) - ri;
      em = (s3da_u64)(mr * mr + mi * mi) << (2 * sh);
      es = (s3da_u64)(sr * sr + si * si) << (2 * sh);
      if (k == 0) {
        f[5] += em;
        f[6] += es;
        continue;
      }
      // S in: the S out over the model's gain there
      es = es / a->gains[k] * 256 + es % a->gains[k] * 256 / a->gains[k];
      f[0] += em;
      f[1] += (s3da_u64)(sr * sr + si * si) << (2 * sh);
      f[2] += es;
      if (k < GATE_HI) {
        f[3] += em;
        f[4] += es;
      }
    }
  }
  if (blocks > 1)
    for (k = 0; k < 7; k++)
      f[k] /= blocks;
  return blocks;
}

// p moved toward x by dt over window + dt
static void pool(s3da_u64 *p, s3da_u64 x, unsigned dt, unsigned window) {
  s3da_s64 d = (s3da_s64)x - (s3da_s64)*p;

  *p = (s3da_u64)((s3da_s64)*p + d * (s3da_s64)dt / (s3da_s64)(window + dt));
}

// the band's boost from 52h at level to the next step up, 0.1 dB, 1 at
// least: the model's slope there
static s16 slope(struct s3da *a, const u8 *reg, int level) {
  s16 d = (s16)(s3da_band(a, reg, level + 1) - s3da_band(a, reg, level));

  return d < 1 ? 1 : d;
}

// the servo's change of 52h this frame, 256ths of a step: a share of the
// error over the model's slope, its rate limited in dB of the band's boost,
// which moves little a step low down and 0.6 dB a step near the top
static s32 servo(struct s3da *a, const u8 *reg, u8 counter, unsigned dt) {
  s16 e = a->err, sl;
  s32 want, step, lim;

  if (e <= HOLD_DB && e >= -HOLD_DB)
    return 0;
  sl = slope(a, reg, e > 0 ? a->level - 1 : a->level);
  want = -(s32)e * 256 / sl;
  step = want * (s32)dt / (e > 0 ? NARROW_MS : WIDEN_MS);
  lim = (s32)DOWN_DB * 256 * (s32)dt / 1000 / sl;
  if (step < -lim)
    step = -lim;
  lim = (s32)UP_DB * 256 * (s32)dt / 1000 / sl;
  if (step > lim)
    step = lim;
  // never wind up against the limit, nor widen what reads mono while the
  // gate decides, nor raise a side the bass carries
  if (step > 0 && (int)counter + 4 < 4 * (reg[S3DM_R52] & 0x3F))
    step = 0;
  if (step > 0 && (a->mono || a->w_gate < GATE_CLOSE))
    step = 0;
  if (step > 0 && a->bass && a->bs > a->bm)
    step = 0;
  return step;
}

int s3da_frame(struct s3da *a, const s16 *lr, unsigned n, int paced,
               unsigned dt, const u8 *reg, u8 counter, struct s3da_write *w) {
  s3da_u64 f[7];
  int nw = 0, side, mid, held, lvl, cur = reg[S3DM_R52] & 0x3F;
  s32 step, now;

  if (!a->on)
    return 0;
  a->state = 0;
  a->counter = counter;
  readback(a, reg);
  if ((reg[S3DM_R50] & 0x0E) != 0x0C) {
    a->state |= S3DA_PAUSED;
    return 0;
  }
  if (!paced) {
    a->state |= S3DA_NOPACE;
    return 0;
  }
  if (dt > 1000)
    dt = 1000;
  gains(a, reg, counter);
  if (!measure(a, lr, n, f, &side, &mid))
    return 0;
  // the band's boost that this frame's measures hold, as the model has it
  now = (s32)s3da_band(a, reg, cur) * 256;
  // the program's own width in the gate's band in this frame alone
  a->mono = !f[4] || db64(f[4]) - db64(f[3]) < GATE_CLOSE;
  if (db64(f[0]) - FULL_DB < QUIET_DB) {
    // silence: frozen, and the pools keep the last program's measures
    a->state |= S3DA_QUIET;
  } else if (a->settle_ms) {
    a->settle_ms = a->settle_ms > dt ? (u16)(a->settle_ms - dt) : 0;
    a->state |= S3DA_SETTLE;
  } else if (!a->have) {
    a->em = f[0], a->es = f[1], a->si = f[2], a->gm = f[3], a->gs = f[4];
    a->bm = f[5], a->bs = f[6];
    a->seen = now;
    a->have = 1;
  } else {
    pool(&a->em, f[0], dt, a->window);
    pool(&a->es, f[1], dt, a->window);
    pool(&a->si, f[2], dt, a->window);
    pool(&a->gm, f[3], dt, a->window);
    pool(&a->gs, f[4], dt, a->window);
    pool(&a->bm, f[5], dt, a->window);
    pool(&a->bs, f[6], dt, a->window);
    a->seen += (now - a->seen) * (s32)dt / (s32)(a->window + dt);
  }
  if (a->have) {
    a->w_out = (s16)(db64(a->es) - db64(a->em));
    a->w_in = (s16)(db64(a->si) - db64(a->em));
    a->w_gate = (s16)(db64(a->gs) - db64(a->gm));
    a->m_db = (s16)(db64(a->em) - FULL_DB);
    // W_out as it is now: the pools lag the steps by about their window,
    // so the boost they don't hold yet is the model's
    a->err = (s16)(a->w_out + (now - a->seen) / 256 - a->target);
  }
  if (!a->have)
    a->state |= S3DA_QUIET;

  // the clip watch
  if (side) {
    a->cut = (u8)(a->cut + CUT_STEPS > CUT_MAX ? CUT_MAX : a->cut + CUT_STEPS);
    a->cut_ms = CUT_HOLD_MS;
    a->cut_acc = 0;
  } else if (a->cut_ms) {
    a->cut_ms = a->cut_ms > dt ? (u16)(a->cut_ms - dt) : 0;
  } else if (a->cut) {
    a->cut_acc = (s16)(a->cut_acc + CUT_BACK_Q8 * (s32)dt / 1000);
    while (a->cut_acc >= 256 && a->cut) {
      a->cut--;
      a->cut_acc -= 256;
    }
  }
  if (a->cut)
    a->state |= S3DA_CLIP;
  if (mid)
    a->state |= S3DA_LOUD;

  // the gate, on the program's own width in the low band
  if (!(a->state & (S3DA_QUIET | S3DA_SETTLE))) {
    if (!a->pregate) {
      a->gate_ms = a->w_gate < GATE_CLOSE ? (u16)(a->gate_ms + dt) : 0;
      if (a->gate_ms >= CLOSE_MS) {
        a->pregate = (s16)(a->level > 0 ? a->level : 1);
        a->gate_ms = 0;
      }
    } else if (a->pregate > 0) {
      a->gate_ms = a->w_gate > GATE_OPEN ? (u16)(a->gate_ms + dt) : 0;
      if (a->gate_ms >= OPEN_MS) {
        a->pregate = (s16)-a->pregate; // open: the level comes back
        a->gate_ms = 0;
        a->acc = 0;
      }
    }
  }
  if (a->pregate > 0) {
    // closed: two steps a frame down to 00h
    a->level = (s16)(a->level > 2 ? a->level - 2 : 0);
    a->acc = 0;
    a->state |= S3DA_GATE;
  } else if (a->pregate < 0) {
    // opening: back to the level from before, at the widening rate of the
    // band's boost, so quickly through the low levels; acc counts 256ths
    // of 0.1 dB here
    a->acc = (s16)(a->acc + (s32)UP_DB * 256 * (s32)dt / 1000);
    while (a->level < -a->pregate &&
           a->acc >= 256 * (s32)slope(a, reg, a->level)) {
      a->acc = (s16)(a->acc - 256 * (s32)slope(a, reg, a->level));
      a->level++;
    }
    if (a->level >= -a->pregate) {
      a->level = (s16)-a->pregate;
      a->pregate = 0;
      a->acc = 0;
    }
  } else if (!(a->state & (S3DA_QUIET | S3DA_SETTLE))) {
    step = servo(a, reg, counter, dt);
    if ((step < 0 && a->level > 0) || (step > 0 && a->level < a->ceiling))
      a->state |= S3DA_STEER;
    a->acc = (s16)(a->acc + step);
    while (a->acc >= 256) {
      a->level++;
      a->acc -= 256;
    }
    while (a->acc <= -256) {
      a->level--;
      a->acc += 256;
    }
  }
  if (a->level > a->ceiling) {
    a->level = a->ceiling;
    a->acc = 0;
  }
  if (a->level < 0) {
    a->level = 0;
    a->acc = 0;
  }

  // the limit's share of holding, and its levels moved to keep it near
  held = (int)counter + 4 < 4 * (reg[S3DM_R52] & 0x3F);
  if (held)
    a->state |= S3DA_HELD;
  a->duty = (u16)(a->duty + ((s32)(held ? 256 : 0) - a->duty) * (s32)dt /
                                (s32)(DUTY_MS + dt));
  a->duty_ms = a->duty_ms < DUTY_MS ? (u16)(a->duty_ms + dt) : DUTY_MS;
  if (a->limit && a->duty_ms >= DUTY_MS) {
    if (a->duty > DUTY_HIGH && a->lim_db < LIM_HIGH) {
      a->lim_db++;
      a->duty_ms = 0;
      nw = put_limit(a, w, nw);
    } else if (a->duty < DUTY_LOW && a->lim_db > LIM_LOW) {
      a->lim_db--;
      a->duty_ms = 0;
      nw = put_limit(a, w, nw);
    }
  }

  // the level in 52h's bits 5:0, its others as the user has them
  lvl = a->level - a->cut;
  return put(a, w, nw, S3DM_R52,
             (u8)((a->user[S3DM_R52] & 0xC0) | (lvl < 0 ? 0 : lvl)));
}
