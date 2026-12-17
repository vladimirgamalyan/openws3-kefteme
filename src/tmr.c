#include "tmr.h"

uint8_t XD tmr_hours, tmr_charge, tmr_edit, tmr_val;
static uint32_t XD t_end, e_at;                  /* ms: when the cells are to be ready; the edit's last press */

void tmr_off(void) { tmr_hours = 0; tmr_charge = 0; }

uint8_t tmr_valid_h(uint8_t raw) { return raw >= TMR_MIN_H && raw <= TMR_MAX_H ? raw : TMR_DEF_H; }

void tmr_edit_open(uint8_t last, uint32_t now) REENT
{
    tmr_val = tmr_hours ? tmr_hours : tmr_valid_h(last);
    tmr_edit = 1;
    e_at = now;
}

void tmr_edit_step(uint8_t up, uint32_t now) REENT
{
    if (!tmr_edit) return;
    if (up) tmr_val = tmr_val < TMR_MAX_H ? (uint8_t)(tmr_val + 1) : TMR_MAX_H;          /* 3 .. 24, no OFF in the list (2026-12-18: */
    else tmr_val = tmr_val > TMR_MIN_H ? (uint8_t)(tmr_val - 1) : TMR_MIN_H;             /* a hold of the left turns the timer off) */
    e_at = now;
}

uint8_t tmr_edit_apply(uint32_t now) REENT
{
    uint8_t n;
    if (!tmr_edit) return TE_NONE;
    tmr_edit = 0;
    if (tmr_val == tmr_hours) return TE_KEEP;                               /* as it runs (or off and OFF): it goes on untouched */
    if (!tmr_val) { tmr_off(); return TE_OFF; }                             /* not in the list any more; kept as a guard */
    tmr_hours = tmr_val; tmr_charge = 0;
    t_end = now;
    for (n = tmr_hours; n; n--) t_end += 3600000UL;                         /* adds, not the library's 32-bit multiply: it takes
                                                                                direct RAM, which is full */
    return TE_SET;
}

uint8_t tmr_edit_off(void)
{
    if (!tmr_edit) return TE_NONE;
    tmr_edit = 0;
    if (!tmr_hours) return TE_KEEP;
    tmr_off();
    return TE_OFF;
}

uint8_t tmr_edit_pass(uint32_t now) REENT
{
    if (!tmr_edit || now - e_at < TMR_EDIT_IDLE_MS) return TE_NONE;
    tmr_edit = 0;                                                           /* left alone: closed, nothing applied */
    return TE_KEEP;
}

uint32_t tmr_lead_ms(uint16_t ma) REENT
{
    if (ma < 100) ma = 100;
    return TMR_TAIL_MS + TMR_LEAD_MAH * 3600000UL / ma;
}

uint8_t tmr_pass(uint32_t now, uint16_t ma) REENT
{
    uint32_t left;
    if (!tmr_hours) return TP_NONE;
    left = t_end - now;
    if ((int32_t)left <= 0) { tmr_off(); return TP_END; }
    if (!tmr_charge && left <= tmr_lead_ms(ma)) { tmr_charge = 1; return TP_CHARGE; }
    return TP_NONE;
}

uint16_t tmr_left_min(uint32_t now) REENT
{
    uint32_t left = t_end - now;
    if (!tmr_hours || (int32_t)left <= 0) return 0;
    return (uint16_t)((left + 59999UL) / 60000UL);
}

uint8_t tmr_show(uint32_t now) REENT
{
    (void)now;                                   /* the time left all along while it runs (2026-12-18, the owner's choice: the field's
                                                    colour tells the target; it alternated with the target before) */
    return tmr_hours ? 1 : 0;
}
