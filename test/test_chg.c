/* Host tests for the per-port controller against a small cell + rail model. */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "chg.h"
#include "sup.h"

#include "check.h"

#define T0   3822       /* 4.20 V target */
#define S0   3836       /* rail setpoint of the 4.20 V target */
static const double VPC = 4.5 / 4096, IPC = 1.0 / 68.25;

typedef struct { double q, cap_c, r; } cell_t;     /* coulombs, capacity, series ohms */
static double ocv(const cell_t *c)
{
    static const double s[] = {0, .02, .08, .30, .60, .85, .97, 1.0}, v[] = {2.5, 3.2, 3.55, 3.70, 3.82, 4.00, 4.12, 4.20};
    double x = c->q / c->cap_c;
    int k;
    if (x >= 1.0) return 4.2 + (x - 1.0) * 3.0;
    for (k = 0; k < 7; k++) if (x <= s[k + 1]) return v[k] + (v[k + 1] - v[k]) * (x - s[k]) / (s[k + 1] - s[k]);
    return 4.2;
}

typedef struct {
    cell_t cell[NPORTS];
    int present[NPORTS];
    double k_amp_per_duty, r_pass, rail_v;
    chg_in_t in;
    chg_out_t out;
    double amps[NPORTS];
    int ovr_v[NPORTS], ovr_i[NPORTS];      /* >0: force the sense reading (fault injection) */
} bench_t;

static void bench_init(bench_t *b, int volt, int iset)
{
    memset(b, 0, sizeof *b);
    b->k_amp_per_duty = 0.01; b->r_pass = 0.20; b->rail_v = sup_setpoint(volt) * VPC;
    b->in.tgt = sup_target(volt); b->in.setpoint = sup_setpoint(volt);
    b->in.rail = sup_setpoint(volt); b->in.run = 1;
    { int k; for (k = 0; k < NPORTS; k++) { b->in.iset[k] = (uint8_t)iset; b->in.en[k] = 1; } }
    chg_init();
}

static void attach(bench_t *b, int p, double v0, double cap_mah, double r)
{
    /* start charge at the capacity fraction that gives v0 on the same curve */
    double lo = 0, hi = 1.5;
    int n;
    b->cell[p].cap_c = cap_mah * 3.6; b->cell[p].r = r;
    for (n = 0; n < 40; n++) { b->cell[p].q = (lo + hi) / 2 * b->cell[p].cap_c; if (ocv(&b->cell[p]) < v0) lo = (lo + hi) / 2; else hi = (lo + hi) / 2; }
    b->present[p] = 1;
}

/* one control pass (4.5 ms) of plant + controller */
static void step(bench_t *b)
{
    int p;
    for (p = 0; p < NPORTS; p++) {
        double a = 0, v;
        if (!b->present[p]) { b->in.v_now[p] = 0; b->in.i_now[p] = 0; if (b->ovr_v[p]) b->in.v_now[p] = (uint16_t)b->ovr_v[p]; continue; }
        if (b->out.sw[p]) a = -ocv(&b->cell[p]) / 18;        /* bleed load: 18 ohm */
        else {
            double want = b->k_amp_per_duty * b->out.duty[p];
            double room = (b->rail_v - ocv(&b->cell[p])) / (b->cell[p].r + b->r_pass);
            a = want < room ? want : (room > 0 ? room : 0);
        }
        b->amps[p] = a;
        b->cell[p].q += a * 0.0045;
        v = ocv(&b->cell[p]) + a * b->cell[p].r;
        b->in.v_now[p] = (uint16_t)(v / VPC);
        b->in.i_now[p] = (uint16_t)(fabs(a) / IPC);
    }
    for (p = 0; p < NPORTS; p++) {
        if (b->ovr_v[p]) b->in.v_now[p] = (uint16_t)b->ovr_v[p];
        if (b->ovr_i[p]) b->in.i_now[p] = (uint16_t)b->ovr_i[p];
    }
    chg_pass(&b->in, &b->out);
}

static void run(bench_t *b, int passes) { while (passes--) step(b); }

static void t_idle_and_probe(void)
{
    bench_t b; bench_init(&b, 0, 21);
    run(&b, 50);
    CHECK(b.out.state[0] == PS_IDLE && b.out.duty[0] == 0 && b.out.sw[0] == 0);   /* no cell */
    attach(&b, 0, 3.7, 40, 0.1);
    run(&b, 2);
    CHECK(b.out.state[0] == PS_PROBE && b.out.duty[0] == 0);                       /* output stays off while probing */
    run(&b, 10);
    CHECK(b.out.state[0] == PS_CHARGE);
}

static void t_cc(void)
{
    bench_t b; bench_init(&b, 0, 21);
    attach(&b, 0, 3.7, 400, 0.1);
    run(&b, 400);
    CHECK(b.out.duty[0] >= 2 && b.out.duty[0] <= 8);          /* soft ramp: +1 per 100 passes, not a step */
    run(&b, 4000);                                              /* 18 s */
    CHECK(abs((int)b.out.i[0] - 21) <= 2);                      /* regulated to the setting */
    CHECK(b.out.sw[0] == 0);
    /* a higher setting is reached and held too */
    bench_init(&b, 0, 35);
    attach(&b, 0, 3.7, 400, 0.1);
    run(&b, 12000);
    CHECK(abs((int)b.out.i[0] - 35) <= 3);
    /* the highest setting too (0.6 A), from a low cell */
    bench_init(&b, 0, 42);
    attach(&b, 0, 3.6, 400, 0.1);
    run(&b, 16000);                                             /* the soft ramp gets there well before this */
    CHECK(abs((int)b.out.i[0] - 42) <= 3);
    /* a cell close to the rail gives little current per duty count (here a tenth of the others): the soft start grows with the duty and
       gets there in seconds, not minutes, and does not overshoot */
    bench_init(&b, 0, 21);
    b.k_amp_per_duty = 0.0015;
    attach(&b, 0, 4.1, 400, 0.1);
    { int n, top = 0; for (n = 0; n < 6000; n++) { step(&b); if (b.out.i[0] > top) top = b.out.i[0]; }
      CHECK(abs((int)b.out.i[0] - 21) <= 2); CHECK(top <= 21 + 6); }
}

static void t_classify(void)
{
    bench_t b;
    bench_init(&b, 0, 21); attach(&b, 0, 4.20, 40, 0.1); run(&b, 20);
    CHECK(b.out.state[0] == PS_FULL && b.out.duty[0] == 0);                       /* already full: no charge */
    bench_init(&b, 0, 21); attach(&b, 0, 4.28, 40, 0.1); run(&b, 20);
    CHECK(b.out.state[0] == PS_BLEED && b.out.sw[0] == 1 && b.out.duty[0] == 0);   /* above target: bleed path */
    bench_init(&b, 2, 21); attach(&b, 0, 4.0, 40, 0.1); run(&b, 20);
    CHECK(b.out.state[0] == PS_BLEED);                                             /* storage voltage: 4.0 V is above 3.80 V */
    bench_init(&b, 0, 21); b.ovr_v[0] = (int)(0.5 / VPC); run(&b, 20);
    CHECK(b.out.state[0] == PS_IDLE);                                              /* below 1 V: no cell */
}

static void t_full_charge(void)
{
    bench_t b; int k, full_at = -1;
    bench_init(&b, 0, 21);
    attach(&b, 0, 3.95, 12, 0.1);
    for (k = 0; k < 60000 && full_at < 0; k++) { step(&b); if (b.out.state[0] == PS_FULL) full_at = k; }
    CHECK(full_at > 0);
    CHECK(b.out.event[0] == CE_FULL || full_at > 0);
    /* it ended inside the target window and drew almost nothing */
    CHECK(b.out.v[0] >= T0 - 20 && b.out.v[0] < T0 + 45);
    CHECK(b.out.duty[0] == 0);
    CHECK(ocv(&b.cell[0]) < 4.26);                                                  /* no gross overcharge */
}

static void t_faults(void)
{
    bench_t b; int k;
    /* over-voltage above the rail */
    bench_init(&b, 1, 21); attach(&b, 0, 3.7, 40, 0.1); run(&b, 20);
    b.cell[0].q = b.cell[0].cap_c * 1.5; run(&b, 300);
    CHECK(b.out.state[0] == PS_FAULT && b.out.duty[0] == 0 && b.out.sw[0] == 0);
    /* removing the cell clears the latch; a new cell starts normally */
    b.present[0] = 0; run(&b, 20);
    CHECK(b.out.state[0] == PS_IDLE);
    attach(&b, 0, 3.7, 40, 0.1); run(&b, 20);
    CHECK(b.out.state[0] == PS_CHARGE);
    /* over-current: sense reads far above the setting */
    bench_init(&b, 0, 21); attach(&b, 0, 3.7, 400, 0.1); run(&b, 20);
    b.ovr_i[0] = 80;
    for (k = 0; k < 400; k++) step(&b);
    CHECK(b.out.state[0] == PS_FAULT);
    /* stop: everything idles, outputs off */
    bench_init(&b, 0, 21); attach(&b, 0, 3.7, 400, 0.1); run(&b, 500);
    b.in.run = 0; run(&b, 3);
    CHECK(b.out.state[0] == PS_IDLE && b.out.duty[0] == 0 && b.out.sw[0] == 0);
}

static void t_cut(void)
{
    bench_t b;
    bench_init(&b, 0, 28);
    attach(&b, 1, 3.7, 400, 0.1);
    run(&b, 3000);
    CHECK(b.out.state[1] == PS_CHARGE && b.out.duty[1] > 10);
    chg_cut(); step(&b);
    CHECK(b.out.state[1] == PS_CHARGE && b.out.duty[1] <= 2);        /* duty cut, state kept, ramp restarts */
    run(&b, 300);
    CHECK(b.out.state[1] == PS_CHARGE && b.out.duty[1] > 2);         /* and it climbs again */
}

static void t_independent(void)
{
    bench_t b;
    bench_init(&b, 0, 28);
    attach(&b, 1, 3.7, 400, 0.1); attach(&b, 4, 4.2, 400, 0.1); attach(&b, 5, 4.3, 400, 0.1);
    run(&b, 3000);
    CHECK(b.out.state[0] == PS_IDLE);
    CHECK(b.out.state[1] == PS_CHARGE && b.out.duty[1] > 0);
    CHECK(b.out.state[4] == PS_FULL && b.out.duty[4] == 0);
    CHECK(b.out.state[5] == PS_BLEED && b.out.sw[5] == 1);
}

static sup_in_t si(void)
{
    sup_in_t s;
    memset(&s, 0, sizeof s);
    s.vin = 3000; s.rail = 3836; s.setpoint = 3836; s.bandgap = 995; s.adc0 = 2000;
    return s;
}

static void t_sup(void)
{
    sup_in_t in; sup_out_t o; int k;
    CHECK(sup_target(0) == 3822 && sup_target(1) == 3959 && sup_target(2) == 3458 && sup_target(3) == 3504);
    CHECK(sup_setpoint(0) == 3836 && sup_setpoint(1) == 3973 && sup_setpoint(2) == 3472 && sup_setpoint(3) == 3518);   /* 15 mV above the target */

    sup_reset(); in = si(); sup_pass(&in, &o);
    CHECK(o.stop == STOP_NONE && o.fatal == SF_NONE && !o.fan);

    in.vin = 699; sup_pass(&in, &o); CHECK(o.stop == STOP_VIN);                       /* input gone: at once */
    in.vin = 700; for (k = 0; k < 221; k++) { sup_pass(&in, &o); CHECK(o.stop == STOP_VIN); }
    sup_pass(&in, &o); CHECK(o.stop == STOP_NONE);                                    /* back above the gate: gone after a second */

    sup_reset(); in = si(); in.bandgap = 1230; sup_pass(&in, &o); CHECK(o.stop == STOP_VCC);
    in.bandgap = 1107; for (k = 0; k < 222; k++) sup_pass(&in, &o); CHECK(o.stop == STOP_NONE);   /* 4.4 V is the edge */
    in.bandgap = 1108; sup_pass(&in, &o); CHECK(o.stop == STOP_VCC);
    in.vin = 600; sup_pass(&in, &o); CHECK(o.stop == STOP_VIN);                       /* a low input is said first: VCC follows it down */

    /* a falling supply: VCC and the input flip across their thresholds; what is shown does not */
    sup_reset(); in = si();
    for (k = 0; k < 400; k++) {
        in.bandgap = k % 2 ? 1150 : 995; in.vin = k % 3 ? 650 : 3000;
        sup_pass(&in, &o);
        if (k >= 1) CHECK(o.stop == STOP_VIN || (k < 3 && o.stop == STOP_VCC));
    }
    in = si(); sup_pass(&in, &o); CHECK(o.stop == STOP_VIN);                          /* both fine again: held, then gone */
    for (k = 0; k < 221; k++) sup_pass(&in, &o);
    CHECK(o.stop == STOP_NONE);
    /* at a low VCC the rail ADC is full below the real limit: no over-voltage from it, however long */
    sup_reset(); in = si(); in.bandgap = 1150; in.rail = 4095; in.rail_sat = 1;
    for (k = 0; k < 300; k++) { sup_pass(&in, &o); CHECK(o.fatal != SF_RAIL_OVER); }

    /* rail: out of band for 250 passes -> alarm + stop; recovers inside +-30 */
    sup_reset(); in = si(); in.rail = 3700;
    for (k = 0; k < 249; k++) sup_pass(&in, &o);
    CHECK(o.stop == STOP_NONE);
    sup_pass(&in, &o); CHECK(o.stop == STOP_RAIL);
    in.rail = 3836 + 20; for (k = 0; k < 222; k++) sup_pass(&in, &o);
    CHECK(o.stop == STOP_NONE);
    /* rail over-voltage (the ADC at full scale): cut after 50 passes; a high reading below full scale is not one */
    sup_reset(); in = si(); in.rail = 4080; for (k = 0; k < 200; k++) { sup_pass(&in, &o); CHECK(o.fatal != SF_RAIL_OVER); }
    sup_reset(); in = si(); in.rail = 4095; in.rail_sat = 1;
    for (k = 0; k < 49; k++) sup_pass(&in, &o);
    CHECK(o.fatal != SF_RAIL_OVER); sup_pass(&in, &o); CHECK(o.fatal == SF_RAIL_OVER);
    /* a long sag followed by an overshoot while recovering is not an over-voltage */
    sup_reset(); in = si(); in.rail = 3500; for (k = 0; k < 300; k++) sup_pass(&in, &o);
    in.rail = 4095; in.rail_sat = 1; for (k = 0; k < 20; k++) { sup_pass(&in, &o); CHECK(o.fatal != SF_RAIL_OVER); }
    in.rail = 3836; in.rail_sat = 0; for (k = 0; k < 20; k++) sup_pass(&in, &o);
    in.rail = 4095; in.rail_sat = 1; for (k = 0; k < 30; k++) { sup_pass(&in, &o); CHECK(o.fatal != SF_RAIL_OVER); }      /* the count decays in between */
    /* but over-voltage most of the time is */
    sup_reset(); in = si();
    for (k = 0; k < 400 && o.fatal != SF_RAIL_OVER; k++) { in.rail_sat = k % 4 != 0; in.rail = in.rail_sat ? 4095 : 3836; sup_pass(&in, &o); }
    CHECK(o.fatal == SF_RAIL_OVER && k < 120);
    /* a short excursion is forgiven: the counter decays */
    sup_reset(); in = si(); in.rail = 3700; for (k = 0; k < 100; k++) sup_pass(&in, &o);
    in.rail = 3836; for (k = 0; k < 120; k++) sup_pass(&in, &o);
    in.rail = 3700; for (k = 0; k < 200; k++) sup_pass(&in, &o);
    CHECK(o.stop != STOP_RAIL);

    /* VCC over 5.0 V (a count under 976) for 20 passes in a row is fatal; a glitch is not */
    sup_reset(); in = si(); in.bandgap = 970;
    for (k = 0; k < 19; k++) { sup_pass(&in, &o); CHECK(o.fatal == SF_NONE); }
    sup_pass(&in, &o); CHECK(o.fatal == SF_VCC_HIGH);
    sup_reset(); in = si(); in.bandgap = 970; for (k = 0; k < 10; k++) sup_pass(&in, &o);
    in.bandgap = 1070; sup_pass(&in, &o); in.bandgap = 970; for (k = 0; k < 10; k++) { sup_pass(&in, &o); CHECK(o.fatal == SF_NONE); }

    /* the rail never up (under 3.5 V) with a good input: fatal after 10 s; with a low input or VCC it is the waiting STOP_*, not fatal */
    sup_reset(); in = si(); in.rail = 3000; sup_pass(&in, &o); CHECK(!o.rail_up);
    for (k = 1; k < 2199; k++) { sup_pass(&in, &o); CHECK(o.fatal != SF_NO_RAIL); }
    sup_pass(&in, &o); CHECK(o.fatal == SF_NO_RAIL);
    sup_reset(); in = si(); in.rail = 3000; in.vin = 600; for (k = 0; k < 3000; k++) { sup_pass(&in, &o); CHECK(o.fatal != SF_NO_RAIL); }
    CHECK(o.stop == STOP_VIN);
    sup_reset(); in = si(); in.rail = 3000; in.bandgap = 1230; for (k = 0; k < 3000; k++) { sup_pass(&in, &o); CHECK(o.fatal != SF_NO_RAIL); }
    sup_reset(); in = si(); sup_pass(&in, &o); CHECK(o.rail_up);

    /* fan: follows the thermistor, with hysteresis */
    sup_reset(); in = si(); in.adc0 = 1200; sup_pass(&in, &o); CHECK(o.fan);
    in.adc0 = 1400; sup_pass(&in, &o); CHECK(o.fan);
    in.adc0 = 1500; sup_pass(&in, &o); CHECK(!o.fan);
}

/* the user limits' gate (limits.h): a rise only when let, one count per pass; a cut brings the port down; a held port keeps its state */
static void t_gate(void)
{
    bench_t b; int n, d, jump = 0;
    bench_init(&b, 0, 42); attach(&b, 0, 3.9, 4000, 0.1);        /* a big cell: the voltage barely moves during the test */
    b.in.lim = 1; b.in.rise = 0; b.in.cut = NPORTS;
    run(&b, 2000);
    CHECK(b.out.state[0] == PS_CHARGE && b.out.duty[0] == 0 && b.out.held[0] == 2 && b.out.up[0]);   /* no room: it waits, output off */
    b.in.rise = 0xFF;
    for (n = 0, d = 0; n < 3000; n++) { step(&b); if (b.out.duty[0] > d + (d ? 1 : 2)) jump = 1; d = b.out.duty[0]; }
    CHECK(!jump && abs((int)b.out.i[0] - 42) <= 3 && b.out.up[0] == 0);       /* up one count per pass, no soft ramp after a hold */
    b.in.cut = 0; b.in.excess = 20;
    step(&b);
    CHECK(b.out.duty[0] < d && b.out.held[0] == 1);                              /* brought down */
    b.in.cut = NPORTS; b.in.rise = 0;
    run(&b, 400);
    CHECK(b.out.i[0] < 32 && b.out.state[0] == PS_CHARGE);                       /* and kept there */
    b.in.rise = 0xFF;
    run(&b, 400);
    CHECK(abs((int)b.out.i[0] - 42) <= 3);                                       /* let go: back at the setting */
    b.in.lim = 0;
    step(&b);
    CHECK(b.out.held[0] == 0);
    for (n = 0; n < 30 && b.out.duty[0]; n++) { b.in.lim = 1; b.in.rise = 0; b.in.cut = 0; b.in.excess = 255; step(&b); }
    CHECK(b.out.duty[0] == 0 && b.out.state[0] == PS_CHARGE);                    /* down to off, still CHARGE */

    /* a held port's tail timer stands still: a near-full reading and no current would otherwise end the charge; and it is not taken
       for a pulled cell */
    bench_init(&b, 0, 21); attach(&b, 0, 3.7, 400, 0.1);
    run(&b, 100);
    CHECK(b.out.state[0] == PS_CHARGE);
    b.ovr_v[0] = 3810; b.ovr_i[0] = 1; b.in.lim = 1; b.in.rise = 0; b.in.cut = NPORTS;
    run(&b, 9000);
    CHECK(b.out.state[0] == PS_CHARGE);
    b.in.lim = 0;                                                                 /* the same situation without the limits: rest test */
    run(&b, 9000);
    CHECK(b.out.state[0] != PS_CHARGE);
}

/* a cell pulled while charging: the loop winds the duty up and the pin follows it to the rail with no current; with the output off the
 * pin collapses.  It must be released within a couple of seconds, not after the 36 s tail timer */
static void t_pulled(void)
{
    bench_t b; int n;
    bench_init(&b, 0, 21); attach(&b, 0, 3.7, 400, 0.1);
    run(&b, 4000);
    CHECK(b.out.state[0] == PS_CHARGE && abs((int)b.out.i[0] - 21) <= 2);
    b.present[0] = 0;
    for (n = 0; n < 2000 && b.out.state[0] != PS_IDLE; n++) { b.ovr_v[0] = b.out.duty[0] > 0 ? 3830 : 0; step(&b); }
    CHECK(b.out.state[0] == PS_IDLE && n > 400 && n < 800);                         /* about 2 s + the rest */
    CHECK(b.out.duty[0] == 0);

    /* the pin of a pulled cell does not collapse at once: it falls over a few seconds with the output off, and the port must not
       start charging again from the middle of that (CHARGE / REST / CHARGE ...) but wait for it to read gone */
    bench_init(&b, 0, 21); attach(&b, 0, 3.7, 400, 0.1);
    run(&b, 4000);
    b.present[0] = 0;
    for (n = 0; n < 4000 && b.out.state[0] != PS_IDLE; n++) {
        b.ovr_v[0] = b.out.duty[0] > 0 ? 3830 : (uint16_t)(b.in.v_now[0] * 0.995);
        step(&b);
        CHECK(n < 700 || b.out.state[0] != PS_CHARGE);                                 /* charging once more after the first rest */
    }
    CHECK(b.out.state[0] == PS_IDLE && n < 1500);

    /* a cell is not mistaken for a pulled one while the soft ramp has not produced a current yet, nor when the limits hold it off */
    bench_init(&b, 0, 21); attach(&b, 0, 3.7, 400, 0.1);
    run(&b, 1000);
    CHECK(b.out.state[0] == PS_CHARGE);
    bench_init(&b, 0, 21); attach(&b, 0, 3.7, 400, 0.1);
    run(&b, 4000);
    for (n = 0; n < 30 && b.out.duty[0]; n++) { b.in.lim = 1; b.in.rise = 0; b.in.cut = 0; b.in.excess = 255; step(&b); }
    b.in.cut = NPORTS;
    run(&b, 2000);
    CHECK(b.out.state[0] == PS_CHARGE && b.out.duty[0] == 0);

    /* a pulled cell is found also while the limits are in force */
    bench_init(&b, 0, 42); attach(&b, 0, 3.7, 4000, 0.1);
    b.in.lim = 1; b.in.rise = 0xFF; b.in.cut = NPORTS;
    run(&b, 12000);
    CHECK(b.out.state[0] == PS_CHARGE && abs((int)b.out.i[0] - 42) <= 3);
    b.present[0] = 0;
    for (n = 0; n < 2000 && b.out.state[0] != PS_IDLE; n++) { b.ovr_v[0] = b.out.duty[0] > 0 ? 3830 : 0; step(&b); }
    CHECK(b.out.state[0] == PS_IDLE && n < 800);

    /* a real cell is unaffected: it keeps drawing its current for a long time */
    bench_init(&b, 0, 21); attach(&b, 0, 3.7, 4000, 0.1);
    run(&b, 20000);
    CHECK(b.out.state[0] == PS_CHARGE && abs((int)b.out.i[0] - 21) <= 2);
}

/* the presence test (2026-12-17): a cell taken out of a port at rest.  Its pin falls on its own for seconds (the screen showed the voltage
   sliding down); under the bleed load it collapses at once.  The port must be free within a few passes; a cell that stays in only gets
   those few passes of load, once */
static void t_pulled_rest(void)
{
    bench_t b; int n, pulses;
    double pin;
    /* DONE at storage, then pulled: the pin drains with a time constant of 2 s, at once under the bleed load */
    bench_init(&b, 3, 21); attach(&b, 0, 3.86, 40, 0.1);
    run(&b, 300);
    CHECK(b.out.state[0] == PS_FULL && b.out.sw[0] == 0);
    b.present[0] = 0; pin = 3.86;
    for (n = 0; n < 3000 && b.out.state[0] != PS_IDLE; n++) {
        pin = b.out.sw[0] ? 0 : pin * 0.99775;
        b.ovr_v[0] = (int)(pin / VPC);
        step(&b);
    }
    CHECK(b.out.state[0] == PS_IDLE && n < 30);                                     /* it was about 3 s (630 passes) */
    CHECK(b.out.sw[0] == 0 && b.out.duty[0] == 0);
    /* the same with no presence test it would take: the pin alone below 1.00 V */
    pin = 3.86;
    for (n = 0; n < 3000 && pin / VPC >= V_DEAD; n++) pin *= 0.99775;
    CHECK(n > 500);

    /* pulled while charging: no current for 2 s (T_OPEN), the rest test, then free at once */
    bench_init(&b, 0, 21); attach(&b, 0, 3.7, 400, 0.1);
    run(&b, 4000);
    b.present[0] = 0; pin = 0;
    for (n = 0; n < 4000 && b.out.state[0] != PS_IDLE; n++) {
        pin = b.out.duty[0] > 0 ? 3830 * VPC : b.out.sw[0] ? 0 : pin * 0.99775;
        b.ovr_v[0] = (int)(pin / VPC);
        step(&b);
    }
    CHECK(b.out.state[0] == PS_IDLE && n > 400 && n < 520);

    /* a cell that stays in: a sag below the hold window gets the load once, T_PRESENT passes, and the port goes on as before */
    bench_init(&b, 3, 21); attach(&b, 0, 3.86, 40, 0.1);
    run(&b, 300);
    CHECK(b.out.state[0] == PS_FULL);
    pulses = 0;
    for (n = 0; n < 300; n++) { b.ovr_v[0] = sup_target(VOLT_3_85) - 40; step(&b); pulses += b.out.sw[0]; }
    CHECK(pulses == 4 && b.out.state[0] == PS_FULL);
    b.ovr_v[0] = 0;
    run(&b, 300);
    CHECK(b.out.state[0] == PS_FULL && b.out.sw[0] == 0);
    for (n = 0; n < 300; n++) { b.ovr_v[0] = sup_target(VOLT_3_85) - 40; step(&b); pulses += b.out.sw[0]; }
    CHECK(pulses == 8);                                                             /* a new sag: tested again */
}

/* each port has its own current setting and can sit the run out */
static void t_per_port(void)
{
    bench_t b;
    bench_init(&b, 0, 21);
    attach(&b, 0, 3.7, 4000, 0.1); attach(&b, 1, 3.7, 4000, 0.1); attach(&b, 2, 3.7, 4000, 0.1);
    b.in.iset[1] = 42; b.in.en[2] = 0;
    run(&b, 16000);
    CHECK(b.out.state[0] == PS_CHARGE && abs((int)b.out.i[0] - 21) <= 2);
    CHECK(b.out.state[1] == PS_CHARGE && abs((int)b.out.i[1] - 42) <= 3);
    CHECK(b.out.state[2] == PS_IDLE && b.out.duty[2] == 0 && b.out.i[2] == 0);                 /* disabled: not even probed */
    b.in.en[2] = 1;
    run(&b, 16000);
    CHECK(b.out.state[2] == PS_CHARGE && abs((int)b.out.i[2] - 21) <= 2);
    b.in.en[0] = 0;                                                                              /* switched off mid-charge */
    run(&b, 50);
    CHECK(b.out.state[0] == PS_IDLE && b.out.duty[0] == 0 && b.out.state[1] == PS_CHARGE);
}

/* storage voltage: the rail holds the cell near the target, the current tapers and the rest test ends it in the window; even a
   high-resistance cell (big load rise) is not driven above the target */
static void t_storage(void)
{
    bench_t b; int k, full_at = -1;
    bench_init(&b, 2, 35);                                                          /* 3.80 V, 0.5 A */
    attach(&b, 0, 3.60, 40, 0.3);                                                   /* a high-resistance cell: big load rise */
    for (k = 0; k < 200000 && full_at < 0; k++) {
        step(&b);
        if (b.out.state[0] == PS_FULL) full_at = k;
    }
    CHECK(full_at > 0);
    CHECK(ocv(&b.cell[0]) > 3.76 && ocv(&b.cell[0]) < 3.85);                        /* at rest close to 3.80 V */
}

/* FULL: a cell that sags below the hold window is tested again; inside it nothing happens */
static void t_full_hold(void)
{
    bench_t b;
    bench_init(&b, 0, 21);
    attach(&b, 0, 4.19, 40, 0.1); run(&b, 20);
    CHECK(b.out.state[0] == PS_FULL);
    run(&b, 2000); CHECK(b.out.state[0] == PS_FULL);
    b.ovr_v[0] = T0 - 40; run(&b, 400); CHECK(b.out.state[0] == PS_FULL);           /* a short sag is ignored */
    run(&b, 200); CHECK(b.out.state[0] == PS_PROBE || b.out.state[0] == PS_CHARGE);
    bench_init(&b, 0, 21);
    attach(&b, 0, 4.19, 40, 0.1); run(&b, 20);
    b.ovr_v[0] = T0 + 60; run(&b, 600); CHECK(b.out.state[0] == PS_BLEED);          /* risen above it: bleed */
}

/* bleed: down to the target, then the rest test ends it in FULL */
static void t_bleed(void)
{
    bench_t b; int k, full_at = -1;
    bench_init(&b, 2, 21);                                                          /* 3.80 V storage */
    attach(&b, 0, 3.95, 20, 0.1);
    for (k = 0; k < 400000 && full_at < 0; k++) { step(&b); if (b.out.state[0] == PS_FULL) full_at = k; }
    CHECK(full_at > 0);
    CHECK(ocv(&b.cell[0]) > 3.76 && ocv(&b.cell[0]) < 3.84);
    run(&b, 20000); CHECK(b.out.state[0] == PS_FULL && b.out.sw[0] == 0);           /* and it stays there */
}

/* bleed with a series resistance: the bleed load pulls the reading far below the cell's own voltage, and the rest test must still end
   in FULL, not bleed again and again */
static void t_bleed_series(void)
{
    static const double R[] = { 0.05, 0.10, 0.25, 0.50 };
    int n;
    for (n = 0; n < 4; n++) {
        bench_t b; int k, enters = 0, full_at = -1, prev = PS_IDLE;
        bench_init(&b, 2, 21);
        attach(&b, 0, 3.95, 20, R[n]);
        for (k = 0; k < 200000; k++) {
            step(&b);
            if (b.out.state[0] == PS_BLEED && prev != PS_BLEED) enters++;
            if (b.out.state[0] == PS_FULL && full_at < 0) full_at = k;
            prev = b.out.state[0];
        }
        CHECK(full_at > 0 && enters <= 3);
        CHECK(b.out.state[0] == PS_FULL);
        CHECK(ocv(&b.cell[0]) > 3.78 && ocv(&b.cell[0]) < 3.87);
    }
}

/* the net counter against what the model's cell really took (coulombs): 873600 = 1 mAh */
static void t_counters(void)
{
    bench_t b; double q0, mah;
    bench_init(&b, 0, 28);
    attach(&b, 0, 3.70, 500, 0.10);
    q0 = b.cell[0].q;
    step(&b); CHECK(b.out.v_start[0] == 0 && b.out.net[0] == 0);                     /* probing: nothing yet */
    run(&b, 20000);
    mah = (b.cell[0].q - q0) / 3.6;
    CHECK(mah > 5 && fabs(b.out.net[0] / 873600.0 - mah) < 0.03 * mah);
    CHECK(fabs(b.out.v_start[0] * VPC - 3.70) < 0.03);
    CHECK(b.out.net[1] == 0 && b.out.v_start[1] == 0 && b.out.est[0] == 0);
    b.in.run = 0; chg_abort(); step(&b);                                               /* a stop keeps them ... */
    CHECK(b.out.net[0] / 873600.0 > 0.97 * mah && b.out.v_start[0] != 0);
    b.in.run = 1; chg_init(); step(&b);                                                /* ... a new run starts from zero */
    CHECK(b.out.net[0] < 1600 && b.out.v_start[0] == 0);
    run(&b, 2000); CHECK(b.out.net[0] > 0);
    b.present[0] = 0; run(&b, 10);                                                     /* the cell taken out */
    CHECK(b.out.net[0] == 0 && b.out.v_start[0] == 0);
}

static void t_counters_bleed(void)
{
    bench_t b; double q0, mah; int k;
    bench_init(&b, 2, 21);                                                             /* 3.80 V storage, a cell above it */
    attach(&b, 0, 3.95, 100, 0.10);
    q0 = b.cell[0].q;
    for (k = 0; k < 400000 && b.out.state[0] != PS_FULL; k++) step(&b);
    CHECK(b.out.state[0] == PS_FULL);
    mah = (q0 - b.cell[0].q) / 3.6;
    CHECK(mah > 1 && fabs(-b.out.net[0] / 873600.0 - mah) < 0.08 * mah);
    CHECK(b.out.est[0] == 1 && fabs(b.out.v_start[0] * VPC - 3.95) < 0.03);
}

/* a cell far above the rail holds it up while a port charges: nothing charges until it has bled down (WAIT) */
/* the counter stops at 999 mAh, in either direction, and does not wrap */
static void t_net_cap(void)
{
    bench_t b; int k;
    bench_init(&b, 0, 42);
    attach(&b, 0, 3.50, 4000, 0.10);
    for (k = 0; k < 1600000 && b.out.net[0] < CHG_NET_MAX; k++) step(&b);       /* 999 mAh at 0.6 A: 1.33 million passes */
    CHECK(b.out.net[0] == CHG_NET_MAX && chg_mah(b.out.net[0]) == 999);
    run(&b, 20000);
    CHECK(b.out.net[0] == CHG_NET_MAX && b.out.state[0] == PS_CHARGE);
}

/* custom build: no port charges above 0.6 A (chg.h CHG_ISET_MAX), whatever the setting asks for; the over-current cut follows the
   working current (2 x 42 + 7 iu), not the setting */
static void t_iset_cap(void)
{
    bench_t b; int n;
    CHECK(CHG_ISET_MAX == 42);
    bench_init(&b, 0, 91);                                       /* 1.3 A asked, as an old setting could */
    attach(&b, 0, 3.6, 400, 0.1);
    run(&b, 16000);
    CHECK(b.out.state[0] == PS_CHARGE && abs((int)b.out.i[0] - 42) <= 3 && b.out.want[0] == 42);
    for (n = 0; n < 16000; n++) { step(&b); CHECK(b.out.i[0] <= 45); }
    bench_init(&b, 0, 255);                                      /* any value */
    attach(&b, 0, 3.6, 400, 0.1);
    run(&b, 16000);
    CHECK(abs((int)b.out.i[0] - 42) <= 3 && b.out.want[0] == 42);
    /* a reading of 95 iu (1.4 A) on a port asked for 1.3 A: over 2 x 42 + 7 = 91, a fault after the persistence (200 passes) */
    bench_init(&b, 0, 91);
    attach(&b, 0, 3.7, 400, 0.1);
    run(&b, 16000);
    b.ovr_i[0] = 95;
    run(&b, 260);
    CHECK(b.out.state[0] == PS_FAULT && b.out.duty[0] == 0);
    /* and 88 iu is under it: no fault (the regulator pulls the duty down instead) */
    bench_init(&b, 0, 91);
    attach(&b, 0, 3.7, 400, 0.1);
    run(&b, 16000);
    b.ovr_i[0] = 88;
    run(&b, 400);
    CHECK(b.out.state[0] == PS_CHARGE);
}

/* ---- custom build: low cells, pre-charge, time limits ---- */
static void attach_any(bench_t *b, int p, double v0, double cap_mah, double r)   /* also below the curve's 2.5 V (it extrapolates) */
{
    double lo = -0.2, hi = 1.5;
    int n;
    b->cell[p].cap_c = cap_mah * 3.6; b->cell[p].r = r;
    for (n = 0; n < 60; n++) { b->cell[p].q = (lo + hi) / 2 * b->cell[p].cap_c; if (ocv(&b->cell[p]) < v0) lo = (lo + hi) / 2; else hi = (lo + hi) / 2; }
    b->present[p] = 1;
}

static void t_low(void)
{
    bench_t b; int n, flowed = 0, faults = 0;
    CHECK(V_LOW == 2276 && fabs(V_LOW * VPC - 2.5) < 0.001 && fabs(V_PRE * VPC - 3.0) < 0.001 && I_PRE == 7);
    /* a cell at 2.0 V: refused, after 2 s of a steady reading, and never a milliamp */
    bench_init(&b, 1, 42); attach_any(&b, 0, 2.0, 450, 0.1);
    for (n = 0; n < 3000; n++) { step(&b); if (b.amps[0] != 0 || b.out.duty[0] || b.out.sw[0]) flowed = 1; if (b.out.event[0] == CE_FAULT) faults++; }
    CHECK(!flowed && faults == 1);
    CHECK(b.out.state[0] == PS_FAULT && b.out.fault[0] == FR_LOW);
    /* when exactly: not before T_LOW passes of probing */
    bench_init(&b, 1, 42); attach_any(&b, 0, 2.3, 450, 0.1);
    for (n = 0; n < 3000 && b.out.state[0] != PS_FAULT; n++) step(&b);
    CHECK(n >= T_LOW && n < T_LOW + 20);
    run(&b, 100000);                                                              /* latched: it stays off */
    CHECK(b.out.state[0] == PS_FAULT && b.out.fault[0] == FR_LOW && b.amps[0] == 0);
    b.present[0] = 0; run(&b, 20);                                                /* taken out: the port is empty again */
    CHECK(b.out.state[0] == PS_IDLE && b.out.fault[0] == FR_NONE);
    attach(&b, 0, 3.7, 450, 0.1); run(&b, 4000);                                   /* and a good cell charges there */
    CHECK(b.out.state[0] == PS_CHARGE && abs((int)b.out.i[0] - 42) <= 3);
    /* the boundary: 2.49 V refused, 2.52 V taken (pre-charge) */
    bench_init(&b, 1, 42); attach_any(&b, 0, 2.49, 450, 0.1); run(&b, 1000);
    CHECK(b.out.state[0] == PS_FAULT && b.out.fault[0] == FR_LOW);
    bench_init(&b, 1, 42); attach_any(&b, 0, 2.52, 450, 0.1); run(&b, 1000);
    CHECK(b.out.state[0] == PS_CHARGE && b.out.pre[0]);
    /* 0.8 V: below the "no cell" line, the port reads empty (no fault, nothing) */
    bench_init(&b, 1, 42); attach_any(&b, 0, 0.8, 450, 0.1); run(&b, 3000);
    CHECK(b.out.state[0] == PS_IDLE && b.out.fault[0] == FR_NONE && b.amps[0] == 0);
    /* a stop clears it; a start refuses it again */
    bench_init(&b, 1, 42); attach_any(&b, 0, 2.0, 450, 0.1); run(&b, 1000);
    b.in.run = 0; run(&b, 5); CHECK(b.out.state[0] == PS_IDLE);
    b.in.run = 1; run(&b, 1000); CHECK(b.out.state[0] == PS_FAULT && b.out.fault[0] == FR_LOW);

    /* an empty port whose pin is still falling through 2.5 .. 1 V (a cell just pulled, the pin's charge leaking away): no refusal, no
       error beep; it reads empty once below 1 V.  0.2 vu a pass is 50 mV/s; anything faster than LOW_FALL in T_LOW is let go */
    {
        int r;
        static const double rate[] = { 2.0, 0.5, 0.2, 0.12 };
        for (r = 0; r < 4; r++) {
            double v = 2700;
            bench_init(&b, 1, 42);
            for (n = 0, faults = 0; n < 40000 && v > 0; n++) { v -= rate[r]; b.ovr_v[0] = v > 1 ? (int)v : 0; step(&b); if (b.out.event[0] == CE_FAULT) faults++; }
            run(&b, 20);
            CHECK(faults == 0 && b.out.state[0] == PS_IDLE);
        }
        /* a pin standing still in that range is taken for a dead cell: refused (it is never driven, so no harm) */
        bench_init(&b, 1, 42); b.ovr_v[0] = 1800; run(&b, 1000);
        CHECK(b.out.state[0] == PS_FAULT && b.out.fault[0] == FR_LOW && b.out.duty[0] == 0);
    }
}

static void t_precharge(void)
{
    bench_t b; int n, ok = 1, saw_pre = 0, oc;
    /* 2.7 V: 0.1 A until it reads 3.0 V, then its setting */
    bench_init(&b, 1, 42); attach_any(&b, 0, 2.7, 450, 0.1);
    for (n = 0; n < 200000 && (b.out.pre[0] || !saw_pre); n++) {
        step(&b);
        if (b.out.pre[0]) { saw_pre = 1; if (n > 3000 && (b.out.i[0] > I_PRE + 2 || b.out.want[0] != I_PRE)) ok = 0; }
        if (b.out.pre[0] && b.out.v[0] >= V_PRE + 3) ok = 0;
    }
    CHECK(saw_pre && ok && b.out.state[0] == PS_CHARGE);
    printf("  pre-charge from 2.7 V: %.1f s\n", n * 0.0045);
    run(&b, 4000);
    CHECK(!b.out.pre[0] && abs((int)b.out.i[0] - 42) <= 3 && b.out.want[0] == 42);
    run(&b, 200000);
    CHECK(!b.out.pre[0]);                                                          /* for the rest of the fill */
    /* the over-current fault follows the 0.1 A there: 2 x 7 + 7 = 21 iu (0.3 A) */
    bench_init(&b, 1, 42); attach_any(&b, 0, 2.6, 450, 0.1); run(&b, 3000);
    CHECK(b.out.pre[0]);
    b.ovr_i[0] = 24;
    for (oc = 0; oc < 400 && b.out.state[0] == PS_CHARGE; oc++) step(&b);
    CHECK(b.out.state[0] == PS_FAULT && b.out.fault[0] == FR_OC && oc >= 199 && oc <= 215);
    /* a cell that does not get to 3.0 V in 30 min of pre-charge (shorted inside: here a cell so big that 0.1 A does not move it) */
    bench_init(&b, 1, 42); attach_any(&b, 0, 2.7, 4000000, 0.1);
    for (n = 0; n < 3000; n++) step(&b);
    CHECK(b.out.pre[0]);
    for (n = 0; n < 4000 && b.out.state[0] == PS_CHARGE; n++) { b.in.sec = 1; step(&b); }   /* one second a pass */
    CHECK(b.out.state[0] == PS_FAULT && b.out.fault[0] == FR_PRE && n >= (int)T_PRE_MAX_S - 1 && n <= (int)T_PRE_MAX_S + 1 && b.out.duty[0] == 0);
    b.in.sec = 0;
    /* the same at the real pace, 1 s every 222 passes: 30 min */
    bench_init(&b, 1, 42); attach_any(&b, 0, 2.7, 4000000, 0.1);
    for (n = 0; n < 500000 && b.out.state[0] != PS_FAULT; n++) { b.in.sec = (uint8_t)(n % 222 == 0); step(&b); }
    b.in.sec = 0;
    CHECK(b.out.fault[0] == FR_PRE && fabs(n * 0.0045 / 60 - 30) < 0.5);
    /* from 3.0 V up: no pre-charge */
    bench_init(&b, 1, 42); attach_any(&b, 0, 3.05, 450, 0.1); run(&b, 4000);
    CHECK(!b.out.pre[0] && abs((int)b.out.i[0] - 42) <= 3);
}

static void t_time(void)
{
    bench_t b; int n, k, fulls = 0, top_ups = 0, charging = 0, beeps = 0, was = PS_IDLE;
    CHECK(T_CHG_MAX_S == 3u * 3600u && T_BLEED_MAX_S == 5u * 3600u && T_PRE_MAX_S == 30u * 60u);
    /* a cell that never fills (a big one): 3 h of charging, then FAULT, output off; one second a pass */
    bench_init(&b, 1, 42); attach(&b, 0, 3.7, 4000000, 0.1);
    run(&b, 4000);
    for (n = 0; n < 20000 && b.out.state[0] == PS_CHARGE; n++) { b.in.sec = 1; step(&b); }
    CHECK(b.out.state[0] == PS_FAULT && b.out.fault[0] == FR_TIME && b.out.event[0] == CE_FAULT && b.out.duty[0] == 0 && n == (int)T_CHG_MAX_S);
    b.in.sec = 1; run(&b, 1000);
    CHECK(b.out.state[0] == PS_FAULT && b.amps[0] == 0);                         /* latched */
    b.in.sec = 0;
    /* at the real pace: 3 h of passes (2.4 million), 1 s every 222 */
    bench_init(&b, 1, 42); attach(&b, 0, 3.7, 4000000, 0.1);
    for (n = 0; n < 2600000 && b.out.state[0] != PS_FAULT; n++) { b.in.sec = (uint8_t)(n % 222 == 0); step(&b); }
    b.in.sec = 0;
    CHECK(b.out.fault[0] == FR_TIME && fabs(n * 0.0045 / 3600 - 3.0) < 0.02);
    /* time held at zero by the input limits does not count; time with current does */
    bench_init(&b, 1, 42); attach(&b, 0, 3.7, 4000000, 0.1);
    run(&b, 4000);
    b.in.lim = 1; b.in.rise = 0; b.in.cut = 0; b.in.excess = 255;
    run(&b, 50);
    b.in.cut = NPORTS;
    for (n = 0; n < 30000; n++) { b.in.sec = 1; step(&b); }
    CHECK(b.out.state[0] == PS_CHARGE && b.out.held[0] == 2);                   /* 30000 "seconds" held with nothing flowing */
    b.in.lim = 0; b.in.sec = 0; run(&b, 2000);
    for (n = 0; n < 20000 && b.out.state[0] == PS_CHARGE; n++) { b.in.sec = 1; step(&b); }
    CHECK(b.out.fault[0] == FR_TIME && n > (int)T_CHG_MAX_S - 100 && n <= (int)T_CHG_MAX_S);
    b.in.sec = 0;
    /* the top-ups of the same cell count too: a cell that keeps losing charge in FULL is given up after 3 h of charging in all */
    bench_init(&b, 1, 42); attach(&b, 0, 4.0, 60, 0.1);
    for (n = 0; n < 3000000 && b.out.state[0] != PS_FAULT; n++) {
        b.in.sec = (uint8_t)(n % 5 == 0);                                       /* time runs fast here: 1 s every 5 passes */
        step(&b);
        if (b.out.state[0] == PS_CHARGE) charging++;
        if (b.out.event[0] == CE_FULL) beeps++;                                  /* the first fill only: a top-up is silent (2026-12-17) */
        if (b.out.state[0] == PS_FULL && was != PS_FULL) { b.cell[0].q -= 0.15 * b.cell[0].cap_c; fulls++; top_ups++; }   /* a leaking cell: 15 % gone after each fill */
        was = b.out.state[0];
    }
    b.in.sec = 0;
    printf("  leaking cell: %d fills, given up after %d s of charging in all\n", fulls, charging / 5);
    CHECK(b.out.fault[0] == FR_TIME && fulls >= 2 && top_ups >= 2 && abs(charging / 5 - (int)T_CHG_MAX_S) < 100);
    CHECK(beeps == 1);
    /* a new start gives a cell its 3 h again; so does putting a cell in */
    b.in.run = 0; run(&b, 3); b.in.run = 1; run(&b, 600);
    CHECK(b.out.state[0] != PS_FAULT);

    /* a bleed that does not bring the cell down (a huge full cell on a storage target): 5 h, then FAULT, the bleed switch off */
    bench_init(&b, 3, 42); attach(&b, 0, 4.15, 4000000, 0.1);
    run(&b, 100);
    CHECK(b.out.state[0] == PS_BLEED);
    for (n = 0; n < 30000 && b.out.state[0] == PS_BLEED; n++) { b.in.sec = 1; step(&b); }
    CHECK(b.out.state[0] == PS_FAULT && b.out.fault[0] == FR_BLEED && b.out.sw[0] == 0 && n == (int)T_BLEED_MAX_S);
    b.in.sec = 0;
    /* without real time (sec 0) nothing is counted: every other test here */
    bench_init(&b, 1, 42); attach(&b, 0, 3.7, 4000000, 0.1);
    run(&b, 30000);
    CHECK(b.out.state[0] == PS_CHARGE);
    /* the other ports are not affected by one port's limit */
    bench_init(&b, 1, 42); attach(&b, 0, 3.7, 4000000, 0.1); attach(&b, 1, 3.7, 400, 0.1);
    run(&b, 4000);
    for (n = 0; n < 11000; n++) { b.in.sec = (uint8_t)(n % 2 == 0); step(&b); }  /* port 1: 5500 s, port 0 too */
    for (k = 0; k < 2; k++) CHECK(b.out.state[k] != PS_FAULT);
    b.in.sec = 0;
}

static void t_mah(void)
{
    int32_t n;
    CHECK(chg_mah(0) == 0 && chg_mah(873599) == 0 && chg_mah(873600) == 1 && chg_mah(-873600) == -1 && chg_mah(-873599) == 0);
    CHECK(chg_mah(35 * 873600L + 12345) == 35 && chg_mah(-123 * 873600L - 1) == -123 && chg_mah(2000 * 873600L) == 2000);
    for (n = -2147483647L; n < 2147483647L - 7000000L; n += 6999999L) CHECK(chg_mah(n) == n / 873600L);
}

static void t_feeders(void)
{
    bench_t b; int k, charging_while_high = 0;
    double hi = sup_setpoint(2) * VPC + 0.45;                                          /* where a cell starts to matter */
    bench_init(&b, 2, 21);                                                             /* 3.80 V storage */
    attach(&b, 0, 4.30, 100, 0.10);                                                    /* a full cell, far above the rail */
    attach(&b, 1, 3.50, 400, 0.10);                                                    /* a low one that wants charging */
    run(&b, 60);
    CHECK(b.out.state[0] == PS_BLEED && b.out.state[1] == PS_WAIT && b.out.duty[1] == 0);
    for (k = 0; k < 400000 && b.out.state[1] == PS_WAIT; k++) {
        step(&b);
        if (b.out.state[1] == PS_CHARGE && b.out.v[0] * VPC > hi) charging_while_high = 1;
    }
    CHECK(b.out.state[1] != PS_WAIT && !charging_while_high);                          /* it went on once the high cell was down ... */
    CHECK(b.out.v[0] * VPC < sup_setpoint(2) * VPC + 0.47);                            /* ... below the feeder's threshold */
    run(&b, 800);
    CHECK(b.out.state[1] == PS_CHARGE && b.out.duty[1] > 0);

    /* a feeder arriving while a port charges: the port stops within a few passes, and starts again when it is gone */
    bench_init(&b, 2, 21);
    attach(&b, 1, 3.50, 400, 0.10);
    run(&b, 600);
    CHECK(b.out.state[1] == PS_CHARGE);
    attach(&b, 0, 4.30, 100, 0.10);                                                    /* a full cell is put in */
    run(&b, 6);
    CHECK(b.out.state[1] == PS_WAIT && b.out.duty[1] == 0);
    b.present[0] = 0; run(&b, 20);                                                     /* and taken out again */
    CHECK(b.out.state[1] == PS_REST || b.out.state[1] == PS_PROBE);
    run(&b, 600);
    CHECK(b.out.state[1] == PS_CHARGE);

    /* the 4.20 V target: no cell can be far enough above the rail, a full cell never makes anything wait */
    bench_init(&b, 0, 21);
    attach(&b, 0, 4.25, 100, 0.10); attach(&b, 1, 3.50, 400, 0.10);
    run(&b, 100);
    CHECK(b.out.state[1] == PS_CHARGE);
}

/* the feeder in WAIT itself (seen on the unit 2026-12-16: a night in WAIT, 4.33 V on port 6 and 3.82 V on port 2): a full cell that
   gets into a port as one to charge (swapped in while the port charged, or misread low at the probe by a contact that settles as it
   goes in) went CHARGE -> WAIT or straight to WAIT, and a WAIT port only waited for the feeder to come down, which nothing bled:
   every port waited for ever.  A waiting port above the window must go and bleed */
static void t_feeder_self(void)
{
    bench_t b; int k;
    double off = sup_setpoint(3) * VPC + 0.40;                                         /* the feeder lets go below this */

    /* swapped for a full cell while it charged */
    bench_init(&b, 3, 21);                                                             /* 3.85 V storage */
    attach(&b, 1, 3.70, 450, 0.10);
    attach(&b, 5, 3.60, 450, 0.10);
    run(&b, 600);
    CHECK(b.out.state[1] == PS_CHARGE && b.out.state[5] == PS_CHARGE);
    attach(&b, 5, 4.34, 450, 0.10);
    for (k = 0; k < 400000 && b.out.state[5] != PS_BLEED; k++) step(&b);
    CHECK(b.out.state[5] == PS_BLEED && k < 2000);                                     /* within a few seconds */
    for (k = 0; k < 400000 && (b.out.state[1] == PS_WAIT || b.out.v[5] * VPC > off); k++) step(&b);
    run(&b, 800);
    CHECK(b.out.state[1] == PS_CHARGE && b.out.duty[1] > 0);                           /* the low cell charges once it is down */

    /* a full cell put in while another feeder bleeds, read low at the probe: classified as one to charge, it waits */
    bench_init(&b, 3, 21);
    attach(&b, 0, 4.34, 450, 0.10);
    attach(&b, 1, 3.70, 450, 0.10);
    run(&b, 100);
    CHECK(b.out.state[0] == PS_BLEED && b.out.state[1] == PS_WAIT);
    attach(&b, 5, 4.34, 450, 0.10);
    b.ovr_v[5] = 3400;                                                                 /* 3.74 V while the contact settles */
    run(&b, 6);
    b.ovr_v[5] = 0;
    CHECK(b.out.state[5] == PS_WAIT);
    for (k = 0; k < 400000 && b.out.state[5] != PS_BLEED; k++) step(&b);
    CHECK(b.out.state[5] == PS_BLEED && k < 2000);
    for (k = 0; k < 400000 && b.out.state[1] == PS_WAIT; k++) step(&b);
    CHECK(b.out.state[1] != PS_WAIT && b.out.v[0] * VPC <= off + 0.01 && b.out.v[5] * VPC <= off + 0.01);
}

int main(void)
{
    t_sup(); t_idle_and_probe(); t_cc(); t_classify(); t_full_charge(); t_faults(); t_cut(); t_independent(); t_gate(); t_pulled(); t_pulled_rest(); t_per_port(); t_storage(); t_full_hold(); t_bleed(); t_bleed_series(); t_counters(); t_counters_bleed(); t_net_cap(); t_iset_cap(); t_low(); t_precharge(); t_time(); t_mah(); t_feeders(); t_feeder_self();
    return check_report("chg");
}
