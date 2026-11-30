# 13 · Art pipeline (realistic UI assets)

The panel looks like real hardware. All shipped art is **rendered in Blender from scripts in this repo**, so the author owns it, it's reproducible at any resolution, and every knob and label lines up with the code.

## Rules
- **AI-generated concept images are inspiration only.** They live outside the code repo in `../artwork/concepts/` (the `artwork` folder next to `dev`) and are never shipped, traced or used as textures. Reasons: ownership of AI images is legally unclear (a problem if P5X goes paid), and an image model can't produce exact, consistent rotation frames.
- Don't reproduce the original hardware's panel graphics, logo, lettering or exact layout (trade dress). Similar *materials* are fine.
- Textures: only CC0 sources (Poly Haven, ambientCG) or procedural Blender materials. List each texture in THIRD_PARTY.md with its source URL.
- Blender is only a tool; its GPL doesn't apply to renders.

## Single source of truth: `art/layout.json`
Everything printed on or placed over the panel lives in one file, used by **both** the Blender panel script and the C++ UI. Nothing is positioned by hand in two places. Format (version 2, all coordinates in base pixels of the 1x panel image, cheeks included):
```json
{
  "version": 2,
  "base": { "w": 2034, "h": 1021 },
  "controls": [ { "id": "flt_cutoff", "type": "knob", "label": "CUTOFF", "x": 1246, "y": 155, "w": 60, "h": 60 } ],
  "areas": [ { "id": "keyboard", "x": 370, "y": 666, "w": 1620, "h": 325 } ],
  "sections": [ { "title": "FILTER", "x": 1186, "y": 106, "w": 367, "h": 238, "radius": 8, "stroke": 1.5 } ],
  "texts": [ { "text": "CUTOFF", "font": "Monda", "style": "Medium", "size": 8, "x": 1229, "y": 190, "w": 34, "h": 13, "align": "center", "tracking": 5 } ],
  "icons": [ { "icon": "saw", "x": 587, "y": 129, "w": 8, "h": 8 } ],
  "lines": [ { "x1": 424, "y1": 100, "x2": 424, "y2": 468, "width": 2 } ],
  "knob_scale": { "font": "Monda", "style": "SemiBold", "size": 8, "numbers": [ { "text": "0", "dx": -21, "dy": 22.3 } ] },
  "keys": { "white": [ { "x": 370, "y": 666, "w": 42, "h": 325 } ], "black": [ { "x": 403, "y": 666, "w": 23, "h": 180 } ] }
}
```
- **controls:** `x`, `y` = centre of the control's image; `w`, `h` = its @1x size. Types: `knob`, `knob_alt` (the white master knobs), `button`, `cycle` (a button that steps through a Choice: `flt_kbd`, `perf_voices`).
- **areas:** top-left + size: `cheek_left`, `cheek_right`, `wood_rail`, `keyboard`, `wheel_pitch`, `wheel_mod`, `preset_display`, `preset_name`, `preset_prev`, `preset_next`, `preset_save`, `debug`, `midi_led`, `settings`, `cpu`.
- **Printed graphics** (silk-screened in the panel render): `texts` (Monda for everything except the P5X wordmark and subtitle in Kode Mono; `\n` breaks lines; `tracking` in % of the size), `icons` (SVGs in `art/icons/`: saw, triangle, pulse), `lines` (rule lines and the divider), section outlines (rounded rectangles, broken under the section title), and each knob's 0–10 scale (`knob_scale` offsets from the knob centre). The section outlines, rule lines and divider are generated into an SVG from this file for Blender to import.
- **Not printed:** the CPU text, preset name, preset number and the Voices count are drawn in code (overlays, 08-ui.md).
- CMake copies `layout.json` into BinaryData; the editor reads it at construction. A unit test checks every parameter in 01-parameters.md (except `bend_range`) appears exactly once in `controls`, and no unknown IDs appear. `lfo_shape` is drawn as three buttons with ids `lfo_shape#saw`, `lfo_shape#triangle`, `lfo_shape#square`; the test checks each option has exactly one. `flt_kbd` and `perf_voices` are one `cycle` button each.
- **Editing:** the user designs the panel in the Figma file **P5X Panel Layout** (https://www.figma.com/design/ZeemhRsPLO6PgjhCiGRx2O): one frame "P5X Panel" (2034 × 1021, cheeks inside), one holder per control named by its id containing an instance of the Knob / Knob Alt / Button component, section frames named `section: …`, areas named by area id. Changes are brought back into `layout.json` by Claude (`art/scripts/preview_layout.py` draws `layout.json` for comparison with the Figma frame). The Figma connector on the Starter plan has a small monthly call limit, so the fallback is: the user exports the "P5X Panel" frame as SVG with "Include id attribute" and Claude reads that file.

## Asset list
| Asset | Frames / states | @1x size | @2x size | File |
|---|---|---|---|---|
| Panel background (wood cheeks and rail, printed texts, icons, lines, section outlines, knob scales, display window, wheel wells) | 1 | 2034 × 1021 | 4068 × 2042 | `panel.png` (opaque) |
| Knob | 128 frames, −135° → +135° | 60 × 60 per frame | 120 × 120 | `knob.png` (vertical strip, transparent) |
| Knob, alt (white; Master Tune and Volume) | 128 frames, −135° → +135° | 60 × 60 per frame | 120 × 120 | `knob_alt.png` |
| Button (cap with a red LED, no text) | 6: off, on, dim, off-pressed, on-pressed, dim-pressed (dim = half-lit LED, used by `flt_kbd` Half) | 25 × 39 | 50 × 78 | `button.png` (vertical strip, transparent) |
| Pitch wheel | 65 frames, full down → full up | 36 × 189 | 72 × 378 | `wheel_pitch.png` |
| Mod wheel | 65 frames, 0 → max | 36 × 189 | 72 × 378 | `wheel_mod.png` |
| White key | 2: up, down | 42 × 325 (45 px pitch) | 84 × 650 | `key_white.png` (61 keys = 36 white keys, 1620 px) |
| Black key | 2: up, down | 23 × 180 | 46 × 360 | `key_black.png` |
| Debug / Settings windows | – | – | – | stay code-drawn (flat), no art |

Output folder: `Resources/ui/1x/` and `Resources/ui/2x/` (for now only `1x/` is rendered and committed; `2x/` comes with the user's final art, DECISIONS.md 2026-11-30). Rendered PNGs are **committed** (CI doesn't run Blender). Budget: all UI assets together < 25 MB.

## Blender setup
- Blender 5.2 LTS, run headless: `blender -b -P art/scripts/render_all.py -- --scale 2 --out Resources/ui/2x`.
- Scripts: `render_panel.py`, `render_knob.py`, `render_button.py`, `render_wheels.py`, `render_keys.py`, `render_all.py`, shared `style.py` (materials, lights, camera). All geometry and materials are built by code; no hand-edited `.blend` files committed (a generated `.blend` may be saved for preview but isn't a source).
- **Real size:** builders work in base pixels; before rendering or saving, the scene is scaled to real size at 0.5 mm per base pixel (keys at a 22.5 mm pitch, the instrument about 1 m wide), so Blender's lights, shading and viewport behave as for a real object. Heights are realistic: knobs 11 mm, buttons 4 mm, white keys 10 mm with black keys 6 mm above them, wood 6 mm, wheels standing 5 mm out of a slot cut through the panel (wheel strips build the same slot well). Parts resting on a surface start 0.2 px inside it and printed ink stands 0.3 px above the paint, so no two faces are coplanar; large flat tops are fanned from their centre, so Cycles shows no triangulation seams.
- **Camera:** orthographic, straight top-down, so knob frames composite exactly onto the panel. Same camera settings for every asset; ortho scale derived from pixel size.
- **Lighting (identical for all assets), from `art/lighting.json`:** sun lights only (a key from the top left and a dim fill), plus the CC0 studio HDRI "Studio Small 09" for reflections and ambient light, desaturated and tilted so its softboxes reflect in curved and glossy surfaces. Colour management (AgX, look, exposure) lives in the same file. No position-dependent lights: they would light the panel differently from the separately rendered controls.
- **Lighting lab:** `blender -b -P art/scripts/lighting_lab.py` assembles the whole instrument in one scene with that lighting and saves `build/lighting-lab/P5X-lighting-lab.blend`; the user tunes lights and colour management there by eye, saves, and `blender -b <that .blend> -P art/scripts/read_lighting.py` writes the values back into `art/lighting.json`.
- **CC0 inputs:** `art/scripts/fetch_assets.py` downloads the HDRI and the Poly Haven "Rosewood Veneer 1" maps (wood, graded to walnut) into `build/art-cache/`, MD5-checked; never committed.
- **Shadows:** knobs, buttons and wheels render on a transparent background with their contact shadow included (shadow catcher). The panel renders without them.
- **Render:** Cycles, fixed seed, 256 samples + denoiser, 16-bit PNG then quantized to 8-bit with dithering. Colour management: AgX, same look for all.
- **Printed graphics:** texts are Blender text objects (Monda from `Resources/fonts/Monda/`; the wordmark and subtitle in Kode Mono from `Resources/fonts/KodeMono/`) placed from `layout.json`; icons are imported from `art/icons/*.svg`; section outlines, rule lines and the divider come from an SVG generated from `layout.json`; knob scales are text objects at the `knob_scale` offsets. All are part of the panel render (silk-screen look, slight ink texture).

## Style (locked)
The look is **Direction A "classic studio black"**, reference image `../artwork/concepts/direction-1.jpg` (chosen 2026-10-23, replacing Direction C). `art/style.json` holds the materials, colours and details taken from it: satin black painted panel, dark walnut cheeks, black knurled knobs with brushed aluminium caps and printed 0–10 scales (one large knob for Filter Cutoff), soft-black (charcoal) square buttons each with a small red LED, a 3-digit amber 7-segment preset readout, white uppercase lettering in Monda (wordmark and subtitle in Kode Mono), rounded section outlines with titles on the top edge.

**Trade dress caution (recorded at the user's choice):** this look is close to the original hardware's. Materials alone are allowed (§ Rules), and the panel graphics, lettering and layout stay our own. Revisit before any paid release.

- Match the reference by eye; the sampled hex values are starting points.
- **Only the look comes from the reference, not its controls.** The image model invented its own knob and button labels and layout; ignore them. Controls, labels and positions come from `layout.json` (01-parameters.md + the Main panel artboard).
- Changing `style.json` needs the user's approval and a DECISIONS.md line.

## Code side
- `ui/PanelAssets` (layout.json and the strips, loaded once), `ui/PanelControls` (`ImageKnob`, the 6-frame `ImageButton`, `PanelButton`), `ui/PanelKeyboard` (`PanelKeyboard`, `PanelWheel`) and `ui/MainPanel`: controls draw only their frame from the strips; overlays are listed in 08-ui.md § Tech.
- The @1x/@2x choice and resampling rules are in 08-ui.md § Tech.

## Tests / acceptance
- `render_all.py` is deterministic: two runs give the same images, checked pixel by pixel with `art/scripts/compare_renders.ps1`, which allows at most 1/255 per channel. Cycles itself is bit-identical (fixed seed; the HDRI and LEDs aren't importance-sampled as lights; repeated parts are linked copies of one mesh; all PNG text metadata, including render timings, is stripped), but the OpenImageDenoise pass varies a few pixels by 1/255 between runs (DECISIONS.md 2026-11-30).
- Filmstrip frame count and dimensions match the table (unit test reads the PNG headers).
- Layout test above (every param has exactly one control).
- Manual: knob at 0 / 50 / 100 % lines up with the printed scale; lighting looks consistent between panel, knobs and buttons.
