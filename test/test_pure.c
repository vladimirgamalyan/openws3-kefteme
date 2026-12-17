/* Host unit tests for the pure modules (cal, ctl).  make test */
#include <stdio.h>
#include <stdlib.h>
#include "cal.h"
#include "ctl.h"
#include "fmt.h"
#include "cfg.h"
#include "theme.h"
#include "input.h"
#include "dbgscr.h"
#include "buzz.h"
#include "limits.h"
#include "sup.h"
#include "tmr.h"
#include <string.h>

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
    press(2, REP_DELAY + 10); CHECK(input_get() == EV_B2_REP);        /* input_reset goes back to the menu style */
}

static void t_cfg(void)
{
    CHECK(cfg_valid_current(0xFF) == 21);          /* erased flash */
    CHECK(cfg_valid_ilim(0xFF) == 0 && cfg_valid_ilim(4) == 0 && cfg_valid_ilim(5) == 5 && cfg_valid_ilim(100) == 100 && cfg_valid_ilim(101) == 0);
    CHECK(cfg_valid_vmin(0xFF) == 98 && cfg_valid_vmin(0) == 0 && cfg_valid_vmin(95) == 98 && cfg_valid_vmin(96) == 96 && cfg_valid_vmin(230) == 230 && cfg_valid_vmin(231) == 98);
    CHECK(cfg_valid_lmode(0xFF) == LM_BY_CH && cfg_valid_lmode(0) == 0 && cfg_valid_lmode(2) == 2 && cfg_valid_lmode(3) == LM_BY_CH);   /* unknown -> port 1 first */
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
    CHECK(cfg_valid_nom(0xFF) == 45 && cfg_valid_nom(0) == 45 && cfg_valid_nom(19) == 45 && cfg_valid_nom(20) == 20 && cfg_valid_nom(100) == 100 && cfg_valid_nom(101) == 45);
    CHECK(cfg_valid_buzzer(0xFF) == 1);            /* erased = buzzer on */
    CHECK(cfg_valid_buzzer(0) == 0); CHECK(cfg_valid_buzzer(1) == 1);
    CHECK(cfg_valid_usb_off(1) == 1 && cfg_valid_usb_off(0) == 0 && cfg_valid_usb_off(0xFF) == 0);
    memset(&settings, 0xFF, sizeof settings); cfg_validate();                     /* erased page: the defaults */
    CHECK(settings.cur == 21 && settings.volt == VOLT_3_85 && settings.sound == 1 && settings.theme == TH_CLASSIC && settings.nom == 45);
    CHECK(settings.ilim == 0 && settings.vmin == 98 && settings.vcut == 0 && settings.lmode == LM_BY_CH);
    CHECK(settings.ch_cur[0] == 0 && settings.ch_cur[NPORTS - 1] == 0 && settings.ch_off == 0 && settings.usb_off == 0);
    /* a page written by OpenWS3 0.3 (same layout byte; the new last field reads erased flash): 4.20 V, 1.0 A, a port at 1.3 A */
    memset(&settings, 0xFF, sizeof settings);
    settings.cur = 70; settings.volt = VOLT_4_20; settings.sound = 1; settings.theme = TH_CALM; settings.ilim = 0; settings.vmin = 98;
    settings.vcut = 0; settings.lmode = LM_EQUAL; memset(settings.ch_cur, 0, sizeof settings.ch_cur); settings.ch_cur[2] = 91; settings.ch_cur[4] = 28;
    settings.ch_off = 0x02; settings.usb_off = 0;
    cfg_validate();
    CHECK(settings.cur == 42 && settings.volt == VOLT_4_35 && settings.ch_cur[2] == 0 && settings.ch_cur[4] == 0 && settings.ch_cur[0] == 0);   /* its ports: the global current */
    CHECK(settings.theme == TH_CALM && settings.ch_off == 0 && settings.lmode == LM_EQUAL && settings.nom == NOM_DEFAULT);   /* its OFF port: on */
    settings.volt = VOLT_3_80; cfg_validate(); CHECK(settings.volt == VOLT_3_85);
    CHECK(sizeof settings == 17);              /* the 16 bytes of OpenWS3 0.3, then `nom`: an older page still loads */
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

static void t_dbg(void)
{
    uint8_t k;
    memset(&dbg_view, 0, sizeof dbg_view);
    dbg_view.bandgap = 1073; dbg_view.vin = 768; dbg_view.rail = 3971; dbg_view.rail_duty = 187; dbg_view.adc[0] = 2345;
    dbg_view.adc[ADC_VIN] = 766; dbg_view.adc[ADC_RAIL] = 3975; dbg_view.adc[4] = 3970; dbg_view.adc[9] = 22;     /* raw counts: P4 is ADC4 / ADC9 */
    dbg_view.v[3] = 3966; dbg_view.i[3] = 21; dbg_view.duty[3] = 345; dbg_view.state[3] = 2;
    settings.volt = 1; settings.cur = 21;
    dbg_view.ms = 123456; dbg_view.fan = 1;
    CHECK(dbg_vcc_mv(1073) == 4543); CHECK(dbg_vcc_mv(976) == 4994); CHECK(dbg_vcc_mv(1219) == 3999); CHECK(dbg_vcc_mv(0) == 0);
    CHECK(!strncmp(dbg_text(1, 1), "BANDGAP 1073 counts", 19));
    CHECK(!strncmp(dbg_text(1, 2), "VCC 4.543V", 10));
    CHECK(!strncmp(dbg_text(1, 3), "VIN  766  5.042V", 16));                            /* raw count, corrected volts */
    CHECK(!strncmp(dbg_text(1, 4), "RAIL 3975  4.362V", 17));
    CHECK(!strncmp(dbg_text(1, 5), "RAIL PWM 187/400", 16));
    CHECK(!strncmp(dbg_text(1, 6), "ADC0 (THERM) 2345", 17));
    CHECK(!strncmp(dbg_text(1, 7), "FAN P0.7  ON", 12));
    CHECK(!strncmp(dbg_text(1, 9), "UPTIME 123 s", 12));
    CHECK(!strncmp(dbg_text(2, 4), "P4 3970 4.357", 13));
    CHECK(!strncmp(dbg_text(3, 4), "P4  22  308 D345 CHARGE", 23));
    CHECK(!strncmp(dbg_text(4, 1), "RUN 0  VOLT 1 4.35V", 19));
    CHECK(!strncmp(dbg_text(4, 2), "SET 21  300mA", 13));
    CHECK(!strncmp(dbg_text(4, 6), "PORT STATE 000200", 17));
    dbg_view.adc[10] = 1234; dbg_view.adc[15] = 1073;
    CHECK(!strncmp(dbg_text(5, 4), "A9:  22 A10:1234 A11:   0", 25));
    CHECK(!strncmp(dbg_text(5, 6), "A15:1073", 8));
    /* every row of every page: exactly DBG_COLS printable characters, NUL terminated */
    for (k = 0; k < DBG_PAGES * DBG_ROWS; k++) {
        const char *t = dbg_text((uint8_t)(1 + k / DBG_ROWS), (uint8_t)(k % DBG_ROWS));
        int n = 0, bad = 0;
        while (t[n]) { if (t[n] < 32 || t[n] > 126) bad = 1; n++; }
        CHECK(n == DBG_COLS && !bad);
    }
    CHECK(!strncmp(dbg_text(1, 0), "1/6 ", 4) && !strncmp(dbg_text(6, 0), "6/6 ", 4));
}

/* a theme changes colours only: text must be readable on every background it is drawn on, the meaning colours must stay distinct */
static void t_theme(void)
{
    uint8_t t, k;
    for (t = 0; t < TH_COUNT; t++) {
        th_set(t);
        CHECK(th_get() == t);
        CHECK(th(R_TEXT) != th(R_BG) && th(R_TEXT) != th(R_BOX) && th(R_VOLT) != th(R_BOX) && th(R_DIM) != th(R_BOX));
        CHECK(th(R_RUN) != th(R_BOX) && th(R_BOX) != th(R_BG));
        CHECK(th(R_GOOD) != th(R_BAD) && th(R_WARN) != th(R_BAD) && th(R_GOOD) != th(R_WARN) && th(R_INFO) != th(R_BAD));
        for (k = 0; k < 6; k++) CHECK(th(R_BADGE0 + k) != th(R_BG));       /* (the badges are not drawn in this build; the palette keeps them) */
        CHECK(th(R_FULLTX) != th(R_FULL) && th(R_FULL) != th(R_BOX) && th(R_FULL) != th(R_BG));     /* a full cell stands out, its text reads */
        CHECK(th(R_DOT0 + PS_FULL) == th(R_FULLTX));                       /* the dot on a full cell is drawn like its text */
        CHECK(th(R_DOT0) == th(R_BOX));                                    /* an idle port's dot disappears into the cell */
        CHECK(th_name(t)[0] != 0);
    }
    th_set(99); CHECK(th_get() == TH_CLASSIC);
    CHECK(cfg_valid_theme(TH_COUNT - 1) == TH_COUNT - 1 && cfg_valid_theme(TH_COUNT) == TH_CLASSIC && cfg_valid_theme(0xFF) == TH_CLASSIC);
}

/* the port cell backgrounds by state (theme.h th_cell) and their text: each background distinct from the others in every theme, and its
   text far enough from it in brightness to read across a room */
static int luma(uint16_t c)                     /* 0..255 */
{
    int r = (c >> 11) * 255 / 31, g = ((c >> 5) & 63) * 255 / 63, b = (c & 31) * 255 / 31;
    return (299 * r + 587 * g + 114 * b) / 1000;
}

static void t_cells(void)
{
    uint8_t t, k, j;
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
    for (t = 0; t < TH_COUNT; t++) {
        th_set(t);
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
    th_set(TH_CLASSIC);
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

/* the timer "ready in N hours" (tmr.h) and its time left in the header */
static void t_tmr(void)
{
    const uint32_t t0 = 0xFFFFF000UL;               /* just before the ms counter wraps: every difference must survive it */
    uint32_t t1, end;
    char b[12];
    int k;
    CHECK(fmt_hm(b, 462) == 4 && !strcmp(b, "7:42"));
    CHECK(!strcmp((fmt_hm(b, 720), b), "12:00") && !strcmp((fmt_hm(b, 61), b), "1:01") && !strcmp((fmt_hm(b, 0), b), "0:00"));
    tmr_off();
    CHECK(tmr_left_min(t0) == 0 && !tmr_show(t0) && tmr_pass(t0, 500) == TP_NONE);
    /* holds close together: 3, 4 .. 12 h, then off; from off 3 h whenever; a hold 3 s or more after the last: off */
    for (k = 3; k <= 12; k++) CHECK(tmr_hold(t0 + (uint32_t)(k - 3) * 1000UL) == k && !tmr_charge);
    CHECK(tmr_hold(t0 + 10000UL) == 0);
    CHECK(tmr_hold(t0 + 90000UL) == 3);
    CHECK(tmr_hold(t0 + 92999UL) == 4);
    CHECK(tmr_hold(t0 + 95999UL) == 0 && tmr_left_min(t0 + 95999UL) == 0 && !tmr_show(t0 + 95999UL));
    /* the lead: 45 min and 300 mAh at the current */
    CHECK(tmr_lead_ms(300) == 105 * 60000UL && tmr_lead_ms(500) == 81 * 60000UL && tmr_lead_ms(600) == 75 * 60000UL);
    CHECK(tmr_lead_ms(0) == tmr_lead_ms(100));
    /* 8 h at 0.5 A: six holds */
    for (k = 0; k < 6; k++) tmr_hold(t0 + (uint32_t)k * 500UL);
    t1 = t0 + 2500UL; end = t1 + 480 * 60000UL;
    CHECK(tmr_hours == 8 && tmr_left_min(t1) == 480 && tmr_left_min(t1 + 1) == 480 && tmr_left_min(t1 + 60000UL) == 479);
    /* the header: the time left for 3 s after the hold, then 2 s each in turns */
    CHECK(tmr_show(t1) && tmr_show(t1 + 2999UL) && !tmr_show(t1 + 3000UL) && !tmr_show(t1 + 4095UL) && tmr_show(t1 + 4096UL));
    CHECK(tmr_show(t1 + 6143UL) && !tmr_show(t1 + 6144UL));
    /* storage until 81 min before the end, then the charge phase, once */
    CHECK(tmr_pass(end - 82 * 60000UL, 500) == TP_NONE && !tmr_charge);
    CHECK(tmr_pass(end - 81 * 60000UL - 1, 500) == TP_NONE && !tmr_charge);
    CHECK(tmr_pass(end - 81 * 60000UL, 500) == TP_CHARGE && tmr_charge);
    CHECK(tmr_pass(end - 80 * 60000UL, 500) == TP_NONE && tmr_charge && tmr_hours == 8);
    CHECK(tmr_pass(end - 1, 500) == TP_NONE && tmr_left_min(end - 1) == 1);
    CHECK(tmr_pass(end, 500) == TP_END && !tmr_hours && !tmr_charge && tmr_left_min(end) == 0 && !tmr_show(end));
    CHECK(tmr_pass(end + 1, 500) == TP_NONE);
    /* the lead follows the current while it waits: at 0.3 A the charge starts 105 min before */
    tmr_off(); tmr_hold(t1); end = t1 + 3 * 3600000UL;
    CHECK(tmr_pass(end - 106 * 60000UL, 300) == TP_NONE && tmr_pass(end - 105 * 60000UL, 600) == TP_NONE);
    CHECK(tmr_pass(end - 105 * 60000UL, 300) == TP_CHARGE);
    /* a hold in the charge phase (long after the last one): off; the next starts at 3 h, storage again */
    CHECK(tmr_hold(end - 100 * 60000UL) == 0 && !tmr_charge);
    CHECK(tmr_hold(end - 99 * 60000UL) == 3 && !tmr_charge && tmr_left_min(end - 99 * 60000UL) == 180);
}

int main(void)
{
    t_cal(); t_clamp(); t_port(); t_rail(); t_fmt(); t_input(); t_cfg(); t_buzz(); t_settle(); t_rail_off(); t_dbg(); t_theme(); t_cells(); t_vdisp(); t_vin(); t_tmr();
    return check_report("pure");
}
