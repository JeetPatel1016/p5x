# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Lighting lab (13-art-pipeline.md § Lighting): builds the whole instrument in one Blender scene
# (panel, every knob, button, wheel and key at its layout.json position) with the lights, HDRI and
# colour management from art/lighting.json, and saves it as a .blend for the user to tune by eye.
# art/scripts/read_lighting.py brings the tuned values back into lighting.json.
#   blender -b -P art/scripts/lighting_lab.py [-- --preview]
# Writes build/lighting-lab/P5X-lighting-lab.blend (and, with --preview, lab-preview.png).

import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import bpy  # noqa: E402
import render_controls as C  # noqa: E402
import render_panel  # noqa: E402
import style as S  # noqa: E402

OUT_DIR = os.path.join(S.ROOT, "build", "lighting-lab")
LIT = {"osc_a_saw", "osc_b_saw", "osc_b_kbd", "lfo_shape#triangle", "perf_velocity", "perf_aftertouch", "wm_dest_freq_a"}


def build(samples=64):
    L = S.LAYOUT
    W, H = L["base"]["w"], L["base"]["h"]
    S.reset()
    S.setup_render(W, H, samples, False)
    S.camera(W / 2, H / 2, W, H)
    S.lights()
    render_panel.build()

    knob, knob_alt, button = C.Knob(False), C.Knob(True), C.Button()
    for i, c in enumerate(L["controls"]):
        x, y = c["x"], H - c["y"]
        if c["type"] in ("knob", "knob_alt"):
            (knob_alt if c["type"] == "knob_alt" else knob).place(x, y, -135.0 + (i * 53) % 271)
        else:
            state = "dim" if c["id"] == "flt_kbd" else "on" if c["id"] in LIT else "off"
            button.place(x, y, state)

    A = {a["id"]: a for a in L["areas"]}
    for i in ("preset_prev", "preset_next", "preset_save", "debug"):
        a = A[i]
        button.place(a["x"] + a["w"] / 2, H - (a["y"] + a["h"] / 2))
    pitch, mod = C.Wheel(marker=True, own_well=False), C.Wheel(marker=False, own_well=False)  # the panel has the wells
    for wheel, i, turn in ((pitch, "wheel_pitch", 0.0), (mod, "wheel_mod", 20.0)):
        a = A[i]
        wheel.place(a["x"] + a["w"] / 2, H - (a["y"] + a["h"] / 2), turn)
    white, black = C.Key(black=False), C.Key(black=True)
    for k in L["keys"]["white"]:
        white.place(k["x"] + k["w"] / 2, H - (k["y"] + k["h"] / 2), z=render_panel.BED_Z)
    for k in L["keys"]["black"]:  # black keys stand on the white ones (the strips composite them that way)
        black.place(k["x"] + k["w"] / 2, H - (k["y"] + k["h"] / 2), z=render_panel.BED_Z + C.WHITE_H)


def viewport():
    """Open in camera view with clipping that suits a ~1 m object."""
    for screen in bpy.data.screens:
        for area in screen.areas:
            if area.type != "VIEW_3D":
                continue
            for space in area.spaces:
                if space.type == "VIEW_3D":
                    space.clip_start, space.clip_end = 0.001, 100.0
                    space.region_3d.view_perspective = "CAMERA"


def main():
    build()
    S.to_real_size()
    viewport()
    os.makedirs(OUT_DIR, exist_ok=True)
    path = os.path.join(OUT_DIR, "P5X-lighting-lab.blend")
    bpy.ops.wm.save_as_mainfile(filepath=path)
    print("P5X art: lighting lab saved ->", path)
    if "--preview" in sys.argv:
        S.render_to(os.path.join(OUT_DIR, "lab-preview.png"), scaled=True)
        print("P5X art: preview ->", os.path.join(OUT_DIR, "lab-preview.png"))


main()
