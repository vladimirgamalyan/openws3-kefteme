/*
 * System supervision: rail, input voltage, VCC, input-dependent current caps, alarms.  Pure logic, called once per pass.
 * Voltages are filtered ADC readings (adc.h: vu for the rail, cal.h for VIN); the bandgap and ADC0 are counts.
 */
#ifndef SUP_H
#define SUP_H
#include "compat.h"

/* Input gate: ~4.6 V, so a plain 5 V USB supply runs the unit.  How much the source can give is the user's call: the current
 * setting and the input limits (OpenWS3's MAX IN AMPS, MIN IN VOLTS; custom build: fixed, no current limit and a 4.90 V floor, cfg.h). */
#define VIN_MIN       700

/* the four target voltages the user chooses between (the last two are for storage): the port-voltage target T and the rail
 * setpoint S, in vu.  The rail is held just above the target and is what holds a cell there, see chg.c */
enum { VOLT_4_20 = 0, VOLT_4_35, VOLT_3_80, VOLT_3_85 };
#define NVOLTS 4
uint16_t sup_target(uint8_t volt);
uint16_t sup_setpoint(uint8_t volt);
const char *sup_volt_name(uint8_t volt);   /* "4.20V" ... "3.85V STOR" */
/* Custom build: the user can choose only 4.35 V (charge, LiHV) and 3.85 V (storage).  4.20 V and 3.80 V stay in the table for the rail
 * self-test (app.c), which servos to the 3.80 V and 4.35 V levels, but no button, setting or USB command selects them. */
#define VOLT_DEFAULT VOLT_3_85               /* an erased or unreadable setting: storage, the one that never overcharges a cell */
uint8_t sup_volt_allowed(uint8_t volt);    /* VOLT_4_35 or VOLT_3_85 */
uint8_t sup_volt_toggle(uint8_t volt);     /* B2 on the main screen: 4.35 V <-> 3.85 V (anything else -> 4.35 V) */

typedef struct {
    uint16_t vin, rail, bandgap, adc0;  /* filtered ADC7, ADC8, ADC15, ADC0 */
    uint16_t setpoint;                  /* rail setpoint S */
    uint8_t  rail_sat;                  /* the rail ADC is at full scale: the rail is beyond what it can measure */
} sup_in_t;

enum { STOP_NONE = 0, STOP_VIN, STOP_VCC, STOP_RAIL, STOP_USER, STOP_VLIM };   /* VLIM: the user's minimum input voltage (limits.h) */

/* Two kinds of condition.  WAITING: a supply condition, the unit does nothing until it clears by itself (STOP_VIN, STOP_VCC, STOP_RAIL
 * below).  FATAL: something is wrong with the unit or its supply, everything stays off until the power is cycled (SF_*). */
enum { SF_NONE = 0, SF_VCC_HIGH = 0x10, SF_RAIL_OVER, SF_NO_RAIL, SF_TEST, SF_WDT };   /* set by the app: SF_TEST (the rail self-test
                                                                                         failed), SF_WDT (the watchdog loop lockout, wdl.h) */

typedef struct {
    uint8_t  stop;          /* STOP_* : charging must stop now (all ports off, P5.2 low); STOP_RAIL also sounds the rail alarm */
    uint8_t  fatal;         /* SF_* : VCC over 5.0 V, the rail beyond the ADC (its full scale for 0.22 s net) or never up: everything off */
    uint8_t  rail_up;       /* the rail is at least 3.5 V: the rail self-test (app.c) may run */
    uint8_t  fan;           /* P0.7 level: the board is warm (ADC0, the thermistor) */
} sup_out_t;

void sup_reset(void);
void sup_pass(const sup_in_t XD *in, sup_out_t XD *out);

/* Build option BYPASS_SETTLE (OpenWS3 issue #3, USB-C PD supplies of 65 W and more; off by default, README.md): the input bypass
 * (P5.3) is not set at power-up but once the input has been steady for a while after the logo.  Steady: SETTLE_N samples running,
 * one every SETTLE_MS, all at least VIN_MIN and within SETTLE_BAND counts of the first of them.  Not steady in SETTLE_MAX samples:
 * the bypass stays off (the input then goes through its diode, as OpenWS3's DISABLE USB POWER kept it). */
#define SETTLE_MS     10
#define SETTLE_N      15            /* 150 ms */
#define SETTLE_BAND   30            /* VIN counts, about 0.2 V */
#define SETTLE_MAX    300           /* 3 s */
void    sup_settle_reset(void);
uint8_t sup_settle(uint16_t vin);   /* one sample: 1 once the input is steady */

#endif
