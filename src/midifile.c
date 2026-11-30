/*
 * Reads a standard MIDI file into the events a player sends (midifile.h).
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include <string.h>

#include "midifile.h"

// a track while the tracks merge: where its next event is, and its tick
struct mf_track {
  u32 at, end; // its next event's byte, and its end
  u32 tick;    // its next event's tick
  u8 status;   // the running status
  u8 done;
};

static struct mf_track trk[MF_MAX_TRACKS];

static u32 be32(const u8 MF_HUGE *p) {
  return (u32)p[0] << 24 | (u32)p[1] << 16 | (u32)p[2] << 8 | p[3];
}

static u32 le32(const u8 MF_HUGE *p) {
  return (u32)p[3] << 24 | (u32)p[2] << 16 | (u32)p[1] << 8 | p[0];
}

// a variable-length number at *at, of at most 4 bytes before end; 0, or
// -1 if it doesn't end in time
static int vlq(const u8 MF_HUGE *d, u32 *at, u32 end, u32 *v) {
  int n;

  *v = 0;
  for (n = 0; n < 4; n++) {
    u8 b;
    if (*at >= end)
      return -1;
    b = d[(*at)++];
    *v = *v << 7 | (b & 0x7F);
    if (!(b & 0x80))
      return 0;
  }
  return -1;
}

// the next event's delta of track t, or the track done at its end
static int next_tick(const u8 MF_HUGE *d, struct mf_track *t) {
  u32 delta;

  if (t->at >= t->end) {
    t->done = 1;
    return 0;
  }
  if (vlq(d, &t->at, t->end, &delta))
    return -1;
  t->tick += delta;
  return 0;
}

// the SMF in d's size bytes: a RIFF RMID's data chunk, or d itself; its
// offset in d, or -1 without one
static long smf_at(const u8 MF_HUGE *d, u32 size) {
  u32 i, n = 0;

  if (size >= 12 && d[0] == 'R' && d[1] == 'I' && d[2] == 'F' && d[3] == 'F' &&
      d[8] == 'R' && d[9] == 'M' && d[10] == 'I' && d[11] == 'D') {
    for (i = 12; i + 8 <= size; i += 8 + n + (n & 1)) {
      n = le32(d + i + 4);
      if (d[i] == 'd' && d[i + 1] == 'a' && d[i + 2] == 't' && d[i + 3] == 'a')
        return (long)(i + 8);
    }
    return -1;
  }
  return 0;
}

const char *mf_error(int err) {
  switch (err) {
  case 0:
    return "read";
  case MF_E_FORMAT:
    return "not a standard MIDI file";
  case MF_E_SMPTE:
    return "in SMPTE time";
  case MF_E_TRACK:
    return "a track can't be read";
  case MF_E_TRACKS:
    return "more than 64 tracks";
  case MF_E_FULL:
    return "more events than the memory holds";
  case MF_E_CUT:
    return "no event after the copy's start";
  }
  return "?";
}

int mf_read(const u8 MF_HUGE *d, u32 size, struct mf_song *s,
            struct mf_event MF_HUGE *ev, u32 cap) {
  u32 i, n, hdr, last = 0;
  u32 tempo = 500000UL;
  double secs = 0;
  int t, best;

  memset(s, 0, sizeof(*s));
  // RIFF RMID: the SMF is its data chunk
  if (smf_at(d, size) < 0)
    return MF_E_FORMAT;
  s->body = (u32)smf_at(d, size);
  if (s->body) {
    n = le32(d + s->body - 4);
    d += s->body;
    size = n < size - s->body ? n : size - s->body;
  }
  if (size < 14 || d[0] != 'M' || d[1] != 'T' || d[2] != 'h' || d[3] != 'd')
    return MF_E_FORMAT;
  hdr = be32(d + 4);
  s->format = (u16)(d[8] << 8 | d[9]);
  n = (u32)d[10] << 8 | d[11];
  s->division = (u16)(d[12] << 8 | d[13]);
  if (s->division & 0x8000)
    return MF_E_SMPTE;
  if (!s->division)
    return MF_E_FORMAT;
  if (n > MF_MAX_TRACKS)
    return MF_E_TRACKS;
  // each track's chunk, other chunks passed by
  i = 8 + hdr;
  for (t = 0; t < (int)n; t++) {
    u32 len;
    while (i + 8 <= size && (d[i] != 'M' || d[i + 1] != 'T' ||
                             d[i + 2] != 'r' || d[i + 3] != 'k'))
      i += 8 + be32(d + i + 4);
    if (i + 8 > size)
      break;
    len = be32(d + i + 4);
    trk[t].at = i + 8;
    trk[t].end = len < size - i - 8 ? i + 8 + len : size;
    trk[t].tick = 0;
    trk[t].status = 0;
    trk[t].done = 0;
    if (next_tick(d, &trk[t]))
      return MF_E_TRACK;
    i = trk[t].end;
  }
  s->tracks = (u16)t;
  // the merge: the earliest next event, of the first track that has it
  for (;;) {
    struct mf_track *k;
    u32 data = 0, at;
    u16 len = 0;
    u8 b;

    best = -1;
    for (t = 0; t < s->tracks; t++)
      if (!trk[t].done && (best < 0 || trk[t].tick < trk[best].tick))
        best = t;
    if (best < 0)
      break;
    k = &trk[best];
    secs += (double)(k->tick - last) * tempo / 1e6 / s->division;
    last = k->tick;
    at = k->at;
    b = d[at];
    if (b == 0xFF) {
      u32 mlen;
      u8 type;
      if (at + 2 > k->end)
        return MF_E_TRACK;
      type = d[at + 1];
      at += 2;
      if (vlq(d, &at, k->end, &mlen) || at + mlen > k->end)
        return MF_E_TRACK;
      if (type == 0x51 && mlen >= 3) {
        tempo = (u32)d[at] << 16 | (u32)d[at + 1] << 8 | d[at + 2];
        data = (u32)MF_TEMPO << 24 | tempo;
        s->tempos++;
      }
      at += mlen;
    } else if (b == 0xF0 || b == 0xF7) {
      u32 slen;
      at++;
      if (vlq(d, &at, k->end, &slen) || at + slen > k->end)
        return MF_E_TRACK;
      k->status = 0;
      if (b == 0xF0 && slen + 1 < 0x10000UL) {
        data = (u32)MF_SYSEX << 24 | at;
        len = (u16)(slen + 1);
      } else if (b == 0xF7 && slen && slen < 0x10000UL) {
        data = (u32)MF_RAW << 24 | at;
        len = (u16)slen;
      }
      if (len)
        s->sysex++;
      at += slen;
    } else {
      u8 st = k->status;
      int size2;
      if (b & 0x80) {
        st = k->status = b;
        at++;
      } else if (!st) {
        return MF_E_TRACK; // data without a status
      }
      size2 = (st & 0xE0) == 0xC0 ? 1 : 2;
      if (at + size2 > k->end)
        return MF_E_TRACK;
      if (st < 0xF0) {
        data = st | (u32)d[at] << 8;
        if (size2 == 2)
          data |= (u32)d[at + 1] << 16;
        s->msgs++;
        if ((st & 0xF0) == 0x90 && size2 == 2 && d[at + 1]) {
          if (!s->notes)
            s->first_note_ms = (u32)(secs * 1000 + 0.5);
          s->notes++;
          s->last_note_ms = (u32)(secs * 1000 + 0.5);
        }
      }
      at += size2;
    }
    if (data || len) {
      if (ev) {
        if (s->events >= cap)
          return MF_E_FULL;
        ev[s->events].tick = k->tick;
        ev[s->events].ms = (u32)(secs * 1000 + 0.5);
        ev[s->events].data = data;
        ev[s->events].len = len;
        ev[s->events].track = (u16)best;
      }
      s->events++;
      if (MF_KIND(data) != MF_TEMPO)
        s->ms = (u32)(secs * 1000 + 0.5);
    }
    k->at = at;
    if (next_tick(d, k))
      return MF_E_TRACK;
    if (k->done)
      s->ends[best] = (u32)(secs * 1000 + 0.5);
  }
  return 0;
}

u32 mf_nth_msg(const struct mf_event MF_HUGE *ev, u32 events, u32 at, u32 n) {
  for (; at < events; at++)
    if (MF_KIND(ev[at].data) == MF_MSG && n && !--n)
      return at;
  return events;
}

// --- the copies --------------------------------------------------------------

// what a copy writes: at most cap bytes to p, all of them counted in at
struct mf_out {
  u8 MF_HUGE *p;
  u32 at, cap;
};

static void put1(struct mf_out *o, u8 b) {
  if (o->p && o->at < o->cap)
    o->p[o->at] = b;
  o->at++;
}

static void put_vlq(struct mf_out *o, u32 v) {
  u8 b[5];
  int n = 0;

  do {
    b[n++] = (u8)(v & 0x7F);
    v >>= 7;
  } while (v);
  while (n--)
    put1(o, (u8)(b[n] | (n ? 0x80 : 0)));
}

static void put32(struct mf_out *o, u32 v) {
  put1(o, (u8)(v >> 24));
  put1(o, (u8)(v >> 16));
  put1(o, (u8)(v >> 8));
  put1(o, (u8)v);
}

// a chunk's length at start, once its data after the length are written
static void put_len(struct mf_out *o, u32 start) {
  u32 n = o->at - start - 4, end = o->at;

  o->at = start;
  put32(o, n);
  o->at = end;
}

static void put_head(struct mf_out *o, u16 format, u16 tracks, u16 division) {
  put32(o, 0x4D546864UL); // MThd
  put32(o, 6);
  put1(o, (u8)(format >> 8));
  put1(o, (u8)format);
  put1(o, (u8)(tracks >> 8));
  put1(o, (u8)tracks);
  put1(o, (u8)(division >> 8));
  put1(o, (u8)division);
}

static int put_done(const struct mf_out *o, u32 *len) {
  *len = o->at;
  return o->p && o->at > o->cap ? MF_E_FULL : 0;
}

// a track's events from at to end walked to its End of Track: the delta's
// start of the End of Track into *eot (end without one), the tick before it
// into *before and the track's last tick into *last; 0, or MF_E_TRACK
static int walk(const u8 MF_HUGE *d, u32 at, u32 end, u32 *eot, u32 *before,
                u32 *last) {
  u32 tick = 0, delta, ds, n;
  u8 st = 0, b;

  while (at < end) {
    ds = at;
    if (vlq(d, &at, end, &delta) || at >= end)
      return MF_E_TRACK;
    b = d[at];
    if (b == 0xFF) {
      if (at + 2 > end)
        return MF_E_TRACK;
      if (d[at + 1] == 0x2F) {
        *eot = ds;
        *before = tick;
        *last = tick + delta;
        return 0;
      }
      at += 2;
      if (vlq(d, &at, end, &n) || n > end - at)
        return MF_E_TRACK;
      at += n;
    } else if (b == 0xF0 || b == 0xF7) {
      at++;
      if (vlq(d, &at, end, &n) || n > end - at)
        return MF_E_TRACK;
      at += n;
      st = 0;
    } else {
      if (b & 0x80) {
        st = b;
        at++;
      } else if (!st) {
        return MF_E_TRACK;
      }
      n = (st & 0xE0) == 0xC0 ? 1 : 2;
      if (n > end - at)
        return MF_E_TRACK;
      at += n;
    }
    tick += delta;
  }
  *eot = end;
  *before = *last = tick;
  return 0;
}

// the tracks' data in the SMF d: each one's start and end into at[] and
// end[], at most MF_MAX_TRACKS; their number, or -1
static int track_chunks(const u8 MF_HUGE *d, u32 size, u32 *at, u32 *end) {
  u32 i, n, len;
  int t;

  if (size < 14 || d[0] != 'M' || d[1] != 'T' || d[2] != 'h' || d[3] != 'd')
    return -1;
  n = (u32)d[10] << 8 | d[11];
  if (n > MF_MAX_TRACKS)
    return -1;
  i = 8 + be32(d + 4);
  for (t = 0; t < (int)n; t++) {
    while (i + 8 <= size && (d[i] != 'M' || d[i + 1] != 'T' ||
                             d[i + 2] != 'r' || d[i + 3] != 'k'))
      i += 8 + be32(d + i + 4);
    if (i + 8 > size)
      break;
    len = be32(d + i + 4);
    at[t] = i + 8;
    end[t] = len < size - i - 8 ? i + 8 + len : size;
    i = end[t];
  }
  return t;
}

int mf_copy_ends(const u8 MF_HUGE *d, u32 size, u8 MF_HUGE *out, u32 cap,
                 u32 *len) {
  static u32 at[MF_MAX_TRACKS], end[MF_MAX_TRACKS], eot[MF_MAX_TRACKS],
      before[MF_MAX_TRACKS];
  struct mf_out o;
  u32 last, top = 0, i, start;
  long body = smf_at(d, size);
  int t, n;

  *len = 0;
  if (body < 0)
    return MF_E_FORMAT;
  if (body) {
    i = le32(d + body - 4);
    d += body;
    size = i < size - (u32)body ? i : size - (u32)body;
  }
  n = track_chunks(d, size, at, end);
  if (n < 0)
    return MF_E_FORMAT;
  if (d[12] & 0x80)
    return MF_E_SMPTE;
  for (t = 0; t < n; t++) {
    if (walk(d, at[t], end[t], &eot[t], &before[t], &last))
      return MF_E_TRACK;
    if (last > top)
      top = last;
  }
  o.p = out;
  o.at = 0;
  o.cap = cap;
  put_head(&o, (u16)(d[8] << 8 | d[9]), (u16)n, (u16)(d[12] << 8 | d[13]));
  for (t = 0; t < n; t++) {
    put32(&o, 0x4D54726BUL); // MTrk
    start = o.at;
    put32(&o, 0);
    for (i = at[t]; i < eot[t]; i++)
      put1(&o, d[i]);
    put_vlq(&o, top - before[t]);
    put1(&o, 0xFF);
    put1(&o, 0x2F);
    put1(&o, 0);
    put_len(&o, start);
  }
  return put_done(&o, len);
}

// a sysex or an escape of the song's body b as the file has it
static void put_sysex(struct mf_out *o, const u8 MF_HUGE *b, u32 data,
                      u16 len) {
  const u8 MF_HUGE *p = b + (data & 0xFFFFFFUL);
  u16 i, n = MF_KIND(data) == MF_SYSEX ? (u16)(len - 1) : len;

  put1(o, MF_KIND(data) == MF_SYSEX ? 0xF0 : 0xF7);
  put_vlq(o, n);
  for (i = 0; i < n; i++)
    put1(o, p[i]);
}

// a channel message in full, its status first
static void put_msg(struct mf_out *o, u32 data) {
  u8 st = (u8)data;

  put1(o, st);
  put1(o, (u8)(data >> 8));
  if ((st & 0xE0) != 0xC0)
    put1(o, (u8)(data >> 16));
}

// controllers of the RPNs and NRPNs, which go again in their order
static int rpn(u8 cc) { return cc == 6 || cc == 38 || (cc >= 96 && cc <= 101); }

int mf_copy_from(const u8 MF_HUGE *d, const struct mf_song *s,
                 const struct mf_event MF_HUGE *ev, u32 from_ms,
                 u8 MF_HUGE *out, u32 cap, u32 *len, struct mf_cut *cut) {
  static u8 cc[16][128], seen[16][16], prog[16], bend[16][2], press[16],
      has[16];
  const u8 MF_HUGE *b = d + s->body;
  struct mf_out o;
  u32 i, k, tick, tempo = 500000UL, prev_tick = 0, prev_ms = 0, start;
  u8 c, n;

  *len = 0;
  memset(cut, 0, sizeof(*cut));
  for (i = 0; i < s->events && ev[i].ms < from_ms; i++)
    ;
  if (i >= s->events)
    return MF_E_CUT;
  tick = (ev[i].tick + s->division / 2) / s->division * s->division;
  for (k = 0; k < s->events && ev[k].tick < tick; k++)
    ;
  if (k >= s->events)
    return MF_E_CUT;
  // each channel's state before the cut, and the tempo there
  memset(seen, 0, sizeof(seen));
  memset(has, 0, sizeof(has));
  for (i = 0; i < k; i++) {
    u32 x = ev[i].data;
    u8 d1 = (u8)(x >> 8 & 0x7F), d2 = (u8)(x >> 16 & 0x7F);
    prev_tick = ev[i].tick;
    prev_ms = ev[i].ms;
    if (MF_KIND(x) == MF_TEMPO)
      tempo = x & 0xFFFFFFUL;
    if (MF_KIND(x) != MF_MSG)
      continue;
    c = (u8)(x & 15);
    switch ((u8)x & 0xF0) {
    case 0xB0:
      if (d1 < 120 && !rpn(d1)) {
        cc[c][d1] = d2;
        seen[c][d1 >> 3] |= (u8)(1 << (d1 & 7));
      }
      break;
    case 0xC0:
      prog[c] = d1;
      has[c] |= 1;
      break;
    case 0xD0:
      press[c] = d1;
      has[c] |= 2;
      break;
    case 0xE0:
      bend[c][0] = d1;
      bend[c][1] = d2;
      has[c] |= 4;
      break;
    }
  }
  cut->tick = tick;
  cut->ms =
      (u32)(prev_ms +
            (double)(tick - prev_tick) * tempo / 1000.0 / s->division + 0.5);
  cut->first = k;
  o.p = out;
  o.at = 0;
  o.cap = cap;
  put_head(&o, 0, 1, s->division);
  put32(&o, 0x4D54726BUL); // MTrk
  start = o.at;
  put32(&o, 0);
  // the tempo, the sysex, and each channel's state
  put1(&o, 0);
  put1(&o, 0xFF);
  put1(&o, 0x51);
  put1(&o, 3);
  put1(&o, (u8)(tempo >> 16));
  put1(&o, (u8)(tempo >> 8));
  put1(&o, (u8)tempo);
  for (i = 0; i < k; i++)
    if (MF_KIND(ev[i].data) == MF_SYSEX || MF_KIND(ev[i].data) == MF_RAW) {
      put1(&o, 0);
      put_sysex(&o, b, ev[i].data, ev[i].len);
    }
  for (c = 0; c < 16; c++) {
    // the banks first, then the program, then the other controllers
    static const u8 first[2] = {0, 32};
    for (n = 0; n < 2; n++)
      if (seen[c][first[n] >> 3] & (1 << (first[n] & 7))) {
        put1(&o, 0);
        put_msg(&o,
                0xB0UL | c | (u32)first[n] << 8 | (u32)cc[c][first[n]] << 16);
        cut->chase++;
      }
    if (has[c] & 1) {
      put1(&o, 0);
      put_msg(&o, 0xC0UL | c | (u32)prog[c] << 8);
      cut->chase++;
    }
    for (n = 1; n < 120; n++)
      if (n != 32 && seen[c][n >> 3] & (1 << (n & 7))) {
        put1(&o, 0);
        put_msg(&o, 0xB0UL | c | (u32)n << 8 | (u32)cc[c][n] << 16);
        cut->chase++;
      }
    if (has[c] & 4) {
      put1(&o, 0);
      put_msg(&o, 0xE0UL | c | (u32)bend[c][0] << 8 | (u32)bend[c][1] << 16);
      cut->chase++;
    }
    if (has[c] & 2) {
      put1(&o, 0);
      put_msg(&o, 0xD0UL | c | (u32)press[c] << 8);
      cut->chase++;
    }
  }
  // the RPNs and NRPNs as they came
  for (i = 0; i < k; i++) {
    u32 x = ev[i].data;
    if (MF_KIND(x) == MF_MSG && ((u8)x & 0xF0) == 0xB0 &&
        rpn((u8)(x >> 8 & 0x7F))) {
      put1(&o, 0);
      put_msg(&o, x);
      cut->chase++;
    }
  }
  // the song from the cut
  for (i = k; i < s->events; i++) {
    u32 x = ev[i].data;
    put_vlq(&o, ev[i].tick - tick);
    tick = ev[i].tick;
    if (MF_KIND(x) == MF_MSG) {
      put_msg(&o, x);
    } else if (MF_KIND(x) == MF_TEMPO) {
      put1(&o, 0xFF);
      put1(&o, 0x51);
      put1(&o, 3);
      put1(&o, (u8)(x >> 16));
      put1(&o, (u8)(x >> 8));
      put1(&o, (u8)x);
    } else {
      put_sysex(&o, b, x, ev[i].len);
    }
  }
  put1(&o, 0);
  put1(&o, 0xFF);
  put1(&o, 0x2F);
  put1(&o, 0);
  put_len(&o, start);
  return put_done(&o, len);
}
