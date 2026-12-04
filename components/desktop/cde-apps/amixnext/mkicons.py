#!/usr/bin/env python3
"""mkicons.py -- amixnext's icons as CDE XPMs, large/medium/tiny (48, 32, 16):

  AmixNeXT   the application: a dark cube seen from above at an angle (our
             own drawing, no trademarked logo)
  NeXTDisk   a disk image: a grey drive with a dark front
  NeXTROM    a NeXT ROM: a chip with legs

  python3 mkicons.py           the XPMs into icons/
"""
import os

PAL = {
    '.': 'None',
    'K': '#111111',  # outline
    't': '#4A4D55',  # cube top
    'l': '#2B2D33',  # cube left
    'r': '#1C1D21',  # cube right
    'h': '#6E727C',  # top highlight
    'g': '#8E95A6', 'G': '#B8BECB', 's': '#5B6170',  # drive
    'v': '#33C24A',  # light
    'c': '#2A2F3A', 'p': '#C9A64A',  # chip, legs
}


def blank(n):
    return [['.'] * n for _ in range(n)]


def cube(n):
    g = blank(n)
    cx = n / 2.0
    a = n * 0.44          # half width
    t = n * 0.22          # top's half height
    top_y = n * 0.10
    mid_y = top_y + t
    bot_y = n * 0.92
    for y in range(n):
        for x in range(n):
            px, py = x + 0.5, y + 0.5
            dx = abs(px - cx)
            # top: a rhombus around (cx, mid_y)
            if dx / a + abs(py - mid_y) / t <= 1.0:
                g[y][x] = 'h' if py < mid_y - t * 0.3 and dx < a * 0.4 else 't'
                continue
            # sides: below the top's lower edges, down to the bottom rhombus edge
            if dx <= a:
                upper = mid_y + t * (1 - dx / a)
                lower = bot_y - t * (dx / a)
                if upper <= py <= lower:
                    g[y][x] = 'l' if px < cx else 'r'
    # outline
    out = [row[:] for row in g]
    for y in range(n):
        for x in range(n):
            if g[y][x] == '.':
                for dy, dx in ((0, 1), (1, 0), (0, -1), (-1, 0)):
                    yy, xx = y + dy, x + dx
                    if 0 <= yy < n and 0 <= xx < n and g[yy][xx] != '.':
                        out[y][x] = 'K'
                        break
    return out


def disk(n):
    g = blank(n)
    x0, x1 = int(n * 0.08), int(n * 0.92)
    y0, y1 = int(n * 0.30), int(n * 0.72)
    for y in range(y0, y1):
        for x in range(x0, x1):
            edge = y in (y0, y1 - 1) or x in (x0, x1 - 1)
            g[y][x] = 'K' if edge else ('G' if y < y0 + (y1 - y0) // 3 else 'g')
    fy = y1 - max(2, n // 8)
    for x in range(x0 + 1, x1 - 1):
        g[fy][x] = 's'
    lx = x1 - max(3, n // 6)
    for y in range(fy + 1, y1 - 1):
        g[y][lx] = 'v'
    return g


def rom(n):
    g = blank(n)
    x0, x1 = int(n * 0.22), int(n * 0.78)
    y0, y1 = int(n * 0.18), int(n * 0.82)
    for y in range(y0, y1):
        for x in range(x0, x1):
            g[y][x] = 'K' if y in (y0, y1 - 1) or x in (x0, x1 - 1) else 'c'
    step = max(2, n // 8)
    for y in range(y0 + step // 2, y1 - 1, step):
        for x in list(range(int(n * 0.06), x0)) + list(range(x1, int(n * 0.94))):
            g[y][x] = 'p'
    return g


def xpm(name, g):
    used = sorted({c for row in g for c in row})
    lines = ['/* XPM */', 'static char * %s[] = {' % name,
             '"%d %d %d 1",' % (len(g[0]), len(g), len(used))]
    lines += ['"%s c %s",' % (c, PAL[c]) for c in used]
    lines += ['"%s"%s' % (''.join(row), ',' if i < len(g) - 1 else '};') for i, row in enumerate(g)]
    return '\n'.join(lines) + '\n'


def main():
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.join(here, 'icons')
    os.makedirs(out, exist_ok=True)
    for name, fn in (('AmixNeXT', cube), ('NeXTDisk', disk), ('NeXTROM', rom)):
        for suf, n in (('l', 48), ('m', 32), ('t', 16)):
            with open(os.path.join(out, '%s.%s.pm' % (name, suf)), 'w') as f:
                f.write(xpm('%s_%s' % (name, suf), fn(n)))


if __name__ == '__main__':
    main()
