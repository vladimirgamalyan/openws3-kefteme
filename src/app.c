#include "app.h"
#include "usb.h"
#include "board.h"
#include "hal.h"
#include "adc.h"
#include "lcd.h"
#include "ui.h"
#include "theme.h"
#include "cfg.h"
#include "cal.h"
#include "ctl.h"
#include "chg.h"
#include "sup.h"
#include "fmt.h"
#include "input.h"
#include "buzz.h"
#include "ports.h"
#include "layout.h"
#include "limits.h"
#include "dev.h"
#include "tele.h"
#include "cond.h"
#include "health.h"
#include "tmr.h"
#include "autost.h"
#include "wdl.h"
#if COLOR_TEST
#include "colortest.h"
#endif
#if FONT_TEST
#include "fonttest.h"
#endif

#define BOOT_RAIL_PASSES 150      /* the rail is brought up under the regulator for this many 2 ms steps before the display starts */
#define TEST_TRIES       3        /* the rail self-test: failed this many times with the rail up, it is fatal */
#define SELFTEST_TOL1    70       /* phase 1 (servo to the 3.80 V target) must land within this many counts of it ... */
#define SELFTEST_TOL2    80       /* ... phase 2 (servo to the 4.35 V target) within this many */
#define BG_GLITCH        15       /* bandgap counts (~1.4 % of VCC) off the baseline: treat as a supply glitch */
#define LCD_RECONFIG_PASSES 222   /* ~1 s */

static uint8_t  XD rail_hold, run, strap, stop_reason, alarm_ui;   /* alarm_ui: the STOP_* reason the display shows, 0 = none */
static uint32_t XD save_at;                      /* ms: a main-screen change is saved then (0 = nothing to save) */
#define SAVE_DELAY_MS 1500                       /* after the last tap: stepping through values writes the flash once */
/* Charging is always on (2026-12-17, the user's choice: fewer steps): no start and no stop on the buttons.  The run starts by itself
   once nothing stops it, and again after what stopped it; the current and the target change while it runs */
static uint8_t  XD vrun, vsel;                   /* sup.h VOLT_*: the target the ports work to; the one last picked (settings.volt) */
static uint32_t XD volt_at;                      /* ms: a new pick applies then */
static uint32_t XD resume_at;                    /* ms: the run starts by itself not before this */
static uint32_t XD note_at;                      /* ms: the sound or the timer was switched (the header says so for NOTE_MS) */
static uint8_t  XD note_kind;                    /* what it says: ui_state_t note */
static uint8_t  XD tvolt;                        /* the target the timer (tmr.h) set last: another one = picked by hand, the timer ends */
static uint8_t  XD busy;                         /* a port holds a cell (the last pass): the header is the charging one */
static uint8_t  XD wdt_note;                     /* the watchdog reset the chip (hal.h): the header says WDT RST until the first key */
#define VOLT_APPLY_MS 2000                       /* a new target applies this long after the last pick: a second tap takes it back first */
#define RESUME_MS     3000                       /* after the input, VCC or the rail is back: the run starts again this long later */
#define VLIM_RETRY_MS 60000                      /* after the input floor stopped it (limits.h vcut; fixed at 0 = no stop since 2026-12-17):
                                                    tries again this long later (a key: at once) */
#define NOTE_MS       1500
static int16_t  XD rail_duty;
static uint16_t XD bg_ref;                     /* slow baseline of the bandgap count: a jump away from it = a supply glitch */
static uint8_t  XD lcd_cnt, bg_quiet;
static uint8_t  XD stack_free, stack_div;     /* the stack's never-used bytes, read about once a second */
static uint8_t  XD screen;                    /* 0 = the main screen, SCR_DEV = developer mode (no menu, no diagnostics since 2026-12-17) */
static uint8_t  XD fatal_code, cond;          /* sup.h SF_* latched until the power is cycled; the condition now (SF_* or STOP_*), 0 = none */
static uint8_t  XD test_ok, test_tries;       /* the rail self-test: passed, failed so far */
static uint32_t XD test_at;                   /* ms: the next try */
static uint32_t XD t_next;
static uint32_t XD t_sec;                     /* ticks: the last whole second handed to the charger (chg_in_t.sec) */
static chg_in_t  XD cin;
static chg_out_t XD cout;
static ui_state_t XD ui;
static sup_in_t  XD sin;
static sup_out_t XD sout;
static tele_ctx_t XD tctx;                    /* what the telemetry reads (tele.h): pointers into the state above */

/* ------------------------------------------------------------------------------------------------------------- */

static void apply_limits(void) { lim_cfg.ilim = settings.ilim; lim_cfg.vmin = settings.vmin; lim_cfg.vcut = settings.vcut; lim_cfg.mode = settings.lmode; }

static void outputs_off(void)
{
    uint8_t k;
    for (k = 0; k < NPORTS; k++) { hal_pwm(k, 0); hal_sw(k, 0); }
    hal_global(0);
}

/* the rail setpoint of the run: the target's, raised by MEAS_BOOST while a port measures its pack's resistance (chg.h; the last pass's
   outputs: the charger asks a pass ahead) */
static uint16_t rail_sp(void) { return sup_setpoint(vrun) + (run && !rail_hold && cout.boost ? MEAS_BOOST : 0); }

/* one step of the rail regulator towards a setpoint (vu) */
static void rail_servo(uint16_t setpoint)
{
    rail_duty = ctl_rail_step((int16_t)adc_get(ADC_RAIL), (int16_t)setpoint);
    hal_rail((uint16_t)rail_duty);
}

/* Staggered shut-down: ports 1+4, 2+5, 3+6, 75 ms apart, so the supply never sees all six
 * loads drop at once.  Blocks ~0.23 s; the rail regulator is not serviced meanwhile. */
static void soft_stop(void)
{
    uint8_t s;
    for (s = 0; s < 3; s++) {
        hal_pwm(s, 0); hal_sw(s, 0);
        hal_pwm((uint8_t)(s + 3), 0); hal_sw((uint8_t)(s + 3), 0);
        hal_delay_ms(75);
    }
}

static void stop_run(uint8_t why)
{
    run = 0; stop_reason = why;
    if (why != STOP_NONE) tmr_edit = 0;              /* a stop (not a new target): the timer's edit mode closes with nothing applied, its
                                                        panel gives the cells back */
    resume_at = hal_ms() + (why == STOP_VLIM ? VLIM_RETRY_MS : RESUME_MS);
    tele_event(EV_STOPPED, why);
    chg_abort();
    soft_stop();
    hal_global(0);
}

/* A fatal condition: everything off, and it stays so until the power is cycled.  The loop goes on (fatal_pass): the host can still read
 * the unit, stop it, or flash it. */
static void go_fatal(uint8_t code)
{
    run = 0; chg_abort();
    hal_all_off();
    rail_duty = RAIL_DUTY_LOWEST;                    /* what hal_all_off set: the lowest rail (telemetry shows it) */
    screen = 0; fatal_code = code;
    buzz_play(PAT_ERROR);
}

/* The watchdog loop lockout (wdl.h, README.md "Watchdog loop lockout"): the 3rd watchdog reset in a row.  Whatever hung is not run
 * again: none of the rest of the boot (the rail brought up, the splash, the self-test, the charger's state) and no charge logic.  The
 * outputs stay as hal_init left them (every port off, no bleed, P5.2 low, the rail at its lowest; the main power enable on, as in any
 * fatal condition) and the input bypass is not switched on.  Then the main loop goes straight to fatal_pass, as after any fatal condition: the watchdog cleared each pass, the outputs held
 * off, the keys drained, the USB link served (command 6 still restarts the unit into the loader for a flash), the screen drawn.  Only
 * a power cycle or a flash ends it. */
static void lockout(void)
{
    hal_all_off();
    rail_duty = RAIL_DUTY_LOWEST;                    /* what hal_all_off set (telemetry shows it) */
    hal_irq_on();
    adc_prime();
    lcd_init();                                      /* twice, as the boot does: the first may be lost */
    hal_wdt_clear();
    lcd_init();
    hal_wdt_clear();
    screen = 0; fatal_code = SF_WDT; cond_forget();
    buzz_play(PAT_ERROR);                            /* once, as any fatal condition */
    t_next = hal_ticks();
    stack_free = hal_stack_free();
}

/* ------------------------------------------------------------------------------------------------------------- */
static uint8_t within(uint16_t r, uint16_t t, uint16_t tol) { return r + tol >= t && r < t + tol; }

static uint8_t selftest(void)
{
    uint8_t ph, n;
    uint16_t r[2];
    ctl_rail_reset(rail_duty);
    for (ph = 0; ph < 2; ph++) {
        for (n = 0; n < 100; n++) {
            adc_scan();
            rail_servo(sup_target(ph ? VOLT_4_35 : VOLT_3_80));
            hal_delay_ms(2);
        }
        r[ph] = adc_get(ADC_RAIL);
    }
    cond_test_readings(r[0], r[1]);
    return within(r[0], sup_target(VOLT_3_80), SELFTEST_TOL1) && within(r[1], sup_target(VOLT_4_35), SELFTEST_TOL2);
}

#if BYPASS_SETTLE
/* the build option of sup.h: the rail stays regulated meanwhile, as in the boot's first passes */
static void settle_bypass(void)
{
    uint16_t n;
    sup_settle_reset();
    for (n = 0; n < SETTLE_MAX; n++) {
        adc_scan(); rail_servo(sup_setpoint(vrun));
        if (sup_settle(adc_get(ADC_VIN))) { hal_profile(1); return; }
        hal_wdt_clear();                             /* up to 3 s in all, longer than the watchdog's 2.52 s */
        hal_delay_ms(SETTLE_MS);
    }
}
#endif

void app_boot(void)
{
    uint8_t n, lock;

    wdt_note = hal_wdt_reset();
    lock = wdl_boot(hal_keep(), wdt_note, 0);       /* the watchdog loop (wdl.h): its kept count first, before anything else runs; at 0
                                                        ms, where the clock starts at the reset (hal_ms would switch the interrupts on) */
    cfg_load();                                      /* flash reads are safe before anything is powered */
    apply_limits();                                  /* the input limits: fixed values (cfg.h) */
    input_reset(); buzz_reset(); buzz_enable(settings.sound);

    tctx.out = &cout; tctx.in = &cin; tctx.sup = &sout; tctx.rail_duty = &rail_duty;
    tctx.screen = &screen; tctx.run = &run; tctx.rail_hold = &rail_hold; tctx.strap = &strap;
    tctx.stop = &stop_reason; tctx.alarm = &alarm_ui; tctx.stack = &stack_free;
    tele_init(&tctx);

    hal_power(1);                                    /* main power enable, first on */
    strap = hal_strap();
    if (lock) { lockout(); return; }                 /* the 3rd watchdog reset in a row: nothing below runs */
#if !BYPASS_SETTLE
    if (!strap) hal_profile(1);                      /* P5.3 set when the strap is low */
#endif
    rail_duty = 100; hal_rail(100);                  /* rail PWM starts at 100/400 */
    ctl_rail_reset(rail_duty);
    hal_irq_on();

    adc_prime();
    vrun = vsel = settings.volt;
    for (n = 0; n < BOOT_RAIL_PASSES; n++) {         /* the rail comes up under the regulator; what is wrong with the supply or the rail is the main loop's */
        adc_scan(); rail_servo(sup_setpoint(vrun));
        tele_pass(PH_RAIL_WAIT);
        hal_delay_ms(2);
    }
    hal_wdt_clear();                                 /* the watchdog (2.52 s, hal.h) between the steps of the boot: each well under 1 s */
    lcd_init();                                      /* may be lost, see the logo */

    /* the logo waits until the rail has settled: an init made while the rail is being brought up
       can leave the panel black (cold starts), one made after it always worked */
    tele_pass(PH_SPLASH);
    hal_wdt_clear();
    lcd_init();
    ui_splash();
    buzz_play(PAT_BOOT);
    hal_wdt_clear();
    hal_delay_ms(1000);
    hal_wdt_clear();
#if BYPASS_SETTLE
    if (!strap) settle_bypass();                     /* P5.3 once the input is steady (sup.h) */
#endif
#if COLOR_TEST
    colortest_run();                                 /* the colour-test firmware: a display test, never charges, never returns */
#endif
#if FONT_TEST
    fonttest_run();                                  /* the font-test firmware: the same, for the fonts of the port cells */
#endif

    sup_reset();

    ui_main_init();
    adc_prime();
    bg_ref = adc_get(ADC_BANDGAP); lcd_cnt = 0; bg_quiet = 0;
    t_next = t_sec = hal_ticks();
    run = 0; stop_reason = 0; alarm_ui = 0; screen = 0; resume_at = hal_ms();
    fatal_code = cond = 0; cond_forget(); test_ok = test_tries = 0; test_at = 0;
    lim_reset();
    chg_boot();                                      /* no pack has a resistance yet */
    health_start();
    as_touch(hal_ms());                              /* automatic storage (autost.h): power-up is a change, the clock starts here */
    stack_free = hal_stack_free();                   /* after the boot, which may go deepest; then about once a second */
}

/* ------------------------------------------------------------------------------------------------------------- */
/* main-screen changes: written once, a while after the last tap or when charging starts */
static void save_main(void) { save_at = 0; cfg_save(); }
static void save_later(void) { save_at = hal_ms() + SAVE_DELAY_MS; if (!save_at) save_at = 1; }

/* the timer's edit mode closed by a hold (handle_buttons): a sound and a note in the header (TIMER while one runs, TMR OFF), also when
   nothing changed, so the owner hears it was taken; set, it starts at storage, and its hours are kept for the next time */
static void timer_closed(uint8_t e)
{
    if (e == TE_NONE) return;
    if (e == TE_SET) { settings.volt = tvolt = VOLT_3_85; settings.tmr_last = tmr_hours; save_later(); }
    note_kind = tmr_hours ? 3 : 4;
    note_at = hal_ms(); if (!note_at) note_at = 1;
    buzz_play(tmr_hours ? PAT_SET : PAT_TOFF);                  /* the sound says how the timer is left: rising on, falling off */
}

static uint8_t start_run(void)
{
    if (save_at) save_main();
    if (run || sout.stop != STOP_NONE || fatal_code || !test_ok) return 0;
    run = 1; stop_reason = 0; chg_init(); lim_reset();      /* not health_start: the melody stays given for packs that were done */
    return 1;
}

/* ---- developer mode's screen (the only one besides the main screen and the conditions) ---- */
static void dev_screen(void) { ui_message(R_BAD, "DEV MODE", "HOLD BOTH KEYS TO EXIT", 0, 0); }

/* developer mode (dev.h): every output off first, the rail stays regulated where it is */
static void dev_enter(uint8_t session)
{
    outputs_off();
    tmr_edit = 0;                                    /* the timer's edit mode, if open, closes with nothing applied */
    dev_reset(sup_setpoint(vrun), rail_duty, strap ? 0 : DF_PROFILE, session);     /* the profile pin as at boot */
    if (screen != SCR_DEV) { screen = SCR_DEV; dev_screen(); }
}

static void dev_leave(void)
{
    outputs_off();
    hal_profile(!strap);
    ctl_rail_reset(rail_duty);
    chg_boot(); lim_reset(); health_start();         /* the ports were not watched: a pack may have been swapped, its resistance and its
                                                        beep are forgotten */
    screen = 0;
    stop_reason = 0; resume_at = hal_ms();           /* the run starts again by itself */
    as_touch(hal_ms());                              /* a change for automatic storage (autost.h) */
    ui_main_init();
    buzz_play(PAT_KEY);
}

/* one of OpenWS3's menu items set by the host (USB.md, command 11).  Custom build (2026-12-17): there is no menu and only the sound is
   still a setting; the items now fixed (0 MAX IN AMPS, 1 MIN IN VOLTS, 2 BELOW MIN, 3 REGULATION, 5 THEME, 6 DISABLE USB POWER; cfg.h)
   and 7 (NOMINAL MAH, gone with the wear estimate) are refused like a value out of range */
static uint8_t set_item(uint8_t item, uint8_t v)
{
    if (item != 4 || v > 1) return 0;
    settings.sound = v;
    buzz_enable(settings.sound);
    cfg_save();
    return 1;
}

/* host commands (USB.md): executed here, in the main loop, with the same rules as the buttons */
static void usb_service(void)
{
    uint8_t c[USB_CMD], res = 0;
    if (!usb_cmd_get(c)) return;
    switch (c[0]) {
    /* stop: until START or a key (charging is always on: the host's stop is the only one that waits for someone) */
    case CMD_STOP: if (run) stop_run(STOP_USER); else stop_reason = STOP_USER; break;
    case CMD_START:                                                                                  /* start (not in developer mode) */
        if (stop_reason == STOP_USER) stop_reason = 0;
        res = screen != SCR_DEV && (run || start_run()) ? 0 : 1;
        break;
    case CMD_SET_CURRENT:                                                                            /* set current (units), also while charging; */
        if (!cal_cur_clamp(c[1])) { res = 1; break; }                                                /* a step above 0.6 A is clamped to 0.6 A */
        settings.cur = cal_cur_clamp(c[1]); cfg_save();
        break;
    case CMD_SET_VOLTAGE:                                                                            /* set the target voltage, 4.35 V or 3.85 V */
        if (!sup_volt_allowed(c[1])) { res = 1; break; }                                             /* only; it applies as a tap's does */
        settings.volt = c[1]; cfg_save();
        break;
    case CMD_PING: break;                                                                     /* ping */
    case CMD_ISP: if (run) stop_run(STOP_USER); hal_reboot_isp(); break;                     /* reboot into the USB ISP loader (charging stopped first) */
    case CMD_DEV_ENTER:                                                                            /* developer mode, byte 1 = session (charging stopped */
        if (fatal_code || (screen == SCR_DEV && dev_taken(c[1]))) { res = 1; break; }          /* first; not while another host drives it) */
        if (run) stop_run(STOP_USER);
        dev_enter(c[1]);
        break;
    case CMD_DEV_SET: if (screen != SCR_DEV || !dev_set(c)) res = 1; break;                     /* developer mode: the outputs (the owner only) */
    case CMD_DEV_LEAVE: if (screen == SCR_DEV) dev_leave(); break;                                 /* leave developer mode */
    case CMD_PORT_VALUE: res = 1; break;          /* OpenWS3's own value per port: this build has none (2026-12-16), every port takes CURRENT */
    case CMD_SET_ITEM: res = screen || !set_item(c[1], c[3]); break;                              /* an item: byte 1 = item, byte 3 = value; not in developer mode */
    case CMD_WDT_TEST:                               /* the watchdog test (USB.md): developer mode and the key 'W' 'D' 'T' in bytes 1, 3, 4 only */
        if (screen != SCR_DEV || c[1] != 'W' || c[3] != 'D' || c[4] != 'T') { res = 1; break; }
        hal_all_off();
        ui_message(R_BAD, "WDT TEST", "RESET IN 3 S", 0, 0);
        for (;;) ;                                   /* a hung main loop: nothing clears the watchdog (the interrupts still run), which resets
                                                        the chip 2.52 s later */
    default: res = 2; break;
    }
    if (res != 2 && c[0] != CMD_PING) as_touch(hal_ms());   /* a command is a change for automatic storage (autost.h), refused or
                                                                not (someone is at the host); PING and an unknown code are not, nor
                                                                the telemetry (IN reports, no command) */
    tele_cmd(c[2], res);
}

static void handle_buttons(void)
{
    uint8_t ev;
    input_style(screen ? IS_NAV : IS_MAIN);
    while ((ev = input_get()) != EV_NONE) {
        as_touch(hal_ms());                              /* any key is a change for automatic storage (autost.h): taps, holds, both,
                                                            the timer's edit mode, a key that does nothing now */
        if (screen == SCR_DEV) { if (ev == EV_BACK) dev_leave(); continue; }     /* the buttons are only watched (page 3) */
        if (cond) continue;                              /* a condition is on the screen: it clears by itself (the waiting ones) or
                                                            by a power cycle (a fatal one, fatal_pass); the keys do nothing meanwhile */
        if (wdt_note) { wdt_note = 0; buzz_play(PAT_KEY); continue; }     /* WDT RST in the header: the first key only takes it away */
        if (tmr_edit) {                                  /* the timer's edit mode (tmr.h): a tap steps its hours, the right one up, the
                                                            left one down; a hold of the right one applies them (SET), of the left one
                                                            turns the timer off (OFF); both buttons do nothing.  Left alone it closes
                                                            with nothing applied (timer_pass) */
            if (ev == EV_B1 || ev == EV_B2) { tmr_edit_step(ev == EV_B2, hal_ms()); buzz_play(PAT_KEY); }
            else if (ev == EV_B2_LONG) timer_closed(tmr_edit_apply(hal_ms()));
            else if (ev == EV_B1_LONG) timer_closed(tmr_edit_off());
            continue;
        }
        if (ev == EV_OK || ev == EV_BACK) continue;      /* both buttons together: nothing since 2026-12-17 (they opened the settings
                                                            menu, which is gone) */
        if (!run) {                                      /* a key ends a host's stop, and a wait after the input floor stopped the run */
            if (stop_reason == STOP_USER) stop_reason = 0;
            resume_at = hal_ms();
        }
        switch (ev) {
        case EV_B1:                                      /* the current, also while charging: the ports follow it at once */
            settings.cur = cal_ma_step_up(settings.cur);
            buzz_play(PAT_KEY);
            save_later();
            break;
        case EV_B1_LONG:                                 /* the timer "ready in N hours" (tmr.h): its edit mode opens, at the running
                                                            timer's hours or at those set last (8 the first time) */
            tmr_edit_open(settings.tmr_last, hal_ms());
            buzz_play(PAT_KEY);
            break;
        case EV_B2:                                      /* 4.35 V <-> 3.85 V; it applies VOLT_APPLY_MS after the last tap (volt_pass) */
            settings.volt = sup_volt_toggle(settings.volt);
            buzz_play(PAT_KEY);
            save_later();
            break;
        case EV_B2_LONG:                                 /* the sound on or off (as on the stock firmware, by the user's memory); the beep says it is on */
            settings.sound = (uint8_t)!settings.sound;
            buzz_enable(settings.sound);
            buzz_play(PAT_KEY);
            note_kind = settings.sound ? 2 : 1;
            note_at = hal_ms(); if (!note_at) note_at = 1;
            save_later();
            break;
        }
    }
}

/* The rail self-test (rail authority: it must servo to the 3.80 V and 4.35 V levels), once, as soon as nothing waits and the rail is up.  A
 * low input is not a failure of it: that waits first.  Starting a run needs it passed. */
static void test_step(void)
{
    if (selftest()) test_ok = 1;
    else if (++test_tries >= TEST_TRIES) go_fatal(SF_TEST);
    else test_at = hal_ms() + 1000;
    sup_reset();                                     /* the rail went through two levels: its counters start again */
}

/* A fatal condition: nothing is driven, nothing but the host link works. */
static void fatal_pass(void)
{
    hal_all_off();
    while (input_get() != EV_NONE) ;
    usb_service();
    cond_show(fatal_code);
    tele_pass(PH_FATAL);
}

/* one control pass takes PASS_TICKS: wait for its start */
static void pace(void)
{
    while ((int32_t)(hal_ticks() - t_next) < 0) ;
    t_next += PASS_TICKS;
    if ((int32_t)(hal_ticks() - t_next) > 4 * PASS_TICKS) t_next = hal_ticks();       /* fell behind: do not burst */
}

/* Supervision (sup.h): the input, VCC and the rail.  A condition that waits to clear (cond) shows on the screen; a fatal one ends the
   pass (returns 0).  The rail self-test runs here once nothing waits. */
static uint8_t supervise(void)
{
    sin.vin = adc_get(ADC_VIN); sin.rail = adc_get(ADC_RAIL); sin.rail_sat = adc_saturated(ADC_RAIL); sin.bandgap = adc_get(ADC_BANDGAP); sin.adc0 = adc_get(0);
    sin.setpoint = screen == SCR_DEV ? dev_setpoint() : rail_sp();             /* the rail's band follows a raised setpoint */
    sup_pass(&sin, &sout);
    if (sout.fatal) { go_fatal(sout.fatal); return 0; }
    cond = sout.stop;                                /* STOP_VIN, STOP_VCC, STOP_RAIL: waiting, on the screen */
    if (!test_ok && screen != SCR_DEV && !run && !cond && sout.rail_up && (int32_t)(hal_ms() - test_at) >= 0) test_step();
    if (sout.stop != STOP_NONE && (int32_t)(hal_ms() + RESUME_MS - resume_at) > 0) resume_at = hal_ms() + RESUME_MS;     /* from when it is over */
    if (!cond && !test_ok && test_tries) cond = C_TESTING;
    return 1;
}

/* the timer (tmr.h): its edit mode left alone closes with nothing applied, quietly; then storage until its charge phase, then full
   charge (saved: after a power cut the run goes on at it); a voltage picked by hand (the right button, the host) ends it */
static void timer_pass(void)
{
    tmr_edit_pass(hal_ms());
    if (!tmr_hours) return;
    if (settings.volt != tvolt) { tmr_off(); return; }
    if (tmr_pass(hal_ms(), cal_set_to_ma(settings.cur)) == TP_CHARGE) { settings.volt = tvolt = VOLT_4_35; save_later(); }
}

/* the target: a new pick applies VOLT_APPLY_MS after the last one, and every port starts again, as a stop and a start did before; then
   the run starts by itself once nothing stops it */
static void volt_pass(void)
{
    if (settings.volt != vsel) { vsel = settings.volt; volt_at = hal_ms() + VOLT_APPLY_MS; }
    if (vrun != vsel && (int32_t)(hal_ms() - volt_at) >= 0) {
        vrun = vsel;
        if (vrun == VOLT_4_35) as_touch(hal_ms());   /* full charge by any path (a key, the host, the timer): the 24 h of automatic
                                                        storage start again; its own switch to storage is no change (it stays quiet) */
        if (run) { stop_run(STOP_NONE); resume_at = hal_ms(); }
    }
    if (run) resume_at = hal_ms();                   /* kept recent: a time over 24 days old would read as the future */
    if (!run && stop_reason != STOP_USER && test_ok && sout.stop == STOP_NONE && (int32_t)(hal_ms() - resume_at) >= 0) start_run();
}

/* Display self-healing: re-send the panel settings about once a second; after a sudden VCC dip (bandgap count jumps off its baseline)
   also repaint everything, since a glitch can scramble the panel's rotation, colours and picture */
static void lcd_watch(void)
{
    int16_t d = (int16_t)sin.bandgap - (int16_t)bg_ref;
    bg_ref = (uint16_t)((int16_t)bg_ref + (d >> 5));
    if (bg_quiet) bg_quiet--;
    if ((d > BG_GLITCH || d < -BG_GLITCH) && !bg_quiet) {         /* at most once a second: a supply falling over many steps would repaint all the way */
        bg_ref = sin.bandgap; bg_quiet = LCD_RECONFIG_PASSES;
        lcd_wake(); hal_delay_ms(5); lcd_reconfig();
        if (screen) dev_screen(); else if (!cond) ui_main_init();
        cond_forget();                               /* a condition on the screen is drawn again */
    } else if (++lcd_cnt == LCD_RECONFIG_PASSES - 2) {
        lcd_wake();                                  /* the settings follow two passes (9 ms) later: no busy wait */
    } else if (lcd_cnt >= LCD_RECONFIG_PASSES) {
        lcd_cnt = 0;
        lcd_reconfig();
    }
}

/* The user limits (limits.h): the gate on the port duties, or a stop when a STOP-mode limit is exceeded */
static void limit_pass(void)
{
    uint8_t k;
    if (run && !rail_hold) {
        for (k = 0; k < NPORTS; k++) {
            lim_in.charging[k] = cout.state[k] == PS_CHARGE || (cout.pulse >> k & 1); lim_in.want[k] = cout.want[k];     /* a measuring pulse draws as a charge does */
            lim_in.v[k] = cout.v[k]; lim_in.i[k] = cout.i[k]; lim_in.up[k] = cout.up[k];
        }
        lim_in.rail = adc_get(ADC_RAIL); lim_in.vin = adc_get(ADC_VIN);
        lim_pass();
        if (lim_out.trip) { stop_run(STOP_VLIM); buzz_play(PAT_ERROR); }
    } else {
        lim_reset();
    }
    cin.lim = lim_out.on; cin.rise = lim_out.rise; cin.cut = lim_out.cut; cin.excess = lim_out.excess;
}

/* The charger: the readings and settings in, the duties and switch pins out (not while the rail is paused: nothing is driven then) */
static void charge_pass(void)
{
    static uint8_t XD on;
    uint8_t k;
    for (k = 0; k < NPORTS; k++) { cin.v_now[k] = adc_now(port_v_ch(k)); cin.i_now[k] = adc_now(port_i_ch(k)); }
    cin.rail = adc_get(ADC_RAIL);
    /* real seconds for the charger's time limits, from the tick counter (32 bits at 2 kHz: the difference is right across its wrap,
       unlike hal_ms); a time the charger is not called (rail pause) is dropped here, not counted */
    if ((uint32_t)(hal_ticks() - t_sec) > 255u * TICK_HZ) t_sec = hal_ticks() - 255u * TICK_HZ;   /* a long time away (developer mode) */
    for (cin.sec = 0; (uint32_t)(hal_ticks() - t_sec) >= TICK_HZ; t_sec += TICK_HZ) cin.sec++;
    cin.tgt = sup_target(vrun); cin.setpoint = sup_setpoint(vrun); cin.run = run;
    cin.meas = vrun == VOLT_3_85;                    /* the resistance measurement: at the storage target only (also the timer's storage phase) */
    for (k = 0; k < NPORTS; k++) { cin.iset[k] = settings.cur; cin.en[k] = 1; }     /* every port: the one current, none sits a run out */
    if (rail_hold) { outputs_off(); chg_cut(); return; }
    chg_pass(&cin, &cout);

    if (!run) { outputs_off(); return; }
    for (on = k = 0; k < NPORTS; k++) on |= cout.state[k] == PS_CHARGE;
    hal_global(on || cout.pulse);                    /* the port path is connected only while a port charges (or measures): a cell above
                                                        the rail would feed it */
    for (k = 0; k < NPORTS; k++) {
        hal_pwm(k, cout.duty[k]);
        hal_sw(k, cout.sw[k]);
        if (cout.event[k] == CE_FULL) { if (!tmr_hours && !as_quiet) buzz_play(PAT_DONE); tele_event(EV_PORT_FULL, k); }    /* the
                                                                                    timer, automatic storage: quiet */
        if (cout.event[k] == CE_FAULT) { buzz_play(PAT_ERROR); tele_event(EV_PORT_FAULT, k); }
    }
    /* when every occupied port is done and none is in fault, the melody (health.h; it replaces the double beep of the last port).  With
       the timer only at full charge, in its charge phase (the target applied: not storage reached just before), and that ends it.  Not
       after automatic storage (autost.h): the bleed down would make one, at night */
    if (health_pass(&cout) && !as_quiet && (!tmr_hours || (tmr_charge && vrun == VOLT_4_35))) { buzz_play(PAT_ALL_DONE); tmr_off(); }
}

/* Automatic storage (autost.h, README.md "Automatic storage"): packs sat finished at 4.35 V for 24 h since the last change go to 3.85 V
   storage by themselves.  The changes the app itself reports (the rest are in handle_buttons, usb_service, volt_pass, dev_leave and
   app_boot): a pack put in or taken out (as_ports, from the outputs of this pass: only while running and not paused, as a stop shows
   every port IDLE), and the timer, which holds the clock at zero all the time it runs or its edit mode is open, so the 24 h count from
   its end whatever its length.  The switch goes through the normal path of a pick (volt_pass: applied 2 s later, every port starting
   again), saved so a power cut keeps storage; no sound (it may be night), and quiet until the next change (charge_pass, ui_fill) */
static void auto_store_pass(void)
{
    uint8_t ok = 0;
    if (tmr_hours || tmr_edit) as_touch(hal_ms());
    if (run && !rail_hold) ok = as_ports(&cout, hal_ms());
    if (as_pass(hal_ms(), ok && vrun == VOLT_4_35 && vsel == VOLT_4_35 && !tmr_hours && !tmr_edit)) { settings.volt = VOLT_3_85; save_later(); }
}

/* what the main screen shows (ui.h).  down: bit k, port k's last work was a bleed, so the rest and the test after it stay blue
   (theme.h th_cell); charging, done, a fault or no cell end it */
static uint8_t XD down;
static uint8_t XD gone;                            /* bit k: port k read empty while idle: its count was another cell's, not shown */
static uint16_t XD vmean[NPORTS], vshow[NPORTS];   /* the voltage shown (fmt.h vdisp_*): its mean (vu x16), the step shown (mV) */
static uint16_t XD vin_mean, vin_show;             /* the same for the input voltage in the header (fmt.h vin_hold) */

static void ui_fill(void) REENT                  /* its temporaries on the stack: direct RAM is full */
{
    uint8_t k, m;
    /* the header shows what is picked (a new target before it applies); the charging header while a port holds a cell */
    ui.volt = settings.volt; ui.iset = settings.cur; ui.tgt = sup_target(settings.volt); ui.alarm = alarm_ui == STOP_VLIM ? STOP_VLIM : STOP_NONE;      /* the others are screens of their own */
    ui.note = note_at && (int32_t)(hal_ms() - note_at) < NOTE_MS ? note_kind : 0;
    if (!ui.note) { note_at = 0; ui.note = wdt_note ? UI_NOTE_WDT : as_quiet ? UI_NOTE_STORAGE : 0; }   /* after a watchdog reset, until
                                                                            the first key; after automatic storage, until the next change */
    ui.tmin = tmr_left_min(hal_ms()); ui.tshow = tmr_show(hal_ms());
    ui.tblank = (uint8_t)((hal_ms() >> 9) & 1);                           /* the colon blinks: 0.5 s on, 0.5 s off */
    ui.tedit = tmr_edit; ui.tval = tmr_val;
    vin_mean = vdisp_mean(vin_mean, sin.vin);
    vin_show = vin_hold(vin_show, cal_vin_mv(vdisp_vu(vin_mean)));
    ui.vin = vin_show;
    ui.blink = (uint8_t)((hal_ms() >> 9) & 1);
    for (k = 0; k < NPORTS; k++) {
        vmean[k] = vdisp_mean(vmean[k], cout.vshow[k]);          /* the pack's own voltage while loaded (chg.h) */
        vshow[k] = vdisp_hold(vshow[k], cal_port_mv(vdisp_vu(vmean[k])));
        ui.state[k] = cout.state[k]; ui.v[k] = vshow[k]; ui.i[k] = cout.i[k]; ui.parked[k] = (uint8_t)(cout.held[k] == 2);
        m = (uint8_t)(1u << k);
        if (cout.state[k] == PS_BLEED) down |= m;
        else if (cout.state[k] != PS_REST && cout.state[k] != PS_PROBE) down &= (uint8_t)~m;
        ui.down[k] = (uint8_t)((down & m) != 0);
        if (cout.state[k] != PS_IDLE) gone &= (uint8_t)~m;                   /* a run works the port: its count is this cell's */
        else if (cout.v[k] < V_DEAD) gone |= m;                               /* taken out after a stop: the count goes with it */
        ui.mah[k] = (gone & m) ? 0 : chg_mah(cout.net[k]);                   /* kept after a stop, until the next run (chg_init) */
        ui.fault[k] = cout.fault[k];
        ui.ir[k] = vrun == VOLT_3_85 ? cout.ir[k] : 0;                      /* the pack's resistance: shown at storage only */
    }
    for (busy = k = 0; k < NPORTS; k++) if (cout.state[k] != PS_IDLE) busy = 1;
    ui.run = busy;
}

/* One piece of the display per pass (the bus is slow): the screen of a condition, or one element of the main screen.  (Developer mode
   returns before this: its screen is drawn once.) */
static void display_pass(void)
{
    ui_fill();
    if (cond) {
        tmr_edit = 0;                                /* the timer's edit mode closes with nothing applied: the keys do nothing now */
        cond_show(cond);                             /* the screen of the condition replaces the main screen */
    } else {
        if (cond_shown()) { cond_forget(); ui_main_init(); }              /* the condition is over: the main screen again */
        ui_main_step(&ui);                               /* one element per pass: at the bus rate a big one takes ~5 ms */
    }
}

void app_pass(void)
{
    pace();
    hal_wdt_clear();                                 /* the one place the running firmware clears the watchdog (hal.h): a pass that does not
                                                        come round within 2.52 s resets the chip */
    adc_scan();
    if (!++stack_div) stack_free = hal_stack_free();
    if (fatal_code) { fatal_pass(); return; }
    wdl_pass(hal_keep(), hal_ms());                  /* 6 h of running clear the watchdog loop's count (wdl.h) */
    handle_buttons();
    usb_service();
    if (save_at && (int32_t)(hal_ms() - save_at) >= 0) save_main();
    if (screen != SCR_DEV) rail_servo(rail_sp());                                 /* developer mode runs the rail itself */

    if (!supervise()) return;
    lcd_watch();

    alarm_ui = sout.stop ? sout.stop : !run && stop_reason == STOP_VLIM ? STOP_VLIM : STOP_NONE;
    if (run && sout.stop != STOP_NONE && sout.stop != STOP_RAIL) stop_run(sout.stop);
    /* the rail out of band for long is a pause, not a stop: nothing is driven, charging resumes by itself with a fresh soft ramp */
    rail_hold = (uint8_t)(run && sout.stop == STOP_RAIL);
    if (screen == SCR_DEV) {                         /* developer mode: the host drives the outputs, the guards in dev.c */
        rail_duty = dev_pass(sout.stop == STOP_VIN || sout.stop == STOP_VCC, sout.fan);
        tele_pass(PH_RUN);
        return;
    }
    hal_fan(sout.fan);
    if (sout.stop == STOP_RAIL && !buzz_busy()) buzz_play(PAT_RAIL_ALARM);
    timer_pass();
    volt_pass();

    limit_pass();
    charge_pass();
    auto_store_pass();

    display_pass();
    tele_pass(PH_RUN);
}
