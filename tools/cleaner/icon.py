#!/usr/bin/env python3
# icon.py OUT.r [PREVIEW.png] : System Folder Cleaner's icon, 32x32 and 16x16, drawn point by
# point with the colours of Mac OS's 256-colour table: a Platinum folder and a broom.
import sys
from PIL import Image, ImageDraw
def draw(big):
    n = 32 if big else 16
    im = Image.new('RGBA', (n, n), (0, 0, 0, 0)); d = ImageDraw.Draw(im)
    line, face, light, shade, dark = '#333366', '#ccccff', '#ffffff', '#9999cc', '#666699'
    if big:
        # the folder: tab, back, front with its light and its shade
        d.polygon([(2, 9), (4, 7), (11, 7), (13, 9), (26, 9), (27, 10), (27, 25), (2, 25)], fill=face, outline=line)
        d.line([(3, 9), (4, 8), (11, 8)], fill=light); d.line([(3, 12), (26, 12)], fill=light); d.line([(3, 11), (26, 11)], fill=shade)
        d.line([(3, 13), (3, 24)], fill=light); d.line([(4, 24), (26, 24)], fill=shade); d.line([(26, 13), (26, 24)], fill=shade)
        d.line([(3, 26), (28, 26)], fill='#999999'); d.line([(28, 11), (28, 26)], fill='#999999')
        # the broom, across it: handle, band, straw
        for i in range(15):
            d.point((29 - i, 2 + i), fill='#996633'); d.point((30 - i, 2 + i), fill='#cc9966'); d.point((28 - i, 2 + i), fill='#330000'); d.point((31 - i, 2 + i) if i else (31, 2), fill='#330000')
        d.polygon([(12, 16), (16, 20), (15, 21), (11, 17)], fill='#cc3333', outline='#660000')
        d.polygon([(10, 17), (15, 22), (12, 29), (3, 21)], fill='#ffcc66', outline='#663300')
        for a, b in (((9, 19), (5, 21)), ((10, 20), (7, 23)), ((12, 21), (9, 25)), ((13, 22), (11, 27))):
            d.line([a, b], fill='#cc9933')
        d.line([(10, 18), (6, 21)], fill='#ffff99')
    else:
        d.polygon([(1, 5), (2, 4), (5, 4), (6, 5), (13, 5), (13, 12), (1, 12)], fill=face, outline=line)
        d.line([(2, 6), (12, 6)], fill=light); d.line([(2, 11), (12, 11)], fill=shade)
        for i in range(7):
            d.point((15 - i, 1 + i), fill='#cc9966'); d.point((14 - i, 1 + i), fill='#663300')
        d.polygon([(6, 8), (8, 10), (6, 14), (2, 10)], fill='#ffcc66', outline='#663300'); d.line([(7, 8), (8, 9)], fill='#cc3333')
    return im
def index(p):		# Mac OS's 'clut' 8: the 6 x 6 x 6 cube downwards, then greys
    r, g, b = p[:3]
    if (r, g, b) == (0, 0, 0): return 255
    assert not (r % 51 or g % 51 or b % 51), p
    return (5 - r // 51) * 36 + (5 - g // 51) * 6 + 5 - b // 51
def hexes(b): return '\n'.join('\t$"%s"' % b[i:i + 16].hex().upper() for i in range(0, len(b), 16))
def res(im, one, eight):
    n = im.size[0]; px = im.load(); bits = bytearray(); mask = bytearray(); col = bytearray()
    for y in range(n):
        for x in range(0, n, 8):
            k = m = 0
            for i in range(8):
                p = px[x + i, y]; k = k << 1 | (p[3] > 0 and sum(p[:3]) < 330); m = m << 1 | (p[3] > 0)
            bits.append(k); mask.append(m)
        for x in range(n): col.append(index(px[x, y]) if px[x, y][3] else 0)
    return "data '%s' (128) {\n%s\n};\n" % (one, hexes(bytes(bits + mask))) + "data '%s' (128) {\n%s\n};\n" % (eight, hexes(bytes(col)))
a, b = draw(True), draw(False)
open(sys.argv[1], 'w').write("/* The icon: made by icon.py, not by hand */\n" + res(a, 'ICN#', 'icl8') + res(b, 'ics#', 'ics8'))
if len(sys.argv) > 2:
    s = Image.new('RGB', (32 * 12 + 16 * 12 + 96, 32 * 12 + 24), '#dddddd')
    for im, x, k in ((a, 12, 12), (b, 32 * 12 + 24, 12), (a, 32 * 12 + 24, 1), (b, 32 * 12 + 70, 1)):
        q = im.resize((im.size[0] * k, im.size[1] * k), Image.NEAREST); s.paste(q, (x, 12 if k > 1 else 260), q)
    s.save(sys.argv[2])
