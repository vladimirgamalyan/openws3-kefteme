/*
 * The charge logic on the 8051 simulator (make simtest).  The same scenarios are built twice: by gcc for the PC, and by SDCC for the
 * 8051, linked with the firmware's own object files (build/chg.rel, limits.rel, health.rel ...: the very machine code that is
 * flashed), and run by s51 (ucsim, in the build image).  Both print what the charger did; the two printouts must be equal, byte for byte.
 *
 * Why: the host tests are built by gcc and cannot see what SDCC makes of the C.  SDCC 4.6.0 has miscompiled this firmware twice
 * (buzz_busy; ui_fill, 2026-12-17: the screen showed noise), and C itself means some things differently with the 8051's 16-bit int.
 * Either kind of difference shows here as the first checkpoint that differs (its pass number says when).
 *
 * The cells are a small integer model, no floating point (both builds must compute exactly the same): a resting voltage over the
 * state of charge, a series resistance, a bleed load of 18 ohm, a rail that limits the current; a port with no cell reads its pin.
 * The capacities are a few mAh, so the bulk of a charge takes seconds of simulated time, not an hour; a current at or below the tail
 * threshold (I_TAIL) charges the cell at a slow, realistic rate instead, since the charger times its tail in real passes.  The rail follows
 * its setpoint, raised while a port measures its pack's resistance (chg_out_t.boost, as app.c does); it falls fast only under a load.
 * The scenarios (scen_* below) cover every state, every fault reason, the limiter in each regulation mode, the "all done" moment, the
 * time limits, the resistance measurement at storage, and the double beep and the melody once per pack per target (scen_again: stops
 * and new starts with finished packs); the PC build checks
 * that they do (cover(), stderr), so a change in the charger that skips a path is noticed.  Then a sweep of the pure functions.
 *
 * Output: per scenario "S name", every CHECK_EVERY passes "  pass hash" (a Fletcher sum of everything the charger, the limiter and
 * the "all done" moment put out, each pass, the voltage for the screen (chg_out_t.vshow) included), and at the end the state of each port.  The 8051 build writes it through ucsim's simulator
 * interface (xram 0xFFFF); which scenario to run comes in xram 0xFFFE (0 = all; s51 'set mem xram 0xfffe n'), so the Makefile can
 * run them in parallel.
 */
#include <stdint.h>
#include "chg.h"
#include "limits.h"
#include "health.h"
#include "tmr.h"
#include "autost.h"
#include "wdl.h"
#include "sup.h"
#include "cal.h"
#include "ctl.h"
#include "fmt.h"

#ifdef __SDCC
static volatile __xdata __at(0xFFFF) uint8_t sif;           /* ucsim's simulator interface: 'p' then a character prints it, 's' stops */
static volatile __xdata __at(0xFFFE) uint8_t sel;           /* the scenario to run, set by the runner before the start; 0 = all */
static void out_c(char c) { sif = 'p'; sif = (uint8_t)c; }
#define SELECTED (sel)
#else
#include <stdio.h>
#include <stdlib.h>
static int sel_host;
static void out_c(char c) { putchar(c); }
#define SELECTED ((uint8_t)sel_host)
#endif

#define CHECK_EVERY 500u                 /* passes between the printed hashes */

/* ---- output ---- */
static void out_s(const char *s) { while (*s) out_c(*s++); }
static void out_x(uint32_t v, uint8_t n) { while (n) { n--; out_c("0123456789abcdef"[(uint8_t)(v >> (4u * n)) & 15u]); } }
static void out_u(uint16_t v)
{
    char b[6];
    uint8_t n = 0;
    do { b[n++] = (char)('0' + v % 10u); v /= 10u; } while (v);
    while (n) out_c(b[--n]);
}
static void out_i(int16_t v) { if (v < 0) { out_c('-'); out_u((uint16_t)-v); } else out_u((uint16_t)v); }

/* ---- the hash: Fletcher, 16-bit sums of 16-bit words (a macro: a call per word would cost the 8051 more than the sums) ---- */
static uint16_t h1, h2;
#define hw(w) do { h1 += (uint16_t)(w); h2 += h1; } while (0)
#define hl(l) do { hw((uint32_t)(l)); hw((uint32_t)(l) >> 16); } while (0)

/* ---- what the scenarios reached, summed over all of them (the PC build checks it: cover()) ---- */
static uint16_t seen_st;                 /* bit: PS_* */
static uint8_t  seen_fr;                 /* bit: FR_* */
static uint8_t  seen_ev, seen_held, seen_lim, seen_misc;
static uint8_t  seen_show;               /* bit 0: a charging port's tile corrected (chg_out_t.vshow below the reading), bit 1: a bleeding one's (above) */
#ifndef __SDCC
static uint16_t n_full, n_done;          /* FULL events and "all done" moments since mark() (scen_again) */
static void need(int ok, const char *what);
#endif
enum { SL_ON = 1, SL_CUT = 2, SL_DENY = 4, SL_TRIP = 8, SL_BUDGET_V = 16 };
enum { SM_PRE = 1, SM_EST = 2, SM_IR = 4, SM_PULSE = 8, SM_ALLDONE = 16, SM_ACTIVE = 32, SM_PRESENCE = 64, SM_BOOST = 128 };

/* ---- the cells ---- */
#define MV(x)   ((uint16_t)((x) * 4096UL / 4500UL))
#define FULL_Q  (1L << 24)               /* state of charge: this = full (4.35 V at rest) */
/* the resting voltage over the state of charge (x = q >> 14: 1024 = full), close to the wear estimate's LiHV curve (health.c);
   segments of 2^OCV_SH[k] so the model needs no division */
static const CODE uint16_t OCV_X[8] = { 0, 32, 64, 128, 256, 512, 768, 1024 };
static const CODE uint8_t  OCV_SH[7] = { 5, 5, 6, 7, 8, 8, 8 };
static const CODE uint16_t OCV_V[8] = { MV(2500), MV(3300), MV(3600), MV(3730), MV(3790), MV(3900), MV(4080), MV(4350) };

/* the cells, one array per property: on the 8051 an array indexed by the port is cheap, a struct through a pointer or copied is not */
static uint8_t  c_on[NPORTS];            /* a cell is in */
static int32_t  c_q[NPORTS];             /* its charge, FULL_Q = full */
static int16_t  c_g[NPORTS];             /* q per iu per pass above I_TAIL: 3073 / capacity in 0.1 mAh (at least 10: 1 mAh), G_TAIL at or below */
static uint8_t  c_r16[NPORTS];           /* series resistance, vu per iu x16 (21 = 0.1 ohm) */
static uint8_t  c_leak[NPORTS];          /* self-discharge, q per pass */
static uint16_t c_fix[NPORTS];           /* > 0: the resting voltage is stuck here (a dead cell, a shorted one) */
static uint16_t c_pin[NPORTS];           /* no cell: what the pin reads: it drains over seconds, at once under the bleed load */
static uint16_t c_vf[NPORTS], c_if[NPORTS];   /* > 0: the voltage / current reading is forced (fault injection) */
#define G_TAIL  3

static uint16_t hw_duty[NPORTS];         /* what the outputs are driven with (app.c: hal_pwm, hal_sw), off while not running */
static uint8_t  hw_sw[NPORTS];
static chg_in_t cin;
static chg_out_t cout;
static uint8_t run, rail_hold, volt, nom, every_sec, alldone;
static uint16_t rnd, vin_src_mv, droop, n_pass, sec_div;    /* droop: what the input loses per iu the ports draw, 0.1 mV */
static uint16_t rail_v, load;                                 /* the rail (vu); what the ports drew on the last pass (iu) */

static uint16_t ocv_of(int32_t q)
{
    uint16_t x, v;
    uint8_t k;
    if (q < 0) q = 0;
    if (q >= FULL_Q) {                                       /* overcharged: 3.0 V more per full capacity */
        x = (uint16_t)((q - FULL_Q) >> 14 > 1000 ? 1000 : (q - FULL_Q) >> 14);
        v = OCV_V[7] + (uint16_t)(((uint32_t)x * 683u) >> 8);
        return v > 4095u ? 4095u : v;
    }
    x = (uint16_t)(q >> 14);
    for (k = 0; x >= OCV_X[k + 1]; k++) ;
    return OCV_V[k] + (uint16_t)(((uint32_t)(OCV_V[k + 1] - OCV_V[k]) * (x - OCV_X[k])) >> OCV_SH[k]);
}

static uint16_t noise(void)                                  /* xorshift, 16 bits */
{
    rnd ^= (uint16_t)(rnd << 7); rnd ^= (uint16_t)(rnd >> 9); rnd ^= (uint16_t)(rnd << 8);
    return rnd;
}

/* a cell of capacity cap (0.1 mAh, at least 10) resting at mv */
static void put_cell(uint8_t p, uint16_t mv, uint16_t cap, uint8_t r16)
{
    int32_t lo = 0, hi = FULL_Q + FULL_Q / 2, mid;
    uint8_t n;
    uint16_t v = MV(mv);
    for (n = 0; n < 26; n++) { mid = lo + (hi - lo) / 2; if (ocv_of(mid) < v) lo = mid; else hi = mid; }
    c_on[p] = 1; c_q[p] = lo; c_g[p] = (int16_t)(3073u / cap); c_r16[p] = r16;
    c_leak[p] = 0; c_fix[p] = 0; c_vf[p] = c_if[p] = 0;
}

static void pull_cell(uint8_t p) { c_on[p] = 0; c_pin[p] = cin.v_now[p]; }

/* the plant: what the ports read this pass, after the duties and switches of the last one */
static void plant(void)
{
    uint8_t p;
    uint16_t o, v, d, sum = 0;
    int16_t a, room;
    /* the rail: towards its setpoint (app.c rail_sp: raised while a port measures), up fast, down fast only under a load */
    v = cin.setpoint + (cout.boost ? MEAS_BOOST : 0);
    if (rail_v < v) rail_v = (uint16_t)(v - rail_v) > 25u ? rail_v + 25u : v;
    else if (rail_v > v) { d = load > 3u ? 60u : 2u; rail_v = (uint16_t)(rail_v - v) > d ? rail_v - d : v; }
    for (p = 0; p < NPORTS; p++) {
        a = 0;
        if (!c_on[p]) {
            if (hw_sw[p]) c_pin[p] = 0;                                       /* the bleed load: it collapses */
            else if (hw_duty[p]) c_pin[p] = rail_v - 10u;                     /* output on: the pin follows the rail */
            else c_pin[p] -= (c_pin[p] >> 9) + (c_pin[p] != 0);             /* off: it drains, about 2 s */
            v = c_pin[p];
        } else {
            o = c_fix[p] ? c_fix[p] : ocv_of(c_q[p]);
            if (hw_sw[p]) a = -(int16_t)(((o >> 4) * 17u) >> 8);             /* the bleed load, 18 ohm */
            else {
                a = (int16_t)((hw_duty[p] * 11u) >> 4);                         /* 0.69 iu a count ... */
                room = (int16_t)rail_v - (int16_t)o;                            /* ... as far as the rail lets, through 0.3 ohm in all */
                room = room > 0 ? room >> 2 : 0;
                if (a > room) a = room;
            }
            c_q[p] += (int16_t)(a * (a > I_TAIL || a < -I_TAIL ? c_g[p] : G_TAIL)) - c_leak[p];
            d = (uint16_t)(a < 0 ? -a : a) * c_r16[p] >> 4;
            v = a < 0 ? o - d : o + d;
            if (a > 0) sum += (uint16_t)a;
        }
        v += (noise() & 7u);
        v = v > 3u ? v - 3u : 0;
        cin.v_now[p] = v > 4095u ? 4095u : v;
        cin.i_now[p] = (a > 0 ? (uint16_t)a : 0) + (noise() & 1u);
        if (c_vf[p]) cin.v_now[p] = c_vf[p];
        if (c_if[p]) cin.i_now[p] = c_if[p];
    }
    load = sum;
    cin.rail = rail_v + (noise() & 3u) - 1u;
    /* the input: the source less its lead's drop at what the ports draw; ADC counts = mV x 61/400 - 1 (cal.c, close enough) */
    v = vin_src_mv - sum * droop / 10u;
    lim_in.vin = (uint16_t)(((v >> 2) * 39u >> 6) - 1u);
}

/* ---- one control pass, as app.c (limit_pass, charge_pass) ---- */
static void stop_run(void) { run = 0; chg_abort(); }

static void hash_pass(uint8_t hp)
{
    uint8_t k;
    for (k = 0; k < NPORTS; k++) {
        hw(cout.duty[k]); hw((uint16_t)(cout.sw[k] | cout.state[k] << 4 | cout.event[k] << 8 | cout.held[k] << 12));
        hw(cout.v[k]); hw(cout.i[k]); hw((uint16_t)(cout.want[k] | cout.up[k] << 8));
        hl((uint32_t)cout.net[k]); hw((uint16_t)(cout.est[k] | cout.fault[k] << 4 | cout.pre[k] << 8)); hw(cout.v_start[k]); hw(cout.ir[k]); hw(cout.vshow[k]);
#ifndef __SDCC                                               /* what was reached: only the PC build checks it */
        if (cout.event[k] == CE_FULL) n_full++;
        seen_st |= (uint16_t)(1u << cout.state[k]); seen_fr |= (uint8_t)(1u << cout.fault[k]);
        seen_ev |= (uint8_t)(1u << cout.event[k]); seen_held |= (uint8_t)(1u << cout.held[k]);
        if (cout.pre[k]) seen_misc |= SM_PRE;
        if (cout.est[k]) seen_misc |= SM_EST;
        if (cout.sw[k] && (cout.state[k] == PS_FULL || cout.state[k] == PS_REST)) seen_misc |= SM_PRESENCE;
        if (cout.ir[k]) seen_misc |= SM_IR;
        if (cout.state[k] == PS_CHARGE && cout.vshow[k] < cout.v[k]) seen_show |= 1;
        if (cout.state[k] == PS_BLEED && cout.vshow[k] > cout.v[k]) seen_show |= 2;
#endif
    }
    hw((uint16_t)(cout.any_active | hp << 1 | run << 2 | rail_hold << 3 | cout.boost << 4 | cout.pulse << 8)); hw(cin.rail); hw(cout.fresh);
#ifndef __SDCC
    if (hp) n_done++;
    if (cout.pulse) seen_misc |= SM_PULSE;
    if (cout.boost) seen_misc |= SM_BOOST;
#endif
    hw((uint16_t)(lim_out.on | lim_out.trip << 1 | lim_out.rise << 8)); hw((uint16_t)(lim_out.cut | lim_out.excess << 8));
    hw(lim_out.est_ma); hw(lim_out.budget); hw(lim_out.p_cur); hw(lim_out.p_vol); hw(lim_out.bcnt);
#ifndef __SDCC
    if (lim_out.on) seen_lim |= SL_ON;
    if (lim_out.cut < NPORTS) seen_lim |= SL_CUT;
    if (lim_out.on && lim_out.rise != 0xFF) seen_lim |= SL_DENY;
    if (lim_out.trip) seen_lim |= SL_TRIP;
    if (lim_out.p_vol < LIM_P_BIG) seen_lim |= SL_BUDGET_V;
    if (hp) seen_misc |= SM_ALLDONE;
    if (cout.any_active) seen_misc |= SM_ACTIVE;
#endif
}

static void one_pass(void)
{
    uint8_t k, hp = 0;
    plant();
    /* limit_pass */
    if (run && !rail_hold) {
        for (k = 0; k < NPORTS; k++) {
            lim_in.charging[k] = cout.state[k] == PS_CHARGE || (cout.pulse >> k & 1); lim_in.want[k] = cout.want[k];
            lim_in.v[k] = cout.v[k]; lim_in.i[k] = cout.i[k]; lim_in.up[k] = cout.up[k];
        }
        lim_in.rail = cin.rail;
        lim_pass();
        if (lim_out.trip) stop_run();
    } else lim_reset();
    cin.lim = lim_out.on; cin.rise = lim_out.rise; cin.cut = lim_out.cut; cin.excess = lim_out.excess;
    /* charge_pass */
    cin.sec = 0;
    if (every_sec) cin.sec = every_sec;
    else if (++sec_div >= 222u) { sec_div = 0; cin.sec = 1; }     /* 222 passes of 4.5 ms: a second */
    cin.tgt = sup_target(volt); cin.setpoint = sup_setpoint(volt); cin.run = run; cin.meas = volt == VOLT_3_85;
    for (k = 0; k < NPORTS; k++) { hw_duty[k] = 0; hw_sw[k] = 0; }    /* outputs_off */
    if (rail_hold) chg_cut();
    else {
        chg_pass(&cin, &cout);
        if (run) {
            for (k = 0; k < NPORTS; k++) { hw_duty[k] = cout.duty[k]; hw_sw[k] = cout.sw[k]; }
            hp = health_pass(&cout);
        }
    }
    if (hp) alldone = 1;
    hash_pass(hp);
}

/* ---- the scenario frame ---- */
static void start_run(void) { run = 1; chg_init(); lim_reset(); alldone = 0; }     /* as app.c: not health_start (power-up only) */

static void begin(const char *name, uint8_t v, uint8_t cur)
{
    uint8_t k;
    uint8_t *b = (uint8_t *)&cout;
    out_s("S "); out_s(name); out_c('\n');
    for (k = 0; k < sizeof cout; k++) b[k] = 0;              /* every scenario starts the same, whichever ran before it */
    rnd = 0xACE1u;
    for (k = 0; k < NPORTS; k++) {
        c_on[k] = 0; c_pin[k] = 0; hw_duty[k] = 0; hw_sw[k] = 0; cin.iset[k] = cur; cin.en[k] = 1;
    }
    volt = v; nom = 1;                                       /* nominal 10 mAh: the model's cells are a few mAh */
    lim_cfg.ilim = 0; lim_cfg.vmin = 0; lim_cfg.vcut = 0; lim_cfg.mode = LM_EQUAL;
    vin_src_mv = 5000; droop = 0; every_sec = 0; sec_div = 0; rail_hold = 0;
    cin.tgt = sup_target(v); cin.setpoint = sup_setpoint(v); cin.rail = cin.setpoint; rail_v = cin.setpoint; load = 0;
    h1 = h2 = 0; n_pass = 0;
    chg_boot(); health_start();                              /* power-up: no pack has a resistance or its beep from the scenario before */
    start_run();
}

static void step_to(uint16_t n)                              /* run the passes up to pass n */
{
    while (n_pass < n) {
        one_pass();
        if (++n_pass % CHECK_EVERY == 0) { out_s("  "); out_u(n_pass); out_c(' '); out_x(h2, 4); out_x(h1, 4); out_c('\n'); }
#ifdef SIM_TRACE                                             /* a PC build with -DSIM_TRACE=n: the ports every n passes, to stderr */
        if (n_pass % SIM_TRACE == 0) {
            uint8_t k;
            fprintf(stderr, "%5u", n_pass);
            for (k = 0; k < NPORTS; k++) fprintf(stderr, " | %u %4u %2u %3u", cout.state[k], cout.v[k], cout.i[k], cout.duty[k]);
            fprintf(stderr, "\n");
        }
#endif
    }
}

static void end(void)
{
    uint8_t k;
    out_s("  end "); out_u(n_pass); out_c(' '); out_x(h2, 4); out_x(h1, 4); out_s(alldone ? " alldone\n" : "\n");
    for (k = 0; k < NPORTS; k++) {
        out_s("  p"); out_u(k); out_s(" st "); out_u(cout.state[k]); out_s(" fr "); out_u(cout.fault[k]);
        out_s(" v "); out_u(cout.v[k]); out_s(" mah "); out_i(chg_mah(cout.net[k])); out_s(" ir "); out_u(cout.ir[k]);
        out_c('\n');
    }
}

/* ---- the scenarios ---- */

/* LiHV charge to 4.35 V at 0.6 A: a cell from low (wear estimate), a pre-charge, one already full, a worn one, one put in and pulled
   while charging, an empty port; all done in the end */
static void scen_lihv(void)
{
    begin("lihv", VOLT_4_35, 41);
    put_cell(1, 3450, 15, 21);
    put_cell(2, 2800, 15, 30);
    put_cell(3, 4340, 15, 21);
    put_cell(4, 3700, 12, 70);
    step_to(800);
    put_cell(5, 3900, 15, 21);
    step_to(1500);
    pull_cell(5);                                            /* pulled while charging: no current, the rest test, then gone */
    step_to(13000);
    end();
}

/* storage at 3.85 V: a feeder far above the rail (the others wait), cells to bleed, one to charge, one in the window that leaks and is
   topped up, a pin with no cell falling from 2 V, a done cell taken out (the presence test) */
static void scen_storage(void)
{
    begin("storage", VOLT_3_85, 41);
    put_cell(0, 4380, 20, 21);
    put_cell(1, 4100, 20, 21);
    put_cell(2, 3600, 20, 21);
    put_cell(3, 3855, 20, 21); c_leak[3] = 255;
    put_cell(4, 3300, 20, 42);
    c_pin[5] = MV(2000);
    step_to(7000);
    pull_cell(1);
    step_to(12000);
    end();
}

/* the limiter: MAX IN AMPS 1.0 A against six cells in each regulation mode, then MIN IN VOLTS smooth on a weak source, then cut */
static void scen_limits(void)
{
    uint8_t k;
    begin("limits", VOLT_4_35, 42);
    for (k = 0; k < NPORTS; k++) put_cell(k, (uint16_t)(3500u + 60u * k), 120, (uint8_t)(15u + 4u * k));
    lim_cfg.ilim = 10;
    step_to(2500);
    lim_cfg.mode = LM_BY_CH;
    step_to(4000);
    lim_cfg.mode = LM_BY_VHIGH;
    step_to(5500);
    lim_cfg.ilim = 0; lim_cfg.vmin = 100; vin_src_mv = 5200; droop = 42;     /* a 5.0 V floor on a 5.2 V source through 0.3 ohm */
    step_to(8000);
    lim_cfg.vcut = 1;                                                /* the floor as a cut: the run stops */
    step_to(9000);
    end();
}

/* the faults: over-current, over-voltage while charging, a dead cell refused, a rail pause, a stop and a new start, a cell over 4.40 V
   while bleeding */
static void scen_faults(void)
{
    begin("faults", VOLT_4_35, 35);
    put_cell(0, 3700, 60, 21);
    put_cell(1, 3700, 60, 21);
    put_cell(2, 3700, 60, 21);
    put_cell(3, 4380, 2000, 21);                             /* above the window: it bleeds, for long */
    put_cell(4, 2200, 60, 21); c_fix[4] = MV(2200);      /* below 2.5 V: refused */
    step_to(600);
    c_if[0] = 100;                                           /* over-current */
    step_to(1000);
    c_if[0] = 0;
    c_vf[1] = MV(4450);                                   /* over-voltage while charging */
    step_to(1300);
    c_vf[1] = 0;
    c_vf[3] = MV(4420);                                   /* over 4.40 V while bleeding */
    step_to(1350);
    c_vf[3] = 0;
    rail_hold = 1;                                           /* the rail out of band: a pause */
    step_to(1500);
    rail_hold = 0;
    step_to(2200);
    stop_run();                                              /* the user stops ... */
    step_to(2400);
    pull_cell(0); pull_cell(1); pull_cell(3);
    step_to(2450);
    put_cell(0, 3700, 60, 21);
    start_run();                                             /* ... and starts again */
    step_to(4000);
    end();
}

/* the time limits, with the clock running fast (seconds per pass): pre-charge (30 min), charging (3 h), bleeding (5 h) */
static void scen_time(void)
{
    begin("time", VOLT_3_85, 41);
    put_cell(0, 2800, 2000, 21); c_fix[0] = MV(2800);    /* shorted inside: it never gets to 3.0 V */
    put_cell(1, 3500, 2000, 21);
    put_cell(2, 4200, 2000, 21); c_fix[2] = MV(4200);    /* a bleed that does not bring it down */
    every_sec = 50;
    step_to(1000);
    end();
}

/* run until port p is in a pulse (or the pass limit) */
static void until_pulse(uint8_t p, uint16_t limit) { while (!(cout.pulse >> p & 1) && n_pass < limit) step_to(n_pass + 1); }

/* the pack's resistance at storage (chg.h), time running fast while the packs wait: four packs due while a fifth charges (none measured
   meanwhile; it is taken out), then measured in turn: 0.1 and 0.3 ohm, one of 0.7 ohm over the pulse's bound (given up, no fault), one
   pulled during its pulse; a pack put in then waits in its test until the pulse is over; then a new target (the results kept) */
static void scen_ir(void)
{
    begin("ir", VOLT_3_85, 41);
    put_cell(0, 3850, 200, 21);
    put_cell(1, 3850, 200, 63);
    put_cell(2, 3600, 200, 21);
    put_cell(3, 3850, 200, 150);
    put_cell(5, 3850, 200, 21);
    step_to(1500);
    every_sec = 10;                                          /* 700 s of DONE: due (MEAS_WAIT_S), but one port charges */
    step_to(1570);
    every_sec = 0;
    step_to(1800);
    pull_cell(2);                                            /* the one charging taken out: now the others are measured */
    until_pulse(5, 9000);
    put_cell(4, 3700, 200, 21);                              /* it would charge: it waits in its test */
    step_to(n_pass + 300);
    pull_cell(5);                                            /* pulled during its pulse */
    step_to(n_pass + 2500);
    stop_run(); volt = VOLT_4_35; start_run();               /* a new target: the packs stay, and their results */
    step_to(n_pass + 1500);
    end();
}

/* the FULL events and "all done" moments counted from here on; then what they must be (the PC build checks it) */
static void mark(void)
{
#ifndef __SDCC
    n_full = n_done = 0;
#endif
}
static void expect(uint8_t full, uint8_t done, const char *what)
{
#ifndef __SDCC
    if (n_full != full || n_done != done) fprintf(stderr, "sim_chg: %u FULL events, %u all-done (want %u, %u)\n", n_full, n_done, full, done);
    need(n_full == full && n_done == done, what);
#else
    (void)full; (void)done; (void)what;
#endif
}

/* the double beep and the melody once per pack per target (chg.h, health.h; 2026-12-27): three packs done, then a stop in which one
   sags (topped up after the new start), more stops and starts, a port disabled and enabled again: nothing; a pack taken out and put
   back (in the window): its beep, no melody (no work); a new target (storage): every pack's beep and the melody, then a stop and a
   start there: nothing */
static void scen_again(void)
{
    begin("again", VOLT_4_35, 41);
    put_cell(0, 4000, 15, 21);
    put_cell(1, 4340, 15, 21);
    put_cell(2, 4100, 15, 21);
    mark();
    step_to(11000);
    expect(3, 1, "three packs done: three beeps, one melody");
    mark();
    stop_run(); c_q[2] -= FULL_Q / 40; step_to(11100); start_run();   /* a stop (the input low, the host); a pack sags meanwhile: */
    step_to(21500);                                                    /* topped up after the new start */
    stop_run(); step_to(21550); start_run();                 /* again */
    step_to(22000);
    cin.en[1] = 0; step_to(22100); cin.en[1] = 1;           /* a port sat out and back */
    step_to(22500);
    expect(0, 0, "stops and new starts, a top-up, a port disabled: silent");
    mark();
    pull_cell(1); step_to(22800);
    put_cell(1, 4340, 15, 21);                               /* the same pack put back: new */
    step_to(23100);
    expect(1, 0, "a pack put back done: its beep, no melody");
    mark();
    stop_run(); volt = VOLT_3_85; step_to(23150); start_run();     /* a new target: every pack again */
    step_to(27500);
    expect(3, 1, "a new target: every pack's beep and the melody");
    mark();
    stop_run(); step_to(27550); start_run();
    step_to(28000);
    expect(0, 0, "a stop at storage: silent");
    end();
}

/* ---- the pure functions, swept ---- */
static char sbuf[12];
static void hs(uint8_t n) { uint8_t k; hw(n); for (k = 0; k < n; k++) hw((uint8_t)sbuf[k]); }
static void sweep_end(const char *name) { out_s("  "); out_s(name); out_c(' '); out_x(h2, 4); out_x(h1, 4); out_c('\n'); h1 = h2 = 0; }

static void scen_pure(void)
{
    uint16_t a, b, c;
    int32_t n;
    uint32_t t;
    char tb[8];
    out_s("S pure\n");
    h1 = h2 = 0;
    for (n = -CHG_NET_MAX - 1000; n <= CHG_NET_MAX + 1000; n += 77777L) hw((uint16_t)chg_mah(n));
    hw((uint16_t)chg_mah(0)); hw((uint16_t)chg_mah(CHG_NET_PER_MAH - 1)); hw((uint16_t)chg_mah(CHG_NET_PER_MAH)); hw((uint16_t)chg_mah(-CHG_NET_PER_MAH));
    sweep_end("chg_mah");
    for (a = 0; a <= 1000; a += 7) hl(tmr_lead_ms(a));                    /* the timer (tmr.h): its 32-bit times near the ms wrap */
    sweep_end("tmr_lead");
    for (a = 0; a < 256; a += 5) hw(tmr_valid_h((uint8_t)a));
    /* the edit mode: opened every 61 steps of 0.7 s (at a stored value valid or not), stepped for 7 s (up, down, or in turns, by the
       cycle), then held right (applied), held left (off) 2.8 s after the last tap, or left alone 5 s (closed with nothing applied), by the cycle in turns, and
       sometimes held right on what runs; set, cleared, unchanged in turn, across the ms wrap */
    tmr_off(); tmr_edit = 0; tmr_val = 0;                                  /* everything the sweep reads, before the first open */
    for (a = 0; a < 700; a++) {
        t = 0xFFFF0000UL + (uint32_t)a * 700UL;
        b = a % 61; c = a / 61;
        if (!b) tmr_edit_open((uint8_t)(a / 3), t);
        else if (b < 12 && !(b & 1)) tmr_edit_step((uint8_t)(c % 3 == 0 ? 1 : c % 3 == 1 ? 0 : (b >> 1) & 1), t);
        else if (b == 14 && c % 4 == 0) hw(tmr_edit_apply(t));
        else if (b == 14 && c % 4 == 1) hw(tmr_edit_off());
        else if (b == 15 && c % 4 == 3) { hw(tmr_edit_apply(t)); tmr_edit_open(0, t + 1); hw(tmr_edit_apply(t + 2)); }
        hw(tmr_edit_pass(t)); hw(tmr_edit); hw(tmr_val); hw(tmr_hours); hw(tmr_charge); hw(tmr_left_min(t + 1)); hw(tmr_show(t));
    }
    sweep_end("tmr_edit");
    tmr_off(); tmr_edit_open(5, 0xFFF00002UL - 1000UL); hw(tmr_edit_apply(0xFFF00002UL));     /* 5 h from 0xFFF00002 */
    for (t = 0; t <= 5 * 3600000UL + 60000UL; t += 37000UL) {
        hw(tmr_pass(0xFFF00002UL + t, (uint16_t)(300 + t / 100000UL))); hw(tmr_left_min(0xFFF00002UL + t)); hw(tmr_show(0xFFF00002UL + t));
        hw(tmr_charge); hw(tmr_hours);
    }
    sweep_end("tmr_run");
    /* automatic storage (autost.h): 900 passes 37 min apart from just before the ms wrap; the ports by a cycle of 97 passes (two
       packs done, one put in and charged every other cycle, a top-up, a bleed, a fault every third cycle, the charger emptied every
       fifth), a touch now and then, the rest of the condition on and off */
    as_touch(0xFFF00000UL);
    for (a = 0; a < 900; a++) {
        t = 0xFFF00000UL + (uint32_t)a * 2220000UL;
        b = a % 97; c = a / 97;
        cout.state[0] = PS_FULL;
        cout.state[1] = b == 40 ? PS_PROBE : b >= 41 && b <= 43 ? PS_CHARGE : b == 44 ? PS_REST : PS_FULL;
        cout.state[2] = !(c & 1) ? PS_IDLE : !b ? PS_PROBE : b <= 3 ? PS_CHARGE : PS_FULL;
        cout.state[3] = c % 3 == 2 ? PS_FAULT : PS_IDLE;
        cout.state[4] = b >= 60 && b <= 62 ? PS_BLEED : b == 63 ? PS_WAIT : PS_IDLE;
        cout.state[5] = PS_IDLE;
        if (c % 5 == 4) for (b = 0; b < NPORTS; b++) cout.state[b] = PS_IDLE;
        if (a % 97 == 70 && c % 3 == 0) as_touch(t);
        b = as_ports(&cout, t); hw(b);
        hw(as_pass(t, (uint8_t)(b && (a / 13) % 4 != 3))); hw(as_quiet);
    }
    sweep_end("autost");
    /* the watchdog loop lockout (wdl.h): 700 boots about 21 min apart from just before the ms wrap, by a cycle of 11 (a power-up, four
       watchdog resets, one with a guard byte spoilt), each followed by a pass up to 6.1 h later (the decay now and then) */
    {
        static wdl_keep_t wk;
        for (a = 0; a < 700; a++) {
            t = 0xFFF00000UL + (uint32_t)a * 1234567UL;
            b = a % 11;
            if (b == 0) hw(wdl_boot(&wk, 0, t));
            else if (b == 7) { ((uint8_t *)&wk)[a & 3] ^= (uint8_t)(a | 1); hw(wdl_boot(&wk, 1, t)); }
            else if (b == 3 || b == 4 || b == 5 || b == 9) hw(wdl_boot(&wk, 1, t));
            wdl_pass(&wk, t + (uint32_t)(a % 23) * 1000000UL);
            hw(wdl_count); hw((uint16_t)(wk.magic | wk.count << 8)); hw((uint16_t)(wk.ncount | wk.nmagic << 8));
        }
    }
    sweep_end("wdl");
    for (a = 0; a < 1500; a += 7) { tb[4] = tb[5] = 0; fmt_hm(tb, a);       /* a short one leaves tb[5] as it was */ hw((uint16_t)(tb[0] | tb[1] << 8)); hw((uint16_t)(tb[2] | tb[3] << 8)); hw((uint16_t)(tb[4] | tb[5] << 8)); }
    sweep_end("fmt_hm");
    for (b = 0, a = 0; a < 30000u; a += 7) { b = vin_hold(b, (uint16_t)(a ^ (a >> 3 & 0x3F))); hw(b); }
    sweep_end("vin_hold");
    for (a = 0; a <= PWM_PERIOD + 20; a += 7) for (b = 0; b <= 95; b += 5) for (c = 0; c <= 120; c += 3)
        hw((uint16_t)ctl_port_step((int16_t)a, (int16_t)b, (int16_t)c));
    for (n = -70000L; n <= 70000L; n += 333) hw((uint16_t)ctl_clamp_duty(n));
    sweep_end("ctl");
    for (a = 0; a < 16400u; a += 251) for (b = 0; b < 16400u; b += 509) hw(chg_r_mohm(a, b));
    sweep_end("chg_r_mohm");
    for (a = 0; a < 6; a++) { hw(sup_target((uint8_t)a)); hw(sup_setpoint((uint8_t)a)); hw(sup_volt_allowed((uint8_t)a)); hw(sup_volt_toggle((uint8_t)a)); }
    for (a = 0; a < 256; a++) { hw(ilim_step((uint8_t)a, 0)); hw(ilim_step((uint8_t)a, 1)); hw(vmin_step((uint8_t)a, 0)); hw(vmin_step((uint8_t)a, 1)); }
    sweep_end("sup_limits");
    for (a = 0; a <= 4095; a += 3) { hw(cal_port_mv(a)); hw(cal_port_ma(a)); hw(cal_vin_mv(a)); }
    for (a = 0; a < 65000u; a += 251) hw(cal_ma_to_port(a));
    for (a = 0; a < 256; a++) { hw(cal_set_to_ma((uint8_t)a)); hw(cal_cur_valid((uint8_t)a)); hw(cal_cur_clamp((uint8_t)a)); hw(cal_ma_step_up((uint8_t)a)); }
    sweep_end("cal");
    for (a = 0; a < 65000u; a += 409) { hs(fmt_v2(sbuf, a)); hs(fmt_vin(sbuf, a)); hs(fmt_v1(sbuf, a)); hs(fmt_a1(sbuf, a)); hs(fmt_a2(sbuf, a)); hs(fmt_u(sbuf, a)); }
    for (a = 0; a < 65500u; a += 1311) for (b = 0; b <= 4095; b += 91) hw(vdisp_mean(a, b));
    for (a = 0; a < 5000; a += 10) for (b = 0; b < 5000; b += 97) hw(vdisp_hold(a, b));
    for (a = 0; a < 65500u; a += 7) hw(vdisp_vu(a));
    sweep_end("fmt");
}

typedef void (*scen_f)(void);
static const CODE scen_f SCEN[] = { scen_lihv, scen_storage, scen_limits, scen_faults, scen_time, scen_ir, scen_again, scen_pure };
#define NSCEN (sizeof SCEN / sizeof SCEN[0])

#ifndef __SDCC
static int fails;
static void need(int ok, const char *what) { if (!ok) { fprintf(stderr, "sim_chg: the scenarios no longer reach: %s\n", what); fails++; } }
/* the scenarios must still take the charger everywhere: else an equal printout proves little */
static void cover(void)
{
    uint8_t s;
    for (s = PS_IDLE; s <= PS_WAIT; s++) { char m[32]; snprintf(m, sizeof m, "state %u", s); need(seen_st >> s & 1, m); }
    for (s = FR_OC; s <= FR_BLEED; s++) { char m[32]; snprintf(m, sizeof m, "fault reason %u", s); need(seen_fr >> s & 1, m); }
    need(seen_ev >> CE_FULL & 1, "a FULL event"); need(seen_ev >> CE_FAULT & 1, "a FAULT event");
    need(seen_held >> 1 & 1, "a port held by the limits"); need(seen_held >> 2 & 1, "a port held at no current");
    need(seen_lim & SL_ON, "the limiter on"); need(seen_lim & SL_CUT, "a port cut"); need(seen_lim & SL_DENY, "a rise denied");
    need(seen_lim & SL_TRIP, "the MIN IN VOLTS cut"); need(seen_lim & SL_BUDGET_V, "the MIN IN VOLTS budget");
    need(seen_misc & SM_PRE, "the pre-charge"); need(seen_misc & SM_EST, "a bleed in the count");
    need(seen_misc & SM_ALLDONE, "the all-done moment"); need(seen_misc & SM_ACTIVE, "an active port");
    need(seen_misc & SM_PRESENCE, "the presence test");
    need(seen_misc & SM_BOOST, "the rail raised for a measurement"); need(seen_misc & SM_PULSE, "a measuring pulse");
    need(seen_misc & SM_IR, "a resistance measured");
    need(seen_show & 1, "a charging pack's own voltage on the tile"); need(seen_show & 2, "a bleeding pack's own voltage on the tile");
}
#endif

#ifdef __SDCC
void main(void)
#else
int main(int argc, char **argv)
#endif
{
    uint8_t s;
#ifndef __SDCC
    if (argc > 1) sel_host = atoi(argv[1]);
#endif
    out_s("BEGIN\n");
    for (s = 0; s < NSCEN; s++) if (!SELECTED || SELECTED == s + 1) SCEN[s]();
    out_s("END\n");
#ifdef __SDCC
    sif = 's';
    for (;;) ;
#else
    if (!SELECTED) cover();
    return fails ? 1 : 0;
#endif
}
