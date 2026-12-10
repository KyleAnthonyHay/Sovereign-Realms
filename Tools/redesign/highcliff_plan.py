#!/usr/bin/env python3
"""The plan of Highcliff Reach (/Game/Maps/L_Highcliff, map key highcliff): the redesign's first whole battle map, after the
owner's concept picture (C:/Users/hayky/.t3/userdata/attachments/68153b01-...-350d-432f-9cf2-a956f5a6783c.png, copied to
References/Redesign/highcliff_concept.png): tall layered cliff plateaus, a turquoise river from a mountain lake and its
waterfall down to the sea, two stone arch bridges, a cottage with a smoking chimney, a ruined watchtower on a far ridge,
snow mountains behind, golden hour.

    Tools/.venv/Scripts/python.exe Tools/redesign/highcliff_plan.py [--walk] [--preview] [--no-mesh]

THE MAP (560 m square, +X east, +Y north; the sea is level 0):
  - the river runs from a mountain lake in the north-east (its waterfall drops 30 m out of the mountain wall) south-west
    to the sea; in the middle it splits round KEEP ROCK, a rock island whose sheer 9 m cliffs carry the old keep's ruins
    (the objective) and a gold mine cut into its north-east end; a stone arch bridge crosses each arm
  - two bases on high plateaus (26 m) on a diagonal: north-west (the player) and south-east, each with its own mine cut
    into the mountain wall behind it; the land steps down to the river in cliff-faced terraces, with ramps and switchback
    paths at 12 % or less
  - a contested mine at the lake's far end (the Falls Mine), reached round either shore (the north shore over a
    footbridge in front of the falls)
  - the sea in the south-west: a beach of pale stone and sand under low cliffs, sea stacks; the cottage on the west mesa,
    an old sheepfold on the south mesa
  - mountains on the north and east edges rise straight out of the map in tiered stone walls (scenery, not walkable)
The layout is mirrored across the diagonal y = x (the river's line): the two sides are the same ground.

Writes (see Docs/UE59/HIGHCLIFF.md):
  SourceArt/highcliff.json                  the layout (buildings, props, markers, teams, camera, rivers) for the editor and the AI
  SourceArt/highcliff_terrain.npz           heights, surfaces, water, moisture (the record of the ground)
  SourceArt/Redesign/Highcliff/*.glb        the playable ground (49 chunks of 80 m), the cliffs' facing, the dressing
  SourceArt/Redesign/Highcliff/T_*_Mask*    the ground's masks at 25 cm
  SourceArt/Redesign/highcliff.json         the redesign level's own list (chunks, props, lamps, smoke)
  Saved/Highcliff/*.bin, index.json         the water and the scenery (Tools/ue59/build_valley.py's baker, VALLEY='Highcliff')
  Saved/Highcliff/scatter.json, .f32        every tree (AVLForest)
"""
import json
import math
import os
import sys
import time

import numpy as np
from scipy import ndimage, sparse
from scipy.sparse import csgraph
from scipy.spatial import cKDTree

HERE = os.path.dirname(os.path.abspath(__file__))
sys.path.insert(0, HERE)
sys.path.insert(0, os.path.join(os.path.dirname(HERE), "ue59"))
import valley_plan as VP  # noqa: E402  (V1's helpers: noise, the block mesher for water and scenery; nothing of V1 is written)
from valley_plan import (noise, fbm, chaikin, Quads, write_quads, mine_frame)  # noqa: E402

ROOT = os.path.dirname(os.path.dirname(HERE))
SRC = os.path.join(ROOT, "SourceArt")
OUT = os.path.join(ROOT, "Saved", "Highcliff")
RD_OUT = os.path.join(SRC, "Redesign", "Highcliff")
NAME = "Highcliff"
HALF, CELL = 280.0, 0.5
N = int(2 * HALF / CELL)                           # 1120 columns a side
CHUNK = 160                                        # 80 m chunks: 7 x 7
SLAB = CELL / 4.0
SUN = (0.5, -0.87)                                 # towards the midday sun on the ground (south-south-east)
SEA = 0.0
# the wading contract (9 Dec 2026): a river's bed lies 25 cm under the water at its edge and WADE_BED more in the middle;
# a plunge pool POOL_BED deeper than that; wading water is WADE_MAX deep at most, deep water DEEP_MIN at least; a lake's
# and the sea's shore has a wading strip WADE_STRIP wide
WADE_BED, POOL_BED, WADE_MAX, DEEP_MIN, WADE_STRIP = 0.5, 0.5, 0.75, 1.25, 1.0
BEACH_RUN, BEACH_TOP, SEA_SHELF = 7.5, 2.6, 0.22          # the beach's slope to the waterline; the seabed's shelf off the strip
# THE SHORE'S TAPER IS IN THE GROUND (the owner, 10 Dec 2026: "the shore doesn't have that tapered off vibe ... the seabed
# near shore descends gradually ... in quarter and half slab steps over several metres"). Still water's bed, a column
# of half a metre after another from the waterline: the first two a hand deep, then a quarter slab more every column or
# two, so the wading water (75 cm) is 4 m wide and the bed goes on down without a drop. And the beach over the water:
# its first metre lies at the sea's own level (the sand the wash runs over), a quarter slab more at 1.5 and at 2.5 m, and
# from 3 m a half slab a column as it was (1 in 2), so that it stands BEACH_TOP high where the beach's run ends and
# meets the land behind without a step: the first cut rose too slowly and left a step of a metre there, which shut
# every beach off from the land (checked: the columns at the sea's edge reached on foot from the castle).
SHORE_BED = (0.125, 0.125, 0.25, 0.25, 0.375, 0.5, 0.625, 0.75, 0.875, 1.0, 1.125, 1.25)


def shore_depth(dshore):
    """A still water's bed by the distance of its column from the waterline (m; the columns are half a metre)."""
    col = np.clip(np.ceil(dshore / 0.5 - 1e-6).astype(int), 1, len(SHORE_BED))
    return np.array(SHORE_BED)[col - 1]


def beach_rise(dsea):
    """How high over the sea a beach's column may stand, by its distance from the water (m)."""
    d = np.ceil(dsea / 0.5 - 1e-6) * 0.5
    return np.where(d <= 1.0, 0.0, np.where(d <= 2.0, 0.125, np.where(d <= 3.0, 0.25, 0.25 + 0.5 * (d - 3.0))))


def smooth(v, lo, hi):
    t = np.clip((np.asarray(v, np.float64) - lo) / (hi - lo), 0.0, 1.0)
    return t * t * (3 - 2 * t)


def gauss(a, sigma):
    return ndimage.gaussian_filter(np.asarray(a, np.float64), sigma, mode="nearest")


def slabs(h, cell=CELL):
    q = cell / 4.0
    return np.round(np.asarray(h) / q) * q


def hash01(i, j, seed):
    return VP._hash(np.asarray(i), np.asarray(j), seed)


def lobe(theta, seed, amps=(0.10, 0.08, 0.05)):
    ph = [6.2832 * float(hash01(np.int64(seed), np.int64(k), 77)) for k in (2, 3, 5)]
    r = 1.0 + sum(a * np.sin(k * theta + p) for a, k, p in zip(amps, (2, 3, 5), ph))
    return r / math.sqrt(1.0 + sum(a * a for a in amps) / 2.0)


def pad_weight(X, Y, cx, cy, hx, hy, margin):
    d = np.maximum(np.abs(X - cx) - hx, np.abs(Y - cy) - hy)
    return 1.0 - smooth(d, 0.0, max(margin, 1e-3))


def mir(p):
    """The mirror across the diagonal y = x (the other side's twin)."""
    return (p[1], p[0]) + tuple(p[2:])


def AB(a, b):
    """The island's frame -> the world: a along the diagonal (north-east), b across it (north-west)."""
    s = 1.0 / math.sqrt(2.0)
    return ((a - b) * s, (a + b) * s)


def to_ab(X, Y):
    s = 1.0 / math.sqrt(2.0)
    return (X + Y) * s, (Y - X) * s


# ------------------------------------------------------------------ the land's levels
# Bench levels (m). The smooth land (Shepard interpolation of control points) is cut into these benches; where it
# crosses a level the riser is a sheer stone face, so a drop of two or three levels is a stepped cliff.
LEVELS = np.array([-8.0, 1.0, 4.5, 10.0, 19.0, 32.0, 40.0, 46.0, 52.0, 58.0, 64.0, 72.0, 81.0, 91.0, 102.0, 114.0,
                   127.0, 141.0, 156.0, 172.0, 190.0, 210.0, 232.0, 256.0, 282.0, 310.0, 340.0, 372.0, 406.0, 442.0, 480.0, 520.0, 562.0, 606.0, 652.0, 700.0, 750.0, 802.0])
# control points of the north-west side (x, y, level); the south-east side is their mirror, the axis points are once
_NW = [
    # the north-west base's plateau (26 m)
    (-165, 152, 32), (-205, 188, 32), (-125, 178, 32), (-218, 128, 32), (-150, 112, 32), (-112, 145, 32), (-245, 165, 32), (-185, 100, 32),
    (-260, 205, 32), (-150, 205, 32), (-100, 205, 32),
    # behind it, under the mountain wall
    (-200, 232, 32), (-60, 225, 32), (-265, 240, 36),
    # the west: a high shelf, the cottage's mesa (a spur of the plateau over the sea) and the coast's plateau
    (-268, 100, 32), (-232, 70, 32), (-262, 49, 32), (-248, 58, 32), (-232, -22, 32), (-258, -48, 32), (-205, 2, 32), (-248, 20, 32), (-226, 40, 32), (-212, -62, 10), (-262, -82, 10),
    (-190, -40, 10), (-180, 30, 19),
    # the terraces between the base and the river
    (-118, 92, 19), (-78, 118, 19), (-168, 72, 19), (-140, 40, 19), (-100, 62, 19), (-58, 98, 19), (-28, 125, 19), (-10, 160, 19), (28, 192, 19),
    (-140, 0, 10), (-110, 20, 10),
    # the river's north-west bank: meadows
    (-68, 58, 10), (-92, 28, 10), (-112, -18, 10), (-122, -62, 4.5), (-98, -82, 4.5), (-60, 25, 10), (-30, 70, 10),
    # towards the lake: its north-west shore and the ridge over it
    (65, 132, 19), (100, 165, 19), (118, 218, 19), (62, 210, 19), (40, 238, 32), (95, 240, 19), (20, 105, 10),
]
_AXIS = [(0, 0, 10), (95, 95, 10), (-95, -95, 4.5), (250, 250, 32), (210, 210, 19), (-150, -150, 1)]
CTRL = np.array([p for p in _NW] + [mir(p) for p in _NW] + _AXIS, np.float64)
_k = np.clip(np.searchsorted(LEVELS, CTRL[:, 2] + 1e-6, side="right") - 1, 0, len(LEVELS) - 2)
CTRL[:, 2] += 0.35 * (LEVELS[_k + 1] - LEVELS[_k])  # (a control point lies a third of the way up its bench: the noise keeps it there)
R0 = 20.0

# the waterfall and the lake
LAKE = (170.0, 170.0, 38.0, 38.0)                  # x, y, radii
PLUNGE = (160.0, 234.0, 6.5)                       # the falls' pool: an alcove off the lake's north shore
LIP = (160.0, 252.0, 50.0)                         # the falls' lip: x, y, z
# the sea: inside a lobed circle round the south-west corner
SEA_C, SEA_R = (-335.0, -335.0), 240.0
# Keep Rock: the island between the river's arms (in its own frame: a along the diagonal, b across)
ISLE_A, ISLE_B = 62.0, 33.0                        # the island's half axes (to the water's edge, roughly; a long lens, second pass)
ROCK_A, ROCK_B = 36.0, 22.0                        # the rock's top
ISLE_Z, ROCK_Z = 11.0, 21.0


# the peaks (x, y, height above the land, radius) on the north side (the east's are their mirrors). The first five stand
# just beyond the forested slopes (second pass, 8 Dec: close enough to frame the low and battle views), the rest are the
# far range of the first pass.
PEAKS = [(-290.0, 400.0, 250.0, 170.0), (-110.0, 372.0, 200.0, 140.0), (60.0, 420.0, 290.0, 180.0), (-470.0, 450.0, 240.0, 200.0), (230.0, 500.0, 330.0, 220.0),
         (-360.0, 640.0, 520.0, 420.0), (-80.0, 560.0, 430.0, 330.0), (230.0, 720.0, 600.0, 460.0), (-640.0, 760.0, 470.0, 420.0), (560.0, 980.0, 640.0, 520.0)]
PEAKS_AXIS = [(420.0, 420.0, 360.0, 230.0), (700.0, 700.0, 720.0, 520.0)]
# The shelf (third pass, 9 Dec 2026, the owner: "increase the distance between the edge of the map and any mountain
# elevations. When we pan the camera to it, it runs into the mountain"): behind the foot's rock band the land stays a
# low wooded shelf (SHELF_RISE over SHELF metres) before the slopes and the peaks start, so the overview camera at the
# pan's limit (the map's side, 52 m behind the foot) has open air behind it at every zoom: the eye of the shallow
# Battlefield angle stands 82 m back and 13 m up at zoom 0.3, 250 m and 76 m at 0.6, 365 m and 145 m at 0.75. The peaks
# and the far range stand SHELF further out (the axis' peaks 0.75 of it each way); `--camera` checks it.
SHELF, SHELF_RISE = 420.0, 9.0
PEAKS = [(a, b + SHELF, c, d) for (a, b, c, d) in PEAKS]
PEAKS_AXIS = [(a + 0.75 * SHELF, b + 0.75 * SHELF, c, d) for (a, b, c, d) in PEAKS_AXIS]


def stream_level(y):
    """The falls' stream north of its lip: nearly level across the shelf (1.2 %), then 5 % up into the mountains."""
    d = np.maximum(np.asarray(y, np.float64) - LIP[1], 0.0)
    return LIP[2] + 0.012 * np.minimum(d, SHELF) + 0.05 * np.maximum(d - SHELF, 0.0)
# crags: rock the slopes are built up to round the waterfall's lip and over the home mines (x, y, rise above the land, radius)
CRAGS = [(160.0, 262.0, 30.0, 42.0), (-104.0, 240.0, 12.0, 26.0)]


def stream_x(y):
    """Where the falls' stream runs (its x at a y north of the lake)."""
    return np.interp(y, [230.0, 300.0, 420.0, 700.0, 1600.0], [160.0, 168.0, 186.0, 215.0, 260.0])


def mountain(X, Y):
    """The mountains of the north and east edges, above the land under them. Second pass (8 Dec 2026, the owner: "it
    reads as a canyon"): no longer tall pale walls straight out of the map but a stepped, FORESTED hillside: a first band
    of rock of 6 to 10 m at the plateau's edge (a cliff where the game wants one), then ledges climbing about 40 m over
    the next 120 m, spurs and gullies along it (the foot wanders in long lobes), and beyond it the snow peaks, close.
    The west's and south's low hills round the sea; a gorge for the falls' stream."""
    X0, Y0 = X, Y
    X, Y = np.minimum(X0, Y0), np.maximum(X0, Y0)                    # (the noise of the north side is the east side's)
    def ridged(scale, seed, octaves=4):
        v, amp, tot = 0.0, 1.0, 0.0
        for o in range(octaves):
            n = 1.0 - np.abs(noise(X, Y, scale / 2 ** o, seed + o * 7) * 2.0 - 1.0)
            v, tot, amp = v + amp * n * n, tot + amp, amp * 0.5
        return v / tot
    r1 = ridged(380.0, 911)
    r2 = ridged(140.0, 921)
    # spurs and gullies: the foot wanders 9 m quickly and 16 m in long lobes
    wob = 9.0 * (noise(X, Y, 41.0, 931) - 0.5) * 2.0 + 16.0 * (noise(X, Y, 95.0, 935) - 0.5) * 2.0
    yn = Y0 + wob
    xe = X0 + wob
    foot_n = 228.0 + 6.0 * (noise(X0, X0 * 0.0, 70.0, 941) - 0.5) * 2.0 * (1.0 - smooth(X0, 90.0, 130.0)) + 4.0 * smooth(X0, 90.0, 130.0)
    foot_e = 228.0 + 6.0 * (noise(Y0, Y0 * 0.0, 70.0, 941) - 0.5) * 2.0 * (1.0 - smooth(Y0, 90.0, 130.0)) + 4.0 * smooth(Y0, 90.0, 130.0)
    band = 7.0 + 3.5 * r2                                             # (the first rock band's height)
    # (the shelf's far edge wanders in long lobes, 330 to 510 m behind the foot: the slopes' foot is no ruled line)
    sh = SHELF + 90.0 * (noise(X, Y, 260.0, 943) - 0.5) * 2.0

    def slope(d):
        return band * smooth(d, 0.0, 5.0) + SHELF_RISE * smooth(d, 5.0, SHELF) + 30.0 * smooth(d - sh, 4.0, 85.0) + 26.0 * smooth(d - sh, 50.0, 170.0)
    hn = slope(yn - foot_n)
    he = slope(xe - foot_e)
    h = np.maximum(hn, he) + 0.25 * np.minimum(hn, he)
    dd = np.maximum(yn - foot_n, xe - foot_e)
    h = h * (0.8 + 0.2 * r1) + 4.0 * r2 * smooth(dd, 10.0, 90.0) + 5.0 * r2 * smooth(dd - sh, 10.0, 90.0)
    # the peaks beyond: ridged crests rising from about 60 m behind the foot, and the peaks, snow-capped
    r3 = ridged(300.0, 951)
    massif = smooth(dd - sh, 70.0, 420.0) * (150.0 * r3 ** 2.0 + 60.0 * r2 ** 1.2)      # (low saddles between the peaks: each reads by itself)
    for (px, py, ph, pr) in PEAKS + [(b, a, c, d) for (a, b, c, d) in PEAKS] + PEAKS_AXIS:
        dist = np.hypot(X0 - px, (Y0 - py) * 1.1 if px < py else (Y0 - py)) / (pr * 1.25)
        massif = np.maximum(massif, ph * np.clip(1.0 - dist, 0.0, 1.0) ** 1.35 * (0.74 + 0.26 * r2) * smooth(dd - sh, 45.0, 150.0))
    h = np.maximum(h, massif + 0.6 * h)
    for (cx, cy, rise, rad) in CRAGS + [(b, a, c, d) for (a, b, c, d) in CRAGS[1:]]:
        back = (Y0 - cy) if cy > cx else (X0 - cx)                 # (only behind the face: nothing towards the map)
        c = rise * (1.0 - smooth(np.hypot(X0 - cx, Y0 - cy), rad * 0.45, rad)) * smooth(back, -24.0, -12.0)
        h = np.maximum(h, c)
    # the west's and the south's low hills (none where the sea is): the valley opens to the coast
    fw = 22.0 * smooth(-X0 - 262.0 + wob, 0.0, 260.0) * (0.5 + 0.5 * r1)
    fs = 22.0 * smooth(-Y0 - 262.0 + wob, 0.0, 260.0) * (0.5 + 0.5 * r1)
    seaw = smooth(sea_sdf(X0, Y0), 20.0, 160.0)
    h = np.maximum(h, np.maximum(fw, fs) * seaw)
    # the falls' gorge: the stream from the north cuts the slopes down to its own level
    gx = stream_x(Y0)
    gd = np.abs(X0 - gx)
    # (second pass: a V cut down to the stream's own level, its sides at 0.8; the first pass blended a cut 19 m under the
    # stream into the slopes over 40 m, which made each side of the gorge a sheer face of up to 200 m in the peaks)
    gz = stream_level(Y0) - 2.0
    behind = smooth(Y0, LIP[1] - 4.0, LIP[1] + 2.0)
    cut = np.minimum(h, gz + 0.8 * np.maximum(gd - 5.0, 0.0) + 4.0 * (noise(X0, Y0, 23.0, 933) - 0.5))
    h = h * (1.0 - behind) + cut * behind
    return h


def sea_sdf(X, Y):
    """Metres from the coast (< 0 in the sea)."""
    dx, dy = X - SEA_C[0], Y - SEA_C[1]
    th = np.abs(np.arctan2(dy, dx) - math.pi / 4.0)                 # (the same at a point and its mirror)
    xa, ya = np.minimum(X, Y), np.maximum(X, Y)
    r = SEA_R * lobe(th * 3.0, 17, (0.05, 0.04, 0.03)) + 9.0 * (fbm(xa, ya, 37.0, 951, 2) - 0.5) * 2.0
    # (and beyond the bay the open sea to the south-west horizon)
    line = (X + Y) / math.sqrt(2.0) + 330.0 + 25.0 * (fbm(xa, ya, 160.0, 953, 2) - 0.5) * 2.0
    return np.minimum(np.hypot(dx, dy) - r, line)


def lake_sdf(X, Y):
    cx, cy, rx, ry = LAKE
    th = np.arctan2(Y - cy, X - cx)
    rho = np.hypot((X - cx) / rx, (Y - cy) / ry) / lobe(th, 5, (0.06, 0.05, 0.03))
    a = (rho - 1.0) * ry
    b = np.hypot(X - PLUNGE[0], Y - PLUNGE[1]) - PLUNGE[2]
    c = np.maximum(np.abs(X - PLUNGE[0]) - PLUNGE[2] + 0.5, np.abs(Y - (PLUNGE[1] + LAKE[1] + LAKE[3]) * 0.5) - (PLUNGE[1] - LAKE[1] - LAKE[3]) * 0.5 - 1.0)
    return np.minimum.reduce([a, b, c])


def isle_rho(X, Y, ra, rb, seed, amps=(0.09, 0.07, 0.05)):
    a, b = to_ab(X, Y)
    th = np.arctan2(np.abs(b) / rb, a / ra)                          # (|b|: the same on both sides of the river's line)
    return np.hypot(a / ra, b / rb) / lobe(th, seed, amps)


def base(X, Y):
    """The smooth land (before benches, water and paths), anywhere: the lands round the map continue it."""
    X, Y = np.asarray(X, np.float64), np.asarray(Y, np.float64)
    num = np.zeros(X.shape)
    den = np.zeros(X.shape)
    for (px, py, pz) in CTRL:
        w = 1.0 / ((X - px) ** 2 + (Y - py) ** 2 + R0 * R0) ** 2
        num += w * pz
        den += w
    h = num / den
    # the contours wander (the noise is the same at a point and its mirror: the two sides stay one ground)
    xa, ya = np.minimum(X, Y), np.maximum(X, Y)
    h = h + 2.6 * (fbm(xa, ya, 64.0, 211, 3) - 0.5) * 2.0
    h = np.maximum(h, h + mountain(X, Y) * 1.0)
    # the falls' stream crosses the shelf on a low swell of the land (the shelf is under the falls' lip: without it the
    # stream's bed would stand over the ground as a wall): the stream's level and 3 m, easing down over 170 m each side
    gd = np.abs(X - stream_x(Y))
    swell = (stream_level(Y) + 3.0 + 2.0 * (noise(X, Y, 31.0, 937) - 0.5)) * (1.0 - smooth(gd, 30.0, 170.0)) * smooth(Y, LIP[1] - 8.0, LIP[1] - 2.0)
    swell = swell * (1.0 - smooth(Y, LIP[1] + SHELF - 30.0, LIP[1] + SHELF + 90.0))       # (only across the shelf: in the mountains the stream has its gorge)
    cut = stream_level(Y) - 2.0 + 0.8 * np.maximum(gd - 5.0, 0.0)                # (its gorge, as mountain() cuts it)
    h = np.maximum(h, np.minimum(swell, np.where(Y > LIP[1] - 2.0, cut, 1e9)))
    # the coast: a beach, then the land
    sd = sea_sdf(X, Y)
    beach_w = 7.0 + 9.0 * noise(X, Y, 45.0, 961)
    beach = 0.55 + 0.05 * np.maximum(sd, 0.0)
    h = np.where(sd < beach_w + 8.0, np.minimum(h, beach + (h - beach) * smooth(sd, beach_w, beach_w + 3.0)), h)
    h = np.where(sd < 0.0, np.maximum(SEA - 0.6 + 0.12 * sd, -7.0), h)
    return h


def wild_steps(xa, ya, mnt):
    """How the mountains' slopes are benched (second pass): the first rock band at the foot sheer; above it, in patches
    (a third of the slope), the risers laid back into grassy slopes between the rock ledges, so the hillside reads as
    ledges, grass lips and stands of pines, not one wall. The pairing light (0.3): many low ledges, not a few tall faces.
    -> (soft, pair) where the mountains are."""
    up = smooth(mnt, 11.0, 18.0)                                     # (above the first band)
    soft = up * smooth(fbm(xa, ya, 34.0, 207, 2), 0.42, 0.56) * 0.95
    pair = 0.3 + 0.2 * smooth(fbm(xa, ya, 60.0, 208, 2), 0.4, 0.6)
    return soft, pair


def terrace(b, soft, pair):
    """The smooth land -> benches of LEVELS with sheer risers (or slopes where soft is 1); `pair` draws every second
    riser towards the next, so two drops make one taller stepped face."""
    k = np.clip(np.searchsorted(LEVELS, b, side="right") - 1, 0, len(LEVELS) - 2)
    lo, hi = LEVELS[k], LEVELS[k + 1]
    t = k + np.clip((b - lo) / (hi - lo), 0.0, 1.0)
    u = t / 2.0
    t = 2.0 * (u + pair / (2.0 * math.pi) * (np.cos(2.0 * math.pi * u) - 1.0))
    k = np.clip(np.floor(t).astype(int), 0, len(LEVELS) - 2)
    f = t - k
    rho = 0.006 + 0.994 * soft ** 1.6
    return LEVELS[k] + (LEVELS[k + 1] - LEVELS[k]) * smooth(f, 1.0 - rho, 1.0)


# ------------------------------------------------------------------ the river
SOUTH_AT = (-114.0, -114.0)                        # the south bridge: where the meadow and coast roads of both sides meet the south stem
_W = dict(stem_n=[(145, 151), (126, 130), (104, 104), (78, 80), (56, 56)],
          arm_w=[AB(79, 0), AB(62, 17), AB(38, 33), AB(12, 41), AB(0, 42), AB(-14, 41.5), AB(-42, 35), AB(-63, 20), AB(-79, 0)],      # (a long lens: pointed where the stems part and meet, no round moat)
          stem_s=[(-56, -56), (-80, -84), (-100, -101), (-114, -114), (-128, -127), (-160, -158), (-190, -192), (-240, -238), (-300, -300)])
REACH = dict(
    upper=dict(pts=[(262, 1500), (220, 800), (190, 520), (176, 380), (166, 300), (161, 262), (160, 242), (160, 228)], w=3.6, depth=0.6),
    stem_n=dict(pts=_W["stem_n"], w=6.4, depth=1.0),
    arm_w=dict(pts=_W["arm_w"], w=5.0, depth=1.0),
    arm_e=dict(pts=[mir(p) for p in _W["arm_w"]], w=5.0, depth=1.0),
    stem_s=dict(pts=_W["stem_s"], w=7.6, depth=1.2),
)
# the water's level along each reach (downstream order: (fraction of the reach, level)): pools and falls are made from it
PROFILE = dict(stem_n=[(0.0, 15.75), (1.0, 11.0)], arm_w=[(0.0, 11.0), (1.0, 6.0)], arm_e=[(0.0, 11.0), (1.0, 6.0)], stem_s=[(0.0, 6.0), (0.62, 1.5), (0.78, 0.25), (1.0, 0.0)])
# (south, 9 Dec 2026, the owner: "at the bottom of that same map, also needs a bridge": the meadow and coast roads of both
# sides met the south stem on 10 m banks with nothing across; a third arch bridge on the river's line, the roads brought
# down to its ends)
BRIDGE_AT = dict(west=("arm_w", AB(0, 42)), east=("arm_e", AB(0, -42)), falls=("lake", (160.0, 214.0)), south=("stem_s", SOUTH_AT))
BRIDGE_LEN = dict(west=16.0, east=16.0, falls=15.0, south=16.0)
DECK = dict(west=2.25, east=2.25, falls=1.5, south=2.25)       # the deck over the water
DS = 0.5
REACH_SLOPE, MAX_STEP, MIN_STEP, FALL_SPACING = 0.004, 1.0, 0.5, 30.0
CURL_TILE, CURL_AMOUNT = 110.0, 7.0
BANK_ANGLE, SHOULDER_MIN, SHOULDER_MAX = 34.0, 3.0, 8.0
STEEP_NARROW = 4.0
SCOUR, BAR = 0.5, 0.75


def resample(x, y, ds=DS):
    s = np.concatenate([[0.0], np.cumsum(np.hypot(np.diff(x), np.diff(y)))])
    t = np.linspace(0.0, s[-1], max(2, int(round(s[-1] / ds)) + 1))
    return np.interp(t, s, x), np.interp(t, s, y), t


def curl(x, y):
    def psi(x, y):
        return noise(x, y, CURL_TILE, 401) + 0.5 * noise(x, y, CURL_TILE * 0.5, 402)
    e = 1.0
    return (psi(x, y + e) - psi(x, y - e)) / (2 * e) * CURL_TILE * 0.5, -(psi(x + e, y) - psi(x - e, y)) / (2 * e) * CURL_TILE * 0.5


def frame(x, y):
    tx, ty = np.gradient(x), np.gradient(y)
    L = np.hypot(tx, ty) + 1e-9
    tx, ty = tx / L, ty / L
    return tx, ty, -ty, tx


def box1(a, half):
    return ndimage.uniform_filter1d(a, 2 * half + 1, mode="nearest") if half > 0 else a


def step_bed(ref, ds, end=None):
    n = len(ref)
    y = ref.copy()
    if end is not None:
        y[-1] = min(ref[-1], end)
    falls = []
    last = n - 1
    for i in range(n - 2, -1, -1):
        b = min(ref[i], y[i + 1] + REACH_SLOPE * ds)
        deficit = ref[i] - b
        if deficit >= MAX_STEP or (deficit >= MIN_STEP and (last - i) * ds >= FALL_SPACING):
            b = y[i + 1] + math.floor((ref[i] - y[i + 1]) / SLAB) * SLAB
            falls.append((i, b - y[i + 1]))
            last = i
        y[i] = b
    return y, falls


def network():
    R = {}
    for name, d in REACH.items():
        pts = chaikin([(float(a), float(b)) for a, b in d["pts"]], 3)
        x, y, s = resample(np.array([p[0] for p in pts]), np.array([p[1] for p in pts]))
        fade = smooth(s, 0.0, 30.0) * (1.0 - smooth(s, s[-1] - 30.0, s[-1]))
        for b, (rn, (bx, by)) in BRIDGE_AT.items():
            if rn == name:
                fade = fade * smooth(np.hypot(x - bx, y - by), 8.0, 26.0)
        if name == "upper":
            fade = fade * 0.0
        if name in ("arm_w", "arm_e"):
            fade = fade * 1.25                                           # (the arms wander: Keep Rock is no moat's island)                                            # (the arms keep the island's shape; the falls' stream its gorge)
        tx, ty, nx, ny = frame(x, y)
        fx, fy = curl(np.minimum(x, y), np.maximum(x, y))
        push = CURL_AMOUNT * fade * (fx * nx + fy * ny)
        s_old = s
        x, y, s = resample(x + push * nx, y + push * ny)
        fade = np.interp(s / s[-1], s_old / s_old[-1], fade)
        x, y = box1(x, 3), box1(y, 3)
        tx, ty, nx, ny = frame(x, y)
        w0 = d["w"] * (1.0 + 0.22 * (noise(s, s * 0.0, 33.0, 411 + len(name)) - 0.5) * 2.0)
        for b, (rn, (bx, by)) in BRIDGE_AT.items():
            if rn == name:
                near = 1.0 - smooth(np.hypot(x - bx, y - by), 5.0, 16.0)
                w0 = w0 * (1 - near) + np.minimum(w0, 4.6) * near
        wl = wr = w0
        if name in PROFILE:
            f = s / s[-1]
            pf = PROFILE[name]
            ref = np.interp(f, [p[0] for p in pf], [p[1] for p in pf])
        else:
            ref = np.where(y > LIP[1], stream_level(y), 16.0)
            ref = np.minimum.accumulate(ref)
        R[name] = dict(x=x, y=y, s=s, nx=nx, ny=ny, tx=tx, ty=ty, w0=w0, wl=wl, wr=wr, ref=ref, depth=d["depth"])
    u = R["upper"]
    lip = int(np.argmax(lake_sdf(u["x"], u["y"]) < 0.0))
    for k in list(u):
        if isinstance(u[k], np.ndarray):
            u[k] = u[k][:lip + 1]
    falls = {}
    R["stem_s"]["lvl"], falls["stem_s"] = step_bed(R["stem_s"]["ref"], DS)
    for a in ("arm_w", "arm_e"):
        R[a]["lvl"], falls[a] = step_bed(R[a]["ref"], DS, end=R["stem_s"]["lvl"][0])
    R["stem_n"]["lvl"], falls["stem_n"] = step_bed(R["stem_n"]["ref"], DS, end=max(R["arm_w"]["lvl"][0], R["arm_e"]["lvl"][0]))
    lake = 16.0
    R["upper"]["lvl"], falls["upper"] = step_bed(R["upper"]["ref"], DS)
    for name, r in R.items():
        r["lvl"] = np.floor(r["lvl"] / SLAB + 1e-6) * SLAB
        if name == "stem_n":
            r["lvl"] = np.minimum(r["lvl"], lake)
        n = len(r["lvl"])
        pool = np.zeros(n)
        for (i, hgt) in falls[name]:
            L = max(2, int(0.75 * 2.0 * r["w0"][i] / DS))
            j = np.arange(i + 1, min(n, i + 1 + L))
            pool[j] = np.maximum(pool[j], 0.5 * min(hgt, 3.0) * (1.0 - (j - i - 1) / float(L)))
        r["pool"] = pool
        grade = box1(np.abs(np.gradient(r["lvl"], DS)), int(6.0 / DS))
        k = 1.0 / (1.0 + 2.0 * STEEP_NARROW * np.minimum(grade, 0.1))
        r["wl"], r["wr"], r["w0"] = r["wl"] * k, r["wr"] * k, r["w0"] * k
        ang = np.arctan2(r["ty"], r["tx"])
        kappa = np.gradient(np.unwrap(ang), DS)
        width = 2.0 * float(r["w0"].mean())
        kappa = box1(kappa, max(1, int(0.5 * width / DS)))
        lag = max(1, int(0.5 * width / DS))
        kl = np.concatenate([np.full(lag, kappa[0]), kappa[:-lag]]) if n > lag else kappa
        r["lean"] = np.clip(-kl * width / 0.4, -1.0, 1.0)
        r["falls"] = falls[name]
    u = R["upper"]
    names = list(R)
    cat = lambda k: np.concatenate([R[nm][k] for nm in names])
    S = dict(x=cat("x"), y=cat("y"), nx=cat("nx"), ny=cat("ny"), lvl=cat("lvl"), wl=cat("wl"), wr=cat("wr"), lean=cat("lean"), pool=cat("pool"),
             depth=np.concatenate([np.full(len(R[nm]["x"]), R[nm]["depth"]) for nm in names]))
    S["tree"] = cKDTree(np.stack([S["x"], S["y"]], axis=1))
    bridges = {}
    for b, (rn, (bx, by)) in BRIDGE_AT.items():
        if rn == "lake":
            c, n = (bx, by), (1.0, 0.0)
            water = lake
        else:
            r = R[rn]
            i = int(np.argmin(np.hypot(r["x"] - bx, r["y"] - by)))
            c = (float(r["x"][i]), float(r["y"][i]))
            n = (float(r["nx"][i]), float(r["ny"][i]))
            water = float(r["lvl"][i])
        L = BRIDGE_LEN[b]
        a = (c[0] + n[0] * L / 2, c[1] + n[1] * L / 2)
        e = (c[0] - n[0] * L / 2, c[1] - n[1] * L / 2)
        if (a[0] - a[1]) > (e[0] - e[1]):
            a, e = e, a                                              # a: the north-west side's end
        bridges[b] = dict(a=a, b=e, z=float(slabs(water + DECK[b])), water=water)
    # (the two arch bridges are one bridge mirrored: the same deck)
    zz = max(bridges["west"]["z"], bridges["east"]["z"])
    bridges["west"]["z"] = bridges["east"]["z"] = zz
    return dict(R=R, S=S, lake=lake, lip=LIP, bridges=bridges)


def river_field(NET, X, Y, reach=70.0):
    S = NET["S"]
    d, i = S["tree"].query(np.stack([X.ravel(), Y.ravel()], axis=1), distance_upper_bound=reach, workers=-1)
    far_ = ~np.isfinite(d)
    i = np.where(far_, 0, i)
    d = np.where(far_, 1e3, d).reshape(X.shape)
    i = i.reshape(X.shape)
    side = np.sign((X - S["x"][i]) * S["nx"][i] + (Y - S["y"][i]) * S["ny"][i])
    side = np.where(side == 0, 1.0, side)
    W = np.where(side > 0, S["wl"][i], S["wr"][i])
    return dict(D=d, lvl=S["lvl"][i], W=W, side=side, lean=S["lean"][i], pool=S["pool"][i], depth=S["depth"][i])


# ------------------------------------------------------------------ the sites (the north-west side; the south-east is the mirror)
CASTLE0 = (-178.0, 160.0)
CASTLE1 = mir(CASTLE0)
TOWER0 = (-140.0, 132.0)
HUB0 = (-128.0, 118.0)                             # where the base's roads leave it
PADS = dict(
    town0=(-170.0, 156.0, 54.0, 44.0, 32.0, 16.0),
    # the home mine's yard under the mountain wall, the Falls Mine's yard, Keep Rock's yard and top, the mesas
    yard0=(-104.0, 218.0, 13.0, 9.0, 32.0, 6.0),
    falls_yard=(214.0, 214.0, 12.0, 12.0, 18.0, 6.0),
    shore_n=(118.0, 218.0, 20.0, 6.0, 18.0, 5.0),
    shore_e=(218.0, 118.0, 6.0, 20.0, 18.0, 5.0),
    cottage=(-232.0, -20.0, 14.0, 12.0, 32.0, 7.0),
    flat_w=(-120.0, 60.0, 12.0, 10.0, 0.0, 6.0),
    flat_nw=(-60.0, 150.0, 14.0, 12.0, 0.0, 6.0),
    flat_lake=(80.0, 150.0, 12.0, 9.0, 0.0, 6.0),
)
for _k in list(PADS):
    if _k.endswith("0"):
        PADS[_k[:-1] + "1"] = mir(PADS[_k][:2]) + PADS[_k][3:1:-1] + PADS[_k][4:]
    elif _k in ("cottage", "flat_w", "flat_nw", "flat_lake"):
        PADS[_k + "_se"] = mir(PADS[_k][:2]) + PADS[_k][3:1:-1] + PADS[_k][4:]
PADS["fold"] = PADS.pop("cottage_se")              # (the south mesa: the old sheepfold)
# ---- THE HARBOURS (10 Dec 2026, the owner: "we want the boats to be able to integrate and interact with this new water
# system"; no second-generation map had a harbour, so the bay gets one a side: Docs/UE59/WATER_GEN2.md, "Boats").
# The north-west side's on the bay's north shore, the south-east's its mirror on the east shore. In a harbour's own
# frame a runs along the quay and b out to sea (Haven Sound's, Tools/blender/havensound_layout.py `_port`): a stone
# quay 52 m long and 16 m deep at DOCK_Z, built out over the old waterline, with the T pier (SM_Dock) on its edge;
# before it the bay is dredged (PORT_BASIN m deep from the quay's wall out past where a ship lines up for a slip,
# Tools/ue/dress_harbours.py: 55 m), so a hull floats alongside. The beach's road ("beach2") ends on the quay.
DOCK_Z = SEA + 1.0
PORT_A, PORT_B = (-28.0, 24.0), 16.0               # the quay along the shore (m either side of the origin) and out to sea
PORT_BASIN, PORT_REACH, PORT_SIDE = 3.0, 64.0, 6.0  # the dredged water: its depth, how far out from the quay, how far past its ends
# The shore there is a 10 m terrace that falls to the water in a few metres, so the quay has its own way down: a RAMP
# cut along the back of the quay, RAMP_W wide, from the quay's level at RAMP_LOW (a) up westwards at RAMP_GRADE to the
# terrace, where a short link joins it to the beach's road. (The road's old spur to the water, "beach2", fell off the
# terrace's edge: 183 % at its end. It is gone.)
RAMP_LOW, RAMP_GRADE, RAMP_W = 20.0, 0.2, 7.0


def rot(x, y, deg):
    a = math.radians(deg)
    return (x * math.cos(a) - y * math.sin(a), x * math.sin(a) + y * math.cos(a))


def port(team, origin, yaw, flip):
    """A harbour. origin: the middle point of the quay's landward side; yaw: the pier's turn (0: it runs out south,
    -90: west); flip: -1 the mirror image (the harbour house on the other side of the pier)."""
    def at(a, b):
        dx, dy = rot(flip * a, -b, yaw)
        return (round(origin[0] + dx, 3), round(origin[1] + dy, 3))

    def rect(a0, b0, a1, b1):
        p, q = at(a0, b0), at(a1, b1)
        return (min(p[0], q[0]), min(p[1], q[1]), max(p[0], q[0]), max(p[1], q[1]))

    turn = 180.0 if flip > 0 else 0.0
    return dict(team=team, origin=origin, yaw=yaw, flip=flip, at=at, quay=rect(PORT_A[0], 0.0, PORT_A[1], PORT_B),
                basin=rect(PORT_A[0] - PORT_SIDE, PORT_B, PORT_A[1] + PORT_SIDE, PORT_B + PORT_REACH),
                dock=(at(10.0, PORT_B), yaw), middle=at(-2.0, PORT_B * 0.5),
                things=[("SM_Port_Warehouse",) + at(13.0, 6.5) + (yaw,), ("SM_Port_Crane",) + at(-19.0, PORT_B - 4.0) + (yaw + turn,)],
                # the side's troop ship (SM_TroopShip, tagged TroopShip:<team>): across the pier's head, as on Haven Sound
                ship=at(10.0 - 0.625, PORT_B + 16.525) + (yaw + turn,))


PORT_AT = (-228.0, -110.0)
PORTS = [port(0, PORT_AT, 0.0, 1.0), port(1, mir(PORT_AT), -90.0, -1.0)]
for _pt in PORTS:                                  # (level ground: a pad each, as the towns' and the yards')
    _q = _pt["quay"]
    PADS["port%d" % _pt["team"]] = ((_q[0] + _q[2]) * 0.5, (_q[1] + _q[3]) * 0.5, (_q[2] - _q[0]) * 0.5, (_q[3] - _q[1]) * 0.5, DOCK_Z, 4.0)


def in_rect(X, Y, r):
    return (X >= r[0]) & (X <= r[2]) & (Y >= r[1]) & (Y <= r[3])
MINES = dict(
    mine0=((-104.0, 228.5), 0.0, 0),               # (the portal's threshold, its yaw: the mouth faces -Y turned by it, the team)
    mine1=((228.5, -104.0), -90.0, 1),
    falls=((226.0, 226.0), -45.0, "Neutral"),
    keep=(AB(36.0, 0.0), 135.0, "Neutral"),
)
RUINS_AB = (-4.0, 0.0)
RUINS = AB(*RUINS_AB)                              # the keep's ruins on Keep Rock's top
# the keep's yard, in the island's frame round RUINS (the keep is turned along the island: its X is a, its Y is b): the half
# sizes of the ground SM_RD_KeepRuin stands on (its walls, its tower's stump, its spilled blocks: bounds 20.1 x 18 m),
# the grade of the grass bank that comes down from it to the ground about (1 in 2) and how far out that bank may go (it
# stops short of the rock's brink and of the ledges cut in its faces, 7 m and more from the yard: no cliff changes).
KEEP_YARD = (10.75, 9.75, 0.5, 6.0)
PATH_WIDTH = 3.0
BRIDGE_ROAD = 4.5                                  # a road's width where it meets a bridge
SHOULDER = 0.6
PATH_GRADE, PATH_CUT = 0.115, 3.0
LEDGE = ("isle_up_nw", "isle_up_se", "top")         # paths cut into a face as a ledge: no banks laid back


def paths(B):
    """[(name, nodes)]: the north-west side's paths; the south-east's are their mirrors (the island's own paths are
    written once a side)."""
    bw, bf, bs = B["west"], B["falls"], B["south"]
    # (third pass: the island's paths start AT the bridge's island end, at the deck's level. They started 3.8 m from it,
    # outside the 3 m a path's end is pinned within, 1.4 m over the deck: the bridge's landing was a pit with a sheer
    # step of 1 to 1.4 m up to the path, on both arms; units got round it only by a stair of full blocks beside it)
    isle_w = bw["b"]
    nw = [
        ("base_mine", [(-132.0, 190.0), (-120.0, 206.0), (-104.0, 214.0)]),
        ("base_down", [HUB0, (-104.0, 104.0), (-80.0, 116.0), (-60.0, 108.0), (-58.0, 90.0), (-82.0, 80.0), (-98.0, 66.0), (-84.0, 52.0), (-62.0, 50.0), bw["a"]]),
        ("isle_yard", [isle_w, AB(16.0, 29.0), AB(32.0, 23.0), AB(40.0, 16.0), AB(46.0, 0.0)]),
        ("isle_up", [AB(40.0, 16.0), AB(30.0, 20.5), AB(22.0, 21.0), AB(0.0, 19.5), AB(-24.0, 16.0), AB(-36.0, 8.0), AB(-38.0, 0.0)]),
        ("lake", [(-118.0, 196.0), (-70.0, 182.0), (-30.0, 178.0), (10.0, 186.0), (48.0, 196.0), (84.0, 206.0), (110.0, 214.0), bf["a"]]),
        ("lake_low", [(-58.0, 90.0), (-30.0, 108.0), (20.0, 120.0), (60.0, 136.0), (84.0, 152.0), (104.0, 176.0), (110.0, 205.0)]),
        ("coast", [(-214.0, 118.0), (-236.0, 84.0), (-240.0, 40.0), (-236.0, 0.0), (-232.0, -20.0)]),
        ("meadow", [(-91.0, 59.0), (-96.0, 40.0), (-112.0, 4.0), (-124.0, -40.0), (-130.0, -84.0), (-131.0, -97.0), bs["a"]]),
        # (third pass: the mesa's road down. It left the cottage's pad at the pad's eased margin, 4.7 m under the mesa, and
        # fell 13 m in 116 m to end on a 10 m bank over the river: never joined to the mesa. Now from the pad's level
        # ground it winds down across the 19 m terrace, 210 m at the paths' grade, and joins the meadow road; the beach's
        # road leaves the meadow road)
        ("coast_down", [(-224.0, -30.0), (-212.0, -30.0), (-201.0, -22.0), (-193.0, -8.0), (-182.0, 8.0), (-178.0, 30.0), (-150.0, 34.0), (-130.0, 12.0), (-134.0, -12.0),
                        (-152.0, -28.0), (-148.0, -46.0), (-124.4, -47.0)]),
        ("beach", [(-127.0, -65.0), (-146.0, -68.0), (-162.0, -70.0), (-180.0, -75.0), (-200.0, -84.0), (-226.0, -92.0), (-250.0, -98.0), (-266.0, -100.0)]),
        # (the 19 m bench under the cottage's mesa: the old road's bank was its only way on; a track of its own down to the beach's road)
        ("bench", [(-272.0, -52.0), (-262.0, -56.0), (-250.0, -60.0), (-236.0, -66.0), (-222.0, -74.0), (-213.0, -88.0)]),
    ]
    out = []
    for name, pts in nw:
        out.append((name + "_nw", pts))
    for name, pts in nw:
        if name == "lake":                                  # (the south-east's runs up the lake's east shore to the yard: no footbridge)
            out.append((name + "_se", [mir(p) for p in pts[:-1]] + [(220.0, 140.0), (220.0, 172.0), (217.0, 196.0), (214.0, 204.0)]))
            continue
        se = [mir(p) for p in pts]
        if name == "meadow":
            se[-1] = bs["b"]
        elif name in ("isle_yard",):
            se[0] = B["east"]["a"]
        out.append((name + "_se", se))
    out.append(("falls_w", [bf["b"], (184.0, 214.0), (204.0, 212.0)]))
    out.append(("top", [AB(-38.0, 0.0), AB(-31.0, 0.0), AB(-20.0, 0.0)]))
    return out


def path_profile(pts, hgt, pins, earlier, level=None):
    """level: (the level ground's own height, NaN elsewhere) on the map's grid: where a path crosses a pad's level
    ground (a town, a yard, a build flat, a bridge's landing) it takes that height, and climbs to it and from it at the
    paths' grade. (Third pass: a pad held its ground and its eased margin against the path, so a road left a pad over
    whatever the margin was: full-block stairs of 50 to 62 cm a column where the bases' roads leave the plateau, a
    2.9 m step at a build flat.)"""
    q = chaikin([(float(a), float(b)) for a, b in pts], 2)
    x, y, s = resample(np.array([p[0] for p in q]), np.array([p[1] for p in q]))
    j = np.clip(((y + HALF) / CELL).astype(int), 0, N - 1)
    i = np.clip(((x + HALF) / CELL).astype(int), 0, N - 1)
    g = hgt[j, i]
    z = np.clip(box1(g, int(6.0 / DS)), g - PATH_CUT, g + PATH_CUT)
    pin = {}
    if level is not None:
        lv = level[j, i]
        for k in np.where(~np.isnan(lv))[0]:
            pin[int(k)] = float(lv[k])
    if earlier is not None:                                  # (where it crosses or runs onto an earlier path: that path's height)
        dd, mm = earlier[0].query(np.stack([x, y], axis=1))
        for k in np.where(dd < 0.8)[0]:
            pin.setdefault(int(k), float(earlier[1][mm[k]]))
    for k in (0, len(x) - 1):
        for (px, py, pz) in pins:
            if math.hypot(x[k] - px, y[k] - py) < 3.0:
                pin[k] = pz
        if k not in pin and earlier is not None:
            d, m = earlier[0].query([x[k], y[k]])
            if d < 4.0:
                pin[k] = float(earlier[1][m])
    lim = PATH_GRADE * DS
    for _ in range(80):
        for k, v in pin.items():
            z[k] = v
        for a in range(1, len(z)):
            z[a] = min(max(z[a], z[a - 1] - lim), z[a - 1] + lim)
        for k, v in pin.items():
            z[k] = v
        for a in range(len(z) - 2, -1, -1):
            z[a] = min(max(z[a], z[a + 1] - lim), z[a + 1] + lim)
    z = box1(z, 2)
    for k, v in pin.items():
        z[k] = v
    return x, y, z


# ------------------------------------------------------------------ the playable ground
def playable():
    xs = -HALF + CELL * (np.arange(N) + 0.5)
    X, Y = np.meshgrid(xs, xs)
    t0 = time.time()
    NET = network()
    B = NET["bridges"]
    RF = river_field(NET, X, Y)
    D, LV = RF["D"], RF["lvl"]
    b0 = base(X, Y)
    sds = sea_sdf(X, Y)
    # (the harbours' quays are built out over the old waterline: land, a metre and more from the sea within them)
    quay = np.zeros(X.shape, bool)
    basin = np.zeros(X.shape, bool)
    for pt in PORTS:
        q = pt["quay"]
        inq = in_rect(X, Y, q)
        sds = np.where(inq, np.maximum(sds, 0.75 + np.minimum.reduce([X - q[0], q[2] - X, Y - q[1], q[3] - Y])), sds)
        quay |= inq
        basin |= in_rect(X, Y, pt["basin"])
    sdl = lake_sdf(X, Y)
    dwater0 = np.minimum.reduce([D - RF["W"], sdl, sds])
    xa, ya = np.minimum(X, Y), np.maximum(X, Y)                      # (noise read in the north-west half: the mirror is the same)
    # ---- benches
    town = np.zeros(X.shape)
    for name in ("town0", "town1"):
        cx, cy, hx, hy, z, margin = PADS[name]
        town = np.maximum(town, pad_weight(X, Y, cx, cy, hx, hy, 30.0))
    mnt = mountain(X, Y)
    wild = smooth(mnt, 2.0, 6.0)                                     # (the mountains: not walked)
    soft = np.maximum.reduce([smooth(fbm(xa, ya, 52.0, 201, 2), 0.68, 0.78),
                              1.0 - smooth(dwater0, 4.0, 14.0),
                              0.35 * town,
                              (1.0 - smooth(sds, 10.0, 40.0)) * 0.0])
    soft_w, pair_w = wild_steps(xa, ya, mnt)
    soft = np.clip(soft * (1.0 - wild) + soft_w * wild, 0.0, 1.0)
    pair = 0.45 * smooth(fbm(xa, ya, 80.0, 205, 2), 0.25, 0.45)            # (more would sink a bench under the one below it)
    pair = pair * (1.0 - wild) + pair_w * wild
    h = terrace(b0, soft, pair)
    # gentle ground: blurred before it is quantised (not near a face)
    hs = gauss(h, 6.0)
    gy, gx = np.gradient(hs, CELL)
    faces = (ndimage.maximum_filter(h, 3) - ndimage.minimum_filter(h, 3)) > 0.7
    gentle = (1.0 - smooth(np.hypot(gx, gy), 0.10, 0.17)) * (1.0 - smooth(gauss(faces * 1.0, 5.0), 0.02, 0.15))
    h_raw = h.copy()
    h = h + gentle * (hs - h)
    # ---- Keep Rock: the island's low ground (rolling, not a flat ring), the rock (second pass, 8 Dec: an outcrop, not a
    # round mesa in a moat: a strongly lobed outline with spurs and bays, a shelf half way up in places and low steps of
    # rock at its foot, so its side is layered and broken; the top level for the keep)
    ir = isle_rho(X, Y, ISLE_A, ISLE_B, 31)
    rr = isle_rho(X, Y, ROCK_A, ROCK_B, 33, (0.17, 0.13, 0.09)) + 0.16 * (noise(xa, ya, 16.0, 34) - 0.5) + 0.05 * (noise(xa, ya, 6.0, 36) - 0.5)
    isle = ir < 1.25
    roll = 1.6 * (fbm(xa, ya, 22.0, 37, 2) - 0.5) * 2.0 * smooth(rr, 1.35, 1.7) * (1.0 - smooth(ir, 0.85, 1.05))
    h = np.where(isle, ISLE_Z + 0.25 * smooth(1.25 - ir, 0.0, 0.5) + np.maximum(roll, -0.3), h)
    shelf = noise(xa, ya, 12.0, 35)
    h = np.where(isle & (rr < 1.32) & (shelf > 0.6), 13.0, h)                              # (low steps of rock)
    h = np.where(isle & (rr < 1.17) & (shelf > 0.38), 16.5, h)                             # (a shelf half way up)
    h = np.where(isle & (rr < 1.0), ROCK_Z, h)
    # ---- the pads
    padz = {}
    pads_w = np.zeros(X.shape)
    pads = dict(PADS)
    for bname, b in B.items():
        (ax, ay), (bx, by) = b["a"], b["b"]
        L = math.hypot(bx - ax, by - ay)
        ux, uy = (bx - ax) / L, (by - ay) / L
        pads["bridge_%s_a" % bname] = (ax - ux * 1.6, ay - uy * 1.6, 2.4, 2.4, b["z"], 3.0)
        pads["bridge_%s_b" % bname] = (bx + ux * 1.6, by + uy * 1.6, 2.4, 2.4, b["z"], 3.0)
    for name, (cx, cy, hx, hy, z, margin) in pads.items():
        if name.startswith("flat_"):
            z = float(slabs(np.median(h_raw[(np.abs(X - cx) < hx) & (np.abs(Y - cy) < hy)])))
        padz[name] = z
        w = pad_weight(X, Y, cx, cy, hx, hy, margin)
        h = h * (1 - w) + z * w
        pads_w = np.maximum(pads_w, w)
    # the island's yard (the Keep mine) and top: level ground
    a_, b_ = to_ab(X, Y)
    kyard = (np.hypot((a_ - 42.0) / 12.0, b_ / 15.0) < 1.0) & isle
    h = np.where(kyard, ISLE_Z, h)
    # ---- the mines: a portal cut into a face, the face built up round it, cut benches stepping into the slope
    mine_mask = np.zeros(X.shape, bool)
    mines = {}
    for name, ((mx, my), yaw, team) in MINES.items():
        (ex, ey), (fx, fy) = mine_frame(mx, my, yaw)
        u, v = (X - mx) * ex + (Y - my) * ey, (X - mx) * fx + (Y - my) * fy      # v: into the hill
        floor = float(np.round(np.median(h[(np.abs(u) < 3.0) & (v > -10.0) & (v < -3.0)]) / SLAB) * SLAB)
        floor = {"mine0": 32.0, "mine1": 32.0, "falls": 18.0, "keep": ISLE_Z}[name]
        # the rock over the tunnel: at least 4.5 m over the floor round the mouth, more behind it
        over = floor + 5.0 + 2.5 * smooth(v, 0.0, 8.0) + 1.5 * (noise(X, Y, 3.0, 61) - 0.5)
        hood = (v > -0.2) & (np.abs(u) < 7.0 + 0.6 * np.maximum(v, 0.0)) & (v < 16.0)
        if name == "keep":
            hood &= isle
        h = np.where(hood, np.maximum(h, slabs(over)), h)
        # the yard in front: level, worn; benches stepping up at its sides (1.5 m a step, 2.5 m deep)
        yard = (v < 0.0) & (v > -18.0) & (np.abs(u) < 11.0 + 0.4 * np.maximum(-v - 6.0, 0.0))
        h = np.where(yard & (h < floor + 3.0) | yard & (np.abs(u) < 8.5), floor, h)
        side = (v < 2.0) & (v > -16.0) & (np.abs(u) >= 8.5) & (np.abs(u) < 17.0)
        bench = floor + 1.5 * np.ceil((np.abs(u) - 8.5) / 2.75)
        h = np.where(side & (h > bench), np.maximum(bench, floor), h)
        # the tunnel: a slot 4 m wide and 6.5 m deep into the hill (ground a unit can walk on; its roof is dressing)
        slot = (np.abs(u) < 2.0) & (v > -0.2) & (v < 6.5)
        h = np.where(slot, floor, h)
        mine_mask |= (np.abs(u) < 9.0) & (v > -6.0) & (v < 7.0)
        mines[name] = dict(pos=(mx, my), yaw=yaw, floor=floor, team=team, slot=slot)
    # ---- the river, the lake, the sea
    W = RF["W"]
    tt = np.clip(D / np.maximum(W, 1e-3), 0.0, 4.0)
    lean = RF["lean"]
    outer = (RF["side"] > 0) == (lean > 0)
    a_l = np.abs(lean)
    fsec = 1.0 - smooth(tt, 0.7, 1.0)
    sec = np.where(outer, fsec * (1.0 + SCOUR * a_l * smooth(tt / 0.6, 0.0, 1.0)), fsec * (1.0 - BAR * a_l * smooth(tt, 0.0, 1.0)))
    lake = sdl < 0.0
    sea = sds < 0.0
    lip = LV + 0.25
    e = D - W
    hb = gauss(h, 4.0)
    S = np.clip(1.5 * np.abs(hb - lip) / math.tan(math.radians(BANK_ANGLE)), SHOULDER_MIN, SHOULDER_MAX)
    S = S * np.where(outer, 1.0 - 0.3 * a_l, 1.0 + 0.5 * a_l)
    hold = np.maximum.reduce([pads_w, isle * (ir < 1.0) * 1.0, mine_mask * 1.0])
    keep_cliff = isle & (rr < 1.15)                                       # (Keep Rock's faces stand in the water)
    h = np.where((e > 0) & (e < S) & ~keep_cliff, lip + (h - lip) * (1.0 - (1.0 - smooth(e, 0.0, S)) * (1.0 - 0.6 * hold)), h)
    h = np.where((e > 0) & (D < 40.0), np.maximum(h, lip + 0.25 * smooth(e, 0.0, 6.0)), h)
    barzone = (~outer) & (a_l > 0.3) & (e > 0) & (e < 1.0 + 3.0 * a_l)
    LL = NET["lake"]
    Sl = np.clip(1.5 * np.abs(hb - (LL + 0.25)) / math.tan(math.radians(BANK_ANGLE)), SHOULDER_MIN, 6.0)
    under_falls = (np.hypot(X - PLUNGE[0], Y - PLUNGE[1]) < PLUNGE[2] + 7.0) & (Y > PLUNGE[1] - 2.0)
    shore = (sdl > 0) & (sdl < Sl) & ~under_falls
    h = np.where(shore, (LL + 0.25) + (h - (LL + 0.25)) * smooth(sdl, 0.0, Sl), h)
    h = np.where((sdl > 0) & (sdl < 25.0) & ~under_falls, np.maximum(h, LL + 0.25), h)
    # (9 Dec 2026, the wading contract below: a river's bed is wading water from bank to bank, 25 cm at the edge and
    # WADE_BED more in the middle whatever the reach's own depth was, no deeper in an outer bend; only the plunge pools
    # stay deep: POOL_BED and half the fall's height more)
    riverbed = LV - 0.25 - WADE_BED * np.minimum(sec, 1.0) - np.where(RF["pool"] > 0.02, (POOL_BED + RF["pool"]) * fsec, 0.0)
    lakebed = LL - 0.5 - 2.6 * smooth(-sdl, 0.0, 14.0) - 1.6 * np.exp(-((X - PLUNGE[0]) ** 2 + (Y - PLUNGE[1]) ** 2) / 49.0)
    river = (D < W) & ~sea & ~lake
    h = np.where(river, riverbed, h)
    h = np.where(lake, lakebed, h)
    h = np.where(sea, np.minimum(h, SEA - 0.5 + 0.1 * np.minimum(sds, 0.0)), h)
    h = np.where(sea, np.maximum(h, -7.0), h)
    water = np.where(river, LV, np.nan)
    water = np.where(lake, LL, water)
    water = np.where(sea, SEA, water)
    bed = ~np.isnan(water)
    dwater = ndimage.distance_transform_edt(~bed) * CELL
    # ---- the paths
    pathd = np.full(X.shape, 1e9)
    walkway = np.zeros(X.shape, bool)
    # (third pass: only a pad's level ground itself is held against a path, not its eased margin, and the path takes
    # the pad's height there: path_profile's `level`)
    level = np.full(X.shape, np.nan)
    for name, (cx, cy, hx, hy, z, margin) in pads.items():
        level = np.where((np.abs(X - cx) <= hx) & (np.abs(Y - cy) <= hy), padz[name], level)
    level = np.where(bed | mine_mask, np.nan, level)
    holdp = np.maximum.reduce([(~np.isnan(level)) * 1.0, mine_mask * 1.0, (dwater < 1.0) * 1.0])
    ends = [e for b in B.values() for e in (b["a"], b["b"])]
    pins = []
    for b in B.values():
        pins += [b["a"] + (b["z"],), b["b"] + (b["z"],)]
    for name, m in mines.items():
        (ex, ey), (fx, fy) = mine_frame(m["pos"][0], m["pos"][1], m["yaw"])
        pins.append((m["pos"][0] - fx * 12.0, m["pos"][1] - fy * 12.0, m["floor"]))
    pins.append(AB(-20.0, 0.0) + (ROCK_Z,))
    pins.append(AB(-38.0, 0.0) + (ROCK_Z,))
    pins.append(AB(46.0, 0.0) + (ISLE_Z,))
    pins.append((204.0, 212.0, 18.0))
    pins.append((214.0, 206.0, 18.0))
    done_xy, done_z = [], []
    PL = {}
    grades = {}
    XY = np.stack([X.ravel(), Y.ravel()], axis=1)
    for name, pts in paths(B):
        earlier = (cKDTree(np.concatenate(done_xy)), np.concatenate(done_z)) if done_xy else None
        px, py, pz = path_profile(pts, h, pins, earlier, level)
        PL[name] = (px, py, pz)
        grades[name] = float(np.max(np.abs(pz[8:] - pz[:-8])) / (8 * DS)) if len(pz) > 8 else 0.0
        print("  path %-14s %5.0f m, %.2f -> %.2f" % (name, len(pz) * DS, pz[0], pz[-1]))
        tr = cKDTree(np.stack([px, py], axis=1))
        d, i = tr.query(XY, distance_upper_bound=30.0, workers=-1)
        nearp = np.isfinite(d).reshape(X.shape)
        i = np.where(np.isfinite(d), i, 0).reshape(X.shape)
        d = np.where(np.isfinite(d), d, 1e3).reshape(X.shape)
        z = pz[i]
        # (a road is 3 m wide, and 4.5 m over its last metres to a bridge's end: a company goes onto the deck abreast)
        dend = np.min([np.hypot(px - ex, py - ey) for (ex, ey) in ends], axis=0)
        wide = PATH_WIDTH + (BRIDGE_ROAD - PATH_WIDTH) * (1.0 - smooth(dend, 9.0, 18.0))
        ee = d - wide[i] * 0.5
        core = (ee <= 0.0) & ~bed
        lim = np.maximum(ee, 0.0) * SHOULDER + 1e-3
        dz = h - z
        bank_h = z + lim * np.tanh(dz / lim)
        reach = (1.0 - smooth(ee - np.abs(dz) / SHOULDER, 4.0, 14.0)) * nearp
        apply = ~core & ~walkway & ~bed
        if name not in LEDGE:
            h = np.where(apply, h + reach * (1.0 - holdp) * (bank_h - h), h)
        h = np.where(core & (holdp < 0.5), z, h)
        walkway |= core
        pathd = np.minimum(pathd, d)
        done_xy.append(np.stack([px, py], axis=1))
        done_z.append(pz)
    for b in B.values():
        (ax, ay), (bx, by) = b["a"], b["b"]
        d, _, _ = VP.polyline(X, Y, [(ax, ay, 0), (bx, by, 0)])
        h = np.where((d < 3.2) & (h > b["z"]) & ~bed, b["z"], h)
        b["d"] = d
        # (third pass: a bridge's landing is the deck's level, whole. The river's laid-back bank ran through the landing's
        # pad, 50 to 70 cm under the deck at the bridge's very end: a step no troop takes on the east bridge's island
        # end. The landing: 2.8 m round a point 1.2 m beyond the end, its sides eased down as a path's are)
        L_ = math.hypot(bx - ax, by - ay)
        ux, uy = (bx - ax) / L_, (by - ay) / L_
        for (ex, ey, sg) in ((ax, ay, -1.0), (bx, by, 1.0)):
            dl = np.hypot(X - (ex + ux * sg * 1.2), Y - (ey + uy * sg * 1.2))
            h = np.where((dl < 2.8) & ~bed, b["z"], h)
            h = np.where((dl >= 2.8) & (dl < 14.0) & ~bed & ~walkway, np.maximum(h, b["z"] - SHOULDER * (dl - 2.8)), h)
    # ---- the harbours' ramps (see RAMP_LOW): the quay's landing behind its east end, the ramp up along its back, the
    # link to the beach's road on the terrace
    ramp = np.zeros(X.shape, bool)
    for pt in PORTS:
        rx, ry = rot(X - pt["origin"][0], Y - pt["origin"][1], -pt["yaw"])
        pa, pb = pt["flip"] * rx, -ry
        behind = (pb >= -RAMP_W) & (pb < 0.0)
        z_top = float(slabs(np.median(h[(pa > PORT_A[0] - 6.0) & (pa < PORT_A[0] + 6.0) & (pb > -RAMP_W - 6.0) & (pb < -RAMP_W)])))
        a_top = RAMP_LOW - (z_top - DOCK_Z) / RAMP_GRADE
        on = behind & (pa <= PORT_A[1]) & (pa >= a_top) & ~bed
        h = np.where(on, np.clip(DOCK_Z + RAMP_GRADE * (RAMP_LOW - pa), DOCK_Z, z_top), h)
        link = (pb >= -RAMP_W - 7.0) & (pb < -RAMP_W) & (pa >= a_top - 1.0) & (pa <= a_top + 5.0) & ~bed
        pt["ramp"] = dict(a_top=a_top, z_top=z_top, head=pt["at"](a_top + 2.0, -RAMP_W - 3.0), foot=pt["at"](RAMP_LOW + 2.0, -RAMP_W * 0.5))
        print("  harbour %d: quay %s at %.2f m, its ramp %.0f m long up to %.2f m (a %.1f), head %s" % (
            pt["team"], pt["quay"], DOCK_Z, RAMP_LOW - a_top, z_top, a_top, pt["ramp"]["head"]))
        ramp |= on | link
    walkway |= ramp
    pathd = np.minimum(pathd, ndimage.distance_transform_edt(~ramp) * CELL)
    # ---- the keep's yard (9 Dec 2026, the owner: "the castle in the middle is floating"). The keep's ruin stands at ROCK_Z,
    # the level the rock's top is given above, but the laid-back banks of the island's low roads (isle_yard, at 11 m, 25
    # to 30 m away) reach up over a face 10 m high and took the top down with them (a soft minimum): 0.4 to 1.5 m off
    # the ground under the keep's side walls, tower and spill, which hung in the air over a top left a ridge 6 to 8 m
    # wide. The ground the ruin stands on is level at ROCK_Z again, and a grass bank comes down from it to the ground
    # about. Only ever up, never a road, and no further out than KEEP_YARD[3].
    kd = np.hypot(np.maximum(np.abs(a_ - RUINS_AB[0]) - KEEP_YARD[0], 0.0), np.maximum(np.abs(b_ - RUINS_AB[1]) - KEEP_YARD[1], 0.0))
    h = np.where(isle & (rr < 1.0) & ~walkway & ~bed & (kd <= KEEP_YARD[3]), np.maximum(h, ROCK_Z - KEEP_YARD[2] * kd), h)
    # ---- slabs: quarter blocks everywhere (12.5 cm). (The first pass had gentle ground in eighth slabs: a gentle slope was
    # then a dense stair of 6 cm slivers, noise from every view; a quarter slab is half as many, each a clean little
    # terrace with its turf lip.) The blur before them (`gentle`) keeps their contours smooth curves.
    h = slabs(h)
    h = np.where(bed, np.minimum(h, water - 0.25), h)
    # ---- the wading contract (Docs/UE59/WATER_GEN2.md, 9 Dec 2026): how deep the water is says where troops wade.
    # Depths are quarter slabs; 75 cm or less is wading water, 1.25 m or more is not, nothing lies between.
    # A river: 25 to 75 cm from bank to bank, its plunge pools deep. The lake and the sea: a strip of WADE_STRIP from the
    # waterline (25 cm in the first column, 50 cm in the next), then a drop to 1.25 m at once and on down as before.
    # The coast first. (a) The sea's outline left a trench dry: columns under the sea's level, a column or two wide,
    # between the beach and the water (the runtime beach, UVLShore, used to cover it; a second-generation map has
    # none). They are sea. (b) A beach comes down to the waterline: within BEACH_RUN of the water, ground no higher
    # than BEACH_TOP is at most 25 cm over the sea at the waterline and a quarter slab more a column inland (a slope
    # of 1 in 2 in slab steps), so troops walk down it into the wading strip. Cliffs (higher ground) are left.
    # (every such column that is joined to the sea, by a flood from it: within 3 m only, as first done, two pits of
    # 150 m2 beside the west and south beaches, up to 8 m under the sea's level, stayed dry holes)
    low = ~bed & (h < SEA - 0.05)
    lab, _ = ndimage.label(sea | low)
    trench = low & np.isin(lab, np.unique(lab[sea]))
    sea = sea | trench
    water = np.where(trench, SEA, water)
    bed = ~np.isnan(water)
    dsea = ndimage.distance_transform_edt(~sea) * CELL
    beachy = ~bed & (dsea <= BEACH_RUN) & (h <= BEACH_TOP) & ~quay
    h = np.where(beachy, np.minimum(h, SEA + beach_rise(dsea)), h)
    h = np.where(sea, np.minimum(h, SEA - 0.25), h)
    # ... and off the strip the sea's bed goes down gently before it is deep: SEA_SHELF m a metre from 1.25 m
    still = lake | sea
    dep = np.where(bed, np.round((water - h) / SLAB) * SLAB, 0.0)
    dshore = ndimage.distance_transform_edt(bed) * CELL                  # a water cell's centre to the nearest dry cell's: 0.5, 0.7, 1.0 ...
    # (10 Dec 2026: no strip and drop any more. The bed comes down from the waterline by SHORE_BED, 6 m to 1.25 m, and
    # the sea's goes on down its shelf from there; the lake's is as deep as it was beyond)
    run = 0.5 * len(SHORE_BED)
    plunge = lake & (np.hypot(X - PLUNGE[0], Y - PLUNGE[1]) < 14.0)        # (under the great fall: deep, as it was)
    dep = np.where(still & ~plunge & (dshore <= run + 1e-3), shore_depth(dshore), dep)
    dep = np.where(plunge | (still & (dshore > run + 1e-3)), np.maximum(dep, DEEP_MIN), dep)
    dep = np.where(sea & (dshore > run + 1e-3), np.minimum(dep, np.round((DEEP_MIN + SEA_SHELF * (dshore - run)) / SLAB) * SLAB), dep)
    dep = np.where(bed & ~still & (dep > WADE_MAX) & (dep < DEEP_MIN), np.where(dep < 1.0, WADE_MAX, DEEP_MIN), dep)
    # (a river where it lies at the sea's own level, its mouth: deep from bank to bank, so the sea's wading, FVLMap::WadeTop,
    # opens no ford there. "Disable river travel on that map": the owner, 9 Dec)
    # (and the sea within 12 m of where a river comes down into it: there the inlet is narrower than twice the
    # shallows and would be a ford from bank to bank)
    mouth = (bed & ~still & (water <= SEA + 0.01)) | (sea & (ndimage.distance_transform_edt(~(bed & ~still)) * CELL <= 12.0))
    dep = np.where(mouth, np.maximum(dep, DEEP_MIN), dep)
    # (the harbours: dredged from the quay's wall out, so a hull, 1.1 m of draught, floats alongside and in the slips;
    # no wading at a quay)
    dep = np.where(sea & basin, np.maximum(dep, PORT_BASIN), dep)
    # (a river's edge as well: its first column is 25 cm deep everywhere, the next 50 cm at most, so the step down from
    # the bank's lip, 25 cm over the water, is 50 cm all along it: a unit steps 58)
    dep = np.where(bed & ~still & ~mouth & (dshore < 0.8), 0.25, dep)
    dep = np.where(bed & ~still & ~mouth & (dshore >= 0.8) & (dshore < 1.2), np.minimum(dep, 0.5), dep)
    dep = np.where(bed, np.maximum(dep, np.where(still, 0.125, 0.25)), dep)
    print("shore: %d column(s) of still water within %.0f m of the waterline on the tapered bed; the rivers' mouth at the sea's level: %d column(s), deep" % (
        int((still & (dshore <= run + 1e-3)).sum()), run, int(mouth.sum())))
    h = np.where(bed, water - dep, h)
    for name, m in mines.items():                                       # (the tunnel's floor dead level)
        h = np.where(m["slot"], m["floor"], h)
    print("playable: %.0f s; path grades %s" % (time.time() - t0, ", ".join("%s %.0f%%" % (k, 100 * v) for k, v in grades.items() if v > 0.13)))
    G = dict(xs=xs, X=X, Y=Y, h=h, water=water, bed=bed, D=D, W=W, padz=padz, pads=pads, NET=NET, PL=PL, mines=mines, pathd=pathd, dwater=dwater,
             pads_w=pads_w, mine_mask=mine_mask, town=town, lake=lake, sea=sea, sds=sds, isle=isle, rr=rr, barzone=barzone, wild=wild, grades=grades,
             walkway=walkway, kyard=kyard, keep_yard=kd <= 0.0, quay=quay & ~bed, basin=basin & sea, ramp=ramp)
    return G


# ------------------------------------------------------------------ can the ground be walked?
def walk(G, quiet=False):
    h = G["h"].copy()
    ok = ~G["bed"]
    B = G["NET"]["bridges"]
    for b in B.values():
        deck = b["d"] < 1.7
        h[deck] = b["z"]
        ok = ok | deck
    for m in G["mines"].values():                                       # (the mine is a building: its threshold is the goal)
        pass
    idx = np.arange(N * N).reshape(N, N)
    rows, cols = [], []
    for (a, b_) in (((slice(None), slice(0, N - 1)), (slice(None), slice(1, N))), ((slice(0, N - 1), slice(None)), (slice(1, N), slice(None)))):
        m = ok[a] & ok[b_] & (np.abs(h[a] - h[b_]) <= 0.5 + 1e-6)
        rows.append(idx[a][m])
        cols.append(idx[b_][m])
    rows, cols = np.concatenate(rows), np.concatenate(cols)
    g = sparse.coo_matrix((np.ones(len(rows), np.float32), (rows, cols)), shape=(N * N, N * N)).tocsr()

    def cell(x, y):
        return int((y + HALF) / CELL) * N + int((x + HALF) / CELL)

    starts = dict(start0=(CASTLE0[0] + 18.0, CASTLE0[1] - 8.0), start1=mir((CASTLE0[0] + 18.0, CASTLE0[1] - 8.0)))
    mid = lambda b: ((b["a"][0] + b["b"][0]) / 2, (b["a"][1] + b["b"][1]) / 2)
    places = {}
    for name, m in G["mines"].items():
        (ex, ey), (fx, fy) = mine_frame(m["pos"][0], m["pos"][1], m["yaw"])
        places["mine_" + name] = (m["pos"][0] - fx * 8.0, m["pos"][1] - fy * 8.0)
    for k, b in B.items():
        places["bridge_" + k] = mid(b)
    places.update(ruins=AB(-12.0, 0.0), cottage=PADS["cottage"][:2], fold=PADS["fold"][:2], beach_w=(-262.0, -96.0), beach_s=(-96.0, -262.0), other_start=None,
                  quay0=PORTS[0]["middle"], quay1=PORTS[1]["middle"])
    # (the quays' columns beside their own wall and ramp are "tight" to the easy walk: the place is the ramp's head)
    d = csgraph.dijkstra(g, directed=False, unweighted=True, indices=[cell(*p) for p in starts.values()])
    fail = 0
    reached = np.isfinite(d).any(axis=0).reshape(N, N)
    G["reached"] = reached
    inner = ok & (G["wild"] < 0.5) & ~G["mine_mask"]
    pct = 100.0 * (reached & inner).sum() / inner.sum()
    lines = []
    dist = {}
    for k, (sn, sp) in enumerate(starts.items()):
        row = []
        for nm, p in places.items():
            p = p or list(starts.values())[1 - k]
            v = d[k, cell(*p)]
            dist[(sn, nm)] = v * CELL if np.isfinite(v) else None
            row.append("%s %s" % (nm, "%.0f m" % (v * CELL) if np.isfinite(v) else "NOT REACHED"))
            fail += 0 if np.isfinite(v) else 1
        lines.append("  from %s: %s" % (sn, ", ".join(row)))
    lab, nlab = ndimage.label(inner & ~reached)
    sizes = np.sort(ndimage.sum(np.ones(lab.shape), lab, np.arange(1, nlab + 1)))[::-1] * CELL * CELL if nlab else np.array([])
    if not quiet:
        print("walk (steps of 50 cm): %.1f %% of the dry ground below the mountain walls reached; dead zones %d (%.0f m2; the largest %s m2)" % (
            pct, nlab, sizes.sum(), ", ".join("%.0f" % s for s in sizes[:8])))
        for l in lines:
            print(l)
        print("walk: %s" % ("every place reached from both starts" if fail == 0 else "%d NOT REACHED" % fail))
    G["dist"] = dist
    # ---- the easy walk (third pass, 9 Dec 2026, the owner: "this path is not traversable"): the flood above takes any
    # step of 50 cm, so a stair of full blocks beside a broken road passed it; the game's grid (UVLGrid) also drops a
    # node whose capsule (38 cm, lifted 62 cm) meets a face beside it, and a troop on a full-block stair hangs on every
    # riser. Here: half-slab steps at most (25 cm a column), no column 72 cm higher beside (86 cm diagonally), and room
    # for a file abreast (the columns either side within a half slab too). Every place must be reached this way.
    hp = np.pad(h, 1, mode="edge")
    tight = np.zeros(h.shape, bool)
    flat3 = np.ones(h.shape, bool)
    for dj, di in ((0, 1), (0, -1), (1, 0), (-1, 0), (1, 1), (1, -1), (-1, 1), (-1, -1)):
        nb = hp[1 + dj:N + 1 + dj, 1 + di:N + 1 + di]
        tight |= nb - h >= (0.72 if dj == 0 or di == 0 else 0.86)
        flat3 &= np.abs(nb - h) <= 0.375 + 1e-6
    ok2 = ok & ~tight & flat3
    rows, cols = [], []
    for (a, b_) in (((slice(None), slice(0, N - 1)), (slice(None), slice(1, N))), ((slice(0, N - 1), slice(None)), (slice(1, N), slice(None)))):
        m = ok2[a] & ok2[b_] & (np.abs(h[a] - h[b_]) <= 0.25 + 1e-6)
        rows.append(idx[a][m])
        cols.append(idx[b_][m])
    rows, cols = np.concatenate(rows), np.concatenate(cols)
    g2 = sparse.coo_matrix((np.ones(len(rows), np.float32), (rows, cols)), shape=(N * N, N * N)).tocsr()
    d2 = csgraph.dijkstra(g2, directed=False, unweighted=True, indices=[cell(*p) for p in starts.values()])
    G["easy"] = np.isfinite(d2).any(axis=0).reshape(N, N)
    efail = 0
    for k, (sn, sp) in enumerate(starts.items()):
        row = []
        for nm, p in places.items():
            if nm.startswith("beach"):
                continue
            p = p or list(starts.values())[1 - k]
            c = cell(*p)
            v = d2[k, c]
            if not np.isfinite(v):                                      # (the place's own column may be a prop's: the nearest easy ground within 3 m)
                jj, ii = divmod(c, N)
                near = d2[k].reshape(N, N)[max(0, jj - 6):jj + 7, max(0, ii - 6):ii + 7]
                v = near[np.isfinite(near)].min() if np.isfinite(near).any() else np.inf
            row.append("%s %s" % (nm, "%.0f m" % (v * CELL) if np.isfinite(v) else "NOT REACHED"))
            efail += 0 if np.isfinite(v) else 1
        if not quiet:
            print("  easy from %s: %s" % (sn, ", ".join(row)))
    if not quiet:
        print("easy walk (half-slab steps, clear of faces, a file abreast): %s" % ("every place reached from both starts" if efail == 0 else "%d NOT REACHED" % efail))
    return fail + efail, pct


# ------------------------------------------------------------------ pictures of the plan
def plan_picture(path, G):
    from PIL import Image
    h = G["h"]
    col = np.zeros(h.shape + (3,), np.float32)
    col[:] = (96, 150, 52)
    col[G["walkway"]] = (205, 165, 105)
    gy, gx = np.gradient(gauss(h, 1.0), CELL)
    col = col * np.clip(1.0 + 0.45 * (-gx * SUN[0] - gy * SUN[1]), 0.55, 1.3)[..., None]
    drop = (ndimage.maximum_filter(h, 3) - ndimage.minimum_filter(h, 3)) > 1.2
    col[drop] = (130, 128, 124)
    hz = np.clip((h - 0.0) / 80.0, 0, 1)[..., None]
    col = col * (0.75 + 0.5 * hz)
    col[~np.isnan(G["water"])] = (52, 150, 200)
    if "reached" in G:
        dead = ~G["reached"] & ~G["bed"] & (G["wild"] < 0.5) & ~G["mine_mask"]
        col[dead] = col[dead] * 0.4 + np.float32((255, 40, 40)) * 0.6
    for b in G["NET"]["bridges"].values():
        col[b["d"] < 1.7] = (200, 60, 200)
    Image.fromarray(np.clip(col[::-1], 0, 255).astype(np.uint8)).save(path)
    print("plan:", path)


def oblique(path, G, step=1, el=34.0):
    """The plan seen as the concept is: from the south, 34 degrees down (a painter's picture, far rows first), true
    proportions, cliffs drawn in stone, the ground lit from the sun."""
    from PIL import Image
    h = G["h"][::step, ::step]
    wat = G["water"][::step, ::step]
    n = h.shape[0]
    px = CELL * step                                           # metres a pixel across
    YS, ZS = math.sin(math.radians(el)), math.cos(math.radians(el)) / px
    col = np.zeros(h.shape + (3,), np.float32)
    col[:] = (82, 140, 44)
    col[G["walkway"][::step, ::step]] = (200, 165, 110)
    col[h > 60] = (160, 156, 150)
    col[h > 150] = (235, 238, 245)
    gy, gx = np.gradient(gauss(h, 1.0), px)
    lit = np.clip(1.0 + 0.6 * (-gx * SUN[0] - gy * SUN[1]), 0.55, 1.4)
    col = col * lit[..., None]
    wm = ~np.isnan(wat)
    top = np.where(wm, wat, h)
    col[wm] = (40, 168, 196)
    if "reached" in G:
        dead = (~G["reached"] & ~G["bed"] & (G["wild"] < 0.5) & ~G["mine_mask"])[::step, ::step]
        col[dead] = (230, 40, 40)
    Hpx = int(n * YS + (top.max() + 10) * ZS) + 4
    img = np.zeros((Hpx, n, 3), np.float32)
    img[:] = (150, 190, 230)
    cols = np.arange(n)
    stone = np.float32((150, 144, 134))
    for j in range(n - 1, -1, -1):
        yb = Hpx - 2 - int(j * YS)
        zi = ((np.maximum(top[j], -3.0) + 3.0) * ZS).astype(int)
        c = col[j]
        zmax = int(zi.max()) + 1
        for dz in range(0, zmax + 1):
            m = zi >= dz
            if not m.any():
                break
            yy = np.clip(yb - zi + dz, 0, Hpx - 1)
            if dz == 0:
                img[yy[m], cols[m]] = c[m]
            else:
                img[yy[m], cols[m]] = stone[None, :] * (0.55 + 0.12 * ((dz // 3) % 2) + 0.08 * ((cols[m] // 4) % 2))[:, None]
    Image.fromarray(np.clip(img, 0, 255).astype(np.uint8)).save(path)
    print("oblique:", path)


def report(G):
    NET = G["NET"]
    print("water: lake %.2f, bridges %s" % (NET["lake"], ", ".join("%s deck %.2f over %.2f" % (k, b["z"], b["water"]) for k, b in NET["bridges"].items())))
    for nm, r in NET["R"].items():
        print("  %-7s %4.0f m, level %.2f -> %.2f, width %.1f..%.1f, falls %s" % (nm, r["s"][min(len(r["s"]), len(r["lvl"])) - 1], r["lvl"][0], r["lvl"][-1],
              (r["wl"] + r["wr"]).min(), (r["wl"] + r["wr"]).max(), ", ".join("%.2f" % f[1] for f in r["falls"][::-1]) or "none"))
    print("pads: %s" % ", ".join("%s %.2f" % (k, v) for k, v in G["padz"].items() if not k.startswith("bridge")))
    inner = ~G["bed"] & (G["wild"] < 0.5)
    hh = G["h"]
    gy_, gx_ = np.abs(np.diff(hh, axis=0)), np.abs(np.diff(hh, axis=1))
    for thr in (4.0, 6.0, 9.0):
        k = (np.abs(ndimage.maximum_filter(hh, 7) - ndimage.minimum_filter(hh, 7)) >= thr) & inner
        print("  ground within 3 m of a drop of %.0f m or more: %.0f m2" % (thr, k.sum() * CELL * CELL))


def camera_check(quiet=False):
    """The overview camera at the pan's limit (the map's side) with its back to the land beyond (9 Dec 2026, the owner:
    "it runs into the mountain and ends up becoming behind the mountain"). The eye of the shallow Battlefield angle
    (AVLKing::OverviewPitch / OverviewDistance: 24 m + 656 m x zoom^2 back along a pitch of 5 + 25.5 x zoom^1.5 degrees,
    no help from UVLCameraGround's rise) from focus points along the north and east sides, looking straight in and 45
    degrees either way: how far the land (base(): the smooth land, the benches are within a few metres of it) stands
    over the eye. -> the worst (metres over the eye; negative: clear), printed by zoom."""
    worst = {}
    t = np.arange(-270.0, 271.0, 20.0)
    for zoom in (0.0, 0.15, 0.3, 0.45, 0.6, 0.75):
        dist = 24.0 + 656.0 * zoom * zoom
        pitch = math.radians(5.0 + 25.5 * zoom ** 1.5)
        back, up = dist * math.cos(pitch), dist * math.sin(pitch)
        w = -1e9
        for side in ("n", "e"):
            for turn in (-45.0, 0.0, 45.0):
                a = math.radians(turn)
                fx, fy = (t, np.full(t.shape, HALF - 1.0)) if side == "n" else (np.full(t.shape, HALF - 1.0), t)
                ox, oy = (math.sin(a), math.cos(a)) if side == "n" else (math.cos(a), math.sin(a))      # (outward: where the eye stands)
                focus = base(fx, fy)
                for f in np.linspace(0.15, 1.0, 12):                                                   # (the eye, and the sight line down to the focus)
                    land = base(fx + ox * back * f, fy + oy * back * f)
                    w = max(w, float(np.max(land - (focus + up * f + 1.5))))
        worst[zoom] = w
    if not quiet:
        print("camera at the pan's limit, back to the mountains (Battlefield angle, no rise): the land over the sight line by %s" % ", ".join(
            "zoom %.2f: %+.0f m" % (z, v) for z, v in worst.items()))
    return worst


def main(argv):
    if "--camera" in argv:
        camera_check()
        return 0
    G = playable()
    print("heights %.1f..%.1f m, water %d cells" % (G["h"].min(), G["h"].max(), (~np.isnan(G["water"])).sum()))
    report(G)
    fail, pct = walk(G)
    os.makedirs(os.path.join(RD_OUT, "Previews"), exist_ok=True)
    if "--preview" in argv or "--walk" in argv:
        plan_picture(os.path.join(RD_OUT, "Previews", "highcliff_plan.png"), G)
        oblique(os.path.join(RD_OUT, "Previews", "highcliff_oblique.png"), G)
    if "--walk" in argv:
        return 1 if fail else 0
    return 1 if fail else 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
