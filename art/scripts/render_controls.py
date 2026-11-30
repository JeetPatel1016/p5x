# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Filmstrip assets (13-art-pipeline.md § Asset list): knob, knob_alt, button, wheel_pitch,
# wheel_mod, key_white, key_black. Each control type is a builder that makes its meshes once and
# places linked copies anywhere (copies of one mesh render identically run after run, unlike many
# separately built meshes). The strips put every frame in one vertical column under one camera, so
# all frames share the same light; the lighting lab uses the same builders to assemble the whole
# instrument. Frame 0 is at the top of a strip.

import math
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import style as S  # noqa: E402

E = S.EMBED  # parts resting on a surface start E px inside it: no coplanar faces
KNOB_SKIRT_H, KNOB_CAP_H = 15.0, 22.0  # 7.5 mm skirt, 11 mm to the top of the cap
BUTTON_H = 8.0                        # 4 mm
WHITE_H, BLACK_H = 20.0, 12.0         # white key 10 mm; black key 6 mm above it
WHEEL_PROUD = 10.0                    # wheel stands 5 mm out of its slot

KNOB_FRAMES, WHEEL_FRAMES = 128, 65
BUTTON_STATES = [("off", False), ("on", False), ("dim", False), ("off", True), ("on", True), ("dim", True)]


def _copy(proto, used):
    """The prototype the first time, then linked copies sharing its mesh."""
    if not used[0]:
        used[0] = True
        return proto
    return S.link(proto.copy())


class Knob:
    """60 x 60 knob centred on (cx, cy): knurled skirt, brushed cap, indicator."""

    def __init__(self, alt):
        st = S.STYLE["knob_alt"] if alt else S.STYLE["knob"]
        skirt_mat = S.principled("knob_alt_skirt" if alt else "knob_skirt", st["body_color"] if alt else "#08080A",
                                 rough=0.36 if alt else 0.28, coat=0.0 if alt else 0.35)
        mark_mat = S.principled("knob_mark_dark" if alt else "knob_mark", "#111111" if alt else "#F2F2EE", rough=0.5)
        # Tall skirt with fine deep knurling and a chamfered top that catches the light; the cap
        # stands proud with a rounded (domed) edge; the pointer is a thin painted line on the skirt.
        self.parts = [S.cylinder("skirt", 0, 0, 18.0, KNOB_SKIRT_H + E, skirt_mat, z0=-E, knurl=60, knurl_depth=0.7, bevel=1.6),
                      S.cylinder("cap", 0, 0, 11.0, KNOB_CAP_H + E, S.brushed_aluminium(), z0=-E, segments=128, bevel=2.2),
                      S.rounded_box("mark", 0, 13.9, 1.7, 4.0, 0.35, 0.3, 0.0, mark_mat, z0=KNOB_SKIRT_H - 0.1)]
        self.used = [[False] for _ in self.parts]

    def place(self, cx, cy, angle_deg):
        """angle_deg: clockwise from straight up, −135 … +135."""
        for p, used in zip(self.parts, self.used):
            o = _copy(p, used)
            o.location = (cx, cy, 0.0)
            o.rotation_euler = (0.0, 0.0, -math.radians(angle_deg))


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
    ramp = nt.nodes.new("ShaderNodeValToRGB")
    scale = nt.nodes.new("ShaderNodeMapping")
    scale.inputs["Scale"].default_value = (1.0 / 4.5, 1.0 / 4.5, 1.0)  # halo radius 4.5 px
    nt.links.new(S.px_coords(nt), scale.inputs["Vector"])
    nt.links.new(scale.outputs["Vector"], grad.inputs["Vector"])
    nt.links.new(grad.outputs["Fac"], ramp.inputs["Fac"])
    nt.links.new(ramp.outputs["Color"], mix.inputs["Fac"])
    nt.links.new(transp.outputs["BSDF"], mix.inputs[1])
    nt.links.new(emit.outputs["Emission"], mix.inputs[2])
    nt.links.new(mix.outputs["Shader"], out.inputs["Surface"])
    S.no_light_sampling(m)
    return m


class Button:
    """25 x 39 button centred on (cx, cy): charcoal cap with an inset, red LED under a clear dome."""

    def __init__(self):
        b = S.STYLE["button"]
        cap = S.principled("button_cap", b["cap_color"], rough=0.42, coat=0.3)  # satin with a soft sheen
        cap_pressed = S.principled("button_cap_pressed", "#242321", rough=0.46, coat=0.3)
        inset = S.principled("button_inset", "#1E1D1C", rough=0.6)
        lens = S.principled("led_lens", "#FFFFFF", rough=0.05, coat=1.0)
        if "Transmission Weight" in lens.node_tree.nodes["Principled BSDF"].inputs:
            lens.node_tree.nodes["Principled BSDF"].inputs["Transmission Weight"].default_value = 1.0
        led = {"off": S.principled("led_off", b["led_off_color"], rough=0.15),
               "on": S.principled("led_on", "#FF3B2F", rough=0.2, emission=b["led_on_color"], strength=6.0),
               "dim": S.principled("led_dim", "#9A1E18", rough=0.2, emission=b["led_dim_color"], strength=2.0)}
        glow = {"on": _glow_material("glow_on", b["led_on_color"], 1.6),
                "dim": _glow_material("glow_dim", b["led_dim_color"], 0.6)}
        # Prototypes in frame coordinates (origin = control centre; the cap is 25 x 36, its top 2 px
        # below the frame top; the LED 9 px below it).
        self.proto = {
            "cap": S.rounded_box("cap", 0, 19.5 - 20.0, 25.0, 36.0, BUTTON_H + E, 2.0, 1.4, cap, z0=-E),
            "cap_pressed": S.rounded_box("cap_pressed", 0, 19.5 - 20.0, 25.0, 36.0, BUTTON_H - 1.0 + E, 2.0, 1.4, cap_pressed, z0=-E),
            # A textured pad standing 0.2 px proud of the cap top.
            "inset": S.rounded_box("inset", 0, 19.5 - 26.5, 19.0, 17.0, BUTTON_H + 0.2, 1.0, 0.6, inset),
            "lens": S.cylinder("lens", 0, 19.5 - 9.0, 2.6, BUTTON_H + 1.3, lens, segments=48, bevel=1.2),
        }
        for state in ("off", "on", "dim"):
            self.proto["led_" + state] = S.cylinder("led_" + state, 0, 19.5 - 9.0, 2.0, BUTTON_H + 0.6, led[state], segments=32, bevel=0.5)
        for state, mat in glow.items():
            g = S.plane("glow_" + state, 0.0, 0.0, 9.0, 9.0, 0.0, mat)
            g.location = (0.0, 19.5 - 9.0, BUTTON_H + 0.7)
            self.proto["glow_" + state] = g
        self.used = {k: [False] for k in self.proto}
        for k, o in self.proto.items():  # prototypes stay hidden until placed
            o.hide_render = True
            o.hide_viewport = True

    def place(self, cx, cy, state="off", pressed=False):
        dz = -1.0 if pressed else 0.0
        names = ["cap_pressed" if pressed else "cap", "inset", "lens", "led_" + state]
        if state in ("on", "dim"):
            names.append("glow_" + state)
        for n in names:
            o = _copy(self.proto[n], self.used[n])
            o.hide_render = o.hide_viewport = False
            base = self.proto[n].location if n.startswith("glow") else (0.0, 0.0, 0.0)
            o.location = (cx + base[0], cy + base[1], base[2] + (0.0 if n == "cap_pressed" else dz))


class Wheel:
    """36 x 189 wheel centred on (cx, cy), standing WHEEL_PROUD out of its slot in the panel.
    turn_deg: +35 = full down … −35 = full up. The panel (render_panel.build) cuts the slot and
    builds its well; strips render without the panel, so they build the same well themselves."""

    RADIUS = 92.0

    def __init__(self, marker, own_well=True):
        import render_panel
        well = S.principled("well", "#0A0A0A", rough=0.7)
        rubber = S.principled("wheel_rubber", "#1A1A1A", rough=0.75)
        self.well = None
        if own_well:
            self.well = S.well("well", 0.0, 0.0, 36.0, 189.0, 4.0, 3.0, 0.6, render_panel.WELL_DEPTH, well)
            self.well.hide_render = self.well.hide_viewport = True
        self.tube = S.cylinder("wheel", 0, 0, self.RADIUS, 30.0, rubber, knurl=72, knurl_depth=1.2, caps=False)
        self.mark = None
        if marker:
            self.mark = S.rounded_box("mark", 0, 0, 30.5, 2.4, 1.0, 0.4, 0.0,
                                      S.principled("wheel_marker", "#E8E8E4", rough=0.5), z0=self.RADIUS - 0.6)
        self.used = [[False], [False], [False]]

    def place(self, cx, cy, turn_deg):
        turn = math.radians(turn_deg)
        if self.well is not None:
            w = _copy(self.well, self.used[0])
            w.hide_render = w.hide_viewport = False
            w.location = (cx, cy, 0.0)
        axis_z = -self.RADIUS + WHEEL_PROUD
        t = _copy(self.tube, self.used[1])
        t.rotation_mode = "ZYX"  # spin about the tube's own axis first, then lay it along x
        t.rotation_euler = (0.0, math.radians(90.0), turn)
        t.location = (cx - 15.0, cy, axis_z)
        if self.mark is not None:
            m = _copy(self.mark, self.used[2])
            m.rotation_euler = (turn, 0.0, 0.0)
            m.location = (cx, cy, axis_z)


class Key:
    """White (42 x 325) or black (23 x 180) key centred on (cx, cy), standing on z."""

    def __init__(self, black):
        if black:
            m = S.principled("key_black", "#0A0A0B", rough=0.2, coat=0.9)
            self.up = S.rounded_box("black", 0, 1.0, 21.0, 178.0, BLACK_H + E, 1.5, 2.6, m, z0=-E)
            self.down = S.rounded_box("black_down", 0, 1.0, 21.0, 178.0, BLACK_H - 2.0 + E, 1.5, 2.6, m, z0=-E)
        else:
            m = S.principled("key_white", "#FFFEFA", rough=0.28, coat=0.5)
            self.up = S.rounded_box("white", 0, 0, 42.0, 325.0, WHITE_H + E, 2.0, 2.2, m, z0=-E)
            self.down = S.rounded_box("white_down", 0, 0, 42.0, 325.0, WHITE_H - 2.0 + E, 2.0, 2.2, m, z0=-E)
        self.used = [[False], [False]]
        for o in (self.up, self.down):
            o.hide_render = o.hide_viewport = True

    def place(self, cx, cy, down=False, z=0.0):
        o = _copy(self.down if down else self.up, self.used[1 if down else 0])
        o.hide_render = o.hide_viewport = False
        o.location = (cx, cy, z)


# --- Strips ---------------------------------------------------------------------------------------
def _strip_scene(frame_w, frame_h, frames, scale, samples, transparent, device):
    S.reset()
    S.setup_render(frame_w * scale, frame_h * scale * frames, samples, transparent, device)
    height = frame_h * frames
    S.camera(frame_w / 2, height / 2, frame_w, height)
    S.lights()
    if transparent:
        S.shadow_catcher(frame_w / 2, height / 2, frame_w, height)
    return lambda i: (frame_w / 2, height - (i + 0.5) * frame_h)


def knob(alt, scale, out, samples, device):
    centre = _strip_scene(60, 60, KNOB_FRAMES, scale, samples, True, device)
    k = Knob(alt)
    for i in range(KNOB_FRAMES):
        k.place(*centre(i), -135.0 + 270.0 * i / (KNOB_FRAMES - 1))
    S.render_to(os.path.join(out, "knob_alt.png" if alt else "knob.png"))


def button(scale, out, samples, device):
    centre = _strip_scene(25, 39, len(BUTTON_STATES), scale, samples, True, device)
    b = Button()
    for i, (state, pressed) in enumerate(BUTTON_STATES):
        b.place(*centre(i), state, pressed)
    S.render_to(os.path.join(out, "button.png"))


def wheel(kind, scale, out, samples, device):
    # Pitch frames go full down -> full up; mod 0 -> max, over 70 degrees. Pushing the wheel away
    # from the player turns its top surface upwards in the image.
    centre = _strip_scene(36, 189, WHEEL_FRAMES, scale, samples, False, device)
    w = Wheel(marker=(kind == "pitch"))
    for i in range(WHEEL_FRAMES):
        w.place(*centre(i), 35.0 - 70.0 * i / (WHEEL_FRAMES - 1))
    S.render_to(os.path.join(out, f"wheel_{kind}.png"))


def keys(scale, out, samples, device):
    centre = _strip_scene(42, 325, 2, scale, samples, True, device)
    k = Key(black=False)
    for i, down in enumerate((False, True)):
        k.place(*centre(i), down)
    S.render_to(os.path.join(out, "key_white.png"))

    centre = _strip_scene(23, 180, 2, scale, samples, True, device)
    k = Key(black=True)
    for i, down in enumerate((False, True)):
        k.place(*centre(i), down)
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
