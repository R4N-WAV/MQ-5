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
LIP, BORDER = 5.0, 4.0                         # screen module: bezel lip, then the panel's black inactive border
ACTIVE = (DISP[0] + LIP + BORDER, DISP[1] + LIP + BORDER, DISP[2] - 2 * (LIP + BORDER), DISP[3] - 2 * (LIP + BORDER))
LEVER_CELL, KEY_CELL, TOGGLE_CELL = 110.0, 70.0, 64.0
HW_TOP, HW_H, CELL, HEADER = 440.0, 330.0, 252.0, 78.0
KNOB_D, IO_D, STRIP_FRAC = 76.0, 38.0, 0.42   # dial strips: visible D is .42 of the cell (room for soft shadows)
LEVER = (80.0, 54.0); KEY = (214.0, 44.0, 30.0)
AMT = (72.0, HEADER + 0.23 * (HW_H - HEADER)); FRQ = (178.0, HEADER + 0.48 * (HW_H - HEADER)); QK = (72.0, HEADER + 0.73 * (HW_H - HEADER))
ANG = (-80.0, -28.0, 28.0, 80.0); LAB_RX, LAB_RY = 60.0, 44.0
AMT_WIN = (124.0, AMT[1] - 34.0, 116.0, 46.0)   # 6 units clear of the pocket wall
FRQ_WIN = (12.0, 180.0, 112.0, 28.0)
Q_WIN = (124.0, QK[1] - 14.0, 116.0, 28.0)
TOGGLE = (197.0, HEADER + 12.0)
IN_K, OUT_K = (128.0, 32.0), (276.0, 32.0)
IO_WIN = ((160.0, 28.0, 78.0, 26.0), (306.0, 28.0, 80.0, 26.0))
TOP_BTNS = [("AUTO GAIN", 394, 108, True), ("BYPASS", 508, 88, True), ("", 602, 50, False), ("COPY", 658, 72, True),
            ("", 1060, 72, False), ("SPECTRUM", 1138, 114, True)]
PRESET = (738.0, 16.0, 230.0, 32.0); METER = (976.0, 19.0, 80.0, 34.0)
MODES = ("EQ", "PUMP", "COMP", "CLIP")

def BY(y): return H - y                      # design y (down) -> Blender Y (up)

FONT = None
EXPOSURE = -0.95
LOOK = "AgX - Medium High Contrast"
LIGHTS = dict(key=4.6e7, left=5.5e6, right=4.0e6, top=6.0e6, world=0.30, reflector=0.9)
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
def brushed_black(name, base, rough):
    """Black anodised, horizontally brushed aluminium: dielectric sealed oxide over a fine directional grain. The
    grain is a height field stretched along x, strong enough to break the reflections into soft streaks."""
    m = S.principled(name, base, rough, spec=0.55)
    nt = m.node_tree; b = nt.nodes["Principled BSDF"]
    if "Anisotropic" in b.inputs: b.inputs["Anisotropic"].default_value = 0.55
    tc = nt.nodes.new("ShaderNodeTexCoord"); mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (0.015, 3.5, 1.0)
    nt.links.new(tc.outputs["Object"], mp.inputs["Vector"])
    nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 9.0; nz.inputs["Detail"].default_value = 10.0
    nt.links.new(mp.outputs["Vector"], nz.inputs["Vector"])
    bump = nt.nodes.new("ShaderNodeBump"); bump.inputs["Strength"].default_value = 0.10
    nt.links.new(nz.outputs["Fac"], bump.inputs["Height"]); nt.links.new(bump.outputs["Normal"], b.inputs["Normal"])
    tan = nt.nodes.new("ShaderNodeTangent"); tan.direction_type = "RADIAL"; tan.axis = "Z"
    if "Tangent" in b.inputs:
        tg = nt.nodes.new("ShaderNodeTangent"); tg.direction_type = "UV_MAP" if False else "RADIAL"
    return m

def mats_030():
    m = {}
    # bead-blasted black anodised aluminium: fine isotropic grain, satin, handling wear
    m["plate"] = brushed_black("plate", (0.010, 0.010, 0.011), 0.30)
    
    S.add_imperfections(m["plate"], 1.4, edge=(0.20, 0.20, 0.205), edge_amt=0.7, scratch=(0.11, 0.11, 0.115), scratch_amt=0.22, seed=1.0, bump=0.045)
    m["pocket"] = brushed_black("pocket", (0.008, 0.008, 0.009), 0.34)
    
    S.add_imperfections(m["pocket"], 1.2, edge=(0.17, 0.17, 0.175), edge_amt=0.5, scratch=(0.10, 0.10, 0.105), scratch_amt=0.18, seed=12.0, bump=0.04)
    # screen-print ink: warm off-white, not pure white
    m["ink"] = S.principled("ink", (0.70, 0.69, 0.64), 0.55)
    S.add_imperfections(m["ink"], 0.9, ink=True, seed=4.0, bump=0.01)
    m["inkdim"] = S.principled("inkdim", (0.30, 0.30, 0.29), 0.6)
    # matte moulded knob resin, slightly smoother cap, painted index
    m["knob"] = S.principled("knob", (0.012, 0.012, 0.013), 0.30, spec=0.55)
    S.add_imperfections(m["knob"], 1.0, edge=(0.075, 0.075, 0.078), edge_amt=0.5, coord="object", seed=2.0, bump=0.03)
    m["cap"] = S.principled("cap", (0.014, 0.014, 0.015), 0.16, spec=0.6)
    S.add_imperfections(m["cap"], 0.9, coord="object", seed=3.0, bump=0.02)
    m["index"] = S.principled("index", (0.74, 0.72, 0.66), 0.45)
    S.add_imperfections(m["index"], 0.6, ink=True, coord="object", seed=6.0, bump=0.01)
    # rubbery push-button caps, aged white plastic key
    m["button"] = S.principled("button", (0.020, 0.020, 0.022), 0.45, spec=0.45)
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
    m["oled"] = S.principled("oled", (0.0015, 0.0016, 0.0019), 0.35, spec=0.3)
    m["oledborder"] = S.principled("oledborder", (0.0006, 0.0006, 0.0007), 0.6, spec=0.2)
    cover = S.principled("cover", (1.0, 1.0, 1.0), 0.015, spec=0.5)
    b = cover.node_tree.nodes["Principled BSDF"]
    if "Transmission Weight" in b.inputs: b.inputs["Transmission Weight"].default_value = 1.0
    b.inputs["IOR"].default_value = 1.52
    S.add_imperfections(cover, 0.8, glass=True, seed=10.0, bump=0.002)
    m["cover"] = cover
    sb = bpy.data.materials.new("softbox"); sb.use_nodes = True
    nt = sb.node_tree; nt.nodes.remove(nt.nodes["Principled BSDF"])
    em = nt.nodes.new("ShaderNodeEmission"); em.inputs["Strength"].default_value = 0.35; em.inputs["Color"].default_value = (1.0, 0.98, 0.95, 1)
    gr = nt.nodes.new("ShaderNodeTexGradient"); gr.gradient_type = "SPHERICAL"
    tc = nt.nodes.new("ShaderNodeTexCoord")
    mp = nt.nodes.new("ShaderNodeMapping"); mp.inputs["Scale"].default_value = (1.0, 1.0, 1.0)
    nt.links.new(tc.outputs["Generated"], mp.inputs["Vector"])
    sub = nt.nodes.new("ShaderNodeVectorMath"); sub.operation = "SUBTRACT"; sub.inputs[1].default_value = (0.5, 0.5, 0.0)   # the glass sees the bottom face (z = 0)
    sc2 = nt.nodes.new("ShaderNodeVectorMath"); sc2.operation = "SCALE"; sc2.inputs["Scale"].default_value = 2.2
    nt.links.new(mp.outputs["Vector"], sub.inputs[0]); nt.links.new(sub.outputs["Vector"], sc2.inputs[0]); nt.links.new(sc2.outputs["Vector"], gr.inputs["Vector"])
    pw = nt.nodes.new("ShaderNodeMath"); pw.operation = "POWER"; pw.inputs[1].default_value = 1.6   # soft falloff, zero at the edge
    mul = nt.nodes.new("ShaderNodeMath"); mul.operation = "MULTIPLY"; mul.inputs[1].default_value = 0.35   # ~4 % reflected by the cover glass: a faint trace, no glare
    nt.links.new(gr.outputs["Fac"], pw.inputs[0]); nt.links.new(pw.outputs["Value"], mul.inputs[0]); nt.links.new(mul.outputs["Value"], em.inputs["Strength"])
    nt.links.new(em.outputs["Emission"], nt.nodes["Material Output"].inputs["Surface"])
    m["softbox"] = sb
    return m

# ------------------------------------------------------------------ geometry
def rrect(x, y, w, h, r, n=8):
    """Rounded rectangle outline in Blender coordinates from a design-unit rect (top-left x, y)."""
    return S.rounded_pts(x + w / 2, BY(y + h / 2), w, h, min(r, w / 2 - 0.01, h / 2 - 0.01), n)

def plate(name, outer, holes, ztop, thick, mat, bevel=0.8):
    """Filled plate with holes (2D curve, extruded, rounded edges): milled pockets look real at every edge."""
    cu = bpy.data.curves.new(name, "CURVE"); cu.dimensions = "2D"; cu.fill_mode = "BOTH"
    cu.extrude = thick / 2; cu.bevel_depth = bevel; cu.bevel_resolution = 5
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
    plate("faceplate", S.rounded_pts(W / 2, H / 2, W + 2, H + 2, 4.0), holes, 0.0, 5.0, m["plate"], bevel=1.6)
    # pocket floors (1.8 deep) with their own readout windows
    for b in range(5):
        x0 = CELL * b
        wins = [rrect(x0 + w[0], HW_TOP + w[1], w[2], w[3], 2.5) for w in (AMT_WIN, FRQ_WIN, Q_WIN)]
        plate(f"pocket{b}", rrect(x0 + 5, HW_TOP + 1, CELL - 10, HW_H - 8, 7.5), wins, -1.8, 4.0, m["pocket"], bevel=0.9)
        for k, w in enumerate((AMT_WIN, FRQ_WIN, Q_WIN)):
            slab(f"lcd{b}{k}", x0 + w[0] - 1, HW_TOP + w[1] - 1, w[2] + 2, w[3] + 2, -3.6, 1.0, m["lcd"], 3.0)
        # header lane: engraved line, mode legends and LED lenses, detent ticks around the lever
        S.box(f"hdr{b}", x0 + CELL / 2, BY(HW_TOP + HEADER), -1.8 + 0.02, CELL - 40, 0.7, 0.05, m["inkdim"])
        lx, ly = x0 + LEVER[0], HW_TOP + LEVER[1]
        for i, a in enumerate(ANG):
            ar = math.radians(a)
            tx, ty = lx + LAB_RX * math.sin(ar), ly - LAB_RY * math.cos(ar) - 4
            ink(f"ml{b}{i}", MODES[i], tx, ty, -1.8 + 0.02, 13.5, m["ink"])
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
            ink(f"tsl{b}", "SHELF", tx - 33, ty, -1.8 + 0.02, 10.5, m["ink"])
            ink(f"tsr{b}", "HP" if b == 0 else "LP", tx + 30, ty, -1.8 + 0.02, 10.5, m["ink"])
        for sx in (x0 + 14, x0 + CELL - 14): screw(f"sc{b}{int(sx)}", sx, HW_TOP + HW_H - 16, -1.8, m["screw"])
    # top strip: trims (ticks, legends, LCD windows), push buttons with LED lenses, preset and meter windows
    for ((cx, cy), lab), w in zip(((IN_K, "INPUT"), (OUT_K, "OUTPUT")), IO_WIN):
        ticks(f"io{lab}", cx, cy, IO_D, 0.02, m["ink"], small=True)
        ink(f"iol{lab}", lab, w[0] + 1, 17, 0.02, 12.5, m["ink"], "LEFT")
        slab(f"iolcd{lab}", w[0] - 1, w[1] - 1, w[2] + 2, w[3] + 2, -2.2, 1.0, m["lcd"], 2.5)
    for k, (lab, x, w, lamp) in enumerate(TOP_BTNS):
        plate(f"btnbez{k}", rrect(x - 3, 13, w + 6, 38, 6.0), [rrect(x - 0.6, 15.4, w + 1.2, 33.2, 4.6)], 0.5, 1.5, m["bezel"], bevel=0.5)
        S.box(f"btn{k}", x + w / 2, BY(32), 1.0, w - 1.0, 31.0, 4.0, m["button"], bevel=2.2)
        if lamp: led(f"bled{k}", x + 13, 32, 3.0, m["led"], r=2.6)
        if lab: ink(f"btl{k}", lab, x + w / 2 + (8 if lamp else 0), 32, 3.05, 13.0, m["ink"])
    ink("pl_a", "‹", PRESET[0] + 15, 32, 0.02, 0.1, m["ink"])   # arrows are drawn live; keep the window clean
    slab("presetlcd", PRESET[0] - 1, PRESET[1] - 1, PRESET[2] + 2, PRESET[3] + 2, -2.2, 1.0, m["lcd"], 3.0)
    slab("meterlcd", METER[0] - 1, METER[1] - 1, METER[2] + 2, METER[3] + 2, -2.2, 1.0, m["lcd"], 3.0)
    for i in range(4):   # unlit LED ladders: 12 segments per column
        x = METER[0] + 6 + (i // 2) * 42 + (i % 2) * 17
        for s in range(12):
            S.box(f"seg{i}{s}", x + 6, BY(METER[1] + 3 + s * 2.45 + 0.9), -1.15, 11.0, 1.8, 0.08, m["led"])
    ink("min", "IN", METER[0] + 2, 11.5, 0.02, 9.0, m["ink"], "LEFT"); ink("mout", "OUT", METER[0] + 44, 11.5, 0.02, 9.0, m["ink"], "LEFT")
    ink("brand", "MQ-5", 16, 22, 0.02, 25.0, m["ink"], "LEFT")
    ink("brand2", "R4N", 17, 47, 0.02, 11.0, m["ink"], "LEFT")
    S.box("topline", W / 2, BY(TOP_H), 0.01, W - 24, 0.8, 0.05, m["inkdim"])
    # display: smoked glass well (the plot is drawn by the plug-in, the glass overlay adds the reflections back)
    # the screen module: dark bezel lip inside the milled window, the panel (black inactive border around a true-black
    # active area) and a transmissive cover glass with smudges and dust; a dim studio softbox above shows in the glass
    plate("lip", rrect(dx - 0.5, dy - 0.5, dw + 1, dh + 1, 3.0), [rrect(dx + LIP, dy + LIP, dw - 2 * LIP, dh - 2 * LIP, 1.5)], -0.9, 3.5, m["bezel"], bevel=0.6)
    slab("oled_border", dx + LIP - 1, dy + LIP - 1, dw - 2 * LIP + 2, dh - 2 * LIP + 2, -3.4, 1.0, m["oledborder"], 1.5)
    ax, ay, aw, ah = ACTIVE
    slab("oled_active", ax, ay, aw, ah, -3.35, 1.0, m["oled"], 0.6)
    slab("coverglass", dx + LIP - 0.5, dy + LIP - 0.5, dw - 2 * LIP + 1, dh - 2 * LIP + 1, -1.3, 1.2, m["cover"], 1.8)
    sb = S.box("softbox", dx + dw * 0.30, BY(dy + dh * 0.20), 1200, dw * 1.1, dh * 1.6, 1.0, m["softbox"])
    sb.visible_camera = False; sb.visible_diffuse = False; sb.visible_shadow = False; sb.visible_transmission = False
    # rack-style corner screws on the front plate


def lights():
    """Product-photography studio for black hardware: a large overhead softbox (the main light), three narrow strip
    lights that read only as highlights on bevels, chamfers, screw heads, caps and knob facets, a very dark room.
    None of them may mirror in the glass (glare): every glass surface is light-linked out."""
    def area(name, loc, target, size, sy, energy, color=(1.0, 0.985, 0.96)):
        l = bpy.data.lights.new(name, "AREA"); l.shape = "RECTANGLE"; l.size = size; l.size_y = sy; l.energy = energy; l.color = color
        o = S.link(bpy.data.objects.new(name, l)); o.location = loc
        o.rotation_euler = (Vector(target) - Vector(loc)).to_track_quat("-Z", "Y").to_euler()
        return o
    c = (W / 2, BY(H * 0.55), 0)
    area("key", (W * 0.35, BY(-700), 900), c, 2200, 700, LIGHTS["key"], (1.0, 0.95, 0.88))
    area("strip_l", (-650, BY(H * 0.45), 300), c, 80, 2200, LIGHTS["left"], (1.0, 0.97, 0.93))
    area("strip_r", (W + 650, BY(H * 0.50), 260), c, 80, 2200, LIGHTS["right"], (0.80, 0.88, 1.0))
    area("strip_t", (W * 0.5, BY(-650), 280), c, 2600, 80, LIGHTS["top"])
    # the product-shot reflector: a big panel above the faceplate whose emission fades from the upper left; the camera
    # never sees it, the dark dielectric anodising and the knobs reflect it as a soft studio gradient
    rm = bpy.data.materials.new("reflector"); rm.use_nodes = True
    nt = rm.node_tree; nt.nodes.remove(nt.nodes["Principled BSDF"])
    em = nt.nodes.new("ShaderNodeEmission"); em.inputs["Color"].default_value = (1.0, 0.985, 0.96, 1)
    tc = nt.nodes.new("ShaderNodeTexCoord"); sep = nt.nodes.new("ShaderNodeSeparateXYZ")
    nt.links.new(tc.outputs["Generated"], sep.inputs["Vector"])
    # diagonal ramp: 1 at the upper left (x 0, y 1) to 0 at the lower right, eased
    # top-to-bottom: full at the top edge, a third at the bottom, slightly brighter to the left
    d = nt.nodes.new("ShaderNodeMath"); d.operation = "MULTIPLY_ADD"; d.inputs[1].default_value = 1.0; d.inputs[2].default_value = 0.0
    nt.links.new(sep.outputs["Y"], d.inputs[0])
    r = nt.nodes.new("ShaderNodeMapRange"); r.inputs["From Min"].default_value = 0.15; r.inputs["From Max"].default_value = 0.95
    r.inputs["To Min"].default_value = 0.30; r.inputs["To Max"].default_value = 1.0
    r.interpolation_type = "SMOOTHSTEP"; nt.links.new(d.outputs["Value"], r.inputs["Value"])
    mul = nt.nodes.new("ShaderNodeMath"); mul.operation = "MULTIPLY"; mul.inputs[1].default_value = LIGHTS["reflector"]
    nt.links.new(r.outputs["Result"], mul.inputs[0]); nt.links.new(mul.outputs["Value"], em.inputs["Strength"])
    nt.links.new(em.outputs["Emission"], nt.nodes["Material Output"].inputs["Surface"])
    refl = S.box("reflector", W / 2, BY(H / 2), 900, W * 1.6, H * 1.8, 1.0, rm)
    refl.visible_camera = False; refl.visible_shadow = False; refl.visible_diffuse = False; refl.visible_transmission = False
    glass = [o for o in bpy.data.objects if o.name.startswith(("coverglass", "lcd", "iolcd", "presetlcd", "meterlcd", "keywell", "oled"))]
    if glass:
        coll = bpy.data.collections.new("glass_no_key")
        for o in glass: coll.objects.link(o)
        for name in ("key", "strip_l", "strip_r", "strip_t", "reflector"):
            lo = bpy.data.objects.get(name)
            if lo is None: continue
            lo.light_linking.receiver_collection = coll
            for co in coll.collection_objects: co.light_linking.link_state = "EXCLUDE"
    w = bpy.data.worlds.new("w"); w.use_nodes = True
    w.node_tree.nodes["Background"].inputs["Color"].default_value = (0.025, 0.025, 0.028, 1)
    w.node_tree.nodes["Background"].inputs["Strength"].default_value = LIGHTS["world"]
    bpy.context.scene.world = w

def setup(R, samples, transparent):
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"; sc.cycles.device = "CPU"; sc.cycles.samples = samples
    sc.cycles.use_denoising = True
    sc.view_settings.view_transform = "AgX"; sc.view_settings.look = LOOK; sc.view_settings.exposure = EXPOSURE
    sc.render.film_transparent = transparent
    sc.render.resolution_percentage = 100
    sc.render.image_settings.file_format = "PNG"; sc.render.image_settings.color_mode = "RGBA" if transparent else "RGB"
    sc.render.use_persistent_data = True

TILT = 14.0   # degrees: the camera looks slightly down on the panel (you see the top side of every raised part)

def ortho(cx, cy, w, h, R):
    """Orthographic camera tilted TILT degrees about x, looking down the panel from slightly above, aimed at (cx, cy)
    on the plate plane. It renders h*cos(TILT) units tall; stretch_back() restores the plate plane (z = 0) exactly to
    the editor's coordinates, so only raised parts move (by z*tan(TILT) downward) and show their upper sides."""
    t = math.radians(TILT)
    cam = bpy.data.cameras.new("cam"); cam.type = "ORTHO"; cam.ortho_scale = w; cam.sensor_fit = "HORIZONTAL"; cam.clip_end = 6000
    co = S.link(bpy.data.objects.new("cam", cam))
    target = Vector((cx, BY(cy), 0.0))
    co.location = target + Vector((0.0, math.sin(t), math.cos(t))) * 2000.0
    co.rotation_euler = (-t, 0.0, 0.0)         # -t about x: the view axis tips toward -y (down the panel)
    sc = bpy.context.scene; sc.camera = co
    sc.render.resolution_x, sc.render.resolution_y = int(round(w * R)), int(round(h * R * math.cos(t)))
    return co

def stretch_back(path, w_px, h_px):
    from PIL import Image
    im = Image.open(path)
    im.resize((w_px, h_px), Image.LANCZOS).save(path)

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
    w = ims[0].size[0]; h = w
    ims = [im.resize((w, h), Image.LANCZOS) for im in ims]   # undo the tilt's vertical compression
    import numpy as np
    # feather the outer 6 % of every cell to zero alpha: nothing can end in a hard edge at the cell border
    yy, xx = np.mgrid[0:h, 0:w].astype(np.float32)
    d = np.minimum(np.minimum(xx, w - 1 - xx), np.minimum(yy, h - 1 - yy)) / (0.06 * w)
    f = np.clip(d, 0.0, 1.0); f = f * f * (3 - 2 * f)
    sheet = Image.new("RGBA", (w, h * len(ims)))
    for i, im in enumerate(ims):
        a = np.asarray(im).astype(np.float32)
        a[..., 3] *= f
        sheet.paste(Image.fromarray(a.astype(np.uint8), "RGBA"), (0, i * h))
    sheet.save(out, optimize=True)
    for t in tiles: os.remove(t)

def glass_overlay(panel_path, out, R):
    """Reflections and smudges of the display glass as an additive RGBA overlay (from the panel render)."""
    from PIL import Image
    import numpy as np
    im = np.asarray(Image.open(panel_path).convert("RGB")).astype(np.float32) / 255.0
    x0, y0, w, h = (int(round(v * R)) for v in ACTIVE)
    crop = im[y0:y0 + h, x0:x0 + w]
    lum = crop.mean(axis=2)
    base = np.percentile(lum, 8)
    a = np.clip((lum - base) * 2.0, 0.0, 0.12)   # glass reflections stay faint: no glare over the plot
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
        if not CROP: stretch_back(png, int(round(W * a.R)), int(round(H * a.R)))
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
        strip_of(out, "lever030", 4, LEVER_CELL, zb, a.kR * 1.5, a.samples, lambda m, f, x, y, z: lever_sprite(m, ANG[f], x, y, z)); meta.append(f"lever030 {LEVER_CELL:g} 4")
    if "key" in only:
        def key(m, f, x, y, z):
            dz = -1.4 if f == 1 else 0.0
            k = S.box("key", x, BY(y), z + 3.4 + dz, KEY[2] - 1.6, KEY[2] - 1.6, 6.0, m["key"], bevel=2.0)
        strip_of(out, "key030", 2, KEY_CELL, -2.6, a.kR * 1.5, a.samples, key); meta.append(f"key030 {KEY_CELL:g} 2")
    if "toggle" in only:
        def tog(m, f, x, y, z):
            ang = math.radians(-50.0 if f == 0 else 50.0)       # lean toward SHELF (left) or HP/LP (right)
            base = Vector((x, BY(y), z + 4.6))                  # pivot at the top of the bushing (bushing is in the panel)
            L, r = 15.0, 1.7
            d = Vector((math.sin(ang), 0.0, math.cos(ang)))
            S.cylinder("tcollar", 3.0, 1.2, 32, m["metal"], x, BY(y), z + 3.4, bevel=0.5)
            bat = S.cylinder("tbat", r, L, 32, m["metal"], 0, 0, 0, bevel=0.5)
            c = base + d * (L / 2)              # the cylinder mesh is centred on its origin: place its middle
            bat.location = c; bat.rotation_euler = (0, ang, 0)
            tip = base + d * L
            bm = bmesh.new(); bmesh.ops.create_uvsphere(bm, u_segments=32, v_segments=16, radius=2.5)
            o = S.mesh_obj("ttip", bm, m["metal"]); o.location = tip
            for p in o.data.polygons: p.use_smooth = True
        strip_of(out, "toggle030", 2, TOGGLE_CELL, zb, a.kR * 1.5, a.samples, tog); meta.append(f"toggle030 {TOGGLE_CELL:g} 2")
    if meta:
        with open(os.path.join(out, "meta030.txt"), "a") as f: f.write("\n".join(meta) + "\n")

if __name__ == "__main__":
    main()
