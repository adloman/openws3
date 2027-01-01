#include "ui.h"
#include "layout.h"
#include "theme.h"
#include "lcd.h"
#include "font.h"
#include "cal.h"
#include "fmt.h"
#include "chg.h"
#include "cfg.h"
#include "dbgscr.h"
#include "portset.h"
#include "version.h"
#include "version_build.h"


#define NELEM (3 + NPORTS * 4)           /* 3 header boxes, then per port: voltage, status text, dot, bar */
#define NBOX  (3 + NPORTS)               /* the 3 header boxes, then the port cells */

/* What the screen shows, so that only changes are drawn.  An element is its text and colour (a dot, a frame or a bar has no
 * text: it is its colour and a mark that it is drawn); a box is its colour.  Repainting a box wipes its elements, which
 * box_draw() marks as not drawn. */
static char    XD shown[NELEM][8];
static uint16_t XD shown_fg[NELEM];
static uint16_t XD box_bg[NBOX];
static uint8_t XD hdr_big[3];                /* the header box is drawn with a big Google font */
static uint16_t XD rocket_pos[NPORTS];        /* the charging rocket: position round the cell border */
static uint8_t XD rocket_on[NPORTS];          /* whether the rocket is painted for this port */
static uint16_t XD snake_pos[NPORTS];         /* the charging snake: arc start round the cell border */
static uint8_t XD snake_on[NPORTS];           /* whether the snake is painted for this port */
static uint16_t XD runner_pos[NPORTS];        /* the charging stick man: position round the cell border */
static uint8_t XD runner_fr[NPORTS], runner_on[NPORTS];   /* its run-cycle frame and whether it is painted */
static uint8_t XD next_el;
static uint8_t XD hdr_sx[3], hdr_len[3];     /* the header text geometry last drawn */

static uint8_t hdr_x(uint8_t i) { return i == 0 ? UI_HDR_X0 : i == 1 ? UI_HDR_X1 : UI_HDR_X2; }
static uint8_t hdr_w(uint8_t i) { return i == 0 ? UI_HDR_W0 : i == 1 ? UI_HDR_W1 : UI_HDR_W2; }
static uint8_t cell_x(uint8_t p) { return (uint8_t)(UI_CELL_X0 + (p % 3) * UI_CELL_PITCH_X); }
static uint8_t cell_y(uint8_t p) { return (uint8_t)(UI_CELL_Y0 + (p / 3) * UI_CELL_PITCH_Y); }

static uint8_t slen(const char *s) REENT { uint8_t n = 0; while (s[n]) n++; return n; }
static void scopy(char XD *d, const char *s) REENT { while ((*d++ = *s++) != 0) ; }

static void copy_to_shown(uint8_t e, const char *s, uint8_t n) REENT
{
    uint8_t i;
    for (i = 0; i < n; i++) shown[e][i] = s[i];
    shown[e][n] = 0;
}

/* 0 = dark background, 1 = light background */
static uint8_t is_light(uint16_t c) REENT
{
    uint16_t r = (uint16_t)((c >> 11) & 31), g = (uint16_t)((c >> 5) & 63), b = (uint16_t)(c & 31);
    return (uint16_t)(r * 2 + g * 3 + b * 2) > 150;
}

/* a colour that stands out on bg and is not the colour of the digits (fg) */
static uint16_t unit_color(uint16_t bg, uint16_t fg) REENT
{
    uint16_t c = is_light(bg) ? 0x0000 : 0xFFFF;
    if (c == fg) c = th(R_DIM);
    return c;
}

/* the four Google-font digit sets: big_id() = font index 0..3, 0xFF = not a big font; big_ci() = glyph index, 0xFF = unsupported */
static uint8_t big_id(void) REENT
{
    return settings.font >= FONT_BANGERS ? (uint8_t)(settings.font - FONT_BANGERS) : 0xFF;
}
static uint8_t big_ci(char c) REENT
{
    if (c >= '0' && c <= '9') return (uint8_t)(c - '0');
    switch (c) {
    case '.': return 10;
    case 'A': return 11;
    case 'V': return 12;
    case '*': return 13;
    default: return 0xFF;
    }
}

/* the index of the unit (A or V) of a formatted value, 0xFF = none */
static uint8_t unit_pos(const char *t, uint8_t n) REENT
{
    if (n && (t[n - 1] == 'A' || t[n - 1] == 'V')) return (uint8_t)(n - 1);
    if (n >= 2 && t[n - 1] == '*' && (t[n - 2] == 'A' || t[n - 2] == 'V')) return (uint8_t)(n - 2);
    return 0xFF;
}

/* Only the characters that changed are drawn: at the bus rate a whole row takes ~13 ms, a 1x2 glyph ~1 ms.  diff() finds the span
 * [d_first, d_last) of `s` (n characters) that differs from `was`, what the screen shows; 0 = nothing changed. */
static uint8_t XD d_first, d_last;
static uint8_t diff(const char XD *was, const char *s, uint8_t n) REENT
{
    d_first = 0;
    while (d_first < n && was[d_first] == s[d_first]) d_first++;
    if (d_first == n && was[n] == 0) return 0;
    d_last = n;
    if (slen(was) == n) while (d_last > d_first && was[d_last - 1] == s[d_last - 1]) d_last--;
    return 1;
}

/* centre `text` on the 240 px wide screen at scale sx,sy */
static void centered(uint8_t y, const char *text, uint8_t sx, uint8_t sy, uint16_t fg, uint16_t bg) REENT
{
    uint8_t w = (uint8_t)(slen(text) * 6 * sx);
    lcd_text(w >= LCD_PX_W ? 0 : (uint8_t)((LCD_PX_W - w) / 2), y, text, sx, sy, fg, bg);
}

#define STR_(x) #x
#define STR(x)  STR_(x)
#if FW_PRE
#define FW_STAGE "-BETA." STR(FW_PRE)
#else
#define FW_STAGE ""
#endif

void ui_splash(void) REENT
{
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_RUN));          /* grey splash */
    lcd_fill(0, 48, LCD_PX_W, 4, th(R_BAD));
    lcd_fill(0, 188, LCD_PX_W, 4, th(R_BAD));
    centered(76, "OPENWS3", 3, 3, th(R_TEXT), th(R_RUN));
    centered(136, "OPEN FW FOR WHOOPSTOR V3", 1, 2, th(R_INFO), th(R_RUN));
    centered(160, "V" STR(FW_MAJOR) "." STR(FW_MINOR) FW_STAGE " " FW_BUILD_STR, 1, 2, th(R_DIM), th(R_RUN));
}

static char XD mbig[8];                              /* the big line of the message on the screen, and its colour */
static uint16_t XD mbig_fg;

void ui_message(uint8_t role, const char *title, const char *line2, const char *big, const char *small) REENT
{
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_RUN));
    centered(60, title, 2, 3, th(role), th(R_RUN));
    centered(110, line2, 1, 2, th(R_TEXT), th(R_RUN));
    if (big) { centered(140, big, 2, 3, th(R_WARN), th(R_RUN)); scopy(mbig, big); mbig_fg = th(R_WARN); } else mbig[0] = 0;
    if (small) centered(184, small, 1, 2, th(R_DIM), th(R_RUN));
}

/* The one rule for text: draw `s` (at most `max` characters) at x,y in fg on bg, only the characters that differ from `was`, the text
 * the screen shows in the colour *was_fg; a new colour redraws it all.  Then `was` holds `s`. */
static uint8_t show(char XD *was, uint16_t XD *was_fg, uint8_t max, uint8_t x, uint8_t y, uint8_t sx, uint8_t sy, uint16_t fg, uint16_t bg, const char *s) REENT
{
    static char XD part[ROW_COLS + 1];
    uint8_t i, n = slen(s);
    if (n > max) n = max;
    if (*was_fg != fg) { *was_fg = fg; was[0] = 0; }
    if (!diff(was, s, n)) return 0;
    for (i = d_first; i < d_last; i++) part[i - d_first] = s[i];
    part[d_last - d_first] = 0;
    lcd_text((uint8_t)(x + d_first * 6 * sx), y, part, sx, sy, fg, bg);
    for (i = 0; i < n; i++) was[i] = s[i];
    was[n] = 0;
    return 1;
}

/* The big line is drawn again in place, only the characters that changed: clearing it first would flash it. */
void ui_message_big(const char *big) REENT
{
    uint8_t n = slen(big);
    if (n != slen(mbig)) { lcd_fill(0, 140, LCD_PX_W, 32, th(R_RUN)); mbig[0] = 0; }     /* another length: all of it */
    show(mbig, &mbig_fg, 7, (uint8_t)((LCD_PX_W - n * 12) / 2), 140, 2, 3, th(R_WARN), th(R_RUN), big);
}

/* the same for a coloured square (a dot, a frame): true when it has to be drawn, in colour c */
static uint8_t changed(uint8_t e, uint16_t c) REENT
{
    if (shown[e][0] && shown_fg[e] == c) return 0;
    shown[e][0] = 1; shown_fg[e] = c;
    return 1;
}

/* show() with `gap` px between the characters (the text length must stay the same) */
static uint8_t show_gap(uint8_t e, uint8_t x, uint8_t y, const char *s, uint8_t max, uint8_t sx, uint8_t sy, uint8_t gap,
                        uint16_t fg, uint16_t bg) REENT
{
    uint8_t i, first, last, n = slen(s);
    if (n > max) n = max;
    if (shown_fg[e] != fg) { shown_fg[e] = fg; shown[e][0] = 0; }
    first = 0;
    while (first < n && shown[e][first] == s[first]) first++;
    if (first == n && shown[e][n] == 0) return 0;
    last = n;
    if (slen(shown[e]) == n) while (last > first && shown[e][last - 1] == s[last - 1]) last--;
    for (i = first; i < last; i++) {
        char c[2];
        c[0] = s[i]; c[1] = 0;
        lcd_text((uint8_t)(x + i * (6 * sx + gap)), y, c, sx, sy, fg, bg);
    }
    copy_to_shown(e, s, n);
    return 1;
}

/* box b (a header box, or port b - 3) painted in bg, its elements marked as wiped */
static void box_draw(uint8_t b, uint16_t bg) REENT
{
    uint8_t p, k;
    box_bg[b] = bg;
    if (b < 3) {
        lcd_fill(hdr_x(b), UI_HDR_Y, hdr_w(b), UI_HDR_H, bg);
        shown[b][0] = 0;
        return;
    }
    p = b - 3;
    lcd_fill(cell_x(p), cell_y(p), UI_CELL_W, UI_CELL_H, bg);
    for (k = 0; k < 4; k++) shown[3 + p * 4 + k][0] = 0;
}

void ui_main_init(void) REENT
{
    uint8_t b;
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_BG));
    for (b = 0; b < NBOX; b++) box_draw(b, th(R_BOX));
    for (b = 0; b < 3; b++) { hdr_sx[b] = 0; hdr_len[b] = 0; hdr_big[b] = 0; }
    next_el = 0;
}

/* pad with spaces to n characters, so a shorter text overwrites the previous one */
static void pad(char XD *t, uint8_t n) REENT { uint8_t i = slen(t); while (i < n) t[i++] = ' '; t[i] = 0; }

/* a count in mAh (three digits at most, chg.h) with its sign: "+35", "-123".  Its unit is drawn after it by element() */
static void count_text(char XD *t, int16_t mah) REENT
{
    t[0] = mah < 0 ? '-' : '+';
    fmt_u(t + 1, mah < 0 ? (uint16_t)-mah : (uint16_t)mah);
}

/* The charging rocket: the supplied rocket as a 12x20 sprite, rotated to face the direction of travel (right on the top
 * edge, down right, left bottom, up left) and flying clockwise round the cell border.  Its centre walks a 57 x 73
 * rectangle, so every orientation stays inside the cell. */
static const CODE char RKT_UP[20][13] = {
    ".....##.....", "....####....", "...######...", "...######...",
    "...######...", "...######...", "...######...", "...######...",
    "...######...", "...######...", "...######...", "...######...",
    "...######...", ".##########.", "############", "############",
    "############", "############", ".##########.", "....###....."
};
static const CODE char RKT_DN[20][13] = {
    ".....###....", ".##########.", "############", "############",
    "############", "############", ".##########.", "...######...",
    "...######...", "...######...", "...######...", "...######...",
    "...######...", "...######...", "...######...", "...######...",
    "...######...", "...######...", "....####....", ".....##....."
};
static const CODE char RKT_RT[12][21] = {
    "..####..............", ".######.............", ".######.............", ".#################..",
    "###################.", "####################", "####################", ".##################.",
    ".#################..", ".######.............", ".######.............", "..####.............."
};
static const CODE char RKT_LT[12][21] = {
    "..............####..", ".............######.", ".............######.", "..#################.",
    ".##################.", "####################", "####################", ".###################",
    "..#################.", ".............######.", ".............######.", "..............####.."
};
#define RKT_PINK 0xF618            /* flesh pink (babypink #F4C2C2) for the rocket */
#define RKT_PA 57
#define RKT_PB 73
#define RKT_P 260
#define RKT_STEP 10
static uint8_t rocket_tl(uint8_t x, uint8_t y, uint16_t pos, uint8_t *tx, uint8_t *ty) REENT
{
    uint8_t cx, cy, o;
    if (pos < RKT_PA) { cx = (uint8_t)(x + 10 + pos); cy = (uint8_t)(y + 10); o = 0; }
    else if (pos < RKT_PA + RKT_PB) { cx = (uint8_t)(x + 67); cy = (uint8_t)(y + 10 + pos - RKT_PA); o = 1; }
    else if (pos < 2 * RKT_PA + RKT_PB) { cx = (uint8_t)(x + 67 - (pos - RKT_PA - RKT_PB)); cy = (uint8_t)(y + 83); o = 2; }
    else { cx = (uint8_t)(x + 10); cy = (uint8_t)(y + 83 - (pos - 2 * RKT_PA - RKT_PB)); o = 3; }
    *tx = (uint8_t)((o == 0 || o == 2) ? cx - 10 : cx - 6);
    *ty = (uint8_t)((o == 0 || o == 2) ? cy - 6 : cy - 10);
    return o;
}
static void rocket_draw(uint8_t x, uint8_t y, uint8_t o, uint16_t fg, uint16_t bg) REENT
{
    const CODE char *p;
    uint8_t w, h, st, r, c;
    if (o == 0) { p = &RKT_RT[0][0]; w = 20; h = 12; st = 21; }
    else if (o == 1) { p = &RKT_DN[0][0]; w = 12; h = 20; st = 13; }
    else if (o == 2) { p = &RKT_LT[0][0]; w = 20; h = 12; st = 21; }
    else { p = &RKT_UP[0][0]; w = 12; h = 20; st = 13; }
    lcd_fill(x, y, w, h, bg);
    for (r = 0; r < h; r++) {
        c = 0;
        while (c < w) {
            if (p[r * st + c] == '#') {
                uint8_t s = c;
                while (c < w && p[r * st + c] == '#') c++;
                lcd_fill((uint8_t)(x + s), (uint8_t)(y + r), (uint8_t)(c - s), 1, fg);
            } else c++;
        }
    }
}

/* the charging snake (FX_SNAKE): a 30 px arc that travels round the cell border (inset 2 px, 2 px thick).
 * The border is walked clockwise: top 0..71, right 72..159, bottom 160..231, left 232..319. */
#define SNK_L    30
#define SNK_STEP 12
#define SNK_P    320
static void snake_seg(uint8_t x, uint8_t y, uint16_t lo, uint16_t hi, uint16_t c) REENT
{
    if (lo < 72) {
        uint16_t b = hi < 72 ? hi : 72;
        lcd_fill((uint8_t)(x + 2 + lo), (uint8_t)(y + 2), (uint8_t)(b - lo), 2, c);
    }
    if (lo < 160 && hi > 72) {
        uint16_t a = lo > 72 ? (uint16_t)(lo - 72) : 0, b = (uint16_t)((hi < 160 ? hi : 160) - 72);
        lcd_fill((uint8_t)(x + 74), (uint8_t)(y + 2 + a), 2, (uint8_t)(b - a), c);
    }
    if (lo < 232 && hi > 160) {
        uint16_t a = lo > 160 ? (uint16_t)(lo - 160) : 0, b = (uint16_t)((hi < 232 ? hi : 232) - 160);
        lcd_fill((uint8_t)(x + 75 - b), (uint8_t)(y + 90), (uint8_t)(b - a), 2, c);
    }
    if (hi > 232) {
        uint16_t a = lo > 232 ? (uint16_t)(lo - 232) : 0, b = (uint16_t)(hi - 232);
        lcd_fill((uint8_t)(x + 2), (uint8_t)(y + 91 - b), 2, (uint8_t)(b - a), c);
    }
}
static void snake_arc(uint8_t x, uint8_t y, uint16_t s, uint16_t c) REENT
{
    uint16_t e = (uint16_t)(s + SNK_L);
    if (e <= SNK_P) snake_seg(x, y, s, e, c);
    else { snake_seg(x, y, s, SNK_P, c); snake_seg(x, y, 0, (uint16_t)(e - SNK_P), c); }
}

/* the charging stick man (FX_RUNNER): its centre follows a 57 x 71 rectangle round the cell; top-left = centre - (7,11) */
#define RUN_PA 57
#define RUN_PB 71
#define RUN_P  256
#define RUN_STEP 10
static uint8_t runner_tl(uint8_t x, uint8_t y, uint16_t pos, uint8_t *tx, uint8_t *ty) REENT
{
    uint8_t cx, cy, o;
    if (pos < RUN_PA) { cx = (uint8_t)(x + 10 + pos); cy = (uint8_t)(y + 11); o = 0; }
    else if (pos < RUN_PA + RUN_PB) { cx = (uint8_t)(x + 67); cy = (uint8_t)(y + 11 + pos - RUN_PA); o = 1; }
    else if (pos < 2 * RUN_PA + RUN_PB) { cx = (uint8_t)(x + 67 - (pos - RUN_PA - RUN_PB)); cy = (uint8_t)(y + 82); o = 2; }
    else { cx = (uint8_t)(x + 10); cy = (uint8_t)(y + 82 - (pos - 2 * RUN_PA - RUN_PB)); o = 3; }
    *tx = (uint8_t)(cx - 7); *ty = (uint8_t)(cy - 11);
    return o;
}

/* animation colours (settings.fxc): 0 white, 1 pink, 2 cyan, 3 green, 4 orange, 5 red, 6 magenta, 7 yellow */
static const CODE uint16_t FXC[FXC_COUNT] = { 0xFFFF, 0xF618, 0x07FF, 0x07E0, 0xFC60, 0xF98C, 0xF81F, 0xFFE0 };
static uint16_t anim_colour(void) REENT { return FXC[settings.fxc < FXC_COUNT ? settings.fxc : 1]; }

static void frame(uint8_t x, uint8_t y, uint16_t c) REENT
{
    lcd_fill(x, y, UI_CELL_W, UI_FRAME, c);
    lcd_fill(x, (uint8_t)(y + UI_CELL_H - UI_FRAME), UI_CELL_W, UI_FRAME, c);
    lcd_fill(x, y, UI_FRAME, UI_CELL_H, c);
    lcd_fill((uint8_t)(x + UI_CELL_W - UI_FRAME), y, UI_FRAME, UI_CELL_H, c);
}

static uint16_t status_color(uint8_t state) REENT
{
    (void)state;
    return th(R_VOLT);                               /* the cell text is always black */
}

/* some port has its own value or is off: the current box gets a marker */
static uint8_t mixed(const ui_state_t *s) REENT
{
    uint8_t k;
    for (k = 0; k < NPORTS; k++) if (s->set[k] != PV_AUTO) return 1;
    return 0;
}

static const char *alarm_text(uint8_t a)
{
    switch (a) {
    case 1: return "VIN!";
    case 2: return "VCC!";
    case 3: return "RAIL!";
    case 5: return "V LIMIT";
    default: return "";
    }
}

static void header(const ui_state_t *s, uint8_t e, char XD *t)
{
    uint16_t col = th(R_TEXT);
    uint16_t bg = (e == 1) ? th(R_HDRIN) : (e == 2 && cal_port_mv(s->tgt) < 4000) ? th(R_BAD) : th(R_HDR);   /* storage target: right box red */
    uint8_t n, avail, sx, u, first, last;
    uint16_t uc;
    if (s->ps) {                                     /* port settings: what this is, the port, what the keys do */
        if (e == 0) scopy(t, "PORTS");
        else if (e == 1) {
            if (s->locked) { scopy(t, "LOCKED"); col = th(R_WARN); }
            else { scopy(t, "PORT "); t[5] = (char)('1' + s->sel); t[6] = 0; }
        } else scopy(t, s->ps == 2 ? "- + OK" : "< > OK");
    } else if (e == 0) {
        fmt_a1(t, cal_set_to_ma(s->iset));
        if (mixed(s)) { uint8_t m = slen(t); t[m] = '*'; t[m + 1] = 0; }
    } else if (e == 1) {
        if (s->alarm) { scopy(t, alarm_text(s->alarm)); col = th(R_WARN); }
        else if (s->usb_off && s->tphase) { scopy(t, "USB OFF"); col = th(R_GOOD); }   /* 1 s in 4 */
        else { fmt_vin(t, cal_vin_mv(s->vin)); col = s->usb_off ? th(R_GOOD) : th(R_VIN); }
    } else fmt_v2(t, cal_port_mv(s->tgt));
    col = th(R_TEXT);                                          /* white letters in the grey/red header blocks */
    if (box_bg[e] != bg) box_draw(e, bg);
    n = slen(t);
    {                                                    /* big Google font: all characters must be supported */
        uint8_t bid = big_id(), i, ok = bid != 0xFF, chg;
        if (ok) for (i = 0; i < n; i++) if (big_ci(t[i]) == 0xFF) { ok = 0; break; }
        if (ok) {
            chg = (uint8_t)(hdr_big[e] != 1 || shown[e][n] != 0);
            for (i = 0; i < n && !chg; i++) if (shown[e][i] != t[i]) chg = 1;
            if (chg) {
                lcd_fill((uint8_t)(hdr_x(e) + 1), (uint8_t)(UI_HDR_Y + 1), (uint8_t)(hdr_w(e) - 2), (uint8_t)(UI_HDR_H - 2), bg);
                for (i = 0; i < n; i++)
                    lcd_big((uint8_t)(hdr_x(e) + 1 + i * 14), (uint8_t)(UI_HDR_Y + 9), bid, big_ci(t[i]), th(R_TEXT), bg);
                copy_to_shown(e, t, n);
                shown_fg[e] = th(R_TEXT);
                hdr_big[e] = 1;
            }
            return;
        }
        if (hdr_big[e]) {                                /* back to the 5x7 header: clear and redraw */
            lcd_fill((uint8_t)(hdr_x(e) + 1), (uint8_t)(UI_HDR_Y + 1), (uint8_t)(hdr_w(e) - 2), (uint8_t)(UI_HDR_H - 2), bg);
            hdr_big[e] = 0; shown[e][0] = 0; hdr_sx[e] = 0; hdr_len[e] = 0;
        }
    }
    avail = (uint8_t)(hdr_w(e) - 2 * UI_HDR_TX);
    sx = (n <= (uint8_t)((avail + 2) / 14)) ? 2 : 1;        /* 2x4 with a 2 px gap, else 1x4 */
    if (hdr_sx[e] != sx || hdr_len[e] != n) {
        lcd_fill((uint8_t)(hdr_x(e) + 1), (uint8_t)(UI_HDR_Y + 1), (uint8_t)(hdr_w(e) - 2), (uint8_t)(UI_HDR_H - 2), bg);
        shown[e][0] = 0;
        hdr_sx[e] = sx; hdr_len[e] = n;
    }
    if (shown_fg[e] != col) { shown_fg[e] = col; shown[e][0] = 0; }
    u = unit_pos(t, n);
    uc = col;                                                  /* the unit is white too */
    first = 0;
    while (first < n && shown[e][first] == t[first]) first++;
    if (first == n && shown[e][n] == 0) return;
    last = n;
    if (slen(shown[e]) == n) while (last > first && shown[e][last - 1] == t[last - 1]) last--;
    lcd_font(settings.font);
    for (; first < last; first++) {
        char c[2];
        c[0] = t[first]; c[1] = 0;
        lcd_text((uint8_t)(hdr_x(e) + UI_HDR_TX + first * (6 * sx + 2)), (uint8_t)(UI_HDR_Y + UI_HDR_TY), c, sx, 5,
                 (first == u) ? uc : col, bg);
    }
    lcd_font(0);
    copy_to_shown(e, t, n);
}

/* "0.5A", the current a port charges at */
static void amps1(char XD *t, uint8_t iu) REENT { fmt_a1(t, cal_set_to_ma(iu)); }

static const char *status_name(uint8_t st)
{
    switch (st) {
    case 1: return "TEST";
    case 3: return "REST";
    case 4: return "DONE";
    case 5: return "BLEED";
    case 6: return "ERR";
    case 7: return "WAIT";
    default: return "";
    }
}

/* One element of the screen: each branch decides the text t, its colour fg and the box colour bg, and draws it.
 * parts per port: 0 voltage / settings value, 1 status, 2 dot (or the settings frame), 3 the charge bar. */
static void element(const ui_state_t *s, uint8_t e) REENT
{
    static char XD t[10];                      /* external RAM: direct RAM is full */
    static uint8_t XD pick, count, ux;         /* the item of the port cell shown now */
    uint8_t k, p, part, x, y, st, off, full, reset, i;
    uint16_t fg, bg;
    if (e < 3) { header(s, e, t); return; }
    k = e - 3; p = k / 4; part = k % 4;
    x = cell_x(p); y = cell_y(p);
    st = s->state[p]; off = s->set[p] == PV_OFF;
    full = !s->ps && st == PS_FULL;                  /* a full port's cell is coloured, so it shows from across the room */
    if (s->ps) bg = th(R_BOX);
    else if (full) bg = cal_port_mv(s->tgt) < 4000 ? 0xFC60 : cal_port_mv(s->tgt) >= 4300 ? th(R_GOOD) : th(R_WARN);   /* storage: neon orange; 4.35 V green, 4.20 V orange */
    else if (st == PS_CHARGE || st == PS_BLEED) bg = th(R_BAD);                  /* red while charging / discharging */
    else bg = th(R_BOX);                                                         /* white when not charging */
    if (box_bg[3 + p] != bg) box_draw(3 + p, bg);

    if (part == 0) {                                 /* voltage, or the port settings value */
        if (s->ps) {
            uint8_t edit = s->ps == 2 && p == s->sel;
            if (off) scopy(t + edit, "OFF"); else amps1(t + edit, s->want[p]);
            if (edit) { uint8_t n2; t[0] = '<'; n2 = slen(t); t[n2] = '>'; t[n2 + 1] = 0; }
            pad(t, 6);
            fg = edit ? th(R_WARN) : off ? th(R_DIM) : th(R_VOLT);
            lcd_font(0);
            show_gap(e, (uint8_t)(x + UI_CELL_TX), (uint8_t)(y + UI_CELL_VY), t, 6, 1, 3, 1, fg, bg);
        } else {
            uint8_t px = (uint8_t)(x + UI_CELL_TX), py = (uint8_t)(y + UI_CELL_VY);
            if (full) {
                /* a full cell shows a big OK where the voltage would be */
                lcd_font(0);
                show_gap(e, (uint8_t)(x + 19), py, "OK", 2, 3, 5, 4, th(R_FULLTX), bg);
                lcd_font(0);
            } else if (big_id() != 0xFF) {
                fmt_v2(t, cal_port_mv(s->v[p]));
                t[4] = 'V'; t[5] = 0;                    /* 3.88V: the V is part of the font */
                fg = off ? th(R_DIM) : th(R_VOLT);
                reset = (uint8_t)(shown_fg[e] != fg || slen(shown[e]) != 5);
                for (i = 0; i < 5 && !reset; i++) if (shown[e][i] != t[i]) reset = 1;
                if (reset) {
                    lcd_fill(px, py, 70, 26, bg);
                    for (i = 0; i < 5; i++) lcd_big((uint8_t)(px + i * 14), py, big_id(), big_ci(t[i]), fg, bg);
                    shown_fg[e] = fg;
                    copy_to_shown(e, t, 5);
                }
                lcd_font(0);
            } else {
                fmt_v2(t, cal_port_mv(s->v[p]));
                fg = off ? th(R_DIM) : th(R_VOLT);
                reset = (uint8_t)(shown_fg[e] != fg || shown[e][0] == 0 || slen(shown[e]) != 4);
                lcd_font(settings.font);
                show_gap(e, px, py, t, 4, 2, 5, 4, fg, bg);      /* 4 px between the digits */
                lcd_font(0);
                /* the V (1x2) sits at the right wall, at the bottom */
                if (reset) lcd_text((uint8_t)(px + 66), (uint8_t)(py + 21), "V", 1, 2, unit_color(bg, fg), bg);
            }
        }
        return;
    }
    if (part == 1) {                                 /* the line under the voltage */
        if (s->ps) {
            scopy(t, off ? "OFF" : s->set[p] == PV_AUTO ? "AUTO" : "SET");
            pad(t, 5);
            fg = off || s->set[p] == PV_AUTO ? th(R_DIM) : th(R_VOLT);
            show_gap(e, (uint8_t)(x + UI_CELL_TX), (uint8_t)(y + UI_CELL_IY), t, 5, 1, 3, 2, fg, bg);
            return;
        }
        fg = status_color(st);
        if (!s->view) pick = s->slot % ((st == PS_CHARGE) + 1 + (s->mah[p] != 0));
        else if (s->view == 3) pick = s->mah[p] || st == PS_CHARGE ? (st == PS_CHARGE) + 1 : 0;   /* a charging port shows its count even when 0 */
        else pick = st == PS_CHARGE ? s->view - 1 : 0;
        count = pick == (st == PS_CHARGE) + 1;
        if (st == PS_IDLE && off) { scopy(t, "OFF"); fg = th(R_DIM); }
        else if (count) count_text(t, s->mah[p]);
        else if ((st == PS_CHARGE && pick == 1) || st == PS_IDLE) { t[0] = '>'; amps1(t + 1, s->want[p]); fg = th(R_VOLT); }
        else if (st == PS_CHARGE && s->parked[p]) { scopy(t, "LIMIT"); fg = th(R_VOLT); }      /* waiting for room under a user limit */
        else if (st == PS_CHARGE) fmt_a2(t, cal_port_ma(s->i[p]));
        else if (st == PS_FULL) scopy(t, "OK");   /* full: 4.20 V orange or 4.35 V green */
        else scopy(t, status_name(st));
        if (!count) pad(t, 6);
        {
            uint8_t n2 = slen(t);
            if (n2 > 6) n2 = 6;
            /* 1x3 with 2 px between the characters; clear the line first when it changes, so nothing of the previous item stays */
            if (shown_fg[e] != fg || diff(shown[e], t, n2)) {
                lcd_fill((uint8_t)(x + UI_CELL_TX), (uint8_t)(y + UI_CELL_IY), (uint8_t)(UI_CELL_W - 2 * UI_CELL_TX), 24, bg);
                shown[e][0] = 0;
                show_gap(e, (uint8_t)(x + UI_CELL_TX), (uint8_t)(y + UI_CELL_IY), t, 6, 1, 3, 2, fg, bg);
                if (count) {
                    ux = (uint8_t)(x + UI_CELL_TX + slen(t) * 8);
                    lcd_text(ux, (uint8_t)(y + UI_CELL_IY + 15), "MAH", 0, 1, fg, bg);     /* the small unit, on the baseline */
                }
            }
        }
        return;
    }
    if (part == 2) {                                 /* state dot, or the frame round the selected cell in port settings */
        if (s->ps) {
            uint8_t edit = s->ps == 2 && p == s->sel;
            uint8_t f = p != s->sel ? 0 : !edit ? 1 : s->blink ? 2 : 3;      /* none, selected, editing (blinks) */
            uint16_t fc = f == 1 ? th(R_VOLT) : f == 2 ? th(R_WARN) : th(R_BOX);
            if (changed(e, fc)) frame(x, y, fc);
            return;
        }
        st &= 7;
        fg = th(R_DOT0 + st);
        if (st == PS_FAULT && !s->blink) fg = bg;              /* errors blink */
        if (st == PS_BLEED) fg = th(R_BAD);                    /* red while discharging */
        if (st == PS_FULL) fg = s->blink ? th(R_GOOD) : th(R_FULLTX);   /* pulsing when charged */
        if (changed(e, fg)) lcd_fill((uint8_t)(x + UI_DOT_X), (uint8_t)(y + UI_DOT_Y), UI_DOT_S, UI_DOT_S, fg);
        return;
    }
    {                                                /* part 3: charging animation — snake, rocket or runner, in settings.fxc colour */
        uint8_t ron = rocket_on[p], son = snake_on[p], uon = runner_on[p], active;
        uint16_t rpos = rocket_pos[p], spos = snake_pos[p], upos = runner_pos[p];
        uint8_t ufr = runner_fr[p], tx, ty, o;
        active = (uint8_t)(!s->ps && (st == PS_CHARGE || st == PS_BLEED));
        if (settings.fx != FX_ROCKET && ron) {       /* another animation was selected: remove this one */
            o = rocket_tl(x, y, rpos, &tx, &ty); rocket_draw(tx, ty, o, bg, bg); rocket_on[p] = 0; ron = 0;
        }
        if (settings.fx != FX_SNAKE && son) {
            snake_arc(x, y, spos, bg); snake_on[p] = 0; son = 0;
        }
        if (settings.fx != FX_RUNNER && uon) {
            o = runner_tl(x, y, upos, &tx, &ty); lcd_runner(tx, ty, o, ufr, bg, bg); runner_on[p] = 0; uon = 0;
        }
        if (settings.fx == FX_ROCKET) {
            if (active) {
                if (ron) { o = rocket_tl(x, y, rpos, &tx, &ty); rocket_draw(tx, ty, o, bg, bg); }
                rpos = (uint16_t)(rpos + RKT_STEP);
                if (rpos >= RKT_P) rpos = (uint16_t)(rpos - RKT_P);
                rocket_pos[p] = rpos; rocket_on[p] = 1;
                o = rocket_tl(x, y, rpos, &tx, &ty);
                rocket_draw(tx, ty, o, anim_colour(), bg);
            } else if (ron) {
                o = rocket_tl(x, y, rpos, &tx, &ty);
                rocket_draw(tx, ty, o, bg, bg);
                rocket_on[p] = 0;
            }
        } else if (settings.fx == FX_RUNNER) {
            if (active) {
                if (uon) { o = runner_tl(x, y, upos, &tx, &ty); lcd_runner(tx, ty, o, ufr, bg, bg); }
                upos = (uint16_t)(upos + RUN_STEP);
                if (upos >= RUN_P) upos = (uint16_t)(upos - RUN_P);
                ufr = (uint8_t)((ufr + 1) & 3);
                runner_pos[p] = upos; runner_fr[p] = ufr; runner_on[p] = 1;
                o = runner_tl(x, y, upos, &tx, &ty);
                lcd_runner(tx, ty, o, ufr, anim_colour(), bg);
            } else if (uon) {
                o = runner_tl(x, y, upos, &tx, &ty);
                lcd_runner(tx, ty, o, ufr, bg, bg);
                runner_on[p] = 0;
            }
        } else {
            if (active) {
                if (son) snake_arc(x, y, spos, bg);
                spos = (uint16_t)(spos + SNK_STEP);
                if (spos >= SNK_P) spos = (uint16_t)(spos - SNK_P);
                snake_pos[p] = spos; snake_on[p] = 1;
                snake_arc(x, y, spos, anim_colour());
            } else if (son) {
                snake_arc(x, y, spos, bg);
                snake_on[p] = 0;
            }
        }
    }
}

/* like show(), but with `gap` px between the character cells */
static uint8_t show_wide(char XD *was, uint16_t XD *was_fg, uint8_t max, uint8_t x, uint8_t y, uint8_t sx, uint8_t sy, uint8_t gap,
                         uint16_t fg, uint16_t bg, const char *s) REENT
{
    uint8_t i, first, last, n = slen(s);
    if (n > max) n = max;
    if (*was_fg != fg) { *was_fg = fg; was[0] = 0; }
    first = 0;
    while (first < n && was[first] == s[first]) first++;
    if (first == n && was[n] == 0) return 0;
    last = n;
    if (slen(was) == n) while (last > first && was[last - 1] == s[last - 1]) last--;
    for (i = first; i < last; i++) {
        char c[2];
        c[0] = s[i]; c[1] = 0;
        lcd_text((uint8_t)(x + i * (6 * sx + gap)), y, c, sx, sy, fg, bg);
    }
    for (i = 0; i < n; i++) was[i] = s[i];
    was[n] = 0;
    return 1;
}

static char XD dbg_shown[DBG_ROWS][DBG_COLS + 1];
static uint16_t XD dbg_col[DBG_ROWS];

void ui_text_enter(void) REENT
{
    uint8_t r;
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_RUN));          /* grey menu/diagnostics */
    for (r = 0; r < DBG_ROWS; r++) dbg_shown[r][0] = 0;
}

void ui_text_row(uint8_t row, const char *text, uint16_t color) REENT
{
    if (row >= DBG_ROWS) return;
    /* 26 characters, 6 px wide + 3 px gap: 231 px wide, centred at x = 4; 10 rows of 24 px fill the 240 px height */
    show_wide(dbg_shown[row], &dbg_col[row], DBG_COLS, 4, (uint8_t)(row * 24), 1, 3, 3, color, th(R_RUN), text);
}

/* Every REFRESH_EVERY-th step the element is redrawn even if it did not change: a glitch that corrupted a few pixels would
 * otherwise stay on screen forever (only changes are drawn). */
#define REFRESH_EVERY 64         /* must not share a factor with NELEM (27 = 3 x 9), or only some elements would ever be refreshed */
static uint8_t XD refresh_div;

void ui_main_step(const ui_state_t *s) REENT
{
    uint8_t e = next_el;
    if (++next_el == NELEM) next_el = 0;
    if (++refresh_div >= REFRESH_EVERY) {
        refresh_div = 0;
        shown[e][0] = 0;
    }
    element(s, e);
}
