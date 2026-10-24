# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Renders every UI asset (13-art-pipeline.md § Blender setup):
#   blender -b -P art/scripts/render_all.py -- --scale 2 --out Resources/ui/2x
# Options: --samples N (default 256), --device CPU|GPU (CPU keeps renders bit-identical between runs),
#          --only panel,knob,knob_alt,button,wheel_pitch,wheel_mod,keys

import argparse
import os
import sys

sys.path.insert(0, os.path.dirname(__file__))
import render_controls  # noqa: E402
import render_panel  # noqa: E402


def main():
    argv = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
    ap = argparse.ArgumentParser()
    ap.add_argument("--scale", type=int, default=1, choices=(1, 2))
    ap.add_argument("--out", default=None)
    ap.add_argument("--samples", type=int, default=256)
    ap.add_argument("--device", default="CPU")
    ap.add_argument("--only", default=None)
    a = ap.parse_args(argv)
    out = os.path.abspath(a.out or os.path.join(render_panel.S.ROOT, "Resources", "ui", f"{a.scale}x"))
    only = set(a.only.split(",")) if a.only else None

    if only is None or "panel" in only:
        print("P5X art: rendering panel at", a.scale, "x")
        render_panel.render(a.scale, out, a.samples, a.device)
    render_controls.render(a.scale, out, a.samples, a.device, only)
    print("P5X art: done ->", out)


main()
