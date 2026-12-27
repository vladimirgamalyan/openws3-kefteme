/*
 * Per-port charge controller.  Pure integer logic: no hardware, time = number of control passes (4.5 ms).
 *
 * Thresholds are in the units of the ADC readings (adc.h): port voltage in 4.5 V/4096 (1.0986 mV), current in 1/68.25 A, and
 * are named after what they mean.
 *
 * Per port the state is:
 *   IDLE    no cell (V < 1.00 V) or not running                         duty 0, switch low
 *   PROBE   output off, settle, classify the cell                        duty 0, switch low
 *   CHARGE  constant current with soft ramp; ends in the rest test: after the tail (the rail sits just above the target, so it holds the
 *           cell there and the current tapers), or with no current at all for 2 s (a pulled cell)
 *   REST    output off for ~1 s, then the rest voltage decides like a probe (an empty port reads below 1 V and is released)
 *   WAIT    a cell somewhere is far above the rail (feeder, below): no port charges until it has bled down; output off
 *   FULL    cell inside the target window; watched: below it for 2 s = test again, above it = bleed
 *           (FULL and REST: a reading that suddenly falls gets the bleed load for 4 passes, the presence test: the pin of a pulled cell
 *           collapses under it at once, so the port is free at once and not after seconds of the pin draining away)
 *   BLEED   cell above the target: switch HIGH (discharge path) down to the target, then the rest test
 *   FAULT   latched, the output off; cleared only by removing the cell or stopping.  Why (chg_out_t.fault): over-current, over-voltage,
 *           and in this custom build a cell resting below 2.5 V (refused), the charge or pre-charge time limit, the bleed time limit
 *
 * Custom build, cells low or slow (README.md):
 *   - a cell resting below 2.5 V (V_LOW) is never charged: FAULT (FR_LOW), confirmed over T_LOW of a steady reading first, so a pin
 *     with no cell, still falling towards 0 V, is not taken for one (it reads below 1.00 V soon and the port is empty again);
 *   - from 2.5 to 3.0 V (V_PRE) it charges at 0.1 A (I_PRE) until it reads 3.0 V, then at its setting: the pre-charge; a cell that
 *     has not got there in 30 min (T_PRE_MAX_S) is shorted inside: FAULT (FR_PRE);
 *   - 3 hours of charging per cell (T_CHG_MAX_S), top-ups included, counted only while it charges (not while a limit holds it with no
 *     current): FAULT (FR_TIME); 5 hours of bleeding (T_BLEED_MAX_S): FAULT (FR_BLEED).  The time comes in chg_in_t.sec (real time,
 *     from the app's tick counter); every limit starts again for a new cell, or at a new start.
 *
 * Custom build, the pack's internal resistance (README.md "Internal resistance", 2026-12-17): a port DONE (FULL) at the storage target
 * for MEAS_WAIT_S (1 min) on end, while the app allows it (chg_in_t.meas: the 3.85 V target), measures its pack once with a short charge pulse.
 * The pulse is a part of FULL: the port publishes PS_FULL all through it (no event, no count, nothing for the UI or the "all done"
 * moment to see), and only chg_out_t.pulse / boost tell the app what it must do for it.  The phases (port_t.mp in chg.c):
 *   REST    output off, about 1 s: the resting voltage V0 is averaged; meanwhile the app raises the rail (chg_out_t.boost) by MEAS_BOOST,
 *           from the storage setpoint, 15 mV above the cell, to the 4.35 V charge setpoint: without that room no current could flow
 *   DRIVE   the charge path (soft ramp, then the current loop, the limits' gate, the over-current fault) at I_MEAS (0.5 A) whatever the
 *           setting; once the current has been steady (90 % of it, not held) for a second, V - V0 and I are averaged: R = dV / I
 *   UNWIND  the rail back down (boost off) while the port still draws, which pulls the rail down with it; then the output off
 *   SETTLE  FULL again; for MEAS_SETTLE_S a reading above the hold window is not bled (the pack relaxes after the pulse)
 * One port at a time, and only when no port charges or waits (a raised rail would be their voltage limit); while a pulse runs, a port
 * that would start charging stays in its test or rest.  The pulse ends early, with no fault and no result, above the target +
 * MEAS_V_MAX, after T_M_GIVE_UP, or when the app no longer allows it; a port with no result tries again after MEAS_RETRY_S more of FULL
 * (a pack that has had a try waits the longer time: a pack too high for the bound would otherwise raise the rail every minute).
 * The result (chg_out_t.ir, mOhm) stays with the pack: forgotten when the port reads no cell, not when the target changes.
 *
 * Custom build, the voltage on the tile (chg_out_t.vshow, 2026-12-17, the owner's decision): the pack's own voltage while a load is on,
 * not the reading, which the load pulls off it by the series drop (the pack, the lead, the plug, the contacts).  BLEED: the reading
 * plus the drop the bleed already measures (before that, the first T_BLEED_SETTLE passes, the reading taken before the load went on),
 * so a bleeding pack comes down to the target and not below it.  CHARGE (the pre-charge and top-ups too): the reading less I x R, R seen
 * at the start of each charge from the resting reading and the first steady current (chg.c r_learn), the raw readings of the pass;
 * the reading as it is until R is known.  Every other state: the reading.  The display only: no decision of the logic uses it.
 *
 * Custom build, the FULL event (CE_FULL, the double beep; 2026-12-27, the owner's decision): once per pack per target.  A port remembers
 * that its pack has had it at the current target (port_t.told in chg.c), through top-ups, the resistance pulse, any stop and new start
 * (chg_abort, chg_init, the run off, the port disabled), so a finished pack that sits in its port beeps only the first time it gets
 * there.  It is forgotten, and the next arrival beeps again, when the port reads no cell (the pack taken out: another, or the same one
 * put back, is new; running or not), when the target changes (chg_in_t.tgt differs from the last pass's), and by chg_boot (power-up,
 * after developer mode).  chg_out_t.fresh publishes the packs that have not had it yet: the "all done" moment (health.h) follows them.
 */
#ifndef CHG_H
#define CHG_H
#include "compat.h"
#include "board.h"
#include "sup.h"

enum { PS_IDLE = 0, PS_PROBE, PS_CHARGE, PS_REST, PS_FULL, PS_BLEED, PS_FAULT, PS_WAIT };

/* events (one-shot, per port) for the UI / buzzer */
enum { CE_NONE = 0, CE_FULL = 1, CE_FAULT = 2 };

/* why a port is in FAULT (chg_out_t.fault) */
enum { FR_NONE = 0, FR_OC, FR_OV, FR_LOW, FR_TIME, FR_PRE, FR_BLEED };

#define CHG_NET_PER_MAH 873600L   /* chg_out_t.net per mAh */
#define CHG_NET_MAX     (999 * CHG_NET_PER_MAH)   /* it stops there, either way: three digits on the screen, and the 32 bits could not hold much more */

typedef struct {
    uint16_t v_now[NPORTS];      /* latest port voltage reading (adc.h: 4.5 V/4096 units) */
    uint16_t i_now[NPORTS];      /* latest port current reading (1/68.25 A units) */
    uint16_t rail;               /* filtered rail reading */
    uint16_t tgt;                /* target voltage T (vu) */
    uint16_t setpoint;           /* rail setpoint S of that voltage */
    uint8_t  iset[NPORTS];       /* per-port current setting (iu) */
    uint8_t  run;                /* charging requested */
    uint8_t  en[NPORTS];         /* the port takes part in the run (0: it stays idle, its output off) */
    /* the user limits' gate (limits.h) */
    uint8_t  lim;                /* a limit is in force: a duty rises at most one count per pass, and only on the ports in rise */
    uint8_t  rise;               /* bit k: port k may raise its duty this pass */
    uint8_t  cut;                /* the port to bring down this pass (NPORTS = none) ... */
    uint8_t  excess;             /* ... by about this much current (iu) */
    uint8_t  sec;                /* whole seconds of real time since the previous pass (0 on most passes): the time limits */
    uint8_t  meas;               /* the resistance measurement is allowed (the app: the storage target) */
} chg_in_t;

typedef struct {
    uint16_t duty[NPORTS];       /* PWM compare, 0..PWM_PERIOD */
    uint8_t  sw[NPORTS];         /* switch pin: 0 = charge path, 1 = bleed path */
    uint8_t  state[NPORTS];
    uint8_t  event[NPORTS];      /* CE_* raised on the pass it happens */
    uint16_t v[NPORTS];          /* filtered voltage (vu) */
    uint16_t i[NPORTS];          /* filtered current (iu) */
    uint8_t  any_active;         /* some port is charging or bleeding (global enable P5.2 must be on) */
    uint8_t  want[NPORTS];       /* CHARGE: the working current (iu), else 0 */
    uint8_t  up[NPORTS];         /* CHARGE, below the working current and the duty can still rise: about what one more count adds (iu,
                                    at least 1); else 0 */
    uint8_t  held[NPORTS];       /* CHARGE: the limits hold the port below its working current (now or within the last second):
                                    1, or 2 = and it draws nothing (waiting); else 0 */
    /* what each cell has had, since the run started or the cell was put in; it stays after a stop */
    int32_t  net[NPORTS];        /* charge in less charge out, in 1/16 iu: the raw current readings (iu) of the passes in CHARGE, summed, less the
                                    bleed load's share in BLEED (estimated: its current cannot be sensed, so the port voltage over 18 ohm).
                                    CHG_NET_PER_MAH = 1 mAh; negative for a cell that was only drained;
                                    it stops at +-CHG_NET_MAX */
    uint8_t  est[NPORTS];        /* 1 = net includes that estimate */
    uint16_t v_start[NPORTS];    /* the cell's voltage once the probe has settled (vu); 0 until then */
    uint8_t  fault[NPORTS];      /* FAULT: why (FR_*); else FR_NONE */
    uint8_t  pre[NPORTS];        /* CHARGE: in the pre-charge (I_PRE until V_PRE) */
    /* the resistance measurement (above) */
    uint16_t ir[NPORTS];         /* the pack's resistance, mOhm (1 .. MEAS_R_MAX), 0 = none yet */
    uint8_t  pulse;              /* bit k: port k (FULL) drives a measuring pulse: its duty may be on, the global enable must be, and the
                                    limits count it as charging (want, up as in CHARGE) */
    uint8_t  boost;              /* the rail is wanted MEAS_BOOST above the setpoint (app.c) */
    uint16_t vshow[NPORTS];      /* the voltage for the screen (vu): the pack's own while a load is on (above), else v */
    uint8_t  fresh;              /* bit k: port k holds a pack (not IDLE) that has not had its FULL event at the current target (above) */
} chg_out_t;

/* a net count in whole mAh, towards zero */
int16_t chg_mah(int32_t net);

/* the resistance of the measurement's sums: sum_dv (vu) over sum_i (iu) of the same passes, in mOhm (1 vu / 1 iu = 74.98 mOhm), rounded,
   at most MEAS_R_MAX; 0 if sum_i is 0 */
uint16_t chg_r_mohm(uint16_t sum_dv, uint16_t sum_i) REENT;

void chg_boot(void);             /* at power-up (and after developer mode, when the ports were not watched): chg_init, and no pack has a
                                    resistance result or has had its FULL event */
void chg_init(void);
void chg_pass(const chg_in_t XD *in, chg_out_t XD *out);
void chg_abort(void);            /* drop everything to the idle state (stop) */
void chg_cut(void);              /* rail trip: duties to zero and the soft ramp restarts, port states and timers are kept */

/* thresholds, in vu / iu, exposed for tests and documentation */
#define V_DEAD            910    /* 1.00 V: below this there is no cell */
#define V_FAULT           4004   /* 4.40 V: over-voltage latch while bleeding */
#define I_TAIL            5      /* tail-current threshold (73 mA) */
#define PASS_TICKS        9      /* control pass: 9 x 0.5 ms = 4.5 ms */

/* custom build: cells low or slow (above) */
#define V_LOW             2276   /* 2.50 V: a cell resting below this is refused */
#define V_PRE             2731   /* 3.00 V: below this a cell charges at I_PRE */
#define I_PRE             7      /* 0.1 A */
#define T_LOW             444    /* passes (2 s) of a steady reading below V_LOW before the refusal */
#define LOW_FALL          50     /* vu (55 mV): a reading falling more than this in those 2 s is a pin with no cell, still discharging */
#define T_CHG_MAX_S       10800u /* 3 h of charging per cell */
#define T_PRE_MAX_S       1800u  /* 30 min of pre-charge */
#define T_BLEED_MAX_S     18000u /* 5 h of bleeding per cell */

/* custom build: the pack's internal resistance (above) */
#define MEAS_WAIT_S       60u    /* s of FULL on end before the measurement (1 min: the owner's choice, 2026-12-17) */
#define MEAS_RETRY_S      600u   /* s of FULL on end before another try, once a pulse on this pack gave no result (10 min) */
#define MEAS_SETTLE_S     60u    /* s after the pulse in which a reading above the hold window is not bled */
#define I_MEAS            34     /* the pulse's current, whatever the setting: 0.5 A (34 iu = 0.498 A) */
#define MEAS_BOOST        455    /* vu: the rail during the pulse, above the storage setpoint = the 4.35 V charge setpoint (sup.c) */
#define MEAS_V_MAX        228    /* vu (0.25 V) above the target: the pulse ends there (no fault): 0.5 A x up to ~0.5 ohm */
#define MEAS_R_MAX        999u   /* mOhm: a result stops there (the screen: "999 MOHM" = this or more) */
#define T_M_GIVE_UP       2222   /* passes (10 s): a pulse whose current never got steady (the limits held it) is given up */

/* Custom build: the most any port charges at, whatever chg_in_t.iset asks for: 42 iu = 0.6 A (cal.h CUR_MAX).  The settings, the button
 * and the USB commands already stop at 0.6 A; this is the last line.  A host test build may raise it (Makefile: the
 * limiter's tests run their scenarios at the old 1.3 A); the firmware never does. */
#ifndef CHG_ISET_MAX
#define CHG_ISET_MAX      42
#endif

#endif
