/* Screens.  Everything draws incrementally (the panel has no framebuffer and the control loop must not stall). */
#ifndef UI_H
#define UI_H
#include "compat.h"
#include "board.h"

typedef struct {
    uint8_t  run, volt, iset;             /* run: a port holds a cell (charging is always on): the header is the charging one */
    uint16_t vin;                         /* the input voltage shown, mV: a slow mean held on its 10 mV step (fmt.h vin_hold, app.c) */
    uint16_t tgt;                         /* target voltage, vu */
    uint8_t  state[NPORTS];               /* PS_* */
    uint16_t v[NPORTS];                   /* the voltage shown, mV: a slow mean held on its 10 mV step (fmt.h vdisp_*, app.c) */
    uint16_t i[NPORTS];                   /* filtered reading: iu */
    uint8_t  alarm;                       /* STOP_* reason shown in the input-voltage box, 0 = none */
    uint8_t  fault[NPORTS];               /* FAULT: why (chg.h FR_*): OVER CUR, OVERVOLT, LOW VOLT, TIMEOUT, PRE TIME, BLD TIME */
    uint8_t  parked[NPORTS];              /* the user limits hold this port with no current (it waits for room) */
    uint8_t  down[NPORTS];                /* its last work was a bleed: its REST and PROBE stay blue (theme.h th_cell) */
    uint8_t  blink;                       /* toggles at ~1 Hz */
    int16_t  mah[NPORTS];                 /* each port's net charge in the last run, kept after a stop until the cell is taken out (mAh,
                                             discharge negative); 0 = nothing to show */
    uint8_t  note;                        /* the input box says for a while: the sound was switched (a hold of the right button) 1 off,
                                             2 on; the timer (its edit mode closed) 3 set, 4 off; and, for as long as it lasts, 5 =
                                             UI_NOTE_STORAGE: switched to storage by itself (autost.h, until the next change); 6 =
                                             UI_NOTE_WDT: the watchdog reset the chip (hal.h, until the first key) */
    uint16_t tmin;                        /* the timer "ready in N hours" (tmr.h): minutes left, 0 = off */
    uint8_t  tshow;                       /* the target box shows those minutes (a timer runs) */
    uint8_t  tblank;                      /* their colon is blank now: it blinks while the timer runs (2026-12-18, the owner's choice:
                                             a clock that ticks) */
    uint8_t  tedit, tval;                 /* the timer's edit mode is open (a hold of the left button, tmr.h): the input box says TIMER,
                                             the target box shows the hours picked, tval ("8:00"; 0 = OFF) on a box of its own colour */
    uint16_t ir[NPORTS];                  /* the pack's internal resistance, mOhm (chg.h), given only at the storage target; 0 = none: a
                                             DONE port shows it in place of its count ("48 MOHM") */
} ui_state_t;

#define UI_NOTE_STORAGE 5                 /* ui_state_t note: STORAGE */
#define UI_NOTE_WDT     6                 /* ui_state_t note: WDT RST */

void ui_splash(void);
/* full-screen message: the title (1x2, in the colour of role), a line under it (1x1) and up to two more lines (big 2x2, small 1x1); 0 = none */
void ui_message(uint8_t role, const char *title, const char *line2, const char *big, const char *small);
void ui_message_big(const char *big);     /* only the big line of the message on the screen, again (a number that changes) */
void ui_main_init(void);                  /* draws the frame; elements fill in over the next calls (also when ps changes) */
void ui_main_step(const ui_state_t *s);   /* refresh one element: the main screen, or with ps set the port settings mode on it */

#endif
