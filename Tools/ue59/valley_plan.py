#!/usr/bin/env python3
"""The plan of the Valley, the new world of the UE 5.9 trial (References/UE59/valley_reference.png):

    python Tools/ue59/valley_plan.py [--preview out.png] [--no-mesh] [--walk] [--ring]

Run with the tools' Python (numpy, Pillow). It authors the heightfield (blocks of 50 cm), the stream, the paths, the
terraces and the building sites, and writes
  SourceArt/valley.json            the layout: buildings, props, markers, teams, camera, sky (the level builder's contract)
  SourceArt/valley_terrain.npz     heights, surfaces, water (the record of the ground)
  SourceArt/Valley/T_ValleyMask.png  what grows where, for the PCG graph (R trees, G flowers and grass, B rocks, A bushes)
  Saved/Valley/*.bin               the block meshes' quads a chunk (hidden faces never made, coplanar faces joined),
                                   which Tools/ue59/build_valley.py turns into static meshes through Geometry Script
The hero view is Tools/blender/valley_cam.py; --preview draws the plan from it (a rough picture to judge the
landforms against the reference before anything is built in the editor).

Metres, +X east, +Y north, +Z up. The camera stands at (0, -130) and looks north.
"""
import json
import math
import os
import struct
import sys

import numpy as np

ROOT = os.path.dirname(os.path.dirname(os.path.dirname(os.path.abspath(__file__))))
sys.path.insert(0, os.path.join(ROOT, "Tools", "blender"))
import valley_cam as CAM  # noqa: E402
sys.path.insert(0, os.path.join(ROOT, "Tools", "redesign"))
import walkways as WK  # noqa: E402  (the decks' and paths' rules: Tools/redesign/walkways.py)

SRC = os.path.join(ROOT, "SourceArt")
OUT = os.path.join(ROOT, "Saved", "Valley")
HALF, CELL = 320.0, 0.5
# SLABS (the owner 2026-12-02: "steps everywhere, even the mountain"): the block's footprint stays CELL, but heights step
# in quarters of it. A column is whole blocks topped by at most one half slab and one quarter slab (25 + 12.5 cm), so a
# gentle slope is a stair of shallow slabs and a cliff stays whole-block faces. The lands round the map step in a quarter
# of their own (coarser) block.
SLAB = CELL / 4.0


def slabs(h, cell=CELL):
    """Heights quantised to quarter blocks of a block of `cell` metres."""
    q = cell / 4.0
    return np.round(h / q) * q


def blur(a, sigma):
    """A Gaussian blur of a 2D array, sigma in cells (edges held)."""
    r = max(1, int(3 * sigma))
    k = np.exp(-0.5 * (np.arange(-r, r + 1) / sigma) ** 2)
    k /= k.sum()
    p = np.pad(a.astype(np.float64), r, mode="edge")
    tmp = sum(k[o] * p[:, o:o + a.shape[1]] for o in range(2 * r + 1))
    return sum(k[o] * tmp[o:o + a.shape[0], :] for o in range(2 * r + 1))
CHUNK = 160                                  # blocks a side of one mesh of the playable ground (80 m)
GRASS, DIRT, STONE, GRAVEL, MOSSY, COBBLE, SNOW, LEAVES, GRASS_SIDE, PATH, FARLEAF = range(11)
SLOTS = ["grass", "dirt", "stone", "gravel", "stone_mossy", "cobble", "snow", "leaves", "grass_side", "path", "farleaf"]

# ------------------------------------------------------------------ the scale
# The scene was first read off the picture at the buildings' size (the camera at (0, -130, 23.3): OLD below) and found
# compressed. Everything of the scene is now K times as far from the camera and as high over the stream; the meadow
# under the camera (FG) only moved with it. T, TZ and S3 take the first plan's numbers to the world.
K = 2.5
OLD = (0.0, -130.0, 23.3)
WATER0 = 3.0                                   # the stream's level at the bridge
SHIFT = (10.0, 36.0)                           # ... and the scene stands this much further off, so the bridge sits higher in the picture


def T(x, y):
    return (CAM.POS[0] + (x - OLD[0]) * K + SHIFT[0], CAM.POS[1] + (y - OLD[1]) * K + SHIFT[1])


def TZ(z):
    return WATER0 + (z - WATER0) * K


def S3(pts):
    return [T(x, y) + (TZ(z),) for (x, y, z) in pts]


FGK = 1.1                                      # the meadow's path: this much further from the camera than first read


def FG(pts):
    return [((x - OLD[0]) * FGK + CAM.POS[0], (y - OLD[1]) * FGK + CAM.POS[1], z - OLD[2] + CAM.POS[2]) for (x, y, z) in pts]


MINE_N = T(62, 68)
# ------------------------------------------------------------------ the stream (north to south): x, y, water level
STREAM = S3([(60, 430, 14.0), (50, 300, 11.5), (42, 192, 9.5), (36, 130, 8.5), (30, 70, 7.5), (40, 34, 7.0), (38, 6, 6.5), (24, -14, 5.5),
             (13.5, -36, 4.5), (9, -50, 3.5), (4.0, -60.5, 3.0), (-0.5, -67.5, 3.0), (-5.5, -72.5, 2.6), (-9.0, -75.5, 2.6),
             (-12.5, -86, 2.2), (-18, -100, 2.2), (-26, -125, 1.8)]) + [(-72.0, -335.0, -0.5), (-60.0, -430.0, -1.0), (-30.0, -800.0, -2.0)]
B2X, B2Y = T(35, 52)                                                  # (the middles of two of the stream's legs: its rounding keeps them)
_bc, _bd = T(1.75, -64.0), (0.84, -0.54)                              # the bridge's middle and its direction
BRIDGE = dict(a=(_bc[0] - _bd[0] * 6.25, _bc[1] - _bd[1] * 6.25), b=(_bc[0] + _bd[0] * 6.25, _bc[1] + _bd[1] * 6.25), z=4.5)   # the wooden bridge on its stone piers
BRIDGE2 = dict(a=(B2X - 3.5, B2Y), b=(B2X + 3.5, B2Y), z=15.0)               # the north crossing (SM_Bridge), on the way to the hill's mine

# ------------------------------------------------------------------ the paths: (x, y, z) nodes, the ground follows them
_hill = S3([(-3.2, -57.6, 5.5), (-5.6, -56.7, 7.0), (-11.7, -54.6, 8.0), (-17.8, -51.4, 9.0), (-20.6, -49.0, 10.0),
            (-17.4, -46.3, 11.0), (-15.0, -41.6, 12.0), (-17.6, -36.6, 13.0), (-22.4, -31.4, 14.0), (-20.0, -29.0, 15.0),
            (-17.4, -27.4, 16.0), (-20.6, -23.6, 17.5), (-24.6, -21.6, 18.5)])
TOWER0 = T(-36.0, -13.0) + (TZ(20.5),)
PATHS = dict(
    hill=[BRIDGE["a"] + (4.5,)] + _hill,
    crest=[_hill[-1], (-76.0, -22.0, 45.0), (TOWER0[0] + 2.0, TOWER0[1] - 12.0, TOWER0[2]), (-118.0, -28.0, 45.0), (-142.0, -30.0, 41.0), (-168.0, -30.0, 40.0)],
    east=[BRIDGE["b"] + (4.5,), (40.0, -112.0, 8.0), (64.0, -138.0, 15.0), (50.0, -166.0, 22.0), (70.0, -192.0, 30.0), (58.0, -212.0, 37.0),
          (61.0, -227.0, 42.5)] + FG([(34, -90, 15.0), (27, -93.5, 15.0), (16.8, -92.5, 14.3), (12.6, -96, 13.3), (8.4, -97.5, 12.0),
                                      (4.6, -99, 11.2), (-1, -104, 10.5), (-6, -114, 10.5)]),
    enemy=FG([(34, -90, 15.0)]) + [(62.0, -262.0, 46.0), (110.0, -252.0, 44.0), (150.0, -238.0, 42.0), (200.0, -235.0, 42.0)],
    north=[(TOWER0[0] + 8.0, TOWER0[1] + 6.0, TOWER0[2]), (-66.0, 28.0, 42.0), (-40.0, 80.0, 34.0), (0.0, 130.0, 26.0), (B2X - 35.0, B2Y - 24.0, 19.0), (B2X - 3.5, B2Y, 15.0)],
    north_e=[(B2X + 3.5, B2Y, 15.0), (B2X + 28.0, B2Y, 21.0), (MINE_N[0] - 22.0, MINE_N[1] - 12.0, 27.5), (MINE_N[0] - 4.0, MINE_N[1] - 24.0, 30.5),
             (MINE_N[0] - 1.0, MINE_N[1] - 12.0, 30.5)],          # (on into the mine's floor: a cutting through the hillside)
    vale=[BRIDGE["b"] + (4.5,)] + S3([(14, -58, 5.0), (19, -50, 5.5), (24, -38, 6.5), (33, -24, 7.5), (47, -8, 9.0), (52, 14, 10.5),
                                      (54, 36, 12.5), (59, 50, 14.0), (62, 57, 14.0)]),
)
PATH_WIDTH = 2.6
SHOULDER = 0.75                                # a path's bank: metres of height a metre outwards (a block per 1.3 blocks), easing at the toe


def chaikin(pts, n=2):
    """A polyline with its corners rounded (each cut a quarter in, n times); the ends stay, and so does every leg's middle."""
    for _ in range(n):
        out = [pts[0]]
        for p, q in zip(pts[:-1], pts[1:]):
            out.append(tuple(0.75 * a + 0.25 * b for a, b in zip(p, q)))
            out.append(tuple(0.25 * a + 0.75 * b for a, b in zip(p, q)))
        out.append(pts[-1])
        pts = out
    return pts


STREAM = chaikin(STREAM)

# LANDINGS (the owner 2026-12-09, the north bridge: "this path should be smooth at this bridge"). A path used to climb
# from the bridge's very end at its leg's grade, and the rule that nothing stands up into a deck then cut its first
# 2.6 m back down to the deck: a lip of grade x 2.6 m where the cut stopped (62 cm at the north bridge's east end,
# 50 cm at the wooden bridge's east end, 88 to 100 cm at its west end: more than the 58 cm a unit steps, so troops
# stood there). Now a path that starts or ends on a bridge's end gets a node LANDING metres along at the deck's
# height: rounded, it lies level with the deck for five eighths of that (1.5 m) and eases into its climb, and the
# deck's rule leaves the walkways alone (playable()).
LANDING = 2.4


def landed(pts):
    """A path's nodes with a level landing at each end that stands on a bridge's end."""
    ends = [b[k] + (b["z"],) for b in (BRIDGE, BRIDGE2) for k in ("a", "b")]
    on = lambda p: any(math.hypot(p[0] - e[0], p[1] - e[1]) < 0.05 and abs(p[2] - e[2]) < 1e-6 for e in ends)
    pts = list(pts)
    for first in (True, False):
        (p, q) = (pts[0], pts[1]) if first else (pts[-1], pts[-2])
        L = math.hypot(q[0] - p[0], q[1] - p[1])
        if on(p) and L > LANDING * 2.0:
            node = (p[0] + (q[0] - p[0]) * LANDING / L, p[1] + (q[1] - p[1]) * LANDING / L, p[2])
            pts.insert(1 if first else len(pts) - 1, node)
    return pts

# ------------------------------------------------------------------ the building sites: flat pads (x, y, half x, half y, z, margin)
CASTLE0, CASTLE1 = (-230.0, -30.0), (240.0, -235.0)


COTTAGE = 2.0                                  # the hill's cottages (scenery) are this much larger than a farm's, to read from the camera


def _pad(x, y, hx, hy, z, margin):
    return T(x, y) + (hx, hy, TZ(z), margin)


PADS = dict(
    town0=(-215, -30, 55, 70, 40.0, 25.0), town1=(225, -235, 62, 55, 42.0, 25.0),
    tower0=(TOWER0[0], TOWER0[1], 8, 9, TOWER0[2], 5.0), tower1=(160, -240, 0, 0, 42.0, 0.0),
    cot_low=_pad(-9.5, -49.2, 8.5, 7.0, 8.0, 5.0), cot_mid=_pad(-11.6, -33.6, 8.5, 7.0, 13.0, 5.0), wheat=_pad(-4.6, -40.0, 11.0, 6.5, 11.5, 4.0),
    cot_left=_pad(-27.0, -42.0, 8.5, 7.0, 13.5, 5.0), cot_top=_pad(-28.4, -25.4, 8.5, 7.0, 18.5, 5.0),
    bridge_w=(BRIDGE["a"][0] - 1.2, BRIDGE["a"][1] + 0.9, 1.8, 1.8, 4.5, 2.0), bridge_e=(BRIDGE["b"][0] + 1.2, BRIDGE["b"][1] - 0.9, 1.8, 1.8, 4.5, 2.0),
    bridge2_w=(B2X - 5.5, B2Y, 1.8, 2.0, 15.0, 2.0), bridge2_e=(B2X + 5.5, B2Y, 1.8, 2.0, 15.0, 2.0),
    # FLATS: level ground to build on (besides the towns), each at the median of the ground it covers, kept clear of
    # trees and rocks: the valley floor's meadows (soft edges) and plateaus on the terraced village hill (walled edges)
    flat_n=(66.0, 210.0, 14.0, 11.0, 0.0, 8.0), flat_v=(78.0, 144.0, 12.0, 10.0, 0.0, 8.0), flat_e=(48.0, 48.0, 11.0, 9.0, 0.0, 8.0),
    flat_s=(-60.0, -174.0, 12.0, 10.0, 0.0, 8.0),
    flat_k1=(-96.0, -42.0, 11.0, 9.0, 0.0, 3.0), flat_k2=(12.0, -18.0, 10.0, 8.0, 0.0, 3.0), flat_k3=(-48.0, -90.0, 10.0, 8.0, 0.0, 3.0),
)
# the mines: (x, y, yaw, floor z, team): SM_MineCliff is 16 x 11 m, its mouth on -Y; the hill is drawn up round its back
# BEHIND THE BASE (the owner 2026-12-09: "the mine should be behind the base, just like it is from the opposite side.
# It keeps it balanced"): the player's mine stood 100 m north of its castle, beside the town; the enemy's 58 m behind
# its castle, on the side away from the foe. Now each side's mine is 58 m straight behind its castle, its mouth to
# the town, on the town's own level (no step between them), mounded into a crag at the map's edge.
MINES = dict(mine0=(-288.0, -30.0, 90.0, 40.0, 0), mine1=(298.0, -235.0, -90.0, 42.0, 1), mine_n=(MINE_N[0], MINE_N[1], 0.0, 30.5, "Neutral"))
# THE TOWNS' CHARACTER (the owner 2 Dec: "some character" on the flat towns): each pad keeps a clear core round the
# castle, the farms and the start and rally points (radius m); outside it the ground has low rises (a quarter or half
# slab) and dips (a quarter), worn lanes of path flush with the ground run from the castle to the farms and the ways
# out, and the mask scatters copses, lone trees, boulders, bushes and patches of tall grass and flowers. Landmarks
# stand at the pad's edge (layout()).
TOWNS = dict(
    town0=dict(core=[(-230.0, -30.0, 34.0), (-246.0, -82.0, 17.0), (-246.0, 22.0, 17.0), (-214.0, -30.0, 8.0), (-190.0, -34.0, 9.0)], seed=0,
               lanes=[[(-222.0, -30.0), (-200.0, -26.0), (-182.0, -31.0), (-160.0, -30.0)],          # east, to the crest's road
                      [(-232.0, -40.0), (-238.0, -58.0), (-244.0, -72.0)],                            # the south farm
                      [(-232.0, -20.0), (-238.0, 2.0), (-244.0, 12.0)],                               # the north farm
                      [(-226.0, -20.0), (-210.0, 4.0), (-188.0, 24.0)],                               # north-east, to the well
                      [(-238.0, -37.0), (-258.0, -39.0), (-277.0, -30.0)]]),                          # west, to the mine's mouth
    town1=dict(core=[(240.0, -235.0, 34.0), (262.0, -198.0, 17.0), (262.0, -274.0, 17.0), (224.0, -235.0, 8.0), (200.0, -231.0, 9.0)], seed=1,
               lanes=[[(232.0, -235.0), (215.0, -230.0), (196.0, -236.0), (165.0, -234.0)],          # west, to the enemy's road
                      [(246.0, -226.0), (253.0, -212.0), (260.0, -205.0)],
                      [(246.0, -244.0), (251.0, -259.0), (260.0, -267.0)],
                      [(248.0, -242.0), (268.0, -244.0), (287.0, -235.0)]]),                          # east, to the mine's mouth
)


def town_core(X, Y, t):
    """1 in a town's clear core, easing to 0 over 6 m outside it."""
    w = np.zeros(X.shape)
    for (cx, cy, r) in TOWNS[t]["core"]:
        w = np.maximum(w, 1.0 - smooth(np.hypot(X - cx, Y - cy) - r, 0.0, 6.0))
    return w

# ------------------------------------------------------------------ landforms: (x, y, rx, ry, height) added to the valley
BLOBS = [T(-30, -20) + (26 * K, 30 * K, 5.0 * K),          # the village hill
         T(95, 100) + (62 * K, 72 * K, 17.0 * K), T(160, 175) + (80 * K, 80 * K, 9.0 * K),      # the terraced hillside of the right, its ridge to the north-east
         T(-85, 150) + (95 * K, 60 * K, 8.0 * K), (-330.0, 40.0, 110.0, 260.0, 16.0),             # the ridge behind the village hill, the hills west of the town
         (330.0, -120.0, 90.0, 260.0, 14.0), (-200.0, -300.0, 150.0, 80.0, 12.0)]
ROCKS = [(MINE_N[0], MINE_N[1] + 27, 26, 10.0), (118, 55, 12, 6.0), (195, 40, 14, 7.0), (-90, -100, 8, 4.0), (-100, 40, 12, 6.0), (95, -85, 10, 5.0),
         (-302, -30, 22, 10.0), (312, -235, 22, 10.0), (-5, -5, 10, 5.0), (75, 170, 12, 6.0),
         (205, 140, 16, 8.0), (240, 235, 18, 9.0), (125, 110, 11, 6.0), (268, 150, 13, 7.0), (60, -30, 7, 3.5), (-30, -210, 7, 4.0)]


# ------------------------------------------------------------------ noise
def _hash(ix, iy, seed):
    n = (ix.astype(np.int64) * 374761393 + iy.astype(np.int64) * 668265263 + seed * 1442695041) & 0xFFFFFFFF
    n = ((n ^ (n >> 13)) * 1274126177) & 0xFFFFFFFF
    return ((n ^ (n >> 16)) & 0xFFFFFF) / float(0xFFFFFF)


def noise(X, Y, scale, seed):
    x, y = X / scale, Y / scale
    ix, iy = np.floor(x), np.floor(y)
    fx, fy = x - ix, y - iy
    sx, sy = fx * fx * (3 - 2 * fx), fy * fy * (3 - 2 * fy)
    a, b = _hash(ix, iy, seed), _hash(ix + 1, iy, seed)
    c, d = _hash(ix, iy + 1, seed), _hash(ix + 1, iy + 1, seed)
    return (a + (b - a) * sx) * (1 - sy) + (c + (d - c) * sx) * sy


def fbm(X, Y, scale, seed, octaves=4):
    v, amp, tot = 0.0, 1.0, 0.0
    for o in range(octaves):
        v = v + amp * noise(X, Y, scale / (2 ** o), seed + 17 * o)
        tot += amp
        amp *= 0.5
    return v / tot


def smooth(v, lo, hi):
    t = np.clip((v - lo) / (hi - lo), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def polyline(X, Y, pts):
    """-> (distance to the line, the third coordinate interpolated along it, the place along it in metres)"""
    best = np.full(X.shape, 1e9)
    val = np.zeros(X.shape)
    along = np.zeros(X.shape)
    s0 = 0.0
    for (p, q) in zip(pts[:-1], pts[1:]):
        dx, dy = q[0] - p[0], q[1] - p[1]
        L = math.hypot(dx, dy)
        t = np.clip(((X - p[0]) * dx + (Y - p[1]) * dy) / (L * L), 0.0, 1.0)
        d = np.hypot(X - (p[0] + t * dx), Y - (p[1] + t * dy))
        m = d < best
        best = np.where(m, d, best)
        val = np.where(m, p[2] + t * (q[2] - p[2]), val)
        along = np.where(m, s0 + t * L, along)
        s0 += L
    return best, val, along


def stream_width(along, X, Y):
    w = 2.6 + 1.1 * (fbm(X, Y, 30.0, 5, 2) - 0.5) * 2.0
    for (cx, cy, r, add) in (T(3.5, -61) + (22, 0.8), T(-9, -76) + (20, 2.2), T(38, 10) + (30, 2.0), T(-22, -112) + (26, 2.0)):
        w = w + add * np.exp(-((X - cx) ** 2 + (Y - cy) ** 2) / (r * r))
    return w


# ------------------------------------------------------------------ the ground everywhere (the playable square and the lands round it)
def macro(X, Y):
    D, ZW, along = polyline(X, Y, STREAM)
    ZW = np.floor(ZW * 2.0 + 0.5) / 2.0                       # pools at block heights, falls between
    side = smooth(D, 6.0, 60.0 * K)
    h = ZW + 1.0 + 11.5 * K * side
    for (cx, cy, rx, ry, a) in BLOBS:
        h = h + a * np.exp(-((X - cx) / rx) ** 2 - ((Y - cy) / ry) ** 2)
    # the highland of the east bank, where the camera stands and the enemy's town lies: a meadow that tilts up to the
    # east, and its brow (a line from under the camera to the north-east) from which the ground falls to the valley
    brow = ((X + 8.5) * -0.49 + (Y + 271.6) * 0.87)
    fg = 41.5 + 0.09 * np.clip(X, -60.0, 40.0) + 0.02 * np.clip(Y + 300.0, -40.0, 60.0) - 0.55 * np.maximum(brow, 0.0) - 0.05 * np.maximum(-brow - 120.0, 0.0)
    h = np.where(D > 14.0, np.maximum(h, np.minimum(fg, h + 60.0 * smooth(D, 14.0, 60.0))), h)
    R = np.hypot(X, Y)
    # beyond the map: ranges of wooded hills that rise to the north, where the mountains stand
    far = smooth(R, 420.0, 1100.0)
    ridge = 1.0 - np.abs(fbm(X + 0.3 * Y, Y * 2.2, 760.0, 31, 3) * 2.0 - 1.0)
    # (taller ridges, 105 m with a 40 m rise north, were tried on 2 Dec: they hid the snow range behind one wall)
    h = h + far * (4.0 + 62.0 * ridge ** 1.7 * (0.35 + 0.65 * smooth(Y, 200.0, 2400.0)) + 22.0 * smooth(Y, 900.0, 3400.0)) * smooth(D, 40.0, 400.0)
    h = h + side * (7.0 * (fbm(X, Y, 130.0, 2, 4) - 0.5) * 2.0 + 1.2 * (fbm(X, Y, 24.0, 3, 2) - 0.5) * 2.0)
    return h, D, ZW, along


# the snow range's peaks: (x, y, height, radius). Read off the reference: the highest a little left of the view's middle
# (picture x 594 of 1672), its shoulders either side, lower peaks out to the edges; each a sharp cone carved by ridges.
PEAKS = [(-600.0, 4650.0, 635.0, 1050.0), (-1000.0, 4300.0, 465.0, 700.0), (-280.0, 4800.0, 525.0, 800.0), (250.0, 4500.0, 470.0, 700.0),
         (800.0, 4700.0, 520.0, 800.0), (1450.0, 4500.0, 440.0, 750.0), (2100.0, 4750.0, 400.0, 800.0), (-1650.0, 4500.0, 390.0, 800.0),
         (-2350.0, 4300.0, 320.0, 750.0), (-3100.0, 4600.0, 365.0, 900.0), (2900.0, 4500.0, 320.0, 900.0)]


def mountains(X, Y):
    """The snow range of the north (blocks of 8 m): sharp peaks (PEAKS) carved by ridged noise over a low, ridged band,
    so the range rises out of the far hills as separate summits rather than one wall."""
    def ridged(scale, seed):
        v, amp, tot = 0.0, 1.0, 0.0
        for o in range(5):
            n = 1.0 - np.abs(noise(X, Y, scale / 2 ** o, seed + o * 7) * 2.0 - 1.0)
            v, tot, amp = v + amp * n * n, tot + amp, amp * 0.5
        return v / tot
    band = np.exp(-((Y - 4500.0) / 900.0) ** 2)
    r1, r2 = ridged(900.0, 71), ridged(260.0, 72)
    h = band * (30.0 + 150.0 * r1 ** 2.0 + 70.0 * r2 ** 1.5 * (0.4 + 0.6 * r1))
    for (px, py, H, rad) in PEAKS:
        d = np.hypot(X - px, (Y - py) * 1.15) / rad
        cone = np.clip(1.0 - d, 0.0, 1.0) ** 1.35
        h = np.maximum(h, H * cone * (0.62 + 0.38 * r2) * (0.8 + 0.2 * r1))
    return h * smooth(Y, 3000.0, 3600.0) + 30.0


def pad_weight(X, Y, cx, cy, hx, hy, margin):
    d = np.maximum(np.abs(X - cx) - hx, np.abs(Y - cy) - hy)
    return 1.0 - smooth(d, 0.0, max(margin, 1e-3))


def mine_frame(x, y, yaw):
    a = math.radians(yaw)
    return (math.cos(a), math.sin(a)), (-math.sin(a), math.cos(a))      # the mesh's +X and +Y in the world


def playable():
    n = int(2 * HALF / CELL)
    xs = -HALF + CELL * (np.arange(n) + 0.5)
    X, Y = np.meshgrid(xs, xs)
    h, D, ZW, along = macro(X, Y)
    mat = np.full(X.shape, GRASS, np.uint8)

    # terraces: the village knoll in walls of 2.5 m, the right hill's grass fields in banks of 1.5 m
    kx, ky = T(-20, -38)
    knoll = np.exp(-((X - kx) / (22.0 * K)) ** 2 - ((Y - ky) / (24.0 * K)) ** 2)
    k = smooth(knoll, 0.25, 0.5)
    q = (h - 0.5) / 5.0                                        # a terrace 5 m: a bench, a bank of 2.5 m, a wall of 2.5 m
    walled = noise(X, Y, 34.0, 15) > 0.52
    h = h * (1 - k) + (np.floor(q) * 5.0 + 0.5 + np.where(walled, 2.5 * smooth(q % 1.0, 0.42, 0.8) + 2.5 * (q % 1.0 > 0.8), 5.0 * smooth(q % 1.0, 0.4, 1.0))) * k
    fx_, fy_ = T(64, 56)
    fields = np.exp(-((X - fx_) / (50.0 * K)) ** 2 - ((Y - fy_) / (56.0 * K)) ** 2)
    f = smooth(fields, 0.3, 0.55) * smooth(D, 30.0, 70.0)
    h = h * (1 - f) + (np.floor(h / 1.5) * 1.5 + 1.5 * smooth(h / 1.5 % 1.0, 0.8, 1.0)) * f

    # rock outcrops: blocky crags, stone on top
    rock = np.zeros(X.shape)
    for (cx, cy, r, a) in ROCKS:
        d = np.hypot(X - cx, Y - cy) / r
        bump = np.clip(1.25 - d - 0.5 * noise(X, Y, 3.0, int(cx * 7 + cy)), 0.0, 1.0)
        bump = np.floor(bump * 4.0) / 4.0
        h = h + a * bump
        rock = np.maximum(rock, (bump > 0.0) * 1.0)

    # GENTLE GROUND (the owner 2 Dec: the gentle slopes read as step lines): where the land is gentle (under about a
    # quarter slab in two blocks) its small ripples are smoothed out, so its slab steps run in long, clean lines far
    # apart instead of short jagged ones. The terraces, the fields' banks, the crags and the stream's ravine keep their
    # shape; the flats take their heights from the ground as it was, so nothing that stands on them moves.
    h_raw = h
    hs = blur(h, 6.0)                                          # (sigma 3 m)
    gy, gx = np.gradient(hs, CELL)
    keep = np.maximum.reduce([smooth(k, 0.02, 0.2), smooth(f, 0.02, 0.2), smooth(blur((rock > 0) * 1.0, 4.0), 0.0, 0.15), 1.0 - smooth(D - stream_width(along, X, Y), 4.0, 12.0)])
    gentle = (1.0 - smooth(np.hypot(gx, gy), 0.10, 0.17)) * (1.0 - keep)
    h = h + gentle * (hs - h)

    # the old mine's site (north of the player's town, till 2026-12-09): with the mine, its floor and its crag gone, a
    # straight scarp of 3 to 4 m showed there (the stream's level steps where the nearest leg of the stream changes, far
    # from the stream); the ground is eased over it, so the site is a wooded hillside like the land round it
    heal = smooth(np.exp(-((X + 236.0) / 44.0) ** 2 - ((Y - 66.0) / 32.0) ** 2), 0.25, 0.7)
    h = h + heal * (blur(h, 16.0) - h)

    # the flats
    padz = {}
    pads_w = np.zeros(X.shape)
    for name, (cx, cy, hx, hy, z, margin) in PADS.items():
        if hx <= 0:
            continue
        if name.startswith(("cot_", "wheat")):                 # (the hill's village sits at the terrace it finds)
            z = float(np.round(np.median(h_raw[(np.abs(X - cx) < hx) & (np.abs(Y - cy) < hy)]) * 2.0) / 2.0)
        elif name.startswith("flat_"):                         # (a flat: the median of its ground, on a quarter slab)
            z = float(slabs(np.median(h_raw[(np.abs(X - cx) < hx) & (np.abs(Y - cy) < hy)])))
        padz[name] = z
        w = pad_weight(X, Y, cx, cy, hx, hy, margin)
        h = h * (1 - w) + z * w
        pads_w = np.maximum(pads_w, w)
        rock = rock * (1 - (w > 0.5))
    # the towns' low relief: rises of a quarter and a half slab, dips of a quarter, in broad shapes outside the core
    # (every plate stays within the 30 cm of VLBuild::LevelTolerance of its neighbours' middle almost everywhere)
    tcore = np.zeros(X.shape)
    tin = np.zeros(X.shape)
    trim = np.zeros(X.shape)                                     # (the pad's outer band: where boulders may lie, out of the way)
    for t, T_ in TOWNS.items():
        cx, cy, hx, hy, z, margin = PADS[t]
        inner = pad_weight(X, Y, cx, cy, hx - 5.0, hy - 5.0, 6.0)
        core = town_core(X, Y, t)
        n = fbm(X, Y, 26.0, 171 + T_["seed"], 2)
        q = (n > 0.58) * 1.0 + (n > 0.7) * 1.0 - (n < 0.33) * 1.0
        h = h + inner * (1.0 - (core > 0.02)) * SLAB * q
        tcore = np.maximum(tcore, core * (inner > 0))
        tin = np.maximum(tin, inner)
        trim = np.maximum(trim, inner * (1.0 - pad_weight(X, Y, cx, cy, hx - 20.0, hy - 20.0, 3.0)))
    mine_mask = np.zeros(X.shape, bool)
    for name, (cx, cy, yaw, z, team) in MINES.items():
        (ex, ey), (fx, fy) = mine_frame(cx, cy, yaw)
        u, v = (X - cx) * ex + (Y - cy) * ey, (X - cx) * fx + (Y - cy) * fy       # v < 0: in front of the mouth
        w = pad_weight(u, v, 0.0, -5.0, 9.5, 11.5, 5.0)
        h = h * (1 - w) + z * w
        back = (1.0 - smooth(np.maximum(np.abs(u) - 8.0, np.abs(v - 1.0) - 6.5), 0.0, 9.0)) * (v > -5.4)
        back = np.where((np.abs(u) < 8.0) & (np.abs(v) < 5.5), 0.0, back)       # the mine itself stands on its floor
        h = np.where(back > 0.02, np.maximum(h, z + 8.0 * np.floor(back * 5.0 + 0.5 * noise(X, Y, 2.5, 9)) / 5.0), h)
        rock = np.where(back > 0.55, 1.0, rock)
        mine_mask |= (np.abs(u) < 10.0) & (v > -18.0) & (v < 7.0)

    # the stream's bed and its ravine
    W = stream_width(along, X, Y)
    bed = D < W
    bank = (D < W + 3.2) & ~bed
    # (10 Dec 2026, the map refresh: the Vale takes the second generation's water and its wading, Docs/UE59/MAP_REFRESH.md.
    # The bed follows the wading contract of Docs/UE59/WATER_GEN2.md: 25 cm at the water's edge, 75 cm in the middle, on
    # quarter slabs; the bank's lip stands 25 cm over the water for its first half metre, so a unit steps 50 cm into the
    # stream, and eases up to the bank as it was within 2 m. Before: 50 cm and 1 m deep under a bank that stood 0.7 to
    # 2 m over the water at its very edge: a wall, and a middle too deep to wade.)
    e_ = D - W
    old_bank = np.maximum(ZW + 0.5, np.minimum(h, ZW + 0.5 + e_ * 0.9 + 1.4 * noise(X, Y, 1.6, 12)))
    h = np.where(bank, ZW + 0.25 + (old_bank - (ZW + 0.25)) * smooth(e_, 0.5, 2.0), h)
    h = np.where(bed, ZW - np.round((0.25 + 0.5 * smooth(1.0 - D / np.maximum(W, 1e-3), 0.12, 0.5)) / SLAB) * SLAB, h)

    # the paths. EMBANKMENTS (the owner 2 Dec: the raised path was "too slim ... have the edges taper off gradually to
    # the ground"): the walkway keeps its width; beyond its edge the ground may differ from the path's height by at most
    # SHOULDER metres a metre outwards (a raised path stands on a bank, a cut path has its sides sloped back), eased into
    # the natural ground at the toe (a soft clamp). Every path gets it. The flats, the towns, the mines and the stream
    # keep their ground, and a path's walkway is never cut by a later path's bank.
    pathd = np.full(X.shape, 1e9)
    steep = np.zeros(X.shape, bool)
    walkway = np.zeros(X.shape, bool)
    hold = np.maximum.reduce([pads_w, mine_mask * 1.0, (D < W + 1.0) * 1.0])
    for name, pts in PATHS.items():
        pts = chaikin(landed(pts))
        d, z, s = polyline(X, Y, pts)
        e = d - PATH_WIDTH * 0.5                                 # outwards from the walkway's edge
        core = (e <= 0.0) & ~bed
        lim = np.maximum(e, 0.0) * SHOULDER + 1e-3
        dz = h - z
        bank_h = z + lim * np.tanh(dz / lim)
        reach = 1.0 - smooth(e - np.abs(dz) / SHOULDER, 4.0, 14.0)      # (fading out where the bank no longer matters, with no seam)
        apply = ~core & ~walkway
        h = np.where(apply, h + reach * (1.0 - hold) * (bank_h - h), h)
        h = np.where(core, z, h)
        walkway |= core
        pathd = np.minimum(pathd, d)
        grade = np.zeros(X.shape)
        s0 = 0.0
        for (p, q) in zip(pts[:-1], pts[1:]):
            L = math.hypot(q[0] - p[0], q[1] - p[1])
            grade = np.where((s >= s0) & (s <= s0 + L), abs(q[2] - p[2]) / L, grade)
            s0 += L
        steep |= (d < PATH_WIDTH * 0.5) & (grade > 0.3)
    on_path = (pathd < PATH_WIDTH * 0.5) & ~bed
    laned = np.full(X.shape, 1e9)                                # the towns' worn lanes: path flush with the ground, ragged
    for t, T_ in TOWNS.items():
        for pts in T_["lanes"]:
            d, _, _ = polyline(X, Y, chaikin([p + (0.0,) for p in pts]))
            laned = np.minimum(laned, d)
    lane = laned < 0.95 + 0.45 * noise(X, Y, 1.7, 161)
    for b in (BRIDGE, BRIDGE2):                                  # nothing stands up into a bridge's deck
        (ax, ay), (bx, by) = b["a"], b["b"]
        d, _, _ = polyline(X, Y, [(ax, ay, 0), (bx, by, 0)])
        h = np.where((d < 2.6) & (h > b["z"]) & ~walkway, b["z"], h)       # (not a walkway: it leaves the deck on its own landing)

    # gentle ground steps in eighth slabs (6.25 cm): its step lines lie twice as close and cast half the shadow, so the
    # slope reads as a soft grain rather than dark stripes; everywhere else block, half and quarter slab as before
    gy, gx = np.gradient(h, CELL)
    fine = blur(np.hypot(gx, gy), 2.0) < 0.125
    h = np.where(fine, np.round(h / (SLAB / 2.0)) * (SLAB / 2.0), slabs(h))
    # surfaces
    gy, gx = np.gradient(h, CELL)
    slope = np.hypot(gx, gy)
    mat[rock > 0] = STONE
    mat[(rock > 0) & (noise(X, Y, 2.0, 44) > 0.62)] = MOSSY
    mat[bank & (noise(X, Y, 1.3, 21) > 0.68)] = STONE
    mat[bank & (noise(X, Y, 1.3, 22) > 0.84)] = MOSSY
    mat[bed] = GRAVEL
    mat[bed & (noise(X, Y, 1.1, 23) > 0.8)] = STONE
    mat[on_path] = PATH
    mat[on_path & steep] = STONE                                # the steps
    mat[lane & (mat == GRASS)] = PATH
    pathd = np.minimum(pathd, laned + 0.3)                      # (nothing grows on a lane)
    for name in ("wheat",):
        cx, cy, hx, hy, z, _ = PADS[name]
        mat[(np.abs(X - cx) < hx - 0.5) & (np.abs(Y - cy) < hy - 0.5)] = DIRT
    for b in (BRIDGE, BRIDGE2):
        for (px, py) in (b["a"], b["b"]):
            mat[np.hypot(X - px, Y - py) < 1.6] = COBBLE

    # the water: its level over the bed
    water = np.where(bed, ZW, np.nan)

    # grass tints (0..3) in patches, sunnier on the open meadows
    tint = np.clip((fbm(X, Y, 26.0, 51, 3) - 0.28) * 4.6, 0, 3.999).astype(np.uint8)
    tint = np.where(tin > 0.5, np.clip((fbm(X, Y, 15.0, 57, 3) - 0.3) * 7.0 + 0.4, 0, 3.999), tint).astype(np.uint8)     # (the towns: livelier patches)

    # what grows where
    town = np.zeros(X.shape)
    for name in ("town0", "town1"):
        cx, cy, hx, hy, z, margin = PADS[name]
        town = np.maximum(town, pad_weight(X, Y, cx, cy, hx + 2, hy + 2, 6.0))
    site = np.zeros(X.shape)
    for name, (cx, cy, hx, hy, z, margin) in PADS.items():
        if not name.startswith("town") and hx > 0:
            site = np.maximum(site, pad_weight(X, Y, cx, cy, hx + 1.5, hy + 1.5, 1.5))
    brow = ((X + 8.5) * -0.49 + (Y + 271.6) * 0.87)
    meadow = 0.62 * (1 - smooth(np.hypot(X - 20.0, Y + 280.0), 60.0, 86.0)) * (1 - smooth(brow, 22.0, 38.0)) * (D > W)       # the flower meadow of the camera's highland
    lea = (1 - smooth(np.maximum.reduce([X - 130.0, Y + 96.0, -262.0 - Y]), -30.0, 10.0)) * (X > -40.0) * smooth(D - W, 0.0, 8.0) * 0.62    # open ground down to the bridge
    open_field = f * (fbm(X, Y, 70.0, 61, 2) > 0.3) * ((h % 9.0) < 7.8)
    tint = np.where(open_field > 0.5, 3, tint).astype(np.uint8)
    vale = np.exp(-(np.maximum(D - W, 0) / 16.0) ** 2) * smooth(Y, -262, -230) * (1 - smooth(Y, -60, -20))      # the flowery banks upstream
    # FEATHERED EDGES (the owner 2 Dec: the cover stopped "on a hard, clean line"): the open lands' clearing is blurred
    # over some 8 to 15 m and broken by noise, so woods thin out into scattered trees and the cover fades out in an
    # irregular fringe with strays beyond; the hard edges stay at the walkways, the water, the flats, the mines and the towns
    hard = np.maximum.reduce([town, site, mine_mask * 1.0, (pathd < 2.6) * 1.0, (D < W + 1.2) * 1.0])
    soft = np.maximum.reduce([smooth(meadow, 0.1, 0.3), open_field * 0.92, lea, k * 0.62, vale * 0.6])
    soft = np.clip(blur(soft, 10.0) * (0.7 + 0.6 * noise(X, Y, 7.0, 141)), 0.0, 1.0)
    clear = np.maximum(hard, soft)
    cluster = smooth(fbm(X, Y, 52.0, 81, 3) + 0.08 * (noise(X, Y, 9.0, 142) - 0.5), 0.43, 0.65)      # woods and glades (more glades: crowns, not a carpet)
    stray = (noise(X, Y, 3.0, 151) > 0.94) * 0.35 * (meadow < 0.3)                  # a lone tree out in the open now and then
    trees = np.clip(np.maximum((0.03 + 0.97 * cluster) * (1.0 - soft) ** 2, stray) * (slope < 2.1) * (rock < 0.5), 0, 1)     # (the fringe thins fast: as many trees as before)
    trees = np.where(hard > 0.5, 0.0, trees)
    # the towns: copses and lone trees, boulders, bushes outside the core, off the lanes
    tfree = tin * (1.0 - tcore) * (laned > 3.0) * (mat == GRASS)
    trees = np.maximum(trees, tfree * np.maximum(smooth(noise(X, Y, 13.0, 181), 0.74, 0.8) * 0.7, (noise(X, Y, 3.5, 182) > 0.94) * 0.5))
    flowers = np.clip(np.maximum.reduce([meadow, vale * 0.42, np.exp(-(np.maximum(D - W, 0) / 7.0) ** 2) * 0.36, k * 0.31, town * 0.29, open_field * 0.29]) * (mat == GRASS) * (site < 0.6), 0, 1)
    rocks = np.clip(np.maximum.reduce([(bank | (D < W + 7.0)) * 0.9 * (noise(X, Y, 5.0, 91) > 0.55), (rock > 0) * 0.35, 0.05 * (noise(X, Y, 40.0, 92) > 0.6)])
                    * (pathd > 2.2) * (town < 0.3) * (site < 0.3) * ~bed * ~mine_mask, 0, 1)
    rocks = np.maximum(rocks, tfree * trim * (noise(X, Y, 8.0, 183) > 0.78) * 0.75)     # (boulders are not cleared by builders: the pad's rim only)
    bushes = np.clip((0.25 * (1 - clear) + 0.5 * k * (site < 0.3) + 0.35 * vale) * (pathd > 2.0) * (mat == GRASS), 0, 1)
    bushes = np.maximum(bushes, tfree * smooth(noise(X, Y, 6.0, 184), 0.66, 0.76) * 0.7)
    cover = ground_cover(X, Y, flowers, pathd, D, W, trees, mat, site, bed, tfree, tcore)
    stream = [[round(float(v), 2) for v in p] for p in STREAM if abs(p[0]) < HALF + 40 and abs(p[1]) < HALF + 40]
    return dict(skirt=8.0, stream=stream, padz=padz, xs=xs, X=X, Y=Y, h=h, mat=mat, tint=tint, water=water, D=D, W=W, bed=bed, trees=trees, flowers=flowers, rocks=rocks,
                bushes=bushes, pathd=pathd, slope=slope, cover=cover)


# GROUND COVER (the owner 2 Dec: "tall grass, grass, and flowers, not flowers and then grass ... significantly fewer
# flowers ... everything should be reduced"). The PCG's old plants (a flower mix with a tuft in thirteen) came from
# the mask's G at COVER_P points a square metre; where they grew, the cover is now some 45 % of their number: short
# tufts 60 %, tall grass 30 %, flowers 10 % (about 5 % of the old flowers), the flowers in small patches, the tall grass
# also along the edges (paths' banks and fences, the stream's banks, the woods' rims), and a thin sprinkle of short
# grass over the open grass everywhere. T_ValleyCover: R short grass, G tall grass, B flowers. A channel holds the
# share f of a kind's PCG points kept, as v = COVER_KEEP / (1 - f) (the graph keeps a point when v x noise > COVER_KEEP).
COVER_P = dict(grass=1.2, tall=0.8, flowers=0.6)               # the PCG kinds' points a square metre (valley_forest.py)
COVER_KEEP = 0.25


def ground_cover(X, Y, old, pathd, D, W, trees, mat, site, bed, tfree, tcore):
    d_old = 1.4 * np.clip(1.0 - COVER_KEEP / np.maximum(old, 1e-6), 0.0, None)          # the old plants a square metre
    ok = (mat == GRASS) & (site < 0.6) & ~bed & (pathd > PATH_WIDTH * 0.5 + 0.2)
    open_ = np.clip(1.0 - 2.0 * trees, 0.0, 1.0)
    e = pathd - PATH_WIDTH * 0.5
    edge = np.maximum.reduce([np.exp(-((e - 1.2) / 1.0) ** 2),                            # a path's bank and its fence
                              np.exp(-(np.maximum(D - W - 1.0, 0.0) / 2.0) ** 2) * (D > W),  # the stream's banks
                              smooth(trees, 0.08, 0.25) * (1.0 - smooth(trees, 0.45, 0.7))])  # the woods' rim, round the trees' feet
    patch = smooth(noise(X, Y, 6.0, 131) * 0.7 + noise(X, Y, 2.2, 132) * 0.3, 0.6, 0.72)
    d_old = blur(d_old, 10.0) * (0.45 + 1.1 * noise(X, Y, 6.0, 135))                        # (feathered: a fringe of 8 to 15 m, broken up)
    town_patch = tfree * smooth(noise(X, Y, 9.0, 136), 0.62, 0.72)
    dens = dict(grass=0.27 * d_old + 0.03 * open_,
                tall=0.135 * d_old * (1.0 - tcore) + 0.035 * edge + 0.12 * town_patch + 0.05 * (noise(X, Y, 2.0, 137) > 0.93) * open_,
                flowers=(0.045 * d_old * patch / 0.16 + 0.006 * (noise(X, Y, 2.5, 138) > 0.9) + 0.05 * town_patch * patch / 0.16) * (1.0 - tcore))
    out = {}
    for kind, dn in dens.items():
        f = np.clip(dn * ok / COVER_P[kind], 0.0, 0.75)
        out[kind] = np.where(f > 0.004, COVER_KEEP / (1.0 - f), 0.0)
        out[kind + "_n"] = float((f * COVER_P[kind]).sum() * CELL * CELL)
    out["old_n"] = float((d_old * CELL * CELL).sum())
    out["old_flowers_n"] = out["old_n"] * 12.0 / 13.0
    return out


# ------------------------------------------------------------------ the lands round the map (scenery: no collision)
def canopy(X, Y, h, cell, seed, where, spacing, crown_r, crown_h, lift):
    """A forest made of the ground itself: crowns as blocky domes on the heightfield, for the hills too far to stand trees on."""
    rng = np.random.default_rng(seed)
    top = h.copy()
    leaf = np.zeros(h.shape, bool)
    n = h.shape[0]
    r = int(math.ceil(crown_r * 1.3 / cell))
    oy, ox = np.mgrid[-r:r + 1, -r:r + 1]
    x0, y0 = X[0, 0], Y[0, 0]
    gx = np.arange(X.min(), X.max(), spacing)
    for cy in np.arange(Y.min(), Y.max(), spacing):
        for cx in gx:
            px, py = cx + rng.uniform(0, spacing), cy + rng.uniform(0, spacing)
            i, j = int((px - x0) / cell), int((py - y0) / cell)
            if not (r <= i < n - r and r <= j < h.shape[0] - r) or not where[j, i]:
                continue
            s = rng.uniform(0.75, 1.3)
            d = np.hypot(ox, oy) * cell / (crown_r * s)
            dome = h[j, i] + lift * s + crown_h * s * np.where(d < 0.58, 1.0, 0.55)
            sl = (slice(j - r, j + r + 1), slice(i - r, i + r + 1))
            m = (d < 1.0) & (dome > top[sl])
            top[sl] = np.where(m, dome, top[sl])
            leaf[sl] |= m
    return top, leaf


# THE RING OF CROWNS (10 Dec 2026, the map refresh: Docs/UE59/MAP_REFRESH.md). The woods round the map were crowns as
# flat-topped blocks near it and, beyond, a lumpy blanket of leaves 2 m over the ground: from the wide views a green
# sheet with the playable square a hole in it. Lanternwick Falls' plan (valley2_plan.crowns, ring) made every crown a
# rounded dome of slabs, many small and a few large, out to the ring's edge, and shaded the leaves from the gaps to the
# tops as the map's real trees shade themselves; that is brought here. Where the woods stand is the Vale's own (its
# meadows and glades round the map are kept), and so is which column is in which ring (no mesh is added or goes).
LEAF_SHADES = np.array([(0.29, 0.385, 0.38), (0.44, 0.556, 0.53), (0.57, 0.706, 0.665), (0.71, 0.856, 0.78)], np.float32)
EDGE_FADE = 110.0                              # m beyond the map's side over which the ring's woods close up (ring())


def crowns(X, Y, h, cell, seed, where, spacing, crown_r, crown_h, lift):
    """The forest beyond the map as the ground itself: every crown a dome of slabs, many small and a few large
    (valley2_plan.crowns)."""
    rng = np.random.default_rng(seed)
    top = h.copy()
    leaf = np.zeros(h.shape, bool)
    ny, nx = h.shape
    r = int(math.ceil(crown_r * 1.5 / cell))
    oy, ox = np.mgrid[-r:r + 1, -r:r + 1]
    x0, y0 = X[0, 0], Y[0, 0]
    for cy in np.arange(Y.min(), Y.max(), spacing):
        for cx in np.arange(X.min(), X.max(), spacing):
            px, py = cx + rng.uniform(0, spacing), cy + rng.uniform(0, spacing)
            s = 0.7 + 0.8 * rng.uniform() ** 2.2
            i, j = int((px - x0) / cell), int((py - y0) / cell)
            if not (r <= i < nx - r and r <= j < ny - r) or not where[j, i]:
                continue
            d = np.hypot(ox, oy) * cell / (crown_r * s)
            dome = h[j, i] + lift * s + crown_h * s * np.clip(1.0 - d * d, 0.0, 1.0) ** 0.55
            sl = (slice(j - r, j + r + 1), slice(i - r, i + r + 1))
            m = (d < 1.0) & (dome > top[sl])
            top[sl] = np.where(m, dome, top[sl])
            leaf[sl] |= m
    return top, leaf


def detail_zone(X, Y):
    """Where the lands round the map stand trees one by one: a band round the playable square and the hero view's sector."""
    band = (np.abs(X) < HALF + 50.0) & (np.abs(Y) < HALF + 50.0)
    sector = (Y > HALF - 4.0) & (np.abs(X - CAM.POS[0]) < 0.5 * (Y - CAM.POS[1]) + 30.0)
    return band | sector


def blanket(X, Y, h, wood, scale, step, amp, lift):
    """A wood too far to tell its trees apart: the ground lifted to the crowns' height, lumpy, leaves on top."""
    lump = np.floor(amp * noise(X, Y, scale, 97) / step + 0.5) * step
    return np.where(wood, h + lift + lump, h)


def ring():
    """The hills round the map out to 760 m. Near the map and in the hero view's sector blocks of 1 m with every crown
    a dome (ring 1); the rest blocks of 2 m with larger crowns, domes too (ring 2: a lumpy blanket of leaves until the
    map refresh of 10 Dec 2026). The playable square is cut out."""
    out = []
    xs2 = -760.0 + 2.0 * (np.arange(760) + 0.5)
    X2, Y2 = np.meshgrid(xs2, xs2)
    zone2 = detail_zone(X2, Y2)                                # (on the 2 m grid: ring 1 takes it cell for cell, so no column is in both or neither)
    for cell in (1.0, 2.0):
        half = 760.0
        n = int(2 * half / cell)
        xs = -half + cell * (np.arange(n) + 0.5)
        X, Y = np.meshgrid(xs, xs)
        h, D, ZW, along = macro(X, Y)
        W = stream_width(along, X, Y) + 0.5
        bed = D < W
        h = np.where(bed, ZW - 0.5, h)
        mat = np.full(X.shape, GRASS, np.uint8)
        mat[bed] = GRAVEL
        inside = (np.abs(X) < HALF) & (np.abs(Y) < HALF)
        zone = zone2 if cell == 2.0 else np.repeat(np.repeat(zone2, 2, axis=0), 2, axis=1)
        wood = (D > W + 4.0) & ~inside & (fbm(X, Y, 120.0, 83, 3) > 0.26)
        # THE WOODS' EDGE (10 Dec 2026): the forest stood as a wall on the playable square's very sides, beside open
        # meadows: a rectangle from the wide views and a straight hedge from the map's own cameras. For its first
        # EDGE_FADE metres the ring carries on the map's own woods and glades (playable()'s cluster noise, read beyond
        # the square): where the map is open at its side the crowns start thin and close up outwards, where it is
        # wooded they stand from the side on. A crown is kept by its cell's hash, so the two rings thin alike.
        out_m = np.maximum(np.abs(X), np.abs(Y)) - HALF
        own = smooth(fbm(X, Y, 52.0, 81, 3) + 0.08 * (noise(X, Y, 9.0, 142) - 0.5), 0.43, 0.65)
        keep = np.maximum(0.12 + 0.88 * own, smooth(out_m, 0.25 * EDGE_FADE, EDGE_FADE))
        thin = _hash(np.floor(X / cell), np.floor(Y / cell), 271) < keep
        wood &= thin
        if cell == 1.0:
            lift_, ch_ = 3.2, 4.6
            top, leaf = crowns(X, Y, h, cell, 7, wood & zone, 4.6, 3.3, ch_, lift_)
            hole = inside | ~zone
        else:
            lift_, ch_ = 3.4, 5.6
            top, leaf = crowns(X, Y, h, cell, 8, (wood | ((np.hypot(X, Y) > 480.0) & thin)) & ~zone, 6.6, 5.0, ch_, lift_)
            hole = zone
        mat[leaf] = LEAVES
        top = slabs(top, cell)
        # the crowns' shade (LEAF_SHADES): dark between the crowns, light on their tops, a crown a little lighter or
        # darker than the next; the grass between the woods keeps its own tints
        rise = (top - h) / (lift_ + 0.8 * ch_)
        shade = np.clip(4.0 * np.clip(rise - 0.42, 0.0, 1.0) / 0.58 + 1.4 * (noise(X, Y, 7.0, 262) - 0.5) + 0.6 * (_hash(np.floor(X / cell), np.floor(Y / cell), 263) - 0.5), 0, 3.999).astype(np.uint8)
        tint = np.where(leaf, shade, np.clip((fbm(X, Y, 30.0, 52, 3) - 0.25) * 4.6, 0, 3.999).astype(np.uint8))
        water = np.where(bed & ~inside, ZW, np.nan)
        out.append(dict(xs=xs, X=X, Y=Y, h=top, mat=mat, tint=tint, water=water, hole=hole, cell=cell, shade_leaves=True, shades=LEAF_SHADES))
    return out


def far():
    """The far hills, blocks of 6 m under the leaf blanket: 2.2 km to the west, east and north, 1 km behind the camera."""
    cell = 8.0
    xs = -3600.0 + cell * (np.arange(900) + 0.5)
    ys = -1200.0 + cell * (np.arange(560) + 0.5)
    X, Y = np.meshgrid(xs, ys)
    h, D, ZW, along = macro(X, Y)
    inside = (np.abs(X) < 760.0) & (np.abs(Y) < 760.0)              # (the ring's square exactly)
    wood = (D > 16.0) & (fbm(X, Y, 300.0, 84, 3) > 0.08)
    top = blanket(X, Y, h, wood, 30.0, 2.0, 8.0, 5.0)
    mat = np.full(X.shape, GRASS, np.uint8)
    mat[wood] = FARLEAF
    top = slabs(top, cell)
    return dict(xs=xs, ys=ys, X=X, Y=Y, h=top, mat=mat, tint=relief(h, cell, 2.6), shade_all=True, water=np.full(X.shape, np.nan), hole=inside, cell=cell)


def relief(h, cell, gain=1.5):
    """Shade levels 0..3 of far ground from its slope towards the sun (the south-east): the far lands cast no shadows."""
    gy, gx = np.gradient(h, cell)
    lit = -0.5 * gx + 0.87 * gy
    return np.clip(1.9 + gain * lit, 0, 3.999).astype(np.uint8)


def range_():
    """The snow mountains: blocks of 8 m (heights in quarters of them), 3 to 5.9 km north, peaks 550 m over the valley;
    snow above the snowline and on the gentler ground a little below it, the steep faces bare rock."""
    cell = 8.0
    xs = -4000.0 + cell * (np.arange(1000) + 0.5)
    ys = 3000.0 + cell * (np.arange(360) + 0.5)
    X, Y = np.meshgrid(xs, ys)
    h = slabs(mountains(X, Y), cell)
    mat = np.full(X.shape, STONE, np.uint8)
    gy, gx = np.gradient(h, cell)
    steep = np.hypot(gx, gy)
    snowline = 250.0 + 110.0 * (fbm(X, Y, 220.0, 77, 3) - 0.5)
    mat[(h > snowline) & (steep < 1.6)] = SNOW
    mat[(h > snowline - 70.0) & (steep < 0.55)] = SNOW
    return dict(xs=xs, ys=ys, X=X, Y=Y, h=h, mat=mat, tint=relief(h, cell, 3.2), shade_all=True, water=np.full(X.shape, np.nan), hole=np.zeros(X.shape, bool), cell=cell)


# ------------------------------------------------------------------ the block mesher
SHADES = np.array([(0.40, 0.50, 0.72), (0.60, 0.69, 0.86), (0.82, 0.88, 0.96), (1.0, 1.0, 1.0)], np.float32)                  # far ground: shade to sun
WALL = np.float32((0.80, 0.85, 0.94))                    # the stone of walls and cliffs, cooler than the buildings'
TINTS = np.array([(0.56, 0.78, 0.50), (0.64, 0.84, 0.54), (0.72, 0.90, 0.56), (0.80, 0.92, 0.52)], np.float32)   # grass: shade to sun
NORMALS = {"+x": (1, 0, 0), "-x": (-1, 0, 0), "+y": (0, 1, 0), "-y": (0, -1, 0)}


def _runs(key):
    """Run-length encode a 1D key array: (start, end) pairs of equal keys, key < 0 skipped."""
    if len(key) == 0:
        return []
    cut = np.flatnonzero(np.diff(key)) + 1
    starts = np.concatenate([[0], cut])
    ends = np.concatenate([cut, [len(key)]])
    return [(int(a), int(b)) for a, b in zip(starts, ends) if key[a] >= 0]


class Quads:
    def __init__(self):
        self.q = {}                                   # slot -> [verts(4x3), normal(3), uv(4x2), col(4x3)] lists

    def add(self, slot, p, nrm, uv, col):
        self.q.setdefault(slot, []).append((p, nrm, uv, col))


def mesh_chunk(G, i0, i1, j0, j1, stone_drop=4, sides=True, zfloor=None):
    """The visible faces of the columns [j0:j1, i0:i1] of G (heights G['h'], cell size, hole = columns left out)."""
    h, mat, tint = G["h"], G["mat"], G["tint"]
    cell = G.get("cell", CELL)
    xs = G["xs"]
    ys = G.get("ys", xs)
    hole = G.get("hole")
    Q = Quads()
    ny, nx = h.shape
    x_lo = xs[0] - cell * 0.5
    y_lo = ys[0] - cell * 0.5

    shade_all = bool(G.get("shade_all"))
    # (shade_leaves, shades: a grid whose leaves alone are shaded by its tint, from its own ramp: the Vale's ring of
    # crowns. Without them nothing changes: valley2_plan swaps SHADES itself while it meshes its rings)
    shade_leaves = bool(G.get("shade_leaves"))
    shades = G["shades"] if G.get("shades") is not None else SHADES
    leafy = np.isin(mat, (LEAVES, FARLEAF)) & shade_leaves

    def colour(m, t):
        return TINTS[t] if m == GRASS else (shades[t] if shade_all or (shade_leaves and m in (LEAVES, FARLEAF)) else np.array((1.0, 1.0, 1.0), np.float32))

    # tops: runs along x of one height, surface and tint; equal runs of the next row are joined
    open_ = {}
    for j in range(j0, j1 + 1):
        row = {}
        if j < j1:
            key = (np.round(h[j, i0:i1] * 16).astype(np.int64) + 20000) * 64 + mat[j, i0:i1].astype(np.int64) * 4 + np.where((mat[j, i0:i1] == GRASS) | shade_all | leafy[j, i0:i1], tint[j, i0:i1], 0)
            if hole is not None:
                key = np.where(hole[j, i0:i1], -1, key)
            for (a, b) in _runs(key):
                row[(a, b, int(key[a]))] = True
        for k in list(open_):
            if k not in row:
                a, b, _ = k
                js = open_.pop(k)
                m, t, z = int(mat[js, i0 + a]), int(tint[js, i0 + a]), float(h[js, i0 + a])
                X0, X1, Y0, Y1 = x_lo + (i0 + a) * cell, x_lo + (i0 + b) * cell, y_lo + js * cell, y_lo + j * cell
                c = colour(m, t)
                Q.add(m, ((X0, Y0, z), (X1, Y0, z), (X1, Y1, z), (X0, Y1, z)), (0, 0, 1),
                      ((X0 / 4, Y0 / 4), (X1 / 4, Y0 / 4), (X1 / 4, Y1 / 4), (X0 / 4, Y1 / 4)), (c, c, c, c))
        for k in row:
            if k not in open_:
                open_[k] = j
    if not sides:
        return Q

    # sides: where the neighbour is lower. A strip along the boundary line is one quad a run of equal (top, bottom, surfaces)
    def nb(a, axis, step):
        out = np.roll(a, -step, axis=axis)
        return out

    hp = h if hole is None else np.where(hole, 1e6, h)          # (a column left out shows no face and hides its neighbours')
    P = G.get("seam")                                            # (... unless seams() says what lies there: then a wall down to it)
    if P is not None:
        P = P.copy()
        P[1:-1, 1:-1] = h if hole is None else np.where(hole, P[1:-1, 1:-1], h)
    for name, axis, step in (("+x", 1, 1), ("-x", 1, -1), ("+y", 0, 1), ("-y", 0, -1)):
        if P is not None:
            hn = {"+x": P[1:-1, 2:], "-x": P[1:-1, :-2], "+y": P[2:, 1:-1], "-y": P[:-2, 1:-1]}[name]
        else:
            hn = nb(hp, axis, step)
            skirt = G.get("skirt")                           # (the map's own edge shows a face down to the lands round it)
            if axis == 1:
                edge = (slice(None), -1 if step > 0 else 0)
            else:
                edge = (-1 if step > 0 else 0, slice(None))
            hn[edge] = 1e6 if skirt is None else h[edge] - skirt
        if zfloor is not None:
            hn = np.maximum(hn, zfloor)
        sub_h, sub_n, sub_m, sub_t = h[j0:j1, i0:i1], hn[j0:j1, i0:i1], mat[j0:j1, i0:i1], tint[j0:j1, i0:i1]
        sub_l = leafy[j0:j1, i0:i1]
        if hole is not None:
            sub_n = np.where(hole[j0:j1, i0:i1], 1e6, sub_n)
        drop = sub_h - sub_n
        face = drop > 1e-6
        if not face.any():
            continue
        lines = range(sub_h.shape[1]) if axis == 1 else range(sub_h.shape[0])
        for li in lines:
            sl = (slice(None), li) if axis == 1 else (li, slice(None))
            fm = face[sl]
            if not fm.any():
                continue
            key = np.where(fm, ((np.round(sub_h[sl] * 16).astype(np.int64) + 20000) * 65536 + np.clip(np.round(sub_n[sl] * 16).astype(np.int64) + 20000, 0, 65535)) * 16 + sub_m[sl].astype(np.int64), -1)
            key = np.where(fm & ((sub_m[sl] == GRASS) | shade_all | sub_l[sl]), key * 4 + sub_t[sl], key * 4)
            key = np.where(fm, key, -1)
            for (a, b) in _runs(key):
                top, bot, m, t = float(sub_h[sl][a]), float(sub_n[sl][a]), int(sub_m[sl][a]), int(sub_t[sl][a])
                if axis == 1:
                    xw = x_lo + (i0 + li + (1 if step > 0 else 0)) * cell
                    ya, yb = y_lo + (j0 + a) * cell, y_lo + (j0 + b) * cell
                    pa, pb = ((xw, ya), (xw, yb)) if step > 0 else ((xw, yb), (xw, ya))
                else:
                    yw = y_lo + (j0 + li + (1 if step > 0 else 0)) * cell
                    xa, xb = x_lo + (i0 + a) * cell, x_lo + (i0 + b) * cell
                    pa, pb = ((xb, yw), (xa, yw)) if step > 0 else ((xa, yw), (xb, yw))
                ua, ub = (pa[1], pb[1]) if axis == 1 else (pa[0], pb[0])
                wall = m if m in (LEAVES, FARLEAF) else (STONE if (top - bot >= stone_drop * cell - 1e-6 and cell <= 1.0) or m in (STONE, MOSSY, COBBLE, SNOW) else DIRT)   # (a wood's side is leaves to the ground: a wall of forest)
                if m == SNOW:
                    wall = SNOW if top - bot <= 3 * cell else STONE
                bands = []
                if cell <= 1.0 and top - bot <= SLAB + 1e-6 and m in (GRASS, PATH, DIRT, GRAVEL):
                    c = colour(m, t)                                                          # a riser of a quarter slab or less: the top's own colour, a faint line
                    bands.append((top, bot, m, c * 0.97, c * 0.88))
                elif m == GRASS and cell <= 1.0 and top - bot <= 1.0 + 1e-6:
                    bands.append((top, bot, GRASS, TINTS[t] * 0.86, TINTS[t] * 0.6))          # a low step of turf: green all the way down
                elif m == GRASS and cell <= 1.0:
                    mid = max(bot, top - 0.5)
                    bands.append((top, mid, GRASS_SIDE, TINTS[t], TINTS[t] * 0.92))
                    if mid > bot:
                        base = WALL if wall == STONE else np.float32((1.0, 1.0, 1.0))
                        bands.append((mid, bot, wall, base * 0.95, base * 0.62))
                elif m == GRASS:
                    bands.append((top, bot, GRASS, TINTS[t] * 0.8, TINTS[t] * 0.55))
                else:
                    shade = 0.45 if m in (LEAVES, FARLEAF) else 0.62
                    base = shades[t] if shade_all or (shade_leaves and m in (LEAVES, FARLEAF)) else (WALL if wall == STONE else np.float32((1.0, 1.0, 1.0)))
                    bands.append((top, bot, wall, base * 0.95, base * shade))
                for (zt, zb, slot, ct, cb) in bands:
                    Q.add(slot, ((pa[0], pa[1], zt), (pb[0], pb[1], zt), (pb[0], pb[1], zb), (pa[0], pa[1], zb)), NORMALS[name],
                          ((ua / 4, -zt / 4), (ub / 4, -zt / 4), (ub / 4, -zb / 4), (ua / 4, -zb / 4)), (ct, ct, cb, cb))
    return Q


def water_quads(G, i0, i1, j0, j1):
    """The water's surface (and the faces of its falls) over the bed cells of a chunk."""
    w = G["water"]
    cell = G.get("cell", CELL)
    if np.isnan(w[j0:j1, i0:i1]).all():
        return None
    Wg = dict(h=np.where(np.isnan(w), -1000.0, w), mat=np.full(w.shape, GRASS, np.uint8), tint=np.full(w.shape, 2, np.uint8), xs=G["xs"], cell=cell,
              hole=np.isnan(w) | (G["hole"] if G.get("hole") is not None else False))
    Q = mesh_chunk(Wg, i0, i1, j0, j1, sides=True)
    # the falls: where the next cell's water lies lower
    return Q


def write_quads(path, Q):
    """slot count; then a slot: id, quad count, verts (cm, Unreal axes), normals, uvs, colours."""
    with open(path, "wb") as f:
        f.write(struct.pack("<i", len(Q.q)))
        for slot in sorted(Q.q):
            quads = Q.q[slot]
            n = len(quads)
            v = np.array([q[0] for q in quads], np.float32).reshape(n, 4, 3)
            v = v * np.float32((100.0, -100.0, 100.0))
            nr = np.array([q[1] for q in quads], np.float32).reshape(n, 3) * np.float32((1.0, -1.0, 1.0))
            uv = np.array([q[2] for q in quads], np.float32).reshape(n, 4, 2)
            c = np.array([q[3] for q in quads], np.float32).reshape(n, 4, 3)
            # (Unreal's Dynamic Mesh: the front of (a, b, c) is where (b - a) x (c - a) points away, in its left-handed
            # frame: every quad is turned so that (0, 1, 2), (0, 2, 3) shows its front along the normal)
            flip = (np.cross(v[:, 1] - v[:, 0], v[:, 2] - v[:, 0]) * nr).sum(axis=1) > 0
            order = np.where(flip[:, None], np.array([0, 3, 2, 1]), np.array([0, 1, 2, 3]))
            v = np.take_along_axis(v, order[:, :, None], axis=1)
            uv = np.take_along_axis(uv, order[:, :, None], axis=1)
            c = np.take_along_axis(c, order[:, :, None], axis=1)
            f.write(struct.pack("<ii", slot, n))
            for a in (v, nr, uv, c):
                f.write(a.tobytes())
    return sum(len(v) for v in Q.q.values())


def _sample(S, x, y):
    """The height of S's column over each point (nan outside S or in its hole)."""
    cell = S.get("cell", CELL)
    xs = S["xs"]
    ys = S.get("ys", xs)
    i = np.floor((x - (xs[0] - cell * 0.5)) / cell).astype(np.int64)
    j = np.floor((y - (ys[0] - cell * 0.5)) / cell).astype(np.int64)
    ok = (i >= 0) & (i < len(xs)) & (j >= 0) & (j < len(ys))
    ic, jc = np.clip(i, 0, len(xs) - 1), np.clip(j, 0, len(ys) - 1)
    v = S["h"][jc, ic].astype(np.float64)
    if S.get("hole") is not None:
        ok &= ~S["hole"][jc, ic]
    return np.where(ok, v, np.nan)


def seams(grids, margins):
    """EDGES (the owner 2 Dec: black voids along the map's edges). Each grid's columns next to its hole or its edge
    used to show no wall there (the hole counted as infinitely high), so where the land beyond was lower (the meadow
    under the ring's crowns, the 1 m ring under the 2 m leaf blanket) one looked into the void under the tops. Now each
    grid gets S["seam"], its heights padded by a cell a side, where a hole's border column and the row beyond the edge
    hold the lowest top of whatever other grid lies there (finest first) less a margin: mesh_chunk draws a wall down
    to it, so every seam is closed whichever side is higher."""
    for S, margin in zip(grids, margins):
        cell = S.get("cell", CELL)
        xs = S["xs"]
        ys = S.get("ys", xs)
        ny, nx = S["h"].shape
        hole = S.get("hole")
        if hole is None:
            hole = np.zeros((ny, nx), bool)
        P = np.full((ny + 2, nx + 2), 1e6)
        solid = ~hole
        border = np.zeros((ny, nx), bool)
        border[:, 1:] |= solid[:, :-1]
        border[:, :-1] |= solid[:, 1:]
        border[1:] |= solid[:-1]
        border[:-1] |= solid[1:]
        jj, ii = np.nonzero(hole & border)
        jo = np.concatenate([np.full(nx, -1), np.full(nx, ny), np.arange(ny), np.arange(ny)])
        io = np.concatenate([np.arange(nx), np.arange(nx), np.full(ny, -1), np.full(ny, nx)])
        jj, ii = np.concatenate([jj, jo]), np.concatenate([ii, io])
        step = min(cell, CELL)
        k = max(1, int(round(cell / step)))
        off = (np.arange(k) + 0.5) * step - cell * 0.5
        ox, oy = np.meshgrid(off, off)
        cx = xs[0] + ii * cell
        cy = ys[0] + jj * cell
        low = np.full(len(ii), np.nan)
        for b in range(0, len(ii), 20000):
            px = cx[b:b + 20000, None] + ox.ravel()[None, :]
            py = cy[b:b + 20000, None] + oy.ravel()[None, :]
            v = np.full(px.shape, np.nan)
            for T_ in grids:
                if T_ is S:
                    continue
                v = np.where(np.isnan(v), _sample(T_, px, py), v)
            with np.errstate(all="ignore"):
                low[b:b + 20000] = np.nanmin(np.where(np.isnan(v), np.inf, v), axis=1)
        low = np.where(np.isfinite(low), low - margin, 1e6)
        P[jj + 1, ii + 1] = low
        if S.get("skirt") is not None:                         # (the playable ground's edge: at least its old skirt)
            h = S["h"]
            P[0, 1:-1] = np.minimum(P[0, 1:-1], h[0] - S["skirt"])
            P[-1, 1:-1] = np.minimum(P[-1, 1:-1], h[-1] - S["skirt"])
            P[1:-1, 0] = np.minimum(P[1:-1, 0], h[:, 0] - S["skirt"])
            P[1:-1, -1] = np.minimum(P[1:-1, -1], h[:, -1] - S["skirt"])
        S["seam"] = P


def write_meshes(G, R, F, M, only=None):
    """only: the scenery whose tags are named (("Ring", "RingB")): those meshes' quads are written again and nothing
    else of Saved/Valley is touched (the ground's, the water's and the other scenery's files and index entries stay)."""
    seams([G, R[0], R[1], F], [0.25, 0.25, 0.5, 2.0])
    os.makedirs(OUT, exist_ok=True)
    if only:
        index = json.load(open(os.path.join(OUT, "index.json")))
        pre = tuple("SM_Valley%s_" % t for t in only)
        index["scenery"] = [e for e in index["scenery"] if not e["name"].startswith(pre)]
        scenery = 0
        for tag, S, step in (("Ring", R[0], 380), ("RingB", R[1], 380), ("Far", F, 300), ("Range", M, 250)):
            if tag not in only:
                continue
            ny, nx = S["h"].shape
            for cj in range(0, ny, step):
                for ci in range(0, nx, step):
                    q = mesh_chunk(S, ci, min(nx, ci + step), cj, min(ny, cj + step), zfloor=None)
                    if not q.q:
                        continue
                    name = "SM_Valley%s_%d_%d" % (tag, ci // step, cj // step)
                    k = write_quads(os.path.join(OUT, name + ".bin"), q)
                    index["scenery"].append(dict(name=name, quads=k))
                    scenery += k
                    print("  %s: %d quads" % (name, k))
        json.dump(index, open(os.path.join(OUT, "index.json"), "w"), indent=1)
        print("meshes: %s again, %d quads" % (", ".join(only), scenery))
        return index
    for p in os.listdir(OUT):
        if p.endswith(".bin") and not p.startswith("SM_ValleyWater2"):      # (the Water System's surface: Tools/ue59/water2_plan.py's)
            os.remove(os.path.join(OUT, p))
    index = dict(ground=[], water=[], scenery=[])
    n = G["h"].shape[0]
    total = 0
    for cj in range(n // CHUNK):
        for ci in range(n // CHUNK):
            name = "SM_ValleyGround_%d_%d" % (ci, cj)
            q = mesh_chunk(G, ci * CHUNK, (ci + 1) * CHUNK, cj * CHUNK, (cj + 1) * CHUNK)
            k = write_quads(os.path.join(OUT, name + ".bin"), q)
            index["ground"].append(dict(name=name, quads=k))
            total += k
    wq = Quads()
    for cj in range(n // CHUNK):
        for ci in range(n // CHUNK):
            q = water_quads(G, ci * CHUNK, (ci + 1) * CHUNK, cj * CHUNK, (cj + 1) * CHUNK)
            if q:
                for s, v in q.q.items():
                    wq.q.setdefault(0, []).extend(v)
    index["water"].append(dict(name="SM_ValleyWater", quads=write_quads(os.path.join(OUT, "SM_ValleyWater.bin"), wq)))
    scenery = 0
    for tag, S, step in (("Ring", R[0], 380), ("RingB", R[1], 380), ("Far", F, 300), ("Range", M, 250)):
        ny, nx = S["h"].shape
        for cj in range(0, ny, step):
            for ci in range(0, nx, step):
                q = mesh_chunk(S, ci, min(nx, ci + step), cj, min(ny, cj + step), zfloor=None)
                if not q.q:
                    continue
                name = "SM_Valley%s_%d_%d" % (tag, ci // step, cj // step)
                k = write_quads(os.path.join(OUT, name + ".bin"), q)
                index["scenery"].append(dict(name=name, quads=k))
                scenery += k
        if tag == "RingB":
            S = dict(S, hole=None)
            q = water_quads(S, 0, nx, 0, ny)
            if q:
                index["water"].append(dict(name="SM_ValleyWaterFar", quads=write_quads(os.path.join(OUT, "SM_ValleyWaterFar.bin"), q)))
    json.dump(index, open(os.path.join(OUT, "index.json"), "w"), indent=1)
    print("meshes: ground %d quads in %d chunks, scenery %d quads in %d meshes" % (total, len(index["ground"]), scenery, len(index["scenery"])))
    return index


# ------------------------------------------------------------------ the layout
def ground(G, x, y):
    i = int(np.clip((x + HALF) / CELL, 0, G["h"].shape[1] - 1))
    j = int(np.clip((y + HALF) / CELL, 0, G["h"].shape[0] - 1))
    return float(G["h"][j, i])


def layout(G):
    inst, markers = [], []

    def add(mesh, x, y, yaw=0.0, z=None, group="props", scale=1.0, **kw):
        it = dict(mesh=mesh, pos=[round(x, 3), round(y, 3), round(ground(G, x, y) if z is None else z, 3)], yaw=round(yaw, 2), scale=scale, group=group)
        it.update(kw)
        inst.append(it)
        return it

    # the two sides
    z0, z1 = PADS["town0"][4], PADS["town1"][4]
    add("SM_Castle", CASTLE0[0], CASTLE0[1], 90.0, z0, "buildings", team=0)
    add("SM_Castle", CASTLE1[0], CASTLE1[1], -90.0, z1, "buildings", team=1)
    add("SM_WatchTower", TOWER0[0], TOWER0[1], 0.0, TOWER0[2], "buildings", team=0)          # on the village hill's crest
    add("SM_WatchTower", 160.0, -240.0, 90.0, z1, "buildings", team=1)
    add("SM_Farmstead_A", -246.0, -82.0, 90.0, z0, "buildings", team=0)
    add("SM_Farmstead_B", -246.0, 22.0, 90.0, z0, "buildings", team=0)
    add("SM_Farmstead_A", 262.0, -198.0, -90.0, z1, "buildings", team=1)
    add("SM_Farmstead_B", 262.0, -274.0, -90.0, z1, "buildings", team=1)
    add("SM_PlazaBanner", -206.0, -20.0, 90.0, z0, "village", team=0)
    add("SM_PlazaBanner", 216.0, -226.0, -90.0, z1, "village", team=1)
    # the towns' landmarks, at the pads' edges (out of the way of building): the player's a well by the north-east lane
    # and a ruined arch in the south-east corner; the enemy's a hay stack and bales in the north-west, a ruin in the south-west
    for (mesh, x, y, yaw) in (("SM_Well", -178.0, 30.0, 15.0), ("SM_Ruin_Arch", -176.0, -91.0, 25.0), ("SM_Ruin_Pillar_A", -168.5, -86.0, 0.0),
                              ("SM_Ruin_Block", -182.5, -95.5, 40.0), ("SM_Ruin_Block", -171.0, -95.0, 80.0),
                              ("SM_HayStack", 174.0, -190.0, 20.0), ("SM_HayBale", 178.5, -187.5, 70.0), ("SM_HayBale", 171.0, -194.5, 10.0), ("SM_HayBale", 179.0, -193.0, 35.0),
                              ("SM_Ruin_Pillar_B", 173.0, -281.0, 0.0), ("SM_Ruin_Block", 178.0, -285.0, 15.0), ("SM_Ruin_Pillar_C", 183.0, -283.5, 0.0)):
        add(mesh, x, y, yaw, None, "village")
    for name, (cx, cy, yaw, z, team) in MINES.items():
        add("SM_MineCliff", cx, cy, yaw, z - 0.01, "buildings", team=team, tags=["Mounded"])
        (ex, ey), (fx, fy) = mine_frame(cx, cy, yaw)
        add("SM_MineCart", cx + ex * 3.0 - fx * 8.0, cy + ey * 3.0 - fy * 8.0, yaw + 20.0, z)
        if team == "Neutral":
            add("SM_NeutralBanner", cx - ex * 6.0 - fx * 8.0, cy - ey * 6.0 - fy * 8.0, yaw, z)
    # the bridges
    for b, mesh in ((BRIDGE, "SM_ValleyBridge"), (BRIDGE2, "SM_Bridge")):
        (ax, ay), (bx, by) = b["a"], b["b"]
        yaw = math.degrees(math.atan2(-(bx - ax), by - ay))
        # (over its landings, not level with them: a deck level with the ground under its ends is drawn through it in patches)
        add(mesh, (ax + bx) / 2, (ay + by) / 2, yaw, b["z"] + (WK.LIFT if mesh == "SM_ValleyBridge" else 0.04), "buildings", team="Neutral")

    # the hill's village: cottages (scenery), the fenced wheat on its walled terrace
    for key, mesh, yaw in (("cot_low", "SM_FarmCottage_A", 82.0), ("cot_mid", "SM_FarmCottage_B", 78.0), ("cot_left", "SM_FarmCottage_B", 100.0), ("cot_top", "SM_FarmCottage_A", 84.0)):
        cx, cy, hx, hy, z, _ = PADS[key]
        z = G["padz"][key]
        add(mesh, cx, cy, yaw, z, "village", decor=True, scale=COTTAGE)
        add("SM_Fence_Post_Lantern", cx - 6.4, cy - 5.6, 0.0, z)
        add("SM_Fence_Post_Lantern", cx + 6.4, cy - 5.6, 0.0, z)
    cx, cy, hx, hy, z, _ = PADS["wheat"]
    z = G["padz"]["wheat"]
    for wy in np.arange(cy - hy + 1.4, cy + hy - 1.2, 1.0):
        for wx in np.arange(cx - hx + 1.4, cx + hx - 1.2, 1.0):
            add("SM_Wheat", wx, wy, 0.0, z, "plants")
    fence_rect(add, cx - hx + 0.5, cy - hy + 0.5, cx + hx - 0.5, cy + hy - 0.5, z)

    # rail fences and lantern posts: the meadow's path under the camera, the bridge's approaches, a lantern at every
    # turn of the hill's path
    east = PATHS["east"]
    fence_along(add, G, chaikin(east[8:14])[2:-2], side=-1, lantern_every=7)
    hill = PATHS["hill"]
    for pts in (hill, PATHS["crest"], PATHS["vale"], PATHS["north"], east[1:8]):
        for i in range(1, len(pts)):
            (x0, y0, _), (x1, y1, _) = pts[i - 1], pts[i]
            L_ = math.hypot(x1 - x0, y1 - y0)
            sgn = 1 if i % 2 else -1
            if L_ > 9.0:                                       # (a leg's middle: the rounded path passes through it)
                add("SM_Fence_Post_Lantern", (x0 + x1) / 2 - (y1 - y0) / L_ * 2.1 * sgn, (y0 + y1) / 2 + (x1 - x0) / L_ * 2.1 * sgn, 0.0)
    for (x, y) in ((B2X - 6.0, B2Y + 2.4), (B2X + 6.0, B2Y - 2.4), (-196.0, -26.0), (206.0, -240.0), (MINE_N[0] - 6.0, MINE_N[1] - 26.0)):
        add("SM_Fence_Post_Lantern", x, y, 0.0)

    # the trees that frame the picture (big, on the camera's hill), a few oaks among the cottages, the boulders of
    # the meadow and of the stream (the rest grows from the PCG graph)
    fg = lambda x, y: (x + CAM.POS[0], y + CAM.POS[1])            # (metres from the camera)
    for (kind, (x, y), sc, yaw) in (("Tree2_B", fg(-21.0, 48.0), 1.0, 20), ("Tree2_C", fg(-13.0, 55.0), 0.95, 140), ("Tree2_A", fg(-36.0, 62.0), 0.9, 60),
                                    ("Tree2_B", fg(21.5, 45.5), 0.66, 200), ("Tree2_C", fg(-27.0, 34.0), 1.0, 300), ("Tree2_C", fg(36.0, 52.0), 0.9, 80),
                                    ("Tree2_D", T(-17.5, -18.0), 1.0, 0), ("Tree2_D", T(-4.0, -30.0), 1.0, 30), ("Tree2_D", T(-16.0, -57.5), 1.0, 10),
                                    ("Tree2_D", T(-2.5, -45.5), 1.0, 100), ("Tree2_D", T(-21.0, -37.6), 0.9, 50), ("Tree2_C", T(-38.0, -34.0), 0.9, 170),
                                    ("Tree2_C", T(-33.0, -26.0), 0.8, 20), ("Tree2_D", T(-13.0, -26.0), 1.0, 70), ("Tree2_D", T(-31.0, -48.0), 1.0, 210)):
        for part in ("Trunk", "Leaves"):
            add("SM_%s_%s" % (kind, part), x, y, yaw, None, "forest", scale=sc)
    for (m, (x, y), sc, yaw) in (("E", fg(11.0, 27.0), 0.75, 0), ("D", fg(13.5, 25.5), 0.8, 90), ("B", fg(-8.0, 26.0), 0.7, 30), ("C", fg(1.5, 24.0), 0.8, 10), ("A", fg(6.0, 38.0), 0.6, 50),
                                 ("B", T(-16.5, -91.0), 1.0, 0), ("D", T(-8.5, -81.0), 0.9, 40), ("A", T(-3.0, -70.5), 0.8, 200), ("C", T(1.0, -74.5), 1.0, 10),
                                 ("C", T(6.0, -57.0), 0.9, 0), ("A", T(12.0, -47.0), 0.9, 100), ("D", T(14.5, -30.0), 1.0, 60), ("B", T(-13.0, -64.0), 0.8, 160)):
        add("SM_Rock_" + m, x, y, yaw, None, "rocks", scale=sc)

    def mk(tag, x, y, yaw=0.0):
        markers.append(dict(tag=tag, pos=[x, y, round(ground(G, x, y), 2)], yaw=yaw))

    bm = ((BRIDGE["a"][0] + BRIDGE["b"][0]) / 2, (BRIDGE["a"][1] + BRIDGE["b"][1]) / 2)
    mk("TeamStart:0", CASTLE0[0] + 16.0, CASTLE0[1], 0.0)
    mk("Rally:0", CASTLE0[0] + 40.0, CASTLE0[1] - 4.0, 0.0)
    mk("TeamStart:1", CASTLE1[0] - 16.0, CASTLE1[1], 180.0)
    mk("Rally:1", CASTLE1[0] - 40.0, CASTLE1[1] + 4.0, 180.0)
    mk("Middle", bm[0], bm[1])
    mk("Bridge", bm[0], bm[1])
    mk("NorthBridge", B2X, B2Y)
    mk("Knoll", PATHS["hill"][-1][0], PATHS["hill"][-1][1])
    mk("Meadow", 7.4, -250.4)
    mk("NorthMine", MINE_N[0], MINE_N[1] - 20.0)
    for (x, y) in ((-150.0, 220.0), (220.0, 120.0), (-200.0, -230.0), (150.0, -120.0)):
        markers.append(dict(tag="Landmass", pos=[x, y, round(ground(G, x, y), 2)], yaw=0.0))

    sky = dict(clouds=[],                                       # (soft clouds: the level's volumetric cloud layer, Tools/ue59/build_valley.py)
               flocks=[[0.0, -150.0, 70.0, 60.0], [-215.0, -30.0, 90.0, 70.0], [225.0, -235.0, 90.0, 70.0], [150.0, 190.0, 90.0, 70.0]], birds_per_flock=6)
    cam = dict(pos=list(CAM.POS), target=list(CAM.TARGET), hfov=CAM.HFOV, az=CAM.AZ, el=CAM.EL, width=CAM.W, height=CAM.H)
    teams = {}
    for t, c, yaw in ((0, CASTLE0, 90.0), (1, CASTLE1, -90.0)):
        z = PADS["town%d" % t][4]
        teams[str(t)] = dict(name="player" if t == 0 else "enemy", castle=dict(key="castle%d" % t, kind="Castle", mesh="SM_Castle", team=t, pos=[c[0], c[1], z], yaw=yaw,
                             pos_ue=[c[0] * 100, -c[1] * 100, z * 100]),
                             bridge_end=dict(pos=[BRIDGE["a" if t == 0 else "b"][0], BRIDGE["a" if t == 0 else "b"][1], BRIDGE["z"]],
                                             pos_ue=[BRIDGE["a" if t == 0 else "b"][0] * 100, -BRIDGE["a" if t == 0 else "b"][1] * 100, BRIDGE["z"] * 100]))
    return dict(name="The Valley", map="/Game/Maps/L_Valley", camera=cam,
                terrain=dict(cell=CELL, half=HALF, chunk=CHUNK, zmin=float(G["h"].min()), top=float(G["h"].max()), surfaces=SLOTS),
                spawn=dict(pos=[CASTLE0[0] + 16.0, CASTLE0[1], PADS["town0"][4]], yaw=0.0),
                places=dict(plaza=[-206.0, -20.0], plaza1=[216.0, -226.0], glade=[7.4, -250.4], middle=[bm[0], bm[1]],
                            bridges=dict(main=dict(a=list(BRIDGE["a"]), b=list(BRIDGE["b"]), z=BRIDGE["z"]), north=dict(a=list(BRIDGE2["a"]), b=list(BRIDGE2["b"]), z=BRIDGE2["z"]))),
                teams=teams, markers=markers, stream=G["stream"],
                buildable=[dict(name=n, team=t, z=PADS[n][4], centre=list(PADS[n][:2]), radii=list(PADS[n][2:4]), kind="build") for t, n in ((0, "town0"), (1, "town1"))]
                + [dict(name=n, team=None, z=G["padz"][n], centre=list(PADS[n][:2]), radii=list(PADS[n][2:4]), kind="flat") for n in PADS if n.startswith("flat_")],
                sky=sky, trees=dict(clear=dict(A=3.6, B=3.4, C=2.2, D=1.3), margin=1.5), instances=inst)


def fence_rect(add, x0, y0, x1, y1, z):
    """A rail fence round a rectangle, a lantern post on each corner (SM_Fence_Straight is 2 m along its +X)."""
    for (ax, ay, bx, by) in ((x0, y0, x1, y0), (x1, y0, x1, y1), (x1, y1, x0, y1), (x0, y1, x0, y0)):
        L = math.hypot(bx - ax, by - ay)
        n = max(1, int(round(L / 2.0)))
        yaw = math.degrees(math.atan2(by - ay, bx - ax))
        for k in range(n):
            t = k / n
            add("SM_Fence_Straight", ax + (bx - ax) * t, ay + (by - ay) * t, yaw, z, "props", scale3=[L / n / 2.0, 1.0, 1.0])
        add("SM_Fence_Post_Lantern", ax, ay, 0.0, z)


def fence_along(add, G, pts, side, lantern_every=4, off=1.85):
    """Rail fence beside a stretch of path, 2 m a piece, each on the ground under its start; lantern posts between."""
    k = 0
    for (p, q) in zip(pts[:-1], pts[1:]):
        dx, dy = q[0] - p[0], q[1] - p[1]
        L = math.hypot(dx, dy)
        ux, uy = dx / L, dy / L
        nx, ny = -uy * side, ux * side
        n = max(1, int(L / 2.0))
        yaw = math.degrees(math.atan2(uy, ux))
        for i in range(n):
            x, y = p[0] + ux * i * (L / n) + nx * off, p[1] + uy * i * (L / n) + ny * off
            z = max(ground(G, x, y), ground(G, x + ux * L / n, y + uy * L / n))
            if k % lantern_every == 0:
                add("SM_Fence_Post_Lantern", x, y, 0.0, ground(G, x, y))
            add("SM_Fence_Straight", x, y, yaw, z, "props", scale3=[L / n / 2.0, 1.0, 1.0])
            k += 1


# ------------------------------------------------------------------ the picture of the plan from the hero camera
COLOURS = {PATH: (190, 150, 100), FARLEAF: (52, 104, 40), GRASS: (96, 150, 52), DIRT: (150, 110, 70), STONE: (130, 130, 128), GRAVEL: (120, 112, 100), MOSSY: (104, 124, 96), COBBLE: (140, 136, 128),
           SNOW: (236, 240, 246), LEAVES: (52, 104, 40), GRASS_SIDE: (110, 90, 50)}


def preview(path, G, R, F, M, L):
    from PIL import Image
    W, H = CAM.W, CAM.H
    img = np.zeros((H, W, 3), np.float32)
    img[:] = (150, 190, 235)
    zbuf = np.full((H, W), 1e12, np.float32)
    rng = np.random.default_rng(3)

    CLS = np.array([1, 2, 3, 4, 6, 8, 12, 16, 24, 32, 48, 64, 96, 128, 192, 256])

    def splat(x, y, z, col, size_m, tall_m=None):
        px, py, d = CAM.project(x, y, z)
        size_m = np.broadcast_to(np.asarray(size_m, np.float32), px.shape)
        tall = None if tall_m is None else np.broadcast_to(np.asarray(tall_m, np.float32), px.shape)
        ok = (d > 2.0)
        ok &= (px > -300) & (px < W + 300) & (py > -100) & (py < H + 900)
        px, py, d, col, size_m = px[ok], py[ok], d[ok], col[ok], size_m[ok]
        sw = np.clip(CAM.FOCAL_PX * size_m / d, 1.0, 256.0)
        sh = sw * 0.45 if tall is None else np.clip(CAM.FOCAL_PX * tall[ok] / d, 1.0, 256.0)
        haze = np.clip(1.0 - np.exp(-d / 2600.0), 0, 1)[:, None]
        col = col * (1 - haze) + np.float32((168, 196, 228)) * haze
        iw = CLS[np.minimum(np.searchsorted(CLS, sw), len(CLS) - 1)]
        ih = CLS[np.minimum(np.searchsorted(CLS, sh), len(CLS) - 1)]
        order = np.argsort(-d)
        px, py, d, col, iw, ih = px[order], py[order], d[order], col[order], iw[order], ih[order]
        code = iw * 1000 + ih
        for cd in np.unique(code):
            m = code == cd
            w_, h_ = int(cd // 1000), int(cd % 1000)
            bx, by, dd0, cc0 = (px[m] - w_ / 2).astype(int), (py[m] - (0 if tall is None else h_)).astype(int), d[m], col[m]
            for oy in range(h_):
                for ox in range(w_):
                    qx, qy = bx + ox, by + oy
                    k = (qx >= 0) & (qx < W) & (qy >= 0) & (qy < H)
                    if not k.any():
                        continue
                    qx, qy, dd, cc = qx[k], qy[k], dd0[k], cc0[k]
                    near = dd < zbuf[qy, qx]
                    zbuf[qy[near], qx[near]] = dd[near]
                    img[qy[near], qx[near]] = cc[near]

    pal = np.array([COLOURS[i] for i in range(11)], np.float32)
    for S in (M, F, R[1], R[0], G):
        cell = S.get("cell", CELL)
        h, mat = S["h"], S["mat"]
        keep = ~S["hole"] if S.get("hole") is not None else np.ones(h.shape, bool)
        gy, gx = np.gradient(h, cell)
        shade = np.clip(0.82 + 0.25 * gx - 0.1 * gy, 0.45, 1.25)[keep]
        col = pal[mat[keep]] * shade[:, None]
        col = np.where((mat[keep] == GRASS)[:, None], col * TINTS[S["tint"][keep]] , col)
        splat(S["X"][keep], S["Y"][keep], h[keep], col, cell * 1.3, None)
        drop = np.clip(np.hypot(gx, gy)[keep] * cell, 0, 40.0)
        big = drop > 0.6
        splat(S["X"][keep][big], S["Y"][keep][big], h[keep][big], col[big] * 0.6, cell * 1.3, drop[big])
        if S is G:
            wm = ~np.isnan(G["water"])
            splat(G["X"][wm], G["Y"][wm], G["water"][wm], np.tile(np.float32((70, 150, 170)), (wm.sum(), 1)), cell * 1.3, None)
    # trees where the mask says, as blobs; the buildings as boxes
    pick = rng.random(G["trees"].shape) < G["trees"] * 0.02
    tx, ty, tz = G["X"][pick], G["Y"][pick], G["h"][pick]
    for dz, r, c in ((2.0, 0.8, (80, 56, 36)), (4.4, 4.2, (58, 112, 40)), (6.2, 3.0, (84, 140, 50))):
        splat(tx, ty, tz + dz, np.tile(np.float32(c), (len(tx), 1)) * rng.uniform(0.85, 1.1, (len(tx), 1)), r, r * (2.0 if dz < 3 else 0.9))
    box = {"SM_FarmCottage": (5.9, 4.6, (150, 110, 70)), "SM_WatchTower": (9.0, 20.6, (140, 140, 136)), "SM_Castle": (14, 11.8, (150, 150, 150)),
           "SM_MineCliff": (16, 8.4, (110, 110, 110)), "SM_ValleyBridge": (12.0, 1.4, (150, 100, 60)), "SM_Tree2_C_Leaves": (8.5, 8.0, (60, 120, 40)),
           "SM_Tree_C_Leaves": (7.0, 6.5, (60, 120, 40)), "SM_Tree2_B_Leaves": (12.5, 14.0, (60, 120, 40)), "SM_Fence_Post_Lantern": (0.8, 2.0, (250, 200, 90)),
           "SM_Wheat": (1.0, 0.9, (220, 180, 70)), "SM_Farmstead": (22, 7, (150, 110, 70))}
    for it in L["instances"]:
        for k, (w, t, c) in box.items():
            if it["mesh"].startswith(k):
                s = it.get("scale", 1.0)
                lift = {"SM_Tree2_C_Leaves": 3.2, "SM_Tree_C_Leaves": 1.8, "SM_Tree2_B_Leaves": 4.2}.get(k, 0.0) * s
                splat(np.float32([it["pos"][0]]), np.float32([it["pos"][1]]), np.float32([it["pos"][2] + lift]), np.float32([c]), w * s, t * s)
                if k == "SM_FarmCottage":
                    splat(np.float32([it["pos"][0]]), np.float32([it["pos"][1]]), np.float32([it["pos"][2] + 2.6]), np.float32([(70, 130, 60)]), w * 1.1, 2.2)
    Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).save(path)
    print("preview:", path)


def walk(G):
    """Can the ground be walked (--walk)? A flood from the player's start over cells that step at most 50 cm and are
    not the stream's bed; the bridges' decks join their banks. Prints the metres walked to the places that matter."""
    h = G["h"].copy()
    ok = ~G["bed"]
    X, Y = G["X"], G["Y"]
    for b in (BRIDGE, BRIDGE2):
        d, _, _ = polyline(X, Y, [b["a"] + (0,), b["b"] + (0,)])
        deck = d < 1.4
        h[deck] = b["z"]
        ok |= deck
    n = h.shape[0]
    dist = np.full(h.shape, -1, np.int32)

    def cell(x, y):
        return int((y + HALF) / CELL), int((x + HALF) / CELL)

    start = cell(CASTLE0[0] + 16.0, CASTLE0[1])
    dist[start] = 0
    front = np.zeros(h.shape, bool)
    front[start] = True
    step = 0
    while front.any():
        step += 1
        new = np.zeros(h.shape, bool)
        for axis, sh in ((0, 1), (0, -1), (1, 1), (1, -1)):
            src = np.roll(front, sh, axis=axis)
            hs = np.roll(h, sh, axis=axis)
            if axis == 0:
                src[0 if sh > 0 else -1, :] = False
            else:
                src[:, 0 if sh > 0 else -1] = False
            new |= src & (np.abs(hs - h) <= 0.5 + 1e-6)
        new &= ok & (dist < 0)
        dist[new] = step
        front = new
    places = dict(bridge_w=BRIDGE["a"], bridge_e=BRIDGE["b"], hill_top=PATHS["hill"][-1][:2], tower=(TOWER0[0], TOWER0[1] - 11.0), north_bridge=BRIDGE2["a"],
                  mine0=(MINES["mine0"][0] + 9.0, MINES["mine0"][1]), mine_n=(MINES["mine_n"][0], MINES["mine_n"][1] - 9.0), mine1=(MINES["mine1"][0] - 9.0, MINES["mine1"][1]),
                  meadow=(7.4, -250.4), enemy_start=(CASTLE1[0] - 16.0, CASTLE1[1]))
    print("walk from the player's start: %.0f %% of the dry ground reached" % (100.0 * (dist >= 0).sum() / ok.sum()))
    for nm, (x, y) in places.items():
        d = dist[cell(x, y)]
        print("  %-13s %s" % (nm, "%.0f m" % (d * CELL) if d >= 0 else "NOT REACHED"))


def main(argv):
    G = playable()
    L = layout(G)
    print("playable: %d x %d blocks, heights %.1f..%.1f m, water %d cells, trees' ground %.0f m2" % (
        G["h"].shape[1], G["h"].shape[0], G["h"].min(), G["h"].max(), (~np.isnan(G["water"])).sum(), G["trees"].sum() * CELL * CELL))
    if "--walk" in argv:
        walk(G)
        return
    if "--ring" in argv:                                        # (only the two rings' quads again: the record and the rest are not written)
        write_meshes(G, ring(), far(), None, only=("Ring", "RingB"))
        return
    R, F, M = ring(), far(), range_()
    if "--preview" in argv:
        preview(argv[argv.index("--preview") + 1], G, R, F, M, L)
    os.makedirs(os.path.join(SRC, "Valley"), exist_ok=True)
    json.dump(L, open(os.path.join(SRC, "valley.json"), "w"), indent=1)
    np.savez_compressed(os.path.join(SRC, "valley_terrain.npz"), h=G["h"].astype(np.float32), mat=G["mat"], tint=G["tint"], water=G["water"].astype(np.float32))
    from PIL import Image
    mask = np.stack([G["trees"], G["flowers"], G["rocks"], G["bushes"]], axis=-1)
    Image.fromarray((np.clip(mask[::-1], 0, 1) * 255).astype(np.uint8), "RGBA").save(os.path.join(SRC, "Valley", "T_ValleyMask.png"))   # (row 0 = north)
    C = G["cover"]
    cov = np.stack([C["grass"], C["tall"], C["flowers"], np.ones(G["h"].shape)], axis=-1)
    Image.fromarray((np.clip(cov[::-1], 0, 1) * 255).round().astype(np.uint8), "RGBA").save(os.path.join(SRC, "Valley", "T_ValleyCover.png"))
    print("cover (expected before pruning): grass %.0f, tall grass %.0f, flowers %.0f = %.0f; the old plants %.0f (flowers %.0f)" % (
        C["grass_n"], C["tall_n"], C["flowers_n"], C["grass_n"] + C["tall_n"] + C["flowers_n"], C["old_n"], C["old_flowers_n"]))
    if "--no-mesh" not in argv:
        write_meshes(G, R, F, M)
    pts = dict(camera=CAM.POS[:2], meadow=(20.2, -245.6), bridge=((BRIDGE["a"][0] + BRIDGE["b"][0]) / 2, (BRIDGE["a"][1] + BRIDGE["b"][1]) / 2), cot_low=PADS["cot_low"][:2],
               cot_top=PADS["cot_top"][:2], tower=TOWER0[:2], fields=T(64, 56), crest_r=T(95, 100), mine_n=(MINE_N[0], MINE_N[1] - 15.0))
    for nm, (x, y) in pts.items():
        px, py, d = CAM.project(x, y, ground(G, x, y))
        print("  %-9s ground %.1f m -> px %.0f %.0f at %.0f m" % (nm, ground(G, x, y), px, py, d))
    print("layout: %d instances, %d markers" % (len(L["instances"]), len(L["markers"])))


if __name__ == "__main__":
    main(sys.argv[1:])
