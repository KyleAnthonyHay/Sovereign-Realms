#!/usr/bin/env python3
"""The second-generation water's wave maps, made from FluidNinja LIVE's own wave tiles (the tools' Python: numpy, pillow;
Docs/UE59/WATER_GEN2.md, "The demo's water"):

    Tools/.venv/Scripts/python.exe Tools/ue59/water2_waves.py [<folder of the product's tiles as .png>]

The product's water (MF_NinjaOutput_BaseFunction_SURFACE: "TileMap1", "TileMap2") gets its waves from two height
tiles, T_sandheight1b (wind-combed ripples: the long swell) and T_CrumpleMega (a net of creases: the short crossing
wavelets), and works their slope out in the pixel shader from several samples of each. Here the slope is worked out
once, ahead of time, so the water's material reads one sample a layer:

    SourceArt/Water2/T_W2_Swell.png    512 x 512    from T_sandheight1b
    SourceArt/Water2/T_W2_Chop.png     1024 x 1024  from T_CrumpleMega
        red, green   the surface's slope along u and along v, 0.5 = level (each map scaled so its steepest slopes
                     fill the range: the material's WaveSwell / WaveChop say how steep the water is)
        blue         its height, 0 .. 1 (the material's world position offset, and where foam gathers)

Tools/ue59/water2_materials.py imports them as /Game/Materials/water2/T_W2_Swell and T_W2_Chop (no compression: a
block-compressed slope shows its blocks in a sharp reflection). The product's tiles as .png: Tools/ninja/fnl_matdump.py
with FNL_DUMP_TEXTURES (the default folder is where that was last run, the stand-alone test copy's Saved/Dump3).
"""
import os
import sys

import numpy as np
from PIL import Image
from scipy import ndimage

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "SourceArt", "Water2")
SRC = sys.argv[1] if len(sys.argv) > 1 else "C:/Dev/FNL59-Test/Saved/Dump3"


def height(name, size, blur, power):
    im = Image.open(os.path.join(SRC, name + ".png")).convert("L")
    if im.size[0] != size:
        im = im.resize((size, size), Image.BICUBIC if im.size[0] < size else Image.BOX)
    h = np.asarray(im, dtype=np.float64) / 255.0
    h = np.power(h, power)
    h = ndimage.gaussian_filter(h, blur, mode="wrap")       # (the tiles repeat: the filter wraps too)
    return (h - h.min()) / max(h.max() - h.min(), 1e-6)


def bake(name, h):
    n = h.shape[0]
    # (the slope of a tile that repeats: central differences round the edge; per unit of u, v)
    su = (np.roll(h, -1, axis=1) - np.roll(h, 1, axis=1)) * 0.5 * n
    sv = (np.roll(h, -1, axis=0) - np.roll(h, 1, axis=0)) * 0.5 * n
    top = np.percentile(np.hypot(su, sv), 99.7)
    rgb = np.stack([np.clip(su / top, -1, 1) * 0.5 + 0.5, np.clip(sv / top, -1, 1) * 0.5 + 0.5, h], axis=-1)
    os.makedirs(OUT, exist_ok=True)
    path = os.path.join(OUT, name + ".png")
    Image.fromarray(np.round(rgb * 255.0).astype(np.uint8), "RGB").save(path)
    print("%s: %d x %d, the slope's range +-%.2f a tile (mean |slope| %.3f of it)" % (path, n, n, top, float(np.mean(np.hypot(su, sv)) / top)))


# the swell: the combed ripples, smoothed (the 8-bit tile has steps a sharp reflection shows)
bake("T_W2_Swell", height("T_sandheight1b", 512, 2.2, 1.0))
# the chop: the creases as crests, the cells between them hollows (a root lifts the dark cells' floor a little, so a
# crest is a cusp and not a wall)
bake("T_W2_Chop", height("T_CrumpleMega", 1024, 1.3, 0.75))
