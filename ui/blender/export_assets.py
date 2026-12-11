"""Export the plug-in UI layers from the D14 Blender scene (palette chosen by R4N: midnight).

    python export_assets.py <out-dir> [--samples 48] [--frames 181] [--only bg|knob|sel|lever]

Produces in <out-dir>:
  bg.png                 static hardware (expanded view, no dials/selectors/levers), RGB, scale R
  knob_amt|frq|q|io.png  dial filmstrips (RGBA, frames stacked vertically, -135..+135 deg), scale R
  sel.png                mode selector, 4 frames (EQ, PUMP, COMP, CLIP)
  lever.png              shape toggle, 2 frames (SHELF up, pass filter down)
  assets_meta.txt        "<name> <cell px> <frames>" per strip (cells are square, centred on the control)
Sprites are rendered with the same lights and camera axis as the background, at the B3 position, over a
shadow catcher so their shadows land on the panel when composited.
"""
import argparse, math, os, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy
from PIL import Image, ImageChops
import mq5_scene as S

R = 1.25           # asset pixels per design unit
MASTER = 2.0       # master dial strip resolution (downsampled to each dial size)
PALETTE = "midnight"


def setup_render(samples, transparent):
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"; sc.cycles.device = "CPU"; sc.cycles.samples = samples
    sc.cycles.use_denoising = True
    sc.view_settings.view_transform = S.VIEW; sc.view_settings.look = "None"
    sc.render.film_transparent = transparent
    sc.render.image_settings.file_format = "PNG"
    sc.render.image_settings.color_mode = "RGBA" if transparent else "RGB"
    sc.render.resolution_percentage = 100
    sc.render.use_persistent_data = True   # dial frames: keep the synced scene between frames (only the rotation changes)


def render_to(path):
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


def apply_mono():
    """The black-and-white edition (R4N, 0.2.0-beta.2): the realism study's scene (realism_study.py) as plug-in layers.
    Airy layout, white-phosphor CRT, no printed scales or readouts (the plug-in prints numbered scales live),
    imperfection layers and modelled screws, the dark room lit faintly by the display (visibility level B)."""
    global PALETTE
    import mono_studies as M
    S.set_layout("airy")
    S.VIEW = "Standard"; S.DISPLAY.update(type="crt")
    S.SCENE.update(ticks=False, readouts=False, rowlab_x=44, detail=True, strip_minimal=True, live_btn_labels=True)
    S.LIGHT.update(studio=False, world=2.0, screen=4.0, readouts=0.0, screen_color=(0.86, 0.90, 1.0), spill=1.5e5,
                   spill_w=1000, spill_h=140, spill_y=10, spill_z=160, spill_tilt=-70, graze=6e6)
    S.PALETTES["mono"] = M.PAL
    PALETTE = "mono"


def sprite_scene(cx, cy, cell, res):
    """Empty scene with shared lights, a shadow-catcher panel and an ortho camera framing (cx, cy)."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    mats = S.make_mats(S.PALETTES[PALETTE])
    if S.SCENE.get("detail"): S.detail_mats(mats)
    catcher = S.box("catcher", cx, cy, -6, 600, 600, 12, mats["panel"])
    catcher.is_shadow_catcher = True
    S.lights_and_world()
    cam = bpy.data.cameras.new("cam"); cam.type = "ORTHO"; cam.ortho_scale = cell; cam.clip_end = 5000
    co = S.link(bpy.data.objects.new("cam", cam)); co.location = (cx, cy, 1500)
    sc = bpy.context.scene; sc.camera = co
    sc.render.resolution_x = sc.render.resolution_y = res
    return mats


def rotor(name, D, cx, cy, mats, seed):
    """Dial built at angle 0 and parented to an empty at its centre, so frames only rotate the empty."""
    S.knob(name, D, cx, cy, 0.0, mats, seed)
    piv = S.link(bpy.data.objects.new(name + "_pivot", None)); piv.location = (cx, cy, 0)
    bpy.context.view_layer.update()
    for o in list(bpy.data.objects):
        if o.name.startswith(name + "_") and o is not piv:
            o.parent = piv; o.matrix_parent_inverse = piv.matrix_world.inverted()
    return piv


def feather(img):
    """Fade alpha to zero towards the cell edge (circular) so cast shadows never end in a hard square."""
    w, h = img.size
    mask = Image.new("L", (w, h))
    px = mask.load()
    for y in range(h):
        for x in range(w):
            r = math.hypot((x + 0.5) / w - 0.5, (y + 0.5) / h - 0.5) / 0.5
            t = min(1.0, max(0.0, (1.0 - r) / 0.22))
            px[x, y] = round(255 * t * t * (3 - 2 * t))
    img.putalpha(ImageChops.multiply(img.getchannel("A"), mask))
    return img


def stack(paths, out, size=None, soft=False):
    frames = [Image.open(p).convert("RGBA") for p in paths]
    if size: frames = [f.resize((size, size), Image.LANCZOS) for f in frames]
    if soft: frames = [feather(f) for f in frames]
    w, h = frames[0].size
    strip = Image.new("RGBA", (w, h * len(frames)))
    for i, f in enumerate(frames): strip.paste(f, (0, i * h))
    strip.save(out, optimize=True)
    return w


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("out"); ap.add_argument("--samples", type=int, default=48)
    ap.add_argument("--frames", type=int, default=181); ap.add_argument("--only", default="")
    ap.add_argument("--world", type=float, default=0.0, help="ambient (world) strength override")
    ap.add_argument("--key", type=float, default=0.0, help="key light energy override")
    ap.add_argument("--panel", default="", help="override the panel base colour, linear 'r,g,b' (brightness studies)")
    ap.add_argument("--look", default="midnight", choices=["midnight", "mono"])
    ap.add_argument("--rows", default="amt,frq,q,io", help="mono: which dial strips to render")
    a = ap.parse_args(sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:])
    if a.look == "mono": apply_mono()
    if a.panel: S.PALETTES[PALETTE]["panel"] = tuple(float(v) for v in a.panel.split(","))
    if a.world: S.LIGHT["world"] = a.world
    if a.key: S.LIGHT["key"] = a.key
    out = os.path.abspath(a.out); tmp = os.path.join(out, "tmp"); os.makedirs(tmp, exist_ok=True)
    meta = {}

    if a.only in ("", "bg"):
        S.build(PALETTE, "neutral", "expanded", production=True)
        setup_render(a.samples, False)
        sc = bpy.context.scene
        sc.render.resolution_x = round(S.W * R); sc.render.resolution_y = round((S.H_HW + S.H_TOP) * R)
        bpy.context.scene.camera.data.ortho_scale = S.W
        render_to(os.path.join(out, "bg.png"))

    # Dials: one master strip (D = 100) at the B3 amount position, downsampled per dial size.
    CELL = 1.8  # cell edge in units of D (dial + tick-free margin for the shadow)
    if a.only in ("", "knob") and a.look == "mono":
        # one strip per row, rendered where that row sits: the display's light falls off down the panel
        for name, d, row, x in (("amt", S.D_AMT, S.ROW_AMT, S.COLS[2]), ("frq", S.D_FRQ, S.ROW_FRQ, S.COLS[2]),
                                ("q", S.D_Q, S.ROW_Q, S.COLS[2]), ("io", 40.0, S.ROW_GLOBAL, S.IO_X[0])):
            if name not in a.rows.split(","): continue
            cx, cy = x, S.ycoord(row)
            px = round(CELL * d * R); res = round(px * 1.25)
            mats = sprite_scene(cx, cy, CELL * d, res); setup_render(a.samples, True)
            piv = rotor("dial_" + name, d, cx, cy, mats, 102)
            paths = []
            for i in range(a.frames):
                piv.rotation_euler = (0, 0, -math.radians(S.value_angle(i / (a.frames - 1))))
                p = os.path.join(tmp, f"{name}_{i:03d}.png"); render_to(p); paths.append(p)
            stack(paths, os.path.join(out, f"knob_{name}.png"), px, soft=True)
            meta[f"knob_{name}"] = (px, a.frames)
    if a.only in ("", "knob") and a.look != "mono":
        D = S.D_AMT; cx, cy = S.COLS[2], S.ycoord(S.ROW_AMT)
        res = round(CELL * D * MASTER)
        mats = sprite_scene(cx, cy, CELL * D, res); setup_render(a.samples, True)
        piv = rotor("dial", D, cx, cy, mats, 102)
        paths = []
        for i in range(a.frames):
            piv.rotation_euler = (0, 0, -math.radians(S.value_angle(i / (a.frames - 1))))
            p = os.path.join(tmp, f"dial_{i:03d}.png"); render_to(p); paths.append(p)
        for name, d in (("amt", S.D_AMT), ("frq", S.D_FRQ), ("q", S.D_Q), ("io", 40.0)):
            px = round(CELL * d * R)
            stack(paths, os.path.join(out, f"knob_{name}.png"), px, soft=True)
            meta[f"knob_{name}"] = (px, a.frames)

    if a.only in ("", "sel"):
        D = 26.0; cx, cy = S.COLS[2], S.ycoord(S.ROW_SEL)
        cell = 2.2 * D; res = round(cell * MASTER * 2)
        mats = sprite_scene(cx, cy, cell, res); setup_render(a.samples, True)
        piv = rotor("sel", D, cx, cy, mats, 402)
        paths = []
        for k, ang in enumerate((-60, -20, 20, 60)):
            piv.rotation_euler = (0, 0, -math.radians(ang))
            p = os.path.join(tmp, f"sel_{k}.png"); render_to(p); paths.append(p)
        px = round(cell * R); stack(paths, os.path.join(out, "sel.png"), px, soft=True); meta["sel"] = (px, 4)

    if a.only in ("", "lever"):
        cx, cy = S.COLS[0] + S.LEVER_DX, S.ycoord(S.ROW_SEL)
        cell = 40.0; res = round(cell * MASTER * 2)
        for band in ("b1", "b5"):
            paths = []
            for k, dy in enumerate((5, -5)):   # frame 0: SHELF (up), frame 1: pass filter (down)
                mats = sprite_scene(cx, cy, cell, res); setup_render(a.samples, True)
                S.box("lever", cx, cy + dy, 3, 10, 14, 6, mats["button"], bevel=2)
                p = os.path.join(tmp, f"lever_{band}_{k}.png"); render_to(p); paths.append(p)
            px = round(cell * R); stack(paths, os.path.join(out, f"lever_{band}.png"), px); meta["lever"] = (px, 2)
            break   # both bands use the same lever; one strip is enough
        os.replace(os.path.join(out, "lever_b1.png"), os.path.join(out, "lever.png"))

    if meta:
        with open(os.path.join(out, "assets_meta.txt"), "a") as f:
            for k, (px, n) in meta.items(): f.write(f"{k} {px} {n}\n")


if __name__ == "__main__":
    main()
