/* 5x7 font, ASCII 0x20..0x5A (digits, upper case, a little punctuation). Cell = 6x8 with spacing. */
#ifndef FONT_H
#define FONT_H
#include "compat.h"
#define FONT_FIRST 0x20
#define FONT_LAST  0x5A
#define FONT_W     6
#define FONT_H_PX  8

/* digit styles (the letters/menus always use font5x7) */
enum { FONT_PLAIN = 0, FONT_SEG = 1, FONT_BOLD = 2, FONT_COUNT };

#ifdef __SDCC
extern const __code uint8_t font5x7[];
extern const __code uint8_t font5x7seg[];     /* the same table with 7-segment digits */
extern const __code uint8_t font5x7b[];       /* the same table with bold digits */
#else
extern const uint8_t font5x7[];
extern const uint8_t font5x7seg[];
extern const uint8_t font5x7b[];
#endif
#endif
