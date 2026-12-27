# OpenWS3: open firmware for the WhoopStor V3.
#   make          build build/fw.bin (SDCC >= 4.x, mcs51) and build/openws3.html, the web tool with the firmware inside
#   make test     host unit tests (plain C, run on the PC)
#   make simtest  the charge logic on the 8051 simulator: the firmware's own object files under s51 against the PC (test/sim_chg.c)
#   make screens  render the screens of the user guide into docs/screens (host build of the real screen code)
#   make screens-custom  render the screens of this custom build (custom_*) into docs/screens_custom,
#                        and the screen guide docs/guide.html (tools/make_guide.py, from docs/guide.src.html)
#   make clean
# The custom build is made in a container: build.ps1 / build.sh (Dockerfile: SDCC 4.6.0).
SDCC   ?= sdcc
SRCS    = src/main.c src/hal.c src/adc.c src/cal.c src/ctl.c src/fmt.c src/font.c src/lcd.c src/ui.c src/cfg.c src/cfg_pure.c src/input_pure.c src/buzz_pure.c src/chg.c src/sup.c src/app.c src/cond.c src/ports.c src/usb.c src/limits.c src/theme.c src/dev.c src/tele.c src/health.c src/tmr.c src/autost.c src/wdl.c
# the colour-test firmware (EXTRA_CFLAGS=-DCOLOR_TEST=1, build.ps1 -ColorTest): one more module; the normal build does not list it at all
SRCS   += $(if $(findstring COLOR_TEST,$(EXTRA_CFLAGS)),src/colortest.c)
# the font-test firmware (EXTRA_CFLAGS=-DFONT_TEST=1, build.ps1 -FontTest): the same way; its fonts are src/fonttest_fonts.h, made by
# tools/gen_fonttest.py (not run here: it reads BDF files kept outside the repository)
SRCS   += $(if $(findstring FONT_TEST,$(EXTRA_CFLAGS)),src/fonttest.c)
# large model on purpose: locals live in XRAM, IRAM is left for the stack.  NOT medium: MOVX @Ri would use P2
# (a power-path port on this board) as the high address byte.
BUILD  ?= build
CFLAGS  = -I$(BUILD) -mmcs51 --model-large --code-loc 0x0000 --xram-loc 0x0000 --xram-size 8192 --iram-size 256 --Werror $(EXTRA_CFLAGS)
HOSTCC ?= gcc
PURE    = src/ports.c src/theme.c src/limits.c src/cal.c src/ctl.c src/fmt.c src/cfg_pure.c src/input_pure.c src/buzz_pure.c src/chg.c src/sup.c src/health.c src/tmr.c src/autost.c src/wdl.c
# the chip's settings (EEPROM) area starts here: 3 KB at the top of the 64 KB flash, as WS3 Unlocked read from WhoopStor V3 units (some
# units are said to have 2 KB, which starts higher).  An image that reaches it is refused (tools/imgcheck.py).
CODE_LIMIT ?= 0xF400
# the stack room the linker leaves (build/fw.mem) must not shrink below what OpenWS3 0.3-beta.1 left
STACK_MIN  ?= 129

all: $(BUILD)/fw.bin $(BUILD)/openws3.html

RELS    = $(SRCS:src/%.c=$(BUILD)/%.rel)

$(BUILD)/flags: FORCE
	@mkdir -p $(BUILD)
	@echo '$(CFLAGS)' | cmp -s - $@ || echo '$(CFLAGS)' > $@

# the build id for the splash and the USB telemetry; rewritten only when it changes.  A clean tree: the git commit.  A tree with
# changes (custom build, 2026-12-17): a hash of the sources (src/ and this Makefile: names and contents), so that every build of
# other sources shows another number, and the same sources the same one (until then every build showed the commit with -DIRTY)
$(BUILD)/version_build.h: FORCE
	@mkdir -p $(BUILD)
	@h=$$(git rev-parse --short=8 HEAD 2>/dev/null || echo 00000000); d=$$(git diff --quiet HEAD 2>/dev/null && echo 0 || echo 1); \
	    if [ $$d = 1 ]; then h=$$(sha256sum Makefile $$(ls src/* | LC_ALL=C sort) | sha256sum | cut -c1-8); fi; \
	    printf '#define FW_BUILD 0x%sUL\n#define FW_DIRTY %d\n#define FW_BUILD_STR "%s"\n' $$h $$d "$$(echo $$h | tr a-f A-F)" > $@.new
	@cmp -s $@.new $@ && rm $@.new || mv $@.new $@

$(BUILD)/ui.rel $(BUILD)/tele.rel: $(BUILD)/version_build.h

$(BUILD)/%.rel: src/%.c $(wildcard src/*.h) $(BUILD)/flags
	@mkdir -p $(BUILD)
	$(SDCC) $(CFLAGS) -c $< -o $@

src/font.c: tools/font5x7.txt tools/gen_font.py
	python3 tools/gen_font.py

# main.rel must come first: it carries the reset vector area
$(BUILD)/fw.bin: $(RELS)
	$(SDCC) $(CFLAGS) $(RELS) -o $(BUILD)/fw.ihx
	@awk '$$3 == "l_XINIT" && $$2 != "00000000" { print "error: initialised XRAM variable (README build rule 1)"; exit 1 }' $(BUILD)/fw.map
	makebin -p -s 65536 $(BUILD)/fw.ihx $(BUILD)/fw.bin   # the flash is 64 KB; makebin defaults to 32 KB
	@echo "image: $$(stat -c %s $(BUILD)/fw.bin) bytes"
	@python3 tools/imgcheck.py $(BUILD) $(CODE_LIMIT) $(STACK_MIN) || { rm -f $(BUILD)/fw.bin $(BUILD)/fw.ihx; exit 1; }   # size, interrupt helpers, stack

$(BUILD)/openws3.html: tools/openws3.html tools/bundle.py $(BUILD)/fw.bin
	python3 tools/bundle.py $(BUILD)/fw.bin tools/openws3.html $@

$(BUILD)/test_%: test/test_%.c $(PURE) $(wildcard src/*.h) test/check.h
	@mkdir -p $(BUILD)
	$(HOSTCC) -std=c99 -Wall -Wextra -Werror -Isrc $(TEST_DEFS) -o $@ $< $(PURE) -lm

# the limiter's scenarios were written for currents up to 1.3 A: its tests build the charger with the old ceiling (the firmware's is 0.6 A,
# chg.h CHG_ISET_MAX; test_chg checks that one)
$(BUILD)/test_limits: TEST_DEFS = -DCHG_ISET_MAX=91

TESTS   = $(patsubst test/%.c,$(BUILD)/%,$(wildcard test/test_*.c))

# The charge logic on the 8051 simulator (test/sim_chg.c, tools/simtest.py): the scenarios built for the PC and for the 8051, the 8051 one
# linked with the very objects of the firmware, run by s51 (ucsim, from the SDCC package) and compared pass by pass
SIM_RELS = $(addprefix $(BUILD)/,chg.rel ctl.rel limits.rel cal.rel health.rel sup.rel fmt.rel tmr.rel autost.rel wdl.rel)

$(BUILD)/sim_chg.ihx: test/sim_chg.c $(SIM_RELS) $(wildcard src/*.h)
	$(SDCC) $(CFLAGS) -Isrc -c $< -o $(BUILD)/sim_chg.rel
	$(SDCC) $(CFLAGS) $(BUILD)/sim_chg.rel $(SIM_RELS) -o $@

$(BUILD)/sim_chg: test/sim_chg.c $(PURE) $(wildcard src/*.h)
	@mkdir -p $(BUILD)
	$(HOSTCC) -std=c99 -Wall -Wextra -Werror -Isrc -o $@ $< $(PURE) -lm

simtest: $(BUILD)/sim_chg $(BUILD)/sim_chg.ihx
	python3 tools/simtest.py $(BUILD)/sim_chg $(BUILD)/sim_chg.ihx $(BUILD)/sim

test: $(TESTS)
	@for t in $(TESTS); do ./$$t || exit 1; done

$(BUILD)/render_screens: tools/render_screens.c src/ui.c src/font.c src/colortest.c src/fonttest.c $(PURE) $(wildcard src/*.h) $(BUILD)/version_build.h
	@mkdir -p $(BUILD)
	$(HOSTCC) -std=c99 -Wall -Wextra -Werror -Isrc -I$(BUILD) -D__code= -DCOLOR_TEST=1 -DCT_HOST=1 -DFONT_TEST=1 -DFT_HOST=1 -o $@ tools/render_screens.c src/ui.c src/font.c src/colortest.c src/fonttest.c $(PURE) -lm

screens: $(BUILD)/render_screens
	python3 tools/render_screens.py $< docs/screens

# rendered afresh each time, and the old custom_* pictures replaced: a screen taken out (the menu, 2026-12-17) leaves no stale picture
screens-custom: $(BUILD)/render_screens
	rm -rf $(BUILD)/screens && python3 tools/render_screens.py $< $(BUILD)/screens > /dev/null
	mkdir -p docs/screens_custom && rm -f docs/screens_custom/custom_*.png && cp $(BUILD)/screens/custom_*.png docs/screens_custom/ && ls docs/screens_custom
	python3 tools/make_guide.py $(BUILD)/screens docs/guide.src.html docs/guide.html $(wildcard $(BUILD)/fw.bin)

clean:
	rm -rf build
.PHONY: all test simtest screens screens-custom clean FORCE
FORCE:
