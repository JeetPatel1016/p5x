# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Merges a readback of the "P5X Panel Layout" Figma file into art/layout.json (13-art-pipeline.md
# § Single source of truth). The readback is the JSON returned by the Figma connector script
# (controls / sections / areas as [name, ..., x, y(, w, h)] rows, relative to the "P5X Panel"
# frame; control x, y = control centre, buttons = cap centre). Control types come from the current
# layout.json, so a control can't silently change kind; labels and positions come from Figma.
# Standard library only:
#   python art/scripts/apply_figma_layout.py readback.json art/layout.json

import json
import sys


def main(readback_path, layout_path):
    with open(readback_path, encoding="utf-8") as f:
        figma = json.load(f)

    with open(layout_path, encoding="utf-8") as f:
        layout = json.load(f)

    if figma["panel"] != [layout["base"]["w"], layout["base"]["h"]]:
        sys.exit(f"panel size changed to {figma['panel']}; the base size is fixed at 1440 x 600 (08-ui.md)")

    old_controls = {c["id"]: c for c in layout["controls"]}
    seen = [row[0] for row in figma["controls"]]
    missing = sorted(set(old_controls) - set(seen))
    unknown = sorted(set(seen) - set(old_controls))
    duplicates = sorted({i for i in seen if seen.count(i) > 1})

    if missing or unknown or duplicates:
        sys.exit(f"control set changed: missing {missing}, unknown {unknown}, duplicated {duplicates}. "
                 "Every parameter needs exactly one control; rename frames back to their ids.")

    controls = []
    for name, _component, label, x, y in figma["controls"]:
        controls.append({"id": name, "type": old_controls[name]["type"], "label": label, "x": x, "y": y})

    order = {c["id"]: i for i, c in enumerate(layout["controls"])}
    controls.sort(key=lambda c: order[c["id"]])

    old_areas = {a["id"] for a in layout["areas"]}
    areas = [{"id": n, "x": x, "y": y, "w": w, "h": h} for n, x, y, w, h in figma["areas"]]
    if {a["id"] for a in areas} != old_areas:
        sys.exit(f"area set changed: {sorted({a['id'] for a in areas} ^ old_areas)}")

    sections = [{"title": t, "x": x, "y": y, "w": w, "h": h} for t, x, y, w, h in figma["sections"]]

    # Warn about controls whose centres are closer than a knob's footprint.
    for i, a in enumerate(controls):
        for b in controls[i + 1:]:
            if abs(a["x"] - b["x"]) < 40 and abs(a["y"] - b["y"]) < 40:
                print(f"warning: {a['id']} and {b['id']} overlap ({a['x']},{a['y']} / {b['x']},{b['y']})")

    layout.update({"controls": controls, "areas": areas, "sections": sections})

    with open(layout_path, "w", encoding="utf-8", newline="\n") as f:
        json.dump(layout, f, indent=2, ensure_ascii=False)
        f.write("\n")

    print(f"updated {layout_path}: {len(controls)} controls, {len(sections)} sections, {len(areas)} areas")


if __name__ == "__main__":
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    main(*(args + ["build/preview/figma_readback.json", "art/layout.json"][len(args):]))
