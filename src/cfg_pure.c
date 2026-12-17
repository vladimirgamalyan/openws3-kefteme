#include "cfg.h"
#include "cal.h"
#include "limits.h"
#include "theme.h"
#include "board.h"
#include "tmr.h"

uint8_t cfg_valid_current(uint8_t raw)
{
    raw = cal_cur_clamp(raw);
    return raw ? raw : CUR_MIN;
}

/* only the two targets of this build; a target the old firmware could store maps to the one of its kind (charge / storage) */
uint8_t cfg_valid_volt(uint8_t raw)
{
    if (sup_volt_allowed(raw)) return raw;
    if (raw == VOLT_4_20) return VOLT_4_35;
    if (raw == VOLT_3_80) return VOLT_3_85;
    return VOLT_DEFAULT;
}

uint8_t cfg_valid_buzzer(uint8_t raw) { return raw != 0; }
uint8_t cfg_valid_tmr(uint8_t raw) { return tmr_valid_h(raw); }

cfg_t XD settings;

void cfg_validate(void)
{
    uint8_t k;
    settings.cur = cfg_valid_current(settings.cur);
    settings.volt = cfg_valid_volt(settings.volt);
    settings.sound = cfg_valid_buzzer(settings.sound);
    settings.theme = TH_CLASSIC;                           /* custom build (2026-12-17): no menu, these are fixed at what were its */
    settings.ilim = ILIM_OFF;                              /* defaults (cfg.h); what OpenWS3 or an earlier build stored is replaced */
    settings.vmin = VMIN_DEFAULT;                          /* 4.90 V */
    settings.vcut = 0;                                     /* LIMIT: below the floor the current is cut smoothly, no stop */
    settings.lmode = LM_BY_CH;                             /* port 1 first */
    for (k = 0; k < NPORTS; k++) settings.ch_cur[k] = 0;   /* custom build (2026-12-16): no per-port current, no port sits a run */
    settings.ch_off = 0;                                   /* out; what OpenWS3 stored for a port reads as the global current */
    settings.usb_off = 0;                                  /* the USB power stays on: the bypass follows the strap (hal_profile) */
    settings.tmr_last = cfg_valid_tmr(settings.tmr_last);
}
