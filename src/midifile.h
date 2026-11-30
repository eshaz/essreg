/*
 * Reads a standard MIDI file into the events a player sends, for esswchk's
 * songs played to their end.
 *
 * Notes:
 *
 * mf_read takes the whole file in memory: an SMF of format 0 or 1, or a
 * RIFF RMID around one, as Windows 98's classics are. It merges the
 * tracks as tests/midiref.py does, by tick and a tick's events by track,
 * and gives each event its time by the tempo map. A meta event other than
 * a tempo is left out, and so is a system message other than a sysex. A
 * song in SMPTE time is refused.
 *
 * The file and the events may be larger than 64 KB in 16-bit Windows, so
 * both are MF_HUGE.
 *
 * Two copies of a song tell where a player stops it (esswchk's
 * midi.player): mf_copy_ends gives every track's End of Track the song's
 * last tick and changes nothing else, and mf_copy_from writes the song
 * from a beat on as one track, which starts with the tempo, the sysex and
 * each channel's program, controllers, pitch bend and pressure as they
 * were there. Both write nothing with out NULL and give the length.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef MIDIFILE_H
#define MIDIFILE_H

#include "esstypes.h"

#if defined(__WATCOMC__) && !defined(__386__)
#define MF_HUGE __huge
#else
#define MF_HUGE
#endif

#define MF_MAX_TRACKS 64

// an event's kind, in the top byte of its data
#define MF_MSG 0x00   // a channel message: status | d1 << 8 | d2 << 16
#define MF_TEMPO 0x01 // a tempo: microseconds a quarter note
#define MF_SYSEX 0x02 // F0's bytes at an offset in the file, len with F0
#define MF_RAW 0x03   // F7's: the bytes at the offset as they are
#define MF_KIND(data) ((u8)((data) >> 24))

struct mf_event {
  u32 tick;  // from the song's start
  u32 ms;    // from the song's start, by the tempo map
  u32 data;  // its kind in the top byte (MF_*), the rest as the kind says
  u16 len;   // a sysex's length, with its F0
  u16 track; // the track it came from
};

struct mf_song {
  u16 format, tracks; // MThd's, and the tracks found
  u16 division;       // ticks a quarter note
  u32 events;         // channel messages, tempos and sysex
  u32 msgs;           // channel messages
  u32 notes;          // of them notes on, 9xh with a velocity
  u32 sysex;          // MF_SYSEX and MF_RAW events
  u32 tempos;
  u32 ms; // the last message's or sysex's time
  u32 first_note_ms, last_note_ms;
  u32 body;                // the SMF's offset in the file, after a RIFF's
  u32 ends[MF_MAX_TRACKS]; // each track's end, its End of Track's time
};

// errors of mf_read
#define MF_E_FORMAT 1 // not a standard MIDI file
#define MF_E_SMPTE 2  // SMPTE time
#define MF_E_TRACK 3  // a track's data can't be read
#define MF_E_TRACKS 4 // more than MF_MAX_TRACKS tracks
#define MF_E_FULL 5   // more events than ev holds
#define MF_E_CUT 6    // no event after a copy's start

// the song in d's size bytes into s, and with ev its events, at most cap,
// in the order a player sends them; without ev only s. 0, or MF_E_*
int mf_read(const u8 MF_HUGE *d, u32 size, struct mf_song *s,
            struct mf_event MF_HUGE *ev, u32 cap);

// what an error of mf_read means
const char *mf_error(int err);

// the event of the song's n-th channel message (n from 1) from event at on,
// or events for fewer
u32 mf_nth_msg(const struct mf_event MF_HUGE *ev, u32 events, u32 at, u32 n);

// the song in d's size bytes with every track ending at its last tick, as
// an SMF into out, cap bytes at most, its length into *len; 0, or MF_E_*
int mf_copy_ends(const u8 MF_HUGE *d, u32 size, u8 MF_HUGE *out, u32 cap,
                 u32 *len);

// where a copy of mf_copy_from starts in the song: its tick and time, the
// channel messages at its start, and the song's first event after them
struct mf_cut {
  u32 tick, ms, chase, first;
};

// the song d that mf_read read into s and ev, from the beat nearest
// from_ms on, as an SMF of format 0 into out, cap bytes at most, its
// length into *len and its start into *cut; 0, or MF_E_*
int mf_copy_from(const u8 MF_HUGE *d, const struct mf_song *s,
                 const struct mf_event MF_HUGE *ev, u32 from_ms,
                 u8 MF_HUGE *out, u32 cap, u32 *len, struct mf_cut *cut);

#endif /* MIDIFILE_H */
