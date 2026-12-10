"""Draw the live layers of the black-and-white MQ-5 over a study render, as the plug-in would: numbered dial scales
(mode-dependent), the white-phosphor CRT display with the EQ curve, and the module visualisations (the only colour).
Also checks the layout: clear space between every pair of unrelated elements.

    python mono_overlay.py <render.png> <meta.json> <out.png> [--check]

meta.json: {"state": {...}, "layout": "d14" | "airy", "scale": render pixels per design unit}.
"""
import json, math, sys
from PIL import Image, ImageDraw, ImageFont, ImageFilter, ImageChops

FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"     # Blender's label font is DejaVu-derived: matches the print
FONTB = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
T = 370                                                       # hardware section starts below the 370-unit display plate
SX0, SX1, SY0, SY1 = 76, 1124, 23, 347                        # display opening
D_AMT, D_FRQ, D_Q, D_IO = 100, 86, 78, 40
LAYOUTS = {
    "d14": dict(cols=[136, 368, 600, 832, 1064], name=None, sel=34, amt=121, frq=253, q=369, btn=447, glob=516, io=(188, 252), rowlab=30, line=30,
                lever=46, btns=(("AUTO GAIN", 340, 70), ("BYPASS", 420, 70), ("A", 474, 26), ("B", 506, 26), ("COPY", 548, 44))),
    "airy": dict(cols=[168, 384, 600, 816, 1032], name=16, sel=60, amt=172, frq=332, q=468, btn=550, glob=626, io=(188, 268), rowlab=44, line=44,
                 lever=54, btns=(("AUTO GAIN", 356, 70), ("BYPASS", 444, 70), ("A", 500, 26), ("B", 536, 26), ("COPY", 584, 44))),
}
MODE_COL = {"PUMP": (255, 170, 60), "COMP": (96, 182, 255), "EXPAND": (125, 220, 140), "CLIP": (255, 92, 84), "DECLIP": (200, 150, 255)}

def nf(f): return math.log(f / 10.0) / math.log(2400.0)
def nq(q): return math.log(q / 0.2) / math.log(25.0)
def nb(v, B):
    av = min(abs(v) / B, 1.0); at = (math.sqrt(0.45 ** 2 + 2.2 * av) - 0.45) / 1.1
    return 0.5 + 0.5 * math.copysign(at, v)
def ang(n): return -135 + 270 * n                              # dial angle, 0 = up, clockwise
def polar(cx, cy, r, a):
    a = math.radians(a); return cx + r * math.sin(a), cy - r * math.cos(a)

class SDraw:
    """ImageDraw in design units: coordinates, widths and font sizes are multiplied by the render scale."""
    def __init__(self, img, sc): self.d, self.sc, self.fonts = ImageDraw.Draw(img), sc, {}
    def font(self, size, bold=False):
        key = (size, bold)
        if key not in self.fonts: self.fonts[key] = ImageFont.truetype(FONTB if bold else FONT, max(4, round(size * self.sc)))
        return self.fonts[key]
    def P(self, pts): return [(x * self.sc, y * self.sc) for x, y in pts]
    def line(self, pts, fill, width=1.0): self.d.line(self.P(pts), fill=fill, width=max(1, round(width * self.sc)), joint="curve")
    def polygon(self, pts, fill): self.d.polygon(self.P(pts), fill=fill)
    def textlength(self, s, size, bold=False): return self.d.textlength(s, font=self.font(size, bold)) / self.sc
    def text(self, xy, s, size, fill, bold=False, anchor="mm"):
        self.d.text((xy[0] * self.sc, xy[1] * self.sc), s, font=self.font(size, bold), fill=fill, anchor=anchor)
    def rrect(self, box, r, fill): self.d.rounded_rectangle([v * self.sc for v in box], radius=r * self.sc, fill=fill)

# ---------------------------------------------------------------- scales
SCALE_FONT = 8.0
def amount_scale(mode):
    if mode in ("EQ", "PUMP"):
        vals = [-18, -12, -6, -3, 0, 3, 6, 12, 18]
        return ([(nb(v, 18), "0" if v == 0 else f"{v:+d}".replace("-", "−")) for v in vals],
                [nb(v, 18) for v in (-15, -9, -4.5, -1.5, 1.5, 4.5, 9, 15)], None)
    vals = [-100, -50, -25, 0, 25, 50, 100]
    return ([(nb(v, 100), str(abs(v))) for v in vals], [nb(v, 100) for v in (-75, -37.5, -12.5, 12.5, 37.5, 75)],
            ("COMP", "EXP") if mode == "COMP" else ("CLIP", "DECLIP"))
FMARKS = [(nf(f), t) for f, t in ((20, "20"), (50, "50"), (100, "100"), (200, "200"), (500, "500"), (1000, "1k"), (2000, "2k"), (5000, "5k"), (10000, "10k"), (20000, "20k"))]
FMINOR = [nf(f) for f in (30, 40, 70, 150, 300, 400, 700, 1500, 3000, 4000, 7000, 15000)]
QMARKS = [(nq(q), t) for q, t in ((0.2, ".2"), (0.3, ".3"), (0.5, ".5"), (0.7, ".7"), (1, "1"), (1.5, "1.5"), (2, "2"), (3, "3"), (5, "5"))]
QMINOR = [nq(q) for q in (0.25, 0.4, 0.6, 0.85, 1.25, 1.75, 2.5, 4)]

def scale_items(cx, cy, D, marks, minor, size=SCALE_FONT, label_r=None):
    """Geometry of one dial scale: ticks and label boxes (design units)."""
    r0 = D / 2 + 4; lr = label_r or D / 2 + 21
    ticks = [(n, r0, r0 + 4) for n in minor] + [(n, r0, r0 + 7) for n, _t in marks]
    labels = [(polar(cx, cy, lr, ang(n)), t) for n, t in marks]
    return ticks, labels, size

def draw_scale(sd, cx, cy, D, marks, minor, ink, size=SCALE_FONT, label_r=None):
    ticks, labels, size = scale_items(cx, cy, D, marks, minor, size, label_r)
    for n, ra, rb in ticks:
        sd.line([polar(cx, cy, ra, ang(n)), polar(cx, cy, rb, ang(n))], ink, 1.0 if rb - ra < 6 else 1.6)
    for (x, y), t in labels: sd.text((x, y), t, size, ink)

# ---------------------------------------------------------------- layout check
def text_box(x, y, s, size, sd, anchor="mm"):
    w = sd.textlength(s, size); h = size * 0.75
    if anchor == "lm": return (x, y - h / 2, x + w, y + h / 2)
    return (x - w / 2, y - h / 2, x + w / 2, y + h / 2)

def layout_check(L, st, sd):
    E = []   # (box, group, label)
    cols = L["cols"]
    for b, cx in enumerate(cols):
        for row, D, key in ((L["amt"], D_AMT, "amt"), (L["frq"], D_FRQ, "frq"), (L["q"], D_Q, "q")):
            cy = T + row
            if key == "amt": marks, minor, ends = amount_scale(st["modes"][b])
            elif key == "frq": marks, minor, ends = FMARKS, FMINOR, None
            else: marks, minor, ends = QMARKS, QMINOR, None
            g = f"B{b+1}-{key}"
            E.append(((cx - D / 2 - 11, cy - D / 2 - 11, cx + D / 2 + 11, cy + D / 2 + 11), g, "dial+ticks"))
            _t, labels, size = scale_items(cx, cy, D, marks, minor)
            for (x, y), t in labels: E.append((text_box(x, y, t, size, sd), g, f"scale '{t}'"))
            if ends:
                for t, a in ((ends[0], -135), (ends[1], 135)):
                    x, y = polar(cx, cy, D / 2 + 21, a); E.append((text_box(x, y + 10, t, 6.5, sd), g, f"end '{t}'"))
        sx = cx - (26 if b in (0, 4) else 0)
        g = f"B{b+1}-sel"
        E.append(((sx - 13, T + L["sel"] - 13, sx + 13, T + L["sel"] + 13), g, "selector"))
        for k, lab in enumerate(["EQ", "PUMP", "COMP", "CLIP"]):
            a = math.radians(-60 + 40 * k)
            E.append((text_box(sx + 30 * math.sin(a) * 1.6, T + L["sel"] - (22 * math.cos(a) - 2), lab, 7.0, sd), g, f"mode '{lab}'"))
        if b in (0, 4):
            lx = cx + L["lever"]
            E.append(((lx - 7, T + L["sel"] - 14, lx + 7, T + L["sel"] + 14), f"B{b+1}-lever", "shape lever"))
            E.append((text_box(lx, T + L["sel"] - 21, "SHELF", 6.0, sd), f"B{b+1}-lever", "SHELF"))
            E.append((text_box(lx, T + L["sel"] + 21, "HP", 6.0, sd), f"B{b+1}-lever", "HP/LP"))
        if L["name"] is not None:
            E.append((text_box(cx, T + L["name"], f"BAND {b+1}", 8.5, sd), f"B{b+1}-name", "band name"))
        E.append(((cx - 64, T + L["btn"] - 12, cx + 64, T + L["btn"] + 12), f"B{b+1}-btn", "SETTINGS"))
    for row, lab in ((L["amt"], "AMOUNT"), (L["frq"], "FREQUENCY"), (L["q"], "Q")):
        E.append((text_box(L["rowlab"], T + row, lab, 8.0, sd), f"row-{lab}", f"row label {lab}"))
    gy = T + L["glob"]
    E.append(((40, gy + 0 - L["line"] - 0.5, 1160, gy - L["line"] + 0.5), "strip-line", "strip line"))
    E.append((text_box(40, gy, "R4N  MQ-5", 12, sd, "lm"), "brand", "brand"))
    for x, lab in zip(L["io"], ("INPUT", "OUTPUT")):
        E.append(((x - 32, gy - 32, x + 32, gy + 24), f"io-{lab}", f"{lab} trim+scale"))
        E.append((text_box(x, gy + 30, lab, 7, sd), f"io-{lab}", f"{lab} label"))
    for lab, x, w in tuple(L["btns"]) + (("SCALE", 1012, 52), ("SPECTRUM", 1104, 92)):
        E.append(((x - w / 2, gy - 11, x + w / 2, gy + 11), f"btn-{lab}", lab))
    E.append(((750, gy - 11, 930, gy + 11), "preset", "preset window"))
    E.append((text_box(840, gy + 22, "PRESET", 7, sd), "preset", "PRESET label"))
    res = []
    for i in range(len(E)):
        for j in range(i + 1, len(E)):
            (a, ga, la), (bb, gb, lb) = E[i], E[j]
            if ga == gb: continue
            dx = max(bb[0] - a[2], a[0] - bb[2]); dy = max(bb[1] - a[3], a[1] - bb[3])
            gap = max(dx, dy)
            res.append((gap, f"{ga}:{la}", f"{gb}:{lb}"))
    res.sort()
    return res

# ---------------------------------------------------------------- main
def eq_db(f, shelf_gain=2.5, shelf_f=120): return shelf_gain / (1 + (f / shelf_f) ** 2)
def bell(f, f0, g, q):
    x = math.log2(f / f0); return g * math.exp(-(x * x) * q * 1.4)

def main(src, meta, out, check=False):
    m = json.load(open(meta)); st = m["state"]; L = LAYOUTS[m.get("layout", "d14")]
    im = Image.open(src).convert("RGBA")
    sc = im.size[0] / 1200.0
    top = Image.new("RGBA", im.size, (0, 0, 0, 0)); sd = SDraw(top, sc)
    # print brightness: sample a printed label, numbers a touch brighter than the dimly lit print
    gray = im.convert("L")
    cx0 = L["cols"][0]
    if L["name"] is not None: box = (cx0 - 25, T + L["name"] - 6, cx0 + 25, T + L["name"] + 6)
    else: box = (cx0 - 81, T + L["amt"] - 52, cx0 - 56, T + L["amt"] - 35)
    crop = gray.crop(tuple(int(v * sc) for v in box))
    lab = max(crop.get_flattened_data() if hasattr(crop, "get_flattened_data") else crop.getdata())
    v = int(min(235, max(70, lab * 1.35))); ink = (v, v, v, 255)
    for b, cx in enumerate(L["cols"]):
        marks, minor, ends = amount_scale(st["modes"][b])
        draw_scale(sd, cx, T + L["amt"], D_AMT, marks, minor, ink)
        if ends:
            for t, a in ((ends[0], -135), (ends[1], 135)):
                x, y = polar(cx, T + L["amt"], D_AMT / 2 + 21, a); sd.text((x, y + 10), t, 6.5, ink, bold=True)
        draw_scale(sd, cx, T + L["frq"], D_FRQ, FMARKS, FMINOR, ink)
        draw_scale(sd, cx, T + L["q"], D_Q, QMARKS, QMINOR, ink)
    for x in L["io"]:
        draw_scale(sd, x, T + L["glob"], D_IO, [(0.0, "−"), (0.5, "0"), (1.0, "+")], [k / 8 for k in range(1, 8) if k != 4], ink, 7.0, D_IO / 2 + 11)
    # ---- CRT
    scr = Image.new("RGBA", im.size, (0, 0, 0, 0)); ss = SDraw(scr, sc)
    x0, x1, y0, y1 = SX0 + 30, SX1 - 30, SY0 + 22, SY1 - 26; yc = (y0 + y1) / 2; rng = 6.0
    fx = lambda f: x0 + (math.log10(f) - math.log10(20)) / 3 * (x1 - x0)
    fy = lambda db: yc - db / rng * (y1 - y0) / 2
    P = (226, 232, 240)
    for f in (20, 50, 100, 200, 500, 1000, 2000, 5000, 10000, 20000):
        ss.line([(fx(f), y0), (fx(f), y1)], P + (30,), 0.6)
        ss.text((fx(f), y1 + 11), {1000: "1k", 2000: "2k", 5000: "5k", 10000: "10k", 20000: "20k"}.get(f, str(f)), 7.0, P + (110,))
    for db in (6, 3, 0, -3, -6):
        ss.line([(x0, fy(db)), (x1, fy(db))], P + (60 if db == 0 else 30,), 0.6)
        ss.text((x1 + 6, fy(db)), "0" if db == 0 else f"{db:+d}".replace("-", "−"), 7.0, P + (110,), anchor="lm")
    N = 2400
    freqs = [20 * 10 ** (3 * i / (N - 1)) for i in range(N)]
    static = [eq_db(f) for f in freqs]
    pts = [(fx(f), fy(g)) for f, g in zip(freqs, static)]
    mods = [("PUMP", lambda f: bell(f, 386, -5.0, 1.1), "B2 PUMP −5 dB"), ("COMP", lambda f: bell(f, 473, -2.2, 0.9), "B3 COMP 25 %"),
            ("EXPAND", lambda f: bell(f, 6400, 2.0, 0.6), "B4 EXPAND 22 %"), ("CLIP", lambda f: -1.6 / (1 + (13900 / f) ** 4), "B5 CLIP 40 %")]
    vis = Image.new("RGBA", im.size, (0, 0, 0, 0)); sv = SDraw(vis, sc)
    for name, fn, label in mods:
        c = MODE_COL[name]
        dyn = [(fx(f), fy(g + fn(f))) for f, g in zip(freqs, static)]
        idx = [i for i, f in enumerate(freqs) if abs(fn(f)) > 0.05]
        a, bnd = idx[0], idx[-1]
        sv.polygon(pts[a:bnd + 1] + list(reversed(dyn[a:bnd + 1])), c + (70,))
        seg = dyn[a:bnd + 1]
        for k in range(0, len(seg) - 8, 16): sv.line(seg[k:k + 9], c + (230,), 1.4)
        pk = max(range(a, bnd + 1), key=lambda i: abs(fn(freqs[i])))
        lx, ly = dyn[pk]; w = sv.textlength(label, 8.0)
        sv.text((min(max(lx, x0 + w / 2), x1 - w / 2), ly + (12 if fn(freqs[pk]) < 0 else -12)), label, 8.0, c + (255,))
    glow = Image.new("RGBA", im.size, (0, 0, 0, 0)); SDraw(glow, sc).line(pts, P + (170,), 3.5)
    glow = glow.filter(ImageFilter.GaussianBlur(2.5 * sc))
    scr = Image.alpha_composite(scr, glow); scr = Image.alpha_composite(scr, vis)
    SDraw(scr, sc).line(pts, (246, 248, 252, 255), 1.1)
    sl = Image.new("RGBA", im.size, (0, 0, 0, 0)); dl = ImageDraw.Draw(sl)
    for y in range(int(SY0 * sc), int(SY1 * sc), max(2, round(2 * sc))): dl.line([(SX0 * sc, y), (SX1 * sc, y)], fill=(0, 0, 0, 20))
    scr = Image.alpha_composite(scr, sl)
    vg = Image.new("L", im.size, 0); sg = SDraw(vg, sc); cxs, cys = (SX0 + SX1) / 2, (SY0 + SY1) / 2
    for k in range(30):
        t = k / 29
        sg.rrect([cxs - (SX1 - SX0) / 2 * (1 - 0.2 * t), cys - (SY1 - SY0) / 2 * (1 - 0.4 * t), cxs + (SX1 - SX0) / 2 * (1 - 0.2 * t), cys + (SY1 - SY0) / 2 * (1 - 0.4 * t)], int(30 * (1 - t)) + 4, int(255 * min(1, 0.55 + t)))
    vg = vg.filter(ImageFilter.GaussianBlur(18 * sc))
    mask = Image.new("L", im.size, 0); SDraw(mask, sc).rrect((SX0, SY0, SX1, SY1), 30, 255)
    scr.putalpha(ImageChops.multiply(ImageChops.multiply(scr.getchannel("A"), vg), mask))
    im = Image.alpha_composite(im, scr); im = Image.alpha_composite(im, top)
    im.convert("RGB").save(out)
    if check:
        res = layout_check(L, st, sd)
        print(f"layout {m.get('layout', 'd14')}: {len(res)} element pairs; overlaps: {sum(1 for r in res if r[0] < 0)}")
        for gap, a, b in res[:12]: print(f"  {gap:6.1f}  {a}  <->  {b}")

if __name__ == "__main__":
    main(sys.argv[1], sys.argv[2], sys.argv[3], "--check" in sys.argv)
