"""Composite the panel030 layers exactly as the editor places them (no live text), for inspection.

    python3 preview030.py <layer-dir> <out.png> [--scale 1.0]

Sprites are centred on their controls at the editor's cell sizes (meta030.txt). Neutral state: amounts at centre,
default frequencies, Q 0.7, levers on EQ, keys up, toggles on SHELF.
"""
import argparse, math, os
from PIL import Image

W, H = 1260.0, 770.0
HW_TOP, CELL, HEADER, HW_H = 440.0, 252.0, 78.0, 330.0
AMT = (72.0, HEADER + 0.23 * (HW_H - HEADER)); FRQ = (178.0, HEADER + 0.48 * (HW_H - HEADER)); QK = (72.0, HEADER + 0.73 * (HW_H - HEADER))
LEVER = (80.0, 54.0); KEY = (214.0, 44.0); TOGGLE = (197.0, HEADER + 12.0)
IN_K, OUT_K = (128.0, 32.0), (276.0, 32.0)

def nf(f): return math.log(f / 10.0) / math.log(24000 / 10.0)
def nq(q): return math.log(q / 0.2) / math.log(5 / 0.2)

def main():
    ap = argparse.ArgumentParser(); ap.add_argument("dir"); ap.add_argument("out"); ap.add_argument("--scale", type=float, default=1.0)
    a = ap.parse_args()
    meta = {}
    for line in open(os.path.join(a.dir, "meta030.txt")):
        p = line.split()
        if len(p) == 3: meta[p[0]] = (float(p[1]), int(p[2]))
    panel = Image.open(os.path.join(a.dir, "panel030.jpg")).convert("RGBA")
    k = panel.width / W * a.scale
    canvas = panel.resize((int(round(W * k)), int(round(H * k))), Image.LANCZOS)
    cache = {}
    def sprite(name, frame, cx, cy):
        units, frames = meta[name]
        if name not in cache: cache[name] = Image.open(os.path.join(a.dir, name + ".png")).convert("RGBA")
        st = cache[name]; c = st.width
        cell = st.crop((0, frame * c, c, (frame + 1) * c))
        px = max(1, int(round(units * k)))
        cell = cell.resize((px, px), Image.LANCZOS)
        canvas.alpha_composite(cell, (int(round(cx * k - px / 2)), int(round(cy * k - px / 2))))
    freqs = [70, 200, 400, 3500, 12000]
    for b in range(5):
        x0, y0 = CELL * b, HW_TOP
        n = meta["knob030"][1]
        sprite("knob030", (n - 1) // 2, x0 + AMT[0], y0 + AMT[1])
        sprite("knob030", int(round(nf(freqs[b]) * (n - 1))), x0 + FRQ[0], y0 + FRQ[1])
        sprite("knob030", int(round(nq(0.7) * (n - 1))), x0 + QK[0], y0 + QK[1])
        sprite("lever030", 0, x0 + LEVER[0], y0 + LEVER[1])
        sprite("key030", 0, x0 + KEY[0], y0 + KEY[1])
        if b in (0, 4): sprite("toggle030", 0, x0 + TOGGLE[0], y0 + TOGGLE[1])
    n = meta["io030"][1]
    for c in (IN_K, OUT_K): sprite("io030", (n - 1) // 2, *c)
    canvas.convert("RGB").save(a.out)

if __name__ == "__main__":
    main()
