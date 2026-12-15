/*
 * The 3-D panel's palette and the accents of its sections.
 *
 * (c) 2026 Ethan Halsall <ethan.s.halsall@gmail.com>
 *
 * Licensed under GPL Version 3.0
 */

#include "theme.h"

// red 0-31, green 0-63, blue 0-31 of each color
// clang-format off
static const u8 pal565[C_COUNT][3] = {
    {3, 5, 2},    // C_INK         #181410
    {31, 63, 31}, // C_WHITE       #FFFFFF
    {7, 13, 6},   // C_GROUND      #393431
    {9, 17, 8},   // C_GROUND_TEX  #4A4542
    {25, 50, 24}, // C_FACE        #CECBC6
    {24, 48, 23}, // C_FACE_TEX    #C6C3BD
    {30, 61, 29}, // C_FACE_HI     #F7F7EF
    {18, 36, 17}, // C_FACE_LO     #94928C
    {5, 9, 3},    // C_EDGE        #292418
    {10, 19, 7},  // C_TEXT2       #524D39
    {28, 56, 27}, // C_METAL1      #E7E3DE
    {21, 42, 20}, // C_METAL2      #ADAAA5
    {8, 15, 6},   // C_METAL3      #423C31
    {5, 8, 3},    // C_BAR         #292018
    {8, 13, 5},   // C_BAR_TEX     #423429
    {24, 23, 8},  // C_BURNT       #C65D42
    {30, 40, 17}, // C_BURNT_HI    #F7A28C
    {19, 17, 6},  // C_BURNT_LO    #9C4531
    {5, 35, 16},  // C_TEAL        #298E84
    {11, 49, 22}, // C_TEAL_HI     #5AC7B5
    {3, 21, 10},  // C_TEAL_LO     #185552
    {5, 29, 17},  // C_PETROL      #29758C
    {12, 44, 23}, // C_PETROL_HI   #63B2BD
    {3, 18, 11},  // C_PETROL_LO   #18495A
    {28, 28, 11}, // C_ORANGE      #E7715A
    {31, 45, 19}, // C_ORANGE_HI   #FFB69C
    {23, 25, 9},  // C_ORANGE_LO   #BD654A
    {4, 38, 19},  // C_TEAL2       #219A9C
    {10, 52, 25}, // C_TEAL2_HI    #52D3CE
    {2, 23, 12},  // C_TEAL2_LO    #105D63
    {22, 20, 9},  // C_RUST        #B5514A
    {28, 35, 16}, // C_RUST_HI     #E78E84
    {15, 13, 6},  // C_RUST_LO     #7B3431
    {3, 7, 6},    // C_LCD_BG      #181C31
    {4, 12, 9},   // C_LCD_GHOST   #21304A
    {11, 58, 25}, // C_LCD_ON      #5AEBCE
    {5, 30, 13},  // C_LCD_DIM     #29796B
    {1, 5, 1},    // C_GRAPH_BG    #081408
    {2, 10, 2},   // C_GRID        #102810
    {3, 15, 3},   // C_GRID2       #183C18
    {4, 25, 3},   // C_PH1         #216518
    {6, 34, 4},   // C_PH2         #318A21
    {7, 41, 5},   // C_PH3         #39A629
    {8, 46, 6},   // C_PH4         #42BA31
    {9, 51, 6},   // C_PH5         #4ACF31
    {10, 56, 7},  // C_PH6         #52E339
    {10, 60, 8},  // C_PH7         #52F342
    {11, 63, 8},  // C_PH8         #5AFF42
    {13, 57, 9},  // C_GREEN       #6BE74A
    {5, 17, 4},   // C_GREEN_DIM   #294521
    {31, 34, 6},  // C_LAMP        #FF8A31
    {14, 12, 4},  // C_LAMP_DIM    #733021
    {4, 26, 27},  // C_FOCUS       #2169DE
    {31, 62, 30}, // C_BUBBLE      #FFFBF7
    {20, 52, 25}, // C_JAZZ_TEAL   #A5D3CE
    {17, 49, 24}, // C_JAZZ_TEAL2  #8CC7C6
    {24, 45, 28}, // C_JAZZ_VIOLET #C6B6E7
    {22, 40, 27}, // C_JAZZ_VIOLET2 #B5A2DE
};
// clang-format on

const struct theme_sect theme_sects[TS_COUNT] = {
    {C_BURNT, C_BURNT_HI, C_BURNT_LO, C_FACE},    // TS_EFFECT
    {C_TEAL, C_TEAL_HI, C_TEAL_LO, C_FACE},       // TS_MONITOR
    {C_PETROL, C_PETROL_HI, C_PETROL_LO, C_FACE}, // TS_BANDPASS
    {C_ORANGE, C_ORANGE_HI, C_ORANGE_LO, C_FACE}, // TS_LEVEL
    {C_TEAL2, C_TEAL2_HI, C_TEAL2_LO, C_FACE},    // TS_LIMIT
    {C_RUST, C_RUST_HI, C_RUST_LO, C_FACE},       // TS_RATES
    {C_PETROL, C_PETROL_HI, C_PETROL_LO, C_FACE}  // TS_STREAM
};

void theme_rgb(u8 c, u8 *r, u8 *g, u8 *b) {
  const u8 *p = pal565[c < C_COUNT ? c : 0];

  *r = (u8)(p[0] << 3 | p[0] >> 2);
  *g = (u8)(p[1] << 2 | p[1] >> 4);
  *b = (u8)(p[2] << 3 | p[2] >> 2);
}

u16 theme_565(u8 c) {
  const u8 *p = pal565[c < C_COUNT ? c : 0];

  return (u16)((u16)p[0] << 11 | (u16)p[1] << 5 | p[2]);
}
