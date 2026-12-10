"""Colour-direction studies for the MQ-5 panel (R4N feedback: midnight feels too moody).

    python mood_studies.py <out-dir> [--samples 32] [--only name,name]

Renders the full panel (knobs included) per direction under even studio light with the Standard view transform, and
writes screen.json: the display colours (glass is rendered; grid, curve and fill are drawn by the plug-in) per direction.
"""
import argparse, json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mq5_scene as S

def P(panel, knob, cap, print_, index, label, glass, window, rough=0.32, metal=0.0, coat=0.3, capmetal=1.0, aniso=0.0):
    return dict(panel=panel, rough=rough, metal=metal, coat=coat, print=print_, knob=knob, cap=cap, capmetal=capmetal,
                aniso=aniso, screw=(0.6, 0.6, 0.62), index=index, label=label, glass=glass, window=window)

IVORY, INK, WHITE = (0.86, 0.82, 0.70), (0.02, 0.022, 0.03), (0.92, 0.92, 0.94)
BLACK, SILVER, CREAM = (0.012, 0.012, 0.014), (0.70, 0.71, 0.73), (0.80, 0.78, 0.72)
# name: (title, palette, screen colours {grid, curve, fill (RGBA)})
STUDIES = {
 "tangerine": ("Tangerine", P((0.78, 0.20, 0.03), BLACK, SILVER, WHITE, IVORY, IVORY, (0.012, 0.009, 0.008), (0.02, 0.012, 0.01), coat=0.45),
               dict(grid=(255, 220, 190, 36), curve=(255, 236, 214), fill=(255, 150, 60, 70))),
 "mint": ("Mint", P((0.32, 0.60, 0.45), CREAM, CREAM, INK, INK, IVORY, (0.006, 0.022, 0.014), (0.006, 0.03, 0.02), capmetal=0.0),
          dict(grid=(150, 255, 190, 40), curve=(170, 255, 200), fill=(120, 255, 170, 55))),
 "signal": ("Signal red", P((0.50, 0.025, 0.025), BLACK, SILVER, WHITE, IVORY, IVORY, (0.006, 0.006, 0.007), (0.012, 0.006, 0.006), coat=0.5),
            dict(grid=(255, 255, 255, 34), curve=(255, 255, 255), fill=(255, 90, 80, 70))),
 "olive": ("Olive field", P((0.15, 0.16, 0.06), BLACK, BLACK, (0.85, 0.80, 0.62), IVORY, IVORY, (0.005, 0.004, 0.002), (0.01, 0.007, 0.003), capmetal=0.0),
           dict(grid=(255, 190, 90, 40), curve=(255, 184, 64), fill=(255, 160, 40, 60))),
 "sand": ("Sand and teal", P((0.55, 0.45, 0.30), BLACK, BLACK, INK, IVORY, IVORY, (0.0, 0.05, 0.06), (0.0, 0.035, 0.045), capmetal=0.0),
          dict(grid=(140, 255, 250, 40), curve=(120, 250, 240), fill=(80, 240, 230, 55))),
 "lilac": ("Lilac", P((0.38, 0.30, 0.60), CREAM, CREAM, INK, INK, IVORY, (0.025, 0.008, 0.04), (0.03, 0.01, 0.05), capmetal=0.0),
           dict(grid=(255, 200, 240, 38), curve=(255, 214, 240), fill=(255, 120, 200, 60))),
 "paper": ("Paper and e-ink", P((0.80, 0.79, 0.75), BLACK, BLACK, INK, IVORY, IVORY, (0.40, 0.43, 0.38), (0.30, 0.32, 0.28), capmetal=0.0, coat=0.1),
           dict(grid=(20, 30, 20, 50), curve=(16, 22, 18), fill=(16, 22, 18, 45))),
 "racing": ("Racing green", P((0.02, 0.13, 0.065), CREAM, CREAM, (0.88, 0.82, 0.64), INK, IVORY, (0.004, 0.006, 0.004), (0.006, 0.01, 0.006), capmetal=0.0, coat=0.6),
            dict(grid=(255, 230, 170, 34), curve=(255, 226, 160), fill=(255, 210, 120, 55))),
 "coral": ("Sky and coral", P((0.30, 0.50, 0.78), (0.92, 0.92, 0.92), (0.92, 0.92, 0.92), INK, INK, IVORY, (0.006, 0.014, 0.04), (0.008, 0.02, 0.05), capmetal=0.0),
           dict(grid=(255, 200, 180, 38), curve=(255, 140, 110), fill=(255, 120, 90, 60))),
 "butter": ("Butter", P((0.82, 0.62, 0.10), BLACK, SILVER, INK, IVORY, IVORY, (0.008, 0.007, 0.004), (0.012, 0.01, 0.005), coat=0.35),
            dict(grid=(255, 240, 180, 34), curve=(255, 238, 150), fill=(255, 210, 60, 60))),
 "aluminium": ("Aluminium and orange LED", P((0.45, 0.46, 0.48), BLACK, SILVER, INK, IVORY, IVORY, (0.006, 0.005, 0.005), (0.01, 0.006, 0.005), metal=0.6, aniso=0.5, coat=0.0),
               dict(grid=(255, 140, 60, 40), curve=(255, 120, 40), fill=(255, 100, 20, 60))),
 "salmon": ("Salmon", P((0.80, 0.33, 0.27), CREAM, CREAM, INK, INK, IVORY, (0.02, 0.006, 0.01), (0.03, 0.008, 0.012), capmetal=0.0),
            dict(grid=(255, 220, 220, 36), curve=(255, 238, 232), fill=(255, 160, 150, 60))),
}

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("out"); ap.add_argument("--samples", type=int, default=32); ap.add_argument("--only", default="")
    a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
    os.makedirs(a.out, exist_ok=True)
    S.LIGHT.update(world=2.0, key=4.0e7); S.VIEW = "Standard"
    for name, (title, pal, scr) in STUDIES.items():
        if a.only and name not in a.only.split(","): continue
        S.PALETTES[name] = pal
        S.build(name, "moving", "expanded")
        S.render(os.path.join(os.path.abspath(a.out), name + ".png"), a.samples)
    json.dump({n: dict(title=t, **s) for n, (t, _, s) in STUDIES.items()}, open(os.path.join(a.out, "screen.json"), "w"), indent=1)
