/*
 * The processor's output stream: what 5Eh reads while 5Ch bit 5 is set,
 * the 3-D processor's left and right output as its converter samples them
 * on the effect's 22049.5 Hz clock, turned into a VU meter, held peaks,
 * the correlation and width of left and right, and a goniometer's
 * phosphor, for the panel's STREAM section.
 *
 * Notes:
 *
 * A burst is read as the chip gives it: after a read of 5Ch, which starts
 * the port's cycle, four reads of 5Eh, L's low and high byte and R's, a
 * sample at a time. A word is offset binary and the output inverted, with
 * an offset of its own on each channel (S3DMEASURE.md), and each word comes
 * from the conversion current as it is read, so that the quicker the reads,
 * the more of left and right come from the same instant. s3ds_feed() takes
 * the offsets out and follows them as they move with the gain. The levels
 * are on the port's own scale, whose full scale is where the processor's
 * output clips: where a full-scale input from the DAC lands on it depends
 * on the mixer's settings, a few dB below the top.
 *
 * The kernels do the per-sample work, in C or with MMX (s3ds_use_mmx):
 * the ess3d.exe build takes them from src/win/s3dmmx.asm, the Linux and
 * host builds from GCC's MMX intrinsics, and each gives the C kernel's
 * result bit for bit. Their samples come in pairs, left then right, and a
 * count of samples is of pairs.
 *
 * The goniometer has M up and S across, left on the upper left diagonal
 * and right on the upper right one, so a mono program draws a vertical
 * line and a wide one a broad figure. Its phosphor is a byte a pixel that
 * each burst first fades by the time since the last one and then lights
 * where the samples fall. The gain follows the level, up to 24 dB, so
 * that a quiet program still fills it.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef S3DSTRM_H
#define S3DSTRM_H

#include "esstypes.h"

#ifdef ESS_HOST
#define S3DS_CALL
#else
#define S3DS_CALL __cdecl
#endif

#define S3DS_MAX 256                      // samples a kernel takes at once
#define S3DS_BURST 512                    // and s3ds_feed()
#define S3DS_SIDE 88                      // the goniometer's side, pixels
#define S3DS_AREA (S3DS_SIDE * S3DS_SIDE) // its phosphor's bytes
#define S3DS_MID (S3DS_SIDE / 2)          // where 0, 0 falls on it
#define S3DS_K_FULL 44                    // its gain for a full scale
#define S3DS_FLOOR (-480)                 // the meters' bottom, 0.1 dB
#define S3DS_TOP 0                        // the port's full scale, 0.1 dB
#define S3DS_WARN (-60)                   // and the top of its level's room

// a burst's sums over its samples, the shape s3dmmx.asm stores
struct s3ds_sums {
  s32 ll, rr, lr; // (l >> 4)^2, (r >> 4)^2 and (l >> 4)(r >> 4) summed
  s32 l, r;       // the samples summed
  u16 pl, pr;     // the largest |l| and |r|, 32767 at most
};

// --- the kernels -------------------------------------------------------------

// n words of each channel as samples: dc - (w ^ 8000h), saturated, from
// raw's four bytes a sample; n even
void s3ds_convert(s16 *out, const u8 *raw, unsigned n, s16 dcl, s16 dcr);

// the sums of n samples, n even and at most S3DS_MAX
void s3ds_measure(const s16 *x, unsigned n, struct s3ds_sums *s);

// each byte less amount, 0 at least; n a multiple of 8
void s3ds_decay(u8 *buf, unsigned n, u8 amount);

// n samples lit on the phosphor buf, S3DS_SIDE bytes a row, inc more each,
// 255 at most: sample l, r at x = S3DS_MID + ((r - l) k >> 16), y =
// S3DS_MID - ((l + r) k >> 16), if it falls on it; n even
void s3ds_plot(u8 *buf, const s16 *x, unsigned n, s16 k, u8 inc);

// a row of the phosphor drawn: each pixel whose src is lit becomes color
// base + (src >> 5), and the rest stay as drawn; n a multiple of 8
void s3ds_shade(u8 *row, const u8 *src, unsigned n, u8 base);

// 1 if the CPU has MMX
int s3ds_has_mmx(void);

// the kernels with MMX (on, where the CPU has it) or in C; MMX at first
// where it is there
void s3ds_use_mmx(int on);

// 1 while the MMX kernels are in use
int s3ds_mmx(void);

// --- the meters --------------------------------------------------------------

struct s3ds {
  s32 dc[2];   // the offsets taken out, in 16ths of the port's LSBs
  u32 ms[2];   // left's and right's mean squares, followed (VU)
  s32 lr;      // their mean product, followed
  s16 peak[2]; // the held peaks, 0.1 dB
  u16 hold[2]; // the ms they hold yet
  s16 k;       // the goniometer's gain
  u8 have;     // 1 once a burst came
  u8 fresh;    // 1 until the next burst follows on from this one
};

// the meters and the phosphor dark, waiting for a burst
void s3ds_reset(struct s3ds *s);

// a burst of n samples as read, dt ms after the last one: the meters
// follow it and the phosphor fades and lights; a dt over a second starts
// the meters afresh
void s3ds_feed(struct s3ds *s, const u8 *raw, unsigned n, unsigned dt);

// channel ch's VU level and held peak, 0.1 dB against the port's full
// scale, S3DS_FLOOR at the bottom
s16 s3ds_vu(const struct s3ds *s, int ch);
s16 s3ds_peak(const struct s3ds *s, int ch);

// the correlation of left and right, in hundredths, -100 to 100
s16 s3ds_corr(const struct s3ds *s);

// the side's level over the mid's, 0.1 dB, -400 to 400, and 0 in silence
s16 s3ds_width(const struct s3ds *s);

// the goniometer's gain over a full scale, dB, 0 to 24
s16 s3ds_zoom(const struct s3ds *s);

// the phosphor, S3DS_SIDE rows of S3DS_SIDE bytes
u8 ESS_FAR *s3ds_phosphor(void);

// 10 log10(v), 0.1 dB, for v of 1 or more; -1 for 0
s16 s3ds_db10(u32 v);

// --- a stream without a chip -------------------------------------------------

// n samples of a program as the port would give them, from sample t on,
// which advances: a chord in the mid, and a side of width / 256 of it
void s3ds_sim(u8 *raw, unsigned n, u32 *t, s16 width);

#endif /* S3DSTRM_H */
