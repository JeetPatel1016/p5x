# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Flat preview of art/layout.json (13-art-pipeline.md § Single source of truth): draws every
# section, control and area as a simple SVG in the art/style.json colours, so positions can be
# reviewed before rendering in Blender. Standard library only; runs under Blender's Python or any
# Python 3:
#   python art/scripts/preview_layout.py art/layout.json art/style.json build/preview/layout.svg

import json
import math
import os
import sys
from xml.sax.saxutils import escape


def main(layout_path, style_path, out_path):
    with open(layout_path, encoding="utf-8") as f:
        layout = json.load(f)

    with open(style_path, encoding="utf-8") as f:
        style = json.load(f)

    w, h = layout["base"]["w"], layout["base"]["h"]
    panel = style["panel"]["color"]
    cheek = style["cheeks"]["color"]
    ink = style["print"]["color"]
    cream = style["button"]["cap_color"]
    led_off = style["button"]["led_off_color"]
    cap = style["knob"]["cap_color"]
    skirt = style["knob"]["body_color"]
    amber = style["display"]["segment_color"]
    font = "font-family=\"Kode Mono, Consolas, monospace\""

    out = [f'<svg xmlns="http://www.w3.org/2000/svg" width="{w}" height="{h}" viewBox="0 0 {w} {h}">',
           f'<rect width="{w}" height="{h}" fill="{panel}"/>']

    def text(x, y, s, size, weight=500, anchor="middle", fill=ink):
        out.append(f'<text x="{x}" y="{y}" {font} font-size="{size}" font-weight="{weight}" fill="{fill}" '
                   f'text-anchor="{anchor}" letter-spacing="0.6">{escape(s)}</text>')

    for s in layout["sections"]:
        x, y, sw, sh = s["x"], s["y"], s["w"], s["h"]
        out.append(f'<rect x="{x}" y="{y}" width="{sw}" height="{sh}" rx="8" fill="none" stroke="{ink}" stroke-width="1.5"/>')
        tw = len(s["title"]) * 9.6 + 16
        out.append(f'<rect x="{x + sw / 2 - tw / 2}" y="{y - 8}" width="{tw}" height="16" fill="{panel}"/>')
        text(x + sw / 2, y + 5, s["title"], 15, 600)

    for c in layout["controls"]:
        x, y = c["x"], c["y"]

        if c["type"] in ("knob", "knob_large"):
            r = 28 if c["type"] == "knob_large" else 22  # skirt radius; the 60 px frame leaves room for the shadow
            # Printed 0–10 scale from 7 o'clock to 5 o'clock (−135° … +135° from the top).
            for i in range(11):
                a = math.radians(-135 + 27 * i)
                tx, ty = x + (r + 10) * math.sin(a), y - (r + 10) * math.cos(a)
                text(round(tx, 1), round(ty + 3, 1), str(i), 8, 500)
            out.append(f'<circle cx="{x}" cy="{y}" r="{r}" fill="{skirt}"/>')
            out.append(f'<circle cx="{x}" cy="{y}" r="{r - 6}" fill="{cap}"/>')
            out.append(f'<line x1="{x}" y1="{y - r + 6}" x2="{x}" y2="{y - r + 1}" stroke="#FFFFFF" stroke-width="2"/>')
            text(x, y + r + 24, c["label"], 11, 500)
        else:
            out.append(f'<circle cx="{x}" cy="{y - 21}" r="3" fill="{led_off}"/>')
            out.append(f'<rect x="{x - 15}" y="{y - 12}" width="30" height="24" rx="2" fill="{cream}"/>')
            text(x, y + 26, c["label"], 10, 500)

    for a in layout["areas"]:
        x, y, aw, ah, i = a["x"], a["y"], a["w"], a["h"], a["id"]

        if i.startswith("cheek"):
            out.append(f'<rect x="{x}" y="{y}" width="{aw}" height="{ah}" fill="{cheek}"/>')
        elif i == "wordmark":
            text(x, y + 28, "P5X", 30, 700, "start")
        elif i == "subtitle":
            text(x, y + 11, "PROGRAMMABLE POLYPHONIC SYNTHESIZER", 11, 500, "start")
        elif i == "preset_display":
            out.append(f'<rect x="{x}" y="{y}" width="{aw}" height="{ah}" rx="3" fill="#120C06"/>')
            text(x + aw / 2, y + 29, "001", 28, 700, fill=amber)
        elif i == "preset_name":
            text(x + aw / 2, y + 11, "INIT", 10, 500)
        elif i in ("preset_prev", "preset_next", "preset_save", "debug"):
            cx, cy = x + aw / 2, y + 26
            out.append(f'<circle cx="{cx}" cy="{cy - 21}" r="3" fill="{led_off}"/>')
            out.append(f'<rect x="{cx - 15}" y="{cy - 12}" width="30" height="24" rx="2" fill="{cream}"/>')
            label = {"preset_prev": "<", "preset_next": ">", "preset_save": "SAVE", "debug": "DEBUG"}[i]
            text(cx, y + ah + 10, label, 9, 500)
        elif i == "midi_led":
            out.append(f'<circle cx="{x + aw / 2}" cy="{y + ah / 2}" r="4" fill="{led_off}"/>')
            text(x + aw / 2, y + ah + 14, "MIDI", 9, 500)
        elif i == "cpu":
            text(x, y + 12, "CPU 6.4%", 11, 500, "start")
        elif i == "settings":
            out.append(f'<circle cx="{x + aw / 2}" cy="{y + ah / 2}" r="11" fill="none" stroke="{ink}" stroke-width="3" stroke-dasharray="4 3"/>')
        elif i.startswith("wheel"):
            out.append(f'<rect x="{x - 6}" y="{y - 6}" width="{aw + 12}" height="{ah + 12}" rx="4" fill="#0B0B0B"/>')
            out.append(f'<rect x="{x}" y="{y}" width="{aw}" height="{ah}" rx="3" fill="#2A2A28"/>')
            text(x + aw / 2, y + ah + 18, "PITCH" if i == "wheel_pitch" else "MOD", 9, 500)
        elif i == "keyboard":
            key_w = aw / 36
            for k in range(36):
                out.append(f'<rect x="{x + k * key_w:.1f}" y="{y}" width="{key_w - 1:.1f}" height="{ah}" fill="#F4F1EA"/>')
            for k in range(35):
                if k % 7 in (0, 1, 3, 4, 5):
                    bx = x + (k + 1) * key_w - 10
                    out.append(f'<rect x="{bx:.1f}" y="{y}" width="20" height="62" fill="#111"/>')

    out.append("</svg>")
    os.makedirs(os.path.dirname(os.path.abspath(out_path)), exist_ok=True)

    with open(out_path, "w", encoding="utf-8") as f:
        f.write("\n".join(out))

    print("wrote", out_path, "-", len(layout["controls"]), "controls")


if __name__ == "__main__":
    args = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else sys.argv[1:]
    main(*(args + ["art/layout.json", "art/style.json", "build/preview/layout.svg"][len(args):]))
