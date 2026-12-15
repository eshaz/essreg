/*
 * t_s3dauto checks the automatic 3-D control (src/s3dauto.c) in a loop
 * with the simulated effect (src/s3dsim.c) at the port's 22050 Hz: its
 * writes as it starts and stops, the servo bringing a narrow program to
 * the target and a wide one down, the gate on mono and back, 52h held on
 * mono after a wide program, silence frozen, the user's LEVEL taken as the
 * new ceiling, the monitor and an unpaced stream left alone, the clip
 * watch, the target moving the limit's levels, and the skew turned back
 * from R's bins.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "s3dauto.h"
#include "s3dsim.h"

#define FS 22050
#define FRAME_MS 40
#define FRAME (FS * FRAME_MS / 1000) // samples a frame

static struct s3dsim sim;
static struct s3da ac;
static u8 chip[S3DM_REGS];
static u32 seed = 12345;
static s16 in[2 * FRAME], out[2 * FRAME];
static int writes; // the writes of the last frame

// the user's setting: the effect on with ESS's limit, LEVEL at 3Fh
static const u8 user[S3DM_REGS] = {0x0D, 0x3F, 0x8F, 0x95, 0x94, 0x80};

static double noise(void) {
  double u, v;

  seed = seed * 1103515245UL + 12345UL;
  u = ((seed >> 8) & 0xFFFFFF) / 16777216.0 + 1e-9;
  seed = seed * 1103515245UL + 12345UL;
  v = ((seed >> 8) & 0xFFFFFF) / 16777216.0;
  return sqrt(-2 * log(u)) * cos(2 * 3.14159265358979 * v);
}

static void apply(const struct s3da_write *w, int n) {
  int i;

  for (i = 0; i < n; i++)
    chip[w[i].reg] = w[i].val;
  if (n)
    s3dsim_regs(&sim, chip);
}

static void begin(const u8 *reg) {
  struct s3da_write w[S3DA_WRITES];

  memcpy(chip, reg, S3DM_REGS);
  s3dsim_reset(&sim, FS);
  s3dsim_regs(&sim, chip);
  s3da_reset(&ac);
  apply(w, s3da_start(&ac, chip, w));
}

// the gain counter, 5Eh, from the simulated limit's gain
static u8 counter(void) {
  double c = 4 * (chip[S3DM_R52] & 0x3F) + 20 * log10(sim.gain) / 0.1875;

  return (u8)(c < 0 ? 0 : c > 255 ? 255 : c + 0.5);
}

// ms of a program, M at m_db dBFS and an independent S w_db under it (none
// for mono), through the effect, the last 64 samples of each frame read
static void run(int ms, double m_db, double w_db, int mono) {
  struct s3da_write w[S3DA_WRITES];
  double am = 32767 * pow(10, m_db / 20) / 2;
  double as = mono ? 0 : am * pow(10, w_db / 20);
  int t, i;

  for (t = 0; t < ms; t += FRAME_MS) {
    for (i = 0; i < FRAME; i++) {
      double m = am * noise(), s = as * noise(), l = m + s, r = m - s;

      in[2 * i] = (s16)(l > 32767 ? 32767 : l < -32767 ? -32767 : l);
      in[2 * i + 1] = (s16)(r > 32767 ? 32767 : r < -32767 ? -32767 : r);
    }
    s3dsim_run(&sim, in, out, FRAME);
    writes = s3da_frame(&ac, out + 2 * (FRAME - S3DA_N), S3DA_N, 1, FRAME_MS,
                        chip, counter(), w);
    apply(w, writes);
  }
}

static void test_start_stop(void) {
  struct s3da_write w[S3DA_WRITES];
  u8 after[S3DM_REGS];
  int n, i;

  memcpy(chip, user, S3DM_REGS);
  s3da_reset(&ac);
  n = s3da_start(&ac, chip, w);
  // the limit's levels at the target plus 3 and 4 dB, a pure ratio, ESS's
  // rates already there, the limit already on
  CHECK_EQ(n, 3);
  memcpy(after, chip, S3DM_REGS);
  for (i = 0; i < n; i++)
    after[w[i].reg] = w[i].val;
  CHECK_EQ(after[S3DM_R54], 0x81);
  CHECK_EQ(after[S3DM_R56], 0x91);
  CHECK_EQ(after[S3DM_R5A], 0x00);
  CHECK_EQ(after[S3DM_R58], 0x94);
  CHECK_EQ(after[S3DM_R50], 0x0D);
  CHECK_EQ(ac.ceiling, 0x3F);
  // the limit off at the start: switched on, and off again at the stop
  memcpy(chip, user, S3DM_REGS);
  chip[S3DM_R50] = 0x0C;
  s3da_reset(&ac);
  n = s3da_start(&ac, chip, w);
  for (i = 0; i < n; i++)
    chip[w[i].reg] = w[i].val;
  CHECK_EQ(chip[S3DM_R50], 0x0D);
  chip[S3DM_R52] = 0x20; // as the servo would have left it
  ac.expect[S3DM_R52] = 0x20;
  n = s3da_stop(&ac, chip, w);
  for (i = 0; i < n; i++)
    chip[w[i].reg] = w[i].val;
  CHECK_EQ(chip[S3DM_R50], 0x0C);
  CHECK_EQ(chip[S3DM_R52], 0x3F);
  CHECK_EQ(chip[S3DM_R54], 0x8F);
  CHECK_EQ(chip[S3DM_R56], 0x95);
  CHECK_EQ(chip[S3DM_R5A], 0x80);
  CHECK(!ac.on);
  CHECK_EQ(s3da_frame(&ac, out, S3DA_N, 1, FRAME_MS, chip, 0xFC, w), 0);
}

static void test_narrow_to_target(void) {
  int lo = 64, hi = -1, t;

  begin(user);
  run(4000, -20, -10, 0);
  CHECK(chip[S3DM_R52] < 0x3F);
  // a narrow program, its S 10 dB under its M: the effect brought to the
  // target within the dead band, and steady there
  for (t = 0; t < 8000; t += 1000) {
    run(1000, -20, -10, 0);
    if (chip[S3DM_R52] < lo)
      lo = chip[S3DM_R52];
    if (chip[S3DM_R52] > hi)
      hi = chip[S3DM_R52];
  }
  CHECK(ac.w_out > -15 && ac.w_out < 15);
  CHECK(hi - lo <= 3);
  // 15 dB under, past what full LEVEL gives: at the ceiling
  run(8000, -20, -15, 0);
  CHECK_EQ(chip[S3DM_R52], 0x3F);
  CHECK(!(ac.state & S3DA_GATE));
}

static void test_wide_comes_down(void) {
  begin(user);
  // a program wider than the target already: the effect all but off
  run(12000, -20, 4, 0);
  CHECK(chip[S3DM_R52] <= 4);
  CHECK(ac.w_in > 20 && ac.w_in < 60);
}

static void test_gate(void) {
  int t, closed = -1, opened = -1, before;

  begin(user);
  run(6000, -20, -12, 0);
  before = chip[S3DM_R52];
  CHECK(before > 0x10);
  // mono: the gate closes after 1.5 s and takes the effect down
  for (t = 0; t < 4000 && closed < 0; t += FRAME_MS) {
    run(FRAME_MS, -20, 0, 1);
    if (ac.state & S3DA_GATE)
      closed = t;
  }
  // the pooled width falls under -20 dB in about 1.8 s, then 1.5 s
  CHECK(closed >= 2500 && closed <= 4500);
  run(1500, -20, 0, 1);
  CHECK_EQ(chip[S3DM_R52], 0);
  CHECK(ac.w_gate < -200);
  // stereo again: open after 0.3 s, the level coming back
  for (t = 0; t < 2000 && opened < 0; t += FRAME_MS) {
    run(FRAME_MS, -20, -12, 0);
    if (!(ac.state & S3DA_GATE))
      opened = t;
  }
  // the pooled width back over -15 dB in about 0.7 s, then 0.3 s
  CHECK(opened >= 500 && opened <= 2000);
  run(8000, -20, -12, 0);
  CHECK(chip[S3DM_R52] >= before - 6);
}

// mono after a wide program: the pooled width takes seconds to fall
// under the gate's level, and 52h doesn't rise meanwhile
static void test_mono_holds(void) {
  int t, low, most;

  begin(user);
  run(8000, -20, 0, 0);
  low = most = chip[S3DM_R52];
  CHECK(low < 0x20);
  for (t = 0; t < 8000; t += FRAME_MS) {
    run(FRAME_MS, -20, 0, 1);
    if (chip[S3DM_R52] > most)
      most = chip[S3DM_R52];
  }
  CHECK_EQ(most, low);
  CHECK(ac.state & S3DA_GATE);
}

static void test_quiet(void) {
  u8 level;

  begin(user);
  run(4000, -20, -12, 0);
  level = chip[S3DM_R52];
  // silence: everything frozen, even under a mono-like floor
  run(5000, -90, 0, 1);
  CHECK(ac.state & S3DA_QUIET);
  CHECK_EQ(chip[S3DM_R52], level);
  CHECK(!(ac.state & S3DA_GATE));
}

static void test_user_level(void) {
  begin(user);
  run(4000, -20, -15, 0);
  // the user moves LEVEL to 20h: the new ceiling
  chip[S3DM_R52] = 0x20;
  s3dsim_regs(&sim, chip);
  run(3000, -20, -15, 0);
  CHECK_EQ(ac.ceiling, 0x20);
  CHECK(chip[S3DM_R52] <= 0x20);
  // the user takes the limit: left to the user, kept at the stop
  chip[S3DM_R56] = 0xC0;
  run(200, -20, -15, 0);
  CHECK(!ac.limit);
}

static void test_paused(void) {
  struct s3da_write w[S3DA_WRITES];

  begin(user);
  run(2000, -20, -15, 0);
  // the monitor on, the effect off: no writes, the state says why
  chip[S3DM_R50] |= 0x02;
  s3dsim_regs(&sim, chip);
  run(2000, -20, -15, 0);
  CHECK(ac.state & S3DA_PAUSED);
  CHECK_EQ(writes, 0);
  chip[S3DM_R50] &= ~0x0A;
  run(500, -20, -15, 0);
  CHECK(ac.state & S3DA_PAUSED);
  CHECK_EQ(writes, 0);
  // an unpaced stream: no writes either
  chip[S3DM_R50] |= 0x08;
  ac.expect[S3DM_R50] = chip[S3DM_R50];
  CHECK_EQ(s3da_frame(&ac, out, S3DA_N, 0, FRAME_MS, chip, counter(), w), 0);
  CHECK(ac.state & S3DA_NOPACE);
}

static void test_clip(void) {
  struct s3da_write w[S3DA_WRITES];
  int i, n, cut;

  begin(user);
  run(3000, -20, -15, 0);
  // a burst with the side at the full scale: 1.5 dB off at once
  for (i = 0; i < S3DA_N; i++) {
    out[2 * i] = (s16)(i == 10 ? 32000 : 100);
    out[2 * i + 1] = (s16)(i == 10 ? -32000 : 100);
  }
  ac.level = ac.ceiling;
  ac.expect[S3DM_R52] = chip[S3DM_R52];
  n = s3da_frame(&ac, out, S3DA_N, 1, FRAME_MS, chip, counter(), w);
  apply(w, n);
  CHECK(ac.state & S3DA_CLIP);
  CHECK_EQ(ac.cut, 2);
  cut = chip[S3DM_R52];
  // held 3 s, then back at 1 dB a second
  run(2500, -20, -15, 0);
  CHECK_EQ(ac.cut, 2);
  run(2500, -20, -15, 0);
  CHECK_EQ(ac.cut, 0);
  CHECK(chip[S3DM_R52] >= cut);
  // the mid at the full scale: only the lamp, the input is too loud
  for (i = 0; i < S3DA_N; i++)
    out[2 * i] = out[2 * i + 1] = (s16)(i == 10 ? 32000 : 100);
  s3da_frame(&ac, out, S3DA_N, 1, FRAME_MS, chip, counter(), w);
  CHECK(ac.state & S3DA_LOUD);
  CHECK_EQ(ac.cut, 0);
}

static void test_target(void) {
  struct s3da_write w[S3DA_WRITES];
  int n, i;

  begin(user);
  // a target of -6 dB: the limit's levels at -3 and -2 dB
  n = s3da_target(&ac, -60, w);
  for (i = 0; i < n; i++)
    chip[w[i].reg] = w[i].val;
  CHECK_EQ(chip[S3DM_R54], s3da_limit_value(-3));
  CHECK_EQ(chip[S3DM_R56], s3da_limit_value(-2));
  CHECK_EQ(s3da_limit_value(-3), 65);
  CHECK_EQ(s3da_limit_value(0), 91);
  CHECK_EQ(s3da_limit_value(9), 255);
  // and clamped to 12 dB either way
  s3da_target(&ac, 500, w);
  CHECK_EQ(ac.target, S3DA_TARGET);
}

// mono noise with R behind L by d samples, through a long windowed sinc
static void skewed(double d, s16 *lr, int n) {
  static double x[S3DA_N + 64];
  int i, j;

  for (i = 0; i < n + 64; i++)
    x[i] = 6000 * noise();
  for (i = 0; i < n; i++) {
    double r = 0;

    for (j = -24; j <= 24; j++) {
      double t = j - d, w = 0.5 + 0.5 * cos(3.14159265358979 * j / 25);

      r +=
          x[i + 32 - j] * w *
          (fabs(t) < 1e-9 ? 1
                          : sin(3.14159265358979 * t) / (3.14159265358979 * t));
    }
    lr[2 * i] = (s16)x[i + 32];
    lr[2 * i + 1] = (s16)r;
  }
}

static void test_skew(void) {
  static s16 lr[2 * S3DA_N];
  struct s3da_write w[S3DA_WRITES];
  u8 reg[S3DM_REGS] = {0x0C, 0x00, 0x8F, 0x95, 0x94, 0x80};
  s16 plain, turned;
  int i;

  // 0.3 samples, 13.6 us: the gate's band reads mono near -30 dB
  s3da_reset(&ac);
  s3da_start(&ac, reg, w);
  reg[S3DM_R50] = 0x0D;
  ac.settle_ms = 0;
  for (i = 0; i < 100; i++) {
    skewed(0.3, lr, S3DA_N);
    s3da_frame(&ac, lr, S3DA_N, 1, FRAME_MS, reg, 0, w);
  }
  plain = ac.w_gate;
  CHECK(plain < -230 && plain > -360);
  // turned back by the same skew: far under it
  s3da_reset(&ac);
  ac.skew = (s16)(0.3 * 256);
  reg[S3DM_R50] = 0x0C;
  s3da_start(&ac, reg, w);
  reg[S3DM_R50] = 0x0D;
  ac.settle_ms = 0;
  for (i = 0; i < 100; i++) {
    skewed(0.3, lr, S3DA_N);
    s3da_frame(&ac, lr, S3DA_N, 1, FRAME_MS, reg, 0, w);
  }
  turned = ac.w_gate;
  CHECK(turned < plain - 100);
  CHECK(turned < -380);
}

int main(void) {
  test_start_stop();
  test_narrow_to_target();
  test_wide_comes_down();
  test_gate();
  test_mono_holds();
  test_quiet();
  test_user_level();
  test_paused();
  test_clip();
  test_target();
  test_skew();
  return CHECK_DONE("t_s3dauto");
}
