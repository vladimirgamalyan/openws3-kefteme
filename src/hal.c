/*
 * STC8H8K64U @ 40 MHz.  Init values for PWM/ADC/ports are those of a bench firmware that has run on this board.
 */
#include "hal.h"

__sfr __at (0x80) P0;   __sfr __at (0x90) P1;   __sfr __at (0xA0) P2;
__sfr __at (0xB0) P3;   __sfr __at (0xC0) P4;   __sfr __at (0xC8) P5;
__sfr __at (0x93) P0M1; __sfr __at (0x94) P0M0; __sfr __at (0x91) P1M1; __sfr __at (0x92) P1M0;
__sfr __at (0x95) P2M1; __sfr __at (0x96) P2M0; __sfr __at (0xB1) P3M1; __sfr __at (0xB2) P3M0;
__sfr __at (0xB3) P4M1; __sfr __at (0xB4) P4M0; __sfr __at (0xC9) P5M1; __sfr __at (0xCA) P5M0;
__sfr __at (0xBA) P_SW2;
__sfr __at (0x88) TCON; __sfr __at (0x89) TMOD; __sfr __at (0x8A) TL0; __sfr __at (0x8C) TH0;
__sfr __at (0xF4) USBCON;
__sfr __at (0x8E) AUXR; __sfr __at (0xA8) IE;
__sfr __at (0xC2) IAP_DATA; __sfr __at (0xC3) IAP_ADDRH; __sfr __at (0xC4) IAP_ADDRL;
__sfr __at (0xC5) IAP_CMD;  __sfr __at (0xC6) IAP_TRIG;  __sfr __at (0xC7) IAP_CONTR; __sfr __at (0xF5) IAP_TPS;
__sfr __at (0xBC) ADC_CONTR; __sfr __at (0xBD) ADC_RES; __sfr __at (0xBE) ADC_RESL; __sfr __at (0xDE) ADCCFG;

__sbit __at (0xC5) EN_P1;    /* P4.5 */
__sbit __at (0xA7) EN_P2;    /* P2.7 */
__sbit __at (0xA5) EN_P3;    /* P2.5 */
__sbit __at (0xC2) EN_P4;    /* P4.2 */
__sbit __at (0xC3) EN_P5;    /* P4.3 */
__sbit __at (0xC4) EN_P6;    /* P4.4 */
__sbit __at (0xCA) GLOBAL_EN;/* P5.2 */
__sbit __at (0xC7) POWER_EN; /* P4.7 */
__sbit __at (0xCB) PROFILE;  /* P5.3 */
__sfr __at (0x87) PCON;
__sfr __at (0xC1) WDT_CONTR;   /* the watchdog (STC8H manual 6.3.1); not the LCD's CS, which is the bit address 0xC1 (P4.1) */
__sfr __at (0x81) SP;
__sbit __at (0xC6) TONE;     /* P4.6 */
__sbit __at (0x87) FAN;      /* P0.7 */
__sbit __at (0xB2) BTN1;     /* P3.2 */
__sbit __at (0xB6) BTN2;     /* P3.6 */
__sbit __at (0xB4) STRAP;    /* P3.4 */

#define XB(a)  (*(volatile uint8_t __xdata *)(a))
#define EAXFR  0x80
#define RSTFLAG XB(0xFE99)    /* reset flags (STC8H manual 6.3.4): b4 LVDRSTF, b3 WDTRSTF, b2 SWRSTF, b1 ROMOVF, b0 EXRSTF; write 1 clears */

static const __code uint16_t ccr_addr[NPORTS] = PORT_CCR_INIT;
static volatile uint32_t __xdata g_ticks;       /* 0.5 ms ticks since boot */

/* STARTUP RULE: no initialised XRAM variables anywhere.  SDCC's startup copies them with `movx @r0` and uses P2 as
 * the high address byte, finishing with P2 = 0xFF - which would drive every PWM pin and two port enables high.
 * The build fails on any violation (Makefile: the map must show an empty XINIT).
 *
 * Runs before the C runtime: write every power-path pin's latch low while the pins are still high-impedance inputs (the STC8H
 * reset state), so that they drive 0 the moment hal_init makes them outputs.  */
static uint8_t XD profile_ok;  /* 1 once the settings are loaded (hal_profile_allow): until then the input bypass cannot be turned on */

unsigned char __sdcc_external_startup(void)
{
    profile_ok = 0;            /* not left to whatever the RAM holds */
    P2 = 0x00;                 /* PWM pins + two enables low */
    P4 = 0x02;                 /* enables, beep, power low; LCD CS (P4.1) idle high */
    P5 = 0x03;                 /* P5.2/P5.3 low; LCD RST/DC idle high */
    P0 = 0x00;                 /* P0.7 low (P0.0-6 are analog inputs) */
    P3 &= ~0x08;               /* P3.3 rail actuator low */
    return 0;
}

static void pwm_init(void)
{
    P_SW2 |= EAXFR;
    XB(0xFECC) = 0; XB(0xFECD) = 0;
    XB(0xFEC8) = 0x78; XB(0xFEC9) = 0x78; XB(0xFECA) = 0x78; XB(0xFECB) = 0x78;
    XB(0xFECC) = 0x33; XB(0xFECD) = 0x33;
    XB(0xFEEC) = 0; XB(0xFEED) = 0;
    XB(0xFEE8) = 0x78; XB(0xFEE9) = 0x78; XB(0xFEEA) = 0x78; XB(0xFEEB) = 0x78;
    XB(0xFEEC) = 0x33; XB(0xFEED) = 0x33;
    XB(0xFED2) = PWM_PERIOD >> 8; XB(0xFED3) = PWM_PERIOD & 0xFF;      /* PWMA_ARR */
    XB(0xFEF2) = PWM_PERIOD >> 8; XB(0xFEF3) = PWM_PERIOD & 0xFF;      /* PWMB_ARR */
    XB(0xFED0) = 0; XB(0xFED1) = 0; XB(0xFEF0) = 0; XB(0xFEF1) = 0;    /* prescalers */
    XB(0xFEB1) = 0x54;                                                  /* PWMA_ENO: PWM2P/3P/4P */
    XB(0xFEB5) = 0x55;                                                  /* PWMB_ENO: PWM5..8 */
    XB(0xFEB2) = 0x54;                                                  /* PWMA_PS */
    XB(0xFEB6) = 0x10;                                                  /* PWMB_PS: PWM7 on P3.3 */
    XB(0xFEDD) = 0x80; XB(0xFEFD) = 0x80;                               /* BKR: main output enable */
    XB(0xFEC0) |= 0x01; XB(0xFEE0) |= 0x01;                             /* CR1: counters on */
}

/* Stack use: the stack grows up from the end of the data in internal RAM to 0xFF.  Everything above the stack pointer is painted at
 * boot; the painted bytes still left at the top are what the deepest call (with interrupts on top) has never reached. */
#define STACK_PAINT 0xA5

static void stack_paint(void)
{
    uint8_t a = (uint8_t)(SP + 1);
    do { *(__idata uint8_t *)a = STACK_PAINT; } while (++a);
}

uint8_t hal_stack_free(void)
{
    uint8_t a = 0xFF, n = 0, sp = SP;
    while (a > sp && *(__idata uint8_t *)a == STACK_PAINT) { a--; n++; }
    return n;
}

/* Watchdog (STC8H manual 6.3.1, WDT_CONTR at SFR 0xC1): bit 7 WDT_FLAG (set by an overflow, cleared by writing 0), bit 5 EN_WDT, bit 4
 * CLR_WDT, bit 3 IDL_WDT (0: it stops in IDLE, which this firmware never enters), bits 2..0 WDT_PS.  Overflow time
 * 12 x 32768 x 2^(WDT_PS + 1) / SYSclk: WDT_PS = 7 (the longest) gives 2.52 s at 40 MHz.  Once on, software cannot switch it off.
 * A reset does: a watchdog reset is a hardware reset and a software reset (IAP_CONTR) sets every register but the clock ones to its
 * initial value, in which EN_WDT is 0, so the ISP loader runs without it (manual 6.3).  A watchdog reset starts the chip in the ISP
 * monitor (manual 6.3.1, whatever SWBS was), which goes on to this firmware only if RSTFLAG.SWRSTF is 0 and the left key is up
 * (manual 6.3.4): hal_init clears SWRSTF for that. */
#define WDT_RUN 0x37           /* EN_WDT | CLR_WDT | WDT_PS = 7; bit 7 written 0: WDT_FLAG cleared */
static uint8_t XD wdt_rst;     /* 1: the last reset was the watchdog's (WDT_FLAG at boot) */

void hal_wdt_clear(void) { WDT_CONTR = WDT_RUN; }
uint8_t hal_wdt_reset(void) { return wdt_rst; }

/* The watchdog loop's count (wdl.h): XRAM that survives a watchdog reset.  The watchdog reset is a hot reset (STC8H manual 6.3.1:
 * "one of the hardware resets of the hot start"): the chip stays powered, and the hardware does not clear RAM.  A power-up leaves it
 * random, which the guard bytes catch.  The C startup clears only the linker's XSEG (crtxclear: s_XSEG, l_XSEG) and copies an empty
 * XINIT: an absolute address above XSEG is not written before app_boot reads it (tools/imgcheck.py fails the build if XSEG grows into
 * it).  The ISP monitor runs between the watchdog reset and this firmware (manual 6.3.1), and the manual does not say what it does
 * with the XRAM then (for a software reset into the loader it says the user data "is initialised", 6.3.2).  What is known of it: it
 * writes the top 17 bytes of the internal RAM (the chip's ID and test values, manual 8.3); STC's debug monitor takes the top 768 bytes
 * of the XRAM (0x1D00-0x1FFF, manual appendix A); a loader's own variables would be linked from 0x0000 up, as 8051 linkers do.
 * 0x1C00 is clear of all three, and of this firmware's XSEG (0x0000-0x0980 in 2026-12).  Proven on the unit only by three watchdog
 * tests in a row locking out (README.md checklist 15); if they do not, the monitor clears it, and the count must go to the flash. */
static wdl_keep_t __xdata __at (HAL_KEEP_ADDR) keep;
wdl_keep_t XD *hal_keep(void) { return &keep; }

void hal_init(void)
{
    P_SW2 |= EAXFR;
    wdt_rst = (uint8_t)((WDT_CONTR >> 7) | ((RSTFLAG >> 3) & 1));   /* WDT_FLAG or WDTRSTF, read before they are cleared */
    RSTFLAG = 0x1F;            /* clear every reset flag, SWRSTF above all.  The loader enters USB download without the left key when
                                  SWRSTF is 1, and its own jump to this firmware sets it, so a watchdog reset left the chip sitting in
                                  the loader (seen on the unit 2026-12-27; manual 6.3.4, the RSTFLAG note).  hal_reboot_isp still works:
                                  its software reset sets SWRSTF again. */
    WDT_CONTR = WDT_RUN;      /* the watchdog runs from here on: app_boot clears it between its steps, app_pass once a pass */

    /* pin modes */
    P0M1 = 0x7F; P0M0 = 0x80;  P1M1 = 0xFF; P1M0 = 0x00;
    P2M1 = 0x00; P2M0 = 0xFF;  P3M1 = 0xB3; P3M0 = 0xA8;
    P4M1 = 0x02; P4M0 = 0xFE;  P5M1 = 0x13; P5M0 = 0x0F;

    pwm_init();
    hal_all_off();
    stack_paint();             /* interrupts are still off */

    XB(0xFEA8) = 0x3F;         /* ADC sample timing */
    ADCCFG = 0x2A;             /* right-aligned result, speed 0xA */
    ADC_CONTR = 0x80;          /* ADC power on */

    AUXR |= 0x80;              /* Timer0 1T */
    TMOD &= 0xF0;              /* mode 0: 16-bit auto-reload */
    TL0 = (65536UL - F_SYS / TICK_HZ) & 0xFF;
    TH0 = (65536UL - F_SYS / TICK_HZ) >> 8;
    TCON |= 0x10;              /* TR0 */
    IE |= 0x02;                /* ET0 */
}

void hal_irq_on(void) { IE |= 0x80; }

void hal_tick(void) { g_ticks++; }

uint32_t hal_ticks(void)
{
    uint32_t t;
    IE &= ~0x80;
    t = g_ticks;
    IE |= 0x80;
    return t;
}

uint32_t hal_ms(void) { return hal_ticks() >> 1; }       /* TICK_HZ = 2000 */

void hal_delay_ms(uint16_t ms)
{
    uint32_t t0 = hal_ms();
    while ((uint16_t)(hal_ms() - t0) < ms);
}

void hal_pwm(uint8_t port, uint16_t duty)
{
    uint16_t a;
    if (port >= NPORTS) return;
    if (duty > PWM_PERIOD) duty = PWM_PERIOD;
    a = ccr_addr[port];
    XB(a) = duty >> 8; XB(a + 1) = duty & 0xFF;
}

void hal_rail(uint16_t duty)
{
    if (duty > PWM_PERIOD) duty = PWM_PERIOD;
    XB(RAIL_CCR) = duty >> 8; XB(RAIL_CCR + 1) = duty & 0xFF;
}

void hal_sw(uint8_t port, uint8_t on)
{
    switch (port) {
    case 0: EN_P1 = on; break;
    case 1: EN_P2 = on; break;
    case 2: EN_P3 = on; break;
    case 3: EN_P4 = on; break;
    case 4: EN_P5 = on; break;
    case 5: EN_P6 = on; break;
    }
}

void hal_global(uint8_t on) { GLOBAL_EN = on; }
void hal_power(uint8_t on)  { POWER_EN = on; }
/* The one place the input bypass pin is driven: not before the settings are loaded, so no ordering of the start-up can turn it on first.
   OpenWS3's DISABLE USB POWER kept it off for good (the bypass conducts backwards, so a supply on the XT60 would be fed into the USB-C
   connector, HARDWARE.md); this build has no such setting (2026-12-17, cfg.h usb_off is held at 0): the boot, developer mode and the
   host decide it. */
void hal_profile_allow(void) { profile_ok = 1; }
void hal_profile(uint8_t on){ PROFILE = on && profile_ok; }

void hal_all_off(void)
{
    uint8_t i;
    GLOBAL_EN = 0;
    for (i = 0; i < NPORTS; i++) { hal_sw(i, 0); hal_pwm(i, 0); }
    hal_rail(RAIL_DUTY_LOWEST);     /* the lowest rail: the actuator is inverted, duty 0 was the highest (board.h) */
}

uint16_t hal_adc(uint8_t ch)
{
    ADC_RES = 0; ADC_RESL = 0;
    ADC_CONTR = (ADC_CONTR & 0xE0) | (ch & 0x0F);
    ADC_CONTR |= 0x40;                 /* start */
    __asm
        nop
        nop
        nop
        nop
    __endasm;
    while (!(ADC_CONTR & 0x20));
    ADC_CONTR &= ~0x20;
    return ((uint16_t)ADC_RES << 8) | ADC_RESL;
}

void hal_reboot_isp(void)
{
    static volatile uint16_t XD d;
    hal_all_off();
    IE &= 0x7F;
    USBCON = 0;                        /* drop the D+ pull-up: the host sees a disconnect, the loader enumerates afresh */
    for (d = 0; d < 60000u; d++) __asm nop __endasm;
    WDT_CONTR = WDT_RUN;               /* the software reset switches the watchdog off (hal_init); if it did not, the loader would at least
                                          start with the full 2.52 s */
    IAP_CONTR = 0x60;                  /* SWBS=1, SWRST=1: reset and start in the ISP area */
    for (;;) ;
}

static void iap(uint8_t cmd, uint16_t addr, uint8_t v)
{
    IAP_CONTR = 0x80;                  /* enable, fastest wait */
    IAP_TPS = 0x28;
    IAP_CMD = cmd;
    IAP_ADDRH = addr >> 8;
    IAP_ADDRL = addr & 0xFF;
    IAP_DATA = v;
    IAP_TRIG = 0x5A;
    IAP_TRIG = 0xA5;
    __asm
        nop
    __endasm;
}

static void iap_idle(void)             /* leave the IAP interface idle */
{
    IAP_CONTR = 0; IAP_CMD = 0; IAP_TRIG = 0;
    IAP_ADDRH = 0x80; IAP_ADDRL = 0;
}

uint8_t hal_ee_read(uint16_t addr)
{
    uint8_t v;
    iap(1, addr, 0);
    v = IAP_DATA;
    iap_idle();
    return v;
}

void hal_ee_erase(uint16_t addr) { iap(3, addr, 0); iap_idle(); }
void hal_ee_write(uint16_t addr, uint8_t v) { iap(2, addr, v); iap_idle(); }

void hal_tone(uint8_t level)  { TONE = level; }
void hal_fan(uint8_t on)      { FAN = on; }
uint8_t hal_btn(uint8_t n)    { return n == 1 ? !BTN1 : !BTN2; }
uint8_t hal_strap(void)       { return STRAP; }
