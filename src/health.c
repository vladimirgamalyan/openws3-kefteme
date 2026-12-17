#include "health.h"

/* per port: its state on the last pass, and whether its cell has charged or bled since it was put in */
static uint8_t XD prev[NPORTS], worked[NPORTS];
static uint8_t XD finished;          /* the "all done" moment has been reported, and no cell has started work since */
static uint8_t XD k, st, occupied, done;

void health_start(void)
{
    for (k = 0; k < NPORTS; k++) { prev[k] = PS_IDLE; worked[k] = 0; }
    finished = 0;
}

uint8_t health_pass(const chg_out_t XD *out)
{
    occupied = 0; done = 1;
    for (k = 0; k < NPORTS; k++) {
        st = out->state[k];
        if (st == PS_IDLE || prev[k] == PS_IDLE) worked[k] = 0;             /* no cell, or a new one */
        if (st != PS_IDLE) {
            occupied = 1;
            if (st != PS_FULL) done = 0;
        }
        /* a cell's first work makes a new "all done"; a top-up is not one (no melody in the night, 2026-12-17) */
        if ((st == PS_CHARGE || st == PS_BLEED) && !worked[k]) { worked[k] = 1; finished = 0; }
        prev[k] = st;
    }
    if (occupied && done && !finished) { finished = 1; return 1; }
    return 0;
}
