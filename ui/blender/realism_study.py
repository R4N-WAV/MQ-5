"""Realism study for the black-and-white MQ-5 (R4N: correct proportions, breathing room, microscopic manufacturing
detail, realistic screws). Airy layout, imperfection layers on every material, pan-head Phillips screws,
white-phosphor CRT, dark room at visibility level B, rendered at 2x for close inspection.

    python realism_study.py <out-dir> [--samples 128] [--res 200]
"""
import argparse, json, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy
import mq5_scene as S
import mono_studies as M

if __name__ == "__main__":
    ap = argparse.ArgumentParser(); ap.add_argument("out"); ap.add_argument("--samples", type=int, default=128); ap.add_argument("--res", type=int, default=200)
    ap.add_argument("--name", default="realism")
    ap.add_argument("--border", default="", help="render only a region: x0,y0,x1,y1 as fractions (y from the bottom)")
    a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
    os.makedirs(a.out, exist_ok=True)
    S.set_layout("airy")
    S.VIEW = "Standard"; S.DISPLAY.update(type="crt")
    S.SCENE.update(ticks=False, readouts=False, rowlab_x=44, state=M.STATE, detail=True, strip_minimal=True)
    S.LIGHT.update(studio=False, world=2.0, screen=4.0, readouts=0.0, screen_color=(0.86, 0.90, 1.0), spill=1.5e5,
                   spill_w=1000, spill_h=140, spill_y=10, spill_z=160, spill_tilt=-70, graze=float(os.environ.get('MQ5_GRAZE', '6e6')))
    S.PALETTES["realism"] = M.PAL
    S.build("realism", "moving", "expanded")
    bpy.context.scene.render.resolution_percentage = a.res
    if a.border:
        x0, y0, x1, y1 = (float(v) for v in a.border.split(","))
        r = bpy.context.scene.render
        r.use_border = True; r.use_crop_to_border = True
        r.border_min_x, r.border_min_y, r.border_max_x, r.border_max_y = x0, y0, x1, y1
    S.render(os.path.join(os.path.abspath(a.out), a.name + ".png"), a.samples)
    json.dump(dict(state=M.STATE, layout="airy", scale=a.res / 100.0), open(os.path.join(a.out, a.name + ".json"), "w"), indent=1)
