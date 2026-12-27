#include "health.h"

static uint8_t XD finished;          /* the "all done" moment has been reported, and no new pack has started work since */
static uint8_t XD k, st, occupied, done;

void health_start(void)
{
    finished = 0;
}

uint8_t health_pass(const chg_out_t XD *out)
{
    occupied = 0; done = 1;
    for (k = 0; k < NPORTS; k++) {
        st = out->state[k];
        if (st != PS_IDLE) {
            occupied = 1;
            if (st != PS_FULL) done = 0;
        }
        /* the work of a pack that has not had its FULL event at this target (chg.h, chg_out_t.fresh: put in, or a new target) makes a
           new "all done"; a top-up, a stop and a new start, a port disabled and enabled again do not (no melody in the night: 2026-12-17,
           2026-12-27) */
        if ((st == PS_CHARGE || st == PS_BLEED) && (out->fresh >> k & 1)) finished = 0;
    }
    if (occupied && done && !finished) { finished = 1; return 1; }
    return 0;
}
