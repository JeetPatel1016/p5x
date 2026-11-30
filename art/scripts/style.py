# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Shared Blender setup for the art pipeline (13-art-pipeline.md § Blender setup): scene reset,
# render settings, orthographic top-down camera, the common lights, materials from art/style.json,
# and small geometry helpers. Builders work in base (1x) pixels; layout y runs downwards, so objects
# go to (x, H - y). Before rendering or saving, to_real_size() scales the finished scene to real
# size (MM_PER_PX), so Blender shows a ~1 m instrument with real-sized knobs and keys. Textures read
# object coordinates through px_coords(), so they keep their pixel-space scales. Every asset uses the
# same sun lights, so separate renders composite as one object at any size.

import json
import math
import os

import bpy
import bmesh

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
STYLE = json.load(open(os.path.join(ROOT, "art", "style.json"), encoding="utf-8"))
LAYOUT = json.load(open(os.path.join(ROOT, "art", "layout.json"), encoding="utf-8"))
LIGHTING_PATH = os.path.join(ROOT, "art", "lighting.json")
LIGHTING = json.load(open(LIGHTING_PATH, encoding="utf-8"))
SEED = 1
MM_PER_PX = 0.5          # 45 px key pitch -> 22.5 mm (a real keyboard: 23.5 mm)
UNIT = MM_PER_PX / 1000  # metres per base pixel
EMBED = 0.2              # px: parts resting on a surface start this far inside it, so no faces are coplanar


# --- Scene ---------------------------------------------------------------------------------------
def reset():
    bpy.ops.wm.read_factory_settings(use_empty=True)
    _MATS.clear()  # the factory reset deleted them
    _FONTS.clear()
    scene = bpy.context.scene
    scene.render.engine = "CYCLES"
    return scene


def setup_render(width_px, height_px, samples, transparent, device="CPU"):
    scene = bpy.context.scene
    r = scene.render
    r.resolution_x, r.resolution_y, r.resolution_percentage = int(width_px), int(height_px), 100
    r.film_transparent = transparent
    r.use_stamp = False
    r.dither_intensity = 1.0  # 8-bit output from the float buffer, dithered (13 § Render)
    r.image_settings.file_format = "PNG"
    r.image_settings.color_mode = "RGBA" if transparent else "RGB"
    r.image_settings.color_depth = "8"
    r.image_settings.compression = 90
    for attr in ("use_stamp_date", "use_stamp_time", "use_stamp_render_time", "use_stamp_frame", "use_stamp_filename"):
        if hasattr(r, attr):
            setattr(r, attr, False)

    c = scene.cycles
    c.device = device
    c.samples = samples
    c.seed = SEED
    c.use_animated_seed = False
    c.use_denoising = True
    if hasattr(c, "denoiser"):
        c.denoiser = "OPENIMAGEDENOISE"
    c.use_adaptive_sampling = False
    c.max_bounces = 6
    view(LIGHTING["view"])
    studio_world(LIGHTING["world"])


def view(v):
    """Colour management from lighting.json (the user tunes it in the lighting lab)."""
    vs = bpy.context.scene.view_settings
    vs.view_transform = v["view_transform"]
    try:
        vs.look = v["look"]
    except TypeError:
        vs.look = "None"
    vs.exposure = v["exposure"]
    vs.gamma = v["gamma"]


def studio_world(w):
    """CC0 studio HDRI (fetch_assets.py) for reflections and soft ambient light, from lighting.json:
    strength, saturation (the studio was shot at 2750 K; desaturating keeps it neutral) and rotation
    (tilted so its softboxes sit above the panel, where curved and glossy surfaces reflect them)."""
    import fetch_assets
    world = bpy.data.worlds.new("studio")
    world.use_nodes = True
    nt = world.node_tree
    bg = nt.nodes["Background"]
    env = nt.nodes.new("ShaderNodeTexEnvironment")
    env.name = env.label = "HDRI"
    env.image = bpy.data.images.load(fetch_assets.ensure(w["hdri"]))
    coord = nt.nodes.new("ShaderNodeTexCoord")
    mapping = nt.nodes.new("ShaderNodeMapping")
    mapping.name = mapping.label = "HDRI rotation"
    mapping.inputs["Rotation"].default_value = [math.radians(a) for a in w["rotation_deg"]]
    nt.links.new(coord.outputs["Generated"], mapping.inputs["Vector"])
    nt.links.new(mapping.outputs["Vector"], env.inputs["Vector"])
    neutral = nt.nodes.new("ShaderNodeHueSaturation")
    neutral.name = neutral.label = "HDRI saturation"
    neutral.inputs["Saturation"].default_value = w["saturation"]
    nt.links.new(env.outputs["Color"], neutral.inputs["Color"])
    nt.links.new(neutral.outputs["Color"], bg.inputs["Color"])
    bg.inputs["Strength"].default_value = w["strength"]
    # Don't importance-sample the HDRI as a light: renders must be identical between runs
    # (13 § Tests). The denoiser absorbs the extra noise.
    if hasattr(world, "cycles") and hasattr(world.cycles, "sampling_method"):
        world.cycles.sampling_method = "NONE"
    bpy.context.scene.world = world


def camera(center_x, center_y, width_units, height_units):
    cam_data = bpy.data.cameras.new("cam")
    cam_data.type = "ORTHO"
    cam_data.ortho_scale = max(width_units, height_units)
    cam = bpy.data.objects.new("cam", cam_data)
    bpy.context.scene.collection.objects.link(cam)
    cam.location = (center_x, center_y, 500.0)
    cam_data.clip_start, cam_data.clip_end = 1.0, 2000.0
    bpy.context.scene.camera = cam
    return cam


def lights():
    """The sun lights from lighting.json. Suns light every asset the same wherever it sits, so the
    separately rendered controls match the panel (13 § Lighting)."""
    for sun in LIGHTING["suns"]:
        d = bpy.data.lights.new(sun["name"], "SUN")
        d.energy = sun["strength"]
        d.angle = math.radians(sun["angle_deg"])
        d.color = sun["color"]
        o = bpy.data.objects.new(sun["name"], d)
        o.rotation_euler = [math.radians(a) for a in sun["rotation_deg"]]
        bpy.context.scene.collection.objects.link(o)


def to_real_size():
    """Scale the finished scene from pixels to metres: mesh data (each shared mesh once), text,
    object positions and the camera. Sun lights and the HDRI don't depend on scale."""
    from mathutils import Matrix
    m, done = Matrix.Scale(UNIT, 4), set()
    for o in bpy.data.objects:
        if o.type == "LIGHT":
            continue
        if o.type == "MESH" and o.data.name not in done:
            o.data.transform(m)
            done.add(o.data.name)
        elif o.type == "FONT":
            o.scale = (UNIT, UNIT, UNIT)
        elif o.type == "CAMERA":
            o.data.ortho_scale *= UNIT
            o.data.clip_start *= UNIT
            o.data.clip_end *= UNIT
        o.location = o.location * UNIT
    us = bpy.context.scene.unit_settings
    us.system, us.length_unit = "METRIC", "MILLIMETERS"


def render_to(path, scaled=False):
    if not scaled:
        to_real_size()
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)
    strip_png_metadata(path)


def strip_png_metadata(path):
    """Keep only the image and colour chunks. Cycles writes render timings as text metadata, which
    vary between runs and broke identical hashes (13 § Tests); they also don't belong in shipped art."""
    import struct
    keep = {b"IHDR", b"PLTE", b"sRGB", b"gAMA", b"cHRM", b"IDAT", b"IEND"}
    data = open(path, "rb").read()
    out, i = bytearray(data[:8]), 8
    while i < len(data):
        n = struct.unpack(">I", data[i:i + 4])[0]
        if data[i + 4:i + 8] in keep:
            out += data[i:i + 12 + n]
        i += 12 + n
    with open(path, "wb") as f:
        f.write(out)


# --- Materials ------------------------------------------------------------------------------------
_MATS = {}


def srgb(hex_color):
    h = hex_color.lstrip("#")
    def lin(c):
        c = int(c, 16) / 255.0
        return c / 12.92 if c <= 0.04045 else ((c + 0.055) / 1.055) ** 2.4
    return (lin(h[0:2]), lin(h[2:4]), lin(h[4:6]), 1.0)


def principled(name, color, rough=0.5, metal=0.0, coat=0.0, aniso=0.0, emission=None, strength=0.0):
    if name in _MATS:
        return _MATS[name]
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    p = m.node_tree.nodes["Principled BSDF"]
    p.inputs["Base Color"].default_value = srgb(color) if isinstance(color, str) else color
    p.inputs["Roughness"].default_value = rough
    p.inputs["Metallic"].default_value = metal
    if "Coat Weight" in p.inputs:
        p.inputs["Coat Weight"].default_value = coat
    if aniso and "Anisotropic" in p.inputs:
        p.inputs["Anisotropic"].default_value = aniso
    if emission:
        p.inputs["Emission Color"].default_value = srgb(emission)
        p.inputs["Emission Strength"].default_value = strength
        no_light_sampling(m)
    _MATS[name] = m
    return m


def px_coords(nt):
    """Object coordinates in base pixels (the scene is in metres after to_real_size())."""
    coord = nt.nodes.new("ShaderNodeTexCoord")
    to_px = nt.nodes.new("ShaderNodeMapping")
    to_px.inputs["Scale"].default_value = (1.0 / UNIT,) * 3
    nt.links.new(coord.outputs["Object"], to_px.inputs["Vector"])
    return to_px.outputs["Vector"]


def bump(nt, strength):
    """Bump node whose height is in base pixels."""
    b = nt.nodes.new("ShaderNodeBump")
    b.inputs["Strength"].default_value = strength
    b.inputs["Distance"].default_value = UNIT
    return b


def no_light_sampling(m):
    """Glowing LEDs light nothing around them; sampling them as lights made renders differ between runs."""
    if hasattr(m, "cycles") and hasattr(m.cycles, "emission_sampling"):
        m.cycles.emission_sampling = "NONE"


def brushed_aluminium(name="aluminium"):
    """Knob cap: metal with concentric brushing (anisotropy along circles round the knob axis) and
    faint machining rings."""
    if name in _MATS:
        return _MATS[name]
    m = principled(name, "#C9C9C5", rough=0.2, metal=1.0, aniso=0.85)
    nt = m.node_tree
    p = nt.nodes["Principled BSDF"]
    tangent = nt.nodes.new("ShaderNodeTangent")
    tangent.direction_type = "RADIAL"
    tangent.axis = "Z"
    nt.links.new(tangent.outputs["Tangent"], p.inputs["Tangent"])
    rings = nt.nodes.new("ShaderNodeTexWave")
    rings.wave_type = "RINGS"
    rings.inputs["Scale"].default_value = 0.9
    rings.inputs["Distortion"].default_value = 0.6
    nt.links.new(px_coords(nt), rings.inputs["Vector"])
    b = bump(nt, 0.04)
    nt.links.new(rings.outputs["Fac"], b.inputs["Height"])
    nt.links.new(b.outputs["Normal"], p.inputs["Normal"])
    return m


def panel_paint():
    """Satin black paint: faint orange peel, slightly uneven roughness and fine hairline scuffs."""
    if "panel" in _MATS:
        return _MATS["panel"]
    m = principled("panel", STYLE["panel"]["color"], rough=0.42)
    nt = m.node_tree
    p = nt.nodes["Principled BSDF"]
    coord = px_coords(nt)
    # Orange peel.
    peel = nt.nodes.new("ShaderNodeTexNoise")
    peel.inputs["Scale"].default_value = 0.25  # ~4 px dimples
    nt.links.new(coord, peel.inputs["Vector"])
    peel.inputs["Detail"].default_value = 4.0
    b = bump(nt, 0.03)
    nt.links.new(peel.outputs["Fac"], b.inputs["Height"])
    nt.links.new(b.outputs["Normal"], p.inputs["Normal"])
    # Roughness: broad unevenness plus fine scuffs (noise stretched into short streaks).
    broad = nt.nodes.new("ShaderNodeTexNoise")
    broad.inputs["Scale"].default_value = 0.004
    broad.inputs["Detail"].default_value = 3.0
    stretch = nt.nodes.new("ShaderNodeMapping")
    stretch.inputs["Scale"].default_value = (0.02, 0.6, 1.0)
    stretch.inputs["Rotation"].default_value = (0.0, 0.0, math.radians(18.0))
    scuff = nt.nodes.new("ShaderNodeTexNoise")
    scuff.inputs["Scale"].default_value = 3.0
    scuff.inputs["Detail"].default_value = 8.0
    scuff_ramp = nt.nodes.new("ShaderNodeValToRGB")
    scuff_ramp.color_ramp.elements[0].position = 0.62
    scuff_ramp.color_ramp.elements[1].position = 0.7
    nt.links.new(coord, broad.inputs["Vector"])
    nt.links.new(coord, stretch.inputs["Vector"])
    nt.links.new(stretch.outputs["Vector"], scuff.inputs["Vector"])
    nt.links.new(scuff.outputs["Fac"], scuff_ramp.inputs["Fac"])
    rough = nt.nodes.new("ShaderNodeMath")
    rough.operation = "MULTIPLY_ADD"  # 0.36 + 0.12 * broad
    rough.inputs[1].default_value = 0.12
    rough.inputs[2].default_value = 0.36
    nt.links.new(broad.outputs["Fac"], rough.inputs[0])
    scale_scuff = nt.nodes.new("ShaderNodeMath")
    scale_scuff.operation = "MULTIPLY"
    scale_scuff.inputs[1].default_value = 0.12
    nt.links.new(scuff_ramp.outputs["Color"], scale_scuff.inputs[0])
    with_scuffs = nt.nodes.new("ShaderNodeMath")
    with_scuffs.operation = "SUBTRACT"
    nt.links.new(rough.outputs["Value"], with_scuffs.inputs[0])
    nt.links.new(scale_scuff.outputs["Value"], with_scuffs.inputs[1])
    nt.links.new(with_scuffs.outputs["Value"], p.inputs["Roughness"])
    return m


def walnut(grain="x"):
    """Cheeks and rail: Poly Haven "Rosewood Veneer 1" (CC0, fetch_assets.py) colour, roughness and
    normal maps, graded from rosewood's orange-red towards the walnut tone in style.json. Grain runs
    along x (the rail) or y (the cheeks)."""
    key = "walnut_" + grain
    if key in _MATS:
        return _MATS[key]
    import fetch_assets
    m = principled(key, STYLE["cheeks"]["color"], rough=0.5)
    nt = m.node_tree
    p = nt.nodes["Principled BSDF"]
    mapping = nt.nodes.new("ShaderNodeMapping")
    # One texture tile spans 1600 base pixels; the texture's grain is vertical, so turn it for the rail.
    mapping.inputs["Scale"].default_value = (1.0 / 1600.0, 1.0 / 1600.0, 1.0)
    mapping.inputs["Rotation"].default_value = (0.0, 0.0, math.radians(90.0) if grain == "x" else 0.0)
    nt.links.new(px_coords(nt), mapping.inputs["Vector"])

    def image(name, colour):
        node = nt.nodes.new("ShaderNodeTexImage")
        node.image = bpy.data.images.load(fetch_assets.ensure(name), check_existing=True)
        node.image.colorspace_settings.name = "sRGB" if colour else "Non-Color"
        node.extension = "REPEAT"
        nt.links.new(mapping.outputs["Vector"], node.inputs["Vector"])
        return node

    diffuse, rough, normal = image("wood_diffuse", True), image("wood_rough", False), image("wood_normal", False)
    grade = nt.nodes.new("ShaderNodeHueSaturation")  # rosewood -> walnut
    grade.inputs["Hue"].default_value = 0.53
    grade.inputs["Saturation"].default_value = 0.6
    grade.inputs["Value"].default_value = 0.62
    nt.links.new(diffuse.outputs["Color"], grade.inputs["Color"])
    nt.links.new(grade.outputs["Color"], p.inputs["Base Color"])
    nt.links.new(rough.outputs["Color"], p.inputs["Roughness"])
    nmap = nt.nodes.new("ShaderNodeNormalMap")
    nmap.inputs["Strength"].default_value = 0.6
    nt.links.new(normal.outputs["Color"], nmap.inputs["Color"])
    nt.links.new(nmap.outputs["Normal"], p.inputs["Normal"])
    if "Coat Weight" in p.inputs:
        p.inputs["Coat Weight"].default_value = 0.15  # oiled finish
    return m


def ink():
    return principled("ink", STYLE["print"]["color"], rough=0.6)


def shadow_catcher(cx, cy, w, h):
    o = plane("shadow", cx, cy, w, h, 0.0, None)
    o.is_shadow_catcher = True
    return o


# --- Geometry -------------------------------------------------------------------------------------
def link(obj):
    bpy.context.scene.collection.objects.link(obj)
    return obj


def mesh_object(name, verts, faces, mat):
    me = bpy.data.meshes.new(name)
    me.from_pydata(verts, [], faces)
    me.update()
    o = bpy.data.objects.new(name, me)
    if mat is not None:
        me.materials.append(mat)
    return link(o)


def plane(name, cx, cy, w, h, z, mat):
    x0, x1, y0, y1 = cx - w / 2, cx + w / 2, cy - h / 2, cy + h / 2
    return mesh_object(name, [(x0, y0, z), (x1, y0, z), (x1, y1, z), (x0, y1, z)], [(0, 1, 2, 3)], mat)


def rounded_rect_points(x0, y0, x1, y1, r, seg=8):
    r = max(0.0, min(r, (x1 - x0) / 2, (y1 - y0) / 2))
    pts = []
    corners = [(x1 - r, y1 - r, 0), (x0 + r, y1 - r, 90), (x0 + r, y0 + r, 180), (x1 - r, y0 + r, 270)]
    for cx, cy, a0 in corners:
        for i in range(seg + 1):
            a = math.radians(a0 + 90.0 * i / seg)
            pts.append((cx + r * math.cos(a), cy + r * math.sin(a)))
    return pts


def rounded_box(name, cx, cy, w, h, depth, r, bevel, mat, z0=0.0):
    """Extruded rounded rectangle from z0 to z0 + depth with a bevelled top edge."""
    pts = rounded_rect_points(cx - w / 2, cy - h / 2, cx + w / 2, cy + h / 2, r)
    bm = bmesh.new()
    bottom = [bm.verts.new((x, y, z0)) for x, y in pts]
    face = bm.faces.new(bottom)
    ext = bmesh.ops.extrude_face_region(bm, geom=[face])
    top = [v for v in ext["geom"] if isinstance(v, bmesh.types.BMVert)]
    bmesh.ops.translate(bm, vec=(0, 0, depth), verts=top)
    if bevel > 0:
        top_edges = [e for e in bm.edges if all(abs(v.co.z - (z0 + depth)) < 1e-6 for v in e.verts)]
        bmesh.ops.bevel(bm, geom=top_edges, offset=bevel, segments=3, profile=0.5, affect="EDGES")
    # Fan the big flat n-gons out from their centre: left to the default triangulation they split
    # into long slivers, and Cycles draws a faint line along the seam (seen across the white keys).
    bm.normal_update()
    bmesh.ops.poke(bm, faces=[f for f in bm.faces if abs(f.normal.z) > 0.999 and len(f.verts) > 4])
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for p in me.polygons:
        p.use_smooth = abs(p.normal.z) < 0.999  # flat tops stay flat; only the bevels are smoothed
    o = bpy.data.objects.new(name, me)
    me.materials.append(mat)
    return link(o)


def plane_with_holes(name, x0, y0, x1, y1, holes, z, mat):
    """Flat rectangle with rectangular holes (x0, y0, x1, y1), as a grid of quads on every hole edge."""
    xs = sorted({x0, x1, *[h[0] for h in holes], *[h[2] for h in holes]})
    ys = sorted({y0, y1, *[h[1] for h in holes], *[h[3] for h in holes]})
    idx = lambda i, j: j * len(xs) + i  # noqa: E731
    verts = [(x, y, z) for y in ys for x in xs]
    faces = []
    for j in range(len(ys) - 1):
        for i in range(len(xs) - 1):
            mx, my = (xs[i] + xs[i + 1]) / 2, (ys[j] + ys[j + 1]) / 2
            if any(h[0] < mx < h[2] and h[1] < my < h[3] for h in holes):
                continue
            faces.append((idx(i, j), idx(i + 1, j), idx(i + 1, j + 1), idx(i, j + 1)))
    return mesh_object(name, verts, faces, mat)


def well(name, cx, cy, slot_w, slot_h, rim, r, rim_h, depth, mat):
    """A slot through the panel: a raised rim (rounded outside, square inside) whose inner walls run
    down to a floor `depth` below the panel. The panel needs a matching hole (plane_with_holes)."""
    outer = rounded_rect_points(cx - slot_w / 2 - rim, cy - slot_h / 2 - rim, cx + slot_w / 2 + rim, cy + slot_h / 2 + rim, r)
    per = len(outer) // 4  # points per corner, corners in rounded_rect_points order
    x0, y0, x1, y1 = cx - slot_w / 2, cy - slot_h / 2, cx + slot_w / 2, cy + slot_h / 2
    inner = [(x1, y1), (x0, y1), (x0, y0), (x1, y0)]
    n = len(outer)
    verts = ([(x, y, rim_h) for x, y in outer] + [(x, y, -EMBED) for x, y in outer]
             + [(x, y, rim_h) for x, y in inner] + [(x, y, -depth) for x, y in inner])
    ot, ob, it, ib = 0, n, 2 * n, 2 * n + 4
    faces = []
    for i in range(n):
        j = (i + 1) % n
        ci, cj = i // per, j // per
        faces.append((ot + i, ot + j, it + ci) if ci == cj else (ot + i, ot + j, it + cj, it + ci))
        faces.append((ot + j, ot + i, ob + i, ob + j))
    for k in range(4):
        m = (k + 1) % 4
        faces.append((it + k, it + m, ib + m, ib + k))
    faces.append((ib + 3, ib + 2, ib + 1, ib + 0))
    return mesh_object(name, verts, faces, mat)


def grid_top(name, cx, cy, w, h, z, mat, cell=12.0):
    """A flat top made of small quads: one huge n-gon triangulates into long slivers, and Cycles shows
    a crack along their shared edge (seen on the 1948 px wood rail)."""
    nx, ny = max(1, int(round(w / cell))), max(1, int(round(h / cell)))
    verts = [(cx - w / 2 + w * i / nx, cy - h / 2 + h * j / ny, z) for j in range(ny + 1) for i in range(nx + 1)]
    faces = [(j * (nx + 1) + i, j * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i)
             for j in range(ny) for i in range(nx)]
    return mesh_object(name, verts, faces, mat)


def cylinder(name, cx, cy, radius, depth, mat, z0=0.0, segments=64, knurl=0, knurl_depth=0.0, bevel=0.0, caps=True):
    bm = bmesh.new()
    n = segments if not knurl else knurl * 2
    ring = []
    for i in range(n):
        a = 2 * math.pi * i / n
        rr = radius - (knurl_depth if knurl and i % 2 else 0.0)
        ring.append(bm.verts.new((cx + rr * math.cos(a), cy + rr * math.sin(a), z0)))
    face = bm.faces.new(ring)
    ext = bmesh.ops.extrude_face_region(bm, geom=[face])
    top = [v for v in ext["geom"] if isinstance(v, bmesh.types.BMVert)]
    bmesh.ops.translate(bm, vec=(0, 0, depth), verts=top)
    if bevel > 0:
        top_edges = [e for e in bm.edges if all(abs(v.co.z - (z0 + depth)) < 1e-6 for v in e.verts)]
        bmesh.ops.bevel(bm, geom=top_edges, offset=bevel, segments=3, profile=0.5, affect="EDGES")
    if not caps:
        # Open tube: for a cylinder lying on its side the end caps face the top-down camera edge-on,
        # and rays grazing them hit or miss depending on thread timing (renders differed by 1/255).
        bmesh.ops.delete(bm, geom=[f for f in bm.faces if abs(f.normal.z) > 0.99], context="FACES_ONLY")
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for p in me.polygons:
        p.use_smooth = not knurl
    o = bpy.data.objects.new(name, me)
    me.materials.append(mat)
    return link(o)


def strip(name, x1, y1, x2, y2, width, z, mat):
    """A flat line segment of the given width (printed rule)."""
    dx, dy = x2 - x1, y2 - y1
    length = math.hypot(dx, dy) or 1.0
    nx, ny = -dy / length * width / 2, dx / length * width / 2
    v = [(x1 + nx, y1 + ny, z), (x2 + nx, y2 + ny, z), (x2 - nx, y2 - ny, z), (x1 - nx, y1 - ny, z)]
    return mesh_object(name, v, [(0, 1, 2, 3)], mat)


# --- Text -----------------------------------------------------------------------------------------
_FONTS = {}
FONT_DIRS = {"Monda": "Monda", "Kode Mono": "KodeMono"}


def font(family, style):
    key = (family, style)
    if key not in _FONTS:
        folder = FONT_DIRS[family]
        _FONTS[key] = bpy.data.fonts.load(os.path.join(ROOT, "Resources", "fonts", folder, f"{folder}-{style}.ttf"))
    return _FONTS[key]


def text(name, body, family, style, size, x, y, align, tracking, z, mat):
    """Text centred vertically on y; x is the left edge or the centre (align 'center')."""
    cu = bpy.data.curves.new(name, "FONT")
    cu.body = body
    cu.font = font(family, style)
    cu.size = size
    cu.align_x = "CENTER" if align == "center" else "LEFT"
    cu.align_y = "CENTER"
    cu.space_character = 1.0 + tracking / 100.0
    cu.space_line = 1.15
    o = bpy.data.objects.new(name, cu)
    cu.materials.append(mat)
    o.location = (x, y, z)
    return link(o)
