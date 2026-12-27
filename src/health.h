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

void     health_start(void);          /* power-up, and after developer mode (with chg_boot): the moment can come again; not at a new
                                         start of the run (2026-12-27: the melody would come again for packs that were done) */
/* once per control pass while running, after chg_pass, with its outputs.  Returns 1 on the pass on which every occupied port is DONE
 * and none is in fault: once, until health_start or the charge or bleed of a pack that has not had its FULL event at the current
 * target (chg_out_t.fresh: a pack put in, or every pack after a new target).  A top-up of a DONE pack, a stop and a new start of the
 * run, a port disabled and enabled again, the resistance pulse are none of these, so the melody comes once per pack per target */
uint8_t  health_pass(const chg_out_t XD *out);

#endif
