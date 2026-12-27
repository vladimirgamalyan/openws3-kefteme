# OpenWS3-KEFTEME: WhoopStor V3 firmware for 1S LiHV (based on OpenWS3 0.3-beta.1)

> **This is a fork of [OpenWS3](https://github.com/openws3/openws3): a custom build for 1S LiHV packs** (by KEFTEME).
>
> Not affiliated with or endorsed by VIFLY. "VIFLY" and "WhoopStor" are VIFLY's trademarks, named here only to say which charger
> this firmware runs on. VIFLY's stock firmware is not part of this repository and must not be added to it (see
> [Licences](#licences)). Flashing other firmware may void the VIFLY warranty, and charging lithium cells can start a fire: use
> it at your own risk, see [LICENSE](LICENSE).

This is a modified [OpenWS3](https://github.com/openws3/openws3) 0.3-beta.1 (MIT) for the VIFLY WhoopStor V3 charger: six 1S
ports, an STC8H8K64U microcontroller. The build is tuned for 1S LiHV 450 mAh packs (BT2.0).

> **The firmware has been tested on only one charger, the author's.** What the latest builds added (charging always on, the
> timer) is still waiting to be checked on the hardware. Supervise the first charges and follow the checklist at the end of this
> file. You charge lithium packs with this firmware at your own risk (MIT licence, `LICENSE`: "as is", without warranty);
> flashing third-party firmware may void the VIFLY warranty.

The buttons, menu and screens of upstream OpenWS3 are described in the [OpenWS3 README](https://github.com/openws3/openws3) and
in [GUIDE.md](GUIDE.md) (GUIDE.md describes upstream OpenWS3's UI, not this build). The board is described in
[HARDWARE.md](HARDWARE.md), the USB protocol in [USB.md](USB.md). This file covers only what works differently in this build.
An illustrated guide to this build's screens is `docs/guide.html` (see [Screens and buttons](#screens-and-buttons)).

## How this build differs from OpenWS3

| What | OpenWS3 0.3-beta.1 | This build |
|---|---|---|
| Target voltages | 4.20 / 4.35 / 3.80 (storage) / 3.85 V (storage) | only **4.35 V** (charge) and **3.85 V** (storage) |
| Starting and stopping charging | hold B1 | **none**: charging is always on, the current and voltage change on the fly (since 2026-12-17, below) |
| Button B2 (short press) | cycles through 4 voltages, only while not charging | toggles 4.35 ↔ 3.85 V at any time |
| Charge currents | 0.3–1.3 A in 0.1 A steps | only **0.3 / 0.4 / 0.5 / 0.6 A** |
| Button B1 (short press) | +0.1 A up to 1.3 A, then back to 0.3 A; only while not charging | +0.1 A up to 0.6 A, then back to 0.3 A, at any time |
| Port settings (hold B2) | a per-port current of 0.3–1.3 A or OFF | **none**: all ports charge at the common current, a port cannot be switched off (since 2026-12-16, below) |
| Hold B2 | port settings | sound on/off (since 2026-12-17) |
| Hold B1 | start / stop | the timer "ready in N hours" (since 2026-12-17, below) |
| B1 + B2 together | the settings menu (CHARGING, LIMITS, PREFERENCES, DIAGNOSTICS) | **nothing**: there is no menu; the settings only it could change are fixed (since 2026-12-17, [below](#no-settings-menu-fixed-settings)) |
| Colour themes | CLASSIC, CALM, AMBER, HIGH CONTRAST | CLASSIC only |
| Diagnostics pages | six pages, from the menu | **none**; the same readings are in the USB telemetry (the install page's Advanced view, `tools/fwmon.py`) |
| Input limits, USB power | MAX IN AMPS, MIN IN VOLTS, BELOW MIN, REGULATION, DISABLE USB POWER in the menu | fixed: no current limit, a 4.90 V input floor that reduces the current smoothly, port 1 first, the USB power on |
| Current limit in the charge logic | 1.3 A | **0.6 A per port**, whatever comes from the settings or over USB |
| Voltage in a port tile | the latest reading: near a rounding boundary the hundredths jump (3.90 ↔ 3.91) | the mean over ~0.3 s; the hundredths change only once the mean has gone past the rounding boundary by 3 mV; a jump of more than ~50 mV (a pack inserted or removed) is shown at once (since 2026-12-16). While a pack charges or discharges, the pack's own voltage, not the reading pulled up or down by the current through its resistance: a bleeding pack comes down to the target, not below it (since 2026-12-17, [below](#the-packs-own-voltage-on-the-tile)) |
| Port tile background | green on a full port, the others dark grey | a colour per state: red is charging, blue is discharging, green is done, amber is a protection trip (below) |
| A finished port | its voltage | a big `OK` instead of the voltage, as "OK!" in VIFLY's stock firmware: a settling pack drifts a few hundredths, which only puzzled (2026-12-17, below) |
| mAh counter | visible while the port charges | always shown under the voltage: while charging, pausing, discharging and on a finished port, from the very start (`+0 MAH`, `-0 MAH`, `0 MAH`); the words `BLEED` and `DONE` are not in the line, the state is shown by the tile colour (since 2026-12-17) |
| Removed pack | the port is freed once the contact drains below 1 V by itself: for several seconds the voltage on the screen "slides" down | a finished port and a paused port switch on their discharge load for 18 ms when the voltage drops sharply: an empty contact drops at once, and the port is freed in ~0.1 s. A pack in the socket does not notice: 0.23 A for 18 ms (since 2026-12-17) |
| Wear estimate | none | **none** (it existed from 2026-12-15 to 2026-12-17 and was removed by the owner's choice: the owner judges a pack by its mAh) |
| Internal resistance | none | measured once per pack, by itself, 1 min after it is `DONE` at 3.85 V storage, with a 0.5 A pulse of about 3 s; a finished port at storage then shows it in place of the count: `48 MOHM` (2026-12-17, [below](#internal-resistance)) |
| "All done" signal | a double beep on each port | plus a melody, played once when all occupied ports are done (below) |
| Supply rail fault alarm | never sounded: because of an SDCC 4.6 compiler bug | sounds (fix from WS3 Unlocked) |
| Watchdog | none: a hung firmware leaves the port PWMs at their last duty, with nothing regulating them | the chip's watchdog, 2.52 s: a hang resets the chip, which boots as at power-up (rail at its minimum, every output off, charging starts again by itself); the header says `WDT RST` until the first key (2026-12-27, [below](#watchdog)); the 3rd watchdog reset in a row locks the charger out until the power is cycled ([below](#watchdog-loop-lockout)) |
| Rail on an emergency shutdown | set to **maximum** (the rail PWM is inverted, "0" = the highest) | set to minimum (fix from WS3 Unlocked) |
| Pack below 2.5 V | charged | not charged, the port shows `LOW VOLT` |
| Pack at 2.5–3.0 V | full current at once | first 0.1 A up to 3.0 V (precharge), for at most 30 min |
| Charge time | unlimited | 3 h per pack, storage discharge 5 h |
| A full pack stuck in `WAIT` at 3.80/3.85 V storage | if a full pack ended up in a port as a pack "to charge" (it was swapped in quickly for a charging one, or the contact gave a low reading while it was being inserted), it waited for itself: all ports sat in `WAIT` forever | a port in `WAIT` with a pack above the target goes straight to a pause and discharge (`BLEED`). The case was caught on the hardware on 2026-12-16, test `t_feeder_self` |
| Firmware size check | none | the build fails if the code reaches the settings area (0xF400), if less than 129 bytes are left for the stack, or if the SDCC compiler swapped registers without a temporary (its bug that turned the digits on the screen into noise) |
| Install page | 4 voltages, currents up to 1.3 A, the menu's settings | only 4.35 / 3.85 V, 0.3–0.6 A and the sound |
| Boot splash | `OPENWS3`, `OPEN FW FOR WHOOPSTOR V3`, the version and the commit | `OPENWS3`, `KEFTEME` under it and `BUILD` with the build number (2026-12-17) |
| Build number | the git commit, with `-DIRTY` if there are changes (the same for all such builds) | the git commit, and with uncommitted changes a hash of the sources in `src/` and the `Makefile`: different sources give a different number |
| Input voltage in the header | the filtered ADC count, the hundredths jitter (1 count = 6.6 mV) | the mean over ~0.3 s (`vdisp_mean`, as for the ports) plus a hold: the number changes only once the mean has moved by 20 mV (`vin_hold`, `VIN_HOLD_MV`); a jump of more than 0.3 V is shown at once (2026-12-17) |
| "Ready in N hours" timer | none | hold B1 opens its edit mode with a help panel: B2 / B1 tap +1 / −1 h (3–24 h), hold B2 applies (SET), hold B1 turns it off at once, 5 s with no press closes it with nothing changed; 3.85 V storage until the charge, no beeps, a melody at the end (2026-12-17, below) |
| Packs left full | stay at the charge voltage until someone comes | **automatic storage**: at 4.35 V, 24 h after the last change (a key, a pack in or out, a USB command, power-up) with the packs finished and no timer, the target goes to 3.85 V by itself, quietly; the header says `STORAGE` (2026-12-19, [below](#automatic-storage)) |
| USB commands 3, 4, 10, 11 | any valid values | 4.20 and 3.80 V are rejected; a current above 0.6 A is accepted as 0.6 A; command 10 is rejected; command 11 (a menu item) accepts only item 4, the sound |

All OpenWS3 protections are kept and none is weakened: the overvoltage cutoff, current-based charge termination, input, VCC and
rail supervision, the rail self-test, overcurrent. The overcurrent threshold is computed from the working current, that is, no more
than 0.6 A, and during precharge from 0.1 A. The new protections are described in
[Protections in this build](#protections-in-this-build).

### Old settings after flashing

If the charger already ran OpenWS3, the saved settings are read like this:

| Saved before | Becomes |
|---|---|
| 4.20 V | **4.35 V** |
| 3.80 V (storage) | 3.85 V (storage) |
| empty or corrupted memory | 3.85 V (storage) |
| common current 0.7–1.3 A | 0.6 A |
| common current not on the 0.1 A step | 0.3 A |
| a per-port current or a port switched off (OFF) | no effect: the port is on and charges at the common current |
| the byte after the OpenWS3 settings (did not exist before; until 2026-12-17 the nominal capacity) | the timer's last hours: 3–24 kept, anything else 8 |
| MAX IN AMPS, MIN IN VOLTS, BELOW MIN, REGULATION, THEME, DISABLE USB POWER | no effect: the fixed values below |

**Warning:** a saved 4.20 V turns into 4.35 V. Do not charge ordinary LiPo packs (non-LiHV) on this charger any more.

### No settings menu: fixed settings

Since 2026-12-17, by the owner's choice (simpler: everything needed is on the two buttons), the build has no settings menu, no
diagnostics pages and a single colour theme. Pressing both buttons together, OpenWS3's way into the menu, does nothing. The settings
that only the menu could change are fixed at what were their defaults, whatever is saved in the charger: `cfg_validate`
(`src/cfg_pure.c`) sets them on every load and save, and `test/test_pure.c` (`t_cfg`) checks it on an erased page, a zeroed one,
pages filled with other bytes and a page with other valid values of each.

| Setting (OpenWS3 menu) | Fixed at | What it means |
|---|---|---|
| THEME | CLASSIC | the colours described in [Port tile colour](#port-tile-colour) |
| MAX IN AMPS | off | no limit on the input current |
| MIN IN VOLTS | 4.90 V | the input floor: when a weak supply sags below 4.90 V, the ports get less current until it recovers |
| BELOW MIN | LIMIT | the current is reduced smoothly; a low input never stops the run (so `V LIMIT` does not appear) |
| REGULATION | port 1 first | when the floor reduces the current, the highest port number is cut first |
| DISABLE USB POWER | NO | the input bypass (P5.3) is switched on at startup as in OpenWS3, when the strap allows it |

What can still be changed, and is saved as before: the current (B1, USB command 3), the target (B2, USB command 4) and the sound
(holding B2, USB command 11 item 4); the timer's hours last set are saved too, where its edit mode starts next time (`tmr_last`, the
byte that held the nominal capacity; telemetry page 2 byte 53). USB command 11 refuses its other items (0–3, 5, 6) like a value out of range (result 1). The
layout of the saved settings is unchanged, so a page written by OpenWS3 or by an earlier build still loads its current, target and
sound; its other values are replaced by the fixed ones, and written back the next time a setting is saved. The telemetry layout
is unchanged as well: page 2 still reports the limiter settings (now always the values above), the theme (0) and the USB power (0).
The limiter itself (`src/limits.c`) is unchanged and runs with these values; its tests still cover all its modes.

What is lost with the menu:

- **Powering from XT60 while a computer is on USB-C.** The bypass conducts backwards (HARDWARE.md): with it on, a supply on the
  XT60 is fed into the USB-C connector. DISABLE USB POWER = YES kept it off for that case. Now use one source at a time: XT60
  alone, or USB-C alone. To flash or watch the charger from a computer, power it from that USB-C cable only.
- **A choice of colour theme** (CALM, AMBER, HIGH CONTRAST).
- **The diagnostics pages** on the screen (power, port readings, every ADC channel, the limiter). The same readings are in the USB
  telemetry: the install page's Advanced view and `tools/fwmon.py`.
- **Other input limits**: an input current limit, another floor for a weak supply, stopping instead of limiting, another order of
  the ports.
- **The issue #3 check without reflashing** (DISABLE USB POWER = YES); see [OpenWS3 issue #3](#openws3-issue-3-boot-loop-on-usb-c-pd-65-w-and-above).

## Building

Only Docker Desktop is needed. Nothing else gets installed on Windows: the SDCC 4.6.0 compiler (verified by SHA-256), make, gcc
and Python live in the `whoopstor-fw-build:sdcc-4.6.0` image (the `Dockerfile`).

```powershell
.\build.ps1              # firmware, install page, tests on the PC and on the 8051 simulator, screen pictures
.\build.ps1 -Clean       # the same, with a clean build/ folder
.\build.ps1 -PdVariant   # plus the experimental variant for USB-C PD 65 W+ in build-pd/ (see the issue #3 section)
.\build.ps1 -ColorTest   # plus the colour-test firmware in build-colortest/ (it does not charge)
.\build.ps1 -FontTest    # plus the font-test firmware in build-fonttest/ (it does not charge)
```

From Git Bash, Linux or macOS: `./build.sh`, `./build.sh --pd`, `./build.sh --colortest`, `./build.sh --fonttest`.

The first run builds the image and downloads SDCC, which takes a few minutes. The output:

- `build/fw.bin`: the firmware;
- `build/openws3.html`: the install page, with this firmware already embedded;
- `docs/screens_custom/*.png`: the screens of this build (drawn by the same code that runs in the charger);
- `docs/guide.html`: the guide with these pictures (see [Screens and buttons](#screens-and-buttons));
- `build-pd/`: the same for the experimental variant (only with `-PdVariant`);
- `build-colortest/`: the colour-test firmware (only with `-ColorTest`, see [Colour-test firmware](#colour-test-firmware));
- `build-fonttest/`: the font-test firmware (only with `-FontTest`, see [Font-test firmware](#font-test-firmware)).

The build fails if any test fails. It also fails if the firmware does not fit below the settings area (address 0xF400) or if
less than 129 bytes are left for the stack (`tools/imgcheck.py`).

**Charge checks on the 8051 simulator** (`make simtest`, part of `build.ps1`, about a minute). The PC tests are built with gcc and
cannot see what SDCC turned the code into for the 8051. And SDCC 4.6.0 has already miscompiled this firmware twice (`buzz_busy`,
the digits on the screen on 2026-12-17). So the same scenarios (`test/sim_chg.c`) are built twice:

- for the PC with plain gcc;
- for the 8051 from the same object files that go into the firmware (`build/chg.rel`, `limits.rel`, `health.rel` and others),
  run in the `s51` simulator (ucsim from the SDCC distribution, already in the build image).

The scenarios: a LiHV charge to 4.35 V with the "all done" melody, 3.85 V storage with discharge and the "feeder", the input
limits in every mode, faults (current, voltage, a pack below 2.5 V, a rail pause, a stop and a new start), the time limits, the
internal-resistance measurement at storage (packs measured in turn, one over the bound, one pulled during its pulse, one put in
while a pulse runs, then a new target), the double beep and the melody once per pack per target (`again`: finished packs through
stops and new starts, a top-up after one, a port disabled and enabled, a pack put back, a new target; the PC build checks the
counts of beeps and melodies), plus a sweep of the pure functions. The packs are an integer model of a few mAh, so that a charge takes seconds rather than an hour.
Every 500 passes a checksum is printed over everything the charge logic, the limits and the "all done" moment produced. The build
fails if the 8051 diverges from the PC in even one pass; the report names the scenario and the pass number. The build also fails
if the scenarios stop reaching some state, fault reason or limit mode.

Verified by planting a bug: an overflow of a 16-bit `int` in the voltage filter slipped through all 62,600 checks on the PC, while
the simulator caught it in all five charge scenarios by pass 500. What the simulator does not check: the hardware (ADC, PWM, USB,
display) and `app.c`, which drives it; against a bug there, only the pattern in `tools/imgcheck.py` and testing on the charger
protect. Size: 48,787 bytes, the code ends at 0xBE93, 13,677 bytes are left before the settings area (2026-12-17, with the
internal-resistance measurement; 44,927 bytes after the menu, the diagnostics pages and the other themes were removed, 54,390
bytes before). Upstream OpenWS3 was 49,970 bytes.

The build number (`build/version_build.h`) is shown on the boot splash (`BUILD FA837FEE`), on the install page and in the USB
telemetry. If the git tree is clean, it is the first 8 characters of the commit. If there are uncommitted changes, it is the
first 8 characters of a SHA-256 over the names and contents of `src/*` and the `Makefile`: the same sources give the same
number, and editing the documentation does not change it. The number does not match the hash of `build/fw.bin` (which the
rescue page checks).

## Installing

1. Open <https://vladimirgamalyan.github.io/openws3-kefteme/> (or your own `build/openws3.html`) in **Chrome or Edge** on a computer: the
   page works through WebHID, without a server or drivers. Firefox will not do, nor Chrome on Android. The page is built from
   this repository's `main` by `.github/workflows/pages.yml` after the tests pass; its build number is the commit, as on the
   splash.
2. **If the charger still runs the VIFLY stock firmware:** remove all packs. Hold the **left** button (B1) and, without
   releasing it, connect USB-C to the computer. This is the chip's ISP loader; the screen usually stays dark. Then follow the
   prompts on the page.
3. **If the charger already runs OpenWS3 or this build:** connect USB-C, press Connect, then the firmware install button. The
   charger restarts into the loader by itself. If it does not respond, enter the loader with the left button as in step 2.
4. After installing, check the screen header: 4.35 V or 3.85 V on the right, a current of 0.3 to 0.6 A on the left.

Do not flash anything while charging, and do not connect packs while flashing is in progress.

### From a command line (`tools/winflash`)

The same can be done without a browser, through [node-hid](https://github.com/node-hid/node-hid) (Windows, also macOS and
Linux). The loader sequence is `Programmer.flashPlain` of `rescue/site/stc-core.js`, the code of the rescue page and its app, so it
writes the image exactly as they do. It writes only a plain OpenWS3 image, never sends the option bytes (loader command 0x04) and
has no path for the manufacturer's firmware.

```powershell
cd tools\winflash
npm install                              # node-hid, once (it ships prebuilt binaries)
node flash.js status                     # the running firmware's telemetry: build, charging, watchdog count, lockout
node flash.js flash ..\..\build\fw.bin   # check the image, restart the unit into its loader, write, wait for the firmware
node flash.js wdt-test                   # one watchdog test (checklist item 15): developer mode, command 12, the telemetry after
```

- `flash` refuses while the unit charges, unless `--stop` is given (it sends STOP first), and in developer mode. It checks the
  image first: an OpenWS3 image (LJMP at 0) that ends below the settings at 0xF400. A unit already in its loader (the left button
  held while plugging in) is written straight away. It works from the watchdog lockout too.
- `info` only shakes hands with a unit already in its loader and prints the chip and loader version.
- `wdt-test` stops the charge, enters developer mode and sends the test. Three in a row lock the unit out (Watchdog loop lockout).

## Screens and buttons

**There are no port settings** (removed on 2026-12-16 by the owner's choice: all the packs are the same). All ports charge at the
common current shown in the header (B1, or USB command 3). A previously saved per-port current or `OFF` has no effect. USB
command 10 is rejected, and the install page no longer shows this item. Switching a port off was removed for another reason too:
at 3.80/3.85 V storage, a full pack in a switched-off port stopped all the other ports in `WAIT` forever. A pack about 0.45 V
above the common rail feeds the rail through the port switch, even a switched-off one, so its neighbours cannot be charged while
it is there, and a switched-off port did not discharge it. To keep a port out of charging, do not put a pack in it.

**Charging is always on** (since 2026-12-17 by the owner's choice: fewer actions). There are no start and stop buttons. How it
works (`app.c`, `volt_pass`):

- **It starts by itself.** Charging starts after the rail self-test, and again when the supply stopped it: 3 s after the input,
  VCC or rail are back to normal. (OpenWS3's BELOW MIN = STOP RUN stop, `V LIMIT`, after which it tried again in a minute, no
  longer happens: BELOW MIN is fixed at LIMIT.)
- **The current** (B1, USB command 3) takes effect at once: the charging ports switch to it without a
  restart.
- **The voltage** (B2, USB command 4) is shown in the header at once, and the ports get it 2 s after the last
  selection. Then charging stops (the ports go dark one by one, as on a stop before) and immediately starts again: the mAh
  counters start from zero. A second press within 2 s cancels the change without a restart. The restart is needed because a port
  charging towards 4.35 V would take the pack for an overvoltage at a 3.85 V target.
- **Stopping** is possible only by removing the pack (for one port) or disconnecting the power. USB command 1 (STOP) stops
  charging until command 2 (START) or a button press.
- **USB commands** 6 (reboot into the loader) and 7 (developer mode) used to be rejected while charging; now they stop it first.
  Otherwise the install page could not restart the charger into the loader. After developer mode, charging starts by itself.
- **No menu** (since 2026-12-17): both buttons together do nothing; see [No settings menu](#no-settings-menu-fixed-settings).
- **A condition screen** (`INPUT LOW`, `VCC LOW`, `RAIL OUT OF RANGE`, `RAIL TEST`) replaces the main screen while it lasts and
  goes away by itself when the supply or the rail is back; the buttons do nothing meanwhile. A fatal one (`VCC HIGH`,
  `RAIL OVERVOLTAGE`, `NO RAIL`, `RAIL TEST FAIL`) says `POWER CYCLE`: only switching the power off clears it. Until 2026-12-17
  both buttons opened the menu from such a screen (to set DISABLE USB POWER); `INPUT LOW` no longer says `USB POWER OFF, USE XT60`.
- **The header** is dark red while at least one port holds a pack.
- **Silent top-up.** A finished pack that has sagged below the window is topped up silently: the double beep sounds once per
  pack per target (see ["All done" melody](#all-done-melody)). The "all done" melody plays again only after a new pack has done
  some work (charged or discharged), or after a new target, not after a top-up or a stop and a new start.
- **What is gone:** viewing a pack's voltage without charging it. The port starts charging or discharging an inserted pack at
  once.

The guide with pictures of all screens: `docs/guide.html`. It is a single page with the pictures embedded, and it opens in any
browser, including on a phone. Its text is in `docs/guide.src.html`. The page is rebuilt by `make screens-custom`
(`tools/make_guide.py`) together with the screen pictures on every `build.ps1` run. The last section of the page lists what is no
longer visible since the labels under the voltage stopped alternating.

| Button | Action |
|---|---|
| B1, short | current 0.3 → 0.4 → 0.5 → 0.6 → 0.3 A, at once, also while charging |
| B1, hold | opens the edit mode of the "ready in N hours" timer: the header shows the hours on white (`8:00`), a help panel replaces the tiles; B2 short +1 h, B1 short −1 h (3–24); B2 hold applies (SET), B1 hold turns the timer off at once; 5 s with no press closes it, nothing changes (see [Timer](#timer-ready-in-n-hours)) |
| B2, short | 4.35 V ↔ 3.85 V storage; the ports switch to the new target 2 s after the last press, starting over; switches the timer off |
| B2, hold (0.5 s) | sound on/off (in the timer's edit mode: applies the timer); the header shows `SND OFF` / `SND ON` for 1.5 s, and switching it on answers with a beep (saved) |
| B1 + B2 | nothing (until 2026-12-17: the settings menu) |

The coloured port-number badge is gone from the port tiles: which port it is can be seen from its place on the screen (top row
1-2-3, bottom row 4-5-6, as before). The freed space went to the text. The voltage sits in the middle of the tile, and the line
under it holds 8 normal-size characters, without small unit letters.

The status square to the right of the voltage (OpenWS3's 6×6 dot, whose colour meant the port state) is gone as well; it was
removed on 2026-12-15. On a coloured tile it was drawn in the text colour and only repeated the tile colour. On a grey tile it was
barely visible. An error is now shown by an amber tile with the reason in the line below, without blinking.

The numbers in the header (current, input, target) are in a bold 8×12 font from Terminus Font Bold 18, centred in their field;
the owner chose it on 2026-12-17 from pictures of five candidates (variant V): the old 5×7 font stretched vertically looked
narrow. The labels in the header (`SND OFF`, `VIN!`) stayed in the 5×7 font. Only the digits that changed are
redrawn, and when a number gets narrower, the extra columns at the edges are cleared; the build checks that such a redraw gives
the same picture as drawing from scratch (`tools/render_screens.c`, `header_steps`).

The voltage is written in large 9×14 digits without the letter `V` (`4.34`): the owner chose this font on the real screen on
2026-12-14, variant V5 of the font-test firmware (see [Font-test firmware](#font-test-firmware)). The digits come from Terminus
Font Bold 22 (© Dimitar Toshkov Zhekov, SIL Open Font License 1.1, licence text in `LICENSE-terminus-font`). The line under the
voltage kept the old 5×7 font (variant L1).

#### The pack's own voltage on the tile

While current flows through a pack, the port reads its voltage off by the drop across the pack's resistance and the path to it
(the lead, the plug, the contacts): above the pack's own voltage while it charges, below it while it discharges. Under the 18 ohm
storage discharge load (about 0.2 A) a pack with 0.15 ohm in all reads ~30 mV low, so two packs bleeding to 3.85 V showed `3.82` on
blue tiles and looked as if they had gone past the target (2026-12-17). Since then the tile shows the pack's own voltage while a
load is on (the owner's decision, 2026-12-17; `chg_out_t.vshow`, worked out in `chg.c`):

- **discharging (`BLEED`)**: the reading plus the drop. The bleed already measures that drop once the load has been on for 36 ms
  (the reading before the load against the reading under it) and ends when the reading plus the drop is down to the target; the
  tile shows the same sum, and in those first 36 ms the reading taken just before the load went on. So the number comes down
  towards the target and ends at it;
- **charging (`CHARGE`, the 0.1 A pre-charge and top-ups too)**: the reading less current × R. R is seen at the start of each
  charge: the reading with the output off just before (the test or the pause before charging) against the readings once a steady
  current flows, averaged over 0.3 s on each step of the soft start, the last one at the end of it (a few seconds in): R = the
  rise over the current. A new working current (the setting changed, the pre-charge over) sees it again from the pack's own
  voltage as it is then. The correction follows the current of the moment, so it fades away as the current tapers at the end of
  the charge, and it follows a current that the input limits hold lower. The tile never shows less than the resting reading the
  charge started from, nor more than the reading itself, and R stops at 999 mOhm. Until R is seen (the first seconds of the soft
  start) the tile shows the reading;
- everything else (the test, the pause, done, waiting, an error): the reading, as there is no load. A done pack shows `OK` anyway,
  the resistance pulse at storage included.

It is the display only: when a charge or a bleed ends, the protections and the counters do not use it. The USB telemetry and the
install page keep the raw readings ([USB.md](USB.md)). In the bench test (`test/test_chg.c`, `t_show_*`) the tile stays within
2 mV of the model pack's own voltage while it bleeds and within 5 mV while it charges (0.05–0.3 ohm, 0.3 and 0.5 A, held by the
limits, the taper, a top-up), against a reading 15–150 mV off. Below about 3.2 V (the pre-charge) the pack's own voltage climbs
fast and a part of that is taken for resistance: the tile reads up to ~10 mV low there for a while.

**A finished port shows `OK`** (big letters from the same font, the owner's choice on 2026-12-17) instead of the voltage. After a
charge, and more so after a storage discharge, a pack settles for minutes: a bleed ends when the reading under the load plus the
drop measured as the load came on (the pack's own resistance) is down to the target, and the slow part of the sag comes back
later, so six packs "done" at 3.85 V read 3.85 to 3.89 V a while on. The charger leaves a finished pack alone between the target −0.03 V and +0.05 V (`HOLD_LO`, `HOLD_HI` in `chg.c`):
below, it tops it up; above, it bleeds it again. So any number on a green tile is a pack in order, and `OK` says just that. The
counter under it stays. `tools/render_screens.c` (`cell_steps`) checks that the voltage, `OK` and the dash drawn over each other
leave the same screen as drawn afresh.

Under a port's voltage there is a single label, and it does not alternate (until 2026-12-15 the labels changed every second,
which looked like blinking):

- charging, storage discharge and the pauses between discharges, done: the mAh counter from the very start: `+412 MAH` (how much
  went in) or `-35 MAH` (how much was drained), at the start `+0 MAH` while charging and `-0 MAH` while discharging; a finished
  pack that needed nothing shows `0 MAH`. What the port is doing is shown by the tile colour, so the words `BLEED` and `DONE` are
  not in the line (the owner's choice, 2026-12-17);
- the `TEST` check, the `REST` pause after a charge, the `WAIT` wait: the counter if it is already non-zero, otherwise the name;
- the port is waiting for room under the common current limit: `LIMIT`;
- a protection has tripped: the reason (`LOW VOLT`, `TIMEOUT` and others);
- a finished pack at 3.85 V storage whose resistance has been measured: the resistance instead of the counter, `48 MOHM` (see
  [Internal resistance](#internal-resistance)); at 4.35 V the counter, as above;
- an empty port: a dim dash `-.--` instead of the voltage, and an empty line;
- a pack is in the port but charging is not running: the mAh of its previous run, if there was one (in white), otherwise an empty
  line.

Until 2026-12-16 an empty port and a port not charging showed `0.00` and the set current `>0.6A`. The current is now the same for
all ports and is shown in the header, so that label only repeated the header.

There are no other labels under the voltage (2026-12-17, the owner's choice), apart from the resistance at storage added the same
day. Before that, holding the left button showed, in
turn on all ports, the current (`0.60A`) and the wear estimate: the verdict `OK` / `REPLACE`, `CAP 96%`, `85 MOHM`. The owner
judges a pack by how much it takes from the same starting point: from 3.85 V storage to 4.35 V a new 450 mAh pack takes
about 260–270 mAh, and below ~215 (80 %) it is time to think about replacing it (the guide, section 6). The estimate itself and
the NOMINAL MAH menu item were removed from the firmware the same day (a copy of the code:
`notes/removed/2026-12-17-wear-estimate/`, outside git); `health.c` keeps only the "all done" moment for the melody.

Pictures: `docs/screens_custom/custom_done.png` is the screen after charging; `custom_stopped.png` shows the ports stopped (after
a STOP command over USB); `custom_sound_off.png` shows the sound switched off by holding the right button;
`custom_states.png` shows TEST, WAIT, BLEED and the counters while charging to storage; `custom_main_idle.png`,
`custom_main_charging.png`, `custom_main_storage.png`; the error states are in `custom_faults.png`; the tile colours are in
`custom_cells_classic.png`; `custom_storage_ir.png` shows storage with the measured packs' resistance (`48 MOHM`, `152 MOHM`) next
to a finished pack not measured yet (its counter).

## Internal resistance

Since 2026-12-17 (the owner's decision) the charger measures each pack's internal resistance once, by itself, at storage. Nothing
needs to be pressed, nothing sounds, and the tile stays green with its `OK` all along.

**When.** A port that has been `DONE` (green) at the **3.85 V storage** target for **1 minute** on end (the owner's choice: the result soon; the pulse compares the voltage just before it with the
voltage during it, so what is left of the pack's slow settling after its bleed or top-up hardly matters). Leaving `DONE` (a
top-up, a discharge, a fault) starts the minute again. Only one port measures at a time; if several are due, they go one after
another, 2 s apart. None measures while another port charges, and a pack put in while one measures waits in its `TEST` until the
pulse is over (the pulse raises the common rail, which is every charging port's voltage limit). At 4.35 V nothing is measured; the
timer's storage phase counts as storage. Each pack is measured once: the result stays with it until it is taken out (a new
target does not clear it; it is only not shown at 4.35 V). If a measurement fails, the port tries again after 10 minutes of
`DONE` (not every minute: a pack too high for the bound would raise the rail every minute), and the line keeps the counter
meanwhile. To measure a pack again (one put in warm, say), take it out and put it back.

**How** (`chg.c`, `st_meas`). The port rests with the output off for 1 s, and its voltage over the last 0.3 s is the rest voltage
V0. Meanwhile the common rail is raised from the storage level (15 mV above 3.85 V, too little to push 0.5 A) to the 4.35 V charge
level. Then the port charges at a fixed **0.5 A** whatever the current setting, so that the results compare over time, through
the normal charge path: a quick soft start, the current regulator, the input limits and the over-current fault. Once the current
has stayed within 10 % of 0.5 A for 1 s, the voltage above V0 and the current are averaged over 0.3 s: R = ΔV / I, in mΩ
(one ADC count of voltage over one of current is 75 mΩ; the averages make it finer). Then the rail is let down while the port still
draws, and the output goes off. The whole pulse takes about 3 s and puts about 0.4 mAh in, which the counter does not include. The
pulse ends without a result and without a fault if the pack rises 0.25 V above the target (a pack of about 0.5 Ω or more, or one
pulled out during the pulse), if the current is not steady within 10 s (a weak supply holding the port at the input floor), or on
any stop. The 4.40 V cutoff and the over-current fault stay in force. For a minute after the pulse a pack that reads a little
above its `DONE` window is not discharged for it: it is still settling.

**What the number includes.** Not only the cell: its lead and BT2.0 plug, the port's contacts and the board's traces and sense
resistor up to where the voltage is read. So the same pack reads a little differently in different ports, and a worn or dirty
plug adds to it. `999 MOHM` means 999 or more.

**How to read it.** There is no threshold yet: it is to be set from the owner's own packs. Compare packs of the same model on this
charger, preferably in the same port, and one pack with itself over weeks. The resistance depends strongly on temperature and on
rest: a cold pack, or one straight off the drone (warm, then cooling, and far from rest), reads differently from one that has sat
at storage. By the time a pack turns green it has had its bleed or top-up and its rest, which usually also lets it cool; a pack
put in still warm from flying is better taken out and put back later to measure it again. Together with the counter from storage to
full (`+… MAH` of a charge from 3.85 to 4.35 V) it tells the two kinds of wear apart: fewer mAh with a normal resistance is lost
capacity; a rising resistance with the mAh still there is lost power (the pack sags under the motors' load before it runs empty).

**Tests.** `test/test_chg.c` (`t_ir_*`): packs of 30, 80, 150 and 300 mΩ in the first and last port measured within a few per cent
(the model cell's series resistance; the pulse lasts 3.1 s and stays well below the bound), with no fault, no event, no
change of the count and no bleed; nothing at 4.35 V or when not allowed; the minute starts again after a top-up; one
measurement per pack, cleared on removal (also while stopped) and kept across a change of target; a pulse held by the input
limits given up after 10 s and tried again 10 minutes later; a 0.6 Ω pack over the bound (no result, no fault); a rail pause
during a pulse; the settle after it; three packs measured one after another, none while a port charges, a pack put in during a
pulse waiting in its test. `test/test_health.c` (`t_ir_quiet`): the pulses never bring back the "all done" melody. The 8051
simulator runs the same code in a scenario of its own (`scen_ir`).

### Port tile colour

The whole port tile is coloured by what the port is doing, so that it can be seen from across the room, as in VIFLY's stock UI
V1.20:

| Background | When | Text |
|---|---|---|
| **red** `0xF808` | charging is in progress: the charge itself (including the 0.1 A precharge), the `TEST` check, the `REST` pause, the `WAIT` wait | white |
| **blue** `0x041F` | storage discharge is in progress: `BLEED` and the `REST`/`TEST` pauses between discharges (since 2026-12-16) | white |
| **green** `0x07E8` | `DONE`: the pack is at the target voltage (4.35 V or 3.85 V storage); a big `OK` in place of the voltage | black |
| **amber** `0xFDE0` | the port was stopped by a protection: `OVER CUR`, `OVERVOLT`, `LOW VOLT`, `TIMEOUT`, `PRE TIME`, `BLD TIME` | black |
| dark grey `0x2104` | the port is empty, charging is not running, or `LIMIT` (the input limit holds the port at zero current) | normal colours |

The colours were picked on 2026-12-14 on the real screen with the test firmware (see
[Colour-test firmware](#colour-test-firmware)): GREEN 20, RED 18, AMBER 12, gamma G0 (the previous `0x0400`, `0xA800` and
`0xFD20` were dimmer than the stock ones). White text on this green is unreadable and black on red reads poorly, so the text on
green is black, like "OK!" in the stock V1.20.

The header is still red while charging. The right box of the header (the target voltage) is always coloured by the mode: **red**
for a full 4.35 V charge, **blue** `0x041F` with white text for 3.85 V storage, so the mode can be seen from afar even without
charging. Blue rather than green was chosen on 2026-12-16: green is the colour of a finished pack, and blue is the same as that of
a discharging one. The blue has not yet been tuned on the real screen. Discharge runs in cycles (`BLEED`, a `REST` pause of about
1 s, a check), so the tile remembers that the port's last job was a discharge and stays blue during the pauses rather than
flashing red. OpenWS3's other themes (CALM, AMBER, HIGH CONTRAST) were removed with the menu on 2026-12-17: this palette is
the only one (`src/theme.c`).

The tests check that the five backgrounds differ, and that the text on each differs from its background in brightness by at
least 100 out of 255.

When charging is stopped (a STOP command over USB), all ports are grey, but each pack's mAh stay on the
screen until the next start or until the pack is removed: a removed pack takes its counter with it, and a pack inserted in its
place does not get it (the `gone` mask in `app.c`). While charging, a removed pack also clears its results.

## Protections in this build

All of them act on a single port: that port is switched off, and the others keep charging. (The protections of the whole unit: the
fatal conditions of the full-screen messages, the [watchdog](#watchdog) and its [loop lockout](#watchdog-loop-lockout).) The port tile turns amber, the line
shows the reason, the usual error signal sounds, and the "all done" melody will not play while that pack is in the port. Like
other errors, the state holds until the pack is removed. A new pack or a voltage change restarts all the counts.

| On the port | What happened |
|---|---|
| `LOW VOLT` | the pack at rest is below 2.5 V: deeply discharged, it is not charged at all, not a single milliamp |
| `PRE TIME` | a pack between 2.5 and 3.0 V did not reach 3.0 V within 30 minutes of precharge at 0.1 A: most likely an internal short |
| `TIMEOUT` | 3 hours of charging this pack, and it is still not full |
| `BLD TIME` | 5 hours of discharge to the storage voltage (BLEED), and the pack has still not come down |
| `OVER CUR` | as in OpenWS3: the current is more than twice the set current (OpenWS3 showed `ERR`) |
| `OVERVOLT` | as in OpenWS3: overvoltage on the pack (OpenWS3 showed `ERR`) |

**Below 2.5 V.** The decision is made from the rest voltage during the port check, with the output off. To avoid mistakes, the
reading must stay below 2.5 V for 2 seconds without falling. Below 1.0 V the port is still considered **empty**, as in OpenWS3:
the charger does not see a pack deader than 1 V at all, and the port simply stays empty. A port that has just been freed still
holds some voltage, but it falls quickly towards zero, so `LOW VOLT` does not appear on it: such a port falls faster than 55 mV in
2 s, and the tests check this. If `LOW VOLT` does light up on an empty port, it is safe: the output is off. Remove and reinsert
the pack.

**From 2.5 to 3.0 V: precharge.** The port first charges at 0.1 A (the screen does not show the current; the mAh count grows slowly)
until the pack shows 3.0 V, and then switches to the set current. This is easier on a deeply discharged cell than 0.6 A straight
away. If 3.0 V is not reached within 30 minutes, the port shows `PRE TIME`. For a 450 mAh pack the 2.5–3.0 V range is a few mAh,
that is, minutes at 0.1 A. The mAh counter includes the precharge.

**3 hours of charging.** Real time is counted (from the tick counter; the `hal_ms` overflow does not affect it), and only while
the port is charging. Top-ups of the same pack are included. Time during which the input limit holds the port at zero current is
not counted; time with current is. The margin:

- 450 mAh at 0.3 A: 450 / 300 = 1.5 h of constant current plus 10–20 min of topping off, about 1.8 h from an empty pack in total;
- at 0.6 A about 1 h;
- the 3 h limit leaves more than an hour of margin even at 0.3 A;
- packs larger than ~800 mAh will not fit into 3 hours at 0.3 A (1000 / 300 = 3.3 h); use 0.5–0.6 A for them;
- if a weak supply sags to the 4.90 V input floor and the ports get less current, charging also takes longer.

**5 hours of storage discharge.** Discharge goes through 18 Ω, about 0.22 A. A 450 mAh pack gives about 60 % of its capacity from
4.35 to 3.85 V, about 270 mAh, which takes about 1.2 h. Five hours means the discharge is not working.

**Rail on an emergency shutdown.** The common rail that feeds all ports is controlled by PWM on P3.3 "in reverse": the higher the
duty cycle, the lower the voltage. In OpenWS3 the "switch everything off" function set the duty cycle to 0, that is, the
**highest** rail. It is called by faults (VCC and rail overvoltage, the rail not coming up, a failed self-test), by the switch to
the loader and at power-up before booting. The ports are disconnected at that point, so this is a second line of defence, but it
pointed the wrong way. Now it sets the full duty cycle (400 of 400), that is, the lowest rail. This was found in WS3 Unlocked:
according to their model, 3.25 V instead of 4.85 V. The boot after that raises the rail as before: the regulator starts from a
duty cycle of 100. On the hardware the inversion is confirmed by the board description and the rail self-test, but the emergency
case itself has not been tested on the hardware, neither in WS3 Unlocked nor here (see the checklist, item 11).

### Watchdog

Since 2026-12-27 the chip's hardware watchdog runs (OpenWS3 had none; the way follows WS3 Unlocked). If the firmware stops
running its main loop for 2.52 s, the chip resets itself. Before, a hang left every port PWM at its last duty with nothing
regulating it.

- **What it is.** `WDT_CONTR` (SFR 0xC1, STC8H manual 6.3.1) is written `0x37`: EN_WDT, CLR_WDT and the longest prescaler,
  WDT_PS = 7. The overflow time is 12 × 32768 × 2^(WDT_PS+1) / SYSclk = 2.52 s at 40 MHz. Once on, software cannot switch it off.
- **Where.** It starts first thing in `hal_init`, and is cleared once per control pass, at one place in `app_pass` (after `pace`).
  During the boot it is also cleared in `app_boot` between its steps, each well under 1 s: the rail coming up (~0.4 s), each
  of the two LCD starts (~0.35 s), the 1 s pause on the splash. The PD variant's input settle loop (up to 3 s) and the loops of
  the colour-test and font-test firmware clear it too. It is never cleared from an interrupt: the 0.5 ms tick and the USB
  interrupt keep running when the main loop hangs, so they must not feed it.
- **Margin.** A control pass is 4.5 ms. The longest pass that is legitimate takes well under 1 s: the rail self-test
  (~0.5 s, once after power-up), the staggered stop (0.23 s), a settings write (an erase and a few bytes, ~10 ms), a full repaint
  after a supply glitch, the 75 ms before the jump to the loader. Developer mode and the USB commands do not block: one command a
  pass, and the host cannot hold the unit in a loop.
- **After a watchdog reset** the chip starts in the STC ISP monitor (manual 6.3.1). The monitor waits for a USB download, left
  button or not, when the reset-flag bit `RSTFLAG.SWRSTF` (XFR 0xFE99, manual 6.3.4) is 1, and the loader's own jump to this
  firmware sets that bit. The first build with the watchdog (F58221EB) did not clear it: on the unit, the watchdog test reset the
  chip and left it sitting in the loader (2026-12-27). `hal_init` now clears every reset flag before it starts the watchdog, so
  the monitor goes on to this firmware when the left button is not held. The jump to the loader (USB command 6) is a software
  reset, which sets SWRSTF again: the page still restarts the unit into the loader without the button. `WDT RST` is shown when
  either `WDT_CONTR`'s WDT_FLAG or `RSTFLAG`'s WDTRSTF was set at boot. The boot is the one of a power-up: the rail at its minimum, every output
  off, the splash, the self-test, and charging starts again by itself. The header's middle field says `WDT RST` in place of the
  input voltage until the first key; that key only takes the note away. USB telemetry page 1 byte 8 bit 7 says the same for as
  long as the firmware runs (USB.md). Like after a power-up, every pack in a port gets its double beep again and the melody plays
  once more, since the charger forgets which packs have had them (`chg_boot`): that too says something happened.
- **The loader.** The manual (6.3) says a software reset, the one the jump to the loader uses (USB command 6, `IAP_CONTR =
  0x60`), sets every register but the clock ones to its initial value, and `WDT_CONTR`'s has EN_WDT = 0: the loader runs without
  the watchdog. Its "only a power cycle switches it off" applies to the watchdog started by the chip's options at power-up, which
  this firmware never sets (it never sends the option bytes). If a software reset did keep it, a flash through the page would be
  cut off 2.5 s into it: the cold path (hold the LEFT button while plugging in USB-C) never runs this firmware, so the watchdog is
  never on there, and it always works.
- **Test it** (checklist, item 15): the install page's Advanced view, developer mode, the **Watchdog test** button. It sends USB
  command 12 with the key `W`, `D`, `T` in bytes 1, 3 and 4, accepted only in developer mode: every output goes off, the screen
  says `WDT TEST`, and the main loop stops on purpose, with the interrupts still running. About 2.5 s later the unit must restart
  (the splash) and show `WDT RST`. The test counts as any watchdog reset: three tests in a row lock the charger out (below).

### Watchdog loop lockout

Since 2026-12-27 (the owner's decision). A watchdog reset alone does not stop the charger: it boots as at power-up and charges again.
But a fault that the firmware runs into again after every boot would reset it over and over, and each boot forgets everything the
charger knew: every limit of the protections above lives in RAM and starts again. The 3 h charge, 30 min pre-charge and 5 h bleed
limits would never trip, so a pack with an internal short could be charged at up to 0.6 A for good; automatic storage (24 h) would
never come; with resets a few seconds apart no pack would ever reach `DONE` (its tail takes 36 s). So the watchdog resets in a row
are counted, and the **3rd locks the charger out**.

- **The count** (`src/wdl.c`, pure, host-tested and run on the simulator; `hal.c` keeps it). 4 bytes of XRAM at 0x1C00: a magic
  byte, the count, its complement and the magic's complement. The C startup clears only the linker's XSEG (0x0000-0x0985 now)
  and never touches an absolute address above it; `tools/imgcheck.py` fails the build if XSEG ever grows into it. A watchdog reset
  is a hot reset (STC8H manual 6.3.1), so the chip stays powered and the RAM keeps the bytes. After a power-up they are random, and
  the guard bytes catch that. At each boot, before anything else runs, `app_boot` reads them: if the last reset was the watchdog's
  (the flag behind `WDT RST`), the count goes up by 1 (from 0 if the bytes are not valid); after **any other reset** (a power-up,
  the brown-out reset, the jump to the loader for a flash and the loader's jump back) it is 0. Then the bytes are written back.
- **It decays.** After **6 h** of running since the last boot, the count goes back to 0. That is longer than the longest limit (5 h
  of bleeding), so resets an hour apart still add up to a lockout, while a reset once a week never does.
- **The lockout.** On the 3rd watchdog reset in a row the boot stops right after the power enable: no rail brought up, no splash, no
  self-test, no charge logic at all. Every port stays off, the bleed off, P5.2 low, the rail at its lowest (the state `hal_init`
  leaves), the input bypass off. The LCD is started and shows `WDT LOOP` in red, `3 RESETS IN A ROW`, a big `LOCKED` and `UNPLUG
  POWER TO RESTART`; the error signal sounds once. The main loop then runs as in any fatal condition: it clears the watchdog
  each pass, keeps the outputs off, ignores the keys, and serves USB. The telemetry says phase 0x80 with page 1 byte 8 bit 4 set,
  page 2 byte 62 has the count (USB.md), and the install page says `WATCHDOG LOOP`. Command 6 still restarts the unit into the
  loader, so a fixed firmware can be installed from the page without a button. **Only a power cycle or a flash ends it**; the
  count does not decay while locked out. If the lockout itself hung, the watchdog would reset it and it would lock out again: it
  never reaches the charger.
- **The address** 0x1C00: between the reset and this firmware the chip runs STC's ISP monitor (manual 6.3.1). Its use of the XRAM is
  not documented. It writes the top 17 bytes of the internal RAM (manual 8.3); STC's debug monitor takes the top 768 bytes of the
  XRAM (0x1D00-0x1FFF, manual appendix A); a loader's own variables would sit from 0x0000 up. 0x1C00 is clear of all three. Whether
  the monitor leaves it alone is proven only on the unit, by the test below (checklist, item 15). If three tests in a row do not
  lock out, the monitor clears it, and the count has to move to the flash.

## Checking the mAh counter against a LiitoKala Lii-M4S

The Lii-M4S charges only to 4.20 V, while this firmware charges to 4.35 or 3.85 V. So the comparison uses the same part of the
charge, via the storage voltage. Do all steps on the same pack, at a similar current on both devices (for example, about 0.5 A),
with 30 minutes of rest between steps:

1. Lii-M4S: discharge the pack to its cutoff. Then charge it to 4.20 V and write down the mAh: this is **L_full**.
2. Lii-M4S: discharge it to the cutoff again.
3. WhoopStor: charge it to **3.85 V (storage)** and write down `+… MAH`: this is **W**.
4. Lii-M4S: top this pack up to 4.20 V and write down the mAh: this is **L_rest**.
5. Compare **W** with **L_full − L_rest**. Repeat 2–3 times.

A difference within ~5 % is normal: each device has its own error, and in a difference they add up. If the WhoopStor consistently
shows 5–10 % or more above or below, its current sensor is off. Then the real charge current is off by the same amount. The
firmware does not apply such a correction by itself: report the figures, and we will decide whether a calibration is needed.

A rough check in a single charge: on the WhoopStor, charge to 4.35 V a pack that the Lii-M4S discharged to its cutoff. The counter
should show 10–15 % more than L_full, because the 4.20–4.35 V range of a LiHV pack holds about that much.

## Timer: "ready in N hours"

Added on 2026-12-17 at the owner's request: overnight the packs wait at storage voltage and are full by the morning. The logic is
in `src/tmr.c` (pure; the caller supplies the time), the voltages and sounds in `app.c` (`timer_pass`, `charge_pass`).

- The charger has no real-time clock, so the timer is set as "in N hours". Time is counted by `hal_ms()` from the moment it is
  set and is lost when the power is disconnected.
- Hold B1: the edit mode opens (`tmr_edit_open`; the owner's design of 2026-12-17, replacing repeated holds; reworked the same day:
  applied by a hold, not by a wait). The middle field shows `TIMER`, the right one the hours being picked, `8:00`, black on
  white (unlike any target or tile colour). The six tiles give way to a help panel, a half for each button: `TAP -1 H` and
  `HOLD OFF` on the left, `TAP +1 H` and `HOLD SET` on the right (`ui.c` `panel_box`, a box per pass; when the mode closes the
  tiles are all drawn again in full, `panel_off`). Charging and the running timer go on meanwhile; only the tiles are hidden.
- In the mode: B2 short adds an hour, B1 short takes one away (`tmr_edit_step`): 3, 4 … 24, and it stops at both ends (no `OFF` in
  the list since 2026-12-18, the owner's choice: a hold of B1 turns the timer off). Each tap beeps as a key and changes only the timer, not the current or the target; both
  buttons together do nothing. The first value is the running timer's hours, or, with the timer off, the hours set last
  (`settings.tmr_last`, saved; 8 the first time), so a hold of B1 and then of B2 starts the usual timer.
- Hold B2 in the mode: the value shown applies (SET, `tmr_edit_apply`). A number sets the timer, that many hours from now; the hours the timer already runs at change nothing (it goes on untouched: hold B1, then B2 is also
  a way to look), but the mode closes all the same.
- Hold B1 in the mode: the timer is off at once (`tmr_edit_off`), whatever is shown; with no timer running the mode just closes.
- Either hold sounds two notes that say how the timer is left (2026-12-18): rising (`PAT_SET`) when a timer runs, also when
  nothing changed; falling (`PAT_TOFF`, the low note longer) when it is off. So a hold of the wrong button is heard at once. The
  header shows `TIMER` (a timer runs) or `TMR OFF` for 1.5 s (`timer_closed` in `app.c`).
- 5 s with no press (`TMR_EDIT_IDLE_MS`): the mode closes with nothing applied, silently (`tmr_edit_pass`, from `timer_pass`). A
  stop (a condition on the screen, an input-limit stop, a stop from the host) and developer mode close it the same way.
- Setting the timer writes `settings.volt = 3.85 V` (storage), whatever was set before, and `settings.tmr_last`. `tmr_lead_ms` before the deadline it
  writes `4.35 V`. The lead: 45 min plus 300 mAh at the selected current, that is, 105 / 90 / 81 / 75 min at
  0.3 / 0.4 / 0.5 / 0.6 A. Both changes are saved to flash, so after a power loss charging continues at the last target, and
  the timer is already off.
- While the timer runs, the double beep of a finished port is silent, and so is the melody at storage. The melody plays only when
  all packs are done in the charge phase and the 4.35 V target is already applied; it also switches the timer off. Otherwise the
  timer switches off at the deadline. Error signals are not muted.
- A voltage chosen by hand (B2, a USB command) switches the timer off: `app.c` remembers the target the
  timer set (`tvolt`) and compares it with `settings.volt`.
- Header: the right field shows the time left (`7:42`; the colon was added to the header font) all the time the timer runs
  (since 2026-12-18, the owner's choice; it alternated with the target before), its colon blinking, 0.5 s on and 0.5 s off, like a
  clock that runs (`ui.tblank`; a blank glyph as narrow as the colon, so nothing else moves). The field colour tells the target: blue for
  storage, red for charge.
- Checks: `test/test_pure.c` (`t_tmr`: the edit mode's steps and ends, the first value from the stored hours or 8, a hold of B2
  applying a number or the running hours (not restarted, but closed and confirmed), a hold of B1 with and without a running
  timer, the 5 s idle close with nothing applied (and not at 4.9 s), a new countdown from the hold, the lead, the phase change,
  the deadline, the ms counter wrapping through 0; `t_cfg`: the stored byte); the simulator runs the same functions on the 8051
  (`sim_chg.c`, a sweep of the edit mode with both holds and the idle close, `tmr_*` and `fmt_hm`); `render_screens` checks the
  header redraw with the timer and its edit mode (`header_steps`) and the help panel opened over the tiles and closed back to them
  (`cell_steps`), and produces `custom_timer_set` (the edit mode at `8:00`),
  `custom_timer_wait`, `custom_timer_charge`.
- Not tested on the hardware: the edit mode and its help panel, the target change by the timer, the silence and the melody at the end.

## Automatic storage

Added on 2026-12-19 at the owner's request: packs forgotten full on the charger should not sit at 4.35 V for days. If the target is
4.35 V and the packs have sat finished for 24 hours with nothing happening, the charger switches the target to 3.85 V storage by
itself, and the normal storage discharge (BLEED) takes them down. The policy is in `src/autost.c` (pure; the caller supplies the
time and the facts), the wiring in `app.c` (`auto_store_pass` and the touches listed below).

- **The clock** (`AUTO_STORE_MS`, 24 h) counts from the **last change**. A change is:
  - power-up or a reset;
  - any button event on the main screen: taps, holds, both buttons, in the timer's edit mode too, and a key that does nothing at
    that moment (a condition on the screen);
  - a USB command from the host (USB.md: stop, start, current, voltage, a setting, developer mode, the loader), carried out or
    refused (someone is at the host); `PING`, an unknown command code and the telemetry (IN reports, not commands) are not changes;
  - the run target becoming 4.35 V by any path (B2, the host, the timer's charge phase);
  - the timer: all the time it runs or its edit mode is open, the clock is held at zero, so it starts at the timer's end, whatever
    ended it (its deadline, the melody at the end of its charge, B1 hold, a voltage picked by hand);
  - developer mode left;
  - a pack put in or taken out: a port going from empty (`IDLE`) to occupied or back (`as_ports`, from the charge logic's port
    states, only while charging runs; a stop shows every port idle, so the ports are compared before and after it). A top-up of a
    finished pack (`DONE` → `TEST`/charge → `DONE`) is not a change, nor is the resistance pulse (it stays `DONE`), nor a pack
    going into a protection.
- **The switch** comes on the first pass on which the clock has reached 24 h and everything below holds:
  - the run target is 4.35 V (applied, charging runs, not stopped by the host or a condition);
  - no timer runs and its edit mode is not open;
  - at least one port is `DONE`, and no port is charging or about to: none in `TEST`, charge, `REST`, `WAIT` or `BLEED` (empty and
    protection-stopped ports do not block).

  If something does not hold at the 24-h mark (a top-up is running, say), the switch waits and comes as soon as it holds. It comes
  once; after it the target is 3.85 V, and it cannot come again before the target is 4.35 V once more, which is a change.
- **What it does:** `settings.volt = 3.85 V`, saved to flash (1.5 s later, as for a key), so a power cut keeps storage. It applies
  through the normal path of a pick (`volt_pass`): 2 s later every port starts over at the new target. No sound: it may be night.
- **Quiet afterwards:** until the next change, a finished port does not beep and the "all done" melody does not play (the discharge
  to storage would end in one, at night), exactly as in the timer's storage phase. Error signals are not muted. The quiet ends at
  the next change: a key, a pack in or out, a USB command, a new target.
- **The header:** for as long as the quiet lasts, the middle field (normally the input voltage) says `STORAGE` (sticky, not only
  for 1.5 s as the other notes). An alarm still takes the field first, a note of a key (sound, timer) for its 1.5 s. The target field
  turns blue by itself (3.85 V).
- **The timer** never conflicts with it, whatever the timer's length (24 h at most now, maybe more later): while it runs the
  feature is suspended (the clock is held at zero and the condition is false), its storage phase is 3.85 V anyway, and its charge
  phase ends with every pack full and the timer off; only then do the 24 h start.
- **Power cuts:** the clock is not kept (no flash wear); power-up starts it again. So power cuts that come more often than every
  24 h postpone the switch. After a power cut during the quiet, the quiet is gone too: the melody may play when the discharge to
  storage ends (the power-up itself beeps as well).
- Developer mode: the feature does nothing there (its passes are not run); leaving it is a change.
- The 32-bit ms counter wraps every 49.7 days: the elapsed time is a difference (right across the wrap), and once the 24 h have
  passed it is latched, so a condition that stays false for longer does not make the clock look young again.

Situations:

| Situation | What happens |
|---|---|
| A flying day at 4.35 V, packs swapped often | never switches: every pack in or out starts the 24 h again |
| Packs forgotten on the charger after the session | storage 24 h after the last change (the last pack put in or taken out, the last key) |
| The charger left empty, or with only faulty packs | nothing: at least one `DONE` pack is needed, so the next packs get the full charge the owner expects |
| A timer of any length | suspended while it runs; the 24 h start at its end |
| A power cut | the clock starts again at power-up |
| You want them kept full longer | press any button: the 24 h start again (a hold of B1 changes nothing: it opens the timer's edit mode, which closes by itself after 5 s) |
| A top-up running at the 24-h mark | the switch waits until it is over |
| The target is 3.85 V already | nothing (nothing to do) |

- Checks: `test/test_pure.c` (`t_autost`: not at 23:59:59.999, at 24 h, once; each kind of change restarts the clock: a touch, a pack
  put in, taken out, a faulty pack taken out; a top-up and a pack going into a protection do not; the condition false (no `DONE`
  port, a port working, not ready) holds it past 24 h and it comes at once when it holds; latched across a whole turn of the ms
  counter; a 26 h timer, then 24 h from its end; all of it at three starting times, two across the counter's wrap); the simulator
  runs the module on the 8051 against the PC (`sim_chg.c`, the `autost` sweep: 900 passes 37 min apart, packs in and out,
  top-ups, a bleed, a fault, touches); `render_screens` checks the note over the header (`header_steps`) and produces
  `custom_auto_storage`. The wiring in `app.c` is hardware-bound and was checked by reading it, not by a test: the touches
  (`app_boot`, `handle_buttons`, `usb_service`, `volt_pass`, `dev_leave`, `auto_store_pass`), the condition and the switch
  (`auto_store_pass`, after `charge_pass`), the quiet (`charge_pass`), the note (`ui_fill`).
- Not tested on the hardware.

## "All done" melody

The melody plays once, when all ports with packs have finished (DONE) and none is in error. It replaces the double beep of the last
port. It is a rising arpeggio 250 → 333 → 500 → 1000 Hz, then 500 Hz and a long 1000 Hz note, about 1.2 s in total.

- It does not play with SOUND = OFF.
- **Once per pack per target** (since 2026-12-27; before that a stop and a new start made every finished pack beep again and the
  melody play again). A port's double beep sounds the first time its pack reaches the target; the melody comes when every
  occupied port is done again after a pack that had not had its beep yet has charged or discharged. Neither comes again for the
  same pack at the same target: not after a top-up (since 2026-12-17: to keep the night quiet), not after the run stopped and
  started again (input low, VCC or the rail out of range, a USB stop and start, the input limits' cut), not after the
  internal-resistance pulse.
- What counts as new: a pack taken out and put back (the same one or another; the port forgets it as soon as it reads no
  pack, also while charging is stopped); every pack after the target changes (3.85 ↔ 4.35 V by the button, USB, the timer's charge
  phase, automatic storage), so switching from storage back to 4.35 V ends in the beeps and the melody; every pack after a
  power-up or leaving developer mode. A pack put in already inside the window gets its double beep but no melody (it did no work).
- How: the port remembers that its pack has had its beep at this target (`chg.c`, `port_t.told`) through every stop and new start,
  and forgets it when it reads no pack, when the target changes, and at power-up (`chg_boot`); `chg_out_t.fresh` lists the packs
  that have not had it, and `health.c` waits for one of them to charge or discharge before the next melody (a new start no longer
  calls `health_start`, only power-up and leaving developer mode do). Tests: `test/test_chg.c` (`t_told`: one beep on arrival, none
  over hours of top-ups, through stops and new starts, `chg_abort` / `chg_init`, a port disabled and enabled, a sag while stopped;
  one again for a pack put back, also while stopped, at each arrival 4.35 → 3.85 → 4.35 V and after a change to storage and back
  before storage was reached, after a target change while stopped, after `chg_boot`), `test/test_health.c` (`t_rules`, `t_again`:
  the melody once, not after top-ups, stops and new starts or a port disabled and enabled, again for a new pack's charge and after a
  new target), and the 8051 simulator (`sim_chg.c`, scenario `again`).
- It does not play while any port is in error. The error and fault signals are unchanged.
- With the timer it plays only at the end of the charge (see [Timer](#timer-ready-in-n-hours)).
- After [automatic storage](#automatic-storage) it does not play until the next change.

The buzzer is driven by a square wave from a chip pin with a 0.5 ms tick, so 1000, 500, 333 and 250 Hz come out clean. How loud
the buzzer is on the low notes has not been tested on the hardware. If 250 Hz is barely audible, that is expected.

## Going back

- **To OpenWS3:** download the `openws3.html` of the release you want from <https://github.com/openws3/openws3/releases>. Open it
  in Chrome or Edge and install the firmware the same way as this one. The settings will be read: the format is the same, and
  OpenWS3 does not read the extra byte (the timer's last hours).
- **To VIFLY's stock firmware:** the `whoopstor120.exe` program from <https://viflydrone.com/pages/download-center>. Enter the
  loader (left button while connecting USB-C) and follow the program. **Going back is not guaranteed:** there is no tested
  method, but the author of OpenWS3 issue #3 writes that he flashed the stock firmware back and it worked
  (<https://github.com/openws3/openws3/issues/3>). Without Windows the same is done by the browser flashers
  <https://tomelpunkt.github.io/WhoopstorMac/> and <https://github.com/deneskelenyi/WhoopStor-3-Flasher> (unofficial). The ISP
  loader is in the chip's ROM and cannot be erased, so flashing OpenWS3 back will be possible in any case.

## Colour-test firmware

A separate firmware for picking, on the real screen, tile colours (red "working", green "done", amber "error", grey "empty") that
are easy to see from across the room. It does not go into the normal firmware. **This firmware does not charge:** all outputs are
off the whole time; the packs can stay in, but there will be no charging.

Build: `.\build.ps1 -ColorTest` (or `./build.sh --colortest`), output in `build-colortest/openws3.html`. It installs the same way
as the normal one (see [Installing](#installing)).

After the logo the text `COLOR TEST / CHARGING IS OFF` appears; any button opens the test. The screen is laid out like the main
one: six tiles of the same size with the same font, each with `4.34V` with the dot and, below it, the candidate number with its
RGB565 code, for example `3 0500`. Each tile is filled with its candidate. In the header: the group (`GREEN`, `RED`, `AMBER`,
`GREY`), the page (`2/4`) and the text colour (`W` white, `B` black), and on the right the display gamma (`G0 OWS` … `G5 GS8`).

| Button | Action |
|---|---|
| left | previous page (six colours each) |
| right | next page |
| both, short | next group |
| left, hold | next display gamma (the screen blinks: it is re-initialised) |
| right, hold | text in the tiles white / black |
| both, hold 0.8 s | back to the start: GREEN, page 1, white text, gamma G0 |

Display gamma (it changes all colours at once, so choose it first):

- `G0 OWS`: the OpenWS3 gamma tables, as in the normal firmware;
- `G1 DEF`: no custom tables: a software reset of the controller and its factory gamma;
- `G2 ADA`: the tables from the Adafruit ST7735 library (`Rcmd3`);
- `G3 GS2`, `G4 GS4`, `G5 GS8`: the factory gamma plus one of the controller's built-in curves (command GAMSET 0x26 with 2, 4 or
  8; `G1` has curve 1). If `G3`…`G5` look the same as `G1`, this display does not support the other curves.

What to report (best viewed from where you usually look at the charger):

1. the gamma at which the colours look best: `G0`…`G5`;
2. for each group, the number and code of the best colour, for example `GREEN 9 07E0`, and next to it the second best;
3. which text reads better on that colour: white (`W`) or black (`B`);
4. if some colour on the screen does not look like its group name (green looks yellow and so on), its number.

Page pictures: `docs/screens_custom/custom_colortest_*.png` (colours on a PC are not the colours of the display, which is why the
test is needed).

To return to the normal firmware: open `build/openws3.html`, press Connect and the install button, as for an update. If the page
does not see the charger, enter the loader with the left button while connecting USB-C (see [Installing](#installing), step 2).

## Font-test firmware

A separate firmware for choosing, on the real screen, the font of the voltage in a port tile and the font of the line under it
that read best from across the room. It does not go into the normal firmware. **This firmware does not charge:** all outputs are
off the whole time.

Build: `.\build.ps1 -FontTest` (or `./build.sh --fonttest`), output in `build-fonttest/openws3.html`. It installs the same way as
the normal one (see [Installing](#installing)). This build has no colour test: both together do not fit into flash. The image size
is 62,301 bytes, 163 bytes are left before the settings area.

After the logo the text `FONT TEST / CHARGING IS OFF` appears; any button opens the test. The screen is laid out like the main
one: six tiles in the real colours with real labels:

- red: `3.78V` / `0.60A` (charging) and `4.15V` / `REST`;
- grey: `0.00V` / `>0.6A`;
- green: `4.34V` / `DONE` and `4.34V` / `+412 MAH`;
- amber: `1.95V` / `LOW VOLT`.

The line under the voltage changes every 2 s, as on the main screen. In 12 s it goes through all the labels that appear there:
`TEST`, `WAIT`, `BLEED`, `LIMIT`, `OFF`, `OK`, `CAP 96%`, `120 MOHM`, `OVER CUR`, `OVERVOLT`, `TIMEOUT`, `PRE TIME`, `BLD TIME`,
and also `REPLACE` in white on a red badge.

To the right of the voltage is the **status dot**, a 6×6 square, as in the normal firmware. On a coloured tile it is drawn in the
text colour: white on red, black on green and amber. On a grey tile it is grey, that is, invisible. On an error the dot blinks
(here, on the amber tile). The dot repeats what the tile colour already shows, so it can be removed to give the space to the
digits.

Header: on the left the voltage font (`V3 HAND`), in the middle the line font (`L2 T12B`), on the right the letter `V` and the
dot: `+` shown, `-` switched off with a button, `!` switched on but hidden automatically because they do not fit with this font.
If not everything fits, the `V` goes first.

| Button | Action |
|---|---|
| left | previous voltage font |
| right | next voltage font |
| both, short | next line font |
| left, hold | the letter `V` after the voltage: on / off |
| right, hold | the status dot: on / off |
| both, hold 0.8 s | back to the start: V1, L1, with `V` and the dot |

Voltage fonts (height is the digit height; the `4.34V` width is the whole label, the tile has 52 pixels):

| No. | Name | What it is | Height | `4.34V` | Note |
|---|---|---|---|---|---|
| V1 | `5X7` | the current one: 5×7 stretched twice vertically | 14 | 29 | as now |
| V2 | `BOLD` | the same 5×7 in bold (every pixel doubled to the right), stretched twice | 14 | 31 | |
| V3 | `HAND` | hand-drawn bold 7×14 digits (mock-up C) | 14 | 34 | |
| V4 | `T18B` | Terminus Bold 18, 8×12 digits | 12 | 38 | with `V` and the dot it takes the full width |
| V5 | `T22B` | Terminus Bold 22, 9×14 digits | 14 | 46 | with the dot, `V` does not fit |
| V6 | `S16` | Spleen 8×16, 7×10 digits (mock-up B) | 10 | 34 | smaller than the current one |
| V7 | `S24` | Spleen 12×24, 10×15 digits | 15 | 50 | with the dot, `V` does not fit |
| V8 | `T28B` | Terminus Bold 28, 11×18 digits, the largest | 18 | 54 | `V` never fits; the dot sits right against the digits |

The digits of each font have the same width, so a changing number does not jump; the dot and `V` are narrow, at their own width.

Fonts of the line under the voltage (8 characters from x = 3, as now):

| No. | Name | What it is | Character height | 8 characters |
|---|---|---|---|---|
| L1 | `5X7` | the current 5×7, 6-pixel cell | 7 | 47 |
| L2 | `T12B` | Terminus Bold 12: bold 5×8, 6-pixel cell | 8 | 48 |
| L3 | `S12` | Spleen 6×12: 5×8, 6-pixel cell | 8 | 48 |
| L4 | `S8` | Spleen 5×8: 4×6, 5-pixel cell, the smallest | 6–7 | 40 |

The line fonts contain only the letters that occur in its labels (20 of 26: no G, J, Q, X, Y, Z), plus the digits and
`. + - % >`. For the normal firmware the missing letters would have to be added. A bold 6×7 for the line was not made: 8
characters would take 55 pixels, and the tile has 48–50. Regular-weight Terminus 12 (`ter-u12n`) was removed so that the test
fits into flash.

**Chosen on 2026-12-14:** voltage font V5 (`T22B`) without the letter `V`, line L1 (`5X7`); on 2026-12-15 the status dot was
removed as well. The normal firmware is built this way (see [Screens and buttons](#screens-and-buttons)).

What to report (viewed from where you usually look at the charger):

1. the number of the best voltage font (`V1`…`V8`) and the second best;
2. the number of the best line font (`L1`…`L4`);
3. whether the letter `V` is needed and whether the dot is needed;
4. if some label in the line reads poorly, which one.

Pictures: `docs/screens_custom/custom_fonttest_*.png`: each voltage font with the `L2` line, each line font with the `V3`
voltage; `custom_fonttest_start.png` is the start screen, `custom_fonttest_slot1.png` the next 2 s. All candidates on one
labelled picture: `uv run --script tools/fonttest_sheet.py OUT.png`. The fonts are generated by `tools/gen_fonttest.py` from the
BDF files of Terminus 4.49.1 and Spleen 2.1.0 into `src/fonttest_fonts.h`; how to run it is described in the script's header.

To return to the normal firmware: open `build/openws3.html`, press Connect and the install button, as for an update. If the page
does not see the charger, enter the loader with the left button while connecting USB-C (see [Installing](#installing), step 2).

## OpenWS3 issue #3: boot loop on USB-C PD 65 W and above

**Status: not fixed by default.** The cause is not obvious from the code, and there is no hardware to test it on.

The symptom as reported in the issue: on USB-C PD supplies of 65 W and more the backlight comes on, goes off after ~1 s, and so
on in a loop, with a blank screen. From XT60, and with the stock firmware, everything works. The owner's 67 W supply shows 19.9 V
on the stock firmware: so the charger's PD controller negotiates 20 V and the hardware handles it.

A cycle of about 1 s looks not like a chip reset but like the PD source cutting the power by itself. OpenWS3 has no watchdog, and
a source recovers from a PD hard reset in about 1 s. What OpenWS3 does in that first second that could cause such a reset:

1. **The input diode bypass (pin P5.3) is switched on right at startup**, while PD is still negotiating and the voltage jumps
   from 5 to 20 V. In WS3 Unlocked the bypass waits at least 1.5 s for a stable input; according to them, a Samsung 45 W
   (19.5 V) and an Apple 61 W (20 V) work there. This is the main candidate.
2. **The USB D+ pull-up is switched on in the first milliseconds** (usb_init before the main boot). Fast-charge protocols (QC
   and proprietary ones) watch D+/D− and may take this for a request or an error. The stock firmware most likely does not
   present itself as a USB device.
3. **Load during the voltage change:** the supply rail comes up in the first ~0.4 s, exactly when PD switches from 5 to 20 V.

**A check.** Until 2026-12-17 item 1 could be checked without reflashing: the menu's DISABLE USB POWER = YES kept the bypass off.
The menu is gone and the USB power is always on (see [No settings menu](#no-settings-menu-fixed-settings)), so the check now
needs the experimental variant below: flash it and connect the PD supply. Until then, power the charger from XT60 or from a weaker
USB-C supply.

**The experimental firmware variant** (`.\build.ps1 -PdVariant` → `build-pd/openws3.html`) enables two build options:

- `BYPASS_SETTLE`: the bypass is switched on not at startup but after the splash (~1.4 s), once the input has stayed within
  ±0.2 V and not below 4.6 V for 150 ms. If the input has not settled within 3 s, the bypass stays off, as OpenWS3's DISABLE USB
  POWER kept it, and the charger runs through the diode.
- `USB_LATE`: USB (and the D+ pull-up) is switched on after the boot, about 1.5 s in.

Both options only delay switching on and remove none of the protections. A bypass that is off is a normal state, the same as
OpenWS3's DISABLE USB POWER. The options have not been tested on the hardware. If the variant helps, switch the options off in `build.ps1`
one at a time to find out which of them is needed.

## First-charge checklist

1. A non-flammable surface with nothing flammable nearby; a LiPo bag if possible. Do not leave the charger unattended.
2. After flashing, check the header: 4.35 V (or 3.85 V) and a current of 0.3–0.6 A. If it shows 4.20 or 3.80 V or a current
   above 0.6 A, this is the wrong firmware: do not charge.
3. First charge: **one** LiHV pack, 0.3 A, powered from XT60 or an ordinary USB-C supply, not from a PD 65 W+ one. Never XT60
   and USB-C at the same time (no DISABLE USB POWER in this build, see [No settings menu](#no-settings-menu-fixed-settings)).
4. Touch the pack and the charger now and then. The pack should not get noticeably warm: at 0.3–0.6 A a 450 mAh pack stays
   almost cold.
5. When the port shows DONE, remove the pack and measure the voltage on its connector with a **multimeter**. It **must not be
   above 4.35 V**: 4.30–4.35 V is fine, and a little less after a few minutes. If it is above 4.35 V, stop using the firmware and
   report the figures. The charger's own emergency cutoff is at 4.40 V.
6. Check storage: put a pack charged to 4.35 V on 3.85 V. It should discharge (BLEED) and finish at 3.85 V. Check this with a
   multimeter too.
7. Check the sound: the melody at the end plays once, and a finished pack left in its port does not beep again, even after it
   has been topped up; with the sound off nothing plays. Holding the right button switches the
   sound off (`SND OFF` in the header) and on (`SND ON` and a beep). Pressing both buttons together should do nothing.
8. Then 2–3 packs at once, then all six and 0.6 A.
9. Connect a PD supply of 65 W+ separately, following the issue #3 section.
10. Developer mode (USB command 7, the PWM and bleed switch controls on the install page) drives the outputs directly, bypassing
    the target voltages. Do not use it with packs.
11. **The rail on a fault (optional, with no packs in the ports at all).** This checks what the "rail to minimum" fix relies on.
    On the install page switch on the advanced view and developer mode. In the Rail block choose Raw duty and set 400. The RAIL
    (or Rail) line should show the lowest voltage, about 3.2–3.4 V. At 300 and 200 it should rise. If the voltage is highest at
    400, the inversion on your board is the other way round: stop and report it. Then you can check the fault itself: slowly
    lower the duty cycle towards 0. When the rail goes above the top of the ADC range (4.5 V) for 0.2 s, the charger shows
    `RAIL OVERVOLTAGE`. RAIL on the page should then return to the same ~3.2–3.4 V (in OpenWS3 it would stay at about 4.8 V).
    Where on the board the rail can conveniently be measured with a multimeter is not known. If you find a point (the output of
    the buck converter), the reading should match. The fault is cleared only by switching the power off.
12. Check `LOW VOLT` and `TIMEOUT` if you have the means: a pack discharged below 2.5 V should get `LOW VOLT` after about 2 s
    and never receive any current. This can be seen from the port current on the page.
13. **Internal resistance** (not yet seen on the hardware). Leave a pack at 3.85 V storage `DONE` for a minute and watch: no
    sound, the tile stays green `OK`, and a few seconds later the line shows `… MOHM`. With the install page's advanced view open
    you can see the pulse: the rail goes up by about 0.5 V and that port's current to about 0.5 A for ~2 s, then both come back. If
    the screen shows `RAIL OUT OF RANGE` or the rail alarm sounds after a pulse, the rail does not come down fast enough: report it.
    Measure the same pack in two ports and again the next day to see how much the number moves.
14. **Automatic storage** (not yet seen on the hardware). Leave a pack `DONE` at 4.35 V and touch nothing for 24 h. The target should
    turn blue (3.85 V) with no sound, the header's middle field should say `STORAGE`, the pack should discharge (`BLEED`) and finish
    at 3.85 V with no beep and no melody. A tap of a button should bring the input voltage back in the header.
15. **Watchdog and its loop lockout** (F58221EB: the reset worked but the unit stayed in the loader, fixed by clearing `RSTFLAG`; the lockout checked on the unit 2026-12-27 with 8C6EB916: counts 1, 2, then locked; a flash from the lockout and a power cycle clear it; no packs in the ports). On the install page (Chrome or Edge on a computer) press
    Connect, switch on the Advanced view, Enter dev mode, then **Watchdog test** and confirm. The screen should say `WDT TEST`, and
    about 2.5 s later the unit restarts: the splash, then the main screen with `WDT RST` in the middle of the header. Press any key:
    the input voltage comes back. Press Connect on the page again: it should say the watchdog restarted the unit, and no longer
    after the power is switched off and on. If the unit does not restart, or shows no `WDT RST`, report it. Then check the loader with the
    watchdog on: install the same firmware again from the page without holding a button (the page restarts the unit into its
    loader). It must finish; if it stops a few seconds in, report it, and install with the left button held while plugging in.
    Then the lockout: switch the power off and on, and run the watchdog test **three times in a row** (Connect, Advanced view, Enter
    dev mode, Watchdog test, each time after the restart). The first two restart the unit with `WDT RST`, as above. The third must
    not charge: after the reset the screen goes straight to `WDT LOOP` / `LOCKED` (no splash) with the error signal, the keys do
    nothing, and the page, after Connect, says `WATCHDOG LOOP`. Installing the firmware from the page must still work from there
    (and it ends the lockout). Otherwise switch the power off and on: the unit must start normally, with no `WDT RST`. If the third
    test restarts the unit normally, the count did not survive the reset: report it.

## Licences

- OpenWS3: MIT, `LICENSE` (Copyright (c) 2026 OpenWS3 contributors).
- The changes in this build: also MIT, the same `LICENSE`, a second line Copyright (c) 2026 KEFTEME. When distributing the
  firmware or an install page containing it, include `LICENSE` and the other `LICENSE-*` files, or a link to them.
- The rescue page (`rescue/`): code from [WhoopstorMac](https://github.com/TomElpunkt/WhoopstorMac) (MIT,
  `rescue/LICENSE-WhoopstorMac`). VIFLY's stock firmware is closed: its image, the page built with it
  (`rescue/site/firmware.js`) and the APK do not go into git (`.gitignore`) and are not published. Everyone builds them
  themselves from VIFLY's official program (`rescue/tools/extract.js`). The page deployment files (`rescue/wrangler.jsonc`,
  `.pages-project`) are outside git as well.
- Taken from [WS3 Unlocked](https://github.com/Pogaldock/ws3-unlocked) (MIT, `LICENSE-ws3-unlocked`):
  - the image check `tools/imgcheck.py`, ported with changes;
  - the `buzz_busy` fix (a flag instead of a pointer check);
  - the LiHV curve table and the idea of measuring resistance from the voltage step for the wear estimate (it was in
    `src/health.c` from 2026-12-15 to 2026-12-17, removed);
  - protection ideas: the rail to minimum on shutdown, refusing packs below 2.5 V, a 0.1 A precharge with a 30 min limit, 3 h of
    charging, 5 h of discharge (implemented anew, `src/chg.c`, `src/hal.c`).
- Fonts of the font-test firmware (`src/fonttest_fonts.h`; only the needed glyphs were taken from them):
  - [Terminus Font](https://terminus-font.sourceforge.net/) 4.49.1, © Dimitar Toshkov Zhekov, SIL Open Font License 1.1 with
    the Reserved Font Name "Terminus Font", text in `LICENSE-terminus-font`;
  - [Spleen](https://github.com/fcambus/spleen) 2.1.0, © Frederic Cambus, BSD 2-Clause, text in `LICENSE-spleen`;
  - the 5×7 font (`tools/font5x7.txt`) and the `HAND` digits were drawn for this project.
- The ADC reading correction by the internal reference voltage from WS3 Unlocked was deliberately **not** taken: in WS3 Unlocked
  it caused an overcharge of about 1.5 % (4.41 V at a 4.35 V target).
