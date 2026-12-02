"""Haven Sound: the sea map (L_HavenSound). Two village islands in the look of the old island town (L_Town,
References/Remake/town.png, town_layout.py: stepped grass terraces, a castle on its plaza, cobbled lanes sunk a quarter
block, flights of steps, barracks and archery grounds with their yards, cottages in paddocks, fenced plots, a windmill,
ponds, a river that falls into a gorge under a wooden bridge and out to sea, big trees all round), three mine isles and
open sea. Pure numpy (+ scipy for the route check, when it is there); writes SourceArt/havensound.json and
SourceArt/havensound_terrain.npz.

    Blender -b --factory-startup --python Tools/blender/havensound_layout.py          (or: import havensound_layout as R; R.build())
    Tools/.venv/Scripts/python Tools/blender/havensound_layout.py [--debug] [--check]   (--debug: Saved/havensound_plan.png,
                                                                                      the plan from above; --check: the routes)

World metres, +X east, +Y north, +Z up. Seeded.

  the two home islands   the player's in the west, the enemy's in the east, some 230 x 200 m each (the old town's island
                was 125 m). Made by one generator (home_shape, the old town's own ways of making ground) from two plans
                drawn by hand, HOMES[0] and HOMES[1]: NOT each other's mirror or copy.
                  west   the old town itself, where it stood on its island (its plan, metre for metre: T_ below), on an
                         island grown north and east of it: the wood behind runs on to a ridge with the free vein in its
                         north face, a common beyond it and a cove on the north shore; east of the mill a road comes
                         down to the harbour
                  east   a village of its own: the castle a step up over its plaza, the barracks west of it, the river
                         from a spring in the north-east hills over a fall into a gorge that runs south to the sea, the
                         farm and the mill on its far bank, the harbour on the west shore, the free vein in the south crag
                Each has a castle, a barracks and an archery range with their yards, a watch tower, a farmstead, TWO
                gold mines (one the side's own, one a free vein), ONE harbour (today's: the quay, the harbour house,
                the crane, the T pier, the side's troop ship) and ONE cove (a strand a ship lies off).
                The shore: mostly it TAPERS (grass steps of half a metre down to a low rim, where the game lays its
                beach); cliffs stay where a plan says so (CLIFFS: the old town's south-west coast with the gorge's
                mouth, the east island's south).
  three mine isles   the middle isle, the north isle and the south isle: low, a beach all round, one neutral mine each
  the sea       everything else: 896 m of it from edge to edge of the ground's grid
"""
import json
import math
import os
import sys

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
if HERE not in sys.path:
    sys.path.insert(0, HERE)
import havensound_cam as C
import minehill
import softground
import town_layout as T
from town_layout import seg_dist, dist_polyline, in_poly, in_rect, meta, rot

ROOT = T.ROOT
OUT = T.OUT
MESHES = T.MESHES
NAME = "havensound"
TITLE = "Haven Sound"
LEVEL = "/Game/Maps/L_HavenSound"

CELL = 0.25
HALF = 448.0                      # the ground's grid is 896 m square (the map's edge, open sea, lies further out)
N = int(2 * HALF / CELL)
ZMIN = -10.0
TOP = 60.0
WAT = -5.0                        # the sea (the old town's: its plateau stands 5 m over it)
SEA = WAT
SEABED = -7.0
PLAT = 0.0                        # the villages' ground
RIM_Z = SEA + 2.25                # where a tapering shore ends: a low bank the game's shore maker lays its beach under
COVE_Z = SEA + 2.25               # the coves' strand
ISLE_Z = SEA + 2.5                # the three mine isles
DOCK_Z = SEA + 1.0                # the quays and piers
POOL_DROP = 2.25                  # a gorge's water lies this far under the village's ground (the old town's POOL)

SURF = T.SURF + ["snow"]
GRASS, COBBLE, DIRT, GRAVEL, STONE, MOSSY, PLANK, SNOW = range(8)


# ---------------------------------------------------------------------------------------------------- noise

def hash2(ix, iy, seed=0):
    return T.hash2(np.asarray(ix), np.asarray(iy), seed)


def noise2(X, Y, scale, seed=0, octaves=3):
    return T.noise2(np.asarray(X, np.float64), np.asarray(Y, np.float64), scale, seed, octaves)


def shash(X, Y, size, seed, shear=0.0):
    """A random number 0 .. 1 per block of `size` metres (the rows pushed along by `shear` blocks each)."""
    x, y = np.asarray(X, np.float64), np.asarray(Y, np.float64)
    j = np.floor(y / size)
    return T.hash2(np.floor((x + shear * size * j) / size), j, seed)


def _curve(pts, n=4, closed=False):
    """A smooth line through the points (Catmull-Rom, n pieces to a span). closed: round and round."""
    if closed:
        p = [pts[-1]] + list(pts) + [pts[0], pts[1]]
    else:
        p = [pts[0]] + list(pts) + [pts[-1]]
    out = []
    for k in range(1, len(p) - 2):
        a, b, c, d = p[k - 1], p[k], p[k + 1], p[k + 2]
        for q in range(n):
            t = q / float(n)
            t2, t3 = t * t, t * t * t
            out.append(tuple(round(0.5 * (2.0 * b[i] + (c[i] - a[i]) * t + (2.0 * a[i] - 5.0 * b[i] + 4.0 * c[i] - d[i]) * t2
                                          + (3.0 * b[i] - a[i] - 3.0 * c[i] + d[i]) * t3), 2) for i in (0, 1)))
    if not closed:
        out.append(tuple(pts[-1]))
    return out


def _blob(cx, cy, rx, ry, lobes, n=40):
    """An island's outline: an oval whose radius swells and shrinks: lobes = [(how many, how much, phase)]."""
    pts = []
    for k in range(n):
        a = 2 * math.pi * k / n
        r = 1.0 + sum(amp * math.sin(a * m + ph) for (m, amp, ph) in lobes)
        pts.append((round(cx + rx * r * math.cos(a), 2), round(cy + ry * r * math.sin(a), 2)))
    return _curve(pts, 3, closed=True)


def _bounds(mesh):
    return meta(mesh).get("bounds", [[-5, -5, 0], [5, 5, 5]])


def _front(mesh, x, y, yaw, out=0.0, along=0.0):
    dx, dy = rot(along, _bounds(mesh)[0][1] - out, yaw)
    return (round(x + dx, 3), round(y + dy, 3))


def _foot(mesh, x, y, yaw, pad=0.0):
    (x0, y0, _), (x1, y1, _) = _bounds(mesh)
    cs = [rot(a, b, yaw) for a in (x0, x1) for b in (y0, y1)]
    return (x + min(c[0] for c in cs) - pad, y + min(c[1] for c in cs) - pad, x + max(c[0] for c in cs) + pad, y + max(c[1] for c in cs) + pad)


# ---------------------------------------------------------------------------------------------------- the plan
C0 = (-292.0, -60.0)              # the west island's middle (the player's)
C1 = (292.0, 60.0)                # the east island's (the enemy's)
TOWN_AT = (-33.0, -39.0)          # where the old town's own origin lies on the west island (its middle's metres)
BIG = 400.0


def w(u, v, *rest):
    """The west island's own metres (from its middle) -> the world."""
    return (C0[0] + u, C0[1] + v) + tuple(rest)


def e(u, v, *rest):
    return (C1[0] + u, C1[1] + v) + tuple(rest)


def T_(u, v, *rest):
    """The old town's own metres (town_layout.py's) -> the world: the town stands on the west island."""
    return (C0[0] + TOWN_AT[0] + u, C0[1] + TOWN_AT[1] + v) + tuple(rest)


def _port(team, origin, yaw, flip):
    """A harbour (Sundered Isles', today's). origin: the middle point of the straight shore the quay lies against; yaw:
    the pier's turn (0: it runs out south, 90: east, -90: west); flip: -1 lays the harbour house on the other side of
    the pier. In the harbour's own frame a runs along the quay and b out to sea."""
    def at(a, b):
        dx, dy = rot(flip * a, -b, yaw)
        return (round(origin[0] + dx, 3), round(origin[1] + dy, 3))

    p, q = at(-28.0, 0.0), at(24.0, 14.0)
    quay = (min(p[0], q[0]), min(p[1], q[1]), max(p[0], q[0]), max(p[1], q[1]))
    dock = at(10.0, 14.0)
    things = [("SM_Port_Warehouse",) + at(13.0, 5.5) + (DOCK_Z, yaw), ("SM_Port_Tower",) + at(24.0, 8.5) + (DOCK_Z, yaw),
              ("SM_Port_Crane",) + at(-19.0, 10.0) + (DOCK_Z, yaw + (180.0 if flip > 0 else 0.0))]
    # the side's troop ship (SM_TroopShip, tagged TroopShip:<team>): across the pier's head, as on Sundered Isles
    ship = at(10.0 - 0.625, 14.0 + 16.525) + (yaw + (180.0 if flip > 0 else 0.0),)
    return dict(team=team, quay=quay, dock=(dock, yaw), things=things, ship=ship, origin=origin, yaw=yaw, flip=flip, foot=at(2.0, 2.0),
                middle=at(-2.0, 7.0), at=at)


def _rect(f, x0, y0, x1, y1):
    a, b = f(x0, y0), f(x1, y1)
    return (min(a[0], b[0]), min(a[1], b[1]), max(a[0], b[0]), max(a[1], b[1]))


def _poly(f, pts):
    return [f(*p) for p in pts]


def _box(f, x0, y0, x1, y1):
    return _poly(f, [(x0, y0), (x1, y0), (x1, y1), (x0, y1)])


SHIP = "SM_TroopShip"
ROAD_HW = 3.5
KIND = {"SM_Dock": "Dock", "SM_Castle": "Castle", "SM_MineCliff": "Gold Mine", "SM_WatchTower": "Watch Tower", "SM_PlazaBanner": "Village Banner",
        "SM_Farmstead_A": "Farm", "SM_Farmstead_B": "Farm", "SM_Farmstead_C": "Farm", "SM_BarracksYard": "Barracks", "SM_ArcheryHall": "Archery Range"}


def _west():
    """The player's island: the old town (its own plan, in its own metres through T_) and the land grown round it."""
    f = T_
    P = dict(name="west", team=0, f=f, seed=0)
    # ---- the coast, counter-clockwise from the north end of the harbour's straight shore. From (-60.4, 16.5) to
    # (47, -38) it is the old town's own west and south coast
    P["coast"] = _curve(_poly(f, [
        (114, 30), (111, 44), (113, 60), (116, 76), (110, 99), (92, 120), (69, 134), (50, 138), (40, 135), (30, 134), (20, 135), (11, 139), (-1, 146),
        (-20, 145), (-41, 136), (-58, 118), (-67, 92), (-69, 64), (-67, 45), (-60.5, 30), (-60.4, 16.5), (-59, 1), (-53.5, -8), (-51.2, -17.5),
        (-49.6, -24), (-48.7, -29.5), (-45.5, -37), (-39.5, -42.5), (-32, -47), (-28.5, -51), (-22, -56.5), (-8.5, -61.5), (2, -60.5),
        (11, -58.5), (21, -54.5), (31, -48.5), (45, -44), (60, -50), (78, -56), (96, -55), (106, -47), (111, -40), (114, -30)]))
    # ---- where the coast is CLIFF (x, y, radius): the old town's south-west, with its landing and the gorge's mouth
    P["cliffs"] = [f(-50, -22, 13.0), f(-42, -41, 12.0), f(-27, -53, 12.0), f(-10, -61, 12.0), f(4, -61, 7.0)]
    # ---- the levels, in order: (polygon, height, how far its edge wanders, 'set' | 'max'). The first eight are the old
    # town's (town_layout.heights): the plateau 0, the west terrace and the east terrace +1, the wood behind rising
    P["levels"] = [
        (_box(f, -17.6, 9.5, 22, BIG), 1.0, 9.0, "set"), (_box(f, -17.6, 18, 22, BIG), 2.0, 9.0, "set"),
        (_box(f, -BIG, -5, -17.6, BIG), 1.0, 0.0, "set"), (_box(f, -BIG, 27, -17.6, BIG), 2.0, 9.0, "set"), (_box(f, -BIG, -5, -46, BIG), 2.0, 6.0, "set"),
        (_poly(f, [(22, BIG), (22, -29), (7, -31), (5, -35), (5, -41), (23, -42.5), (28, -47), (38, -BIG), (BIG, -BIG), (BIG, BIG)]), 1.0, 0.0, "set"),
        (_box(f, 22, 11, BIG, BIG), 2.0, 9.0, "set"), (_box(f, -BIG, 30, BIG, BIG), 3.0, 9.0, "max"), (_box(f, -BIG, 43, BIG, BIG), 4.0, 9.0, "set"),
        # the land grown round it: the ridge ends, the ground steps down to the north common; the east common
        (_box(f, -BIG, 74, BIG, BIG), 3.0, 7.0, "set"), (_box(f, -BIG, 81, BIG, BIG), 2.0, 6.0, "set"), (_box(f, -BIG, 90, BIG, BIG), 1.0, 5.0, "set"),
        (_poly(f, [(64, 4), (BIG, 4), (BIG, 56), (70, 56), (62, 40)]), 2.0, 5.0, "set"),
        (_box(f, 60, -BIG, BIG, 4), 1.0, 4.0, "set"),
    ]
    P["mounds"] = [f(-37, 29.2, 9.5, 2.5, 2.0), f(53.5, -10.5, 6.6, 1.5, 0.0), f(53.5, -10.5, 5.6, 2.0, 0.0)]     # x, y, r, z, wander
    P["build"] = dict(
        castle0=("SM_Castle",) + f(-8.5, -0.5) + (0.0, 0.0, 0),
        barracks0=("SM_BarracksYard",) + f(11.0, -17.5) + (0.0, 0.0, 0),
        range0=("SM_ArcheryHall",) + f(-28.5, 4.75) + (1.0, 0.0, 0),
        mine0=("SM_MineCliff",) + f(-21.0, 20.5) + (1.0, 0.0, 0),
        tower0=("SM_WatchTower",) + f(-37.0, 30.0) + (2.5, 0.0, 0),
        farm0a=("SM_Farmstead_A",) + f(36.0, -19.0) + (1.0, 0.0, 0),
        vein0=("SM_MineCliff",) + f(-10.0, 86.0) + (2.0, 180.0, "Neutral"),          # the free vein, in the ridge's north face
    )
    P["hills"] = dict(mine0=(6.5, (6.0, 10.0), 3), vein0=(6.0, (5.0, 9.0), 2))
    P["tors"] = dict(vein0=(11.0, 2))
    P["cottages"] = [("SM_FarmCottage_A",) + f(-26.5, -12.5) + (0.0, 0.0), ("SM_FarmCottage_B",) + f(-6.0, -21.0) + (0.0, 0.0),
                     ("SM_FarmCottage_B",) + f(82.0, -36.0) + (1.0, 0.0), ("SM_FarmCottage_A",) + f(4.0, 103.0) + (1.0, 0.0)]
    P["mills"] = [f(53.5, -10.5) + (2.0, -90.0)]
    P["plaza"] = f(-14.5, -12.0)
    P["plaza_r"] = 4.2
    P["bridges"] = [f(-13.75, -34.5) + (0.0, 0.0)]                                    # x, y, yaw, z
    P["spawn"] = f(-14.5, -15.25) + (-120.0,)
    P["rally"] = f(40.0, -36.0)
    P["port"] = _port(0, f(114.0, 0.0), 90.0, 1.0)
    P["ramps"] = [("port0a", f(62.0, -27.0, 1.0), f(98.0, -20.0, -1.75), ROAD_HW, COBBLE, 0.5),
                  ("port0b", f(98.0, -20.0, -1.75), P["port"]["foot"] + (DOCK_Z,), ROAD_HW, COBBLE, 0.5)]
    P["cove"] = f(30.0, 129.0, 11.0)
    P["landings"] = [_rect(f, -56.5, -27.5, -50.0, -20.5) + (DOCK_Z,)]                # the old town's landing under the cliff: a stone ledge now
    # ---- the river (the old town's): the pond and the upper river on the east terrace, the fall, the gorge under the
    # bridge, the fall into the sea. (line, half width, the water's height, ponds, 'brook' | 'gorge', inside / outside this polygon)
    east = P["levels"][5][0]
    P["reaches"] = [
        dict(line=_poly(f, [(19.5, -35.0), (13.0, -36.5), (8.0, -37.5), (5.0, -38.0)]), hw=1.5, z=0.5, ponds=[f(19.5, -35.0, 3.6)], kind="brook", zone=(east, True)),
        dict(line=_poly(f, [(3.5, -38.2), (-5.0, -36.0), (-13.75, -34.5), (-20.0, -36.5), (-24.5, -40.5), (-28.0, -45.5), (-31.0, -50.0)]), hw=2.0,
             z=-POOL_DROP, ponds=[f(0.5, -38.25, 3.6)], kind="gorge", zone=(east, False)),
    ]
    P["lily"] = [f(53.5, 7.5, 4.2, 1.0)]                                              # x, y, radius, the water's height
    # ---- the ways: (points, half width, surface). Their heights are the ground's own: where it changes, a flight of
    # quarter-block steps. The first thirteen are the old town's
    cg, bg, ag, td, fg = (-8.5, -6.2), (11.0, -27.85), (-28.5, -2.7), (-37.0, 22.45), (36.0, -30.08)
    ma = (-18.5, 13.5)
    pl = (-14.5, -12.0)
    bn, bs = (-13.75, -31.0), (-13.75, -38.0)
    P["paths"] = [(_poly(f, pts), hw, sf) for (pts, hw, sf) in [
        ([cg, (-10.5, -9.5), pl], 1.5, COBBLE),
        ([pl, (-21.0, -8.0), (ag[0], -7.5), (ag[0], -4.75), ag], 1.3, COBBLE),
        ([(-16.0, -9.5), (-17.1, -6.5), (-17.1, 7.0), (-17.4, 10.0), ma], 0.95, COBBLE),
        ([ma, (-31.0, 13.25), (td[0], 15.5), (td[0], 19.5), td], 1.1, COBBLE),
        ([pl, (-19.5, -20.5), (-31.0, -23.0), (-40.0, -24.0), (-48.5, -24.0), (-50.25, -24.0)], 1.3, COBBLE),          # down the steps to the old landing
        ([pl, (-13.75, -22.0), bn], 1.4, COBBLE),
        ([bs, (-10.0, -43.5), (0.0, -47.0), (12.0, -48.0), (21.5, -46.5), (25.5, -44.0), (31.0, -36.0), fg], 1.25, COBBLE),
        ([bg, (11.0, -29.5), (-3.0, -29.5), (-13.75, -28.5)], 1.3, COBBLE),
        ([(11.0, -29.5), (19.5, -30.0), (23.5, -30.0), fg], 1.2, COBBLE),
        ([fg, (49.0, -30.5), (49.0, -18.0), (49.0, -15.0), (49.9, -10.5)], 1.1, DIRT),                             # up to the windmill
        ([(49.0, -18.0), (47.6, -13.5), (46.5, -9.0), (35.0, -9.0), (24.5, -9.0)], 0.8, PLANK),                    # along the front of the plots
        ([(35.0, -9.0), (35.0, 0.0), (35.0, 1.5), (35.0, 8.0)], 0.75, PLANK),
        ([(24.5, 0.0), (46.0, 0.0), (49.3, 4.0)], 0.75, PLANK),
        # the land grown round it
        ([(49.0, -30.5), (56.0, -29.0), (62.0, -27.0)], 1.7, COBBLE),                                              # on to the head of the harbour's road
        ([(62.0, -27.0), (68.0, -22.0), (74.0, -27.0), (78.0, -31.5)], 1.0, COBBLE),                               # the harbour cottage's door
        ([(62.0, -27.0), (66.0, -12.0), (71.0, 4.0), (76.0, 16.0), (82.0, 30.0)], 1.1, DIRT),                      # up to the east common
        ([(35.0, 8.0), (36.0, 20.0), (36.0, 34.0), (33.0, 48.0), (28.0, 62.0), (25.0, 76.0), (26.0, 90.0), (29.0, 104.0), (30.0, 118.0), (30.0, 131.0)], 1.2, DIRT),   # through the wood to the cove
        ([(26.0, 93.0), (12.0, 95.0), (0.0, 95.5), (-10.0, 93.5)], 1.1, DIRT),                                     # to the free vein
        ([(4.0, 96.0), (4.0, 99.5)], 0.9, DIRT),
        ([ma, (-8.0, 12.5), (-2.0, 18.0), (-1.0, 30.0), (0.0, 44.0), (4.0, 60.0), (6.5, 76.0), (5.0, 88.0), (1.0, 95.5)], 1.0, DIRT),                   # the wood path, over the ridge
    ]]
    P["aprons"] = _poly(f, [cg, bn, bs, bg, ag, td, fg, ma, (-50.25, -24.0)])
    # the farm plots: (x0, y0, x1, y1, z, what, the gate's side)
    P["plots"] = [_rect(f, *r[:4]) + r[4:] for r in [
        (25.0, -7.5, 33.5, -1.0, 1.0, "wheat", "s"), (36.5, -7.5, 45.5, -1.0, 1.0, "greens", "s"),
        (25.0, 1.5, 33.5, 8.0, 1.5, "sheep", "e"), (36.5, 1.5, 45.5, 8.0, 1.5, "wheat", "w"),
        (86.0, -31.0, 94.0, -24.0, 1.0, "greens", "w"), (9.0, 99.5, 17.0, 106.0, 1.0, "wheat", "w")]]
    P["plot_terrace"] = [_rect(f, 24.0, 0.9, 47.0, 9.0) + (1.5,)]
    # the cottages' paddocks: (rect, z, the gap in the fence (side, from, to), what is in them)
    P["paddocks"] = [
        dict(rect=_rect(f, -34.5, -19.0, -22.25, -9.0), z=0.0, gap=("e",) + (f(0, -17.5)[1], f(0, -15.5)[1]), cottage=0,
             wheat=[_rect(f, -30.5, -18.3, -23.0, -15.6)],
             things=[("SM_Sheep",) + f(-32.6, -11.0) + (200,), ("SM_Sheep",) + f(-31.5, -13.2) + (250,), ("SM_Sheep",) + f(-33.0, -15.0) + (120,),
                     ("SM_Trough",) + f(-33.6, -12.5) + (90,), ("SM_HayStack",) + f(-23.2, -10.2) + (20,), ("SM_HayBale",) + f(-24.0, -14.4) + (75,)]),
        dict(rect=_rect(f, -11.0, -27.25, 0.25, -17.0), z=0.0, gap=("w",) + (f(0, -21.5)[1], f(0, -19.5)[1]), cottage=1,
             wheat=[_rect(f, -10.3, -26.6, -0.5, -24.2), _rect(f, -2.6, -23.6, -0.5, -18.0)],
             things=[("SM_HayStack",) + f(-9.6, -18.2) + (-30,), ("SM_HayBale",) + f(-10.0, -23.0) + (10,), ("SM_Barrel",) + f(-2.9, -17.8) + (0,)]),
        dict(rect=_rect(f, 75.5, -42.0, 88.0, -32.0), z=1.0, gap=("n",) + (f(77.0, 0)[0], f(79.0, 0)[0]), cottage=2,
             wheat=[_rect(f, 76.2, -41.3, 80.0, -36.5)],
             things=[("SM_Pig",) + f(85.8, -40.0) + (30,), ("SM_Pig",) + f(86.6, -38.2) + (140,), ("SM_Trough",) + f(86.8, -35.5) + (0,), ("SM_HayBale",) + f(84.0, -40.8) + (60,)]),
        dict(rect=_rect(f, -3.0, 99.0, 8.5, 108.5), z=1.0, gap=("s",) + (f(3.0, 0)[0], f(5.0, 0)[0]), cottage=3,
             wheat=[_rect(f, -2.4, 104.8, 0.4, 107.8)],
             things=[("SM_Sheep",) + f(7.0, 106.5) + (40,), ("SM_Sheep",) + f(6.4, 104.2) + (200,), ("SM_HayStack",) + f(7.2, 100.4) + (15,), ("SM_Trough",) + f(-1.6, 100.2) + (90,)]),
    ]
    P["paddocks"].append(dict(rect=_rect(f, 90.0, 30.0, 104.0, 42.0), z=2.0, gap=("w",) + (f(0, 35.0)[1], f(0, 37.0)[1]), cottage=None, wheat=[],   # the sheep meadow on the east common
                              things=[("SM_Sheep",) + f(94.0, 33.0) + (40,), ("SM_Sheep",) + f(99.0, 38.0) + (210,), ("SM_Sheep",) + f(101.0, 33.5) + (130,), ("SM_Sheep",) + f(95.0, 39.5) + (300,),
                                      ("SM_Trough",) + f(102.6, 40.8) + (0,), ("SM_HayStack",) + f(91.4, 31.4) + (15,)]))
    P["orchards"] = [_rect(f, 68.0, 8.0, 82.0, 19.0) + (2.0, "n")]
    P["greens"] = [_rect(f, 34.0, 93.0, 60.0, 117.0) + (1.0,), _rect(f, -38.0, 96.0, -6.0, 118.0) + (1.0,), _rect(f, 84.0, 8.0, 108.0, 28.0) + (2.0,)]
    P["clutter"] = [(m,) + f(x, y) + (yaw,) for (m, x, y, yaw) in (
        ("SM_CrateStack", -39.0, -20.6, 20), ("SM_Barrel", -37.6, -20.4, 0), ("SM_Crate", -40.4, -25.4, 15), ("SM_Barrel", -45.3, -20.9, 0),
        ("SM_Signpost", -16.6, -25.5, 200), ("SM_FlowerPlanter", -12.2, -6.6, 0), ("SM_FlowerPlanter", -4.8, -6.6, 0), ("SM_Signpost", 21.0, -44.2, 160),
        ("SM_Barrel", -15.6, 14.6, 0), ("SM_Crate", -14.9, 13.4, 30), ("SM_MineCart", -16.2, 16.3, 90), ("SM_Sacks", 1.2, -28.0, 40),
        ("SM_ArrowBarrel", -24.0, -3.6, 0), ("SM_Signpost", 22.8, -27.8, 20), ("SM_HayCart", 41.5, -32.6, 12), ("SM_HayBale", 44.5, -32.4, 40),
        ("SM_Sacks", 50.2, -7.6, -30), ("SM_Barrel", 50.4, -13.2, 0), ("SM_Signpost", 60.5, -24.0, 70), ("SM_Signpost", 33.5, 12.0, 20),
        ("SM_Well", -20.5, -15.5, 20), ("SM_HayStack", 72.0, 44.0, 30), ("SM_HayBale", 74.6, 45.0, 80), ("SM_Signpost", 24.0, 95.5, 250),
        ("SM_Port_Rowboat", -57.4, -29.2, 100), ("SM_Crate", -51.2, -26.6, 10), ("SM_Barrel", -51.0, -21.4, 0), ("SM_Port_Nets", -55.0, -20.9, 0),
        ("SM_Port_Rowboat", 22.0, 131.5, 25), ("SM_Crate", 33.6, 127.2, 20), ("SM_Barrel", 34.6, 128.0, 0),
        ("SM_HayStack", 90.0, 14.0, 60), ("SM_Crate", 60.2, -30.4, 10), ("SM_Barrel", 59.0, -31.0, 0))]
    # ---- trees: where the wood is (the old town's rule, in its metres, and all the new land but its commons), the ones set by hand
    def wood(u, v, kind):
        if 66 < u < 110 and 8 < v < 52:
            return False                                              # the east common
        if -40 < u < 62 and 92 < v < 119:
            return False                                              # the north common
        if u > 58 and v < 6:
            return kind in "CD" and (v < -42 or u > 100 or (-18 < v < 2 and u > 76))
        return (v > 8.0 and -17 < u < 22) or (v > 26) or (u < -42 and v > -4) or (v > 11 and u > 22) or (v < -42 and kind in "CD") \
            or (u > 50 and v < -12 and kind in "CD")
    P["wood"] = wood
    P["trees"] = dict(A=17, B=16, C=62, D=96)
    P["hand"] = [(k,) + f(x, y) for (k, x, y) in [
        ("B", -52.0, 26.0), ("A", -47.5, 9.0), ("C", -42.0, -8.0), ("A", -35.5, -33.5), ("C", -24.0, -28.0), ("D", -31.5, -26.5),
        ("B", -5.5, 9.0), ("A", 8.0, 9.5), ("C", 20.0, 6.0), ("A", -9.0, 27.0), ("B", 10.0, 24.0), ("C", 3.0, 15.0), ("D", 16.5, 14.0),
        ("C", 27.0, -38.5), ("B", 14.0, -55.0), ("C", -4.0, -55.0), ("D", -19.0, -45.5), ("A", 40.0, -44.0), ("D", 2.0, -43.0),
        ("C", 58.0, -24.0), ("D", 47.5, 12.0), ("C", -44.5, 17.5), ("D", -26.5, 30.5), ("D", 22.5, -4.5),
        ("C", 2.5, -3.0), ("D", 21.5, -34.0), ("D", -3.5, -33.5), ("C", -39.0, -10.5), ("C", -41.0, 2.5),
        ("D", -33.5, -28.5), ("D", 8.0, -43.5), ("D", -20.5, -5.5), ("C", 30.0, -42.0), ("D", 1.5, -8.0), ("D", -44.0, -13.0),
        ("D", 16.0, -34.0), ("C", -6.5, -48.5), ("D", 34.0, -33.5), ("C", 12.0, 3.5),
        ("C", 70.0, -16.0), ("D", 58.0, -36.0), ("C", 92.0, -38.0), ("D", 70.0, -40.0), ("B", 60.0, 30.0), ("C", 88.0, 54.0), ("D", 100.0, 30.0),
        ("C", 66.0, 2.0), ("D", 96.0, 6.0), ("A", 44.0, 100.0), ("C", -22.0, 100.0), ("D", 20.0, 110.0), ("C", 52.0, 112.0), ("D", -34.0, 108.0),
        ("D", 18.0, 96.5), ("C", 86.0, -8.0)]]
    P["yard"] = f(-14.5, -12.0) + (26.0,)
    P["cam"] = dict(target=f(24.0, 14.0), dist=350.0)
    return P


def _east():
    """The enemy's island: a village of its own, in the east island's own metres (from its middle)."""
    f = e
    P = dict(name="east", team=1, f=f, seed=100)
    # counter-clockwise from the south end of the harbour's straight shore (the west coast)
    P["coast"] = _curve(_poly(f, [
        (-96, -54), (-98, -66), (-89, -79), (-74, -89), (-53, -95), (-31, -97), (-12, -100), (10, -99), (28, -95), (44, -94), (57, -95),
        (70, -92), (83, -84), (92, -68), (97, -47), (95, -23), (98, 1), (95, 27), (95, 46), (89, 63), (80, 77), (72, 86), (66, 86),
        (58, 85), (50, 86), (41, 91), (22, 96), (-2, 94), (-27, 95), (-47, 89), (-62, 76), (-75, 60), (-82, 44), (-85, 28), (-96, 6)]))
    P["cliffs"] = [f(-34, -97, 9.0), f(-10, -100, 14.0), f(14, -99, 11.0), f(36, -95, 9.0), f(58, -95, 12.0), f(76, -89, 7.0)]
    P["levels"] = [
        (_poly(f, [(-40, 13), (22, 13), (26, 26), (26, BIG), (-40, BIG)]), 1.0, 2.5, "set"),             # the castle's terrace
        (_box(f, -BIG, 44, 26, BIG), 2.0, 8.0, "set"), (_box(f, -BIG, 60, BIG, BIG), 3.0, 8.0, "max"), (_box(f, -BIG, 70, BIG, BIG), 4.0, 9.0, "max"),
        (_poly(f, [(-BIG, 31), (-40, 31), (-40, BIG), (-BIG, BIG)]), 1.0, 4.0, "max"),
        (_poly(f, [(66, -BIG), (64, -80), (58, -62), (52, -44), (44, -26), (41, -6), (40, 30), (BIG, 30), (BIG, -BIG)]), 1.0, 0.0, "set"),   # the east bank's terrace
        (_poly(f, [(24, 36), (BIG, 36), (BIG, BIG), (24, BIG)]), 2.0, 0.0, "max"),                       # the spring's terrace
        (_poly(f, [(-BIG, -44), (-46, -42), (-42, -BIG), (-BIG, -BIG)]), 1.0, 5.0, "set"),               # the tower's headland
    ]
    P["mounds"] = [f(78.0, -31.0, 6.6, 1.5, 0.0), f(78.0, -31.0, 5.6, 2.0, 0.0)]
    P["build"] = dict(
        castle1=("SM_Castle",) + f(4.0, 25.0) + (1.0, 0.0, 1),
        barracks1=("SM_BarracksYard",) + f(-22.0, -4.0) + (0.0, 90.0, 1),               # its yard to the plaza
        range1=("SM_ArcheryHall",) + f(-27.0, 27.5) + (1.0, 0.0, 1),
        mine1=("SM_MineCliff",) + f(-24.0, 60.0) + (2.0, 0.0, 1),                        # the side's own, in the north ridge
        tower1=("SM_WatchTower",) + f(-60.0, -58.0) + (1.0, 90.0, 1),                   # on the headland south of the harbour
        farm1a=("SM_Farmstead_B",) + f(58.0, 6.0) + (1.0, -90.0, 1),                    # over the bridge
        vein1=("SM_MineCliff",) + f(-6.0, -76.0) + (0.0, 180.0, "Neutral"),             # the free vein, in the south crag
    )
    P["hills"] = dict(mine1=(6.5, (6.0, 10.0), 7), vein1=(6.0, (5.0, 9.0), 4))
    P["tors"] = dict(vein1=(12.0, 4), mine1=(11.0, 7))
    P["cottages"] = [("SM_FarmCottage_B",) + f(-6.0, -22.0) + (0.0, 0.0), ("SM_FarmCottage_A",) + f(20.0, -20.0) + (0.0, 0.0),
                     ("SM_FarmCottage_A",) + f(-46.0, -4.0) + (0.0, 0.0), ("SM_FarmCottage_B",) + f(54.0, -45.0) + (1.0, 0.0)]
    P["mills"] = [f(78.0, -31.0) + (2.0, -90.0)]
    P["plaza"] = f(4.0, 3.0)
    P["plaza_r"] = 4.6
    P["bridges"] = [f(33.6, -8.0) + (90.0, 0.0)]
    P["spawn"] = f(4.0, 0.0) + (180.0,)
    P["rally"] = f(-16.0, -24.0)
    P["port"] = _port(1, f(-96.0, -24.0), -90.0, -1.0)
    P["ramps"] = [("port1a", f(-40.0, -22.0, 0.0), f(-70.0, -30.0, -2.0), ROAD_HW, COBBLE, 0.5),
                  ("port1b", f(-70.0, -30.0, -2.0), P["port"]["foot"] + (DOCK_Z,), ROAD_HW, COBBLE, 0.5)]
    P["cove"] = f(58.5, 80.5, 11.0)
    P["landings"] = []
    spring = P["levels"][6][0]
    P["reaches"] = [
        dict(line=_poly(f, [(46.0, 58.0), (43.0, 48.0), (40.0, 41.0), (38.5, 37.5)]), hw=1.5, z=1.5, ponds=[f(46.5, 59.0, 5.0)], kind="brook", zone=(spring, True)),
        dict(line=_poly(f, [(38.0, 35.5), (35.0, 22.0), (32.6, 6.0), (33.6, -8.0), (35.6, -22.0), (42.0, -42.0), (50.0, -62.0), (56.0, -80.0), (60.0, -97.0)]), hw=2.0,
             z=-POOL_DROP, ponds=[f(37.0, 32.0, 3.8)], kind="gorge", zone=(spring, False)),
    ]
    P["lily"] = [f(78.0, 44.0, 4.4, 2.0), f(-26.0, -29.0, 3.6, 0.0)]
    cg, bg, ag, mg, fg, tg, vg = (4.0, 19.3), (-11.65, -4.0), (-27.0, 20.05), (-24.0, 53.0), (46.92, 6.0), (-52.45, -58.0), (-6.0, -69.0)
    pl = (4.0, 3.0)
    bw, be = (30.1, -8.0), (37.1, -8.0)
    P["paths"] = [(_poly(f, pts), hw, sf) for (pts, hw, sf) in [
        ([cg, (4.0, 12.0), pl], 1.6, COBBLE),
        ([pl, (-5.0, -1.0), bg], 1.3, COBBLE),
        ([pl, (-3.0, -8.0), (-18.0, -18.0), (-30.0, -21.5), (-40.0, -22.0)], 1.7, COBBLE),                        # the street down to the harbour's road
        ([pl, (14.0, -2.0), (24.0, -6.5), bw], 1.4, COBBLE),                                                       # to the bridge
        ([be, (42.0, -6.0), (45.0, 0.0), fg], 1.25, COBBLE),
        ([pl, (-6.0, 8.5), (-16.0, 12.0), (-23.0, 15.5), ag], 1.3, COBBLE),                                        # up to the archery range
        ([(-6.0, 8.5), (-10.0, 20.0), (-12.0, 34.0), (-18.0, 44.0), mg], 1.0, COBBLE),                              # to the mine
        ([pl, (5.0, -12.0), (7.0, -26.0), (13.5, -36.0), (15.0, -50.0), (10.0, -62.0), (0.0, -67.5), vg], 1.2, DIRT),             # south, over the green to the free vein
        ([(7.0, -26.0), (14.0, -30.0), (20.0, -28.0), (20.0, -27.0)], 0.9, COBBLE),
        ([(6.0, -19.0), (1.0, -29.0), (-6.0, -30.5), (-6.0, -28.5)], 0.9, COBBLE),
        ([(-40.0, -22.0), (-46.0, -36.0), (-50.0, -50.0), tg], 1.1, DIRT),                                          # to the tower
        ([(-30.0, -21.5), (-40.0, -15.0), (-46.0, -12.5), (-46.0, -11.0)], 0.9, COBBLE),
        ([(45.0, 0.0), (47.0, -8.0), (47.0, -16.5), (47.0, -27.0), (56.0, -30.5), (66.0, -31.5), (74.4, -31.0)], 1.1, DIRT),   # past the plots to the mill
        ([(47.0, -16.5), (64.0, -16.5), (81.0, -16.5)], 0.8, PLANK),                                               # between the plots
        ([(56.0, -30.5), (62.0, -38.0), (63.0, -45.0), (61.0, -45.0)], 0.9, DIRT),
        ([(45.0, 0.0), (44.5, 18.0), (48.0, 30.0), (56.0, 42.0), (64.0, 56.0), (65.0, 66.0), (61.0, 74.0), (59.0, 82.5)], 1.2, DIRT),    # north, to the cove
        ([(64.0, 56.0), (70.0, 49.0), (73.4, 46.0)], 0.8, PLANK),
        ([(-6.0, 8.5), (-14.0, 8.0), (-30.0, 9.5), (-42.0, 8.0)], 0.9, DIRT),                                      # behind the barracks to the west green
    ]]
    P["aprons"] = _poly(f, [cg, bg, ag, mg, fg, tg, bw, be])
    P["plots"] = [_rect(f, *r[:4]) + r[4:] for r in [
        (50.0, -15.5, 58.5, -9.0, 1.0, "wheat", "s"), (61.0, -15.5, 69.5, -9.0, 1.0, "greens", "s"), (72.0, -15.5, 80.0, -9.0, 1.0, "wheat", "s"),
        (50.0, -24.0, 58.5, -17.5, 1.0, "sheep", "n"), (61.0, -24.0, 69.5, -17.5, 1.0, "wheat", "n"),
        (-67.0, -11.0, -58.0, -4.5, 0.0, "greens", "e"), (20.0, -45.0, 29.0, -38.0, 0.0, "wheat", "w")]]
    P["plot_terrace"] = []
    P["paddocks"] = [
        dict(rect=_rect(f, -14.0, -28.5, -1.5, -18.0), z=0.0, gap=("s",) + (f(-7.0, 0)[0], f(-5.0, 0)[0]), cottage=0,
             wheat=[_rect(f, -13.3, -27.8, -8.6, -24.0)],
             things=[("SM_Sheep",) + f(-12.0, -20.0) + (200,), ("SM_Sheep",) + f(-11.0, -22.4) + (60,), ("SM_Trough",) + f(-12.8, -19.0) + (0,), ("SM_HayStack",) + f(-2.8, -19.4) + (25,)]),
        dict(rect=_rect(f, 14.0, -27.0, 28.0, -16.0), z=0.0, gap=("s",) + (f(19.0, 0)[0], f(21.0, 0)[0]), cottage=1,
             wheat=[_rect(f, 24.0, -26.3, 27.3, -17.0)],
             things=[("SM_HayStack",) + f(15.4, -17.4) + (-30,), ("SM_HayBale",) + f(15.6, -21.0) + (10,), ("SM_Chicken",) + f(16.2, -25.4) + (80,), ("SM_Chicken",) + f(17.4, -24.6) + (200,)]),
        dict(rect=_rect(f, -53.5, -11.0, -41.5, -0.5), z=0.0, gap=("s",) + (f(-47.0, 0)[0], f(-45.0, 0)[0]), cottage=2,
             wheat=[_rect(f, -52.8, -4.2, -50.0, -1.2)],
             things=[("SM_Pig",) + f(-51.6, -9.0) + (30,), ("SM_Pig",) + f(-50.4, -7.4) + (160,), ("SM_Trough",) + f(-52.4, -6.0) + (90,), ("SM_Barrel",) + f(-42.6, -1.6) + (0,)]),
        dict(rect=_rect(f, 47.5, -52.0, 60.5, -40.5), z=1.0, gap=("e",) + (f(0, -46.0)[1], f(0, -44.0)[1]), cottage=3,
             wheat=[_rect(f, 48.2, -51.3, 51.0, -41.4)],
             things=[("SM_Sheep",) + f(58.6, -50.0) + (40,), ("SM_Sheep",) + f(57.0, -48.4) + (210,), ("SM_HayStack",) + f(59.0, -41.8) + (15,), ("SM_HayBale",) + f(56.6, -50.8) + (70,)]),
    ]
    P["orchards"] = [_rect(f, 19.0, -60.0, 33.0, -49.0) + (0.0, "w")]
    # the greens: open, level ground kept clear for what the side builds (the enemy's commander lays its farms there)
    P["greens"] = [_rect(f, -6.0, 33.0, 26.0, 57.0) + (1.0,), _rect(f, -36.0, -66.0, 11.0, -34.0) + (0.0,), _rect(f, -66.0, 2.0, -42.0, 27.0) + (0.0,)]
    P["clutter"] = [(m,) + f(x, y) + (yaw,) for (m, x, y, yaw) in (
        ("SM_FlowerPlanter", 0.2, 18.6, 0), ("SM_FlowerPlanter", 7.8, 18.6, 0), ("SM_Well", 11.5, 8.0, -15), ("SM_Signpost", 0.0, -7.0, 200),
        ("SM_Signpost", 27.0, -4.6, 160), ("SM_Signpost", -37.0, -18.6, 20), ("SM_ArrowBarrel", -16.0, 19.4, 0), ("SM_Barrel", -21.0, 50.6, 0),
        ("SM_Crate", -19.8, 51.6, 30), ("SM_MineCart", -19.4, 54.4, 90), ("SM_Sacks", 10.6, -9.0, 40), ("SM_HayCart", 43.0, -21.0, 100),
        ("SM_HayBale", 44.0, -25.4, 40), ("SM_Sacks", 74.6, -27.6, -30), ("SM_Barrel", 74.4, -34.4, 0), ("SM_CrateStack", -36.0, -25.6, 20),
        ("SM_Barrel", -34.4, -25.2, 0), ("SM_Crate", -10.4, -8.4, 15), ("SM_Barrel", -12.6, 7.0, 0), ("SM_Signpost", 42.5, 16.0, 60),
        ("SM_Port_Rowboat", 51.0, 83.0, -30), ("SM_Crate", 62.6, 80.4, 20), ("SM_Barrel", 63.6, 81.4, 0), ("SM_HayStack", 84.0, -18.0, 60),
        ("SM_Signpost", 16.6, -37.0, 110), ("SM_Barrel", -9.4, -66.4, 0), ("SM_HayStack", 31.0, -40.0, 40), ("SM_HayBale", 30.4, -43.6, 100),
        ("SM_Crate", -51.0, -55.0, 20), ("SM_HayStack", 23.6, 35.4, 30), ("SM_HayBale", 24.4, 38.6, 100))]

    def wood(u, v, kind):
        if -36 < u < 29 and -33 < v < 40:
            return False                                              # the village
        if -38 < u < 35 and -68 < v < -33:
            return False                                              # the south green
        if -68 < u < -40 and 0 < v < 29:
            return False                                              # the west green
        if 38 < u < 86 and -38 < v < 20:
            return False                                              # the farm bank
        if -58 < u < -36 and -28 < v < 12:
            return False                                              # the harbour's road, the west cottage
        if -8 < u < 28 and 31 < v < 59:
            return False                                              # the green behind the castle
        return True
    P["wood"] = wood
    P["trees"] = dict(A=17, B=16, C=62, D=96)
    P["hand"] = [(k,) + f(x, y) for (k, x, y) in [
        ("D", 14.0, 12.0), ("C", 18.0, -10.5), ("D", 17.0, -32.5), ("C", 22.0, 7.0), ("A", 30.0, 42.0), ("D", -9.0, 49.0), ("C", -41.0, 15.0),
        ("D", -35.0, -9.0), ("C", 27.0, -35.0), ("D", 41.0, -14.0), ("C", 41.0, 22.0), ("D", 71.0, -2.0), ("C", 82.0, 3.0), ("D", 43.0, -31.0),
        ("C", -41.0, -38.0), ("D", 37.0, -62.0), ("B", -44.0, 36.0), ("C", 0.0, 63.0), ("D", 70.0, 22.0), ("C", 77.0, 30.0), ("D", -9.5, -13.5),
        ("C", -34.0, 12.5), ("D", 12.0, -14.0), ("D", -33.0, -30.5), ("C", 66.0, -38.0), ("D", 84.0, -8.0), ("D", 36.0, 4.0), ("C", 30.0, -22.0)]]
    P["yard"] = f(4.0, 3.0) + (26.0,)
    P["cam"] = dict(target=f(-9.0, -12.0), dist=365.0)
    return P


HOMES = [_west(), _east()]
COAST0, COAST1 = HOMES[0]["coast"], HOMES[1]["coast"]
PORTS = [HOMES[0]["port"], HOMES[1]["port"]]
RAMPS = HOMES[0]["ramps"] + HOMES[1]["ramps"]
COVES = [HOMES[0]["cove"], HOMES[1]["cove"]]
PLAZA0, PLAZA1 = HOMES[0]["plaza"], HOMES[1]["plaza"]
PLAZAS = [PLAZA0, PLAZA1]

# ---- the three mine isles: (name, middle, outline). Low, a beach all round
ISLES = [
    ("mid", (0.0, 0.0), _blob(0.0, 0.0, 60.0, 48.0, [(2, 0.10, 0.6), (3, 0.08, 2.1), (5, 0.04, 4.0)])),
    ("north", (-70.0, 290.0), _blob(-70.0, 290.0, 52.0, 40.0, [(2, 0.12, 2.4), (3, 0.10, 0.3), (4, 0.05, 1.2)])),
    ("south", (70.0, -290.0), _blob(70.0, -290.0, 47.0, 44.0, [(2, 0.08, 1.1), (3, 0.12, 3.6), (5, 0.05, 0.4)])),
]
# rocks in the sea (x, y, half size), clear of the ships' lanes; the bigger ones carry a tree or two
ISLETS = [(-336.0, 150.0, 7.5), (-320.0, 168.0, 4.0), (-352.0, 174.0, 3.0), (-128.0, -204.0, 9.0), (-110.0, -190.0, 4.0),
          (124.0, 172.0, 9.0), (141.0, 187.0, 4.5), (112.0, 192.0, 3.0), (338.0, -142.0, 7.0), (353.0, -127.0, 3.5),
          (-18.0, 152.0, 6.0), (28.0, -150.0, 6.5), (41.0, -163.0, 3.0), (-384.0, -236.0, 6.0), (388.0, 244.0, 6.0)]

# ---- buildings: name -> (mesh, x, y, z, yaw, team). Fronts face -Y (south) at yaw 0, -X (west) at yaw -90, +X at yaw 90.
BUILD = {}
for _P in HOMES:
    BUILD.update(_P["build"])
BUILD.update(
    mine_mid=("SM_MineCliff", -4.0, 10.0, ISLE_Z, 0.0, "Neutral"),
    mine_north=("SM_MineCliff", -60.0, 292.0, ISLE_Z, 90.0, "Neutral"),
    mine_south=("SM_MineCliff", 64.0, -292.0, ISLE_Z, -90.0, "Neutral"),
)
NEUTRAL_MINES = tuple(k for k in BUILD if BUILD[k][5] == "Neutral")
HOME_MINES = ("mine0", "mine1")
MINES = tuple(k for k in BUILD if BUILD[k][0] == "SM_MineCliff")
FARMS = tuple(k for k in BUILD if k.startswith("farm"))
# the mines' crags (radius, seed) behind a mine, and their hills (crest, reach, seed)
TOR_R = dict(mine_mid=(11.0, 9), mine_north=(10.0, 1), mine_south=(10.0, 6))
HILLS = dict(mine_mid=(5.0, (4.0, 7.0), 9), mine_north=(5.0, (4.0, 7.0), 1), mine_south=(5.0, (4.0, 7.0), 6))
for _P in HOMES:
    TOR_R.update(_P["tors"])
    HILLS.update(_P["hills"])
# rocks that stand for the look alone, on the isles: (x, y, radius, height, seed)
CRAGS = [(-30.0, -10.0, 6.0, 3.0, 21), (-46.0, 310.0, 5.0, 2.5, 22), (50.0, -266.0, 5.0, 3.0, 23)]
COTTAGES = [c for _P in HOMES for c in _P["cottages"]]                    # (mesh, x, y, z, yaw)
MILLS = [m for _P in HOMES for m in _P["mills"]]                          # (x, y, z, yaw)
PLOTS = [p for _P in HOMES for p in _P["plots"]]                          # (x0, y0, x1, y1, z, what, gate)
PADDOCKS = [p for _P in HOMES for p in _P["paddocks"]]
ORCHARDS = [o for _P in HOMES for o in _P["orchards"]]                    # (x0, y0, x1, y1, z, gate): small trees in rows behind a fence


def footprint(key, pad=0.0):
    mesh, x, y, z, yaw = BUILD[key][:5]
    return _foot(mesh, x, y, yaw, pad) + (z,)


def front(key, out=0.0, along=0.0):
    """A point `out` metres in front of a building's front edge (its own -Y), `along` metres to its right."""
    mesh, x, y, z, yaw = BUILD[key][:5]
    return _front(mesh, x, y, yaw, out, along)


def behind(key, X, Y, side=3.0, depth=7.0):
    """The cells behind a building (a mine: the rock it is set in)."""
    mesh, x, y, z, yaw = BUILD[key][:5]
    (x0, y0, _), (x1, y1, _) = _bounds(mesh)
    a = math.radians(-yaw)
    lx = (X - x) * math.cos(a) - (Y - y) * math.sin(a)
    ly = (X - x) * math.sin(a) + (Y - y) * math.cos(a)
    return (lx > x0 - side) & (lx < x1 + side) & (ly > y1 - 1.0) & (ly < y1 + depth)


def tor_of(key):
    """The middle of the crag behind a mine."""
    mesh, x, y, z, yaw = BUILD[key][:5]
    dx, dy = rot(0.0, 11.0, yaw)
    return (x + dx, y + dy)


def _gate_out(k):
    m = BUILD[k][0]
    return 1.5 if m == "SM_MineCliff" else (0.2 if m == "SM_Castle" else (1.2 if m.startswith("SM_Farmstead") else (0.6 if m == "SM_BarracksYard" else 0.3)))


GATE = {k: front(k, _gate_out(k)) for k in BUILD}
G_ = GATE
SPAWN = HOMES[0]["spawn"]
START1 = HOMES[1]["spawn"]
PLAYER_START = SPAWN
RALLY0, RALLY1 = HOMES[0]["rally"], HOMES[1]["rally"]
ZONES = dict(HarbourW=PORTS[0]["middle"], HarbourE=PORTS[1]["middle"], CoveW=COVES[0][:2], CoveE=COVES[1][:2],
             IsleMid=(0.0, -22.0), IsleNorth=(-82.0, 276.0), IsleSouth=(84.0, -274.0))
LANDMASS = [PLAZA0, PLAZA1, (6.0, -24.0), (-84.0, 274.0), (86.0, -272.0)]
PADS = [("mid", 10.0, -22.0, 30.0, 14.0), ("north", -86.0, 276.0, 20.0, 12.0), ("south", 88.0, -272.0, 18.0, 12.0)]
# the isles' tracks: from the strand to the mine
ISLE_PATHS = [
    ([(8.0, -40.0), (4.0, -22.0), (-2.0, -6.0), G_["mine_mid"]], 1.2, DIRT),
    ([(-2.0, -6.0), (16.0, -10.0), (24.0, -14.0)], 1.0, DIRT),                                             # to the old shrine
    ([(-90.0, 262.0), (-76.0, 276.0), (-52.0, 284.0), G_["mine_north"]], 1.2, DIRT),
    ([(94.0, -262.0), (80.0, -272.0), (58.0, -282.0), G_["mine_south"]], 1.2, DIRT),
]
APRONS = [G_[k] for k in G_]
SHRINE = (24.0, -15.0)              # the middle isle's ruin

TREE_CLEAR = {"A": 3.6, "B": 3.4, "C": 2.2, "D": 1.3}
TREE_R = {"A": 1.6, "B": 1.5, "C": 1.1, "D": 0.7}
TREE_GAP = {"A": 11.0, "B": 10.0, "C": 7.0, "D": 4.5}
BUILD_MARGIN = 1.5
# the isles' woods, set by hand: (x, y, radius, how many, kinds)
GROVES = [(32.0, 22.0, 12.0, 6, "DCD"), (-38.0, 14.0, 9.0, 4, "DD"), (-96.0, 300.0, 11.0, 5, "DCD"), (-40.0, 268.0, 8.0, 3, "DD"),
          (92.0, -300.0, 10.0, 5, "DDC"), (56.0, -316.0, 8.0, 3, "DD")]
YARDS = [HOMES[0]["yard"], HOMES[1]["yard"]]


# ---------------------------------------------------------------------------------------------------- the ground

def grid():
    a = (-HALF + (np.arange(N) + 0.5) * CELL).astype(np.float32)
    return np.meshgrid(a, a, indexing="ij")


def box(x0, y0, x1, y1, pad=0.0):
    i0, i1 = max(0, int((x0 - pad + HALF) / CELL)), min(N, int((x1 + pad + HALF) / CELL) + 1)
    j0, j1 = max(0, int((y0 - pad + HALF) / CELL)), min(N, int((y1 + pad + HALF) / CELL) + 1)
    return (slice(i0, i1), slice(j0, j1))


def poly_box(poly, pad):
    return box(min(p[0] for p in poly), min(p[1] for p in poly), max(p[0] for p in poly), max(p[1] for p in poly), pad)


def sdist(X, Y, poly):
    """Signed distance to a polygon: > 0 inside."""
    d = dist_polyline(X, Y, list(poly) + [poly[0]])
    return np.where(in_poly(X, Y, poly), d, -d)


def min_near(h, k):
    out = h.copy()
    for ax in (0, 1):
        acc = out.copy()
        for sh in range(1, k + 1):
            acc = np.minimum(acc, np.minimum(np.roll(out, sh, axis=ax), np.roll(out, -sh, axis=ax)))
        out = acc
    return out


def max_near(h, k):
    return -min_near(-h, k)


def dilate(mask, k):
    out = mask.copy()
    for ax in (0, 1):
        acc = out.copy()
        for sh in range(1, k + 1):
            acc |= np.roll(out, sh, axis=ax) | np.roll(out, -sh, axis=ax)
        out = acc
    return out


def road_z(t, a, b):
    """A road piece's height at t (0 .. 1) along it: even from end to end, eased at both."""
    ts = 0.5 * t + 0.5 * t * t * (3.0 - 2.0 * t)
    return a[2] + ts * (b[2] - a[2])


def in_box(p, x, y, pad=0.0):
    return x.min() - pad <= p[0] <= x.max() + pad and y.min() - pad <= p[1] <= y.max() + pad


def ramp_fields(x, y, h, rock, ramps):
    """Shapes the roads down into the ground: -> (h, floor mask, surface (-1: none), the shoulders, the sheet).
    Sundered Isles' (Realm v3's base ramp): a piece's height runs evenly from end to end, the ground beside its
    walking width may differ from it by k metres in every metre away, so its shoulders slope and the land comes down
    to them: the road lies in a dell."""
    floor = np.zeros(x.shape, bool)
    shoulder = np.zeros(x.shape, bool)
    sheet = np.full(x.shape, np.nan)
    surf = np.full(x.shape, -1, np.int8)
    rag = (noise2(x, y, 2.2, 5) - 0.5) * 0.7
    worn_n = noise2(x, y, 7.0, 909)
    for (_name, a, b, hw, sf, k) in ramps:
        e_, t = seg_dist(x, y, a, b)
        near = e_ < hw + 40.0
        zs = road_z(t, a, b)
        hwv = hw + 1.2 * np.abs(2.0 * t - 1.0) ** 3                   # (a little wider at its ends)
        d = np.clip(e_ - hwv, 0.0, None)
        lim = k * d + 1.5 * np.clip(d - 12.0, 0.0, None)
        cut = np.clip(h, zs - 3.0 * np.ceil(d), zs + 3.0 * np.ceil(d))
        bound = np.where(rock, cut, np.clip(h, zs - lim, zs + lim))
        fl = (e_ <= hwv) & near
        mask = (fl | ((bound != h) & ~rock)) & near
        top = np.where(fl, zs, bound)                                 # the true slope
        h = np.where(mask, np.floor((top - 0.03) / 0.25) * 0.25, np.where(near, bound, h))
        sheet = np.where(mask, top, sheet)
        shoulder |= mask & ~fl
        floor |= fl
        worn = fl & (e_ < hw * 0.72 + rag * 1.4) & ((worn_n > 0.12) | (sf == COBBLE))      # the road: paved or worn earth, grass at its edges
        surf = np.where(worn, sf, surf)
    return h, floor, surf, shoulder & ~floor, sheet


def path_fields(x, y, hb, paths, plazas, keep=None):
    """The ways on the ground hb (the ground before them): for every cell the way it lies on (its height, its surface,
    whether it is on a flight of steps) and how far it is from the nearest way's edge. A way's height is the ground's
    own along its middle line; where that changes, the way comes down in quarter-block risers on half-metre treads cut
    into the higher ground (the old town's flights of steps: walkable by everyone)."""
    z = np.full(x.shape, np.nan)
    surf = np.full(x.shape, -1, np.int8)
    steps = np.zeros(x.shape, bool)
    best = np.full(x.shape, 1e9)
    edge = np.full(x.shape, 1e9, np.float32)
    rag = (noise2(x, y, 2.2, 5) - 0.5) * 0.7
    x0, y0 = float(x[0, 0]), float(y[0, 0])
    ni, nj = x.shape
    ds = 0.25
    for pts, wd, sf in paths:
        # the ground along the middle line, every quarter metre
        sx, sy, seg0 = [], [], []
        for a, b in zip(pts[:-1], pts[1:]):
            Ln = math.hypot(b[0] - a[0], b[1] - a[1])
            n = max(1, int(round(Ln / ds)))
            seg0.append((len(sx), n, Ln))
            for k in range(n):
                sx.append(a[0] + (b[0] - a[0]) * k / n)
                sy.append(a[1] + (b[1] - a[1]) * k / n)
        sx.append(pts[-1][0]); sy.append(pts[-1][1])
        ii = np.clip(((np.array(sx) - x0) / CELL + 0.5).astype(int), 0, ni - 1)
        jj = np.clip(((np.array(sy) - y0) / CELL + 0.5).astype(int), 0, nj - 1)
        p0 = hb[ii, jj].astype(np.float64)
        p = p0.copy()
        for i in range(1, len(p)):
            p[i] = min(p[i], p[i - 1] + 0.125)
        for i in range(len(p) - 2, -1, -1):
            p[i] = min(p[i], p[i + 1] + 0.125)
        zq = np.floor(p / 0.25 + 0.5) * 0.25
        st = np.abs(np.gradient(p)) > 1e-6
        for (a, b), (i0, n, Ln) in zip(zip(pts[:-1], pts[1:]), seg0):
            m = (x > min(a[0], b[0]) - wd - 2.0) & (x < max(a[0], b[0]) + wd + 2.0) & (y > min(a[1], b[1]) - wd - 2.0) & (y < max(a[1], b[1]) + wd + 2.0)
            if not m.any():
                continue
            qi, qj = np.nonzero(m)
            sl = (slice(qi.min(), qi.max() + 1), slice(qj.min(), qj.max() + 1))
            d, t = seg_dist(x[sl], y[sl], a, b)
            k = np.clip(np.round(t * n).astype(int), 0, n) + i0
            zz, ss = zq[k], st[k]
            inside = np.where(ss, d < wd + 0.1, (d + rag[sl]) < wd)
            take = inside & (d < best[sl])
            z[sl] = np.where(take, zz, z[sl])
            surf[sl] = np.where(take, np.where(ss & (sf == COBBLE), STONE, sf), surf[sl])
            steps[sl] = np.where(take, ss, steps[sl])
            best[sl] = np.where(take, d, best[sl])
            edge[sl] = np.minimum(edge[sl], d - wd)
    for (px, py, pr) in plazas:
        d = np.hypot(x - px, y - py)
        plaza = (d + rag) < pr
        zc = float(hb[int(np.clip((px - x0) / CELL, 0, ni - 1)), int(np.clip((py - y0) / CELL, 0, nj - 1))])
        z = np.where(plaza & np.isnan(z), zc, z)
        surf = np.where(plaza & (surf < 0), COBBLE, surf)
        edge = np.minimum(edge, d - pr)
    return z, surf, steps, edge


def mines_into(x, y, h, keys, land0, n2):
    """The mines' crags and hills (rock that rises in shelves, the mine in its face). -> (h, the rock's cells)."""
    tor = np.zeros(x.shape, bool)
    for key in keys:
        if BUILD[key][0] != "SM_MineCliff":
            continue
        base = BUILD[key][3]
        hh = h
        if key in TOR_R:
            tr, tseed = TOR_R[key]
            tx, ty = tor_of(key)
            ang = np.arctan2(y - ty, x - tx)
            dt = np.hypot(x - tx, y - ty) - (n2 - 0.5) * 3.0 + 1.8 * np.sin(ang * 2 + 0.7 + tseed) + 1.2 * np.sin(ang * 3 + 2.1) + 0.8 * np.sin(ang * 5 + 4.0)
            m = dt < tr
            up = np.clip(tr - dt, 0.0, None)
            tq = 1.0 + np.floor(shash(x, y, 2.5, 430 + tseed) * 2.6)
            th = up / 1.5 + np.clip(up - 8.0, 0.0, None) * 0.9
            hh = np.where(m, np.maximum(h, base + np.clip(np.ceil(th / tq) * tq, 1.0, 9.0)), h)
            tor |= m & land0
        crest, reach, hseed = HILLS[key]
        mh = minehill.hill(x, y, BUILD[key][1], BUILD[key][2], BUILD[key][4], crest, reach, hseed, noise2(x, y, 7.0, 400 + hseed))
        hh = np.where(mh > 0, np.maximum(hh, base + mh), hh)
        h = np.where(land0, hh, h)
        tor |= (mh > 0) & land0
    return h, tor


def home_shape(P, x, y):
    """A home island's ground on its own cells (x, y), the old town's way (town_layout.heights and surface), from the
    plan P. -> a dict of its heights, surfaces and masks."""
    seed = P["seed"]
    n1, n2 = noise2(x, y, 14.0, 3 + seed), noise2(x, y, 7.0, 17 + seed)
    hs = shash(x, y, 0.5, 13)
    none = np.zeros(x.shape, bool)
    pt = P["port"]
    keys = list(P["build"])
    ramps = P["ramps"]
    cx, cy, cr = P["cove"]

    # ---- the coast: metres inside the land (> 0); ragged, calm at the harbour and the roads down
    crag = (noise2(x, y, 6.0, 11 + seed) - 0.5) * 3.0 + (noise2(x, y, 16.0, 12 + seed) - 0.5) * 5.0
    calm_c = np.ones(x.shape)
    q = pt["quay"]
    calm_c *= np.clip((np.hypot(x - (q[0] + q[2]) / 2, y - (q[1] + q[3]) / 2) - 36.0) / 14.0, 0.0, 1.0)
    for (_n, a, bb, hw, _s, _k) in ramps:
        calm_c *= 0.25 + 0.75 * np.clip((seg_dist(x, y, a, bb)[0] - hw - 14.0) / 14.0, 0.0, 1.0)
    dl = sdist(x, y, P["coast"]) + crag * (0.35 + 0.65 * calm_c)
    land0 = dl > 0
    # how much of a cliff the coast is here (1) or a tapering shore (0)
    cf = np.zeros(x.shape)
    for (ax, ay, ar) in P["cliffs"]:
        cf = np.maximum(cf, np.clip(1.0 - (np.hypot(x - ax, y - ay) - ar) / 9.0, 0.0, 1.0))

    # ---- the levels: terraces of a metre, their edges wandering
    h = np.zeros(x.shape)
    for k, (poly, z, wander, mode) in enumerate(P["levels"]):
        d = sdist(x, y, poly) + ((noise2(x, y, 14.0, 31 + 7 * k + seed) - 0.5) * wander if wander else 0.0)
        h = np.where(d > 0, np.maximum(h, z) if mode == "max" else z, h)
    for (mx, my, mr, mz, wander) in P["mounds"]:
        h = np.where(np.hypot(x - mx, y - my) < mr + (n1 - 0.5) * wander, mz, h)
    # ---- the plots' terraces, the paddocks, the buildings' pads
    flat = none.copy()
    for (x0, y0, x1, y1, z) in P["plot_terrace"]:
        h = np.where(in_rect(x, y, (x0, y0, x1, y1)), z, h)
    for (x0, y0, x1, y1, z, _k, _g) in P["plots"]:
        m = in_rect(x, y, (x0, y0, x1, y1), 0.9)
        h = np.where(m, z, h)
        flat |= m
    pads = []
    for k in keys:
        f = footprint(k, 1.0)
        pads.append(f)
        if BUILD[k][0] != "SM_MineCliff":
            m = in_rect(x, y, f[:4])
            h = np.where(m, f[4], h)
            flat |= m
    for (mesh, ccx, ccy, cz, yaw) in P["cottages"]:
        f = _foot(mesh, ccx, ccy, yaw, 0.75)
        pads.append(f + (cz,))
        h = np.where(in_rect(x, y, f), cz, h)
        flat |= in_rect(x, y, f)
    for (mx, my, mz, yaw) in P["mills"]:
        f = _foot("SM_Windmill", mx, my, yaw, 0.75)
        pads.append(f + (mz,))
        flat |= in_rect(x, y, f, 2.0)
    for pk in P["paddocks"]:
        m = in_rect(x, y, pk["rect"], 0.5)
        h = np.where(m, pk["z"], h)
        flat |= m
    for (x0, y0, x1, y1, z, _g) in P["orchards"]:
        m = in_rect(x, y, (x0, y0, x1, y1), 0.5)
        h = np.where(m, z, h)
        flat |= m
    green = none.copy()
    for (x0, y0, x1, y1, z) in P["greens"]:
        m = in_rect(x, y, (x0, y0, x1, y1))
        h = np.where(m, z, h)
        flat |= m
        green |= m

    # ---- the tapering shore: the land comes down to the sea in grass steps of half a metre, each edge wandering on
    # its own, to a low rim (RIM_Z) where the game lays its beach. Not where the plan keeps a cliff. The cove: a
    # strand at the rim, wider
    dcove = np.hypot(x - cx, y - cy) + (noise2(x, y, 9.0, 61 + seed) - 0.5) * 4.0
    dt = np.minimum(dl, np.maximum(dcove - cr, 0.0) + 0.5)
    cap = np.full(x.shape, RIM_Z)
    at = 1.0
    for k in range(16):
        tread = (2.3 if k < 6 else 1.7) + 0.5 * math.sin(1.7 * k + seed)
        wob = (noise2(x, y, 11.0, 500 + 13 * k + seed) - 0.5) * 2.4 + (noise2(x, y, 4.0, 700 + 13 * k + seed) - 0.5) * 0.8
        cap = cap + np.where(dt > at + wob, 0.5, 0.0)
        at += tread
    taper = cf < 0.55
    cap = np.where(taper, cap, 99.0)
    slope = land0 & (cap < h)
    h = np.where(land0, np.minimum(h, cap), h)

    # ---- the mines
    h, tor = mines_into(x, y, h, keys, land0, n2)
    for k in keys:
        if BUILD[k][0] == "SM_MineCliff":
            h = np.where(behind(k, x, y) & land0, np.maximum(h, BUILD[k][3] + 5.0), h)
            h, _bay = minehill.embed(x, y, h, BUILD[k][1], BUILD[k][2], BUILD[k][3], BUILD[k][4])
            tf = footprint(k, 1.5)
            flat |= in_rect(x, y, tf[:4], 2.5)
    tw = footprint(next(k for k in keys if BUILD[k][0] == "SM_WatchTower"), 1.0)      # (a mine's hill never climbs the tower's pad)
    h = np.where(in_rect(x, y, tw[:4]), tw[4], h)
    hb = h.copy()                                                              # the ground before the lawns, the roads and the water

    # ---- the lawns are not one flat sheet: low grass platforms a quarter block high (the old town's)
    lawn = (noise2(x, y, 4.5, 77 + seed) > 0.58) & ~flat & ~tor & land0
    h = np.where(lawn, h + 0.25, h)

    # ---- the road down to the harbour (smooth: a sheet over the voxels' shelves), the quay, the old landing
    h, rfloor, rsurf, rshoulder, sheet = ramp_fields(x, y, h, tor, ramps)
    dc = dl.copy()
    quay = in_rect(x, y, pt["quay"])
    ledge = none.copy()
    for (x0, y0, x1, y1, z) in P["landings"]:
        m = in_rect(x, y, (x0, y0, x1, y1))
        ledge |= m
        h = np.where(m, z, h)
        hb = np.where(m, z, hb)
    dc = np.where(quay | ledge | (rfloor & (dl > -4.0)), np.maximum(dc, 3.0), dc)
    h = np.where(quay & ~rfloor, DOCK_Z, h)
    hb = np.where(quay | rfloor, h, hb)
    land = dc > 0

    # ---- the ways
    pz, psurf, psteps, road_d = path_fields(x, y, hb, P["paths"], [P["plaza"] + (P["plaza_r"],)])
    path = ~np.isnan(pz) & land & ~rfloor & ~quay
    apron = none.copy()
    for (ax, ay) in P["aprons"] + [GATE[k] for k in keys]:
        apron |= np.hypot(x - ax, y - ay) < 1.6
    near_steps = dilate(psteps & path, 5)
    sunk = path & ~psteps & ~apron & ~near_steps & (psurf == COBBLE) & ~ledge
    h = np.where(path, pz - np.where(sunk, 0.25, 0.0), h)

    # ---- the cliffs: ragged rock ledges on the edge, rocks standing in the sea at the foot (the old town's)
    keep = path | apron | quay | ledge | rfloor
    for k in keys:
        keep |= in_rect(x, y, footprint(k, 1.5)[:4])
    rocky = cf > 0.6
    blk = shash(x, y, 1.5, 7 + seed, shear=0.4)
    blk2 = shash(x, y, 0.75, 9 + seed)
    cut1 = land & (dc < 1.3) & ~keep & (blk > 0.62) & rocky
    cut2 = land & (dc < 2.6) & (dc >= 1.3) & ~keep & (blk > 0.8) & rocky
    h = np.where(cut1, h - 1.0 - np.round(blk2 * 3.0) * 0.5, h)
    h = np.where(cut2, h - 0.5 - np.round(blk2) * 0.5, h)
    # a rim of rock along a cliff's top (boulders a quarter to a whole block proud): the shore stays a shore of rock
    # for the game's shore maker, which else terraces every bank of grass
    rim = land & rocky & (dc < 6.5 + (n2 - 0.5) * 3.0) & ~keep & ~cut1 & ~cut2
    bould = rim & (shash(x, y, 1.0, 23 + seed, shear=0.3) > 0.66)
    h = np.where(bould, h + 0.25 + np.round(shash(x, y, 1.0, 29 + seed, shear=0.3) * 3.0) * 0.25, h)
    h = np.where(~land, SEABED, h)
    rocks = ~land & (dc > -3.2) & (blk > 0.52) & rocky & ~dilate(quay | ledge, 10)
    h = np.where(rocks, SEA - 0.5 + np.round(blk2 * 5.0) * 0.5 * (1.0 + dc / 3.2), h)

    # ---- the river and the ponds
    wz = np.full(x.shape, np.nan)                                              # the water's top, where there is any
    wrag = (noise2(x, y, 3.0, 21 + seed) - 0.5) * 0.8
    wet = []
    gshelf = none.copy()
    for r in P["reaches"]:
        d = dist_polyline(x, y, r["line"]) - r["hw"]
        for (px, py, pr) in r["ponds"]:
            d = np.minimum(d, np.hypot(x - px, y - py) - pr)
        zone = in_poly(x, y, r["zone"][0]) == r["zone"][1]
        if r["kind"] == "brook":
            d = d + wrag
            m = (d < 0) & zone & land & ~path
            h = np.where(m, r["z"] - 0.25, h)
            h = np.where(m & (d < -0.9), r["z"] - 0.5, h)
            bank = (d >= 0) & (d < 1.0) & zone & land & ~path
            h = np.where(bank, r["z"] + 0.5, h)
        else:
            d = d + wrag * 0.6
            m = (d < 0) & zone & land
            h = np.where(m, r["z"] - 0.75, h)
            h = np.where(m & (d < -0.9), r["z"] - 1.25, h)
            sh = (d >= 0) & (d < 0.75) & zone & land & ~keep & (blk > 0.55)
            h = np.where(sh, np.minimum(h, np.maximum(r["z"] + 1.5 - np.round(blk2) * 0.5, r["z"] + 0.5)), h)
            gshelf |= sh
        wz = np.where(m, r["z"], wz)
        wet.append(m)
    # the falls: a curtain where a reach meets the next one down, and where the last one meets the sea
    fall = none.copy()
    for k, r in enumerate(P["reaches"]):
        nxt = wet[k + 1] if k + 1 < len(wet) else ~land
        c = (wet[k] & dilate(nxt, 3)) | (nxt & dilate(wet[k], 2))
        wz = np.where(c, r["z"], wz)
        fall |= c & ~wet[k]
    lilym = none.copy()
    for i, (px, py, pr, zs) in enumerate(P["lily"]):
        d = np.hypot(x - px, y - py) - pr + wrag
        m = (d < 0) & land & ~path
        h = np.where(m, zs - 0.75, h)
        h = np.where(m & (d < -1.0), zs - 1.0, h)
        bank = (d >= 0) & (d < 1.2) & ~path & land
        h = np.where(bank, np.maximum(np.minimum(h, zs + 0.5), zs + 0.25), h)
        wz = np.where(m, zs, wz)
        lilym |= m
    water = np.isfinite(wz) & land
    deck = none.copy()
    (dx, dy), yaw = pt["dock"]                                                 # the pier's planks (SM_Dock: 3 m wide, 9 m long, a head 8 x 3.5 m)
    a = math.radians(-yaw)
    lx = (x - dx) * math.cos(a) - (y - dy) * math.sin(a)
    ly = (x - dx) * math.sin(a) + (y - dy) * math.cos(a)
    deck |= ((np.abs(lx) <= 1.5) & (ly <= 0.25) & (ly >= -9.0)) | ((np.abs(lx) <= 4.0) & (ly <= -9.0) & (ly >= -12.5))

    # (the sheet lies only where the voxels are still the road's and its shoulders')
    sheet = np.where(np.isfinite(sheet) & land & ~water & (h == np.floor((sheet - 0.03) / 0.25) * 0.25), sheet, np.nan)
    rshoulder &= np.isfinite(sheet)

    # ---- the surfaces
    s = np.zeros(x.shape, np.int8)
    drop = h - min_near(h, 2)
    tame = land & ~tor
    s[tame & (noise2(x, y, 5.0, 41 + seed) > 0.82)] = DIRT
    s[tame & (noise2(x, y, 3.0, 61 + seed) > 0.84)] = MOSSY
    for (x0, y0, x1, y1, z, what, _g) in P["plots"]:
        inside = in_rect(x, y, (x0, y0, x1, y1), -0.4)
        s[inside & ((what != "sheep") | (noise2(x, y, 3.0, 31) > 0.52))] = DIRT
    for pk in P["paddocks"]:
        s[in_rect(x, y, pk["rect"], -0.3) & (noise2(x, y, 3.5, 31) > 0.6)] = DIRT
    s[rim] = np.where(hs[rim] > 0.8, GRASS, np.where(hs[rim] > 0.38, STONE, MOSSY))
    s[tor] = np.where(hs[tor] > 0.45, STONE, MOSSY)
    s[tor & (drop < 0.5) & (max_near(h, 2) - h < 0.5) & (hs > 0.5)] = GRASS
    s[path] = psurf[path]
    s[quay] = np.where(hs[quay] > 0.3, COBBLE, STONE)
    s[ledge] = np.where(hs[ledge] > 0.5, STONE, COBBLE)
    rs = rsurf >= 0
    s[rs] = rsurf[rs]
    cut = (cut1 | cut2 | gshelf) & ~water
    s[cut] = np.where(hs[cut] > 0.5, STONE, MOSSY)
    s[rocks] = np.where(hs[rocks] > 0.6, MOSSY, STONE)
    s[~land & ~rocks] = GRAVEL
    s[water] = GRAVEL
    rough = tor | cut | water | rim | fall
    opn = land & ~rough & ~slope & ~path
    return dict(h=h, s=s, dc=dc, dl=dl, land=land, sea=~land & ~rocks, rocks=rocks, flank=rim | cut1 | cut2, tor=tor, quay=quay | ledge, deck=deck,
                pond=water | fall, wz=wz, lily=lilym, green=green & land & ~slope, rfloor=rfloor, shoulder=rshoulder, sheet=sheet, roads=np.where(path, psurf, -1).astype(np.int8),
                road_d=road_d, path=path | rfloor, rough=rough, pads=pads, open=opn, slope=slope, steps=psteps & path)


def isle_shape(coast, x, y, seed):
    """A mine isle: low and level, a beach all round (Sundered Isles' island)."""
    n2 = noise2(x, y, 7.0, 17)
    hs = shash(x, y, 0.5, 13)
    none = np.zeros(x.shape, bool)
    keys = [k for k in ("mine_mid", "mine_north", "mine_south") if in_box(BUILD[k][1:3], x, y)]
    dl = sdist(x, y, coast) + ((noise2(x, y, 6.0, 11 + seed) - 0.5) * 3.0 + (noise2(x, y, 24.0, 12 + seed) - 0.5) * 6.0) * 0.4
    h = np.full(x.shape, ISLE_Z)
    land0 = dl > 0
    h, tor = mines_into(x, y, h, keys, land0, n2)
    for (tx, ty, tr, th_, tseed) in CRAGS:
        if not in_box((tx, ty), x, y):
            continue
        ang = np.arctan2(y - ty, x - tx)
        dt = np.hypot(x - tx, y - ty) - (n2 - 0.5) * 2.0 + 1.0 * np.sin(ang * 2 + tseed) + 0.7 * np.sin(ang * 3 + 2.1 * tseed)
        m = (dt < tr) & land0
        up = np.clip(tr - dt, 0.0, None)
        hh = np.clip(np.ceil((up / 1.3 + shash(x, y, 1.5, 440 + tseed) * 0.8)), 1.0, th_)
        h = np.where(m, h + hh, h)
        tor |= m
    pads = []
    for k in keys:
        h = np.where(behind(k, x, y) & land0, np.maximum(h, BUILD[k][3] + 5.0), h)
    for k in keys:
        pads.append(footprint(k, 1.0))
        h, _bay = minehill.embed(x, y, h, BUILD[k][1], BUILD[k][2], BUILD[k][3], BUILD[k][4])
    land = land0
    h = np.where(~land, SEABED, h)
    paths = [p for p in ISLE_PATHS if in_box(p[0][0], x, y)]
    _pz, psurf, _st, road_d = path_fields(x, y, h, paths, [])
    path = (psurf >= 0) & land & ~tor
    s = np.zeros(x.shape, np.int8)
    drop = h - min_near(h, 2)
    rise2 = max_near(h, 2) - h
    tame = land & ~tor
    s[tame & (noise2(x, y, 5.0, 43 + seed) > 0.86)] = DIRT
    s[tame & (noise2(x, y, 3.0, 63 + seed) > 0.88)] = MOSSY
    s[tor] = np.where(hs[tor] > 0.45, STONE, MOSSY)
    s[tor & (drop < 0.5) & (rise2 < 0.5) & (hs > 0.5)] = GRASS
    s[path] = psurf[path]
    s[~land] = GRAVEL
    s[(rise2 >= 2.0) & (s == GRASS) & tame & (hs > 0.5)] = MOSSY
    return dict(h=h, s=s, dc=dl.copy(), dl=dl, land=land, sea=~land, rocks=none.copy(), flank=none.copy(), tor=tor, quay=none.copy(), deck=none.copy(),
                pond=none.copy(), wz=np.full(x.shape, np.nan), lily=none.copy(), green=none.copy(), rfloor=none.copy(), shoulder=none.copy(), sheet=np.full(x.shape, np.nan),
                roads=np.where(path, psurf, -1).astype(np.int8), road_d=road_d, path=path, rough=tor.copy(), pads=pads, open=land & ~tor,
                slope=none.copy(), steps=none.copy())


LANDS = [("home", "west", COAST0, 0), ("home", "east", COAST1, 100)] + [("isle", n, poly, 200 + 50 * i) for i, (n, _c, poly) in enumerate(ISLES)]


def heights():
    X, Y = grid()
    h = np.full(X.shape, SEABED, np.float32)
    s = np.full(X.shape, GRAVEL, np.int8)
    dc = np.full(X.shape, -99.0, np.float32)
    dl = np.full(X.shape, -99.0, np.float32)
    sheet = np.full(X.shape, np.nan, np.float32)
    wz = np.full(X.shape, np.nan, np.float32)
    road_d = np.full(X.shape, 1e9, np.float32)
    names = ("land", "rocks", "flank", "tor", "quay", "deck", "pond", "lily", "green", "rfloor", "shoulder", "path", "rough", "open", "slope", "steps")
    M = {k: np.zeros(X.shape, bool) for k in names}
    roads = np.full(X.shape, -1, np.int8)
    land_id = np.full(X.shape, -1, np.int8)
    pads = []
    boxes = []
    for li, (kind, name, coast, seed) in enumerate(LANDS):
        sl = poly_box(coast, 34.0)
        x, y = X[sl].astype(np.float64), Y[sl].astype(np.float64)
        r = home_shape(HOMES[li], x, y) if kind == "home" else isle_shape(coast, x, y, seed)
        h[sl] = r["h"]
        s[sl] = r["s"]
        dc[sl] = np.clip(r["dc"], -99.0, 99.0)
        dl[sl] = np.clip(r["dl"], -99.0, 99.0)
        sheet[sl] = r["sheet"]
        wz[sl] = r["wz"]
        road_d[sl] = r["road_d"]
        roads[sl] = r["roads"]
        for k in names:
            M[k][sl] = r[k]
        land_id[sl] = np.where(r["land"], li, -1)
        pads += r["pads"]
        boxes.append(sl)
        print("havensound: %-5s %-5s land %6.0f m2, open level ground %6.0f m2, shore slope %5.0f m2" % (
            kind, name, r["land"].sum() * CELL * CELL, r["open"].sum() * CELL * CELL, r["slope"].sum() * CELL * CELL))
    # ---- the islets: rock (the small ones stand as stacks)
    islet = np.zeros(X.shape, bool)
    for (ix, iy, r_) in ISLETS:
        sl = box(ix - r_, iy - r_, ix + r_, iy + r_, 12.0)
        x, y = X[sl].astype(np.float64), Y[sl].astype(np.float64)
        isd = softground.islet(x, y, ix, iy, r_, ((noise2(x, y, 6.0, 11) - 0.5) * 3.0 + (noise2(x, y, 24.0, 12) - 0.5) * 6.0) * 0.25, p=2.4)
        hi = SEA + 1.0 + np.floor((np.clip(isd, 0.0, None) * 1.3 + shash(x, y, 1.5, 61) * 1.6) / 0.5) * 0.5
        on = isd > 0
        blk, blk2 = shash(x, y, 1.5, 7, shear=0.4), shash(x, y, 0.75, 9)
        rk = ~on & (isd > -3.2) & (blk > 0.52)
        hh = np.where(on, np.minimum(hi, SEA + 8.0), np.where(rk, SEA - 0.5 + np.round(blk2 * 5.0) * 0.5 * (1.0 + isd / 3.2), SEABED))
        hs = shash(x, y, 0.5, 13)
        drop = hh - min_near(hh, 2)
        ss = np.where(on, np.where((drop < 0.5) & (hh > SEA + 3.0) & (hs > 0.25), GRASS, np.where(hs > 0.45, STONE, MOSSY)), np.where(rk, np.where(hs > 0.6, MOSSY, STONE), GRAVEL))
        h[sl] = hh
        s[sl] = ss
        dc[sl] = np.maximum(dc[sl], np.clip(isd, -99.0, 99.0))
        M["land"][sl] |= on
        M["rocks"][sl] |= rk
        M["rough"][sl] |= on
        islet[sl] |= on
    land = M["land"]
    sea = ~land & ~M["rocks"]
    top = np.where(np.isfinite(sheet), sheet + 0.03, h).astype(np.float32)
    R = dict(falls=M["pond"], falls_top=wz, flank=M["flank"], tor=M["tor"], islet=islet, shoulder=M["shoulder"], brook=M["pond"])
    hazard = np.zeros(X.shape, bool)                                         # (no hidden walls on this map: the sea is its edge)
    return dict(X=X, Y=Y, h=h, s=s, land=land, dc=dc, dl=dl, sea=sea, rocks=M["rocks"], deck=M["deck"], quay=M["quay"], pond=M["pond"], lily=M["lily"], green=M["green"],
                wz=np.full(X.shape, np.nan, np.float32), water_top=wz, path=M["path"], roads=roads, road_d=road_d, rfloor=M["rfloor"], pads=pads, hazard=hazard, R=R,
                rough=M["rough"], open=M["open"], slope=M["slope"], steps=M["steps"], sheet=sheet, top=top, land_id=land_id, boxes=boxes)


def surface(G):
    return G["s"]


def ground(h, x, y):
    i = int(np.clip((x + HALF) / CELL, 0, N - 1))
    j = int(np.clip((y + HALF) / CELL, 0, N - 1))
    return float(h[i, j])


# ---------------------------------------------------------------------------------------------------- things

class Solids(list):
    """What stands where, (x, y, r): a list that can also be asked quickly."""
    B = 8.0

    def __init__(self):
        super().__init__()
        self.cells = {}

    def append(self, it):
        super().append(it)
        self.cells.setdefault((int(it[0] // self.B), int(it[1] // self.B)), []).append(it)

    def hits(self, x, y, r, reach=4.0):
        k = int((r + reach) // self.B) + 1
        ci, cj = int(x // self.B), int(y // self.B)
        for i in range(ci - k, ci + k + 1):
            for j in range(cj - k, cj + k + 1):
                for (a, b, q) in self.cells.get((i, j), ()):
                    if math.hypot(x - a, y - b) < r + q:
                        return True
        return False


class Scene:
    def __init__(self, G, s):
        self.G, self.h, self.s = G, G["top"], s
        self.items = []
        self.missing = set()
        self.solid = Solids()
        self.trees = []                    # (x, y, kind, scale)

    def add(self, mesh, x, y, yaw=0.0, scale=1.0, z=None, dz=0.0, group="village", tags=None, r=None, team=None):
        if not os.path.exists(os.path.join(MESHES, mesh + ".json")):
            self.missing.add(mesh)
        zz = ground(self.h, x, y) if z is None else z
        it = dict(mesh=mesh, pos=[round(x, 3), round(y, 3), round(zz + dz, 3)], yaw=round(yaw, 2), scale=round(scale, 3), group=group)
        if tags:
            it["tags"] = list(tags)
        if team is not None:
            it["team"] = team
        self.items.append(it)
        if r:
            self.solid.append((x, y, r))
        return it

    def building(self, mesh, x, y, z, yaw, team, group="buildings", tags=None):
        self.add(mesh, x, y, yaw, z=z, group=group, team=team, tags=tags)
        for pr in meta(mesh).get("props", []):
            px, py = rot(pr["pos"][0], pr["pos"][1], yaw)
            # (a farm's wheat and animals too: the level's own actors, which the game hides when a farm of the map's own falls)
            self.add(pr["mesh"], x + px, y + py, yaw + float(pr.get("yaw", 0.0)), float(pr.get("scale", 1.0)), z=z + pr["pos"][2], group="props")

    def tree(self, kind, x, y, yaw=0.0, scale=1.0, group="forest", z=None):
        r = TREE_R[kind] * scale
        self.add("SM_Tree2_%s_Trunk" % kind, x, y, yaw, scale, z=z, dz=-0.15, group=group, r=r)
        self.add("SM_Tree2_%s_Leaves" % kind, x, y, yaw, scale, z=z, dz=-0.15, group=group)
        self.trees.append((x, y, kind, scale))

    def fence(self, rect, z, gap=None, skip=()):
        """A rail fence round a rectangle, 2 m pieces; gap = (side 'n'|'s'|'e'|'w', from, to): an opening, a lantern on
        one of its posts (town_layout's)."""
        x0, y0, x1, y1 = rect
        sides = dict(s=((x0, y0), (x1, y0)), e=((x1, y0), (x1, y1)), n=((x1, y1), (x0, y1)), w=((x0, y1), (x0, y0)))
        for name, ((ax, ay), (bx, by)) in sides.items():
            Ln = math.hypot(bx - ax, by - ay)
            runs = [(0.0, Ln)]
            if gap and gap[0] == name:
                horiz = name in "sn"
                g0, g1 = sorted((abs(gap[1] - (ax if horiz else ay)), abs(gap[2] - (ax if horiz else ay))))
                runs = [(0.0, g0), (g1, Ln)]
                for k, g in enumerate((g0, g1)):
                    t = g / Ln
                    self.add("SM_Fence_Post_Lantern" if k == 0 else "SM_Fence_Post", ax + (bx - ax) * t, ay + (by - ay) * t, 0.0, z=z, group="farm", r=0.3)
            yaw = math.degrees(math.atan2(by - ay, bx - ax))
            for (r0, r1) in runs:
                if r1 - r0 < 0.4:
                    continue
                k = max(1, int(round((r1 - r0) / 2.0)))
                sc = (r1 - r0) / (k * 2.0)
                for j in range(k):
                    t = (r0 + (r1 - r0) * j / float(k)) / Ln
                    px, py = ax + (bx - ax) * t, ay + (by - ay) * t
                    mx_, my_ = px + (bx - ax) / Ln * sc, py + (by - ay) / Ln * sc
                    if any(q[0] - 0.2 < mx_ < q[2] + 0.2 and q[1] - 0.2 < my_ < q[3] + 0.2 for q in skip):
                        continue
                    it = self.add("SM_Fence_Straight", px, py, yaw, z=z, group="farm")
                    it["scale3"] = [round(sc, 3), 1.0, 1.0]
                    self.solid.append((mx_, my_, 1.0))
            self.add("SM_Fence_Post", ax, ay, yaw, z=z, group="farm", r=0.3)


def rect_gap(x, y, f):
    return math.hypot(max(f[0] - x, 0.0, x - f[2]), max(f[1] - y, 0.0, y - f[3]))


_FOOT_ = {k: footprint(k) for k in BUILD}
_COT_ = [_foot(m, x, y, yaw) for (m, x, y, _z, yaw) in COTTAGES] + [_foot("SM_Windmill", x, y, yaw, 0.5) for (x, y, _z, yaw) in MILLS]
_PORT_ = [_foot(m, x, y, yaw, 0.5) for pt in PORTS for (m, x, y, _z, yaw) in pt["things"]]
_KEEP_ = [p[:4] for p in PLOTS] + [p["rect"] for p in PADDOCKS] + [o[:4] for o in ORCHARDS]


def tree_blocked(x, y, kind, scale=1.0, margin=BUILD_MARGIN):
    """Would this tree stand in or right against a building (its footprint and its gate), a cottage or a plot?"""
    reach = TREE_CLEAR[kind] * scale + margin
    for k in BUILD:
        if rect_gap(x, y, _FOOT_[k]) < reach:
            return k
    for k, (gx, gy) in GATE.items():
        if math.hypot(x - gx, y - gy) < reach + 3.0:
            return k + " gate"
    for f in _COT_ + _PORT_:
        if rect_gap(x, y, f) < reach:
            return "cottage"
    for p in _KEEP_:
        if rect_gap(x, y, p) < reach * 0.6:
            return "plot"
    return None


def things(G, s):
    h = G["top"]
    sc = Scene(G, s)
    rng = np.random.default_rng(20261202)

    def cell(x, y):
        return int(np.clip((x + HALF) / CELL, 2, N - 3)), int(np.clip((y + HALF) / CELL, 2, N - 3))

    def level(x, y, r=2, tol=0.0):
        i, j = cell(x, y)
        v = (G["h"][max(i - r, 0), j], G["h"][i, j], G["h"][min(i + r, N - 1), j], G["h"][i, max(j - r, 0)], G["h"][i, min(j + r, N - 1)])
        return max(v) - min(v) <= tol

    rects = [p[:4] for p in G["pads"]]

    def on_pad(x, y, pad=0.6):
        for (x0, y0, x1, y1) in rects:
            if x0 - pad < x < x1 + pad and y0 - pad < y < y1 + pad:
                return True
        for p in _KEEP_:
            if p[0] - pad < x < p[2] + pad and p[1] - pad < y < p[3] + pad:
                return True
        for P in HOMES:
            if math.hypot(x - P["plaza"][0], y - P["plaza"][1]) < P["plaza_r"] + 0.8:
                return True
            if any(math.hypot(x - b[0], y - b[1]) < 5.0 for b in P["bridges"]):
                return True
        return False

    def free(x, y, r, path_gap=0.5, allow_pad=False, lvl=True, tol=0.0):
        i, j = cell(x, y)
        if s[i, j] in (COBBLE, PLANK, GRAVEL) or not G["land"][i, j] or G["rough"][i, j] or G["quay"][i, j] or G["rfloor"][i, j] or G["dc"][i, j] < 1.2:
            return False
        if G["road_d"][i, j] < path_gap + r or (lvl and not np.isfinite(G["sheet"][i, j]) and not level(x, y, max(1, int(r / CELL)), tol)):
            return False
        if not allow_pad and on_pad(x, y, 0.4 + r):
            return False
        return not sc.solid.hits(x, y, r)

    def crops(x0, y0, x1, y1, z, mesh="SM_Wheat", step=1.0, scale=(0.92, 1.1), jitter=0.06):
        nx, ny = max(1, int(round((x1 - x0) / step))), max(1, int(round((y1 - y0) / step)))
        for i in range(nx):
            for j in range(ny):
                x = x0 + (i + 0.5) * (x1 - x0) / nx + rng.uniform(-jitter, jitter)
                y = y0 + (j + 0.5) * (y1 - y0) / ny + rng.uniform(-jitter, jitter)
                m = mesh if isinstance(mesh, str) else mesh[(i if len(mesh) < 4 else j) % len(mesh)]
                sc.add(m, x, y, float(rng.integers(0, 4)) * 90.0 + rng.uniform(-8, 8), float(rng.uniform(*scale)), z=z, group="plants")

    # ---- the buildings (with what their sidecars ask to have placed with them)
    for key, (mesh, x, y, z, yaw, team) in BUILD.items():
        # (StartTrainer: the level's barracks and range stay when a match starts, UVLConstruction::ClearStartTrainers)
        sc.building(mesh, x, y, z - 0.01, yaw, team, tags=(["Mounded"] if mesh == "SM_MineCliff" else (["StartTrainer"] if mesh in ("SM_BarracksYard", "SM_ArcheryHall") else None)))
        f = footprint(key)
        sc.solid.append(((f[0] + f[2]) / 2, (f[1] + f[3]) / 2, max(f[2] - f[0], f[3] - f[1]) / 2 + 0.5))
    for k in NEUTRAL_MINES:                                               # a purple banner either side of every free vein's mouth
        for along in (-6.0, 9.2):
            x, y = front(k, 1.6, along)
            sc.add("SM_NeutralBanner", x, y, BUILD[k][4], z=ground(h, x, y), group="props", r=0.6)

    for P in HOMES:
        team = P["team"]
        pt = P["port"]
        # ---- the harbour: the pier and its ship, what stands on the quay, a banner of the side's cloth at the road's foot
        (dx, dy), dyaw = pt["dock"]
        sc.building("SM_Dock", dx, dy, DOCK_Z, dyaw, team)
        ship = sc.add(SHIP, pt["ship"][0], pt["ship"][1], pt["ship"][2], z=SEA, group="props", tags=["TroopShip:%d" % team])
        ship["cloth"] = team
        for (mesh, x, y, z, yaw) in pt["things"]:
            sc.add(mesh, x, y, yaw, z=z, group="port", r=3.0, team=team)
        for a_ in (-4.6, 8.6):
            x, y = pt["at"](a_, 1.3)
            it = sc.add("SM_PlazaBanner", x, y, pt["yaw"], z=DOCK_Z, group="village", r=1.2)
            it["cloth"] = team
            it["plain"] = True
        for (a_, b_, m, yaw) in ((-6.0, 2.0, "SM_Barrel", 0), (-7.4, 2.4, "SM_Crate", 15), (-12.0, 3.0, "SM_CrateStack", 0), (-24.0, 3.0, "SM_Sacks", 30),
                                 (-25.4, 5.2, "SM_Barrel", 0), (19.0, 2.2, "SM_Crate", 40), (-14.0, 11.6, "SM_Port_Nets", 90), (4.6, 11.8, "SM_CrateStack", 10)):
            x, y = pt["at"](a_, b_)
            sc.add(m, x, y, pt["yaw"] + yaw, z=DOCK_Z, group="village", r=0.9)
        sc.add("SM_PlazaBanner", P["plaza"][0], P["plaza"][1], z=ground(h, *P["plaza"]), r=1.3, team=team)
        for (bx, by, byaw, bz) in P["bridges"]:
            sc.add("SM_Bridge", bx, by, byaw, z=bz + 0.04, group="buildings")

        # ---- the cottages (scenery: "plain", no tags) in their paddocks: wheat, animals, hay
        for i, (mesh, x, y, z, yaw) in enumerate(P["cottages"]):
            it = sc.add(mesh, x, y, yaw, z=z - 0.01, group="buildings", r=3.6)
            it["plain"] = True
        for pk in P["paddocks"]:
            skip = []
            if pk["cottage"] is not None:
                mesh, x, y, z, yaw = P["cottages"][pk["cottage"]]
                skip = [_foot(mesh, x, y, yaw)]
            sc.fence(pk["rect"], pk["z"], pk["gap"], skip=skip)
            for (x0, y0, x1, y1) in pk["wheat"]:
                crops(x0, y0, x1, y1, pk["z"])
            for (m, x, y, yaw) in pk["things"]:
                sc.add(m, x, y, yaw, z=pk["z"], group="farm", r=0.6 if m in ("SM_Sheep", "SM_Pig", "SM_Chicken", "SM_HayBale", "SM_Barrel") else 0.9)

        for (x0, y0, x1, y1, z, gs) in P["orchards"]:
            cx, cy = (x0 + x1) / 2.0, (y0 + y1) / 2.0
            sc.fence((x0, y0, x1, y1), z, (gs, cx - 1.0, cx + 1.0) if gs in "sn" else (gs, cy - 1.0, cy + 1.0))
            nx, ny = int((x1 - x0 - 2.0) // 3.6) + 1, int((y1 - y0 - 2.0) // 3.6) + 1
            for i in range(nx):
                for j in range(ny):
                    tx = x0 + 1.6 + i * (x1 - x0 - 3.2) / max(nx - 1, 1) + rng.uniform(-0.2, 0.2)
                    ty = y0 + 1.6 + j * (y1 - y0 - 3.2) / max(ny - 1, 1) + rng.uniform(-0.2, 0.2)
                    sc.tree("D", tx, ty, float(rng.integers(0, 4)) * 90.0, float(rng.uniform(0.62, 0.74)), "forest", z)
            sc.add("SM_Crate", x0 + 1.0, y0 - 0.9, 20.0, z=z, group="farm", r=0.5)
            sc.add("SM_Barrel", x0 + 2.2, y0 - 0.8, 0.0, z=z, group="farm", r=0.5)

        # ---- the windmill (its sails turn: tag Spin)
        for (x, y, z, yaw) in P["mills"]:
            it = sc.add("SM_Windmill", x, y, yaw, z=z, group="buildings", r=4.6)
            it["plain"] = True
            hub = meta("SM_Windmill").get("hub", [0.0, -2.9375, 7.5])
            hx, hy = rot(hub[0], hub[1], yaw)
            sc.add("SM_Windmill_Sails", x + hx, y + hy, yaw, z=z + hub[2], group="buildings", tags=["Spin"])

        # ---- the fenced plots: wheat, greens, sheep
        for (x0, y0, x1, y1, z, what, gs) in P["plots"]:
            cx, cy = (x0 + x1) / 2.0, (y0 + y1) / 2.0
            gap = (gs, cx - 1.0, cx + 1.0) if gs in "sn" else (gs, cy - 1.0, cy + 1.0)
            sc.fence((x0, y0, x1, y1), z, gap)
            if what == "wheat":
                crops(x0 + 0.7, y0 + 0.7, x1 - 0.7, y1 - 0.7, z)
            elif what == "greens":
                crops(x0 + 0.8, y0 + 0.8, x1 - 0.8, y1 - 0.8, z, mesh=["SM_Bush_C", "SM_Flowers_B", "SM_Bush_C", "SM_Flowers_D", "SM_GrassTuft_C"],
                      step=0.9, scale=(0.55, 0.7), jitter=0.03)
            else:
                for k in range(4):
                    sc.add("SM_Sheep", cx + rng.uniform(-2.8, 2.8), cy + rng.uniform(-1.8, 1.8), float(rng.uniform(0, 360)), z=z, group="farm", r=0.6)
                sc.add("SM_Trough", x0 + 1.0, y1 - 0.9, 0.0, z=z, group="farm", r=0.8)
                sc.add("SM_HayStack", x0 + 1.2, y0 + 1.1, 15.0, z=z, group="farm", r=0.9)
                sc.add("SM_HayBale", x0 + 2.8, y0 + 0.9, 80.0, z=z, group="farm", r=0.6)

        # ---- clutter set by hand
        for (mesh, x, y, yaw) in P["clutter"]:
            if mesh == "SM_Port_Rowboat":
                i, j = cell(x, y)
                sc.add(mesh, x, y, yaw, z=(SEA + 0.02) if not G["land"][i, j] else None, dz=0.0 if not G["land"][i, j] else 0.25, group="village", r=1.6)
            else:
                sc.add(mesh, x, y, yaw, r=1.9 if mesh in ("SM_HayCart", "SM_Well") else 0.9)
        for k in P["build"]:
            if BUILD[k][0] == "SM_MineCliff" and k.startswith("vein"):
                yaw = BUILD[k][4]
                for (m, o, al, dy_) in (("SM_MineCart", 1.0, 3.0, yaw), ("SM_Barrel", 0.6, -3.0, 0), ("SM_Crate", 1.2, -4.0, 30)):
                    x, y = front(k, o, al)
                    sc.add(m, x, y, dy_, r=0.9)

        # ---- lantern posts along the cobbled ways, alternating sides (the old town's: one every 18 m); tall ones round
        # the plaza and down the harbour's road
        for pts, wd, surf in P["paths"]:
            if surf == PLANK or (surf == DIRT and wd < 1.15):
                continue
            run, side = 4.0, 1
            gap = 18.0 if surf == COBBLE else 30.0
            for a, b in zip(pts[:-1], pts[1:]):
                Ln = math.hypot(b[0] - a[0], b[1] - a[1])
                ux, uy = (b[0] - a[0]) / max(Ln, 1e-6), (b[1] - a[1]) / max(Ln, 1e-6)
                d = 0.0
                while d < Ln:
                    if run >= gap:
                        x, y = a[0] + ux * d - uy * side * (wd + 1.0), a[1] + uy * d + ux * side * (wd + 1.0)
                        i, j = cell(x, y)
                        if free(x, y, 0.45, 0.25) and not G["slope"][i, j]:
                            sc.add("SM_LanternPost", x, y, r=1.0)
                            run, side = 0.0, -side
                    d += 0.5
                    run += 0.5
        px, py = P["plaza"]
        for (ox, oy) in ((-4.6, 2.6), (4.4, -3.0), (3.2, 4.0), (-3.4, -4.4)):
            x, y = px + ox * P["plaza_r"] / 4.2, py + oy * P["plaza_r"] / 4.2
            if free(x, y, 0.4, 0.2, allow_pad=True):
                sc.add("SM_LanternPost_Tall", x, y, yaw=math.degrees(math.atan2(py - y, px - x)) + 90.0, r=1.0)
        side = 1
        for (name, a, b, hw, _sf, _k) in P["ramps"]:
            Ln = math.hypot(b[0] - a[0], b[1] - a[1])
            ux, uy = (b[0] - a[0]) / Ln, (b[1] - a[1]) / Ln
            face = math.degrees(math.atan2(uy, ux))
            d = 3.0 if name.endswith("a") else 9.0
            while d < Ln - 2.0:
                x, y = a[0] + ux * d - uy * side * (hw - 0.5), a[1] + uy * d + ux * side * (hw - 0.5)
                sc.add("SM_LanternPost_Tall", x, y, yaw=face + (0.0 if side > 0 else 180.0), r=0.8)
                side = -side
                d += 11.0

        # ---- lily pads on the ponds
        spots = [(lx_, ly_, lr, zs) for (lx_, ly_, lr, zs) in P["lily"]] + [(p_[0], p_[1], p_[2], r_["z"]) for r_ in P["reaches"] if r_["kind"] == "brook" for p_ in r_["ponds"]]
        for (lx_, ly_, lr, zs) in spots:
            got = 0
            for _ in range(500):
                if got >= 13:
                    break
                a, rr = rng.uniform(0, 2 * math.pi), lr * math.sqrt(rng.uniform(0.0, 0.9))
                x, y = lx_ + rr * math.cos(a), ly_ + rr * math.sin(a)
                i, j = cell(x, y)
                if all(G["pond"][i + di, j + dj] and abs(float(G["water_top"][i + di, j + dj]) - zs) < 0.01 for (di, dj) in ((0, 0), (3, 0), (-3, 0), (0, 3), (0, -3))):
                    sc.add("SM_LilyPad_A" if got % 3 else "SM_LilyPad_B", x, y, float(rng.uniform(0, 360)), float(rng.uniform(0.9, 1.4)), z=zs + 0.02, group="plants")
                    got += 1

    # ---- the middle isle's old shrine: an arch and standing stones in a ring, fallen ones in the grass
    for k in range(8):
        a = math.radians(90.0 + 45.0 * k)
        x, y = SHRINE[0] + 6.5 * math.cos(a), SHRINE[1] + 6.5 * math.sin(a)
        face = math.degrees(a) - 90.0
        if k == 0:
            sc.add("SM_Ruin_Arch", x, y, face, z=ISLE_Z, group="ruins", r=2.6)
        elif k != 4:
            sc.add("SM_Ruin_Pillar_A" if k % 2 == 0 else "SM_Ruin_Pillar_B", x, y, face, z=ISLE_Z, group="ruins", r=1.2)
    for (mesh, dx, dy, yaw) in (("SM_Ruin_Block", -2.6, 1.6, 25.0), ("SM_Ruin_Pillar_C", 10.5, -3.5, 200.0), ("SM_Ruin_Block", 9.5, 5.0, 70.0)):
        sc.add(mesh, SHRINE[0] + dx, SHRINE[1] + dy, yaw, z=ISLE_Z, group="ruins", r=1.4)
    for k in ("mine_mid", "mine_north", "mine_south"):
        yaw = BUILD[k][4]
        for (m, o, al, dy_) in (("SM_MineCart", 1.0, 3.0, yaw), ("SM_Barrel", 0.6, -3.0, 0), ("SM_Crate", 1.2, -4.0, 30)):
            x, y = front(k, o, al)
            sc.add(m, x, y, dy_, r=0.9)

    # ---- trees. On the home islands: the ones set by hand, then the wood wherever the plan has it (the old town's
    # share of each kind: a few giants, A and B, many C and D), big ones kept off the shore's slope; on each isle its
    # groves and a ring along the shore; a tree or two on the bigger islets
    count = dict(A=0, B=0, C=0, D=0)
    placed_trees = Solids()

    def greens_hit(x, y, pad):
        return any(g[0] - pad < x < g[2] + pad and g[1] - pad < y < g[3] + pad for P_ in HOMES for g in P_["greens"])

    def plant(kind, x, y, path_gap=2.4, group="forest", gapk=1.0, scale=None, hand=False):
        rad = TREE_R[kind]
        scale = float(rng.uniform(0.85, 1.1)) if scale is None else scale
        i, j = cell(x, y)
        if G["slope"][i, j] and kind in "AB" and not hand:
            return False
        if greens_hit(x, y, TREE_CLEAR[kind] + 1.0):
            return False
        if hand:
            if not G["land"][i, j] or G["pond"][i, j] or G["quay"][i, j] or G["rfloor"][i, j] or G["road_d"][i, j] < 0.9 + rad or on_pad(x, y, 0.2 + rad) or sc.solid.hits(x, y, rad):
                return False
        elif not free(x, y, rad + 0.6, path_gap, tol=0.5 if G["slope"][i, j] else 0.0) or tree_blocked(x, y, kind, scale):
            return False
        if any(math.hypot(x - cx_, y - cy_) < r0 + 5.0 for (cx_, cy_, r0) in COVES):      # (the strand stays open: troops land there)
            return False
        k = 2
        ci, cj = int(x // 8.0), int(y // 8.0)
        for ii in range(ci - k, ci + k + 1):
            for jj in range(cj - k, cj + k + 1):
                for (a, b, q) in placed_trees.cells.get((ii, jj), ()):
                    if math.hypot(x - a, y - b) < (TREE_GAP[kind] + q) / 2.0 * gapk:
                        return False
        sc.tree(kind, x, y, float(rng.integers(0, 4)) * 90.0, scale, group)
        placed_trees.append((x, y, TREE_GAP[kind]))
        count[kind] += 1
        return True

    for li, P in enumerate(HOMES):
        f = P["f"]
        o = f(0.0, 0.0)
        for (kind, x, y) in P["hand"]:
            if not plant(kind, x, y, 1.2, "frame", 0.55, float(rng.uniform(0.9, 1.05)), hand=True):
                print("havensound: the %s tree set at (%.0f, %.0f) of the %s island has no room" % (kind, x - o[0], y - o[1], P["name"]))
        coast = P["coast"]
        x0, x1 = min(p[0] for p in coast), max(p[0] for p in coast)
        y0, y1 = min(p[1] for p in coast), max(p[1] for p in coast)
        for kind in "ABCD":
            got, tries = 0, 0
            while got < P["trees"][kind] and tries < 40000:
                tries += 1
                x, y = rng.uniform(x0, x1), rng.uniform(y0, y1)
                if not P["wood"](x - o[0], y - o[1], kind):
                    continue
                if any(math.hypot(x - ax, y - ay) < 7.5 for (ax, ay) in P["aprons"]) or any(math.hypot(x - GATE[k][0], y - GATE[k][1]) < 7.5 for k in P["build"]):
                    continue
                if plant(kind, x, y):
                    got += 1
            if got < P["trees"][kind]:
                print("havensound: %s island: only %d of %d %s trees found room" % (P["name"], got, P["trees"][kind], kind))
    for (gx, gy, gr, n, kinds) in GROVES:
        got, tries = 0, 0
        while got < n and tries < 4000:
            tries += 1
            a, rr = rng.uniform(0, 2 * math.pi), gr * math.sqrt(rng.uniform(0.0, 1.0))
            if plant(kinds[got % len(kinds)], gx + rr * math.cos(a), gy + rr * math.sin(a), 2.2, gapk=0.9):
                got += 1
    dl = G["dl"]
    for li, (kind, name, coast, seed) in enumerate(LANDS):                 # the isles' rims
        if kind == "home":
            continue
        x0, x1 = min(p[0] for p in coast), max(p[0] for p in coast)
        y0, y1 = min(p[1] for p in coast), max(p[1] for p in coast)
        got, tries = 0, 0
        while got < 9 and tries < 30000:
            tries += 1
            x, y = rng.uniform(x0, x1), rng.uniform(y0, y1)
            i, j = cell(x, y)
            if not (8.0 < dl[i, j] < 16.0) or noise2(np.array(x), np.array(y), 30.0, 811 + seed) < 0.42:
                continue
            if plant(str(rng.choice(["D", "D", "D", "C"])), x, y, 2.2):
                got += 1
    for (ix, iy, r) in ISLETS:
        if r < 6.0:
            continue
        got = 0
        for _ in range(60):
            x, y = ix + rng.uniform(-r, r) * 0.6, iy + rng.uniform(-r, r) * 0.6
            i, j = cell(x, y)
            if s[i, j] == GRASS and level(x, y, 3) and not sc.solid.hits(x, y, 1.6, 0.5):
                sc.tree("D" if got else "C", x, y, float(rng.integers(0, 4)) * 90.0, float(rng.uniform(0.8, 1.0)), "wild", float(G["h"][i, j]))
                count["D" if got else "C"] += 1
                got += 1
                if got >= (3 if r > 8.0 else 2):
                    break

    # ---- undergrowth and rocks, land by land, as thick as the old town's (46 rocks, 200 bushes, 850 flowers and
    # 1400 tufts of grass on its 11,700 m2)
    def scatter(sl, n, meshes, r, group, gap, scale=(0.9, 1.15), where=None, solid=False):
        X, Y = G["X"], G["Y"]
        xa, xb = float(X[sl[0].start, 0]), float(X[sl[0].stop - 1, 0])
        ya, yb = float(Y[0, sl[1].start]), float(Y[0, sl[1].stop - 1])
        placed, t = Solids(), 0
        got = 0
        while got < n and t < n * 60:
            t += 1
            x, y = rng.uniform(xa, xb), rng.uniform(ya, yb)
            if where and not where(x, y):
                continue
            i, j = cell(x, y)
            if not free(x, y, r, 0.3, tol=0.0 if solid else 0.25) or placed.hits(x, y, gap / 2.0, 0.0):
                continue
            if (solid or r > 0.5) and G["green"][i, j]:
                continue
            placed.append((x, y, gap / 2.0))
            got += 1
            yaw = float(rng.uniform(0, 360)) if group != "rocks" else float(rng.integers(0, 4)) * 90.0
            sc.add(str(rng.choice(meshes)), x, y, yaw, float(rng.uniform(*scale)), z=float(G["h"][i, j]) if not np.isfinite(G["sheet"][i, j]) else None,
                   group=group, r=r if solid else None)

    for li, (kind, name, coast, seed) in enumerate(LANDS):
        sl = G["boxes"][li]
        k = float(G["land"][sl].sum()) * CELL * CELL / 11700.0
        scatter(sl, int(46 * k * 0.8), ["SM_Rock_A", "SM_Rock_B", "SM_Rock_B", "SM_Rock_C", "SM_Rock_C", "SM_Rock_D", "SM_Rock_E"], 1.5, "rocks", 5.0, scale=(0.7, 1.0), solid=True)
        scatter(sl, int(200 * k), ["SM_Bush_A", "SM_Bush_A", "SM_Bush_B", "SM_Bush_B", "SM_Bush_C"], 0.8, "plants", 2.2, scale=(0.8, 1.25))
        scatter(sl, int(850 * k), ["SM_Flowers_A", "SM_Flowers_B", "SM_Flowers_C", "SM_Flowers_D"], 0.3, "plants", 1.0)
        scatter(sl, int(1400 * k), ["SM_GrassTuft_A", "SM_GrassTuft_B", "SM_GrassTuft_C", "SM_GrassTuft_C"], 0.3, "plants", 0.6, scale=(0.9, 1.5))
    # rocks at the cliffs' feet (nobody walks there)
    for li, P in enumerate(HOMES):
        sl = G["boxes"][li]
        X, Y = G["X"], G["Y"]
        xa, xb = float(X[sl[0].start, 0]), float(X[sl[0].stop - 1, 0])
        ya, yb = float(Y[0, sl[1].start]), float(Y[0, sl[1].stop - 1])
        k = 0
        for _ in range(6000):
            if k >= 30:
                break
            x, y = rng.uniform(xa, xb), rng.uniform(ya, yb)
            i, j = cell(x, y)
            if G["rocks"][i, j] and G["h"][i, j] > SEA - 0.3 and not sc.solid.hits(x, y, 2.5, 0.5):
                sc.add(str(rng.choice(["SM_Rock_A", "SM_Rock_B", "SM_Rock_D", "SM_Rock_E"])), x, y, float(rng.integers(0, 4)) * 90.0,
                       float(rng.uniform(0.8, 1.2)), z=float(G["h"][i, j]), group="rocks", r=1.5)
                k += 1
    sc.tree_counts = dict(count)
    return sc


# ---------------------------------------------------------------------------------------------------- the routes

def walk_map(G):
    """The ground on 50 cm cells, as the game's path grid sees it (without trees): where a unit can stand, and its
    height there."""
    X, Y = G["X"][0::2, 0::2] + CELL / 2, G["Y"][0::2, 0::2] + CELL / 2
    blocked = np.zeros(X.shape, bool)
    for k in BUILD:
        f = footprint(k, 0.25)
        b = box(f[0], f[1], f[2], f[3])
        blocked[b[0].start // 2:b[0].stop // 2, b[1].start // 2:b[1].stop // 2] = True
    hh = np.maximum(np.maximum(G["top"][0::2, 0::2], G["top"][1::2, 0::2]), np.maximum(G["top"][0::2, 1::2], G["top"][1::2, 1::2]))
    lo = np.minimum(np.minimum(G["top"][0::2, 0::2], G["top"][1::2, 0::2]), np.minimum(G["top"][0::2, 1::2], G["top"][1::2, 1::2]))
    dk = G["deck"][0::2, 0::2] | G["deck"][1::2, 1::2]                        # the piers' planks
    hh = np.where(dk, DOCK_Z, hh)
    for P in HOMES:                                                          # the wooden bridges' decks
        for (bx, by, byaw, bz) in P["bridges"]:
            m = softground.bridge_rect(X, Y, bx, by, byaw, 3.6, 1.6)
            hh = np.where(m, bz, hh)
            lo = np.where(m, bz, lo)
            dk = dk | m
    wet = ((hh < SEA) | G["pond"][0::2, 0::2] | G["pond"][1::2, 1::2]) & ~dk
    return ~blocked & ~wet & ((hh - lo <= 0.5) | dk), hh, X, Y


def check(G, verbose=False):
    """Walking distances (metres, shortest routes over the ground) from each castle's door to its buildings, mines,
    quay, pier head and cove; and the proof that the lands are apart. None without scipy."""
    try:
        from scipy.sparse import coo_matrix
        from scipy.sparse.csgraph import dijkstra
    except Exception:
        return None
    ok, hh, X, Y = walk_map(G)
    n = ok.shape[0]
    idx = np.arange(n * n).reshape(n, n)
    rows, cols, wts = [], [], []

    def link(di, dj, wt, extra=None):
        a = (slice(max(0, -di), n - max(0, di)), slice(max(0, -dj), n - max(0, dj)))
        b = (slice(max(0, di), n - max(0, -di)), slice(max(0, dj), n - max(0, -dj)))
        m = ok[a] & ok[b] & (np.abs(hh[a] - hh[b]) <= 0.5)
        if extra is not None:
            m &= extra[a]
        rows.append(idx[a][m]); cols.append(idx[b][m]); wts.append(np.full(int(m.sum()), wt))
        return m

    step = {}
    for (di, dj) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
        m = np.zeros((n, n), bool)
        a = (slice(max(0, -di), n - max(0, di)), slice(max(0, -dj), n - max(0, dj)))
        m[a] = link(di, dj, 0.5)
        step[(di, dj)] = m
    for (di, dj) in ((1, 1), (1, -1), (-1, 1), (-1, -1)):
        link(di, dj, 0.5 * math.sqrt(2.0), step[(di, 0)] & step[(0, dj)])
    graph = coo_matrix((np.concatenate(wts), (np.concatenate(rows), np.concatenate(cols))), shape=(n * n, n * n)).tocsr()

    def node(p):
        i, j = int((p[0] + HALF) / 0.5), int((p[1] + HALF) / 0.5)
        best, bd = None, 1e9
        for a in range(max(0, i - 6), min(n, i + 7)):
            for b in range(max(0, j - 6), min(n, j + 7)):
                if ok[a, b]:
                    d = (a - i) ** 2 + (b - j) ** 2
                    if d < bd:
                        best, bd = idx[a, b], d
        return best

    pts = dict(G_)
    for pt in PORTS:
        t = str(pt["team"])
        pts["quay" + t] = pt["middle"]
        pts["pier" + t] = pt["at"](10.0, 14.0 + 11.0)
    pts.update(cove0=COVES[0][:2], cove1=COVES[1][:2], isle_mid=ZONES["IsleMid"], isle_north=ZONES["IsleNorth"], isle_south=ZONES["IsleSouth"])
    pts.update(landing0=((HOMES[0]["landings"][0][0] + HOMES[0]["landings"][0][2]) / 2, (HOMES[0]["landings"][0][1] + HOMES[0]["landings"][0][3]) / 2))
    for i, P in enumerate(HOMES):
        for j, (bx, by, byaw, bz) in enumerate(P["bridges"]):
            pts["bridge%d" % i] = (bx, by)
        for j, c in enumerate(P["cottages"][:4]):
            pts["cottage%d%s" % (i, "abcd"[j])] = _front(c[0], c[1], c[2], c[4], 1.2)
    nodes = {k: node(v) for k, v in pts.items()}
    src = [nodes["castle0"], nodes["castle1"], nodes["isle_mid"], nodes["isle_north"], nodes["isle_south"]]
    D = dijkstra(graph, directed=False, indices=src)

    def d(t, k):
        if nodes[k] is None:
            return None
        v = float(D[t, nodes[k]])
        return None if not math.isfinite(v) else round(v, 1)

    rep = dict(player={k: d(0, k) for k in list(HOMES[0]["build"]) + ["quay0", "pier0", "cove0", "landing0", "bridge0", "cottage0a", "cottage0b", "cottage0c", "cottage0d", "isle_mid", "castle1"]},
               enemy={k: d(1, k) for k in list(HOMES[1]["build"]) + ["quay1", "pier1", "cove1", "bridge1", "cottage1a", "cottage1b", "cottage1c", "cottage1d", "isle_mid", "castle0"]},
               isles=dict(mid=d(2, "mine_mid"), north=d(3, "mine_north"), south=d(4, "mine_south")),
               note="metres walked by the shortest route over the ground (50 cm cells, steps of at most 50 cm, no building; trees not "
                    "counted). player / enemy: from the castle's door; isles: from the strand to the mine. None: no way (the sea)")
    rep["ground_m2"] = {name: int((ok & np.isfinite(D[t].reshape(n, n))).sum() * 0.25) for t, name in enumerate(("west", "east", "mid", "north", "south"))}
    if verbose:
        for k in ("player", "enemy", "isles", "ground_m2"):
            print("%-10s %s" % (k, rep[k]))
    return rep


# ---------------------------------------------------------------------------------------------------- output

def ue(p):
    """Layout metres (+Y north) -> Unreal centimetres (+Y south)."""
    return [round(p[0] * 100.0, 1), round(-p[1] * 100.0, 1), round(p[2] * 100.0, 1)]


def teams(G):
    h = G["top"]

    def entry(key):
        mesh, x, y, z, yaw, team = BUILD[key]
        f = footprint(key)
        en = dict(key=key, kind=KIND[mesh], mesh=mesh, team=team, pos=[x, y, z], yaw=yaw, footprint=[round(v, 3) for v in f[:4]],
                  pos_ue=ue((x, y, z)), yaw_ue=-yaw)
        gx, gy = GATE[key]
        en["gate"] = [gx, gy, round(ground(h, gx, gy), 3)]
        en["gate_ue"] = ue(en["gate"])
        return en

    def point(p):
        q = [p[0], p[1], round(ground(h, p[0], p[1]), 3)]
        return dict(pos=q, pos_ue=ue(q))

    out = {}
    for team, plaza, start, rally, port in ((0, PLAZA0, SPAWN, RALLY0, PORTS[0]), (1, PLAZA1, START1, RALLY1, PORTS[1])):
        b = [entry(k) for k in BUILD if BUILD[k][5] == team]
        out[str(team)] = dict(name="player" if team == 0 else "enemy", castle=next(en for en in b if en["kind"] == "Castle"),
                              buildings=b, start=dict(point(start), yaw=start[2], yaw_ue=-start[2]), rally=point(rally), plaza=point(plaza),
                              harbour=point(port["middle"]))
    out["neutral"] = dict(buildings=[entry(k) for k in BUILD if BUILD[k][5] == "Neutral"])
    out["axes"] = "pos: metres, +X east, +Y north, +Z up, yaw counter-clockwise from above (fronts face -Y at yaw 0). " \
                  "pos_ue / yaw_ue: Unreal centimetres (x, -y, z) and degrees (-yaw)."
    out["tags"] = "every building actor: Selectable, Name:<kind>, Team:0|1|Neutral. Markers (TargetPoint actors): TeamStart:0, TeamStart:1, " \
                  "Rally:0, Rally:1, HarbourW, HarbourE, CoveW, CoveE, IsleMid, IsleNorth, IsleSouth, and Landmass on each of the five lands."
    return out


def buildable_areas():
    out = [dict(name="west", team=0, z=PLAT, polygon=[list(p) for p in COAST0], kind="top"),
           dict(name="east", team=1, z=PLAT, polygon=[list(p) for p in COAST1], kind="top")]
    out += [dict(name=n, team="Neutral", z=ISLE_Z, centre=[x, y], radii=[rx, ry], kind="build") for (n, x, y, rx, ry) in PADS]
    return out


def _sky():
    """Clouds (x, y, z, half sizes) and flocks of birds (x, y, z, the loop's radius): a few puffs over the sound, banks
    beyond the edges, flocks over the two harbours, the villages and the middle isle."""
    clouds = []
    for k, (x, y, z) in enumerate(((-150.0, 120.0, 78.0), (130.0, -110.0, 84.0), (-40.0, -210.0, 74.0), (60.0, 210.0, 80.0), (-330.0, 110.0, 86.0), (340.0, -90.0, 82.0))):
        clouds.append((x, y, z, 10.0 + 3.0 * (k % 3), 7.0 + 2.0 * (k % 2), 4.5))
    for k in range(12):                                                     # banks beyond the edges
        a = 2 * math.pi * (k + 0.5) / 12
        r = 620.0 + 40.0 * (k % 5) / 4.0
        clouds.append((round(r * math.cos(a), 1), round(r * math.sin(a), 1), 60.0 + 7.0 * (k % 5), 28.0, 19.0, 8.0))
    flocks = [(0.0, 0.0, 44.0, 60.0), PLAZA0 + (58.0, 70.0), PLAZA1 + (58.0, 70.0), PORTS[0]["middle"] + (36.0, 46.0), PORTS[1]["middle"] + (36.0, 46.0),
              (-70.0, 290.0, 40.0, 44.0), (70.0, -290.0, 40.0, 44.0)]
    return dict(clouds=clouds, flocks=flocks, birds_per_flock=6)


def village_cam(P):
    """The old town's postcard camera (town_cam.py: from the south-west, 38 degrees up, a long lens) on a home island."""
    import town_cam as TC
    a, el = math.radians(TC.AZ), math.radians(TC.EL)
    t, d = P["cam"]["target"], P["cam"]["dist"]
    return dict(pos=[t[0] + math.sin(a) * math.cos(el) * d, t[1] - math.cos(a) * math.cos(el) * d, math.sin(el) * d], target=[t[0], t[1], 0.0], hfov=TC.HFOV)


def build(write=True, verbose=False):
    G = heights()
    s = G["s"]
    sc = things(G, s)
    tm = teams(G)
    h = G["top"]
    markers = []
    for t in ("0", "1"):
        markers.append(dict(tag="TeamStart:" + t, pos=tm[t]["start"]["pos"], yaw=tm[t]["start"]["yaw"]))
        markers.append(dict(tag="Rally:" + t, pos=tm[t]["rally"]["pos"], yaw=tm[t]["start"]["yaw"]))
    for tag, (zx, zy) in ZONES.items():
        markers.append(dict(tag=tag, pos=[zx, zy, round(max(ground(h, zx, zy), SEA), 3)], yaw=0.0))
    for (zx, zy) in LANDMASS:
        markers.append(dict(tag="Landmass", pos=[zx, zy, round(ground(h, zx, zy), 3)], yaw=0.0))
    rep = check(G, verbose) if (verbose or "--check" in sys.argv) else None
    counts = {}
    for it in sc.items:
        counts[it["mesh"]] = counts.get(it["mesh"], 0) + 1
    land_m2 = float(G["land"].sum()) * CELL * CELL
    layout = dict(
        name=TITLE, map=LEVEL,
        camera=dict(pos=list(C.POS), target=list(C.TARGET), hfov=C.HFOV, az=C.AZ, el=C.EL, width=C.W, height=C.H),
        terrain=dict(cell=CELL, half=HALF, zmin=ZMIN, top=TOP, sea=SEA, seabed=SEABED, water=WAT, surfaces=SURF,
                     land_m2=round(land_m2), open_m2=round(float(G["open"].sum()) * CELL * CELL), island_z=ISLE_Z, plateau_z=PLAT),
        spawn=dict(pos=[PLAYER_START[0], PLAYER_START[1], ground(h, PLAYER_START[0], PLAYER_START[1])], yaw=PLAYER_START[2]),
        places=dict(plaza=PLAZA0, plaza1=PLAZA1, glade=SHRINE, shrine=SHRINE, island=(0.0, 0.0), west=C0, east=C1,
                    ports=[dict(team=pt["team"], quay=pt["quay"], dock=pt["dock"][0], yaw=pt["dock"][1], ship=pt["ship"]) for pt in PORTS],
                    ramps={r[0]: dict(foot=r[2] if r[1][2] > r[2][2] else r[1], head=r[1] if r[1][2] > r[2][2] else r[2], half_width=r[3]) for r in RAMPS},
                    coves=COVES, isles=[dict(name=n, middle=c) for (n, c, _p) in ISLES], islets=ISLETS,
                    village_cams=[village_cam(P) for P in HOMES],
                    **{k: (v[1], v[2]) for k, v in BUILD.items()}),
        gates=GATE,
        teams=tm,
        markers=markers,
        balance=rep,
        buildable=buildable_areas(),
        sky=_sky(),
        trees=dict(count=sc.tree_counts, clear=TREE_CLEAR, margin=BUILD_MARGIN,
                   faces=int(sum(sc.tree_counts[k] * (meta("SM_Tree2_%s_Trunk" % k).get("faces", 0) + meta("SM_Tree2_%s_Leaves" % k).get("faces", 0)) for k in "ABCD"))),
        instances=sc.items,
    )
    if write:
        os.makedirs(OUT, exist_ok=True)
        if rep is None and os.path.exists(os.path.join(OUT, NAME + ".json")):     # Blender has no scipy: keep the measured routes
            try:
                layout["balance"] = json.load(open(os.path.join(OUT, NAME + ".json"))).get("balance")
            except Exception:
                pass
        with open(os.path.join(OUT, NAME + ".json"), "w") as f:
            json.dump(layout, f)
        np.savez_compressed(os.path.join(OUT, NAME + "_terrain.npz"), h=G["top"].astype(np.float32), s=s, hazard=G["hazard"], wz=G["wz"], voxels=G["h"].astype(np.float32))
    faces = sum(meta(m).get("faces", 0) * n for m, n in counts.items())
    print("havensound: %d instances, %d kinds, %.2f M faces; trees %s; land %.0f m2, open ground %.0f m2; highest %.1f m; no sidecar: %s" % (
        len(sc.items), len(counts), faces / 1e6, sc.tree_counts, land_m2, layout["terrain"]["open_m2"], float(G["h"].max()), ", ".join(sorted(sc.missing)) or "none"))
    return layout, G, s


def unreachable(G):
    """The 50 cm cells a unit can stand on that it cannot walk to from either castle or an isle's strand."""
    from collections import deque
    ok, hh, X, Y = walk_map(G)
    n = ok.shape[0]
    seen = np.zeros(ok.shape, bool)
    for p in [GATE["castle0"], GATE["castle1"], ZONES["IsleMid"], ZONES["IsleNorth"], ZONES["IsleSouth"]]:
        i, j = int((p[0] + HALF) / 0.5), int((p[1] + HALF) / 0.5)
        best = None
        for a in range(i - 6, i + 7):
            for b in range(j - 6, j + 7):
                if ok[a, b] and (best is None or (a - i) ** 2 + (b - j) ** 2 < best[0]):
                    best = ((a - i) ** 2 + (b - j) ** 2, a, b)
        if best is None:
            continue
        dq = deque([(best[1], best[2])])
        seen[best[1], best[2]] = True
        while dq:
            a, b = dq.popleft()
            for (da, db) in ((1, 0), (-1, 0), (0, 1), (0, -1)):
                c, d = a + da, b + db
                if 0 <= c < n and 0 <= d < n and ok[c, d] and not seen[c, d] and abs(hh[c, d] - hh[a, b]) <= 0.5:
                    seen[c, d] = True
                    dq.append((c, d))
    return ok & ~seen


def camera_view(layout, G, s, P, path):
    """A home island through the old town's postcard camera (village_cam): the ground painted far to near, the
    buildings as boxes, the trees as crowns. To judge the plan before anything is built."""
    from PIL import Image, ImageDraw
    cam = village_cam(P)
    W_, H_ = 1672, 941
    pos, tgt = np.array(cam["pos"]), np.array(cam["target"])
    fwd = (tgt - pos) / np.linalg.norm(tgt - pos)
    right = np.cross(fwd, (0.0, 0.0, 1.0))
    right /= np.linalg.norm(right)
    up = np.cross(right, fwd)
    focal = W_ / 2.0 / math.tan(math.radians(cam["hfov"]) / 2.0)

    def proj(x, y, z):
        d = (x - pos[0], y - pos[1], z - pos[2])
        depth = d[0] * fwd[0] + d[1] * fwd[1] + d[2] * fwd[2]
        return (W_ / 2.0 + focal * (d[0] * right[0] + d[1] * right[1] + d[2] * right[2]) / depth, H_ / 2.0 - focal * (d[0] * up[0] + d[1] * up[1] + d[2] * up[2]) / depth)

    sl = poly_box(P["coast"], 30.0)
    X, Y, h = G["X"][sl].astype(np.float64), G["Y"][sl].astype(np.float64), G["h"][sl].astype(np.float64)
    ss = s[sl]
    cols = np.array([(104, 168, 54), (196, 170, 120), (150, 104, 62), (124, 124, 124), (150, 150, 150), (110, 140, 100), (200, 140, 70), (240, 244, 250)], np.uint8)
    rgb = cols[ss].astype(np.float32) * (0.88 + 0.12 * shash(X, Y, 1.0, 5))[:, :, None]
    wt = G["water_top"][sl]
    wat = np.isfinite(wt)
    rgb[wat] = (70, 140, 215)
    hh = np.where(wat, wt, h)
    sea = G["sea"][sl] | (hh < SEA)
    rgb[sea] = (44, 104, 176)
    hh = np.where(sea, SEA, hh)
    img = np.zeros((H_, W_, 3), np.uint8)
    img[:] = (44, 104, 176)
    depth = X * fwd[0] + Y * fwd[1]
    order = np.argsort(-depth, axis=None)
    xs, ys, zs = X.ravel()[order], Y.ravel()[order], hh.ravel()[order]
    cc = np.clip(rgb.reshape(-1, 3)[order], 0, 255)
    side = np.array((122, 96, 70), np.float32)
    for dz, shade, mix in ((-3.0, 0.42, 1.0), (-2.25, 0.46, 1.0), (-1.5, 0.52, 1.0), (-1.0, 0.6, 0.9), (-0.5, 0.7, 0.7), (-0.25, 0.8, 0.4), (0.0, 1.0, 0.0)):
        px_, py_ = proj(xs, ys, np.maximum(zs + dz, SEA - 0.5))
        px_, py_ = np.round(px_).astype(int), np.round(py_).astype(int)
        okm = (px_ >= 0) & (px_ < W_ - 2) & (py_ >= 0) & (py_ < H_ - 2) & ((zs > SEA) | (dz == 0.0))
        col = ((cc[okm] * (1 - mix) + side * mix) * shade).astype(np.uint8)
        for ox in (0, 1, 2):
            for oy in (0, 1, 2):
                img[py_[okm] + oy, px_[okm] + ox] = col
    im = Image.fromarray(img)
    dr = ImageDraw.Draw(im)
    items = sorted(layout["instances"], key=lambda it: -(it["pos"][0] * fwd[0] + it["pos"][1] * fwd[1]))
    x0, x1, y0, y1 = X.min(), X.max(), Y.min(), Y.max()
    for it in items:
        x, y, z = it["pos"]
        if not (x0 < x < x1 and y0 < y < y1):
            continue
        m = meta(it["mesh"])
        sc_ = it.get("scale", 1.0)
        if it["mesh"].endswith("_Trunk"):
            lm = meta(it["mesh"].replace("_Trunk", "_Leaves"))["bounds"]
            c = proj(x, y, z + (lm[0][2] + lm[1][2]) / 2 * sc_)
            r = (lm[1][0] - lm[0][0]) / 2 * sc_ * focal / 318.0 * 0.82
            f = proj(x, y, z)
            dr.line([f, c], fill=(90, 60, 30), width=3)
            g = {"A": (40, 104, 34), "B": (46, 112, 38), "C": (56, 124, 42), "D": (70, 138, 48)}[it["mesh"].split("_")[2]]
            dr.ellipse([c[0] - r, c[1] - r * 0.8, c[0] + r, c[1] + r * 0.8], fill=g, outline=(24, 70, 24))
            continue
        if not m or it["mesh"].endswith("_Leaves") or it.get("group") in ("plants", "rocks") or it["mesh"].startswith(("SM_Fence", "SM_Wheat")):
            if it["mesh"].startswith("SM_Wheat"):
                c = proj(x, y, z + 0.8)
                dr.rectangle([c[0] - 2, c[1] - 2, c[0] + 2, c[1] + 2], fill=(226, 190, 70))
            elif it["mesh"].startswith("SM_Fence"):
                c = proj(x, y, z + 0.8)
                dr.rectangle([c[0] - 1, c[1] - 2, c[0] + 1, c[1] + 2], fill=(96, 60, 30))
            continue
        (bx0, by0, bz0), (bx1, by1, bz1) = m["bounds"]
        if (bx1 - bx0) < 1.2 and bz1 < 1.5:
            continue
        cs = [rot(a, b, it["yaw"]) for a, b in ((bx0, by0), (bx1, by0), (bx1, by1), (bx0, by1))]
        lo = [proj(x + a * sc_, y + b * sc_, z) for a, b in cs]
        hi = [proj(x + a * sc_, y + b * sc_, z + bz1 * sc_ * 0.72) for a, b in cs]
        big = (bx1 - bx0) > 4
        roof = (58, 110, 50) if big else (150, 110, 70)
        wall = (150, 120, 96) if big else (120, 90, 60)
        for k in range(4):
            dr.polygon([lo[k], lo[(k + 1) % 4], hi[(k + 1) % 4], hi[k]], fill=wall, outline=(40, 30, 20))
        dr.polygon(hi, fill=roof, outline=(30, 40, 20))
        dr.line([lo[0], lo[1]], fill=(255, 60, 60), width=2)               # the front
    im.save(path)


def debug(layout, G, s, path=None, K=2):
    """The plan from above (north up), 2 px per metre: surfaces, heights, buildings, trees, things; and each home
    island closer (4 px per metre)."""
    from PIL import Image, ImageDraw
    cols = np.array([(96, 150, 50), (190, 160, 110), (140, 100, 60), (120, 120, 120), (150, 150, 150), (110, 140, 100), (200, 140, 70), (240, 244, 250)], np.uint8)
    REACH = unreachable(G)

    def draw(K, crop=None):
        if crop:
            sl = box(*crop[:4])
        else:
            sl = (slice(0, N), slice(0, N))
        sl = (slice(sl[0].start, sl[0].stop, K), slice(sl[1].start, sl[1].stop, K))
        h = G["h"][sl]
        ss = s[sl]
        shade = 1.0 + 0.09 * np.clip(h, -4, 10)
        edge_ = (np.abs(h - np.roll(h, 1, 0)) >= 0.45) | (np.abs(h - np.roll(h, 1, 1)) >= 0.45)
        rgb = cols[ss].astype(np.float32) * shade[:, :, None]
        rgb[edge_ & (ss != 3)] *= 0.55
        if REACH is not None:
            rr = np.repeat(np.repeat(REACH, 2, 0), 2, 1)[sl]
            rgb[rr] = rgb[rr] * 0.5 + np.array((255, 40, 40)) * 0.5
        rgb[G["sea"][sl]] = (40, 90, 160)
        rgb[G["pond"][sl]] = (90, 160, 230)
        shm = np.isfinite(G["sheet"][sl])
        rgb[shm & ~np.roll(shm, 1, 0)] = (255, 255, 0)
        img = np.clip(rgb, 0, 255).astype(np.uint8).transpose(1, 0, 2)[::-1]
        S = CELL * K
        xa = -HALF + sl[0].start * CELL
        yb = -HALF + sl[1].start * CELL + img.shape[0] * S
        im = Image.fromarray(img)
        dr = ImageDraw.Draw(im)

        def px(x, y):
            return ((x - xa) / S, (yb - y) / S)

        for it in layout["instances"]:
            x, y, _z = it["pos"]
            c = px(x, y)
            if not (-20 < c[0] < im.width + 20 and -20 < c[1] < im.height + 20):
                continue
            if it["mesh"].endswith("_Leaves"):
                kind = it["mesh"].split("_")[-2]
                r = {"A": 6.5, "B": 6.5, "C": 4.2, "D": 2.4}.get(kind, 2) * it.get("scale", 1.0) / S
                g = {"A": (22, 78, 30), "B": (26, 84, 34), "C": (34, 98, 38), "D": (44, 112, 44)}[kind]
                dr.ellipse([c[0] - r, c[1] - r, c[0] + r, c[1] + r], outline=g, width=2)
                dr.ellipse([c[0] - 2, c[1] - 2, c[0] + 2, c[1] + 2], fill=(90, 60, 30))
            elif it["mesh"].startswith("SM_Wheat"):
                dr.point(c, fill=(230, 200, 60))
            elif it["mesh"].startswith("SM_Fence"):
                dr.rectangle([c[0] - 1, c[1] - 1, c[0], c[1]], fill=(70, 40, 20))
            elif it["mesh"].startswith("SM_Lantern"):
                dr.ellipse([c[0] - 2, c[1] - 2, c[0] + 2, c[1] + 2], fill=(255, 220, 60))
            elif not it["mesh"].startswith(("SM_Tree", "SM_Grass", "SM_Flowers", "SM_Bush", "SM_Rock", "SM_Lily")):
                dr.rectangle([c[0] - 1, c[1] - 1, c[0] + 1, c[1] + 1], fill=(250, 240, 120))
        for k, v in BUILD.items():
            f = footprint(k)
            a, b = px(f[0], f[3]), px(f[2], f[1])
            dr.rectangle([a[0], a[1], b[0], b[1]], outline=(80, 160, 255) if v[5] == 0 else ((255, 80, 80) if v[5] == 1 else (255, 255, 255)), width=2)
            g = px(*GATE[k])
            dr.ellipse([g[0] - 3, g[1] - 3, g[0] + 3, g[1] + 3], fill=(255, 0, 255))
            dr.text((a[0] + 3, a[1] + 3), k, fill=(255, 255, 255))
        for f in _COT_:
            a, b = px(f[0], f[3]), px(f[2], f[1])
            dr.rectangle([a[0], a[1], b[0], b[1]], outline=(255, 200, 120), width=2)
        for pt in PORTS:
            sx, sy, syaw = pt["ship"]
            c = px(sx, sy)
            hx, hy = (12.3, 4.7) if abs(math.cos(math.radians(syaw))) > 0.5 else (4.7, 12.3)
            dr.rectangle([c[0] - hx / S, c[1] - hy / S, c[0] + hx / S, c[1] + hy / S], outline=(255, 255, 255), width=2)
            for (mesh, x, y, z, yaw) in pt["things"]:
                f = _foot(mesh, x, y, yaw)
                a, b = px(f[0], f[3]), px(f[2], f[1])
                dr.rectangle([a[0], a[1], b[0], b[1]], outline=(200, 255, 200), width=1)
        if crop and K == 1:                                               # a 20 m grid in the island's own metres
            o = crop[4]
            for u in range(-140, 141, 20):
                a, b = px(o[0] + u, o[1] - 140), px(o[0] + u, o[1] + 140)
                dr.line([a, b], fill=(255, 255, 255, 60) if u else (255, 255, 0), width=1)
                dr.text((a[0] + 2, im.height - 12), str(u), fill=(255, 255, 255))
                a, b = px(o[0] - 140, o[1] + u), px(o[0] + 140, o[1] + u)
                dr.line([a, b], fill=(255, 255, 255) if u else (255, 255, 0), width=1)
                dr.text((2, a[1] + 2), str(u), fill=(255, 255, 255))
        return im

    path = path or os.path.join(ROOT, "Saved", "havensound_plan.png")
    draw(K).save(path)
    for P in HOMES:
        o = P["f"](0.0, 0.0)
        if P["name"] == "west":
            o = (C0[0], C0[1])
        o = (o[0] + (10.0 if P["name"] == "west" else 0.0), o[1])
        im = draw(1, (o[0] - 135.0, o[1] - 125.0, o[0] + 135.0, o[1] + 125.0, P["f"](0.0, 0.0)))
        im.save(path.replace(".png", "_%s.png" % P["name"]))
        camera_view(layout, G, s, P, path.replace(".png", "_%s_cam.png" % P["name"]))
    print(path)


if __name__ == "__main__":
    L, G_all, S = build(write="--dry" not in sys.argv, verbose="--check" in sys.argv or "--debug" in sys.argv)
    if "--debug" in sys.argv:
        debug(L, G_all, S)
