/* Screen layout (240x240).  Plain numeric literals on purpose: other tools parse this file. */
#ifndef LAYOUT_H
#define LAYOUT_H

/* three header boxes: set current | input voltage | target voltage */
#define UI_BOX_X0       1
#define UI_BOX_PITCH    80
#define UI_BOX_W        78
#define UI_HDR_Y        0
#define UI_HDR_H        30
#define UI_HDR_TX       9
#define UI_HDR_TY       3

/* 3 x 2 port cells */
#define UI_CELL_Y0      34
#define UI_CELL_PITCH_Y 103
#define UI_CELL_H       100
#define UI_BADGE_X      2
#define UI_BADGE_W      12
#define UI_CELL_VX      16
#define UI_CELL_VY      20
#define UI_CELL_IX      16
#define UI_CELL_IY      64
#define UI_FRAME        3        /* port settings mode: the frame round the selected cell */

/* RGB565 */
#define UI_C_BG         0x0000
#define UI_C_BOX        0x2104
#define UI_C_TEXT       0xFFFF
#define UI_C_VIN        0xFFE0
#define UI_C_VOLT       0x87F0
#define UI_C_DIM        0x7BEF
#define UI_C_BADGE      { 0xF800, 0x07E0, 0x041F, 0xFFE0, 0xF81F, 0x07FF }
#define UI_C_RUN        0xC000   /* header boxes while running */
#define UI_C_WARN       0xFD20
#define UI_C_WAIT       0xFFE0
#define UI_C_GOOD       0x07E0
#define UI_C_BAD        0xF800
#define UI_C_INFO       0x07FF
#define UI_C_FULL       0x0400   /* the cell of a full port, and the text and dot on it */
#define UI_C_FULLTX     0xFFFF
/* per-port state dot, index = PS_* (idle probe charge rest full bleed fault wait) */
#define UI_C_DOT        { 0x2104, 0xFFE0, 0xF800, 0xFD20, 0xFFFF, 0x041F, 0xF81F, 0xAFE5 }
#define UI_DOT_X        66
#define UI_DOT_Y        16
#define UI_DOT_S        8

#endif
