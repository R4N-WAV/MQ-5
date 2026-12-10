"""Dark-studio lighting for the all-black MQ-5 (R4N: "a dark studio where the only faint light is the screen itself").

    python dark_studio.py <out-dir> [--samples 96] [--only name,name]

No studio lights; the room is almost black; the display glass emits (seen by the scene, dark to the camera), so its light
falls off down the panel. Optional: the readout windows glow faintly too (they are small displays).
"""
import argparse, json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mq5_scene as S
import black_studies as B

# name: (title, black study, screen emission, readout emission, room level)
STUDIES = {
 "anodised":      ("Matte anodised", "anodised", 6.0, 0.0, 0.015),
 "piano":         ("Piano gloss", "piano", 6.0, 0.0, 0.015),
 "hammer":        ("Black hammertone", "hammer", 6.0, 0.0, 0.015),
 "softtouch":     ("Soft-touch stealth", "softtouch", 6.0, 0.0, 0.015),
 "anod_alu":      ("Matte anodised, aluminium knobs", "anod_alu", 6.0, 0.0, 0.015),
 "backlit":       ("Hammertone, aluminium caps, glowing readouts", "backlit", 6.0, 3.0, 0.015),
 "anod_faint":    ("Matte anodised, fainter screen", "anodised", 3.0, 0.0, 0.008),
 "anod_bright":   ("Matte anodised, brighter screen", "anodised", 12.0, 0.0, 0.02),
 "piano_readout": ("Piano gloss with glowing readouts", "piano", 6.0, 3.0, 0.015),
}

SPILL = float(os.environ.get("MQ5_SPILL", "4e6"))   # spill energy at the reference screen level 6

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("out"); ap.add_argument("--samples", type=int, default=96); ap.add_argument("--only", default="")
    a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
    os.makedirs(a.out, exist_ok=True)
    S.VIEW = "Standard"
    for name, (title, base, scr, rd, room) in STUDIES.items():
        if a.only and name not in a.only.split(","): continue
        S.LIGHT.update(studio=False, world=room, screen=scr, readouts=rd, screen_color=(0.80, 0.86, 1.0), spill=SPILL * scr / 6.0)
        S.PALETTES[name] = B.STUDIES[base][1]
        S.build(name, "moving", "expanded")
        S.render(os.path.join(os.path.abspath(a.out), name + ".png"), a.samples)
    json.dump({n: dict(title=t, accent=B.STUDIES[b][2]) for n, (t, b, *_r) in STUDIES.items()}, open(os.path.join(a.out, "accents.json"), "w"), indent=1)
