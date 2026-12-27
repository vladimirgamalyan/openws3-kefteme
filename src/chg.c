#include "chg.h"
#include "ctl.h"

/* ---- thresholds relative to the target voltage T, in vu (adc.h: 1.0986 mV) -------------------------------------------- */
#define WIN_LO          20      /* probe / rest: the FULL window is [T-20, T+10) */
#define WIN_HI          10
#define V_OVER          45      /* charging, above the rail and above T+45 (~50 mV): over-voltage fault */
#define HOLD_LO         30      /* FULL holds while T-30 <= V <= T+45: wider than the window that leads into it, so it does not */
#define HOLD_HI         45      /* bounce between FULL and BLEED */
#define RAIL_MARGIN     30      /* "V <= rail+30" = the port is not above the supply */
#define RAMP_END_MARGIN 30      /* soft ramp ends when V > S-30 */

/* ---- timers, in control passes (4.5 ms) ------------------------------------------------------------------------- */
#define T_PROBE         4       /* settle with the output off before classifying  */
#define T_TAIL          8000    /* V>=T-20 and I<=5 for this long -> rest test (36 s) */
#define T_OPEN          450     /* CHARGE, past the soft ramp, no current at all for this long -> rest test (2 s) */
#define T_REST          230     /* output off while resting */
#define REST_DROP       250     /* a pin that fell this far (0.27 V) while resting is not holding a cell: it stays off until it is gone */
#define T_RAMP_STEP     100     /* soft start: a step every this many passes ... */
#define RAMP_GROW       8       /* ... of 1 + duty / 8 counts: a cell close to the rail needs many counts per amp, so the step follows the duty */
#define T_OC            200     /* over-current persistence */
#define T_OVER          100     /* over-voltage persistence */
#define T_FULL_OUT      500     /* FULL: outside the hold window this long -> test again (below) or bleed (above) */
#define T_BLEED_SETTLE  8       /* BLEED: the reading has settled under the bleed load after this many passes */
#define T_REMOVED       6       /* V < 1.00 V this long = cell removed */
#define I_OPEN          2       /* "no current": 29 mA, the offset of the sense input */
#define T_HELD          222     /* the limits held the port within this many passes (1 s): its current says nothing about the cell */
#define DUTY_MIN        2       /* the lowest duty while charging (1 is not used) */
#define T_PRESENT       4       /* FULL / REST, the reading falling: passes of the bleed load that tell an empty pin from a cell (presence()) */

/* ---- the resistance measurement (chg.h): its phases (port_t.mp) and timers, in control passes ---- */
enum { MP_NONE = 0, MP_REST, MP_DRIVE, MP_UNWIND, MP_SETTLE };
#define T_M_REST        222     /* REST: at least this long (1 s), output off; V0 is the mean of the last M_AVG passes */
#define M_AVG           64      /* passes averaged (0.29 s): V0, and the pulse; M_AVG_SH = log2 */
#define M_AVG_SH        6
#define M_RAIL_OK       30      /* REST ends once the rail is within this of the raised setpoint; UNWIND once it is back within it */
#define T_M_RAMP        10      /* DRIVE: the soft ramp steps every this many passes (45 ms), not T_RAMP_STEP: the pulse is short */
#define T_M_STABLE      222     /* DRIVE: the current steady (90 % of I_MEAS, not held) this long before the average */
#define T_M_UNWIND      222     /* UNWIND: at most this long */
#define T_M_GAP         444     /* passes (2 s) after one pulse before the next port's may start */

/* ---- the pack's own voltage on the screen (chg_out_t.vshow): the series resistance seen at the start of a charge (port_t.rx) ---- */
#define R_I_MIN         6       /* a window is summed only at this current or more (88 mA: the pre-charge's 0.1 A counts) ... */
#define T_R_STABLE      16      /* ... once the filtered current has been steady (within 2 iu + 1/8) this long ... */
#define R_AVG           64      /* ... over this many passes (0.29 s): R = the sum of (V - the resting reading) over the sum of I; */
#define R_AVG_SH        6       /* R_AVG = 1 << this */
#define T_R_LEARN       6667    /* passes with current (30 s, 5 mAh at 0.6 A): no window starts after this, the pack has moved since */

/* A full cell far above the rail (a storage target: 4.3 V against 3.8 V) holds the rail up through the port path while a port charges, to
   about its own voltage less 0.45 V, and the regulator cannot pull it down.  The rail is the charging cells' voltage limit, so while such
   a cell (a feeder) is there no port charges: they WAIT, and the feeder bleeds down. */
#define FEED_ON         420     /* a cell more than this above the rail setpoint (0.46 V) is a feeder ... */
#define FEED_OFF        365     /* ... until it is back under this (0.40 V): the gap is the bleed's sag and rebound */
/* the net charge counts in 1/16 iu (a shift: no multiply routines, they cost stack), so the bleed's small steps are not lost to rounding; the
   bleed load takes vu x 1.0986 mV / 18 ohm = vu / 240 iu = vu x 273 / 4096 of those per pass, and 273 = 256 + 16 + 1 */

typedef struct {
    uint8_t  st;                 /* PS_* */
    uint16_t duty;               /* PWM compare, 0..PWM_PERIOD */
    uint8_t  sw;                 /* switch pin: 0 = charge path, 1 = bleed path */
    uint16_t v, i;               /* filtered readings: port voltage (vu), current (iu) */
    uint16_t v_rest;             /* REST / BLEED: the voltage it started from */
    uint8_t  t_bleed, drop;      /* BLEED: passes so far; how far the bleed load pulls the reading below the resting voltage (vu) */
    uint8_t  iset;               /* working current setting */
    uint8_t  ramp, ramp_div;     /* soft start: in the ramp, and passes until its next step */
    uint16_t t_tail, t_open, t_rest, t_full, t_probe, t_gone;    /* passes each condition has held, see the T_* defines */
    uint8_t  t_over, oc;         /* passes over the rail / over the current */
    uint8_t  told;               /* this pack has had its FULL event at the current target (chg.h): kept through p_reset, chg_init and
                                    chg_abort; cleared when no cell reads, when the target changes, and by chg_boot */
    int32_t  net;                /* chg_out_t: what the cell has had */
    uint8_t  est;
    uint16_t v_start;
    uint8_t  want, up, t_held;   /* for the limits: working current, chg_out_t.up, passes left of "held by the limits" */
    uint8_t  fr, pre;            /* FR_* of a FAULT; in the pre-charge */
    uint8_t  chk;                /* FULL / REST: passes of the presence test so far (presence()) */
    uint16_t t_low;              /* passes the reading has been steady below V_LOW (classify) */
    uint16_t s_chg, s_pre, s_bl; /* seconds of charging, of pre-charge, of bleeding, for this cell: kept through top-ups (p_reset),
                                    zeroed when a cell is found in an idle port */
    /* the resistance measurement (chg.h) */
    uint16_t s_full;             /* seconds in FULL on end (since it came, or since the last pulse) */
    uint8_t  mp;                 /* MP_*: the phase; MP_SETTLE after a pulse */
    uint16_t mt;                 /* passes since the pulse began (T_M_GIVE_UP), and in UNWIND */
    uint8_t  mn, mst;            /* passes summed; passes the current has been steady */
    uint32_t msum;               /* REST: the readings summed for V0 */
    uint16_t v0, sdv, si;        /* the resting voltage (vu); DRIVE: the sums of V - V0 (vu) and of I (iu) */
    uint16_t ir;                 /* the result, mOhm, 0 = none: kept through p_reset, chg_init and chg_abort, cleared when no cell reads */
    uint8_t  mtry;               /* a pulse has begun on this pack (the next waits MEAS_RETRY_S); cleared with ir */
    /* the pack's own voltage while it charges (r_learn): v_rest is the resting reading the charge started from; mt counts the passes
       with current, mst / mn / sdv / si sum the windows (the measurement's fields: it only runs in FULL, so they are free in CHARGE) */
    uint16_t rx;                 /* the series resistance seen, 1/64 vu per iu (1.17 mOhm), 0 = none yet; set in CHARGE only */
    uint8_t  rdone, ri, rbi;     /* no more windows this charge; the current the window's steadiness is judged against (iu); the mean
                                    current of the window rx came from (iu) */
    uint8_t  rset;               /* the working current R is being seen at (iu) */
} port_t;

static port_t XD P[NPORTS], W;

/* the pass inputs, for the state functions below (limits.h style: shared globals, no parameters, direct RAM is full) */
static const chg_in_t XD *IN;
static uint8_t XD K;
static uint8_t XD *EV;
static uint8_t XD feeder;      /* a cell is far above the rail setpoint */
static uint8_t XD meas_k;      /* the port in a pulse (REST .. UNWIND), NPORTS = none */
static uint16_t XD meas_gap;   /* passes until another pulse may start */
static uint8_t XD busy;        /* a port charges or waits (the last pass, or one before this one this pass): no pulse starts */
static uint16_t XD tgt_seen;   /* the target of the last pass: a new one makes every pack's FULL event due again (port_t.told) */

/* the phases of a pulse that hold the measurement for themselves */
#define M_ACTIVE(p) ((p)->mp >= MP_REST && (p)->mp <= MP_UNWIND)

/* the working current of port k: its setting, never above CHG_ISET_MAX */
static uint8_t iset_of(const chg_in_t XD *in, uint8_t k) { return in->iset[k] > CHG_ISET_MAX ? CHG_ISET_MAX : in->iset[k]; }

static void p_reset(port_t XD *p, uint8_t iset)
{
    p->st = PS_IDLE; p->duty = 0; p->sw = 0;
    p->want = p->up = p->t_held = 0;
    p->iset = iset; p->ramp = 0; p->ramp_div = 0;
    p->t_tail = p->t_open = p->t_rest = p->t_full = p->t_probe = 0;
    p->t_over = p->oc = 0;
    p->t_gone = 0;               /* a removed cell is noticed afresh next time */
    p->fr = 0; p->pre = 0; p->t_low = 0;
    p->chk = 0;
    if (M_ACTIVE(p)) meas_k = NPORTS;           /* a pulse ends with it (only one port is ever in one) */
    p->mp = MP_NONE; p->s_full = 0;              /* not the result (ir): the same pack may be in the port */
}

void chg_init(void)
{
    uint8_t k;
    chg_abort();                                       /* everything to the idle state */
    for (k = 0; k < NPORTS; k++) { P[k].v = P[k].i = 0; P[k].net = 0; P[k].est = 0; P[k].v_start = 0; }     /* the filters and the counters start from zero */
}

void chg_boot(void)
{
    uint8_t k;
    for (k = 0; k < NPORTS; k++) { P[k].ir = 0; P[k].mtry = 0; P[k].mp = MP_NONE; P[k].told = 0; }
    chg_init();
}

void chg_abort(void)
{
    uint8_t k;
    for (k = 0; k < NPORTS; k++) p_reset(&P[k], 0);    /* keeps the filtered v, i */
    feeder = 0; meas_k = NPORTS; meas_gap = 0; busy = 0;
}

/* a rail pause: the duties to zero, and a pulse is given up (no result: it is tried again later) */
void chg_cut(void)
{
    uint8_t k;
    for (k = 0; k < NPORTS; k++) {
        P[k].duty = 0; P[k].ramp = 1; P[k].ramp_div = 0;
        if (M_ACTIVE(&P[k])) { P[k].mp = MP_SETTLE; P[k].s_full = 0; P[k].t_full = 0; }
    }
    meas_k = NPORTS; meas_gap = T_M_GAP;
}

/* per-port constant-current regulator: soft ramp (about 1/8 of the way to the setting per step, whatever the cell), then duty += (Iset - I) / 2 */
static void cc(void)
{
    uint16_t sp = W.mp == MP_DRIVE ? IN->setpoint + MEAS_BOOST : IN->setpoint;     /* a measuring pulse: the raised rail */
    if (W.duty == 0 && !W.t_held) W.ramp = 1;          /* held by the limits: no soft start, the gate paces the rise */
    if (W.ramp) {
        if (W.duty == 0) W.duty = DUTY_MIN;
        if (++W.ramp_div >= (W.mp == MP_DRIVE ? T_M_RAMP : T_RAMP_STEP)) { W.ramp_div = 0; W.duty += 1 + W.duty / RAMP_GROW; }
        if (W.duty >= PWM_PERIOD) { W.duty = PWM_PERIOD; W.ramp = 0; }
        if (W.i >= W.iset) W.ramp = 0;
        if (W.v > sp - RAMP_END_MARGIN) W.ramp = 0;
    } else {
        W.duty = (uint16_t)ctl_port_step((int16_t)W.duty, (int16_t)W.iset, (int16_t)W.i);
    }
    if (W.duty == 1) W.duty = DUTY_MIN;
}

/* the limits' gate on what cc() wants: a rise only when the port is let, one count at most (from off: to DUTY_MIN); the port named
   comes down by about the excess (as if the current were proportional to the duty: a duty wound up in a taper comes down fast), from
   DUTY_MIN to off */
static void gate(uint16_t d0)
{
    uint16_t c;
    if (W.t_held) W.t_held--;
    if (W.duty > d0) {
        if (!(IN->rise & (1u << K))) { W.duty = d0; W.t_held = T_HELD; W.ramp = 0; }
        else if (W.duty > (d0 ? d0 + 1 : DUTY_MIN)) W.duty = d0 ? d0 + 1 : DUTY_MIN;
    }
    if (K == IN->cut && W.duty) {
        c = W.i ? (uint16_t)((uint32_t)W.duty * IN->excess / (2u * W.i)) + 1 : W.duty;     /* half per pass: the reading lags */
        if (W.duty > c + DUTY_MIN) W.duty = (uint16_t)(W.duty - c);
        else if (W.duty > DUTY_MIN) W.duty = DUTY_MIN;
        else W.duty = 0;
        W.t_held = T_HELD; W.ramp = 0;
    }
}

/* ---- the state transitions: one function per transition, and the states they lead to ---- */
static uint8_t to_probe(void) { p_reset(&W, iset_of(IN, K)); return PS_PROBE; }
static uint8_t to_rest(void)  { W.t_rest = 0; W.duty = 0; W.v_rest = W.v; W.chk = 0; return PS_REST; }
static uint8_t to_wait(void)  { W.duty = 0; return PS_WAIT; }
static uint8_t to_bleed(void) { W.duty = 0; W.v_rest = W.v; W.t_bleed = W.drop = 0; return PS_BLEED; }

/* returns 1 if the cell is inside the FULL window used at probe/rest time */
static uint8_t in_full_window(void) { return W.v >= IN->tgt - WIN_LO && W.v < IN->tgt + WIN_HI; }
static uint8_t above_window(void)   { return W.v >= IN->tgt + WIN_HI; }

static uint8_t go_full(void)
{
    W.t_full = 0; W.s_full = 0; W.mp = MP_NONE;      /* the measurement's wait starts */
    if (!W.told) { *EV = CE_FULL; W.told = 1; }     /* once per pack per target (chg.h): not after a top-up, a stop, a pulse */
    return PS_FULL;
}

static uint8_t go_fault(uint8_t why)
{
    W.duty = 0; W.sw = 0; W.fr = why; W.pre = 0;
    *EV = CE_FAULT;
    return PS_FAULT;
}

/* ---- the pack's own voltage while it charges (chg_out_t.vshow) ----
   The charge current lifts the port reading above the pack's own voltage by I x R (the pack, the lead, the plug, the contacts).  R is
   seen at the start of each charge: the resting reading (v_rest, the output off just before) against the readings once a current flows,
   summed over windows of R_AVG passes while the current is steady: R = sum (V - v_rest) / sum I, the raw readings of the same passes.
   The pack's own voltage moves a little meanwhile (the charge it has had), which the window counts as R: so a window completes on each
   step of the soft ramp, and its R replaces the one before only at a clearly higher current (1/8 more: a better resolution, for about
   the same error of the voltage); the first one completed after the ramp is the last.  No window starts after T_R_LEARN passes with
   current (the pack has moved since).  A new working current (the setting changed, the pre-charge over) starts it again from the pack's
   own voltage as it is then (the sense's small offsets make an R seen at one current a little off at another).  The display only:
   nothing here changes what the port does */
static void r_restart(void) { W.rdone = 0; W.mt = 0; W.mst = 0; W.mn = 0; W.sdv = W.si = 0; W.ri = 0; W.rbi = 0; }

static uint16_t v_own(uint16_t v, uint16_t i) REENT;

static void r_learn(void) REENT
{
    uint16_t u;
    if (W.iset != W.rset) {
        W.rset = W.iset;
        if (W.rx) { W.v_rest = v_own(IN->v_now[K], IN->i_now[K]); r_restart(); }  /* the old R until the new one is seen */
    }
    if (W.rdone) return;
    if (W.i >= R_I_MIN && ++W.mt >= T_R_LEARN) { W.rdone = 1; return; }    /* too late for a new window: what it has stays */
    u = W.i > W.ri ? W.i - W.ri : W.ri - W.i;
    if (W.i < R_I_MIN || u > 2u + (W.ri >> 3)) {                /* little current, or it moved: the window starts again */
        W.ri = W.i > 255 ? 255 : (uint8_t)W.i; W.mst = 0; W.mn = 0; W.sdv = W.si = 0;
        return;
    }
    if (W.mst < T_R_STABLE) { W.mst++; return; }
    u = IN->v_now[K] > W.v_rest ? IN->v_now[K] - W.v_rest : 0;
    W.sdv += u > 255 ? 255 : u;
    u = IN->i_now[K];
    W.si += u > 255 ? 255 : u;
    if (++W.mn < R_AVG) return;
    u = W.si >> R_AVG_SH;                                       /* the window's mean current (at most 255) */
    if (!W.rx || u >= W.rbi + 1u + (W.rbi >> 3)) {
        W.rbi = (uint8_t)u;
        u = chg_r_mohm(W.sdv, W.si);                            /* mOhm, at most MEAS_R_MAX (999: about 1 ohm) */
        W.rx = (uint16_t)((u * 64u + 37u) / 75u);               /* 1 vu / 1 iu = 75 mOhm: x 64 / 75, rounded (at most 853) */
    }
    if (!W.ramp) W.rdone = 1;
    W.mst = 0; W.mn = 0; W.sdv = W.si = 0;
}

/* the reading v less I x R at the current i: at least the resting reading (no lower than where the charge started), at most v; 16 bits
   (the resistance in its two parts: i x 853 would not fit) */
static uint16_t v_own(uint16_t v, uint16_t i) REENT
{
    uint16_t c, d;
    if (i > 255) i = 255;
    c = (uint16_t)(i * (W.rx >> 6) + ((i * (W.rx & 63u)) >> 6));
    d = v > W.v_rest ? v - W.v_rest : 0;
    return v - (c < d ? c : d);
}

/* what the tile shows (chg_out_t.vshow): the pack's own voltage while a load is on, else the reading.  BLEED: the reading taken before
   the load went on, until the drop is measured (T_BLEED_SETTLE), then the reading plus the drop; CHARGE: v_own of this pass's raw
   readings (the screen averages them), once R is known */
static uint16_t shown(void) REENT
{
    if (W.st == PS_BLEED) return W.t_bleed < T_BLEED_SETTLE ? W.v_rest : W.v + W.drop;
    if (W.st == PS_CHARGE && W.rx) return v_own(IN->v_now[K], IN->i_now[K]);
    return W.v;
}

/* probe and rest: where the resting cell is decides.  A cell below 2.5 V is refused once the reading has stayed there, steady, for
   T_LOW (the port stays in PROBE, output off, meanwhile); a pin with no cell falls on towards 0 V and is released as empty instead */
static uint8_t classify(void)
{
    if (W.v < V_LOW) {
        if (!W.t_low || W.v + LOW_FALL < W.v_rest) { W.t_low = 0; W.v_rest = W.v; }    /* (re)start the window from here */
        if (++W.t_low >= T_LOW) return go_fault(FR_LOW);
        W.duty = 0;
        return PS_PROBE;
    }
    W.t_low = 0;
    W.pre = W.v < V_PRE;                             /* 2.5 .. 3.0 V: the pre-charge first */
    if (in_full_window()) return go_full();
    if (above_window()) return to_bleed();
    if (feeder) return to_wait();
    if (meas_k != NPORTS || meas_gap) return W.st;   /* another port measures on a raised rail: this one starts charging after it, and
                                                        after the gap, while the rail is let down */
    W.ramp = 1; W.ramp_div = 0;
    W.v_rest = IN->v_now[K];                        /* the output has been off: the pack's own voltage, where the charge starts from
                                                       (the raw reading, as the windows sum: the same rounding on both sides) */
    W.rx = 0; W.rset = W.iset; r_restart();
    return PS_CHARGE;
}

/* ---- one function per state: what the port does this pass, and where it goes next.
   IDLE -> PROBE (cell present, running); PROBE/REST -> CHARGE/FULL/BLEED (classify); CHARGE -> REST (tail / no current)
   or FAULT (over-current / over-voltage); FULL -> PROBE or BLEED (left the hold window); BLEED -> REST (down to the target)
   or FAULT (over 4.40 V); FAULT -> IDLE (cell removed); any -> IDLE (stop, run off, port disabled). ---- */

static uint8_t st_probe(void)
{
    W.duty = 0;
    if (++W.t_probe < T_PROBE) return PS_PROBE;
    return classify();
}

/* current limit supervision: 2*Iset + 7 for 200 passes (in the pre-charge: of its 0.1 A); 1 = the fault */
static uint8_t over_current(void)
{
    if (W.i >= (uint16_t)(2u * W.iset + 7u)) {
        if (++W.oc >= T_OC) { W.oc = 0; return 1; }
    } else if (W.oc) W.oc--;
    return 0;
}

/* the current loop (soft ramp, then the regulator) under the limits' gate, and what one more count would add for the limits */
static void drive(uint16_t d0) REENT
{
    cc();
    if (IN->lim) gate(d0); else W.t_held = 0;
    if (W.i + 2 >= W.iset || W.duty >= PWM_PERIOD) W.up = 0;           /* within a reading's noise of the setting: it has what it wants */
    else if (!W.duty) W.up = DUTY_MIN;                                  /* off: unknown, the start is small */
    else { uint16_t n = 1 + (W.i + W.duty / 2) / W.duty; W.up = n > 60 ? 60 : (uint8_t)n; }
}

static uint8_t st_charge(void) REENT
{
    uint16_t d0 = W.duty;
    if (feeder) return to_wait();
    /* the time limits: real seconds while it charges, not while a limit holds it with no current */
    if (IN->sec && !(W.t_held && W.i <= I_OPEN)) {
        W.s_chg += IN->sec;
        if (W.pre) W.s_pre += IN->sec;
        if (W.s_chg >= T_CHG_MAX_S) return go_fault(FR_TIME);
        if (W.pre && W.s_pre >= T_PRE_MAX_S) return go_fault(FR_PRE);
    }
    if (W.pre && W.v >= V_PRE) { W.pre = 0; W.iset = iset_of(IN, K); }  /* 3.0 V: the setting from here on, for this fill */
    W.want = W.iset;
    if (over_current()) return go_fault(FR_OC);

    /* a cell pulled while charging: the loop winds the duty up, the pin follows the rail and nothing flows, which looks like the end
       of a taper.  A real cell past its soft ramp always draws something; look at the pin with the output off (the rest test).  A port
       the limits hold down may draw nothing at all */
    if (!W.t_held && !W.ramp && W.i <= I_OPEN) {
        if (++W.t_open >= T_OPEN) { W.t_open = 0; return to_rest(); }
    } else W.t_open = 0;

    if (W.v > IN->rail + RAIL_MARGIN) {
        if (++W.t_over >= T_OVER && W.v > IN->tgt + V_OVER) { W.t_over = 0; return go_fault(FR_OV); }
    } else {
        if (W.t_held) {
            /* held by the limits: the current says nothing about the cell, so the tail timer stands still */
        } else if (W.v < IN->tgt - WIN_LO) W.t_tail = 0;
        else if (W.i > I_TAIL) { if (W.t_tail) W.t_tail--; }
        else if (++W.t_tail >= T_TAIL) { W.t_tail = 0; return to_rest(); }
        if (W.t_over) W.t_over--;
    }
    drive(d0);
    r_learn();
    return PS_CHARGE;
}

/* a cell taken out?  With the output off the pin of a pulled cell falls on its own, for seconds (the screen showed it sliding down,
   2026-12-17), and only below 1.00 V is the port free.  Under the bleed load (18 ohm) an empty pin collapses at once, and one_port
   releases the port T_REMOVED passes later; a cell barely notices T_PRESENT passes of 0.23 A.  Called each pass by a port at rest
   with whether its reading is falling like an empty pin's; the test is made once, until the reading is back */
static void presence(uint8_t falling)
{
    if (!falling) W.chk = 0;
    else if (W.chk < T_PRESENT) { W.chk++; W.sw = 1; }
}

static uint8_t st_rest(void)
{
    W.duty = 0;
    presence(W.v + REST_DROP < W.v_rest);
    if (++W.t_rest < T_REST) return PS_REST;
    if (W.v + REST_DROP < W.v_rest) return PS_REST;      /* still falling like a pin with no cell: wait for it to read gone */
    W.t_rest = 0;
    return classify();
}

/* the feeder is down: the rest voltage decides again.  So does a cell above the window, at once: it only got here taken for one to
   charge (swapped in while the port charged, or read low at the probe by a contact still settling) and is likely the feeder itself,
   which nothing else would bleed: every port would wait for ever (seen on the unit, 2026-12-16) */
static uint8_t st_wait(void)
{
    W.duty = 0;
    if (W.v >= V_FAULT) return go_fault(FR_OV);      /* a cell this high is a fault, not a wait (as in BLEED) */
    return feeder && !above_window() ? PS_WAIT : to_rest();
}

/* ---- the resistance measurement (chg.h): a part of FULL ---- */

/* the pulse is over: the output off, FULL as it was (no event: no beep), the next try (if this one has no result) MEAS_RETRY_S on */
static uint8_t m_done(void)
{
    W.duty = 0; W.want = 0; W.up = 0; W.t_held = 0; W.ramp = 0; W.oc = 0;
    W.mp = MP_SETTLE; W.s_full = 0; W.t_full = 0;
    meas_k = NPORTS; meas_gap = T_M_GAP;
    return PS_FULL;
}

/* the drive ends (a result, or none): the rail comes back down while the port still draws at the duty it has (no rise: the current
   falls as the rail does), so the rail is pulled down with it, not left high with no load */
static uint8_t m_unwind(void) { W.mp = MP_UNWIND; W.mt = 0; return PS_FULL; }

/* 1 vu / 1 iu = (4.5 V / 4096) / (1 A / 68.25) = 74.98 mOhm: x 75 = 64 + 8 + 2 + 1, and a divide by shifts and subtraction (the
   compiler's 32-bit routines keep temporaries in the direct RAM, which is full; one operation per statement for the same reason) */
static volatile uint32_t XD r_n, r_t;
static uint16_t XD r_d, r_q;
static uint8_t XD r_b;
uint16_t chg_r_mohm(uint16_t sum_dv, uint16_t sum_i) REENT
{
    if (!sum_i) return 0;
    r_n = sum_dv; r_t = r_n;
    r_t <<= 1; r_n += r_t;
    r_t <<= 2; r_n += r_t;
    r_t <<= 3; r_n += r_t;
    r_d = sum_i;
    r_t = r_d >> 1; r_n += r_t;                                     /* rounded */
    r_t = r_n >> 16;
    if (r_t >= r_d) return MEAS_R_MAX;                              /* the quotient would not fit 16 bits: far over the cap anyway */
    r_q = 0;
    for (r_b = 16; r_b;) {
        r_b--;
        r_t = r_n >> r_b;
        if (r_t >= r_d) { r_t = (uint32_t)r_d << r_b; r_n -= r_t; r_q |= (uint16_t)(1u << r_b); }
    }
    return r_q > MEAS_R_MAX ? MEAS_R_MAX : r_q;
}

static uint8_t st_meas(void) REENT
{
    uint16_t d0 = W.duty, u;
    if (W.v >= V_FAULT) { m_done(); return go_fault(FR_OV); }      /* the hard limit, as everywhere */
    if (W.v > IN->tgt + MEAS_V_MAX) { W.duty = 0; if (W.mp != MP_UNWIND) return m_unwind(); }   /* the pulse's own bound: no fault */
    if (W.mp == MP_UNWIND) {
        if (IN->lim) gate(d0);                                      /* no rise; a cut of the limits is still made */
        if (W.duty) W.want = I_MEAS;
        if (++W.mt >= T_M_UNWIND || IN->rail <= IN->setpoint + M_RAIL_OK) return m_done();
        return PS_FULL;
    }
    if (!IN->meas || ++W.mt >= T_M_GIVE_UP) return m_unwind();     /* not allowed any more (a new target), or never steady */
    if (W.mp == MP_REST) {
        W.duty = 0;
        W.msum += IN->v_now[K];                                     /* the raw readings: the filtered ones lag and round down */
        if (++W.mn >= M_AVG) { W.v0 = (uint16_t)(W.msum >> M_AVG_SH); W.msum = 0; W.mn = 0; }
        if (W.mt >= T_M_REST && W.v0 && IN->rail + M_RAIL_OK >= IN->setpoint + MEAS_BOOST) {
            W.mp = MP_DRIVE; W.ramp = 1; W.ramp_div = 0; W.oc = 0; W.t_held = 0; W.mst = 0; W.mn = 0; W.sdv = W.si = 0;
        }
        return PS_FULL;
    }
    /* DRIVE: the charge path at I_MEAS */
    W.iset = I_MEAS; W.want = I_MEAS;
    if (over_current()) { m_done(); return go_fault(FR_OC); }
    drive(d0);
    if (W.t_held || W.i * 10u < I_MEAS * 9u) { W.mst = 0; W.mn = 0; W.sdv = W.si = 0; return PS_FULL; }    /* not steady: again */
    if (W.mst < T_M_STABLE) { W.mst++; return PS_FULL; }
    u = IN->v_now[K] > W.v0 ? IN->v_now[K] - W.v0 : 0;
    W.sdv += u > 255 ? 255 : u;
    u = IN->i_now[K];
    W.si += u > 255 ? 255 : u;
    if (++W.mn < M_AVG) return PS_FULL;
    u = chg_r_mohm(W.sdv, W.si);
    W.ir = u ? u : 1;                                               /* 0 is "none" */
    return m_unwind();
}

/* may this port start its pulse now?  Its pack has no result, the app allows it, it has been FULL on end for MEAS_WAIT_S (MEAS_RETRY_S after a try) and sits calm
   in the hold window; no other port is in a pulse or just was, none charges or waits, no feeder */
static uint8_t m_due(void)
{
    return IN->meas && !W.ir && W.mp == MP_NONE && W.s_full >= (W.mtry ? MEAS_RETRY_S : MEAS_WAIT_S) && !W.t_full && !W.chk
        && meas_k == NPORTS && !meas_gap && !busy && !feeder;
}

static uint8_t st_full(void)
{
    if (M_ACTIVE(&W)) return st_meas();
    W.duty = 0;
    if (W.s_full < 0xFF00u) W.s_full += IN->sec;
    if (W.mp == MP_SETTLE && W.s_full >= MEAS_SETTLE_S) W.mp = MP_NONE;
    presence(W.v < IN->tgt - HOLD_LO);              /* a cell at rest does not leave the hold window downwards in a moment */
    /* (settling after a pulse: not above it either; the pack is a little above its resting voltage for a while) */
    if (W.v >= IN->tgt - HOLD_LO && (W.v <= IN->tgt + HOLD_HI || W.mp == MP_SETTLE)) {
        if (W.t_full) W.t_full--;
        if (m_due()) { meas_k = K; W.mtry = 1; W.mp = MP_REST; W.mt = 0; W.mn = 0; W.msum = 0; W.v0 = 0; }
        return PS_FULL;
    }
    if (++W.t_full >= T_FULL_OUT) {
        if (W.v >= IN->tgt) return to_bleed();
        return to_probe();                          /* a top-up: this pack has had its beep (told), none in the night */
    }
    return PS_FULL;
}

static uint8_t st_bleed(void)
{
    W.duty = 0;
    if (W.v >= V_FAULT) return go_fault(FR_OV);
    W.s_bl += IN->sec;                              /* a bleed that does not bring the cell down is not left on for ever */
    if (W.s_bl >= T_BLEED_MAX_S) return go_fault(FR_BLEED);
    /* the load pulls the reading below the cell's own voltage by the series drop, and the cell springs back when it ends: measure
       the drop once the reading has settled and end the bleed when the cell itself is down to the target, so the rest test finds
       it in the window and does not bleed again */
    if (W.t_bleed < T_BLEED_SETTLE) {
        if (++W.t_bleed == T_BLEED_SETTLE && W.v_rest > W.v) W.drop = W.v_rest - W.v > 255 ? 255 : (uint8_t)(W.v_rest - W.v);
    } else if (W.v + W.drop <= IN->tgt) {
        return to_rest();
    }
    W.sw = 1;                                       /* bleeding: switch high, PWM off */
    return PS_BLEED;
}

static uint8_t st_fault(void)
{
    W.duty = 0; W.sw = 0;
    return PS_FAULT;
}

/* works on W, a copy of the port: fixed addresses are much cheaper on the 8051 than access through a pointer */
static void one_port(const chg_in_t XD *in, uint8_t k, uint8_t XD *ev)
{
    IN = in; K = k; EV = ev;

    /* measurement filters: V = (V + 3*adc)/4 twice per pass, I = (I + adc)/2 */
    W.v = (uint16_t)((W.v + 3u * in->v_now[k]) >> 2);
    W.v = (uint16_t)((W.v + 3u * in->v_now[k]) >> 2);
    W.i = (uint16_t)((W.i + (uint32_t)in->i_now[k]) >> 1);
    if (W.v < V_DEAD) { W.ir = 0; W.mtry = 0; W.told = 0; }    /* no cell: its resistance and its beep go with it (running or not) */

    if (!in->run || !in->en[k]) { p_reset(&W, iset_of(in, k)); return; }

    /* cell present? (1.00 V).  Removal clears everything including a latched fault. */
    if (W.v < V_DEAD) {
        if (W.st != PS_IDLE && ++W.t_gone >= T_REMOVED) p_reset(&W, iset_of(in, k));
        else if (W.st == PS_IDLE) W.iset = iset_of(in, k);
        W.duty = 0; W.sw = 0;
        return;
    }
    W.t_gone = 0;
    if (W.st == PS_IDLE) { W.s_chg = W.s_pre = W.s_bl = 0; W.st = to_probe(); }      /* a cell: its time limits start */

    W.iset = iset_of(in, k);                                   /* working current: the setting, at most CHG_ISET_MAX */
    if (W.pre && W.iset > I_PRE) W.iset = I_PRE;               /* the pre-charge */
    W.sw = 0;
    W.want = 0; W.up = 0;
    switch (W.st) {
    case PS_PROBE:  W.st = st_probe();  break;
    case PS_CHARGE: W.st = st_charge(); break;
    case PS_REST:   W.st = st_rest();   break;
    case PS_FULL:   W.st = st_full();   break;
    case PS_BLEED:  W.st = st_bleed();  break;
    case PS_FAULT:  W.st = st_fault();  break;
    case PS_WAIT:   W.st = st_wait();   break;
    default: break;                                            /* PS_IDLE: no cell, or not running */
    }
}

/* the counters of chg_out_t, once a pass while running: a port with no cell starts again */
static void tally(void) REENT
{
    if (W.st == PS_IDLE) { W.net = 0; W.est = 0; W.v_start = 0; return; }
    if (W.st == PS_CHARGE) W.net += (int32_t)IN->i_now[K] << 4;                       /* the raw reading: the filtered one rounds down */
    else if (W.st == PS_BLEED) { W.net -= (int32_t)(((uint32_t)W.v + ((uint32_t)W.v << 4) + ((uint32_t)W.v << 8)) >> 12); W.est = 1; }
    if (W.net > CHG_NET_MAX) W.net = CHG_NET_MAX; else if (W.net < -CHG_NET_MAX) W.net = -CHG_NET_MAX;
    if (!W.v_start && W.st != PS_PROBE) W.v_start = W.v;             /* the first classification: the probe has settled the reading */
}

static void publish(chg_out_t XD *out, uint8_t k) REENT
{
    out->net[k] = W.net; out->est[k] = W.est; out->v_start[k] = W.v_start;
    out->fault[k] = W.st == PS_FAULT ? W.fr : FR_NONE;
    out->pre[k] = W.st == PS_CHARGE && W.pre;
    out->ir[k] = W.ir;
    out->vshow[k] = shown();
}

/* a feeder is the highest port voltage; every port counts, a disabled one too: its cell is connected all the same */
static void watch_feeders(const chg_in_t XD *in)
{
    static uint8_t XD k;
    static uint16_t XD top;
    for (top = k = 0; k < NPORTS; k++) if (P[k].v > top) top = P[k].v;
    if (top > in->setpoint + FEED_ON) feeder = 1;
    else if (top <= in->setpoint + FEED_OFF) feeder = 0;
}

void chg_pass(const chg_in_t XD *in, chg_out_t XD *out)
{
    uint8_t k;
    watch_feeders(in);
    out->any_active = 0; out->pulse = 0; out->boost = 0; out->fresh = 0;
    if (in->tgt != tgt_seen) { tgt_seen = in->tgt; for (k = 0; k < NPORTS; k++) P[k].told = 0; }    /* a new target: every pack is due its beep */
    if (meas_gap) meas_gap--;
    for (busy = k = 0; k < NPORTS; k++) if (P[k].st == PS_CHARGE || P[k].st == PS_WAIT) busy = 1;
    for (k = 0; k < NPORTS; k++) {
        out->event[k] = CE_NONE;
        W = P[k];
        one_port(in, k, &out->event[k]);
        if (in->run) tally();
        P[k] = W;
        if (W.st == PS_CHARGE || W.st == PS_WAIT) busy = 1;
        out->duty[k] = W.duty;
        out->sw[k] = W.sw;
        out->state[k] = W.st;
        out->want[k] = W.want;
        out->up[k] = W.st == PS_CHARGE || W.mp == MP_DRIVE ? W.up : 0;
        out->held[k] = W.st != PS_CHARGE || !W.t_held ? 0 : W.i <= I_OPEN ? 2 : 1;
        out->v[k] = W.v;
        out->i[k] = W.i;
        publish(out, k);
        if (W.st != PS_IDLE && !W.told) out->fresh |= (uint8_t)(1u << k);
        if (W.st == PS_FULL && (W.mp == MP_DRIVE || W.mp == MP_UNWIND)) out->pulse |= (uint8_t)(1u << k);
        if (W.st == PS_FULL && (W.mp == MP_REST || W.mp == MP_DRIVE)) out->boost = 1;
        if (W.st == PS_CHARGE || W.st == PS_BLEED || (out->pulse >> k & 1)) out->any_active = 1;
    }
}

/* by shifts and subtraction: the 32-bit divide of the compiler needs more direct RAM than is left */
int16_t chg_mah(int32_t net)
{
    static uint32_t XD n, d;
    static uint16_t XD q;
    static uint8_t XD b;
    n = (uint32_t)(net < 0 ? -net : net) >> 7;
    d = CHG_NET_PER_MAH >> 7;                                /* 873600 = 128 x 6825 */
    for (q = 0, b = 12; b;) {
        b--;
        if (n >= d << b) { n -= d << b; q |= (uint16_t)(1u << b); }
    }
    return net < 0 ? -(int16_t)q : (int16_t)q;
}
