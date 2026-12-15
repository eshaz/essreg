/*
 * ess3d's chip on Linux: the 3-D registers of the snd-es1869 driver,
 * written through its ALSA controls and read through its register hwdep.
 *
 * Notes:
 *
 * A write of 50h-5Ah becomes the controls of its bits, so that the driver's
 * mirror, alsamixer and the driver's switch hook (the reset pulse as the
 * effect turns on) keep in step: 50h bit 3 is "3D Control - Switch", bit 1
 * the effect monitor, which the driver calls its Mono Switch, bit 0 the
 * limit switch, 52h the level, 54h, 56h and 5Ah the limit's levels and 58h
 * its two speeds. Only the controls whose bits
 * change are written. 50h bit 2, the reset, has no control: a change of it
 * goes through the hwdep, which needs the driver's regs_write parameter and
 * root, as a write of any other register does.
 *
 * Reads go through the register hwdep (/dev/snd/hwC<card>D2), which needs
 * no root, live registers such as 5Eh, the effect's gain, included; 40h is
 * never read, as a read moves its sequence on. Without the hwdep, 50h-5Ah
 * come from the controls and other registers aren't known.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef LNXCHIP_H
#define LNXCHIP_H

#include <poll.h>

#include "esstypes.h"

// the card's controls and its register hwdep: 0 or -errno
int lnx_open(const char *card);
void lnx_close(void);

// 1 while the register hwdep is open, so live registers can be read
int lnx_live(void);

// n samples of the 3-D processor's output into raw, 4 bytes each as mixer
// 5Eh gives them, in one call of the driver, which writes and puts back 5Ch
// itself, so it needs neither regs_write nor root; with pace each sample is
// read right after a rising edge of the processor's clock (5Ch bit 7), and
// *late gets the samples read without their edge: n, or -errno (-ENOTTY
// from a driver without it)
int lnx_stream(u8 *raw, unsigned n, int pace, unsigned *late);

// a mixer register: its value, or -errno (-ENODATA: not known without the
// hwdep, -EPERM: 40h)
int lnx_read(u8 reg);

// a mixer register: 0 or -errno (-EPERM: the hwdep's write was refused)
int lnx_write(u8 reg, u8 value);

// the descriptors to poll for changes of the controls: how many went in
int lnx_pollfds(struct pollfd *pfd, int max);

// takes the events that wait, after a poll: 1 when a 3-D control changed
int lnx_events(void);

// what an error of lnx_open, lnx_read or lnx_write means
const char *lnx_strerror(int err);

// esshw's ext_call, for its VXDEXT backend: mixer reads and writes, so
// that ess3d's commands run unchanged
int lnx_ext_call(u16 fn, u8 bl, u8 bh, u8 al, u8 *result);

#endif /* LNXCHIP_H */
