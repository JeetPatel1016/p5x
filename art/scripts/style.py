# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Shared Blender setup for the art pipeline (13-art-pipeline.md § Blender setup): scene reset,
# render settings, orthographic top-down camera, the common lights, materials from art/style.json,
# and small geometry helpers. One Blender unit = one base (1x) pixel; layout y runs downwards, so
# objects go to (x, H - y). Every asset uses the same sun lights, so separate renders composite as
# one object at any size.

import json
import math
import os

import bpy
import bmesh

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
STYLE = json.load(open(os.path.join(ROOT, "art", "style.json"), encoding="utf-8"))
LAYOUT = json.load(open(os.path.join(ROOT, "art", "layout.json"), encoding="utf-8"))
SEED = 1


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
    scene.view_settings.view_transform = "AgX"
    scene.view_settings.look = "None"
    scene.view_settings.exposure = 0.0

    world = bpy.data.worlds.new("studio")
    world.use_nodes = True
    bg = world.node_tree.nodes["Background"]
    bg.inputs["Color"].default_value = (0.32, 0.32, 0.33, 1.0)  # soft studio ambient (no HDRI file)
    bg.inputs["Strength"].default_value = 0.4
    scene.world = world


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
    """Key from the top left at 45 degrees, dim fill from the right (13 § Lighting)."""
    def sun(name, strength, angle_deg, rot):
        d = bpy.data.lights.new(name, "SUN")
        d.energy = strength
        d.angle = math.radians(angle_deg)
        o = bpy.data.objects.new(name, d)
        o.rotation_euler = rot
        bpy.context.scene.collection.objects.link(o)
    # Direction towards the light: up-left and 45 degrees above the panel.
    sun("key", 2.8, 12.0, (math.radians(45.0), 0.0, math.radians(-135.0)))
    sun("fill", 0.6, 25.0, (math.radians(60.0), 0.0, math.radians(90.0)))


def render_to(path):
    os.makedirs(os.path.dirname(path), exist_ok=True)
    bpy.context.scene.render.filepath = path
    bpy.ops.render.render(write_still=True)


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


def no_light_sampling(m):
    """Glowing LEDs light nothing around them; sampling them as lights made renders differ between runs."""
    if hasattr(m, "cycles") and hasattr(m.cycles, "emission_sampling"):
        m.cycles.emission_sampling = "NONE"


def panel_paint():
    if "panel" in _MATS:
        return _MATS["panel"]
    m = principled("panel", STYLE["panel"]["color"], rough=0.42)
    nt = m.node_tree
    p = nt.nodes["Principled BSDF"]
    # Satin paint: a very faint orange-peel bump.
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 0.9
    noise.inputs["Detail"].default_value = 4.0
    bump = nt.nodes.new("ShaderNodeBump")
    bump.inputs["Strength"].default_value = 0.025
    nt.links.new(noise.outputs["Fac"], bump.inputs["Height"])
    nt.links.new(bump.outputs["Normal"], p.inputs["Normal"])
    return m


def walnut(grain="x"):
    """Dark walnut; grain runs along x (the rail) or y (the cheeks)."""
    key = "walnut_" + grain
    if key in _MATS:
        return _MATS[key]
    m = principled(key, STYLE["cheeks"]["color"], rough=0.5)
    nt = m.node_tree
    p = nt.nodes["Principled BSDF"]
    coord = nt.nodes.new("ShaderNodeTexCoord")
    mapping = nt.nodes.new("ShaderNodeMapping")
    # Stretch the noise along the grain, then turn it into fine lines with a wave.
    mapping.inputs["Scale"].default_value = (0.01, 0.35, 1.0) if grain == "x" else (0.35, 0.01, 1.0)
    noise = nt.nodes.new("ShaderNodeTexNoise")
    noise.inputs["Scale"].default_value = 4.0
    noise.inputs["Detail"].default_value = 6.0
    noise.inputs["Roughness"].default_value = 0.6
    wave = nt.nodes.new("ShaderNodeTexWave")
    wave.bands_direction = "Y" if grain == "x" else "X"
    wave.inputs["Scale"].default_value = 0.08
    wave.inputs["Distortion"].default_value = 1.5
    wave.inputs["Detail"].default_value = 2.0
    mix = nt.nodes.new("ShaderNodeMix")
    mix.data_type = "FLOAT"
    mix.inputs["Factor"].default_value = 0.55
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].color = srgb("#3B2518")
    ramp.color_ramp.elements[1].color = srgb("#6A4632")
    nt.links.new(coord.outputs["Object"], mapping.inputs["Vector"])
    nt.links.new(mapping.outputs["Vector"], noise.inputs["Vector"])
    nt.links.new(coord.outputs["Object"], wave.inputs["Vector"])
    nt.links.new(noise.outputs["Fac"], mix.inputs["A"])
    nt.links.new(wave.outputs["Fac"], mix.inputs["B"])
    nt.links.new(mix.outputs["Result"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], p.inputs["Base Color"])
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
    me = bpy.data.meshes.new(name)
    bm.to_mesh(me)
    bm.free()
    for p in me.polygons:
        p.use_smooth = abs(p.normal.z) < 0.999  # flat tops stay flat; only the bevels are smoothed
    o = bpy.data.objects.new(name, me)
    me.materials.append(mat)
    return link(o)


def grid_top(name, cx, cy, w, h, z, mat, cell=12.0):
    """A flat top made of small quads: one huge n-gon triangulates into long slivers, and Cycles shows
    a crack along their shared edge (seen on the 1948 px wood rail)."""
    nx, ny = max(1, int(round(w / cell))), max(1, int(round(h / cell)))
    verts = [(cx - w / 2 + w * i / nx, cy - h / 2 + h * j / ny, z) for j in range(ny + 1) for i in range(nx + 1)]
    faces = [(j * (nx + 1) + i, j * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i + 1, (j + 1) * (nx + 1) + i)
             for j in range(ny) for i in range(nx)]
    return mesh_object(name, verts, faces, mat)


def cylinder(name, cx, cy, radius, depth, mat, z0=0.0, segments=64, knurl=0, knurl_depth=0.0, bevel=0.0):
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
