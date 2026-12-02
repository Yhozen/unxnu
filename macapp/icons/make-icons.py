#!/usr/bin/env python3
# SPDX-License-Identifier: MIT
# Copyright 2026 Gabriel Perez
# Draws the desktop's Dock icons (original artwork) at 4x and downsamples to 48x48 ARGB8888 → icons.c.
# Text uses Geist / Geist Mono (OFL, demo/web/fonts).   make-icons.py OUT.c [PREVIEW.png]
import sys, os
from PIL import Image, ImageDraw, ImageFilter, ImageFont, ImageChops
S, N = 4, 48
Z = S * N
here = os.path.dirname(os.path.abspath(__file__))
FONT = os.path.join(here, '../../demo/web/fonts/Geist.ttf'); MONO = os.path.join(here, '../../demo/web/fonts/GeistMono.ttf')
def font(path, px, wght=None):
    f = ImageFont.truetype(path, px)
    if wght:
        try: f.set_variation_by_axes([wght])
        except Exception: pass
    return f
def hexc(c, a=255): return ((c >> 16) & 255, (c >> 8) & 255, c & 255, a)
def vgrad(c1, c2, size=Z):
    g = Image.new('RGBA', (1, size))
    for y in range(size):
        t = y / (size - 1); g.putpixel((0, y), tuple(int(a + (b - a) * t) for a, b in zip(hexc(c1), hexc(c2))))
    return g.resize((size, size))
M = 2 * S; R = 10 * S   # squircle margin and radius
def plate(c1, c2):
    """the icon body: a rounded square with a vertical gradient, a soft drop shadow and a top highlight"""
    im = Image.new('RGBA', (Z, Z), (0, 0, 0, 0))
    sh = Image.new('L', (Z, Z), 0); ImageDraw.Draw(sh).rounded_rectangle((M, M + 2 * S, Z - M, Z - M + 2 * S), R, fill=90)
    sh = sh.filter(ImageFilter.GaussianBlur(2.5 * S)); im.paste((0, 0, 0, 255), (0, 0), sh)
    mask = Image.new('L', (Z, Z), 0); ImageDraw.Draw(mask).rounded_rectangle((M, M, Z - M, Z - M), R, fill=255)
    im.paste(vgrad(c1, c2), (0, 0), mask)
    hl = Image.new('L', (Z, Z), 0); ImageDraw.Draw(hl).rounded_rectangle((M, M, Z - M, Z - M), R, outline=70, width=S)
    hl = ImageChops.multiply(hl, Image.linear_gradient('L').rotate(180).resize((Z, Z)))   # brighter at the top
    im.paste((255, 255, 255, 255), (0, 0), hl)
    return im, mask
def text_center(d, xy, s, f, fill):
    b = d.textbbox((0, 0), s, font=f); d.text((xy[0] - (b[0] + b[2]) / 2, xy[1] - (b[1] + b[3]) / 2), s, font=f, fill=fill)
def clip(im, mask, layer):
    a = ImageChops.multiply(layer.getchannel('A'), mask); layer.putalpha(a); return Image.alpha_composite(im, layer)
icons = {}
# Finder: a folder
im, mask = plate(0x63b3ff, 0x1d5fd6); L = Image.new('RGBA', (Z, Z)); d = ImageDraw.Draw(L)
d.rounded_rectangle((11 * S, 14 * S, 24 * S, 20 * S), 2 * S, fill=(214, 236, 255, 255))
d.rounded_rectangle((11 * S, 17 * S, 37 * S, 35 * S), 3 * S, fill=(236, 246, 255, 255))
d.rectangle((11 * S, 20 * S, 37 * S, 21 * S), fill=(190, 222, 255, 255))
icons['finder'] = clip(im, mask, L)
# Terminal: a dark window with a prompt
im, mask = plate(0x3a3a40, 0x0c0c10); L = Image.new('RGBA', (Z, Z)); d = ImageDraw.Draw(L)
d.rectangle((M, M, Z, 11 * S), fill=(80, 80, 88, 255))
for i, c in enumerate((0xff5f57, 0xfebc2e, 0x28c840)): d.ellipse(((7 + i * 4) * S, 6 * S, (9.6 + i * 4) * S, 8.6 * S), fill=hexc(c))
d.text((10 * S, 15 * S), '>_', font=font(MONO, 17 * S, 700), fill=(80, 230, 120, 255))
icons['terminal'] = clip(im, mask, L)
# Activity Monitor: a glowing line chart
im, mask = plate(0x26262c, 0x08080a); L = Image.new('RGBA', (Z, Z)); d = ImageDraw.Draw(L)
for y in (16, 24, 32): d.line((9 * S, y * S, 39 * S, y * S), fill=(255, 255, 255, 28), width=S // 2)
pts = [(9, 33), (14, 30), (18, 31), (22, 22), (26, 26), (30, 14), (34, 20), (39, 17)]
pts = [(x * S, y * S) for x, y in pts]
glow = Image.new('RGBA', (Z, Z)); ImageDraw.Draw(glow).line(pts, fill=(52, 199, 89, 255), width=4 * S, joint='curve')
L = Image.alpha_composite(L, glow.filter(ImageFilter.GaussianBlur(2 * S)))
ImageDraw.Draw(L).line(pts, fill=(120, 255, 150, 255), width=int(1.8 * S), joint='curve')
icons['activity'] = clip(im, mask, L)
# Calculator: keys
im, mask = plate(0x5a5a60, 0x2a2a2e); L = Image.new('RGBA', (Z, Z)); d = ImageDraw.Draw(L)
d.rounded_rectangle((9 * S, 8 * S, 39 * S, 16 * S), 2 * S, fill=(20, 22, 24, 255))
d.text((37 * S, 9 * S), '42', font=font(FONT, 7 * S, 500), fill=(255, 255, 255, 255), anchor='ra')
for r in range(3):
    for c in range(3):
        x, y = 9 + c * 8, 19 + r * 7; col = (255, 159, 10, 255) if c == 2 else (150, 150, 156, 255)
        d.rounded_rectangle((x * S, y * S, (x + 6.5) * S, (y + 5.5) * S), 1.6 * S, fill=col)
d.rounded_rectangle((33 * S, 19 * S, 39 * S, 39.5 * S), 1.6 * S, fill=(255, 159, 10, 255))
icons['calculator'] = clip(im, mask, L)
# Life: a glider on a grid
im, mask = plate(0x1f8a4c, 0x063a1e); L = Image.new('RGBA', (Z, Z)); d = ImageDraw.Draw(L)
cell = 6
for gy in range(5):
    for gx in range(5): d.rounded_rectangle(((9 + gx * cell) * S, (9 + gy * cell) * S, (9 + gx * cell + 5) * S, (9 + gy * cell + 5) * S), S, fill=(255, 255, 255, 22))
for gx, gy in ((2, 0), (3, 1), (1, 2), (2, 2), (3, 2)):
    d.rounded_rectangle(((9 + gx * cell) * S, (9 + (gy + 1) * cell) * S, (9 + gx * cell + 5) * S, (9 + (gy + 1) * cell + 5) * S), S, fill=(170, 255, 190, 255))
icons['life'] = clip(im, mask, L)
# Doom: flame-lit lettering
im, mask = plate(0x2a0606, 0x050101); L = Image.new('RGBA', (Z, Z)); d = ImageDraw.Draw(L)
fire = Image.new('L', (Z, Z), 0); ImageDraw.Draw(fire).ellipse((4 * S, 26 * S, 44 * S, 60 * S), fill=200)
L.paste((255, 70, 0, 255), (0, 0), fire.filter(ImageFilter.GaussianBlur(6 * S)))
tm = Image.new('L', (Z, Z), 0); text_center(ImageDraw.Draw(tm), (Z / 2, Z / 2 - 1 * S), 'DOOM', font(FONT, 11.5 * S, 900), 255)
tg = vgrad(0xffe27a, 0xd8240c); sh2 = Image.new('RGBA', (Z, Z), (0, 0, 0, 0)); sh2.paste((0, 0, 0, 200), (0, S), tm)
L = Image.alpha_composite(L, sh2.filter(ImageFilter.GaussianBlur(S))); L.paste(tg, (0, 0), tm)
icons['doom'] = clip(im, mask, L)
# Sketch: a pencil and a stroke
im, mask = plate(0xb69cff, 0x5b21d6); L = Image.new('RGBA', (Z, Z)); d = ImageDraw.Draw(L)
d.line([(10 * S, 36 * S), (16 * S, 30 * S), (22 * S, 34 * S), (27 * S, 29 * S)], fill=(255, 214, 10, 255), width=2 * S, joint='curve')
P = Image.new('RGBA', (Z, Z)); dp = ImageDraw.Draw(P)
dp.rectangle((22 * S, 4 * S, 28 * S, 30 * S), fill=(255, 255, 255, 255)); dp.rectangle((22 * S, 4 * S, 28 * S, 8 * S), fill=(255, 140, 170, 255))
dp.polygon([(22 * S, 30 * S), (28 * S, 30 * S), (25 * S, 37 * S)], fill=(250, 220, 180, 255)); dp.polygon([(24 * S, 34.7 * S), (26 * S, 34.7 * S), (25 * S, 37 * S)], fill=(40, 40, 40, 255))
P = P.rotate(-40, center=(25 * S, 22 * S), resample=Image.BICUBIC, translate=(4 * S, 0))
icons['sketch'] = clip(im, mask, Image.alpha_composite(L, P))
# About: a chip
im, mask = plate(0xe6e6ea, 0x9a9aa2); L = Image.new('RGBA', (Z, Z)); d = ImageDraw.Draw(L)
for i in range(4):
    for k in (12, 35): d.rectangle(((16 + i * 5) * S, k * S, (18 + i * 5) * S, (k + 1.5) * S), fill=(70, 70, 76, 255)); d.rectangle((k * S, (16 + i * 5) * S, (k + 1.5) * S, (18 + i * 5) * S), fill=(70, 70, 76, 255))
d.rounded_rectangle((14 * S, 14 * S, 34 * S, 34 * S), 3 * S, fill=(44, 44, 50, 255))
text_center(d, (24 * S, 23.5 * S), 'XNU', font(FONT, 6.5 * S, 700), (230, 230, 236, 255))
icons['about'] = clip(im, mask, L)

out = ['/* generated by make-icons.py: the Dock icons, 48x48 ARGB8888 (original artwork; text in Geist, OFL) */', '#include <stdint.h>']
prev = Image.new('RGBA', (N * len(icons) + 8 * (len(icons) + 1), N + 16), (70, 60, 110, 255))
for i, (k, im) in enumerate(icons.items()):
    sm = im.resize((N, N), Image.LANCZOS); prev.alpha_composite(sm, (8 + i * (N + 8), 8))
    raw = sm.tobytes(); px = [(raw[j + 3] << 24) | (raw[j] << 16) | (raw[j + 1] << 8) | raw[j + 2] for j in range(0, len(raw), 4)]
    out.append(f'const uint32_t icon_{k}[{N * N}] = {{')
    for j in range(0, len(px), 12): out.append('\t' + ', '.join(f'0x{p:08x}' for p in px[j:j + 12]) + ',')
    out.append('};')
open(sys.argv[1], 'w').write('\n'.join(out) + '\n')
if len(sys.argv) > 2: prev.resize((prev.width * 3, prev.height * 3), Image.NEAREST).save(sys.argv[2])
print('icons:', ', '.join(icons))
