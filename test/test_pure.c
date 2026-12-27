/* Host unit tests for the pure modules (cal, ctl).  make test */
#include <stdio.h>
#include <stdlib.h>
#include "cal.h"
#include "ctl.h"
#include "fmt.h"
#include "cfg.h"
#include "theme.h"
#include "layout.h"
#include "input.h"
#include "buzz.h"
#include "limits.h"
#include "sup.h"
#include "tmr.h"
#include "autost.h"
#include "wdl.h"
#include <string.h>
#include <stddef.h>

#include "check.h"
#define NEAR(a, b, tol) CHECK(abs((int)(a) - (int)(b)) <= (tol))

static void t_cal(void)
{
    NEAR(cal_port_mv(3822), 4199, 2);        /* the 4.20 V target 3822 is 4.20 V */
    NEAR(cal_port_mv(3958), 4349, 2);        /* 4.35 V */
    NEAR(cal_port_mv(3458), 3799, 2);        /* 3.80 V */
    NEAR(cal_port_mv(3504), 3850, 2);        /* 3.85 V */
    NEAR(cal_port_mv(3532), 3880, 2);        /* raw 3532 -> 3.88 V */
    CHECK(cal_port_mv(0) == 0);
    NEAR(cal_port_mv(4095), 4499, 2);
    NEAR(cal_ma_to_port(cal_port_ma(70)), 70, 1);
    CHECK(cal_ma_to_port(1000) == 68);       /* 1 A = 68.25 counts, rounded down */
    NEAR(cal_port_ma(21), 308, 1);           /* iset 21 counts = 0.308 A */
    NEAR(cal_port_ma(91), 1333, 2);
    CHECK(cal_port_ma(0) == 0);
    NEAR(cal_vin_mv(2999), 19700, 40);       /* 19.7 V at a filtered input reading of 2999 */
    CHECK(cal_set_to_ma(21) == 300);
    CHECK(cal_set_to_ma(91) == 1300);
    CHECK(cal_set_to_ma(42) == 600);
    /* custom build: 0.3, 0.4, 0.5, 0.6 A only */
    CHECK(CUR_MIN == 21 && CUR_MAX == 42);
    CHECK(cal_ma_step_up(21) == 28 && cal_ma_step_up(28) == 35 && cal_ma_step_up(35) == 42);
    CHECK(cal_ma_step_up(42) == CUR_MIN);    /* wraps after 0.6 A */
    CHECK(cal_ma_step_up(84) == CUR_MIN && cal_ma_step_up(91) == CUR_MIN);   /* an old value above 0.6 A: back to the start */
    CHECK(cal_ma_step_up(250) == CUR_MIN);   /* never overflows the 8-bit domain */
    { int u, n = 0; for (u = 0; u < 256; u++) if (cal_cur_valid((uint8_t)u)) { n++; CHECK(u == 21 || u == 28 || u == 35 || u == 42); } CHECK(n == 4); }
    { int u, x = 21; for (u = 0; u < 12; u++) { x = cal_ma_step_up((uint8_t)x); CHECK(x >= 21 && x <= 42); } }   /* B1 taps cycle 0.3 .. 0.6 A */
    /* the old steps clamp to 0.6 A, anything else is not a current */
    CHECK(cal_cur_clamp(21) == 21 && cal_cur_clamp(42) == 42 && cal_cur_clamp(49) == 42 && cal_cur_clamp(91) == 42);
    CHECK(cal_cur_clamp(0) == 0 && cal_cur_clamp(1) == 0 && cal_cur_clamp(20) == 0 && cal_cur_clamp(22) == 0 && cal_cur_clamp(98) == 0 && cal_cur_clamp(255) == 0);
    { int u; for (u = 0; u < 256; u++) CHECK(cal_cur_clamp((uint8_t)u) == 0 || cal_cur_valid(cal_cur_clamp((uint8_t)u))); }
}

static void t_clamp(void)
{
    CHECK(ctl_clamp_duty(-5) == 0);
    CHECK(ctl_clamp_duty(0) == 0);
    CHECK(ctl_clamp_duty(PWM_PERIOD) == PWM_PERIOD);
    CHECK(ctl_clamp_duty(PWM_PERIOD + 1) == PWM_PERIOD);
    CHECK(ctl_clamp_duty(1000000L) == PWM_PERIOD);
    CHECK(ctl_clamp_duty(-1000000L) == 0);
}

static void t_port(void)
{
    CHECK(ctl_port_step(200, 21, 25) == 198);       /* too much current -> back off by err/2 */
    CHECK(ctl_port_step(200, 21, 17) == 202);
    CHECK(ctl_port_step(200, 21, 22) == 199);       /* err -1: 200 - 0.5 = 199.5 truncates to 199 (floor) */
    CHECK(ctl_port_step(200, 21, 23) == 199);       /* err -2 */
    CHECK(ctl_port_step(200, 21, 24) == 198);       /* err -3: 198.5 -> 198 */
    CHECK(ctl_port_step(200, 22, 21) == 200);       /* err +1: 200.5 -> 200 */
    CHECK(ctl_port_step(399, 91, 0) == PWM_PERIOD); /* clamps high */
    CHECK(ctl_port_step(3, 0, 100) == 0);           /* clamps low */
    CHECK(ctl_port_step(0, 21, 21) == 0);
}

/* A crude rail plant: ADC8 falls with duty (the slope measured on the bench is shallower; the boot
 * self-test implies >= 2.5 counts/duty with P4.7 on).  The loop must settle without windup. */
static int16_t plant(int16_t duty) { int32_t v = 4333 - 5 * (int32_t)duty / 2; return v > 4095 ? 4095 : (int16_t)v; }

static void t_rail(void)
{
    int16_t duty = 100;
    int i;
    ctl_rail_reset(100);
    for (i = 0; i < 4000; i++) duty = ctl_rail_step(plant(duty), 3958);
    NEAR(plant(duty), 3958, 3);
    CHECK(duty > 0 && duty < PWM_PERIOD);

    /* unreachable setpoint: duty pins at the limit, integral stays bounded, and recovery is quick */
    ctl_rail_reset(100);
    for (i = 0; i < 20000; i++) duty = ctl_rail_step(plant(duty), 3000);
    CHECK(duty == PWM_PERIOD);
    CHECK(labs(ctl_rail_integral()) <= 100000L);
    for (i = 0; i < 4000; i++) duty = ctl_rail_step(plant(duty), 3958);
    NEAR(plant(duty), 3958, 3);

    /* the other end: a rail that can never fall to the setpoint pins duty at 0 */
    ctl_rail_reset(100);
    for (i = 0; i < 20000; i++) duty = ctl_rail_step(4095, 4300);
    CHECK(duty == 0);

    /* at setpoint with zero integral nothing moves */
    ctl_rail_reset(150);
    CHECK(ctl_rail_step(3958, 3958) == 150);

    /* step response: a +30 count disturbance is rejected, with bounded overshoot */
    ctl_rail_reset(150);
    {
        int16_t worst = 0, m;
        for (i = 0; i < 3000; i++) {
            m = plant(duty = ctl_rail_step(plant(duty) + (i > 500 ? 30 : 0), 3958));
            if (i > 600 && abs(m - 3958) > worst) worst = (int16_t)abs(m - 3958);
        }
        NEAR(plant(duty) + 30, 3958, 4);
        CHECK(worst < 40);
    }
}

static void t_fmt(void)
{
    char b[8];
    CHECK(fmt_v2(b, 4197) == 5 && !strcmp(b, "4.20V"));
    CHECK(!strcmp((fmt_v2(b, 0), b), "0.00V"));
    CHECK(!strcmp((fmt_v2(b, 4204), b), "4.20V"));
    CHECK(!strcmp((fmt_v2(b, 4205), b), "4.21V"));   /* round half up */
    CHECK(!strcmp((fmt_v2(b, 65535), b), "9.99V"));   /* clamps, never overruns */
    CHECK(!strcmp((fmt_vin(b, 5000), b), "5.00V") && !strcmp((fmt_vin(b, 19680), b), "19.68V") && !strcmp((fmt_vin(b, 9996), b), "10.00V"));
    CHECK(fmt_vin(b, 65535) == 6 && !strcmp(b, "65.54V"));
    CHECK(!strcmp((fmt_v1(b, 19680), b), "19.7V"));
    CHECK(!strcmp((fmt_v1(b, 5000), b), "5.0V"));
    CHECK(!strcmp((fmt_v1(b, 65535), b), "65.5V"));   /* near uint16 max: must not wrap (int is 16-bit on target) */
    CHECK(!strcmp((fmt_v2(b, 65530), b), "9.99V"));
    CHECK(!strcmp((fmt_a1(b, 300), b), "0.3A"));
    CHECK(!strcmp((fmt_a1(b, 1300), b), "1.3A"));
    CHECK(!strcmp((fmt_a1(b, 10000), b), "10.0A"));
    CHECK(fmt_a1(b, 65535) == 5 && !strcmp(b, "65.5A"));
    CHECK(!strcmp((fmt_a2(b, 312), b), "0.31A") && !strcmp((fmt_a2(b, 0), b), "0.00A") && !strcmp((fmt_a2(b, 65535), b), "9.99A"));
    CHECK(!strcmp((fmt_u(b, 0), b), "0") && !strcmp((fmt_u(b, 65535), b), "65535") && !strcmp((fmt_u(b, 3958), b), "3958"));
}

static void press(uint8_t btn, int ms)
{
    int k;
    for (k = 0; k < ms; k++) input_tick(btn == 1, btn == 2);
    input_tick(0, 0);
}

static void hold(uint8_t b1, uint8_t b2, int ticks)
{
    int k;
    for (k = 0; k < ticks; k++) input_tick(b1, b2);
}

static void t_input(void)
{
    int k, n, t[80], ok;
    input_reset();
    press(1, 9);   CHECK(input_get() == EV_NONE);              /* bounce (< 10 ticks) */
    press(1, 100); CHECK(input_get() == EV_B1); CHECK(input_get() == EV_NONE);
    press(2, 100); CHECK(input_get() == EV_B2);
    press(1, REP_DELAY - 1); CHECK(input_get() == EV_B1);      /* just under the repeat delay: still a tap */
    /* two buttons one after the other are independent */
    press(1, 50); press(2, 50);
    CHECK(input_get() == EV_B1); CHECK(input_get() == EV_B2);
    /* the queue drops events instead of overflowing */
    for (k = 0; k < 10; k++) press(1, 50);
    k = 0; while (input_get() != EV_NONE) k++;
    CHECK(k == 3);

    /* holding: the first repeat after REP_DELAY (no tap on release), then every REP_SLOW x4, REP_MID x8, REP_FAST */
    input_reset();
    n = 0;
    for (k = 1; k <= 5000; k++) { input_tick(0, 1); if (input_get() == EV_B2_REP && n < 80) t[n++] = k; }
    input_tick(0, 0);
    CHECK(input_get() == EV_NONE);
    ok = n > 20 && t[0] == REP_DELAY;
    for (k = 1; ok && k < n; k++) ok = t[k] - t[k - 1] == (k < 5 ? REP_SLOW : k < 13 ? REP_MID : REP_FAST);
    CHECK(ok);
    press(1, REP_DELAY); CHECK(input_get() == EV_B1_REP); CHECK(input_get() == EV_NONE);
    press(1, 100); CHECK(input_get() == EV_B1);                      /* repeat state does not leak into the next press */

    /* chord: B1 first, B2 50 ms later, both released together: one EV_OK, no taps */
    input_reset();
    hold(1, 0, 100); hold(1, 1, 100); input_tick(0, 0);
    CHECK(input_get() == EV_OK); CHECK(input_get() == EV_NONE);
    press(1, 100); CHECK(input_get() == EV_B1);                      /* normal operation resumes */
    /* B2 first, B1 150 ms later; B1 let go first, OK when the last one is up */
    hold(0, 1, 300); hold(1, 1, 100); hold(0, 1, 100); input_tick(0, 0);
    CHECK(input_get() == EV_OK); CHECK(input_get() == EV_NONE);
    /* both held 0.8 s: one EV_BACK, at the threshold, and nothing more on release or while holding on */
    hold(1, 0, 100); hold(1, 1, CHORD_LONG - 1);
    CHECK(input_get() == EV_NONE);
    hold(1, 1, 1);
    CHECK(input_get() == EV_BACK);
    hold(1, 1, 5000); CHECK(input_get() == EV_NONE);
    input_tick(1, 0); hold(1, 0, 2000); input_tick(0, 0);
    CHECK(input_get() == EV_NONE);
    /* a quick press of both is nothing */
    hold(1, 1, 5); input_tick(0, 0);
    CHECK(input_get() == EV_NONE);
    /* the second button too late (> CHORD_WIN) is no chord: two taps */
    hold(1, 0, CHORD_WIN + 100); hold(1, 1, 100); input_tick(0, 0);
    CHECK(input_get() == EV_B1); CHECK(input_get() == EV_B2); CHECK(input_get() == EV_NONE);
    /* B1 already repeating when B2 arrives: not a chord, B2 acts alone */
    input_reset();
    hold(1, 0, REP_DELAY + 20);
    CHECK(input_get() == EV_B1_REP);
    hold(1, 1, 100); input_tick(1, 0); input_tick(0, 0);
    CHECK(input_get() == EV_B2); CHECK(input_get() == EV_NONE);

    /* main screen style: tap, or one long event (B1 350 ms, B2 500 ms) and no tap on release, no repeat */
    input_reset(); input_style(IS_MAIN);
    press(1, 100); CHECK(input_get() == EV_B1); CHECK(input_get() == EV_NONE);
    press(1, B1_LONG - 1); CHECK(input_get() == EV_B1);
    press(1, B1_LONG); CHECK(input_get() == EV_B1_LONG); CHECK(input_get() == EV_NONE);
    press(1, 5000); CHECK(input_get() == EV_B1_LONG); CHECK(input_get() == EV_NONE);
    press(2, B2_LONG - 1); CHECK(input_get() == EV_B2);
    press(2, B2_LONG); CHECK(input_get() == EV_B2_LONG); CHECK(input_get() == EV_NONE);
    hold(1, 0, 100); hold(1, 1, 100); input_tick(0, 0);               /* the chord is the same in both styles */
    CHECK(input_get() == EV_OK); CHECK(input_get() == EV_NONE);
    hold(1, 1, CHORD_LONG + 10); input_tick(0, 0);
    CHECK(input_get() == EV_BACK); CHECK(input_get() == EV_NONE);     /* and no long events from a chord */
    input_reset();
    press(2, REP_DELAY + 10); CHECK(input_get() == EV_B2_REP);        /* input_reset goes back to IS_NAV (developer mode's style) */
}

static void t_cfg(void)
{
    CHECK(cfg_valid_current(0xFF) == 21);          /* erased flash */
    CHECK(cfg_valid_current(20) == 21);
    CHECK(cfg_valid_current(21) == 21);
    CHECK(cfg_valid_current(91) == 42 && cfg_valid_current(49) == 42 && cfg_valid_current(42) == 42);    /* an old current above 0.6 A: 0.6 A */
    CHECK(cfg_valid_current(92) == 21);
    CHECK(cfg_valid_current(22) == 21 && cfg_valid_current(28) == 28);                                     /* only the steps */
    /* custom build: 4.35 V and 3.85 V only; an old 4.20 V loads as 4.35 V, an old 3.80 V as 3.85 V, anything else as 3.85 V */
    CHECK(cfg_valid_volt(VOLT_4_35) == VOLT_4_35 && cfg_valid_volt(VOLT_3_85) == VOLT_3_85);
    CHECK(cfg_valid_volt(VOLT_4_20) == VOLT_4_35 && cfg_valid_volt(VOLT_3_80) == VOLT_3_85);
    CHECK(cfg_valid_volt(0xFF) == VOLT_3_85 && cfg_valid_volt(4) == VOLT_3_85 && VOLT_DEFAULT == VOLT_3_85);
    { int u; for (u = 0; u < 256; u++) CHECK(sup_volt_allowed(cfg_valid_volt((uint8_t)u))); }
    CHECK(sup_volt_allowed(VOLT_4_35) && sup_volt_allowed(VOLT_3_85) && !sup_volt_allowed(VOLT_4_20) && !sup_volt_allowed(VOLT_3_80) && !sup_volt_allowed(4));
    CHECK(sup_volt_toggle(VOLT_4_35) == VOLT_3_85 && sup_volt_toggle(VOLT_3_85) == VOLT_4_35);   /* B2 on the main screen */
    CHECK(sup_volt_toggle(VOLT_4_20) == VOLT_4_35 && sup_volt_toggle(VOLT_3_80) == VOLT_4_35);
    { int u, v = VOLT_3_85; for (u = 0; u < 10; u++) { v = sup_volt_toggle((uint8_t)v); CHECK(sup_volt_allowed((uint8_t)v)); } }
    CHECK(sup_target(VOLT_4_35) == 3959 && sup_target(VOLT_3_85) == 3504);                        /* the targets themselves are unchanged */
    CHECK(sup_target(4) == sup_target(VOLT_3_85) && sup_target(0xFF) == sup_target(VOLT_3_85));   /* out of range: storage, never higher */
    /* the timer's hours last set (the byte that was `nom`): 3..24 kept, anything else 8 */
    CHECK(cfg_valid_tmr(0xFF) == 8 && cfg_valid_tmr(0) == 8 && cfg_valid_tmr(2) == 8 && cfg_valid_tmr(3) == 3 && cfg_valid_tmr(24) == 24 && cfg_valid_tmr(25) == 8);
    CHECK(cfg_valid_tmr(45) == 8 && cfg_valid_tmr(20) == 20);                      /* a nominal capacity an earlier build stored: 450 mAh
                                                                                      (45) is not hours; 200 mAh (20) is, it only opens the edit mode there */
    { int u; for (u = 3; u <= 24; u++) CHECK(cfg_valid_tmr((uint8_t)u) == u); }
    CHECK(cfg_valid_buzzer(0xFF) == 1);            /* erased = buzzer on */
    CHECK(cfg_valid_buzzer(0) == 0); CHECK(cfg_valid_buzzer(1) == 1);
    memset(&settings, 0xFF, sizeof settings); cfg_validate();                     /* erased page: the defaults */
    CHECK(settings.cur == 21 && settings.volt == VOLT_3_85 && settings.sound == 1 && settings.theme == TH_CLASSIC && settings.tmr_last == 8);
    CHECK(settings.ilim == 0 && settings.vmin == 98 && settings.vcut == 0 && settings.lmode == LM_BY_CH);
    CHECK(settings.ch_cur[0] == 0 && settings.ch_cur[NPORTS - 1] == 0 && settings.ch_off == 0 && settings.usb_off == 0);
    /* a page written by OpenWS3 0.3 (same layout byte; the new last field reads erased flash): 4.20 V, 1.0 A, a port at 1.3 A */
    memset(&settings, 0xFF, sizeof settings);
    settings.cur = 70; settings.volt = VOLT_4_20; settings.sound = 1; settings.theme = 1; settings.ilim = 0; settings.vmin = 98;
    settings.vcut = 0; settings.lmode = LM_EQUAL; memset(settings.ch_cur, 0, sizeof settings.ch_cur); settings.ch_cur[2] = 91; settings.ch_cur[4] = 28;
    settings.ch_off = 0x02; settings.usb_off = 0;
    cfg_validate();
    CHECK(settings.cur == 42 && settings.volt == VOLT_4_35 && settings.ch_cur[2] == 0 && settings.ch_cur[4] == 0 && settings.ch_cur[0] == 0);   /* its ports: the global current */
    CHECK(settings.ch_off == 0 && settings.tmr_last == TMR_DEF_H);                                    /* its OFF port: on */
    CHECK(settings.theme == TH_CLASSIC && settings.lmode == LM_BY_CH);       /* its theme (CALM) and regulation (EQUAL): the fixed ones */
    settings.volt = VOLT_3_80; cfg_validate(); CHECK(settings.volt == VOLT_3_85);
    /* custom build (2026-12-17, no menu): the menu's settings are fixed whatever the page holds (cfg.h); the current, the target and
       the sound are kept */
    {
        static const uint8_t FILL[] = { 0x00, 0xFF, 0x01, 0x02, 0x05, 0x60, 0x80, 0xE6 };
        int f;
        for (f = 0; f < (int)sizeof FILL; f++) {
            memset(&settings, FILL[f], sizeof settings); cfg_validate();
            CHECK(settings.theme == TH_CLASSIC && settings.ilim == ILIM_OFF && settings.vmin == VMIN_DEFAULT && settings.vcut == 0);
            CHECK(settings.lmode == LM_BY_CH && settings.usb_off == 0 && settings.ch_off == 0 && settings.ch_cur[3] == 0);
        }
        /* a page with other valid values of each (a theme, a current limit, another floor, STOP RUN, EQUAL, the USB power disabled) */
        memset(&settings, 0xFF, sizeof settings);
        settings.cur = 35; settings.volt = VOLT_4_35; settings.sound = 0; settings.theme = 3; settings.ilim = 15; settings.vmin = 100;
        settings.vcut = 1; settings.lmode = LM_EQUAL; settings.usb_off = 1; settings.tmr_last = 11;
        cfg_validate();
        CHECK(settings.cur == 35 && settings.volt == VOLT_4_35 && settings.sound == 0 && settings.tmr_last == 11);   /* kept */
        CHECK(settings.theme == TH_CLASSIC && settings.ilim == ILIM_OFF && settings.vmin == VMIN_DEFAULT && settings.vcut == 0);
        CHECK(settings.lmode == LM_BY_CH && settings.usb_off == 0);
        settings.theme = 2; settings.ilim = 30; settings.vmin = 0; settings.vcut = 1; settings.lmode = LM_BY_VHIGH; settings.usb_off = 1;
        settings.cur = 28; settings.volt = VOLT_3_85; settings.sound = 1;
        cfg_validate();
        CHECK(settings.cur == 28 && settings.volt == VOLT_3_85 && settings.sound == 1);
        CHECK(settings.theme == TH_CLASSIC && settings.ilim == 0 && settings.vmin == 98 && settings.vcut == 0 && settings.lmode == LM_BY_CH && settings.usb_off == 0);
        CHECK(ILIM_OFF == 0 && VMIN_DEFAULT == 98 && VMIN_MV(VMIN_DEFAULT) == 4900 && LM_BY_CH == 1 && TH_CLASSIC == 0);   /* the values meant */
    }
    CHECK(sizeof settings == 17 && offsetof(cfg_t, tmr_last) == 16);   /* the 16 bytes of OpenWS3 0.3, then `tmr_last` (was `nom`): an older page
                                                                         still loads */
}

/* run the engine for `n` ticks (0.5 ms); returns the number of ticks with the tone pin high, and edges */
static void buzz_run(int ms, int *high_ms, int *edges, int *on_ms)
{
    int k, last = 0;
    *high_ms = *edges = *on_ms = 0;
    for (k = 0; k < ms; k++) {
        int lvl = buzz_tick();
        if (lvl) (*high_ms)++;
        if (lvl != last) (*edges)++;
        last = lvl;
        if (buzz_busy()) (*on_ms)++;
    }
}

static void t_buzz(void)
{
    int hi, ed, on;
    buzz_reset();
    buzz_play(PAT_BOOT);
    buzz_run(700, &hi, &ed, &on);
    NEAR(on, 501, 4);                          /* 167 + 167 + 167 ticks = 84 + 84 + 84 ms */
    NEAR(ed, 334, 6);                          /* a level change every tick (1 kHz) for 2 x 167 ticks */
    CHECK(!buzz_busy());

    buzz_reset(); buzz_enable(0);              /* muted by the user: pattern runs, pin stays low */
    buzz_play(PAT_DONE);
    buzz_run(2000, &hi, &ed, &on);
    CHECK(hi == 0 && ed == 0);

    buzz_reset();
    buzz_play(PAT_RAIL_ALARM);                 /* repeats until stopped */
    buzz_run(10000, &hi, &ed, &on);
    CHECK(buzz_busy());
    buzz_play(PAT_NONE);
    CHECK(!buzz_busy() && buzz_tick() == 0);

    buzz_reset();
    buzz_play(PAT_DONE);
    buzz_play(PAT_KEY);                        /* a new pattern replaces the running one */
    buzz_run(200, &hi, &ed, &on);
    NEAR(on, 33, 3);

    /* the timer's two signals (2026-12-18): SET rises (500 Hz, then 1 kHz), TOFF falls (1 kHz, then 500 Hz, longer): told apart by
       the first note's pitch, and both end by themselves */
    buzz_reset(); buzz_play(PAT_SET);  buzz_run(120, &hi, &ed, &on); NEAR(ed, 60, 2);  buzz_run(400, &hi, &ed, &on); NEAR(ed, 160, 3);
    CHECK(!buzz_busy());
    buzz_reset(); buzz_play(PAT_TOFF); buzz_run(120, &hi, &ed, &on); NEAR(ed, 120, 2); buzz_run(400, &hi, &ed, &on); NEAR(ed, 100, 3);
    CHECK(!buzz_busy());

    /* buzz_busy is a flag (SDCC 4.6 folded the old pointer test to "always busy", and the rail alarm never started) */
    buzz_reset(); CHECK(!buzz_busy());
    buzz_play(PAT_KEY); CHECK(buzz_busy());
    buzz_run(100, &hi, &ed, &on); CHECK(!buzz_busy());
    buzz_play(PAT_RAIL_ALARM); CHECK(buzz_busy()); buzz_play(PAT_NONE); CHECK(!buzz_busy());

    /* the "all done" melody: 250, 333, 500, 1000 Hz, then 500 and a long 1000 Hz; about 1.2 s, once */
    {
        static uint8_t lv[3000];
        int k, e;
        static const int seg[][3] = { {0, 240, 4}, {280, 520, 3}, {560, 800, 2}, {840, 1140, 1}, {1300, 1500, 2}, {1540, 2340, 1} };
        buzz_reset();
        buzz_play(PAT_ALL_DONE);
        for (k = 0; k < 3000; k++) { lv[k] = buzz_tick(); if (k == 2000) CHECK(buzz_busy()); }
        CHECK(!buzz_busy());
        for (k = 0; k < 6; k++) {               /* edges in each note: its length / the divider */
            int a = seg[k][0], b = seg[k][1], d = seg[k][2], n = 0;
            for (e = a + 1; e < b; e++) if (lv[e] != lv[e - 1]) n++;
            NEAR(n, (b - a) / d, 2);
        }
        for (k = 2341; k < 3000; k++) CHECK(lv[k] == 0);                       /* silent after it, no repeat */
        for (e = 0, k = 241; k < 280; k++) e |= lv[k];
        CHECK(e == 0);                                                         /* the gaps between the notes are silent */
        buzz_reset(); buzz_enable(0);           /* SOUND OFF: nothing on the pin */
        buzz_play(PAT_ALL_DONE);
        buzz_run(3000, &hi, &ed, &on);
        CHECK(hi == 0 && ed == 0);
        buzz_reset();
    }
}

/* everything-off puts the rail at its lowest: the actuator is inverted, and RAIL_DUTY_LOWEST (hal_all_off) is the end the rail regulator
   drives to when the rail is far too high (full duty), not the one it drives to when the rail is far too low (0) */
static void t_rail_off(void)
{
    int n; int16_t d = 0;
    CHECK(RAIL_DUTY_LOWEST == PWM_PERIOD);
    ctl_rail_reset(100);
    for (n = 0; n < 2000; n++) d = ctl_rail_step(4095, 3000);            /* rail reads far above the setpoint */
    CHECK(d == RAIL_DUTY_LOWEST);
    ctl_rail_reset(100);
    for (n = 0; n < 2000; n++) d = ctl_rail_step(0, 3000);               /* far below */
    CHECK(d == 0);
    ctl_rail_reset(200);
    d = ctl_rail_step(3100, 3000); CHECK(d > 200);                        /* a little high: more duty */
    ctl_rail_reset(200);
    d = ctl_rail_step(2900, 3000); CHECK(d < 200);
}

/* BYPASS_SETTLE (sup.h): the bypass waits for SETTLE_N steady samples of the input */
static void t_settle(void)
{
    int k, at;
    sup_settle_reset();
    for (k = 1; k < SETTLE_N; k++) CHECK(!sup_settle(3030));                 /* 20 V */
    CHECK(sup_settle(3030) && sup_settle(3040));                             /* steady, and stays so within the band */
    sup_settle_reset();
    for (k = 0; k < 100; k++) CHECK(!sup_settle(600));                       /* below VIN_MIN: never */
    sup_settle_reset();
    for (k = 0, at = -1; k < 200 && at < 0; k++) {                           /* a PD source still at 5 V, the step to 20 V at sample 8 */
        uint16_t v = k < 8 ? 766 : k < 11 ? (uint16_t)(766 + (k - 7) * 600) : 3030;
        if (sup_settle(v)) at = k;
    }
    CHECK(at == 11 + SETTLE_N - 1);                                          /* the count starts again at the step */
    sup_settle_reset();
    for (k = 0, at = -1; k < SETTLE_MAX; k++) if (sup_settle(k & 8 ? 3030 : 766)) at = k;       /* an input that keeps jumping */
    CHECK(at < 0);
    sup_settle_reset();
    for (k = 0; k < SETTLE_N - 1; k++) sup_settle(3030);
    CHECK(!sup_settle(3030 + SETTLE_BAND + 1));                              /* one sample out of the band restarts it */
    for (k = 0; k < SETTLE_N - 2; k++) CHECK(!sup_settle(3030 + SETTLE_BAND + 1));
    CHECK(sup_settle(3030 + SETTLE_BAND + 1));
    CHECK(SETTLE_N * SETTLE_MS >= 150 && SETTLE_MAX * SETTLE_MS <= 3000);
}

/* VCC from the bandgap count (cal.h cal_vcc_mv; the condition screens VCC LOW / VCC HIGH show it) */
static void t_vcc(void)
{
    CHECK(cal_vcc_mv(1073) == 4543); CHECK(cal_vcc_mv(976) == 4994); CHECK(cal_vcc_mv(1219) == 3999); CHECK(cal_vcc_mv(0) == 0);
}

/* the palette (one since 2026-12-17, CLASSIC): text must be readable on every background it is drawn on, the meaning colours distinct */
static void t_theme(void)
{
    uint8_t k;
    CHECK(th(R_TEXT) != th(R_BG) && th(R_TEXT) != th(R_BOX) && th(R_VOLT) != th(R_BOX) && th(R_DIM) != th(R_BOX));
    CHECK(th(R_RUN) != th(R_BOX) && th(R_BOX) != th(R_BG));
    CHECK(th(R_GOOD) != th(R_BAD) && th(R_WARN) != th(R_BAD) && th(R_GOOD) != th(R_WARN) && th(R_INFO) != th(R_BAD));
    for (k = 0; k < 6; k++) CHECK(th(R_BADGE0 + k) != th(R_BG));           /* (the badges are not drawn in this build; the palette keeps them) */
    CHECK(th(R_FULLTX) != th(R_FULL) && th(R_FULL) != th(R_BOX) && th(R_FULL) != th(R_BG));     /* a full cell stands out, its text reads */
    CHECK(th(R_DOT0 + PS_FULL) == th(R_FULLTX));                           /* the dot on a full cell is drawn like its text */
    CHECK(th(R_DOT0) == th(R_BOX));                                        /* an idle port's dot disappears into the cell */
    CHECK(th(R_BG) == UI_C_BG && th(R_STORTX) == UI_C_STORTX && th(R_DOT0 + 7) == 0xAFE5);   /* the table ends where layout.h's does */
}

/* the port cell backgrounds by state (theme.h th_cell) and their text: each background distinct from the others, and its
   text far enough from it in brightness to read across a room */
static int luma(uint16_t c)                     /* 0..255 */
{
    int r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
    return (299 * r + 587 * g + 114 * b) / 1000;
}

static void t_cells(void)
{
    uint8_t k, j;
    CHECK(th_cell(PS_IDLE, 0, 0) == CK_IDLE && th_cell(PS_CHARGE, 1, 0) == CK_IDLE);               /* empty; LIMIT (held, no current) */
    CHECK(th_cell(PS_CHARGE, 0, 0) == CK_WORK && th_cell(PS_PROBE, 0, 0) == CK_WORK && th_cell(PS_REST, 0, 0) == CK_WORK);
    CHECK(th_cell(PS_WAIT, 0, 0) == CK_WORK && th_cell(PS_WAIT, 0, 1) == CK_WORK);                 /* it waits to charge */
    CHECK(th_cell(PS_BLEED, 0, 0) == CK_DOWN && th_cell(PS_BLEED, 0, 1) == CK_DOWN);               /* discharging: blue */
    CHECK(th_cell(PS_REST, 0, 1) == CK_DOWN && th_cell(PS_PROBE, 0, 1) == CK_DOWN);                /* the rest after a bleed stays blue */
    CHECK(th_cell(PS_CHARGE, 0, 1) == CK_WORK && th_cell(PS_FULL, 0, 1) == CK_DONE && th_cell(PS_IDLE, 0, 1) == CK_IDLE);
    CHECK(th_cell(PS_FULL, 0, 0) == CK_DONE && th_cell(PS_FULL, 1, 0) == CK_DONE);
    CHECK(th_cell(PS_FAULT, 0, 0) == CK_ERROR && th_cell(PS_FAULT, 1, 1) == CK_ERROR);
    CHECK(th_cell(8, 0, 0) == CK_IDLE && th_cell(255, 0, 1) == CK_IDLE);
    CHECK(th_cell_bg(CK_IDLE) == R_BOX && th_cell_bg(CK_WORK) == R_ACT && th_cell_bg(CK_DONE) == R_FULL && th_cell_bg(CK_ERROR) == R_ERR);
    CHECK(th_cell_tx(CK_IDLE) == 0 && th_cell_tx(CK_WORK) == R_ACTTX && th_cell_tx(CK_DONE) == R_FULLTX && th_cell_tx(CK_ERROR) == R_ERRTX);
    CHECK(th_cell_bg(CK_DOWN) == R_STOR && th_cell_tx(CK_DOWN) == R_STORTX && th_cell_bg(CK_DOWN + 1) == R_BOX);
    {
        for (k = 0; k <= CK_DOWN; k++) for (j = (uint8_t)(k + 1); j <= CK_DOWN; j++) CHECK(th(th_cell_bg(k)) != th(th_cell_bg(j)));
        for (k = 1; k <= CK_DOWN; k++) {
            int d = luma(th(th_cell_tx(k))) - luma(th(th_cell_bg(k)));
            if (d < 0) d = -d;
            CHECK(d >= 100);
            CHECK(th(th_cell_bg(k)) != th(R_BG));
        }
        { int d = luma(th(R_TEXT)) - luma(th(R_BAD)); CHECK(d >= 70); }        /* the REPLACE label: white on red */
        {   /* the target box: full charge and storage tell apart from afar, and its text reads */
            int d = luma(th(R_STORTX)) - luma(th(R_STOR));
            CHECK(th(R_STOR) != th(R_ACT) && th(R_STOR) != th(R_BOX) && th(R_STOR) != th(R_RUN) && (d < 0 ? -d : d) >= 100);
        }
    }
    CHECK(th(R_ACT) == 0xF808 && th(R_ACTTX) == 0xFFFF);                  /* the colours picked on the real screen: red with white, */
    CHECK(th(R_FULL) == 0x07E8 && th(R_FULLTX) == 0x0000);                /* green with black, */
    CHECK(th(R_ERR) == 0xFDE0 && th(R_ERRTX) == 0x0000);                  /* amber with black */
    CHECK(th(R_STOR) == 0x041F && th(R_STORTX) == 0xFFFF && th(R_STOR) != th(R_FULL));   /* storage: blue with white, not a DONE green */
}

/* the voltage a cell shows (fmt.h vdisp_*): a reading that sits on a 10 mV edge with ADC noise does not flip the last digit; a real
   change, slow or sudden, is still shown */
static uint16_t vd_m, vd_s;
static uint16_t vd_pass(uint16_t vu)
{
    vd_m = vdisp_mean(vd_m, vu);
    return vd_s = vdisp_hold(vd_s, cal_port_mv(vdisp_vu(vd_m)));             /* as app.c ui_fill */
}

/* the input voltage in the header: a noisy input holds its digits, a real change shows */
static void t_vin(void)
{
    uint16_t m = 0, shown = 0, k, flips = 0, last;
    uint32_t seed = 7;
    CHECK(vin_hold(0, 19912) == 19910 && vin_hold(19910, 19929) == 19910 && vin_hold(19910, 19891) == 19910);
    CHECK(vin_hold(19910, 19930) == 19930 && vin_hold(19910, 19890) == 19890 && vin_hold(19910, 4987) == 4990);
    CHECK(vin_hold(0, 3) == 0 && vin_hold(0, 7) == 10);
    /* 19.90 V with +-3 counts (+-20 mV) of noise, through the mean as app.c does: the shown value never moves after it settles */
    for (k = 0; k < 3000; k++) {
        seed = seed * 1103515245u + 12345u;
        m = vdisp_mean(m, (uint16_t)(3033 + (int)(seed >> 16) % 7 - 3));         /* 3033 counts: 19.90 V */
        last = shown; shown = vin_hold(shown, cal_vin_mv(vdisp_vu(m)));
        if (k > 400 && shown != last) flips++;
    }
    CHECK(flips == 0 && shown >= 19880 && shown <= 19910);   /* 19 895 mV, within VIN_HOLD_MV */
    /* a real step to 5 V: shown at once (a jump), and it stays */
    for (k = 0; k < 400; k++) { m = vdisp_mean(m, 762); shown = vin_hold(shown, cal_vin_mv(vdisp_vu(m))); }
    CHECK(shown >= 4980 && shown <= 5020);
    /* a sag of 0.05 V under load shows, within a second */
    for (k = 0; k < 222; k++) { m = vdisp_mean(m, 754); shown = vin_hold(shown, cal_vin_mv(vdisp_vu(m))); }
    CHECK(shown >= 4930 && shown <= 4970);
}

static void t_vdisp(void)
{
    uint16_t k, last, flips, edge = 0, v = 0;
    uint32_t seed = 1;
    CHECK(vdisp_hold(0, 3) == 0 && vdisp_hold(0, 3900) == 3900 && vdisp_hold(3900, 3907) == 3900 && vdisp_hold(3900, 3893) == 3900);
    CHECK(vdisp_hold(3900, 3908) == 3910 && vdisp_hold(3900, 3892) == 3890 && vdisp_hold(3900, 3954) == 3950);
    CHECK(vdisp_mean(0, 3550) == 3550u * 16 && vdisp_mean(3550u * 16, 3550) == 3550u * 16);          /* a cell put in: at once */
    CHECK(vdisp_mean(3550u * 16, 0) == 0 && vdisp_mean(3550u * 16, 3551) == 3550u * 16 + 1);           /* taken out; a small step: slowly */
    CHECK(vdisp_mean(0, 5000) == 4095u * 16);
    CHECK(vdisp_vu(0) == 0 && vdisp_vu(7) == 0 && vdisp_vu(8) == 1 && vdisp_vu(56065u) == 3504 && vdisp_vu(4095u * 16) == 4095);   /* the high byte kept (SDCC swap, fmt.h) */
    while (cal_port_mv(edge) < 3905) edge++;                          /* the reading that rounds 3.90 / 3.91 */
    vd_m = vd_s = 0;
    for (k = 0, flips = 0, last = 0; k < 4000; k++) {                 /* 18 s on the edge, +-3 vu of noise each pass */
        seed = seed * 1103515245u + 12345u;
        last = vd_s;
        if (vd_pass((uint16_t)(edge - 3 + (seed >> 16) % 7)) != last && k > 0) flips++;
    }
    CHECK(flips <= 1);
    CHECK(vd_s == 3900 || vd_s == 3910);
    vd_m = vd_s = 0;
    while (cal_port_mv(v) < 3800) v++;
    for (k = 0; k < 2000; k++) { if (k % 20 == 0 && cal_port_mv(v) < 3900) v++; vd_pass(v); }    /* +1 vu every 90 ms: 0.1 V in 8 s */
    CHECK(vd_s == 3900 || vd_s == 3890);
    CHECK(vd_pass(0) == 0);                                           /* the cell taken out: 0.00 at once */
}

/* the timer "ready in N hours" (tmr.h): its edit mode, and its time left in the header */
static void t_tmr(void)
{
    const uint32_t t0 = 0xFFFFF000UL;               /* just before the ms counter wraps: every difference must survive it */
    uint32_t t1, end;
    char b[12];
    int k;
    CHECK(fmt_hm(b, 462) == 4 && !strcmp(b, "7:42"));
    CHECK(!strcmp((fmt_hm(b, 720), b), "12:00") && !strcmp((fmt_hm(b, 61), b), "1:01") && !strcmp((fmt_hm(b, 0), b), "0:00"));
    tmr_off(); tmr_edit = 0;
    CHECK(tmr_left_min(t0) == 0 && !tmr_show(t0) && tmr_pass(t0, 500) == TP_NONE && tmr_edit_pass(t0) == TE_NONE);
    CHECK(TMR_EDIT_IDLE_MS == 5000UL && TMR_DEF_H == 8);
    /* closed: a hold does nothing */
    CHECK(tmr_edit_apply(t0) == TE_NONE && tmr_edit_off() == TE_NONE && !tmr_hours && !tmr_edit);
    /* the starting value: the hours last set, 3..24; anything else (nothing stored yet) 8 */
    CHECK(tmr_valid_h(3) == 3 && tmr_valid_h(12) == 12 && tmr_valid_h(13) == 13 && tmr_valid_h(24) == 24 && tmr_valid_h(7) == 7);
    CHECK(tmr_valid_h(0) == 8 && tmr_valid_h(2) == 8 && tmr_valid_h(25) == 8 && tmr_valid_h(0xFF) == 8 && tmr_valid_h(45) == 8);
    tmr_edit_open(0xFF, t0); CHECK(tmr_edit && tmr_val == 8 && !tmr_hours);
    tmr_edit_open(5, t0); CHECK(tmr_edit && tmr_val == 5);
    tmr_edit_open(25, t0); CHECK(tmr_val == 8);
    /* the steps and their ends: 3 .. 24, stays 24 up and 3 down (no OFF in the list since 2026-12-18); each press restarts the 5 s */
    tmr_edit_open(8, t0 + 8000UL);
    for (k = 9; k <= 24; k++) { tmr_edit_step(1, t0 + (uint32_t)(k < 12 ? k : 12) * 1000UL); CHECK(tmr_val == k && tmr_edit); }
    tmr_edit_step(1, t0 + 13000UL); CHECK(tmr_val == 24);
    tmr_edit_step(1, t0 + 14000UL); CHECK(tmr_val == 24);
    for (k = 23; k >= 3; k--) { tmr_edit_step(0, t0 + 14000UL); CHECK(tmr_val == k); }
    tmr_edit_step(0, t0 + 15000UL); CHECK(tmr_val == 3);
    tmr_edit_step(0, t0 + 16000UL); CHECK(tmr_val == 3);
    tmr_edit_step(1, t0 + 17000UL); CHECK(tmr_val == 4);
    tmr_edit_step(0, t0 + 18000UL); CHECK(tmr_val == 3);
    tmr_edit_step(1, t0 + 19000UL); CHECK(tmr_val == 4);
    /* left alone 5 s after the last press, not before, it closes with nothing applied (4 picked, the timer stays off) */
    CHECK(tmr_edit_pass(t0 + 19000UL + 4999UL) == TE_NONE && tmr_edit);
    CHECK(tmr_edit_pass(t0 + 19000UL + 5000UL) == TE_KEEP && !tmr_edit && !tmr_hours && tmr_left_min(t0 + 49000UL) == 0);
    CHECK(tmr_edit_pass(t0 + 60000UL) == TE_NONE);                               /* once */
    tmr_edit_step(1, t0 + 60000UL); CHECK(tmr_val == 4);                          /* closed: a step does nothing, */
    CHECK(tmr_edit_apply(t0 + 60000UL) == TE_NONE && !tmr_hours);                 /* nor a hold */
    /* a press 4.9 s after the last one keeps it open another 5 s */
    tmr_edit_open(8, t0);
    CHECK(tmr_edit_pass(t0 + 4900UL) == TE_NONE && tmr_edit);
    tmr_edit_step(1, t0 + 4900UL);
    CHECK(tmr_edit_pass(t0 + 5000UL) == TE_NONE && tmr_edit_pass(t0 + 9899UL) == TE_NONE && tmr_edit && tmr_val == 9);
    CHECK(tmr_edit_pass(t0 + 9900UL) == TE_KEEP && !tmr_edit && !tmr_hours);
    /* stepped all the way down with the timer off: it stops at 3, never OFF; held left with none running: closed, nothing changed */
    tmr_edit_open(8, t0); for (k = 0; k < 9; k++) tmr_edit_step(0, t0);
    CHECK(tmr_val == 3 && tmr_edit_off() == TE_KEEP && !tmr_edit && !tmr_hours);
    tmr_edit_open(8, t0); CHECK(tmr_edit_off() == TE_KEEP && !tmr_edit && !tmr_hours && tmr_left_min(t0) == 0);
    /* opened with the timer off and applied (a hold of the left, then of the right): the remembered hours start, the countdown from
       the hold; the time does not count while open (an hour open, then applied) */
    tmr_edit_open(0xFF, t0);
    CHECK(tmr_edit_pass(t0 + 3999UL) == TE_NONE && tmr_edit && !tmr_hours);
    t1 = t0 + 4000UL; end = t1 + 480 * 60000UL;
    CHECK(tmr_edit_apply(t1) == TE_SET && !tmr_edit && tmr_hours == 8 && !tmr_charge);
    CHECK(tmr_left_min(t1) == 480 && tmr_left_min(t1 + 1) == 480 && tmr_left_min(t1 + 60000UL) == 479);
    CHECK(tmr_edit_pass(t1 + 40000UL) == TE_NONE && tmr_hours == 8);              /* closed: nothing more */
    /* the header: the time left all along while it runs (2026-12-18; no turns with the target any more) */
    CHECK(tmr_show(t1) && tmr_show(t1 + 2999UL) && tmr_show(t1 + 3000UL) && tmr_show(t1 + 4095UL) && tmr_show(t1 + 4096UL));
    CHECK(tmr_show(t1 + 6143UL) && tmr_show(t1 + 6144UL) && tmr_show(t1 + 3600000UL));
    /* the lead: 45 min and 300 mAh at the current */
    CHECK(tmr_lead_ms(300) == 105 * 60000UL && tmr_lead_ms(500) == 81 * 60000UL && tmr_lead_ms(600) == 75 * 60000UL);
    CHECK(tmr_lead_ms(0) == tmr_lead_ms(100));
    /* storage until 81 min before the end (8 h at 0.5 A) */
    CHECK(tmr_pass(end - 82 * 60000UL, 500) == TP_NONE && !tmr_charge);
    /* opened while it runs: it shows the hours set; applied on them (stepped away and back), it goes on untouched, but the mode
       closes and says so (TE_KEEP) */
    tmr_edit_open(3, end - 200 * 60000UL); CHECK(tmr_val == 8 && tmr_hours == 8);
    tmr_edit_step(1, end - 199 * 60000UL); tmr_edit_step(0, end - 199 * 60000UL); CHECK(tmr_val == 8);
    CHECK(tmr_edit_apply(end - 199 * 60000UL + 4000UL) == TE_KEEP && !tmr_edit && tmr_hours == 8 && tmr_left_min(end - 190 * 60000UL) == 190);
    CHECK(tmr_show(t1 + 8235UL * 2048UL) && tmr_show(t1 + 8236UL * 2048UL));        /* after a look: the time left, as before it */
    /* opened while it runs and left alone 5 s with another value: nothing changes */
    tmr_edit_open(3, end - 150 * 60000UL); tmr_edit_step(1, end - 150 * 60000UL); CHECK(tmr_val == 9);
    CHECK(tmr_edit_pass(end - 150 * 60000UL + 5000UL) == TE_KEEP && !tmr_edit && tmr_hours == 8 && tmr_left_min(end - 140 * 60000UL) == 140);
    CHECK(tmr_pass(end - 81 * 60000UL - 1, 500) == TP_NONE && !tmr_charge);
    CHECK(tmr_pass(end - 81 * 60000UL, 500) == TP_CHARGE && tmr_charge);
    tmr_edit_open(12, end - 80 * 60000UL); CHECK(tmr_val == 8);
    CHECK(tmr_edit_apply(end - 76 * 60000UL) == TE_KEEP && tmr_charge && tmr_hours == 8 && tmr_left_min(end - 76 * 60000UL) == 76);
    CHECK(tmr_pass(end - 75 * 60000UL, 500) == TP_NONE && tmr_charge && tmr_hours == 8);
    CHECK(tmr_pass(end - 1, 500) == TP_NONE && tmr_left_min(end - 1) == 1);
    CHECK(tmr_pass(end, 500) == TP_END && !tmr_hours && !tmr_charge && tmr_left_min(end) == 0 && !tmr_show(end));
    CHECK(tmr_pass(end + 1, 500) == TP_NONE);
    /* the lead follows the current while it waits: at 0.3 A the charge starts 105 min before */
    tmr_edit_open(3, t1); tmr_edit_apply(t1 + 4000UL); t1 += 4000UL; end = t1 + 3 * 3600000UL;
    CHECK(tmr_hours == 3);
    CHECK(tmr_pass(end - 106 * 60000UL, 300) == TP_NONE && tmr_pass(end - 105 * 60000UL, 600) == TP_NONE);
    CHECK(tmr_pass(end - 105 * 60000UL, 300) == TP_CHARGE && tmr_charge);
    /* changed while it runs (in its charge phase): a new countdown of the new hours from the hold, storage again */
    t1 = end - 100 * 60000UL;
    tmr_edit_open(9, t1); CHECK(tmr_val == 3);
    tmr_edit_step(1, t1 + 1000UL); tmr_edit_step(1, t1 + 2000UL); CHECK(tmr_val == 5);
    CHECK(tmr_edit_pass(t1 + 5999UL) == TE_NONE && tmr_hours == 3 && tmr_charge);              /* the old one runs meanwhile */
    CHECK(tmr_edit_apply(t1 + 6000UL) == TE_SET && tmr_hours == 5 && !tmr_charge);
    CHECK(tmr_left_min(t1 + 6000UL) == 300 && tmr_left_min(t1 + 6000UL + 300 * 60000UL - 1) == 1 && tmr_show(t1 + 6000UL));
    CHECK(tmr_pass(t1 + 6000UL + 300 * 60000UL, 500) == TP_END);
    /* stepped down while it runs: it stops at 3, and applied that is a 3 h timer from now, not off (a hold of the left turns it off) */
    tmr_edit_open(4, t1); tmr_edit_apply(t1 + 4000UL); CHECK(tmr_hours == 4);
    tmr_edit_open(4, t1 + 5000UL);
    for (k = 0; k < 2; k++) tmr_edit_step(0, t1 + 6000UL);
    CHECK(tmr_val == 3 && tmr_hours == 4);
    CHECK(tmr_edit_apply(t1 + 10000UL) == TE_SET && !tmr_edit && tmr_hours == 3 && tmr_left_min(t1 + 10000UL) == 180);
    tmr_off();
    /* a hold of the left in the mode while it runs: off at once, whatever is shown (in its charge phase too) */
    tmr_edit_open(4, t1); tmr_edit_apply(t1); CHECK(tmr_hours == 4);
    CHECK(tmr_pass(t1 + 4 * 3600000UL - 81 * 60000UL, 500) == TP_CHARGE && tmr_charge);
    tmr_edit_open(9, t1 + 3 * 3600000UL); tmr_edit_step(1, t1 + 3 * 3600000UL); CHECK(tmr_val == 5);
    CHECK(tmr_edit_off() == TE_OFF && !tmr_edit && !tmr_hours && !tmr_charge && tmr_left_min(t1 + 3 * 3600000UL) == 0);
    CHECK(tmr_edit_off() == TE_NONE && tmr_pass(t1 + 3 * 3600000UL + 1000UL, 500) == TP_NONE);
    /* the timer ended while the mode was open on its hours: applied, the hours shown start anew (it is off now); left alone, nothing */
    tmr_edit_open(6, t1); tmr_edit_apply(t1); end = t1 + 6 * 3600000UL;
    tmr_edit_open(9, end - 1000UL); CHECK(tmr_val == 6);
    CHECK(tmr_pass(end, 500) == TP_END && tmr_edit);
    CHECK(tmr_edit_apply(end + 3000UL) == TE_SET && tmr_hours == 6 && tmr_left_min(end + 3000UL) == 360);
    end += 3000UL + 6 * 3600000UL;
    tmr_edit_open(9, end - 1000UL);
    CHECK(tmr_pass(end, 500) == TP_END && tmr_edit);
    CHECK(tmr_edit_pass(end - 1000UL + 5000UL) == TE_KEEP && !tmr_hours && !tmr_edit);
}

/* automatic storage (autost.h): the 24 h clock from the last change, the condition, once, the timer, the ms wrap */
static chg_out_t ao;
static void ao_set(uint8_t s0, uint8_t s1, uint8_t s2, uint8_t s3, uint8_t s4, uint8_t s5)
{
    ao.state[0] = s0; ao.state[1] = s1; ao.state[2] = s2; ao.state[3] = s3; ao.state[4] = s4; ao.state[5] = s5;
}

static void t_autost(void)
{
    static const uint32_t T0[] = { 1000UL, 0xFFFFFFFFUL - 1000UL, 0xFFFFFFFFUL - AUTO_STORE_MS + 5UL };   /* the last two: across the wrap */
    const uint32_t D = AUTO_STORE_MS;
    uint32_t t0, t, end;
    unsigned r, k;
    CHECK(D == 86400000UL);
    for (r = 0; r < sizeof T0 / sizeof T0[0]; r++) {
        t0 = T0[r];
        /* the condition: at least one DONE port and none charging or about to; IDLE and FAULT do not block */
        ao_set(PS_IDLE, PS_IDLE, PS_IDLE, PS_IDLE, PS_IDLE, PS_IDLE);
        CHECK(as_ports(&ao, t0) == 0);                                   /* an empty charger: never */
        ao_set(PS_FAULT, PS_IDLE, PS_IDLE, PS_IDLE, PS_IDLE, PS_IDLE);
        CHECK(as_ports(&ao, t0) == 0);                                   /* a fault alone: no DONE pack */
        ao_set(PS_FULL, PS_FAULT, PS_IDLE, PS_FULL, PS_IDLE, PS_IDLE);
        CHECK(as_ports(&ao, t0) == 1);
        {
            static const uint8_t WORK[] = { PS_PROBE, PS_CHARGE, PS_REST, PS_WAIT, PS_BLEED };
            for (k = 0; k < sizeof WORK; k++) {                           /* each working state holds it back (a top-up of port 4: no
                                                                             occupancy change, port 4 is occupied either way) */
                ao.state[3] = WORK[k]; CHECK(as_ports(&ao, t0) == 0);
            }
            ao.state[3] = PS_FULL; CHECK(as_ports(&ao, t0) == 1);
        }
        /* the clock: not before 24 h after the last change, at 24 h; once */
        as_touch(t0);
        CHECK(!as_quiet && as_pass(t0, 1) == 0 && as_pass(t0 + D / 2, 1) == 0 && as_pass(t0 + D - 1, 1) == 0 && !as_quiet);
        CHECK(as_pass(t0 + D, 1) == 1 && as_quiet);
        CHECK(as_pass(t0 + D + 1, 1) == 0 && as_pass(t0 + 2 * D, 1) == 0 && as_quiet);   /* once, and quiet until the next change */
        /* a touch (a key, a command, the target 4.35 V, developer mode left, power-up): the quiet ends, the 24 h count again from it */
        t = t0 + 2 * D + 77UL; as_touch(t);
        CHECK(!as_quiet && as_pass(t + D - 1, 1) == 0 && as_pass(t + D, 1) == 1 && as_quiet);
        /* touches while it counts push it on */
        as_touch(t0);
        for (k = 1; k <= 5; k++) { CHECK(as_pass(t0 + k * 10 * 3600000UL - 1, 1) == 0); as_touch(t0 + k * 10 * 3600000UL - 1); }
        t = t0 + 50 * 3600000UL - 1;
        CHECK(as_pass(t + D - 1, 1) == 0 && as_pass(t + D, 1) == 1);
        /* a pack put in, taken out, a fault cleared by removing its pack: each is a change */
        ao_set(PS_FULL, PS_FAULT, PS_IDLE, PS_FULL, PS_IDLE, PS_IDLE); as_ports(&ao, t0);
        as_touch(t0);
        t = t0 + D - 1000UL; ao.state[2] = PS_PROBE; CHECK(as_ports(&ao, t) == 0 && as_pass(t, 0) == 0);     /* put in at 23:59:59 */
        ao.state[2] = PS_CHARGE; CHECK(as_ports(&ao, t + 10) == 0);
        ao.state[2] = PS_FULL; CHECK(as_ports(&ao, t + 3600000UL) == 1);
        CHECK(as_pass(t0 + D, 1) == 0 && as_pass(t + D - 1, 1) == 0 && as_pass(t + D, 1) == 1);
        as_touch(t0); ao.state[0] = PS_IDLE; t = t0 + 5 * 3600000UL;       /* taken out 5 h on */
        CHECK(as_ports(&ao, t) == 1 && as_pass(t0 + D, 1) == 0 && as_pass(t + D - 1, 1) == 0 && as_pass(t + D, 1) == 1);
        as_touch(t0); ao.state[1] = PS_IDLE; t = t0 + 6 * 3600000UL;       /* the faulty pack taken out */
        CHECK(as_ports(&ao, t) == 1 && as_pass(t + D - 1, 1) == 0 && as_pass(t + D, 1) == 1);
        /* a top-up of a DONE pack (FULL -> PROBE -> CHARGE -> REST -> FULL) is no change: it holds the switch while it runs, then
           the switch comes at once; nor is a pack going into a fault */
        ao_set(PS_FULL, PS_FAULT, PS_IDLE, PS_FULL, PS_IDLE, PS_IDLE); as_ports(&ao, t0);
        as_touch(t0);
        t = t0 + 20 * 3600000UL;
        ao.state[3] = PS_PROBE;  CHECK(as_ports(&ao, t) == 0);
        ao.state[3] = PS_CHARGE; CHECK(as_ports(&ao, t0 + D - 1) == 0 && as_pass(t0 + D - 1, 0) == 0);
        CHECK(as_ports(&ao, t0 + D) == 0 && as_pass(t0 + D, 0) == 0 && !as_quiet);        /* the top-up runs at the 24 h mark */
        ao.state[3] = PS_REST;   CHECK(as_ports(&ao, t0 + D + 60000UL) == 0 && as_pass(t0 + D + 60000UL, 0) == 0);
        ao.state[3] = PS_FULL;   CHECK(as_ports(&ao, t0 + D + 61000UL) == 1 && as_pass(t0 + D + 61000UL, 1) == 1);
        as_touch(t0); ao.state[0] = PS_FAULT;
        CHECK(as_ports(&ao, t0 + 7UL) == 1 && as_pass(t0 + D, 1) == 1);                  /* FULL -> FAULT: no change */
        ao.state[0] = PS_FULL; as_ports(&ao, t0);
        /* the rest of the condition false (the target 3.85 V, a timer, not running) holds it back past 24 h; it fires as soon as
           the condition holds, once */
        as_touch(t0);
        CHECK(as_pass(t0 + D, 0) == 0 && as_pass(t0 + 3 * D, 0) == 0 && !as_quiet);
        CHECK(as_pass(t0 + 3 * D + 1, 1) == 1 && as_pass(t0 + 3 * D + 2, 1) == 0 && as_quiet);
        /* latched: a condition false for a whole turn of the ms counter (49.7 days) still finds the clock due when the counter has
           come round to 1 s after the change (the difference alone would read 1 s) */
        as_touch(t0);
        for (k = 1; k <= 1193; k++) CHECK(as_pass(t0 + k * 3600000UL, 0) == 0);
        CHECK(as_pass(t0 + 1000UL, 1) == 1);
        /* the timer suspends it: the app holds the clock at zero (touch every pass) while it runs, its condition false; a timer of
           26 h (longer than the 24 h, as a later maximum could be): nothing during it, and the 24 h count from its end */
        as_touch(t0);
        for (t = t0; t - t0 < 26 * 3600000UL; t += 60000UL) { as_touch(t); CHECK(as_pass(t, 0) == 0); }
        end = t - 60000UL;                                                /* the last pass it ran */
        for (; t - end < D; t += 60000UL) CHECK(as_pass(t, 1) == 0);
        CHECK(t - end == D && as_pass(t, 1) == 1);
    }
}

/* the watchdog loop lockout (wdl.h): the count kept across watchdog resets, cleared by any other reset, an invalid guard and 6 h of
   running; the 3rd locks out, and the lockout does not decay */
static int wk_valid(const wdl_keep_t *k, uint8_t n)
{
    return k->magic == WDL_MAGIC && k->nmagic == (uint8_t)~WDL_MAGIC && k->count == n && (uint8_t)(k->ncount ^ n) == 0xFF;
}

static void t_wdl(void)
{
    static const uint32_t T0[] = { 0UL, 1500UL, 0xFFFFFFFFUL - 1000UL, 0xFFFFFFFFUL - WDL_CLEAR_MS + 5UL };   /* the last two: across the wrap */
    const uint32_t H = 3600000UL;
    wdl_keep_t k;
    unsigned r, i;
    uint32_t t0;
    CHECK(WDL_CLEAR_MS == 21600000UL && WDL_LOCK == 3);
    /* power-up: whatever the RAM holds, even a valid count, the count is 0 and written back valid */
    memset(&k, 0xA7, sizeof k);
    CHECK(wdl_boot(&k, 0, 0) == 0 && wdl_count == 0 && wk_valid(&k, 0));
    k.magic = WDL_MAGIC; k.nmagic = (uint8_t)~WDL_MAGIC; k.count = 2; k.ncount = (uint8_t)~2;
    CHECK(wdl_boot(&k, 0, 0) == 0 && wdl_count == 0 && wk_valid(&k, 0));
    /* watchdog resets in a row: 1 and 2 run, the 3rd locks out; more stay locked out, saturated */
    CHECK(wdl_boot(&k, 1, 0) == 0 && wdl_count == 1 && wk_valid(&k, 1));
    CHECK(wdl_boot(&k, 1, 0) == 0 && wdl_count == 2 && wk_valid(&k, 2));
    CHECK(wdl_boot(&k, 1, 0) == 1 && wdl_count == 3 && wk_valid(&k, 3));
    CHECK(wdl_boot(&k, 1, 0) == 1 && wdl_count == 4 && wk_valid(&k, 4));
    k.count = 0xFE; k.ncount = 0x01;
    CHECK(wdl_boot(&k, 1, 0) == 1 && wdl_count == 0xFF && wdl_boot(&k, 1, 0) == 1 && wdl_count == 0xFF && wk_valid(&k, 0xFF));
    /* a reset that is not the watchdog's (power-up, brown-out, the jump to the loader and back after a flash) clears it, also locked out */
    CHECK(wdl_boot(&k, 0, 0) == 0 && wdl_count == 0 && wk_valid(&k, 0));
    CHECK(wdl_boot(&k, 1, 0) == 0 && wdl_boot(&k, 1, 0) == 0 && wdl_count == 2);
    CHECK(wdl_boot(&k, 0, 0) == 0 && wdl_count == 0);
    CHECK(wdl_boot(&k, 1, 0) == 0 && wdl_count == 1);                               /* and the count starts again from 1 */
    /* an invalid guard counts as a power-up: the watchdog reset is the first (each byte spoilt in turn, and power-up patterns) */
    for (i = 0; i < 4; i++) {
        wdl_boot(&k, 0, 0); wdl_boot(&k, 1, 0); wdl_boot(&k, 1, 0);                 /* a valid 2 */
        ((uint8_t *)&k)[i] ^= 0x10;
        CHECK(wdl_boot(&k, 1, 0) == 0 && wdl_count == 1 && wk_valid(&k, 1));
    }
    memset(&k, 0x00, sizeof k); CHECK(wdl_boot(&k, 1, 0) == 0 && wdl_count == 1);
    memset(&k, 0xFF, sizeof k); CHECK(wdl_boot(&k, 1, 0) == 0 && wdl_count == 1);
    k.magic = WDL_MAGIC; k.nmagic = (uint8_t)~WDL_MAGIC; k.count = 5; k.ncount = 5;   /* the count's complement wrong */
    CHECK(wdl_boot(&k, 1, 0) == 0 && wdl_count == 1);
    /* the decay: 6 h of running from the boot clear the count, 5 h 59 min do not; from any start of the ms clock, across its wrap */
    for (r = 0; r < sizeof T0 / sizeof T0[0]; r++) {
        t0 = T0[r];
        wdl_boot(&k, 0, t0); wdl_boot(&k, 1, t0); CHECK(wdl_boot(&k, 1, t0) == 0 && wdl_count == 2);
        for (i = 0; i <= 359; i++) wdl_pass(&k, t0 + i * 60000UL);                  /* every minute up to 5 h 59 min */
        CHECK(wdl_count == 2 && wk_valid(&k, 2));
        wdl_pass(&k, t0 + WDL_CLEAR_MS - 1);
        CHECK(wdl_count == 2 && wk_valid(&k, 2));
        wdl_pass(&k, t0 + WDL_CLEAR_MS);
        CHECK(wdl_count == 0 && wk_valid(&k, 0));
        wdl_pass(&k, t0 + 1000UL);                                                   /* latched: a clock come round does not undo it */
        CHECK(wdl_count == 0 && wk_valid(&k, 0));
        CHECK(wdl_boot(&k, 1, t0 + 7 * H) == 0 && wdl_count == 1);                   /* the next watchdog reset is the first again */
        /* hourly resets still add up: each boot runs 1 h, the 3rd locks out */
        wdl_boot(&k, 0, t0);
        for (i = 1; i <= 3; i++) { wdl_pass(&k, t0 + H); CHECK(wdl_boot(&k, 1, t0) == (i >= WDL_LOCK) && wdl_count == i); }
        /* the lockout does not decay: 6 h, a day on, it holds */
        wdl_pass(&k, t0 + WDL_CLEAR_MS); wdl_pass(&k, t0 + 24 * H);
        CHECK(wdl_count == 3 && wk_valid(&k, 3));
        /* a reset once a week (each boot ran more than 6 h): never more than 1 */
        wdl_boot(&k, 0, t0);
        for (i = 0; i < 10; i++) { CHECK(wdl_boot(&k, 1, t0) == 0 && wdl_count == 1); wdl_pass(&k, t0 + 7 * 24 * H); CHECK(wdl_count == 0); }
        /* resets 5 h 59 min apart: they add up */
        wdl_boot(&k, 0, t0);
        for (i = 1; i <= 3; i++) { wdl_pass(&k, t0 + WDL_CLEAR_MS - 60000UL); CHECK(wdl_boot(&k, 1, t0) == (i >= WDL_LOCK)); }
    }
}

int main(void)
{
    t_cal(); t_clamp(); t_port(); t_rail(); t_fmt(); t_input(); t_cfg(); t_buzz(); t_settle(); t_rail_off(); t_vcc(); t_theme(); t_cells(); t_vdisp(); t_vin(); t_tmr(); t_autost(); t_wdl();
    return check_report("pure");
}
