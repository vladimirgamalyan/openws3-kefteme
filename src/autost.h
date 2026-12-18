/*
 * Automatic storage (2026-12-19, the owner's decision): packs forgotten full on the charger do not sit at 4.35 V for days.  When the
 * target is 4.35 V and the packs have sat finished for AUTO_STORE_MS (24 h) with nothing happening, the app switches the target to
 * 3.85 V storage by itself; the normal bleed takes them down.  README.md "Automatic storage".
 *
 *   the clock  counts from the last change (as_touch): power-up, any key, a host command (not PING, not an unknown code), the run target
 *              becoming 4.35 V by any path, developer mode left, a pack put in or taken out (as_ports: a port's occupancy, IDLE or
 *              not, changed; a top-up of a DONE pack and the resistance pulse are not changes), and all the time a timer runs or its
 *              edit mode is open (held at zero: 24 h count from its end).  Not kept across a power cut: power-up starts it again.
 *   the switch due once the clock has reached 24 h and, on the same pass, the condition holds (the caller's ok, as_ports' part
 *              of it): the run target 4.35 V and running, no timer and no edit mode, at least one port DONE and none charging or
 *              about to (PROBE, CHARGE, REST, WAIT, BLEED; IDLE and FAULT do not block).  With the condition false it waits past the
 *              24 h and comes as soon as it holds (a top-up running at the mark: when it is over).  Once, until the next change.
 *   the quiet  from the switch until the next change (as_quiet): no double beep of a port, no "all done" melody (the bleed down
 *              would make one, at night), and the header says STORAGE in place of the input voltage.
 *   the timer  suspends it completely while it runs (the clock is held, the condition false), whatever the timer's length: its
 *              storage phase is 3.85 V anyway, and its charge phase ends with every pack full and the timer off; only then do the
 *              24 h start.
 * Pure: the caller gives the time (hal_ms) and the facts; no hardware, no settings (app.c does the switch).
 */
#ifndef AUTOST_H
#define AUTOST_H
#include "compat.h"
#include "board.h"
#include "chg.h"

#define AUTO_STORE_MS (24UL * 3600000UL)   /* 24 h, folded at compile time (no library multiply) */

extern uint8_t XD as_quiet;       /* switched by itself: quiet, and the STORAGE note, until the next change */

/* REENT: their 32-bit temporaries on the stack (direct RAM is full) */
void    as_touch(uint32_t now) REENT;                           /* a change: the clock starts again from now, the quiet ends */
uint8_t as_ports(const chg_out_t XD *out, uint32_t now) REENT;  /* once per pass while running, after chg_pass: a pack put in or
                                                                   taken out touches; returns 1 when at least one port is DONE and
                                                                   none charges or is about to */
uint8_t as_pass(uint32_t now, uint8_t ok) REENT;                /* every pass; ok: the rest of the condition holds.  1 once, when
                                                                   the switch is due (as_quiet is set); then 0 until the next touch */

#endif
