/* Renders what the charger's screen shows, for the user guide: the firmware's own screen code (ui.c, menu.c, dbgscr.c)
 * runs on the PC against a pretend panel, and each screen is written as a PPM file.  tools/render_screens.py turns them into PNGs.
 *   build/render_screens OUTDIR */
#include <stdio.h>
#include <string.h>
#include "ui.h"
#include "lcd.h"
#include "font.h"
#include "theme.h"
#include "menu.h"
#include "input.h"
#include "dbgscr.h"
#include "cfg.h"
#include "cal.h"
#include "sup.h"
#include "limits.h"
#include "layout.h"
#include "health.h"
#include "colortest.h"
#include "fonttest.h"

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
   cleared): each change must leave the same screen as drawing it afresh.  Wider, narrower, a digit, words and back, a new box colour */
static int header_steps(void)
{
    static uint16_t was[LCD_PX_H][LCD_PX_W];
    static const struct { unsigned mv; uint8_t usb_off, alarm, volt, cur, note; uint16_t tmin; uint8_t tshow; } STEP[] = {
        { 19910, 0, 0, VOLT_4_35, 42, 0, 0, 0 }, { 19900, 0, 0, VOLT_4_35, 42, 0, 0, 0 }, { 5010, 0, 0, VOLT_4_35, 42, 0, 0, 0 },
        { 5010, 1, 0, VOLT_4_35, 42, 0, 0, 0 }, { 4990, 0, 0, VOLT_4_35, 42, 0, 0, 0 }, { 4990, 0, STOP_VLIM, VOLT_4_35, 42, 0, 0, 0 },
        { 9990, 0, 0, VOLT_4_35, 42, 0, 0, 0 }, { 10000, 0, 0, VOLT_3_85, 21, 0, 0, 0 }, { 5000, 0, 0, VOLT_4_35, 35, 0, 0, 0 },
        { 5000, 0, 0, VOLT_4_35, 35, 1, 0, 0 }, { 5000, 0, 0, VOLT_4_35, 35, 2, 0, 0 }, { 19910, 0, 0, VOLT_4_35, 35, 0, 0, 0 },
        /* the timer: the time left in turns with the target, its notes, a narrow ':' where the point was */
        { 19910, 0, 0, VOLT_3_85, 35, 3, 180, 1 }, { 19910, 0, 0, VOLT_3_85, 35, 3, 240, 1 }, { 19910, 0, 0, VOLT_3_85, 35, 0, 239, 1 },
        { 19910, 0, 0, VOLT_3_85, 35, 0, 239, 0 }, { 19910, 0, 0, VOLT_3_85, 35, 0, 720, 1 }, { 19910, 0, 0, VOLT_3_85, 35, 0, 719, 0 },
        { 19910, 0, 0, VOLT_4_35, 35, 0, 81, 1 }, { 19910, 0, 0, VOLT_4_35, 35, 0, 9, 1 }, { 19910, 0, 0, VOLT_4_35, 35, 4, 0, 0 },
        { 19910, 0, 0, VOLT_4_35, 35, 0, 0, 0 } };
    ui_state_t s = base();
    unsigned k, i, bad = 0;
    s.run = 1;
    draw_main(&s);
    for (k = 0; k < sizeof STEP / sizeof STEP[0]; k++) {
        s.vin = vin(STEP[k].mv); s.usb_off = STEP[k].usb_off; s.tphase = 1; s.alarm = STEP[k].alarm;
        s.volt = STEP[k].volt; s.tgt = sup_target(s.volt); s.iset = STEP[k].cur; s.note = STEP[k].note;
        s.tmin = STEP[k].tmin; s.tshow = STEP[k].tshow;
        for (i = 0; i < 3 + NPORTS * 3 + 3; i++) ui_main_step(&s);
        memcpy(was, fb, sizeof fb);
        draw_main(&s);
        if (memcmp(was, fb, sizeof fb)) { fprintf(stderr, "render_screens: header step %u drawn over the last differs from drawn afresh\n", k); bad++; }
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

static void themed(const char *name, uint8_t theme)
{
    ui_state_t s = charging_state();
    char n[64];
    th_set(theme);
    draw_main(&s);
    snprintf(n, sizeof n, "main_%s", name);
    save(n);
    th_set(TH_CLASSIC);
}

/* ---- the text screens ---- */
static void draw_menu(void)
{
    uint8_t r;
    ui_text_enter();
    for (r = 0; r < MENU_ROWS; r++) {
        const char *t = menu_text(r);
        ui_text_row(r, t, t[0] == '>' ? th(R_GOOD) : t[0] == '*' ? th(R_WARN) : r == 0 ? th(R_INFO) : r == MENU_ROWS - 1 ? th(R_DIM) : th(R_TEXT));
    }
}

static void keys(int n, uint8_t ev) { while (n--) menu_event(ev); }

static void menu_screens(void)
{
    menu_open(0);
    draw_menu(); save("menu_categories");
    keys(1, EV_OK);                                                  /* CHARGING */
    draw_menu(); save("menu_charging");
    keys(1, EV_BACK); keys(1, EV_B2); keys(1, EV_OK);                /* LIMITS */
    draw_menu(); save("menu_limits");
    keys(1, EV_B2); keys(1, EV_OK);                                  /* editing MIN IN VOLTS */
    draw_menu(); save("menu_edit");
    keys(1, EV_BACK); keys(1, EV_BACK); keys(1, EV_B2); keys(1, EV_OK);   /* PREFERENCES */
    draw_menu(); save("menu_preferences");

    menu_open(1);                                                    /* a cell in: DISABLE USB POWER is locked (voltage and current are not, 2026-12-17) */
    keys(2, EV_B2); keys(1, EV_OK); keys(2, EV_B2); keys(1, EV_OK);
    draw_menu(); save("menu_locked");
}

static void diag_screen(void)
{
    uint8_t r;
    memset(&dbg_view, 0, sizeof dbg_view);
    lim_cfg.ilim = 0; lim_cfg.vmin = settings.vmin; lim_cfg.vcut = 0; lim_cfg.mode = settings.lmode;
    lim_out.est_ma = 1230; lim_out.budget = 52; lim_out.bcnt = iu(1500);
    dbg_view.held[0] = 0; dbg_view.held[1] = 1; dbg_view.held[2] = 2; dbg_view.stop = STOP_NONE;
    ui_text_enter();
    for (r = 0; r < DBG_ROWS; r++) ui_text_row(r, dbg_text(6, r), r == 0 ? th(R_INFO) : th(R_TEXT));
    save("diag_limits");
}

/* (OpenWS3's port settings screens: this build has no port settings) */

/* ---- this custom build (README.md): 4.35 V / 3.85 V, 0.3 .. 0.6 A, the count and the wear estimate on a DONE port, the
   NOMINAL MAH item ---- */
static void custom_screens(void)
{
    ui_state_t s;
    uint8_t k;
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

    ui_splash(); save("custom_splash");                              /* the splash at power-up (2026-12-17) */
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

    /* the timer "ready in N hours" (2026-12-17): just set (8 h, the note), waiting at storage, its charge phase */
    s = base(); s.run = 1; s.vin = vin(19910); s.volt = VOLT_3_85; s.tgt = sup_target(VOLT_3_85); s.note = 3; s.tmin = 480; s.tshow = 1;
    cell(&s, 0, PS_BLEED, 4310, 0); s.down[0] = 1; s.mah[0] = -18;
    cell(&s, 1, PS_FULL, 3850, 0); s.mah[1] = -142;
    cell(&s, 2, PS_IDLE, 0, 0);
    cell(&s, 3, PS_FULL, 3860, 0); s.mah[3] = -150;
    cell(&s, 4, PS_REST, 3920, 0); s.down[4] = 1; s.mah[4] = -95;
    cell(&s, 5, PS_CHARGE, 3650, 600); s.mah[5] = 40;
    draw_main(&s); save("custom_timer_set");
    s.note = 0; s.tmin = 462; draw_main(&s); save("custom_timer_wait");
    s = base(); s.run = 1; s.vin = vin(19910); s.tmin = 58; s.tshow = 1;
    cell(&s, 0, PS_CHARGE, 4050, 600); s.mah[0] = 120;
    cell(&s, 1, PS_CHARGE, 3990, 600); s.mah[1] = 98;
    cell(&s, 2, PS_IDLE, 0, 0);
    cell(&s, 3, PS_FULL, 4350, 0); s.mah[3] = 265;
    cell(&s, 4, PS_CHARGE, 4210, 450); s.mah[4] = 210;
    cell(&s, 5, PS_REST, 4300, 0); s.mah[5] = 240;
    draw_main(&s); save("custom_timer_charge");

    /* the cell colours in the other themes: one port of each kind (at work, done, stopped, LIMIT, empty, bleeding) */
    {
        static const struct { uint8_t th; const char *name; } TH[] = { { TH_CALM, "custom_cells_calm" }, { TH_AMBER, "custom_cells_amber" },
                                                                     { TH_CONTRAST, "custom_cells_contrast" }, { TH_CLASSIC, "custom_cells_classic" } };
        for (k = 0; k < 4; k++) {
            th_set(TH[k].th);
            s = base(); s.run = 1;
            cell(&s, 0, PS_CHARGE, 3780, 600);
            cell(&s, 1, PS_FULL, 4340, 0); s.mah[1] = 0;
            cell(&s, 2, PS_FAULT, 4010, 0); s.fault[2] = FR_TIME;
            cell(&s, 3, PS_CHARGE, 3900, 0); s.parked[3] = 1;
            cell(&s, 4, PS_IDLE, 0, 0);
            cell(&s, 5, PS_BLEED, 4120, 0); s.mah[5] = -35;
            s.blink = 1; draw_main(&s); save(TH[k].name);
        }
        th_set(TH_CLASSIC);
    }

    menu_open(0);
    keys(1, EV_OK);                                                  /* CHARGING: VOLTAGE, CURRENT */
    draw_menu(); save("custom_menu_charging");
    keys(1, EV_OK);                                                  /* editing VOLTAGE: two values */
    keys(1, EV_B2);
    draw_menu(); save("custom_menu_volt_edit");
    keys(1, EV_BACK);
}

int main(int argc, char **argv)
{
    ui_state_t s;
    if (argc != 2) { fprintf(stderr, "usage: %s OUTDIR\n", argv[0]); return 1; }
    outdir = argv[0 + 1];

    memset(&settings, 0xFF, sizeof settings);                       /* a unit with nothing saved: the defaults */
    cfg_validate();
    th_set(settings.theme);

    ui_splash(); save("splash");
    ui_message(R_WAIT, "INPUT LOW", "CHECK THE SUPPLY", "4.52V", 0); save("input_low");
    th_set(settings.theme);

    s = idle_state(); draw_main(&s); save("main_idle");
    s = charging_state(); draw_main(&s); save("main_charging");
    s.mah[0] = 123; s.mah[1] = 999; s.mah[3] = 35; s.mah[4] = -12; s.mah[5] = -123;
    draw_main(&s); save("main_counts");
    s = charging_state();
    s.state[1] = PS_CHARGE; s.parked[1] = 1; s.i[1] = 0;
    draw_main(&s); save("main_limit");
    s = idle_state(); s.alarm = STOP_VLIM; s.vin = vin(4300); draw_main(&s); save("main_stopped");

    menu_screens();
    diag_screen();

    themed("calm", TH_CALM); themed("amber", TH_AMBER); themed("contrast", TH_CONTRAST);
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
    th_set(settings.theme);
    return header_steps();
}
