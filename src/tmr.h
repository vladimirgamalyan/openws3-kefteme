/*
 * The timer "ready in N hours" (2026-12-17, the user's choice).  The charger has no clock: the time is counted from when the timer is
 * set, on the unit's own ms counter, and it is lost when the power goes (the cells stay at storage then: the safe side).
 *   set:   a hold of the left button opens the edit mode (the owner's design, 2026-12-17; reworked the same day): the header shows the
 *          hours being picked ("8:00") on a box of its own colour, and a help panel takes the place of the cells (ui.c).  A tap
 *          of the right button an hour more, of the left one an hour less: 3 .. 24, stopping at both ends (no OFF in the list since
 *          2026-12-18, the owner's choice: the hold of the left button below does that).  A hold of the right button applies what is shown (SET): a number starts the timer from now, that many hours;
 *          the hours it runs at already: nothing changes (it goes on untouched), only the mode closes.  A hold of
 *          the left button turns the timer off at once (OFF).  Left alone TMR_EDIT_IDLE_MS, the mode closes with nothing applied.
 *          It starts at the timer's hours when one runs, else at the hours last set (kept in the settings: cfg.h tmr_last; 8 the first
 *          time), so a hold of the left and then of the right starts the usual timer.
 *   runs:  the target is storage (3.85 V) until the lead before its end, then full charge (4.35 V): the cells do not sit full through
 *          the night, and are full by the end.  The lead (tmr_lead_ms) is what a 450 mAh pack needs from storage at the set current,
 *          with room.  The app sets the voltages and keeps quiet meanwhile: no double beep of a port, no melody at storage; the melody
 *          when every cell is full in the charge phase.
 *   ends:  at that melody, at its time, or when the voltage is picked by hand (the right button, the host).
 * Pure: the caller gives the time (hal_ms).
 */
#ifndef TMR_H
#define TMR_H
#include "compat.h"

#define TMR_MIN_H     3
#define TMR_MAX_H     24            /* 24 h since 2026-12-18 (the owner's choice; it was 12) */
#define TMR_DEF_H     8              /* the edit mode's first value when no timer was ever set (cfg.h tmr_last not valid) */
#define TMR_EDIT_IDLE_MS 5000UL      /* the edit mode closes this long after the last press, with nothing applied (5 s: the owner's
                                        choice, 2026-12-18; it was 30 s) */
#define TMR_TAIL_MS   2700000UL      /* the lead: 45 min for the end of a charge (the current falls) and for room, */
#define TMR_LEAD_MAH  300UL          /* plus 300 mAh at the set current (a 450 mAh pack takes about 270 from storage) */

enum { TP_NONE = 0, TP_CHARGE, TP_END };
enum { TE_NONE = 0, TE_SET, TE_OFF, TE_KEEP };   /* how the edit mode closed: not (not open, or still open); the timer set from now;
                                                   turned off; closed with nothing changed */

extern uint8_t XD tmr_hours;         /* the hours set, 0 = off */
extern uint8_t XD tmr_charge;        /* its charge phase has begun */
extern uint8_t XD tmr_edit;          /* the edit mode is open */
extern uint8_t XD tmr_val;           /* the hours it shows, 0 = OFF */

void     tmr_off(void);
uint8_t  tmr_valid_h(uint8_t raw);                   /* hours to start the edit mode at: TMR_MIN_H..TMR_MAX_H, anything else TMR_DEF_H */
/* the others REENT: their 32-bit temporaries on the stack (direct RAM is full) */
void     tmr_edit_open(uint8_t last, uint32_t now) REENT;   /* a hold of the left button; last: the hours last set (cfg.h tmr_last) */
void     tmr_edit_step(uint8_t up, uint32_t now) REENT;     /* a press in the edit mode: an hour more (up) or less */
uint8_t  tmr_edit_apply(uint32_t now) REENT;        /* a hold of the right button in the mode: the value shown applies, the mode
                                                        closes: TE_SET (tmr_hours from now), TE_OFF, TE_KEEP (it is what runs) */
uint8_t  tmr_edit_off(void);                         /* a hold of the left button in the mode: the timer off, the mode closes: TE_OFF,
                                                        TE_KEEP (none ran) */
uint8_t  tmr_edit_pass(uint32_t now) REENT;         /* every pass: TE_KEEP once, as the mode closes by itself (TMR_EDIT_IDLE_MS without
                                                        a press; nothing applied) */
uint32_t tmr_lead_ms(uint16_t ma) REENT;             /* how long before the end the charge starts, at this current */
uint8_t  tmr_pass(uint32_t now, uint16_t ma) REENT;  /* every pass: TP_CHARGE once, as the charge phase begins; TP_END when the time is up (off) */
uint16_t tmr_left_min(uint32_t now) REENT;           /* minutes left, rounded up; 0 = off */
uint8_t  tmr_show(uint32_t now) REENT;               /* the header shows the time left (1: whenever a timer runs) or the target (0) */

#endif
