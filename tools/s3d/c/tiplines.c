/*
 * lines of a help text at a bubble's width, in the panel's small font
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */
#include "ui/font.h"
#include <stdio.h>
static const char *t[] = {
    "What the settings do, from a model of the chip as measured on a card. "
    "FREQ: the side out against the side in (S>S), or against the mid in MONO "
    "(M>S), by frequency from 50 Hz to 12.8 kHz, at the gain the limit holds. "
    "The lit area lies between the curve and 0 dB, the level that came in. "
    "With the limit on, the dashed curve is the FULL gain, without the limit. "
    "The triangle marks the band-pass's peak.",
    "What the settings do, from a model of the chip as measured on a card. "
    "LIMIT: the levels of the side out, against the mid, at which the limit "
    "acts, for mid levels from -60 to 0 dBFS. Above the FALL LEVEL line the "
    "gain falls, and below the RISE LEVEL line it rises. In the lit band "
    "between them it holds. FIXED LEVEL lifts both lines where the mid is "
    "quiet.",
    "What the settings do, from a model of the chip as measured on a card. "
    "TIME: the side out against the mid over 4 s, when the program's side "
    "drops 12 dB at 1 s, the dashed line. The lit area is the side out. With "
    "the limit on, the gain falls at first (FALL) until the side out is under "
    "FALL LEVEL, and rises again after the drop (RISE), at the rates set "
    "below.",
    "Left and right become the mid (M) and the side (S). The side, or the mid "
    "in MONO, goes through the band-pass, LEVEL and LIMIT and is added back to "
    "the side, and the two become left and right again. While the pointer is "
    "on a control, its block lights up. A dim block or a dotted way is off: "
    "LIMIT while the limit is off, and in MONO the side's own way, as the mid "
    "feeds the band-pass. In bypass all of it is dim, and the orange line "
    "takes the sound around it.",
};
int main(void) {
  for (int i = 0; i < 4; i++)
    printf("text %d: %d lines at 172, %d lines at 228\n", i,
           font_wrap(0, &font_small, 0, 0, 172 - 12, 10, t[i], 0),
           font_wrap(0, &font_small, 0, 0, 228 - 12, 10, t[i], 0));
  return 0;
}
