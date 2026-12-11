"""MQ-5 0.3.0 hardware: photoreal production layers for the plug-in editor (Blender/Cycles, bpy as a module).

    python panel030.py <out-dir> [--R 2.0] [--samples 96] [--only panel,knob,io,lever,key,toggle] [--frames 181]

Writes into <out-dir>:
  panel030.jpg   the faceplate without moving parts, 1260 x 770 design units at R px/unit (expanded view)
  glass030.png   the display glass's reflections/smudges as an RGBA overlay drawn over the live display
  knob030.png    band dial (D 76), frames stacked vertically, -135..+135 deg, cell = D / .5556 units
  io030.png      trim dial (D 38), same convention
  lever030.png   mode lever, 4 frames (EQ, PUMP, COMP, CLIP)
  key030.png     white settings key, 2 frames (up, pressed)
  toggle030.png  shelf/pass toggle, 2 frames (shelf = left, pass = right)
  meta030.txt    "<name> <cell units> <frames>" for each sprite

Every coordinate below mirrors src/vst3/mq5_editor_win.cpp (design units, y down, 1260 wide). The look: a used
piece of outboard gear rather than a fresh render: bead-blasted black anodised aluminium with handling marks, dust
and edge wear, slightly uneven screen print, matte moulded knobs, an aged white key, smudged glass.
"""
import argparse, math, os, random, sys
sys.path.insert(0, os.path.dirname(os.path.abspath(__file__)))
import bpy, bmesh
from mathutils import Vector
import mq5_scene as S

# ------------------------------------------------------------------ layout (mirrors the editor)
W, H = 1260.0, 770.0
TOP_H = 64.0
DISP = (12.0, 72.0, 1236.0, 360.0)
HW_TOP, HW_H, CELL, HEADER = 440.0, 330.0, 252.0, 78.0
KNOB_D, IO_D, STRIP_FRAC = 76.0, 38.0, 0.5556
LEVER = (80.0, 54.0); KEY = (214.0, 44.0, 30.0)
AMT = (72.0, HEADER + 0.23 * (HW_H - HEADER)); FRQ = (178.0, HEADER + 0.48 * (HW_H - HEADER)); QK = (72.0, HEADER + 0.73 * (HW_H - HEADER))
ANG = (-80.0, -28.0, 28.0, 80.0); LAB_RX, LAB_RY = 60.0, 44.0
AMT_WIN = (124.0, AMT[1] - 34.0, 122.0, 46.0)
FRQ_WIN = (10.0, 180.0, 116.0, 28.0)
Q_WIN = (124.0, QK[1] - 14.0, 122.0, 28.0)
TOGGLE = (197.0, HEADER + 12.0)
IN_K, OUT_K = (128.0, 32.0), (276.0, 32.0)
IO_WIN = ((160.0, 28.0, 78.0, 26.0), (306.0, 28.0, 80.0, 26.0))
TOP_BTNS = [("AUTO GAIN", 394, 108, True), ("BYPASS", 508, 88, True), ("", 602, 50, False), ("COPY", 658, 72, True),
            ("", 1060, 72, False), ("SPECTRUM", 1138, 114, True)]
PRESET = (738.0, 16.0, 230.0, 32.0); METER = (976.0, 12.0, 80.0, 40.0)
MODES = ("EQ", "PUMP", "COMP", "CLIP")

def BY(y): return H - y                      # design y (down) -> Blender Y (up)

FONT = None
EXPOSURE = -1.1
CROP = None
def font():
    global FONT
    if FONT is None:
        for p in ("/usr/share/fonts/opentype/inter/Inter-SemiBold.otf", "/usr/share/fonts/truetype/dejavu/DejaVuSans-Bold.ttf"):
            if os.path.exists(p): FONT = bpy.data.fonts.load(p); break
    return FONT

def ink(name, s, x, y, z, size, mat, align="CENTER", bold=False):
    """Screen-printed legend: thin raised ink, slightly uneven (material)."""
    ob = S.text(name, s, x, BY(y), z, size, mat, align)
    f = font()
    if f: ob.data.font = f
    ob.data.extrude = 0.015
    return ob

# ------------------------------------------------------------------ materials
def mats_030():
    m = {}
    # bead-blasted black anodised aluminium: fine isotropic grain, satin, handling wear
    m["plate"] = S.finish_paint("plate", (0.020, 0.020, 0.021), "anodised")
    b = m["plate"].node_tree.nodes["Principled BSDF"]; b.inputs["Roughness"].default_value = 0.55; b.inputs["Metallic"].default_value = 0.45
    S.add_imperfections(m["plate"], 1.4, edge=(0.20, 0.20, 0.205), edge_amt=0.7, scratch=(0.11, 0.11, 0.115), scratch_amt=0.22, seed=1.0, bump=0.045)
    m["pocket"] = S.finish_paint("pocket", (0.016, 0.016, 0.017), "anodised")
    b = m["pocket"].node_tree.nodes["Principled BSDF"]; b.inputs["Roughness"].default_value = 0.6; b.inputs["Metallic"].default_value = 0.4
    S.add_imperfections(m["pocket"], 1.2, edge=(0.17, 0.17, 0.175), edge_amt=0.5, scratch=(0.10, 0.10, 0.105), scratch_amt=0.18, seed=12.0, bump=0.04)
    # screen-print ink: warm off-white, not pure white
    m["ink"] = S.principled("ink", (0.70, 0.69, 0.64), 0.55)
    S.add_imperfections(m["ink"], 0.9, ink=True, seed=4.0, bump=0.01)
    m["inkdim"] = S.principled("inkdim", (0.30, 0.30, 0.29), 0.6)
    # matte moulded knob resin, slightly smoother cap, painted index
    m["knob"] = S.principled("knob", (0.014, 0.014, 0.015), 0.42, spec=0.45)
    S.add_imperfections(m["knob"], 1.0, edge=(0.075, 0.075, 0.078), edge_amt=0.5, coord="object", seed=2.0, bump=0.03)
    m["cap"] = S.principled("cap", (0.016, 0.016, 0.017), 0.32, spec=0.5)
    S.add_imperfections(m["cap"], 0.9, coord="object", seed=3.0, bump=0.02)
    m["index"] = S.principled("index", (0.74, 0.72, 0.66), 0.45)
    S.add_imperfections(m["index"], 0.6, ink=True, coord="object", seed=6.0, bump=0.01)
    # rubbery push-button caps, aged white plastic key
    m["button"] = S.principled("button", (0.024, 0.024, 0.026), 0.62, spec=0.35)
    S.add_imperfections(m["button"], 1.1, edge=(0.08, 0.08, 0.085), edge_amt=0.45, seed=7.0, bump=0.03)
    m["key"] = S.principled("key", (0.66, 0.64, 0.58), 0.46, spec=0.45)
    S.add_imperfections(m["key"], 1.0, edge=(0.52, 0.50, 0.44), edge_amt=0.35, coord="object", seed=13.0, bump=0.02)
    # LCD windows and display: dark smoked glass with smudges
    m["lcd"] = S.principled("lcd", (0.004, 0.0045, 0.005), 0.10, spec=0.6)
    S.add_imperfections(m["lcd"], 0.8, glass=True, seed=9.0, bump=0.004)
    m["glass"] = S.principled("glass", (0.003, 0.0034, 0.004), 0.06, spec=0.65)
    S.add_imperfections(m["glass"], 0.9, glass=True, seed=10.0, bump=0.003)
    # unlit LED lenses (clear diffuse), metal parts
    m["led"] = S.principled("led", (0.10, 0.10, 0.10), 0.25, spec=0.7)
    m["metal"] = S.principled("metal", (0.40, 0.40, 0.41), 0.38, metal=1.0)
    S.add_imperfections(m["metal"], 1.0, edge=(0.6, 0.6, 0.6), edge_amt=0.4, scratch=(0.7, 0.7, 0.7), scratch_amt=0.6, seed=14.0, bump=0.04)
    m["screw"] = S.screw_material("screw030")
    m["bezel"] = S.principled("bezel030", (0.05, 0.05, 0.052), 0.35, metal=0.8)
    S.add_imperfections(m["bezel"], 1.0, edge=(0.25, 0.25, 0.26), edge_amt=0.5, scratch=(0.3, 0.3, 0.3), scratch_amt=0.5, seed=15.0, bump=0.04)
    m["shadow"] = S.principled("shadowcatcher", (0.5, 0.5, 0.5), 0.5)
    return m

# ------------------------------------------------------------------ geometry
def rrect(x, y, w, h, r, n=8):
    """Rounded rectangle outline in Blender coordinates from a design-unit rect (top-left x, y)."""
    return S.rounded_pts(x + w / 2, BY(y + h / 2), w, h, min(r, w / 2 - 0.01, h / 2 - 0.01), n)

def plate(name, outer, holes, ztop, thick, mat, bevel=0.8):
    """Filled plate with holes (2D curve, extruded, rounded edges): milled pockets look real at every edge."""
    cu = bpy.data.curves.new(name, "CURVE"); cu.dimensions = "2D"; cu.fill_mode = "BOTH"
    cu.extrude = thick / 2; cu.bevel_depth = bevel; cu.bevel_resolution = 3
    for pts in [outer] + holes:
        sp = cu.splines.new("POLY"); sp.points.add(len(pts) - 1)
        for i, (x, y) in enumerate(pts): sp.points[i].co = (x, y, 0, 1)
        sp.use_cyclic_u = True
    ob = S.link(bpy.data.objects.new(name, cu)); ob.location = (0, 0, ztop - thick / 2 - bevel); ob.data.materials.append(mat)
    return ob

def slab(name, x, y, w, h, z, thick, mat, r=1.0):
    """Flat slab (window glass, pocket floor) from a design rect; top face at z."""
    return plate(name, rrect(x, y, w, h, r), [], z, thick, mat, bevel=0.15)

def ticks(prefix, cx, cy, D, z, mat, n=11, small=False):
    r0, r1 = (D / 2 + 2.5, D / 2 + 5.5) if small else (D / 2 + 4.0, D / 2 + 8.0)
    for i in range(n):
        a = math.radians(-135 + 270 * i / (n - 1))
        big = i in (0, n // 2, n - 1)
        rr = r1 + (2.0 if big else 0.0)
        c = Vector((cx + (r0 + rr) / 2 * math.sin(a), BY(cy) + (r0 + rr) / 2 * math.cos(a), z))
        t = S.box(f"{prefix}_t{i}", c.x, c.y, c.z, 1.5 if big else 1.0, rr - r0, 0.05, mat)
        t.rotation_euler = (0, 0, -a)

def led(name, x, y, z, mat, r=2.4):
    o = S.cylinder(name, r, 0.9, 24, mat, x, BY(y), z, bevel=0.35)
    return o

def screw(name, x, y, z, mat):
    o = S.screw(name, x, BY(y), mat, sum(ord(c) * (i + 1) for i, c in enumerate(name)))
    o.location.z += z
    return o

def build_panel(m):
    """Static faceplate: everything that never moves. z = 0 is the plate's front surface."""
    pockets, band_holes = [], []
    # the display window, readout windows, meter and preset windows are milled through the front plate
    dx, dy, dw, dh = DISP
    holes = [rrect(dx, dy, dw, dh, 3.0)]
    for w in IO_WIN: holes.append(rrect(w[0], w[1], w[2], w[3], 2.0))
    holes.append(rrect(*PRESET, 3.0)); holes.append(rrect(*METER, 3.0))
    for b in range(5):   # one shallow stamped pocket per band (Pressed Graphite direction, black edition)
        x0 = CELL * b
        holes.append(rrect(x0 + 6, HW_TOP + 2, CELL - 12, HW_H - 10, 7.0))
    plate("faceplate", S.rounded_pts(W / 2, H / 2, W + 2, H + 2, 4.0), holes, 0.0, 5.0, m["plate"], bevel=1.1)
    # pocket floors (1.8 deep) with their own readout windows
    for b in range(5):
        x0 = CELL * b
        wins = [rrect(x0 + w[0], HW_TOP + w[1], w[2], w[3], 2.5) for w in (AMT_WIN, FRQ_WIN, Q_WIN)]
        plate(f"pocket{b}", rrect(x0 + 5, HW_TOP + 1, CELL - 10, HW_H - 8, 7.5), wins, -1.8, 4.0, m["pocket"], bevel=0.5)
        for k, w in enumerate((AMT_WIN, FRQ_WIN, Q_WIN)):
            slab(f"lcd{b}{k}", x0 + w[0] - 1, HW_TOP + w[1] - 1, w[2] + 2, w[3] + 2, -3.6, 1.0, m["lcd"], 3.0)
        # header lane: engraved line, mode legends and LED lenses, detent ticks around the lever
        S.box(f"hdr{b}", x0 + CELL / 2, BY(HW_TOP + HEADER), -1.8 + 0.02, CELL - 40, 0.7, 0.05, m["inkdim"])
        lx, ly = x0 + LEVER[0], HW_TOP + LEVER[1]
        for i, a in enumerate(ANG):
            ar = math.radians(a)
            tx, ty = lx + LAB_RX * math.sin(ar), ly - LAB_RY * math.cos(ar) - 4
            ink(f"ml{b}{i}", MODES[i], tx, ty, -1.8 + 0.02, 11.0, m["ink"])
            led(f"mled{b}{i}", tx, ty + 11, -1.8, m["led"], r=1.8)
            c = Vector((lx + 30 * math.sin(ar), BY(ly) + 30 * math.cos(ar), -1.8 + 0.02))
            t = S.box(f"det{b}{i}", c.x, c.y, c.z, 1.6, 6.0, 0.05, m["ink"]); t.rotation_euler = (0, 0, -ar)
        # lever boss seat and key collar
        S.cylinder(f"seat{b}", 24.0, 0.5, 64, m["button"], lx, BY(ly), -1.8, bevel=0.3)
        kx, ky, ks = x0 + KEY[0], HW_TOP + KEY[1], KEY[2]
        plate(f"collar{b}", rrect(kx - ks / 2 - 4, ky - ks / 2 - 4, ks + 8, ks + 8, 3.5), [rrect(kx - ks / 2 - 0.8, ky - ks / 2 - 0.8, ks + 1.6, ks + 1.6, 2.5)],
              -0.6, 1.6, m["button"], bevel=0.4)
        slab(f"keywell{b}", kx - ks / 2 - 1, ky - ks / 2 - 1, ks + 2, ks + 2, -2.6, 1.0, m["lcd"], 2.5)
        # dials: printed tick rings; trio legends live inside the LCD windows (drawn by the plug-in)
        for (cx, cy) in (AMT, FRQ, QK): ticks(f"tk{b}{int(cx)}{int(cy)}", x0 + cx, HW_TOP + cy, KNOB_D, -1.8 + 0.02, m["ink"])
        if b in (0, 4):   # shelf / pass toggle: threaded bushing and nut; the bat is a sprite
            tx, ty = x0 + TOGGLE[0], HW_TOP + TOGGLE[1]
            S.cylinder(f"nut{b}", 5.5, 1.6, 6, m["metal"], tx, BY(ty), -1.8, bevel=0.4)
            S.cylinder(f"bush{b}", 3.4, 3.0, 32, m["metal"], tx, BY(ty), -1.8, bevel=0.3)
            ink(f"tsl{b}", "SHELF", tx - 31, ty, -1.8 + 0.02, 8.5, m["ink"])
            ink(f"tsr{b}", "HP" if b == 0 else "LP", tx + 28, ty, -1.8 + 0.02, 8.5, m["ink"])
        for sx in (x0 + 14, x0 + CELL - 14): screw(f"sc{b}{int(sx)}", sx, HW_TOP + HW_H - 16, -1.8, m["screw"])
    # top strip: trims (ticks, legends, LCD windows), push buttons with LED lenses, preset and meter windows
    for ((cx, cy), lab), w in zip(((IN_K, "INPUT"), (OUT_K, "OUTPUT")), IO_WIN):
        ticks(f"io{lab}", cx, cy, IO_D, 0.02, m["ink"], small=True)
        ink(f"iol{lab}", lab, w[0] + 1, 18, 0.02, 10.0, m["ink"], "LEFT")
        slab(f"iolcd{lab}", w[0] - 1, w[1] - 1, w[2] + 2, w[3] + 2, -2.2, 1.0, m["lcd"], 2.5)
    for k, (lab, x, w, lamp) in enumerate(TOP_BTNS):
        plate(f"btnbez{k}", rrect(x - 3, 13, w + 6, 38, 6.0), [rrect(x - 0.6, 15.4, w + 1.2, 33.2, 4.6)], 0.5, 1.5, m["bezel"], bevel=0.5)
        S.box(f"btn{k}", x + w / 2, BY(32), 1.0, w - 1.0, 31.0, 4.0, m["button"], bevel=2.2)
        if lamp: led(f"bled{k}", x + 13, 32, 3.0, m["led"], r=2.6)
        if lab: ink(f"btl{k}", lab, x + w / 2 + (7 if lamp else 0), 32, 3.05, 10.5, m["ink"])
    ink("pl_a", "‹", PRESET[0] + 15, 32, 0.02, 0.1, m["ink"])   # arrows are drawn live; keep the window clean
    slab("presetlcd", PRESET[0] - 1, PRESET[1] - 1, PRESET[2] + 2, PRESET[3] + 2, -2.2, 1.0, m["lcd"], 3.0)
    slab("meterlcd", METER[0] - 1, METER[1] - 1, METER[2] + 2, METER[3] + 2, -2.2, 1.0, m["lcd"], 3.0)
    for i in range(4):   # unlit LED ladders: 12 segments per column
        x = METER[0] + 6 + (i // 2) * 42 + (i % 2) * 17
        for s in range(12):
            S.box(f"seg{i}{s}", x + 6, BY(METER[1] + 4 + s * 2.75 + 1.1), -1.15, 11.0, 2.1, 0.08, m["led"])
    ink("min", "IN", METER[0] + 2, 6, 0.02, 7.5, m["inkdim"], "LEFT"); ink("mout", "OUT", METER[0] + 44, 6, 0.02, 7.5, m["inkdim"], "LEFT")
    ink("brand", "MQ-5", 16, 22, 0.02, 25.0, m["ink"], "LEFT")
    ink("brand2", "R4N", 17, 46, 0.02, 9.5, m["inkdim"], "LEFT")
    S.box("topline", W / 2, BY(TOP_H), 0.01, W - 24, 0.8, 0.05, m["inkdim"])
    # display: smoked glass well (the plot is drawn by the plug-in, the glass overlay adds the reflections back)
    slab("dispfloor", dx - 1, dy - 1, dw + 2, dh + 2, -4.2, 1.0, m["glass"], 4.0)
    # rack-style corner screws on the front plate
    for (sx, sy) in ((8, 8), (W - 8, 8)): screw(f"tsc{sx}", sx, sy, 0.0, m["screw"])

def lights():
    """Studio light on the bench: one large soft key from the upper left, a faint warm fill, dim room."""
    def area(name, loc, rot, size, sy, energy, color=(1.0, 0.98, 0.95)):
        l = bpy.data.lights.new(name, "AREA"); l.shape = "RECTANGLE"; l.size = size; l.size_y = sy; l.energy = energy; l.color = color
        o = S.link(bpy.data.objects.new(name, l)); o.location = loc; o.rotation_euler = rot
        return o
    area("key", (-450, H + 650, 1100), (math.radians(-38), math.radians(-28), 0), 1400, 900, 7.5e7)
    area("fill", (W + 600, H * 0.3, 700), (math.radians(10), math.radians(55), 0), 900, 900, 6.0e6, (0.92, 0.95, 1.0))
    area("graze", (-600, H * 0.6, 120), (0, math.radians(-80), 0), 300, 1600, 2.5e6, (1.0, 0.96, 0.9))
    w = bpy.data.worlds.new("w"); w.use_nodes = True
    w.node_tree.nodes["Background"].inputs["Color"].default_value = (0.035, 0.035, 0.038, 1)
    w.node_tree.nodes["Background"].inputs["Strength"].default_value = 0.6
    bpy.context.scene.world = w

def setup(R, samples, transparent):
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"; sc.cycles.device = "CPU"; sc.cycles.samples = samples
    sc.cycles.use_denoising = True
    sc.view_settings.view_transform = "AgX"; sc.view_settings.look = "None"; sc.view_settings.exposure = EXPOSURE
    sc.render.film_transparent = transparent
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "PNG"; sc.render.image_settings.color_mode = "RGBA" if transparent else "RGB"
    sc.render.use_persistent_data = True

def ortho(cx, cy, w, h, R):
    cam = bpy.data.cameras.new("cam"); cam.type = "ORTHO"; cam.ortho_scale = max(w, h); cam.clip_end = 5000
    co = S.link(bpy.data.objects.new("cam", cam)); co.location = (cx, BY(cy), 1500)
    sc = bpy.context.scene; sc.camera = co
    sc.render.resolution_x, sc.render.resolution_y = int(round(w * R)), int(round(h * R))
    return co

def render_to(path):
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)

# ------------------------------------------------------------------ sprites
def sprite_scene(z_surface, m):
    """Fresh scene with the same lights; a shadow catcher at the surface the part sits on."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    global FONT; FONT = None
    mm = mats_030()
    sh = S.box("catcher", 0, 0, z_surface - 0.5, 4000, 4000, 1.0, mm["shadow"])
    sh.is_shadow_catcher = True
    lights()
    return mm

def knob_strip(out, D, z, frames, R, samples, name):
    """One scene, one knob; per frame only its transform turns (cached scene data, fast)."""
    cell = D / STRIP_FRAC
    tiles = []
    m = sprite_scene(z, None)
    cx, cy = 600.0, 600.0
    S.knob("k", D, cx, BY(cy), 0.0, m, 4242)
    piv = S.link(bpy.data.objects.new("pivot", None)); piv.location = (cx, BY(cy), z)
    bpy.context.view_layer.update()
    for o in [o for o in bpy.data.objects if o.name.startswith("k_")]:
        o.location.z += z
        bpy.context.view_layer.update()
        mw = o.matrix_world.copy(); o.parent = piv; o.matrix_world = mw
    ortho(cx, cy, cell, cell, R); setup(R, samples, True)
    for f in range(frames):
        piv.rotation_euler = (0, 0, -math.radians(-135.0 + 270.0 * f / (frames - 1)))
        p = os.path.join(out, f"_{name}_{f:03d}.png"); render_to(p); tiles.append(p)
    stack(tiles, os.path.join(out, f"{name}.png"))

def lever_sprite(m, ang, x, y, z):
    """Raised bar lever on a round boss, narrow light index (picture 3)."""
    S.cylinder("boss", 22.0, 6.0, 64, m["knob"], x, BY(y), z, bevel=1.6)
    bar = S.box("bar", 0, 0, 0, 15.0, 44.0, 7.0, m["knob"], bevel=3.0)
    bar.location = (x + 8.0 * math.sin(math.radians(ang)), BY(y) + 8.0 * math.cos(math.radians(ang)), z + 6.0 + 3.0)
    bar.rotation_euler = (0, 0, -math.radians(ang))
    idx = S.box("idx", 0, 0, 0, 2.0, 22.0, 0.3, m["index"])
    idx.location = (x + 17.0 * math.sin(math.radians(ang)), BY(y) + 17.0 * math.cos(math.radians(ang)), z + 12.55)
    idx.rotation_euler = (0, 0, -math.radians(ang))

def strip_of(out, name, frames, cell, z, R, samples, build):
    tiles = []
    for f in range(frames):
        m = sprite_scene(z, None)
        cx, cy = 600.0, 600.0
        build(m, f, cx, cy, z)
        ortho(cx, cy, cell, cell, R); setup(R, samples, True)
        p = os.path.join(out, f"_{name}_{f:03d}.png"); render_to(p); tiles.append(p)
    stack(tiles, os.path.join(out, f"{name}.png"))

def stack(tiles, out):
    from PIL import Image
    ims = [Image.open(t).convert("RGBA") for t in tiles]
    w, h = ims[0].size
    sheet = Image.new("RGBA", (w, h * len(ims)))
    for i, im in enumerate(ims): sheet.paste(im, (0, i * h))
    sheet.save(out, optimize=True)
    for t in tiles: os.remove(t)

def glass_overlay(panel_path, out, R):
    """Reflections and smudges of the display glass as an additive RGBA overlay (from the panel render)."""
    from PIL import Image
    import numpy as np
    im = np.asarray(Image.open(panel_path).convert("RGB")).astype(np.float32) / 255.0
    x0, y0, w, h = (int(round(v * R)) for v in DISP)
    crop = im[y0:y0 + h, x0:x0 + w]
    lum = crop.mean(axis=2)
    base = np.percentile(lum, 8)
    a = np.clip((lum - base) * 3.2, 0.0, 0.35)
    rgba = np.zeros((h, w, 4), np.float32)
    rgba[..., :3] = np.clip(crop / np.maximum(lum[..., None], 1e-4) * 0.85, 0, 1)
    rgba[..., 3] = a
    Image.fromarray((rgba * 255).astype(np.uint8), "RGBA").save(out, optimize=True)

def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    ap = argparse.ArgumentParser()
    ap.add_argument("out"); ap.add_argument("--R", type=float, default=2.0); ap.add_argument("--samples", type=int, default=96)
    ap.add_argument("--only", default="panel,knob,io,lever,key,toggle"); ap.add_argument("--frames", type=int, default=181)
    ap.add_argument("--kR", type=float, default=1.6, help="px per unit for sprites")
    ap.add_argument("--crop", default="", help="x,y,w,h design units: preview a region of the panel")
    ap.add_argument("--exposure", type=float, default=None)
    a = ap.parse_args(argv)
    global CROP, EXPOSURE
    if a.crop: CROP = tuple(float(v) for v in a.crop.split(","))
    if a.exposure is not None: EXPOSURE = a.exposure
    out = os.path.abspath(a.out); os.makedirs(out, exist_ok=True)
    only = set(a.only.split(","))
    meta = []
    if "panel" in only:
        bpy.ops.wm.read_factory_settings(use_empty=True)
        m = mats_030(); build_panel(m); lights()
        ortho(W / 2, H / 2, W, H, a.R); setup(a.R, a.samples, False)
        if CROP:
            sc = bpy.context.scene; x, y, w, h = CROP
            sc.render.use_border = True; sc.render.use_crop_to_border = True
            sc.render.border_min_x, sc.render.border_max_x = x / W, (x + w) / W
            sc.render.border_min_y, sc.render.border_max_y = 1 - (y + h) / H, 1 - y / H
        png = os.path.join(out, "_panel.png"); render_to(png)
        if CROP:
            from PIL import Image
            Image.open(png).convert("RGB").save(os.path.join(out, "crop.png")); os.remove(png); return
        from PIL import Image
        Image.open(png).convert("RGB").save(os.path.join(out, "panel030.jpg"), quality=93, subsampling=0)
        glass_overlay(png, os.path.join(out, "glass030.png"), a.R)
        os.remove(png)
    zb = -1.8   # band pocket floor
    if "knob" in only:
        knob_strip(out, KNOB_D, zb, a.frames, a.kR, max(16, a.samples // 3), "knob030"); meta.append(f"knob030 {KNOB_D / STRIP_FRAC:.3f} {a.frames}")
    if "io" in only:
        knob_strip(out, IO_D, 0.0, a.frames, a.kR * 1.25, max(16, a.samples // 3), "io030"); meta.append(f"io030 {IO_D / STRIP_FRAC:.3f} {a.frames}")
    if "lever" in only:
        strip_of(out, "lever030", 4, 80.0, zb, a.kR * 1.5, a.samples, lambda m, f, x, y, z: lever_sprite(m, ANG[f], x, y, z)); meta.append("lever030 80 4")
    if "key" in only:
        def key(m, f, x, y, z):
            dz = -1.4 if f == 1 else 0.0
            k = S.box("key", x, BY(y), z + 3.4 + dz, KEY[2] - 1.6, KEY[2] - 1.6, 6.0, m["key"], bevel=2.0)
        strip_of(out, "key030", 2, 48.0, -2.6, a.kR * 1.5, a.samples, key); meta.append("key030 48 2")
    if "toggle" in only:
        def tog(m, f, x, y, z):
            ang = -32.0 if f == 0 else 32.0
            S.cylinder("tball", 2.4, 3.2, 24, m["metal"], x, BY(y), z + 1.2, bevel=1.0)
            bat = S.cylinder("tbat", 1.6, 13.0, 24, m["metal"], 0, 0, 0, bevel=0.6)
            bat.location = (x + 5.0 * math.sin(math.radians(ang)) * 0 + 6.5 * math.sin(math.radians(ang)) * 0, BY(y), z + 3.0)
            bat.rotation_euler = (0, math.radians(ang), 0)
            tip = S.cylinder("ttip", 2.2, 2.5, 24, m["metal"], 0, 0, 0, bevel=1.0)
            tip.location = (x + 12.0 * math.sin(math.radians(ang)), BY(y), z + 3.0 + 12.0 * math.cos(math.radians(ang)) - 1.2)
            tip.rotation_euler = (0, math.radians(ang), 0)
        strip_of(out, "toggle030", 2, 40.0, zb, a.kR * 1.5, a.samples, tog); meta.append("toggle030 40 2")
    if meta:
        with open(os.path.join(out, "meta030.txt"), "a") as f: f.write("\n".join(meta) + "\n")

if __name__ == "__main__":
    main()
