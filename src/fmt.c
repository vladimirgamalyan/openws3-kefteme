#include "fmt.h"

/* NB: int is 16 bits on the 8051 but 32 on the host - every sum that can exceed 65535 is done in uint32_t. */

static uint8_t put(char *buf, uint8_t n, char c) { buf[n] = c; return n + 1; }

/* int_part '.' frac_digits unit, from a value already scaled to `scale` fractional digits (1 or 2) */
static uint8_t num(char *buf, uint16_t v, uint8_t scale, uint16_t max, char unit)
{
    uint8_t n = 0;
    uint16_t div = scale == 2 ? 100 : 10;
    uint16_t ip, fp;
    if (v > max) v = max;
    ip = v / div; fp = v % div;
    if (ip >= 10) n = put(buf, n, (char)('0' + ip / 10));
    n = put(buf, n, (char)('0' + ip % 10));
    n = put(buf, n, '.');
    if (scale == 2) n = put(buf, n, (char)('0' + fp / 10));
    n = put(buf, n, (char)('0' + fp % 10));
    n = put(buf, n, unit);
    buf[n] = 0;
    return n;
}

uint8_t fmt_v2(char *buf, uint16_t mv) { return num(buf, (uint16_t)(((uint32_t)mv + 5u) / 10u), 2, 999, 'V'); }
uint8_t fmt_vin(char *buf, uint16_t mv) { return num(buf, (uint16_t)(((uint32_t)mv + 5u) / 10u), 2, 9999, 'V'); }
uint8_t fmt_v1(char *buf, uint16_t mv) { return num(buf, (uint16_t)(((uint32_t)mv + 50u) / 100u), 1, 999, 'V'); }
uint8_t fmt_a1(char *buf, uint16_t ma) { return num(buf, (uint16_t)(((uint32_t)ma + 50u) / 100u), 1, 999, 'A'); }
uint8_t fmt_a2(char *buf, uint16_t ma) { return num(buf, (uint16_t)(((uint32_t)ma + 5u) / 10u), 2, 999, 'A'); }

uint8_t fmt_u(char *buf, uint16_t v)
{
    char t[6];
    uint8_t n = 0, k = 0;
    do { t[k++] = (char)('0' + v % 10); v /= 10; } while (v && k < 5);
    while (k) buf[n++] = t[--k];
    buf[n] = 0;
    return n;
}

uint8_t fmt_hm(char *buf, uint16_t min) REENT
{
    uint8_t n = fmt_u(buf, (uint16_t)(min / 60u));
    min %= 60u;
    buf[n++] = ':'; buf[n++] = (char)('0' + min / 10u); buf[n++] = (char)('0' + min % 10u); buf[n] = 0;
    return n;
}

uint16_t vdisp_mean(uint16_t m, uint16_t v) REENT
{
    uint16_t n = (uint16_t)((v > 4095u ? 4095u : v) << 4), d = n >= m ? (uint16_t)(n - m) : (uint16_t)(m - n);
    if (d > VDISP_JUMP) return n;                                 /* a jump: at once */
    d = (uint16_t)((d + 63u) >> 6);                               /* 1/64 of the gap, at least 1: it gets there */
    return n >= m ? (uint16_t)(m + d) : (uint16_t)(m - d);
}

uint16_t vdisp_hold(uint16_t shown, uint16_t mv) REENT
{
    uint16_t d = mv > shown ? (uint16_t)(mv - shown) : (uint16_t)(shown - mv);
    if (d < 5u + VDISP_HYST) return shown;          /* within the step and its margin: the digit stays */
    return (uint16_t)(((uint32_t)mv + 5u) / 10u * 10u);
}

uint16_t vin_hold(uint16_t shown, uint16_t mv) REENT
{
    uint16_t d = mv > shown ? (uint16_t)(mv - shown) : (uint16_t)(shown - mv);
    if (shown && d < VIN_HOLD_MV) return shown;
    return (uint16_t)(((uint32_t)mv + 5u) / 10u * 10u);
}

uint16_t vdisp_vu(uint16_t m) REENT
{
    return (uint16_t)((m + 8u) >> 4);
}
