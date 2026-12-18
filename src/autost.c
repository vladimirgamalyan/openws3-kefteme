#include "autost.h"

uint8_t XD as_quiet;
static uint8_t XD due;                /* the 24 h have passed since the last change: latched, so a clock older than the ms counter's
                                         wrap (49.7 days) does not read young again while the condition waits */
static uint8_t XD occ;                /* bit k: port k held a pack (not IDLE) on the last running pass */
static uint32_t XD since;             /* ms: the last change */

void as_touch(uint32_t now) REENT
{
    since = now; due = 0; as_quiet = 0;
}

uint8_t as_ports(const chg_out_t XD *out, uint32_t now) REENT
{
    uint8_t k, st, m = 0, full = 0, work = 0;
    for (k = 0; k < NPORTS; k++) {
        st = out->state[k];
        if (st != PS_IDLE) m |= (uint8_t)(1u << k);
        if (st == PS_FULL) full = 1;                                   /* the resistance pulse is a part of FULL (chg.h) */
        else if (st != PS_IDLE && st != PS_FAULT) work = 1;           /* PROBE, CHARGE, REST, WAIT, BLEED: a top-up too */
    }
    if (m != occ) { occ = m; as_touch(now); }                          /* a pack put in or taken out */
    return (uint8_t)(full && !work);
}

uint8_t as_pass(uint32_t now, uint8_t ok) REENT
{
    if (!due && now - since >= AUTO_STORE_MS) due = 1;                 /* the difference is right across the counter's wrap */
    if (!due || !ok || as_quiet) return 0;
    as_quiet = 1;
    return 1;
}
