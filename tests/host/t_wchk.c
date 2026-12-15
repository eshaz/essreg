/*
 * t_wchk checks esswchk's measures and verdicts (src/wchk.c): the rate
 * fit, the sides' levels, the positions a program polls, a count read in
 * bursts, sb16test's report, each check's verdict, and /sim's card, fixed
 * and old.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <math.h>
#include <string.h>

#include "check.h"
#include "wchk.h"

static char text[WCHK_TEXT];

static void test_fit(void) {
  struct wchk_fit f;
  int i;

  memset(&f, 0, sizeof(f));
  wchk_fit_add(&f, 0, 5);
  wchk_fit_add(&f, 1, 7);
  CHECK(wchk_fit_slope(&f) == 0); // two points: no line yet
  memset(&f, 0, sizeof(f));
  // a block's frames each time it came, the times a few ms late
  for (i = 0; i < 300; i++)
    wchk_fit_add(&f, i * 0.0823 + (i % 7) * 0.001, i * 4096.0);
  CHECK(fabs(wchk_fit_slope(&f) - 4096 / 0.0823) < 4096 / 0.0823 * 2e-4);
}

static void test_sides(void) {
  struct wchk_sides w;
  s16 pcm[2 * 400];
  int i;

  memset(&w, 0, sizeof(w));
  CHECK(wchk_side_db(&w, 0) == -120);
  for (i = 0; i < 400; i++) {
    pcm[2 * i] = (s16)(1000 + 16384 * sin(2 * 3.14159265358979 * i / 40));
    pcm[2 * i + 1] = 1000; // only a mean
  }
  wchk_sides_add(&w, pcm, 400);
  CHECK_EQ(w.frames, 400);
  CHECK(fabs(wchk_side_db(&w, 0) + 6.02) < 0.05); // half of full scale
  CHECK(wchk_side_db(&w, 1) == -120);
}

static void test_pos(void) {
  struct wchk_pos p;
  u32 ms;
  int r;

  wchk_pos_init(&p);
  for (ms = 0; ms <= 1000; ms += 55)
    wchk_pos_add(&p, ms * 176, ms, 176.4);
  r = wchk_position(&p, 1000, text);
  CHECK_EQ(r, WCHK_PASS);
  CHECK(strstr(text, "19 positions over 1000 ms: 0 steps back") != NULL);
  // a step back, and a jump past the rate and the 1024 bytes over it
  wchk_pos_add(&p, 900 * 176, 1100, 176.4);
  wchk_pos_add(&p, 1110 * 176 + 1500, 1110, 176.4);
  r = wchk_position(&p, 1110, text);
  CHECK_EQ(r, WCHK_FAIL);
  CHECK_EQ(p.back, 1);
  CHECK_EQ(p.worst_back, 990 * 176 - 900 * 176);
  CHECK_EQ(p.over, 1);
  CHECK_EQ(p.worst_ms, 10);
  wchk_pos_init(&p);
  wchk_pos_add(&p, 0, 0, 176.4);
  CHECK_EQ(wchk_position(&p, 0, text), WCHK_FAIL); // one position
}

// ES1869.DRV's ring at 44.1 kHz 16-bit stereo, two blocks of 11,024
// bytes: no power of two
#define DRV_RING 22048

// the count at byte at of the stream, in a ring of DRV_RING
static u16 ring_count(u32 at) { return (u16)(DRV_RING - 1 - at % DRV_RING); }

static void test_cnt(void) {
  static u16 c[250];
  struct wchk_cnt w;
  u32 b, at;
  int j;

  // bursts of 250 readings 3 bytes apart, about a ring between them, each
  // odd one across the wrap, the even ones each with a reading 256 low
  // first: no step back, every tear and every wrap seen
  wchk_cnt_init(&w);
  for (b = 0; b < 40; b++) {
    at = b * DRV_RING + (b % 2 ? DRV_RING - 399 : 3000);
    for (j = 0; j < 250; j++)
      c[j] = ring_count(at + 3 * j);
    if (!(b % 2))
      c[0] -= 256;
    wchk_cnt_add(&w, c, 250);
  }
  CHECK_EQ(w.t.readings, 10000);
  CHECK_EQ(w.t.back, 0);
  CHECK_EQ(w.t.torn256, 20);
  CHECK_EQ(w.t.torn128 + w.t.torn_other, 0);
  CHECK_EQ(w.wraps, 20);
  CHECK_EQ(w.moved, 40 * 249);
  CHECK_EQ(w.most, DRV_RING - 1);
  CHECK_EQ(wchk_count(&w, 0, text), WCHK_INFO);
  CHECK(strstr(text, "10000 readings, 20 torn (0 near 128, 20 near 256") !=
        NULL);
  wchk_cnt_init(&w);
  for (b = 0; b < 40; b++) {
    at = b * DRV_RING + (b % 2 ? DRV_RING - 399 : 3000);
    for (j = 0; j < 250; j++)
      c[j] = ring_count(at + 3 * j);
    wchk_cnt_add(&w, c, 250);
  }
  CHECK_EQ(w.t.back + tears_torn(&w.t), 0);
  CHECK_EQ(wchk_count(&w, 1, text), WCHK_PASS);
  // a burst with a reading 256 low, as ESS's VxD tears it, and one that
  // steps back 300, past a wrap's 1024 by far
  wchk_cnt_init(&w);
  for (j = 0; j < 250; j++)
    c[j] = ring_count(3000 + 3 * j);
  c[100] -= 256;
  c[200] = (u16)(c[199] + 300);
  for (j = 201; j < 250; j++)
    c[j] = (u16)(c[200] - 3 * (j - 200));
  wchk_cnt_add(&w, c, 250);
  CHECK_EQ(w.t.torn256, 1);
  CHECK_EQ(w.t.back, 1);
  CHECK_EQ(w.wraps, 0);
  CHECK_EQ(wchk_count(&w, 1, text), WCHK_FAIL);
  // a series' first reading behind the next two's step, as before a pause
  // in the readings: not torn, nor a step back
  wchk_cnt_init(&w);
  for (j = 0; j < 250; j++)
    c[j] = ring_count(3000 + 3 * j + (j ? 96 : 0));
  wchk_cnt_add(&w, c, 250);
  CHECK_EQ(tears_torn(&w.t) + w.t.back, 0);
  CHECK_EQ(w.t.nrec, 0);
  CHECK_EQ(wchk_count(&w, 1, text), WCHK_PASS);
  // torn readings kept with their neighbours, a series' first marked
  wchk_cnt_init(&w);
  for (j = 0; j < 250; j++)
    c[j] = ring_count(3000 + 3 * j);
  c[0] -= 256;
  c[100] -= 256;
  wchk_cnt_add(&w, c, 250);
  CHECK_EQ(w.t.torn256, 2);
  CHECK_EQ(w.t.nrec, 2);
  CHECK_EQ(w.t.rec_first, 1);
  CHECK_EQ(w.t.rec_at[0], 1);
  CHECK_EQ(0xFFFF - w.t.rec[0][0], c[0]);
  CHECK_EQ(0xFFFF - w.t.rec[0][1], c[1]);
  CHECK_EQ(w.t.rec_at[1], 101);
  CHECK_EQ(0xFFFF - w.t.rec[1][0], c[99]);
  CHECK_EQ(0xFFFF - w.t.rec[1][1], c[100]);
  CHECK_EQ(0xFFFF - w.t.rec[1][2], c[101]);
  // a count that stands: the device didn't play
  wchk_cnt_init(&w);
  for (j = 0; j < 250; j++)
    c[j] = 0x1234;
  wchk_cnt_add(&w, c, 250);
  CHECK_EQ(w.moved, 0);
  CHECK_EQ(wchk_count(&w, 1, text), WCHK_FAIL);
  CHECK(strstr(text, "; the count hardly moved") != NULL);
  CHECK_EQ(wchk_count(&w, 0, text), WCHK_INFO);
}

static void test_sbt(void) {
  struct wchk_sbt s;
  static const char *const report[] = {
      "sb16test 1.6: checks the Sound Blaster 16 that games find",
      "ctl.poll16           PASS  100000 readings, 0 torn",
      "",
      "[summary] done",
      "pass=61 fail=0 known=3 info=40 skip=2",
      NULL};
  int i;

  wchk_sbt_init(&s);
  CHECK_EQ(wchk_sbt_verdict(&s, text), WCHK_FAIL); // no summary
  for (i = 0; report[i]; i++)
    wchk_sbt_line(&s, report[i]);
  CHECK(s.found);
  CHECK_EQ(s.pass, 61);
  CHECK_EQ(s.known, 3);
  CHECK_EQ(wchk_sbt_verdict(&s, text), WCHK_PASS);
  CHECK(strstr(text, "pass=61 fail=0 known=3 info=40; ctl.poll16 ") != NULL);
  wchk_sbt_line(&s, "pass=60 fail=1 known=3 info=40 skip=2 (stopped)");
  CHECK_EQ(wchk_sbt_verdict(&s, text), WCHK_FAIL);
}

// the counts /sim gives over 100,000 readings 15 us apart, in bursts of
// 250, as esswchk reads them
static void sim_counts(struct wchk_cnt *w, int old) {
  static u16 c[250];
  u32 i;
  int j;

  wchk_cnt_init(w);
  for (i = 0; i < 100000; i += 250) {
    for (j = 0; j < 250; j++)
      c[j] = wchk_sim_count((i + j) * 15, 176400.0, 0x2000, i + j, old);
    wchk_cnt_add(w, c, 250);
  }
}

static void test_count(void) {
  static struct wchk_cnt w;

  sim_counts(&w, 0);
  CHECK_EQ(wchk_count(&w, 1, text), WCHK_PASS);
  CHECK(strstr(text, "100000 readings, 0 torn") != NULL);
  CHECK_EQ(w.most, 0x1FFF);
  CHECK(w.wraps >= 30);
  sim_counts(&w, 1);
  CHECK(w.t.torn256 > 300);
  CHECK_EQ(w.t.torn128 + w.t.torn_other + w.t.back, 0);
  CHECK_EQ(wchk_count(&w, 0, text), WCHK_INFO); // ESS's VxD
  CHECK(strstr(text, "; one in 3") != NULL);
  CHECK_EQ(wchk_count(&w, 1, text), WCHK_FAIL); // a fixed VxD that tears
  wchk_cnt_init(&w);
  CHECK_EQ(wchk_count(&w, 1, text), WCHK_FAIL); // nothing read
  CHECK(strstr(text, "; nothing read") != NULL);
}

static void test_drain(void) {
  u32 runs[3];
  int i;

  for (i = 0; i < 3; i++)
    runs[i] = wchk_sim_drain(i, 0);
  CHECK_EQ(wchk_drain(runs, 3, text), WCHK_PASS);
  CHECK(strstr(text, "back 531, 532, 533 ms after") != NULL);
  for (i = 0; i < 3; i++)
    runs[i] = wchk_sim_drain(i, 1);
  CHECK_EQ(wchk_drain(runs, 3, text), WCHK_FAIL);
  CHECK(strstr(text, "at the DMA's end") != NULL);
  runs[0] = 0, runs[1] = 650, runs[2] = 700; // one never came back
  CHECK_EQ(wchk_drain(runs, 3, text), WCHK_INFO);
  runs[1] = runs[2] = 0;
  CHECK_EQ(wchk_drain(runs, 3, text), WCHK_FAIL);
  CHECK(strstr(text, "never came back") != NULL);
}

static void fm_sides(char side, int old, double *db) {
  static s16 pcm[2 * 2048];
  struct wchk_sides w;

  memset(&w, 0, sizeof(w));
  wchk_sim_fm(pcm, 2048, 0, side, old);
  wchk_sides_add(&w, pcm, 2048);
  wchk_sim_fm(pcm, 2048, 2048, side, old);
  wchk_sides_add(&w, pcm, 2048);
  db[0] = wchk_side_db(&w, 0);
  db[1] = wchk_side_db(&w, 1);
}

static void test_fm(void) {
  double db[2];

  fm_sides('l', 0, db);
  CHECK(fabs(db[0] + 12.3) < 0.2 && db[1] == -120);
  CHECK_EQ(wchk_fm_side(db[0], db[1], 'l', 1, text), WCHK_PASS);
  fm_sides('r', 0, db);
  CHECK_EQ(wchk_fm_side(db[0], db[1], 'r', 1, text), WCHK_PASS);
  fm_sides('l', 1, db); // ESS's ESFM.DRV: on the right
  CHECK_EQ(wchk_fm_side(db[0], db[1], 'l', 0, text), WCHK_KNOWN);
  CHECK(strstr(text, "TrueSides off; on the other side") != NULL);
  CHECK_EQ(wchk_fm_side(db[0], db[1], 'l', 1, text), WCHK_FAIL);
  CHECK_EQ(wchk_fm_side(-120, -120, 'l', 1, text), WCHK_FAIL);
  CHECK(strstr(text, "no FM") != NULL);
  CHECK_EQ(wchk_fm_side(-10, -12, 'r', 1, text), WCHK_FAIL);
  CHECK(strstr(text, "on both sides") != NULL);
  CHECK_EQ(wchk_fm_rate(49612.5, 30, text), WCHK_PASS);
  CHECK(strstr(text, "49612.50 Hz over 30 s, +0 ppm") != NULL);
  CHECK(strstr(text, "49716 Hz is +2086 ppm") != NULL);
  // Windows' millisecond of 1193 PIT counts reads it 153 ppm low
  CHECK_EQ(wchk_fm_rate(49604.9, 30, text), WCHK_PASS);
  CHECK_EQ(wchk_fm_rate(49716, 30, text), WCHK_FAIL);
  CHECK_EQ(wchk_fm_rate(49819.5, 30, text), WCHK_FAIL);
  CHECK_EQ(wchk_fm_rate(0, 30, text), WCHK_FAIL);
}

// polls in bursts of 250, 20 us apart, one every 55 ms: a torn count's
// 256 bytes ahead comes back at the next poll, a step back
static void sim_polls(struct wchk_pos *p, int old) {
  u32 i, us;

  wchk_pos_init(p);
  for (i = 0; i < 2000; i++) {
    us = i / 250 * 55000UL + i % 250 * 20;
    wchk_pos_add(p, wchk_sim_pos(us, 176.4, i, old), us / 1000, 176.4);
  }
}

static void test_sim_pos(void) {
  struct wchk_pos p;

  sim_polls(&p, 0);
  CHECK_EQ(wchk_position(&p, 440, text), WCHK_PASS);
  sim_polls(&p, 1);
  CHECK_EQ(wchk_position(&p, 440, text), WCHK_FAIL);
  CHECK_EQ(p.back, 40);
  CHECK(p.worst_back > 250 && p.worst_back <= 256);
}

// a song of 100 blocks of 100 ms, a note on in each: level for the blocks
// up to sound, silent after
static u8 song_level[100];
static u16 song_notes[100];

static void song_setup(struct wchk_song *s, long sound) {
  long k;

  memset(s, 0, sizeof(*s));
  for (k = 0; k < 100; k++) {
    song_level[k] = k < sound ? 20 : WCHK_SILENT;
    song_notes[k] = 1;
  }
  s->level = song_level;
  s->notes = song_notes;
  s->blocks = 100;
  s->block_ms = 100;
  s->lead_ms = 500;
  s->song_ms = 9000;
  s->sent = s->drv_msgs = 1000;
  s->have_drv = 1;
}

static void test_song(void) {
  struct wchk_song s;
  s16 pcm[2 * 100];
  long from, to, heard;
  int i;

  // a block's level
  memset(pcm, 0, sizeof(pcm));
  CHECK_EQ(wchk_level(pcm, 100), WCHK_SILENT);
  for (i = 0; i < 200; i++)
    pcm[i] = (s16)(i & 1 ? -16384 : 16384);
  CHECK_EQ(wchk_level(pcm, 100), 6); // half of full scale
  for (i = 0; i < 200; i++)
    pcm[i] = (s16)(i & 1 ? -1 : 1);
  CHECK(wchk_level(pcm, 100) >= WCHK_QUIET); // a bit's noise: silent
  // the sound to the end: no gap, the last block heard
  song_setup(&s, 100);
  CHECK_EQ(wchk_song_gap(&s, &from, &to, &heard), 0);
  CHECK_EQ(from, -1);
  CHECK_EQ(heard, 99);
  CHECK_EQ(wchk_song(&s, text), WCHK_PASS);
  CHECK(!strcmp(text, "the sound to 9.5 s of 9.0 s; 1000 sent; the driver "
                      "took 1000, refused none"));
  // silent from block 60 on while notes come: stopped at 5.5 s
  song_setup(&s, 60);
  CHECK_EQ(wchk_song_gap(&s, &from, &to, &heard), 40);
  CHECK_EQ(from, 60);
  CHECK_EQ(to, 99);
  CHECK_EQ(heard, 59);
  CHECK_EQ(wchk_song(&s, text), WCHK_FAIL);
  CHECK(
      !strncmp(text, "silent 5.5 to 9.5 s of 9.0 s while 40 notes came;", 49));
  // a silence of a second, or a rest without notes, stops nothing
  song_setup(&s, 100);
  for (i = 30; i < 40; i++)
    song_level[i] = WCHK_SILENT;
  for (i = 50; i < 80; i++) {
    song_level[i] = WCHK_SILENT;
    song_notes[i] = 0;
  }
  CHECK_EQ(wchk_song_gap(&s, &from, &to, &heard), 0);
  CHECK_EQ(wchk_song(&s, text), WCHK_PASS);
  // refusals, the calls' and the driver's, and a suspended device
  song_setup(&s, 100);
  s.refused = s.drv_refused = 12;
  s.first = s.drv_first = 3;
  s.first_at = s.drv_first_at = 761;
  s.suspended = 1;
  CHECK_EQ(wchk_song(&s, text), WCHK_FAIL);
  CHECK(strstr(text, "1000 sent, 12 refused from message 761 (error 3)"));
  CHECK(strstr(text, "the driver took 1000, refused 12 from message 761 "
                     "(error 3); suspended"));
  // messages that didn't reach the driver
  song_setup(&s, 100);
  s.drv_msgs = 999;
  CHECK_EQ(wchk_song(&s, text), WCHK_FAIL);
  // ESS's driver counts nothing, and no recording: the calls decide
  song_setup(&s, 100);
  s.have_drv = 0;
  s.level = 0;
  CHECK_EQ(wchk_song(&s, text), WCHK_PASS);
  CHECK(!strcmp(text, "not recorded; 1000 sent; the driver counts nothing "
                      "(before version 8)"));
  // a stream: every buffer back, or one missing
  song_setup(&s, 100);
  s.stream = 1;
  s.bufs = s.bufs_back = 37;
  s.took_ms = 9012;
  CHECK_EQ(wchk_song(&s, text), WCHK_PASS);
  CHECK(strstr(text, "; 37 of 37 buffers back in 9.0 s"));
  s.bufs_back = 36;
  CHECK_EQ(wchk_song(&s, text), WCHK_FAIL);
  // /sim: a sound while notes come
  song_setup(&s, 100);
  for (i = 0; i < 100; i++)
    song_notes[i] = i < 50;
  CHECK_EQ(wchk_sim_level(song_notes, 100, 49, 100), 30);
  CHECK_EQ(wchk_sim_level(song_notes, 100, 69, 100), 30);
  CHECK_EQ(wchk_sim_level(song_notes, 100, 70, 100), WCHK_SILENT);
}

int main(void) {
  test_fit();
  test_sides();
  test_pos();
  test_cnt();
  test_sbt();
  test_count();
  test_drain();
  test_fm();
  test_sim_pos();
  test_song();
  return CHECK_DONE("t_wchk");
}
