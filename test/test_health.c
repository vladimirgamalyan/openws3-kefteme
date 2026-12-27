/* Host tests for the "all done" moment (health.c): its rules on made-up outputs of the charge controller, and whole charges of model
 * cells through the real one (chg.c).  (The wear estimate tested here until 2026-12-17 was taken out.)  make test */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "health.h"
#include "chg.h"
#include "sup.h"
#include "cal.h"
#include "cfg.h"

#include "check.h"

static const double VPC = 4.5 / 4096, IPC = 1.0 / 68.25;
static const double OCV_MV[11] = { 3300, 3720, 3770, 3810, 3850, 3900, 3950, 4040, 4130, 4230, 4350 };

/* ---- the rules: outputs of the charge controller made up pass by pass ---- */
static chg_out_t o;
/* port k's state; fr: its pack has not had its FULL event at the current target (chg_out_t.fresh), as chg.c publishes it: never on
   an idle port */
static void out_port(int k, int st) { o.state[k] = (uint8_t)st; if (st == PS_IDLE) o.fresh &= (uint8_t)~(1u << k); }
static void out_fresh(int k, int fr) { if (fr) o.fresh |= (uint8_t)(1u << k); else o.fresh &= (uint8_t)~(1u << k); }
static void out_new(int k) { out_port(k, PS_PROBE); out_fresh(k, 1); }          /* a pack put in */
static void out_done(int k) { out_port(k, PS_FULL); out_fresh(k, 0); }           /* it has got there: its FULL event */
static int pass_n(int n) { int r = 0; while (n--) r += health_pass(&o); return r; }

static void t_rules(void)
{
    int k;
    memset(&o, 0, sizeof o);
    health_start();
    CHECK(!pass_n(10));                                         /* no cell anywhere: nothing is "all done" */
    out_new(0); CHECK(!pass_n(4));
    out_port(0, PS_CHARGE); CHECK(!pass_n(500));
    out_port(0, PS_REST); CHECK(!pass_n(200));
    out_done(0); CHECK(pass_n(1) == 1);                         /* the only occupied port is done: the moment, once */
    CHECK(!pass_n(500));
    out_port(0, PS_PROBE); CHECK(!pass_n(5));                   /* a top-up: no melody when it is done again (the night, 2026-12-17) */
    out_port(0, PS_CHARGE); CHECK(!pass_n(500));
    out_port(0, PS_FULL); CHECK(!pass_n(5));
    out_port(0, PS_IDLE); CHECK(!pass_n(1));                    /* taken out: no cell, nothing done */

    /* two ports; "all done" only when both are, and never with one in fault */
    health_start(); memset(&o, 0, sizeof o);
    out_done(0); out_new(1); out_port(1, PS_CHARGE); CHECK(!pass_n(100));
    out_port(1, PS_FAULT); CHECK(!pass_n(100));
    out_port(1, PS_BLEED); CHECK(!pass_n(10));
    out_port(1, PS_WAIT); CHECK(!pass_n(10));
    out_done(1); CHECK(pass_n(1) == 1);                         /* storage reached counts as done too */
    health_start();                                             /* power-up (with chg_boot): the moment can come again */
    CHECK(pass_n(1) == 1);
    /* the run does not end (charging is always on): a pack put in later that bleeds or charges makes a new "all done"; one already
       in the window when put in does not (its port beeps on its own) */
    out_new(2); CHECK(!pass_n(5));
    out_done(2); CHECK(!pass_n(100));
    out_new(3); CHECK(!pass_n(5));
    out_port(3, PS_BLEED); CHECK(!pass_n(100));
    out_port(3, PS_REST); CHECK(!pass_n(100));
    out_done(3); CHECK(pass_n(1) == 1);
    CHECK(!pass_n(100));
    out_port(3, PS_PROBE); pass_n(5);                           /* its top-up: no melody */
    out_port(3, PS_CHARGE); CHECK(!pass_n(100));
    out_port(3, PS_FULL); CHECK(!pass_n(100));
    out_port(3, PS_IDLE); pass_n(1);                            /* out, and a new pack in its place: its work counts again */
    out_new(3); pass_n(5);
    out_port(3, PS_CHARGE); CHECK(!pass_n(100));
    out_done(3); CHECK(pass_n(1) == 1);
    /* a pack with work to do taken out before it is done: the others are all done, the moment comes (as before, within a run) */
    out_new(4); pass_n(5);
    out_port(4, PS_CHARGE); CHECK(!pass_n(100));
    out_port(4, PS_IDLE); CHECK(pass_n(1) == 1);

    /* 2026-12-27: a stop and a new start shows every port idle, then the packs probe, and those that sagged are topped up: they have
       had their FULL event (not fresh), so no melody (until then a port that had been idle counted its next work as new); the same
       for a port disabled and enabled again */
    for (k = 0; k < 4; k++) out_port(k, PS_IDLE);
    CHECK(!pass_n(50));
    for (k = 0; k < 4; k++) out_port(k, PS_PROBE);
    CHECK(!pass_n(5));
    out_port(1, PS_CHARGE); out_port(3, PS_BLEED); CHECK(!pass_n(100));
    for (k = 0; k < 4; k++) out_port(k, PS_FULL);
    CHECK(!pass_n(100));
    out_port(2, PS_IDLE); CHECK(!pass_n(50));
    out_port(2, PS_PROBE); pass_n(5); out_port(2, PS_CHARGE); CHECK(!pass_n(100));
    out_port(2, PS_FULL); CHECK(!pass_n(100));
    /* a new target: every pack is fresh again (chg.c), they bleed or charge to it: the moment once more, then not again */
    for (k = 0; k < 4; k++) { out_port(k, PS_IDLE); }
    pass_n(3);
    for (k = 0; k < 4; k++) { out_port(k, PS_BLEED); out_fresh(k, 1); }
    CHECK(!pass_n(100));
    for (k = 0; k < 3; k++) out_done(k);
    CHECK(!pass_n(100));
    out_done(3); CHECK(pass_n(1) == 1);
    CHECK(!pass_n(100));
}

/* ---- whole charges through chg.c: a LiHV cell on a typical open-circuit curve, a series resistance, a rail ---- */
typedef struct { double q, cap_c, r; } cell_t;
static double ocv(const cell_t *c)
{
    double x = c->q / c->cap_c * 10.0;
    int j;
    if (x >= 10.0) return 4.35 + (x - 10.0) * 0.3;
    if (x <= 0) return 3.30 + x * 4.0;                          /* below the table: 0.4 V per 10 % (only the low-cell cases use it) */
    j = (int)x;
    return (OCV_MV[j] + (OCV_MV[j + 1] - OCV_MV[j]) * (x - j)) / 1000.0;
}

typedef struct { cell_t cell[NPORTS]; int present[NPORTS]; double rail_v; chg_in_t in; chg_out_t out; } bench_t;

static void bench_init(bench_t *b, uint8_t volt, uint8_t iset)
{
    int k;
    memset(b, 0, sizeof *b);
    b->rail_v = sup_setpoint(volt) * VPC;
    b->in.tgt = sup_target(volt); b->in.setpoint = sup_setpoint(volt); b->in.rail = sup_setpoint(volt); b->in.run = 1;
    for (k = 0; k < NPORTS; k++) { b->in.iset[k] = iset; b->in.en[k] = 1; }
    chg_boot(); health_start();
}

static void attach(bench_t *b, int p, double soc, double cap_mah, double r)
{
    b->cell[p].cap_c = cap_mah * 3.6; b->cell[p].q = soc * b->cell[p].cap_c; b->cell[p].r = r; b->present[p] = 1;
}

/* one pass: plant, charger, the moment */
static int step(bench_t *b)
{
    int p;
    /* the rail: raised while a port measures its pack (chg.h), back down at once after */
    b->rail_v = (b->in.setpoint + (b->out.boost ? MEAS_BOOST : 0)) * VPC; b->in.rail = (uint16_t)(b->rail_v / VPC + 0.5);
    for (p = 0; p < NPORTS; p++) {
        double a = 0, v;
        if (!b->present[p]) { b->in.v_now[p] = 0; b->in.i_now[p] = 0; continue; }
        if (b->out.sw[p]) a = -ocv(&b->cell[p]) / 18;
        else {
            double want = 0.01 * b->out.duty[p], room = (b->rail_v - ocv(&b->cell[p])) / (b->cell[p].r + 0.20);
            a = want < room ? want : (room > 0 ? room : 0);
        }
        b->cell[p].q += a * 0.0045;
        v = ocv(&b->cell[p]) + a * b->cell[p].r;
        b->in.v_now[p] = (uint16_t)(v / VPC);
        b->in.i_now[p] = (uint16_t)(fabs(a) / IPC);
    }
    chg_pass(&b->in, &b->out);
    return health_pass(&b->out);
}

/* run until every cell is done; returns the passes it took, -1 if it never got there; moments: how many came, 2000 passes after */
static int charge(bench_t *b, int *moments)
{
    int n, m = 0;
    for (n = 0; n < 2000000; n++) {
        m += step(b);
        if (m && n > 1000) break;
    }
    *moments = m;
    for (n = 0; n < 2000; n++) *moments += step(b);
    return m ? n : -1;
}

static void t_whole(void)
{
    bench_t b; int m, n;
    /* one pack from 10 %: the moment once */
    bench_init(&b, VOLT_4_35, 42); attach(&b, 0, 0.10, 450, 0.08);
    CHECK(charge(&b, &m) > 0 && m == 1);
    CHECK(b.out.state[0] == PS_FULL);
    printf("  450 mAh from 10 %%: %d mAh in\n", chg_mah(b.out.net[0]));
    /* three ports, two charging and one already full: once, when the last one is done */
    bench_init(&b, VOLT_4_35, 42);
    attach(&b, 0, 0.10, 450, 0.08); attach(&b, 2, 0.30, 450, 0.08); attach(&b, 5, 1.0, 450, 0.08);
    CHECK(charge(&b, &m) > 0 && m == 1);
    CHECK(b.out.state[0] == PS_FULL && b.out.state[2] == PS_FULL && b.out.state[5] == PS_FULL);
    /* charging is always on: a pack put in afterwards, charged, gives the moment again */
    attach(&b, 3, 0.40, 450, 0.08);
    for (m = n = 0; n < 2000000 && !m; n++) m += step(&b);
    CHECK(m == 1 && b.out.state[3] == PS_FULL);
    for (m = n = 0; n < 2000; n++) m += step(&b);
    CHECK(m == 0);
    /* a port refused (below 2.5 V) while another fills: no "all done" */
    bench_init(&b, VOLT_4_35, 42); attach(&b, 0, 0.30, 450, 0.08); attach(&b, 1, -0.0325, 450, 0.08);    /* 2.0 V */
    CHECK(charge(&b, &m) < 0 && m == 0);
    CHECK(b.out.state[0] == PS_FULL && b.out.state[1] == PS_FAULT && b.out.fault[1] == FR_LOW);
    /* storage from a full cell: bled to 3.85 V, the moment */
    bench_init(&b, VOLT_3_85, 42); attach(&b, 1, 1.0, 450, 0.08);
    CHECK(charge(&b, &m) > 0 && m == 1);
    CHECK(b.out.state[1] == PS_FULL);
}

/* as app.c (stop_run, start_run; volt_pass for a new target): a stop, a few passes stopped (no moment is asked for then: app.c calls
   health_pass only while running), the target, a new start (no health_start: 2026-12-27) */
static void restart(bench_t *b, uint8_t volt)
{
    int n;
    b->in.run = 0; chg_abort();
    for (n = 0; n < 5; n++) chg_pass(&b->in, &b->out);
    b->in.tgt = sup_target(volt); b->in.setpoint = sup_setpoint(volt);
    b->in.run = 1; chg_init();
}
static int moments(bench_t *b, int passes) { int m = 0; while (passes--) m += step(b); return m; }

/* the melody once per pack per target (2026-12-27): not again after top-ups, a stop and a new start, a port disabled and enabled
   again; again for a new pack's charge, and after a new target */
static void t_again(void)
{
    bench_t b; int m, n, fills = 0, was = PS_FULL;
    bench_init(&b, VOLT_4_35, 42);
    attach(&b, 0, 0.60, 450, 0.08); attach(&b, 1, 1.0, 450, 0.08); attach(&b, 4, 0.90, 450, 0.08);
    CHECK(charge(&b, &m) > 0 && m == 1);
    /* a pack that keeps losing charge: topped up three times, no melody */
    b.cell[4].q -= 0.05 * b.cell[4].cap_c;
    for (n = 0, m = 0; n < 3000000 && fills < 3; n++) {
        m += step(&b);
        if (b.out.state[4] == PS_FULL && was != PS_FULL && ++fills < 3) b.cell[4].q -= 0.05 * b.cell[4].cap_c;
        was = b.out.state[4];
    }
    m += moments(&b, 50000);
    CHECK(fills == 3 && m == 0 && b.out.state[4] == PS_FULL);
    /* stops and new starts at the same target, one after a pack sagged (it is topped up): none */
    restart(&b, VOLT_4_35); CHECK(moments(&b, 20000) == 0);
    restart(&b, VOLT_4_35); CHECK(moments(&b, 20000) == 0);
    b.cell[0].q -= 0.05 * b.cell[0].cap_c;
    restart(&b, VOLT_4_35);
    for (m = n = 0; n < 1000; n++) m += step(&b);
    CHECK(b.out.state[0] == PS_CHARGE);
    m += moments(&b, 400000);
    CHECK(m == 0 && b.out.state[0] == PS_FULL);
    /* a port disabled and enabled again: none */
    b.in.en[1] = 0; m = moments(&b, 100); b.in.en[1] = 1; m += moments(&b, 20000);
    CHECK(m == 0 && b.out.state[1] == PS_FULL);
    /* a new pack's charge: once */
    attach(&b, 2, 0.70, 450, 0.08);
    for (m = n = 0; n < 2000000 && !m; n++) m += step(&b);
    m += moments(&b, 20000);
    CHECK(m == 1 && b.out.state[2] == PS_FULL);
    /* to storage (they bleed): once; back to full charge: once */
    restart(&b, VOLT_3_85);
    for (m = n = 0; n < 4000000 && !m; n++) m += step(&b);
    m += moments(&b, 20000);
    CHECK(m == 1 && b.out.state[0] == PS_FULL && b.out.state[1] == PS_FULL && b.out.state[2] == PS_FULL && b.out.state[4] == PS_FULL);
    restart(&b, VOLT_3_85); CHECK(moments(&b, 20000) == 0);
    restart(&b, VOLT_4_35);
    for (m = n = 0; n < 4000000 && !m; n++) m += step(&b);
    m += moments(&b, 20000);
    CHECK(m == 1 && b.out.state[0] == PS_FULL && b.out.state[4] == PS_FULL);
    restart(&b, VOLT_4_35); CHECK(moments(&b, 20000) == 0);
}

/* the resistance measurement at storage (chg.h) is not new work: the pulse leaves every port DONE, so no "all done" comes again, and
   none is held back while it runs */
static void t_ir_quiet(void)
{
    bench_t b; int m, n, k, not_full = 0, measured = 0;
    bench_init(&b, VOLT_3_85, 42); b.in.meas = 1;                 /* what app.c gives at storage */
    attach(&b, 0, 0.40, 450, 0.08); attach(&b, 2, 1.0, 450, 0.08); attach(&b, 4, 0.30, 450, 0.08);
    CHECK(charge(&b, &m) > 0 && m == 1);
    for (m = n = 0; n < 3000000 && !(b.out.ir[0] && b.out.ir[2] && b.out.ir[4]); n++) {
        b.in.sec = (uint8_t)(n % 20 == 0 ? 5 : 0);                /* time runs fast: 5 s every 20 passes */
        m += step(&b);
        if (b.out.pulse) measured = 1;
        for (k = 0; k < NPORTS; k++) if ((k == 0 || k == 2 || k == 4) && b.out.state[k] != PS_FULL) not_full++;
    }
    b.in.sec = 0;
    for (n = 0; n < 2000; n++) m += step(&b);
    printf("  packs at storage measured: %u, %u, %u mOhm\n", b.out.ir[0], b.out.ir[2], b.out.ir[4]);
    CHECK(measured && b.out.ir[0] && b.out.ir[2] && b.out.ir[4] && m == 0 && not_full == 0);
}

int main(void)
{
    t_rules(); t_whole(); t_again(); t_ir_quiet();
    return check_report("health");
}
