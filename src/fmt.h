/* Number formatting for the display. Pure; writes a NUL-terminated string, returns its length. */
#ifndef FMT_H
#define FMT_H
#include "compat.h"
uint8_t fmt_v2(char *buf, uint16_t mv);   /* 4197 -> "4.20V"   (clamps at 9.99V)  */
uint8_t fmt_vin(char *buf, uint16_t mv);  /* 19700 -> "19.70V" (clamps at 99.99V) */
uint8_t fmt_v1(char *buf, uint16_t mv);   /* 19700 -> "19.7V"  (clamps at 99.9V)  */
uint8_t fmt_a1(char *buf, uint16_t ma);   /* 300 -> "0.3A"     (clamps at 99.9A)  */
uint8_t fmt_a2(char *buf, uint16_t ma);   /* 312 -> "0.31A"    (clamps at 9.99A)  */
uint8_t fmt_u(char *buf, uint16_t v);     /* plain unsigned decimal, up to 5 digits */
uint8_t fmt_hm(char *buf, uint16_t min) REENT;  /* minutes as hours:minutes: 462 -> "7:42" (REENT: its temporaries on the stack) */

/* The voltage a port cell shows (custom build, 2026-12-16).  chg.c's filtered reading follows the ADC closely (it serves the control),
   so a cell resting near a 10 mV edge flipped the last digit (3.90, 3.91, 3.90...).  The screen gets a slower mean of it, and the
   shown 10 mV step moves only once that mean is VDISP_HYST mV past the rounding edge. */
#define VDISP_HYST 3u                              /* mV past the edge */
/* the input voltage in the header the same way (2026-12-17: its hundredths flickered; one count of it is 6.6 mV): vdisp_mean on its
   counts, then the shown value moves only once that mean is VIN_HOLD_MV away from it */
#define VIN_HOLD_MV 20u                             /* also the most the shown value may stay off the mean */
uint16_t vin_hold(uint16_t shown, uint16_t mv) REENT;  /* shown: mV on a 10 mV step (0 at first); mv: the mean in mV -> the new shown */
#define VDISP_JUMP 720u                            /* a jump taken at once: 45 vu (~50 mV) x16, a cell put in or taken out */
uint16_t vdisp_mean(uint16_t m, uint16_t v) REENT;      /* m: the mean, vu x16; v: this pass's reading (vu); ~64 passes (~0.3 s) */
uint16_t vdisp_hold(uint16_t shown, uint16_t mv) REENT; /* shown: mV on a 10 mV step (0 at first); mv: the mean in mV -> the new shown */
uint16_t vdisp_vu(uint16_t m) REENT;                    /* the mean (vu x16) -> vu, rounded.  A function of its own on purpose: SDCC 4.6.0
                                                           compiled this shift inline in app.c ui_fill into a register swap with no temporary
                                                           (mov ar4,r7 / mov ar7,r4), which lost the high byte; the screen showed noise
                                                           (2026-12-17, found on hardware; tools/imgcheck.py now refuses that pattern) */
#endif
