/*
 * The 3-D panel's icons, the print of its cards' faces and the sine table
 * the drawing uses, which tools/uifont.py makes in artdat.c.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef ARTDAT_H
#define ARTDAT_H

#include "gfx.h"

// the sine of a quarter turn in 1024ths, 16384 for 1
extern const s16 art_sin[257];

extern const struct sprite art_close;   // the hide button's cross
extern const struct sprite art_ear;     // the listening icon
extern const struct sprite art_pointer; // the framebuffer's mouse pointer
extern const struct sprite art_power;   // the power symbol

// the cards' print, two tiles that tools/uipattern.py draws, the teal and
// the violet, each 1 for its pale tone and 2 for its deeper one, and how
// far to the right each row of tiles lies of the row above it
extern const struct sprite art_jazz_teal;
extern const struct sprite art_jazz_violet;
extern const s16 art_jazz_shift;

#endif /* ARTDAT_H */
