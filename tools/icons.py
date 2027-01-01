#!/usr/bin/env python3
"""Draws the icons and round shapes of the interface into romfs/icons.bin, one 256 x 128 texture of alpha values, and src/ui/icons.h."""
import math, os
root = os.path.join(os.path.dirname(os.path.abspath(__file__)), '..')
W, H = 256, 128

def arc(x, y, r, a, b, steps=14): return [(x + r * math.cos(math.radians(a + (b - a) * i / steps)), y + r * math.sin(math.radians(a + (b - a) * i / steps))) for i in range(steps + 1)]
# Lines in a square of 24, as in the design; a thickness of 0 is a filled circle.
TICK = [[(5, 12.5), (10, 17.5), (19, 6.5)]]
ICONS = [
    ('IMPORT', 18, 2.4, [[(12, 3), (12, 15)], [(7, 10), (12, 15), (17, 10)], [(4, 20), (20, 20)]]),
    ('ADD', 18, 2.4, [[(12, 5), (12, 19)], [(5, 12), (19, 12)]]),
    ('STATS', 18, 2.4, [[(5, 20), (5, 13)], [(12, 20), (12, 5)], [(19, 20), (19, 10)]]),
    ('SETTINGS', 18, 2.2, [[(4, 7), (13, 7)], [(19, 7), (20, 7)], arc(16, 7, 2.5, 0, 360), [(4, 17), (5, 17)], [(11, 17), (20, 17)], arc(8, 17, 2.5, 0, 360)]),
    ('LEFT', 18, 2.6, [[(15, 5), (8, 12), (15, 19)]]),
    ('RIGHT', 18, 2.6, [[(9, 5), (16, 12), (9, 19)]]),
    ('DOWN', 16, 2.6, [[(6, 9), (12, 15), (18, 9)]]),
    ('SMALL_LEFT', 16, 2.6, [[(15, 6), (9, 12), (15, 18)]]),
    ('SMALL_RIGHT', 16, 2.6, [[(9, 6), (15, 12), (9, 18)]]),
    ('UNDO', 18, 2.4, [[(8, 5), (4, 9), (8, 13)], [(4, 9), (14, 9)] + arc(14, 14, 5, -90, 90) + [(11, 19)]]),
    ('MORE', 18, 2.4, [[(5, 7), (19, 7)], [(5, 12), (19, 12)], [(5, 17), (19, 17)]]),
    ('SOUND', 18, 2.4, [[(5, 10), (5, 14), (9, 14), (14, 18), (14, 6), (9, 10), (5, 10)], arc(15.5, 12, 3.5, -50, 50)]),
    ('WIFI', 26, 2.4, [arc(12, 18, 11.3, -135, -45), arc(12, 18, 7, -135, -45), [(12, 18), (12, 18.1)]]),
    ('TICK', 20, 3, TICK), ('TICK_SMALL', 13, 3.5, TICK), ('TICK_BIG', 56, 3, TICK),
    ('DISC_18', 18, 0, None), ('DISC_16', 16, 0, None), ('DISC_14', 14, 0, None)]

def away(px, py, a, b):
    dx, dy = b[0] - a[0], b[1] - a[1]
    t = max(0, min(1, ((px - a[0]) * dx + (py - a[1]) * dy) / (dx * dx + dy * dy))) if dx or dy else 0
    return math.hypot(px - a[0] - t * dx, py - a[1] - t * dy)

data, x, y, row, table = bytearray(W * H), 0, 0, 0, []
for name, size, thick, lines in ICONS:
    if x + size + 1 > W: x, y, row = 0, y + row + 1, 0
    assert y + size <= H
    table.append((name, x, y, size))
    for v in range(size):
        for u in range(size):
            if lines is None: far = size / 2 - math.hypot(u + .5 - size / 2, v + .5 - size / 2)
            else: far = thick * size / 48 - min(away((u + .5) * 24 / size, (v + .5) * 24 / size, a, b) for l in lines for a, b in zip(l, l[1:])) * size / 24
            px, py = x + u, y + v
            tile = sum(((px >> i & 1) | (py >> i & 1) << 1) << 2 * i for i in range(3)) # the order of the GPU, in blocks of 8 x 8
            data[(py // 8 * (W // 8) + px // 8) * 64 + tile] = round(255 * max(0, min(1, far + .5)))
    x += size + 1; row = max(row, size)
open(os.path.join(root, 'romfs/icons.bin'), 'wb').write(data)
with open(os.path.join(root, 'src/ui/icons.h'), 'w') as f:
    f.write('// Made by tools/icons.py.\n#pragma once\n#define ICONS_W %d\n#define ICONS_H %d\nenum { %s, ICONS };\n' % (W, H, ', '.join('ICON_' + t[0] for t in table)))
    f.write('#define ICON_PLACES { %s }\n' % ', '.join('{%d, %d, %d}' % t[1:] for t in table))
