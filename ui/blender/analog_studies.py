"""Analog-gear colour studies for the MQ-5 panel (R4N: "more analog colouration, how real analog gear is coloured").

    python analog_studies.py <out-dir> [--samples 32] [--only name,name]

Generic industrial finishes of studio, broadcast and test equipment (no specific manufacturer's trade dress):
hammertone and wrinkle paints, satin enamels, brushed/anodised metal, warm off-white screen print, bakelite knobs.
The display is treated as a scope/CRT: tinted glass with a phosphor trace (screen.json lists the trace colours).
"""
import argparse, json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mq5_scene as S

def P(panel, finish, print_, knob, cap, glass, window, capmetal=0.0, index=(0.86, 0.82, 0.70), label=(0.84, 0.80, 0.68), **kw):
    d = dict(panel=panel, finish=finish, rough=0.35, metal=0.0, coat=0.2, aniso=0.0, print=print_, knob=knob, cap=cap,
             capmetal=capmetal, screw=(0.55, 0.55, 0.56), index=index, label=label, glass=glass, window=window)
    d.update(kw); return d

BAKELITE, ALU = (0.014, 0.012, 0.011), (0.62, 0.62, 0.62)
WARM_WHITE, DARK_PRINT, BROWN_PRINT = (0.80, 0.76, 0.64), (0.03, 0.028, 0.025), (0.08, 0.05, 0.03)
IVORY_KNOB = (0.62, 0.56, 0.44)
GREEN_CRT, AMBER_CRT, BLUE_CRT = (0.004, 0.016, 0.010), (0.016, 0.009, 0.003), (0.004, 0.010, 0.018)
PH_GREEN = dict(grid=(120, 255, 160, 38), curve=(150, 255, 170), fill=(90, 255, 140, 40), glow=(110, 255, 150))
PH_AMBER = dict(grid=(255, 180, 80, 38), curve=(255, 190, 90), fill=(255, 150, 40, 40), glow=(255, 160, 60))
PH_BLUE = dict(grid=(150, 210, 255, 36), curve=(190, 230, 255), fill=(120, 190, 255, 38), glow=(140, 200, 255))
PH_WHITE = dict(grid=(230, 230, 220, 34), curve=(240, 238, 228), fill=(230, 226, 210, 36), glow=(240, 236, 220))

STUDIES = {
 "broadcast_grey": ("Broadcast grey hammertone", P((0.20, 0.22, 0.23), "hammertone", WARM_WHITE, BAKELITE, ALU, GREEN_CRT, (0.01, 0.012, 0.012), capmetal=1.0), PH_GREEN),
 "bluegrey": ("Grey-blue hammertone", P((0.11, 0.17, 0.24), "hammertone", WARM_WHITE, BAKELITE, ALU, BLUE_CRT, (0.008, 0.012, 0.016), capmetal=1.0), PH_BLUE),
 "machine_green": ("Machine-room green", P((0.20, 0.30, 0.24), "satin", DARK_PRINT, BAKELITE, BAKELITE, GREEN_CRT, (0.008, 0.014, 0.01)), PH_GREEN),
 "console_beige": ("70s console beige", P((0.50, 0.42, 0.29), "satin", BROWN_PRINT, IVORY_KNOB, IVORY_KNOB, AMBER_CRT, (0.02, 0.012, 0.006), index=(0.03, 0.025, 0.02)), PH_AMBER),
 "brushed_alu": ("Brushed aluminium, black knobs", P((0.42, 0.42, 0.42), "brushed", DARK_PRINT, BAKELITE, ALU, GREEN_CRT, (0.01, 0.012, 0.012), capmetal=1.0, metal=0.85, rough=0.30, aniso=0.7), PH_GREEN),
 "olive_drab": ("Olive drab wrinkle", P((0.10, 0.11, 0.05), "wrinkle", WARM_WHITE, BAKELITE, BAKELITE, AMBER_CRT, (0.014, 0.01, 0.004)), PH_AMBER),
 "oxblood": ("Oxblood enamel", P((0.20, 0.035, 0.03), "satin", WARM_WHITE, IVORY_KNOB, IVORY_KNOB, AMBER_CRT, (0.016, 0.008, 0.005), index=(0.03, 0.025, 0.02)), PH_AMBER),
 "champagne": ("Anodised champagne", P((0.52, 0.42, 0.26), "brushed", DARK_PRINT, BAKELITE, BAKELITE, AMBER_CRT, (0.018, 0.012, 0.006), metal=0.9, rough=0.32, aniso=0.6), PH_AMBER),
 "bronze": ("Bronze hammertone", P((0.30, 0.17, 0.08), "hammertone", WARM_WHITE, BAKELITE, ALU, AMBER_CRT, (0.016, 0.01, 0.005), capmetal=1.0), PH_AMBER),
 "lab_cream": ("Lab cream wrinkle", P((0.60, 0.56, 0.46), "wrinkle", DARK_PRINT, BAKELITE, BAKELITE, GREEN_CRT, (0.01, 0.014, 0.01)), PH_GREEN),
 "slate_blue": ("Dusty studio blue", P((0.13, 0.20, 0.30), "satin", WARM_WHITE, IVORY_KNOB, ALU, BLUE_CRT, (0.008, 0.012, 0.018), capmetal=1.0), PH_WHITE),
 "sage": ("Sage satin", P((0.28, 0.32, 0.23), "satin", DARK_PRINT, IVORY_KNOB, IVORY_KNOB, AMBER_CRT, (0.014, 0.012, 0.008), index=(0.03, 0.025, 0.02)), PH_AMBER),
}

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("out"); ap.add_argument("--samples", type=int, default=32); ap.add_argument("--only", default="")
    a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
    os.makedirs(a.out, exist_ok=True)
    # bright, even studio light with a slightly warm key, neutral colour handling
    S.LIGHT.update(world=1.9, key=4.0e7, warm=(1.0, 0.95, 0.88)); S.VIEW = "Standard"
    for name, (title, pal, scr) in STUDIES.items():
        if a.only and name not in a.only.split(","): continue
        S.PALETTES[name] = pal
        S.build(name, "moving", "expanded")
        S.render(os.path.join(os.path.abspath(a.out), name + ".png"), a.samples)
    json.dump({n: dict(title=t, **s) for n, (t, _, s) in STUDIES.items()}, open(os.path.join(a.out, "screen.json"), "w"), indent=1)
