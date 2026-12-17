#include "theme.h"
#include "layout.h"
#include "chg.h"

typedef struct { uint16_t base[TH_BASE], badge[6], dot[8]; } palette_t;

static const CODE palette_t PAL[TH_COUNT] = {
    /* CLASSIC: the original look (values in layout.h) */
    { { UI_C_BG, UI_C_BOX, UI_C_TEXT, UI_C_VIN, UI_C_VOLT, UI_C_DIM, UI_C_RUN, UI_C_WARN, UI_C_GOOD, UI_C_BAD, UI_C_INFO, UI_C_FULL, UI_C_FULLTX, UI_C_WAIT,
        UI_C_ACT, UI_C_ACTTX, UI_C_ERR, UI_C_ERRTX, UI_C_STOR, UI_C_STORTX },
      UI_C_BADGE,
      UI_C_DOT },
    /* CALM: colour only where it means something */
    { { 0x0000, 0x10C4, 0xE73D, 0xE73D, 0xE73D, 0x6BB0, 0x88C3, 0xF547, 0x5E4F, 0xEA8A, 0x5DFB, 0x0B00, 0xE73D, 0xEE45,
        0x6082, 0xE73D, 0xF547, 0x0000, 0x1938, 0xE73D },        /* storage: a muted blue */
      { 0xCB6D, 0x6DAF, 0x647A, 0xD5EC, 0xBBD9, 0x65F7 },
      { 0x10C4, 0xD5EC, 0xEB2C, 0xF547, 0xE73D, 0x647A, 0xCB79, 0x5E4F } },
    /* AMBER: one hue on black, red for trouble */
    { { 0x0000, 0x28C0, 0xFD80, 0xFD80, 0xFD80, 0x92E0, 0x90E0, 0xFBC0, 0xFEEC, 0xF942, 0xCC65, 0xB3E0, 0x0000, 0xFFE0,
        0x90E0, 0xFD80, 0xFFE0, 0x0000, 0x6200, 0xFD80 },        /* storage, bleeding: no blue in this theme, a brown */
      { 0xFD80, 0xDCA2, 0xFE8B, 0xBBC0, 0xFC65, 0xE5AC },
      { 0x28C0, 0xCC00, 0xF942, 0xFBC0, 0x0000, 0xAB63, 0xF942, 0xFEEC } },
    /* HIGH CONTRAST: pure colours on black */
    { { 0x0000, 0x3186, 0xFFFF, 0xFFE0, 0xFFFF, 0xBDF7, 0xD800, 0xFE40, 0x07E0, 0xF800, 0x07FF, 0x07E0, 0x0000, 0xFFE0,
        0xA000, 0xFFFF, 0xFD20, 0x0000, 0x001F, 0xFFFF },        /* storage: pure blue */
      { 0xF800, 0x07E0, 0x033F, 0xFFE0, 0xF81F, 0x07FF },
      { 0x3186, 0xFFE0, 0xF800, 0xFE40, 0x0000, 0x033F, 0xF81F, 0x07E0 } }
};

static const char *const NAME[TH_COUNT] = { "CLASSIC", "CALM", "AMBER", "HIGH CONTRAST" };

static uint8_t XD active;

void th_set(uint8_t theme) { active = theme < TH_COUNT ? theme : TH_CLASSIC; }
uint8_t th_get(void) { return active; }
uint16_t th(uint8_t role) { return ((const CODE uint16_t *)&PAL[active])[role]; }
const char *th_name(uint8_t theme) { return NAME[theme < TH_COUNT ? theme : TH_CLASSIC]; }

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
