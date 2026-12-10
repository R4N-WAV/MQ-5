"""Analog display studies for the black MQ-5 in a dark studio (R4N: the panel must look like a screen on analog gear;
the light from such a small screen must be much fainter).

    python analog_display_studies.py <out-dir> [--samples 96] [--only name,name]

Panel: matte anodised black. Each study: display hardware (CRT tube or filter window), phosphor/LED tint of the light it
casts, and a faint, short spill that only reaches the bezel and the top of the first knob row.
"""
import argparse, json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mq5_scene as S
import black_studies as B

# name: (title, display type, glass tint, light colour, spill energy)
STUDIES = {
 "crt_green": ("Green phosphor CRT", "crt", (0.004, 0.010, 0.006), (0.45, 1.0, 0.55), 1.0e6),
 "crt_amber": ("Amber phosphor CRT", "crt", (0.010, 0.006, 0.002), (1.0, 0.62, 0.22), 1.0e6),
 "crt_white": ("White phosphor CRT", "crt", (0.006, 0.007, 0.009), (0.82, 0.88, 1.0), 1.0e6),
 "led_red":   ("Red LED dot matrix behind smoked glass", "window", (0.010, 0.002, 0.002), (1.0, 0.18, 0.10), 0.7e6),
 "led_amber": ("Amber LED dot matrix behind smoked glass", "window", (0.010, 0.005, 0.001), (1.0, 0.55, 0.12), 0.7e6),
 "vfd":       ("Vacuum fluorescent display, blue-green", "window", (0.002, 0.008, 0.009), (0.35, 1.0, 0.85), 0.8e6),
}

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("out"); ap.add_argument("--samples", type=int, default=96); ap.add_argument("--only", default="")
    a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
    os.makedirs(a.out, exist_ok=True)
    S.VIEW = "Standard"
    for name, (title, dtype, glass, light, spill) in STUDIES.items():
        if a.only and name not in a.only.split(","): continue
        S.DISPLAY.update(type=dtype)
        S.LIGHT.update(studio=False, world=0.006, screen=8.0, readouts=0.0, screen_color=light, spill=spill * 0.6,
                       spill_w=1000, spill_h=140, spill_y=10, spill_z=160, spill_tilt=-70)
        pal = dict(B.STUDIES["anodised"][1]); pal["glass"] = glass
        S.PALETTES[name] = pal
        S.build(name, "moving", "expanded")
        S.render(os.path.join(os.path.abspath(a.out), name + ".png"), a.samples)
    json.dump({n: dict(title=t, type=d, light=[round(c * 255) for c in l]) for n, (t, d, _g, l, _s) in STUDIES.items()},
              open(os.path.join(a.out, "displays.json"), "w"), indent=1)
