/* User settings, kept in one EEPROM page: a layout byte, then the fields of cfg_t in order.  A page without the layout byte
 * (erased flash, or an older layout) gives the defaults.  The app works on `settings` directly and calls cfg_save(). */
#ifndef CFG_H
#define CFG_H
#include "compat.h"
#include "sup.h"
#include "board.h"

#define CFG_ADDR     0x0000           /* the start of the EEPROM area: units flashed with a small one (2 KB) work too */
#define CFG_LAYOUT   0xB5             /* change it whenever cfg_t changes: an old page then loads the defaults.  Custom build: kept, so the
                                         settings of OpenWS3 0.3 load (and are mapped by the rules below); `nom` was appended at the end, where
                                         an OpenWS3 page has erased flash (0xFF), which loads its default */

typedef struct {
    uint8_t cur;                      /* charge current, iu: 21..42 (0.3..0.6 A) */
    uint8_t volt;                     /* target voltage, sup.h VOLT_*: only VOLT_4_35 or VOLT_3_85 */
    uint8_t sound;                    /* 1 = beeps on */
    uint8_t theme;                    /* theme.h TH_* */
    uint8_t ilim, vmin, vcut, lmode;  /* input limits, limits.h lim_cfg_t */
    uint8_t ch_cur[NPORTS];           /* OpenWS3: a current per port, 0 = the global one; custom build: always 0, kept for the layout */
    uint8_t ch_off;                   /* OpenWS3: bit k set, port k sits the run out; custom build: always 0, kept for the layout */
    uint8_t usb_off;                  /* 1 = DISABLE USB POWER: the input bypass (P5.3) is never turned on, see hal_profile */
    uint8_t nom;                      /* nominal capacity of the packs, 10 mAh units (NOM_MIN..NOM_MAX).  Unused since 2026-12-17 (the wear
                                         estimate and the menu item NOMINAL MAH were taken out); kept so that the stored layout stays */
} cfg_t;

#define NOM_MIN      20               /* 200 mAh */
#define NOM_MAX      100              /* 1000 mAh */
#define NOM_DEFAULT  45               /* 450 mAh: a BT2.0 450 mAh LiHV pack */

extern cfg_t XD settings;

/* pure: turn a raw stored byte into a valid setting (erased flash = 0xFF -> default) */
uint8_t cfg_valid_current(uint8_t raw);       /* 21, 28, 35, 42; an old step above 0.6 A -> 42; else 21 */
uint8_t cfg_valid_volt(uint8_t raw);          /* 4.35 V or 3.85 V; an old 4.20 V -> 4.35 V, 3.80 V -> 3.85 V; else VOLT_DEFAULT (3.85 V) */
uint8_t cfg_valid_buzzer(uint8_t raw);        /* anything but 0 = on (erased 0xFF = on) */
uint8_t cfg_valid_ilim(uint8_t raw);          /* 0 (off) or 5..100 (0.1 A), else 0 */
uint8_t cfg_valid_vmin(uint8_t raw);          /* 0 (off) or 96..230 (limits.h VMIN_MV), else 4.90 V */
uint8_t cfg_valid_lmode(uint8_t raw);         /* a limits.h LM_* regulation mode, else LM_BY_CH */
uint8_t cfg_valid_theme(uint8_t raw);         /* a theme.h TH_* theme, else TH_CLASSIC */
uint8_t cfg_valid_usb_off(uint8_t raw);       /* 1 = USB power disabled, else 0 */
uint8_t cfg_valid_nom(uint8_t raw);           /* NOM_MIN..NOM_MAX, else NOM_DEFAULT */
void    cfg_validate(void);                   /* every field of `settings` through its rule */

/* target only */
void    cfg_load(void);
void    cfg_save(void);                       /* writes the page only when something changed */

#endif
