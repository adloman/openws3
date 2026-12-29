#include "ui.h"
#include "layout.h"
#include "theme.h"
#include "lcd.h"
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
static uint8_t XD next_el;
static uint8_t XD hdr_sx[3], hdr_len[3];     /* the header text geometry last drawn */
static uint8_t XD fill_w[NPORTS];            /* the charge-level fill painted in the cell: width in px (0 = none) */
static uint16_t XD fill_c[NPORTS];           /* its colour */
static uint8_t XD flip_wait[NPORTS];         /* 1 = the next visit finishes the flap */
static uint8_t XD flip_mask[NPORTS];         /* the digits that are mid-flap */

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

/* blend two RGB565 colours: t = 0 -> a, t = 255 -> b */
static uint16_t mix565(uint16_t a, uint16_t b, uint8_t t) REENT
{
    uint16_t ar = (uint16_t)((a >> 11) & 31), ag = (uint16_t)((a >> 5) & 63), ab = (uint16_t)(a & 31);
    uint16_t br = (uint16_t)((b >> 11) & 31), bg = (uint16_t)((b >> 5) & 63), bb = (uint16_t)(b & 31);
    uint16_t r = (uint16_t)((ar * (uint16_t)(255 - t) + br * t) / 255u);
    uint16_t g = (uint16_t)((ag * (uint16_t)(255 - t) + bg * t) / 255u);
    uint16_t bl = (uint16_t)((ab * (uint16_t)(255 - t) + bb * t) / 255u);
    return (uint16_t)((r << 11) | (g << 5) | bl);
}

/* the index of the unit (A or V) of a formatted value, 0xFF = none */
static uint8_t unit_pos(const char *t, uint8_t n) REENT
{
    if (n && (t[n - 1] == 'A' || t[n - 1] == 'V')) return (uint8_t)(n - 1);
    if (n >= 2 && t[n - 1] == '*' && (t[n - 2] == 'A' || t[n - 2] == 'V')) return (uint8_t)(n - 2);
    return 0xFF;
}

/* the colour of the charge bar at a port voltage (mV):
 *   < 3.50 V red, < 3.85 V orange, < 4.20 V yellow, 4.20..4.35 V pale green -> bright green, >= 4.35 V green */
static uint16_t bar_color(uint16_t mv) REENT
{
    if (mv < 3500) return th(R_BAD);
    if (mv < 3850) return th(R_WARN);
    if (mv < 4200) return th(R_WAIT);
    if (mv >= 4350) return th(R_GOOD);
    {
        uint16_t pale = mix565(th(R_GOOD), th(R_BG), 128);
        uint8_t k = (uint8_t)(((uint16_t)(mv - 4200) * 255u) / 150u);
        return mix565(pale, th(R_GOOD), k);
    }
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

/* draw that span of `s`, whose first character sits at x */
static void draw_span(uint8_t x, uint8_t y, uint8_t sx, uint8_t sy, const char *s, uint16_t fg, uint16_t bg) REENT
{
    static char XD part[ROW_COLS + 1];
    uint8_t i;
    for (i = d_first; i < d_last; i++) part[i - d_first] = s[i];
    part[d_last - d_first] = 0;
    lcd_text((uint8_t)(x + d_first * 6 * sx), y, part, sx, sy, fg, bg);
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
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_BG));
    lcd_fill(0, 48, LCD_PX_W, 4, th(R_BAD));
    lcd_fill(0, 188, LCD_PX_W, 4, th(R_BAD));
    centered(76, "OPENWS3", 3, 3, th(R_TEXT), th(R_BG));
    centered(136, "OPEN FW FOR WHOOPSTOR V3", 1, 2, th(R_INFO), th(R_BG));
    centered(160, "V" STR(FW_MAJOR) "." STR(FW_MINOR) FW_STAGE " " FW_BUILD_STR, 1, 2, th(R_DIM), th(R_BG));
}

static char XD mbig[8];                              /* the big line of the message on the screen, and its colour */
static uint16_t XD mbig_fg;

void ui_message(uint8_t role, const char *title, const char *line2, const char *big, const char *small) REENT
{
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_BG));
    centered(60, title, 2, 3, th(role), th(R_BG));
    centered(110, line2, 1, 2, th(R_TEXT), th(R_BG));
    if (big) { centered(140, big, 2, 3, th(R_WARN), th(R_BG)); scopy(mbig, big); mbig_fg = th(R_WARN); } else mbig[0] = 0;
    if (small) centered(184, small, 1, 2, th(R_DIM), th(R_BG));
}

/* The one rule for text: draw `s` (at most `max` characters) at x,y in fg on bg, only the characters that differ from `was`, the text
 * the screen shows in the colour *was_fg; a new colour redraws it all.  Then `was` holds `s`. */
static uint8_t show(char XD *was, uint16_t XD *was_fg, uint8_t max, uint8_t x, uint8_t y, uint8_t sx, uint8_t sy, uint16_t fg, uint16_t bg, const char *s) REENT
{
    uint8_t i, n = slen(s);
    if (n > max) n = max;
    if (*was_fg != fg) { *was_fg = fg; was[0] = 0; }
    if (!diff(was, s, n)) return 0;
    draw_span(x, y, sx, sy, s, fg, bg);
    for (i = 0; i < n; i++) was[i] = s[i];
    was[n] = 0;
    return 1;
}

static uint8_t put(uint8_t e, uint8_t x, uint8_t y, uint8_t sx, uint8_t sy, uint16_t fg, uint16_t bg, const char *s) REENT
{
    return show(shown[e], &shown_fg[e], 7, x, y, sx, sy, fg, bg, s);
}

/* The big line is drawn again in place, only the characters that changed: clearing it first would flash it. */
void ui_message_big(const char *big) REENT
{
    uint8_t n = slen(big);
    if (n != slen(mbig)) { lcd_fill(0, 140, LCD_PX_W, 32, th(R_BG)); mbig[0] = 0; }     /* another length: all of it */
    show(mbig, &mbig_fg, 7, (uint8_t)((LCD_PX_W - n * 12) / 2), 140, 2, 3, th(R_WARN), th(R_BG), big);
}

/* the same for a coloured square (a dot, a frame): true when it has to be drawn, in colour c */
static uint8_t changed(uint8_t e, uint16_t c) REENT
{
    if (shown[e][0] && shown_fg[e] == c) return 0;
    shown[e][0] = 1; shown_fg[e] = c;
    return 1;
}

/* draw the characters [first,last) of s, with `gap` px between the character cells.  The last `un` characters (0 = none) are
 * the unit: drawn `drop` px lower and in the colour ufg. */
static void draw_gap(uint8_t x, uint8_t y, const char *s, uint8_t n, uint8_t first, uint8_t last, uint8_t sx, uint8_t sy, uint8_t gap,
                     uint16_t fg, uint8_t un, uint16_t ufg, uint8_t drop, uint16_t bg) REENT
{
    uint8_t i;
    char c[2];
    for (i = first; i < last; i++) {
        c[0] = s[i]; c[1] = 0;
        lcd_text((uint8_t)(x + i * (6 * sx + gap)), (uint8_t)(y + ((i >= n - un) ? drop : 0)), c, sx, sy,
                 (i >= n - un) ? ufg : fg, bg);
    }
}

/* show() with a gap between the characters and an optional unit colour/drop (the text length must stay the same) */
static uint8_t show_gap(uint8_t e, uint8_t x, uint8_t y, const char *s, uint8_t max, uint8_t sx, uint8_t sy, uint8_t gap,
                        uint16_t fg, uint8_t un, uint16_t ufg, uint8_t drop, uint16_t bg) REENT
{
    uint8_t first, last, n = slen(s);
    if (n > max) n = max;
    if (shown_fg[e] != fg) { shown_fg[e] = fg; shown[e][0] = 0; }
    first = 0;
    while (first < n && shown[e][first] == s[first]) first++;
    if (first == n && shown[e][n] == 0) return 0;
    last = n;
    if (slen(shown[e]) == n) while (last > first && shown[e][last - 1] == s[last - 1]) last--;
    draw_gap(x, y, s, n, first, last, sx, sy, gap, fg, un, ufg, drop, bg);
    copy_to_shown(e, s, n);
    return 1;
}

/* box b (a header box, or port b - 3) painted in bg, its elements marked as wiped */
static void box_draw(uint8_t b, uint16_t bg) REENT
{
    uint8_t p, k;
    char d[2];
    box_bg[b] = bg;
    if (b < 3) {
        lcd_fill(hdr_x(b), UI_HDR_Y, hdr_w(b), UI_HDR_H, bg);
        shown[b][0] = 0;
        return;
    }
    p = b - 3;
    lcd_fill(cell_x(p), cell_y(p), UI_CELL_W, UI_CELL_H, bg);
    if (fill_w[p]) lcd_fill(cell_x(p), cell_y(p), fill_w[p], UI_CELL_H, fill_c[p]);
    d[0] = (char)('1' + p); d[1] = 0;
    lcd_text((uint8_t)(cell_x(p) + UI_CELL_TX), (uint8_t)(cell_y(p) + UI_CELL_NY), d, 2, 3, th(R_TEXT), bg);
    for (k = 0; k < 4; k++) shown[3 + p * 4 + k][0] = 0;
    flip_wait[p] = 0;
    flip_mask[p] = 0;
}

static void box(uint8_t b, uint16_t bg) REENT { if (box_bg[b] != bg) box_draw(b, bg); }

void ui_main_init(void) REENT
{
    uint8_t b, p;
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_BG));
    for (p = 0; p < NPORTS; p++) { fill_w[p] = 0; fill_c[p] = 0; flip_wait[p] = 0; flip_mask[p] = 0; }
    for (b = 0; b < NBOX; b++) box_draw(b, th(R_BOX));
    for (b = 0; b < 3; b++) { hdr_sx[b] = 0; hdr_len[b] = 0; }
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

static void frame(uint8_t x, uint8_t y, uint16_t c) REENT
{
    lcd_fill(x, y, UI_CELL_W, UI_FRAME, c);
    lcd_fill(x, (uint8_t)(y + UI_CELL_H - UI_FRAME), UI_CELL_W, UI_FRAME, c);
    lcd_fill(x, y, UI_FRAME, UI_CELL_H, c);
    lcd_fill((uint8_t)(x + UI_CELL_W - UI_FRAME), y, UI_FRAME, UI_CELL_H, c);
}

static uint16_t status_color(uint8_t state) REENT
{
    switch (state) {
    case PS_CHARGE: return th(R_VOLT);
    case PS_FULL:   return th(R_FULLTX);
    case PS_FAULT:  return th(R_BAD);
    case PS_BLEED:  return th(R_INFO);
    case PS_WAIT:   return th(R_WAIT);
    default:        return th(R_WARN);
    }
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
    uint16_t col = th(R_TEXT), bg = s->run ? th(R_RUN) : th(R_BOX);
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
    box(e, bg);
    n = slen(t);
    avail = (uint8_t)(hdr_w(e) - 2 * UI_HDR_TX);
    sx = (n <= (uint8_t)((avail + 2) / 14)) ? 2 : 1;        /* 2x4 with a 2 px gap, else 1x4 */
    if (hdr_sx[e] != sx || hdr_len[e] != n) {
        lcd_fill((uint8_t)(hdr_x(e) + 1), (uint8_t)(UI_HDR_Y + 1), (uint8_t)(hdr_w(e) - 2), (uint8_t)(UI_HDR_H - 2), bg);
        shown[e][0] = 0;
        hdr_sx[e] = sx; hdr_len[e] = n;
    }
    if (shown_fg[e] != col) { shown_fg[e] = col; shown[e][0] = 0; }
    u = unit_pos(t, n);
    uc = unit_color(bg, col);
    first = 0;
    while (first < n && shown[e][first] == t[first]) first++;
    if (first == n && shown[e][n] == 0) return;
    last = n;
    if (slen(shown[e]) == n) while (last > first && shown[e][last - 1] == t[last - 1]) last--;
    for (; first < last; first++) {
        char c[2];
        c[0] = t[first]; c[1] = 0;
        lcd_text((uint8_t)(hdr_x(e) + UI_HDR_TX + first * (6 * sx + 2)), (uint8_t)(UI_HDR_Y + UI_HDR_TY), c, sx, 4,
                 (first == u) ? uc : col, bg);
    }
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
    uint8_t k, p, part, x, y, st, off, full, reset;
    uint16_t fg, bg;
    if (e < 3) { header(s, e, t); return; }
    k = e - 3; p = k / 4; part = k % 4;
    x = cell_x(p); y = cell_y(p);
    st = s->state[p]; off = s->set[p] == PV_OFF;
    full = !s->ps && st == PS_FULL;                  /* a full port's cell is tinted, so it shows from across the room */
    bg = full ? th(R_FULL) : th(R_BOX);
    box(3 + p, bg);

    if (part == 0) {                                 /* voltage, or the port settings value */
        if (s->ps) {
            uint8_t edit = s->ps == 2 && p == s->sel;
            if (off) scopy(t + edit, "OFF"); else amps1(t + edit, s->want[p]);
            if (edit) { uint8_t n2; t[0] = '<'; n2 = slen(t); t[n2] = '>'; t[n2 + 1] = 0; }
            pad(t, 6);
            fg = edit ? th(R_WARN) : off ? th(R_DIM) : th(R_TEXT);
            show_gap(e, (uint8_t)(x + UI_CELL_TX), (uint8_t)(y + UI_CELL_VY), t, 6, 1, 3, 1, fg, 0, 0, 0, bg);
        } else {
            uint8_t px = (uint8_t)(x + UI_CELL_TX), py = (uint8_t)(y + UI_CELL_VY);
            fmt_v2(t, cal_port_mv(s->v[p]));
            fg = off ? th(R_DIM) : full ? th(R_FULLTX) : th(R_VOLT);
            reset = (uint8_t)(shown_fg[e] != fg || shown[e][0] == 0 || slen(shown[e]) != 4);
            if (reset) { flip_wait[p] = 0; flip_mask[p] = 0; }
            if (!settings.flip || reset) {
                /* digits at 2x5, the V small (1x2) at the bottom right; V is redrawn with the digits after a repaint */
                show_gap(e, px, py, t, 4, 2, 5, 2, fg, 0, 0, 0, bg);
                if (reset) lcd_text((uint8_t)(px + 57), (uint8_t)(py + 21), "V", 1, 2, unit_color(bg, fg), bg);
            } else if (!flip_wait[p]) {
                uint8_t i, m = 0;
                for (i = 0; i < 4; i++) if (shown[e][i] != t[i]) m |= (uint8_t)(1 << i);
                if (m) {
                    for (i = 0; i < 4; i++) if (m & (1 << i)) {
                        lcd_text_half((uint8_t)(px + i * 14), py, t[i], 2, 5, 1, fg, bg);            /* top half: new digit */
                        lcd_text_half((uint8_t)(px + i * 14), py, shown[e][i], 2, 5, 0, fg, bg);    /* bottom half: old digit */
                    }
                    copy_to_shown(e, t, 4);
                    flip_mask[p] = m; flip_wait[p] = 1;
                }
            } else {
                uint8_t i;                              /* finish the flap: the full new digits */
                for (i = 0; i < 4; i++) if (flip_mask[p] & (1 << i)) {
                    char c[2]; c[0] = shown[e][i]; c[1] = 0;
                    lcd_text((uint8_t)(px + i * 14), py, c, 2, 5, fg, bg);
                }
                flip_wait[p] = 0; flip_mask[p] = 0;
            }
        }
        return;
    }
    if (part == 1) {                                 /* the line under the voltage */
        if (s->ps) {
            scopy(t, off ? "OFF" : s->set[p] == PV_AUTO ? "AUTO" : "SET");
            pad(t, 5);
            fg = off || s->set[p] == PV_AUTO ? th(R_DIM) : th(R_INFO);
            put(e, (uint8_t)(x + UI_CELL_TX), (uint8_t)(y + UI_CELL_IY), 1, 2, fg, bg, t);
            return;
        }
        fg = status_color(st);
        if (!s->view) pick = s->slot % ((st == PS_CHARGE) + 1 + (s->mah[p] != 0));
        else if (s->view == 3) pick = s->mah[p] || st == PS_CHARGE ? (st == PS_CHARGE) + 1 : 0;   /* a charging port shows its count even when 0 */
        else pick = st == PS_CHARGE ? s->view - 1 : 0;
        count = pick == (st == PS_CHARGE) + 1;
        if (st == PS_IDLE && off) { scopy(t, "OFF"); fg = th(R_DIM); }
        else if (count) count_text(t, s->mah[p]);
        else if ((st == PS_CHARGE && pick == 1) || st == PS_IDLE) { t[0] = '>'; amps1(t + 1, s->want[p]); fg = th(R_INFO); }
        else if (st == PS_CHARGE && s->parked[p]) { scopy(t, "LIMIT"); fg = th(R_WARN); }      /* waiting for room under a user limit */
        else if (st == PS_CHARGE) fmt_a2(t, cal_port_ma(s->i[p]));
        else scopy(t, status_name(st));
        if (!count) pad(t, 6);                  /* wide enough to cover the unit of a count that was there */
        if (put(e, (uint8_t)(x + UI_CELL_TX), (uint8_t)(y + UI_CELL_IY), 1, 2, fg, bg, t) && count) {
            ux = (uint8_t)(x + UI_CELL_TX + slen(t) * 6);                   /* the unit follows the number, then background to the end of the cell */
            lcd_text(ux, (uint8_t)(y + UI_CELL_IY), "MAH", 0, 1, fg, bg);
            ux = (uint8_t)(ux + 12);
            if (ux < x + UI_CELL_W - UI_CELL_TX)
                lcd_fill(ux, (uint8_t)(y + UI_CELL_IY), (uint8_t)(x + UI_CELL_W - UI_CELL_TX - ux), 16, bg);
        }
        return;
    }
    if (part == 2) {                                 /* state dot, or the frame round the selected cell in port settings */
        if (s->ps) {
            uint8_t edit = s->ps == 2 && p == s->sel;
            uint8_t f = p != s->sel ? 0 : !edit ? 1 : s->blink ? 2 : 3;      /* none, selected, editing (blinks) */
            uint16_t fc = f == 1 ? th(R_INFO) : f == 2 ? th(R_WARN) : th(R_BOX);
            if (changed(e, fc)) frame(x, y, fc);
            return;
        }
        st &= 7;
        fg = th(R_DOT0 + st);
        if (st == PS_FAULT && !s->blink) fg = bg;              /* errors blink */
        if (changed(e, fg)) lcd_fill((uint8_t)(x + UI_DOT_X), (uint8_t)(y + UI_DOT_Y), UI_DOT_S, UI_DOT_S, fg);
        return;
    }
    {                                                /* part == 3: the charge level painted as the cell's background */
        uint16_t mv = cal_port_mv(s->v[p]);
        uint16_t tg = cal_port_mv(s->tgt);
        uint16_t c = 0;
        uint8_t w;
        if (tg <= 3000 || mv <= 3000) w = 0;
        else {
            uint32_t num = (uint32_t)(mv - 3000) * UI_CELL_W;       /* full cell width at the target */
            num /= (uint16_t)(tg - 3000);
            w = num > UI_CELL_W ? UI_CELL_W : (uint8_t)num;
        }
        if (w) c = mix565(bar_color(mv), bg, 150);      /* a tint of the zone colour, so the text stays readable */
        if (fill_w[p] == w && fill_c[p] == c) return;
        fill_w[p] = w; fill_c[p] = c;
        box_draw(3 + p, bg);                            /* repaint the cell; its text comes back in the next passes */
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
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_BG));
    for (r = 0; r < DBG_ROWS; r++) dbg_shown[r][0] = 0;
}

void ui_text_row(uint8_t row, const char *text, uint16_t color) REENT
{
    if (row >= DBG_ROWS) return;
    /* 26 characters, 6 px wide + 3 px gap: 231 px wide, centred at x = 4; 10 rows of 24 px fill the 240 px height */
    show_wide(dbg_shown[row], &dbg_col[row], DBG_COLS, 4, (uint8_t)(row * 24), 1, 3, 3, color, th(R_BG), text);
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
