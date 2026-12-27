/*
 * The watchdog loop lockout (2026-12-27, the owner's decision): a fault the firmware runs into again after every boot would make the
 * watchdog reset the chip over and over.  Every limit of the charger lives in RAM and starts again at each boot, so the 3 h charge,
 * the 30 min pre-charge and the 5 h bleed limits would never trip (a pack with an internal short charged at up to 0.6 A for good),
 * nor the 24 h automatic storage.  So the watchdog resets in a row are counted, and the 3rd locks the charger out: nothing is driven
 * until the power is cycled or a new firmware is flashed.  README.md "Watchdog loop lockout".
 *
 *   the count  kept in a few bytes of XRAM that the C startup does not clear (hal.c hal_keep: a fixed address outside the linker's
 *              XSEG, which is all crtxclear clears), guarded by a magic byte, its complement and the count's complement: power-up
 *              RAM, or bytes something else wrote, read as no count.  A watchdog reset is a hot reset: the RAM keeps its contents.
 *   at boot    the last reset the watchdog's (hal.h hal_wdt_reset): the kept count plus 1 (from 0 if it is not valid); any other
 *              reset (a power-up, the brown-out reset, the software reset of the jump to the loader and the loader's own jump to
 *              the firmware after a flash): the count is 0.  The count is written back at once.
 *   the decay  WDL_CLEAR_MS (6 h) of running since the boot, longer than the longest limit of the charger (5 h of bleeding): the
 *              count goes back to 0.  Resets an hour apart still add up; one a week never locks out.  Not in the lockout.
 *   lockout    the count WDL_LOCK (3) or more: the app does not start the charger at all (app.c lockout).  A watchdog reset while
 *              locked out (if the lockout itself hung) counts on and locks out again.
 * Pure: the caller gives the bytes, the reset cause and the time; no hardware.
 */
#ifndef WDL_H
#define WDL_H
#include "compat.h"

#define WDL_LOCK      3                       /* the 3rd watchdog reset in a row locks out */
#define WDL_CLEAR_MS  (6UL * 3600000UL)       /* 6 h of running clears the count (folded at compile time) */
#define WDL_MAGIC     0x5A

typedef struct {                              /* the kept bytes: valid only if all four agree */
    uint8_t magic;                            /* WDL_MAGIC */
    uint8_t count;                            /* the watchdog resets in a row */
    uint8_t ncount;                           /* ~count */
    uint8_t nmagic;                           /* ~WDL_MAGIC */
} wdl_keep_t;

extern uint8_t XD wdl_count;                  /* the count now: as of the boot, 0 after the decay (the telemetry reports it) */

/* REENT: their temporaries on the stack (direct RAM is full) */
uint8_t wdl_boot(wdl_keep_t XD *k, uint8_t wdt, uint32_t now) REENT;  /* once, first thing at boot; wdt: the last reset was the
                                                                         watchdog's; now: the ms clock.  Returns 1: lock out */
void    wdl_pass(wdl_keep_t XD *k, uint32_t now) REENT;               /* every pass while running (not in the lockout): the decay */

#endif
