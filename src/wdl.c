#include "wdl.h"

uint8_t XD wdl_count;
static uint32_t XD t0;                        /* ms: the boot */

static void put(wdl_keep_t XD *k, uint8_t n) REENT
{
    k->magic = WDL_MAGIC; k->count = n; k->ncount = (uint8_t)~n; k->nmagic = (uint8_t)~WDL_MAGIC;
}

uint8_t wdl_boot(wdl_keep_t XD *k, uint8_t wdt, uint32_t now) REENT
{
    uint8_t n = 0;
    if (wdt) {
        if (k->magic == WDL_MAGIC && k->nmagic == (uint8_t)~WDL_MAGIC && (uint8_t)(k->ncount ^ k->count) == 0xFF) n = k->count;
        if (n != 0xFF) n++;                   /* saturates: a lockout that keeps resetting stays one */
    }
    put(k, n);
    wdl_count = n; t0 = now;
    return (uint8_t)(n >= WDL_LOCK);
}

void wdl_pass(wdl_keep_t XD *k, uint32_t now) REENT
{
    if (!wdl_count || wdl_count >= WDL_LOCK) return;      /* nothing to clear (latched once cleared), or locked out for good */
    if (now - t0 >= WDL_CLEAR_MS) { put(k, 0); wdl_count = 0; }   /* the difference is right across the counter's wrap */
}
