# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Reads the lighting the user tuned in the lighting lab back into art/lighting.json
# (13-art-pipeline.md § Lighting): every sun light (strength, softness angle, rotation, colour),
# the world (HDRI strength, saturation, rotation) and colour management (view transform, look,
# exposure, gamma). Other light types are reported and ignored: their light depends on where an
# object sits, so separately rendered controls wouldn't match the panel.
#   blender -b build/lighting-lab/P5X-lighting-lab.blend -P art/scripts/read_lighting.py

import json
import math
import os
import sys

import bpy

sys.path.insert(0, os.path.dirname(__file__))
ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
PATH = os.path.join(ROOT, "art", "lighting.json")


def main():
    old = json.load(open(PATH, encoding="utf-8"))
    scene = bpy.context.scene
    r3 = lambda v: [round(x, 3) for x in v]  # noqa: E731

    suns, ignored = [], []
    for o in sorted(scene.objects, key=lambda o: o.name):
        if o.type != "LIGHT" or o.hide_render:
            continue
        if o.data.type != "SUN":
            ignored.append(f"{o.name} ({o.data.type})")
            continue
        rot = o.matrix_world.to_euler("XYZ")
        suns.append({"name": o.name, "strength": round(o.data.energy, 3), "angle_deg": round(math.degrees(o.data.angle), 2),
                     "rotation_deg": r3([math.degrees(a) for a in rot]), "color": r3(list(o.data.color))})

    world = dict(old["world"])
    nt = scene.world.node_tree if scene.world and scene.world.use_nodes else None
    if nt:
        bg = next((n for n in nt.nodes if n.type == "BACKGROUND"), None)
        if bg:
            world["strength"] = round(bg.inputs["Strength"].default_value, 3)
        if "HDRI saturation" in nt.nodes:
            world["saturation"] = round(nt.nodes["HDRI saturation"].inputs["Saturation"].default_value, 3)
        if "HDRI rotation" in nt.nodes:
            world["rotation_deg"] = r3([math.degrees(a) for a in nt.nodes["HDRI rotation"].inputs["Rotation"].default_value])

    vs = scene.view_settings
    view = {"view_transform": vs.view_transform, "look": vs.look, "exposure": round(vs.exposure, 3), "gamma": round(vs.gamma, 3)}

    new = {"_note": old["_note"], "suns": suns, "world": world, "view": view}
    with open(PATH, "w", encoding="utf-8", newline="\n") as f:
        json.dump(new, f, indent=2)
        f.write("\n")
    print("P5X art: lighting written ->", PATH)
    print(json.dumps(new, indent=2))
    for name in ignored:
        print("P5X art: ignored (not a sun light):", name)


main()
