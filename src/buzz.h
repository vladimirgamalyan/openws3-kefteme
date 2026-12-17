/*
 * Buzzer on P4.6: a square wave from the 0.5 ms Timer0 tick, in beep patterns.  The beeps are 1 kHz (the pin toggles every tick); a
 * pattern segment may toggle it every 2, 3 or 4 ticks instead (500, 333, 250 Hz: the only clean pitches a 0.5 ms tick gives), which is
 * what the "all done" melody uses.
 * The pattern engine is pure; buzz_tick() runs from the 0.5 ms interrupt (no multiply or divide in it: README build rules).
 */
#ifndef BUZZ_H
#define BUZZ_H
#include "compat.h"

enum { PAT_NONE = 0, PAT_BOOT, PAT_KEY, PAT_DONE, PAT_ERROR, PAT_RAIL_ALARM, PAT_ALL_DONE,   /* ALL_DONE: the run is finished, a melody */
       PAT_SET, PAT_TOFF };                             /* the timer's edit mode closed by a hold (tmr.h): SET, rising: a timer runs;
                                                           TOFF, falling: the timer is off (2026-12-18: the owner hears which) */

void    buzz_reset(void);
void    buzz_enable(uint8_t on);            /* user setting: when off, tones are muted */
void    buzz_play(uint8_t pattern);         /* PAT_NONE stops */
uint8_t buzz_busy(void);                    /* a pattern is playing (an explicit flag: SDCC 4.6 folded the old "pattern pointer != 0" test to 1;
                                               found and fixed so in WS3 Unlocked, see LICENSE-ws3-unlocked) */

/* 0.5 ms tick: advances the pattern and returns the level for the tone pin (alternating while a tone segment is on) */
uint8_t buzz_tick(void);

#endif
