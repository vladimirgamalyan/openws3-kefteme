/* Colour-test firmware: see colortest.h.  Built only with COLOR_TEST (Makefile). */
#include "colortest.h"
#include "lcd.h"
#include "layout.h"

/* candidates, RGB565, the colour in use before the pick first, then roughly dark to bright and across hue and saturation;
   picked 2026-12-14 on the real screen (G0): GREEN 20 0x07E8 with black text, RED 18 0xF808 with white, AMBER 12 0xFDE0 with black */
static const CODE uint16_t C_GREEN[] = {
    0x0400, 0x0480, 0x0500, 0x0560, 0x05E0, 0x0660, 0x06E0, 0x0760, 0x07E0,         /* pure greens, dark to full */
    0x2600, 0x2700, 0x27E0, 0x4600, 0x47E0, 0x67E0, 0x87E0,                         /* yellow-greens */
    0x0568, 0x05E8, 0x0668, 0x07E8, 0x07EF,                                         /* blue-greens */
    0x47E8, 0x87F0, 0x9FF3 };                                                       /* pale */
static const CODE uint16_t C_RED[] = {
    0xA800, 0xB000, 0xB800, 0xC000, 0xC800, 0xD000, 0xD800, 0xE000, 0xE800, 0xF000, 0xF800,   /* pure reds, ours to full */
    0xF8A0, 0xF920, 0xF9A0, 0xFA20, 0xFAA0,                                         /* orange-reds */
    0xF804, 0xF808, 0xF80C, 0xF810,                                                 /* pink-reds */
    0xD8A0, 0xE904, 0xFA08, 0xFB2C };                                               /* crimson, salmon */
static const CODE uint16_t C_AMBER[] = {
    0xFD20, 0xC400, 0xD480, 0xE4E0, 0xF4A0, 0xFC00, 0xFC60, 0xFCA0, 0xFCE0,         /* ours, then dark ambers to orange */
    0xFD60, 0xFDA0, 0xFDE0, 0xFE00, 0xFE40, 0xFEA0, 0xFF00, 0xFF60, 0xFFA0, 0xFFE0, /* to full yellow */
    0xE5A0, 0xFE8A, 0xFF2C, 0xFFE8, 0xFFF0 };                                       /* golden, pale */
static const CODE uint16_t C_GREY[] = {
    0x2104, 0x0000, 0x0841, 0x1082, 0x18C3, 0x2945, 0x3186, 0x39C7, 0x4208,         /* the idle cell: ours, then greys */
    0x528A, 0x630C, 0x738E, 0x8410, 0x9492, 0xA514, 0xB596, 0xC618, 0x10C4 };       /* ... and a blue-grey */

static const CODE uint16_t *const CODE LIST[CT_GROUPS] = { C_GREEN, C_RED, C_AMBER, C_GREY };
static const CODE uint8_t COUNT[CT_GROUPS] = { sizeof C_GREEN / 2, sizeof C_RED / 2, sizeof C_AMBER / 2, sizeof C_GREY / 2 };
static const CODE char *const GNAME[CT_GROUPS] = { "GREEN", "RED", "AMBER", "GREY" };
static const CODE char *const GAMNAME[CT_GAMMAS] = { "G0 OWS", "G1 DEF", "G2 ADA", "G3 GS2", "G4 GS4", "G5 GS8" };

uint8_t ct_count(uint8_t g) REENT { return COUNT[g]; }
uint8_t ct_pages(uint8_t g) REENT { return (uint8_t)((COUNT[g] + 5) / 6); }

static char XD t[10];
static void hex4(char XD *s, uint16_t v) REENT
{
    uint8_t i, d;
    for (i = 0; i < 4; i++) { d = (uint8_t)((v >> (12 - 4 * i)) & 15); s[i] = (char)(d < 10 ? '0' + d : 'A' + d - 10); }
    s[4] = 0;
}

static void head(uint8_t b, const char *s) REENT
{
    uint8_t x = (uint8_t)(UI_BOX_X0 + b * UI_BOX_PITCH);
    lcd_fill(x, UI_HDR_Y, UI_BOX_W, UI_HDR_H, UI_C_BOX);
    lcd_text((uint8_t)(x + 2), UI_HDR_Y + UI_HDR_TY, s, 1, 2, UI_C_TEXT, UI_C_BOX);
}

void ct_draw(uint8_t g, uint8_t page, uint8_t black, uint8_t gam) REENT
{
    uint8_t k, n, x, y;
    uint16_t c, fg = black ? 0x0000 : 0xFFFF;
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, UI_C_BG);
    head(0, GNAME[g]);
    t[0] = (char)('1' + page); t[1] = '/'; t[2] = (char)('0' + ct_pages(g)); t[3] = ' '; t[4] = black ? 'B' : 'W'; t[5] = 0;
    head(1, t);
    head(2, GAMNAME[gam]);
    for (k = 0; k < 6; k++) {
        n = (uint8_t)(page * 6 + k);
        x = (uint8_t)(UI_BOX_X0 + (k % 3) * UI_BOX_PITCH); y = (uint8_t)(UI_CELL_Y0 + (k / 3) * UI_CELL_PITCH_Y);
        if (n >= COUNT[g]) continue;
        c = LIST[g][n];
        lcd_fill(x, y, UI_BOX_W, UI_CELL_H, c);                                         /* a cell as on the main screen */
        lcd_text((uint8_t)(x + UI_CELL_VX), (uint8_t)(y + UI_CELL_VY), "4.34V", 1, 2, fg, c);
        lcd_fill((uint8_t)(x + UI_DOT_X), (uint8_t)(y + UI_DOT_Y), UI_DOT_S, UI_DOT_S, fg);
        n++;                                                                             /* "7 07E0": its number in the group, hex */
        if (n >= 10) { t[0] = (char)('0' + n / 10); t[1] = (char)('0' + n % 10); t[2] = ' '; hex4(t + 3, c); }
        else { t[0] = (char)('0' + n); t[1] = ' '; hex4(t + 2, c); }
        lcd_text((uint8_t)(x + UI_CELL_IX), (uint8_t)(y + UI_CELL_IY), t, 1, 1, fg, c);
    }
}

#ifndef CT_HOST
#include "hal.h"
#include "input.h"
#include "buzz.h"
#include "usb.h"
#include "ui.h"
#include "theme.h"
#include "tele.h"

static uint8_t XD cmd[USB_CMD];
static uint32_t XD t_tele;

/* the USB side while the test runs: telemetry as during the logo (not charging), so the installer page can put the normal firmware
   back with its usual button; of the commands only "restart into the loader" (USB.md) does anything, the rest are refused */
static uint8_t poll(void)
{
    hal_wdt_clear();                             /* this loop never returns to app_pass: the watchdog is cleared here (hal.h) */
    if (usb_cmd_get(cmd)) {
        if (cmd[0] == CMD_ISP) hal_reboot_isp();
        tele_cmd(cmd[2], cmd[0] == CMD_PING ? 0 : 1);
    }
    if (hal_ms() - t_tele >= 100) { t_tele = hal_ms(); tele_pass(PH_SPLASH); }
    return input_get();
}

/* outputs off (the app has not started any), a note that charging is off, then the pages, for ever */
void colortest_run(void)
{
    static uint8_t XD g, page, black, gam, e;
    hal_all_off();
    input_reset(); input_style(IS_MAIN);
    ui_message(R_WARN, "COLOR TEST", "CHARGING IS OFF", "ANY KEY", "B1 B2 PAGE  BOTH GROUP");
    while (poll() == EV_NONE) ;
    ct_draw(0, 0, 0, 0);
    for (;;) {
        e = poll();
        if (e == EV_NONE) continue;
        switch (e) {
        case EV_B1: page = page ? page - 1 : ct_pages(g) - 1; break;                  /* previous page of six */
        case EV_B2: if (++page >= ct_pages(g)) page = 0; break;                       /* next page */
        case EV_OK: if (++g >= CT_GROUPS) g = 0; page = 0; break;                     /* both: next group */
        case EV_B1_LONG: if (++gam >= CT_GAMMAS) gam = 0; lcd_init_gamma(gam); break;  /* hold left: next gamma preset */
        case EV_B2_LONG: black ^= 1; break;                                            /* hold right: white / black text */
        case EV_BACK: g = page = black = 0; if (gam) { gam = 0; lcd_init_gamma(0); } break;   /* hold both: back to the start */
        default: break;
        }
        hal_all_off();
        buzz_play(PAT_KEY);
        ct_draw(g, page, black, gam);
    }
}
#endif
