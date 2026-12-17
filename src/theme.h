/*
 * Colour themes.  A theme only changes colours, never behaviour: every colour the UI uses is a role, and a theme is one table of
 * those roles.  Pure data, no hardware.  The role colours that carry meaning (run, good, bad, warn, info) keep their meaning in
 * every theme; the others (text, values, badges) are decoration.
 */
#ifndef THEME_H
#define THEME_H
#include "compat.h"

enum { TH_CLASSIC = 0, TH_CALM, TH_AMBER, TH_CONTRAST, TH_COUNT };

/* roles: the first 20 are the base palette, then the six port badges and the eight per-state dots (index = PS_*).  R_FULL / R_ACT / R_ERR
   are the backgrounds of a port cell by what the port is doing (th_cell), each with the colour of everything drawn on it; R_STOR is
   the cell of a port bleeding a cell down (2026-12-16).  R_ACT and R_STOR also colour the target box of the header: full charge,
   storage (custom build) */
enum { R_BG = 0, R_BOX, R_TEXT, R_VIN, R_VOLT, R_DIM, R_RUN, R_WARN, R_GOOD, R_BAD, R_INFO, R_FULL, R_FULLTX, R_WAIT,
       R_ACT, R_ACTTX, R_ERR, R_ERRTX, R_STOR, R_STORTX, R_BADGE0, R_DOT0 = R_BADGE0 + 6, R_COUNT = R_DOT0 + 8 };
#define TH_BASE (R_BADGE0)

/* the background of a port cell, readable from across the room (custom build): what the port is doing */
enum { CK_IDLE = 0,      /* empty, idle, or held at zero by an input limit (LIMIT): R_BOX, the usual colours */
       CK_WORK,          /* charging: testing, charging (pre-charge too), resting between, waiting for a feeder: R_ACT (red) */
       CK_DONE,          /* at its target: R_FULL (green) */
       CK_ERROR,         /* stopped by a protection (any FAULT: ERR, LOW V, TIME, PRE, BLTIME): R_ERR */
       CK_DOWN };        /* discharging: bleeding a cell down, and the rest and test after it (2026-12-16): R_STOR (blue) */
/* CK_* of a port in state PS_*; parked: the limits hold it with no current; down: its last work was a bleed (BLEED, the REST and PROBE
   that follow keep its colour) */
uint8_t th_cell(uint8_t state, uint8_t parked, uint8_t down);
uint8_t th_cell_bg(uint8_t kind);                /* the role of the cell's background */
uint8_t th_cell_tx(uint8_t kind);                /* the role of everything drawn on it, 0 for CK_IDLE (the items keep their own colours) */

void     th_set(uint8_t theme);          /* out of range -> classic */
uint8_t  th_get(void);
uint16_t th(uint8_t role);               /* RGB565 of a role in the active theme */
const char *th_name(uint8_t theme);      /* up to 13 characters */

#endif
