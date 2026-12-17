#include "theme.h"
#include "layout.h"
#include "chg.h"

/* the one palette (values in layout.h).  Custom build: the other themes and the choice between them went with the menu (2026-12-17) */
typedef struct { uint16_t base[R_BADGE0], badge[6], dot[8]; } palette_t;

static const CODE palette_t PAL = {
    { UI_C_BG, UI_C_BOX, UI_C_TEXT, UI_C_VIN, UI_C_VOLT, UI_C_DIM, UI_C_RUN, UI_C_WARN, UI_C_GOOD, UI_C_BAD, UI_C_INFO, UI_C_FULL, UI_C_FULLTX, UI_C_WAIT,
      UI_C_ACT, UI_C_ACTTX, UI_C_ERR, UI_C_ERRTX, UI_C_STOR, UI_C_STORTX },
    UI_C_BADGE,
    UI_C_DOT
};

uint16_t th(uint8_t role) { return ((const CODE uint16_t *)&PAL)[role]; }

uint8_t th_cell(uint8_t state, uint8_t parked, uint8_t down)
{
    switch (state) {
    case PS_FULL:   return CK_DONE;
    case PS_FAULT:  return CK_ERROR;
    case PS_CHARGE: return parked ? CK_IDLE : CK_WORK;
    case PS_BLEED:  return CK_DOWN;
    case PS_PROBE: case PS_REST: return down ? CK_DOWN : CK_WORK;
    case PS_WAIT:   return CK_WORK;                  /* it waits to charge */
    default:        return CK_IDLE;
    }
}
static const CODE uint8_t CELL_BG[5] = { R_BOX, R_ACT, R_FULL, R_ERR, R_STOR }, CELL_TX[5] = { 0, R_ACTTX, R_FULLTX, R_ERRTX, R_STORTX };
uint8_t th_cell_bg(uint8_t kind) { return CELL_BG[kind <= CK_DOWN ? kind : CK_IDLE]; }
uint8_t th_cell_tx(uint8_t kind) { return CELL_TX[kind <= CK_DOWN ? kind : CK_IDLE]; }
