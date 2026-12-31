#include "theme.h"

typedef struct { uint16_t base[16], badge[6], dot[8]; } palette_t;

static const CODE palette_t PAL[TH_COUNT] = {
    /* the one theme: white idle cells / red charging / orange full at 4.20 V / neon-green full at 4.35 V ("OK");
     * grey side header blocks + red input block, white header text; grey splash/menu; no gradient, black cell text */
    { { 0xFFFF, 0xFFFF, 0xFFFF, 0xFFFF, 0x0000, 0x0000, 0x8410, 0xFD20, 0x07E0, 0xF800, 0xFFFF, 0xFD20, 0x0000, 0x0000, 0x8410, 0xF800 },
      { 0x0000, 0x0000, 0x0000, 0x0000, 0x0000, 0x0000 },
      { 0xFFFF, 0xFD20, 0x0000, 0x0000, 0x0000, 0xF800, 0xF81F, 0xFD20 } },
};

static uint8_t XD active;

void th_set(uint8_t theme) { (void)theme; active = TH_CLASSIC; }   /* one theme for now; validate again when more are added */
uint8_t th_get(void) { return active; }
uint16_t th(uint8_t role) { return ((const CODE uint16_t *)&PAL[active])[role]; }
const char *th_name(uint8_t theme)
{
    (void)theme;
    return "DEFAULT";
}
