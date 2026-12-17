# /// script
# requires-python = ">=3.10"
# dependencies = ["pillow"]
# ///
"""One picture of every candidate of the font-test firmware, labelled, to look at on a phone: the pictures the build renders
(docs/screens_custom/custom_fonttest_*.png, the firmware's own drawing code on the PC) at 3x, with the descriptions from
src/fonttest_fonts.h.

  uv run --script tools/fonttest_sheet.py OUT.png"""
import os, re, sys
from PIL import Image, ImageDraw, ImageFont

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
SHOTS = os.path.join(ROOT, 'docs', 'screens_custom')
SCALE, PAD, CAP = 3, 24, 80
W, H = 160 * SCALE, 80 * SCALE


def font(size):
    for name in ('DejaVuSans.ttf', 'arial.ttf'):
        try:
            return ImageFont.truetype(name, size)
        except OSError:
            pass
    return ImageFont.load_default(size)


def shot(name):
    im = Image.open(os.path.join(SHOTS, name + '.png')).convert('RGB')
    return im.resize((160, 80), Image.NEAREST).resize((W, H), Image.NEAREST)     # the renders are 5x: back to pixels, then 3x


def main():
    if len(sys.argv) != 2:
        sys.exit(__doc__)
    desc = {}                                       # "V4" -> ("T18B", "Terminus Bold 18 ...")
    for m in re.finditer(r'^/\* ([VL]\d) (\S+): (.*?)(?:: src/font\.c)? \*/$', open(os.path.join(ROOT, 'src', 'fonttest_fonts.h')).read(), re.M):
        desc[m.group(1)] = (m.group(2), m.group(3))
    tiles = []                                      # (section title or None, image name, caption line 1, line 2)
    for tag in sorted(k for k in desc if k[0] == 'V'):
        tiles.append(('Voltage fonts (line 2 in L2 T12B)', 'custom_fonttest_%s_%s' % (tag.lower(), desc[tag][0].lower()),
                      '%s  %s' % (tag, desc[tag][0]), desc[tag][1]))
    for tag in sorted(k for k in desc if k[0] == 'L'):
        tiles.append(('Line-2 fonts (voltage in V3 HAND)', 'custom_fonttest_%s_%s' % (tag.lower(), desc[tag][0].lower()),
                      '%s  %s' % (tag, desc[tag][0]), desc[tag][1]))
    last = 'Texts change every 2 s.  Header: V font | line-2 font | V, dot: + on, - off, ! no room'
    tiles.append((last, 'custom_fonttest_start', 'Start: V1 + L1 = the screen now', 'the texts of the first 2 s'))
    tiles.append((last, 'custom_fonttest_slot1', 'V3 + L2, the next 2 s', 'the REPLACE label, LIMIT, OVER CUR'))

    big, small, head = font(26), font(19), font(24)
    cols = 2
    rows = []                                       # (section title if the row starts one, tiles)
    for t in tiles:
        if not rows or rows[-1][1][0][0] != t[0]:
            rows.append((t[0], [t]))
        elif len(rows[-1][1]) == cols:
            rows.append((None, [t]))
        else:
            rows[-1][1].append(t)
    heights = [(40 if s else 0) + CAP + H + PAD for s, _ in rows]
    sheet = Image.new('RGB', (cols * W + (cols + 1) * PAD, sum(heights) + PAD + 50), (40, 40, 40))
    d = ImageDraw.Draw(sheet)
    d.text((PAD, PAD), 'WhoopStor 3 font test: pick a voltage font (V1..V%d) and a line-2 font (L1..L%d)'
           % (sum(k[0] == 'V' for k in desc), sum(k[0] == 'L' for k in desc)), fill=(255, 255, 255), font=head)
    y = PAD + 50
    for s, row in rows:
        if s:
            d.text((PAD, y + 6), s, fill=(255, 210, 80), font=small)
            y += 40
        for i, (_, name, c1, c2) in enumerate(row):
            x = PAD + i * (W + PAD)
            d.text((x, y), c1, fill=(255, 255, 255), font=big)
            words, line, ly = c2.split(), '', y + 30                      # the description, wrapped to the picture's width
            for wd in words + [None]:
                if wd is not None and d.textlength((line + ' ' + wd).strip(), font=small) <= W:
                    line = (line + ' ' + wd).strip()
                    continue
                d.text((x, ly), line, fill=(190, 190, 190), font=small)
                ly += 23
                line = wd or ''
            sheet.paste(shot(name), (x, y + CAP))
        y += CAP + H + PAD
    sheet.save(sys.argv[1])
    print('wrote %s (%dx%d)' % (sys.argv[1], sheet.width, sheet.height))


main()
