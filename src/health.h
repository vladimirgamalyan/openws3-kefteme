/*
 * The "all done" moment (custom build): when every port with a cell has finished (DONE) and none is in fault, the app plays a melody.
 * Pure: fed with the charge controller's outputs once per control pass while running; it only reads.
 *
 * Until 2026-12-17 this module also estimated the wear of each pack (capacity, resistance, a verdict OK / REPLACE).  The user judges
 * the packs by the mAh count instead, so the estimate and the menu item NOMINAL MAH were taken out; a copy of the code is in
 * notes/removed/2026-12-17-wear-estimate/ (outside git).
 */
#ifndef HEALTH_H
#define HEALTH_H
#include "compat.h"
#include "board.h"
#include "chg.h"

void     health_start(void);          /* a run starts: the moment can come again */
/* once per control pass while running, after chg_pass, with its outputs.  Returns 1 on the pass on which every occupied port is DONE
 * and none is in fault: once, until health_start or a cell's first charge or bleed (a top-up of a DONE cell is not one; charging is
 * always on, 2026-12-17, so the run lasts while the unit is on) */
uint8_t  health_pass(const chg_out_t XD *out);

#endif
