"""stone_bridge: the stone bridge of Stonebridge Vale (SM_StoneBridge), after the owner's concept (a hump-backed stone
bridge on one arch over the river's gorge). Dry stone in the house style, on the 12.5 cm grid.

    Blender -b --factory-startup --python Tools/blender/assets/stone_bridge.py -- [--no-render]

  SM_StoneBridge   along its own Y, 12 m long (the road meets the banks at y = +/-6 m, z = 0) and 6 m wide: 5 m of
                   cobbled road between two parapets 75 cm high, rising half a metre to the middle a voxel at a time
                   (units walk it; the path grid's cells join over it). One arch of 7 m under it, its ring of lighter
                   stones proud of the face; the abutments go 1.5 m down into the banks. The stream it crosses is 6 m
                   wide there and lies 2.5 m under the road.
                   The level tags it Selectable, Name:Bridge (the enemy's commander reads the crossings from that
                   tag) and Team:Neutral.
  SM_NeutralBanner the banner beside a neutral gold mine's mouth (the concept's purple banners with crossed picks): a
                   post 4.4 m high on a stone foot, a crossbar, a purple cloth 1.5 x 2.25 m with a gold border and two
                   white picks crossed, swallow-tailed. The cloth sways (hang); it faces -Y.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import numpy as np
import voxlib as V
from voxlib import Vox

VOX = 0.125
ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
TINTS = ["#ffffff", "#f3eee4", "#e6e1d8", "#dad5cc", "#f1e8d8", "#d0cbc3", "#f8f2e6"]
RING = ["#fbf6ea", "#f4eddc", "#fffaf0"]
NX, NY, NZ = 52, 96, 44          # voxels: 6.5 m across (the faces' stones stand a voxel proud), 12 m long, 3.5 m down and 2 m up
OX, OY, OZ = 26, 48, 28
HALF_W = 24                      # half the bridge's width
ROAD = 20                        # half the road's
SPAN = 28                        # half the arch's span
CROWN = -6                       # the arch's highest point (voxels under the road's ends)
FOOT = -28                       # where the arch springs from


def deck_top(yi):
    """Height (voxels) of the road at voxel row yi (0 .. NY - 1): it rises four voxels (50 cm) to a level middle."""
    d = min(yi, NY - 1 - yi)
    for lim, h in ((8, 0), (16, 1), (24, 2), (34, 3)):
        if d < lim:
            return h
    return 4


def build_stone_bridge():
    v = Vox(NX, NY, NZ, VOX, origin=(OX, OY, OZ), name="stone_bridge", seed=17)
    X, Y, Z = v.grid()
    x, y, z = X - OX, Y - OY, Z - OZ                                       # voxels from the middle of the road at its ends' height
    yc = y + 0.5
    top = np.array([deck_top(i) for i in range(NY)])[None, :, None]
    # the arch's underside: an ellipse from the springing to the crown
    inside = np.abs(yc) < SPAN
    arch = np.where(inside, FOOT + (CROWN - FOOT) * np.sqrt(np.clip(1.0 - (yc / SPAN) ** 2, 0.0, 1.0)), -1e9)
    wide = (x >= -HALF_W) & (x < HALF_W)
    # the body: everything under the road and over the arch; the abutments stop 1.5 m down (they stand in the banks)
    body = wide & (z < top) & (z >= arch) & (inside | (z >= -12))
    v.where(body, "stone")
    # each stone its own shade: courses half a metre high, stones 75 cm long, every other course half a stone along
    course = np.floor_divide(z + 64, 4)
    along = np.floor_divide(y + 96 + 3 * (course % 2), 6)
    shade = (V._hash3(along, course, np.floor_divide(x + 64, 8), 5) * len(TINTS)).astype(int) % len(TINTS)
    tint = np.array([V.rgb(c) for c in TINTS], np.uint8)[shade]
    v.c[body] = tint[body]
    v.scatter("stone", "mossy_stone", p=0.14, seed=3, region=(0, 0, 0, NX, NY, OZ - 4))
    v.chunky(["stone", "mossy_stone"], cell=4, depth=1, p=0.24, seed=7, region=(0, 2, 0, NX, NY - 2, OZ - 4))
    # the arch's ring: lighter stones a voxel proud of both faces, three voxels deep
    ring = inside & (z >= arch) & (z < arch + 3.0) & ((x == -HALF_W - 1) | (x == HALF_W)) & (z < top - 2)
    v.where(ring, "stone")
    rs = (V._hash3(np.floor_divide(y + 96, 3), np.zeros_like(y), np.sign(x), 9) * len(RING)).astype(int) % len(RING)
    v.c[ring] = np.array([V.rgb(c) for c in RING], np.uint8)[rs][ring]
    # the road: cobbles between the parapets (the top voxel of the deck)
    road = (x >= -ROAD) & (x < ROAD) & (z == top - 1)
    v.where(road, "cobble")
    # the parapets: 75 cm of stone, a coping a voxel wider on the outside, a post every two metres; they end in a
    # taller post at each of the four corners
    side = wide & ~((x >= -ROAD) & (x < ROAD))
    wall = side & (z >= top) & (z < top + 6)
    v.where(wall, "stone")
    v.c[wall] = tint[wall]
    cope = (((x >= -HALF_W - 1) & (x < -ROAD)) | ((x >= ROAD) & (x < HALF_W + 1))) & (z == top + 6)
    v.where(cope, "stone", "#f4eee2")
    post = side & (((y + 48) % 16 < 3) | (y >= 45) | (y < -45)) & (z >= top + 6) & (z < top + 9)
    v.where(post, "stone", "#ece6da")
    end = side & ((y >= 44) | (y < -44)) & (z >= top) & (z < top + 11)
    v.where(end, "stone", "#ece6da")
    cap = (((x >= -HALF_W - 1) & (x < -ROAD + 1)) | ((x >= ROAD - 1) & (x < HALF_W + 1))) & ((y >= 43) | (y < -43)) & (z == top + 11)
    v.where(cap, "stone", "#f8f2e6")
    v.scatter("stone", "mossy_stone", p=0.1, seed=11, direction="+z", region=(0, 0, OZ + 5, NX, NY, NZ))
    return V.join([v], "SM_StoneBridge")


PICKS = ["GGGGGGGGGGGG",
         "GPPPPPPPPPPG",
         "GWWWPPPPWWWG",
         "GPPWWPPWWPPG",
         "GPPPWWWWPPPG",
         "GPPPPWWPPPPG",
         "GPPPWWWWPPPG",
         "GPPWWPPWWPPG",
         "GPWWPPPPWWPG",
         "GPWPPPPPPWPG",
         "GPPPPPPPPPPG",
         "GPPPPPPPPPPG",
         "GPPPPPPPPPPG",
         "GPPPPGGPPPPG",
         "GPPPG..GPPPG",
         "GPPG....GPPG",
         "GPG......GPG",
         "GG........GG"]
PURPLE = ["#6a2c9c", "#5f2690", "#7434a8"]


def build_neutral_banner():
    """A neutral mine's banner. Origin: the middle of its foot; the cloth faces -Y."""
    b = Vox(14, 8, 38, VOX, origin=(7, 4, 0), name="neutral_banner_post", seed=4)
    b.box(4, 1, 0, 10, 7, 3, "stone")
    b.chunky("stone", cell=2, p=0.3, seed=3)
    b.box(6, 3, 3, 8, 5, 35, "post")
    b.box(6, 3, 35, 8, 5, 36, "gold")
    b.box(5, 2, 36, 9, 6, 37, "gold")
    b.box(0, 2, 32, 14, 3, 33, "beam", "#c88a3c")                         # the crossbar, in front of the post
    c = Vox(len(PICKS[0]), 1, len(PICKS), VOX, origin=(len(PICKS[0]) / 2.0, 0.5, len(PICKS)), name="neutral_banner_cloth", seed=6)
    for j, row in enumerate(PICKS):
        for i, ch in enumerate(row):
            if ch == ".":
                continue
            col = {"G": "#e9b62c", "W": "#f3efe6"}.get(ch) or PURPLE[(i * 7 + j * 3) % len(PURPLE)]
            c.set(i, 0, len(PICKS) - 1 - j, "paint", col)
    c.hang()
    c.at(0.0, -1.5 * VOX, 32 * VOX)
    return V.join([b, c], "SM_NeutralBanner")


def context():
    """Not exported: the banks, the stream and the road, so the preview shows the bridge where it belongs."""
    g = Vox(96, 60, 32, 0.25, origin=(48, 30, 32), name="bank", seed=3)
    Xg, Yg, Zg = g.grid()
    yy = (Yg - 30 + 0.5) * 0.25
    zz = (Zg - 32 + 0.5) * 0.25
    land = np.abs(yy) > 3.0
    g.where(land & (zz < -0.02), "stone")
    g.where(land & (zz > -0.27) & (zz < -0.02), "grass")
    g.where(~land & (zz < -3.5), "gravel")
    g.where(~land & (zz >= -3.5) & (zz < -2.5), "water")
    return g.to_object("context")


def main():
    V.reset_scene()
    ob = build_stone_bridge()
    co = np.array([p.co[:] for p in ob.data.vertices])
    size = co.max(axis=0) - co.min(axis=0)
    print("SM_StoneBridge %6d faces  %.2f x %.2f x %.2f m  z %.2f..%.2f" % (ob["voxel_faces"], size[0], size[1], size[2], co[:, 2].min(), co[:, 2].max()))
    V.export_gltf(ob, collision="complex")
    if "--no-render" not in ARGS:
        context()
        path = os.path.join(V.PREVIEWS, "StoneBridge%s.png")
        V.render(path % "", target=(0, 0, 0.0), az=-42, el=26, dist=34.0, res=(1100, 700), samples=24, ground=False)
        V.render(path % "_side", target=(0, 0, -0.8), az=90, el=8, dist=34.0, res=(1100, 700), samples=24, ground=False)
    V.reset_scene()
    ob = build_neutral_banner()
    co = np.array([p.co[:] for p in ob.data.vertices])
    size = co.max(axis=0) - co.min(axis=0)
    print("SM_NeutralBanner %6d faces  %.2f x %.2f x %.2f m" % (ob["voxel_faces"], size[0], size[1], size[2]))
    V.export_gltf(ob, collision="complex")
    if "--no-render" not in ARGS:
        V.render(os.path.join(V.PREVIEWS, "NeutralBanner.png"), target=(0, 0, 2.2), az=-20, el=14, dist=16.0, res=(700, 800), samples=24)


main()
