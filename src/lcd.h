/* ST7735S 80x160 panel, used landscape 160x80, RGB565, bit-banged SPI.  No framebuffer (RAM is 8 KB). */
#ifndef LCD_H
#define LCD_H
#include "compat.h"

#define LCD_PX_W 160
#define LCD_PX_H 80

void lcd_init(void);
void lcd_wake(void);              /* sleep-out; the panel wants 5 ms before lcd_reconfig */
void lcd_reconfig(void);          /* re-send the panel registers (not the picture); see lcd.c */
#if COLOR_TEST
void lcd_init_gamma(uint8_t g);   /* colour-test firmware only (colortest.h): re-initialise the panel with gamma preset g */
#endif
void lcd_fill(uint8_t x, uint8_t y, uint8_t w, uint8_t h, uint16_t color);
/* one glyph of a 1-bit bitmap, a stream of w x h bits row by row, the first in the top bit of bits[0]: w columns of it then blank
   ones up to adv, h rows each drawn sy times; fg on bg.  The voltage of a port cell (ui.c) and the font-test firmware (fonttest.h) */
void lcd_glyph(uint8_t x, uint8_t y, uint8_t w, uint8_t adv, uint8_t h, uint8_t sy, const CODE uint8_t *bits, uint16_t fg, uint16_t bg) REENT;
/* sx, sy: integer stretch of the 6x8 cell.  Characters outside the font draw as space.
   sx 0: small letters instead, 3x5 behind a blank column in a cell of 4x8, for the unit after a number: only M, A, H and O exist
   (anything else is blank). */
void lcd_text(uint8_t x, uint8_t y, const char *s, uint8_t sx, uint8_t sy, uint16_t fg, uint16_t bg);

#endif
