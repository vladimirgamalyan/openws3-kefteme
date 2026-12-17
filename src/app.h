/* Application: boot sequence and the 4.5 ms control pass.  Hardware-facing glue between the pure modules. */
#ifndef APP_H
#define APP_H
#include "compat.h"

/* the screens (USB telemetry page 1 reports it): 0 = main.  OpenWS3 also had 1..6 the diagnostics pages, 13 the port settings and 15 the
   menu; this build has none of them (the menu and the diagnostics were taken out 2026-12-17) */
#define SCR_DEV    14     /* developer mode (dev.h) */

void app_boot(void);      /* blocking: rail up, splash, self-test, input check; returns with the main screen drawn */
void app_pass(void);      /* one control pass; blocks until PASS_TICKS have elapsed since the previous one */

#endif
