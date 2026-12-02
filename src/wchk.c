/*
 * esswchk's measures and verdicts, see wchk.h.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "wchk.h"

#define PI 3.14159265358979

const char *const wchk_rname[5] = {"PASS", "FAIL", "KNOWN", "INFO", "SKIP"};

// --- measures ----------------------------------------------------------------

void wchk_fit_add(struct wchk_fit *f, double t, double m) {
  f->n += 1;
  f->t += t;
  f->m += m;
  f->tt += t * t;
  f->tm += t * m;
}

double wchk_fit_slope(const struct wchk_fit *f) {
  double d = f->n * f->tt - f->t * f->t;

  return f->n < 3 || d <= 0 ? 0 : (f->n * f->tm - f->t * f->m) / d;
}

void wchk_sides_add(struct wchk_sides *w, const s16 *pcm, u16 frames) {
  u16 i;
  int k;
  double x;

  for (i = 0; i < frames; i++)
    for (k = 0; k < 2; k++) {
      x = pcm[2 * i + k];
      w->s[k] += x;
      w->ss[k] += x * x;
    }
  w->frames += frames;
}

double wchk_side_db(const struct wchk_sides *w, int side) {
  double m, p;

  if (!w->frames)
    return -120;
  m = w->s[side] / w->frames;
  p = (w->ss[side] / w->frames - m * m) / (32768.0 * 32768.0 / 2);
  return p > 1e-12 ? 10 * log10(p) : -120;
}

void wchk_pos_init(struct wchk_pos *p) { memset(p, 0, sizeof(*p)); }

void wchk_pos_add(struct wchk_pos *p, u32 pos, u32 ms, double bytes_per_ms) {
  u32 d, dt;

  if (p->have) {
    if (pos < p->last) {
      d = p->last - pos;
      p->back++;
      if (d > p->worst_back)
        p->worst_back = d;
    } else {
      d = pos - p->last;
      dt = ms - p->last_ms;
      if (d > bytes_per_ms * (dt + 2.0) + 1024) {
        p->over++;
        if (d > p->worst_over) {
          p->worst_over = d;
          p->worst_ms = dt;
        }
      }
    }
  }
  p->have = 1;
  p->last = pos;
  p->last_ms = ms;
  p->n++;
}

void wchk_cnt_init(struct wchk_cnt *c) {
  memset(c, 0, sizeof(*c));
  tears_init(&c->t, 0x10000UL, 2, 4096);
}

// the count falls as the DMA moves
static u16 cnt_pos(u16 count) { return (u16)(0xFFFF - count); }

// a series' first reading, which tears_add can't judge, against the step
// of the next two: counted and left out when it's torn, so that the step
// from it isn't a step back; 1 then. Only a reading ahead is torn, as a
// byte between the count's two puts it: one behind comes before a pause,
// Windows running something between it and the next reading, which a step
// from one side can't tell from a tear
static int cnt_first_torn(struct tears *t, const u16 *count) {
  s32 step = (s16)(cnt_pos(count[2]) - cnt_pos(count[1]));
  s32 dev = (s16)(cnt_pos(count[0]) - cnt_pos(count[1])) + step;

  if (step < -TEARS_NEAR || step > TEARS_NEAR || dev < TEARS_NEAR)
    return 0;
  t->readings++;
  if (dev < 2 * TEARS_NEAR)
    t->torn128++;
  else if (dev < 4 * TEARS_NEAR)
    t->torn256++;
  else
    t->torn_other++;
  if (dev > (t->worst < 0 ? -t->worst : t->worst))
    t->worst = dev;
  if (t->nrec < TEARS_REC)
    t->rec_first |= (u8)(1 << t->nrec);
  tears_keep(t, t->readings, cnt_pos(count[0]), cnt_pos(count[1]),
             cnt_pos(count[2]));
  return 1;
}

// counts s to e - 1, one series, into c's tears
static void cnt_series(struct wchk_cnt *c, const u16 *count, unsigned s,
                       unsigned e) {
  u16 pos[64];
  unsigned k = 0;

  if (e - s >= 3 && cnt_first_torn(&c->t, count + s))
    s++;
  for (; s < e; s++) {
    pos[k++] = cnt_pos(count[s]);
    if (k == sizeof(pos) / sizeof(pos[0])) {
      tears_add(&c->t, pos, k);
      k = 0;
    }
  }
  tears_add(&c->t, pos, k);
  tears_break(&c->t);
}

void wchk_cnt_add(struct wchk_cnt *c, const u16 *count, unsigned n) {
  unsigned i, s = 0;

  for (i = 0; i < n; i++) {
    if (count[i] > c->most)
      c->most = count[i];
    if (!i)
      continue;
    if (count[i] != count[i - 1])
      c->moved++;
    if ((u32)count[i] >= (u32)count[i - 1] + WCHK_WRAP) {
      cnt_series(c, count, s, i); // the ring wrapped: a new series
      s = i;
      c->wraps++;
    }
  }
  cnt_series(c, count, s, n); // a gap before the next burst
}

void wchk_sbt_init(struct wchk_sbt *s) { memset(s, 0, sizeof(*s)); }

void wchk_sbt_line(struct wchk_sbt *s, const char *line) {
  unsigned v[5];
  size_t n;

  if (sscanf(line, "pass=%u fail=%u known=%u info=%u skip=%u", &v[0], &v[1],
             &v[2], &v[3], &v[4]) == 5) {
    s->found = 1;
    s->pass = v[0];
    s->fail = v[1];
    s->known = v[2];
    s->info = v[3];
    s->skip = v[4];
  } else if (!strncmp(line, "ctl.poll16 ", 11) && !s->poll16[0]) {
    strncpy(s->poll16, line, sizeof(s->poll16) - 1);
    n = strcspn(s->poll16, "\r\n");
    s->poll16[n] = 0;
  }
}

// --- verdicts ----------------------------------------------------------------

int wchk_count(const struct wchk_cnt *c, int fixed, char *text) {
  const struct tears *t = &c->t;
  u32 torn = tears_torn(t);
  int still = c->moved < t->readings / 64;
  int n = sprintf(text,
                  "%lu readings, %lu torn (%lu near 128, %lu near 256, %lu "
                  "more), the worst %ld off, %lu steps back",
                  (unsigned long)t->readings, (unsigned long)torn,
                  (unsigned long)t->torn128, (unsigned long)t->torn256,
                  (unsigned long)t->torn_other, (long)t->worst,
                  (unsigned long)t->back);

  if (t->readings && still)
    n += sprintf(text + n, "; the count hardly moved");
  if (!fixed) {
    if (torn)
      sprintf(text + n, "; one in %lu, as ESS's VxD reads it",
              (unsigned long)(t->readings / torn));
    else
      strcpy(text + n, "; as ESS's VxD reads it");
    return WCHK_INFO;
  }
  if (!t->readings) {
    strcpy(text + n, "; nothing read");
    return WCHK_FAIL;
  }
  return torn || t->back || still ? WCHK_FAIL : WCHK_PASS;
}

int wchk_position(const struct wchk_pos *p, u32 ms, char *text) {
  sprintf(text,
          "%lu positions over %lu ms: %lu steps back (the worst %lu bytes), "
          "%lu steps past the rate (the worst %lu bytes in %lu ms)",
          (unsigned long)p->n, (unsigned long)ms, (unsigned long)p->back,
          (unsigned long)p->worst_back, (unsigned long)p->over,
          (unsigned long)p->worst_over, (unsigned long)p->worst_ms);
  if (p->n < 2)
    return WCHK_FAIL;
  return p->back || p->over ? WCHK_FAIL : WCHK_PASS;
}

int wchk_drain(const u32 *last_ms, int n, char *text) {
  u32 first = 0;
  int i, k;

  k = sprintf(text, "the last header back");
  for (i = 0; i < n; i++) {
    k += sprintf(text + k, i ? ", %lu" : " %lu", (unsigned long)last_ms[i]);
    if (last_ms[i] && (!first || last_ms[i] < first))
      first = last_ms[i];
  }
  k += sprintf(text + k,
               " ms after the first write; the DAC plays its end at %u ms",
               WCHK_DRAIN_MS);
  if (!first) {
    strcpy(text + k, "; it never came back");
    return WCHK_FAIL;
  }
  if (first < WCHK_DRAIN_MS) {
    strcpy(text + k, "; back before the DAC played it, at the DMA's end");
    return WCHK_FAIL;
  }
  if (first > WCHK_DRAIN_SLOW) {
    sprintf(text + k, "; later than %u ms", WCHK_DRAIN_SLOW);
    return WCHK_INFO;
  }
  return WCHK_PASS;
}

int wchk_fm_side(double left_db, double right_db, char want, int true_sides,
                 char *text) {
  double on = want == 'l' ? left_db : right_db;
  double off = want == 'l' ? right_db : left_db;
  int n = sprintf(text, "left %.1f, right %.1f dBFS, panned %s; TrueSides %s",
                  left_db, right_db, want == 'l' ? "left" : "right",
                  true_sides ? "on" : "off");

  if (on < -60 && off < -60) {
    strcpy(text + n, "; no FM in the recording");
    return WCHK_FAIL;
  }
  if (on - off >= 20)
    return WCHK_PASS;
  if (off - on >= 20) {
    strcpy(text + n, "; on the other side");
    return true_sides ? WCHK_FAIL : WCHK_KNOWN;
  }
  strcpy(text + n, "; on both sides");
  return WCHK_FAIL;
}

int wchk_fm_rate(double hz, double secs, char *text) {
  double ppm = (hz / WCHK_FM_HZ - 1) * 1e6;

  sprintf(text,
          "%.2f Hz over %.0f s, %+.0f ppm from %.1f Hz (the data sheet's "
          "49716 Hz is %+.0f ppm)",
          hz, secs, hz ? ppm : 0, WCHK_FM_HZ, (49716.0 / WCHK_FM_HZ - 1) * 1e6);
  if (!hz)
    return WCHK_FAIL;
  return fabs(ppm) <= 500 ? WCHK_PASS : WCHK_FAIL;
}

int wchk_sbt_verdict(const struct wchk_sbt *s, char *text) {
  int n;

  if (!s->found) {
    strcpy(text, "sb16test's report has no summary");
    return WCHK_FAIL;
  }
  n = sprintf(text, "sb16test in a DOS box: pass=%u fail=%u known=%u info=%u",
              s->pass, s->fail, s->known, s->info);
  if (s->poll16[0])
    sprintf(text + n, "; %.*s", (int)(WCHK_TEXT - n - 3), s->poll16);
  return s->fail ? WCHK_FAIL : WCHK_PASS;
}

// --- a song played to its end ------------------------------------------------

u8 wchk_level(const s16 *pcm, u16 frames) {
  double ss = 0, db;
  u16 i;

  for (i = 0; i < 2 * frames; i++)
    ss += (double)pcm[i] * pcm[i];
  if (!frames || ss < 0.5)
    return WCHK_SILENT;
  db = -10 * log10(ss / (2.0 * frames) / (32768.0 * 32768.0));
  if (db < 0)
    db = 0;
  if (db > 254)
    db = 254;
  return (u8)(db + 0.5);
}

// a silence of n blocks with notes on in it: does it stop the song
static int gap(const struct wchk_song *s, long n, u32 notes) {
  return n * s->block_ms >= WCHK_GAP_MS && notes >= WCHK_GAP_NOTES;
}

u32 wchk_song_gap(const struct wchk_song *s, long *from, long *to,
                  long *heard) {
  long k, run = -1;
  u32 notes = 0, found = 0;

  *from = *to = *heard = -1;
  for (k = 0; s->level && k < (long)s->blocks; k++) {
    if (s->level[k] < WCHK_QUIET) {
      if (run >= 0 && *from < 0 && gap(s, k - run, notes)) {
        *from = run;
        *to = k - 1;
        found = notes;
      }
      *heard = k;
      run = -1;
    } else {
      if (run < 0) {
        run = k;
        notes = 0;
      }
      notes += s->notes[k];
    }
  }
  if (run >= 0 && *from < 0 && gap(s, k - run, notes)) {
    *from = run;
    *to = k - 1;
    found = notes;
  }
  return found;
}

// block k's start in the song, in seconds
static double block_s(const struct wchk_song *s, long k) {
  return (k * s->block_ms - s->lead_ms) / 1000;
}

// what the recording heard, into text; 1 if the sound stopped early
static int heard_text(const struct wchk_song *s, char *text, unsigned *n) {
  long from, to, heard;
  u32 notes = wchk_song_gap(s, &from, &to, &heard);
  double song = s->song_ms / 1000.0;

  if (!s->level) {
    *n += sprintf(text + *n, "not recorded");
    return 0;
  }
  if (heard < 0) {
    *n += sprintf(text + *n, "no sound at all in %.1f s", song);
    return 1;
  }
  if (from >= 0) {
    *n += sprintf(text + *n,
                  "silent %.1f to %.1f s of %.1f s while %lu "
                  "notes came",
                  block_s(s, from), block_s(s, to + 1), song,
                  (unsigned long)notes);
    return 1;
  }
  *n += sprintf(text + *n, "the sound to %.1f s of %.1f s",
                block_s(s, heard + 1), song);
  return 0;
}

// the driver's counts after the session, into text; 1 if they show a
// failure
static int drv_text(const struct wchk_song *s, int compare, char *text,
                    unsigned *n) {
  int fail = 0;

  if (!s->have_drv) {
    *n += sprintf(text + *n, "; the driver counts nothing (before version 8)");
    return 0;
  }
  *n += sprintf(text + *n, "; the driver took %lu", (unsigned long)s->drv_msgs);
  if (compare && s->drv_msgs != s->sent)
    fail = 1;
  if (s->drv_refused) {
    *n += sprintf(text + *n, ", refused %lu from message %lu (error %u)",
                  (unsigned long)s->drv_refused, (unsigned long)s->drv_first_at,
                  s->drv_first);
    fail = 1;
  } else {
    *n += sprintf(text + *n, ", refused none");
  }
  if (s->suspended) {
    *n += sprintf(text + *n, "; suspended");
    fail = 1;
  }
  return fail;
}

int wchk_song(const struct wchk_song *s, char *text) {
  unsigned n = 0;
  int fail = heard_text(s, text, &n);

  n += sprintf(text + n, "; %lu sent", (unsigned long)s->sent);
  if (s->refused) {
    n += sprintf(text + n, ", %lu refused from message %lu (error %u)",
                 (unsigned long)s->refused, (unsigned long)s->first_at,
                 s->first);
    fail = 1;
  }
  fail |= drv_text(s, 1, text, &n);
  if (s->stream) {
    n += sprintf(text + n, "; %lu of %lu buffers back",
                 (unsigned long)s->bufs_back, (unsigned long)s->bufs);
    if (s->bufs_back == s->bufs)
      sprintf(text + n, " in %.1f s", s->took_ms / 1000.0);
    else
      fail = 1;
  }
  return fail ? WCHK_FAIL : WCHK_PASS;
}

// --- a program's sessions while it plays a song ------------------------------

// a long line cut to a verdict's text
static void cut_text(char *text, const char *buf) {
  strncpy(text, buf, WCHK_TEXT - 1);
  text[WCHK_TEXT - 1] = 0;
}

static const char *dev_name(int dev) { return dev ? "OPL3" : "ESFM"; }

void wchk_watch_start(struct wchk_watch *w, const struct wchk_count *c) {
  memset(w, 0, sizeof(*w));
  w->prev[0] = c[0];
  w->prev[1] = c[1];
  w->cur[0] = w->cur[1] = -1;
  w->t_first = w->t_last = WCHK_NONE;
  w->state = -1;
  w->t_play = w->t_stop = w->zero = WCHK_NONE;
}

void wchk_watch_player(struct wchk_watch *w, u32 t, int state, u32 pos) {
  w->state = state;
  if (state == 0 && w->t_play != WCHK_NONE && w->t_stop == WCHK_NONE)
    w->t_stop = t;
  if (state != 1)
    return;
  if (w->t_play == WCHK_NONE) {
    w->t_play = t;
  } else if (pos + 5000 < w->pos) {
    // back to the start: the song again, or the next one
    w->restarts++;
    w->p_back = w->pos;
    w->zero = WCHK_NONE;
  }
  w->pos = pos;
  if (pos > w->p_max)
    w->p_max = pos;
  // a position lags the time it's read at, so the least difference is
  // the closest to the start; 0 can come before the start
  if (pos && t >= pos && (w->zero == WCHK_NONE || t - pos < w->zero))
    w->zero = t - pos;
}

// a session of device dev that opened by t, or -1 past WCHK_SESSIONS
static int sess_new(struct wchk_watch *w, int dev, u32 t) {
  struct wchk_sess *s;

  if (w->n >= WCHK_SESSIONS) {
    w->more++;
    return -1;
  }
  s = &w->s[w->n];
  memset(s, 0, sizeof(*s));
  s->dev = dev;
  s->t_open = t;
  s->t_close = s->t_first = s->t_last = s->t_reset = WCHK_NONE;
  return w->n++;
}

void wchk_watch_read(struct wchk_watch *w, u32 t, const struct wchk_count *c) {
  int d, i;

  for (d = 0; d < 2; d++) {
    const struct wchk_count *n = &c[d];
    struct wchk_sess *s;

    i = w->cur[d];
    if (n->opens != w->prev[d].opens) {
      u16 opened = (u16)(n->opens - w->prev[d].opens);
      // the session before ended, its last messages perhaps unseen
      if (i >= 0 && !w->s[i].closed) {
        w->s[i].closed = 1;
        w->s[i].t_close = t;
      }
      if (opened > 1)
        w->unseen = (u16)(w->unseen + opened - 1);
      i = w->cur[d] = sess_new(w, d, t);
    }
    w->prev[d] = *n;
    if (i < 0)
      continue;
    s = &w->s[i];
    if (n->msgs != s->c.msgs) {
      if (s->t_first == WCHK_NONE)
        s->t_first = t;
      s->t_last = t;
      s->p_last = w->pos;
      if (w->t_first == WCHK_NONE)
        w->t_first = t;
      w->t_last = t;
    }
    if (n->resets != s->c.resets) {
      s->t_reset = t;
      s->p_reset = w->pos;
    }
    if (!s->closed && !n->open) {
      s->closed = 1;
      s->t_close = t;
    }
    s->c = *n;
  }
}

int wchk_watch_main(const struct wchk_watch *w) {
  int i, best = -1;

  for (i = 0; i < w->n; i++)
    if (w->s[i].c.msgs && (best < 0 || w->s[i].c.msgs >= w->s[best].c.msgs))
      best = i;
  return best;
}

u32 wchk_watch_reach(const struct wchk_watch *w, int m, u32 count_ms) {
  const struct wchk_sess *x;
  u32 t;

  if (m < 0)
    return 0;
  x = &w->s[m];
  if (w->zero == WCHK_NONE || x->t_last == WCHK_NONE || x->t_last < w->zero)
    return count_ms;
  t = x->t_last - w->zero;
  return t < count_ms ? t : count_ms;
}

void wchk_ends_text(const u32 *ends, int tracks, u32 reach_ms, char *text) {
  int hit[4], n = 0, t, i;
  unsigned k;

  for (t = 0; t < tracks && n < 4; t++)
    if ((ends[t] > reach_ms ? ends[t] - reach_ms : reach_ms - ends[t]) <=
        WCHK_LATE_MS)
      hit[n++] = t;
  text[0] = 0;
  if (!n)
    return;
  k = sprintf(text, "track%s", n > 1 ? "s " : " ");
  for (i = 0; i < n; i++)
    k += sprintf(text + k, "%s%d",
                 !i           ? ""
                 : i == n - 1 ? " and "
                              : ", ",
                 hit[i]);
  k += sprintf(text + k, " end%s (", n > 1 ? "" : "s");
  for (i = 0; i < n; i++)
    k += sprintf(text + k, "%s%.1f",
                 !i           ? ""
                 : i == n - 1 ? " and "
                              : ", ",
                 ends[hit[i]] / 1000.0);
  sprintf(text + k, " s)");
}

void wchk_sess_text(const struct wchk_sess *s, char *text) {
  char buf[400];
  unsigned n;

  n = sprintf(buf, "the %s device, open %.1f", dev_name(s->dev),
              s->t_open / 1000.0);
  if (s->closed)
    n += sprintf(buf + n, " to %.1f s", s->t_close / 1000.0);
  else
    n += sprintf(buf + n, " s to the end");
  n += sprintf(buf + n, ": %lu messages", (unsigned long)s->c.msgs);
  if (s->t_first != WCHK_NONE)
    n += sprintf(
        buf + n, " from %.1f to %.1f s, the last %02X %02X %02X",
        s->t_first / 1000.0, s->t_last / 1000.0, (unsigned)(s->c.last & 0xFF),
        (unsigned)(s->c.last >> 8 & 0xFF), (unsigned)(s->c.last >> 16 & 0xFF));
  n += sprintf(buf + n, "; %lu notes on, %lu long, %u resets",
               (unsigned long)s->c.notes, (unsigned long)s->c.longs,
               s->c.resets);
  if (s->c.refused)
    sprintf(buf + n, ", refused %u from message %lu (error %u)", s->c.refused,
            (unsigned long)s->c.first_at, s->c.first);
  else
    sprintf(buf + n, ", none refused");
  cut_text(text, buf);
}

// where the recording heard the sound stop: 1 with the song's time in *at,
// 2 for no sound at all, 0 for a sound to the end or no recording
static int sound_stop(const struct wchk_song *s, double *at) {
  long from, to, heard;

  if (!s->level)
    return 0;
  wchk_song_gap(s, &from, &to, &heard);
  if (heard < 0)
    return 2;
  *at = block_s(s, from);
  return from >= 0;
}

int wchk_player(const struct wchk_song *s, const struct wchk_watch *w,
                u32 song_msgs, u32 reach_ms, char *text) {
  char buf[400];
  unsigned n;
  int fail = 0, m = wchk_watch_main(w);
  const struct wchk_sess *x;

  if (m < 0) {
    sprintf(buf,
            "the %s device: the program opened it (%d sessions) and "
            "sent no message",
            dev_name(w->n ? w->s[0].dev : 0), w->n);
    cut_text(text, buf);
    return WCHK_FAIL;
  }
  x = &w->s[m];
  n = sprintf(buf, "the %s device: its messages ", dev_name(x->dev));
  if (reach_ms + WCHK_LATE_MS < s->song_ms) {
    n += sprintf(buf + n, "stopped at");
    fail = 1;
  } else {
    n += sprintf(buf + n, "to");
  }
  n += sprintf(buf + n, " %.1f s of %.1f s (%lu of %lu)", reach_ms / 1000.0,
               s->song_ms / 1000.0, (unsigned long)x->c.msgs,
               (unsigned long)song_msgs);
  if (x->c.refused) {
    n += sprintf(buf + n, ", refused %u from message %lu (error %u)",
                 x->c.refused, (unsigned long)x->c.first_at, x->c.first);
    fail = 1;
  } else {
    n += sprintf(buf + n, ", none refused");
  }
  if (x->t_reset != WCHK_NONE && x->t_reset >= x->t_last)
    n += sprintf(buf + n, ", then a reset");
  if (s->suspended) {
    n += sprintf(buf + n, "; suspended");
    fail = 1;
  }
  if (w->t_play != WCHK_NONE)
    n += sprintf(buf + n, "; the program on to %.1f s", w->p_max / 1000.0);
  n += sprintf(buf + n, "; ");
  fail |= heard_text(s, buf, &n);
  cut_text(text, buf);
  return fail ? WCHK_FAIL : WCHK_PASS;
}

void wchk_player_cause(const struct wchk_song *s, const struct wchk_watch *w,
                       u32 reach_ms, char *text) {
  char buf[400];
  int m = wchk_watch_main(w);
  const struct wchk_sess *x = m >= 0 ? &w->s[m] : 0;
  int early = reach_ms + WCHK_LATE_MS < s->song_ms;
  double quiet = 0, reach = reach_ms / 1000.0;
  int stop = sound_stop(s, &quiet);

  if (!x)
    sprintf(buf, "the program sent the device nothing");
  else if (x->c.refused)
    sprintf(buf,
            "the driver refused message %lu of the session (error %u): "
            "the stop is in the driver's answers",
            (unsigned long)x->c.first_at, x->c.first);
  else if (s->suspended)
    sprintf(buf, "the device was suspended, and the driver refused what came "
                 "after: a power event");
  else if (stop == 2)
    sprintf(buf,
            "no sound came while the messages went on to %.1f s and "
            "none was refused: the driver or the chip",
            reach);
  else if (stop && quiet + WCHK_LATE_MS / 1000.0 < reach)
    sprintf(buf,
            "the sound stopped at %.1f s, the messages went on to %.1f s "
            "and none was refused: the driver or the chip",
            quiet, reach);
  else if (!early)
    sprintf(buf, "the song played to its end");
  else if (w->t_play != WCHK_NONE && w->p_max > reach_ms + WCHK_LATE_MS)
    sprintf(buf,
            "nothing was refused, and the program's position went on "
            "to %.1f s after its messages stopped at %.1f s: the program "
            "stopped sending%s",
            w->p_max / 1000.0, reach,
            x->t_reset != WCHK_NONE && x->t_reset >= x->t_last
                ? ", then reset the device"
                : "");
  else if (w->t_stop != WCHK_NONE)
    sprintf(buf,
            "nothing was refused, and the program stopped at %.1f s: "
            "it ended the song there",
            w->p_max / 1000.0);
  else
    sprintf(buf,
            "nothing was refused, and the program's messages stopped "
            "at %.1f s",
            reach);
  cut_text(text, buf);
}

int wchk_reach_early(const struct wchk_reach *r) {
  return r->played && !r->refused && r->reach_ms + WCHK_LATE_MS < r->song_ms;
}

// two places in a song alike, WCHK_LATE_MS apart at most
static int alike(u32 a, u32 b) {
  return (a > b ? a - b : b - a) <= WCHK_LATE_MS;
}

void wchk_copies_text(const struct wchk_reach *orig,
                      const struct wchk_reach *eot,
                      const struct wchk_reach *late, u32 late_from_ms,
                      const char *ends, char *text) {
  char buf[400];
  unsigned n;
  double from = late_from_ms / 1000.0;

  text[0] = 0;
  if (!eot->played)
    return;
  n = sprintf(buf, "the copy whose tracks all end at %.1f s ",
              eot->song_ms / 1000.0);
  if (!wchk_reach_early(eot)) {
    if (ends && ends[0])
      sprintf(buf + n,
              "played to its end, the same messages at the same "
              "times: the program stops the song where %.90s, not the "
              "driver",
              ends);
    else
      sprintf(buf + n,
              "played to its end, the same messages at the same "
              "times: the program stops the song by its tracks' ends, not "
              "the driver");
  } else if (!alike(eot->reach_ms, orig->reach_ms)) {
    sprintf(buf + n, "stopped at %.1f s, the song at %.1f s: no cause found",
            eot->reach_ms / 1000.0, orig->reach_ms / 1000.0);
  } else {
    n += sprintf(buf + n, "stopped there too: not the tracks' ends");
    if (late->played && !wchk_reach_early(late))
      sprintf(buf + n,
              "; the copy from %.1f s played to its end: not the "
              "song there, the stop came %.1f s into the playing",
              from, orig->reach_ms / 1000.0);
    else if (late->played &&
             alike(late->reach_ms + late_from_ms, orig->reach_ms))
      sprintf(buf + n,
              "; the copy from %.1f s stopped at the same place, "
              "%.1f s into it: something in the song at %.1f s",
              from, late->reach_ms / 1000.0, orig->reach_ms / 1000.0);
    else if (late->played)
      sprintf(buf + n, "; the copy from %.1f s stopped at %.1f s of it", from,
              late->reach_ms / 1000.0);
  }
  cut_text(text, buf);
}

// --- /sim --------------------------------------------------------------------

u16 wchk_sim_count(u32 us, double rate, u16 ring, u32 i, int old) {
  u32 moved = (u32)(us / 1e6 * rate) % ring;
  u16 count = (u16)(ring - 1 - moved);

  if (old && i % 300 == 150 && count >= 0x110)
    count = (u16)(count - 0x100);
  return count;
}

u32 wchk_sim_pos(u32 us, double bytes_per_ms, u32 i, int old) {
  u32 pos = (u32)(us / 1000.0 * bytes_per_ms);

  return old && i % 50 == 25 ? pos + 256 : pos;
}

u32 wchk_sim_drain(int run, int old) { return (old ? 468 : 531) + run; }

u8 wchk_sim_level(const u16 *notes, u32 blocks, u32 k, double block_ms) {
  u32 back = (u32)(2000 / block_ms), j;

  for (j = k >= back ? k - back : 0; j <= k && j < blocks; j++)
    if (notes[j])
      return 30;
  return WCHK_SILENT;
}

void wchk_sim_fm(s16 *pcm, u16 frames, u32 at, char side, int old) {
  u16 i;
  int k = (side == 'l') != (old != 0) ? 0 : 1;

  for (i = 0; i < frames; i++) {
    pcm[2 * i + k] =
        (s16)(8000 * sin(2 * PI * 440.0 * (double)(at + i) / WCHK_FM_HZ));
    pcm[2 * i + 1 - k] = 0;
  }
}
