"""Compose MQ-5 palette proposal sheets from Blender renders (D14.3 review packet).

The analyzer, numeric readouts and the settings overlay are drawn by the plug-in UI, not by Blender;
this script draws faithful mock-ups of them on top of the renders so the owner can judge the whole
panel. Curves use the MQ-5 shape equations (D04) evaluated on the analog prototype.
Conventional EQ is drawn white; colour appears only for active creative modes (D13.2).
"""
import math, sys
import numpy as np
from PIL import Image, ImageDraw, ImageFont

FONT = "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf"
FONTB = "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"
MONO = "/usr/share/fonts/truetype/dejavu/DejaVuSansMono.ttf"
def F(sz, bold=False, mono=False): return ImageFont.truetype(MONO if mono else (FONTB if bold else FONT), sz)

GX, GY, GW, GH = 76, 23, 1048, 324          # graph rect in the expanded image
FMIN, FMAX, RANGE = 10.0, 24000.0, 6.0
COLS = [136, 368, 600, 832, 1064]

def fx(f): return GX + GW * math.log(f / FMIN) / math.log(FMAX / FMIN)
def dy(db): return GY + GH * (0.5 - db / (2 * RANGE))

def bell(f, fc, q, db):
    A = 10 ** (db / 40); p = 1j * f / fc; k = 1 / (A * q)
    return 1 + (A * A - 1) * k * p / (p * p + k * p + 1)
def lowshelf(f, fc, q, db):
    A = 10 ** (db / 40); K = min(1.9, max(1.18, math.sqrt(2) * (0.7 / q) ** 0.18)); p = 1j * f / (fc / math.sqrt(A))
    D = p * p + K * p + 1; return (p * p + K * A * p + A * A) / D
def highshelf(f, fc, q, db):
    A = 10 ** (db / 40); K = min(1.9, max(1.18, math.sqrt(2) * (0.7 / q) ** 0.18)); p = 1j * f / (fc * math.sqrt(A))
    D = p * p + K * p + 1; return (A * A * p * p + K * A * p + 1) / D
def creative(f, fc, q, db):   # y = x + (G-1) C, C = k b with k = 1/q
    G = 10 ** (db / 20); p = 1j * f / fc; C = (1 / q) * p / (p * p + p / q + 1)
    return 1 + (G - 1) * C

def analyzer(img, state):
    d = ImageDraw.Draw(img, "RGBA")
    d.rectangle([GX, GY, GX + GW, GY + GH], fill=(6, 8, 11, 255))
    # fine log grid
    for dec in (10, 100, 1000, 10000):
        for m in range(1, 10):
            f = dec * m
            if FMIN <= f <= FMAX:
                x = fx(f); d.line([x, GY, x, GY + GH], fill=(255, 255, 255, 26 if m == 1 else 11))
    for db in range(-6, 7):
        y = dy(db); d.line([GX, y, GX + GW, y], fill=(255, 255, 255, 30 if db % 3 == 0 else 10))
    ft = F(10)
    for f, lab in ((20, "20"), (50, "50"), (100, "100"), (200, "200"), (500, "500"), (1000, "1k"), (2000, "2k"), (5000, "5k"), (10000, "10k"), (20000, "20k")):
        d.text((fx(f) + 3, GY + GH - 14), lab, font=ft, fill=(255, 255, 255, 110))
    for db in (6, 3, 0, -3, -6):
        d.text((GX + GW - 26, dy(db) - 13 if db > -6 else dy(db) - 14), f"{db:+d}" if db else "0", font=ft, fill=(255, 255, 255, 110))
    d.text((GX + 8, GY + 6), "±6 dB", font=F(10, True), fill=(255, 255, 255, 140))
    # spectrum (passive, post output): smoothed synthetic programme spectrum
    rng = np.random.default_rng(7)
    xs = np.arange(GX, GX + GW)
    f = FMIN * (FMAX / FMIN) ** ((xs - GX) / GW)
    lvl = -30 - 9 * np.log2(np.maximum(f, 40) / 120) ** 2 / 6 - 0.9 * np.log2(f / 40).clip(0) * 2.2
    lvl += np.convolve(rng.normal(0, 2.0, len(xs)), np.ones(9) / 9, mode="same")
    ya = GY + GH * (-lvl / 96)
    poly = [(int(x), int(min(GY + GH, max(GY, y)))) for x, y in zip(xs, ya)]
    d.polygon(poly + [(GX + GW, GY + GH), (GX, GY + GH)], fill=(150, 160, 175, 38))
    d.line(poly, fill=(170, 180, 195, 90), width=1)
    fr = np.array([FMIN * (FMAX / FMIN) ** (i / (GW - 1)) for i in range(GW)])
    if state == "neutral":
        d.line([(GX, dy(0)), (GX + GW, dy(0))], fill=(240, 240, 240, 230), width=2)
        return
    # conventional EQ (white, static small-signal; dynamic stages at unity)
    H = np.array([abs(lowshelf(x, 120, 0.7, 2.5) * highshelf(x, 13900, 0.7, 4.8)) for x in fr])
    pts = [(GX + i, dy(20 * math.log10(h))) for i, h in enumerate(H)]
    d.line(pts, fill=(240, 240, 240, 235), width=2)
    def region(fc, q, db, col, dotted=False, fill=True):
        g = np.array([20 * math.log10(abs(creative(x, fc, q, db))) for x in fr])
        P = [(GX + i, dy(v)) for i, v in enumerate(g)]
        if fill: d.polygon(P + [(GX + GW, dy(0)), (GX, dy(0))], fill=col[:3] + (70,))
        if dotted:
            for i in range(0, len(P) - 4, 8): d.line([P[i], P[i + 3]], fill=col, width=2)
        else: d.line(P, fill=col, width=2)
    amber, cyan, green = (255, 176, 64, 230), (90, 200, 255, 230), (130, 230, 140, 230)
    region(386, 1.1, -5.0, amber, dotted=True, fill=False)   # PUMP depth outline
    region(386, 1.1, -3.1, amber)                             # PUMP current (rhythmic fill)
    region(473, 0.9, -4.5, cyan, dotted=True, fill=False)    # COMP requested sensitivity
    region(473, 0.9, -2.2, cyan)                              # COMP measured reduction
    region(6400, 0.6, +2.0, green)                            # EXPAND detail gain
    lf = F(10, True)
    d.text((fx(386) - 22, dy(-5.6) - 2), "B2 PUMP", font=lf, fill=amber)
    d.text((fx(473) + 18, dy(-3.0)), "B3 COMP  GR 2.2 dB", font=lf, fill=cyan)
    d.text((fx(6400) - 40, dy(2.6) - 14), "B4 EXPAND", font=lf, fill=green)

def readouts(img, state, yoff):
    d = ImageDraw.Draw(img); ft = F(10, mono=True)
    amt = ["+0.0 dB"] * 5 if state == "neutral" else ["+2.5 dB", "-5.0 dB", "COMP 25%", "EXP 22%", "+4.8 dB"]
    frq = ["70.0 Hz", "200 Hz", "400 Hz", "3.50 kHz", "12.0 kHz"] if state == "neutral" else ["120 Hz", "386 Hz", "473 Hz", "6.40 kHz", "13.9 kHz"]
    q = ["0.70"] * 5 if state == "neutral" else ["0.70", "1.10", "0.90", "0.60", "0.70"]
    for i, cx in enumerate(COLS):
        for row, D, txt in ((121, 100, amt[i]), (253, 86, frq[i]), (369, 78, q[i])):
            y = yoff + row + D / 2 + 9
            w = d.textlength(txt, font=ft)
            d.text((cx - w / 2, y - 7), txt, font=ft, fill=(236, 214, 160))
    # compact digital peak meters on the faceplate
    gy = yoff + 516
    for k, (lvl, dy_) in enumerate(((0.55, -6), (0.62, 7))):
        x0 = 668 - 55 + 2
        d.rectangle([x0, gy + dy_ - 3, x0 + int(106 * lvl), gy + dy_ + 2], fill=(150, 200, 150))
    d.text((840 - d.textlength("Init (neutral)", font=F(11)) / 2, gy - 7), "Init (neutral)", font=F(11), fill=(236, 214, 160))

def overlay(img, yoff):
    """Translucent settings overlay anchored inside the hardware rectangle (D14.2)."""
    d = ImageDraw.Draw(img, "RGBA")
    d.rectangle([0, yoff, 1200, yoff + 560], fill=(0, 0, 0, 120))   # scrim
    x0, y0, x1, y1 = 300, yoff + 70, 900, yoff + 430
    d.rounded_rectangle([x0, y0, x1, y1], 14, fill=(28, 34, 44, 215), outline=(200, 215, 235, 200), width=2)
    t = F(18, True); s = F(12); sb = F(12, True)
    d.text((x0 + 22, y0 + 16), "B3  COMP SETTINGS", font=t, fill=(235, 240, 248))
    d.text((x1 - 70, y0 + 18), "✕  Esc", font=s, fill=(200, 210, 225))
    def seg(y, label, items, sel):
        d.text((x0 + 22, y + 6), label, font=s, fill=(170, 185, 205))
        x = x0 + 130
        for k, it in enumerate(items):
            w = d.textlength(it, font=sb) + 22
            d.rounded_rectangle([x, y, x + w, y + 26], 6, fill=(90, 200, 255, 200) if k == sel else (255, 255, 255, 25), outline=(255, 255, 255, 60))
            d.text((x + 11, y + 6), it, font=sb, fill=(10, 18, 26) if k == sel else (225, 232, 242))
            x += w + 8
    seg(y0 + 60, "Channel", ["Stereo", "Mid", "Side", "Left", "Right"], 1)
    seg(y0 + 100, "Audition", ["Solo", "Delta", "Band bypass"], -1)
    d.text((x0 + 22, y0 + 150), "Makeup", font=s, fill=(170, 185, 205)); d.text((x0 + 130, y0 + 150), "+1.5 dB", font=sb, fill=(236, 214, 160))
    d.text((x0 + 22, y0 + 178), "Intensity", font=s, fill=(170, 185, 205)); d.text((x0 + 130, y0 + 178), "COMP 25.0 %   (EXPAND on the right half)", font=sb, fill=(236, 214, 160))
    # meters: gain reduction (live) and requested sensitivity
    for k, (lab, v, col) in enumerate((("Gain reduction", 0.37, (90, 200, 255)), ("Input to detector", 0.64, (200, 210, 225)), ("Makeup applied", 0.25, (236, 214, 160)))):
        y = y0 + 222 + 30 * k
        d.text((x0 + 22, y), lab, font=s, fill=(170, 185, 205))
        d.rounded_rectangle([x0 + 160, y + 3, x1 - 40, y + 15], 4, fill=(255, 255, 255, 25))
        d.rounded_rectangle([x0 + 160, y + 3, x0 + 160 + int((x1 - 200 - x0) * v), y + 15], 4, fill=col + (220,))
    d.text((x0 + 22, y1 - 30), "Solo/Delta are momentary and release on close. Overlay never changes the sound.", font=F(11), fill=(150, 165, 185))

def sheet(palette, renders, out):
    exp_n = Image.open(renders["exp_neutral"]).convert("RGB")
    exp_m = Image.open(renders["exp_moving"]).convert("RGB")
    cmp_n = Image.open(renders["compact"]).convert("RGB")
    knob = Image.open(renders["knob"]).convert("RGB")
    analyzer(exp_n, "neutral"); readouts(exp_n, "neutral", 370)
    analyzer(exp_m, "moving"); readouts(exp_m, "moving", 370)
    readouts(cmp_n, "neutral", 0)
    ov = exp_m.copy(); overlay(ov, 370)
    Wd = 2 * 1200 + 60; Hd = 930 * 2 + 560 + 220
    S = Image.new("RGB", (Wd, Hd), (18, 18, 20)); d = ImageDraw.Draw(S)
    d.text((30, 18), f"MQ-5 palette study: {palette}", font=F(30, True), fill=(235, 235, 235))
    d.text((30, 58), "Same camera, geometry, lights and exposure for all four studies; only materials differ. "
           "Analyzer, readouts and overlay are UI mock-ups drawn over the render.", font=F(16), fill=(170, 170, 175))
    S.paste(exp_n, (20, 100)); S.paste(exp_m, (1240, 100))
    d.text((24, 100 + 930 + 4), "Expanded, neutral (new instance: spectrum visible at ±6 dB)", font=F(15), fill=(200, 200, 205))
    d.text((1244, 100 + 930 + 4), "Expanded, moving state (creative colours only on active creative modes)", font=F(15), fill=(200, 200, 205))
    y2 = 100 + 930 + 34
    S.paste(ov, (20, y2)); d.text((24, y2 + 934), "Settings overlay (translucent, anchored inside the hardware)", font=F(15), fill=(200, 200, 205))
    S.paste(cmp_n, (1240, y2)); d.text((1244, y2 + 564), "Compact (spectrum hidden: identical hardware geometry)", font=F(15), fill=(200, 200, 205))
    k2 = knob.resize((360, 360), Image.LANCZOS) if knob.size != (360, 360) else knob
    S.paste(k2, (1240, y2 + 600)); d.text((1610, y2 + 600), "Knob close-up at 2x\n(B3 Amount)", font=F(15), fill=(200, 200, 205))
    S = S.resize((Wd // 2, Hd // 2), Image.LANCZOS)
    S.save(out, quality=90)

if __name__ == "__main__":
    rd, outdir = sys.argv[1], sys.argv[2]
    pals = sys.argv[3:] or ["midnight", "graphite", "champagne", "deepblue"]
    thumbs = []
    for p in pals:
        r = {"exp_neutral": f"{rd}/{p}_exp_neutral.png", "exp_moving": f"{rd}/{p}_exp_moving.png",
             "compact": f"{rd}/{p}_compact.png", "knob": f"{rd}/{p}_knob.png"}
        sheet(p, r, f"{outdir}/MQ-5_palette_{p}.jpg")
        t = Image.open(r["exp_moving"]).convert("RGB"); analyzer(t, "moving"); readouts(t, "moving", 370)
        thumbs.append((p, t))
    # side-by-side comparison of the four directions
    C = Image.new("RGB", (2 * 1200 + 60, 2 * 930 + 200), (18, 18, 20)); d = ImageDraw.Draw(C)
    d.text((30, 14), "MQ-5: four material directions (same camera and geometry). Please choose one.", font=F(28, True), fill=(235, 235, 235))
    for k, (p, t) in enumerate(thumbs):
        x, y = 20 + (k % 2) * 1220, 70 + (k // 2) * 1020
        C.paste(t, (x, y)); d.text((x + 4, y + 934), f"{k + 1}. {p}", font=F(22, True), fill=(220, 220, 225))
    C.resize((C.width // 2, C.height // 2), Image.LANCZOS).save(f"{outdir}/MQ-5_palette_comparison.jpg", quality=90)
