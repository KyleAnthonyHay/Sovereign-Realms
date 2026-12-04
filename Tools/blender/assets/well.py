"""well: the village well (Haven Sound's plazas).

  SM_Well   a round well of dry stone, 2 m across and 0.8 m high, dark water in it; two timber posts carry a windlass
            with its rope and bucket and a little green tiled roof (the cottages' tiles). Pivot: the middle of the
            well, ground z = 0. Front faces -Y (the roof's ridge runs along X, the posts stand left and right).

On the fine grid (6.25 cm, one texel per voxel), as the other small props (props.py).

Run:  Blender -b --factory-startup --python Tools/blender/assets/well.py -- [--no-render]
"""
import os, sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import math
import numpy as np
import voxlib as V
import voxkit as K
from voxlib import Vox

T = V.TEXEL
ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
NO_RENDER = "--no-render" in ARGS

STONE = ["#ffffff", "#f3eee4", "#e6e1d8", "#dad5cc", "#f1e8d8", "#d0cbc3", "#f8f2e6"]
CORE = "#aaa398"
WOOD = ["#ffffff", "#f0dcc0", "#e2c8a6", "#f6e8d2", "#d8bc98"]


def build_well():
    nx, ny, nz = 48, 44, 56
    cx, cy = 24.0, 22.0
    v = Vox(nx, ny, nz, T, origin=(24, 22, 0), name="well", seed=11)
    r = np.random.default_rng(11)
    X, Y, Z = v.grid()
    d = np.hypot(X + 0.5 - cx, Y + 0.5 - cy)
    ang = np.arctan2(Y + 0.5 - cy, X + 0.5 - cx)
    # ---- the ring: four courses of stones, each stone its own shade, the joints a voxel deep; a broader kerb on top
    ro, ri = 16.0, 11.0
    ring = (d <= ro) & (d > ri)
    v.where(ring & (Z < 12), "stone", CORE)
    for c in range(4):
        z0 = c * 3
        n = 14
        off = (c % 2) * 0.5
        seg = np.floor((ang + math.pi) / (2 * math.pi) * n + off).astype(int) % n
        frac = ((ang + math.pi) / (2 * math.pi) * n + off) % 1.0
        cols = np.array([V.rgb(STONE[int(k)]) for k in r.integers(0, len(STONE), n)])
        proud = r.random(n) < 0.3
        face = ring & (d > ro - 2.0) & (Z >= z0) & (Z < z0 + 3) & (Z != z0 + 2 if c < 3 else Z >= 0) & (frac > 0.08)
        v.m[face] = V.IDS["stone"]
        v.c[face] = cols[seg][face]
        bump = (d <= ro + 1.0) & (d > ro) & (Z >= z0) & (Z < z0 + 2) & (frac > 0.15) & (frac < 0.92) & proud[seg]
        v.m[bump] = V.IDS["stone"]
        v.c[bump] = cols[seg][bump]
    kerb = (d <= ro + 1.0) & (d > ri - 1.0) & (Z >= 12) & (Z < 14)
    n = 10
    seg = np.floor((ang + math.pi) / (2 * math.pi) * n + 0.25).astype(int) % n
    frac = ((ang + math.pi) / (2 * math.pi) * n + 0.25) % 1.0
    cols = np.array([V.rgb(STONE[int(k)]) for k in r.integers(0, len(STONE), n)])
    v.m[kerb] = V.IDS["stone"]
    v.c[kerb] = np.where((frac > 0.07)[..., None], cols[seg], np.array(V.rgb(CORE)))[kerb]
    v.where((d <= ri) & (Z < 9), "stone", "#6f6a62")                                    # the shaft's dark stone
    v.where((d <= ri) & (Z >= 7) & (Z < 9), "water")                                    # the water, well under the kerb
    # ---- moss on the kerb and the foot, a few stones lying by it
    ns = V.noise3(v.n, 4.0, 5)
    v.where(kerb & (Z == 13) & (ns > 0.62), "moss")
    v.where(ring & (Z < 1) & (d > ro - 1.0) & (ns > 0.66), "moss")
    v.box(3, 30, 0, 7, 34, 2, "stone", STONE[3])
    v.box(40, 7, 0, 43, 11, 2, "stone", STONE[1])
    # ---- the posts (left and right), the windlass between them with its crank, the rope and the bucket
    for x0 in (5, 40):
        v.box(x0, 20, 0, x0 + 3, 24, 40, "post")
        v.box(x0 - 1, 19, 0, x0 + 4, 25, 2, "beam")                                     # a foot
        v.box(x0, 20, 12, x0 + 3, 24, 14, "beam")                                       # where it passes the kerb
    v.box(8, 21, 33, 40, 23, 35, "beam")                                                # the windlass's axle
    v.cylinder(22.0, 34.0, 14, 34, 2.6, "plank", WOOD[2], axis="x")                     # its drum
    v.box(43, 21, 33, 46, 23, 35, "beam")                                               # the crank
    v.box(45, 21, 29, 46, 23, 35, "beam")
    v.box(44, 21, 28, 47, 23, 29, "plank", WOOD[1])
    v.box(23, 21, 20, 25, 23, 33, "paint", "#c9b28a")                                   # the rope
    v.box(21, 19, 14, 27, 25, 20, "plank", WOOD[1])                                     # the bucket, hanging over the shaft
    v.box(22, 20, 15, 26, 24, 20, None)
    v.box(22, 20, 15, 26, 24, 18, "water")
    v.frame(21, 19, 18, 27, 25, 19, "metal", "#c8c8d0", t=1)
    v.box(21, 21, 20, 22, 23, 21, "beam")
    v.box(26, 21, 20, 27, 23, 21, "beam")
    # ---- the roof: a little gable of green tiles on a plate across the posts
    v.box(3, 19, 40, 45, 25, 42, "beam")
    for x0 in (5, 40):                                                                  # braces under the plate
        v.box(x0, 17, 38, x0 + 3, 20, 40, "beam")
        v.box(x0, 24, 38, x0 + 3, 27, 40, "beam")
    top = K.gable_roof(v, 1, 8, 47, 36, 42, ridge="x", run=3, rise=2, thick=2, tile="roof", trim="plank", trim_w=2, trim_up=1)
    return V.join([v], "SM_Well")


def main():
    V.reset_scene()
    ob = build_well()
    co = np.array([p.co[:] for p in ob.data.vertices])
    size = co.max(axis=0) - co.min(axis=0)
    print("SM_Well %d faces  %.2f x %.2f x %.2f m" % (ob["voxel_faces"], size[0], size[1], size[2]))
    V.export_gltf(ob, collision="complex")
    if not NO_RENDER:
        V.render(os.path.join(V.PREVIEWS, "well.png"), target=(0, 0, 1.4), az=-35, el=24, dist=14, res=(900, 900), samples=24)
        V.render(os.path.join(V.PREVIEWS, "well_top.png"), target=(0, 0, 1.0), az=30, el=55, dist=14, res=(900, 900), samples=24)


main()
