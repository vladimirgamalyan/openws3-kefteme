#include "tmr.h"

uint8_t XD tmr_hours, tmr_charge;
static uint32_t XD t_end, t_set;                 /* ms: when the cells are to be ready; the last hold */

void tmr_off(void) { tmr_hours = 0; tmr_charge = 0; }

uint8_t tmr_hold(uint32_t now) REENT
{
    uint8_t n;
    if (tmr_hours && now - t_set >= TMR_EDIT_MS) tmr_hours = 0;             /* it has run a while: a hold turns it off */
    else tmr_hours = tmr_hours >= TMR_MAX_H ? 0 : tmr_hours ? (uint8_t)(tmr_hours + 1) : TMR_MIN_H;
    tmr_charge = 0;
    t_set = t_end = now;
    for (n = tmr_hours; n; n--) t_end += 3600000UL;                         /* adds, not the library's 32-bit multiply: it takes
                                                                                direct RAM, which is full */
    return tmr_hours;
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
    uint32_t d = now - t_set;
    if (!tmr_hours) return 0;
    return (uint8_t)(d < TMR_EDIT_MS || !((d / TMR_ALT_MS) & 1));
}
