#include "buzz.h"

/* Patterns as {on, off, div} in ticks (0.5 ms), on = 0 terminates.  div: the tone pin toggles every div ticks while a segment is on
   (1 = 1 kHz, 2 = 500 Hz, 3 = 333 Hz, 4 = 250 Hz); 0 counts as 1. */
typedef struct { uint16_t on, off; uint8_t div; } seg_t;

static const CODE seg_t p_boot[]  = { {167, 167, 1}, {167, 0, 1}, {0, 0, 0} };                    /* two 84 ms bursts, 167 ms apart */
static const CODE seg_t p_key[]   = { {33, 0, 1}, {0, 0, 0} };                                    /* 17 ms beep */
static const CODE seg_t p_done[]  = { {133, 166, 1}, {133, 0, 1}, {0, 0, 0} };                    /* double beep when a port finishes: 2 x 67 ms */
static const CODE seg_t p_error[] = { {277, 111, 1}, {277, 0, 1}, {0, 0, 0} };                    /* 2 x 139 ms */
static const CODE seg_t p_rail[]  = { {125, 125, 1}, {125, 125, 1}, {125, 360, 1}, {0, 0, 0} };   /* triple blink (62 ms), then repeat */
/* every port done: a rising arpeggio and a held top note, about 1.3 s: 250, 333, 500, 1000 Hz (B3 E4 B4 B5: a fourth, a fifth and an
   octave, the intervals a 0.5 ms tick can play cleanly), then 500 and a long 1000 Hz */
static const CODE seg_t p_all[]   = { {240, 40, 4}, {240, 40, 3}, {240, 40, 2}, {300, 160, 1}, {200, 40, 2}, {800, 0, 1}, {0, 0, 0} };
/* the timer applied (2026-12-17): a low note and a high one, rising, about 0.15 s; unlike the key beep, the double beep of a port and the
   boot's two equal bursts */
static const CODE seg_t p_set[]   = { {120, 40, 2}, {160, 0, 1}, {0, 0, 0} };
/* the timer off (2026-12-18): the same two notes the other way, falling, the low one longer, so a hold of the wrong button is heard */
static const CODE seg_t p_toff[]  = { {120, 40, 1}, {200, 0, 2}, {0, 0, 0} };

static const CODE seg_t *pat;
static uint8_t  repeat, seg, in_off, enabled, tone_lvl, playing, div, div_cnt;
static uint16_t left;

void buzz_reset(void) { pat = 0; playing = 0; repeat = 0; seg = 0; in_off = 0; left = 0; tone_lvl = 0; div = 1; div_cnt = 0; enabled = 1; }
void buzz_enable(uint8_t on) { enabled = on ? 1 : 0; }
uint8_t buzz_busy(void) { return playing; }

/* the segment seg of pat starts: its length and its pitch */
static void seg_start(void)
{
    in_off = 0; left = pat[seg].on;
    div = pat[seg].div; if (!div) div = 1;
    div_cnt = 0;
}

/* the tick interrupt does nothing while `playing` is 0: the new pattern is set up behind it, and it starts with the flag */
void buzz_play(uint8_t id)
{
    playing = 0;
    repeat = 0;
    switch (id) {
    case PAT_BOOT:  pat = p_boot;  break;
    case PAT_KEY:   pat = p_key;   break;
    case PAT_DONE:  pat = p_done;  break;
    case PAT_ERROR: pat = p_error; break;
    case PAT_RAIL_ALARM: pat = p_rail; repeat = 1; break;
    case PAT_ALL_DONE: pat = p_all; break;
    case PAT_SET:   pat = p_set;   break;
    case PAT_TOFF:  pat = p_toff;  break;
    default: pat = 0; return;
    }
    seg = 0; seg_start();
    playing = 1;
}

uint8_t buzz_tick(void)
{
    if (!playing) { tone_lvl = 0; return 0; }
    if (!in_off) {
        if (left) left--;
        if (!left) {
            if (pat[seg].off) { in_off = 1; left = pat[seg].off; }
            else { seg++; goto next; }
        }
    } else {
        if (left) left--;
        if (!left) {
            seg++;
        next:
            if (!pat[seg].on) {
                if (repeat) seg = 0; else { pat = 0; playing = 0; tone_lvl = 0; return 0; }
            }
            seg_start();
        }
    }
    if (!in_off && enabled) {
        if (++div_cnt >= div) { div_cnt = 0; tone_lvl ^= 1; }   /* toggle every div ticks: 1 kHz / div */
    } else {
        tone_lvl = 0;
    }
    return tone_lvl;
}
