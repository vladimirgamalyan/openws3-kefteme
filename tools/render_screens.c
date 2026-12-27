/* Renders what the charger's screen shows, for the user guide: the firmware's own screen code (ui.c, the colour and font tests)
 * runs on the PC against a pretend panel, and each screen is written as a PPM file.  tools/render_screens.py turns them into PNGs.
 *   build/render_screens OUTDIR */
#include <stdio.h>
#include <string.h>
#include "ui.h"
#include "lcd.h"
#include "font.h"
#include "theme.h"
#include "cfg.h"
#include "cal.h"
#include "sup.h"
#include "limits.h"
#include "layout.h"
#include "health.h"
#include "colortest.h"
#include "fonttest.h"
#include "cond.h"

/* ---- the pretend panel ---- */
static uint16_t fb[LCD_PX_H][LCD_PX_W];

void lcd_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color)
{
    unsigned i, j;
    for (j = y; j < (unsigned)y + h && j < LCD_PX_H; j++)
        for (i = x; i < (unsigned)x + w && i < LCD_PX_W; i++) fb[j][i] = color;
}

void lcd_text(uint8_t x, uint8_t y, const char *s, uint8_t sx, uint8_t sy, uint16_t fg, uint16_t bg)
{
    static const uint8_t SMALL[12] = { 0x1F, 0x06, 0x1F,  0x1E, 0x05, 0x1E,  0x1F, 0x04, 0x1F,  0x0E, 0x11, 0x0E };      /* M, A, H, O as in lcd.c */
    if (!sx) {
        for (; *s; s++, x += 4) {
            unsigned c = *s == 'M' ? 0 : *s == 'A' ? 3 : *s == 'H' ? 6 : *s == 'O' ? 9 : 12, r, i;
            for (r = 0; r < 8; r++)
                for (i = 0; i < 4; i++)
                    if (x + i < LCD_PX_W && y + r < LCD_PX_H) fb[y + r][x + i] = c < 12 && i && r >= 2 && r < 7 && ((SMALL[c + i - 1] >> (r - 2)) & 1) ? fg : bg;
        }
        return;
    }
    for (; *s; s++, x += FONT_W * sx) {
        uint8_t c = (uint8_t)*s, r, i;
        if (c >= 'a' && c <= 'z') c -= 'a' - 'A';
        if (c < FONT_FIRST || c > FONT_LAST) c = ' ';
        for (r = 0; r < FONT_H_PX * sy; r++)
            for (i = 0; i < FONT_W * sx; i++) {
                uint8_t col = i / sx, k = r / sy;
                int on = col < 5 && k < 7 && ((font5x7[(c - FONT_FIRST) * 5 + col] >> k) & 1);
                if (x + i < LCD_PX_W && y + r < LCD_PX_H) fb[y + r][x + i] = on ? fg : bg;
            }
    }
}

/* the font-test firmware's glyphs (lcd.h, FONT_TEST) */
void lcd_glyph(uint8_t x, uint8_t y, uint8_t w, uint8_t adv, uint8_t h, uint8_t sy, const uint8_t *bits, uint16_t fg, uint16_t bg)
{
    unsigned r, c, i;
    for (r = 0; r < (unsigned)h * sy; r++)
        for (c = 0; c < adv; c++) {
            int on = c < w && (i = (r / sy) * w + c, bits[i / 8] & (0x80 >> (i % 8)));
            if (x + c < LCD_PX_W && y + r < LCD_PX_H) fb[y + r][x + c] = on ? fg : bg;
        }
}

static const char *outdir;

static void save(const char *name)
{
    char path[512];
    FILE *f;
    int x, y;
    snprintf(path, sizeof path, "%s/%s.ppm", outdir, name);
    f = fopen(path, "wb");
    if (!f) { perror(path); return; }
    fprintf(f, "P6\n%d %d\n255\n", LCD_PX_W, LCD_PX_H);
    for (y = 0; y < LCD_PX_H; y++)
        for (x = 0; x < LCD_PX_W; x++) {
            uint16_t c = fb[y][x];
            fputc(((c >> 11) & 31) * 255 / 31, f); fputc(((c >> 5) & 63) * 255 / 63, f); fputc((c & 31) * 255 / 31, f);
        }
    fclose(f);
}

/* ---- readings in the units the screens take ---- */
static uint8_t  iu(unsigned ma)  { uint8_t i = 0; while (i < 255 && cal_port_ma(i) < ma) i++; return i; }
static uint16_t vin(unsigned mv) { return (uint16_t)mv; }     /* ui_state_t vin is the voltage shown, mV (2026-12-17) */

/* ---- the main screen ---- */
static ui_state_t base(void)
{
    ui_state_t s;
    memset(&s, 0, sizeof s);
    s.volt = settings.volt; s.iset = settings.cur; s.vin = vin(5000); s.tgt = sup_target(settings.volt);
    return s;
}

static void cell(ui_state_t *s, uint8_t k, uint8_t state, unsigned mv, unsigned ma)
{
    s->state[k] = state; s->v[k] = (uint16_t)mv; s->i[k] = iu(ma);     /* ui.v is the shown mV */
}

static void draw_main(const ui_state_t *s)
{
    uint8_t i;
    ui_main_init();
    for (i = 0; i < 3 + NPORTS * 3 + 3; i++) ui_main_step(s);
}

/* The header's numbers are drawn over what was there (ui.c hdr_num: only the characters that changed, the columns of a wider old one
   cleared): each change must leave the same screen as drawing it afresh.  Wider, narrower, a digit, words and back, a new box colour;
   the timer's edit mode (2026-12-17) opened over each kind of target box, stepped, at OFF, and closed: its help panel over the cells
   and the cells back */
static int header_steps(void)
{
    static uint16_t was[LCD_PX_H][LCD_PX_W];
    static const struct { unsigned mv; uint8_t alarm, volt, cur, note; uint16_t tmin; uint8_t tshow, tedit, tval, tblank; } STEP[] = {
        { 19910, 0, VOLT_4_35, 42, 0, 0, 0, 0, 0, 0 }, { 19900, 0, VOLT_4_35, 42, 0, 0, 0, 0, 0, 0 }, { 5010, 0, VOLT_4_35, 42, 0, 0, 0, 0, 0, 0 },
        { 5010, 0, VOLT_4_35, 42, 1, 0, 0, 0, 0, 0 }, { 4990, 0, VOLT_4_35, 42, 0, 0, 0, 0, 0, 0 }, { 4990, STOP_VLIM, VOLT_4_35, 42, 0, 0, 0, 0, 0, 0 },
        { 9990, 0, VOLT_4_35, 42, 0, 0, 0, 0, 0, 0 }, { 10000, 0, VOLT_3_85, 21, 0, 0, 0, 0, 0, 0 }, { 5000, 0, VOLT_4_35, 35, 0, 0, 0, 0, 0, 0 },
        { 5000, 0, VOLT_4_35, 35, 1, 0, 0, 0, 0, 0 }, { 5000, 0, VOLT_4_35, 35, 2, 0, 0, 0, 0, 0 }, { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 0, 0, 0 },
        /* the timer: the time left or the target, its notes, a narrow ':' where the point was; the colon blinking (the last field: a
           blank as narrow, 2026-12-18) at 0:09, 12:00, 11:59 and back, and over the target once the timer is off */
        { 19910, 0, VOLT_3_85, 35, 3, 180, 1, 0, 0, 0 }, { 19910, 0, VOLT_3_85, 35, 3, 240, 1, 0, 0, 0 }, { 19910, 0, VOLT_3_85, 35, 0, 239, 1, 0, 0, 0 },
        { 19910, 0, VOLT_3_85, 35, 0, 239, 0, 0, 0, 0 }, { 19910, 0, VOLT_3_85, 35, 0, 720, 1, 0, 0, 0 }, { 19910, 0, VOLT_3_85, 35, 0, 719, 0, 0, 0, 0 },
        { 19910, 0, VOLT_4_35, 35, 0, 81, 1, 0, 0, 0 }, { 19910, 0, VOLT_4_35, 35, 0, 9, 1, 0, 0, 0 },
        { 19910, 0, VOLT_4_35, 35, 0, 9, 1, 0, 0, 1 }, { 19910, 0, VOLT_4_35, 35, 0, 8, 1, 0, 0, 0 }, { 19910, 0, VOLT_3_85, 35, 0, 720, 1, 0, 0, 1 },
        { 19910, 0, VOLT_3_85, 35, 0, 719, 1, 0, 0, 1 }, { 19910, 0, VOLT_3_85, 35, 0, 719, 1, 0, 0, 0 }, { 19910, 0, VOLT_3_85, 35, 0, 0, 0, 0, 0, 1 }, { 19910, 0, VOLT_4_35, 35, 4, 0, 0, 0, 0, 0 },
        { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 0, 0, 0 },
        /* the edit mode: opened over the red target (8:00), stepped up to 12:00, down a narrower 9:00, to 3:00 and OFF, back, closed
           on OFF (nothing: the target again); opened over the blue one and closed on a set (its note, the time left); opened while
           the note and the time left show, closed unchanged (the target); OFF over the time left, closed off (its note); with an alarm */
        { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 1, 8, 0 }, { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 1, 9, 0 }, { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 1, 12, 0 },
        { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 1, 11, 0 }, { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 1, 10, 0 }, { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 1, 9, 0 },
        { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 1, 3, 0 }, { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 1, 24, 0 }, { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 1, 3, 0 },
        { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 1, 24, 0 }, { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 0, 0, 0 },
        { 19910, 0, VOLT_3_85, 35, 0, 0, 0, 1, 8, 0 }, { 19910, 0, VOLT_3_85, 35, 3, 480, 1, 0, 0, 0 },
        { 19910, 0, VOLT_3_85, 35, 3, 479, 1, 1, 8, 0 }, { 19910, 0, VOLT_3_85, 35, 0, 479, 0, 1, 8, 0 }, { 19910, 0, VOLT_3_85, 35, 0, 479, 0, 0, 0, 0 },
        { 19910, 0, VOLT_3_85, 35, 0, 400, 1, 1, 8, 0 }, { 19910, 0, VOLT_3_85, 35, 0, 400, 1, 1, 24, 0 }, { 19910, 0, VOLT_3_85, 35, 4, 0, 0, 0, 0, 0 },
        { 4990, STOP_VLIM, VOLT_4_35, 35, 0, 0, 0, 1, 12, 0 }, { 4990, STOP_VLIM, VOLT_4_35, 35, 0, 0, 0, 1, 24, 0 }, { 5000, 0, VOLT_4_35, 35, 0, 0, 0, 0, 0, 0 },
        /* automatic storage (autost.h, 2026-12-19): its sticky note over the input voltage as the target turns blue, under an alarm
           and back, a note of a key over it, the voltage again */
        { 19910, 0, VOLT_4_35, 35, 0, 0, 0, 0, 0, 0 }, { 19910, 0, VOLT_3_85, 35, UI_NOTE_STORAGE, 0, 0, 0, 0, 0 },
        { 4990, STOP_VLIM, VOLT_3_85, 35, UI_NOTE_STORAGE, 0, 0, 0, 0, 0 }, { 19910, 0, VOLT_3_85, 35, UI_NOTE_STORAGE, 0, 0, 0, 0, 0 },
        { 19910, 0, VOLT_3_85, 35, 1, 0, 0, 0, 0, 0 }, { 19910, 0, VOLT_3_85, 35, UI_NOTE_STORAGE, 0, 0, 0, 0, 0 },
        { 19910, 0, VOLT_3_85, 35, 0, 0, 0, 0, 0, 0 }, { 5000, 0, VOLT_4_35, 35, 0, 0, 0, 0, 0, 0 } };
    ui_state_t s = base();
    unsigned k, i, bad = 0;
    s.run = 1;
    draw_main(&s);
    for (k = 0; k < sizeof STEP / sizeof STEP[0]; k++) {
        s.vin = vin(STEP[k].mv); s.alarm = STEP[k].alarm;
        s.volt = STEP[k].volt; s.tgt = sup_target(s.volt); s.iset = STEP[k].cur; s.note = STEP[k].note;
        s.tmin = STEP[k].tmin; s.tshow = STEP[k].tshow; s.tedit = STEP[k].tedit; s.tval = STEP[k].tval; s.tblank = STEP[k].tblank;
        for (i = 0; i < 3 + NPORTS * 3 + 3; i++) ui_main_step(&s);
        memcpy(was, fb, sizeof fb);
        draw_main(&s);
        if (memcmp(was, fb, sizeof fb)) { fprintf(stderr, "render_screens: header step %u drawn over the last differs from drawn afresh\n", k); bad++; }
    }
    return bad != 0;
}

/* A cell's big field drawn over what was there (ui.c big_put: only the places that changed): the voltage, " OK " of a cell at its target
   (2026-12-17), the dash of an empty port, in every order and colour, must each leave the same screen as drawn afresh.  And the timer's
   help panel (its edit mode, 2026-12-17) opened over the cells, kept while they change under it, and closed: every cell drawn again in
   full, as afresh */
static int cell_steps(void)
{
    static uint16_t was[LCD_PX_H][LCD_PX_W];
    /* (and the pack's resistance in place of the count of a DONE port at storage, 2026-12-17: from the count, between values, back) */
    static const struct { uint8_t st, down; unsigned mv; int mah; unsigned ir; } STEP[] = {
        { PS_CHARGE, 0, 4210, 300, 0 }, { PS_FULL, 0, 4340, 412, 0 }, { PS_FULL, 0, 4330, 412, 0 }, { PS_BLEED, 1, 4300, -1, 0 },
        { PS_REST, 1, 3880, -150, 0 }, { PS_FULL, 0, 3860, -150, 0 }, { PS_FULL, 0, 3860, -150, 48 }, { PS_FULL, 0, 3850, -150, 152 },
        { PS_IDLE, 0, 0, 0, 0 }, { PS_FULL, 0, 3850, 0, 0 }, { PS_FULL, 0, 3850, 0, 999 }, { PS_FULL, 0, 3850, 0, 7 },
        { PS_PROBE, 0, 3810, 0, 0 }, { PS_CHARGE, 0, 3820, 3, 0 }, { PS_FULL, 0, 3850, 69, 0 }, { PS_FAULT, 0, 2400, 0, 0 },
        { PS_FULL, 0, 4350, 0, 0 }, { PS_FULL, 0, 3850, 412, 88 }, { PS_IDLE, 0, 3110, 0, 0 }, { PS_FULL, 0, 4110, 5, 0 },
        { PS_CHARGE, 0, 1110, 0, 0 } };
    ui_state_t s = base();
    unsigned k, i, p, bad = 0;
    s.run = 1;
    draw_main(&s);
    for (k = 0; k < sizeof STEP / sizeof STEP[0]; k++) {
        s.tedit = k == 4 || k == 5 || k == 11 || k == 17 || k == 18; s.tval = (uint8_t)(k == 5 ? 24 : 8);
        for (p = 0; p < NPORTS; p++) {                   /* every port a step apart, so each sees all the changes in turn */
            unsigned j = (k + p) % (sizeof STEP / sizeof STEP[0]);
            s.state[p] = STEP[j].st; s.down[p] = STEP[j].down; s.v[p] = (uint16_t)STEP[j].mv; s.mah[p] = STEP[j].mah; s.ir[p] = (uint16_t)STEP[j].ir;
            s.fault[p] = STEP[j].st == PS_FAULT ? FR_LOW : FR_NONE;
        }
        for (i = 0; i < 3 + NPORTS * 3 + 3; i++) ui_main_step(&s);
        memcpy(was, fb, sizeof fb);
        draw_main(&s);
        if (memcmp(was, fb, sizeof fb)) { fprintf(stderr, "render_screens: cell step %u drawn over the last differs from drawn afresh\n", k); bad++; }
    }
    return bad != 0;
}

static ui_state_t idle_state(void)
{
    ui_state_t s = base();
    cell(&s, 0, PS_IDLE, 3620, 0); cell(&s, 1, PS_IDLE, 3910, 0); cell(&s, 2, PS_IDLE, 0, 0);
    cell(&s, 3, PS_IDLE, 4050, 0); cell(&s, 4, PS_IDLE, 3480, 0); cell(&s, 5, PS_IDLE, 0, 0);
    return s;
}

static ui_state_t charging_state(void)
{
    ui_state_t s = base();
    s.run = 1;
    cell(&s, 0, PS_CHARGE, 3780, 600);
    cell(&s, 1, PS_CHARGE, 4090, 300);
    cell(&s, 2, PS_IDLE, 0, 0);
    cell(&s, 3, PS_FULL, 4200, 0);
    cell(&s, 4, PS_REST, 4150, 0);
    cell(&s, 5, PS_CHARGE, 3650, 600);
    return s;
}

/* (OpenWS3's port settings screens, its menu, its diagnostics pages and its other colour themes: this build has none of them; their
   pictures in docs/screens stay for GUIDE.md, upstream's guide) */

/* ---- this custom build (README.md): 4.35 V / 3.85 V, 0.3 .. 0.6 A, the count on a DONE port, the timer ---- */
static void custom_screens(void)
{
    ui_state_t s;
    settings.volt = VOLT_4_35; settings.cur = 42;
    s = idle_state(); draw_main(&s); save("custom_main_idle");
    s = charging_state(); draw_main(&s); save("custom_main_charging");
    settings.volt = VOLT_3_85; settings.cur = 28;
    s = idle_state(); draw_main(&s); save("custom_main_storage");

    /* a storage run (3.85 V): a cell resting between bleeds (still blue), one waiting for a full cell to come down (WAIT), bleeding before and after
       its first mAh, charging and done with their counts */
    settings.cur = 42;
    s = base(); s.run = 1;
    cell(&s, 0, PS_REST, 3900, 0); s.down[0] = 1; s.mah[0] = -12;    /* the pause between bleeds: still blue */
    cell(&s, 1, PS_WAIT, 3540, 0);
    cell(&s, 2, PS_BLEED, 4340, 0);
    cell(&s, 3, PS_BLEED, 4120, 0); s.mah[3] = -35;
    cell(&s, 4, PS_CHARGE, 3700, 600); s.mah[4] = 46;
    cell(&s, 5, PS_FULL, 3850, 0); s.mah[5] = -168;
    draw_main(&s); save("custom_states");

    /* storage: the packs DONE for a minute have been measured (chg.h, 2026-12-17): each shows its internal resistance in place of its count
       (0.048, 0.152 and 0.061 ohm); one DONE pack not measured yet shows its count, one charges, one bleeds, a port empty */
    s = base(); s.run = 1;
    cell(&s, 0, PS_FULL, 3850, 0); s.mah[0] = -12; s.ir[0] = 48;
    cell(&s, 1, PS_FULL, 3850, 0); s.mah[1] = 35; s.ir[1] = 152;
    cell(&s, 2, PS_CHARGE, 3700, 600); s.mah[2] = 46;
    cell(&s, 3, PS_FULL, 3860, 0); s.mah[3] = -150;
    cell(&s, 4, PS_IDLE, 0, 0);
    cell(&s, 5, PS_FULL, 3850, 0); s.mah[5] = -168; s.ir[5] = 61;
    draw_main(&s); save("custom_storage_ir");

    ui_splash(); save("custom_splash");                              /* the splash at power-up (2026-12-17) */
    /* the watchdog loop lockout (wdl.h, 2026-12-27): the 3rd watchdog reset in a row, nothing runs until the power is cycled */
    ui_message(R_BAD, COND_WDT_TITLE, COND_WDT_LINE2, COND_WDT_BIG, COND_WDT_SMALL); save("custom_wdt_loop");
    settings.volt = VOLT_4_35; settings.cur = 42;

    /* after a 4.35 V run: every cell DONE, each showing its count (the only item there, 2026-12-17) */
    s = base();
    cell(&s, 0, PS_FULL, 4340, 0); s.mah[0] = 412;
    cell(&s, 1, PS_FULL, 4340, 0); s.mah[1] = 318;
    cell(&s, 2, PS_IDLE, 0, 0);
    cell(&s, 3, PS_FULL, 4340, 0); s.mah[3] = 168;
    cell(&s, 4, PS_FULL, 4340, 0); s.mah[4] = 233;
    cell(&s, 5, PS_FULL, 4340, 0); s.mah[5] = 430;
    s.run = 1; draw_main(&s); save("custom_done");
    /* the same after a stop (a long press on the left): every port idle and grey, each cell keeps the count of its run (white) until it
       is taken out; port 3 had none, port 5 was emptied after the stop: a dim dash */
    s = base();
    cell(&s, 0, PS_IDLE, 4330, 0); s.mah[0] = 412;
    cell(&s, 1, PS_IDLE, 4330, 0); s.mah[1] = 318;
    cell(&s, 2, PS_IDLE, 0, 0);
    cell(&s, 3, PS_IDLE, 4330, 0); s.mah[3] = 168;
    cell(&s, 4, PS_IDLE, 0, 0);
    cell(&s, 5, PS_IDLE, 3850, 0); s.mah[5] = -35;
    draw_main(&s); save("custom_stopped");

    /* the refusals and the time limits (chg.h): a cell below 2.5 V, 3 h of charging, 30 min of pre-charge, 5 h of bleeding, and an
       over-current or over-voltage fault (ERR); port 6 pre-charges a cell from 2.8 V at 0.1 A */
    s = base(); s.run = 1;
    cell(&s, 0, PS_FAULT, 1950, 0); s.fault[0] = FR_LOW;
    cell(&s, 1, PS_FAULT, 4010, 0); s.fault[1] = FR_TIME;
    cell(&s, 2, PS_FAULT, 2870, 0); s.fault[2] = FR_PRE;
    cell(&s, 3, PS_FAULT, 4120, 0); s.fault[3] = FR_BLEED;
    cell(&s, 4, PS_FAULT, 4380, 0); s.fault[4] = FR_OV;
    cell(&s, 5, PS_CHARGE, 2840, 100);
    s.blink = 1; draw_main(&s); save("custom_faults");

    /* a hold of the right button switches the sound (2026-12-17): the input box says so for 1.5 s */
    s = charging_state(); s.note = 1; draw_main(&s); save("custom_sound_off");

    /* automatic storage (autost.h, 2026-12-19): packs left DONE at 4.35 V for 24 h with nothing happening went to 3.85 V storage by
       themselves; the header says STORAGE in place of the input voltage until the next change, the target is blue.  Two packs bleed
       down, one rests between bleeds, two are done at storage (one measured), a port is empty */
    settings.volt = VOLT_3_85;
    s = base(); s.run = 1; s.vin = vin(19910); s.note = UI_NOTE_STORAGE;
    cell(&s, 0, PS_BLEED, 4180, 0); s.down[0] = 1; s.mah[0] = -112;
    cell(&s, 1, PS_FULL, 3850, 0); s.mah[1] = -171; s.ir[1] = 52;
    cell(&s, 2, PS_IDLE, 0, 0);
    cell(&s, 3, PS_BLEED, 4230, 0); s.down[3] = 1; s.mah[3] = -84;
    cell(&s, 4, PS_REST, 3910, 0); s.down[4] = 1; s.mah[4] = -150;
    cell(&s, 5, PS_FULL, 3850, 0); s.mah[5] = -168;
    draw_main(&s); save("custom_auto_storage");
    settings.volt = VOLT_4_35;

    /* the timer "ready in N hours" (2026-12-17): its edit mode at 8:00 (a hold of the left button, the hours last set; its help panel
       in place of the cells), waiting at storage, OFF picked in the edit mode while it runs, its charge phase */
    s = base(); s.run = 1; s.vin = vin(19910); s.volt = VOLT_3_85; s.tgt = sup_target(VOLT_3_85); s.tedit = 1; s.tval = 8;
    cell(&s, 0, PS_BLEED, 4310, 0); s.down[0] = 1; s.mah[0] = -18;
    cell(&s, 1, PS_FULL, 3850, 0); s.mah[1] = -142;
    cell(&s, 2, PS_IDLE, 0, 0);
    cell(&s, 3, PS_FULL, 3860, 0); s.mah[3] = -150;
    cell(&s, 4, PS_REST, 3920, 0); s.down[4] = 1; s.mah[4] = -95;
    cell(&s, 5, PS_CHARGE, 3650, 600); s.mah[5] = 40;
    draw_main(&s); save("custom_timer_set");
    s.tedit = 0; s.tmin = 462; s.tshow = 1; draw_main(&s); save("custom_timer_wait");
    s = base(); s.run = 1; s.vin = vin(19910); s.tmin = 58; s.tshow = 1;
    cell(&s, 0, PS_CHARGE, 4050, 600); s.mah[0] = 120;
    cell(&s, 1, PS_CHARGE, 3990, 600); s.mah[1] = 98;
    cell(&s, 2, PS_IDLE, 0, 0);
    cell(&s, 3, PS_FULL, 4350, 0); s.mah[3] = 265;
    cell(&s, 4, PS_CHARGE, 4210, 450); s.mah[4] = 210;
    cell(&s, 5, PS_REST, 4300, 0); s.mah[5] = 240;
    draw_main(&s); save("custom_timer_charge");

    /* the cell colours (the one palette, CLASSIC, since 2026-12-17): one port of each kind (at work, done, stopped, LIMIT, empty, bleeding) */
    s = base(); s.run = 1;
    cell(&s, 0, PS_CHARGE, 3780, 600);
    cell(&s, 1, PS_FULL, 4340, 0); s.mah[1] = 0;
    cell(&s, 2, PS_FAULT, 4010, 0); s.fault[2] = FR_TIME;
    cell(&s, 3, PS_CHARGE, 3900, 0); s.parked[3] = 1;
    cell(&s, 4, PS_IDLE, 0, 0);
    cell(&s, 5, PS_BLEED, 4120, 0); s.mah[5] = -35;
    s.blink = 1; draw_main(&s); save("custom_cells_classic");
}

int main(int argc, char **argv)
{
    ui_state_t s;
    if (argc != 2) { fprintf(stderr, "usage: %s OUTDIR\n", argv[0]); return 1; }
    outdir = argv[0 + 1];

    memset(&settings, 0xFF, sizeof settings);                       /* a unit with nothing saved: the defaults */
    cfg_validate();

    ui_splash(); save("splash");
    ui_message(R_WAIT, "INPUT LOW", "CHECK THE SUPPLY", "4.52V", 0); save("input_low");

    s = idle_state(); draw_main(&s); save("main_idle");
    s = charging_state(); draw_main(&s); save("main_charging");
    s.mah[0] = 123; s.mah[1] = 999; s.mah[3] = 35; s.mah[4] = -12; s.mah[5] = -123;
    draw_main(&s); save("main_counts");
    s = charging_state();
    s.state[1] = PS_CHARGE; s.parked[1] = 1; s.i[1] = 0;
    draw_main(&s); save("main_limit");
    s = idle_state(); s.alarm = STOP_VLIM; s.vin = vin(4300); draw_main(&s); save("main_stopped");

    custom_screens();
    {   /* the colour-test firmware's screen (colortest.h), page 1 of each group, white text; and the green one in black text */
        static const char *const N[CT_GROUPS] = { "custom_colortest_green", "custom_colortest_red", "custom_colortest_amber", "custom_colortest_grey" };
        uint8_t g;
        for (g = 0; g < CT_GROUPS; g++) { ct_draw(g, 0, 0, 0); save(N[g]); }
        ct_draw(CT_GREEN, 1, 1, 2); save("custom_colortest_green_p2_black");
    }
    {   /* the font-test firmware's screen (fonttest.h): each voltage font with line-2 font 2 (Terminus Bold 12), each line-2 font with
           voltage font 3 (the hand-drawn digits), 'V' and dot asked for (shown where they fit); and the texts of slot 1 (REPLACE) */
        char n[64], *q;
        uint8_t i, l;
        for (l = 0; l < 2; l++)
            for (i = 0; i < ft_count(l); i++) {
                ft_draw(l ? 2 : i, l ? i : 1, FT_SHOW_V | FT_SHOW_DOT, 0, 1);
                snprintf(n, sizeof n, "custom_fonttest_%s", ft_name(l, i));        /* "V4 T18B" -> custom_fonttest_v4_t18b */
                for (q = n; *q; q++) if (*q >= 'A' && *q <= 'Z') *q += 'a' - 'A'; else if (*q == ' ') *q = '_';
                save(n);
            }
        ft_draw(2, 1, FT_SHOW_V | FT_SHOW_DOT, 1, 1); save("custom_fonttest_slot1");
        ft_draw(0, 0, FT_SHOW_V | FT_SHOW_DOT, 0, 1); save("custom_fonttest_start");
    }
    return header_steps() | cell_steps();
}
