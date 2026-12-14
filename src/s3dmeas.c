/*
 * The 3-D effect's measurement: the plans, the stimulus, the analysis of
 * the recording and the report (see s3dmeas.h).
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <math.h>
#include <stdio.h>
#include <string.h>

#include "s3dmeas.h"

#define PI 3.14159265358979
#define AMP 0.125     // sweep and pan tones, -18 dBFS in each channel
#define AMP_SYNC 0.25 // the burst that marks the start
#define AMP_M S3D_AMP_M
#define FADE 5        // ms of the fades at the ends of a tone
#define F400 3        // freq[] index of 400 Hz
#define F1K 5         // and of 1 kHz
#define CROSS_MIN -15 // the summary leaves out cross paths under this, dB
#define OFF_DB -40    // a boost under this is off, dB

// chirp runs: the glide starts at CHIRP_F0 and rises by a twelfth of an
// octave a piece, after a steady start that lets the effect settle, and
// before a steady end that takes the fade
#define CHIRP_F0 50.0
#define CHIRP_LEAD 4800 // frames at 50 Hz before the glide, 5 cycles
#define CHIRP_TAIL 960  // and at the top after it
#define CHIRP_GAP 50    // ms of silence after each glide
// the pieces of the M glide that time the glide, from 200 to 820 Hz: the
// pieces after them, in both glides, are placed again by it
#define CHIRP_TIME_A 24
#define CHIRP_TIME_B 48

// a step run: the S tone at -12 dB re the M tone, at 0 dB, then at -12 dB
// again, in ms that are whole cycles of both tones
#define STEP_LOW 1500
#define STEP_HIGH 2000
#define STEP_DOWN 3200

// the windows of a step run
#define W_LOW 0                 // steady, before the step up
#define W_UP 1                  // after the step up
#define W_HIGH (W_UP + S3D_UP)  // steady, before the step down
#define W_DOWN (W_HIGH + 1)     // after the step down
#define W_END (W_DOWN + S3D_DN) // steady, at the end

// recording states
#define R_NOISE 0   // the first 50 ms: the noise floor
#define R_ONSET 1   // looking for the burst
#define R_ANALYZE 2 // the windows
#define R_DONE 3
#define R_FAIL 4 // no burst

static const u16 freq[S3D_FREQS] = {100,  160,  250,  400,  630,  1000,
                                    1600, 2500, 4000, 6300, 10000};
static const char *const freq_name[S3D_FREQS] = {"100", "160",  "250",  "400",
                                                 "630", "1k",   "1.6k", "2.5k",
                                                 "4k",  "6.3k", "10k"};
static const char *const path_name[S3D_PATHS] = {"M>M", "S>S", "M>S", "S>M"};
static const char *const plan_name[6] = {"full",  "quick",  "one register",
                                         "limit", "window", "chirp"};

// ess3d keeps the measurement in one segment of Win16's memory
typedef char s3d_one_segment[sizeof(struct s3d_meas) < 65000L ? 1 : -1];

// what ESS's driver sets when Windows starts (docs/SPATIALIZER.md)
static const u8 ess_set[S3D_REGS] = {0x0C, 0x3F, 0x8F, 0x95, 0x94, 0x80};
static const u8 reg_addr[S3D_REGS] = {0x50, 0x52, 0x54, 0x56, 0x58, 0x5A};

// ratio runs: the S tone relative to the M tone, in dB
static const s8 ratio_db[5] = {-24, -12, -6, 0, 6};

struct cx {
  double re, im;
};

// play frames of ms milliseconds (the stimulus is made at S3D_RATE)
static u32 fr(u32 ms) { return ms * (S3D_RATE / 1000); }

static double db(double ratio) {
  return ratio > 1e-9 ? 20.0 * log10(ratio) : -180.0;
}

// a value to print with one decimal, without -0.0
static double tidy(double v) { return fabs(v) < 0.05 ? 0 : v; }

// degrees into -180 to 180
static double wrap(double deg) {
  while (deg > 180)
    deg -= 360;
  while (deg <= -180)
    deg += 360;
  return deg;
}

static int has(double v) { return v > S3D_FLOOR + 1; }

// --- the plans ------------------------------------------------------------

static int add(struct s3d_meas *m, const char *name, const u8 *reg, int kind,
               int base) {
  struct s3d_run *r;

  if (m->nruns >= S3D_MAX_RUNS)
    return m->nruns - 1;
  r = &m->run[m->nruns];
  memset(r, 0, sizeof(*r));
  strncpy(r->name, name, sizeof(r->name) - 1);
  memcpy(r->reg, reg, S3D_REGS);
  r->kind = (u8)kind;
  r->base = (u8)base;
  r->slow = (u8)(reg[S3D_R50] & 1); // the limit on
  r->result = 0xFF;
  if (kind == S3D_CHIRP)
    r->slot = (u8)m->nchirp++;
  return m->nruns++;
}

// a run with one register of a setting changed, named "54=0F" or with a
// prefix
static int add_reg(struct s3d_meas *m, const char *prefix, const u8 *from,
                   int i, u8 v, const char *more, int kind, int base) {
  u8 reg[S3D_REGS];
  char name[24];

  memcpy(reg, from, S3D_REGS);
  reg[i] = v;
  sprintf(name, "%s%02X=%02X%s", prefix, reg_addr[i], v, more);
  return add(m, name, reg, kind, base);
}

// a setting with 54h, 56h and 58h changed together, as one vector
static void add_vec(struct s3d_meas *m, const char *name, const u8 *from,
                    u8 v54, u8 v56, u8 v58, int base) {
  u8 reg[S3D_REGS];

  memcpy(reg, from, S3D_REGS);
  reg[S3D_R54] = v54;
  reg[S3D_R56] = v56;
  reg[S3D_R58] = v58;
  add(m, name, reg, S3D_STEP, base);
}

// bits 6:0 halved or doubled, bit 7 kept
static u8 half(u8 v) { return (u8)(0x80 | ((v & 0x7F) >> 1)); }

static u8 twice(u8 v) {
  int x = (v & 0x7F) * 2;

  return (u8)(0x80 | (x > 0x7F ? 0x7F : x));
}

// 54h-58h as one vector, with the limit on, where they act: the sign bits
// cleared, the length halved and doubled, the coordinates turned and two
// of them swapped
static void add_vecs(struct s3d_meas *m, const u8 *from, int all, int base) {
  add_vec(m, "vec neg", from, 0x0F, 0x15, 0x14, base);
  if (!all)
    return;
  add_vec(m, "vec /2", from, half(0x8F), half(0x95), half(0x94), base);
  add_vec(m, "vec x2", from, twice(0x8F), twice(0x95), twice(0x94), base);
  add_vec(m, "vec rot", from, 0x95, 0x94, 0x8F, base);
  add_vec(m, "vec swap", from, 0x95, 0x8F, 0x94, base);
}

// the sign bits of 54h, 56h and 58h two at a time, and 54h and 56h with
// both cleared at their ends, in step runs with the limit on: clearing
// all three at once moved the level 12 dB on the card, and 54h's alone
// stopped the rise
static void add_signs(struct s3d_meas *m, const u8 *lim, int base) {
  static const u8 v[5][3] = {{0x0F, 0x15, 0x94},
                             {0x0F, 0x95, 0x14},
                             {0x8F, 0x15, 0x14},
                             {0x00, 0x00, 0x94},
                             {0x7F, 0x7F, 0x94}};
  static const char *const name[5] = {"L 54 56 b7", "L 54 58 b7", "L 56 58 b7",
                                      "L 54,56=00", "L 54,56=7F"};
  int i;

  for (i = 0; i < 5; i++)
    add_vec(m, name[i], lim, v[i][0], v[i][1], v[i][2], base);
}

// the window plan's step runs with the limit on: the M's level, 5Ah,
// which of 54h and 56h counts, the S back to 3, 6 or 18 dB under the M
// (W3 to W18), the M at other frequencies, and 54h and 56h under 80h
static void add_window(struct s3d_meas *m, const u8 *lim, int base) {
  static const struct {
    const char *name;
    u8 r54, r56, r5a, att, drop;
    u16 mhz;
  } w[] = {{"L -6 dB", 0x8F, 0x95, 0x80, 6, 0, 0},
           {"L -12 dB", 0x8F, 0x95, 0x80, 12, 0, 0},
           {"L -18 dB", 0x8F, 0x95, 0x80, 18, 0, 0},
           {"L 5A=00", 0x8F, 0x95, 0x00, 0, 0, 0},
           {"L 5A=00 -12", 0x8F, 0x95, 0x00, 12, 0, 0},
           {"L 5A=40", 0x8F, 0x95, 0x40, 0, 0, 0},
           {"L 5A=7F", 0x8F, 0x95, 0x7F, 0, 0, 0},
           {"L 54=FF 5A=00", 0xFF, 0x95, 0x00, 0, 0, 0},
           {"L 54=AF", 0xAF, 0x95, 0x80, 0, 0, 0},
           {"L 54=AF -12", 0xAF, 0x95, 0x80, 12, 0, 0},
           {"L 80 80", 0x80, 0x80, 0x80, 0, 0, 0},
           {"L 80 80 -12", 0x80, 0x80, 0x80, 12, 0, 0},
           {"L AA AA", 0xAA, 0xAA, 0x80, 0, 0, 0},
           {"L AA 80", 0xAA, 0x80, 0x80, 0, 0, 0},
           {"L 80 AA", 0x80, 0xAA, 0x80, 0, 0, 0},
           {"W3 8F 95", 0x8F, 0x95, 0x80, 0, 3, 0},
           {"W3 95 8F", 0x95, 0x8F, 0x80, 0, 3, 0},
           {"W3 FF 8F", 0xFF, 0x8F, 0x80, 0, 3, 0},
           {"W3 8F FF", 0x8F, 0xFF, 0x80, 0, 3, 0},
           {"W6 8F FF", 0x8F, 0xFF, 0x80, 0, 6, 0},
           {"W18 0F FF", 0x0F, 0xFF, 0x80, 0, 18, 0},
           {"L M 160 Hz", 0x8F, 0x95, 0x80, 0, 0, 160},
           {"L M 2.5 kHz", 0x8F, 0x95, 0x80, 0, 0, 2500},
           {"L 7F 00", 0x7F, 0x00, 0x80, 0, 0, 0},
           {"L 00 7F", 0x00, 0x7F, 0x80, 0, 0, 0},
           {"L 3F 3F", 0x3F, 0x3F, 0x80, 0, 0, 0}};
  u8 reg[S3D_REGS];
  int i, j;

  for (i = 0; i < (int)(sizeof(w) / sizeof(w[0])); i++) {
    memcpy(reg, lim, S3D_REGS);
    reg[S3D_R54] = w[i].r54;
    reg[S3D_R56] = w[i].r56;
    reg[S3D_R5A] = w[i].r5a;
    j = add(m, w[i].name, reg, S3D_STEP, base);
    m->run[j].att = w[i].att;
    m->run[j].drop = w[i].drop;
    m->run[j].mhz = w[i].mhz;
  }
}

// each bit of ESS's value of 54h-5Ah flipped, and each register at its
// ends, in a step run with the limit on
static void add_limit_bits(struct s3d_meas *m, const u8 *lim, int base) {
  char more[8];
  int i, b;

  for (i = S3D_R54; i <= S3D_R5A; i++) {
    for (b = 7; b >= 0; b--) {
      sprintf(more, " b%d", b);
      add_reg(m, "L ", lim, i, (u8)(ess_set[i] ^ (1 << b)), more, S3D_STEP,
              base);
    }
    add_reg(m, "L ", lim, i, 0x00, "", S3D_STEP, base);
    add_reg(m, "L ", lim, i, 0xFF, "", S3D_STEP, base);
  }
}

// 54h-5Ah all at v, from registers from
static int add_ends(struct s3d_meas *m, const char *prefix, const u8 *from,
                    u8 v, int base) {
  u8 reg[S3D_REGS];
  char name[24];

  memcpy(reg, from, S3D_REGS);
  memset(reg + S3D_R54, v, S3D_REGS - S3D_R54);
  sprintf(name, "%s54-5A=%02X", prefix, v);
  return add(m, name, reg, S3D_CHIRP, base);
}

// every property of the effect that the measurement can find, in one
// plan: glides for the path, the boost, 52h, 50h's bits, 54h-5Ah with the
// limit off and the monitor; tones for the monitor with the limit, the S out
// that the limit holds against S/M and at each frequency; and step runs
// for its levels, its rise level, 58h's speeds, its detector and its floor
static void plan_all(struct s3d_meas *m, const u8 *off, const u8 *monitor,
                     const u8 *lim) {
  static const u8 speed[10] = {0x00, 0x90, 0x95, 0x96, 0x9C,
                               0x84, 0xB4, 0xD4, 0x14, 0xFF};
  u8 reg[S3D_REGS];
  int ref, ess, mod, band, step, slim, i;

  // the references, tones and a glide with the effect off
  add(m, "off", off, S3D_SWEEP, 0);
  ref = add(m, "chirp off", off, S3D_CHIRP, m->nruns);
  // the boost: ESS's setting, 52h lower, 50h's bit 3 without bit 2, and
  // 54h-5Ah at their ends with the limit off
  ess = add(m, "ess", ess_set, S3D_CHIRP, ref);
  add_reg(m, "", ess_set, S3D_R52, 0x30, "", S3D_CHIRP, ess);
  add_reg(m, "", ess_set, S3D_R52, 0x20, "", S3D_CHIRP, ess);
  add_reg(m, "", ess_set, S3D_R52, 0x00, "", S3D_CHIRP, ess);
  add_reg(m, "", off, S3D_R50, 0x08, "", S3D_CHIRP, ref);
  add_ends(m, "", ess_set, 0x00, ess);
  add_ends(m, "", ess_set, 0xFF, ess);
  // the monitor, with 52h lower and 54h-5Ah at FFh, and with the limit in
  // tones, as the earlier plans have it
  mod = add(m, "monitor", monitor, S3D_CHIRP, ess);
  add_reg(m, "M ", monitor, S3D_R52, 0x20, "", S3D_CHIRP, mod);
  add_ends(m, "M ", monitor, 0xFF, mod);
  i = add(m, "monitor tones", monitor, S3D_SWEEP, 0);
  memcpy(reg, monitor, S3D_REGS);
  reg[S3D_R50] = 0x0F;
  add(m, "monitor+limit", reg, S3D_SWEEP, i);
  // the limit: the S out it holds against S/M, and at each frequency
  // where it gets there fast
  add(m, "ratio limit", lim, S3D_RATIO, 0);
  band = add(m, "band", ess_set, S3D_BAND, m->nruns);
  add_reg(m, "band L ", lim, S3D_R58, 0x00, "", S3D_BAND, band);
  // and in step runs: 52h lower, the levels and the window between them,
  // the speeds that 58h sets, and the floor, with levels that the S in
  // alone is over
  step = add(m, "step", ess_set, S3D_STEP, m->nruns);
  slim = add(m, "step limit", lim, S3D_STEP, step);
  add_reg(m, "L ", lim, S3D_R52, 0x30, "", S3D_STEP, slim);
  add_window(m, lim, slim);
  for (i = 0; i < 10; i++)
    add_reg(m, "L ", lim, S3D_R58, speed[i], "", S3D_STEP, slim);
  memcpy(reg, lim, S3D_REGS);
  reg[S3D_R54] = reg[S3D_R56] = 0x40;
  reg[S3D_R58] = reg[S3D_R5A] = 0x00;
  add(m, "L floor", reg, S3D_STEP, slim);
  add(m, "off again", off, S3D_CHIRP, ref);
  // the glides that vary another, by thirds of an octave in the report
  for (i = 0; i < m->nruns; i++)
    m->run[i].brief =
        (u8)(m->run[i].kind == S3D_CHIRP && i != ref && i != ess && i != mod);
}

void s3d_init(struct s3d_meas *m, int plan, u8 reg, s3d_out_fn out, void *ctx) {
  u8 r[S3D_REGS], monitor[S3D_REGS], lim[S3D_REGS];
  int i, ess, mod, band, step, slim, pan, ri = -1;

  memset(m, 0, sizeof(*m));
  m->out = out;
  m->ctx = ctx;
  m->plan = plan;
  m->rate_play = m->rate_rec = S3D_RATE;
  for (i = S3D_R54; i <= S3D_R5A; i++)
    if (reg_addr[i] == reg)
      ri = i;
  if (plan == S3D_PLAN_REG && ri < 0)
    m->plan = plan = S3D_PLAN_QUICK;
  memcpy(monitor, ess_set, S3D_REGS);
  monitor[S3D_R50] = 0x0E;
  memcpy(r, ess_set, S3D_REGS);
  r[S3D_R50] = 0x04;

  if (plan == S3D_PLAN_CHIRP) {
    // the glide with the effect off as the reference, then ESS's setting,
    // a lower level and the monitor, whose responses the summary fits with
    // poles and zeros, and the effect off again
    add(m, "off", r, S3D_CHIRP, 0);
    ess = add(m, "ess", ess_set, S3D_CHIRP, 0);
    add_reg(m, "", ess_set, S3D_R52, 0x30, "", S3D_CHIRP, ess);
    add(m, "monitor", monitor, S3D_CHIRP, ess);
    add(m, "off again", r, S3D_CHIRP, 0);
    return;
  }

  // the limit (50h bit 0)
  memcpy(lim, ess_set, S3D_REGS);
  lim[S3D_R50] = 0x0D;
  if (plan == S3D_PLAN_FULL) {
    plan_all(m, r, monitor, lim);
    return;
  }

  // the reference, the effect off but out of reset, then ESS's setting
  add(m, "off", r, S3D_SWEEP, 0);
  ess = add(m, "ess", ess_set, S3D_SWEEP, 0);

  if (plan == S3D_PLAN_LIMIT) {
    // the limit, where 54h-5Ah act on the card; 52=20 gives the B of its
    // step run
    add_reg(m, "", ess_set, S3D_R52, 0x20, "", S3D_SWEEP, ess);
    add(m, "ratio", ess_set, S3D_RATIO, ess);
    add(m, "ratio limit", lim, S3D_RATIO, ess);
    step = add(m, "step", ess_set, S3D_STEP, ess);
    slim = add(m, "step limit", lim, S3D_STEP, step);
    add_limit_bits(m, lim, slim);
    add_reg(m, "L ", lim, S3D_R52, 0x20, "", S3D_STEP, slim);
    add_vecs(m, lim, 1, slim);
    add_signs(m, lim, slim);
    // relative to the M or a fixed level: the step 12 dB lower
    m->run[add(m, "L -12 dB", lim, S3D_STEP, slim)].att = 12;
    // the limit at each frequency, where a fast one gets there
    band = add(m, "band", ess_set, S3D_BAND, ess);
    add_reg(m, "band L ", lim, S3D_R58, 0x00, "", S3D_BAND, band);
  } else if (plan == S3D_PLAN_WINDOW) {
    // the limit's two levels, from 54h and 56h, and the window between
    // them where the boost stays
    step = add(m, "step", ess_set, S3D_STEP, ess);
    slim = add(m, "step limit", lim, S3D_STEP, step);
    add_window(m, lim, slim);
  } else if (plan == S3D_PLAN_REG) {
    // one register: its ends with the limit off and with the monitor, then
    // every 10h with the limit on
    add_reg(m, "", ess_set, ri, 0x00, "", S3D_SWEEP, ess);
    add_reg(m, "", ess_set, ri, 0xFF, "", S3D_SWEEP, ess);
    mod = add(m, "monitor", monitor, S3D_SWEEP, ess);
    add_reg(m, "M ", monitor, ri, 0x00, "", S3D_SWEEP, mod);
    add_reg(m, "M ", monitor, ri, 0xFF, "", S3D_SWEEP, mod);
    add(m, "ratio limit", lim, S3D_RATIO, ess);
    slim = add(m, "step limit", lim, S3D_STEP, ess);
    for (i = 0; i <= 0x100; i += 0x10)
      add_reg(m, "L ", lim, ri, (u8)(i > 0xFF ? 0xFF : i), "", S3D_STEP, slim);
  } else {
    // the quick plan: each kind once or twice
    add_reg(m, "", ess_set, S3D_R52, 0x00, "", S3D_SWEEP, ess);
    add_reg(m, "", ess_set, S3D_R52, 0x20, "", S3D_SWEEP, ess);
    mod = add(m, "monitor", monitor, S3D_SWEEP, ess);
    add(m, "limit", lim, S3D_SWEEP, ess);
    r[S3D_R50] = 0x0F;
    add(m, "monitor+limit", r, S3D_SWEEP, ess);
    // 54h-5Ah at their ends, with the limit off and with the monitor
    for (i = S3D_R54; i <= S3D_R5A; i++) {
      add_reg(m, "", ess_set, i, 0x00, "", S3D_SWEEP, ess);
      add_reg(m, "", ess_set, i, 0xFF, "", S3D_SWEEP, ess);
    }
    // whether the gain follows the program, in which band, where a panned
    // tone comes out, and how the limit moves, with each register at its
    // ends
    add(m, "ratio", ess_set, S3D_RATIO, ess);
    add(m, "ratio limit", lim, S3D_RATIO, ess);
    band = add(m, "band", ess_set, S3D_BAND, ess);
    add(m, "band limit", lim, S3D_BAND, band);
    pan = add(m, "pan", ess_set, S3D_PAN, ess);
    add(m, "pan limit", lim, S3D_PAN, pan);
    step = add(m, "step", ess_set, S3D_STEP, ess);
    slim = add(m, "step limit", lim, S3D_STEP, step);
    add_vecs(m, lim, 0, slim);
  }
  // the path again, for how much it moved
  memcpy(r, ess_set, S3D_REGS);
  r[S3D_R50] = 0x04;
  add(m, "off again", r, S3D_SWEEP, 0);
}

int s3d_count(const struct s3d_meas *m) { return m->nruns; }

int s3d_chirps(const struct s3d_meas *m) { return m->nchirp; }

void s3d_chirp_mem(struct s3d_meas *m, struct s3d_chirp *c, int n) {
  m->chirp = c;
  m->max_chirp = n;
}

// chirp run r's results, or 0 where there's no room for them
static struct s3d_chirp *chirp_of(const struct s3d_meas *m,
                                  const struct s3d_run *r) {
  return r->kind == S3D_CHIRP && m->chirp && r->slot < m->max_chirp
             ? &m->chirp[r->slot]
             : 0;
}

void s3d_regs(const struct s3d_meas *m, int i, u8 *reg) {
  memcpy(reg, m->run[i].reg, S3D_REGS);
}

const char *s3d_name(const struct s3d_meas *m, int i) { return m->run[i].name; }

// --- the stimulus ----------------------------------------------------------

static u32 seg_add(struct s3d_meas *m, u32 start, u32 len, u16 hz0, double l0,
                   double r0, u16 hz1, double l1, double r1, int ramp) {
  struct s3d_seg *s;

  if (m->nseg >= S3D_MAX_SEGS)
    return start;
  s = &m->seg[m->nseg++];
  memset(s, 0, sizeof(*s));
  s->start = start;
  s->len = len;
  s->t[0].hz = hz0;
  s->t[0].l = (float)l0;
  s->t[0].r = (float)r0;
  s->t[1].hz = hz1;
  s->t[1].l = (float)l1;
  s->t[1].r = (float)r1;
  s->ramp = (u8)ramp;
  return start + len;
}

static void win_add(struct s3d_meas *m, u32 pstart, u16 ms) {
  struct s3d_win *w;

  if (m->nwin >= S3D_MAX_WINS)
    return;
  w = &m->win[m->nwin++];
  memset(w, 0, sizeof(*w));
  w->pstart = pstart;
  w->ms = ms;
  w->seg = (u8)(m->nseg - 1);
}

// the windows after a step: 20 ms over the first 500 ms, then n of 100 ms
static void step_windows(struct s3d_meas *m, u32 s, int n) {
  int k;

  for (k = 0; k < S3D_FINE; k++)
    win_add(m, s + fr(20 * k), 20);
  for (k = 0; k < n; k++)
    win_add(m, s + fr(500 + 100 * k), 100);
}

// a step run's window k after the step, in ms, and its middle
static int traj_ms(int k) {
  return k < S3D_FINE ? 20 * k : 500 + 100 * (k - S3D_FINE);
}

static double traj_mid(int k) { return traj_ms(k) + (k < S3D_FINE ? 10 : 50); }

// the S of a step run after the step down, dB under the M
static int drop_db(const struct s3d_run *r) { return r->drop ? r->drop : 12; }

// piece b of a glide: -1 the steady start, 0 to S3D_BINS - 1 a rise by a
// twelfth of an octave in a straight line, S3D_BINS the steady end; its
// frames, and the angle a frame at its start and end (radians at
// S3D_RATE). A rise lasts whole cycles of its middle, 8 at least, and 20
// ms at least.
static u32 chirp_piece(int b, double *w0, double *w1) {
  double f0, f1, n;

  f0 = CHIRP_F0 * pow(2.0, (b < 0 ? 0 : b) / 12.0);
  f1 = b < 0 || b >= S3D_BINS ? f0 : f0 * pow(2.0, 1 / 12.0);
  *w0 = 2 * PI * f0 / S3D_RATE;
  *w1 = 2 * PI * f1 / S3D_RATE;
  if (b < 0)
    return CHIRP_LEAD;
  if (b >= S3D_BINS)
    return CHIRP_TAIL;
  n = ceil((f0 + f1) / 2 * 0.02);
  if (n < 8)
    n = 8;
  return (u32)floor(n * S3D_RATE * 2 / (f0 + f1) + 0.5);
}

double s3d_bin_hz(int k) {
  return CHIRP_F0 * pow(2.0, k / 12.0) * (1 + pow(2.0, 1 / 12.0)) / 2;
}

// the frames of a whole glide
static u32 chirp_frames(void) {
  double w0, w1;
  u32 n = 0;
  int b;

  for (b = -1; b <= S3D_BINS; b++)
    n += chirp_piece(b, &w0, &w1);
  return n;
}

// where a glide is off frames after frame k of its segment (both may have
// a fraction, and off may be under 0), by the piece that k is in: its
// phase, the angle from there to the next frame, how much that angle
// grows a frame, and the frames where the piece starts and ends
struct glide {
  double ph, w, a, start, end;
};

static void chirp_at(double k, double off, struct glide *g) {
  double ph = 0, start = 0, w0 = 0, w1, a = 0, d;
  u32 n = 0;
  int b;

  for (b = -1; b <= S3D_BINS; b++) {
    n = chirp_piece(b, &w0, &w1);
    a = (w1 - w0) / n;
    if (k < start + n || b == S3D_BINS)
      break;
    // a piece's phase goes up by w0 + a d from frame d to d + 1
    ph += n * w0 + a * n * (n - 1.0) / 2;
    start += n;
  }
  d = k + off - start;
  g->ph = ph + d * w0 + a * d * (d - 1) / 2;
  g->w = w0 + a * d;
  g->a = a;
  g->start = start;
  g->end = start + n;
}

// a window of n play frames from pstart, as a glide's pieces have
static void win_frames(struct s3d_meas *m, u32 pstart, u32 n) {
  if (m->nwin >= S3D_MAX_WINS)
    return;
  win_add(m, pstart, 0);
  m->win[m->nwin - 1].plen = (u16)n;
}

int s3d_seconds(const struct s3d_meas *m) {
  long ms = 0;
  int i, tone;

  // each run's stimulus, and about a second to start the devices and
  // write the registers
  for (i = 0; i < m->nruns; i++) {
    tone = m->run[i].slow ? 410 : 160;
    switch (m->run[i].kind) {
    case S3D_RATIO:
      ms += 5 * 620;
      break;
    case S3D_BAND:
      ms += S3D_FREQS * tone;
      break;
    case S3D_PAN:
      ms += S3D_PANS * tone;
      break;
    case S3D_STEP:
      ms += STEP_LOW + STEP_HIGH + STEP_DOWN;
      break;
    case S3D_CHIRP:
      ms += 2 * (chirp_frames() / (S3D_RATE / 1000) + CHIRP_GAP);
      break;
    default:
      ms += 2 * S3D_FREQS * tone;
    }
    ms += 450 + 1000;
  }
  return (int)(ms / 1000);
}

u32 s3d_begin(struct s3d_meas *m, int i, u32 *rec_frames) {
  struct s3d_run *r = &m->run[i];
  u32 t = 0, s, n;
  int k, side, settle = r->slow ? 300 : 50;
  double a, g, th, w0, w1;
  u16 hz;

  m->cur = i;
  m->nseg = m->nwin = 0;
  m->play_pos = 0;
  m->rpos = 0;
  m->rstate = R_NOISE;
  m->bl[0] = m->bl[1] = m->bq[0] = m->bq[1] = 0;
  m->bn = 0;
  m->bstart = 0;
  m->nquiet = m->quiet_at = 0;
  m->e0 = 0;
  m->disturbed = 0;
  m->first_bad = -1;
  m->wcur = 0;
  m->wn = 0;
  m->peak = 0;
  m->confirm = 0;

  // silence, the burst and a gap before the tones
  t = seg_add(m, t, fr(250), 0, 0, 0, 0, 0, 0, 0);
  m->psync = t;
  t = seg_add(m, t, fr(40), 1000, AMP_SYNC, AMP_SYNC, 0, 0, 0, 3);
  t = seg_add(m, t, fr(60), 0, 0, 0, 0, 0, 0, 0);
  switch (r->kind) {
  case S3D_RATIO:
    for (k = 0; k < 5; k++) {
      a = AMP_M * pow(10.0, ratio_db[k] / 20.0);
      s = t;
      t = seg_add(m, t, fr(500 + 100 + 20), 400, AMP_M, AMP_M, 1000, a, -a, 3);
      win_add(m, s + fr(500), 100);
    }
    break;
  case S3D_BAND:
    for (k = 0; k < S3D_FREQS; k++) {
      s = t;
      t = seg_add(m, t, fr(settle + 110), 400, AMP_M, AMP_M, freq[k], AMP_M,
                  -AMP_M, 3);
      win_add(m, s + fr(settle), 100);
    }
    break;
  case S3D_PAN:
    for (k = 0; k < S3D_PANS; k++) {
      th = PI / 8 * k; // 22.5 degrees a step
      s = t;
      t = seg_add(m, t, fr(settle + 110), 1000, AMP * cos(th), AMP * sin(th), 0,
                  0, 0, 3);
      win_add(m, s + fr(settle), 100);
    }
    break;
  case S3D_STEP:
    // the S tone's level steps where both tones are back at the start of
    // a cycle, so neither jumps in phase
    hz = r->mhz ? r->mhz : 400;
    g = AMP_M * pow(10.0, -r->att / 20.0);
    a = g * pow(10.0, -12 / 20.0);
    s = t;
    t = seg_add(m, t, fr(STEP_LOW), hz, g, g, 1000, a, -a, 1);
    win_add(m, s + fr(STEP_LOW - 120), 100);
    s = t;
    t = seg_add(m, t, fr(STEP_HIGH), hz, g, g, 1000, g, -g, 0);
    step_windows(m, s, S3D_COARSE_UP);
    win_add(m, s + fr(STEP_HIGH - 120), 100);
    s = t;
    a = g * pow(10.0, -drop_db(r) / 20.0);
    t = seg_add(m, t, fr(STEP_DOWN), hz, g, g, 1000, a, -a, 2);
    step_windows(m, s, S3D_COARSE_DN);
    win_add(m, s + fr(STEP_DOWN - 120), 100);
    break;
  case S3D_CHIRP:
    // the glide in M, then in S, each piece of it a window, and a little
    // silence after each, where the effect rings out
    for (side = 1; side >= -1; side -= 2) {
      s = t;
      t = seg_add(m, t, chirp_frames(), (u16)CHIRP_F0, AMP, side * AMP, 0, 0, 0,
                  3);
      m->seg[m->nseg - 1].chirp = 1;
      s += CHIRP_LEAD;
      for (k = 0; k < S3D_BINS; k++) {
        n = chirp_piece(k, &w0, &w1);
        win_frames(m, s, n);
        s += n;
      }
      t = seg_add(m, t, fr(CHIRP_GAP), 0, 0, 0, 0, 0, 0, 0);
    }
    break;
  default:
    for (side = 1; side >= -1; side -= 2)
      for (k = 0; k < S3D_FREQS; k++) {
        s = t;
        t = seg_add(m, t, fr(settle + 110), freq[k], AMP, side * AMP, 0, 0, 0,
                    3);
        win_add(m, s + fr(settle), 100);
      }
  }
  t = seg_add(m, t, fr(100), 0, 0, 0, 0, 0, 0, 0);
  m->play_len = t;
  // the devices may start up to a second apart
  m->rmax = (u32)((double)t * m->rate_rec / m->rate_play) + m->rate_rec * 3 / 2;
  *rec_frames = m->rmax;
  return t;
}

// the fade of a segment's tones k frames into it
static double fade(const struct s3d_seg *s, u32 k) {
  u32 n = fr(FADE);

  if ((s->ramp & 1) && k < n)
    return 0.5 - 0.5 * cos(PI * k / n);
  if ((s->ramp & 2) && s->len - k < n)
    return 0.5 - 0.5 * cos(PI * (s->len - k) / n);
  return 1.0;
}

static const struct s3d_seg *seg_at(const struct s3d_meas *m, u32 pos) {
  int i;

  for (i = 0; i < m->nseg; i++)
    if (pos >= m->seg[i].start && pos - m->seg[i].start < m->seg[i].len)
      return &m->seg[i];
  return 0;
}

void s3d_signal(const struct s3d_meas *m, double pos, double *l, double *r) {
  const struct s3d_seg *s;
  struct glide g;
  double k, v, f;
  int j;

  *l = *r = 0;
  if (pos < 0)
    return;
  s = seg_at(m, (u32)pos);
  if (!s)
    return;
  k = pos - s->start;
  f = fade(s, (u32)k);
  for (j = 0; j < 2; j++)
    if (s->t[j].hz) {
      if (!j && s->chirp) {
        chirp_at(k, 0, &g);
        v = f * sin(g.ph);
      } else {
        v = f * sin(2 * PI * s->t[j].hz * k / S3D_RATE);
      }
      *l += s->t[j].l * v;
      *r += s->t[j].r * v;
    }
}

static s16 to_s16(double v) {
  long x = (long)floor(v * 32767.0 + 0.5);

  if (x > 32767)
    x = 32767;
  if (x < -32768)
    x = -32768;
  return (s16)x;
}

// a glide's phasor at frame k of its segment, its step a frame and how
// that turns a frame, and the frame where its piece ends
static void glide_set(double k, double *pc, double *ps, double *wc, double *ws,
                      double *vc, double *vs, double *end) {
  struct glide g;

  chirp_at(k, 0, &g);
  *pc = cos(g.ph);
  *ps = sin(g.ph);
  *wc = cos(g.w);
  *ws = sin(g.w);
  *vc = cos(g.a);
  *vs = sin(g.a);
  *end = g.end;
}

void s3d_fill(struct s3d_meas *m, s16 *pcm, u16 n) {
  const struct s3d_seg *s = 0;
  double pc[2], ps[2], wc[2], ws[2], t, l, r, f, vc = 1, vs = 0, end = 0;
  u32 k = 0;
  u16 i;
  int j;

  for (i = 0; i < n; i++, m->play_pos++) {
    if (!s || m->play_pos - s->start >= s->len) {
      // a new segment, or the first frame of this call: the tones'
      // phases from the segment's start
      s = seg_at(m, m->play_pos);
      if (s) {
        k = m->play_pos - s->start;
        for (j = 0; j < 2; j++) {
          t = 2 * PI * s->t[j].hz / S3D_RATE;
          wc[j] = cos(t);
          ws[j] = sin(t);
          pc[j] = cos(t * k);
          ps[j] = sin(t * k);
        }
        if (s->chirp)
          glide_set(k, &pc[0], &ps[0], &wc[0], &ws[0], &vc, &vs, &end);
      }
    }
    l = r = 0;
    if (s) {
      k = m->play_pos - s->start;
      f = fade(s, k);
      for (j = 0; j < 2; j++) {
        if (s->t[j].hz) {
          l += s->t[j].l * f * ps[j];
          r += s->t[j].r * f * ps[j];
        }
        // the next sample's phase, and a glide's next step, exact again
        // at each of its pieces
        t = pc[j] * wc[j] - ps[j] * ws[j];
        ps[j] = ps[j] * wc[j] + pc[j] * ws[j];
        pc[j] = t;
        if (!j && s->chirp) {
          if (k + 1 >= end) {
            glide_set(k + 1, &pc[0], &ps[0], &wc[0], &ws[0], &vc, &vs, &end);
            continue;
          }
          t = wc[0] * vc - ws[0] * vs;
          ws[0] = ws[0] * vc + wc[0] * vs;
          wc[0] = t;
        }
        if ((k & 1023) == 1023) {
          t = 1.0 / sqrt(pc[j] * pc[j] + ps[j] * ps[j]);
          pc[j] *= t;
          ps[j] *= t;
          t = 1.0 / sqrt(wc[j] * wc[j] + ws[j] * ws[j]);
          wc[j] *= t;
          ws[j] *= t;
        }
      }
    }
    pcm[2 * i] = to_s16(l);
    pcm[2 * i + 1] = to_s16(r);
  }
}

// --- the analysis ----------------------------------------------------------

// the recorded frames of window i once the onset is known, d recorded
// frames later than the onset puts them, and the phase the stimulus has
// where the window starts: its place in the segment, and the part of a
// frame lost in rounding the start. A glide's windows end where the next
// one starts.
static void place_window(struct s3d_meas *m, int i, double d) {
  double q = (double)m->rate_rec / m->rate_play, x, rho, hz, b, c;
  struct s3d_win *w = &m->win[i];
  const struct s3d_seg *s = &m->seg[w->seg];
  struct glide g;
  int j;

  x = (w->pstart - m->psync) * q + d;
  w->rstart = m->ron + (u32)floor(x + 0.5);
  rho = floor(x + 0.5) - x;
  if (w->plen)
    w->rlen = (u16)(floor(x + w->plen * q + 0.5) - floor(x + 0.5));
  else
    w->rlen = (u16)((u32)w->ms * m->rate_rec / 1000);
  for (j = 0; j < 2; j++) {
    hz = s->t[j].hz * ((double)m->rate_play / S3D_RATE);
    w->psi[j] =
        (float)fmod(2 * PI * s->t[j].hz * (w->pstart - s->start) / S3D_RATE +
                        2 * PI * hz * rho / m->rate_rec,
                    2 * PI);
  }
  if (s->chirp) {
    // a glide's phase where the window starts, and its steps in recorded
    // frames: from there the phase goes up by b r + c r^2 after r of them
    chirp_at(w->pstart - s->start, rho / q, &g);
    b = (g.w - g.a / 2) / q;
    c = g.a / (2 * q * q);
    w->psi[0] = (float)fmod(g.ph, 2 * PI);
    w->inc = (float)(b + c);
    w->glide = (float)(2 * c);
  }
}

static void place_windows(struct s3d_meas *m) {
  int i;

  m->dsum = m->dwt = m->dly = 0;
  m->timed = 0;
  for (i = 0; i < m->nwin; i++)
    place_window(m, i, 0);
}

static void window_start(struct s3d_meas *m) {
  const struct s3d_win *w = &m->win[m->wcur];
  const struct s3d_seg *s = &m->seg[w->seg];
  double t;
  int j;

  memset(m->acc, 0, sizeof(m->acc));
  m->s2[0] = m->s2[1] = 0;
  for (j = 0; j < 2; j++) {
    // the tone's frequency in the recording, or a glide's first step
    t = 2 * PI * s->t[j].hz * ((double)m->rate_play / S3D_RATE) / m->rate_rec;
    if (!j && s->chirp)
      t = w->inc;
    m->wc[j] = cos(t);
    m->ws[j] = sin(t);
    m->pc[j] = 1;
    m->ps[j] = 0;
  }
  // how a glide's step turns, and none for a steady tone
  m->vc = cos(w->glide);
  m->vs = sin(w->glide);
}

// whether a window's tone is steady, which it is in the runs with the
// limit off that have one tone a window: the amplitudes of its halves
// differ by 5 percent or more, or their phases by 15 degrees, which a
// small difference of the two devices' clocks doesn't reach, while the
// tone is 30 times over their noise
static void check_halves(struct s3d_meas *m) {
  const struct s3d_run *r = &m->run[m->cur];
  const struct s3d_win *w = &m->win[m->wcur];
  double nh = w->rlen / 2, a1 = 0, a2 = 0, cr = 0, ci = 0, noise;
  double x[4], y[4];
  int k;

  if ((r->kind != S3D_SWEEP && r->kind != S3D_PAN) || (r->reg[S3D_R50] & 1) ||
      m->seg[w->seg].t[1].hz)
    return;
  // the halves' sums at the tone, left I and Q, then right
  for (k = 0; k < 4; k++) {
    x[k] = m->half[k] * 2 / nh;
    y[k] = (m->acc[0][k] - m->half[k]) * 2 / nh;
    a1 += x[k] * x[k];
    a2 += y[k] * y[k];
  }
  a1 = sqrt(a1);
  a2 = sqrt(a2);
  // the turn from the first half to the second, over both channels
  for (k = 0; k < 4; k += 2) {
    cr += x[k] * y[k] + x[k + 1] * y[k + 1];
    ci += x[k + 1] * y[k] - x[k] * y[k + 1];
  }
  noise = 2 * m->sigma / sqrt(nh);
  if (a1 + a2 < 60 * noise)
    return;
  if (fabs(a1 - a2) > 0.05 * (a1 + a2) / 2 || fabs(atan2(ci, cr)) > PI / 12)
    if (!m->disturbed++)
      m->first_bad = m->wcur;
}

// the windows of both glides after the ones that time it, placed again d
// recorded frames later, and the ones just before them cut to end where
// those start now
static void chirp_align(struct s3d_meas *m, double d) {
  struct s3d_win *w;
  int i;

  m->dly = d;
  m->timed = 1;
  for (i = m->wcur + 1; i < m->nwin; i++)
    if (i % S3D_BINS >= CHIRP_TIME_B + 2)
      place_window(m, i, d);
  for (i = m->wcur + 1; i + 1 < m->nwin; i++) {
    w = &m->win[i];
    if (i % S3D_BINS == CHIRP_TIME_B + 1 &&
        w->rstart + w->rlen > m->win[i + 1].rstart)
      w->rlen = (u16)(m->win[i + 1].rstart - w->rstart);
  }
}

// sums v of a tone over n frames (left over cos and sin of the
// stimulus's phase, then right) without the part that comes from the
// tone's image at minus its frequency, which c2 and s2, the sums of cos
// and sin of twice that phase, give. A glide's window, or half of it, is
// no whole number of cycles, and its image doesn't sum to 0 as a steady
// tone's does.
static void unimage(double *v, double c2, double s2, double n) {
  double den = n * n - c2 * c2 - s2 * s2, vc, vs;
  int ch;

  if (den <= 0)
    return;
  for (ch = 0; ch < 4; ch += 2) {
    vc = v[ch];
    vs = v[ch + 1];
    v[ch] = n * ((n - c2) * vc - s2 * vs) / den;
    v[ch + 1] = n * ((n + c2) * vs - s2 * vc) / den;
  }
}

// a glide's window, whose halves have sums x and y: the turn of the M out
// of the M glide, or the S out of the S glide, from the first half to the
// second, which a delay against the stimulus makes, and the amplitude the
// lock-in loses to it, given back. The delay is the window's place against
// the tone and the effect's own delay at that frequency, which changes
// little from one twelfth of an octave to the next: a window that turns
// 0.25 more than the window before it explains, or whose halves differ by
// 10 percent, counts as disturbed. The M glide's M out, which the effect
// leaves as it is without the monitor, times the glide.
static void chirp_turn(struct s3d_meas *m, const double *x, const double *y) {
  struct s3d_win *w = &m->win[m->wcur];
  double n = w->rlen, nh = w->rlen / 2, sg = m->wcur < S3D_BINS ? 1 : -1;
  double u[2], v[2], a1, a2, t, f, want, noise, ref;
  int k, ch, bin = m->wcur % S3D_BINS;

  for (k = 0; k < 2; k++) {
    u[k] = (x[k] + sg * x[k + 2]) / nh;
    v[k] = (y[k] + sg * y[k + 2]) / (n - nh);
  }
  a1 = sqrt(u[0] * u[0] + u[1] * u[1]);
  a2 = sqrt(v[0] * v[0] + v[1] * v[1]);
  t = atan2(u[1] * v[0] - u[0] * v[1], u[0] * v[0] + u[1] * v[1]);
  // the turn a frame is -glide d, where d is how late the tone comes in
  // recorded frames: as late as in the window before, and the timing's
  // frames earlier where the windows were placed again
  if (bin == 0)
    m->late = m->timed ? m->dly : 0;
  else if (bin == CHIRP_TIME_B + 2 && m->timed)
    m->late -= m->dly;
  want = -w->glide * m->late * n / 2;
  noise = 2 * m->sigma / sqrt(nh);
  // a main path 14 dB under the reference's, as the S of the monitor, has
  // too much of a phase of its own: the window turns as the timing says
  ref = AMP * (m->wcur < S3D_BINS ? m->cref_mm[bin] : m->cref_ss[bin]);
  if (m->run[m->cur].slot && a1 + a2 < 0.2 * ref)
    t = want;
  else if (a1 + a2 >= 60 * noise) {
    if ((fabs(a1 - a2) > 0.1 * (a1 + a2) / 2 || fabs(t - want) > 0.25) &&
        !m->disturbed++)
      m->first_bad = m->wcur;
    if (w->glide > 0)
      m->late = -2 * t / (n * w->glide);
  }
  // a tone that turns by 2t / n a frame sums to n sin(t / n) / sin(t) of
  // what a steady one would
  if (fabs(t) > 1e-9 && fabs(t) < 1.5) {
    f = n * sin(t / n) / sin(t);
    for (ch = 0; ch < 2; ch++) {
      w->zr[0][ch] = (float)(w->zr[0][ch] * f);
      w->zi[0][ch] = (float)(w->zi[0][ch] * f);
    }
  }
  if (m->wcur < S3D_BINS && bin >= CHIRP_TIME_A && bin <= CHIRP_TIME_B) {
    m->dsum += 2 * t / n * w->glide;
    m->dwt += (double)w->glide * w->glide;
    if (bin == CHIRP_TIME_B && m->dwt > 0 &&
        fabs(m->dsum / m->dwt) < 0.01 * m->rate_rec)
      chirp_align(m, -m->dsum / m->dwt);
  }
}

// A sin(wn + p) gives sums of A n/2 cos(p) over sin(wn) and A n/2 sin(p)
// over cos(wn): A e^(jp), turned back by the stimulus's own phase
static void window_end(struct s3d_meas *m) {
  struct s3d_win *w = &m->win[m->wcur];
  double g = 2.0 / w->rlen, a, b, c, s, x[4], y[4];
  int j, ch, chirp = m->seg[w->seg].chirp;

  check_halves(m);
  if (chirp) {
    // the halves and the whole without the glide's image
    for (j = 0; j < 4; j++) {
      x[j] = m->half[j];
      y[j] = m->acc[0][j] - m->half[j];
    }
    unimage(x, m->s2h[0], m->s2h[1], w->rlen / 2);
    unimage(y, m->s2[0] - m->s2h[0], m->s2[1] - m->s2h[1],
            w->rlen - w->rlen / 2);
    unimage(m->acc[0], m->s2[0], m->s2[1], w->rlen);
  }
  for (j = 0; j < 2; j++) {
    c = cos(w->psi[j]);
    s = sin(w->psi[j]);
    for (ch = 0; ch < 2; ch++) {
      a = m->acc[j][2 * ch + 1] * g;
      b = m->acc[j][2 * ch] * g;
      w->zr[j][ch] = (float)(a * c + b * s);
      w->zi[j][ch] = (float)(b * c - a * s);
    }
  }
  if (chirp)
    chirp_turn(m, x, y);
}

// the median of n block powers
static double median(const float *v, int n) {
  float s[S3D_QUIET], x;
  int i, j;

  if (n <= 0)
    return 0;
  for (i = 0; i < n; i++) {
    x = v[i];
    for (j = i; j > 0 && s[j - 1] > x; j--)
      s[j] = s[j - 1];
    s[j] = x;
  }
  return s[n / 2];
}

// a quiet block's power, into the last S3D_QUIET
static void quiet_add(struct s3d_meas *m, double e) {
  m->quiet[m->quiet_at] = (float)e;
  m->quiet_at = (m->quiet_at + 1) % S3D_QUIET;
  if (m->nquiet < S3D_QUIET)
    m->nquiet++;
}

static void step_end(struct s3d_meas *m, struct s3d_run *r);
static void check_steps(struct s3d_meas *m);

int s3d_take(struct s3d_meas *m, const s16 *pcm, u16 n) {
  const struct s3d_seg *s;
  u32 blk = m->rate_rec / 1000, start;
  double l, r, e, t, thr;
  u16 i, a;
  int j;

  for (i = 0; i < n; i++, m->rpos++) {
    l = pcm[2 * i] / 32768.0;
    r = pcm[2 * i + 1] / 32768.0;
    a = (u16)(pcm[2 * i] < 0 ? -(long)pcm[2 * i] : pcm[2 * i]);
    if (a > m->peak)
      m->peak = a;
    a = (u16)(pcm[2 * i + 1] < 0 ? -(long)pcm[2 * i + 1] : pcm[2 * i + 1]);
    if (a > m->peak)
      m->peak = a;
    switch (m->rstate) {
    case R_NOISE:
    case R_ONSET:
      // 1 ms blocks, each without its own mean, so that a click or a step
      // as the DAC starts or the mixer changes counts only in its blocks
      m->bl[0] += l;
      m->bl[1] += r;
      m->bq[0] += l * l;
      m->bq[1] += r * r;
      if (++m->bn < blk)
        break;
      e = 0;
      for (j = 0; j < 2; j++) {
        t = m->bl[j] / m->bn;
        e += m->bq[j] / m->bn - t * t;
        m->bl[j] = m->bq[j] = 0;
      }
      m->bn = 0;
      start = m->bstart;
      m->bstart = m->rpos + 1;
      if (m->rstate == R_NOISE) {
        // the run starts with 250 ms of silence: the floor is the median
        // block of the first 50 ms, which a few loud ones don't move
        quiet_add(m, e);
        if (m->nquiet >= 50) {
          m->e0 = median(m->quiet, m->nquiet);
          m->rstate = R_ONSET;
        }
        break;
      }
      // the burst: a millisecond well over the floor, and nine more after
      // it, where a click would die away
      thr = 100 * m->e0;
      if (thr < 1e-5)
        thr = 1e-5;
      if (!m->confirm) {
        if (e > thr) {
          m->cand = start;
          m->confirm = 1;
        } else {
          quiet_add(m, e);
        }
      } else if (e > thr / 4) {
        if (++m->confirm >= 10) {
          // the floor from the first 50 ms or the blocks just before the
          // burst, whichever is louder, which digital zeros can't fake
          e = median(m->quiet, m->nquiet);
          if (e < m->e0)
            e = m->e0;
          m->sigma = sqrt(e / 2);
          if (m->sigma < 0.29 / 32768)
            m->sigma = 0.29 / 32768; // 16-bit samples have at least this
          m->ron = m->cand;
          place_windows(m);
          m->rstate = R_ANALYZE;
        }
      } else {
        m->confirm = 0;
      }
      if (m->rpos > m->rate_rec * 5)
        m->rstate = R_FAIL;
      break;
    case R_ANALYZE:
      if (m->rpos < m->win[m->wcur].rstart)
        break;
      if (!m->wn)
        window_start(m);
      s = &m->seg[m->win[m->wcur].seg];
      for (j = 0; j < 2; j++) {
        if (!s->t[j].hz)
          continue;
        m->acc[j][0] += l * m->pc[j];
        m->acc[j][1] += l * m->ps[j];
        m->acc[j][2] += r * m->pc[j];
        m->acc[j][3] += r * m->ps[j];
        if (!j && s->chirp) {
          m->s2[0] += m->pc[0] * m->pc[0] - m->ps[0] * m->ps[0];
          m->s2[1] += 2 * m->pc[0] * m->ps[0];
        }
        t = m->pc[j] * m->wc[j] - m->ps[j] * m->ws[j];
        m->ps[j] = m->ps[j] * m->wc[j] + m->pc[j] * m->ws[j];
        m->pc[j] = t;
        if (!j && m->vs != 0) {
          t = m->wc[0] * m->vc - m->ws[0] * m->vs;
          m->ws[0] = m->ws[0] * m->vc + m->wc[0] * m->vs;
          m->wc[0] = t;
        }
        if ((m->wn & 1023) == 1023) {
          t = 1.0 / sqrt(m->pc[j] * m->pc[j] + m->ps[j] * m->ps[j]);
          m->pc[j] *= t;
          m->ps[j] *= t;
          t = 1.0 / sqrt(m->wc[j] * m->wc[j] + m->ws[j] * m->ws[j]);
          m->wc[j] *= t;
          m->ws[j] *= t;
        }
      }
      if (++m->wn == m->win[m->wcur].rlen / 2) {
        memcpy(m->half, m->acc[0], sizeof(m->half));
        m->s2h[0] = m->s2[0];
        m->s2h[1] = m->s2[1];
      }
      if (m->wn >= m->win[m->wcur].rlen) {
        window_end(m);
        m->wn = 0;
        if (++m->wcur >= m->nwin) {
          m->rstate = R_DONE;
          if (m->run[m->cur].kind == S3D_STEP) {
            step_end(m, &m->run[m->cur]);
            check_steps(m);
          }
        }
      }
      break;
    }
  }
  return m->rstate == R_DONE || m->rstate == R_FAIL;
}

// tone j of window w in channel ch, and its M, (L + R) / 2, and S,
// (L - R) / 2
static struct cx z_ch(const struct s3d_win *w, int j, int ch) {
  struct cx z;

  z.re = w->zr[j][ch];
  z.im = w->zi[j][ch];
  return z;
}

static struct cx z_mid(const struct s3d_win *w, int j) {
  struct cx z;

  z.re = (w->zr[j][0] + w->zr[j][1]) / 2;
  z.im = (w->zi[j][0] + w->zi[j][1]) / 2;
  return z;
}

static struct cx z_side(const struct s3d_win *w, int j) {
  struct cx z;

  z.re = (w->zr[j][0] - w->zr[j][1]) / 2;
  z.im = (w->zi[j][0] - w->zi[j][1]) / 2;
  return z;
}

static double z_abs(struct cx z) { return sqrt(z.re * z.re + z.im * z.im); }

static double z_deg(struct cx z) { return atan2(z.im, z.re) * 180 / PI; }

// --- the boost ---------------------------------------------------------------

static int ok(const struct s3d_run *r) {
  return r->result != 0xFF && !(r->result & (S3D_NOSIGNAL | S3D_SHORT));
}

// chirp run r's S>S against its own M>M at hz, as a complex H, from the
// twelfths of an octave on either side; 0 where it has no values there
static int chirp_h(const struct s3d_meas *m, const struct s3d_run *r, double hz,
                   double *re, double *im) {
  const struct s3d_chirp *c = chirp_of(m, r);
  double x, g[2], p[2], a;
  int k, j;

  if (!c || !ok(r) || hz <= 0)
    return 0;
  x = 12 * log(hz / s3d_bin_hz(0)) / log(2.0);
  k = (int)floor(x);
  if (k < 0 || k >= S3D_BINS - 1)
    return 0;
  x -= k;
  for (j = 0; j < 2; j++) {
    if (!has(c->db[1][k + j]) || !has(c->ph[0][k + j]))
      return 0;
    g[j] = c->db[1][k + j] - (has(c->db[0][k + j]) ? c->db[0][k + j] : 0);
    p[j] = c->ph[0][k + j];
  }
  a = (p[0] + wrap(p[1] - p[0]) * x) * PI / 180;
  x = pow(10.0, (g[0] + (g[1] - g[0]) * x) / 20);
  *re = x * cos(a);
  *im = x * sin(a);
  return 1;
}

// the boost at 1 kHz with the limit off, B in S>S = 1 + B, from the sweep
// or chirp run with the same registers but 50h bit 0, or else one with
// the same 50h and 52h, since on the card 54h-5Ah don't change it with
// the limit off; 0 if there's none
static int boost_ref(const struct s3d_meas *m, const struct s3d_run *r,
                     float *re, float *im) {
  const struct s3d_run *s;
  u8 r50 = (u8)(r->reg[S3D_R50] & ~1);
  double g, ph, hr, hi;
  int i, best = -1, same;

  *re = *im = 0;
  if ((r50 & 0x0C) != 0x0C)
    return 0;
  for (i = 0; i < m->nruns; i++) {
    s = &m->run[i];
    if (!ok(s) || s->reg[S3D_R50] != r50 || s->reg[S3D_R52] != r->reg[S3D_R52])
      continue;
    if (s->kind == S3D_SWEEP) {
      if (!has(s->u.sw.db[1][F1K]) || !has(s->u.sw.ph[0][F1K]))
        continue;
    } else if (!chirp_h(m, s, 1000, &hr, &hi)) {
      continue;
    }
    same = !memcmp(s->reg + S3D_R54, r->reg + S3D_R54, S3D_REGS - S3D_R54);
    if (best < 0 || (same && memcmp(m->run[best].reg + S3D_R54,
                                    r->reg + S3D_R54, S3D_REGS - S3D_R54)))
      best = i;
  }
  if (best < 0)
    return 0;
  s = &m->run[best];
  if (s->kind == S3D_SWEEP) {
    g = pow(10.0, s->u.sw.db[1][F1K] / 20);
    ph = s->u.sw.ph[0][F1K] * PI / 180;
    hr = g * cos(ph);
    hi = g * sin(ph);
  } else {
    chirp_h(m, s, 1000, &hr, &hi);
  }
  *re = (float)(hr - 1);
  *im = (float)hi;
  return 1;
}

// the boost's own gain in dB, a in |1 + a B| = S>S with a at least 0,
// from S>S in dB; -60 for a boost that is off
static float boost_db(double ss, double bre, double bim) {
  double b2 = bre * bre + bim * bim, g, d, a;

  if (!has(ss) || b2 < 1e-6)
    return S3D_FLOOR;
  g = pow(10.0, ss / 20);
  d = bre * bre - b2 * (1 - g * g);
  a = d > 0 ? (-bre + sqrt(d)) / b2 : 0;
  return (float)(a > 1e-3 ? db(a) : -60.0);
}

// n values of S>S as the boost's gain, into out
static void to_boost(const float *ss, int n, double bre, double bim,
                     float *out) {
  int k;

  for (k = 0; k < n; k++)
    out[k] = boost_db(ss[k], bre, bim);
}

// --- the report -------------------------------------------------------------

static void say(struct s3d_meas *m, const char *line) {
  if (m->out)
    m->out(m->ctx, line);
}

// "  4  54=0F b7        0C 3F 0F 95 94 80  " for run i, or blanks
static void run_head(const struct s3d_meas *m, int i, char *out) {
  const struct s3d_run *r = &m->run[i];

  if (i < 0) {
    sprintf(out, "%39s", "");
    return;
  }
  sprintf(out, "%3d  %-13s  %02X %02X %02X %02X %02X %02X  ", i, r->name,
          r->reg[0], r->reg[1], r->reg[2], r->reg[3], r->reg[4], r->reg[5]);
}

// dB in six columns, without -0.0
static void cell(char *out, double v) {
  if (!has(v)) {
    strcat(out, "     .");
    return;
  }
  if (v < -99.9)
    v = -99.9;
  sprintf(out + strlen(out), "%+6.1f", tidy(v));
}

// degrees in six columns
static void cell_deg(char *out, double v) {
  if (!has(v))
    strcat(out, "     .");
  else
    sprintf(out + strlen(out), "%+6.0f", fabs(v) < 0.5 ? 0.0 : v);
}

// the boost's gain in six columns, off under OFF_DB
static void cell_boost(char *out, double v) {
  if (has(v) && v < OFF_DB)
    strcat(out, "   off");
  else
    cell(out, v);
}

// the values that the plan's runs give a step setting (0 every tone
// lower, 1 the S after the step down, 2 the M's frequency) other than 0,
// each once, from low to high, into v: how many
static int step_values(const struct s3d_meas *m, int which, u16 *v) {
  int i, j, n = 0;
  u16 x;

  for (i = 0; i < m->nruns; i++) {
    x = which == 0   ? m->run[i].att
        : which == 1 ? m->run[i].drop
                     : m->run[i].mhz;
    for (j = 0; j < n && v[j] != x; j++)
      ;
    if (!x || j < n)
      continue;
    for (j = n++; j > 0 && v[j - 1] > x; j--)
      v[j] = v[j - 1];
    v[j] = x;
  }
  return n;
}

// "a, b and c" of n values, each between pre and post, after out
static void step_list(char *out, const u16 *v, int n, const char *pre,
                      const char *post) {
  int i;

  for (i = 0; i < n; i++) {
    strcat(out, !i ? "" : i < n - 1 ? ", " : " and ");
    sprintf(out + strlen(out), "%s%u%s", pre, v[i], post);
  }
}

// what the step runs of the plan change besides the registers: the
// level of every tone, the S after the step down and the M's frequency
static void step_notes(struct s3d_meas *m) {
  char line[256];
  u16 v[S3D_MAX_RUNS];
  int n;

  if ((n = step_values(m, 0, v)) > 0) {
    strcpy(line, "in the runs named with ");
    step_list(line, v, n, "-", "");
    strcat(line, ", every tone is that many dB lower");
    say(m, line);
  }
  if ((n = step_values(m, 1, v)) > 0) {
    strcpy(line, "the runs named ");
    step_list(line, v, n, "W", "");
    strcat(line, " step the S back to that many dB under the M after 2 s, "
                 "instead of 12");
    say(m, line);
  }
  if ((n = step_values(m, 2, v)) > 0) {
    strcpy(line, "in the runs named L M with a frequency, the M tone is at ");
    step_list(line, v, n, "", " Hz");
    strcat(line, " instead of 400 Hz");
    say(m, line);
  }
}

static void table_head(struct s3d_meas *m, int kind) {
  char line[256];
  int k;

  say(m, "");
  strcpy(line, "run  name           50 52 54 56 58 5A  ");
  switch (kind) {
  case S3D_RATIO:
    say(m, "ratio runs: 400 Hz in M at -24 dBFS, and 1 kHz in S at a ratio "
           "to it");
    strcat(line, "S/M dB  ");
    for (k = 0; k < 5; k++)
      sprintf(line + strlen(line), "%+6d", ratio_db[k]);
    break;
  case S3D_BAND:
    say(m, "band runs: S at each frequency over 400 Hz in M, both at -24 "
           "dBFS; S>S, and the M>M of the 400 Hz tone");
    strcat(line, "path    ");
    for (k = 0; k < S3D_FREQS; k++)
      sprintf(line + strlen(line), "%6s", freq_name[k]);
    break;
  case S3D_PAN:
    say(m, "pan runs: 1 kHz at -18 dBFS panned from the left (0) to the "
           "right (90 degrees): where it comes out, under 0 or over 90 past a "
           "speaker, and its level");
    strcat(line, "pan in  ");
    for (k = 0; k < S3D_PANS; k++)
      sprintf(line + strlen(line), "%6.1f", 22.5 * k);
    break;
  case S3D_CHIRP:
    say(m, "chirp runs: a tone that glides from 50 Hz to 12.8 kHz in M, then "
           "in S, read by twelfths of an octave as a sweep run's tones are");
    strcat(line, "      Hz   M>M   S>S   deg   M>S   deg   S>M   deg");
    break;
  case S3D_STEP:
    say(m, "step runs: 1 kHz in S steps from -12 to 0 dB re 400 Hz in M at 0 "
           "ms, and back after 2 s; the boost's own gain in dB (0 is as with "
           "the limit off), or S>S where the boost isn't known");
    say(m, "in 20 ms windows to 500 ms, then in 100 ms windows to 1.8 s after "
           "the step up and to 3 s after the step down");
    step_notes(m);
    strcat(line, "ms      ");
    for (k = 0; k < S3D_FINE; k++)
      sprintf(line + strlen(line), "%6d", 20 * k);
    say(m, line);
    sprintf(line, "%39s%-8s", "", "ms");
    for (k = 0; k < S3D_COARSE_DN; k++)
      sprintf(line + strlen(line), "%6d", 500 + 100 * k);
    break;
  default:
    strcat(line, "path    ");
    for (k = 0; k < S3D_FREQS; k++)
      sprintf(line + strlen(line), "%6s", freq_name[k]);
  }
  say(m, line);
}

void s3d_header(struct s3d_meas *m, u32 rate_play, u32 rate_rec,
                const char *info) {
  char line[256];
  int s = s3d_seconds(m);

  m->rate_play = rate_play;
  m->rate_rec = rate_rec;
  say(m, "ess3d measure: the 3-D effect, recorded from its own output "
         "(record source 7)");
  if (info && info[0])
    say(m, info);
  sprintf(line, "plan: %s, %d runs, about %d min %02d s", plan_name[m->plan],
          m->nruns, s / 60, s % 60);
  say(m, line);
  sprintf(line, "play %lu Hz on Audio 2, record %lu Hz on Audio 1",
          (unsigned long)rate_play, (unsigned long)rate_rec);
  say(m, line);
  say(m, "gains are in dB relative to run 0, which has the effect off");
  say(m, "M: a tone the same in both channels, S: a tone in opposite phase "
         "in the two");
  say(m, "M>S is the S out of an M tone relative to run 0's M>M, S>M the M "
         "out of an S tone relative to run 0's S>S");
  say(m, "S>S deg is the phase the effect adds to S against M; M>S deg and "
         "S>M deg are against the direct path of the same tone");
  say(m, ". is under the noise floor; M>S and S>M are left out where every "
         "value is");
  if (m->run[0].kind == S3D_SWEEP)
    table_head(m, S3D_SWEEP);
}

// a row of n values: dB, degrees (ROW_DEG) or the boost (ROW_BOOST)
#define ROW_DB 0
#define ROW_DEG 1
#define ROW_BOOST 2

static void row(struct s3d_meas *m, int i, const char *label, const float *v,
                int n, int how) {
  char line[256];
  int k;

  run_head(m, i, line);
  sprintf(line + strlen(line), "%-8s", label);
  for (k = 0; k < n; k++)
    if (how == ROW_DEG)
      cell_deg(line, v[k]);
    else if (how == ROW_BOOST)
      cell_boost(line, v[k]);
    else
      cell(line, v[k]);
  say(m, line);
}

static void sweep_lines(struct s3d_meas *m, int i) {
  struct s3d_run *r = &m->run[i];
  int p, k, any, turned;
  static const char *const deg_name[3] = {"S>S deg", "M>S deg", "S>M deg"};

  for (p = 0; p < S3D_PATHS; p++) {
    any = turned = 0;
    for (k = 0; k < S3D_FREQS; k++) {
      any |= has(r->u.sw.db[p][k]);
      if (p >= 1)
        turned |= has(r->u.sw.ph[p - 1][k]) && fabs(r->u.sw.ph[p - 1][k]) >= 1;
    }
    if (p >= 2 && !any)
      continue;
    row(m, p ? -1 : i, path_name[p], r->u.sw.db[p], S3D_FREQS, ROW_DB);
    // the phase of S in every run but the reference, where it's the
    // zero, and of each cross term that is there
    if ((p == 1 && i && turned) || p >= 2)
      row(m, -1, deg_name[p - 1], r->u.sw.ph[p - 1], S3D_FREQS, ROW_DEG);
  }
}

static void band_lines(struct s3d_meas *m, int i) {
  struct s3d_run *r = &m->run[i];

  row(m, i, "S>S", r->u.sw.db[1], S3D_FREQS, ROW_DB);
  row(m, -1, "M>M 400", r->u.sw.db[0], S3D_FREQS, ROW_DB);
}

static void pan_lines(struct s3d_meas *m, int i) {
  struct s3d_run *r = &m->run[i];

  row(m, i, "out deg", r->u.pa.deg, S3D_PANS, ROW_DEG);
  row(m, -1, "level", r->u.pa.lev, S3D_PANS, ROW_DB);
}

// the boost's gain where B is known, or else S>S
static void step_lines(struct s3d_meas *m, int i) {
  struct s3d_run *r = &m->run[i];
  float up[S3D_UP], dn[S3D_DN], st[3];
  int b = r->u.st.b_re != 0 || r->u.st.b_im != 0;
  int how = b ? ROW_BOOST : ROW_DB;
  char line[256];

  memcpy(up, r->u.st.up, sizeof(up));
  memcpy(dn, r->u.st.dn, sizeof(dn));
  memcpy(st, r->u.st.steady, sizeof(st));
  if (b) {
    to_boost(r->u.st.up, S3D_UP, r->u.st.b_re, r->u.st.b_im, up);
    to_boost(r->u.st.dn, S3D_DN, r->u.st.b_re, r->u.st.b_im, dn);
    to_boost(r->u.st.steady, 3, r->u.st.b_re, r->u.st.b_im, st);
  }
  row(m, i, b ? "boost up" : "S>S up", up, S3D_FINE, how);
  row(m, -1, "", up + S3D_FINE, S3D_COARSE_UP, how);
  row(m, -1, b ? "boost dn" : "S>S dn", dn, S3D_FINE, how);
  row(m, -1, "", dn + S3D_FINE, S3D_COARSE_DN, how);
  run_head(m, -1, line);
  sprintf(line + strlen(line), "steady: low %+.1f, high %+.1f, low again %+.1f",
          tidy(st[0]), tidy(st[1]), tidy(st[2]));
  if (b)
    sprintf(line + strlen(line), "; S>S at the high level %+.1f",
            tidy(r->u.st.steady[1]));
  say(m, line);
}

// a chirp run: a line for each twelfth of an octave
static void chirp_lines(struct s3d_meas *m, int i) {
  const struct s3d_chirp *c;
  char line[256];
  int k, p;

  run_head(m, i, line);
  line[strlen(line) - 2] = 0;
  say(m, line);
  c = chirp_of(m, &m->run[i]);
  if (!c)
    return;
  for (k = 0; k < S3D_BINS; k += m->run[i].brief ? 4 : 1) {
    sprintf(line, "%39s%8.0f", "", s3d_bin_hz(k));
    cell(line, c->db[0][k]);
    for (p = 1; p < S3D_PATHS; p++) {
      cell(line, c->db[p][k]);
      cell_deg(line, c->ph[p - 1][k]);
    }
    say(m, line);
  }
}

static void ratio_lines(struct s3d_meas *m, int i) {
  struct s3d_run *r = &m->run[i];
  float b[5];

  row(m, i, "S>S 1k", r->u.ra.ss, 5, ROW_DB);
  row(m, -1, "M>M 400", r->u.ra.mm, 5, ROW_DB);
  if (r->u.ra.b_re != 0 || r->u.ra.b_im != 0) {
    to_boost(r->u.ra.ss, 5, r->u.ra.b_re, r->u.ra.b_im, b);
    row(m, -1, "boost", b, 5, ROW_BOOST);
  }
}

// noise of the M or S of one window of n frames, against an amplitude
static double floor_db(const struct s3d_meas *m, u16 n, double amp) {
  // (L + R) / 2 has half the noise power of one channel, and the
  // amplitude over n frames picks up 2 / sqrt(n) of it
  return db(m->sigma * sqrt(0.5) * 2.0 / sqrt((double)n) / amp);
}

// a gain against run 0's, or S3D_FLOOR under the floor: 10 dB over it, so
// noise passes for a value about once in 20,000 values
static float rel(double g, double ref, double fl) {
  double v = db(g / ref);

  return v < fl + 10 ? S3D_FLOOR : (float)v;
}

static int sweep_end(struct s3d_meas *m, struct s3d_run *r) {
  const struct s3d_win *wm, *ws;
  struct cx mo_m, so_m, mo_s, so_s;
  double fl, turn;
  int k;

  for (k = 0; k < S3D_FREQS; k++) {
    wm = &m->win[k];
    ws = &m->win[S3D_FREQS + k];
    mo_m = z_mid(wm, 0);
    so_m = z_side(wm, 0);
    mo_s = z_mid(ws, 0);
    so_s = z_side(ws, 0);
    // the S of the S tone against the M of the M tone: the onset's error
    // is the same for both, and drops out
    turn = wrap(z_deg(so_s) - z_deg(mo_m));
    if (m->cur == 0) {
      // the reference: no signal through the chip is no measurement
      if (z_abs(mo_m) / AMP < 1e-3 || z_abs(so_s) / AMP < 1e-3)
        return S3D_NOSIGNAL;
      m->ref_mm[k] = (float)(z_abs(mo_m) / AMP);
      m->ref_ss[k] = (float)(z_abs(so_s) / AMP);
      m->ref_ph[k] = (float)turn;
    }
    fl = floor_db(m, wm->rlen, AMP * m->ref_mm[k]);
    r->u.sw.db[0][k] = rel(z_abs(mo_m) / AMP, m->ref_mm[k], fl);
    r->u.sw.db[2][k] = rel(z_abs(so_m) / AMP, m->ref_mm[k], fl);
    fl = floor_db(m, ws->rlen, AMP * m->ref_ss[k]);
    r->u.sw.db[1][k] = rel(z_abs(so_s) / AMP, m->ref_ss[k], fl);
    r->u.sw.db[3][k] = rel(z_abs(mo_s) / AMP, m->ref_ss[k], fl);
    r->u.sw.ph[0][k] = has(r->u.sw.db[1][k]) && has(r->u.sw.db[0][k])
                           ? (float)wrap(turn - m->ref_ph[k])
                           : S3D_FLOOR;
    r->u.sw.ph[1][k] = has(r->u.sw.db[2][k]) && has(r->u.sw.db[0][k])
                           ? (float)wrap(z_deg(so_m) - z_deg(mo_m))
                           : S3D_FLOOR;
    r->u.sw.ph[2][k] = has(r->u.sw.db[3][k]) && has(r->u.sw.db[1][k])
                           ? (float)wrap(z_deg(mo_s) - z_deg(so_s))
                           : S3D_FLOOR;
  }
  return S3D_OK;
}

// a chirp run, by twelfths of an octave: the windows of the glide in M,
// then of the one in S, read as a sweep run's tones are, against the
// first chirp run (run 0 of the chirp plan)
static int chirp_end(struct s3d_meas *m, struct s3d_run *r) {
  const struct s3d_win *wm, *ws;
  struct s3d_chirp *c;
  struct cx mo_m, so_m, mo_s, so_s;
  double fl, turn;
  int k;

  c = chirp_of(m, r);
  if (!c || m->nwin < 2 * S3D_BINS)
    return S3D_OK;
  for (k = 0; k < S3D_BINS; k++) {
    wm = &m->win[k];
    ws = &m->win[S3D_BINS + k];
    mo_m = z_mid(wm, 0);
    so_m = z_side(wm, 0);
    mo_s = z_mid(ws, 0);
    so_s = z_side(ws, 0);
    turn = wrap(z_deg(so_s) - z_deg(mo_m));
    if (r->slot == 0) {
      if (z_abs(mo_m) / AMP < 1e-3 || z_abs(so_s) / AMP < 1e-3)
        return S3D_NOSIGNAL;
      m->cref_mm[k] = (float)(z_abs(mo_m) / AMP);
      m->cref_ss[k] = (float)(z_abs(so_s) / AMP);
      m->cref_ph[k] = (float)turn;
    }
    fl = floor_db(m, wm->rlen, AMP * m->cref_mm[k]);
    c->db[0][k] = rel(z_abs(mo_m) / AMP, m->cref_mm[k], fl);
    c->db[2][k] = rel(z_abs(so_m) / AMP, m->cref_mm[k], fl);
    fl = floor_db(m, ws->rlen, AMP * m->cref_ss[k]);
    c->db[1][k] = rel(z_abs(so_s) / AMP, m->cref_ss[k], fl);
    c->db[3][k] = rel(z_abs(mo_s) / AMP, m->cref_ss[k], fl);
    c->ph[0][k] = has(c->db[1][k]) && has(c->db[0][k])
                      ? (float)wrap(turn - m->cref_ph[k])
                      : S3D_FLOOR;
    c->ph[1][k] = has(c->db[2][k]) && has(c->db[0][k])
                      ? (float)wrap(z_deg(so_m) - z_deg(mo_m))
                      : S3D_FLOOR;
    c->ph[2][k] = has(c->db[3][k]) && has(c->db[1][k])
                      ? (float)wrap(z_deg(mo_s) - z_deg(so_s))
                      : S3D_FLOOR;
  }
  return S3D_OK;
}

static void band_end(struct s3d_meas *m, struct s3d_run *r) {
  const struct s3d_win *w;
  double fl;
  int k, p;

  for (k = 0; k < S3D_FREQS; k++) {
    w = &m->win[k];
    fl = floor_db(m, w->rlen, AMP_M * m->ref_ss[k]);
    r->u.sw.db[1][k] = rel(z_abs(z_side(w, 1)) / AMP_M, m->ref_ss[k], fl);
    fl = floor_db(m, w->rlen, AMP_M * m->ref_mm[F400]);
    r->u.sw.db[0][k] = rel(z_abs(z_mid(w, 0)) / AMP_M, m->ref_mm[F400], fl);
    r->u.sw.db[2][k] = r->u.sw.db[3][k] = S3D_FLOOR;
    for (p = 0; p < 3; p++)
      r->u.sw.ph[p][k] = S3D_FLOOR;
  }
}

// where a panned tone comes out: the in-phase parts of both channels
// against the stronger one, so a channel in opposite phase puts it past
// the speaker on the other side
static void pan_end(struct s3d_meas *m, struct s3d_run *r) {
  const struct s3d_win *w;
  struct cx zl, zr, u;
  double al, ar, xl, xr, g = (m->ref_mm[F1K] + m->ref_ss[F1K]) / 2;
  int k;

  for (k = 0; k < S3D_PANS; k++) {
    w = &m->win[k];
    zl = z_ch(w, 0, 0);
    zr = z_ch(w, 0, 1);
    al = z_abs(zl);
    ar = z_abs(zr);
    u = al >= ar ? zl : zr;
    if (al < ar)
      al = ar;
    u.re /= al > 0 ? al : 1;
    u.im /= al > 0 ? al : 1;
    xl = zl.re * u.re + zl.im * u.im;
    xr = zr.re * u.re + zr.im * u.im;
    r->u.pa.lev[k] =
        rel(sqrt(z_abs(zl) * z_abs(zl) + z_abs(zr) * z_abs(zr)) / AMP, g,
            floor_db(m, w->rlen, AMP * g));
    r->u.pa.deg[k] =
        has(r->u.pa.lev[k]) ? (float)(atan2(xr, xl) * 180 / PI) : S3D_FLOOR;
  }
}

// S>S at 1 kHz in window w, where the S tone has amplitude a
static float step_db(const struct s3d_meas *m, int w, double a) {
  double fl = floor_db(m, m->win[w].rlen, a * m->ref_ss[F1K]);

  return rel(z_abs(z_side(&m->win[w], 1)) / a, m->ref_ss[F1K], fl);
}

static void step_end(struct s3d_meas *m, struct s3d_run *r) {
  double g = AMP_M * pow(10.0, -r->att / 20.0), a = g * pow(10.0, -12 / 20.0);
  double b = g * pow(10.0, -drop_db(r) / 20.0);
  int k;

  for (k = 0; k < S3D_UP; k++)
    r->u.st.up[k] = step_db(m, W_UP + k, g);
  for (k = 0; k < S3D_DN; k++)
    r->u.st.dn[k] = step_db(m, W_DOWN + k, b);
  r->u.st.steady[0] = step_db(m, W_LOW, a);
  r->u.st.steady[1] = step_db(m, W_HIGH, g);
  r->u.st.steady[2] = step_db(m, W_END, b);
  boost_ref(m, r, &r->u.st.b_re, &r->u.st.b_im);
}

// whether S>S moved from v0 to v1 in ms faster than the limit can move
// it, 257.5 dB a second, with 2 dB to spare
static int too_fast(double v0, double v1, double ms) {
  return has(v0) && has(v1) && fabs(v1 - v0) > 0.2575 * ms + 2;
}

// in a step run, S>S at 1 kHz moves no faster than the limit moves the
// boost, so a window that jumps further from the one before, or from the
// steady level that holds to 20 ms before the step, is where the
// recording or the playback skipped and the step came early or late
static void check_steps(struct s3d_meas *m) {
  const struct s3d_run *r = &m->run[m->cur];
  const float *v;
  double prev, at;
  int side, k, n;

  for (side = 0; side < 2; side++) {
    v = side ? r->u.st.dn : r->u.st.up;
    n = side ? S3D_DN : S3D_UP;
    prev = r->u.st.steady[side];
    at = -20;
    for (k = 0; k < n; k++) {
      if (too_fast(prev, v[k], traj_mid(k) - at) && !m->disturbed++)
        m->first_bad = (side ? W_DOWN : W_UP) + k;
      prev = v[k];
      at = traj_mid(k);
    }
  }
}

// where a run skipped, for its report
static void disturbed_line(struct s3d_meas *m) {
  const struct s3d_run *r = &m->run[m->cur];
  int k = m->first_bad;
  char line[256];

  strcpy(line, "     (the recording or the playback skipped in the window ");
  if (r->kind == S3D_STEP)
    sprintf(line + strlen(line), "%d ms after the step %s",
            traj_ms(k - (k >= W_DOWN ? W_DOWN : W_UP)),
            k >= W_DOWN ? "down" : "up");
  else if (r->kind == S3D_PAN)
    sprintf(line + strlen(line), "of the pan at %.1f degrees", 22.5 * k);
  else if (r->kind == S3D_CHIRP)
    sprintf(line + strlen(line), "of the %s glide at %.0f Hz",
            k < S3D_BINS ? "M" : "S", s3d_bin_hz(k % S3D_BINS));
  else
    sprintf(line + strlen(line), "of the %s tone at %s",
            k < S3D_FREQS ? "M" : "S", freq_name[k % S3D_FREQS]);
  if (m->disturbed > 1)
    sprintf(line + strlen(line), " and %d more", m->disturbed - 1);
  strcat(line, ": the values from there on may be off)");
  say(m, line);
}

int s3d_end(struct s3d_meas *m) {
  struct s3d_run *r = &m->run[m->cur];
  double a, fl;
  int k, res = S3D_OK;

  if (m->rstate == R_DONE) {
    switch (r->kind) {
    case S3D_RATIO:
      for (k = 0; k < 5; k++) {
        a = AMP_M * pow(10.0, ratio_db[k] / 20.0);
        fl = floor_db(m, m->win[k].rlen, a * m->ref_ss[F1K]);
        r->u.ra.ss[k] =
            rel(z_abs(z_side(&m->win[k], 1)) / a, m->ref_ss[F1K], fl);
        fl = floor_db(m, m->win[k].rlen, AMP_M * m->ref_mm[F400]);
        r->u.ra.mm[k] =
            rel(z_abs(z_mid(&m->win[k], 0)) / AMP_M, m->ref_mm[F400], fl);
      }
      boost_ref(m, r, &r->u.ra.b_re, &r->u.ra.b_im);
      break;
    case S3D_BAND:
      band_end(m, r);
      break;
    case S3D_PAN:
      pan_end(m, r);
      break;
    case S3D_STEP:
      step_end(m, r);
      break;
    case S3D_CHIRP:
      res = chirp_end(m, r);
      break;
    default:
      res = sweep_end(m, r);
    }
  } else {
    res = m->rstate == R_ANALYZE ? S3D_SHORT : S3D_NOSIGNAL;
  }
  if (res == S3D_OK && m->peak >= 32700)
    res |= S3D_CLIPPED;
  r->result = (u8)res;
  if (res & (S3D_NOSIGNAL | S3D_SHORT))
    return res;

  // the report: a new table where the kind of run changes
  if (r->kind != S3D_SWEEP &&
      (m->cur == 0 || m->run[m->cur - 1].kind != r->kind))
    table_head(m, r->kind);
  switch (r->kind) {
  case S3D_RATIO:
    ratio_lines(m, m->cur);
    break;
  case S3D_BAND:
    band_lines(m, m->cur);
    break;
  case S3D_PAN:
    pan_lines(m, m->cur);
    break;
  case S3D_STEP:
    step_lines(m, m->cur);
    break;
  case S3D_CHIRP:
    chirp_lines(m, m->cur);
    break;
  default:
    sweep_lines(m, m->cur);
  }
  if (res & S3D_CLIPPED)
    say(m, "     (a recorded sample reached full scale: the values may be "
           "too low)");
  if (m->disturbed)
    disturbed_line(m);
  return res;
}

int s3d_disturbed(const struct s3d_meas *m) { return m->disturbed; }

// a level in dBFS, from full scale 1, for a failed run's line
static void dbfs(char *out, double v) {
  if (v < 3.2e-5)
    strcat(out, "under -90");
  else
    sprintf(out + strlen(out), "%.0f", db(v));
}

void s3d_failed(struct s3d_meas *m, const char *why) {
  double e = median(m->quiet, m->nquiet);
  char line[256];

  run_head(m, m->cur, line);
  strcat(line, "failed: ");
  strncat(line, why, 100);
  // what the recording had: its noise, one channel, and its loudest
  strcat(line, " (noise ");
  dbfs(line, sqrt((e > m->e0 ? e : m->e0) / 2));
  strcat(line, " dBFS, loudest ");
  dbfs(line, m->peak / 32768.0);
  strcat(line, " dBFS)");
  say(m, line);
}

// --- the summary ------------------------------------------------------------

// a value of path p that the summary counts: over the floor, and for a
// cross path over CROSS_MIN, where it isn't the imbalance of the DAC and
// the ADC that the boost raises
static int counts(double v, int p) {
  return has(v) && (p < 2 || v > CROSS_MIN);
}

// a sweep, band or chirp run's values: dB by path and phases by path,
// each over n frequencies
struct vals {
  const float *db, *ph;
  int n;
};

#define DB(v, p, k) ((v)->db[(p) * (v)->n + (k)])
#define PH(v, q, k) ((v)->ph[(q) * (v)->n + (k)])

static int vals_of(const struct s3d_meas *m, const struct s3d_run *r,
                   struct vals *v) {
  if (r->kind == S3D_CHIRP) {
    if (!chirp_of(m, r))
      return 0;
    v->db = &chirp_of(m, r)->db[0][0];
    v->ph = &chirp_of(m, r)->ph[0][0];
    v->n = S3D_BINS;
  } else {
    v->db = &r->u.sw.db[0][0];
    v->ph = &r->u.sw.ph[0][0];
    v->n = S3D_FREQS;
  }
  return 1;
}

// frequency k of values v, after out
static void freq_text(const struct vals *v, int k, char *out) {
  if (v->n == S3D_FREQS)
    strcat(out, freq_name[k]);
  else
    sprintf(out + strlen(out), "%.0f Hz", s3d_bin_hz(k));
}

// the largest change of values a from b where both have a value, on the
// paths in mask (bit p for path p), its path and frequency; 0 if there's
// none
static int biggest(const struct vals *a, const struct vals *b, int mask,
                   double *change, int *path, int *f) {
  int p, k, found = 0;
  double d;

  for (p = 0; p < S3D_PATHS; p++)
    for (k = 0; k < a->n; k++) {
      if (!(mask & (1 << p)) || !counts(DB(a, p, k), p) ||
          !counts(DB(b, p, k), p))
        continue;
      d = DB(a, p, k) - DB(b, p, k);
      if (!found || fabs(d) > fabs(*change)) {
        *change = d;
        *path = p;
        *f = k;
        found = 1;
      }
    }
  return found;
}

// the largest change of phase q (0 S>S, 1 M>S, 2 S>M) of values a from b,
// and its frequency; 0 if there's none
static int biggest_turn(const struct vals *a, const struct vals *b, int q,
                        double *turn, int *f) {
  int k, found = 0;
  double d;

  for (k = 0; k < a->n; k++) {
    if (!has(PH(a, q, k)) || !has(PH(b, q, k)) ||
        !counts(DB(a, q + 1, k), q + 1) || !counts(DB(b, q + 1, k), q + 1))
      continue;
    d = wrap(PH(a, q, k) - PH(b, q, k));
    if (!found || fabs(d) > fabs(*turn)) {
      *turn = d;
      *f = k;
      found = 1;
    }
  }
  return found;
}

// a path that comes up from the floor in values a (appears), or goes
// under it: ", M>S appears, up to +3.5" or nothing
static void new_path(const struct vals *a, const struct vals *b, char *out) {
  int p, k, up, down;
  double most;

  for (p = 0; p < S3D_PATHS; p++) {
    up = down = 0;
    most = S3D_FLOOR;
    for (k = 0; k < a->n; k++) {
      if (counts(DB(a, p, k), p) && !counts(DB(b, p, k), p)) {
        up = 1;
        if (DB(a, p, k) > most)
          most = DB(a, p, k);
      }
      down |= !counts(DB(a, p, k), p) && counts(DB(b, p, k), p);
    }
    if (up)
      sprintf(out + strlen(out), ", %s appears, up to %+.1f", path_name[p],
              tidy(most));
    else if (down)
      sprintf(out + strlen(out), ", %s goes under %s", path_name[p],
              p < 2 ? "the floor" : "-15 dB");
  }
}

// the sweep, band and chirp runs against the run each varies
static void summary_runs(struct s3d_meas *m) {
  char line[256];
  double change, turn;
  int i, p, k;
  const struct s3d_run *r, *b;
  struct vals va, vb;

  say(m, "");
  say(m, "summary: the biggest change of each run from the run it varies, "
         "in dB, and of the phase of S, in degrees; M>S and S>M only over "
         "-15 dB");
  say(m, "run  name           50 52 54 56 58 5A  from  path  change  at");
  for (i = 1; i < m->nruns; i++) {
    r = &m->run[i];
    b = &m->run[r->base];
    if ((r->kind != S3D_SWEEP && r->kind != S3D_BAND && r->kind != S3D_CHIRP) ||
        r->base == i || b->kind != r->kind || !ok(r) || !ok(b) ||
        !vals_of(m, r, &va) || !vals_of(m, b, &vb))
      continue;
    run_head(m, i, line);
    sprintf(line + strlen(line), "%4d  ", r->base);
    if (!biggest(&va, &vb, 15, &change, &p, &k)) {
      strcat(line, "no value over the floor in both");
    } else if (fabs(change) < 0.1) {
      strcat(line, "no change over 0.1 dB");
    } else {
      sprintf(line + strlen(line), "%s  %+6.1f  ", path_name[p], tidy(change));
      freq_text(&va, k, line);
    }
    if (biggest_turn(&va, &vb, 0, &turn, &k) && fabs(turn) >= 5) {
      sprintf(line + strlen(line), ", S>S phase %+.0f at ", turn);
      freq_text(&va, k, line);
    }
    if (r->kind != S3D_BAND)
      new_path(&va, &vb, line);
    say(m, line);
  }
}

// with the monitor on, how much the registers change the width it makes
static void summary_monitor(struct s3d_meas *m) {
  char line[256];
  double change, turn, most = 0, most_turn = 0;
  int i, p, k, first = -1, last = -1;
  const struct s3d_run *r, *b;
  struct vals va, vb;

  for (i = 1; i < m->nruns; i++) {
    r = &m->run[i];
    b = &m->run[r->base];
    if (strncmp(r->name, "M ", 2) || !ok(r) || !ok(b) || r->kind != S3D_SWEEP ||
        b->kind != S3D_SWEEP || !vals_of(m, r, &va) || !vals_of(m, b, &vb) ||
        !biggest(&va, &vb, 4, &change, &p, &k))
      continue;
    if (fabs(change) > most)
      most = fabs(change);
    if (biggest_turn(&va, &vb, 1, &turn, &k) && fabs(turn) > most_turn)
      most_turn = fabs(turn);
    if (first < 0)
      first = i;
    last = i;
  }
  if (first < 0)
    return;
  sprintf(line,
          "monitor: with 50h bit 1 set, the registers change M>S, the width "
          "made from the mid, by %.1f dB and %.0f degrees at most (runs %d to "
          "%d)",
          most, most_turn, first, last);
  say(m, line);
}

// the ratio and pan runs
static void summary_ratio_pan(struct s3d_meas *m) {
  char line[256];
  float b[5];
  double v, lo = 0, hi = 0;
  int i, k, held;
  const struct s3d_run *r;

  for (i = 0; i < m->nruns; i++) {
    r = &m->run[i];
    if (!ok(r))
      continue;
    if (r->kind == S3D_RATIO && has(r->u.ra.ss[0]) && has(r->u.ra.ss[4])) {
      sprintf(line,
              "%s: from S/M -24 to +6 dB, S>S at 1 kHz changes by %+.1f dB",
              r->name, tidy(r->u.ra.ss[4] - r->u.ra.ss[0]));
      // where the limit holds the boost down but not off, the S out
      // against the M in
      to_boost(r->u.ra.ss, 5, r->u.ra.b_re, r->u.ra.b_im, b);
      for (k = held = 0; k < 5; k++) {
        if (!has(b[k]) || b[k] > -1 || b[k] < OFF_DB)
          continue;
        v = r->u.ra.ss[k] + ratio_db[k];
        if (!held++ || v < lo)
          lo = v;
        if (held == 1 || v > hi)
          hi = v;
      }
      if (held)
        sprintf(line + strlen(line),
                "; it holds S out at %+.1f to %+.1f dB re M", tidy(lo),
                tidy(hi));
      say(m, line);
    } else if (r->kind == S3D_PAN) {
      sprintf(line, "%s: 0, 22.5, 45, 67.5 and 90 degrees come out at",
              r->name);
      for (k = 0; k < S3D_PANS; k++)
        if (has(r->u.pa.deg[k]))
          sprintf(line + strlen(line), "%s %.0f", k ? "," : "",
                  fabs(r->u.pa.deg[k]) < 0.5 ? 0.0 : r->u.pa.deg[k]);
        else
          strcat(line, k ? ", ." : " .");
      say(m, line);
    }
  }
}

// the line through the boost's gain over the windows k0 to k1 whose
// values lie between lo and hi, by least squares: its slope in dB a
// second, and where it is at 0 ms; 0 with fewer than two of them
static int fit(const float *v, int k0, int k1, double lo, double hi,
               double *slope, double *at0) {
  double n = 0, st = 0, sv = 0, stt = 0, stv = 0, t, d;
  int k;

  for (k = k0; k <= k1; k++) {
    if (!has(v[k]) || v[k] < OFF_DB || v[k] < lo || v[k] > hi)
      continue;
    t = traj_mid(k) / 1000;
    n++;
    st += t;
    sv += v[k];
    stt += t * t;
    stv += t * v[k];
  }
  d = n * stt - st * st;
  if (n < 2 || d <= 0)
    return 0;
  *slope = (n * stv - st * sv) / d;
  *at0 = (sv - *slope * st) / n;
  return (int)n;
}

// a ramp of windows k0 to k1 from about from to about to: the windows half
// a dB past from and 1.5 dB short of to, or where that leaves fewer than
// three, as with the fastest ramps, every one that isn't within 1 dB of to
static int ramp(const float *v, int k0, int k1, double from, double to,
                double *slope, double *at0) {
  double big = 1000;

  if (to < from) {
    if (fit(v, k0, k1, to + 1.5, from - 0.5, slope, at0) >= 3)
      return 1;
    return fit(v, k0, k1, to + 1, big, slope, at0) >= 2;
  }
  if (fit(v, k0, k1, from + 0.5, to - 1.5, slope, at0) >= 3)
    return 1;
  return fit(v, k0, k1, -big, to - 1, slope, at0) >= 2;
}

// a value of the boost's gain, with off as its floor
static double gain_or_off(double v) { return v < OFF_DB ? OFF_DB - 20 : v; }

// the first window from k0 on within 1 dB of the extreme of windows k0 to
// n - 1, the lowest for dir < 0 and the highest for dir > 0, and that
// extreme
static int reach(const float *v, int k0, int n, int dir, double *x) {
  int k;

  *x = gain_or_off(v[k0]);
  for (k = k0; k < n; k++)
    if (has(v[k]) && (dir < 0 ? gain_or_off(v[k]) < *x : v[k] > *x))
      *x = gain_or_off(v[k]);
  for (k = k0; k < n - 1; k++)
    if (has(v[k]) && (dir < 0 ? gain_or_off(v[k]) <= *x + 1 : v[k] >= *x - 1))
      break;
  return k;
}

// whether the boost's gain stays over the last four windows after the
// step down: within 0.5 dB, and within a quarter of what a rise at rise
// dB a second would move it
static int settled(const float *dn, double rise) {
  double lo = 1e9, hi = -1e9;
  int k;

  for (k = S3D_DN - 4; k < S3D_DN; k++) {
    if (!has(dn[k]))
      return 0;
    if (dn[k] < lo)
      lo = dn[k];
    if (dn[k] > hi)
      hi = dn[k];
  }
  return hi - lo < 0.5 && (rise <= 0 || hi - lo < 0.25 * rise * 0.3);
}

// the middle one of three values
static double mid3(double a, double b, double c) {
  if (a > b) {
    double t = a;

    a = b;
    b = t;
  }
  return c < a ? a : c > b ? b : c;
}

int s3d_limit(const struct s3d_meas *m, int i, struct s3d_lim *l) {
  const struct s3d_run *r = &m->run[i];
  float up[S3D_UP], dn[S3D_DN], st[3], fall[S3D_UP];
  double sl, at0, from, to;
  int k0, k1, ok_fit;

  memset(l, 0, sizeof(*l));
  l->hold = l->delay = -1;
  if (r->kind != S3D_STEP || !ok(r) || (r->u.st.b_re == 0 && r->u.st.b_im == 0))
    return -1;
  to_boost(r->u.st.up, S3D_UP, r->u.st.b_re, r->u.st.b_im, up);
  to_boost(r->u.st.dn, S3D_DN, r->u.st.b_re, r->u.st.b_im, dn);
  to_boost(r->u.st.steady, 3, r->u.st.b_re, r->u.st.b_im, st);
  l->low = st[0];
  l->high = st[1];
  l->again = st[2];
  // the S out against the M in where the limit holds the boost down but
  // not off: at 0 dB S/M, or else at -12 dB
  l->held = S3D_FLOOR;
  if (st[1] < -1 && st[1] > OFF_DB)
    l->held = r->u.st.steady[1];
  else if (st[0] < -1 && st[0] > OFF_DB)
    l->held = r->u.st.steady[0] - 12;
  // the fall, over the windows on the way down: off the low level by half
  // a dB, and 1.5 dB short of where it ends, in the gain and in the S out.
  // Where the S out ends near the S alone, a little boost hardly moves it,
  // and the limit hunts around its level for the last part of the fall
  from = gain_or_off(st[0]);
  k1 = reach(up, 0, S3D_UP, -1, &to);
  for (k0 = 0; k0 < S3D_UP; k0++)
    if (has(r->u.st.steady[1]) && r->u.st.up[k0] < r->u.st.steady[1] + 1.5)
      fall[k0] = S3D_FLOOR;
    else
      fall[k0] = up[k0];
  if (to < from - 6 && ramp(fall, 0, k1, from, to, &sl, &at0) && sl < -0.1) {
    l->fall = (float)-sl;
    // where the line through the fall leaves the level before the step
    if (st[0] > -1)
      l->delay = (int)floor((from - at0) / sl * 1000 + 0.5);
  }
  // the rise, the same way, from the first window after the step down that
  // isn't off. The gain can't jump at the step, so it starts where it was
  // before it, or else where the first three windows put it, since the
  // first can have the step's own transient; the hold is how long the line
  // through it takes to leave that level
  for (k0 = 0; k0 < S3D_DN - 3 && (!has(dn[k0]) || dn[k0] < OFF_DB); k0++)
    ;
  if (k0 == 0 && has(st[1]) && st[1] > OFF_DB)
    from = st[1];
  else
    from = mid3(dn[k0], dn[k0 + 1], dn[k0 + 2]);
  k1 = reach(dn, k0, S3D_DN, 1, &to);
  ok_fit = 0;
  if (has(from) && to >= from + 1) {
    if (to < from + 3)
      // a short rise: all of it
      ok_fit = fit(dn, k0, k1 > k0 ? k1 : k0 + 1, from - 1, to + 1, &sl, &at0);
    else
      ok_fit = ramp(dn, k0, k1, dn[k0] < from ? dn[k0] : from, to, &sl, &at0);
  }
  if (ok_fit && sl > 0.1) {
    l->rise = (float)sl;
    if (k0 == 0) {
      l->hold = (int)floor((from - at0) / sl * 1000 - traj_mid(0) + 0.5);
      if (l->hold < 0)
        l->hold = 0;
    }
  }
  // the level under which it rises: the S out at the end, where the gain
  // stopped short of its full value; or a level under it, where the gain
  // didn't rise or is off; or over it, where it rose to its full value or
  // is still rising
  l->rises = S3D_FLOOR;
  if ((r->reg[S3D_R50] & 1) && has(r->u.st.steady[2]) && has(st[2])) {
    l->rises = r->u.st.steady[2] - drop_db(r);
    if (st[2] > -1)
      l->rises_is = 1;
    else if (st[2] < OFF_DB || !has(from) || st[2] < gain_or_off(from) + 1)
      l->rises_is = -1;
    else
      l->rises_is = settled(dn, l->rise) ? 0 : 1;
  }
  return 0;
}

// a level in w columns: off under OFF_DB
static void col_db(char *out, double v, int w) {
  if (!has(v))
    sprintf(out + strlen(out), "%*s", w, ".");
  else if (v < OFF_DB)
    sprintf(out + strlen(out), "%*s", w, "off");
  else
    sprintf(out + strlen(out), "%+*.1f", w, tidy(v));
}

// the step runs: how the limit moves the boost, and the runs where it
// falls and rises fastest and slowest, and holds S highest and lowest
static void summary_steps(struct s3d_meas *m) {
  struct s3d_lim l;
  char line[256], s[16];
  int i, j, n = 0, at[6];
  float v[6], val[6];

  for (j = 0; j < 6; j++)
    at[j] = -1;
  for (i = 0; i < m->nruns; i++) {
    if (s3d_limit(m, i, &l) < 0)
      continue;
    if (!n++) {
      say(m, "");
      say(m, "limit: the boost's gain in the step runs, from S/M -12 to 0 dB "
             "and back; fall and rise in dB a second, held the S out it holds "
             "against the M in");
      say(m, "rose to: the S out where the boost stopped rising after the "
             "step down; <x where it didn't rise, so it rises only under x; "
             ">x where it rose all the way, or was still rising");
      sprintf(line, "%-39s%6s%6s%6s%9s%7s%7s%7s%9s",
              "run  name           50 52 54 56 58 5A", "fall", "high", "low",
              "held", "hold", "rise", "again", "rose to");
      say(m, line);
      sprintf(line, "%39s%6s%6s%6s%9s%7s%7s%7s%9s", "", "dB/s", "dB", "dB",
              "dB re M", "ms", "dB/s", "dB", "dB re M");
      say(m, line);
    }
    run_head(m, i, line);
    if (l.fall > 0)
      sprintf(line + strlen(line), "%6.0f", l.fall);
    else
      strcat(line, "     -");
    col_db(line, l.high, 6);
    col_db(line, l.low, 6);
    if (has(l.held))
      sprintf(line + strlen(line), "%+9.1f", tidy(l.held));
    else
      strcat(line, "        -");
    if (l.rise > 0 && l.hold >= 0)
      sprintf(line + strlen(line), "%7d", (l.hold + 5) / 10 * 10);
    else
      strcat(line, "      -");
    if (l.rise > 0)
      sprintf(line + strlen(line), "%7.1f", l.rise);
    else
      strcat(line, "      -");
    col_db(line, l.again, 7);
    if (has(l.rises)) {
      sprintf(s, "%s%+.1f",
              l.rises_is < 0   ? "<"
              : l.rises_is > 0 ? ">"
                               : "",
              tidy(l.rises));
      sprintf(line + strlen(line), "%9s", s);
    } else {
      strcat(line, "        -");
    }
    say(m, line);
    // among the runs with the limit on: the slowest and fastest fall and
    // rise, the lowest and highest S held
    if (!(m->run[i].reg[S3D_R50] & 1))
      continue;
    v[0] = v[1] = l.fall;
    v[2] = v[3] = l.rise;
    v[4] = v[5] = l.held;
    for (j = 0; j < 6; j++)
      if ((j < 4 && v[j] <= 0) || !has(v[j]))
        continue;
      else if (at[j] < 0 || (j & 1 ? v[j] > val[j] : v[j] < val[j])) {
        at[j] = i;
        val[j] = v[j];
      }
  }
  if (at[0] >= 0) {
    sprintf(line, "fall: from %.0f dB/s (run %d, %s) to %.0f dB/s (run %d, %s)",
            val[0], at[0], m->run[at[0]].name, val[1], at[1],
            m->run[at[1]].name);
    say(m, line);
  }
  if (at[2] >= 0) {
    sprintf(line, "rise: from %.1f dB/s (run %d, %s) to %.1f dB/s (run %d, %s)",
            val[2], at[2], m->run[at[2]].name, val[3], at[3],
            m->run[at[3]].name);
    say(m, line);
  }
  if (at[4] >= 0) {
    sprintf(line,
            "held: S out from %+.1f dB re M (run %d, %s) to %+.1f dB (run %d, "
            "%s)",
            tidy(val[4]), at[4], m->run[at[4]].name, tidy(val[5]), at[5],
            m->run[at[5]].name);
    say(m, line);
  }
}

// the step runs that have the same registers at different levels of the
// M: the S out held as K M + D by least squares, the part K that follows
// the M, in dB re M, and the fixed part D, in dBFS of the playback
static void summary_levels(struct s3d_meas *m) {
  u8 done[S3D_MAX_RUNS];
  struct s3d_lim l;
  char line[256], runs[96];
  double x, y, n, sx, sy, sxx, sxy, k, d, den, lo, hi;
  int i, j, first = 1, atts, head;

  memset(done, 0, sizeof(done));
  for (i = 0; i < m->nruns; i++) {
    if (done[i])
      continue;
    n = sx = sy = sxx = sxy = hi = 0;
    lo = 1;
    atts = 0;
    head = -1;
    runs[0] = 0;
    for (j = i; j < m->nruns; j++) {
      if (done[j] || memcmp(m->run[j].reg, m->run[i].reg, S3D_REGS) ||
          m->run[j].mhz != m->run[i].mhz || s3d_limit(m, j, &l) < 0 ||
          !has(l.held))
        continue;
      done[j] = 1;
      if (head < 0)
        head = j;
      // the M's amplitude and the S out's, full scale 1
      x = AMP_M * pow(10.0, -m->run[j].att / 20.0);
      y = x * pow(10.0, l.held / 20);
      if (x < lo)
        lo = x;
      if (x > hi)
        hi = x;
      n++;
      sx += x;
      sy += y;
      sxx += x * x;
      sxy += x * y;
      atts |= 1 << (m->run[j].att % 31);
      if (strlen(runs) < sizeof(runs) - 8)
        sprintf(runs + strlen(runs), "%s%d", runs[0] ? ", " : "", j);
    }
    // two levels of the M at least
    if (n < 2 || !(atts & (atts - 1)))
      continue;
    den = n * sxx - sx * sx;
    k = (n * sxy - sx * sy) / den;
    d = (sy - k * sx) / n;
    if (first) {
      say(m, "");
      say(m, "levels: the S out held in runs with the same registers and the "
             "M at different levels, as K M + D: K in dB re M, D a fixed "
             "level in dBFS");
      sprintf(line, "%-39s%7s%8s  %s", "run  name           50 52 54 56 58 5A",
              "K", "D", "runs");
      say(m, line);
      first = 0;
    }
    // each part where it moves the S out by 0.25 dB or more
    run_head(m, head, line);
    if (k > 0 && k * lo > 0.03 * d)
      sprintf(line + strlen(line), "%+7.1f", tidy(db(k)));
    else
      strcat(line, "      -");
    if (d > 0 && d > 0.03 * k * hi)
      sprintf(line + strlen(line), "%+8.1f", tidy(db(d)));
    else
      strcat(line, "       -");
    sprintf(line + strlen(line), "  %s", runs);
    say(m, line);
  }
}

// the higher of run r's 54h and 56h
static int higher(const struct s3d_run *r) {
  return r->reg[S3D_R54] > r->reg[S3D_R56] ? r->reg[S3D_R54] : r->reg[S3D_R56];
}

// the step runs with the limit on and the M at 400 Hz against one model
// of the level they hold: the higher of 54h and 56h over n times the M,
// plus a fixed part that follows 5Ah, by least squares on the error in
// dB; then, where the boost stopped rising short of the level it was held
// at, how far over 54h's level of the model
// the model of the levels: n times the M per step of the higher of 54h
// and 56h, d per step of 5Ah, from n runs, its worst and mean error in dB
// and where the worst is, and the rise level over 54h's, from nr runs
struct lfit {
  double k, d, worst, sum, over;
  int n, nr, at;
  char runs[64];
};

// a step run that the model takes: the limit on, the M at 400 Hz, and
// the boost held at 0 dB S/M, or at -12 dB without going off at 0 dB,
// where it would come back up only to the rise level
static int level_run(const struct s3d_meas *m, int i, struct s3d_lim *l) {
  const struct s3d_run *r = &m->run[i];

  return !r->mhz && (r->reg[S3D_R50] & 1) && s3d_limit(m, i, l) >= 0 &&
         has(l->held) && has(l->high) && l->high > OFF_DB;
}

static int level_fit(const struct s3d_meas *m, struct lfit *f) {
  const struct s3d_run *r;
  struct s3d_lim l;
  double x, a, b, t, w, saa = 0, sab = 0, sbb = 0, sat = 0, sbt = 0;
  double det, e;
  int i;

  memset(f, 0, sizeof(*f));
  f->at = -1;
  for (i = 0; i < m->nruns; i++) {
    r = &m->run[i];
    if (!level_run(m, i, &l))
      continue;
    // the M, the parts of the model and the S out, against the plan's M
    x = pow(10.0, -r->att / 20.0);
    a = higher(r) * x;
    b = r->reg[S3D_R5A];
    t = x * pow(10.0, l.held / 20);
    w = 1 / (t * t);
    saa += w * a * a;
    sab += w * a * b;
    sbb += w * b * b;
    sat += w * a * t;
    sbt += w * b * t;
    f->n++;
  }
  det = saa * sbb - sab * sab;
  if (f->n < 3 || det <= 1e-6 * saa * sbb)
    return 0;
  f->k = (sat * sbb - sbt * sab) / det;
  f->d = (saa * sbt - sab * sat) / det;
  if (f->k <= 0)
    return 0;
  for (i = 0; i < m->nruns; i++) {
    r = &m->run[i];
    if (!level_run(m, i, &l))
      continue;
    x = pow(10.0, -r->att / 20.0);
    e = db((f->k * higher(r) * x + f->d * r->reg[S3D_R5A]) / x) - l.held;
    f->sum += fabs(e);
    if (f->at < 0 || fabs(e) > f->worst) {
      f->worst = fabs(e);
      f->at = i;
    }
    // where the rise stopped short of the level held
    if (l.rises_is == 0 && l.rises < l.held - 0.3) {
      f->over += l.rises -
                 db((f->k * r->reg[S3D_R54] * x + f->d * r->reg[S3D_R5A]) / x);
      if (strlen(f->runs) < sizeof(f->runs) - 8)
        sprintf(f->runs + strlen(f->runs), "%s%d", f->nr ? ", " : "", i);
      f->nr++;
    }
  }
  return 1;
}

static void summary_fit(struct s3d_meas *m) {
  struct lfit f;
  char line[256];

  if (!level_fit(m, &f))
    return;
  say(m, "");
  sprintf(line, "fit: S out held = M x the higher of 54h and 56h / %.1f + ",
          1 / f.k);
  if (f.d > 0)
    sprintf(line + strlen(line), "%.1f dBFS x 5Ah / 80h",
            db(f.d * 128 * AMP_M));
  else
    strcat(line, "nothing fixed");
  sprintf(line + strlen(line),
          ", from %d runs: within %.2f dB, %.2f dB on average; the worst is "
          "run %d (%s)",
          f.n, f.worst, f.sum / f.n, f.at, m->run[f.at].name);
  say(m, line);
  if (f.nr) {
    sprintf(line,
            "rise level: where the boost stopped rising short of the level "
            "held, it stopped %+.1f dB over 54h's level of the fit (run%s %s)",
            f.over / f.nr, f.nr > 1 ? "s" : "", f.runs);
    say(m, line);
  }
}

// --- the filters -----------------------------------------------------------

// Each chirp run's boost is fitted with poles and zeros, as a filter
// N(s) / D(s) in s = j f / 1 kHz with D(0) = 1, by the iterations of
// Sanathanan and Koerner: each is a least-squares fit of N(s) - B D(s)
// divided by the last iteration's D(s), which Givens rotations solve one
// row at a time. The error counts in the dB and degrees of the path the
// boost is part of: S>S = 1 + B, or M>S = B with the monitor on.

#define FIT_MAX 4    // the most zeros or poles of a fit
#define FIT_ITER 12  // its iterations
#define FIT_ORDERS 8 // the fits each run gets, by zeros and poles
#define FIT_FAR 50.0 // roots over 50 kHz are only counted

static const u8 fit_order[FIT_ORDERS][2] = {{0, 1}, {1, 1}, {1, 2}, {2, 2},
                                            {2, 3}, {3, 3}, {3, 4}, {4, 4}};

// what is fitted: n frequencies, f / 1 kHz, the boost at each, and
// whether the path is 1 + B or B
static struct {
  int n, plus;
  float w[S3D_BINS], br[S3D_BINS], bi[S3D_BINS];
} fd;

struct fit {
  int nz, np;
  double num[FIT_MAX + 1], den[FIT_MAX + 1]; // from s^0 up
  double rms, db, deg; // the error: rms (a radian as 8.69 dB), worst
};

// s^i for s = j w, i from 0 to FIT_MAX
static void s_pow(double w, double *pr, double *pi) {
  int i;

  pr[0] = 1;
  pi[0] = 0;
  for (i = 1; i <= FIT_MAX; i++) {
    pr[i] = -w * pi[i - 1];
    pi[i] = w * pr[i - 1];
  }
}

// a polynomial with n + 1 coefficients at s, from the powers of s
static void poly_at(const double *c, int n, const double *pr, const double *pi,
                    double *re, double *im) {
  int i;

  *re = *im = 0;
  for (i = 0; i <= n; i++) {
    *re += c[i] * pr[i];
    *im += c[i] * pi[i];
  }
}

// row r, p unknowns and then the right side, into the triangle t
static void givens(double *t, double *r, int p) {
  double a, b, h, c, s, x;
  int i, j;

  for (i = 0; i < p; i++) {
    b = r[i];
    if (b == 0)
      continue;
    a = t[i * (p + 1) + i];
    h = sqrt(a * a + b * b);
    c = a / h;
    s = b / h;
    for (j = i; j <= p; j++) {
      x = t[i * (p + 1) + j];
      t[i * (p + 1) + j] = c * x + s * r[j];
      r[j] = c * r[j] - s * x;
    }
  }
}

// the unknowns from the triangle; 0 if it is singular
static int solve(const double *t, int p, double *x) {
  double v, big = 0;
  int i, j;

  for (i = 0; i < p; i++)
    if (fabs(t[i * (p + 1) + i]) > big)
      big = fabs(t[i * (p + 1) + i]);
  for (i = p - 1; i >= 0; i--) {
    if (fabs(t[i * (p + 1) + i]) <= 1e-13 * big)
      return 0;
    v = t[i * (p + 1) + p];
    for (j = i + 1; j < p; j++)
      v -= t[i * (p + 1) + j] * x[j];
    x[i] = v / t[i * (p + 1) + i];
  }
  return 1;
}

// the fit's error at each frequency, in the dB and degrees of its path
static void fit_error(struct fit *f) {
  double pr[FIT_MAX + 1], pi[FIT_MAX + 1], nr, ni, dr, di, d, mr, mi, br, bi;
  double hr, hi, qr, qi, db, deg, sum = 0;
  int k;

  f->db = f->deg = 0;
  for (k = 0; k < fd.n; k++) {
    s_pow(fd.w[k], pr, pi);
    poly_at(f->num, f->nz, pr, pi, &nr, &ni);
    poly_at(f->den, f->np, pr, pi, &dr, &di);
    d = dr * dr + di * di;
    mr = (nr * dr + ni * di) / d;
    mi = (ni * dr - nr * di) / d;
    br = fd.br[k];
    bi = fd.bi[k];
    // the model's path over the measured one
    hr = (fd.plus ? 1 : 0) + br;
    hi = bi;
    d = hr * hr + hi * hi;
    qr = 1 + ((mr - br) * hr + (mi - bi) * hi) / d;
    qi = ((mi - bi) * hr - (mr - br) * hi) / d;
    db = 10 * log10(qr * qr + qi * qi);
    deg = atan2(qi, qr) * 180 / PI;
    if (fabs(db) > f->db)
      f->db = fabs(db);
    if (fabs(deg) > f->deg)
      f->deg = fabs(deg);
    sum += db * db + (deg * 8.686 * PI / 180) * (deg * 8.686 * PI / 180);
  }
  f->rms = sqrt(sum / fd.n);
}

// a fit with nz zeros and np poles to the boost; 0 if it fails
static int fit_one(int nz, int np, struct fit *f) {
  double t[(2 * FIT_MAX + 1) * (2 * FIT_MAX + 2)], r[2 * FIT_MAX + 2];
  double x[2 * FIT_MAX + 1], pr[FIT_MAX + 1], pi[FIT_MAX + 1];
  double br, bi, dr, di, g, hr, cr, ci;
  int p = nz + 1 + np, it, k, i, part;

  memset(f, 0, sizeof(*f));
  f->nz = nz;
  f->np = np;
  f->den[0] = 1;
  for (it = 0; it < FIT_ITER; it++) {
    memset(t, 0, sizeof(t));
    for (k = 0; k < fd.n; k++) {
      br = fd.br[k];
      bi = fd.bi[k];
      s_pow(fd.w[k], pr, pi);
      poly_at(f->den, np, pr, pi, &dr, &di);
      // each frequency counts by the dB of its path
      hr = sqrt(((fd.plus ? 1 : 0) + br) * ((fd.plus ? 1 : 0) + br) + bi * bi);
      g = 1 / (hr * sqrt(dr * dr + di * di));
      for (part = 0; part < 2; part++) {
        for (i = 0; i <= nz; i++)
          r[i] = g * (part ? pi[i] : pr[i]);
        for (i = 1; i <= np; i++) {
          cr = br * pr[i] - bi * pi[i];
          ci = br * pi[i] + bi * pr[i];
          r[nz + i] = -g * (part ? ci : cr);
        }
        r[p] = g * (part ? bi : br);
        givens(t, r, p);
      }
    }
    if (!solve(t, p, x))
      return 0;
    for (i = 0; i <= nz; i++)
      f->num[i] = x[i];
    for (i = 1; i <= np; i++)
      f->den[i] = x[nz + i];
  }
  fit_error(f);
  return 1;
}

// the roots of c[0] + c[1] x + ... + c[n] x^n, by the iterations of
// Durand and Kerner; returns how many
static int roots(const double *c, int n, double *rr, double *ri) {
  double a[FIT_MAX + 1], br, bi, nr, ni, pr, pi, dr, di, t, d, rad = 0;
  int i, j, it;

  while (n > 0 && c[n] == 0)
    n--;
  for (i = 0; i <= n; i++)
    a[i] = c[i] / c[n];
  for (i = 0; i < n; i++)
    if (fabs(a[i]) > rad)
      rad = fabs(a[i]);
  rad = 1 + rad;
  for (i = 0; i < n; i++) {
    rr[i] = rad * cos(2 * PI * i / n + 0.4);
    ri[i] = rad * sin(2 * PI * i / n + 0.4);
  }
  for (it = 0; it < 500; it++)
    for (i = 0; i < n; i++) {
      // the polynomial at root i, by Horner
      pr = 1;
      pi = 0;
      for (j = n - 1; j >= 0; j--) {
        t = pr * rr[i] - pi * ri[i] + a[j];
        pi = pr * ri[i] + pi * rr[i];
        pr = t;
      }
      // over the product of its distances to the others
      dr = 1;
      di = 0;
      for (j = 0; j < n; j++) {
        if (j == i)
          continue;
        br = rr[i] - rr[j];
        bi = ri[i] - ri[j];
        t = dr * br - di * bi;
        di = dr * bi + di * br;
        dr = t;
      }
      d = dr * dr + di * di;
      if (d == 0)
        continue;
      nr = (pr * dr + pi * di) / d;
      ni = (pi * dr - pr * di) / d;
      rr[i] -= nr;
      ri[i] -= ni;
    }
  return n;
}

// the roots of a fit's numerator or denominator in words, in Hz: real
// ones as their frequency, pairs as their frequency and Q, and those over
// FIT_FAR kHz only counted. Each root under 10 Hz, far under the lowest
// frequency measured, counts as a real one. "right half" marks one with a
// positive real part, except with a Q over 50, where the side is too
// close to tell. A zero there over twice the band turns the phase in the
// band as a lag of 1 / (2 pi f) would, which it gives.
static void roots_text(const double *c, int n, int zeros, char *out) {
  double rr[FIT_MAX], ri[FIT_MAX], mag, q;
  int i, k, over = 0, any = 0;

  k = roots(c, n, rr, ri);
  for (i = 0; i < k; i++) {
    mag = sqrt(rr[i] * rr[i] + ri[i] * ri[i]);
    q = 0;
    if (mag > FIT_FAR) {
      over++;
      continue;
    }
    if (mag >= 0.01 && ri[i] < -1e-6 * mag)
      continue; // the pair's other half
    sprintf(out + strlen(out), "%s%.0f Hz", any++ ? ", " : " ", mag * 1000);
    if (mag < 0.01)
      continue;
    if (ri[i] > 1e-6 * mag) {
      q = fabs(rr[i]) > mag / 100 ? mag / (2 * fabs(rr[i])) : 50;
      if (q < 50)
        sprintf(out + strlen(out), " Q %.2f", q);
      else
        strcat(out, " Q over 50");
    }
    if (rr[i] > 1e-6 * mag && q < 50) {
      strcat(out, " right half");
      if (zeros && !q && mag > 2 * s3d_bin_hz(S3D_BINS - 1) / 1000)
        sprintf(out + strlen(out), ", as a lag of %.1f us",
                1000 / (2 * PI * mag));
    }
  }
  if (over)
    sprintf(out + strlen(out), "%s%d over %.0f kHz", any ? ", " : " ", over,
            FIT_FAR);
  else if (!any)
    strcat(out, " none");
}

// where a fit's boost is highest, in 48ths of an octave over the
// frequencies measured
static void fit_peak(const struct fit *f, double *db, double *hz) {
  double pr[FIT_MAX + 1], pi[FIT_MAX + 1], nr, ni, dr, di, g, x;
  int k;

  *db = -999;
  *hz = 0;
  for (k = 0; k < 4 * S3D_BINS; k++) {
    x = s3d_bin_hz(0) * pow(2.0, k / 48.0);
    s_pow(x / 1000, pr, pi);
    poly_at(f->num, f->nz, pr, pi, &nr, &ni);
    poly_at(f->den, f->np, pr, pi, &dr, &di);
    g = 10 * log10((nr * nr + ni * ni) / (dr * dr + di * di));
    if (g > *db) {
      *db = g;
      *hz = x;
    }
  }
}

// a fit's line: its order and its error
static void fit_line(struct s3d_meas *m, const struct fit *f, int chosen) {
  char line[256];

  sprintf(line,
          "     %d zero%s, %d pole%s: rms %.2f dB, at most %.2f dB and %.1f "
          "degrees%s",
          f->nz, f->nz == 1 ? "" : "s", f->np, f->np == 1 ? "" : "s", f->rms,
          f->db, f->deg, chosen ? " (chosen)" : "");
  say(m, line);
}

// and its peak, zeros and poles
static void fit_roots(struct s3d_meas *m, const struct fit *f) {
  char line[256];
  double db, hz;

  fit_peak(f, &db, &hz);
  sprintf(line, "     peak %+.1f dB at %.0f Hz; zeros", db, hz);
  roots_text(f->num, f->nz, 1, line);
  strcat(line, "; poles");
  roots_text(f->den, f->np, 0, line);
  say(m, line);
}

// the boost of chirp run i to fit: S>S - 1, or M>S with the monitor on, each
// against the run's own M>M; 0 if it has too little
static int fit_data(const struct s3d_meas *m, int i) {
  const struct s3d_run *r = &m->run[i];
  const struct s3d_chirp *c;
  double g, a;
  int k, monitor = r->reg[S3D_R50] & 2, p = monitor ? 2 : 1,
         q = monitor ? 1 : 0;

  fd.n = 0;
  fd.plus = !monitor;
  c = chirp_of(m, r);
  if (!c || !ok(r) || (r->reg[S3D_R50] & 0x0C) != 0x0C)
    return 0;
  for (k = 0; k < S3D_BINS; k++) {
    if (!has(c->db[p][k]) || !has(c->ph[q][k]) ||
        (monitor && c->db[p][k] < CROSS_MIN))
      continue;
    g = pow(10.0, (c->db[p][k] - (has(c->db[0][k]) ? c->db[0][k] : 0)) / 20);
    a = c->ph[q][k] * PI / 180;
    fd.w[fd.n] = (float)(s3d_bin_hz(k) / 1000);
    fd.br[fd.n] = (float)(g * cos(a) - (monitor ? 0 : 1));
    fd.bi[fd.n] = (float)(g * sin(a));
    fd.n++;
  }
  return fd.n >= 4 * FIT_MAX;
}

// A band-pass with a lag, B = K s e^(-sT) / (s^2 + c1 s + c0) in the same
// s, with T 2 pi 1 kHz times the lag in seconds: the shape that the
// card's boost has, fitted directly by Levenberg and Marquardt's
// iterations from the fit with a zero and two poles.

struct bp {
  double p[4];         // K, c1, c0, T
  double rms, db, deg; // the error, as a fit's
};

// the model's error at frequency k, against the path of the boost
static void bp_res(const double *p, int k, double *er, double *ei) {
  double w = fd.w[k], c = cos(w * p[3]), sn = -sin(w * p[3]);
  double nr = -p[0] * w * sn, ni = p[0] * w * c;
  double dr = p[2] - w * w, di = p[1] * w, d = dr * dr + di * di;
  double mr = (nr * dr + ni * di) / d, mi = (ni * dr - nr * di) / d;
  double hr = (fd.plus ? 1 : 0) + fd.br[k], hi = fd.bi[k], h;
  double xr = mr - fd.br[k], xi = mi - fd.bi[k];

  h = hr * hr + hi * hi;
  *er = (xr * hr + xi * hi) / h;
  *ei = (xi * hr - xr * hi) / h;
}

static double bp_cost(const double *p) {
  double er, ei, sum = 0;
  int k;

  for (k = 0; k < fd.n; k++) {
    bp_res(p, k, &er, &ei);
    sum += er * er + ei * ei;
  }
  return sum;
}

// x from the 4 by 4 system a, with the right side in its last column; 0
// if it is singular
static int solve4(double a[4][5], double *x) {
  double t;
  int i, j, k, piv;

  for (i = 0; i < 4; i++) {
    piv = i;
    for (j = i + 1; j < 4; j++)
      if (fabs(a[j][i]) > fabs(a[piv][i]))
        piv = j;
    if (fabs(a[piv][i]) < 1e-30)
      return 0;
    for (k = 0; k < 5; k++) {
      t = a[i][k];
      a[i][k] = a[piv][k];
      a[piv][k] = t;
    }
    for (j = i + 1; j < 4; j++) {
      t = a[j][i] / a[i][i];
      for (k = i; k < 5; k++)
        a[j][k] -= t * a[i][k];
    }
  }
  for (i = 3; i >= 0; i--) {
    t = a[i][4];
    for (k = i + 1; k < 4; k++)
      t -= a[i][k] * x[k];
    x[i] = t / a[i][i];
  }
  return 1;
}

// the iterations from f's parameters, then its error; 0 if it fails
static int bp_fit(struct bp *f) {
  double a[4][5], m[4][5], jr[4], ji[4], q[4], d[4], er, ei, h;
  double lam = 1e-3, cost = bp_cost(f->p), c2, sum = 0, db, deg;
  int it, k, i, j, done;

  for (it = 0; it < 60; it++) {
    memset(a, 0, sizeof(a));
    for (k = 0; k < fd.n; k++) {
      bp_res(f->p, k, &er, &ei);
      for (i = 0; i < 4; i++) {
        memcpy(q, f->p, sizeof(q));
        h = 1e-6 * (fabs(q[i]) > 1e-3 ? fabs(q[i]) : 1e-3);
        q[i] += h;
        bp_res(q, k, &jr[i], &ji[i]);
        jr[i] = (jr[i] - er) / h;
        ji[i] = (ji[i] - ei) / h;
      }
      for (i = 0; i < 4; i++) {
        for (j = 0; j < 4; j++)
          a[i][j] += jr[i] * jr[j] + ji[i] * ji[j];
        a[i][4] -= jr[i] * er + ji[i] * ei;
      }
    }
    for (done = 0; !done && lam < 1e9;) {
      memcpy(m, a, sizeof(m));
      for (i = 0; i < 4; i++)
        m[i][i] *= 1 + lam;
      if (!solve4(m, d))
        return 0;
      for (i = 0; i < 4; i++)
        q[i] = f->p[i] + d[i];
      c2 = q[2] > 0 ? bp_cost(q) : cost * 2;
      if (c2 < cost) {
        done = cost - c2 < 1e-12 * cost ? 2 : 1;
        memcpy(f->p, q, sizeof(q));
        cost = c2;
        lam /= 3;
      } else {
        lam *= 4;
      }
    }
    if (done != 1)
      break;
  }
  f->db = f->deg = 0;
  for (k = 0; k < fd.n; k++) {
    bp_res(f->p, k, &er, &ei);
    db = 10 * log10((1 + er) * (1 + er) + ei * ei);
    deg = atan2(ei, 1 + er) * 180 / PI;
    if (fabs(db) > f->db)
      f->db = fabs(db);
    if (fabs(deg) > f->deg)
      f->deg = fabs(deg);
    sum += db * db + (deg * 8.686 * PI / 180) * (deg * 8.686 * PI / 180);
  }
  f->rms = sqrt(sum / fd.n);
  return f->p[2] > 0 && f->p[1] > 0;
}

// the band-pass of chirp run i's boost, from fd as fit_data leaves it,
// from the fit with a zero and two poles, with no lag and with one of 4
// us; 0 if it fails
static int boost_bp(struct bp *f) {
  struct fit s;
  struct bp g;
  int t, ok_f = 0;

  memset(f, 0, sizeof(*f));
  for (t = 0; t < 2; t++) {
    g.p[0] = 5;
    g.p[1] = 0.9;
    g.p[2] = 0.2;
    if (fit_one(1, 2, &s) && s.den[2] > 0 && s.den[1] > 0) {
      g.p[0] = s.num[1] / s.den[2];
      g.p[1] = s.den[1] / s.den[2];
      g.p[2] = 1 / s.den[2];
    }
    g.p[3] = t * 2 * PI * 1000 * 4e-6;
    if (bp_fit(&g) && (!ok_f || g.rms < f->rms)) {
      *f = g;
      ok_f = 1;
    }
  }
  return ok_f;
}

// a band-pass's poles, its peak and its lag in words, after out
static void bp_text(const struct bp *f, char *out) {
  double c1 = f->p[1], c0 = f->p[2], disc = c1 * c1 - 4 * c0;

  if (disc >= 0)
    sprintf(out + strlen(out), "poles %.0f and %.0f Hz, ",
            (c1 - sqrt(disc)) / 2 * 1000, (c1 + sqrt(disc)) / 2 * 1000);
  else
    strcat(out, "a pair of poles, ");
  sprintf(out + strlen(out), "Q %.2f at %.0f Hz, peak %+.1f dB, lag %.1f us",
          sqrt(c0) / c1, sqrt(c0) * 1000, db(fabs(f->p[0]) / c1),
          f->p[3] / (2 * PI * 1000) * 1e6);
}

// a chirp run's boost at its peak: the most of |S>S / M>M - 1| over its
// twelfths of an octave, in dB, and where; 0 if it has no values
static int boost_peak(const struct s3d_meas *m, const struct s3d_run *r,
                      double *peak, double *hz) {
  double re, im, v;
  int k, found = 0;

  for (k = 0; k < S3D_BINS; k++) {
    if (!chirp_h(m, r, s3d_bin_hz(k), &re, &im))
      continue;
    v = db(sqrt((re - 1) * (re - 1) + im * im));
    if (!found++ || v > *peak) {
      *peak = v;
      *hz = s3d_bin_hz(k);
    }
  }
  return found;
}

// the poles and zeros of each chirp run's boost at each order, and the
// lowest order within 20 percent of the best, then the band-pass with a
// lag; a run with a line by thirds of an octave gets the band-pass only.
// Windows runs between the fits.
static void summary_filters(struct s3d_meas *m) {
  static struct fit fits[FIT_ORDERS];
  struct bp f;
  char line[256];
  double low = 0, most;
  int i, k, o, pick, any = 0, ok_o[FIT_ORDERS];

  for (i = 1; i < m->nruns; i++) {
    if (m->run[i].kind != S3D_CHIRP || !fit_data(m, i))
      continue;
    if (!any++) {
      say(m, "");
      say(m, "filters: each chirp run's boost fitted with poles and zeros in "
             "s = j f: B = S>S - 1, or M>S with the monitor on, with the error "
             "in dB and degrees of S>S or M>S, 1 radian counted as 8.69 dB");
    }
    run_head(m, i, line);
    sprintf(line + strlen(line), "%s, %d frequencies",
            fd.plus ? "B = S>S - 1" : "M>S", fd.n);
    say(m, line);
    for (k = 0, most = 0; k < fd.n; k++)
      if (fd.br[k] * fd.br[k] + fd.bi[k] * fd.bi[k] > most)
        most = fd.br[k] * fd.br[k] + fd.bi[k] * fd.bi[k];
    if (fd.plus && most < 0.01) {
      say(m, "     the boost is under -20 dB: no fit");
      continue;
    }
    pick = -1;
    for (o = 0; o < FIT_ORDERS && !m->run[i].brief; o++) {
      ok_o[o] = fit_one(fit_order[o][0], fit_order[o][1], &fits[o]);
      if (ok_o[o] && (pick < 0 || fits[o].rms < low)) {
        low = fits[o].rms;
        pick = o;
      }
      if (m->idle)
        m->idle(m->ctx);
    }
    if (pick >= 0) {
      for (o = 0; o < FIT_ORDERS; o++)
        if (ok_o[o] && fits[o].rms <= 1.2 * low + 0.02) {
          pick = o;
          break;
        }
      for (o = 0; o < FIT_ORDERS; o++)
        if (ok_o[o])
          fit_line(m, &fits[o], o == pick);
      fit_roots(m, &fits[pick]);
    }
    // the shape of the card's boost; M>S over M>M isn't one
    if (fd.plus && boost_bp(&f)) {
      strcpy(line, "     band-pass with a lag: ");
      bp_text(&f, line);
      sprintf(line + strlen(line),
              "; rms %.2f dB, at most %.2f dB and %.1f degrees", f.rms, f.db,
              f.deg);
      say(m, line);
    }
    if (m->idle)
      m->idle(m->ctx);
  }
}

// --- the properties --------------------------------------------------------

// The last part of the summary takes each property of the effect from the
// runs that show it, where the plan has them: the full plan has every one.

// the first run of a kind with registers reg, at the plan's levels and
// with the M at 400 Hz, or -1
static int find_run(const struct s3d_meas *m, int kind, const u8 *reg) {
  int i;

  for (i = 0; i < m->nruns; i++)
    if (m->run[i].kind == kind && ok(&m->run[i]) && !m->run[i].att &&
        !m->run[i].drop && !m->run[i].mhz &&
        !memcmp(m->run[i].reg, reg, S3D_REGS))
      return i;
  return -1;
}

// the largest change of run a from run b on the paths in mask, in dB, and
// of the phase of S>S, in degrees; 0 if they can't be compared
static int change_of(const struct s3d_meas *m, int a, int b, int mask,
                     double *change, double *turn) {
  struct vals va, vb;
  int p, k;

  *change = *turn = 0;
  if (a < 0 || b < 0 || m->run[a].kind != m->run[b].kind ||
      !vals_of(m, &m->run[a], &va) || !vals_of(m, &m->run[b], &vb) ||
      !biggest(&va, &vb, mask, change, &p, &k))
    return 0;
  biggest_turn(&va, &vb, 0, turn, &k);
  return 1;
}

static void prop(struct s3d_meas *m, const char *line) { say(m, line); }

// the path: how the channels differ between the DAC and the ADC, from the
// M>S of the glide with the effect off, x = (L - R) / (L + R) of an M:
// (1 - x) / (1 + x) is the right channel against the left, its level from
// 100 Hz to 1 kHz, and its phase over 1 kHz, by least squares, minus 2 pi
// f t for a right channel t late; and how far the path moved by the end
static void prop_path(struct s3d_meas *m, const u8 *off) {
  const struct s3d_chirp *c;
  char line[256];
  double f, rr, ri, g, a, d, qr, qi, lev = 0, n1 = 0, sx = 0, sy = 0;
  double sxx = 0, sxy = 0, n2 = 0, t, change, turn, prev = 0;
  int ref = find_run(m, S3D_CHIRP, off), last = -1, i, k;

  c = ref >= 0 ? chirp_of(m, &m->run[ref]) : 0;
  if (!c)
    return;
  for (k = 0; k < S3D_BINS; k++) {
    if (!has(c->db[2][k]) || !has(c->ph[1][k]))
      continue;
    f = s3d_bin_hz(k);
    g = pow(10.0, c->db[2][k] / 20);
    a = c->ph[1][k] * PI / 180;
    rr = g * cos(a);
    ri = g * sin(a);
    d = (1 + rr) * (1 + rr) + ri * ri;
    qr = ((1 - rr) * (1 + rr) - ri * ri) / d;
    qi = (-ri * (1 + rr) - (1 - rr) * ri) / d;
    if (f >= 100 && f <= 1000) {
      lev += db(sqrt(qr * qr + qi * qi));
      n1++;
    }
    if (f >= 1000) {
      // the phase, kept from turning a whole turn from one to the next
      a = atan2(qi, qr);
      if (n2)
        a = prev + atan2(sin(a - prev), cos(a - prev));
      prev = a;
      sx += 2 * PI * f;
      sy += a;
      sxx += 2 * PI * f * 2 * PI * f;
      sxy += 2 * PI * f * a;
      n2++;
    }
  }
  strcpy(line, "path: ");
  if (n1)
    sprintf(line + strlen(line), "the right channel %.2f dB %s the left",
            fabs(lev / n1), lev < 0 ? "under" : "over");
  else
    strcat(line, "the channels within the floor of each other");
  if (n2 > 2 && n2 * sxx - sx * sx > 0) {
    t = -(n2 * sxy - sx * sy) / (n2 * sxx - sx * sx) * 1e6;
    if (fabs(t) < 0.2)
      strcat(line, ", and at the same time");
    else
      sprintf(line + strlen(line), ", and %.1f us %s it", fabs(t),
              t > 0 ? "after" : "before");
  }
  sprintf(line + strlen(line), " (run %d)", ref);
  for (i = ref + 1; i < m->nruns; i++)
    if (m->run[i].kind == S3D_CHIRP && ok(&m->run[i]) &&
        !memcmp(m->run[i].reg, off, S3D_REGS))
      last = i;
  if (change_of(m, last, ref, 3, &change, &turn))
    sprintf(line + strlen(line), "; it moved %.2f dB by run %d", fabs(change),
            last);
  prop(m, line);
}

// 50h's bits 3 and 2, and the M with the boost on
static void prop_on(struct s3d_meas *m, const u8 *off) {
  const struct s3d_chirp *c;
  struct vals va, vb;
  char line[256];
  double change, most = 0;
  u8 reg[S3D_REGS];
  int ref = find_run(m, S3D_CHIRP, off), r, k, p;

  memcpy(reg, off, S3D_REGS);
  reg[S3D_R50] = 0x08;
  r = find_run(m, S3D_CHIRP, reg);
  line[0] = 0;
  if (r >= 0 && ref >= 0 && vals_of(m, &m->run[r], &va) &&
      vals_of(m, &m->run[ref], &vb) && biggest(&va, &vb, 15, &change, &p, &k)) {
    sprintf(line,
            "on: 50h at 08h, bit 3 without bit 2, changes %s by %+.2f dB "
            "at most, at ",
            path_name[p], change);
    freq_text(&va, k, line);
    strcat(line, ", from off");
  }
  r = find_run(m, S3D_CHIRP, ess_set);
  c = r >= 0 ? chirp_of(m, &m->run[r]) : 0;
  if (c) {
    for (k = 0; k < S3D_BINS; k++)
      if (has(c->db[0][k]) && fabs(c->db[0][k]) > most)
        most = fabs(c->db[0][k]);
    sprintf(line + strlen(line),
            "%swith the boost on, M>M stays within %.2f dB",
            line[0] ? "; " : "on: ", most);
  }
  if (line[0])
    prop(m, line);
}

// the boost with ESS's setting, as a band-pass with a lag
static void prop_boost(struct s3d_meas *m, struct bp *f) {
  char line[256];
  int r = find_run(m, S3D_CHIRP, ess_set);

  if (r < 0 || !fit_data(m, r) || !boost_bp(f)) {
    f->p[2] = 0;
    return;
  }
  strcpy(line, "boost: a band-pass with a lag, K s e^(-sT) / (s^2 + c1 s + "
               "c0): ");
  bp_text(f, line);
  sprintf(line + strlen(line), "; within %.2f dB rms (run %d)", f->rms, r);
  prop(m, line);
}

// 52h: the boost's peak against 52h by least squares, where it is over
// -20 dB, and how far its shape moves
static void prop_level(struct s3d_meas *m, const struct bp *ref) {
  struct bp f;
  char line[256];
  double x[8], y[8], hz, peak, sx = 0, sy = 0, sxx = 0, sxy = 0, k, c;
  double worst = 0, df = 0, dq = 0, low = 0;
  int i, n = 0, nf = 0, at_low = -1;
  u8 reg[S3D_REGS];

  for (i = 0; i < m->nruns && n < 8; i++) {
    memcpy(reg, m->run[i].reg, S3D_REGS);
    reg[S3D_R52] = ess_set[S3D_R52];
    if (m->run[i].kind != S3D_CHIRP || memcmp(reg, ess_set, S3D_REGS) ||
        !boost_peak(m, &m->run[i], &peak, &hz))
      continue;
    if (peak < -20) {
      if (at_low < 0 || m->run[i].reg[S3D_R52] < m->run[at_low].reg[S3D_R52]) {
        at_low = i;
        low = peak;
      }
      continue;
    }
    x[n] = m->run[i].reg[S3D_R52] & 0x3F;
    y[n++] = peak;
    if (ref->p[2] > 0 && peak > 0 && fit_data(m, i) && boost_bp(&f)) {
      c = fabs(sqrt(f.p[2]) / sqrt(ref->p[2]) - 1) * 100;
      if (c > df)
        df = c;
      c = fabs(sqrt(f.p[2]) / f.p[1] - sqrt(ref->p[2]) / ref->p[1]);
      if (c > dq)
        dq = c;
      nf++;
    }
  }
  if (n < 2)
    return;
  for (i = 0; i < n; i++) {
    sx += x[i];
    sy += y[i];
    sxx += x[i] * x[i];
    sxy += x[i] * y[i];
  }
  if (n * sxx - sx * sx <= 0)
    return;
  k = (n * sxy - sx * sy) / (n * sxx - sx * sx);
  c = (sy - k * sx) / n;
  for (i = 0; i < n; i++)
    if (fabs(c + k * x[i] - y[i]) > worst)
      worst = fabs(c + k * x[i] - y[i]);
  sprintf(line, "52h: the boost moves %.2f dB a step (%d runs, within %.2f dB)",
          k, n, worst);
  if (nf > 1)
    sprintf(line + strlen(line),
            ", its center by %.1f percent and its Q by %.2f at most", df, dq);
  if (at_low >= 0)
    sprintf(line + strlen(line), "; at %02Xh it peaks at %.1f dB",
            m->run[at_low].reg[S3D_R52], low);
  prop(m, line);
}

// 54h-5Ah with the limit off: the runs with ESS's 50h and 52h and other
// values there, against ESS's setting
static void prop_off_regs(struct s3d_meas *m, const u8 *base, const char *what,
                          int mask) {
  char line[256];
  double change, turn, most = 0, most_turn = 0;
  int b = find_run(m, S3D_CHIRP, base), i, n = 0;

  for (i = 0; i < m->nruns; i++) {
    if (i == b || m->run[i].kind != S3D_CHIRP ||
        memcmp(m->run[i].reg, base, S3D_R54) ||
        !change_of(m, i, b, mask, &change, &turn))
      continue;
    if (fabs(change) > most)
      most = fabs(change);
    if (fabs(turn) > most_turn)
      most_turn = fabs(turn);
    n++;
  }
  if (!n)
    return;
  sprintf(line,
          "%s: 54h-5Ah at other values (%d run%s) move no path by more than "
          "%.2f dB and %.1f degrees",
          what, n, n > 1 ? "s" : "", most, most_turn);
  prop(m, line);
}

// the monitor: its M>S against the boost, M>M and S>S, and 52h
static void prop_monitor(struct s3d_meas *m, const u8 *monitor) {
  const struct s3d_chirp *c;
  char line[256];
  double peak = -999, at = 0, bpeak, bhz, mlo = 999, mhi = -999, slo = 999;
  double shi = -999, p2, v;
  int r = find_run(m, S3D_CHIRP, monitor), i, k;
  u8 reg[S3D_REGS];

  c = r >= 0 ? chirp_of(m, &m->run[r]) : 0;
  if (!c)
    return;
  for (k = 0; k < S3D_BINS; k++) {
    if (has(c->db[2][k]) && c->db[2][k] > peak) {
      peak = c->db[2][k];
      at = s3d_bin_hz(k);
    }
    if (has(c->db[0][k])) {
      if (c->db[0][k] < mlo)
        mlo = c->db[0][k];
      if (c->db[0][k] > mhi)
        mhi = c->db[0][k];
    }
    if (has(c->db[1][k])) {
      if (c->db[1][k] < slo)
        slo = c->db[1][k];
      if (c->db[1][k] > shi)
        shi = c->db[1][k];
    }
  }
  if (peak < -900)
    return;
  sprintf(line, "monitor: M>S peaks at %+.1f dB at %.0f Hz", tidy(peak), at);
  i = find_run(m, S3D_CHIRP, ess_set);
  if (i >= 0 && boost_peak(m, &m->run[i], &bpeak, &bhz))
    sprintf(line + strlen(line), ", %.1f dB under the boost's peak",
            bpeak - peak);
  if (mhi > -900)
    sprintf(line + strlen(line), "; M>M from %+.1f to %+.1f dB", tidy(mlo),
            tidy(mhi));
  if (shi > -900)
    sprintf(line + strlen(line), ", S>S from %+.1f to %+.1f dB", tidy(slo),
            tidy(shi));
  // 52h: the peak of M>S at a lower 52h
  for (i = 0; i < m->nruns; i++) {
    memcpy(reg, m->run[i].reg, S3D_REGS);
    reg[S3D_R52] = monitor[S3D_R52];
    c = chirp_of(m, &m->run[i]);
    if (i == r || !c || !ok(&m->run[i]) || memcmp(reg, monitor, S3D_REGS))
      continue;
    for (k = 0, p2 = -999; k < S3D_BINS; k++)
      if (has(c->db[2][k]) && c->db[2][k] > p2)
        p2 = c->db[2][k];
    v = (monitor[S3D_R52] & 0x3F) - (m->run[i].reg[S3D_R52] & 0x3F);
    if (p2 > -900 && v > 0)
      sprintf(line + strlen(line), "; 52h moves M>S %.2f dB a step",
              (peak - p2) / v);
    break;
  }
  prop(m, line);
  // S>S is only a residual with the monitor on
  prop_off_regs(m, monitor, "monitor", 5);
}

// the monitor with the limit, in tones: how far the limit holds M>S and M>M
static void prop_monitor_limit(struct s3d_meas *m, const u8 *monitor) {
  char line[256];
  double ms, mm, turn;
  u8 reg[S3D_REGS];
  int a, b;

  memcpy(reg, monitor, S3D_REGS);
  reg[S3D_R50] |= 1;
  a = find_run(m, S3D_SWEEP, reg);
  b = find_run(m, S3D_SWEEP, monitor);
  if (!change_of(m, a, b, 4, &ms, &turn) || !change_of(m, a, b, 1, &mm, &turn))
    return;
  sprintf(line,
          "monitor and limit: the limit holds M>S down by up to %.1f dB and "
          "M>M by up to %.1f dB (run %d)",
          ms < 0 ? -ms : 0.0, mm < 0 ? -mm : 0.0, a);
  prop(m, line);
}

// the limit's levels, which of them holds, and the rise level
static void prop_levels(struct s3d_meas *m) {
  static const u8 pair[3][2] = {{0xAA, 0x80}, {0x80, 0xAA}, {0xAA, 0xAA}};
  struct lfit f;
  struct s3d_lim l;
  char line[256];
  double lo = 999, hi = -999;
  u8 reg[S3D_REGS];
  int i, j, n = 0;

  if (!level_fit(m, &f))
    return;
  sprintf(line,
          "levels: the higher of 54h's and 56h's value / %.1f x M, plus 5Ah x "
          "%.5f of an M at -24 dBFS (%.1f dBFS at 80h): %d runs within %.2f "
          "dB",
          1 / f.k, f.d, db(f.d * 128 * AMP_M), f.n, f.worst);
  prop(m, line);
  // AAh with 80h, the other way round, and both at AAh
  for (j = 0; j < 3; j++) {
    memcpy(reg, ess_set, S3D_REGS);
    reg[S3D_R50] |= 1;
    reg[S3D_R54] = pair[j][0];
    reg[S3D_R56] = pair[j][1];
    i = find_run(m, S3D_STEP, reg);
    if (i < 0 || s3d_limit(m, i, &l) < 0 || !has(l.held))
      continue;
    if (l.held < lo)
      lo = l.held;
    if (l.held > hi)
      hi = l.held;
    n++;
  }
  if (n == 3) {
    sprintf(line,
            "which: 54h at AAh with 56h at 80h, the other way round and both "
            "at AAh hold within %.2f dB of each other: the higher level holds",
            hi - lo);
    prop(m, line);
  }
  if (f.nr) {
    sprintf(line,
            "rise level: the boost rises under 54h's level %+.1f dB (run%s %s)",
            f.over / f.nr, f.nr > 1 ? "s" : "", f.runs);
    prop(m, line);
  }
}

// the median of n values, which it sorts
static double mid_of(double *v, int n) {
  double t;
  int i, j;

  for (i = 1; i < n; i++)
    for (j = i; j > 0 && v[j - 1] > v[j]; j--) {
      t = v[j];
      v[j] = v[j - 1];
      v[j - 1] = t;
    }
  return n ? v[n / 2] : 0;
}

// 58h: the fall as a / (n + 1) dB a second and the rise as b / (n + 1) /
// (h + 1), each a geometric mean over the runs, how far the runs are from
// them, at the median and at most, and the delay before the fall and the
// hold before the rise, at the median
static void prop_speed(struct s3d_meas *m) {
  static double dev[2][S3D_MAX_RUNS], wait[2][S3D_MAX_RUNS];
  struct s3d_lim l;
  char line[256];
  double sf = 0, sr = 0, a, b;
  int i, nf = 0, nr = 0, n, h, nd = 0, nh = 0;

  for (i = 0; i < m->nruns; i++) {
    if (!(m->run[i].reg[S3D_R50] & 1) || s3d_limit(m, i, &l) < 0)
      continue;
    n = (m->run[i].reg[S3D_R58] & 0x0F) + 1;
    h = (m->run[i].reg[S3D_R58] >> 4) + 1;
    if (l.fall > 0) {
      sf += log(l.fall * n);
      nf++;
    }
    if (l.rise > 0) {
      sr += log(l.rise * n * h);
      nr++;
    }
    if (l.delay >= 0)
      wait[0][nd++] = l.delay;
    if (l.rise > 0 && l.hold >= 0)
      wait[1][nh++] = l.hold;
  }
  if (!nf)
    return;
  a = exp(sf / nf);
  b = nr ? exp(sr / nr) : 0;
  nf = nr = 0;
  for (i = 0; i < m->nruns; i++) {
    if (!(m->run[i].reg[S3D_R50] & 1) || s3d_limit(m, i, &l) < 0)
      continue;
    n = (m->run[i].reg[S3D_R58] & 0x0F) + 1;
    h = (m->run[i].reg[S3D_R58] >> 4) + 1;
    if (l.fall > 0)
      dev[0][nf++] = fabs(l.fall * n / a - 1) * 100;
    if (l.rise > 0)
      dev[1][nr++] = fabs(l.rise * n * h / b - 1) * 100;
  }
  sprintf(line,
          "fall: %.1f / (n + 1) dB a second, n = 58h bits 3:0 (%d runs, %.1f "
          "percent off at the median",
          a, nf, mid_of(dev[0], nf));
  sprintf(line + strlen(line), ", %.1f at most)", dev[0][nf - 1]);
  if (nd)
    sprintf(line + strlen(line), "; it starts %.0f ms after the step up",
            mid_of(wait[0], nd));
  prop(m, line);
  if (!nr)
    return;
  sprintf(line,
          "rise: %.1f / (n + 1) / (h + 1) dB a second, h = 58h bits 7:4 (%d "
          "runs, %.1f percent off at the median",
          b, nr, mid_of(dev[1], nr));
  sprintf(line + strlen(line), ", %.1f at most)", dev[1][nr - 1]);
  if (fabs(b / a - 1) < 0.03)
    strcat(line, ", the fall over h + 1");
  if (nh)
    sprintf(line + strlen(line), "; it starts %.0f ms after the step down",
            mid_of(wait[1], nh));
  prop(m, line);
}

// the detector: the S out held at each tone of a band run with a fast
// limit, where it holds the boost down but not off, fitted as a level seen
// through a first-order high-pass; and the M at other frequencies
static void prop_detector(struct s3d_meas *m) {
  static const double hz[S3D_FREQS] = {100,  160,  250,  400,  630,  1000,
                                       1600, 2500, 4000, 6300, 10000};
  const struct s3d_run *r = 0;
  struct s3d_lim l, l0;
  struct lfit lf;
  char line[256];
  double held[S3D_FREQS], f[S3D_FREQS], fc, t, e, best = -1, bfc = 0, worst;
  double re, im, g;
  u8 reg[S3D_REGS];
  int i, j, k, n = 0, at = -1;

  // a band run with a limit fast enough to get to its level at each tone,
  // 58h at 00h or 10h
  for (i = 0; i < m->nruns; i++)
    if (m->run[i].kind == S3D_BAND && ok(&m->run[i]) &&
        (m->run[i].reg[S3D_R50] & 1) && m->run[i].reg[S3D_R58] < 0x20 &&
        !(m->run[i].reg[S3D_R58] & 0x0F) && !r) {
      r = &m->run[i];
      at = i;
    }
  // the boost without the limit at each tone, from tones with the same
  // registers, or else from a glide
  memcpy(reg, r ? r->reg : ess_set, S3D_REGS);
  reg[S3D_R50] &= (u8)~1;
  j = find_run(m, S3D_SWEEP, reg);
  if (j < 0)
    j = find_run(m, S3D_CHIRP, reg);
  if (j < 0) {
    memcpy(reg + S3D_R54, ess_set + S3D_R54, S3D_REGS - S3D_R54);
    if ((j = find_run(m, S3D_SWEEP, reg)) < 0)
      j = find_run(m, S3D_CHIRP, reg);
  }
  for (k = 0; r && j >= 0 && k < S3D_FREQS; k++) {
    if (!has(r->u.sw.db[1][k]))
      continue;
    if (m->run[j].kind == S3D_SWEEP) {
      if (!has(m->run[j].u.sw.db[1][k]) || !has(m->run[j].u.sw.ph[0][k]))
        continue;
      g = pow(10.0, m->run[j].u.sw.db[1][k] / 20);
      re = g * cos(m->run[j].u.sw.ph[0][k] * PI / 180);
      im = g * sin(m->run[j].u.sw.ph[0][k] * PI / 180);
    } else if (!chirp_h(m, &m->run[j], hz[k], &re, &im)) {
      continue;
    }
    g = boost_db(r->u.sw.db[1][k], re - 1, im);
    if (!has(g) || g > -1 || g < OFF_DB)
      continue;
    f[n] = hz[k];
    held[n++] = r->u.sw.db[1][k];
  }
  if (n >= 3) {
    for (fc = 50; fc < 5000; fc *= 1.01) {
      for (k = 0, t = 0; k < n; k++)
        t += held[k] - 10 * log10(1 + (fc / f[k]) * (fc / f[k]));
      t /= n;
      for (k = 0, e = 0; k < n; k++) {
        g = t + 10 * log10(1 + (fc / f[k]) * (fc / f[k])) - held[k];
        e += g * g;
      }
      if (best < 0 || e < best) {
        best = e;
        bfc = fc;
      }
    }
    for (k = 0, t = 0; k < n; k++)
      t += held[k] - 10 * log10(1 + (bfc / f[k]) * (bfc / f[k]));
    t /= n;
    for (k = 0, worst = 0; k < n; k++) {
      g = fabs(t + 10 * log10(1 + (bfc / f[k]) * (bfc / f[k])) - held[k]);
      if (g > worst)
        worst = g;
    }
    sprintf(line,
            "detector: the limit follows the S out through a high-pass at %.0f "
            "Hz (run %d, %d tones, within %.2f dB)",
            bfc, at, n, worst);
    prop(m, line);
  } else if (r && j >= 0) {
    prop(m, "detector: the band run has too few tones where the limit acts");
  }
  // the M at other frequencies against the same run at 400 Hz: the part
  // of the level that follows the M, without 5Ah's fixed part of the
  // levels' fit, as it is or through a first-order high-pass, fitted as
  // the S's
  if (!level_fit(m, &lf)) {
    lf.k = 1;
    lf.d = 0;
  }
  line[0] = 0;
  n = 0;
  for (i = 0; i < m->nruns && n < S3D_FREQS; i++) {
    if (!m->run[i].mhz || s3d_limit(m, i, &l) < 0 || !has(l.held))
      continue;
    for (j = 0; j < m->nruns; j++)
      if (m->run[j].kind == S3D_STEP && !m->run[j].mhz &&
          m->run[j].att == m->run[i].att && m->run[j].drop == m->run[i].drop &&
          !memcmp(m->run[j].reg, m->run[i].reg, S3D_REGS) &&
          s3d_limit(m, j, &l0) >= 0 && has(l0.held))
        break;
    if (j >= m->nruns)
      continue;
    // 5Ah's part of the level at 400 Hz, which stays where the M moves
    t = pow(10.0, -m->run[i].att / 20.0);
    e = lf.d * m->run[i].reg[S3D_R5A];
    t = lf.k * higher(&m->run[i]) * t + e;
    e = t > 0 ? e / t : 0;
    g = (pow(10.0, (l.held - l0.held) / 20) - e) / (1 - e);
    if (g <= 0)
      continue;
    f[n] = m->run[i].mhz;
    held[n++] = db(g);
    sprintf(line + strlen(line), "%s%u Hz %+.2f dB (the M's part %+.2f)",
            line[0] ? ", " : "detector: the S held with the M at ",
            m->run[i].mhz, l.held - l0.held, db(g));
  }
  if (!n)
    return;
  for (k = 0, worst = 0; k < n; k++)
    if (fabs(held[k]) > worst)
      worst = fabs(held[k]);
  if (worst < 0.5) {
    strcat(line, " against 400 Hz: the M as it is");
  } else {
    for (fc = 50, best = -1; fc < 5000; fc *= 1.01) {
      for (k = 0, e = 0; k < n; k++) {
        g = 10 * log10((1 + (fc / 400) * (fc / 400)) /
                       (1 + (fc / f[k]) * (fc / f[k]))) -
            held[k];
        e += g * g;
      }
      if (best < 0 || e < best) {
        best = e;
        bfc = fc;
      }
    }
    for (k = 0, worst = 0; k < n; k++) {
      g = fabs(10 * log10((1 + (bfc / 400) * (bfc / 400)) /
                          (1 + (bfc / f[k]) * (bfc / f[k]))) -
               held[k]);
      if (g > worst)
        worst = g;
    }
    sprintf(line + strlen(line),
            " against 400 Hz: the M through a high-pass at %.0f Hz, within "
            "%.2f dB",
            bfc, worst);
  }
  prop(m, line);
}

// the least gain the limit leaves: the lowest steady gain of a step run
static void prop_floor(struct s3d_meas *m) {
  struct s3d_lim l;
  char line[256];
  double low = 0;
  int i, at = -1;

  for (i = 0; i < m->nruns; i++)
    if ((m->run[i].reg[S3D_R50] & 1) && s3d_limit(m, i, &l) >= 0 &&
        has(l.high) && (at < 0 || l.high < low)) {
      low = l.high;
      at = i;
    }
  if (at < 0 || low > OFF_DB)
    return;
  if (low <= -59.5)
    sprintf(line, "floor: the boost's gain goes under -60 dB (run %d, %s)", at,
            m->run[at].name);
  else
    sprintf(
        line,
        "floor: the boost's gain goes down to %.1f dB and no lower (run %d, "
        "%s)",
        low, at, m->run[at].name);
  prop(m, line);
}

// the ratio run with the limit: the S out held, and the boost off where
// the S in alone is over it; and the step run with 52h lower
static void prop_ratio(struct s3d_meas *m) {
  const struct s3d_run *r;
  struct s3d_lim l, l0;
  char line[256];
  float b[5];
  double v, lo = 0, hi = 0;
  u8 reg[S3D_REGS];
  int i, k, held, s0, s1;

  for (i = 0; i < m->nruns; i++) {
    r = &m->run[i];
    if (r->kind != S3D_RATIO || !ok(r) || !(r->reg[S3D_R50] & 1))
      continue;
    to_boost(r->u.ra.ss, 5, r->u.ra.b_re, r->u.ra.b_im, b);
    for (k = held = 0; k < 5; k++) {
      if (!has(b[k]) || b[k] > -1 || b[k] < OFF_DB)
        continue;
      v = r->u.ra.ss[k] + ratio_db[k];
      if (!held++ || v < lo)
        lo = v;
      if (held == 1 || v > hi)
        hi = v;
    }
    if (!held)
      continue;
    sprintf(line,
            "ratio: from S/M -24 to +6 dB the limit holds the S out at %+.1f "
            "to %+.1f dB re M",
            tidy(lo), tidy(hi));
    if (has(b[4]) && b[4] < OFF_DB)
      strcat(line, ", and turns the boost off where the S in alone is over "
                   "that");
    prop(m, line);
    break;
  }
  memcpy(reg, ess_set, S3D_REGS);
  reg[S3D_R50] |= 1;
  s0 = find_run(m, S3D_STEP, reg);
  for (i = 0; s0 >= 0 && i < m->nruns; i++) {
    memcpy(reg, m->run[i].reg, S3D_REGS);
    reg[S3D_R52] = ess_set[S3D_R52];
    reg[S3D_R50] = (u8)(ess_set[S3D_R50] | 1);
    s1 = i;
    if (s1 == s0 || m->run[i].kind != S3D_STEP ||
        m->run[i].reg[S3D_R50] != reg[S3D_R50] || m->run[i].att ||
        m->run[i].drop || m->run[i].mhz ||
        memcmp(reg, m->run[s0].reg, S3D_REGS) || s3d_limit(m, s1, &l) < 0 ||
        s3d_limit(m, s0, &l0) < 0 || !has(l.held) || !has(l0.held))
      continue;
    sprintf(line,
            "52h and the limit: with 52h at %02Xh the limit holds the S out at "
            "%+.1f dB re M, with %02Xh at %+.1f",
            m->run[s1].reg[S3D_R52], tidy(l.held), ess_set[S3D_R52],
            tidy(l0.held));
    prop(m, line);
    break;
  }
}

static void summary_props(struct s3d_meas *m) {
  struct bp f;
  u8 off[S3D_REGS], monitor[S3D_REGS];

  memcpy(off, ess_set, S3D_REGS);
  off[S3D_R50] = 0x04;
  memcpy(monitor, ess_set, S3D_REGS);
  monitor[S3D_R50] = 0x0E;
  say(m, "");
  say(m, "properties: what this measurement gives of each part of the 3-D "
         "effect (docs/SPATIALIZER.md)");
  prop_path(m, off);
  prop_on(m, off);
  prop_boost(m, &f);
  prop_level(m, &f);
  prop_off_regs(m, ess_set, "limit off", 3);
  prop_monitor(m, monitor);
  prop_monitor_limit(m, monitor);
  prop_levels(m);
  prop_speed(m);
  prop_detector(m);
  prop_floor(m);
  prop_ratio(m);
}

void s3d_summary(struct s3d_meas *m) {
  summary_runs(m);
  say(m, "");
  summary_monitor(m);
  summary_ratio_pan(m);
  summary_steps(m);
  summary_levels(m);
  summary_fit(m);
  summary_filters(m);
  summary_props(m);
}
