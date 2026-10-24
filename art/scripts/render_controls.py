# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Filmstrip assets (13-art-pipeline.md § Asset list): knob, knob_alt, button, wheel_pitch,
# wheel_mod, key_white, key_black. Each strip is rendered in one pass: all frames sit in a vertical
# column under one orthographic camera, so every frame gets identical light and the strip comes out
# of Blender ready to use. Frame 0 is at the top.

import math
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import style as S  # noqa: E402

KNOB_FRAMES, WHEEL_FRAMES = 128, 65


def _strip_scene(frame_w, frame_h, frames, scale, samples, transparent, device):
    S.reset()
    S.setup_render(frame_w * scale, frame_h * scale * frames, samples, transparent, device)
    height = frame_h * frames
    S.camera(frame_w / 2, height / 2, frame_w, height)
    S.lights()
    if transparent:
        S.shadow_catcher(frame_w / 2, height / 2, frame_w, height)
    # Frame i's centre, frame 0 at the top of the image.
    return lambda i: (frame_w / 2, height - (i + 0.5) * frame_h)


def knob(alt, scale, out, samples, device):
    centre = _strip_scene(60, 60, KNOB_FRAMES, scale, samples, True, device)
    st = S.STYLE["knob_alt"] if alt else S.STYLE["knob"]
    skirt_mat = S.principled("knob_alt_skirt" if alt else "knob_skirt", st["body_color"], rough=0.38 if alt else 0.32)
    cap_mat = S.principled("aluminium", S.STYLE["knob"]["cap_color"], rough=0.28, metal=1.0, aniso=0.6)
    mark_mat = S.principled("knob_mark_dark" if alt else "knob_mark", "#111111" if alt else "#F2F2EE", rough=0.5)

    # Shared meshes (linked duplicates per frame): knurled skirt, domed cap, indicator line.
    skirt = S.cylinder("skirt", 0, 0, 18.0, 12.0, skirt_mat, knurl=40, knurl_depth=0.45, bevel=1.0)
    cap = S.cylinder("cap", 0, 0, 11.0, 13.6, cap_mat, segments=96, bevel=1.2)
    mark = S.strip("mark", 0, 11.8, 0, 17.0, 1.7, 12.03, mark_mat)
    parts = [skirt, cap, mark]

    for i in range(KNOB_FRAMES):
        cx, cy = centre(i)
        angle = -135.0 + 270.0 * i / (KNOB_FRAMES - 1)  # clockwise from straight up
        for p in parts:
            o = p if i == 0 else S.link(p.copy())
            o.location = (cx, cy, 0.0)
            o.rotation_euler = (0.0, 0.0, -math.radians(angle))
    S.render_to(os.path.join(out, "knob_alt.png" if alt else "knob.png"))


def _glow_material(name, hex_color, strength):
    """Soft halo around a lit LED: emission fading to transparent with distance from the centre."""
    import bpy
    m = bpy.data.materials.new(name)
    m.use_nodes = True
    nt = m.node_tree
    for n in list(nt.nodes):
        nt.nodes.remove(n)
    out = nt.nodes.new("ShaderNodeOutputMaterial")
    mix = nt.nodes.new("ShaderNodeMixShader")
    transp = nt.nodes.new("ShaderNodeBsdfTransparent")
    emit = nt.nodes.new("ShaderNodeEmission")
    emit.inputs["Color"].default_value = S.srgb(hex_color)
    emit.inputs["Strength"].default_value = strength
    grad = nt.nodes.new("ShaderNodeTexGradient")
    grad.gradient_type = "SPHERICAL"
    coord = nt.nodes.new("ShaderNodeTexCoord")
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    ramp.color_ramp.elements[0].position = 0.0
    ramp.color_ramp.elements[1].position = 1.0
    scale = nt.nodes.new("ShaderNodeMapping")
    scale.inputs["Scale"].default_value = (1.0 / 4.5, 1.0 / 4.5, 1.0)  # halo radius 4.5 px
    nt.links.new(coord.outputs["Object"], scale.inputs["Vector"])
    nt.links.new(scale.outputs["Vector"], grad.inputs["Vector"])
    nt.links.new(grad.outputs["Fac"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], mix.inputs["Fac"])
    nt.links.new(transp.outputs["BSDF"], mix.inputs[1])
    nt.links.new(emit.outputs["Emission"], mix.inputs[2])
    nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
    S.no_light_sampling(m)
    return m


def button(scale, out, samples, device):
    # Frames: off, on, dim, off-pressed, on-pressed, dim-pressed (13 § Asset list).
    centre = _strip_scene(25, 39, 6, scale, samples, True, device)
    b = S.STYLE["button"]
    cap = S.principled("button_cap", b["cap_color"], rough=0.45)
    cap_pressed = S.principled("button_cap_pressed", "#252422", rough=0.5)
    inset = S.principled("button_inset", "#222120", rough=0.55)
    led = {
        "off": S.principled("led_off", b["led_off_color"], rough=0.15),
        "on": S.principled("led_on", "#FF3B2F", rough=0.2, emission=b["led_on_color"], strength=6.0),
        "dim": S.principled("led_dim", "#9A1E18", rough=0.2, emission=b["led_dim_color"], strength=2.0),
    }
    glow = {"on": _glow_material("glow_on", b["led_on_color"], 1.6), "dim": _glow_material("glow_dim", b["led_dim_color"], 0.6)}

    states = [("off", False), ("on", False), ("dim", False), ("off", True), ("on", True), ("dim", True)]
    for i, (state, pressed) in enumerate(states):
        cx, cy = centre(i)
        top = cy + 39 / 2  # frame top edge
        dz = -1.0 if pressed else 0.0
        # Cap: 25 x 36, its top 2 px below the frame top (design); inset square lower on the cap.
        S.rounded_box(f"cap{i}", cx, top - 20.0, 25.0, 36.0, 6.0 + dz, 2.0, 1.4, cap_pressed if pressed else cap)
        S.rounded_box(f"inset{i}", cx, top - 26.5, 19.0, 17.0, 6.02 + dz, 1.0, 0.6, inset)
        S.cylinder(f"led{i}", cx, top - 9.0, 2.0, 6.6 + dz, led[state], segments=32, bevel=0.5)
        if state in glow:
            g = S.plane(f"glow{i}", 0.0, 0.0, 9.0, 9.0, 0.0, glow[state])
            g.location = (cx, top - 9.0, 6.7 + dz)
    S.render_to(os.path.join(out, "button.png"))


def wheel(kind, scale, out, samples, device):
    centre = _strip_scene(36, 189, WHEEL_FRAMES, scale, samples, False, device)
    well = S.principled("wheel_well", "#0A0A0A", rough=0.7)
    rubber = S.principled("wheel_rubber", "#1A1A1A", rough=0.75)
    marker = S.principled("wheel_marker", "#E8E8E4", rough=0.5)
    radius = 92.0
    for i in range(WHEEL_FRAMES):
        cx, cy = centre(i)
        S.plane(f"well{i}", cx, cy, 36.0, 189.0, -40.0, well)
        # Rubber wheel: a ridged cylinder whose axis runs left-right, top surface near z = 0.
        w = S.cylinder(f"wheel{i}", 0, 0, radius, 30.0, rubber, knurl=72, knurl_depth=1.2)
        # Rotation: pitch frames go full down -> full up; mod 0 -> max, over 70 degrees. Pushing the
        # wheel away from the player turns its top surface upwards in the image.
        turn = math.radians(35.0 - 70.0 * i / (WHEEL_FRAMES - 1))
        w.rotation_mode = "ZYX"  # spin about the cylinder's own axis first, then lay it along x
        w.rotation_euler = (0.0, math.radians(90.0), turn)
        w.location = (cx - 15.0, cy, -radius + 2.0)
        if kind == "pitch":
            m = S.rounded_box(f"mark{i}", 0, 0, 30.5, 2.4, 1.0, 0.4, 0.0, marker, z0=radius - 0.6)
            m.rotation_euler = (turn, 0.0, 0.0)
            m.location = (cx, cy, -radius + 2.0)
    S.render_to(os.path.join(out, f"wheel_{kind}.png"))


def keys(scale, out, samples, device):
    centre = _strip_scene(42, 325, 2, scale, samples, True, device)
    white = S.principled("key_white", "#FFFEFA", rough=0.3, coat=0.3)
    for i, down in enumerate((False, True)):
        cx, cy = centre(i)
        S.rounded_box(f"white{i}", cx, cy, 42.0, 325.0, 14.0 - (2.0 if down else 0.0), 2.0, 1.6, white)
    S.render_to(os.path.join(out, "key_white.png"))

    centre = _strip_scene(23, 180, 2, scale, samples, True, device)
    black = S.principled("key_black", "#0E0E0E", rough=0.22, coat=0.5)
    for i, down in enumerate((False, True)):
        cx, cy = centre(i)
        S.rounded_box(f"black{i}", cx, cy + 1.0, 21.0, 178.0, 10.0 - (2.0 if down else 0.0), 1.5, 1.8, black)
    S.render_to(os.path.join(out, "key_black.png"))


def render(scale, out, samples, device, only=None):
    jobs = {
        "knob": lambda: knob(False, scale, out, samples, device),
        "knob_alt": lambda: knob(True, scale, out, samples, device),
        "button": lambda: button(scale, out, samples, device),
        "wheel_pitch": lambda: wheel("pitch", scale, out, samples, device),
        "wheel_mod": lambda: wheel("mod", scale, out, samples, device),
        "keys": lambda: keys(scale, out, samples, device),
    }
    for name, job in jobs.items():
        if only is None or name in only:
            print("P5X art: rendering", name, "at", scale, "x")
            job()
