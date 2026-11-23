# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Panel background (13-art-pipeline.md § Asset list): satin black panel, walnut cheeks and rail,
# display window, wheel wells, keyboard bed, and everything printed from art/layout.json: texts
# (Monda; the wordmark and subtitle in Kode Mono), waveform icons (art/icons/*.svg), rule lines,
# section outlines broken under their titles, and each knob's 0–10 scale. Controls are separate
# images, drawn over this one by the editor.

import math
import os
import re
import sys

sys.path.insert(0, os.path.dirname(__file__))
import style as S  # noqa: E402

PRINT_Z = 0.05
TITLE_GAP_PAD = 8.0


def icon_polylines(name):
    """The icon SVGs are single open paths of M/L/H/V commands (see art/icons)."""
    with open(os.path.join(S.ROOT, "art", "icons", name + ".svg"), encoding="utf-8") as f:
        d = re.search(r' d="([^"]+)"', f.read()).group(1)
    pts, x, y = [], 0.0, 0.0
    for cmd, args in re.findall(r"([MLHV])([^MLHV]*)", d):
        nums = [float(n) for n in re.findall(r"-?\d*\.?\d+", args)]
        if cmd in "ML":
            x, y = nums[0], nums[1]
        elif cmd == "H":
            x = nums[0]
        else:
            y = nums[0]
        pts.append((x, y))
    return pts


def section_outline(s, gap, H, mat):
    """Rounded-rectangle stroke (layout y down), skipping the part of the top edge under the title."""
    x0, y0, x1, y1 = s["x"], H - s["y"] - s["h"], s["x"] + s["w"], H - s["y"]
    half = s["stroke"] / 2
    outer = S.rounded_rect_points(x0 - half, y0 - half, x1 + half, y1 + half, s["radius"] + half, seg=10)
    inner = S.rounded_rect_points(x0 + half, y0 + half, x1 - half, y1 - half, s["radius"] - half, seg=10)
    # Densify the straight edges so the gap can be cut cleanly.
    def densify(pts):
        out = []
        for i in range(len(pts)):
            a, b = pts[i], pts[(i + 1) % len(pts)]
            n = max(1, int(math.hypot(b[0] - a[0], b[1] - a[1]) / 2.0))
            out += [(a[0] + (b[0] - a[0]) * k / n, a[1] + (b[1] - a[1]) * k / n) for k in range(n)]
        return out
    outer, inner = densify(outer), densify(inner)
    n = min(len(outer), len(inner))
    verts, faces = [], []
    for i in range(n):
        j = (i + 1) % n
        a, b, c, d = outer[i], outer[j], inner[j], inner[i]
        mx, my = (a[0] + b[0]) / 2, (a[1] + b[1]) / 2
        if gap and my > y1 - 3 and gap[0] < mx < gap[1]:
            continue
        base = len(verts)
        verts += [(p[0], p[1], PRINT_Z) for p in (a, b, c, d)]
        faces.append((base, base + 1, base + 2, base + 3))
    S.mesh_object("outline " + s["title"], verts, faces, mat)


def render(scale, out, samples, device):
    L = S.LAYOUT
    W, H = L["base"]["w"], L["base"]["h"]
    S.reset()
    S.setup_render(W * scale, H * scale, samples, False, device)
    S.camera(W / 2, H / 2, W, H)
    S.lights()
    build()
    S.render_to(os.path.join(out, "panel.png"))


def build():
    """Everything on the panel image (the lighting lab builds it too, then adds the controls)."""
    L = S.LAYOUT
    W, H = L["base"]["w"], L["base"]["h"]
    A = {a["id"]: a for a in L["areas"]}
    centre = lambda a: (a["x"] + a["w"] / 2, H - a["y"] - a["h"] / 2)  # noqa: E731

    S.plane("panel", W / 2, H / 2, W, H, 0.0, S.panel_paint())

    # Wood: cheeks and the rail, raised blocks with softened edges.
    for i in ("cheek_left", "cheek_right", "wood_rail"):
        cx, cy = centre(A[i])
        wood = S.walnut("x" if i == "wood_rail" else "y")
        S.rounded_box(i, cx, cy, A[i]["w"], A[i]["h"], 5.9, 1.0, 0.0, wood)  # body: edges and shadow
        S.grid_top(i + "_top", cx, cy, A[i]["w"] - 1.0, A[i]["h"] - 1.0, 6.0, wood)

    # Display window, wheel wells, keyboard bed.
    dark_glass = S.principled("display_glass", "#0E0905", rough=0.85)  # matte: the digits are drawn on top
    well = S.principled("well", "#0A0A0A", rough=0.7)
    d = A["preset_display"]
    S.rounded_box("display_bezel", *centre(d), d["w"] + 6, d["h"] + 6, 0.6, 3.0, 0.4, well)
    S.rounded_box("display", *centre(d), d["w"], d["h"], 0.8, 2.0, 0.0, dark_glass)
    for i in ("wheel_pitch", "wheel_mod"):
        S.rounded_box(i + "_well", *centre(A[i]), A[i]["w"] + 8, A[i]["h"] + 8, 0.4, 3.0, 0.4, well)
    kb = A["keyboard"]
    S.plane("keyboard_bed", *centre(kb), kb["w"] + 2, kb["h"], 0.02, S.principled("bed", "#0B0B0B", rough=0.8))

    ink = S.ink()

    # Section outlines, broken under their titles.
    titles = {t["text"].upper(): t for t in L["texts"] if t["style"] == "SemiBold" and t["size"] >= 12}
    for s in L["sections"]:
        t = titles.get(s["title"].upper())
        gap = (t["x"] - TITLE_GAP_PAD, t["x"] + t["w"] + TITLE_GAP_PAD) if t else None
        section_outline(s, gap, H, ink)

    for k, l in enumerate(L["lines"]):
        S.strip(f"line{k}", l["x1"], H - l["y1"], l["x2"], H - l["y2"], l["width"], PRINT_Z, ink)

    shapes = {name: icon_polylines(name) for name in ("saw", "triangle", "pulse")}
    for k, ic in enumerate(L["icons"]):
        pts = [(ic["x"] + px - 0.5, H - (ic["y"] + py - 0.5)) for px, py in shapes[ic["icon"]]]
        for j in range(len(pts) - 1):
            S.strip(f"icon{k}_{j}", *pts[j], *pts[j + 1], 1.0, PRINT_Z, ink)

    for k, t in enumerate(L["texts"]):
        x = t["x"] + t["w"] / 2 if t["align"] == "center" else t["x"]
        S.text(f"text{k}", t["text"], t["font"], t["style"], t["size"], x, H - (t["y"] + t["h"] / 2), t["align"], t["tracking"], PRINT_Z, ink)

    ks = L["knob_scale"]
    for c in L["controls"]:
        if c["type"] not in ("knob", "knob_alt"):
            continue
        for n in ks["numbers"]:
            S.text(f"scale {c['id']} {n['text']}", n["text"], ks["font"], ks["style"], ks["size"],
                   c["x"] + n["dx"], H - (c["y"] + n["dy"]), "center", 0.0, PRINT_Z, ink)

