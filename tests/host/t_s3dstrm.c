/*
 * t_s3dstrm checks the output stream's meters (src/s3dstrm.c): the dB of
 * the integer log, the levels of known words on the DAC's scale, the VU's
 * time constant, the held peak and its fall, the correlation and width of
 * mono, side and independent channels, the offsets followed as they move,
 * the goniometer's places, the simulated stream, and the same meters and
 * phosphor from the C kernels and the MMX ones.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <math.h>
#include <stdlib.h>
#include <string.h>

#include "check.h"
#include "s3dstrm.h"

#define N 400 // samples a burst
#define DT 50 // ms between bursts
#define OFF_L 182
#define OFF_R (-586)

static u8 raw[4 * S3DS_BURST];

// a word the port gives for output v (true polarity) and offset off
static void put(u8 *p, s32 v, s32 off) {
  s32 w = off - v;

  if (w > 32767)
    w = 32767;
  if (w < -32768)
    w = -32768;
  w = (u16)w ^ 0x8000u;
  p[0] = (u8)w;
  p[1] = (u8)(w >> 8);
}

// n samples of left and right from the functions, with the offsets
static void burst(unsigned n, s32 (*fl)(unsigned), s32 (*fr)(unsigned),
                  s32 offl, s32 offr) {
  unsigned i;

  for (i = 0; i < n; i++) {
    put(raw + 4 * i, fl(i), offl);
    put(raw + 4 * i + 2, fr(i), offr);
  }
}

static unsigned seed = 1;
static s32 noise(unsigned i) {
  (void)i;
  seed = seed * 1103515245u + 12345u;
  return (s32)((seed >> 16) & 0x3FFF) - 0x2000; // about -14 dB of the port
}
static s32 noise2(unsigned i) { return noise(i); }
static s32 square(unsigned i) { return i & 1 ? 10000 : -10000; }
static s32 neg_square(unsigned i) { return -square(i); }
static s32 loud(unsigned i) { return i & 1 ? 20000 : -20000; }
static s32 silence(unsigned i) {
  (void)i;
  return 0;
}
static s32 tone(unsigned i) {
  return (s32)(16000.0 * sin(2 * M_PI * 441.0 * i / 22050.0));
}

// the level of a word amplitude a on the port's scale, 0.1 dB
static int want_db(double a) {
  return (int)floor(200.0 * log10(a / 32767.0) + 0.5);
}

static void test_db10(void) {
  u32 v;
  int bad = 0;

  CHECK_EQ(s3ds_db10(0), -1);
  CHECK_EQ(s3ds_db10(1), 0);
  CHECK_EQ(s3ds_db10(10), 100);
  CHECK_EQ(s3ds_db10(1000000), 600);
  CHECK_EQ(s3ds_db10(2), 30);
  for (v = 1; v < 4000000000u; v = v * 3 / 2 + 1) {
    double e = 100.0 * log10((double)v);
    int got = s3ds_db10(v);

    if (fabs(got - e) > 0.6) {
      bad++;
      printf("db10(%lu) = %d, want %.2f\n", (unsigned long)v, got, e);
    }
  }
  CHECK_EQ(bad, 0);
}

static void test_levels(void) {
  struct s3ds s;
  int i;

  s3ds_reset(&s);
  CHECK_EQ(s3ds_vu(&s, 0), S3DS_FLOOR);
  for (i = 0; i < 20; i++) {
    burst(N, square, neg_square, OFF_L, OFF_R);
    s3ds_feed(&s, raw, N, DT);
  }
  // a square wave: its rms is its peak, 10000 of 32767 -10.3 dB; within
  // the samples' lost bits
  CHECK(abs(s3ds_vu(&s, 0) - want_db(10000)) <= 2);
  CHECK(abs(s3ds_vu(&s, 1) - want_db(10000)) <= 2);
  CHECK(abs(s3ds_peak(&s, 0) - want_db(10000)) <= 1);
  CHECK_EQ(s3ds_corr(&s), -100);
  CHECK_EQ(s3ds_width(&s), 400);
  // the offsets found from the first burst
  CHECK(abs((int)(s.dc[0] / 16) - OFF_L) <= 1);
  CHECK(abs((int)(s.dc[1] / 16) - OFF_R) <= 1);
}

static void test_ballistics(void) {
  struct s3ds s;
  int i, t300 = 0, prev = S3DS_FLOOR, held;

  s3ds_reset(&s);
  burst(N, silence, silence, OFF_L, OFF_R);
  s3ds_feed(&s, raw, N, DT);
  CHECK_EQ(s3ds_vu(&s, 0), S3DS_FLOOR);
  // a tone after the silence: the VU's power rises toward it, 63% after
  // its time constant, so 2 dB short at 300 ms
  for (i = 1; i <= 40; i++) {
    burst(N, tone, tone, OFF_L, OFF_R);
    s3ds_feed(&s, raw, N, DT);
    CHECK(s3ds_vu(&s, 0) >= prev);
    prev = s3ds_vu(&s, 0);
    if (i * DT == 300)
      t300 = prev;
  }
  CHECK(abs(prev - want_db(16000 / sqrt(2.0))) <= 2);
  CHECK(abs(t300 - (prev - 20)) <= 8);
  // a square louder than the tone takes the held peak, the same in every
  // burst, which holds for 1.5 s after the last, and then falls 20 dB a
  // second
  for (i = 0; i < 4; i++) {
    burst(N, loud, loud, OFF_L, OFF_R);
    s3ds_feed(&s, raw, N, DT);
  }
  held = s3ds_peak(&s, 0);
  CHECK(abs(held - want_db(20000)) <= 1);
  for (i = 1; i <= 40; i++) {
    burst(N, silence, silence, OFF_L, OFF_R);
    s3ds_feed(&s, raw, N, DT);
    if (i < 30)
      CHECK_EQ(s3ds_peak(&s, 0), held);
    else
      CHECK_EQ(s3ds_peak(&s, 0), held - 10 * (i - 29));
  }
  // the VU's power falls by its time constant: 26 dB in 2 s
  CHECK(s3ds_vu(&s, 0) < want_db(20000) - 200);
}

static void test_corr_width(void) {
  struct s3ds s;
  int i;

  // mono: the side is empty
  s3ds_reset(&s);
  for (i = 0; i < 20; i++) {
    burst(N, tone, tone, OFF_L, OFF_R);
    s3ds_feed(&s, raw, N, DT);
  }
  CHECK_EQ(s3ds_corr(&s), 100);
  CHECK(s3ds_width(&s) <= -300);
  // independent channels: no correlation, as wide as they are deep
  s3ds_reset(&s);
  for (i = 0; i < 60; i++) {
    burst(N, noise, noise2, OFF_L, OFF_R);
    s3ds_feed(&s, raw, N, DT);
  }
  CHECK(abs(s3ds_corr(&s)) <= 8);
  CHECK(abs(s3ds_width(&s)) <= 10);
}

static void test_offsets_move(void) {
  struct s3ds s;
  int i;

  s3ds_reset(&s);
  for (i = 0; i < 4; i++) {
    burst(N, tone, tone, OFF_L, OFF_R);
    s3ds_feed(&s, raw, N, DT);
  }
  // the gain's sections move the offsets: followed within a few seconds
  for (i = 0; i < 100; i++) {
    burst(N, tone, tone, OFF_L + 200, OFF_R - 150);
    s3ds_feed(&s, raw, N, DT);
  }
  CHECK(abs((int)(s.dc[0] / 16) - (OFF_L + 200)) <= 1);
  CHECK(abs((int)(s.dc[1] / 16) - (OFF_R - 150)) <= 1);
}

static void test_places(void) {
  struct s3ds s;
  u8 ESS_FAR *ph = s3ds_phosphor();
  int x, y, off = 0, on = 0;

  // mono lights the middle column only
  s3ds_reset(&s);
  burst(N, tone, tone, OFF_L, OFF_R);
  s3ds_feed(&s, raw, N, DT);
  for (y = 0; y < S3DS_SIDE; y++)
    for (x = 0; x < S3DS_SIDE; x++)
      if (ph[y * S3DS_SIDE + x]) {
        if (x == S3DS_MID)
          on++;
        else
          off++;
      }
  CHECK(on > 10);
  CHECK_EQ(off, 0);
  // and it fades within GLOW_MS without new samples
  burst(N, silence, silence, OFF_L, OFF_R);
  s3ds_feed(&s, raw, N, 400);
  for (y = on = 0; y < S3DS_AREA; y++)
    on += ph[y] != 0 && y != S3DS_MID * S3DS_SIDE + S3DS_MID;
  CHECK_EQ(on, 0);
}

static void test_sim(void) {
  struct s3ds s;
  u32 t = 0;
  int i;

  // the simulated program: mono at width 0, wider with more
  s3ds_reset(&s);
  for (i = 0; i < 20; i++) {
    s3ds_sim(raw, N, &t, 0);
    s3ds_feed(&s, raw, N, DT);
  }
  CHECK_EQ(t, 20 * N);
  CHECK(s3ds_corr(&s) >= 99);
  CHECK(s3ds_vu(&s, 0) > -200 && s3ds_vu(&s, 0) < -60);
  s3ds_reset(&s);
  for (i = 0; i < 20; i++) {
    s3ds_sim(raw, N, &t, 512);
    s3ds_feed(&s, raw, N, DT);
  }
  CHECK(s3ds_corr(&s) < 80);
  CHECK(s3ds_width(&s) > -100);
}

// the same bursts through the C kernels and the MMX ones
static void run(int mmx, struct s3ds *s, u8 *ph) {
  u32 t = 7;
  int i;

  s3ds_use_mmx(mmx);
  s3ds_reset(s);
  seed = 99;
  for (i = 0; i < 30; i++) {
    if (i % 3 == 0)
      burst(S3DS_BURST, noise, tone, OFF_L, OFF_R);
    else
      s3ds_sim(raw, 2 * i + 2, &t, (s16)(i * 40));
    s3ds_feed(s, raw, i % 3 == 0 ? S3DS_BURST : 2 * i + 2,
              (unsigned)(10 + 7 * i));
  }
  memcpy(ph, s3ds_phosphor(), S3DS_AREA);
}

static void test_same(void) {
  static u8 pc[S3DS_AREA], pm[S3DS_AREA];
  struct s3ds c, m;

  if (!s3ds_has_mmx()) {
    printf("t_s3dstrm: no MMX here, the MMX kernels untested\n");
    return;
  }
  run(0, &c, pc);
  CHECK_EQ(s3ds_mmx(), 0);
  run(1, &m, pm);
  CHECK_EQ(s3ds_mmx(), 1);
  CHECK(memcmp(&c, &m, sizeof(c)) == 0);
  CHECK(memcmp(pc, pm, sizeof(pc)) == 0);
}

int main(void) {
  test_db10();
  test_levels();
  test_ballistics();
  test_corr_width();
  test_offsets_move();
  test_places();
  test_sim();
  test_same();
  return CHECK_DONE("t_s3dstrm");
}
