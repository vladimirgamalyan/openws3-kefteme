/* Font-test firmware: see fonttest.h.  Built only with FONT_TEST (Makefile). */
#include "fonttest.h"
#include "lcd.h"
#include "layout.h"
#include "theme.h"

typedef struct {
    const CODE char *chars;         /* the glyphs it has, in order (anything else draws as a space) */
    const CODE uint8_t *wid;        /* their widths in px */
    const CODE uint8_t *bits;       /* their bitmaps one after another (lcd.h lcd_glyph); 0: the firmware's own 5x7, drawn by lcd_text */
    uint8_t h, sy, gap, space;      /* rows, vertical stretch, blank columns after each glyph, the width of a space */
    uint8_t w4, wv;                 /* a voltage font: the widths of "4.34" and "4.34V" (its digits are all one width) */
    const CODE char *name;          /* for the header: "V3 HAND" */
} ft_font_t;

#include "fonttest_fonts.h"

#define FIT 50                      /* the widest the voltage and its dot may be: the 52 px cell less a pixel each side */
#define LX  3                       /* the line under it starts here, as on the main screen (layout.h UI_CELL_IX), up to 48 px */

/* the six cells: what each port is doing (theme.h CK_*), its voltage, and the texts of the line under it, which take turns as on the
   main screen; slot 0 is the picture of the brief, slot 1 has the REPLACE label and OVER CUR */
static const CODE uint8_t KIND[6] = { CK_WORK, CK_WORK, CK_IDLE, CK_DONE, CK_DONE, CK_ERROR };
static const CODE char *const CODE VOLT[6] = { "3.78", "4.15", "0.00", "4.34", "4.34", "1.95" };
static const CODE char *const CODE LINE[6 * FT_SLOTS] = {
    "0.60A", ">0.6A", "+35 MAH", "0.58A", ">0.6A", "+36 MAH",               /* charging: the current, the set current, the count */
    "REST", "TEST", "WAIT", "BLEED", "0.31A", ">0.6A",                       /* the other states at work */
    ">0.6A", "LIMIT", "OFF", ">0.6A", "LIMIT", "OFF",                        /* the grey cell: idle, held by a limit, switched off */
    "DONE", "+412 MAH", "OK", "CAP 96%", "85 MOHM", "DONE",                  /* done: the count and the wear estimate */
    "+412 MAH", "REPLACE", "CAP 71%", "120 MOHM", "DONE", "REPLACE",         /* the same with the REPLACE verdict */
    "LOW VOLT", "OVER CUR", "OVERVOLT", "TIMEOUT", "PRE TIME", "BLD TIME"     /* stopped by a protection */
};
static const CODE uint8_t IDLE_ROLE[3] = { R_INFO, R_WARN, R_DIM };          /* the grey cell's line: its colours on the main screen */

#ifdef FT_HOST
uint8_t ft_count(uint8_t line2) { return line2 ? FT_NL : FT_NV; }
const char *ft_name(uint8_t line2, uint8_t i) { return line2 ? FT_L[i].name : FT_V[i].name; }
#endif

/* Everything in external RAM (the direct RAM is full), few arguments and one step per statement: on the 8051 that is the short code.
   The font in use (use()); where text() draws and in what colours; the glyph find() found */
static ft_font_t XD f;
static uint8_t XD g_x, g_y, g_w, g_a;
static uint16_t XD g_fg, g_bg;
static const CODE uint8_t *XD g_bits;
/* the screen of the last ft_draw: the fonts, the texts' slot, what is shown; in the cell: the voltage's x and the dot's, the rows of
   the voltage, the dot, the line under it, and the rows that line's paint covers */
static uint8_t XD v_i, l_i, slt, shown, vx, dx, vy, dy, ly, sy0, sy1;
/* the cell at hand (cell()): its corner, background, and the colour of everything on it (0 on the grey one: the items keep theirs) */
static uint8_t XD k_x, k_y, k_kind;
static uint16_t XD k_bg, k_tx;
static char XD t[6];

static void use(const CODE ft_font_t *p)
{
    uint8_t i;
    for (i = 0; i < sizeof f; i++) ((uint8_t XD *)&f)[i] = ((const CODE uint8_t *)p)[i];
}

/* c in the font in use: g_w, g_bits its glyph (g_w 0: not in the font, blank), g_a its advance */
static void find(char c)
{
    uint8_t i;
    g_bits = f.bits; g_w = 0;
    for (i = 0; f.chars[i]; i++) {
        if (f.chars[i] == c) { g_w = f.wid[i]; break; }
        g_bits += (uint8_t)((uint8_t)(f.h * f.wid[i] + 7) >> 3);            /* a glyph: w x h bits (at most 248) */
    }
    g_a = g_w ? g_w : f.space;
    g_a += f.gap;
}

/* s at g_x, g_y in g_fg on g_bg (every pixel of each glyph's box: a redraw needs no clearing) */
static void text(const char *s) REENT                                        /* reentrant: its temporaries on the stack */
{
    if (!f.bits) { lcd_text(g_x, g_y, s, 1, f.sy, g_fg, g_bg); return; }
    for (; *s; s++) {
        find(*s);
        lcd_glyph(g_x, g_y, g_w, g_a, f.h, f.sy, g_bits, g_fg, g_bg);
        g_x += g_a;
    }
}

static void cell(uint8_t k)
{
    k_kind = KIND[k];
    k_x = (uint8_t)(UI_BOX_X0 + (k % 3) * UI_BOX_PITCH);
    k_y = k < 3 ? UI_CELL_Y0 : UI_CELL_Y0 + UI_CELL_PITCH_Y;
    k_bg = th(th_cell_bg(k_kind));
    k_tx = k_kind ? th(th_cell_tx(k_kind)) : 0;
}

/* the line under the voltage of cell k: the whole line painted first (the REPLACE label: white on a red strip, as on the main screen) */
static void line2(uint8_t k)
{
    const char *s = LINE[k * FT_SLOTS + slt];
    cell(k);
    g_bg = k_bg; g_fg = k_tx;
    g_x = (uint8_t)(k_x + LX); g_y = (uint8_t)(k_y + ly);
    if (!k_kind) g_fg = th(IDLE_ROLE[slt % 3]);
    if (s[0] == 'R' && s[2] == 'P') {                                        /* REPLACE */
        g_bg = th(R_BAD); g_fg = th(R_TEXT);
        lcd_fill(g_x, (uint8_t)(k_y + sy0), 48, (uint8_t)(sy1 - sy0), g_bg);
    } else
        lcd_fill((uint8_t)(k_x + 1), (uint8_t)(k_y + sy0), 50, (uint8_t)(sy1 - sy0), g_bg);
    use(&FT_L[l_i]);
    text(s);
}

/* the dot of cell k, if shown: in the text colour on a coloured cell (on the grey one its idle colour, the grey itself); an error's
   blinks */
static void dot(uint8_t k, uint8_t blink)
{
    uint16_t c;
    if (!(shown & FT_SHOW_DOT)) return;
    cell(k);
    c = k_tx;
    if (!k_kind) c = th(R_DOT0);
    if (k_kind == CK_ERROR && !blink) c = k_bg;
    lcd_fill((uint8_t)(k_x + dx), (uint8_t)(k_y + dy), UI_DOT_S, UI_DOT_S, c);
}

static void head(uint8_t b, const char *s)
{
    uint8_t x = (uint8_t)(UI_BOX_X0 + b * UI_BOX_PITCH);
    lcd_fill(x, UI_HDR_Y, UI_BOX_W, UI_HDR_H, UI_C_BOX);
    lcd_text((uint8_t)(x + 2), UI_HDR_Y + UI_HDR_TY, s, 1, 2, UI_C_TEXT, UI_C_BOX);
}

/* '+' shown, '-' switched off, '!' asked for but it does not fit */
static char mark(uint8_t want, uint8_t bit) { return !(want & bit) ? '-' : (shown & bit) ? '+' : '!'; }

void ft_draw(uint8_t vi, uint8_t li, uint8_t want, uint8_t slot, uint8_t blink)
{
    static uint8_t XD k, w, d;
    v_i = vi; l_i = li; slt = slot;
    k = (uint8_t)(vi * FT_NL + li);
    vy = VY[k]; ly = LY[k]; sy1 = S1[k]; sy0 = (uint8_t)(ly - 1);
    dy = (uint8_t)(vy + DY[vi]);

    /* across: the voltage and its dot centred together, 5 px apart (as now), 3 if that is what fits; what does not fit goes, the 'V'
       first */
    use(&FT_V[vi]);
    shown = want;
    w = f.w4;
    if (shown & FT_SHOW_V) {
        d = f.wv;
        if (shown & FT_SHOW_DOT) d += 3 + UI_DOT_S;
        if (d <= FIT) w = f.wv; else shown &= (uint8_t)~FT_SHOW_V;
    }
    d = 0;
    if (shown & FT_SHOW_DOT) {
        d = w + 3 + UI_DOT_S <= FIT ? 3 : 0;
        if (w + 5 + UI_DOT_S <= FIT) d = 5;
        if (!d) shown &= (uint8_t)~FT_SHOW_DOT;
    }
    k = w;
    if (d) k += d + UI_DOT_S;
    vx = (uint8_t)((UI_BOX_W - k) >> 1);
    dx = (uint8_t)(vx + w + d);

    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, UI_C_BG);
    head(0, FT_V[vi].name);
    head(1, FT_L[li].name);
    t[0] = 'V'; t[1] = mark(want, FT_SHOW_V); t[2] = ' '; t[3] = 'D'; t[4] = mark(want, FT_SHOW_DOT); t[5] = 0;
    head(2, t);
    for (k = 0; k < 6; k++) {
        cell(k);
        lcd_fill(k_x, k_y, UI_BOX_W, UI_CELL_H, k_bg);
        for (w = 0; w < 4; w++) t[w] = VOLT[k][w];
        t[4] = shown & FT_SHOW_V ? 'V' : 0;
        use(&FT_V[vi]);
        g_x = (uint8_t)(k_x + vx); g_y = (uint8_t)(k_y + vy); g_bg = k_bg; g_fg = k_tx;
        if (!k_kind) g_fg = th(R_VOLT);
        text(t);
        dot(k, blink);
        line2(k);
    }
}

#ifndef FT_HOST
#include "hal.h"
#include "input.h"
#include "buzz.h"
#include "usb.h"
#include "ui.h"
#include "tele.h"

#define SLOT_MS  2000               /* the line under the voltage: the next text */
#define BLINK_MS 500                /* the error cell's dot */

static uint8_t XD cmd[USB_CMD];
static uint16_t XD t_tele;

/* the USB side, as in the colour test: telemetry as during the logo (not charging), so the installer page can put the normal
   firmware back with its usual button; of the commands only "restart into the loader" (USB.md) does anything */
static uint8_t poll(void)
{
    hal_wdt_clear();                             /* this loop never returns to app_pass: the watchdog is cleared here (hal.h) */
    if (usb_cmd_get(cmd)) {
        if (cmd[0] == CMD_ISP) hal_reboot_isp();
        tele_cmd(cmd[2], cmd[0] == CMD_PING ? 0 : 1);
    }
    if ((uint16_t)((uint16_t)hal_ms() - t_tele) >= 100) { t_tele = (uint16_t)hal_ms(); tele_pass(PH_SPLASH); }
    return input_get();
}

/* outputs off (the app has not started any), a note that charging is off, then the screen, for ever */
void fonttest_run(void)
{
    static uint8_t XD vi, li, want, slot, blink, e, k;
    static uint16_t XD now, t_slot, t_blink;                                /* ms, the low 16 bits are enough */
    hal_all_off();
    input_reset(); input_style(IS_MAIN);
    ui_message(R_WARN, "FONT TEST", "CHARGING IS OFF", "ANY KEY", "B1 B2 FONT  BOTH LINE 2");
    while (poll() == EV_NONE) ;
    want = FT_SHOW_V | FT_SHOW_DOT; blink = 1;
    ft_draw(0, 0, want, 0, 1);
    t_slot = t_blink = (uint16_t)hal_ms();
    for (;;) {
        e = poll();
        now = (uint16_t)hal_ms();
        if ((uint16_t)(now - t_slot) >= SLOT_MS) {                           /* the next texts under the voltages */
            t_slot = now;
            if (++slot >= FT_SLOTS) slot = 0;
            slt = slot;
            hal_all_off();
            for (k = 0; k < 6; k++) line2(k);
        }
        if ((uint16_t)(now - t_blink) >= BLINK_MS) {
            t_blink = now;
            blink ^= 1;
            dot(5, blink);
        }
        if (e == EV_NONE) continue;
        switch (e) {
        case EV_B1: vi = vi ? vi - 1 : FT_NV - 1; break;                      /* previous voltage font */
        case EV_B2: if (++vi >= FT_NV) vi = 0; break;                         /* next voltage font */
        case EV_OK: if (++li >= FT_NL) li = 0; break;                         /* both: next line-2 font */
        case EV_B1_LONG: want ^= FT_SHOW_V; break;                            /* hold left: the 'V' */
        case EV_B2_LONG: want ^= FT_SHOW_DOT; break;                          /* hold right: the dot */
        case EV_BACK: vi = li = slot = 0; want = FT_SHOW_V | FT_SHOW_DOT; break;   /* hold both: back to the start */
        default: break;
        }
        hal_all_off();
        buzz_play(PAT_KEY);
        ft_draw(vi, li, want, slot, blink);
    }
}
#endif
