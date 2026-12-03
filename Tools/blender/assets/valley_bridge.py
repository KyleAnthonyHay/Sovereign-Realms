"""valley_bridge: the wooden bridge of the Valley (the UE 5.9 trial's map), after References/UE59/valley_reference.png:
a plank deck with rail fences on two stone piers over the rocky stream, a lantern post at each corner.

    Blender -b --factory-startup --python Tools/blender/assets/valley_bridge.py -- [--no-render]

  SM_ValleyBridge  along its own Y, 12.5 m long (the path meets the banks at y = +/-6.25 m, z = 0) and 3.5 m wide:
                   3 m of planks between two rail fences 1 m high. Level deck (units walk it; the path grid's cells
                   join over it). Two stone piers 2.75 m apart from the middle stand in the stream, 3 m down; a stone
                   abutment under each end goes 1.5 m into the bank. The stream lies 1.5 m under the deck.
                   The level tags it Selectable, Name:Bridge and Team:Neutral, like the other maps' bridges.
"""
import os
import sys
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), ".."))
import numpy as np
import voxlib as V
import voxkit as K
from voxlib import Vox

VOX = 0.125
ARGS = sys.argv[sys.argv.index("--") + 1:] if "--" in sys.argv else []
TINTS = ["#ffffff", "#f3eee4", "#e6e1d8", "#dad5cc", "#f1e8d8", "#d0cbc3", "#f8f2e6"]
WOOD = ["#ffffff", "#f2e2c8", "#e4cfae", "#f8ecd8", "#d8c09c"]
NX, NY, NZ = 40, 108, 52          # 5 m across (the piers' cutwaters and the lantern posts stand out), 13.5 m, 3 m down and 3.5 m up
OX, OY, OZ = 20, 54, 24
HALF_W = 14                       # half the bridge's width (3.5 m)
HALF_L = 50                       # half its length (12.5 m)
PIERS = (-22, 22)                 # the piers' middles along the bridge


def build_valley_bridge():
    v = Vox(NX, NY, NZ, VOX, origin=(OX, OY, OZ), name="valley_bridge", seed=23)

    def box(x0, y0, z0, x1, y1, z1, mat, color=None):
        v.box(OX + x0, OY + y0, OZ + z0, OX + x1, OY + y1, OZ + z1, mat, color)

    # the stone: two piers with pointed cutwaters, wider at the foot and under the cap; an abutment under each end
    for py in PIERS:
        box(-HALF_W - 1, py - 5, -24, HALF_W + 1, py + 5, -5, "stone")
        box(-HALF_W - 3, py - 3, -24, HALF_W + 3, py + 3, -8, "stone")           # the cutwaters
        box(-HALF_W - 2, py - 6, -24, HALF_W + 2, py + 6, -20, "stone")          # the foot
        box(-HALF_W - 2, py - 6, -6, HALF_W + 2, py + 6, -4, "stone", "#f4eee2")  # the cap
    for s in (-1, 1):
        y0, y1 = (HALF_L - 12, HALF_L) if s > 0 else (-HALF_L, -HALF_L + 12)
        box(-HALF_W - 1, y0, -12, HALF_W + 1, y1, -4, "stone")
        box(-HALF_W - 2, y0, -6, HALF_W + 2, y1, -4, "stone", "#f4eee2")
    X, Y, Z = v.grid()
    stone = v.mask("stone")
    course = np.floor_divide(Z, 4)
    along = np.floor_divide(Y + 3 * (course % 2), 6)
    shade = (V._hash3(along, course, np.floor_divide(X, 7), 5) * len(TINTS)).astype(int) % len(TINTS)
    v.c[stone] = np.array([V.rgb(c) for c in TINTS], np.uint8)[shade][stone]
    v.scatter("stone", "mossy_stone", p=0.16, seed=3)
    v.chunky(["stone", "mossy_stone"], cell=4, depth=1, p=0.26, seed=7, region=(0, 0, 0, NX, NY, OZ - 4))

    # the timber: two great beams under the deck's edges, joists on the piers, the planks (each its own shade)
    for bx in (-HALF_W, HALF_W - 3):
        box(bx, -HALF_L, -4, bx + 3, HALF_L, -2, "beam", "#c88a3c")
    box(-3, -HALF_L, -4, 3, HALF_L, -2, "beam", "#b87a30")
    for jy in range(-HALF_L + 4, HALF_L, 12):
        box(-HALF_W - 1, jy, -5, HALF_W + 1, jy + 2, -3, "beam", "#a86c28")
    for i, py in enumerate(range(-HALF_L, HALF_L, 3)):
        box(-HALF_W + 1, py, -2, HALF_W - 1, py + 3, 0, "plank", WOOD[(i * 7 + 3) % len(WOOD)])
    for bx in (-HALF_W, HALF_W - 1):                                              # the kerbs under the rails
        box(bx, -HALF_L, -2, bx + 1, HALF_L, 1, "beam", "#b87a30")

    # the rail fences: posts every 2 m, two rails
    for bx in (-HALF_W, HALF_W - 2):
        for py in range(-HALF_L + 8, HALF_L - 8, 14):
            box(bx, py, 0, bx + 2, py + 2, 9, "post", "#d09448")
        box(bx, -HALF_L + 2, 7, bx + 2, HALF_L - 2, 9, "beam", "#c88a3c")
        box(bx, -HALF_L + 2, 3, bx + 2, HALF_L - 2, 5, "beam", "#b87a30")

    # a stone lantern post on each corner, standing on the abutment
    for sx in (-1, 1):
        for sy in (-1, 1):
            cx, cy = sx * (HALF_W + 1), sy * (HALF_L - 3)
            box(cx - 3, cy - 3, -4, cx + 3, cy + 3, 2, "stone", "#ece6da")
            box(cx - 2, cy - 2, 2, cx + 2, cy + 2, 11, "stone")
            box(cx - 3, cy - 3, 10, cx + 3, cy + 3, 12, "stone", "#f4eee2")
            K.lantern(v, OX + cx, OY + cy, OZ + 12, 4)
    v.scatter("plank", "moss", p=0.02, seed=5, direction="+z")
    return V.join([v], "SM_ValleyBridge")


def context():
    g = Vox(96, 64, 32, 0.25, origin=(48, 32, 32), name="bank", seed=3)
    Xg, Yg, Zg = g.grid()
    yy = (Yg - 32 + 0.5) * 0.25
    zz = (Zg - 32 + 0.5) * 0.25
    land = np.abs(yy) > 4.6
    g.where(land & (zz < -0.02), "stone")
    g.where(land & (zz > -0.27) & (zz < -0.02), "grass")
    g.where(~land & (zz < -2.0), "gravel")
    g.where(~land & (zz >= -2.0) & (zz < -1.5), "water")
    return g.to_object("context")


def main():
    V.reset_scene()
    ob = build_valley_bridge()
    co = np.array([p.co[:] for p in ob.data.vertices])
    size = co.max(axis=0) - co.min(axis=0)
    print("SM_ValleyBridge %6d faces  %.2f x %.2f x %.2f m  z %.2f..%.2f" % (ob["voxel_faces"], size[0], size[1], size[2], co[:, 2].min(), co[:, 2].max()))
    V.export_gltf(ob, collision="complex")
    if "--no-render" not in ARGS:
        context()
        path = os.path.join(V.PREVIEWS, "ValleyBridge%s.png")
        V.render(path % "", target=(0, 0, 0.0), az=-48, el=22, dist=34.0, res=(1100, 700), samples=24, ground=False)


main()
