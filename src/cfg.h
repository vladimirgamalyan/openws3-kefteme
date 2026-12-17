/* User settings, kept in one EEPROM page: a layout byte, then the fields of cfg_t in order.  A page without the layout byte
 * (erased flash, or an older layout) gives the defaults.  The app works on `settings` directly and calls cfg_save().
 * Custom build (2026-12-17, the owner's choice: no settings menu): only the current, the target and the sound change (the buttons, the
 * host).  The settings the menu set are held at what were its defaults, whatever the page holds (cfg_validate): theme CLASSIC, MAX IN
 * AMPS off, MIN IN VOLTS 4.90 V, below it LIMIT (smooth, no stop), REGULATION port 1 first, the USB power on.  The layout is unchanged,
 * so a page of OpenWS3 or of an earlier build still loads its current, target and sound. */
#ifndef CFG_H
#define CFG_H
#include "compat.h"
#include "sup.h"
#include "board.h"

#define CFG_ADDR     0x0000           /* the start of the EEPROM area: units flashed with a small one (2 KB) work too */
#define CFG_LAYOUT   0xB5             /* change it whenever cfg_t changes: an old page then loads the defaults.  Custom build: kept, so the
                                         settings of OpenWS3 0.3 load (and are mapped by the rules below); one byte was appended at the end (now
                                         `tmr_last`), where an OpenWS3 page has erased flash (0xFF), which loads its default */

typedef struct {
    uint8_t cur;                      /* charge current, iu: 21..42 (0.3..0.6 A) */
    uint8_t volt;                     /* target voltage, sup.h VOLT_*: only VOLT_4_35 or VOLT_3_85 */
    uint8_t sound;                    /* 1 = beeps on */
    uint8_t theme;                    /* OpenWS3: the colour theme.  Custom build: fixed at TH_CLASSIC (the only one), kept for the layout */
    uint8_t ilim, vmin, vcut, lmode;  /* the input limits, limits.h lim_cfg_t.  Custom build (2026-12-17, no menu): fixed at the former
                                         defaults (cfg_validate), whatever the page holds; kept for the layout */
    uint8_t ch_cur[NPORTS];           /* OpenWS3: a current per port, 0 = the global one; custom build: always 0, kept for the layout */
    uint8_t ch_off;                   /* OpenWS3: bit k set, port k sits the run out; custom build: always 0, kept for the layout */
    uint8_t usb_off;                  /* OpenWS3: 1 = DISABLE USB POWER (the input bypass P5.3 never on).  Custom build: fixed at 0, kept
                                         for the layout: the bypass follows the strap as at boot (hal_profile) */
    uint8_t tmr_last;                 /* the hours the timer (tmr.h) was last set to, where its edit mode starts: 3..24, anything else 8.
                                         The byte was `nom` (the nominal capacity, 10 mAh units, for the wear estimate taken out
                                         2026-12-17); given this meaning the same day, so the stored layout stays */
} cfg_t;

extern cfg_t XD settings;

/* pure: turn a raw stored byte into a valid setting (erased flash = 0xFF -> default) */
uint8_t cfg_valid_current(uint8_t raw);       /* 21, 28, 35, 42; an old step above 0.6 A -> 42; else 21 */
uint8_t cfg_valid_volt(uint8_t raw);          /* 4.35 V or 3.85 V; an old 4.20 V -> 4.35 V, 3.80 V -> 3.85 V; else VOLT_DEFAULT (3.85 V) */
uint8_t cfg_valid_buzzer(uint8_t raw);        /* anything but 0 = on (erased 0xFF = on) */
uint8_t cfg_valid_tmr(uint8_t raw);           /* tmr.h TMR_MIN_H..TMR_MAX_H, else TMR_DEF_H (8) */
void    cfg_validate(void);                   /* every field of `settings` through its rule; the fixed ones set to their value */

/* target only */
void    cfg_load(void);
void    cfg_save(void);                       /* writes the page only when something changed */

#endif
