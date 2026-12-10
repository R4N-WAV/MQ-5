"""Generate tileable imperfection maps for MQ-5's materials (numpy + Pillow; run once, outputs PNGs).

    python imperfection_maps.py <out-dir> [--size 4096] [--seed 7]

Each map tiles over 400 design units (1 design unit = 0.4 mm, so 1 px = 0.04 mm at 4096 px):
  scratches.png  short, straight-ish hairline scratches in random directions; most faint, a few deeper
  dust.png       dust specks of varied size plus a few curved lint fibres
  smudge.png     fingerprint whorls (ridge rings) and soft handling blotches, low contrast
Values are linear grey (0 = none, 1 = strongest).
"""
import argparse, math, os
import numpy as np
from PIL import Image, ImageDraw, ImageFilter

def wrap_draw(draw_fn, size):
    """Draw with wrap-around: every primitive is also drawn shifted by +-size so the map tiles."""
    def f(*a, **k):
        for dx in (-size, 0, size):
            for dy in (-size, 0, size):
                draw_fn(dx, dy, *a, **k)
    return f

def scratches(size, rnd):
    img = Image.new("F", (size, size), 0.0)
    d = ImageDraw.Draw(img)
    def line(dx, dy, pts, v, w): d.line([(x + dx, y + dy) for x, y in pts], fill=v, width=w)
    L = wrap_draw(line, size)
    n = int(2600 * (size / 4096) ** 2)
    for _ in range(n):
        x, y = rnd.uniform(0, size), rnd.uniform(0, size)
        ang = rnd.uniform(0, math.pi)
        length = rnd.lognormal(math.log(120 * size / 4096), 0.8)            # mostly 1-10 mm
        curve = rnd.normal(0, 0.15)
        steps = max(2, int(length / 20))
        pts = []
        for i in range(steps + 1):
            t = i / steps; a = ang + curve * (t - 0.5)
            pts.append((x + math.cos(a) * length * (t - 0.5), y + math.sin(a) * length * (t - 0.5)))
        deep = rnd.random() < 0.06
        v = rnd.uniform(0.55, 1.0) if deep else rnd.uniform(0.08, 0.35)
        L(pts, v, 2 if deep else 1)
    a = np.asarray(img)
    return np.clip(a, 0, 1)

def dust(size, rnd):
    img = Image.new("L", (size, size), 0)   # 8-bit: Pillow blurs only integer images
    d = ImageDraw.Draw(img)
    def dot(dx, dy, x, y, r, v): d.ellipse([x - r + dx, y - r + dy, x + r + dx, y + r + dy], fill=v)
    def fib(dx, dy, pts, v): d.line([(px + dx, py + dy) for px, py in pts], fill=v, width=1)
    D, F = wrap_draw(dot, size), wrap_draw(fib, size)
    for _ in range(int(1800 * (size / 4096) ** 2)):
        r = rnd.lognormal(math.log(1.2), 0.6)                              # ~0.05 mm specks, a few larger
        D(rnd.uniform(0, size), rnd.uniform(0, size), r, int(255 * rnd.uniform(0.4, 1.0)))
    for _ in range(int(14 * (size / 4096) ** 2)):                          # lint fibres
        x, y, a = rnd.uniform(0, size), rnd.uniform(0, size), rnd.uniform(0, 2 * math.pi)
        pts = []
        for i in range(60):
            a += rnd.normal(0, 0.12); x += math.cos(a) * 4; y += math.sin(a) * 4; pts.append((x, y))
        F(pts, int(255 * rnd.uniform(0.3, 0.7)))
    return np.asarray(img.filter(ImageFilter.GaussianBlur(0.6))).astype(np.float32) / 255.0

def smudge(size, rnd):
    yy, xx = np.mgrid[0:size, 0:size].astype(np.float32)
    out = np.zeros((size, size), np.float32)
    # soft handling blotches
    low = rnd.random((size // 64 + 2, size // 64 + 2)).astype(np.float32)
    lo = np.asarray(Image.fromarray(low).resize((size, size), Image.BICUBIC))
    out += np.clip((lo - 0.55) * 1.6, 0, 1) * 0.35
    # warp field so ridges wander like a real print
    wl = rnd.random((size // 48 + 2, size // 48 + 2)).astype(np.float32)
    warp = np.asarray(Image.fromarray(wl).resize((size, size), Image.BICUBIC)) - 0.5
    # fingerprint whorls: elliptical ridge rings with a soft envelope, wrapped
    for _ in range(int(5 * (size / 4096) ** 2) + 1):
        cx, cy = rnd.uniform(0, size), rnd.uniform(0, size)
        rx, ry = rnd.uniform(120, 220) * size / 4096, rnd.uniform(160, 280) * size / 4096
        rot = rnd.uniform(0, math.pi); period = rnd.uniform(9, 12) * size / 4096
        for ox in (-size, 0, size):
            for oy in (-size, 0, size):
                dx, dy = xx - (cx + ox), yy - (cy + oy)
                u = dx * math.cos(rot) + dy * math.sin(rot); v = -dx * math.sin(rot) + dy * math.cos(rot)
                rr = np.sqrt((u / rx) ** 2 + (v / ry) ** 2)
                env = np.clip(1.0 - rr, 0, 1) ** 0.7
                if env.max() <= 0: continue
                phase = rr * rx / period * 2 * math.pi + 9.0 * warp + 0.8 * np.sin(u / 37.0)
                ridges = 0.5 + 0.5 * np.sin(phase)
                out = np.maximum(out, env * ridges * 0.55)   # overlapping prints don't interfere
    return np.clip(out, 0, 1)

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("out"); ap.add_argument("--size", type=int, default=4096); ap.add_argument("--seed", type=int, default=7)
    a = ap.parse_args(); os.makedirs(a.out, exist_ok=True)
    rnd = np.random.default_rng(a.seed)
    for name, fn in (("scratches", scratches), ("dust", dust), ("smudge", smudge)):
        arr = fn(a.size, rnd)
        if name == "smudge": Image.fromarray((arr * 255).astype(np.uint8)).save(os.path.join(a.out, name + ".png"))   # soft: 8 bit is enough
        else: Image.fromarray((arr * 65535).astype(np.uint16)).save(os.path.join(a.out, name + ".png"))
        print(name, "mean %.4f max %.3f" % (arr.mean(), arr.max()))
