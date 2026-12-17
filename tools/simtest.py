#!/usr/bin/env python3
"""The charge logic on the 8051 simulator against the PC (make simtest; test/sim_chg.c says what and why).

usage: simtest.py PC_BINARY IHX OUTDIR

Runs the PC build of test/sim_chg.c (all scenarios; its exit status says whether they still reach every state), then each scenario of
the 8051 build in its own s51 (ucsim), side by side, and compares the printouts scenario by scenario.  The logs stay in OUTDIR.
Exit status 1 on any difference, a scenario that did not finish, or a PC run that failed.
"""
import os
import re
import subprocess
import sys
import time

S51 = ['s51', '-t', '8052', '-I', 'if=xram[0xffff]']
TIMEOUT = 1200          # seconds for one scenario (about 50 s each on a PC of 2026)


def sections(lines):
    """the printout between BEGIN and END -> {scenario name: [lines]}, in order; None if END never came"""
    try:
        body = lines[lines.index('BEGIN') + 1:lines.index('END')]
    except ValueError:
        return None
    out, name = {}, None
    for ln in body:
        if ln.startswith('S '):
            name = ln[2:]
            out[name] = []
        elif name is not None:
            out[name].append(ln)
    return out


def main():
    pc_bin, ihx, outdir = sys.argv[1:4]
    os.makedirs(outdir, exist_ok=True)
    t0 = time.time()

    pc = subprocess.run([os.path.abspath(pc_bin)], capture_output=True, text=True)
    with open(os.path.join(outdir, 'pc.txt'), 'w', newline='\n') as f:
        f.write(pc.stdout)
    sys.stderr.write(pc.stderr)
    if pc.returncode:
        print('simtest: the PC run failed (above): the scenarios must take the charger everywhere, or the comparison proves little')
        return 1
    want = sections(pc.stdout.splitlines())
    names = list(want)

    runs = []
    for n, name in enumerate(names, 1):
        log = open(os.path.join(outdir, '51_%d_%s.log' % (n, name)), 'w+', newline='\n')
        p = subprocess.Popen(S51 + [ihx], stdin=subprocess.PIPE, stdout=log, stderr=subprocess.STDOUT, text=True)
        p.stdin.write('set mem xram 0xfffe %d\nrun\nquit\n' % n)
        p.stdin.close()
        runs.append((name, p, log))

    bad = 0
    passes = 0
    for name, p, log in runs:
        try:
            p.wait(timeout=max(1, TIMEOUT - (time.time() - t0)))
        except subprocess.TimeoutExpired:
            p.kill()
            p.wait()
        log.seek(0)
        text = log.read()
        log.close()
        got = sections(text.splitlines())
        if got is None or name not in got:
            stop = re.findall(r'^Stop at .*$', text, re.M)
            print('simtest: %s: the 8051 build did not finish (%s); log %s' % (name, stop[-1] if stop else 'timed out', log.name))
            bad += 1
            continue
        a, b = want[name], got[name]
        if a != b:
            k = next((i for i in range(min(len(a), len(b))) if a[i] != b[i]), min(len(a), len(b)))
            print('simtest: %s: the 8051 build differs from the PC from here on (pass number, hash):' % name)
            print('    PC:   %s' % (a[k] if k < len(a) else '(nothing)'))
            print('    8051: %s' % (b[k] if k < len(b) else '(nothing)'))
            if k:
                print('    (still equal at: %s)' % a[k - 1])
            ends = [(x, y) for x, y in zip(a, b) if x != y and x.lstrip().startswith('p')]
            if ends:
                print('  the ports at the end (state, fault, voltage vu, mAh, wear):')
                for x, y in ends:
                    print('    PC:  %s\n    8051:%s' % (x, y))
            print('  SDCC compiled some of the charge logic differently from gcc: a compiler fault or 16-bit int arithmetic.'
                  '  Logs: %s, %s' % (os.path.join(outdir, 'pc.txt'), log.name))
            bad += 1
            continue
        for ln in a:
            m = re.match(r'\s+end (\d+) ', ln)
            if m:
                passes += int(m.group(1))
    if bad:
        return 1
    print('simtest: %d scenarios, %d control passes: the 8051 build of the charge logic (the firmware\'s own object files) gives the '
          'same as the PC, every pass (%.0f s)' % (len(names), passes, time.time() - t0))
    return 0


if __name__ == '__main__':
    sys.exit(main())
