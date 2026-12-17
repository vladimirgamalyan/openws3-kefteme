/*
 * The timer "ready in N hours" (2026-12-17, the user's choice).  The charger has no clock: the time is counted from when the timer is
 * set, on the unit's own ms counter, and it is lost when the power goes (the cells stay at storage then: the safe side).
 *   set:   a hold of the left button: 3 h; each further hold within TMR_EDIT_MS of the last one an hour more, up to 12 h, then off.
 *          A hold later than that turns it off.
 *   runs:  the target is storage (3.85 V) until the lead before its end, then full charge (4.35 V): the cells do not sit full through
 *          the night, and are full by the end.  The lead (tmr_lead_ms) is what a 450 mAh pack needs from storage at the set current,
 *          with room.  The app sets the voltages and keeps quiet meanwhile: no double beep of a port, no melody at storage; the melody
 *          when every cell is full in the charge phase.
 *   ends:  at that melody, at its time, or when the voltage is picked by hand (the right button, the menu, the host).
 * Pure: the caller gives the time (hal_ms).
 */
#ifndef TMR_H
#define TMR_H
#include "compat.h"

#define TMR_MIN_H     3
#define TMR_MAX_H     12
#define TMR_EDIT_MS   3000UL         /* holds this close together step the hours; a later one turns the timer off */
#define TMR_ALT_MS    2048UL         /* after that the header shows the time left and the target in turns, this long each */
#define TMR_TAIL_MS   2700000UL      /* the lead: 45 min for the end of a charge (the current falls) and for room, */
#define TMR_LEAD_MAH  300UL          /* plus 300 mAh at the set current (a 450 mAh pack takes about 270 from storage) */

enum { TP_NONE = 0, TP_CHARGE, TP_END };

extern uint8_t XD tmr_hours;         /* the hours picked, 0 = off */
extern uint8_t XD tmr_charge;        /* its charge phase has begun */

void     tmr_off(void);
/* the others REENT: their 32-bit temporaries on the stack (direct RAM is full) */
uint8_t  tmr_hold(uint32_t now) REENT;               /* a hold of the left button: the hours now, 0 = off */
uint32_t tmr_lead_ms(uint16_t ma) REENT;             /* how long before the end the charge starts, at this current */
uint8_t  tmr_pass(uint32_t now, uint16_t ma) REENT;  /* every pass: TP_CHARGE once, as the charge phase begins; TP_END when the time is up (off) */
uint16_t tmr_left_min(uint32_t now) REENT;           /* minutes left, rounded up; 0 = off */
uint8_t  tmr_show(uint32_t now) REENT;               /* the header shows the time left now (1) or the target (0) */

#endif
