/* Screen layout (160x80 landscape).  Plain numeric literals on purpose: other tools parse this file. */
#ifndef LAYOUT_H
#define LAYOUT_H

/* three header boxes: set current | input voltage | target voltage */
#define UI_BOX_X0       1
#define UI_BOX_PITCH    53
#define UI_BOX_W        52
#define UI_HDR_Y        0
#define UI_HDR_H        20
#define UI_HDR_TX       8        /* text origin inside the box */
#define UI_HDR_TY       2

/* 3 x 2 port cells */
#define UI_CELL_Y0      22
#define UI_CELL_PITCH_Y 29
#define UI_CELL_H       28
/* custom build: no port-number badge (the place on the screen says which port it is) and no state dot (the cell's colour says what
   the port does): the voltage is centred in the cell, the line under it takes the whole width, 8 characters */
#define UI_CELL_VX      6        /* OpenWS3: the voltage in 5x7 stretched 1x2 (this build: big digits at UI_CELL_BX) */
#define UI_CELL_BX      8        /* the voltage, in the big digits (ui.c): "4.34" without the V, 35 px, centred (no state dot) */
#define UI_CELL_VY      2
#define UI_CELL_IX      3        /* the line under it, 1x1: up to UI_CELL_COLS characters (48 px), clear of the 2 px selection frame */
#define UI_CELL_IY      19
#define UI_CELL_COLS    8
#define UI_FRAME        2        /* OpenWS3's port settings mode: the frame round the selected cell (not in this build) */

/* RGB565 */
#define UI_C_BG         0x0000
#define UI_C_BOX        0x2104
#define UI_C_TEXT       0xFFFF
#define UI_C_VIN        0xFFE0
#define UI_C_VOLT       0x87F0
#define UI_C_DIM        0x7BEF
#define UI_C_BADGE      { 0xF800, 0x07E0, 0x041F, 0xFFE0, 0xF81F, 0x07FF }
#define UI_C_RUN        0xC000   /* header boxes while running */
#define UI_C_WARN       0xFD20
#define UI_C_WAIT       0xFFE0
#define UI_C_GOOD       0x07E0
#define UI_C_BAD        0xF800
#define UI_C_INFO       0x07FF
#define UI_C_FULL       0x07E8   /* the cell of a full port, and the text and dot on it (picked on the real screen, colour test GREEN 20) */
#define UI_C_FULLTX     0x0000   /* black: white does not read on this green */
#define UI_C_ACT        0xF808   /* custom build: the cell of a port at work (charging, testing, bleeding), and the text on it (RED 18) */
#define UI_C_ACTTX      0xFFFF   /* white: black reads poorly on this red */
#define UI_C_ERR        0xFDE0   /* the cell of a port stopped by a protection (amber), and the text on it (AMBER 12) */
#define UI_C_ERRTX      0x0000
#define UI_C_STOR       0x041F   /* custom build (2026-12-16): blue, the target box on a storage target and a bleeding port's cell */
#define UI_C_STORTX     0xFFFF
/* per-port state dot, index = PS_* (idle probe charge rest full bleed fault wait) */
#define UI_C_DOT        { 0x2104, 0xFFE0, 0xF800, 0xFD20, 0x0000, 0x041F, 0xF81F, 0xAFE5 }   /* [PS_FULL]: like the text on the green cell */
#define UI_DOT_X        43       /* custom build: the main screen has no dot (ui.c); the colour test's and font test's cells keep it */
#define UI_DOT_Y        4
#define UI_DOT_S        6

#endif
