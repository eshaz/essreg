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
