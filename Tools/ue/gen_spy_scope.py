#!/usr/bin/env python3
"""The Spy's spyglass view: the brass ring round the glass, as a picture (the owner's reference of 2026-12-08: one big
round view, everything outside it black, a chunky blocky brass ring of notched segments with a thin dark green trim
inside it and a rectangular stud at 12, 3, 6 and 9 o'clock).

    Tools/.venv/Scripts/python Tools/ue/gen_spy_scope.py [size 1024]

Writes SourceArt/UI/T_UI_SpyScope.png: ONE QUARTER of the ring (the lower right one: its left edge is the view's
upright middle line, its top edge the level one, its side half the view's height), which AVLHUD::DrawScope
(VLSpyScope.cpp) draws four times, mirrored. So a 1024 picture is a 2048 ring: sharp at 4K, and a quarter of the
memory. Clear inside the glass (a soft shade at its rim), black outside the ring. Then Tools/ue/build_spy_scope.py
imports it and builds the glass's material.

Every length is a share of the view's height; GLASS is UVLSpy::ScopeGlass (VLSpy.h) and the material's.
"""
import os
import sys

import numpy as np
from PIL import Image

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
OUT = os.path.join(ROOT, "SourceArt", "UI", "T_UI_SpyScope.png")

GLASS = 0.4680          # the glass's radius
TRIM = 0.0062           # the green trim round it
LIP = 0.0040            # the ring's bright inner lip
GROOVE = 0.0014         # a dark line between the lip and the segments
OUT_LOW, OUT_HIGH = 0.4895, 0.4950      # the segments' flat outer edges, by turns
STEP = 0.0065           # a low segment's ends step half way up to its neighbours (the notches)
SEGMENTS = 12           # a quarter's (48 round)
GAP = 0.0009            # half the dark joint between two segments
STUD_HALF, STUD_IN, STUD_OUT = 0.047, GLASS + 0.0085, 0.4992
EDGE = 0.0013           # a part's dark outline

BLACK = np.array([0.0, 0.0, 0.0])
GREEN = np.array([0.105, 0.265, 0.135])
GREEN_DARK = np.array([0.045, 0.120, 0.060])
GOLD = np.array([0.720, 0.545, 0.175])
GOLD_LIGHT = np.array([0.930, 0.770, 0.360])
GOLD_DARK = np.array([0.470, 0.335, 0.095])
JOINT = np.array([0.150, 0.100, 0.030])


def _hash(a, b, seed):
    """A steady random number 0..1 per whole (a, b)."""
    h = (a.astype(np.int64) * 374761393 + b.astype(np.int64) * 668265263 + seed * 2147483647) & 0xFFFFFFFF
    h = ((h ^ (h >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((h ^ (h >> 16)) & 0xFFFF) / 65535.0


def quarter(size=1024, ss=3):
    """The lower right quarter, (size, size, 4) floats 0..1 (straight alpha), averaged from ss x ss samples a pixel."""
    n = size * ss
    c = (np.arange(n, dtype=np.float64) + 0.5) / n * 0.5
    x, y = np.meshgrid(c, c)
    r = np.hypot(x, y)
    ang = np.arctan2(y, x)                               # 0 (3 o'clock) .. pi/2 (6 o'clock)
    rgb = np.zeros((n, n, 3))
    alpha = np.ones((n, n))

    # ---- the glass: clear, a soft shade where the ring stands over its rim
    inside = r < GLASS
    shade = np.clip((r - (GLASS - 0.016)) / 0.016, 0.0, 1.0) ** 2.2 * 0.62
    alpha[inside] = shade[inside]

    # ---- the green trim, darker at its two edges
    t = (r - GLASS) / TRIM
    m = (t >= 0.0) & (t < 1.0)
    k = np.clip(np.minimum(t, 1.0 - t) / 0.28, 0.0, 1.0)
    rgb[m] = (GREEN_DARK + (GREEN - GREEN_DARK) * k[..., None])[m]

    # ---- the lip: a bright rounded bead
    r1 = GLASS + TRIM
    t = (r - r1) / LIP
    m = (t >= 0.0) & (t < 1.0)
    bead = np.clip(1.0 - np.abs(t - 0.42) / 0.58, 0.0, 1.0)
    rgb[m] = (GOLD_DARK + (GOLD_LIGHT - GOLD_DARK) * bead[..., None] ** 0.8)[m]

    # ---- the groove
    r2 = r1 + LIP
    m = (r >= r2) & (r < r2 + GROOVE)
    rgb[m] = JOINT

    # ---- the segments: blocks with a flat outer edge, by turns a little taller; a dark joint between two
    r3 = r2 + GROOVE
    step = (np.pi / 2.0) / SEGMENTS
    seg = np.clip(np.floor(ang / step), 0, SEGMENTS - 1)
    mid = (seg + 0.5) * step
    along = x * np.cos(mid) + y * np.sin(mid)             # out along the block's own middle line: its outer edge is flat
    side = np.minimum(ang - seg * step, (seg + 1) * step - ang) * r               # to the nearer joint
    out = np.where(seg % 2 == 0, np.where(side < STEP, 0.5 * (OUT_LOW + OUT_HIGH), OUT_LOW), OUT_HIGH)
    m = (r >= r3) & (along < out)
    tone = 0.90 + 0.20 * _hash(seg, np.zeros_like(seg), 11)
    depth = np.clip((r - r3) / np.maximum(out - r3, 1e-6), 0.0, 1.0)             # 0 at the groove .. 1 at the outer edge
    face = GOLD * tone[..., None]
    face = face + (GOLD_LIGHT - GOLD) * (np.clip(1.0 - np.abs(depth - 0.30) / 0.30, 0.0, 1.0) * 0.55)[..., None]
    face = face + (GOLD_DARK - GOLD) * (np.clip((depth - 0.62) / 0.38, 0.0, 1.0) * 0.55)[..., None]
    # a grain of small squares (the blocky look), steady
    cell = 0.0021
    grain = _hash(np.floor(r / cell), np.floor(ang * GLASS / cell), 5) - 0.5
    patch = _hash(np.floor(r / (cell * 3.0)), np.floor(ang * GLASS / (cell * 3.0)), 7) - 0.5      # and a mottling of bigger ones
    face = face * (1.0 + 0.14 * grain + 0.12 * patch)[..., None]
    face = np.where((side < GAP)[..., None], JOINT, face)
    face = np.where((along > out - EDGE)[..., None], JOINT * 1.35, face)          # the outline of the flat edge
    rgb[m] = face[m]

    # ---- the studs at 3 and 6 o'clock (9 and 12 are their mirrors): a brighter plate over the ring
    for axis in (0, 1):
        u, v = (x, y) if axis == 0 else (y, x)            # u out from the middle, v along the ring
        m = (u >= STUD_IN) & (u < STUD_OUT) & (v < STUD_HALF)
        rim = np.minimum(np.minimum(u - STUD_IN, STUD_OUT - u), STUD_HALF - v)
        d = np.clip((u - STUD_IN) / (STUD_OUT - STUD_IN), 0.0, 1.0)
        plate = GOLD_LIGHT * 0.97 + (GOLD - GOLD_LIGHT) * (np.clip((d - 0.45) / 0.55, 0.0, 1.0) * 0.75)[..., None]
        grain = _hash(np.floor(u / cell), np.floor(v / cell), 9 + axis) - 0.5
        plate = plate * (1.0 + 0.10 * grain)[..., None]
        plate = np.where((rim < EDGE * 2.6)[..., None], GOLD_DARK * 0.95, plate)  # its darker border ...
        plate = np.where((rim < EDGE)[..., None], JOINT, plate)                   # ... and outline
        rgb[m] = plate[m]
        alpha[m] = 1.0

    img = np.concatenate([np.clip(rgb, 0.0, 1.0), alpha[..., None]], axis=2)
    # (averaged with the colour weighted by its alpha, so the clear glass does not darken the ring's inner edge)
    img[..., :3] *= img[..., 3:4]
    img = img.reshape(size, ss, size, ss, 4).mean(axis=(1, 3))
    img[..., :3] /= np.maximum(img[..., 3:4], 1e-6)
    return img


def main(argv):
    size = int(argv[0]) if argv else 1024
    img = quarter(size)
    os.makedirs(os.path.dirname(OUT), exist_ok=True)
    Image.fromarray((np.clip(img, 0.0, 1.0) * 255.0 + 0.5).astype(np.uint8), "RGBA").save(OUT)
    print("wrote", OUT, size)


if __name__ == "__main__":
    main(sys.argv[1:])
