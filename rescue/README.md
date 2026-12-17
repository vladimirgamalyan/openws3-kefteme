# WhoopStor V3 rescue flasher for a phone

A static page (`rescue/site/`) that flashes the VIFLY WhoopStor V3 charger from an Android phone over a USB-C cable, through the
bootloader of its STC8H8K64U chip, with no computer and no internet (after the first visit the page is saved on the phone).

- **“Restore stock VIFLY V1.20”**: VIFLY's stock firmware `Whoopstor 3 V1.20B-20261207`, taken unchanged from VIFLY's updater
  `whoopstor120.exe`. It is encrypted with a key that only the chip knows; the page sends it as is, and the bootloader decrypts it
  itself.
- **“Install this firmware”**, in the **Android app only** (below): this firmware (OpenWS3-KEFTEME, a build of OpenWS3) from this
  repository (`build/fw.bin`, embedded at build time). The web page has only the stock button since 2026-12-17: it points to
  OpenWS3-KEFTEME's own page, <https://vladimirgamalyan.github.io/openws3-kefteme/> (Chrome or Edge on a computer). The page and
  the app are the same files; `app.js` shows the parts marked `custom-only` when `firmware.js` carries this firmware, and those
  marked `stock-only` when it does not.

The bootloader (USB HID “STC USB Writer”, VID 0x34BF, PID 0x1001) lives in the chip's ROM and cannot be erased, so the charger can
always be flashed again, even after an interrupted flash.

You need a phone with **Android 17+** and **Chrome 158+** (they have WebHID) and a USB-C to USB-C cable that carries data. The page
only works over `https://` (`localhost` works too). Without WebHID the page says so and the buttons stay disabled.

**Phones with Android 8–16** (Chrome has no WebHID there): use the **WS3 Rescue** app (`android/`, see “Android app” below). It
holds the same page, and USB access goes through Android. The page itself explains why it cannot flash: it tests for the features
themselves (a secure address and WebHID), and names the browser and the Android and Chrome versions only in the explanation.

## Files

| Path | What it is |
| --- | --- |
| `site/` | The whole site, ready to deploy to Cloudflare Pages as is |
| `site/index.html`, `app.js`, `style.css` | The page and its UI |
| `site/stc-core.js` | VIFLY updater parser and bootloader protocol (shared by the page, the build and the tests) |
| `site/firmware.js` | **Generated** by `tools/build.js`: the stock image only (base64), its size, SHA-256, version, build date |
| `android/out/firmware.js` | **Generated** by `tools/build.js` (in `.gitignore`): both images, for the Android app |
| `site/sw.js` | **Generated** from `tools/sw.template.js`: the service worker, caches every file of the site |
| `site/manifest.webmanifest`, `icon*.png`, `icon.svg` | For “Add to Home screen” (`tools/build.js` draws the PNG icons) |
| `site/_headers`, `site/robots.txt` | `X-Robots-Tag: noindex, nofollow` and a “this site only” CSP for every path; no indexing |
| `tools/extract.js` | Extracts the stock image from `whoopstor120.exe` (without running it) |
| `tools/build.js` | Builds `site/firmware.js`, `android/out/firmware.js`, `site/sw.js`, the icons and `manifest.json` |
| `stock/whoopstor-v120.bin`, `.json` | **Generated** by `tools/extract.js`: the stock image to transfer and its download parameters |
| `manifest.json` | **Generated**: where the stock image came from (URL, size, SHA-256 of the exe), SHA-256 of both images, build date |
| `tests/test.js` | Tests without hardware (a mock bootloader) |
| `tests/isp_ref.py` | Runs the code of `tools/isp.py` against a fake bootloader to compare the bytes (through `uv run --script`) |
| `tests/ref/whoopstormac-core.js` | An untouched copy of WhoopstorMac's `src/core.js`, the reference for the tests |
| `vendor/` | The downloaded `whoopstor120.exe` (in `.gitignore`, never in git) |
| `android/` | The WS3 Rescue app: the page from `site/` in a WebView, `navigator.hid` over Android's USB API (`web/android-hid.js`, `src/.../MainActivity.java`), built by `build.ps1` |
| `android/out/ws3-rescue.apk` | **Generated** by `android/build.ps1`; it contains the stock image, so it is in `.gitignore` and goes only to the owner's phone |

## Rebuilding

You need Node.js (system-wide) and `uv` (only for the test against `tools/isp.py`). There are no npm dependencies. Commands from
the repository root:

```sh
# 1. VIFLY updater: download it into rescue/vendor/ (a separate folder, the exe is never run) and extract the image
node rescue/tools/extract.js --download
#    or, if the exe is already at rescue/vendor/whoopstor120.exe:
node rescue/tools/extract.js

# 2. This firmware: the usual build (build.ps1 / build.sh / make) -> build/fw.bin

# 3. Build the site (the stock image) and the app's firmware.js (the stock image and build/fw.bin), update the service worker cache
node rescue/tools/build.js

# 4. Tests
node rescue/tests/test.js
```

`extract.js` checks the checksums of every record in the container and refuses an updater that uses settings which cannot be
reproduced exactly (hardware options, serial numbers, a password, another chip and so on: WhoopstorMac's checks). It also compares
the SHA-256 of the exe and of the image with those verified for this build; another exe version can be accepted with `--any`
(WhoopstorMac's checks still apply).

Run `build.js` after every firmware rebuild and after any edit to the files in `site/`: the tests check that
`android/out/firmware.js` matches `build/fw.bin`, that `site/firmware.js` carries the same stock image and nothing else, and that
the cache version in `sw.js` matches the site's files.

### Where the stock image comes from

- Page: https://viflydrone.com/pages/download-center
- File: `https://cdn.shopify.com/s/files/1/0690/1035/8568/files/whoopstor120.exe?v=1796629089`
- `whoopstor120.exe`: 360,448 bytes, SHA-256 `ccb0d615f229554240b8066a38bfbe5cd169b0a166b9411eec5e839af164c564`
- Title in the updater: `Whoopstor 3 V1.20B-20261207`, source file `Whoopstor 3 V1_20B_20261207.bin`, STC-ISP `ISP.6.97A`,
  chip STC8H8K64U (ID 0xF784), image encrypted
- Firmware record: 47,508 bytes, SHA-256 `b833846696b72b77fede4887ad9db5b972ce4f76f09711965ec154b853d0e7b8`: **matches** the
  image published by deneskelenyi/WhoopStor-3-Flasher (`whoopstor3-v1.20b-encrypted.bin`, v1.20B-20261207)
- Image to transfer (the record padded with 0xFF to a 512-byte boundary, as VIFLY's updater does): 47,616 bytes = 372 blocks,
  SHA-256 `a29dca2a4f265d88e181c5c69f13e30d64fb9421c7fa624b3b6b06bfb87b9d7a`
- The updater sets no EEPROM area (it is empty), EEPROM offset 0xF400

## What is sent to the charger

Frame: `46 B9 6A <length, 2 bytes> <command> <data> <sum, 2 bytes> 16`, in 64-byte HID reports (report id 0). Neither path
**sends command 04** (writing the hardware options): the chip's options are never changed.

**Stock** (exactly the sequence of WhoopstorMac and of VIFLY's Windows updater):

1. `00`: handshake; the reply holds the chip ID, which must be 0xF784, otherwise stop.
2. `01 00 00 00 00 00 00 80`: setup; the reply must be `01`.
3. `05 00 00 5A A5`: prepare; reply `05` (on `0E`/`0F` the chip wants a password: stop).
4. `03 NN 00 5A A5`: erase; NN = 0 as long as the image does not reach the EEPROM area (it does not: 47,616 < 0xF400). Reply:
   `03` + 7 bytes of UID.
5. 372 blocks: `B2` (first) / `92` (the rest), `<address hi> <address lo> 5A A5 <128 bytes>`; reply `02 54`.
   Blocks of all 0xFF are skipped (this image has none). Bootloaders 7.5+ get the high address bytes instead of `5A A5` (as in
   WhoopstorMac).
6. `FF`: exit.

**This firmware** (as `tools/isp.py write build/fw.bin --erase` and `tools/openws3.html` do it):

1. `00`: handshake (up to 10 tries 0.5 s apart, as in isp.py); the chip ID must be 0xF784.
2. `01 00 00 00 00 00 00 80`, 3. `05 00 00 5A A5`, 4. `03 00 00 5A A5`, a 0.3 s pause.
5. 128-byte blocks in a row from address 0: `32` (first) / `12`, `<address hi> <address lo> 5A A5 <128 bytes>`; the last one is
   padded with 0xFF, trailing blocks of all 0xFF are not sent. Currently 423 blocks, up to 0xD380 (2026-12-17; the number changes with the image). Reply `02 54`.
6. `FF 01`: start the firmware.

On top of isp.py, the page checks the replies to `01`, `05` and `03` the same way WhoopstorMac does (they are the same commands
and the same bytes), and refuses (with nothing erased) if the bootloader is version 7.5+ (it expects the address in a different
format than isp.py sends) or if the bootloader reports a settings area starting below the end of the image.

### Safety checks

Before any command reaches the bootloader: the size and SHA-256 of the embedded image; for this firmware, also a first byte of `02`
(LJMP) and an image that ends no higher than 0xF400 (the settings area). Then a **confirmation tap**. Only after it: the handshake
and chip check, setup, prepare, and only then the erase. The confirmation is asked before the handshake, as in both references:
this way there is no pause for a human between the handshake and the erase, and the sequence runs without breaks, like VIFLY's
updater. The reply to every block is checked; at the first error the page stops and sends nothing more. While flashing, the
buttons are disabled, the screen stays on (Wake Lock), and the page warns if you try to close it.

## Deploying to Cloudflare Pages

```sh
npx wrangler pages deploy rescue/site --project-name <name>
```

(The first time, wrangler asks you to log in with `npx wrangler login` and offers to create the project.) The site is static, so no
build is needed on Cloudflare's side. Keep the link to yourself: the page contains VIFLY's encrypted firmware, so it is hidden from
search engines (`_headers` with `X-Robots-Tag: noindex, nofollow`, `robots.txt`, meta robots). There is no analytics and there are
no external requests: all files are local, and the CSP allows this site only.

After deploying, open the page on the phone **while online** at least once (better twice: when the site is updated, the new version
is picked up on the second visit, and the page says “A new version of the page has loaded”). The “Saved: works offline” badge means
everything is cached. In Chrome's menu, “Add to Home screen” adds an icon with a lightning bolt.

## Android app (WS3 Rescue)

Chrome on Android has WebHID only from Android 17, so older phones get an app. Inside are the same `site/` files (all except
`sw.js`, `_headers` and `robots.txt`), with `android/out/firmware.js` in place of the site's: the app installs both the stock
firmware and this one (the owner's choice, 2026-12-17: the phone is all there is in the field). They are served by the WebView itself from `https://appassets.androidplatform.net/`, without the
network. `android/web/android-hid.js` is loaded before `stc-core.js`: it defines `navigator.hid` (`requestDevice`, `open`,
`sendReport`, `inputreport`, `disconnect`) on top of a Java bridge. All the flashing logic stays in the page; `MainActivity.java`
only passes HID reports:

- device selection takes the first matching device (34BF:1001), and Android's permission prompt replaces Chrome's device picker;
- `open` claims the HID interface (`claimInterface(force)`, detaching the kernel driver);
- reports go to the interrupt OUT endpoint (`SET_REPORT` if there is none), replies are read by a `UsbRequest` that always stays
  queued, and are passed to the page in order;
- unplugging the cable fires a `disconnect` event.

The app keeps the screen on. Rotating the screen does not restart it. “Back” asks for confirmation, because closing the app would
interrupt flashing.

The app ID (the Java package) is `com.kefteme.ws3rescue`, source in `src/com/kefteme/ws3rescue/`.

```powershell
cd rescue; node tools/build.js; node tests/test.js   # the site first: the APK takes site/ as is
pwsh rescue/android/build.ps1                        # -> rescue/android/out/ws3-rescue.apk
```

`build.ps1` builds without Gradle (aapt2, javac, d8, zipalign, apksigner from the Android SDK, the JDK from `JAVA_HOME`). It
refuses to build if `android/out/firmware.js` does not contain the current `build/fw.bin`. The page files sit at the root of `assets/`
because aapt2 on Windows writes names in subfolders with `\`, and Android cannot find them. The APK is signed with
`android/ws3-rescue.keystore` (in `.gitignore`): new builds install over old ones as long as the key stays the same.

The tests (section 6 of `tests/test.js`) run both firmwares through `android-hid.js` and through `makeTransport`, cut out of
`app.js`, to the mock bootloader, and compare the reports byte for byte with the direct path. Bridge errors and unplugging are
checked too. Without hardware, the Java side has only been tried in an emulator: the page opens, and “Connect” without a device
shows a clear error.

## Rehearsal at home (do it before the trip)

From the phone, without a computer:

1. Open the page and make sure it says “Saved: works offline” at the top. Turn on airplane mode and open the page again (from the
   home screen): it must open.
2. Take out the batteries and unplug the power supply. Hold the **left** button and plug the cable from the phone into the charger.
3. “Connect” → “STC USB Writer”.
4. “Restore stock VIFLY V1.20” → confirm. Wait for “Done” (372 blocks).
   Steps 6–7 are for the **app**: the web page has no “Install this firmware”.
5. Unplug the cable and power the charger from its own supply: VIFLY's stock firmware should start, with version V1.20 on the boot
   screen.
6. Again: left button + cable from the phone → “Connect” → “Install this firmware” → confirm → “Done” (about 423 blocks).
7. Unplug the cable and power the charger as usual: the header of this firmware should show **4.35 V** and a current of
   **0.3–0.6 A**.
8. Look into the “Detailed log”: it shows the chip ID, the bootloader version and where the settings area starts (0xF400 is
   expected).

## In the field

1. Take out all the batteries.
2. Hold the left button and plug the USB-C cable from the phone into the charger (the charger's screen usually stays dark: that is
   expected).
3. Open the page (from the home screen), “Connect” → “STC USB Writer”.
4. The button you need → confirm → do not touch the cable until “Done”.
5. Unplug the cable, power the charger from its own supply, check the screen, and only then insert the batteries.

If something goes wrong:

- **“Nothing erased”** (wrong chip, the bootloader did not answer, a refusal before the erase): the charger's firmware is
  untouched. Unplug the cable, then left button + cable again, “Connect”, and repeat.
- **“Flashing interrupted”** (after the erase started): the charger will not start until it is flashed. This can be fixed: left
  button + cable, “Connect”, repeat; any firmware will do (in the app, either of the two).
- **No “STC USB Writer” in the list**: reconnect while holding the left button longer; try holding both buttons; check that the
  cable carries data (some cables only charge).
- **“The page cannot flash from this phone”**: no WebHID. You need Chrome 158+ on Android 17+, with the page on https. On older
  Android, flash with the WS3 Rescue app.

## Licences

- The VIFLY updater parser, the frame format and the stock flashing sequence (`site/stc-core.js`: `decryptResource`,
  `findRcdata`, `parseProject`, `loadUpdater`, `frame`, `parseReply`, `Programmer.flash/finish`; the transport in `site/app.js`;
  the reference `tests/ref/whoopstormac-core.js`) come from **WhoopstorMac** (https://github.com/TomElpunkt/WhoopstorMac, commit
  fdc33d6), MIT licence, Copyright (c) 2026 TomElpunkt. Full text: `LICENSE-WhoopstorMac` (and `site/LICENSE-WhoopstorMac.txt` on
  the site); the notice is also in the header of `site/stc-core.js`.
- No code from deneskelenyi/WhoopStor-3-Flasher (no licence) is used; only the image was checked against its published SHA-256.
- The stock firmware is VIFLY's property; it is distributed in encrypted form, from VIFLY's own updater. This is an unofficial
  tool, not affiliated with VIFLY.
