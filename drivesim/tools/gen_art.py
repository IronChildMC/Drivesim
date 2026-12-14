#!/usr/bin/env python3
"""Generates ICON0.PNG (144x80) and PIC1.PNG (480x272) for the PSP/PPSSPP game list.
Original artwork drawn with code: dusk sky, a road in perspective and a generic sports car from behind."""
from PIL import Image, ImageDraw, ImageFont, ImageFilter
import math, os

FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"


def lerp(a, b, t):
    return tuple(int(a[i] + (b[i] - a[i]) * t) for i in range(3))


def scene(W, H, title=True, small=False):
    S = 4                                       # supersample
    w, h = W * S, H * S
    im = Image.new("RGB", (w, h))
    d = ImageDraw.Draw(im)
    hor = int(h * 0.50)
    top, mid, low = (18, 24, 58), (200, 86, 70), (255, 176, 90)
    for y in range(hor):                        # sky gradient
        t = y / hor
        c = lerp(top, mid, t * 1.2) if t < 0.83 else lerp(mid, low, (t - 0.83) / 0.17)
        d.line([(0, y), (w, y)], fill=c)
    # sun
    sx, sy, sr = int(w * 0.70), hor - int(h * 0.02), int(h * 0.15)
    glow = Image.new("RGB", (w, h), (0, 0, 0))
    gd = ImageDraw.Draw(glow)
    gd.ellipse([sx - sr * 2, sy - sr * 2, sx + sr * 2, sy + sr * 2], fill=(90, 40, 20))
    gd.ellipse([sx - sr, sy - sr, sx + sr, sy + sr], fill=(255, 220, 140))
    glow = glow.filter(ImageFilter.GaussianBlur(h * 0.03))
    im = Image.composite(im, im, Image.new("L", (w, h), 255))
    px = im.load(); gp = glow.load()
    for y in range(0, hor):
        for x in range(w):
            r, g, b = px[x, y]; gr, gg, gb = gp[x, y]
            px[x, y] = (min(255, r + gr), min(255, g + gg), min(255, b + gb))
    d = ImageDraw.Draw(im)
    # hills
    for k, (col, amp, ph, base) in enumerate([((60, 52, 84), 0.07, 0.0, 0.0), ((34, 34, 60), 0.05, 2.0, 0.02)]):
        pts = [(0, hor + 2)]
        for x in range(0, w + 1, 8):
            u = x / w
            yy = hor - h * (0.03 + base + amp * (0.5 + 0.5 * math.sin(u * 7 + ph)) + 0.02 * math.sin(u * 19 + ph))
            pts.append((x, yy))
        pts.append((w, hor + 2))
        d.polygon(pts, fill=col)
    # ground
    d.rectangle([0, hor, w, h], fill=(28, 44, 36))
    # road in perspective (vanishing point right of centre, gentle curve)
    vx = w * 0.56
    def road_x(y, off):
        t = (y - hor) / (h - hor)
        curve = math.sin(t * 2.2) * w * 0.05 * (1 - t) ** 1.5
        return vx + curve + off * t * w * 0.52

    ys = list(range(hor, h + 1, 3))
    for i in range(len(ys) - 1):
        y0, y1 = ys[i], ys[i + 1]
        t = (y0 - hor) / (h - hor)
        shade = 52 + int(t * 14)
        l0, r0, l1, r1 = road_x(y0, -1), road_x(y0, 1), road_x(y1, -1), road_x(y1, 1)
        d.polygon([(l0, y0), (r0, y0), (r1, y1), (l1, y1)], fill=(shade, shade, shade + 4))
        # kerbs
        band = int((1 / max(t, 0.02)) * 0.6) % 2
        kc = (205, 40, 40) if band else (235, 235, 240)
        kw = 0.07
        d.polygon([(l0, y0), (road_x(y0, -1 - kw), y0), (road_x(y1, -1 - kw), y1), (l1, y1)], fill=kc)
        d.polygon([(r0, y0), (road_x(y0, 1 + kw), y0), (road_x(y1, 1 + kw), y1), (r1, y1)], fill=kc)
        # dashed centre line
        if int((1 / max(t, 0.02)) * 0.45) % 2 == 0:
            cw = 0.012
            d.polygon([(road_x(y0, -cw), y0), (road_x(y0, cw), y0), (road_x(y1, cw), y1), (road_x(y1, -cw), y1)], fill=(235, 235, 225))
    # car seen from behind (generic coupe)
    cx = road_x(h * 0.86, -0.28)
    cw, ch = w * 0.34, h * 0.30
    cy = h * 0.90
    body = (212, 36, 38)
    # shadow
    d.ellipse([cx - cw * 0.58, cy - ch * 0.10, cx + cw * 0.58, cy + ch * 0.12], fill=(14, 20, 18))
    # tyres
    for sgn in (-1, 1):
        d.rounded_rectangle([cx + sgn * cw * 0.45 - cw * 0.07, cy - ch * 0.36, cx + sgn * cw * 0.45 + cw * 0.07, cy + ch * 0.02], radius=int(cw * 0.02), fill=(14, 14, 16))
    # lower body
    d.rounded_rectangle([cx - cw * 0.5, cy - ch * 0.62, cx + cw * 0.5, cy - ch * 0.10], radius=int(cw * 0.06), fill=body)
    # cabin
    d.polygon([(cx - cw * 0.36, cy - ch * 0.60), (cx - cw * 0.27, cy - ch * 0.98), (cx + cw * 0.27, cy - ch * 0.98), (cx + cw * 0.36, cy - ch * 0.60)], fill=(160, 24, 28))
    d.polygon([(cx - cw * 0.30, cy - ch * 0.63), (cx - cw * 0.235, cy - ch * 0.92), (cx + cw * 0.235, cy - ch * 0.92), (cx + cw * 0.30, cy - ch * 0.63)], fill=(30, 38, 58))
    # spoiler
    d.rounded_rectangle([cx - cw * 0.46, cy - ch * 0.80, cx + cw * 0.46, cy - ch * 0.70], radius=int(cw * 0.01), fill=(24, 24, 28))
    for sgn in (-1, 1):
        d.rectangle([cx + sgn * cw * 0.30 - cw * 0.012, cy - ch * 0.70, cx + sgn * cw * 0.30 + cw * 0.012, cy - ch * 0.60], fill=(24, 24, 28))
    # tail lights
    for sgn in (-1, 1):
        d.rounded_rectangle([cx + sgn * cw * 0.45 - (cw * 0.16 if sgn > 0 else 0), cy - ch * 0.50,
                             cx + sgn * cw * 0.45 + (0 if sgn > 0 else cw * 0.16), cy - ch * 0.40], radius=int(cw * 0.01), fill=(255, 70, 60))
    d.rectangle([cx - cw * 0.28, cy - ch * 0.48, cx + cw * 0.28, cy - ch * 0.42], fill=(255, 90, 70))
    # plate + diffuser
    d.rectangle([cx - cw * 0.08, cy - ch * 0.36, cx + cw * 0.08, cy - ch * 0.26], fill=(235, 235, 225))
    d.rectangle([cx - cw * 0.40, cy - ch * 0.20, cx + cw * 0.40, cy - ch * 0.10], fill=(20, 20, 24))
    # exhausts
    for sgn in (-1, 1):
        d.ellipse([cx + sgn * cw * 0.22 - cw * 0.03, cy - ch * 0.22, cx + sgn * cw * 0.22 + cw * 0.03, cy - ch * 0.12], fill=(120, 120, 128))
    im = im.resize((W, H), Image.LANCZOS)
    if title:
        d = ImageDraw.Draw(im)
        if small:
            f1 = ImageFont.truetype(FONT, 17); f2 = ImageFont.truetype(FONT, 9)
            pos1, pos2 = (8, 5), (9, 26)
        else:
            f1 = ImageFont.truetype(FONT, 50); f2 = ImageFont.truetype(FONT, 17)
            pos1, pos2 = (22, 16), (25, 72)
        for dx, dy in ((2, 2), (1, 1)):
            d.text((pos1[0] + dx, pos1[1] + dy), "DRIVESIM", font=f1, fill=(0, 0, 0))
        d.text(pos1, "DRIVESIM", font=f1, fill=(255, 255, 255))
        d.text((pos2[0] + 1, pos2[1] + 1), "PSP", font=f2, fill=(0, 0, 0))
        d.text(pos2, "PSP", font=f2, fill=(255, 120, 60))
        if not small:
            d.text((pos2[0] + 52, pos2[1]), "SIMULADOR DE CONDUCCION", font=f2, fill=(255, 225, 190))
    return im


if __name__ == "__main__":
    here = os.path.dirname(os.path.abspath(__file__))
    out = os.path.dirname(here)
    scene(144, 80, small=True).save(os.path.join(out, "ICON0.PNG"), optimize=True)
    scene(480, 272, title=True).save(os.path.join(out, "PIC1.PNG"), optimize=True)
    print("ok")
