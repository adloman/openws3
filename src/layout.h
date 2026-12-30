/* Screen layout (240x240).  Plain numeric literals on purpose: other tools parse this file. */
#ifndef LAYOUT_H
#define LAYOUT_H

/* three header boxes: set current | input voltage | target voltage (different widths) */
#define UI_HDR_Y        0
#define UI_HDR_H        38
#define UI_HDR_X0       1
#define UI_HDR_W0       74
#define UI_HDR_X1       76
#define UI_HDR_W1       88
#define UI_HDR_X2       165
#define UI_HDR_W2       74
#define UI_HDR_TX       2
#define UI_HDR_TY       3

/* 3 x 2 port cells */
#define UI_CELL_X0      1
#define UI_CELL_PITCH_X 80
#define UI_CELL_W       78
#define UI_CELL_Y0      41
#define UI_CELL_PITCH_Y 100
#define UI_CELL_H       96
#define UI_CELL_TX      4
#define UI_CELL_NY      2        /* port number at the top */
#define UI_CELL_VY      27       /* voltage digits (2x5; the V is small at the bottom) */
#define UI_CELL_IY      70       /* status / current line */
#define UI_FRAME        3        /* port settings mode: the frame round the selected cell */

/* RGB565 */
#define UI_C_BG         0x0000
#define UI_C_BOX        0x2104
#define UI_C_TEXT       0xFFFF
#define UI_C_VIN        0xFFE0
#define UI_C_VOLT       0xFFFF
#define UI_C_DIM        0x7BEF
#define UI_C_BADGE      { 0xF800, 0x07E0, 0xAFE5, 0xFFE0, 0xF81F, 0xAFE5 }
#define UI_C_RUN        0xC000   /* header boxes while running */
#define UI_C_WARN       0xFD20
#define UI_C_WAIT       0xFFE0
#define UI_C_GOOD       0x07E0
#define UI_C_BAD        0xF800
#define UI_C_INFO       0xAFE5
#define UI_C_FULL       0x0400   /* the cell of a full port, and the text and dot on it */
#define UI_C_FULLTX     0xFFFF
#define UI_C_TOP_CHG    0xA72A   /* header boxes while charging: the mockup's green */
#define UI_C_TOP_DIS    0xB9A4   /* header boxes while a cell is discharging: the mockup's red */
/* per-port state dot, index = PS_* (idle probe charge rest full bleed fault wait) */
#define UI_C_DOT        { 0x2104, 0xFFE0, 0xF800, 0xFD20, 0xFFFF, 0xAFE5, 0xF81F, 0xAFE5 }
#define UI_DOT_X        66
#define UI_DOT_Y        6
#define UI_DOT_S        8

#endif
