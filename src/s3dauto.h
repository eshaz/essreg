/*
 * The automatic 3-D control, AUTO in the panel: the slow half of the
 * Spatializer's own AutoSpace loop (US 5,412,731's control circuit 118),
 * built on the processor's output stream. It steers 52h so that the
 * output's side stays at a target against its mid, and leaves the fast
 * half, the protection against a side that runs away, to the chip's own
 * limit, which it sets a few dB over the target. The design follows the
 * research report "Spatializer control from output stream", kept with the
 * measurements outside this repository, and SPATIALIZER.md's "Steering from
 * the output" sums it up.
 *
 * Notes:
 *
 * Each frame brings a burst of the output read on the processor's clock, a
 * sample a conversion (ES1869.VXD's 0410, snd-es1869's burst ioctl, or
 * reads that wait for each edge), so that its 64-sample blocks are spaced
 * as the converter made them. A block's DFT, Hann-windowed, gives bins 1 to
 * 8, 344 Hz apart: the servo's band is bins 2 to 8 (689 Hz to 2.8 kHz), the
 * mono gate's bins 2 and 3, where the 12 to 16 us between the port's L and
 * R words put mono 30 dB under the mid rather than 23 as over the whole
 * band, and bin 1 is the bass guard's. R's bins can be turned back by a
 * skew (Q8 of a sample) once it is measured. The energies are pooled over a
 * second (two while the panel is hidden), and the measures are 0.1 dB of S
 * over M, WIDTH's units: W_out, the output's, and W_in, the program's own,
 * whose S each bin divides by the model's gain of S>S there (s3dm_gains).
 *
 * The servo moves 52h only, under the user's LEVEL, which is its ceiling.
 * Its error is W_out as it is now: the pools lag a step of 52h by about
 * their window, so the boost of the steps they don't hold yet comes from
 * the model. Within 1 dB of the target it holds; outside, it steps toward
 * it by a share of the error over the model's slope, with time constants of
 * 1 s narrowing and 4 s widening, at most 8 dB a second of the band's boost
 * down and 2 up, many steps a second low in 52h's range, and never raises
 * 52h while the limit holds the counter more than a step down, nor while
 * the program reads mono in the gate's band, in the frame or pooled, so
 * that mono never drives 52h up while the pools take seconds to fall and
 * the gate waits. The gate closes after W_in stays under -20 dB for 1.5 s
 * (mono), taking 52h down two steps a frame, and opens after 0.3 s over -15
 * dB, giving the level back at the widening rate. In silence (a frame whose
 * band's M is under -50 dB of the port's full scale) everything freezes,
 * and the pools keep the last program's. The clip watch takes 1.5 dB off
 * when a burst comes within 1 dB of the full scale with the side ahead of
 * the mid, holds 3 s and comes back at 1 dB a second; with the mid ahead it
 * only says LOUD, as the input is too loud. As AUTO starts it sets the
 * limit on, its levels at the target plus 3 and 4 dB with 5Ah at 00h, a
 * pure ratio, and 58h at ESS's 94h, and raises them a dB at a time (the
 * rise level to 7 dB over the target at most) while the limit holds more
 * than a third of the time, Spatializer's own figure, or lowers them while
 * it holds less than a tenth. It never touches 50h's
 * enable, reset or monitor bits: the monitor on, the effect off or in reset
 * suspend it.
 *
 * Each frame takes the registers as read back from the chip: a value the
 * control didn't write is the user's (the Windows mixer, a hotkey, another
 * program) and wins: a new 52h is the new ceiling, and a limit's register
 * changed or the limit switched off is left to the user from then on. A
 * second after a change of 50h is not measured. s3da_stop gives back the
 * user's setting. The control keeps to integers, but for the model's gains,
 * which s3dmodel.c works out as it does the panel's curves.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef S3DAUTO_H
#define S3DAUTO_H

#include "esstypes.h"
#include "s3dmodel.h"

#define S3DA_N 64        // samples a block
#define S3DA_BINS 8      // DFT bins 1 to 8 of a block
#define S3DA_WRITES 6    // writes a call asks for at most
#define S3DA_TARGET 120  // the target's range, +/- 0.1 dB
#define S3DA_SHOWN 1000  // ms pooled while the panel shows
#define S3DA_HIDDEN 2000 // and while it is hidden

// what the control does now, for the panel's lamps
#define S3DA_GATE 0x01   // the gate is closed: mono, 52h taken down
#define S3DA_CLIP 0x02   // the clip watch takes 52h down
#define S3DA_LOUD 0x04   // the mid comes near the full scale: too loud in
#define S3DA_HELD 0x08   // the chip's limit holds the counter down
#define S3DA_QUIET 0x10  // silence: everything frozen
#define S3DA_PAUSED 0x20 // the effect off or in reset, or the monitor on
#define S3DA_NOPACE 0x40 // the stream isn't on the processor's clock
#define S3DA_SETTLE 0x80 // the second after a change of 50h
#define S3DA_STEER 0x100 // the servo moves 52h, not held at either end

struct s3da_write {
  u8 reg; // S3DM_R50 to S3DM_R5A
  u8 val;
};

typedef long long s3da_s64;
typedef unsigned long long s3da_u64;

struct s3da {
  u8 on;                   // AUTO
  u8 bass;                 // the bass guard
  s16 target;              // S over M, 0.1 dB
  s16 skew;                // R behind L, 256ths of a sample, turned back
  u16 window;              // ms the energies are pooled over
  u8 user[S3DM_REGS];      // the user's setting, given back at the stop
  u8 expect[S3DM_REGS];    // the registers as written or last read
  u8 ceiling;              // 52h as the user set it
  u8 limit;                // 1 while the control keeps the limit's registers
  s8 lim_db;               // their rise level over the target, dB (3 to 7)
  s16 level;               // the servo's 52h, before the clip's cut
  s16 acc;                 // its fraction, 256ths of a step
  s16 pregate;             // 52h before the gate closed, 0 when none
  u8 cut;                  // steps the clip watch takes off
  u16 state;               // S3DA_*
  u16 cut_ms;              // the clip's hold, ms left
  s16 cut_acc;             // the clip's return, 256ths of a step
  u16 gate_ms;             // how long the gate's condition has held
  u16 settle_ms;           // ms left unmeasured
  u16 duty;                // the share of time the limit holds, 1/256
  u16 duty_ms;             // ms since the limit's levels last moved
  s3da_u64 em, es, si;     // the band's M, S out and S in, pooled
  s3da_u64 gm, gs;         // the gate's band: M and S in
  s3da_u64 bm, bs;         // the bass bin: M and S
  u8 have;                 // 1 once the pools hold a frame
  u8 mono;                 // 1 while the frame reads mono in the gate's band
  u8 counter;              // the gain counter as the last frame read it
  s16 w_out, w_in, w_gate; // 0.1 dB of S over M
  s16 m_db;                // the band's M against the full scale, 0.1 dB
  s16 err;                 // W_out as it is now, less the target, 0.1 dB
  s32 seen;                // the band's boost the pools hold, 256ths of 0.1 dB
  // the model's power gains of S at bins 1 to 8 for gains_key, 256ths
  u16 gains[S3DA_BINS];
  u16 gains_key;     // 52h << 8 | counter, 0FFFFh for none
  s16 band_db[64];   // the band's mean boost at each 52h, 0.1 dB
  u32 band_known[2]; // which of band_db are worked out
};

// AUTO off, with the target and the skew at 0 and the window shown
void s3da_reset(struct s3da *a);

// AUTO on from the chip's registers reg (s3dmodel's order): the user's
// setting is kept, and the writes that set the limit go to w; their count
int s3da_start(struct s3da *a, const u8 *reg, struct s3da_write *w);

// AUTO off: the writes that give the user's setting back; their count
int s3da_stop(struct s3da *a, const u8 *reg, struct s3da_write *w);

// the target, 0.1 dB of S over M (clamped to +/- S3DA_TARGET); the writes
// that move the limit's levels with it while AUTO is on; their count
int s3da_target(struct s3da *a, s16 target, struct s3da_write *w);

// a frame: n samples of the output (pairs, left then right, the offsets
// out, as s3ds_convert gives them), read on the processor's clock if paced,
// dt ms after the last frame, with the chip's registers reg as read back
// now and its gain counter (5Eh); the writes go to w; their count
int s3da_frame(struct s3da *a, const s16 *lr, unsigned n, int paced,
               unsigned dt, const u8 *reg, u8 counter, struct s3da_write *w);

// the band's mean boost of S with 52h at level, 0.1 dB, as the model has
// it for the registers reg: what a step of 52h does to W_out
s16 s3da_band(struct s3da *a, const u8 *reg, int level);

// the 54h value of a level d dB over the M, as the limit takes it with 5Ah
// at 00h: 91.2 times its ratio
u8 s3da_limit_value(s16 d);

#endif /* S3DAUTO_H */
