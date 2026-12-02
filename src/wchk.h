/*
 * esswchk's measures and verdicts, apart from Windows, for esswchk.exe and
 * the host tests (tests/host/t_wchk.c), and what /sim makes up in place of
 * the card.
 *
 * Notes:
 *
 * Each verdict is one of WCHK_PASS to WCHK_SKIP with its line's text, at
 * most WCHK_TEXT bytes, which esswchk writes as sb16test writes its lines.
 * The measures are a rate fitted to the time by least squares, the levels
 * of a recording's two sides, the positions a program polls, the time the
 * last of a drain's buffers comes back, the torn readings of a DMA count
 * (tears.c), and sb16test's report from a DOS box.
 *
 * /sim stands for the fixed drivers and /sim=old for those before the
 * fixes, so that the Wine tests see every verdict: ESS's VxD reads the
 * count once, the old player gives the last buffer back once the DMA took
 * its end, a torn count moves its position, and ESFM.DRV without TrueSides
 * plays a channel panned left on the chip's right output.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef WCHK_H
#define WCHK_H

#include "esstypes.h"
#include "tears.h"

enum { WCHK_PASS, WCHK_FAIL, WCHK_KNOWN, WCHK_INFO, WCHK_SKIP };

extern const char *const wchk_rname[5];

#define WCHK_TEXT 200       // a verdict's text, with its 0
#define WCHK_FM_HZ 49612.5  // the music DAC's rate, the master over 480
#define WCHK_DRAIN_MS 500   // eight headers of 500 bytes at 8 kHz
#define WCHK_DRAIN_SLOW 600 // later than this is INFO

// a least-squares line through (t, m)
struct wchk_fit {
  double n, t, m, tt, tm;
};

void wchk_fit_add(struct wchk_fit *f, double t, double m);

// m a unit of t, 0 for fewer than three points
double wchk_fit_slope(const struct wchk_fit *f);

// the two sides of 16-bit stereo frames
struct wchk_sides {
  u32 frames;
  double s[2], ss[2];
};

void wchk_sides_add(struct wchk_sides *w, const s16 *pcm, u16 frames);

// a side's level in dBFS, its mean taken out, a full-scale sine at 0;
// -120 for silence
double wchk_side_db(const struct wchk_sides *w, int side);

// positions a program polls (GETPOS in bytes) and when, against the most
// a position may move: bytes_per_ms for each ms since the last one and 2
// more, and 1024 bytes
struct wchk_pos {
  u32 n, last, last_ms;
  u32 back, worst_back;           // steps back, the largest
  u32 over, worst_over, worst_ms; // steps over the most, the largest, its ms
  int have;
};

void wchk_pos_init(struct wchk_pos *p);
void wchk_pos_add(struct wchk_pos *p, u32 pos, u32 ms, double bytes_per_ms);

// a channel's count read in bursts, as positions into t: the series breaks
// after each burst, for the gap before the next, and where the count jumps
// up by WCHK_WRAP or more, the ring wrapping, so neither a gap nor the
// ring's size, two of the driver's blocks, matters
#define WCHK_WRAP 1024
struct wchk_cnt {
  struct tears t;
  u16 most;  // the largest count
  u32 moved; // readings that differ from the one before
  u32 wraps; // the ring wrapped
  u32 slow;  // bursts left out, the caller's: Windows ran in them
};

void wchk_cnt_init(struct wchk_cnt *c);

// a burst of n counts read in a row
void wchk_cnt_add(struct wchk_cnt *c, const u16 *count, unsigned n);

// sb16test's report, fed a line at a time: its summary and its ctl.poll16
struct wchk_sbt {
  int found; // the summary line came
  unsigned pass, fail, known, info, skip;
  char poll16[WCHK_TEXT];
};

void wchk_sbt_init(struct wchk_sbt *s);
void wchk_sbt_line(struct wchk_sbt *s, const char *line);

// the verdicts, each with its text into text
// vxd.count1 and vxd.count2: readings of a moving channel's count through
// VxD 0004; fixed when the VxD reads until two agree (1.26 or later, with
// DmaCountTwice on). A count that hardly moved fails: the device didn't play
int wchk_count(const struct wchk_cnt *c, int fixed, char *text);

// a1.position: GETPOS over ms
int wchk_position(const struct wchk_pos *p, u32 ms, char *text);

// a1.drain: the last of eight 500-byte headers at 8 kHz back last_ms after
// the first write, in each of n runs; the earliest counts
int wchk_drain(const u32 *last_ms, int n, char *text);

// fm.pan0 and fm.pan127: the sides' levels of a note panned to want, 'l'
// or 'r', with ESFM.DRV's TrueSides on or off
int wchk_fm_side(double left_db, double right_db, char want, int true_sides,
                 char *text);

// fm.rate: the music DAC's rate fitted over secs of recording
int wchk_fm_rate(double hz, double secs, char *text);

// sb.box: sb16test's report from the DOS box
int wchk_sbt_verdict(const struct wchk_sbt *s, char *text);

// a song played through a MIDI device to its end, recorded digitally in
// blocks: block k's level, its notes on, and what the calls and the driver
// said. The sound stopped where a silence of WCHK_GAP_MS or more holds at
// least WCHK_GAP_NOTES notes on of the song
#define WCHK_SILENT 255   // a block's level without any sound
#define WCHK_QUIET 80     // a level this far below full scale or more is silent
#define WCHK_GAP_MS 2000  // the shortest silence that stops a song
#define WCHK_GAP_NOTES 3  // with at least these notes on in it
#define WCHK_LATE_MS 1500 // a player's messages that end this early stopped
struct wchk_song {
  // block k starts at k * block_ms - lead_ms of the song; level[k] is
  // wchk_level's, notes[k] the song's notes on in the block; NULL level
  // for no recording
  const u8 *level;
  const u16 *notes;
  u32 blocks;
  double block_ms, lead_ms;
  u32 song_ms; // the song's last message
  // the calls: messages sent (short ones), and the answers with an error
  u32 sent, refused, first_at;
  u16 first;
  // the driver's counts of the session (fixed driver 8 and up), and
  // whether the device was seen suspended
  int have_drv, suspended;
  u32 drv_msgs, drv_refused, drv_first_at;
  u16 drv_first;
  // a stream: its buffers queued and back, the last back at took_ms
  int stream;
  u32 bufs, bufs_back, took_ms;
};

// a block's level in dB below full scale, 0 to 254, from the RMS of its
// frames' two sides, or WCHK_SILENT without a sound
u8 wchk_level(const s16 *pcm, u16 frames);

// the first silence that stops the song, its first and last blocks into
// from and to (-1 for none), the last block with a sound into heard (-1
// for none); the notes on in that silence
u32 wchk_song_gap(const struct wchk_song *s, long *from, long *to, long *heard);

// midi.opl, midi.esfm and their .strm: the song played to its end
int wchk_song(const struct wchk_song *s, char *text);

// midi.player: a program's sessions on the two MIDI devices while it plays
// a song, as the driver's counts (ESFM.DRV 8 and up) and the program's own
// state (Winamp's) read them every few hundred ms. Times are ms from the
// watch's start, a program's positions ms of its song, and WCHK_NONE a
// time not seen
#define WCHK_SESSIONS 8 // the sessions a watch keeps
#define WCHK_NONE 0xFFFFFFFFUL

// a device's counts of its last session, as ESFM.DRV keeps them
struct wchk_count {
  u32 msgs, notes, longs, first_at, last;
  u16 resets, refused, first, opens, closes, open;
};

// a session as the reads saw it
struct wchk_sess {
  int dev; // 0 ESFM, 1 OPL3
  int closed;
  u32 t_open, t_close; // the reads that saw it open and closed
  u32 t_first, t_last; // that saw its first and its last message
  u32 t_reset;         // that saw its reset count grow last
  u32 p_last, p_reset; // the program's position at those two
  struct wchk_count c; // its counts at the last read
};

struct wchk_watch {
  struct wchk_count prev[2]; // the last read's counts
  struct wchk_sess s[WCHK_SESSIONS];
  int n;               // sessions kept
  int cur[2];          // each device's last session, or -1
  u16 more;            // sessions past WCHK_SESSIONS
  u16 unseen;          // sessions opened and closed between two reads
  u32 t_first, t_last; // the first and the last message of any session
  // the program: its state at the last read (-1 unknown, 0 stopped, 1
  // playing, 3 paused) and position, its farthest position, the reads that
  // first saw it play and then stop, the watch's time of its song's start
  // by the positions, and the times its position went back
  int state;
  u32 pos, p_max, t_play, t_stop, zero, p_back;
  u16 restarts;
};

// a watch from the counts c of both devices before the program starts
void wchk_watch_start(struct wchk_watch *w, const struct wchk_count *c);

// the program's state and position at t: state -1 when it can't be read
void wchk_watch_player(struct wchk_watch *w, u32 t, int state, u32 pos);

// both devices' counts at t
void wchk_watch_read(struct wchk_watch *w, u32 t, const struct wchk_count *c);

// the session with the most messages, the later of two alike; -1 for none
int wchk_watch_main(const struct wchk_watch *w);

// how far into its song session m's messages came: count_ms, the song's
// time of its count, or by the program's clock the time of the read that
// saw its last message, the earlier of the two, since the program's own
// messages at its stop add to the count
u32 wchk_watch_reach(const struct wchk_watch *w, int m, u32 count_ms);

// the tracks of a song whose ends, ends[] of tracks, lie WCHK_LATE_MS or
// less from a stop at reach_ms: "track 4 ends (195.7 s)", "tracks 4 and 6
// end (195.7 and 195.9 s)", four at most, or "" for none
void wchk_ends_text(const u32 *ends, int tracks, u32 reach_ms, char *text);

// a session as a line: its device, times, counts and last message
void wchk_sess_text(const struct wchk_sess *s, char *text);

// midi.player: the watch's main session against the song of s, its
// messages song_msgs, the song's time reach_ms that the session's count
// reached, and the recording in s; a FAIL when the messages stopped
// WCHK_LATE_MS or more before the song's end, an answer had an error, or
// the sound stopped early
int wchk_player(const struct wchk_song *s, const struct wchk_watch *w,
                u32 song_msgs, u32 reach_ms, char *text);

// midi.player.cause: what the same run says of where the stop is
void wchk_player_cause(const struct wchk_song *s, const struct wchk_watch *w,
                       u32 reach_ms, char *text);

// a run of the program on the song or a copy of it: how far its messages
// went, with nothing refused, of how long a song; played 0 for a run not
// made
struct wchk_reach {
  int played, refused;
  u32 reach_ms, song_ms;
};

// whether a run stopped early: messages that ended WCHK_LATE_MS or more
// before its song's end, with nothing refused
int wchk_reach_early(const struct wchk_reach *r);

// midi.player.copies: what the copies say of the song's stop in orig. eot
// is the copy whose tracks all end at the song's end, late the copy from
// late_from_ms of the song on; ends is wchk_ends_text's of the stop
void wchk_copies_text(const struct wchk_reach *orig,
                      const struct wchk_reach *eot,
                      const struct wchk_reach *late, u32 late_from_ms,
                      const char *ends, char *text);

// /sim: old 0 for the fixed drivers, 1 for those before the fixes
// a channel's count at us, moving at rate units a second down a ring of
// ring units, as VxD 0004 gives reading i: once in 300 readings torn,
// 256 low, by ESS's VxD
u16 wchk_sim_count(u32 us, double rate, u16 ring, u32 i, int old);

// GETPOS at us, bytes_per_ms on, as poll i gives it: once in 50 polls a
// torn count's 256 bytes ahead, through the old player
u32 wchk_sim_pos(u32 us, double bytes_per_ms, u32 i, int old);

// a drain's last header back, ms after the first write, in run
u32 wchk_sim_drain(int run, int old);

// frames of the note in a recording from frame at: 440 Hz at the music
// DAC's rate, on the side a channel panned to side ('l' or 'r') plays on,
// the other side with old
void wchk_sim_fm(s16 *pcm, u16 frames, u32 at, char side, int old);

// a song's block k of blocks: a sound 30 dB down while a note on came in
// the two seconds before, else silent
u8 wchk_sim_level(const u16 *notes, u32 blocks, u32 k, double block_ms);

#endif /* WCHK_H */
