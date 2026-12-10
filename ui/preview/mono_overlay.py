"""Draw the live layers of the black-and-white MQ-5 over a mono_studies.py render, exactly as the plug-in would:
numbered dial scales (mode-dependent), the white-phosphor CRT display with the EQ curve, and the module visualisations
(the only colour). Usage: python mono_overlay.py <render.png> <mono.json> <out.png>
"""
import json, math, sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter, ImageChops

FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"     # Blender's label font is DejaVu-derived: matches the print
FONTB = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
T, COLS = 370, [136, 368, 600, 832, 1064]
ROW_AMT, ROW_FRQ, ROW_Q, ROW_GLOBAL = 121, 253, 369, 516
D_AMT, D_FRQ, D_Q, D_IO = 100, 86, 78, 40
SX0, SX1, SY0, SY1 = 76, 1124, 23, 347
MODE_COL = {"PUMP": (255, 170, 60), "COMP": (96, 182, 255), "EXPAND": (125, 220, 140), "CLIP": (255, 92, 84), "DECLIP": (200, 150, 255)}

def nf(f): return math.log(f / 10.0) / math.log(2400.0)
def nq(q): return math.log(q / 0.2) / math.log(25.0)
def nb(v, B):
    av = min(abs(v) / B, 1.0); at = (math.sqrt(0.45 ** 2 + 2.2 * av) - 0.45) / 1.1
    return 0.5 + 0.5 * math.copysign(at, v)
def bip(n, B):
    t = 2 * n - 1; return B * t * (0.45 + 0.55 * abs(t))
def ang(n): return -135 + 270 * n               # dial angle, 0 = up, clockwise

def polar(cx, cy, r, a):
    a = math.radians(a); return cx + r * math.sin(a), cy - r * math.cos(a)

def scale(d, cx, cy, D, marks, minor, ink, font, label_r=None):
    """marks: [(normalized, text)], minor: [normalized]. Ticks just outside the dial, numbers outside the ticks."""
    r0 = D / 2 + 4; lr = label_r or D / 2 + 21
    for n in minor:
        a = ang(n); d.line([polar(cx, cy, r0, a), polar(cx, cy, r0 + 4, a)], fill=ink, width=1)
    for n, txt in marks:
        a = ang(n); d.line([polar(cx, cy, r0, a), polar(cx, cy, r0 + 7, a)], fill=ink, width=2)
        x, y = polar(cx, cy, lr, a); w = d.textlength(txt, font=font)
        d.text((x - w / 2, y - font.size * 0.62), txt, font=font, fill=ink)

def amount_scale(mode):
    if mode in ("EQ", "PUMP"):
        vals = [-18, -12, -6, -3, 0, 3, 6, 12, 18]
        marks = [(nb(v, 18), ("0" if v == 0 else f"{v:+d}".replace("-", "−"))) for v in vals]
        minor = [nb(v, 18) for v in (-15, -9, -4.5, -1.5, 1.5, 4.5, 9, 15)]
        return marks, minor, None
    vals = [-100, -50, -25, 0, 25, 50, 100]
    marks = [(nb(v, 100), str(abs(v))) for v in vals]
    minor = [nb(v, 100) for v in (-75, -37.5, -12.5, 12.5, 37.5, 75)]
    ends = ("COMP", "EXP") if mode == "COMP" else ("CLIP", "DECLIP")
    return marks, minor, ends

def eq_db(f, shelf_gain=2.5, shelf_f=120):
    return shelf_gain / (1 + (f / shelf_f) ** 2)       # B1 low shelf (display approximation)
def bell(f, f0, g, q):
    x = math.log2(f / f0); return g * math.exp(-(x * x) * q * 1.4)

def main(src, meta, out):
    m = json.load(open(meta)); st = m["state"]
    im = Image.open(src).convert("RGBA"); W, H = im.size
    gray = im.convert("L")
    lab = max(gray.crop((55, 435, 80, 452)).get_flattened_data() if hasattr(gray, "get_flattened_data") else gray.crop((55, 435, 80, 452)).getdata())
    v = int(min(235, max(70, lab * 1.6)))              # numbers: a touch brighter than the dimly lit print
    ink = (v, v, v, 255)
    f7 = ImageFont.truetype(FONT, 8); f6 = ImageFont.truetype(FONT, 7); fend = ImageFont.truetype(FONTB, 6)
    top = Image.new("RGBA", im.size, (0, 0, 0, 0)); d = ImageDraw.Draw(top)
    # ---- dial scales
    fmarks = [(nf(f), t) for f, t in ((20, "20"), (50, "50"), (100, "100"), (200, "200"), (500, "500"), (1000, "1k"), (2000, "2k"), (5000, "5k"), (10000, "10k"), (20000, "20k"))]
    fminor = [nf(f) for f in (30, 40, 70, 150, 300, 400, 700, 1500, 3000, 4000, 7000, 15000)]
    qmarks = [(nq(q), t) for q, t in ((0.2, ".2"), (0.3, ".3"), (0.5, ".5"), (0.7, ".7"), (1, "1"), (1.5, "1.5"), (2, "2"), (3, "3"), (5, "5"))]
    qminor = [nq(q) for q in (0.25, 0.4, 0.6, 0.85, 1.25, 1.75, 2.5, 4)]
    for b, cx in enumerate(COLS):
        mode = st["modes"][b]
        marks, minor, ends = amount_scale(mode)
        scale(d, cx, T + ROW_AMT, D_AMT, marks, minor, ink, f7)
        if ends:
            for txt, a in ((ends[0], -135), (ends[1], 135)):
                x, y = polar(cx, T + ROW_AMT, D_AMT / 2 + 21, a); w = d.textlength(txt, font=fend)
                d.text((x - w / 2, y + 7), txt, font=fend, fill=ink)
        scale(d, cx, T + ROW_FRQ, D_FRQ, fmarks, fminor, ink, f7)
        scale(d, cx, T + ROW_Q, D_Q, qmarks, qminor, ink, f7)
    for x in (188, 252):
        # small trims sit 64 units apart: "0" on top, −/+ at the ends, a tick every 6 dB (±24 dB range)
        scale(d, x, T + ROW_GLOBAL, D_IO, [(0.0, "−"), (0.5, "0"), (1.0, "+")], [k / 8 for k in range(1, 8) if k != 4], ink, f6, label_r=D_IO / 2 + 11)
    # ---- CRT: white phosphor, fine and smooth
    scr = Image.new("RGBA", im.size, (0, 0, 0, 0)); ds = ImageDraw.Draw(scr)
    x0, x1, y0, y1 = SX0 + 30, SX1 - 30, SY0 + 22, SY1 - 26; yc = (y0 + y1) / 2; rng = 6.0
    fx = lambda f: x0 + (math.log10(f) - math.log10(20)) / 3 * (x1 - x0)
    fy = lambda db: yc - db / rng * (y1 - y0) / 2
    P = (226, 232, 240)
    for f in (20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000):
        ds.line([(fx(f), y0), (fx(f), y1)], fill=P + (30,), width=1)
        t = {1000: "1k", 2000: "2k", 5000: "5k", 10000: "10k", 20000: "20k"}.get(f, str(f)); w = ds.textlength(t, font=f6)
        ds.text((fx(f) - w / 2, y1 + 6), t, font=f6, fill=P + (110,))
    for j, db in enumerate((6, 3, 0, -3, -6)):
        y = fy(db); ds.line([(x0, y), (x1, y)], fill=P + (60 if db == 0 else 30,), width=1)
        t = ("0" if db == 0 else f"{db:+d}".replace("-", "−")); ds.text((x1 + 6, y - 5), t, font=f6, fill=P + (110,))
    N = 1600
    freqs = [20 * 10 ** (3 * i / (N - 1)) for i in range(N)]
    static = [eq_db(f) for f in freqs]
    pts = [(fx(f), fy(g)) for f, g in zip(freqs, static)]
    # module visualisations: the only colour on the instrument
    mods = [("PUMP", lambda f: bell(f, 386, -5.0, 1.1), "B2 PUMP −5 dB"),
            ("COMP", lambda f: bell(f, 473, -2.2, 0.9), "B3 COMP 25 %"),
            ("EXPAND", lambda f: bell(f, 6400, 2.0, 0.6), "B4 EXPAND 22 %"),
            ("CLIP", lambda f: -1.6 / (1 + (13900 / f) ** 4), "B5 CLIP 40 %")]
    vis = Image.new("RGBA", im.size, (0, 0, 0, 0)); dv = ImageDraw.Draw(vis)
    for name, fn, label in mods:
        c = MODE_COL[name]
        dyn = [(fx(f), fy(g + fn(f))) for f, g in zip(freqs, static)]
        idx = [i for i, f in enumerate(freqs) if abs(fn(f)) > 0.05]
        if not idx: continue
        a, bnd = idx[0], idx[-1]
        poly = pts[a:bnd + 1] + list(reversed(dyn[a:bnd + 1]))
        dv.polygon(poly, fill=c + (70,))
        seg = dyn[a:bnd + 1]
        for k in range(0, len(seg) - 6, 12): dv.line(seg[k:k + 7], fill=c + (230,), width=2)
        pk = max(range(a, bnd + 1), key=lambda i: abs(fn(freqs[i])))
        lx, ly = dyn[pk]; w = dv.textlength(label, font=f7)
        dv.text((min(max(lx - w / 2, x0), x1 - w), ly + (8 if fn(freqs[pk]) < 0 else -18)), label, font=f7, fill=c + (255,))
    glow = Image.new("RGBA", im.size, (0, 0, 0, 0)); ImageDraw.Draw(glow).line(pts, fill=P + (170,), width=7)
    glow = glow.filter(ImageFilter.GaussianBlur(5))
    scr = Image.alpha_composite(scr, glow); scr = Image.alpha_composite(scr, vis)
    ImageDraw.Draw(scr).line(pts, fill=(246, 248, 252, 255), width=2)
    # very fine scanlines + tube vignette + rounded tube mask
    sl = Image.new("RGBA", im.size, (0, 0, 0, 0)); dl = ImageDraw.Draw(sl)
    for y in range(SY0, SY1, 2): dl.line([(SX0, y), (SX1, y)], fill=(0, 0, 0, 22))
    scr = Image.alpha_composite(scr, sl)
    vg = Image.new("L", im.size, 0); dvg = ImageDraw.Draw(vg); cxs, cys = (SX0 + SX1) / 2, (SY0 + SY1) / 2
    for k in range(30):
        t = k / 29
        dvg.rounded_rectangle([cxs - (SX1 - SX0) / 2 * (1 - 0.2 * t), cys - (SY1 - SY0) / 2 * (1 - 0.4 * t), cxs + (SX1 - SX0) / 2 * (1 - 0.2 * t), cys + (SY1 - SY0) / 2 * (1 - 0.4 * t)], radius=int(30 * (1 - t)) + 4, fill=int(255 * min(1, 0.55 + t)))
    vg = vg.filter(ImageFilter.GaussianBlur(18))
    mask = Image.new("L", im.size, 0); ImageDraw.Draw(mask).rounded_rectangle((SX0, SY0, SX1, SY1), radius=30, fill=255)
    scr.putalpha(ImageChops.multiply(ImageChops.multiply(scr.getchannel("A"), vg), mask))
    im = Image.alpha_composite(im, scr); im = Image.alpha_composite(im, top)
    im.convert("RGB").save(out)

if __name__ == "__main__":
    main(*sys.argv[1:4])
