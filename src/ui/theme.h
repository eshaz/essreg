/*
 * The 3-D panel's colors: one palette of at most 64 entries, each exact in
 * RGB565, so that 8, 16 and 24-bit displays show the same colors, and the
 * accents of its sections.
 *
 * Notes:
 *
 * An entry holds 5 bits of red, 6 of green and 5 of blue. Its 8-bit value
 * repeats the top bits in the low ones, so a display that truncates and one
 * that rounds make the same 565 pixel of it.
 *
 * The look is a desktop computer's of the late 1980s and early 1990s:
 * greige plastics on a fine dark stipple, bevels a pixel wide, navy glass
 * for the readouts, a green phosphor screen for the graphs, and teal and
 * terracotta for the accents, the sections taking them in turns, on their
 * markers and their lit parts only. The cards' faces carry a print of the early
 * 1990s, dry brush swashes in teal and violet, the colors of the foam-cup
 * prints, each a pale tone streaked with a deeper one, light enough that text
 * on them reads, with a margin of the face around it.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#ifndef THEME_H
#define THEME_H

#include "esstypes.h"

enum {
  C_INK,          // text and outlines
  C_WHITE,        // highlights
  C_GROUND,       // the panel's ground, between the cards
  C_GROUND_TEX,   // its stipple
  C_FACE,         // a card's face
  C_FACE_TEX,     // its grain
  C_FACE_HI,      // its bevel's light edges
  C_FACE_LO,      // its bevel's dark edges, and dim text
  C_EDGE,         // a card's outline
  C_TEXT2,        // secondary text and the flow's wires
  C_METAL1,       // a control's face
  C_METAL2,       // its shade
  C_METAL3,       // its rim
  C_BAR,          // the title bar and the status strip
  C_BAR_TEX,      // their grain
  C_BURNT,        // the effect, burnt orange
  C_BURNT_HI,     // its highlight
  C_BURNT_LO,     // and shade
  C_TEAL,         // the source, teal
  C_TEAL_HI,      // its highlight
  C_TEAL_LO,      // and shade
  C_PETROL,       // the band-pass, a blue teal
  C_PETROL_HI,    // its highlight
  C_PETROL_LO,    // and shade
  C_ORANGE,       // the level, orange
  C_ORANGE_HI,    // its highlight
  C_ORANGE_LO,    // and shade
  C_TEAL2,        // the limit, a second teal
  C_TEAL2_HI,     // its highlight
  C_TEAL2_LO,     // and shade
  C_RUST,         // the limit's rates, rust
  C_RUST_HI,      // its highlight
  C_RUST_LO,      // and shade
  C_LCD_BG,       // a readout's glass
  C_LCD_GHOST,    // its unlit segments
  C_LCD_ON,       // its lit segments
  C_LCD_DIM,      // its units, and its segments when grayed
  C_GRAPH_BG,     // a graph's screen, dark phosphor
  C_GRID,         // its grid
  C_GRID2,        // its main lines
  C_PH1,          // its traces' phosphor in eight levels, mixed
  C_PH2,          // in linear light from the screen to full, so
  C_PH3,          // that an antialiased trace keeps one
  C_PH4,          // brightness along its length; C_PH1, dithered,
  C_PH5,          // fills under a trace
  C_PH6,          //
  C_PH7,          //
  C_PH8,          //
  C_GREEN,        // a lit green light
  C_GREEN_DIM,    // and dark
  C_LAMP,         // a lit orange light
  C_LAMP_DIM,     // and dark
  C_FOCUS,        // the keyboard's focus ring
  C_BUBBLE,       // the help's bubble
  C_JAZZ_TEAL,    // the faces' print: its pale teal
  C_JAZZ_TEAL2,   // its deeper teal
  C_JAZZ_VIOLET,  // its pale violet
  C_JAZZ_VIOLET2, // its deeper violet
  C_COUNT
};

// a section's colors: its accent, the accent's highlight and shade, and
// the card's face
struct theme_sect {
  u8 accent, hi, lo, card;
};

enum {
  TS_EFFECT,   // the effect's power
  TS_MONITOR,  // the effect monitor
  TS_BANDPASS, // the fixed filter and the graph
  TS_LEVEL,    // 52h
  TS_LIMIT,    // 50h bit 0 and the limit's levels
  TS_RATES,    // the limit's rates
  TS_STREAM,   // the processor's output, read from the chip
  TS_COUNT
};

extern const struct theme_sect theme_sects[TS_COUNT];

// the 8-bit red, green and blue of a color
void theme_rgb(u8 c, u8 *r, u8 *g, u8 *b);

// a color's RGB565 pixel
u16 theme_565(u8 c);

#endif /* THEME_H */
