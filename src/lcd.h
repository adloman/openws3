/* ST7789V 240x240 panel, RGB565, bit-banged SPI.  No framebuffer (RAM is 8 KB). */
#ifndef LCD_H
#define LCD_H
#include "compat.h"

#define LCD_PX_W 240
#define LCD_PX_H 240

void lcd_init(void);
void lcd_wake(void);              /* sleep-out; the panel wants 5 ms before lcd_reconfig */
void lcd_reconfig(void);          /* re-send the panel registers (not the picture); see lcd.c */
void lcd_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color);
/* sx, sy: integer stretch of the 6x8 cell.  Characters outside the font draw as space.
   sx 0: small letters instead, 3x5 behind a blank column in a cell of 4x8, for the unit after a count: only M, A and H exist
   (anything else is blank). */
void lcd_text(uint8_t x, uint8_t y, const char *s, uint8_t sx, uint8_t sy, uint16_t fg, uint16_t bg);
/* draw the top (top=1) or bottom (top=0) half of one character cell (6*sx x 8*sy; split at 4*sy) */
void lcd_text_half(uint8_t x, uint8_t y, char ch, uint8_t sx, uint8_t sy, uint8_t top, uint16_t fg, uint16_t bg) REENT;
/* 1 = digits are drawn from the 7-segment table (font5x7seg) instead of the normal one; 0 = normal.  Affects lcd_text/lcd_text_half. */
void lcd_font(uint8_t seg);

#endif
