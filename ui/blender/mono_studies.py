"""Black-and-white MQ-5 in a dark studio (R4N): panel strictly black and white; colour only in the module
visualisations on the EQ curve; high-fidelity white-phosphor CRT; even fainter screen light, but the panel stays
readable; no readouts: values are read from numbered notches (drawn live by the plug-in, per mode).

    python mono_studies.py <out-dir> [--samples 96] [--only name,name]
"""
import argparse, json, math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import mq5_scene as S
import black_studies as B

def nf(f): return math.log(f / 10.0) / math.log(24000 / 10.0)     # frequency -> normalized (expo 10 Hz..24 kHz)
def nq(q): return math.log(q / 0.2) / math.log(5 / 0.2)            # Q -> normalized (expo 0.2..5)
def nb(v, Bmax):                                                    # bipolar inverse
    av = min(abs(v) / Bmax, 1.0); at = (math.sqrt(0.45 ** 2 + 2.2 * av) - 0.45) / 1.1
    return 0.5 + 0.5 * math.copysign(at, v)

# B1 EQ +2.5 dB @120 Hz, B2 PUMP -5 dB @386 Hz, B3 COMP 25 % @473 Hz, B4 EXPAND 22 % @6.4 kHz, B5 CLIP 40 % @13.9 kHz
STATE = dict(amt=[nb(2.5, 18), nb(-5, 18), nb(-25, 100), nb(22, 100), nb(-40, 100)],
             frq=[nf(120), nf(386), nf(473), nf(6400), nf(13900)], q=[nq(0.7), nq(1.1), nq(0.9), nq(0.6), nq(0.7)],
             modes=["EQ", "PUMP", "COMP", "COMP", "CLIP"])

WHITE = (0.86, 0.86, 0.87)
PAL = dict(B.STUDIES["anodised"][1]); PAL.update(print=WHITE, label=WHITE, index=WHITE, glass=(0.004, 0.004, 0.005))

# name: (title, room ambient, spill energy)
STUDIES = {
 "dim":    ("Darkest that stays readable", 0.30, 1.5e5),
 "mid":    ("A little more room light", 0.50, 1.5e5),
 "bright": ("Most room light", 0.80, 1.5e5),
 "v1":     ("Clearly visible, still dark", 1.4, 1.5e5),
 "v2":     ("More visible", 2.0, 1.5e5),
 "v3":     ("Most visible", 2.8, 1.5e5),
}

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("out"); ap.add_argument("--samples", type=int, default=96); ap.add_argument("--only", default="")
    a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
    os.makedirs(a.out, exist_ok=True)
    S.VIEW = "Standard"; S.DISPLAY.update(type="crt")
    S.SCENE.update(ticks=False, readouts=False, rowlab_x=30, state=STATE)
    for name, (title, room, spill) in STUDIES.items():
        if a.only and name not in a.only.split(","): continue
        S.LIGHT.update(studio=False, world=room, screen=4.0, readouts=0.0, screen_color=(0.86, 0.90, 1.0), spill=spill,
                       spill_w=1000, spill_h=140, spill_y=10, spill_z=160, spill_tilt=-70)
        S.PALETTES["mono_" + name] = PAL
        S.build("mono_" + name, "moving", "expanded")
        S.render(os.path.join(os.path.abspath(a.out), name + ".png"), a.samples)
    json.dump(dict(state=STATE, studies={n: t for n, (t, *_r) in STUDIES.items()}), open(os.path.join(a.out, "mono.json"), "w"), indent=1)
