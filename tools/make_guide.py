#!/usr/bin/env python3
"""Build the screen guide (one HTML file that opens anywhere, phone included): docs/guide.src.html with every
   <img src="@NAME"> replaced by the screen NAME that build/render_screens drew (SCREENS/NAME.png, 5x), inlined at 1:1 (160 x 80;
   the page scales it up pixel-sharp), and @BUILD@ by the build number the splash shows (FW_BUILD_STR in version_build.h next to FW; "?" without FW).
   python3 tools/make_guide.py SCREENS SRC OUT [FW]"""
import base64, os, re, struct, sys, zlib

SCALE = 5      # tools/render_screens.py


def read_png(path):
    data = open(path, 'rb').read()
    if data[:8] != b'\x89PNG\r\n\x1a\n':
        sys.exit(f'{path}: not a PNG')
    pos, idat, w = 8, b'', 0
    while pos < len(data):
        n, tag = struct.unpack('>I4s', data[pos:pos + 8])
        body = data[pos + 8:pos + 8 + n]
        if tag == b'IHDR':
            w, h, depth, ctype = struct.unpack('>IIBB', body[:10])
            if depth != 8 or ctype != 2:
                sys.exit(f'{path}: not 8-bit RGB')
        elif tag == b'IDAT':
            idat += body
        pos += 12 + n
    raw, row = zlib.decompress(idat), 1 + w * 3
    rows = [raw[y * row:(y + 1) * row] for y in range(h)]
    if any(r[0] for r in rows):
        sys.exit(f'{path}: filtered rows (expected the plain PNGs of render_screens.py)')
    return w, h, [r[1:] for r in rows]


def png(w, h, rows):
    def chunk(tag, body):
        c = struct.pack('>I', len(body)) + tag + body
        return c + struct.pack('>I', zlib.crc32(tag + body) & 0xFFFFFFFF)
    raw = b''.join(b'\x00' + r for r in rows)
    return (b'\x89PNG\r\n\x1a\n' + chunk(b'IHDR', struct.pack('>IIBBBBB', w, h, 8, 2, 0, 0, 0))
            + chunk(b'IDAT', zlib.compress(raw, 9)) + chunk(b'IEND', b''))


def screen(dir_, name):
    w, h, rows = read_png(f'{dir_}/{name}.png')
    small = [b''.join(r[x * 3:x * 3 + 3] for x in range(0, w, SCALE)) for r in rows[::SCALE]]
    return 'data:image/png;base64,' + base64.b64encode(png(w // SCALE, h // SCALE, small)).decode()


def main():
    if len(sys.argv) not in (4, 5):
        sys.exit(__doc__)
    screens, src, out = sys.argv[1:4]
    page = open(src, encoding='utf-8').read()
    page = re.sub(r'src="@([a-z0-9_]+)"', lambda m: f'src="{screen(screens, m.group(1))}"', page)
    build = '?'
    if len(sys.argv) == 5:
        h = os.path.join(os.path.dirname(sys.argv[4]), 'version_build.h')
        m = re.search(r'FW_BUILD_STR "([^"]*)"', open(h, encoding='utf-8').read()) if os.path.exists(h) else None
        build = m.group(1) if m else '?'
    page = page.replace('@BUILD@', build)
    with open(out, 'w', encoding='utf-8', newline='\n') as f:
        f.write(page)
    print(f'{out}: {len(page)} bytes')


main()
