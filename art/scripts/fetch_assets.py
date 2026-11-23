# P5X — Copyright (c) 2026 Jeet Patel. Licensed under GPL-3.0-or-later.
#
# Downloads the CC0 inputs of the art pipeline into build/art-cache/ and checks each against its
# MD5, like FetchContent does for code; they're never committed (13-art-pipeline.md § Rules):
#   - Poly Haven "Studio Small 09" HDRI by Sergej Majboroda (reflections and ambient light)
#   - Poly Haven "Rosewood Veneer 1" by Jenelle van Heerden (colour, roughness, normal maps; the
#     cheeks and the rail, graded towards the walnut tone in art/style.json)
# Standard library only. Called by the render scripts; can also run on its own:
#   python art/scripts/fetch_assets.py

import hashlib
import os
import urllib.request

ROOT = os.path.abspath(os.path.join(os.path.dirname(__file__), "..", ".."))
CACHE = os.path.join(ROOT, "build", "art-cache")
BASE = "https://dl.polyhaven.org/file/ph-assets/"

ASSETS = {
    "hdri": ("HDRIs/hdr/2k/studio_small_09_2k.hdr", "b056fea247bc84b81d2e0987d44c87d8"),
    "wood_diffuse": ("Textures/jpg/2k/rosewood_veneer1/rosewood_veneer1_diff_2k.jpg", "a02101612b683e33ce6b3d45368160ba"),
    "wood_rough": ("Textures/jpg/2k/rosewood_veneer1/rosewood_veneer1_rough_2k.jpg", "40e39960b6ee157e2e64a469a6e289e6"),
    "wood_normal": ("Textures/jpg/2k/rosewood_veneer1/rosewood_veneer1_nor_gl_2k.jpg", "cccce3a2f2a0e6084fc9816a31b03792"),
}


def md5_of(path):
    h = hashlib.md5()
    with open(path, "rb") as f:
        for chunk in iter(lambda: f.read(1 << 20), b""):
            h.update(chunk)
    return h.hexdigest()


def ensure(name):
    rel, md5 = ASSETS[name]
    path = os.path.join(CACHE, os.path.basename(rel))
    if os.path.exists(path) and md5_of(path) == md5:
        return path
    os.makedirs(CACHE, exist_ok=True)
    print("P5X art: downloading", BASE + rel)
    tmp = path + ".part"
    request = urllib.request.Request(BASE + rel, headers={"User-Agent": "P5X-art-pipeline"})
    with urllib.request.urlopen(request) as r, open(tmp, "wb") as f:
        f.write(r.read())
    if md5_of(tmp) != md5:
        os.remove(tmp)
        raise RuntimeError(f"{name}: checksum mismatch; not using it")
    os.replace(tmp, path)
    return path


if __name__ == "__main__":
    for n in ASSETS:
        print(n, ensure(n))
