#include "cfg.h"
#include "cal.h"
#include "limits.h"
#include "theme.h"
#include "board.h"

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
uint8_t cfg_valid_ilim(uint8_t raw) { return (raw >= ILIM_MIN && raw <= ILIM_MAX) ? raw : ILIM_OFF; }
uint8_t cfg_valid_vmin(uint8_t raw) { return (raw == VMIN_OFF || (raw >= VMIN_MIN && raw <= VMIN_MAX)) ? raw : VMIN_DEFAULT; }
uint8_t cfg_valid_lmode(uint8_t raw) { return raw < LM_NMODES ? raw : LM_BY_CH; }
uint8_t cfg_valid_theme(uint8_t raw) { return raw < TH_COUNT ? raw : TH_CLASSIC; }
uint8_t cfg_valid_usb_off(uint8_t raw) { return raw == 1; }
uint8_t cfg_valid_nom(uint8_t raw) { return (raw >= NOM_MIN && raw <= NOM_MAX) ? raw : NOM_DEFAULT; }

cfg_t XD settings;

void cfg_validate(void)
{
    uint8_t k;
    settings.cur = cfg_valid_current(settings.cur);
    settings.volt = cfg_valid_volt(settings.volt);
    settings.sound = cfg_valid_buzzer(settings.sound);
    settings.theme = cfg_valid_theme(settings.theme);
    settings.ilim = cfg_valid_ilim(settings.ilim);
    settings.vmin = cfg_valid_vmin(settings.vmin);
    settings.vcut = settings.vcut == 1;
    settings.lmode = cfg_valid_lmode(settings.lmode);
    for (k = 0; k < NPORTS; k++) settings.ch_cur[k] = 0;   /* custom build (2026-12-16): no per-port current, no port sits a run */
    settings.ch_off = 0;                                   /* out; what OpenWS3 stored for a port reads as the global current */
    settings.usb_off = cfg_valid_usb_off(settings.usb_off);
    settings.nom = cfg_valid_nom(settings.nom);
}
