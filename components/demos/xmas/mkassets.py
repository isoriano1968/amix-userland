#!/usr/bin/env python3
"""mkassets.py -- the Christmas demo's pictures, made at build time.

  mkassets.py logo SRC OUT.tga      the AMIX logo (doc/assets/amix-logo.png):
                                    cut to the lettering with a margin, at most
                                    512 wide, as a 24-bit TGA, top row first
  mkassets.py extra SRC OUT.tga     any picture for logos/ (the tribute's
                                    optional logo, a local file that is not
                                    part of the package): at most 256 pixels,
                                    32-bit TGA with its transparency
  mkassets.py icons DIR             the CDE icons Xmas.{l,m,t}.pm (48, 32, 16):
                                    a small Christmas tree drawn here
"""
import math
import sys
from PIL import Image, ImageDraw

CHARS = "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789#$%&*+@"


def tga(im, out):
    """uncompressed true colour, origin top left (descriptor bit 5)"""
    alpha = im.mode == "RGBA"
    w, h = im.size
    head = bytes([0, 0, 2, 0, 0, 0, 0, 0, 0, 0, 0, 0, w & 255, w >> 8, h & 255, h >> 8,
                  32 if alpha else 24, (8 if alpha else 0) | 0x20])
    data = bytearray()
    for p in im.getdata():
        data += bytes([p[2], p[1], p[0]] + ([p[3]] if alpha else []))
    with open(out, "wb") as f:
        f.write(head + data)


def logo(src, out):
    im = Image.open(src).convert("RGB")
    w, h = im.size
    bg = im.getpixel((2, 2))
    xs, ys = [], []
    for y in range(h):
        for x in range(w):
            p = im.getpixel((x, y))
            if sum(abs(p[i] - bg[i]) for i in range(3)) > 60:
                xs.append(x)
                ys.append(y)
    m = int(0.06 * (max(xs) - min(xs)))
    box = (max(0, min(xs) - m), max(0, min(ys) - m), min(w, max(xs) + m + 1), min(h, max(ys) + m + 1))
    im = im.crop(box)
    if im.size[0] > 512:
        im = im.resize((512, round(im.size[1] * 512 / im.size[0])), Image.LANCZOS)
    tga(im, out)
    print("%s: %dx%d" % (out, im.size[0], im.size[1]))


def extra(src, out):
    im = Image.open(src).convert("RGBA")
    im.thumbnail((256, 256), Image.LANCZOS)
    tga(im, out)
    print("%s: %dx%d" % (out, im.size[0], im.size[1]))


def tree(n):
    """a tree with a star and baubles, drawn at 4x and scaled down"""
    s = n * 4
    im = Image.new("RGBA", (s, s), (0, 0, 0, 0))
    d = ImageDraw.Draw(im)
    cx = s / 2
    d.rectangle([cx - s * 0.06, s * 0.80, cx + s * 0.06, s * 0.95], fill=(110, 62, 28, 255))
    for k, (top, bot, half) in enumerate(((0.12, 0.42, 0.22), (0.26, 0.62, 0.32), (0.42, 0.84, 0.42))):
        d.polygon([(cx, s * top), (cx + s * half, s * bot), (cx - s * half, s * bot)], fill=(22, 120 + 15 * k, 48, 255))
        d.line([(cx - s * half, s * bot), (cx + s * half, s * bot)], fill=(235, 240, 255, 255), width=max(2, s // 40))
    for i, (x, y, c) in enumerate(((0.44, 0.36, (230, 30, 30)), (0.58, 0.52, (250, 200, 40)),
                                   (0.38, 0.70, (60, 110, 240)), (0.62, 0.76, (230, 30, 30)),
                                   (0.50, 0.60, (250, 250, 255)))):
        r = s * 0.035
        d.ellipse([s * x - r, s * y - r, s * x + r, s * y + r], fill=c + (255,))
    r = s * 0.09
    pts = []
    for k in range(10):
        a = k * math.pi / 5
        rr = r if k % 2 == 0 else r * 0.45
        pts.append((cx + math.sin(a) * rr, s * 0.11 - math.cos(a) * rr))
    d.polygon(pts, fill=(255, 215, 60, 255))
    return im.resize((n, n), Image.LANCZOS)


def xpm(im, name, path):
    n = im.size[0]
    alpha = im.getchannel("A")
    pal = im.convert("RGB").quantize(colors=24)
    rgb = pal.getpalette()
    rows, used = [], {}
    for y in range(n):
        row = ""
        for x in range(n):
            if alpha.getpixel((x, y)) < 128:
                row += " "
                used[" "] = "None"
                continue
            i = pal.getpixel((x, y))
            c = CHARS[i]
            used[c] = "#%02x%02x%02x" % tuple(rgb[3 * i:3 * i + 3])
            row += c
        rows.append(row)
    with open(path, "w") as f:
        f.write('/* XPM */\nstatic char * %s[] = {\n"%d %d %d 1",\n' % (name, n, n, len(used)))
        for c in sorted(used):
            f.write('"%s c %s",\n' % (c, used[c]))
        f.write(",\n".join('"%s"' % r for r in rows) + "};\n")


def icons(d):
    for n, s in ((48, "l"), (32, "m"), (16, "t")):
        xpm(tree(n), "Xmas_" + s, "%s/Xmas.%s.pm" % (d, s))
    print("%s: Xmas.{l,m,t}.pm" % d)


if len(sys.argv) >= 3 and sys.argv[1] == "logo":
    logo(sys.argv[2], sys.argv[3])
elif len(sys.argv) >= 3 and sys.argv[1] == "extra":
    extra(sys.argv[2], sys.argv[3])
elif len(sys.argv) >= 3 and sys.argv[1] == "icons":
    icons(sys.argv[2])
else:
    sys.exit(__doc__)
