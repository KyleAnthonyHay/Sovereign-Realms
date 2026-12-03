#!/usr/bin/env python3
"""Paints the foam of the water's effects (wakes, splashes, wading; the owner, 2026-12-03: gaseous and liquid effects are
soft, and foam "reads as foam: thin, lacy, fading, not snow-like clumps"): noise-made, nothing downloaded.

    Tools/.venv/Scripts/python -I Tools/fx/gen_fx_foam.py <out dir> [preview]

  T_FX_Foam.png   256 px, grey: one patch of sea foam seen from above. A net of thin bright threads round dark holes
                  (the borders of a cell noise at two sizes, warped), broken up in blotches, dying away to nothing at
                  an uneven rim. The brighter a texel, the longer it lasts: M_Water_Foam shows what is above a
                  threshold that rises as the particle ages, so a patch thins to a few threads and is gone.
  T_FX_Lace.png   256 px, grey: a wake's foam, fine threads only, over the whole square (no rim, no soft bloom round
                  the threads: M_Water_Wake gives each patch its soft round edge, and lays many of them half over one
                  another, so the picture must stay open: mostly holes).
`preview` also writes T_FX_Foam_preview.png: the patch on sea blue at four ages, and T_FX_Lace_preview.png.

Then Tools/ue/build_water_fx.py imports it to /Game/FX/water.
"""
import os
import sys

import numpy as np
from PIL import Image

S = 256


def smooth(a, b, x):
    t = np.clip((x - a) / (b - a), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def value_noise(rng, cells, size):
    """Smooth noise 0..1 on a size x size image, `cells` lattice cells a side."""
    g = rng.random((cells + 2, cells + 2))
    x = np.linspace(0, cells, size, endpoint=False)
    xi = x.astype(int)
    xf = x - xi
    u = xf * xf * (3 - 2 * xf)
    a = g[xi][:, xi]
    b = g[xi][:, xi + 1]
    c = g[xi + 1][:, xi]
    d = g[xi + 1][:, xi + 1]
    return (a * (1 - u)[None, :] + b * u[None, :]) * (1 - u)[:, None] + (c * (1 - u)[None, :] + d * u[None, :]) * u[:, None]


def fbm(rng, cells, size, octaves=4):
    out, amp, tot = 0.0, 1.0, 0.0
    for o in range(octaves):
        out = out + amp * value_noise(rng, cells * 2 ** o, size)
        tot += amp
        amp *= 0.5
    return out / tot


def cell_edges(rng, cells, x, y):
    """F2 - F1 of a jittered grid of points: 0 on the borders between cells, large inside them."""
    pts = (np.stack(np.meshgrid(np.arange(-1, cells + 1), np.arange(-1, cells + 1)), -1).reshape(-1, 2) + rng.random(((cells + 2) ** 2, 2))) / cells
    d = np.sqrt((x[..., None] - pts[:, 0]) ** 2 + (y[..., None] - pts[:, 1]) ** 2)
    d.partition(1, axis=-1)
    return (d[..., 1] - d[..., 0]) * cells


def foam(seed=7):
    rng = np.random.default_rng(seed)
    v, u = np.meshgrid(np.linspace(0, 1, S), np.linspace(0, 1, S), indexing="ij")
    # the threads wander: the picture is warped before the cells are measured
    wx, wy = fbm(rng, 3, S) - 0.5, fbm(rng, 3, S) - 0.5
    x, y = u + wx * 0.16, v + wy * 0.16
    big = cell_edges(rng, 5, x, y)
    small = cell_edges(rng, 11, x + wy * 0.05, y - wx * 0.05)
    # thin threads: bright on the border, gone a little way into the cell; the big net thicker than the fine one
    lace = np.maximum(1.0 - smooth(0.0, 0.26, big), 0.8 * (1.0 - smooth(0.0, 0.30, small)))
    # ... with a soft bloom round them, so a thread is not a hard line
    lace = np.maximum(lace, 0.42 * (1.0 - smooth(0.0, 0.6, big)))
    # broken up: whole stretches of the net are fainter or missing
    blotch = smooth(0.32, 0.62, fbm(rng, 4, S))
    lace = lace * (0.4 + 0.6 * blotch)
    # an uneven rim
    r = np.sqrt((u - 0.5) ** 2 + (v - 0.5) ** 2) * 2.0
    rim = 1.0 - smooth(0.50, 0.96, r + (fbm(rng, 5, S) - 0.5) * 0.5)
    return np.clip(lace * rim, 0.0, 1.0)


def lace(seed=11):
    rng = np.random.default_rng(seed)
    v, u = np.meshgrid(np.linspace(0, 1, S), np.linspace(0, 1, S), indexing="ij")
    wx, wy = fbm(rng, 3, S) - 0.5, fbm(rng, 3, S) - 0.5
    x, y = u + wx * 0.2, v + wy * 0.2
    big = cell_edges(rng, 4, x, y)
    small = cell_edges(rng, 9, x + wy * 0.06, y - wx * 0.06)
    # fine threads: the big net a little the stronger, each fading over a short way into its cell
    t = np.maximum(1.0 - smooth(0.0, 0.17, big), 0.7 * (1.0 - smooth(0.0, 0.2, small)))
    # whole stretches of the net fainter or missing, so no two patches laid over one another close up
    return np.clip(t * (0.25 + 0.75 * smooth(0.3, 0.65, fbm(rng, 4, S))), 0.0, 1.0)


def main(argv):
    out = argv[0] if argv else "."
    os.makedirs(out, exist_ok=True)
    f = foam()
    Image.fromarray((f * 255 + 0.5).astype(np.uint8), "L").save(os.path.join(out, "T_FX_Foam.png"))
    if "preview" in argv:
        sea = np.array([0.03, 0.16, 0.32])
        cells = []
        for age in (1.0, 0.75, 0.5, 0.25):
            a = np.clip((f - (1.0 - age) * 0.85) * 3.0, 0, 1) * 0.85
            cells.append(np.array([0.9, 0.95, 1.0]) * a[..., None] + sea * (1 - a[..., None]))
        Image.fromarray((np.clip(np.concatenate(cells, axis=1), 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)).save(os.path.join(out, "T_FX_Foam_preview.png"))
    w = lace()
    Image.fromarray((w * 255 + 0.5).astype(np.uint8), "L").save(os.path.join(out, "T_FX_Lace.png"))
    if "preview" in argv:
        sea = np.array([0.03, 0.16, 0.32])
        r = np.sqrt((np.linspace(-1, 1, S)[None, :]) ** 2 + (np.linspace(-1, 1, S)[:, None]) ** 2)
        soft = (1.0 - smooth(0.25, 1.0, r)) ** 2
        cells = []
        for age in (1.0, 0.7, 0.45, 0.2):
            a = np.maximum(np.clip((w - 0.16 - (1.0 - age) * 0.3) * 2.6, 0, 1), 0.1) * soft * age * 0.6
            cells.append(np.array([0.9, 0.95, 1.0]) * a[..., None] + sea * (1 - a[..., None]))
        Image.fromarray((np.clip(np.concatenate(cells, axis=1), 0, 1) ** (1 / 2.2) * 255).astype(np.uint8)).save(os.path.join(out, "T_FX_Lace_preview.png"))
    print("foam:", out)
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
