"""MQ-5 hardware panel: repeatable Blender scene + render (D14.2/D14.3).

Run (Blender 5.3.1 as Python module, or `blender -b -P`):
    python mq5_scene.py --palette midnight --state neutral --view expanded --out out.png [--samples 48]
    python mq5_scene.py --view knob --palette graphite --out knob.png        # 2x knob close-up

Units: 1 Blender unit = 1 logical px at 100 % (orthographic camera along the panel normal).
Every palette uses the same camera, geometry, lights and exposure; only materials change.
No third-party artwork; the CL-1B crop (R2) informed knob proportions only.
"""
import argparse, math, os, random, sys
import bpy, bmesh
from mathutils import Vector

W, H_HW, H_TOP = 1200.0, 560.0, 370.0
COLS = [136, 368, 600, 832, 1064]
ROW_SEL, ROW_AMT, ROW_FRQ, ROW_Q, ROW_BTN, ROW_GLOBAL = 34, 121, 253, 369, 447, 516
D_AMT, D_FRQ, D_Q = 100.0, 86.0, 78.0
ROW_NAME, STRIP_LINE_OFF, IO_X = None, 30, (188, 252)   # D14: band names sit beside the Amount dial
LEVER_DX = 46
STRIP_BTNS = [("AUTO GAIN", 340, 70), ("BYPASS", 420, 70), ("A", 474, 26), ("B", 506, 26), ("COPY", 548, 44)]

def set_layout(name):
    """D14: the original 560-unit hardware section.
    airy: re-spaced for numbered dial scales with breathing room. Columns move inward to leave a label gutter;
    every row is derived from clearances: scale outer extent (dial radius + 21 label radius + ~6 text) and at least
    16-18 units of clear space to the next element. Hardware section 680 units (expanded panel 1050)."""
    global H_HW, COLS, ROW_SEL, ROW_AMT, ROW_FRQ, ROW_Q, ROW_BTN, ROW_GLOBAL, ROW_NAME, STRIP_LINE_OFF, IO_X, LEVER_DX, STRIP_BTNS
    if name == "airy":
        H_HW = 680.0
        COLS = [168, 384, 600, 816, 1032]          # 216 apart; Amount scale reaches 82 either side: 52 clear between
        ROW_NAME = 16                               # band name centred above the selector
        ROW_SEL = 60                                # selector + mode labels: 36..73
        ROW_AMT = 172                               # scale 95..243 (incl. end words)
        ROW_FRQ = 332                               # scale 262..384
        ROW_Q = 468                                 # scale 402..516
        ROW_BTN = 550                               # button 538..562
        ROW_GLOBAL = 626                            # strip line at 590; trims and labels to 660
        STRIP_LINE_OFF, IO_X = 44, (188, 268)         # line at 582; trims 80 apart (scales 16 clear)
        LEVER_DX = 54                                 # shape lever clear of the CLIP mode label
        STRIP_BTNS = [("AUTO GAIN", 356, 70), ("BYPASS", 444, 70), ("A", 500, 26), ("B", 536, 26), ("COPY", 584, 44)]
    else:
        H_HW, COLS = 560.0, [136, 368, 600, 832, 1064]
        ROW_SEL, ROW_AMT, ROW_FRQ, ROW_Q, ROW_BTN, ROW_GLOBAL = 34, 121, 253, 369, 447, 516
        ROW_NAME, STRIP_LINE_OFF, IO_X = None, 30, (188, 252)
        LEVER_DX = 46
        STRIP_BTNS = [("AUTO GAIN", 340, 70), ("BYPASS", 420, 70), ("A", 474, 26), ("B", 506, 26), ("COPY", 548, 44)]

PALETTES = {
    # panel base, panel roughness, metallic, print colour, knob body, cap insert, cap metallic, anisotropic
    "midnight": dict(panel=(0.040, 0.052, 0.085), rough=0.22, metal=0.0, coat=0.6, print=(0.80, 0.72, 0.55),
                     knob=(0.012, 0.012, 0.013), cap=(0.012, 0.012, 0.013), capmetal=0.0, aniso=0.0, screw=(0.5, 0.5, 0.52)),
    "graphite": dict(panel=(0.040, 0.042, 0.045), rough=0.42, metal=0.35, coat=0.0, print=(0.78, 0.80, 0.82),
                     knob=(0.013, 0.013, 0.014), cap=(0.62, 0.63, 0.65), capmetal=1.0, aniso=0.6, screw=(0.6, 0.6, 0.62)),
    "champagne": dict(panel=(0.56, 0.45, 0.30), rough=0.30, metal=1.0, coat=0.0, print=(0.035, 0.028, 0.020),
                      knob=(0.012, 0.012, 0.012), cap=(0.012, 0.012, 0.012), capmetal=0.0, aniso=0.8, screw=(0.45, 0.4, 0.33)),
    "deepblue": dict(panel=(0.030, 0.060, 0.115), rough=0.35, metal=0.0, coat=0.25, print=(0.86, 0.87, 0.88),
                     knob=(0.012, 0.012, 0.013), cap=(0.012, 0.012, 0.013), capmetal=0.0, aniso=0.0, screw=(0.55, 0.55, 0.58)),
}

def ycoord(px_from_top_of_hw):  # hardware section y (top-down px) -> Blender Y (up)
    return H_HW - px_from_top_of_hw

# ------------------------------------------------------------------ materials
def principled(name, base, rough, metal=0.0, coat=0.0, aniso=0.0, spec=0.5):
    m = bpy.data.materials.new(name); m.use_nodes = True
    b = m.node_tree.nodes["Principled BSDF"]
    b.inputs["Base Color"].default_value = (*base, 1.0)
    b.inputs["Roughness"].default_value = rough
    b.inputs["Metallic"].default_value = metal
    if "Coat Weight" in b.inputs: b.inputs["Coat Weight"].default_value = coat
    if "Anisotropic" in b.inputs: b.inputs["Anisotropic"].default_value = aniso
    if "Specular IOR Level" in b.inputs: b.inputs["Specular IOR Level"].default_value = spec
    return m

def resin(name, base):
    """Dark molded resin with micrograin (below a printed mark's width) and softer sidewalls."""
    m = principled(name, base, 0.20, spec=0.6)
    nt = m.node_tree; b = nt.nodes["Principled BSDF"]
    noise = nt.nodes.new("ShaderNodeTexNoise"); noise.inputs["Scale"].default_value = 900.0
    bump = nt.nodes.new("ShaderNodeBump"); bump.inputs["Strength"].default_value = 0.04
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"]); nt.links.new(bump.outputs["Normal"], b.inputs["Normal"])
    rr = nt.nodes.new("ShaderNodeMapRange"); rr.inputs["To Min"].default_value = 0.16; rr.inputs["To Max"].default_value = 0.26
    nt.links.new(noise.outputs["Fac"], rr.inputs["Value"]); nt.links.new(rr.outputs["Result"], b.inputs["Roughness"])
    return m

def finish_paint(name, base, kind):
    """Industrial paint finishes, in design units (1 unit = 1 px at 100 %).
    hammertone: dimpled metallic-flake paint (broadcast and test gear); wrinkle: fine crinkle paint;
    satin: plain satin enamel with a faint orange-peel."""
    if kind == "gloss":       # piano lacquer
        return principled(name, base, 0.08, metal=0.0, coat=1.0, spec=0.6)
    if kind == "glass":       # smoked glass front
        return principled(name, base, 0.03, metal=0.0, coat=1.0, spec=0.8)
    if kind == "hammertone":
        m = principled(name, base, 0.40, metal=0.55, coat=0.15, spec=0.5)
    elif kind == "anodised":  # bead-blasted anodised aluminium
        m = principled(name, base, 0.48, metal=0.35, coat=0.0, spec=0.5)
    elif kind == "softtouch": # rubberised, velvety
        m = principled(name, base, 0.85, metal=0.0, coat=0.0, spec=0.25)
    elif kind == "wrinkle":
        m = principled(name, base, 0.62, metal=0.0, coat=0.0, spec=0.4)
    else:
        m = principled(name, base, 0.42, metal=0.0, coat=0.2, spec=0.5)
    nt = m.node_tree; b = nt.nodes["Principled BSDF"]
    tc = nt.nodes.new("ShaderNodeTexCoord")
    bump = nt.nodes.new("ShaderNodeBump")
    if kind == "hammertone":
        vo = nt.nodes.new("ShaderNodeTexVoronoi"); vo.inputs["Scale"].default_value = 0.12
        if "Randomness" in vo.inputs: vo.inputs["Randomness"].default_value = 1.0
        nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 0.05; nz.inputs["Detail"].default_value = 4
        mixv = nt.nodes.new("ShaderNodeVectorMath"); mixv.operation = "ADD"
        sc = nt.nodes.new("ShaderNodeVectorMath"); sc.operation = "SCALE"; sc.inputs["Scale"].default_value = 6.0
        nt.links.new(tc.outputs["Object"], mixv.inputs[0]); nt.links.new(nz.outputs["Color"], sc.inputs[0])
        nt.links.new(sc.outputs["Vector"], mixv.inputs[1]); nt.links.new(mixv.outputs["Vector"], vo.inputs["Vector"])
        nt.links.new(vo.outputs["Distance"], bump.inputs["Height"]); bump.inputs["Strength"].default_value = 0.35
        # slight tone variation between dimples, like real hammer paint
        cr = nt.nodes.new("ShaderNodeMix"); cr.data_type = "RGBA"; cr.inputs["Factor"].default_value = 0.18
        cr.inputs["A"].default_value = (*base, 1.0); cr.inputs["B"].default_value = (*(c * 1.35 for c in base), 1.0)
        nt.links.new(vo.outputs["Distance"], cr.inputs["Factor"]); nt.links.new(cr.outputs["Result"], b.inputs["Base Color"])
    elif kind in ("anodised", "softtouch"):
        nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 4.0; nz.inputs["Detail"].default_value = 6
        nt.links.new(tc.outputs["Object"], nz.inputs["Vector"]); nt.links.new(nz.outputs["Fac"], bump.inputs["Height"])
        bump.inputs["Strength"].default_value = 0.06 if kind == "anodised" else 0.02
    elif kind == "wrinkle":
        nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 1.6; nz.inputs["Detail"].default_value = 12
        nt.links.new(tc.outputs["Object"], nz.inputs["Vector"]); nt.links.new(nz.outputs["Fac"], bump.inputs["Height"])
        bump.inputs["Strength"].default_value = 0.25
    else:
        nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = 0.6; nz.inputs["Detail"].default_value = 3
        nt.links.new(tc.outputs["Object"], nz.inputs["Vector"]); nt.links.new(nz.outputs["Fac"], bump.inputs["Height"])
        bump.inputs["Strength"].default_value = 0.04
    nt.links.new(bump.outputs["Normal"], b.inputs["Normal"])
    return m

def screen_glass(name, base, rough, emit):
    """Display glass. With emit > 0 the display lights the room (dark-studio look) but the camera still sees dark glass:
    camera rays get the glass shader, every other ray gets the emission."""
    m = principled(name, base, rough, spec=0.7)
    if emit <= 0: return m
    nt = m.node_tree; b = nt.nodes["Principled BSDF"]; out = nt.nodes["Material Output"]
    em = nt.nodes.new("ShaderNodeEmission"); em.inputs["Color"].default_value = (*LIGHT.get("screen_color", (0.78, 0.84, 1.0)), 1.0)
    em.inputs["Strength"].default_value = emit
    lp = nt.nodes.new("ShaderNodeLightPath"); mix = nt.nodes.new("ShaderNodeMixShader")
    nt.links.new(lp.outputs["Is Camera Ray"], mix.inputs["Fac"])
    nt.links.new(em.outputs["Emission"], mix.inputs[1]); nt.links.new(b.outputs["BSDF"], mix.inputs[2])
    nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
    return m

# Display hardware. "flat": plain glass window (original D14 look). Analog types:
#   "crt":  thick bezel with rounded opening, recessed tube walls, domed glass (oscilloscope / monitor tube)
#   "window": smoked filter window with small corner radius, shallow recess (VFD or LED dot-matrix behind glass)
DISPLAY = dict(type="flat")
# Scene options. ticks/readouts False: no printed dial scales and no readout windows (the plug-in draws numbered scales).
# state: optional dict(amt, frq, q, modes) overriding the dial positions and band modes of the "moving" state.
SCENE = dict(ticks=True, readouts=True, rowlab_x=40, state=None, detail=False, strip_minimal=False)

def rounded_pts(cx, cy, w, h, r, n=10):
    pts = []
    for (qx, qy, a0) in ((cx + w / 2 - r, cy + h / 2 - r, 0), (cx - w / 2 + r, cy + h / 2 - r, 90),
                         (cx - w / 2 + r, cy - h / 2 + r, 180), (cx + w / 2 - r, cy - h / 2 + r, 270)):
        for i in range(n + 1):
            a = math.radians(a0 + 90 * i / n); pts.append((qx + r * math.cos(a), qy + r * math.sin(a)))
    return pts

def frame(name, outer, inner, z, depth, mat, bevel=1.5):
    """Plate with a hole: a filled 2D curve (outer + inner outline), extruded, with rounded edges."""
    cu = bpy.data.curves.new(name, "CURVE"); cu.dimensions = "2D"; cu.fill_mode = "BOTH"
    cu.extrude = depth / 2; cu.bevel_depth = bevel; cu.bevel_resolution = 3
    for pts in (outer, inner):
        sp = cu.splines.new("POLY"); sp.points.add(len(pts) - 1)
        for i, (x, y) in enumerate(pts): sp.points[i].co = (x, y, 0, 1)
        sp.use_cyclic_u = True
    ob = link(bpy.data.objects.new(name, cu)); ob.location = (0, 0, z); ob.data.materials.append(mat)
    return ob

def analog_display(gx0, gy0, gw, gh, mats):
    cx, cy = gx0 + gw / 2, gy0 + gh / 2
    crt = DISPLAY["type"] == "crt"
    r_in = 30 if crt else 6
    rim = 22 if crt else 12
    # raised bezel with a rounded opening
    frame("bezel", rounded_pts(cx, cy, gw + 2 * rim, gh + 2 * rim, 14 if crt else 6), rounded_pts(cx, cy, gw, gh, r_in),
          (8 if crt else 4), (10 if crt else 6), mats["bezel"], bevel=2.0)
    # recess walls (the tube or window well), dark
    frame("well", rounded_pts(cx, cy, gw + 4, gh + 4, r_in + 2), rounded_pts(cx, cy, gw - 2, gh - 2, r_in - 1),
          -2, 10, mats["bezel"], bevel=0.5)
    # glass: domed for a tube, flat for a filter window; edges hidden under the bezel
    bm = bmesh.new()
    bmesh.ops.create_grid(bm, x_segments=96, y_segments=32, size=0.5)
    dome = 5.0 if crt else 0.0
    for v in bm.verts:
        u, w = v.co.x * 2, v.co.y * 2
        v.co = Vector((cx + v.co.x * gw, cy + v.co.y * gh, -1.0 + dome * (1 - u * u) * (1 - w * w)))
    scr = mesh_obj("screen", bm, mats["glass"])
    for poly in scr.data.polygons: poly.use_smooth = True
    return scr

FINISHES = ("hammertone", "wrinkle", "satin", "anodised", "softtouch", "gloss", "glass")

def brushed(name, base, rough, metal, aniso, coat):
    m = principled(name, base, rough, metal, coat, aniso)
    if aniso > 0:
        nt = m.node_tree; b = nt.nodes["Principled BSDF"]
        tc = nt.nodes.new("ShaderNodeTexCoord"); mp = nt.nodes.new("ShaderNodeMapping")
        mp.inputs["Scale"].default_value = (0.02, 6.0, 1.0)
        noise = nt.nodes.new("ShaderNodeTexNoise"); noise.inputs["Scale"].default_value = 40.0; noise.inputs["Detail"].default_value = 8
        bump = nt.nodes.new("ShaderNodeBump"); bump.inputs["Strength"].default_value = 0.03
        nt.links.new(tc.outputs["Object"], mp.inputs["Vector"]); nt.links.new(mp.outputs["Vector"], noise.inputs["Vector"])
        nt.links.new(noise.outputs["Fac"], bump.inputs["Height"]); nt.links.new(bump.outputs["Normal"], b.inputs["Normal"])
    return m

# ------------------------------------------------------------------ geometry helpers
def link(obj): bpy.context.collection.objects.link(obj); return obj

def mesh_obj(name, bm, mat=None):
    me = bpy.data.meshes.new(name); bm.to_mesh(me); bm.free()
    ob = link(bpy.data.objects.new(name, me))
    if mat: ob.data.materials.append(mat)
    return ob

def box(name, x, y, z, sx, sy, sz, mat, bevel=0.0):
    bm = bmesh.new(); bmesh.ops.create_cube(bm, size=1.0)
    for v in bm.verts: v.co = Vector((v.co.x * sx, v.co.y * sy, v.co.z * sz))
    ob = mesh_obj(name, bm, mat); ob.location = (x, y, z)
    if bevel > 0:
        mod = ob.modifiers.new("bevel", "BEVEL"); mod.width = bevel; mod.segments = 3; mod.limit_method = "ANGLE"
    return ob

def cylinder(name, r, h, segs, mat, x, y, z, bevel=0.0):
    bm = bmesh.new()
    bmesh.ops.create_cone(bm, cap_ends=True, segments=segs, radius1=r, radius2=r, depth=h)
    ob = mesh_obj(name, bm, mat); ob.location = (x, y, z + h / 2)
    if bevel > 0:
        mod = ob.modifiers.new("bevel", "BEVEL"); mod.width = bevel; mod.segments = 3; mod.limit_method = "ANGLE"
    for p in ob.data.polygons: p.use_smooth = True
    return ob

def text(name, s, x, y, z, size, mat, align="CENTER"):
    cu = bpy.data.curves.new(name, "FONT"); cu.body = s; cu.size = size; cu.align_x = align; cu.align_y = "CENTER"
    cu.extrude = 0.02
    ob = link(bpy.data.objects.new(name, cu)); ob.location = (x, y, z); ob.data.materials.append(mat)
    return ob

# ------------------------------------------------------------------ knob (D14.3)
def knob(name, D, x, y, angle_deg, mats, seed):
    """Faceted molded knob: 11 subtly non-uniform grip facets, top bevel, cap .88 D, inset index."""
    rnd = random.Random(seed)
    facets, h = 11, 0.30 * D
    bm = bmesh.new()
    ring_b, ring_t = [], []
    for i in range(facets):
        a = 2 * math.pi * i / facets + rnd.uniform(-0.035, 0.035)
        r = D / 2 * (1 + rnd.uniform(-0.012, 0.012))
        ring_b.append(bm.verts.new((r * math.cos(a), r * math.sin(a), 0.0)))
        ring_t.append(bm.verts.new((0.955 * r * math.cos(a), 0.955 * r * math.sin(a), h)))
    for i in range(facets):
        j = (i + 1) % facets
        bm.faces.new((ring_b[i], ring_b[j], ring_t[j], ring_t[i]))
    bm.faces.new(list(reversed(ring_b))); bm.faces.new(ring_t)
    body = mesh_obj(name + "_body", bm, mats["knob"]); body.location = (x, y, 0)
    bev = body.modifiers.new("bevel", "BEVEL"); bev.width = 0.035 * D; bev.segments = 4; bev.limit_method = "ANGLE"; bev.angle_limit = math.radians(40)
    sub = body.modifiers.new("ws", "WEIGHTED_NORMAL")
    # molded cap (.88 D), slightly domed
    cap = cylinder(name + "_cap", 0.44 * D, 0.03 * D, 64, mats["cap"], x, y, h - 0.012 * D, bevel=0.012 * D)
    # inset index: .035 D wide from radius .10 D to .43 D
    L = 0.33 * D; w = 0.035 * D; rmid = (0.10 + 0.43) / 2 * D
    idx = box(name + "_idx", 0, 0, 0, w, L, 0.012 * D, mats["index"])
    top = h - 0.012 * D + 0.03 * D
    idx.location = (x + rmid * math.sin(math.radians(angle_deg)), y + rmid * math.cos(math.radians(angle_deg)), top - 0.004 * D)
    idx.rotation_euler = (0, 0, -math.radians(angle_deg))
    for o in (body, cap): o.rotation_euler = (0, 0, -math.radians(angle_deg))
    return body

def scale_ticks(prefix, D, x, y, mat, n=11, bipolar=False):
    R0, R1 = D / 2 + 5, D / 2 + 10   # short ring: readouts sit in the tick-free bottom sector
    for i in range(n):
        a = math.radians(-135 + 270 * i / (n - 1))
        big = i in (0, n - 1) or (bipolar and i == n // 2)
        r1 = R1 + (2 if big else 0)
        c = Vector((x + (R0 + r1) / 2 * math.sin(a), y + (R0 + r1) / 2 * math.cos(a), 0.6))
        t = box(f"{prefix}_t{i}", c.x, c.y, c.z, 1.6 if big else 1.1, r1 - R0, 0.2, mat)
        t.rotation_euler = (0, 0, -a)

def value_angle(v): return -135 + 270 * v

# ------------------------------------------------------------------ scene
# ------------------------------------------------------------------ manufacturing imperfections
# Layered micro-detail added on top of a material (SCENE["detail"]): fine surface grain, sparse micro-scratches in
# three directions, dust specks, faint fingerprint/handling smudges (roughness only), worn edges (convex edges found
# with an inside-AO probe) and, for printed ink, uneven ink density. Units are design units (1 = 0.4 mm on a 48 cm
# panel), so most features are sub-millimetre. coord "world" keeps every part unique; "object" lets the detail turn
# with a rotating dial sprite.
def _sock(n, name, out=False):
    socks = n.outputs if out else n.inputs
    for sk in socks:
        if sk.name == name and getattr(sk, "enabled", True): return sk
    return socks[name]

def _feed(nt, sock):
    if sock.is_linked: return sock.links[0].from_socket
    if sock.type == "RGBA":
        n = nt.nodes.new("ShaderNodeRGB"); n.outputs[0].default_value = sock.default_value; return n.outputs[0]
    n = nt.nodes.new("ShaderNodeValue"); n.outputs[0].default_value = sock.default_value; return n.outputs[0]

def _math(nt, op, a, b=None, clamp=False):
    n = nt.nodes.new("ShaderNodeMath"); n.operation = op; n.use_clamp = clamp
    for i, v in enumerate((a, b)):
        if v is None: continue
        if isinstance(v, (int, float)): n.inputs[i].default_value = v
        else: nt.links.new(v, n.inputs[i])
    return n.outputs[0]

def _range(nt, v, f0, f1, t0=0.0, t1=1.0):
    n = nt.nodes.new("ShaderNodeMapRange"); n.clamp = True
    nt.links.new(v, _sock(n, "Value"))
    _sock(n, "From Min").default_value = f0; _sock(n, "From Max").default_value = f1
    _sock(n, "To Min").default_value = t0; _sock(n, "To Max").default_value = t1
    return _sock(n, "Result", out=True)

def _mixc(nt, fac, a, b):
    n = nt.nodes.new("ShaderNodeMix"); n.data_type = "RGBA"; n.clamp_factor = True
    fs = [sk for sk in n.inputs if sk.name == "Factor"][0]
    A = [sk for sk in n.inputs if sk.name == "A" and sk.type == "RGBA"][0]; Bk = [sk for sk in n.inputs if sk.name == "B" and sk.type == "RGBA"][0]
    nt.links.new(fac, fs)
    for sk, v in ((A, a), (Bk, b)):
        if isinstance(v, tuple): sk.default_value = (*v[:3], 1.0)
        else: nt.links.new(v, sk)
    return [sk for sk in n.outputs if sk.type == "RGBA"][0]

def _noise(nt, co, scale, detail=2.0, offset=(0.0, 0.0, 0.0)):
    mp = nt.nodes.new("ShaderNodeMapping"); mp.inputs["Location"].default_value = offset
    nt.links.new(co, mp.inputs["Vector"])
    nz = nt.nodes.new("ShaderNodeTexNoise"); nz.inputs["Scale"].default_value = scale; nz.inputs["Detail"].default_value = detail
    nt.links.new(mp.outputs["Vector"], nz.inputs["Vector"])
    return nz.outputs["Fac"]

MAPS_DIR = os.path.join(os.path.dirname(os.path.abspath(__file__)), "maps")
_MAP_CACHE = {}

def _map(nt, co, name, seed, tile=400.0):
    img = _MAP_CACHE.get(name)
    try: stale = img is None or img.name not in bpy.data.images
    except ReferenceError: stale = True   # the scene was reset (sprite renders): load again
    if stale:
        img = bpy.data.images.load(os.path.join(MAPS_DIR, name + ".png"), check_existing=True)
        img.colorspace_settings.name = "Non-Color"; _MAP_CACHE[name] = img
    mp = nt.nodes.new("ShaderNodeMapping")
    mp.inputs["Scale"].default_value = (1.0 / tile, 1.0 / tile, 1.0 / tile)
    mp.inputs["Rotation"].default_value = (0.0, 0.0, seed * 2.399)          # golden-angle spread between materials
    mp.inputs["Location"].default_value = (seed * 0.618 % 1.0, seed * 0.382 % 1.0, 0.0)
    nt.links.new(co, mp.inputs["Vector"])
    tx = nt.nodes.new("ShaderNodeTexImage"); tx.image = img; tx.extension = "REPEAT"; tx.interpolation = "Linear"
    nt.links.new(mp.outputs["Vector"], tx.inputs["Vector"])
    return tx.outputs["Color"]

def add_imperfections(m, amount=1.0, edge=None, edge_amt=0.0, scratch=None, scratch_amt=0.0, ink=False, glass=False,
                      coord="world", seed=0.0, bump=0.03):
    nt = m.node_tree; b = nt.nodes["Principled BSDF"]
    if coord == "world":
        co = _sock(nt.nodes.new("ShaderNodeNewGeometry"), "Position", out=True)
    else:
        co = nt.nodes.new("ShaderNodeTexCoord").outputs["Object"]
    off = (seed * 37.1, seed * 11.7, seed * 5.3)
    # micro-scratches, dust and lint, fingerprints: tileable maps from imperfection_maps.py (400 units per tile),
    # sampled in world space with a per-material rotation/offset so no two surfaces repeat the same pattern
    sc_mask = _map(nt, co, "scratches", seed)
    dust = _map(nt, co, "dust", seed + 0.37)
    prints = _map(nt, co, "smudge", seed + 0.71)
    # handling smudges (roughness only) and fine grain
    smudge = _math(nt, "MAXIMUM", _range(nt, _noise(nt, co, 0.012, 3.0, (off[0], off[1], 3.0)), 0.40, 0.72, 0.0, 0.5), prints)
    grain = _noise(nt, co, 7.0, 8.0, off)
    # worn convex edges: an inside-AO probe sees less "room" near edges
    edge_mask = None
    if edge is not None and edge_amt > 0:
        ao = nt.nodes.new("ShaderNodeAmbientOcclusion"); ao.inside = True; ao.only_local = True
        ao.inputs["Distance"].default_value = 1.2
        edge_mask = _range(nt, _sock(ao, "AO", out=True), 0.75, 0.98, 1.0, 0.0)
    # colour
    col = _feed(nt, b.inputs["Base Color"])
    if ink:   # uneven screen-print ink density
        dens = _range(nt, _noise(nt, co, 2.2, 4.0, off), 0.3, 0.7, 0.82, 1.0)
        cm = nt.nodes.new("ShaderNodeVectorMath"); cm.operation = "SCALE"
        nt.links.new(col, cm.inputs[0]); nt.links.new(dens, _sock(cm, "Scale"))
        col = cm.outputs["Vector"]
    if edge_mask is not None: col = _mixc(nt, _math(nt, "MULTIPLY", edge_mask, edge_amt * amount), col, edge)
    if scratch is not None and scratch_amt > 0: col = _mixc(nt, _math(nt, "MULTIPLY", sc_mask, scratch_amt * amount), col, scratch)
    col = _mixc(nt, _math(nt, "MULTIPLY", dust, 0.75 * amount), col, (0.10, 0.10, 0.10) if not glass else (0.05, 0.05, 0.05))
    nt.links.new(col, b.inputs["Base Color"])
    # roughness
    r = _feed(nt, b.inputs["Roughness"])
    r = _math(nt, "ADD", r, _math(nt, "MULTIPLY", smudge, (0.16 if glass else 0.10) * amount))
    r = _math(nt, "ADD", r, _math(nt, "MULTIPLY", dust, 0.35 * amount))
    r = _math(nt, "SUBTRACT", r, _math(nt, "MULTIPLY", sc_mask, 0.18 * amount), clamp=True)
    nt.links.new(r, b.inputs["Roughness"])
    # normal: grain, scratch grooves, dust grains, chained onto any existing bump
    h = _math(nt, "ADD", _math(nt, "MULTIPLY", grain, 0.35), _math(nt, "MULTIPLY", sc_mask, -0.6))
    h = _math(nt, "ADD", h, _math(nt, "MULTIPLY", dust, 0.4))
    bm = nt.nodes.new("ShaderNodeBump"); bm.inputs["Strength"].default_value = bump * amount
    nt.links.new(h, bm.inputs["Height"])
    if b.inputs["Normal"].is_linked: nt.links.new(b.inputs["Normal"].links[0].from_socket, bm.inputs["Normal"])
    nt.links.new(bm.outputs["Normal"], b.inputs["Normal"])
    return m

def detail_mats(mats):
    """Apply manufacturing imperfections to a material set (anodised panel, moulded knobs, screen print, glass...)."""
    add_imperfections(mats["panel"], 1.8, edge=(0.22, 0.22, 0.23), edge_amt=0.55, scratch=(0.20, 0.20, 0.21), scratch_amt=0.6, seed=1.0, bump=0.05)
    add_imperfections(mats["knob"], 0.8, edge=(0.10, 0.10, 0.10), edge_amt=0.35, coord="object", seed=2.0, bump=0.02)
    add_imperfections(mats["cap"], 0.7, coord="object", seed=3.0, bump=0.015)
    add_imperfections(mats["print"], 0.6, ink=True, seed=4.0, bump=0.01)
    add_imperfections(mats["label"], 0.6, ink=True, seed=5.0, bump=0.01)
    add_imperfections(mats["index"], 0.5, ink=True, coord="object", seed=6.0, bump=0.01)
    add_imperfections(mats["button"], 0.9, edge=(0.09, 0.09, 0.095), edge_amt=0.4, seed=7.0)
    add_imperfections(mats["bezel"], 0.9, edge=(0.12, 0.12, 0.125), edge_amt=0.5, scratch=(0.10, 0.10, 0.10), scratch_amt=0.4, seed=8.0)
    add_imperfections(mats["glass"], 0.7, glass=True, seed=9.0, bump=0.004)
    return mats

def screw_material(name):
    """Stainless steel as on rack hardware: slightly satin, worn brighter on the dome's edge, tool marks in the recess."""
    m = principled(name, (0.50, 0.50, 0.51), 0.30, metal=1.0)
    return add_imperfections(m, 1.0, edge=(0.72, 0.72, 0.73), edge_amt=0.5, scratch=(0.80, 0.80, 0.81), scratch_amt=0.9, seed=11.0, bump=0.05)

def screw(name, x, y, mat, seed):
    """Pan-head Phillips screw: domed head (r 5, h 1.9) with a cut cross recess at a random angle, seated slightly."""
    rnd = random.Random(seed)
    bm = bmesh.new()
    bmesh.ops.create_uvsphere(bm, u_segments=64, v_segments=32, radius=1.0)
    bmesh.ops.delete(bm, geom=[v for v in bm.verts if v.co.z < -0.02], context="VERTS")
    for v in bm.verts: v.co = Vector((v.co.x * 5.2, v.co.y * 5.2, max(v.co.z, 0.0) ** 0.8 * 1.7))
    bmesh.ops.holes_fill(bm, edges=[e for e in bm.edges if e.is_boundary], sides=0)   # closed solid for the boolean
    bmesh.ops.recalc_face_normals(bm, faces=bm.faces)                                 # outward normals, or the cut eats the head
    head = mesh_obj(name, bm, mat); head.location = (x, y, -0.15)
    for poly in head.data.polygons: poly.use_smooth = True
    cb = bmesh.new()
    for (sx, sy) in ((4.2, 0.85), (0.85, 4.2)):   # Phillips recess about half the head diameter
        r = bmesh.ops.create_cube(cb, size=1.0)
        for v in r["verts"]: v.co = Vector((v.co.x * sx, v.co.y * sy, v.co.z * 3.0 + 1.9))
    cut = bpy.data.objects.new(name + "_recess", bpy.data.meshes.new(name + "_recess")); cb.to_mesh(cut.data); cb.free()
    link(cut); cut.location = (x, y, -0.15); cut.rotation_euler = (0, 0, math.radians(rnd.uniform(0, 180)))
    cut.hide_render = True; cut.hide_viewport = True
    mod = head.modifiers.new("recess", "BOOLEAN"); mod.operation = "DIFFERENCE"; mod.object = cut; mod.solver = "EXACT"
    mod.use_self = True; mod.use_hole_tolerant = True   # the cross is two overlapping bars: without these the cut eats the head
    return head

def make_mats(P):
    return {
        "panel": finish_paint("panel", P["panel"], P["finish"]) if P.get("finish") in FINISHES
                 else brushed("panel", P["panel"], P["rough"], P["metal"], P["aniso"], P["coat"]),
        "print": principled("print", P["print"], 0.45),
        "knob": (brushed("knob", P["knob"], 0.25, 1.0, 0.4, 0.0) if P.get("knobmetal")
                 else principled("knob", P["knob"], 0.06, coat=1.0, spec=0.6) if P.get("knobgloss") else resin("knob", P["knob"])),
        "cap": brushed("cap", P["cap"], 0.22 if P["capmetal"] else 0.24, P["capmetal"], 0.5 if P["capmetal"] else 0.0, 0.0) if P["capmetal"] else resin("cap", P["cap"]),
        "index": principled("index", P.get("index", (0.86, 0.82, 0.70)), 0.35),
        "label": principled("label", P.get("label", (0.86, 0.82, 0.70)), 0.35),
        "window": screen_glass("window", P.get("window", (0.004, 0.004, 0.005)), 0.06, LIGHT.get("readouts", 0.0)),
        "button": resin("button", (0.03, 0.03, 0.033)),
        "screw": principled("screw", P["screw"], 0.3, 1.0),
        "bezel": principled("bezel", (0.006, 0.006, 0.007), 0.18),
        "glass": screen_glass("glass", P.get("glass", (0.003, 0.004, 0.006)), 0.04, LIGHT.get("screen", 0.0)),
    }

def build(palette, state, view, production=False):
    """production=True: plug-in background layer. Moving parts (dials, mode selectors, shape levers) are left
    out and rendered as sprites by export_assets.py; FAV and level meters are omitted (not in the plug-in);
    settings buttons carry a static label."""
    bpy.ops.wm.read_factory_settings(use_empty=True)
    P = PALETTES[palette]
    mats = make_mats(P)
    if SCENE.get("detail"):
        detail_mats(mats)
        mats["screw"] = screw_material("screw_bo")
    def fixing(name, x, y):
        if SCENE.get("detail"): screw(name, x, y, mats["screw"], sum(ord(c) * (i + 1) for i, c in enumerate(name)))
        else: cylinder(name, 4.5, 1.5, 24, mats["screw"], x, y, 0, bevel=0.6)
    # hardware plate (bottom section, y in [0, 560]) and top plate (analyzer bezel, y in [560, 930])
    box("hw_plate", W / 2, H_HW / 2, -6, W, H_HW, 12, mats["panel"], bevel=2.5)
    if view in ("expanded", "knob"):
        top_mat = finish_paint("panel_top", P["panel"], P["top_finish"]) if P.get("top_finish") else mats["panel"]
        box("top_plate", W / 2, H_HW + H_TOP / 2, -6, W, H_TOP, 12, top_mat, bevel=2.5)
        gx0, gy0, gw, gh = 76, H_HW + (H_TOP - 324) / 2, 1048, 324
        if DISPLAY["type"] == "flat":
            box("bezel", gx0 + gw / 2, gy0 + gh / 2, 1.0, gw + 20, gh + 20, 4, mats["bezel"], bevel=3)
            box("screen", gx0 + gw / 2, gy0 + gh / 2, 3.2, gw, gh, 0.6, mats["glass"])
        else:
            analog_display(gx0, gy0, gw, gh, mats)
        for sx in (14, W - 14):
            for sy in (H_HW + 14, H_HW + H_TOP - 14):
                fixing(f"screw_{sx}_{sy}", sx, sy)
    for sx in (14, W - 14):
        for sy in (14, H_HW - 14):
            fixing(f"hscrew_{sx}_{sy}", sx, sy)

    # knob angles: neutral = bipolar centre / defaults; moving = active creative settings
    neutral = state == "neutral"
    amt = [0.5] * 5 if neutral else [0.62, 0.33, 0.28, 0.66, 0.70]
    frq = [0.50, 0.42, 0.50, 0.80, 0.90] if neutral else [0.44, 0.47, 0.50, 0.83, 0.93]
    qv = [0.38] * 5 if neutral else [0.38, 0.52, 0.45, 0.30, 0.38]
    modes = ["EQ", "EQ", "EQ", "EQ", "EQ"] if neutral else ["EQ", "PUMP", "COMP", "COMP", "EQ"]
    if SCENE.get("state"): amt, frq, qv, modes = (SCENE["state"][k] for k in ("amt", "frq", "q", "modes"))
    for i, cx in enumerate(COLS):
        b = f"b{i+1}"
        if not production:
            knob(b + "_amt", D_AMT, cx, ycoord(ROW_AMT), value_angle(amt[i]), mats, 100 + i)
            knob(b + "_frq", D_FRQ, cx, ycoord(ROW_FRQ), value_angle(frq[i]), mats, 200 + i)
            knob(b + "_q", D_Q, cx, ycoord(ROW_Q), value_angle(qv[i]), mats, 300 + i)
        if SCENE["ticks"]:   # off: the plug-in draws mode-dependent numbered scales itself
            scale_ticks(b + "_amt", D_AMT, cx, ycoord(ROW_AMT), mats["print"], 11, True)
            scale_ticks(b + "_frq", D_FRQ, cx, ycoord(ROW_FRQ), mats["print"], 11)
            scale_ticks(b + "_q", D_Q, cx, ycoord(ROW_Q), mats["print"], 9)
        # numeric readout windows beneath each dial (digits are drawn by the UI)
        # readout inside the tick-free 90-degree sector below the dial (>= 8 px to the next hit region)
        for row, D in ((ROW_AMT, D_AMT), (ROW_FRQ, D_FRQ), (ROW_Q, D_Q)) if SCENE["readouts"] else ():
            box(f"{b}_win{row}", cx, ycoord(row + D / 2 + 9), 0.2, 56, 13, 1.0, mats["window"], bevel=1.5)
        # mode selector (4-position lever) and, on B1/B5, shape toggle
        sel_angle = {"EQ": -60, "PUMP": -20, "COMP": 20, "CLIP": 60}[modes[i]]
        ox = cx - (26 if i in (0, 4) else 0)
        if not production:
            knob(b + "_sel", 26, ox, ycoord(ROW_SEL), sel_angle, mats, 400 + i)
        for k, lab in enumerate(["EQ", "PUMP", "COMP", "CLIP"]):
            a = math.radians(-60 + 40 * k)
            text(f"{b}_ml{k}", lab, ox + 30 * math.sin(a) * 1.6, ycoord(ROW_SEL) + 22 * math.cos(a) - 2, 0.5, 7.0, mats["print"])
        if i in (0, 4):
            if not production:
                tog = box(f"{b}_shape", cx + LEVER_DX, ycoord(ROW_SEL) + (5 if neutral else -5), 3, 10, 14, 6, mats["button"], bevel=2)
            box(f"{b}_shslot", cx + LEVER_DX, ycoord(ROW_SEL), 0.2, 14, 28, 1, mats["window"], bevel=2)
            text(f"{b}_shl", "SHELF", cx + LEVER_DX, ycoord(ROW_SEL) + 21, 0.5, 6.0, mats["print"])
            text(f"{b}_pal", "HP" if i == 0 else "LP", cx + LEVER_DX, ycoord(ROW_SEL) - 21, 0.5, 6.0, mats["print"])
        # contextual settings button
        box(f"{b}_btn", cx, ycoord(ROW_BTN), 2.5, 128, 24, 5, mats["button"], bevel=3)
        if not (production and SCENE.get("live_btn_labels")):   # mono: the plug-in prints "<MODE> SETTINGS" itself
            text(f"{b}_btnl", "SETTINGS" if production else f"{modes[i]} SETTINGS", cx, ycoord(ROW_BTN), 5.2, 8.0, mats["label"])
        if ROW_NAME is None: text(f"{b}_name", f"B{i+1}", cx - 74, ycoord(ROW_AMT) + 44, 0.5, 11.0, mats["print"], "LEFT")
        else: text(f"{b}_name", f"BAND {i+1}", cx, ycoord(ROW_NAME), 0.5, 8.5, mats["print"])
    for row, lab in ((ROW_AMT, "AMOUNT"), (ROW_FRQ, "FREQUENCY"), (ROW_Q, "Q")):
        text(f"rowlab_{row}", lab, SCENE["rowlab_x"], ycoord(row), 0.5, 8.0, mats["print"])
    # global strip
    gy = ycoord(ROW_GLOBAL)
    box("strip_line", W / 2, gy + STRIP_LINE_OFF, 0.3, W - 80, 1.0, 0.4, mats["print"])
    text("brand", "R4N  MQ-5", 40, gy, 0.5, 12, mats["print"], "LEFT")
    if not production: knob("in_k", 40, IO_X[0], gy, value_angle(0.5), mats, 900)
    text("in_l", "INPUT", IO_X[0], gy - 30, 0.5, 7, mats["print"])
    if not production: knob("out_k", 40, IO_X[1], gy, value_angle(0.5), mats, 901)
    text("out_l", "OUTPUT", IO_X[1], gy - 30, 0.5, 7, mats["print"])
    for k, (lab, x, wbtn) in enumerate(STRIP_BTNS):
        box(f"gbtn{k}", x, gy, 2.5, wbtn, 22, 5, mats["button"], bevel=3)
        text(f"gbl{k}", lab, x, gy, 5.2, 7.5, mats["label"])
    if not production and not SCENE.get("strip_minimal"):
      box("meter_in", 668, gy + 6, 0.2, 110, 9, 1, mats["window"], bevel=1); text("mil", "IN", 600, gy + 6, 0.5, 7, mats["print"])
    if not production and not SCENE.get("strip_minimal"):
      box("meter_out", 668, gy - 7, 0.2, 110, 9, 1, mats["window"], bevel=1); text("mol", "OUT", 598, gy - 7, 0.5, 7, mats["print"])
    box("preset_win", 840, gy, 0.2, 180, 22, 1, mats["window"], bevel=2); text("prl", "PRESET", 840, gy - 22, 0.5, 7, mats["print"])
    for k, (lab, x) in enumerate([("FAV", 958), ("SCALE", 1012), ("SPECTRUM", 1104)]):
        if (production or SCENE.get("strip_minimal")) and lab == "FAV": continue
        box(f"gbtn2{k}", x, gy, 2.5, 40 if lab == "FAV" else (52 if lab == "SCALE" else 92), 22, 5, mats["button"], bevel=3)
        text(f"gbl2{k}", lab, x, gy, 5.2, 7.5, mats["label"])

    lights_and_world()
    camera(view)

# Lighting levels (brightness studies override these through export_assets.py).
LIGHT = dict(key=5.0e7, world=0.55, warm=(1.0, 1.0, 1.0), studio=True, screen=0.0, readouts=0.0)
VIEW = "AgX"   # display transform; "Standard" keeps colours clean and saturated (mood studies)

def lights_and_world():
    # lights: broad upper-left key + narrow rim cards (controlled rectangular highlights)
    def area(name, loc, rot, size, sy, energy):
        l = bpy.data.lights.new(name, "AREA"); l.shape = "RECTANGLE"; l.size = size; l.size_y = sy; l.energy = energy; l.color = LIGHT["warm"]
        o = link(bpy.data.objects.new(name, l)); o.location = loc; o.rotation_euler = rot
    if LIGHT.get("studio", True):
        area("key", (-300, H_HW + 700, 900), (math.radians(-40), math.radians(-25), 0), 900, 500, LIGHT["key"])
    # No overhead fill: with an orthographic camera on the panel normal it would mirror straight into
    # the lens off glossy finishes. Ambient comes from the dim world instead.
    if LIGHT.get("graze", 0.0) > 0:
        # faint, low-angle room light from the upper left: reveals surface texture, edges and screw domes
        l = bpy.data.lights.new("graze", "AREA"); l.shape = "RECTANGLE"; l.size = 300; l.size_y = 300
        l.energy = LIGHT["graze"]; l.color = (1.0, 0.97, 0.92)
        o = link(bpy.data.objects.new("graze", l)); o.location = (-500, H_HW + H_TOP + 300, 260)
        o.rotation_euler = (math.radians(-55), math.radians(-60), 0)
    if LIGHT.get("spill", 0.0) > 0:
        # dark studio: the display's light spilling down over the controls (soft, cool, falls off downwards)
        l = bpy.data.lights.new("spill", "AREA"); l.shape = "RECTANGLE"; l.size = LIGHT.get("spill_w", 1048); l.size_y = LIGHT.get("spill_h", 160)
        l.energy = LIGHT["spill"]; l.color = LIGHT.get("screen_color", (0.80, 0.86, 1.0))
        o = link(bpy.data.objects.new("spill", l)); o.location = (W / 2, H_HW + LIGHT.get("spill_y", 70), LIGHT.get("spill_z", 240))
        o.rotation_euler = (math.radians(LIGHT.get("spill_tilt", -58)), 0, 0)
        # the display glass must not mirror this light (it would show as a bright band): exclude it via light linking
        scr = bpy.data.objects.get("screen")
        if scr is not None:
            coll = bpy.data.collections.new("spill_receivers")
            coll.objects.link(scr)
            o.light_linking.receiver_collection = coll
            for co in coll.collection_objects:   # the collection holds only the display glass
                co.light_linking.link_state = "EXCLUDE"
    if LIGHT.get("studio", True):
        area("rim_r", (W + 400, H_HW / 2, 260), (0, math.radians(70), 0), 60, 900, 2.0e6)
        area("rim_b", (W / 2, -350, 220), (math.radians(65), 0, 0), 1400, 40, 1.6e6)
    world = bpy.data.worlds.new("w"); world.use_nodes = True
    world.node_tree.nodes["Background"].inputs["Color"].default_value = (0.03, 0.03, 0.035, 1)
    world.node_tree.nodes["Background"].inputs["Strength"].default_value = LIGHT["world"]
    bpy.context.scene.world = world

def camera(view):
    # orthographic camera along the panel normal
    cam = bpy.data.cameras.new("cam"); cam.type = "ORTHO"
    co = link(bpy.data.objects.new("cam", cam)); bpy.context.scene.camera = co
    sc = bpy.context.scene
    if view == "expanded":
        cam.ortho_scale = W; co.location = (W / 2, (H_HW + H_TOP) / 2, 1500); sc.render.resolution_x, sc.render.resolution_y = int(W), int(H_HW + H_TOP)
    elif view == "compact":
        cam.ortho_scale = W; co.location = (W / 2, H_HW / 2, 1500); sc.render.resolution_x, sc.render.resolution_y = int(W), int(H_HW)
    else:  # knob close-up at 2x: amount knob of B3
        cam.ortho_scale = 180; co.location = (COLS[2], ycoord(ROW_AMT), 1500); sc.render.resolution_x = sc.render.resolution_y = 360
    cam.clip_end = 5000

def render(out, samples):
    sc = bpy.context.scene
    sc.render.engine = "CYCLES"; sc.cycles.device = "CPU"; sc.cycles.samples = samples
    sc.cycles.use_denoising = True
    sc.view_settings.view_transform = VIEW; sc.view_settings.look = "None"   # display transform applied once
    sc.render.image_settings.file_format = "PNG"; sc.render.image_settings.color_mode = "RGB"
    sc.render.filepath = out
    bpy.ops.render.render(write_still=True)

if __name__ == "__main__":
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    ap = argparse.ArgumentParser()
    ap.add_argument("--palette", default="midnight", choices=sorted(PALETTES))
    ap.add_argument("--state", default="neutral", choices=["neutral", "moving"])
    ap.add_argument("--view", default="expanded", choices=["expanded", "compact", "knob"])
    ap.add_argument("--samples", type=int, default=48)
    ap.add_argument("--out", required=True)
    a = ap.parse_args(argv)
    build(a.palette, a.state, a.view)
    render(a.out, a.samples)
