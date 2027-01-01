/*
 * ST7789V driver, 240x240, RGB565, bit-banged SPI.
 * Wiring: SDA P3.5, SCL P3.7, CS P4.1, DC P5.1, RST P5.0.
 * CASET = screen x (0..239), RASET = screen y (0..239).
 */
#include "lcd.h"
#include "hal.h"
#include "font.h"

__sbit __at (0xB5) SDA;
__sbit __at (0xB7) SCL;
__sbit __at (0xC1) CS;
__sbit __at (0xC9) DC;
__sbit __at (0xC8) RST;

/* MADCTL bits: MY 0x80, MX 0x40, MV 0x20, ML 0x10, BGR 0x08, MH 0x04.
 * 0x00 = portrait, top-left origin.  If the picture is rotated 90/180/270 degrees,
 * set 0x60 / 0xC0 / 0xA0.  Add 0x08 if red and blue are swapped. */
#define LCD_MADCTL 0x60
/* ST7789 IPS panels usually need the display inversion on.  If the picture looks
 * like a photographic negative, set this to 0. */
#define LCD_INVON 1

/* Shift one byte out, MSB first.  CS is held by the caller (low for a whole command + pixel run).
 * Hand-written: the C version cost ~330 clocks per byte in the large model (a full-screen fill took 0.8 s).
 * The nops set the bit rate (~26 clocks per bit, about 210 per byte, ~1.5 Mbit/s at 40 MHz): SDA and SCL are
 * open-drain pins with pull-ups, so their rising edges are slow, and a bus 2.7x faster was marginal when the
 * supply sagged (random glyphs, wrong colours, rotated picture). */
static void tx(uint8_t b) __naked
{
    (void)b;
    __asm
        mov  a, dpl
        .rept 8
        rlc  a
        clr  _SCL
        mov  _SDA, c
        .rept 8
        nop
        .endm
        setb _SCL
        .rept 8
        nop
        .endm
        .endm
        ret
    __endasm;
}

/* command: DC low for the opcode, then high for any parameters/pixels that follow */
static void cmd(uint8_t c) { DC = 0; tx(c); DC = 1; }

static void cmd_args(uint8_t c, const __code uint8_t *a, uint8_t n)
{
    CS = 0;
    cmd(c);
    while (n--) tx(*a++);
    CS = 1;
}

/* open a pixel window and leave CS low; the caller streams pixels, then raises CS */
static void window(uint8_t x, uint8_t y, uint8_t w, uint8_t h)
{
    uint8_t x1 = x + w - 1, y1 = y + h - 1;
    CS = 0;
    cmd(0x2A); tx(0); tx(x); tx(0); tx(x1);
    cmd(0x2B); tx(0); tx(y); tx(0); tx(y1);
    cmd(0x2C);
}

/* digit style for lcd_text/lcd_text_half: 0 = plain 5x7, 1 = 7-segment, 2 = bold (set by the UI) */
static uint8_t XD fontmode;

void lcd_font(uint8_t mode) { fontmode = mode; }

/* ST7789V register settings for a common 1.54" 240x240 panel */
static const __code uint8_t i_b2[] = { 0x0C, 0x0C, 0x00, 0x33, 0x33 };
static const __code uint8_t i_b7 = 0x35, i_bb = 0x19, i_c0 = 0x2C;
static const __code uint8_t i_c2 = 0x01, i_c3 = 0x12, i_c4 = 0x20, i_c6 = 0x0F;
static const __code uint8_t i_d0[] = { 0xA4, 0xA1 };
static const __code uint8_t i_e0[] = { 0xD0, 0x04, 0x0D, 0x11, 0x13, 0x2B, 0x3F, 0x54, 0x4C, 0x18, 0x0D, 0x0B, 0x1F, 0x23 };
static const __code uint8_t i_e1[] = { 0xD0, 0x04, 0x0C, 0x11, 0x13, 0x2C, 0x3F, 0x44, 0x51, 0x2F, 0x1F, 0x1F, 0x20, 0x23 };
static const __code uint8_t i_36 = LCD_MADCTL, i_3a = 0x55;

/* every register setting the panel needs, except reset / sleep-out / display-on / the picture itself */
static void config(void)
{
    cmd_args(0x36, &i_36, 1);                        /* MADCTL: orientation */
    cmd_args(0x3A, &i_3a, 1);                        /* 16-bit RGB565 */
    cmd_args(0xB2, i_b2, 5);                         /* porch control */
    cmd_args(0xB7, &i_b7, 1);                        /* gate control */
    cmd_args(0xBB, &i_bb, 1);                        /* VCOM setting */
    cmd_args(0xC0, &i_c0, 1);                        /* LCM control */
    cmd_args(0xC2, &i_c2, 1);                        /* VDV and VRH enable */
    cmd_args(0xC3, &i_c3, 1);                        /* VRH set */
    cmd_args(0xC4, &i_c4, 1);                        /* VDV set */
    cmd_args(0xC6, &i_c6, 1);                        /* frame rate control */
    cmd_args(0xD0, i_d0, 2);                         /* power control */
    cmd_args(0xE0, i_e0, 14);                        /* positive gamma */
    cmd_args(0xE1, i_e1, 14);                        /* negative gamma */
    CS = 0; cmd(LCD_INVON ? 0x21 : 0x20); CS = 1;   /* display inversion on/off */
    CS = 0; cmd(0x13); CS = 1;                       /* normal display mode */
}

void lcd_init(void)
{
    CS = 1; SCL = 1; DC = 1;
    fontmode = 0;
    RST = 0; hal_delay_ms(20);
    RST = 1; hal_delay_ms(120);
    CS = 0; cmd(0x11); CS = 1; hal_delay_ms(120);     /* sleep out */
    config();
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, 0);                 /* clear before the panel turns on */
    CS = 0; cmd(0x29); CS = 1;                       /* display on */
}

/* Re-send the settings.  A supply glitch can scramble the panel's registers (rotation, colour order, ...) or drop it back into
 * sleep (black, backlight still on), and the picture is only drawn where it changes, so the app calls these about once a second:
 * lcd_wake, then lcd_reconfig at least 5 ms later.  Sleep-out does nothing on a panel that is already awake.  Leaves the picture alone. */
void lcd_wake(void)
{
    CS = 1; DC = 1;
    CS = 0; cmd(0x11); CS = 1;
}

void lcd_reconfig(void)
{
    CS = 1; DC = 1;
    config();
    CS = 0; cmd(0x29); CS = 1;
}

void lcd_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color)
{
    uint16_t n = (uint16_t)w * h;
    uint8_t hi = color >> 8, lo = color & 0xFF;
    window(x, y, w, h);
    while (n--) { tx(hi); tx(lo); }
    CS = 1;
}

/* the small letters, a column per byte, bit 0 = the top of five rows: M, A, H */
static const CODE uint8_t SMALL[9] = { 0x1F, 0x06, 0x1F,  0x1E, 0x05, 0x1E,  0x1F, 0x04, 0x1F };

void lcd_text(uint8_t x, uint8_t y, const char *s, uint8_t sx, uint8_t sy, uint16_t fg, uint16_t bg)
{
    uint8_t col[5], c, r, i, j, k, rows = FONT_H_PX * sy, cols = FONT_W * sx;
    uint8_t fh = fg >> 8, fl = fg & 0xFF, bh = bg >> 8, bl = bg & 0xFF;

    if (!sx) {
        for (; *s; s++, x += 4) {
            c = *s == 'M' ? 0 : *s == 'A' ? 3 : *s == 'H' ? 6 : 9;
            window(x, y, 4, 8);
            for (r = 0; r < 8; r++)
                for (i = 0; i < 4; i++) {
                    k = c < 9 && i && r >= 2 && r < 7 && ((SMALL[c + i - 1] >> (r - 2)) & 1);
                    if (k) { tx(fh); tx(fl); } else { tx(bh); tx(bl); }
                }
            CS = 1;
        }
        return;
    }
    for (; *s; s++, x += cols) {
        c = (uint8_t)*s;
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        if (c < FONT_FIRST || c > FONT_LAST) c = ' ';
        if (fontmode == 1) for (i = 0; i < 5; i++) col[i] = font5x7seg[(uint8_t)(c - FONT_FIRST) * 5 + i];
        else if (fontmode == 2) for (i = 0; i < 5; i++) col[i] = font5x7b[(uint8_t)(c - FONT_FIRST) * 5 + i];
        else for (i = 0; i < 5; i++) col[i] = font5x7[(uint8_t)(c - FONT_FIRST) * 5 + i];
        window(x, y, cols, rows);
        for (r = 0; r < rows; r++) {
            k = r / sy;
            for (i = 0; i < 5; i++) {
                uint8_t on = k < 7 && ((col[i] >> k) & 1);
                for (j = 0; j < sx; j++) { if (on) { tx(fh); tx(fl); } else { tx(bh); tx(bl); } }
            }
            for (j = 0; j < sx; j++) { tx(bh); tx(bl); }         /* spacing column */
        }
        CS = 1;
    }
}

/* one big glyph (13x26): font = FONT_BANGERS..FONT_GLORIA - FONT_BANGERS */
void lcd_big(uint8_t x, uint8_t y, uint8_t font, uint8_t ci, uint16_t fg, uint16_t bg) REENT
{
    uint8_t r, c, fh = (uint8_t)(fg >> 8), fl = (uint8_t)fg, bh = (uint8_t)(bg >> 8), bl = (uint8_t)bg;
    window(x, y, BIG_CELL_W, BIG_CELL_H);
    for (r = 0; r < BIG_CELL_H; r++) {
        uint16_t bits = font_big_cell[font][ci][r];
        for (c = 0; c < BIG_CELL_W; c++) {
            if (bits & (uint16_t)(1u << c)) { tx(fh); tx(fl); } else { tx(bh); tx(bl); }
        }
    }
    CS = 1;
}

/* one stick-man frame (14x22): orient 0=right 1=down 2=left 3=up, frame 0..3 */
void lcd_runner(uint8_t x, uint8_t y, uint8_t orient, uint8_t frame, uint16_t fg, uint16_t bg) REENT
{
    uint8_t r, c, fh = (uint8_t)(fg >> 8), fl = (uint8_t)fg, bh = (uint8_t)(bg >> 8), bl = (uint8_t)bg;
    window(x, y, RUN_W, RUN_H);
    for (r = 0; r < RUN_H; r++) {
        uint16_t bits = font_runner[orient & 3][frame & 3][r];
        for (c = 0; c < RUN_W; c++) {
            if (bits & (uint16_t)(1u << c)) { tx(fh); tx(fl); } else { tx(bh); tx(bl); }
        }
    }
    CS = 1;
}

/* draw the top (top=1) or bottom (top=0) half of one character cell (6*sx x 8*sy; split at 4*sy) */
void lcd_text_half(uint8_t x, uint8_t y, char ch, uint8_t sx, uint8_t sy, uint8_t top, uint16_t fg, uint16_t bg) REENT
{
    uint8_t col[5], c, r, i, j, k, rows = FONT_H_PX * sy, cols = FONT_W * sx;
    uint8_t fh = fg >> 8, fl = fg & 0xFF, bh = bg >> 8, bl = bg & 0xFF;
    uint8_t r0 = top ? 0 : (uint8_t)(rows / 2), r1 = top ? (uint8_t)(rows / 2) : rows;
    c = (uint8_t)ch;
    if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
    if (c < FONT_FIRST || c > FONT_LAST) c = ' ';
    if (fontmode == 1) for (i = 0; i < 5; i++) col[i] = font5x7seg[(uint8_t)(c - FONT_FIRST) * 5 + i];
    else if (fontmode == 2) for (i = 0; i < 5; i++) col[i] = font5x7b[(uint8_t)(c - FONT_FIRST) * 5 + i];
    else for (i = 0; i < 5; i++) col[i] = font5x7[(uint8_t)(c - FONT_FIRST) * 5 + i];
    window(x, (uint8_t)(y + r0), cols, (uint8_t)(r1 - r0));
    for (r = r0; r < r1; r++) {
        k = r / sy;
        for (i = 0; i < 5; i++) {
            uint8_t on = k < 7 && ((col[i] >> k) & 1);
            for (j = 0; j < sx; j++) { if (on) { tx(fh); tx(fl); } else { tx(bh); tx(bl); } }
        }
        for (j = 0; j < sx; j++) { tx(bh); tx(bl); }
    }
    CS = 1;
}
