/*
 * Colour-test firmware (build option COLOR_TEST, `.\build.ps1 -ColorTest`, README.md): a display test only, charging is off.
 * Six port cells drawn like the main screen's, each in a candidate background colour, to choose by eye on the real panel which
 * colours read from across a room; with the panel's gamma presets.  Not in the normal firmware.
 */
#ifndef COLORTEST_H
#define COLORTEST_H
#include "compat.h"

enum { CT_GREEN = 0, CT_RED, CT_AMBER, CT_GREY, CT_GROUPS };
#define CT_GAMMAS 6                 /* lcd.h lcd_init_gamma: 0 OpenWS3, 1 controller default, 2 Adafruit, 3..5 GAMSET curves 2, 4, 8 */

uint8_t ct_count(uint8_t group) REENT;   /* candidates in a group */
uint8_t ct_pages(uint8_t group) REENT;   /* of six */
void    ct_draw(uint8_t group, uint8_t page, uint8_t black, uint8_t gamma) REENT;  /* the whole screen */
void    colortest_run(void);        /* the test, for ever (firmware only) */

#endif
