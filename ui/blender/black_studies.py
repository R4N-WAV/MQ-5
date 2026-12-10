"""All-black MQ-5 studies (R4N: "a fully black plugin, the only colours being each module's accent").

    python black_studies.py <out-dir> [--samples 32] [--only name,name]

Each study varies the black (finish), the knobs and the print; accents.json says how the plug-in would show the module
colours for that study (value rings, coloured readouts, LED dots, backlit readouts). The renders carry no colour at all.
"""
import argparse, json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mq5_scene as S

K = (0.010, 0.010, 0.011)            # base black
GRAPHITE = (0.028, 0.028, 0.030)
WHITE, GREY, WARM, STEALTH = (0.85, 0.85, 0.86), (0.36, 0.36, 0.37), (0.78, 0.74, 0.64), (0.055, 0.055, 0.058)
ALU, BRASS = (0.70, 0.70, 0.71), (0.62, 0.45, 0.17)
GLASS, WIN = (0.003, 0.003, 0.004), (0.004, 0.004, 0.005)

def P(finish, print_=WHITE, knob=K, cap=K, capmetal=0.0, panel=K, label=None, index=(0.85, 0.85, 0.86), **kw):
    d = dict(panel=panel, finish=finish, rough=0.35, metal=0.0, coat=0.2, aniso=0.0, print=print_, knob=knob, cap=cap,
             capmetal=capmetal, screw=(0.35, 0.35, 0.36), index=index, label=label or print_, glass=GLASS, window=WIN)
    d.update(kw); return d

# name: (title, palette, accent style)
STUDIES = {
 "anodised":    ("Matte anodised", P("anodised"), "rings"),
 "piano":       ("Piano gloss", P("gloss", knobgloss=True), "rings"),
 "brushed":     ("Brushed black, aluminium caps", P("brushed", cap=ALU, capmetal=1.0, metal=0.7, rough=0.30, aniso=0.7), "readouts"),
 "hammer":      ("Black hammertone", P("hammertone", print_=WARM), "leds"),
 "wrinkle":     ("Black wrinkle", P("wrinkle", print_=GREY), "rings"),
 "softtouch":   ("Soft-touch stealth", P("softtouch", print_=GREY), "glow"),
 "graphite":    ("Satin graphite, aluminium knobs", P("satin", panel=GRAPHITE, knob=ALU, cap=ALU, capmetal=1.0, knobmetal=True, index=(0.02, 0.02, 0.02)), "readouts"),
 "anod_alu":    ("Matte anodised, aluminium knobs", P("anodised", knob=ALU, cap=ALU, capmetal=1.0, knobmetal=True, index=(0.02, 0.02, 0.02)), "rings"),
 "smoked":      ("Smoked glass", P("glass"), "glow"),
 "twotone":     ("Two-tone: gloss display, matte controls", P("anodised", top_finish="gloss"), "rings"),
 "stealth":     ("Stealth print", P("anodised", print_=STEALTH, label=GREY), "rings"),
 "brass":       ("Black with brass caps", P("satin", print_=WARM, cap=BRASS, capmetal=1.0), "leds"),
 "backlit":     ("Black hammertone, backlit readouts", P("hammertone", cap=ALU, capmetal=1.0), "backlit"),
 "wrinkle_alu": ("Black wrinkle, aluminium caps", P("wrinkle", cap=ALU, capmetal=1.0), "readouts"),
}

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("out"); ap.add_argument("--samples", type=int, default=32); ap.add_argument("--only", default="")
    a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
    os.makedirs(a.out, exist_ok=True)
    S.LIGHT.update(world=1.6, key=5.0e7, warm=(1.0, 1.0, 1.0)); S.VIEW = "Standard"
    for name, (title, pal, acc) in STUDIES.items():
        if a.only and name not in a.only.split(","): continue
        S.PALETTES[name] = pal
        S.build(name, "moving", "expanded")
        S.render(os.path.join(os.path.abspath(a.out), name + ".png"), a.samples)
    json.dump({n: dict(title=t, accent=acc) for n, (t, _, acc) in STUDIES.items()}, open(os.path.join(a.out, "accents.json"), "w"), indent=1)
