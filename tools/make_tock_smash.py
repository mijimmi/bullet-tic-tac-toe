"""Bake the knight's circle smash into the TOCK logo word.

Reads  assets/ui/logo_tock.png
Writes assets/ui/logo_tock_smashed.png  (same size, swapped in when TOCK lands)

A ring embossed into the O: a groove cel-shaded like the logo (the wall
facing the upper-left light lit, the other in shadow, a darker floor), so
it reads as pressed into the letter. Cracks run out of it across the letters,
and a few chips are knocked off the letter edges. Every
effect is masked to the word's own pixels, so nothing spills off the sprite.

    python tools/make_tock_smash.py          (needs Pillow + numpy)
"""
import math
import random
import sys
from pathlib import Path

import numpy as np
from PIL import Image, ImageDraw, ImageFilter

ROOT = Path(__file__).resolve().parent.parent
SRC = ROOT / "assets/ui/logo_tock.png"
DST = ROOT / "assets/ui/logo_tock_smashed.png"

CENTER = (237.0, 133.0)        # middle of the O, in image pixels
R_IN, R_OUT = 40.0, 66.0       # the groove the hammer's rim left: sits inside the O
LIGHT = (-0.62, -0.62, 0.48)   # from the upper left, like the logo's drop shadows
INK = (26, 16, 70)             # dark navy, the logo's shadow family
SS = 4                         # supersampling for smooth edges

random.seed(7)                 # same smash every time the script runs


def jagged(a, b, steps, jag):
    """A crack path from a to b: straight runs with a few kinks."""
    pts = [a]
    for i in range(1, steps):
        u = i / steps
        x = a[0] + (b[0] - a[0]) * u
        y = a[1] + (b[1] - a[1]) * u
        nx, ny = -(b[1] - a[1]), b[0] - a[0]
        ln = math.hypot(nx, ny) or 1.0
        off = random.uniform(-jag, jag)
        pts.append((x + nx / ln * off, y + ny / ln * off))
    pts.append(b)
    return pts


def taper_line(draw, pts, w0, w1, fill):
    n = len(pts) - 1
    for i in range(n):
        u = i / n
        w = w0 + (w1 - w0) * u
        draw.line([pts[i], pts[i + 1]], fill=fill, width=max(1, round(w * SS)))
        r = w * SS / 2
        x, y = pts[i + 1]
        draw.ellipse([x - r, y - r, x + r, y + r], fill=fill)


def main():
    base = Image.open(SRC).convert("RGBA")
    W, H = base.size
    rgb = np.asarray(base).astype(np.float32)
    alpha = rgb[:, :, 3] / 255.0
    yy, xx = np.mgrid[0:H, 0:W].astype(np.float32)
    dx, dy = xx - CENTER[0], yy - CENTER[1]
    dist = np.hypot(dx, dy)
    ang = np.arctan2(dy, dx)

    out = rgb.copy()

    # Cel-shaded groove, like the logo's flat shading: worked out on a finer
    # grid, then averaged down so the band edges are smooth but crisp.
    # Each wall of the groove faces the centre or away from it; a wall
    # facing the light (upper left) is lit, one facing away is in shadow,
    # and the flat floor between is a darker mid tone.
    f = SS
    gy2, gx2 = np.mgrid[0:H * f, 0:W * f].astype(np.float32)
    rx = (gx2 + 0.5) / f - CENTER[0]
    ry = (gy2 + 0.5) / f - CENTER[1]
    d2 = np.hypot(rx, ry) + 1e-6
    u2 = (d2 - R_IN) / (R_OUT - R_IN)
    groove2 = (u2 > 0) & (u2 < 1)
    lx, ly = LIGHT[0], LIGHT[1]
    ll = math.hypot(lx, ly)
    side = np.where(u2 < 0.5, 1.0, -1.0)            # inner wall faces out, outer wall faces in
    facing = (rx * lx + ry * ly) / (d2 * ll) * side
    floor2 = groove2 & (np.abs(u2 - 0.5) < 0.12)
    lit2 = groove2 & ~floor2 & (facing > 0.15)
    shadow2 = groove2 & ~floor2 & (facing < -0.15)
    mid2 = groove2 & ~floor2 & ~lit2 & ~shadow2

    def down(m):
        return m.reshape(H, f, W, f).mean(axis=(1, 3))[:, :, None]

    face = out[:, :, :3]
    ink_c = np.array(INK, np.float32)
    tones = (
        (down(mid2), face * 0.80),
        (down(floor2), face * 0.64),
        (down(lit2), face + (255.0 - face) * 0.40),
        (down(shadow2), face * 0.50 * 0.75 + ink_c * 0.25),
    )
    for m, tone in tones:
        face = face * (1 - m) + tone * m
    out[:, :, :3] = face

    # Ink lines: the rim of the groove, plus cracks, drawn supersampled.
    ink = Image.new("L", (W * SS, H * SS), 0)
    hi = Image.new("L", (W * SS, H * SS), 0)
    di, dh = ImageDraw.Draw(ink), ImageDraw.Draw(hi)
    cx, cy = CENTER[0] * SS, CENTER[1] * SS
    rr = (R_IN + R_OUT) / 2 * SS
    di.ellipse([cx - rr, cy - rr, cx + rr, cy + rr], outline=110, width=round(1.2 * SS))   # crease at the bottom

    for i in range(8):
        a = (i + random.uniform(-0.3, 0.3)) / 8 * 2 * math.pi
        length = random.uniform(80, 190)
        start = (CENTER[0] + math.cos(a) * (R_OUT + 3), CENTER[1] + math.sin(a) * (R_OUT + 3))
        end = (start[0] + math.cos(a) * length, start[1] + math.sin(a) * length)
        pts = [(x * SS, y * SS) for x, y in jagged(start, end, random.randint(3, 5), length * 0.12)]
        taper_line(di, pts, 4.5, 0.8, 255)
        # Light along the lower-right lip of each crack.
        taper_line(dh, [(x + 1.5 * SS, y + 1.5 * SS) for x, y in pts], 1.6, 0.4, 255)
        if random.random() < 0.6:                                   # one fork
            k = random.randint(1, len(pts) - 2)
            fa = a + random.choice((-1, 1)) * random.uniform(0.45, 0.8)
            fl = length * random.uniform(0.3, 0.5) * SS
            fork = jagged(pts[k], (pts[k][0] + math.cos(fa) * fl, pts[k][1] + math.sin(fa) * fl), 3, fl * 0.12)
            taper_line(di, fork, 2.6, 0.6, 255)
    # A few short cracks inside the ring too, from the force of it.
    for i in range(4):
        a = random.uniform(0, 2 * math.pi)
        s = (CENTER[0] + math.cos(a) * (R_IN - 3), CENTER[1] + math.sin(a) * (R_IN - 3))
        e = (CENTER[0] + math.cos(a) * random.uniform(14, 26), CENTER[1] + math.sin(a) * random.uniform(14, 26))
        taper_line(di, [(x * SS, y * SS) for x, y in jagged(s, e, 3, 4)], 2.4, 0.6, 255)

    ink = np.asarray(ink.resize((W, H), Image.LANCZOS)).astype(np.float32)[:, :, None] / 255.0
    hi = np.asarray(hi.resize((W, H), Image.LANCZOS)).astype(np.float32)[:, :, None] / 255.0
    out[:, :, :3] = out[:, :, :3] * (1 - hi * 0.55) + 255.0 * hi * 0.55
    out[:, :, :3] = out[:, :, :3] * (1 - ink) + np.array(INK, np.float32) * ink

    # Chips knocked off the letters' edges near the impact.
    solid = alpha > 0.5
    edge = solid & ~(np.roll(solid, 1, 0) & np.roll(solid, -1, 0) & np.roll(solid, 1, 1) & np.roll(solid, -1, 1))
    band = edge & (dist > R_OUT + 6) & (dist < R_OUT + 70)
    ys, xs = np.nonzero(band)
    mask = Image.new("L", (W * SS, H * SS), 0)
    dm = ImageDraw.Draw(mask)
    for j in random.sample(range(len(xs)), min(9, len(xs))):
        x, y = xs[j] * SS, ys[j] * SS
        r = random.uniform(5, 11) * SS
        a0 = random.uniform(0, 2 * math.pi)
        dm.polygon([(x + math.cos(a0 + k * 2.1 + random.uniform(-0.3, 0.3)) * r,
                     y + math.sin(a0 + k * 2.1 + random.uniform(-0.3, 0.3)) * r) for k in range(3)], fill=255)
    chips = np.asarray(mask.resize((W, H), Image.LANCZOS)).astype(np.float32) / 255.0
    out[:, :, 3] = rgb[:, :, 3] * (1 - chips)

    # Anything drawn off the word goes: keep the sprite's own silhouette.
    out[:, :, 3] = np.minimum(out[:, :, 3], rgb[:, :, 3])
    Image.fromarray(np.clip(out, 0, 255).astype(np.uint8), "RGBA").save(DST)
    print("wrote", DST.relative_to(ROOT))


if __name__ == "__main__":
    sys.exit(main())
