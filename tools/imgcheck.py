#!/usr/bin/env python3
"""Checks run on every firmware build (Makefile).  Exits 1 with a message if any fails.

  python3 tools/imgcheck.py BUILD_DIR CODE_LIMIT STACK_MIN

- The image ends below the chip's settings (EEPROM) area: the highest address the linker wrote (from fw.ihx, so trailing 0xFF bytes
  that are real data count too) must not pass CODE_LIMIT.
- The interrupt code calls none of the compiler's helper routines (__mulint, __divuint, ...).  In the large memory model they keep an
  operand at one fixed address shared by every caller; an interrupt that calls one while the main loop is inside the same routine
  corrupts the main loop's result.  The pointer helpers (__gptrget, __gptrput) use registers only and are allowed.
- The stack keeps its room: what the linker leaves for it (fw.mem) must stay at STACK_MIN bytes or more.
- No register swap without a temporary (`mov ar4,r7` then `mov ar7,r4`: both end with the first's value).  SDCC 4.6.0 emitted one in
  app.c ui_fill for `(vmean[k] + 8u) >> 4`, which lost the high byte of every voltage on the screen (2026-12-17); the expression is now
  fmt.c vdisp_vu.  Any module of the build is checked: rewrite the C that produced it (a helper function, another temporary).
- The pin set-up at reset (hal.c __sdcc_external_startup) is the one linked (SDCC before 4.3 used another name and would link the
  library's empty hook, leaving the power-path pins floating until hal_init).
- The watchdog loop's kept bytes (hal.c keep, wdl.h: 4 bytes at an absolute XRAM address) lie outside every XRAM area the C startup
  clears or fills: XSEG (crtxclear), PSEG (crtxclear), XISEG (crtxinit).  Else the count would be lost at every reset, and the
  variables there would share it.

After tools/imgcheck.py of WS3 Unlocked (https://github.com/Pogaldock/ws3-unlocked), MIT License, Copyright (c) 2026 SYMBIOZE;
its notice is in LICENSE-ws3-unlocked.
"""
import os, re, sys

ISR_MODULES = ['main', 'hal', 'input_pure', 'buzz_pure', 'usb']     # modules whose functions run in an interrupt
ALLOWED = {'__gptrget', '__gptrput'}
KEEP_SIZE = 4                                                       # sizeof(wdl_keep_t)
SWAP = re.compile(r'^\s*mov\s+ar(\d),\s*r(\d)\s*$')


def ihx_end(path):
    end = 0
    for line in open(path):
        line = line.strip()
        if not line.startswith(':'):
            continue
        n, addr, typ = int(line[1:3], 16), int(line[3:7], 16), int(line[7:9], 16)
        if typ == 0 and n:
            end = max(end, addr + n)
    return end


def main():
    build, limit, stack_min = sys.argv[1], int(sys.argv[2], 0), int(sys.argv[3], 0)
    ok = True
    end = ihx_end(os.path.join(build, 'fw.ihx'))
    print('code ends at 0x%04X (%d bytes): %d bytes free below the settings area at 0x%04X' % (end, end, limit - end, limit))
    if end > limit:
        print('error: the image reaches the settings (EEPROM) area')
        ok = False
    mem = os.path.join(build, 'fw.mem')
    st = re.search(r'with (\d+) bytes available', open(mem).read()) if os.path.exists(mem) else None
    if not st:
        print('error: no stack figure in %s' % mem)
        ok = False
    else:
        print('stack room %s bytes (at least %d)' % (st.group(1), stack_min))
        if int(st.group(1)) < stack_min:
            print('error: the internal RAM grew and took room from the stack')
            ok = False
    mp = os.path.join(build, 'fw.map')
    hooks = re.findall(r'^\s*C:\s+[0-9A-F]+\s+(_+sdcc_external_startup)\s+(\S+)', open(mp).read(), re.M) if os.path.exists(mp) else []
    if not hooks or any(mod != 'hal' for _, mod in hooks):
        print("error: the reset hook linked is %s, not hal.c's (build with SDCC 4.3 or later, see Dockerfile)" % (hooks or 'none'))
        ok = False
    keep = re.search(r'^_keep\s*=\s*0x([0-9a-fA-F]+)', open(os.path.join(build, 'hal.asm')).read(), re.M)
    if not keep:
        print('error: hal.asm has no absolute _keep (the watchdog loop count, hal.c)')
        ok = False
    else:
        ka = int(keep.group(1), 16)
        sym = dict((n, int(v, 16)) for v, n in re.findall(r'^\s*C:\s+([0-9A-F]+)\s+([sl]_(?:XSEG|PSEG|XISEG))\s*$', open(mp).read(), re.M))
        for area in ('XSEG', 'PSEG', 'XISEG'):
            s, n = sym.get('s_' + area), sym.get('l_' + area)
            if s is None or n is None:
                print('error: no s_/l_%s in fw.map' % area)
                ok = False
            elif n and s < ka + KEEP_SIZE and ka < s + n:
                print('error: the watchdog loop count at 0x%04X lies in %s (0x%04X-0x%04X), which the C startup writes' % (ka, area, s, s + n - 1))
                ok = False
        print('watchdog loop count at 0x%04X: XSEG ends at 0x%04X' % (ka, sym.get('s_XSEG', 0) + sym.get('l_XSEG', 0)))
    for m in ISR_MODULES:
        asm = os.path.join(build, m + '.asm')
        if not os.path.exists(asm):
            print('error: %s missing (the interrupt check needs it)' % asm)
            ok = False
            continue
        for k, line in enumerate(open(asm), 1):
            h = re.search(r'\blcall\s+(__\w+)', line)
            if h and h.group(1) not in ALLOWED:
                print('error: %s:%d calls %s: compiler helper in a module that runs in an interrupt' % (asm, k, h.group(1)))
                ok = False
    for asm in sorted(f for f in os.listdir(build) if f.endswith('.asm')):
        lines = open(os.path.join(build, asm), errors='replace').read().splitlines()
        for k in range(len(lines) - 1):
            a, b = SWAP.match(lines[k]), SWAP.match(lines[k + 1])
            if a and b and a.groups() == b.groups()[::-1]:
                src = next((lines[j][1:].strip() for j in range(k, -1, -1) if lines[j].startswith(';\tsrc/')), '?')
                print('error: %s:%d swaps r%s and r%s with no temporary (SDCC bug, the value is lost): %s' % (asm, k + 1, a.group(1), a.group(2), src))
                ok = False
    sys.exit(0 if ok else 1)


if __name__ == '__main__':
    main()
