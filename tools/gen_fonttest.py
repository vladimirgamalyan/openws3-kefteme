# /// script
# requires-python = ">=3.10"
# ///
"""The candidate fonts of the font-test firmware (src/fonttest.c, build option FONT_TEST) -> src/fonttest_fonts.h.
Only the glyphs the port cells need: the voltage fonts "0123456789.V"; the line-2 fonts the digits and the letters and signs of the
texts that line can show (TEXTS, from src/ui.c: 20 letters, no G J Q X Y Z).  The firmware's own 5x7 is not copied: the test draws it
with lcd_text.

  uv run --script tools/gen_fonttest.py [TERMINUS_DIR SPLEEN_DIR]

TERMINUS_DIR / SPLEEN_DIR hold the BDF files of Terminus 4.49.1 and Spleen 2.1.0 (default: ../notes/fonts/dl/x/..., outside the
repository).  Not run by the Makefile: the generated file is kept in src/.
Fonts: Terminus Font, (c) Dimitar Toshkov Zhekov, SIL Open Font License 1.1; Spleen, (c) Frederic Cambus, BSD 2-Clause; the 5x7 font
(tools/font5x7.txt) and the hand-drawn digits below are this project's own."""
import os, sys

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.dirname(HERE)
sys.path.insert(0, HERE)
from gen_font import glyphs as glyphs5x7          # tools/font5x7.txt

VSET = '0123456789.V'
# what the line under the voltage can show (src/ui.c element(): NAME, FNAME, the count, the wear estimate, the currents), worst cases
TEXTS = ['0.60A', '>0.6A', 'TEST', 'REST', 'DONE', 'BLEED', 'ERROR', 'WAIT', 'OVER CUR', 'OVERVOLT', 'LOW VOLT', 'TIMEOUT', 'PRE TIME',
         'BLD TIME', 'OFF', 'LIMIT', '+999 MAH', '-123 MAH', 'OK', 'REPLACE', 'CAP 255%', '999 MOHM']
LSET = ''.join(sorted(set(''.join(TEXTS)) - set(' 0123456789'), key=lambda c: (not c.isalpha(), c))) + '0123456789'
CELL_H = 28                                         # layout.h UI_CELL_H


def load_bdf(path):
    """{char: (set of (x, y) ink pixels, y from the top of the ascent; advance)} of the ASCII glyphs"""
    g, cur, rows, asc = {}, None, None, 0
    for line in open(path, encoding='latin-1'):
        p = line.split()
        if not p:
            continue
        k = p[0]
        if k == 'FONT_ASCENT':
            asc = int(p[1])
        elif k == 'ENCODING':
            cur = {'enc': int(p[1])}
        elif k == 'DWIDTH' and cur is not None:
            cur['dw'] = int(p[1])
        elif k == 'BBX' and cur is not None:
            cur['bbx'] = tuple(map(int, p[1:5]))
        elif k == 'BITMAP' and cur is not None:
            rows = []
        elif k == 'ENDCHAR':
            w, h, xo, yo = cur['bbx']
            px = set()
            for r, hx in enumerate(rows):
                v, nb = int(hx, 16), len(hx) * 4
                for c in range(w):
                    if v >> (nb - 1 - c) & 1:
                        px.add((xo + c, asc - (yo + h) + r))
            if 0 <= cur['enc'] < 128:
                g[chr(cur['enc'])] = (px, cur['dw'])
            cur = rows = None
        elif rows is not None:
            rows.append(k)
    return g


def from_5x7(bold=False):
    g = {}
    for ch, rows in glyphs5x7().items():
        px = {(x, y) for y, r in enumerate(rows) for x, v in enumerate(r) if v == '#'}
        if bold:                                    # each pixel doubled to the right: 6 x 7, two-pixel strokes
            px |= {(x + 1, y) for x, y in px}
        g[ch] = (px, 6)
    return g


# An original bold set, 7 x 14, two-pixel strokes (drawn for this project, first in notes/fonts/tool/mockup.py, mock-up C)
HAND = {
 '0': ".#####. ####### ##...## ##...## ##...## ##...## ##...## ##...## ##...## ##...## ##...## ##...## ####### .#####.",
 '1': "...##.. ..###.. .####.. ##.##.. ...##.. ...##.. ...##.. ...##.. ...##.. ...##.. ...##.. ...##.. ####### #######",
 '2': ".#####. ####### ##...## .....## .....## ....### ...###. ..###.. .###... ###.... ##..... ##..... ####### #######",
 '3': ".#####. ####### ##...## .....## .....## ..####. ..####. .....## .....## .....## .....## ##...## ####### .#####.",
 '4': "....##. ...###. ..####. .##.##. ##..##. ##..##. ##..##. ####### ####### ....##. ....##. ....##. ....##. ....##.",
 '5': "####### ####### ##..... ##..... ##..... ######. ####### .....## .....## .....## .....## ##...## ####### .#####.",
 '6': ".#####. ####### ##...## ##..... ##..... ######. ####### ##...## ##...## ##...## ##...## ##...## ####### .#####.",
 '7': "####### ####### .....## .....## ....##. ....##. ...##.. ...##.. ..##... ..##... ..##... ..##... ..##... ..##...",
 '8': ".#####. ####### ##...## ##...## ##...## .#####. .#####. ##...## ##...## ##...## ##...## ##...## ####### .#####.",
 '9': ".#####. ####### ##...## ##...## ##...## ##...## ####### .###### .....## .....## .....## ##...## ####### .#####.",
 'V': "##...## ##...## ##...## ##...## ##...## ##...## ##...## .##.##. .##.##. .##.##. ..###.. ..###.. ..###.. ...#...",
 '.': "....... ....... ....... ....... ....... ....... ....... ....... ....... ....... ....... ....... ##..... ##.....",
}


def from_hand():
    return {ch: ({(x, y) for y, r in enumerate(s.split()) for x, v in enumerate(r) if v == '#'}, 8) for ch, s in HAND.items()}


def make(name, desc, src, chars, gap, sy=1, fixed=None, space=None, clip='', builtin=False):
    """A font of the glyphs `chars` (space aside): rows = the ink rows they share (the glyphs in `clip` may hang below: cut);
    fixed: every glyph that many columns from x 0, the font's own cell (the monospaced line-2 fonts, and the 5x7 as the firmware
    draws it); otherwise the digits share their ink columns (one width: the numbers do not jump) and the others are cut to their own.
    gap: blank columns after each glyph; space: the width of ' ' (adv = space + gap).  builtin: the firmware's 5x7 (font.c), drawn
    with lcd_text: no bitmaps here."""
    miss = [c for c in chars if c not in src]
    assert not miss, (name, miss)
    keep = [c for c in chars if c not in clip]
    top = min(y for c in chars for _, y in src[c][0])
    bot = max(y for c in keep for _, y in src[c][0])
    h = bot - top + 1
    digits = [c for c in chars if c.isdigit()]
    if fixed is None:
        dx0 = min(x for c in digits for x, _ in src[c][0]); dx1 = max(x for c in digits for x, _ in src[c][0])
    out = []
    for c in chars:
        px = src[c][0]
        if fixed is not None:
            x0, x1 = 0, fixed - 1
        elif c.isdigit():
            x0, x1 = dx0, dx1
        else:
            x0, x1 = min(x for x, _ in px), max(x for x, _ in px)
        w = x1 - x0 + 1
        rows = [''.join('#' if (x0 + i, top + r) in px else '.' for i in range(w)) for r in range(h)]
        out.append((c, w, rows))
    if space is None:
        space = out[0][1]
    return dict(name=name, desc=desc, h=h, sy=sy, gap=gap, space=space, glyphs=out, builtin=builtin)


def width(f, s):
    w = {c: gw for c, gw, _ in f['glyphs']}
    return sum((w[c] if c != ' ' else f['space']) + f['gap'] for c in s) - f['gap']


def nbytes(f):
    return 0 if f['builtin'] else sum((f['h'] * w + 7) // 8 for _, w, _ in f['glyphs'])


def c_font(f, tag):
    v = tag[0] == 'V'                               # a voltage font: the widths of "4.34" and "4.34V" too
    tail = '%d, %d, %d, %d, %d, %d, "%s %s"' % (f['h'], f['sy'], f['gap'], f['space'], width(f, '4.34') if v else 0,
                                               width(f, '4.34V') if v else 0, tag, f['name'])
    if f['builtin']:
        return ('/* %s %s: %s: src/font.c */\n' % (tag, f['name'], f['desc']), '    { CH_%s, 0, 0, %s },' % (tag[0], tail))
    bits = []
    for c, w, rows in f['glyphs']:
        assert f['h'] * w <= 248, (f['name'], c)       # the firmware adds up glyph sizes in 8 bits
        st = ''.join(rows).replace('#', '1').replace('.', '0')
        st = st.ljust((len(st) + 7) // 8 * 8, '0')
        b = [int(st[i:i + 8], 2) for i in range(0, len(st), 8)]
        bits.append('    %s,  /* %s */' % (', '.join('0x%02X' % v for v in b), repr(c)))
    return ('/* %s %s: %s */\n' % (tag, f['name'], f['desc'])
            + 'static const CODE uint8_t W_%s[] = { %s };\n' % (tag, ', '.join(str(w) for _, w, _ in f['glyphs']))
            + 'static const CODE uint8_t B_%s[] = {\n%s\n};\n' % (tag, '\n'.join(bits)),
            '    { CH_%s, W_%s, B_%s, %s },' % (tag[0], tag, tag, tail))


def main():
    ter = sys.argv[1] if len(sys.argv) > 1 else os.path.join(ROOT, '..', 'notes', 'fonts', 'dl', 'x', 'terminus-font-4.49.1')
    spl = sys.argv[2] if len(sys.argv) > 2 else os.path.join(ROOT, '..', 'notes', 'fonts', 'dl', 'x', 'spleen-2.1.0')
    T = lambda n: load_bdf(os.path.join(ter, 'ter-u%s.bdf' % n))
    S = lambda n: load_bdf(os.path.join(spl, 'spleen-%s.bdf' % n))
    f57, f57b = from_5x7(), from_5x7(bold=True)

    # the voltage: "4.34V" in the cell, the digits tabular, '.' (and 'V') as wide as their ink
    V = [
        make('5X7', 'the font now: 5x7 stretched 1x2 (glyph 5x14, cell 6)', f57, VSET, 1, sy=2, fixed=5, builtin=True),
        make('BOLD', 'the same 5x7 in bold (every pixel doubled to the right): 6x7 stretched 1x2', f57b, VSET, 1, sy=2),
        make('HAND', 'hand-drawn bold digits 7x14 (mock-up C)', from_hand(), VSET, 1),
        make('T18B', 'Terminus Bold 18 (ter-u18b), digits 8x12', T('18b'), VSET, 1),
        make('T22B', 'Terminus Bold 22 (ter-u22b), digits 9x14', T('22b'), VSET, 2),
        make('S16', 'Spleen 8x16, digits 7x10 (mock-up B)', S('8x16'), VSET, 1),
        make('S24', 'Spleen 12x24, digits 10x15', S('12x24'), VSET, 2),
        make('T28B', 'Terminus Bold 28 (ter-u28b), digits 11x18: the largest', T('28b'), VSET, 2),
    ]
    # line 2: up to 8 characters ("OVERVOLT", "+412 MAH"), monospaced
    L = [
        make('5X7', 'the font now: 5x7 (cell 6x8)', f57, LSET, 1, fixed=5, space=5, builtin=True),
        make('T12B', 'Terminus Bold 12 (ter-u12b), 5x8 bold, cell 6', T('12b'), LSET, 0, fixed=6, space=6, clip='Q'),
        make('S12', 'Spleen 6x12, 5x8, cell 6', S('6x12'), LSET, 0, fixed=6, space=6, clip='Q'),
        make('S8', 'Spleen 5x8, 4x6, cell 5: the smallest', S('5x8'), LSET, 0, fixed=5, space=5, clip='Q'),
    ]
    lmax = max(f['h'] * f['sy'] for f in L)
    total = 0
    for i, f in enumerate(V):
        hv = f['h'] * f['sy']
        print('V%d %-5s h %2d  "4.34V" %2d px  "4.34" %2d px  +dot %2d px  %4d B  %s'
              % (i + 1, f['name'], hv, width(f, '4.34V'), width(f, '4.34'), width(f, '4.34V') + 11, nbytes(f), f['desc']))
        assert hv + lmax <= CELL_H - 1, f['name']
        assert width(f, '4.34') <= 50, f['name']
        total += nbytes(f)
    for i, f in enumerate(L):
        print('L%d %-5s h %2d  "OVERVOLT" %2d px  "+412 MAH" %2d px  %4d B  %s'
              % (i + 1, f['name'], f['h'] * f['sy'], width(f, 'OVERVOLT'), width(f, '+412 MAH'), nbytes(f), f['desc']))
        assert all(width(f, t) <= 48 for t in TEXTS), f['name']      # from x 3, as the line now
        total += nbytes(f)
    print('bitmaps %d bytes' % total)

    defs, vrows, lrows = [], [], []
    for i, f in enumerate(V):
        d, r = c_font(f, 'V%d' % (i + 1)); defs.append(d); vrows.append(r)
    for i, f in enumerate(L):
        d, r = c_font(f, 'L%d' % (i + 1)); defs.append(d); lrows.append(r)
    # the rows in the cell of each pair of fonts: the free height shared above, between and below (between at least 1); 5x7 + 5x7
    # gives the main screen's 2, 3, 2.  VY the voltage's top, LY the line's, S1 the row past the line's paint (one more row below it
    # when there is room); DY the dot's top below the voltage's (as now: 2 px on a 14 px voltage)
    vy, ly, s1 = [], [], []
    for fv in V:
        for fl in L:
            hv, lh = fv['h'] * fv['sy'], fl['h'] * fl['sy']
            fr = CELL_H - hv - lh
            top = fr // 3 or (1 if fr >= 2 else 0)
            bot = min(top, fr - top - 1)
            vy.append(top); ly.append(fr - bot + hv); s1.append(fr - bot + hv + lh + (1 if bot else 0))
            assert fr >= 1 and s1[-1] <= CELL_H, (fv['name'], fl['name'])
    dy = [(f['h'] * f['sy'] - 6) // 3 for f in V]
    tab = lambda n, a: 'static const CODE uint8_t %s[] = { %s };\n' % (n, ', '.join(map(str, a)))
    text = ('/* GENERATED by tools/gen_fonttest.py - do not edit.  Included only by src/fonttest.c (the font-test firmware).\n'
            ' * Each font: its glyphs in order, their widths, their bitmaps (each a stream of width x rows bits, row by row, the first in the\n'
            ' * top bit of its first byte; none: the firmware\'s 5x7, lcd_text), then rows, vertical stretch, the gap after a glyph, the width of a space, the\n'
            ' * widths of "4.34" and "4.34V" (voltage fonts), the name for the header.\n'
            ' * Terminus Font (c) Dimitar Toshkov Zhekov, SIL Open Font License 1.1; Spleen (c) Frederic Cambus, BSD 2-Clause; the 5x7\n'
            ' * and the hand-drawn digits are this project\'s own. */\n'
            '#define FT_NV %d\n#define FT_NL %d\n\n' % (len(V), len(L))
            + 'static const CODE char CH_V[] = "%s";      /* the glyphs of the voltage fonts */\n' % VSET
            + 'static const CODE char CH_L[] = "%s";      /* of the line-2 fonts (a space is blank) */\n\n' % LSET
            + '\n'.join(defs)
            + '\nstatic const CODE ft_font_t FT_V[FT_NV] = {\n%s\n};\n' % '\n'.join(vrows)
            + 'static const CODE ft_font_t FT_L[FT_NL] = {\n%s\n};\n' % '\n'.join(lrows)
            + '\n/* the rows in the cell, by voltage font * FT_NL + line-2 font, and the dot\'s by voltage font (tools/gen_fonttest.py) */\n'
            + tab('VY', vy) + tab('LY', ly) + tab('S1', s1) + tab('DY', dy))
    with open(os.path.join(ROOT, 'src', 'fonttest_fonts.h'), 'w', newline='\n') as fh:
        fh.write(text)
    print('wrote src/fonttest_fonts.h')


if __name__ == '__main__':
    main()
