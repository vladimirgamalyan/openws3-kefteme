#include "ui.h"
#include "layout.h"
#include "theme.h"
#include "lcd.h"
#include "cal.h"
#include "fmt.h"
#include "chg.h"
#include "health.h"
#include "sup.h"
#include "version_build.h"

#define NELEM (3 + NPORTS * 3)           /* 3 header boxes, then per port: voltage, status text, dot */
#define NBOX  (3 + NPORTS)               /* the 3 header boxes, then the port cells */

/* What the screen shows, so that only changes are drawn.  An element is its text and colour (a dot or frame has no text: it is
 * its colour and a mark that it is drawn); a box is its colour.  Repainting a box wipes its elements, which box_draw() marks as
 * not drawn.  Marking an element not drawn (shown[e][0] = 0) is how anything is made to repaint. */
static char    XD shown[NELEM][UI_CELL_COLS + 1];
static uint16_t XD shown_fg[NELEM];
static uint16_t XD box_bg[NBOX];
static uint8_t XD next_el;

static uint8_t box_x(uint8_t i)  { return UI_BOX_X0 + i * UI_BOX_PITCH; }
static uint8_t cell_y(uint8_t p) { return UI_CELL_Y0 + (p / 3) * UI_CELL_PITCH_Y; }

static uint8_t slen(const char *s) { uint8_t n = 0; while (s[n]) n++; return n; }
static void scopy(char XD *d, const char *s) { while ((*d++ = *s++) != 0) ; }

/* Only the characters that changed are drawn: at the bus rate a whole row takes ~13 ms, a 1x2 glyph ~1 ms.  diff() finds the span
 * [d_first, d_last) of `s` (n characters) that differs from `was`, what the screen shows; 0 = nothing changed. */
static uint8_t XD d_first, d_last;
static uint8_t diff(const char XD *was, const char *s, uint8_t n)
{
    d_first = 0;
    while (d_first < n && was[d_first] == s[d_first]) d_first++;
    if (d_first == n && was[n] == 0) return 0;
    d_last = n;
    if (slen(was) == n) while (d_last > d_first && was[d_last - 1] == s[d_last - 1]) d_last--;
    return 1;
}

/* draw that span of `s`, whose first character sits at x */
#define SPAN_MAX 26                      /* characters: a whole row of the panel, 26 x 6 px (the most any text here can be) */
static void draw_span(uint8_t x, uint8_t y, uint8_t sx, uint8_t sy, const char *s, uint16_t fg, uint16_t bg)
{
    static char XD part[SPAN_MAX + 1];
    uint8_t i;
    for (i = d_first; i < d_last; i++) part[i - d_first] = s[i];
    part[d_last - d_first] = 0;
    lcd_text((uint8_t)(x + d_first * 6 * sx), y, part, sx, sy, fg, bg);
}

/* centre `text` on the 160 px wide screen at scale sx,sy */
static void centered(uint8_t y, const char *text, uint8_t sx, uint8_t sy, uint16_t fg, uint16_t bg)
{
    uint8_t w = (uint8_t)(slen(text) * 6 * sx);
    lcd_text(w >= LCD_PX_W ? 0 : (uint8_t)((LCD_PX_W - w) / 2), y, text, sx, sy, fg, bg);
}


void ui_splash(void)
{
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_BG));
    lcd_fill(0, 8, LCD_PX_W, 3, th(R_BAD));
    lcd_fill(0, 58, LCD_PX_W, 3, th(R_BAD));
    /* the build's name, OpenWS3-KEFTEME, in two lines, and the build number (the number tells the builds apart) */
    centered(15, "OPENWS3", 3, 3, th(R_TEXT), th(R_BG));
    centered(40, "KEFTEME", 2, 2, th(R_TEXT), th(R_BG));
    centered(67, "BUILD " FW_BUILD_STR, 1, 1, th(R_DIM), th(R_BG));
}

static char XD mbig[8];                              /* the big line of the message on the screen, and its colour */
static uint16_t XD mbig_fg;

void ui_message(uint8_t role, const char *title, const char *line2, const char *big, const char *small)
{
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_BG));
    centered(6, title, 1, 2, th(role), th(R_BG));
    centered(28, line2, 1, 1, th(R_TEXT), th(R_BG));
    if (big) { centered(42, big, 2, 2, th(R_WARN), th(R_BG)); scopy(mbig, big); mbig_fg = th(R_WARN); } else mbig[0] = 0;
    if (small) centered(60, small, 1, 1, th(R_DIM), th(R_BG));
}

/* The one rule for text: draw `s` (at most `max` characters) at x,y in fg on bg, only the characters that differ from `was`, the text
 * the screen shows in the colour *was_fg; a new colour redraws it all.  Then `was` holds `s`. */
static uint8_t show(char XD *was, uint16_t XD *was_fg, uint8_t max, uint8_t x, uint8_t y, uint8_t sx, uint8_t sy, uint16_t fg, uint16_t bg, const char *s)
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

static uint8_t put(uint8_t e, uint8_t x, uint8_t y, uint8_t sy, uint16_t fg, uint16_t bg, const char *s)
{
    return show(shown[e], &shown_fg[e], UI_CELL_COLS, x, y, 1, sy, fg, bg, s);
}

/* The big line is drawn again in place, only the characters that changed: clearing it first would flash it. */
void ui_message_big(const char *big)
{
    uint8_t n = slen(big);
    if (n != slen(mbig)) { lcd_fill(0, 42, LCD_PX_W, 16, th(R_BG)); mbig[0] = 0; }     /* another length: all of it */
    show(mbig, &mbig_fg, 7, (uint8_t)((LCD_PX_W - n * 12) / 2), 42, 2, 2, th(R_WARN), th(R_BG), big);
}

/* The numbers of the header (2026-12-17, the user's choice from mock-ups, variant V: the 5x7 font stretched 1x2 read too narrow):
 * 8x12, the point 2x12, each followed by a blank column, centred in the box; bitmaps as lcd.h lcd_glyph takes them, '0'..'9', 'A',
 * 'V', then '.' and ':'.  The glyphs are those of Terminus Font Bold 18 (ter-u18b) (c) Dimitar Toshkov Zhekov, SIL Open Font License 1.1:
 * LICENSE-terminus-font.  Words (an alarm, USB OFF) stay in the 5x7 font. */
#define HB_W    8
#define HB_PW   2                    /* the point */
#define HB_H    12
#define HB_Y    ((UI_HDR_H - HB_H) / 2)
#define HB_NARROW(c) ((c) == '.' || (c) == ':' || (c) == ';')
static const CODE uint8_t HB[12 * HB_H + 9] = {
    0x7E, 0xC3, 0xC3, 0xC7, 0xCF, 0xDB, 0xF3, 0xE3, 0xC3, 0xC3, 0xC3, 0x7E,  /* '0' */
    0x18, 0x38, 0x78, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x18, 0x7E,  /* '1' */
    0x7E, 0xC3, 0xC3, 0xC3, 0x03, 0x06, 0x0C, 0x18, 0x30, 0x60, 0xC0, 0xFF,  /* '2' */
    0x7E, 0xC3, 0xC3, 0x03, 0x03, 0x3E, 0x03, 0x03, 0x03, 0xC3, 0xC3, 0x7E,  /* '3' */
    0x03, 0x07, 0x0F, 0x1B, 0x33, 0x63, 0xC3, 0xC3, 0xFF, 0x03, 0x03, 0x03,  /* '4' */
    0xFF, 0xC0, 0xC0, 0xC0, 0xC0, 0xFE, 0x03, 0x03, 0x03, 0xC3, 0xC3, 0x7E,  /* '5' */
    0x3E, 0x60, 0xC0, 0xC0, 0xC0, 0xFE, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3, 0x7E,  /* '6' */
    0xFF, 0xC3, 0xC3, 0x03, 0x06, 0x06, 0x0C, 0x0C, 0x18, 0x18, 0x18, 0x18,  /* '7' */
    0x7E, 0xC3, 0xC3, 0xC3, 0xC3, 0x7E, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3, 0x7E,  /* '8' */
    0x7E, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3, 0x7F, 0x03, 0x03, 0x03, 0x06, 0x7C,  /* '9' */
    0x7E, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3, 0xFF, 0xC3, 0xC3, 0xC3, 0xC3, 0xC3,  /* 'A' */
    0xC3, 0xC3, 0xC3, 0xC3, 0x66, 0x66, 0x66, 0x66, 0x3C, 0x3C, 0x18, 0x18,  /* 'V' */
    0x00, 0x00, 0x0F,                                                             /* '.' 2 x 12 */
    0x03, 0xC0, 0x3C,                                                             /* ':' 2 x 12 (the timer, 2026-12-17) */
    0x00, 0x00, 0x00                                                              /* ';' 2 x 12: the colon blank (it blinks, 2026-12-18) */
};
enum { HM_BLANK = 0, HM_NUM, HM_WORDS };
static uint8_t XD hb_mode[3];                        /* what header box b shows (HM_*): a number in HB, or words in the 5x7 font */
static uint8_t XD hb_l[3], hb_r[3];                  /* the columns [l, r) its number covers (glyphs and the blank columns after them) */

/* box b (a header box, or port b - 3) painted in bg, its elements marked as wiped */
static void box_draw(uint8_t b, uint16_t bg)
{
    uint8_t p, x, y, k;
    box_bg[b] = bg;
    if (b < 3) {
        lcd_fill(box_x(b), UI_HDR_Y, UI_BOX_W, UI_HDR_H, bg);
        shown[b][0] = 0;
        hb_mode[b] = HM_BLANK; hb_l[b] = hb_r[b] = 0;
        return;
    }
    p = b - 3; x = box_x(p % 3); y = cell_y(p);
    lcd_fill(x, y, UI_BOX_W, UI_CELL_H, bg);                 /* (no port-number badge in this build: layout.h) */
    for (k = 0; k < 3; k++) shown[3 + p * 3 + k][0] = 0;
}

static void box(uint8_t b, uint16_t bg) { if (box_bg[b] != bg) box_draw(b, bg); }

/* The timer's help panel (2026-12-17, the owner's design): while its edit mode is open (ui_state_t tedit) it takes the place of the six
 * cells, a half for each button under the screen, what a tap and what a hold of it does:
 *     | TAP   -1 H | TAP   +1 H |
 *     | HOLD   OFF | HOLD   SET |
 * four boxes on the cells' rows, the halves 2 px apart (the screen's middle), the word small and dim, the action big and white.  It is
 * drawn a box per pass (the cells' elements' turns), once; when the mode closes the gaps of the cells are painted back and every cell
 * box is marked as of no colour (BOX_NONE), so each is painted again in full, with all its elements. */
#define PAN_W    78                                  /* a box: 1..78 and 81..158, the cells' rows */
#define PAN_X1   81
#define BOX_NONE 0x0001                              /* box_bg of a box painted over: no colour of the palette (layout.h) */
static uint8_t XD pan;                               /* how many of the panel's boxes are on the screen (0 = the cells) */
static const CODE char *const PAN_WORD[4] = { "TAP", "TAP", "HOLD", "HOLD" };
static const CODE char *const PAN_ACT[4] = { "-1 H", "+1 H", "OFF", "SET" };

static void panel_box(uint8_t k)                     /* k: 0 left tap, 1 right tap, 2 left hold, 3 right hold */
{
    uint8_t x = k & 1 ? PAN_X1 : UI_BOX_X0, y = k & 2 ? UI_CELL_Y0 + UI_CELL_PITCH_Y : UI_CELL_Y0;
    if (!k) lcd_fill(UI_BOX_X0 + PAN_W, UI_CELL_Y0, PAN_X1 - UI_BOX_X0 - PAN_W, UI_CELL_PITCH_Y + UI_CELL_H, th(R_BG));     /* the divider */
    lcd_fill(x, y, PAN_W, UI_CELL_H, th(R_BOX));
    lcd_text((uint8_t)(x + 4), (uint8_t)(y + (UI_CELL_H - 7) / 2), PAN_WORD[k], 1, 1, th(R_DIM), th(R_BOX));
    lcd_text((uint8_t)(x + PAN_W - 2 - slen(PAN_ACT[k]) * 12), (uint8_t)(y + (UI_CELL_H - 14) / 2), PAN_ACT[k], 2, 2, th(R_TEXT), th(R_BOX));
}

static void panel_off(void)                          /* the cells again, all of them */
{
    uint8_t b;
    pan = 0;
    for (b = 1; b < 3; b++) lcd_fill((uint8_t)(box_x(b) - 1), UI_CELL_Y0, 1, UI_CELL_PITCH_Y + UI_CELL_H, th(R_BG));
    for (b = 3; b < NBOX; b++) box_bg[b] = BOX_NONE;
}

void ui_main_init(void)
{
    uint8_t b;
    lcd_fill(0, 0, LCD_PX_W, LCD_PX_H, th(R_BG));
    for (b = 0; b < NBOX; b++) box_draw(b, th(R_BOX));
    next_el = 0; pan = 0;
}

/* pad with spaces to n characters, so a shorter text overwrites the previous one */
static void pad(char XD *t, uint8_t n) { uint8_t i = slen(t); while (i < n) t[i++] = ' '; t[i] = 0; }

/* append " " and a unit after the number in t */
static void unit_text(char XD *t, const char *u) { uint8_t n = slen(t); t[n] = ' '; scopy(t + n + 1, u); }

/* a count in mAh (three digits at most, chg.h) with its sign: "+35 MAH", "-123 MAH" (8 characters at most).  A zero takes the sign
   zero ('+' charging, '-' bleeding; 0: none, "0 MAH") */
static void count_text(char XD *t, int16_t mah, char zero)
{
    uint8_t n = 0;
    if (mah || zero) t[n++] = mah < 0 ? '-' : mah ? '+' : zero;
    fmt_u(t + n, mah < 0 ? (uint16_t)-mah : (uint16_t)mah);
    unit_text(t, "MAH");
}

static uint16_t status_color(uint8_t state)
{
    switch (state) {
    case PS_CHARGE: return th(R_VOLT);
    case PS_FULL:   return th(R_GOOD);         /* on its green cell the cell's text colour replaces it */
    case PS_FAULT:  return th(R_BAD);
    case PS_BLEED:  return th(R_INFO);
    case PS_WAIT:   return th(R_WAIT);
    default:        return th(R_WARN);
    }
}

/* Drawing a number in header box h_e: the text h_t, fg h_fg on h_bg.  In place, only the characters that changed while the length and
   the point stay where they were; otherwise all of it, centred, and the columns the old one covered beyond it cleared (no fill under
   the text: it would flash).  The data goes through these statics, not parameters or locals: direct RAM is full, and a reentrant
   function's own variables cost much code on the 8051 */
static uint8_t XD h_e, h_i, h_n, h_x, h_all, h_adv;
static char XD h_c;
static uint16_t XD h_fg, h_bg;
static char XD *XD h_t;
static char XD *XD h_was;
static const CODE uint8_t *XD h_g;

static uint8_t hb_num(void)                          /* h_t is a number for HB: digits, the point, the colon (';' blank), A, V */
{
    for (h_i = 0; (h_c = h_t[h_i]) != 0; h_i++) if (!((h_c >= '0' && h_c <= ';') || h_c == '.' || h_c == 'A' || h_c == 'V')) return 0;
    return 1;
}

static void hdr_num(void)
{
    h_was = shown[h_e];
    if (hb_mode[h_e] == HM_WORDS) box_draw(h_e, h_bg);      /* the words' rows are not the number's */
    h_n = slen(h_t);
    h_all = (uint8_t)(shown_fg[h_e] != h_fg || slen(h_was) != h_n);
    for (h_x = h_i = 0; h_i < h_n; h_i++) {
        h_c = h_t[h_i];
        if (HB_NARROW(h_was[h_i]) != HB_NARROW(h_c)) h_all = 1;     /* a narrow one moved */
        h_x += HB_NARROW(h_c) ? HB_PW + 1 : HB_W + 1;
    }
    shown_fg[h_e] = h_fg;
    h_x = (uint8_t)(box_x(h_e) + (UI_BOX_W + 1 - h_x) / 2);              /* the last blank column does not count */
    if (h_all) {
        if (hb_l[h_e] && hb_l[h_e] < h_x) lcd_fill(hb_l[h_e], UI_HDR_Y + HB_Y, (uint8_t)(h_x - hb_l[h_e]), HB_H, h_bg);
        hb_l[h_e] = h_x;
    }
    for (h_i = 0; h_i < h_n; h_i++) {
        h_c = h_t[h_i];
        if (HB_NARROW(h_c)) { h_g = HB + 12 * HB_H + (h_c == ':' ? 3 : h_c == ';' ? 6 : 0); h_adv = HB_PW + 1; }
        else { h_g = HB + (uint8_t)(h_c <= '9' ? h_c - '0' : h_c == 'A' ? 10 : 11) * HB_H; h_adv = HB_W + 1; }
        if (h_all || h_was[h_i] != h_c) lcd_glyph(h_x, UI_HDR_Y + HB_Y, (uint8_t)(h_adv - 1), h_adv, HB_H, 1, h_g, h_fg, h_bg);
        h_x += h_adv;
        h_was[h_i] = h_c;
    }
    h_was[h_n] = 0;
    if (h_all && hb_r[h_e] > h_x) lcd_fill(h_x, UI_HDR_Y + HB_Y, (uint8_t)(hb_r[h_e] - h_x), HB_H, h_bg);
    hb_r[h_e] = h_x;
    hb_mode[h_e] = HM_NUM;
}

static void header(const ui_state_t *s, uint8_t e, char XD *t) REENT
{
    static const CODE char *const ALARM[] = { "", "VIN!", "VCC!", "RAIL!", "", "V LIMIT" };   /* by STOP_* */
    static const CODE char *const NOTE[] = { "", "SND OFF", "SND ON", "TIMER", "TMR OFF", "STORAGE", "WDT RST" };   /* by ui_state_t note: 7 at most */
    uint16_t col = th(R_TEXT), bg = s->run ? th(R_RUN) : th(R_BOX);
    if (e == 0) fmt_a1(t, cal_set_to_ma(s->iset));          /* every port charges at it (no port settings in this build) */
    else if (e == 1) {
        if (s->alarm) { scopy(t, ALARM[s->alarm]); col = th(R_WARN); }
        else if (s->tedit) scopy(t, NOTE[3]);                /* the timer's edit mode: TIMER while it is open */
        else if (s->note) scopy(t, NOTE[s->note]);
        else { fmt_vin(t, s->vin); col = th(R_VIN); }
    } else if (s->tedit) {                           /* the timer's edit mode (2026-12-17): the hours picked, "8:00", or OFF in the
                                                        middle of the box; black on white, unlike any target or cell colour */
        if (s->tval) scopy(t + fmt_u(t, s->tval), ":00");
        else scopy(t, "  OFF");                      /* not in the list since 2026-12-18 (tmr.c): a guard */
        bg = th(R_TEXT); col = th(R_BG);
    } else {                                         /* the target: its box is coloured by the mode, so it reads from afar */
        if (s->tmin && s->tshow) {                                         /* the timer: the time left (its colour: the target), */
            fmt_hm(t, s->tmin);
            if (s->tblank) t[slen(t) - 3] = ';';                           /* its colon blinking: a blank as wide (H:MM, HH:MM) */
        }
        else fmt_v2(t, cal_port_mv(s->tgt));
        if (s->volt == VOLT_3_85) { bg = th(R_STOR); col = th(R_STORTX); }   /* storage: blue (2026-12-16; green was a DONE port's colour) */
        else { bg = th(R_ACT); col = th(R_ACTTX); }                        /* full charge: red */
    }
    box(e, bg);
    h_t = t;
    if (hb_num()) { h_e = e; h_fg = col; h_bg = bg; hdr_num(); return; }
    if (hb_mode[e] == HM_NUM) box_draw(e, bg);        /* the number's rows are not the words' */
    hb_mode[e] = HM_WORDS;
    pad(t, 7);
    put(e, box_x(e) + UI_HDR_TX, UI_HDR_Y + UI_HDR_TY, 2, col, bg, t);
}

/* The voltage of a port cell, in big digits picked on the real screen (font test V5, 2026-12-14): 9x14, the point 2x14, each followed
 * by 2 blank columns; bitmaps as lcd.h lcd_glyph takes them, '0'..'9', '.', then '-' (an empty port's dash), 'O' and 'K' (a cell
 * at its target: " OK ", 2026-12-17), and ' ' draws BIG_SP blank columns.  The glyphs are those of Terminus Font Bold 22
 * (ter-u22b) (c) Dimitar Toshkov Zhekov, SIL Open Font License 1.1: LICENSE-terminus-font. */
#define BIG_W   9
#define BIG_PW  2                    /* the point */
#define BIG_H   14
#define BIG_GAP 2
#define BIG_B   16                   /* bytes of a digit: 9 x 14 bits */
#define BIG_SP  6                    /* ' ': " OK " (6+2, 9+2, 9+2, 6+2 = 38 px) covers "4.34" (37) and puts OK in the middle */
static const CODE uint8_t BIG[13 * BIG_B + 4] = {
    0x3E, 0x31, 0xB0, 0x78, 0x3C, 0x3E, 0x3F, 0x37, 0xB3, 0xF1, 0xF0, 0xF0, 0x78, 0x36, 0x31, 0xF0,  /* '0' */
    0x0C, 0x0E, 0x0F, 0x0D, 0x80, 0xC0, 0x60, 0x30, 0x18, 0x0C, 0x06, 0x03, 0x01, 0x80, 0xC3, 0xFC,  /* '1' */
    0x3E, 0x31, 0xB0, 0x78, 0x3C, 0x18, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x0C, 0x07, 0xFC,  /* '2' */
    0x3E, 0x31, 0xB0, 0x60, 0x30, 0x18, 0x18, 0x78, 0x06, 0x01, 0x80, 0xC0, 0x78, 0x36, 0x31, 0xF0,  /* '3' */
    0x01, 0x81, 0xC1, 0xE1, 0xB1, 0x99, 0x8D, 0x87, 0x83, 0xC1, 0xE0, 0xFF, 0xE0, 0x30, 0x18, 0x0C,  /* '4' */
    0xFF, 0xE0, 0x30, 0x18, 0x0C, 0x07, 0xF0, 0x0C, 0x03, 0x01, 0x80, 0xF0, 0x78, 0x36, 0x31, 0xF0,  /* '5' */
    0x3F, 0x30, 0x30, 0x18, 0x0C, 0x07, 0xF3, 0x0D, 0x83, 0xC1, 0xE0, 0xF0, 0x78, 0x36, 0x31, 0xF0,  /* '6' */
    0xFF, 0xE0, 0xF0, 0x60, 0x30, 0x30, 0x18, 0x18, 0x0C, 0x0C, 0x06, 0x06, 0x03, 0x01, 0x80, 0xC0,  /* '7' */
    0x3E, 0x31, 0xB0, 0x78, 0x3C, 0x1B, 0x18, 0xF8, 0xC6, 0xC1, 0xE0, 0xF0, 0x78, 0x36, 0x31, 0xF0,  /* '8' */
    0x3E, 0x31, 0xB0, 0x78, 0x3C, 0x1E, 0x0F, 0x06, 0xC3, 0x3F, 0x80, 0xC0, 0x60, 0x30, 0x33, 0xF0,  /* '9' */
    0x00, 0x00, 0x03, 0xF0,                                                                          /* '.' */
    0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x01, 0xFC, 0xFE, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,  /* '-': rows 6-7, 7 wide */
    0x3E, 0x31, 0xB0, 0x78, 0x3C, 0x1E, 0x0F, 0x07, 0x83, 0xC1, 0xE0, 0xF0, 0x78, 0x36, 0x31, 0xF0,  /* 'O' */
    0xC1, 0xE0, 0xF0, 0xD8, 0xCC, 0xC6, 0xC3, 0xC1, 0xE0, 0xD8, 0x66, 0x31, 0x98, 0x6C, 0x1E, 0x0C,  /* 'K' */
};

/* the voltage "4.34" (b_s) of element e at b_x, b_y in b_fg on b_bg: as show() does, only the characters that changed (each has its
   place: the digits 11 px apart, the point 4), and all of it in a new colour.  Its state in external RAM and one step per statement:
   any register spill of the compiler's would take direct RAM, which is full */
static uint8_t XD b_x, b_y, b_i, b_w, b_a;
static uint16_t XD b_fg, b_bg;
static const char XD *XD b_s;
static char XD *XD b_was;
static const CODE uint8_t *XD b_g;

static void big_put(uint8_t e)
{
    b_was = shown[e];
    if (shown_fg[e] != b_fg) { shown_fg[e] = b_fg; b_was[0] = 0; }
    if (!diff(b_was, b_s, 4)) return;
    for (b_i = 0; b_i < 4; b_i++) {
        b_g = BIG + 10 * BIG_B; b_w = BIG_PW;
        if (b_s[b_i] == '-') { b_g = BIG + 10 * BIG_B + 4; b_w = BIG_W; }
        else if (b_s[b_i] == 'O') { b_g = BIG + 11 * BIG_B + 4; b_w = BIG_W; }
        else if (b_s[b_i] == 'K') { b_g = BIG + 12 * BIG_B + 4; b_w = BIG_W; }
        else if (b_s[b_i] == ' ') b_w = BIG_SP;
        else if (b_s[b_i] != '.') { b_g = BIG + (uint8_t)(b_s[b_i] - '0') * BIG_B; b_w = BIG_W; }
        b_a = (uint8_t)(b_w + BIG_GAP);
        if (b_s[b_i] == ' ') b_w = 0;                       /* a blank: no ink, the whole advance in the background */
        if (b_i >= d_first && b_i < d_last) lcd_glyph(b_x, b_y, b_w, b_a, BIG_H, 1, b_g, b_fg, b_bg);
        b_x += b_a;
        b_was[b_i] = b_s[b_i];
    }
    b_was[4] = 0;
}

/* One element of the screen: each branch decides the text t, its colour fg and the box colour bg, and the one put() at the end
 * draws it.  The voltage (big digits) is drawn by its branch, which returns; the third element of a cell draws nothing (OpenWS3's
 * state dot, and the frame of its port settings, are not in this build). */
static void element(const ui_state_t *s, uint8_t e) REENT
{
    static char XD t[10];                      /* external RAM: direct RAM is full */
    static uint8_t XD none;                    /* no cell: an idle port that reads below 1 V, as chg.c takes it */
    uint8_t k, p, part, x, y, st, ck;
    uint16_t fg, bg, tx;
    if (e < 3) { header(s, e, t); return; }
    if (s->tedit) { if (pan < 4) panel_box(pan++); return; }      /* the timer's help panel in place of the cells */
    if (pan) panel_off();
    k = e - 3; p = k / 3; part = k % 3;
    x = box_x(p % 3); y = cell_y(p);
    st = s->state[p];
    none = (uint8_t)(st == PS_IDLE && s->v[p] < cal_port_mv(V_DEAD));
    /* the cell's background shows what the port does, from across the room (theme.h th_cell): charging, discharging, done, stopped
       by a protection; on a coloured one everything is drawn in its text colour tx */
    ck = th_cell(st, s->parked[p], s->down[p]);
    bg = th(th_cell_bg(ck)); tx = ck ? th(th_cell_tx(ck)) : 0;
    box(3 + p, bg);
    if (part == 0) {
        t[fmt_v2(t, s->v[p]) - 1] = 0;                       /* "4.34" (at most 9.99): no V, the big digits say what it is */
        b_fg = ck ? tx : th(R_VOLT);
        if (none) { scopy(t, "-.--"); b_fg = th(R_DIM); }    /* no cell: a dim dash (2026-12-16; it was 0.00 and >0.6A) */
        else if (ck == CK_DONE) scopy(t, " OK ");            /* at its target (green): OK, not the voltage, which drifts a few
                                                                hundredths after the charge or the bleed (the user's choice
                                                                2026-12-17, as VIFLY's stock firmware does); diff() redraws all 4
                                                                places, both blanks differ from any voltage */
        b_bg = bg; b_s = t;
        b_x = (uint8_t)(x + UI_CELL_BX); b_y = (uint8_t)(y + UI_CELL_VY);
        big_put(e);
        return;
    } else if (part == 1) {
        /* custom build (2026-12-15): one item, no turns (the line changing every second read as blinking).  A port that is
           charging, testing, resting, bleeding, waiting or done shows its net count.  Charging, bleeding (with the rest and the test
           between bleeds) and done show it from the start, even 0 (+0 MAH, -0 MAH, 0 MAH): the cell's colour says which (user's
           choice 2026-12-17: the line is always the count, BLEED and DONE are not written); a test, a rest or a wait with no count
           yet shows its state's name; one held by a user limit LIMIT; one stopped by a protection why; an idle one the count of its last run, if
           it has one, else nothing; an empty one nothing (2026-12-16: the current it would charge at is the header's, one for all).
           Nothing else is shown there (2026-12-17, the user's choice: the count says when a cell is worn; the views of the current
           and of the wear estimate were taken out), but for one thing: a DONE port at the storage target whose pack has been measured
           shows its internal resistance instead of the count ("48 MOHM", "999 MOHM" = that or more; chg.h, 2026-12-17).  Up to
           UI_CELL_COLS (8) characters, each with its unit in full-size letters */
        static const CODE char *const NAME[] = { "", "TEST", "", "REST", "DONE", "BLEED", "ERROR", "WAIT" };  /* by PS_* */
        static const CODE char *const FNAME[] = { "ERROR", "OVER CUR", "OVERVOLT", "LOW VOLT", "TIMEOUT", "PRE TIME", "BLD TIME" };  /* by FR_* */
        fg = status_color(st);
        if (none) t[0] = 0;                                                  /* no cell: nothing under the dash */
        else if (st == PS_FULL && s->ir[p]) { fmt_u(t, s->ir[p]); unit_text(t, "MOHM"); }    /* the resistance (given at storage only) */
        else if (st != PS_FAULT && !s->parked[p] &&
                 (st == PS_CHARGE || st == PS_BLEED || st == PS_FULL || (s->down[p] && (st == PS_REST || st == PS_PROBE)) || s->mah[p])) {
            count_text(t, s->mah[p], st == PS_CHARGE ? '+' : st == PS_BLEED || s->down[p] ? '-' : 0);
            if (st == PS_IDLE) fg = th(R_TEXT);                             /* after a stop: white */
        }
        else if (st == PS_CHARGE) { scopy(t, "LIMIT"); fg = th(R_WARN); }           /* held: waiting for room under a user limit */
        else if (st == PS_FAULT) scopy(t, FNAME[s->fault[p] <= FR_BLEED ? s->fault[p] : FR_NONE]);
        else scopy(t, NAME[st]);
        pad(t, UI_CELL_COLS);                  /* the whole line: a shorter text overwrites a longer one */
        if (ck) fg = tx;                       /* on a coloured cell: its text colour */
    } else
        return;     /* custom build: no state dot (the cell's colour says what the port does, 2026-12-15); the element stays, so NELEM and
                       the refresh order (REFRESH_EVERY) are as they were */
    put(e, x + UI_CELL_IX, y + UI_CELL_IY, 1, fg, bg, t);                 /* the line under the voltage, 5x7, drawn again only where it changed */
}

/* Every REFRESH_EVERY-th step the element is redrawn even if it did not change: a glitch that corrupted a few pixels would
 * otherwise stay on screen forever (only changes are drawn). */
#define REFRESH_EVERY 64         /* must not share a factor with NELEM (21 = 3 x 7), or only some elements would ever be refreshed */
static uint8_t XD refresh_div;

void ui_main_step(const ui_state_t *s)
{
    uint8_t e = next_el;
    if (++next_el == NELEM) next_el = 0;
    if (++refresh_div >= REFRESH_EVERY) {
        refresh_div = 0;
        shown[e][0] = 0;
    }
    element(s, e);
}
