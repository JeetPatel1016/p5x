# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Flat preview of art/layout.json (13-art-pipeline.md § Single source of truth): draws every
# control, area, section outline, printed text, icon, line, knob scale and key as an SVG in the
# art/style.json colours, so the layout can be compared with the Figma design before rendering in
# Blender. Fonts are loaded from Resources/fonts. Standard library only; runs under Blender's Python
# or any Python 3:
#   python art/scripts/preview_layout.py [layout.json] [style.json] [out.svg]

import json
import os
import re
import sys
from xml.sax.saxutils import escape

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
WEIGHTS = {"Regular": 400, "Medium": 500, "SemiBold": 600, "Bold": 700}


def icon_paths():
    paths = {}
    for name in ("saw", "triangle", "pulse"):
        with open(os.path.join(ROOT, "art", "icons", name + ".svg"), encoding="utf-8") as f:
            paths[name] = re.search(r' d="([^"]+)"', f.read()).group(1)
    return paths


def font_faces(out_dir):
    rules = []
    for family, folder in (("Monda", "Monda"), ("Kode Mono", "KodeMono")):
        for style, weight in WEIGHTS.items():
            path = os.path.join(ROOT, "Resources", "fonts", folder, f"{folder}-{style}.ttf")
            if os.path.exists(path):
                url = os.path.relpath(path, out_dir).replace(os.sep, "/")
                rules.append(f"@font-face {{ font-family: '{family}'; font-weight: {weight}; src: url('{url}'); }}")
    return "\n".join(rules)


def main(layout_path, style_path, out_path):
    with open(layout_path, encoding="utf-8") as f:
        L = json.load(f)
    with open(style_path, encoding="utf-8") as f:
        style = json.load(f)

    icons = icon_paths()
    out_dir = os.path.dirname(os.path.abspath(out_path))
    os.makedirs(out_dir, exist_ok=True)

    W, H = L["base"]["w"], L["base"]["h"]
    panel, cheek, ink = style["panel"]["color"], style["cheeks"]["color"], style["print"]["color"]
    led_off, amber = style["button"]["led_off_color"], style["display"]["segment_color"]

    o = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{W}" height="{H}" viewBox="0 0 {W} {H}">',
         f"<style>{font_faces(out_dir)}</style>",
         f'<rect width="{W}" height="{H}" fill="{panel}"/>']

    def text(x, y, s, family, style_name, size, anchor="start", tracking=0.0, fill=ink):
        o.append(f'<text x="{x}" y="{y}" font-family="{family}" font-weight="{WEIGHTS.get(style_name, 500)}" '
                 f'font-size="{size}" letter-spacing="{tracking * size / 100:.2f}" fill="{fill}" text-anchor="{anchor}" '
                 f'dominant-baseline="central">{escape(s)}</text>')

    areas = {a["id"]: a for a in L["areas"]}

    # Wood: cheeks and the rail between the controls and the keyboard.
    for i in ("cheek_left", "cheek_right", "wood_rail"):
        a = areas[i]
        o.append(f'<rect x="{a["x"]}" y="{a["y"]}" width="{a["w"]}" height="{a["h"]}" fill="{cheek}"/>')

    # Section outlines, broken under their titles.
    titles = {t["text"].upper(): t for t in L["texts"] if t["style"] == "SemiBold" and t["size"] >= 12}
    for s in L["sections"]:
        o.append(f'<rect x="{s["x"]}" y="{s["y"]}" width="{s["w"]}" height="{s["h"]}" rx="{s["radius"]}" fill="none" '
                 f'stroke="{ink}" stroke-width="{s["stroke"]}"/>')
        t = titles.get(s["title"].upper())
        if t:
            o.append(f'<rect x="{t["x"] - 8}" y="{s["y"] - 4}" width="{t["w"] + 16}" height="8" fill="{panel}"/>')

    for l in L["lines"]:
        o.append(f'<line x1="{l["x1"]}" y1="{l["y1"]}" x2="{l["x2"]}" y2="{l["y2"]}" stroke="{ink}" stroke-width="{l["width"]}"/>')

    for i in L["icons"]:
        o.append(f'<path transform="translate({i["x"]} {i["y"]})" d="{icons[i["icon"]]}" fill="none" stroke="{ink}" stroke-linecap="round"/>')

    for t in L["texts"]:
        x = t["x"] + t["w"] / 2 if t["align"] == "center" else t["x"]
        rows = t["text"].split("\n")
        row_h = t["h"] / len(rows)
        for i, row in enumerate(rows):
            text(round(x, 1), round(t["y"] + row_h * (i + 0.5), 1), row, t["font"], t["style"], t["size"],
                 "middle" if t["align"] == "center" else "start", t["tracking"])

    ks = L["knob_scale"]
    for c in L["controls"]:
        x, y = c["x"], c["y"]
        if c["type"] in ("knob", "knob_alt"):
            for n in ks["numbers"]:
                text(round(x + n["dx"], 1), round(y + n["dy"], 1), n["text"], ks["font"], ks["style"], ks["size"], "middle")
            alt = c["type"] == "knob_alt"
            o.append(f'<circle cx="{x}" cy="{y}" r="18" fill="{"#E8E8E4" if alt else "#0F0F0F"}" stroke="#555" stroke-width="1"/>')
            o.append(f'<rect x="{x - 1}" y="{y - 15}" width="2" height="12" fill="{"#111" if alt else "#FFF"}"/>')
        else:
            bx, by = x - c["w"] / 2, y - c["h"] / 2
            o.append(f'<rect x="{bx}" y="{by + 2}" width="{c["w"]}" height="{c["h"] - 2}" rx="2" fill="#9A9A9A"/>')
            o.append(f'<rect x="{bx + 3}" y="{by + 18}" width="{c["w"] - 6}" height="17" fill="#C9C9C9"/>')
            o.append(f'<circle cx="{x}" cy="{by + 9}" r="2" fill="{led_off}"/>')

    for i in ("preset_prev", "preset_next", "preset_save", "debug"):
        a = areas[i]
        o.append(f'<rect x="{a["x"]}" y="{a["y"] + 2}" width="{a["w"]}" height="{a["h"] - 2}" rx="2" fill="#9A9A9A"/>')
        o.append(f'<circle cx="{a["x"] + a["w"] / 2}" cy="{a["y"] + 9}" r="2" fill="{led_off}"/>')

    d = areas["preset_display"]
    o.append(f'<rect x="{d["x"]}" y="{d["y"]}" width="{d["w"]}" height="{d["h"]}" fill="#120C06"/>')
    text(d["x"] + d["w"] / 2, d["y"] + d["h"] / 2, "134", "Kode Mono", "Medium", 48, "middle", 0, amber)
    n = areas["preset_name"]
    text(n["x"] + n["w"] / 2, n["y"] + n["h"] / 2, "INIT", "Kode Mono", "Medium", 10, "middle")
    c = areas["cpu"]
    text(c["x"], c["y"] + c["h"] / 2, "CPU: 3.7%", "Kode Mono", "Medium", 8)
    m = areas["midi_led"]
    o.append(f'<circle cx="{m["x"] + 4}" cy="{m["y"] + 4}" r="3" fill="{led_off}"/>')
    g = areas["settings"]
    o.append(f'<circle cx="{g["x"] + 10}" cy="{g["y"] + 10}" r="8" fill="none" stroke="{ink}" stroke-width="2.5" stroke-dasharray="3 2"/>')

    for i in ("wheel_pitch", "wheel_mod"):
        a = areas[i]
        o.append(f'<rect x="{a["x"]}" y="{a["y"]}" width="{a["w"]}" height="{a["h"]}" rx="3" fill="#2E2E2C"/>')

    for k in L["keys"]["white"]:
        o.append(f'<rect x="{k["x"]}" y="{k["y"]}" width="{k["w"]}" height="{k["h"]}" fill="#DDDDDD"/>')
    for k in L["keys"]["black"]:
        o.append(f'<rect x="{k["x"]}" y="{k["y"]}" width="{k["w"]}" height="{k["h"]}" fill="#111111"/>')

    o.append("</svg>")
    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(o))
    print("wrote", out_path, "-", len(L["controls"]), "controls")


if __name__ == "__main__":
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    defaults = [os.path.join(ROOT, "art", "layout.json"), os.path.join(ROOT, "art", "style.json"),
                os.path.join(ROOT, "build", "preview", "layout.svg")]
    main(*(args + defaults[len(args):]))
