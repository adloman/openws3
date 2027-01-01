/* 5x7 font, ASCII 0x20..0x5A (digits, upper case, a little punctuation). Cell = 6x8 with spacing. */
#ifndef FONT_H
#define FONT_H
#include "compat.h"
#define FONT_FIRST 0x20
#define FONT_LAST  0x5A
#define FONT_W     6
#define FONT_H_PX  8

/* digit styles (the letters/menus always use font5x7) */
enum { FONT_PLAIN = 0, FONT_SEG = 1, FONT_BOLD = 2, FONT_BANGERS = 3, FONT_BUNGEE = 4, FONT_SHADOW = 5, FONT_GLORIA = 6, FONT_COUNT };

/* the four Google-font digits: one 13x26 glyph set used for both the header and the cell voltages.
 * It covers 14 characters, in this order: 0123456789.AV* (bit0 = leftmost column) */
#define BIG_CHARS   14
#define BIG_CELL_W  13
#define BIG_CELL_H  26

/* stick-man run cycle: 4 orientations (right, down, left, up) x 4 frames, 14x22 (bit0 = leftmost column) */
#define RUN_W  14
#define RUN_H  22

#ifdef __SDCC
extern const __code uint8_t font5x7[];
extern const __code uint8_t font5x7seg[];     /* the same table with 7-segment digits */
extern const __code uint8_t font5x7b[];       /* the same table with bold digits */
extern const __code uint16_t font_big_cell[4][BIG_CHARS][BIG_CELL_H];
extern const __code uint16_t font_runner[4][4][RUN_H];
#else
extern const uint8_t font5x7[];
extern const uint8_t font5x7seg[];
extern const uint8_t font5x7b[];
extern const uint16_t font_big_cell[4][BIG_CHARS][BIG_CELL_H];
extern const uint16_t font_runner[4][4][RUN_H];
#endif
#endif
