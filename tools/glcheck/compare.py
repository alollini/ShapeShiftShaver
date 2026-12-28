#!/usr/bin/env python3
"""compare.py WITNESS OURS [SHEET.ppm]: GLCheck's pictures of two runs, scene by scene (ShapeShiftShaver r87).
For each scene: points that differ by more than 8 levels, those with no such point beside them either (an edge
moved by one point is no fault), the mean of the difference; then whether the screen showed what was read back.
SHEET: the pictures side by side (witness, ours, difference), 6 scenes a row."""
import glob, os, sys

def ppm(path):
    with open(path, 'rb') as f:
        d = f.read()
    head = d.split(None, 4)
    w, h = int(head[1]), int(head[2])
    return w, h, d[-w * h * 3:]

def far(a, b, i, by):
    return any(abs(a[i + k] - b[i + k]) > by for k in range(3))

def differ(w, h, a, b, by=8):
    bad = alone = total = 0
    for y in range(h):
        for x in range(w):
            i = (y * w + x) * 3
            total += sum(abs(a[i + k] - b[i + k]) for k in range(3))
            if not far(a, b, i, by):
                continue
            bad += 1
            near = False
            for dy in (-1, 0, 1):
                for dx in (-1, 0, 1):
                    if 0 <= x + dx < w and 0 <= y + dy < h:
                        j = ((y + dy) * w + x + dx) * 3
                        near |= all(abs(a[i + k] - b[j + k]) <= by for k in range(3)) or all(abs(b[i + k] - a[j + k]) <= by for k in range(3))
            alone += not near
    return bad, alone, total / (w * h * 3.0)

one, two = sys.argv[1:3]
names = sorted(os.path.basename(p) for p in glob.glob(two + '/GL[0-9][0-9].ppm'))
print('scene    differ  (beyond an edge)  mean   screen = read back: witness, ours')
rows = []
for n in names:
    w, h, b = ppm(two + '/' + n)
    _, _, a = ppm(one + '/' + n)
    r = differ(w, h, a, b)
    s = []
    for d, p in ((one, a), (two, b)):
        t = d + '/' + n.replace('.ppm', 's.ppm')
        s.append(differ(w, h, p, ppm(t)[2], 9)[0] if os.path.exists(t) else -1)
    print('%s  %6d  %6d  %14.2f   %d, %d' % (n[:4], r[0], r[1], r[2], s[0], s[1]))
    rows.append((w, h, a, b, bytes(min(255, 4 * abs(x - y)) for x, y in zip(a, b))))
if len(sys.argv) > 3 and rows:
    w, h, per = rows[0][0], rows[0][1], 6
    out = bytearray(w * 3 * per * h * ((len(rows) + per - 1) // per) * 3 // 1)
    for i, (_, _, *three) in enumerate(rows):
        for k, p in enumerate(three):
            for y in range(h):
                o = ((i // per * h + y) * w * 3 * per + (i % per * 3 + k) * w) * 3
                out[o:o + w * 3] = p[y * w * 3:(y + 1) * w * 3]
    with open(sys.argv[3], 'wb') as f:
        f.write(b'P6\n%d %d\n255\n' % (w * 3 * per, len(out) // (w * 9 * per)) + out)
